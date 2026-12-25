// The streams of Plugin_BASS (log 1121) - plugin_bass_audio.h says what each call stands for in bass.dll.
//
// A stream: a decoder (float samples, the file's own rate and channels), a playback device of its own, and the
// volume as BASS keeps it - linear (BASS_ATTRIB_VOL multiplies the samples), set at once or slid in a straight line
// over so many milliseconds. The game thread files a request; the device's callback takes it at its next block.
// A stream that ends (not looped) or whose slide said "stop" is silent at once and is released by the game thread
// at its next call here - by then BASS_ChannelIsActive would already say it is stopped.

#include "../tomb4/pch.h"
#include "plugin_bass_audio.h"
#include "audio.h"   // T4PAudioMuted (log 1194)

#define STB_VORBIS_HEADER_ONLY // the implementation is in dxsound.cpp, with miniaudio's
#include "extras/stb_vorbis.c"
#include "miniaudio.h"

#include <atomic>
#include <string.h>

namespace {

// Six channels, each with a stream fading out under its successor: twelve at most; a few spare.
constexpr int32_t PB_VOICES = 16;

struct PbVoice {
	uint32_t handle = 0;   // 0: free
	ma_decoder decoder = {};
	ma_device device = {};
	bool open = false;
	uint32_t channels = 2;
	uint32_t rate = 44100;
	ma_uint64 length = 0;  // frames
	bool looping = false;

	std::atomic<bool> ended{false};
	std::atomic<ma_uint64> cursor{0};

	// Requests of the game thread.
	ma_spinlock lock = 0;
	bool set_pending = false;
	float set_volume = 1.0f;
	bool slide_pending = false;
	float slide_target = 1.0f;
	bool slide_stop = false;
	uint32_t slide_ms = 0;
	bool seek_pending = false;
	ma_uint64 seek_frame = 0;

	// The callback's.
	float volume = 1.0f;
	float step = 0.0f;
	float target = 1.0f;
	ma_uint64 frames_left = 0;
	bool stop_at_end = false;
};

PbVoice pb_voices[PB_VOICES];
uint32_t pb_next_handle = 1;
std::atomic<bool> pb_paused{false};

void PbCallback(ma_device *device, void *output, const void *input, ma_uint32 frames) {
	(void)input;
	PbVoice &v = *(PbVoice *)device->pUserData;
	float *out = (float *)output;
	const uint32_t nch = v.channels;
	memset(out, 0, (size_t)frames * nch * sizeof(float));
	if (v.ended.load() || pb_paused.load()) {
		return;
	}

	ma_spinlock_lock(&v.lock);
	if (v.seek_pending) {
		ma_decoder_seek_to_pcm_frame(&v.decoder, v.seek_frame);
		v.seek_pending = false;
	}
	if (v.set_pending) {
		v.volume = v.target = v.set_volume;
		v.frames_left = 0;
		v.stop_at_end = false;
		v.set_pending = false;
	}
	if (v.slide_pending) {
		v.target = v.slide_target;
		v.stop_at_end = v.slide_stop;
		v.frames_left = (ma_uint64)v.slide_ms * v.rate / 1000;
		if (v.frames_left == 0) {
			v.volume = v.target;
		} else {
			v.step = (v.target - v.volume) / (float)v.frames_left;
		}
		v.slide_pending = false;
	}
	ma_spinlock_unlock(&v.lock);

	if (v.frames_left == 0 && v.stop_at_end) {
		v.ended.store(true);
		return;
	}

	ma_uint64 read = 0;
	ma_data_source_read_pcm_frames(&v.decoder, out, frames, &read);
	for (ma_uint64 f = 0; f < read; f++) {
		if (v.frames_left > 0) {
			v.volume += v.step;
			if (--v.frames_left == 0) {
				v.volume = v.target;
			}
		}
		for (uint32_t c = 0; c < nch; c++) {
			float s = out[f * nch + c] * v.volume;
			out[f * nch + c] = s > 1.0f ? 1.0f : (s < -1.0f ? -1.0f : s);
		}
		if (v.frames_left == 0 && v.stop_at_end) {
			// The slide's end: what follows is silence, and the stream is over.
			memset(out + (f + 1) * nch, 0, (size_t)(read - f - 1) * nch * sizeof(float));
			v.ended.store(true);
			break;
		}
	}
	ma_uint64 cursor = 0;
	if (ma_decoder_get_cursor_in_pcm_frames(&v.decoder, &cursor) == MA_SUCCESS) {
		v.cursor.store(cursor);
	}
	if (read < frames && !v.looping) {
		v.ended.store(true);   // a one-shot played to its end
	}
}

void PbRelease(PbVoice &v) {
	if (v.open) {
		ma_device_uninit(&v.device);
		ma_decoder_uninit(&v.decoder);
		memset(&v.decoder, 0, sizeof(v.decoder));
		memset(&v.device, 0, sizeof(v.device));
		v.open = false;
	}
	v.handle = 0;
	v.ended.store(false);
}

// AUTOFREE: a stream that has stopped is gone.
void PbReap() {
	for (PbVoice &v : pb_voices) {
		if (v.handle && v.ended.load()) {
			PbRelease(v);
		}
	}
}

PbVoice *PbFind(uint32_t h) {
	PbReap();
	if (!h) {
		return nullptr;
	}
	for (PbVoice &v : pb_voices) {
		if (v.handle == h) {
			return &v;
		}
	}
	return nullptr;
}

} // namespace

uint32_t S_PluginBassCreate(const char *path) {
	PbReap();
	PbVoice *v = nullptr;
	for (PbVoice &one : pb_voices) {
		if (!one.handle) {
			v = &one;
			break;
		}
	}
	if (!v || !path || !*path) {
		return 0;
	}
	ma_decoder_config dc = ma_decoder_config_init(ma_format_f32, 0, 0);
	if (ma_decoder_init_file(path, &dc, &v->decoder) != MA_SUCCESS) {
		memset(&v->decoder, 0, sizeof(v->decoder));
		return 0;
	}
	v->channels = v->decoder.outputChannels ? v->decoder.outputChannels : 2;
	v->rate = v->decoder.outputSampleRate ? v->decoder.outputSampleRate : 44100;
	v->length = 0;
	ma_data_source_get_length_in_pcm_frames(&v->decoder, &v->length);
	ma_device_config cfg = ma_device_config_init(ma_device_type_playback);
	cfg.playback.format = ma_format_f32;
	cfg.playback.channels = v->channels;
	cfg.sampleRate = v->rate;
	cfg.dataCallback = PbCallback;
	cfg.pUserData = v;
	if (ma_device_init(NULL, &cfg, &v->device) != MA_SUCCESS) {
		ma_decoder_uninit(&v->decoder);
		memset(&v->decoder, 0, sizeof(v->decoder));
		return 0;
	}
	if (T4PAudioMuted())
		ma_device_set_master_volume(&v->device, 0.0f);   // log 1194
	v->open = true;
	v->looping = false;
	ma_data_source_set_looping(&v->decoder, MA_FALSE);
	v->ended.store(false);
	v->cursor.store(0);
	v->lock = 0;
	v->set_pending = v->slide_pending = v->seek_pending = false;
	v->volume = v->target = 1.0f;   // a new stream's volume
	v->step = 0.0f;
	v->frames_left = 0;
	v->stop_at_end = false;
	v->handle = pb_next_handle++;
	if (!pb_next_handle) {
		pb_next_handle = 1;
	}
	return v->handle;
}

void S_PluginBassSetLooping(uint32_t h) {
	if (PbVoice *v = PbFind(h)) {
		ma_spinlock_lock(&v->lock);
		v->looping = true;
		ma_data_source_set_looping(&v->decoder, MA_TRUE);
		ma_spinlock_unlock(&v->lock);
	}
}

bool S_PluginBassLooping(uint32_t h) {
	PbVoice *v = PbFind(h);
	return v && v->looping;
}

bool S_PluginBassSetPosition(uint32_t h, uint64_t bytes) {
	PbVoice *v = PbFind(h);
	if (!v) {
		return false;
	}
	const ma_uint64 frame = bytes / ((ma_uint64)v->channels * 2);
	if (v->length && frame >= v->length) {
		return false;   // BASS_ERROR_POSITION: the stream stays where it is
	}
	ma_spinlock_lock(&v->lock);
	v->seek_pending = true;
	v->seek_frame = frame;
	ma_spinlock_unlock(&v->lock);
	v->cursor.store(frame);
	return true;
}

uint64_t S_PluginBassPosition(uint32_t h) {
	PbVoice *v = PbFind(h);
	return v ? v->cursor.load() * v->channels * 2 : 0;
}

void S_PluginBassSetVolume(uint32_t h, float vol) {
	if (PbVoice *v = PbFind(h)) {
		ma_spinlock_lock(&v->lock);
		v->set_pending = true;
		v->set_volume = vol;
		v->slide_pending = false;
		ma_spinlock_unlock(&v->lock);
	}
}

void S_PluginBassSlideVolume(uint32_t h, float vol, uint32_t ms) {
	if (PbVoice *v = PbFind(h)) {
		ma_spinlock_lock(&v->lock);
		v->slide_pending = true;
		v->slide_stop = vol < 0.0f;
		v->slide_target = vol < 0.0f ? 0.0f : vol;
		v->slide_ms = ms;
		ma_spinlock_unlock(&v->lock);
	}
}

bool S_PluginBassPlay(uint32_t h) {
	PbVoice *v = PbFind(h);
	if (!v) {
		return false;
	}
	if (ma_device_get_state(&v->device) == ma_device_state_started) {
		return true;
	}
	return ma_device_start(&v->device) == MA_SUCCESS;
}

bool S_PluginBassIsPlaying(uint32_t h) {
	PbVoice *v = PbFind(h);
	return v && !v->ended.load() && ma_device_get_state(&v->device) == ma_device_state_started;
}

void S_PluginBassPauseAll(bool pause) {
	pb_paused.store(pause);
}

void S_PluginBassFreeAll() {
	for (PbVoice &v : pb_voices) {
		if (v.handle) {
			PbRelease(v);
		}
	}
}

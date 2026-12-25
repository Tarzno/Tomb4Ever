#include "../tomb4/pch.h"
#include "dxsound.h"
#include "dxshell.h"
#include "function_stubs.h"
#include "audio.h"
#include "../game/sound.h"
#include "LoadSave.h"
#include "winmain.h"
#include "../tomb4/tomb4.h"

#pragma warning(push)
#pragma warning(disable : 4838)
#pragma warning(disable : 4309)
static int8_t source_pcm_format[50] = {
	2, 0, 1, 0, 34, 86, 0, 0, (int8_t)147, 43, 0, 0, 0, 2, 4, 0, 32, 0, (int8_t)244, 3, 7, 0, 0, 1, 0, 0, 0, 2, 0, (int8_t)255, 0, 0,
	0, 0, (int8_t)192, 0, 64, 0, (int8_t)240, 0, 0, 0, (int8_t)204, 1, 48, (int8_t)255, (int8_t)136, 1, 24, (int8_t)255
};
#pragma warning(pop)

#ifdef MA_AUDIO_ENGINE
#define STB_VORBIS_HEADER_ONLY // <-- Exclude stb_vorbis' implementation
#include "extras/stb_vorbis.c"

#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"
#endif
#include "../tomb4/mod_config.h"
#include "../game/gameflow.h"
#include "../game/camera.h"
#include "../game/control.h"
#include "../game/trng/trng_flep_patches.h"
#include "../game/trng/trng_demo.h"
#include "i3dl2reverb.h"
#include <atomic>
#include <vector>

char* samples_buffer;
static size_t samples_buffer_size;

// The buffer LoadSamples reads a sample into: at least `size` bytes, grown when a sample needs more. The exe (0x474612) reads
// every sample whole into its buffer, whatever the sample's size; until log 1089 a sample over 1 MB was left out here.
char* SampleBuffer(size_t size) {
	if (size > samples_buffer_size) {
		char* grown = (char*)SYSTEM_REALLOC(samples_buffer, size);

		if (!grown)
			return nullptr;

		samples_buffer = grown;
		samples_buffer_size = size;
	}

	return samples_buffer;
}

// Two of the rules of the exe's DirectSound layer (log 1089; tools/exe_twin/mixcmp.py runs them, and CalcVolume, against
// the exe's own code). The exe computes in the x87 at SINGLE precision - MungeFPCW (0x48D5A0) sets it at start-up - so a
// float here rounds as it does.

// DSAdjustPan's (0x471820): the pan - the sound's angle from the camera's heading, 0x4000 a quarter turn to the right,
// -0x8000 straight behind - folded into the front half and shifted to DirectSound's pan, the hundredths of a decibel the far
// side is cut by (-1024 .. 1024; positive: the left side is cut, the sound is on the right).
int32_t DSPanValue(int32_t pan) {
	// The negative half folds about -0x4000 as the positive half about 0x4000 (0x471841: `mov edx, 0FFFF8000h; sub edx, eax`).
	// Until log 1089 this was -0x4000 - pan: a sound behind the camera that the original plays on the left was played on the
	// right, the further behind the further right.
	if (pan < -0x4000)
		pan = -0x8000 - pan;
	else if (pan > 0x4000)
		pan = 0x8000 - pan;

	return pan >> 4;
}

// The rate of every sound buffer, and what the sample's data is taken for whatever its header says: 22050 Hz (0x4719D2), or
// what the game's exe was given by FLEP's "Sample rate" - 44100 in the 16 Beyond the Basics games, whose samples ARE 44100 Hz
// data under a header of 22050. Until log 1322 those games' sounds all played at half speed, an octave too low. A
// game_mod_config "sample_rate" of the game's own goes first.
static uint32_t DSSampleRate() {
	const int32_t manifest = get_game_mod_level_audio_info(gfCurrentLevel)->sample_rate;
	if (manifest > 0 && manifest != 22050)
		return (uint32_t)manifest;
	return NGFlepExePatches()->sample_rate ? (uint32_t)NGFlepExePatches()->sample_rate : 22050u;
}

// DSAdjustPitch's (0x4717D0): the frequency DirectSound plays a sample at - pitch / 65536 x the rate above (0x4A7308 or, with
// FLEP's patch, 0x52A96C), cut to a whole number, then 100 .. 100 000 Hz.
uint32_t DSFrequency(int32_t pitch) {
	// The exe compares the frequency unsigned (`jnb`, `jbe`), so a negative pitch would play at 100 000 Hz, the highest: an
	// error of the original, not followed - here it is the lowest. No installed game reaches it (the lowest pitch a sound
	// table or a set-pitch caller gives is 3728; log 1089).
	if (pitch < 0)
		return 100;

	uint32_t frequency = uint32_t((float)pitch / 65536.0F * (float)DSSampleRate());

	if (frequency < 100)
		frequency = 100;
	else if (frequency > 100000)
		frequency = 100000;

	return frequency;
}

#if defined(MA_AUDIO_SAMPLES) && defined(MA_AUDIO_ENGINE)
ma_engine ma_samples_engine;
static ma_sound ma_voices[MAX_VOICES];
static int32_t ma_voice_active[MAX_VOICES];
static ma_audio_buffer ma_voice_buffers[MAX_VOICES];
static ma_audio_buffer *ma_sample_buffers[MAX_SAMPLE_BUFFERS];

// ---------------------------------------------------------------------------
// FLEP's "Reverb base" (log 756; Cleopatra, Cursed Conundrum, Another Bloody
// Christmas, Mists of Avalon, Movement At The Monastery, Kitten). Stock
// tomb4.exe plays no reverb at all. The patch, as decoded from the game's
// image (its stubs sit at 0x818CE0..0x8195F0):
//
//  - DXCreateSample: a sample whose SAMPLE_INFO lacks flag 0x1000 (the "no
//    pan" sounds - menu clicks and the like - stay dry) is REVERB-ELIGIBLE,
//    and the patch keeps a copy of its PCM. A sample that is eligible and not
//    looped (mode != 3) also gets ONE SECOND OF SILENCE appended - to the dry
//    buffer too, so its channel stays busy a second longer than in a game
//    without the patch. That second is all the room a reverb tail gets.
//  - DXStartSample: beside the dry buffer a second one is played, made with
//    DSBCAPS_CTRLFX and carrying DirectSound's I3DL2 reverb at quality 0. The
//    effect's output is wet only. Its setting comes from the room the CAMERA
//    is in, through the game's table (NG_FLEP_EXE_PATCHES::reverb_table); a
//    value of 0, or the grey screen of the inventory and the pause menu
//    (TestGrayScreen 0x4BF2A0 = MonoScreenOn), means the wet buffer is set up
//    but not played. A setting the effect refuses (SetPreset above 29, a
//    parameter set out of range) abandons the wet buffer for that sound.
//  - S_SoundSetPanAndVolume - which the engine calls for LOOPED sounds only -
//    re-reads the camera's room: the wet buffer is stopped when the value
//    becomes 0, started at the dry buffer's position when it stops being 0,
//    and re-parameterised when it changes; then volume and pan are copied.
//    A one-shot keeps the setting it started with.
//  - S_SoundSetPitch copies the frequency; DXStopSample stops the wet buffer.
//
// The effect runs on the SAMPLE, before pitch, volume and pan - DirectSound
// applies buffer effects to the buffer's own data - so here it is a data
// source that reads the sample through an I3DL2Reverb, played by a second
// ma_sound per channel with the dry voice's pitch, volume and pan.
// T4P_DEBUG_FLEP_REVERB=1 traces it.
struct FX_VOICE {
	ma_data_source_base base;        // must be first
	const int16_t *data;             // the sample's PCM (owned by ma_sample_buffers[])
	ma_uint64 frames;
	ma_uint64 cursor;
	ma_uint32 rate;
	I3DL2Reverb *reverb;
	std::atomic<int32_t> want;       // table value asked for (game thread)
	int32_t have;                    // table value the effect is set to (audio thread)
	std::atomic<bool> clear;         // empty the delay lines before the next read
	std::atomic<uint32_t> peak;      // debug: largest |output| * 32768
	std::atomic<uint64_t> processed; // debug: frames run through the effect
	ma_sound sound;
	bool live;                       // the patch's channel -> wet buffer entry (0x81AE70)
	int32_t value;                   // the patch's per-channel table value (0x81AEF0)
};
static FX_VOICE fx_voices[MAX_VOICES];
static uint8_t fx_sample_eligible[MAX_SAMPLE_BUFFERS];  // the patch holds a copy of the sample (0x819670)
static uint8_t fx_last_eligible;                         // 0x84B245, the last sample's flag

static_assert(sizeof(I3DL2_REVERB_PARAMS) == 48, "DSFXI3DL2Reverb is 48 bytes");

// A table value as the effect's parameters; false when the effect would
// refuse it (and for 0, which is "no reverb").
static bool FxParamsForValue(int32_t value, I3DL2_REVERB_PARAMS *p) {
	if (value < 0)
		return I3DL2ReverbPreset((uint32_t)(-value - 1), p);
	// The exe does not bound a positive value either; a set beyond the
	// sixteenth would be read out of the table that follows them, which no
	// installed game does and the effect would not accept.
	if (value < 1 || value > 16)
		return false;
	memcpy(p, NGFlepExePatches()->reverb_sets[value - 1], sizeof(*p));
	return I3DL2ReverbParamsValid(p);
}

// The table value for the room the camera is in.
static int32_t FxRoomValue() {
	if (MonoScreenOn || tomb4.reverb == REVERB_OFF)
		return 0;
	// T4P_DEBUG_FLEP_REVERB_FORCE="<from>:<to>:<value>" - the table value while
	// GlobalCounter is in [from, to), whatever the room: -n = preset n-1, +n =
	// the game's set n, 0 = none. For auditioning, and for the update path.
	if (const char *force = T4P_GETENV("T4P_DEBUG_FLEP_REVERB_FORCE")) {
		int32_t from = 0, to = 0, value = 0;
		if (sscanf(force, "%d:%d:%d", &from, &to, &value) == 3 && (int32_t)GlobalCounter >= from && (int32_t)GlobalCounter < to)
			return value;
	}
	if (!room || camera.pos.room_number < 0 || camera.pos.room_number >= number_rooms)
		return 0;
	const uint8_t type = room[camera.pos.room_number].ReverbType;
	// The three bytes behind the 47-entry table are the patch's own flags at
	// run time: COM initialised, DirectSound 8 created, last sample eligible.
	if (type == 47 || type == 48)
		return 1;
	if (type == 49)
		return fx_last_eligible;
	return NGFlepExePatches()->reverb_table[type];
}

static ma_result fx_read(ma_data_source *ds, void *out, ma_uint64 count, ma_uint64 *read) {
	FX_VOICE *v = (FX_VOICE*)ds;
	float *dst = (float*)out;

	if (v->clear.exchange(false))
		v->reverb->Clear();

	const int32_t want = v->want.load();
	if (want != v->have) {
		// A refused setting leaves the effect as it was, as a failed
		// SetPreset / SetAllParameters does.
		I3DL2_REVERB_PARAMS p;
		if (FxParamsForValue(want, &p))
			v->reverb->SetParams(p);
		v->have = want;
	}

	const ma_uint64 left = v->cursor < v->frames ? v->frames - v->cursor : 0;
	const ma_uint64 n = count < left ? count : left;
	if (read)
		*read = n;
	if (!n)
		return MA_AT_END;

	float in[256], scratch[256];
	uint32_t peak = v->peak.load(std::memory_order_relaxed);
	for (ma_uint64 done = 0; done < n;) {
		const uint32_t m = (uint32_t)((n - done) < 256 ? (n - done) : 256);
		for (uint32_t i = 0; i < m; i++)
			in[i] = (float)v->data[v->cursor + done + i] * (1.0f / 32768.0f);
		float *o = dst ? dst + done : scratch;
		v->reverb->ProcessMono(in, o, m);
		for (uint32_t i = 0; i < m; i++) {
			// The effect writes back into a 16-bit buffer.
			if (o[i] > 1.0f) o[i] = 1.0f;
			else if (o[i] < -1.0f) o[i] = -1.0f;
			const uint32_t a = (uint32_t)(fabsf(o[i]) * 32768.0f);
			if (a > peak) peak = a;
		}
		// T4P_DEBUG_FLEP_REVERB_DUMP=<file>: channel 0's wet output as raw
		// 32-bit floats at the sample's own rate (before pitch, volume, pan).
		if (dst && v == &fx_voices[0]) {
			if (const char *path = T4P_GETENV("T4P_DEBUG_FLEP_REVERB_DUMP")) {
				static FILE *dump = fopen(path, "wb");
				if (dump) {
					fwrite(o, sizeof(float), m, dump);
					fflush(dump);
				}
			}
		}
		done += m;
	}
	v->peak.store(peak, std::memory_order_relaxed);
	v->processed.fetch_add(n, std::memory_order_relaxed);
	v->cursor += n;
	return MA_SUCCESS;
}

static ma_result fx_seek(ma_data_source *ds, ma_uint64 frame) {
	FX_VOICE *v = (FX_VOICE*)ds;
	v->cursor = frame < v->frames ? frame : v->frames;
	return MA_SUCCESS;
}

static ma_result fx_get_data_format(ma_data_source *ds, ma_format *format, ma_uint32 *channels, ma_uint32 *rate, ma_channel *map, size_t map_cap) {
	FX_VOICE *v = (FX_VOICE*)ds;
	if (format) *format = ma_format_f32;
	if (channels) *channels = 1;
	if (rate) *rate = v->rate;
	if (map) ma_channel_map_init_standard(ma_standard_channel_map_default, map, map_cap, 1);
	return MA_SUCCESS;
}

static ma_result fx_get_cursor(ma_data_source *ds, ma_uint64 *cursor) {
	*cursor = ((FX_VOICE*)ds)->cursor;
	return MA_SUCCESS;
}

static ma_result fx_get_length(ma_data_source *ds, ma_uint64 *length) {
	*length = ((FX_VOICE*)ds)->frames;
	return MA_SUCCESS;
}

static ma_data_source_vtable fx_vtable = { fx_read, fx_seek, fx_get_data_format, fx_get_cursor, fx_get_length, NULL, 0 };

static bool FxTrace() {
	const char *e = T4P_GETENV("T4P_DEBUG_FLEP_REVERB");
	return e && *e && *e != '0';
}

// The patch's part of DXStopSample: stop the wet buffer, drop the entry.
static void FxRelease(int32_t channel) {
	FX_VOICE *v = &fx_voices[channel];
	if (v->live) {
		ma_sound_stop(&v->sound);
		ma_sound_uninit(&v->sound);
		ma_data_source_uninit(&v->base);
		v->live = false;
		if (FxTrace())
			fprintf(stderr, "REVERB: ch %d released, %llu frames through the effect, peak %u/32768\n", channel,
			        (unsigned long long)v->processed.load(), v->peak.load());
	}
	v->value = 0;
}

// DirectSound's pan (DSPanValue: hundredths of a decibel; positive cuts the left side) as miniaudio's BALANCE: the far side's
// gain 10^(-|pan| / 2000), the near side whole. That is DirectSound's own law - a mono buffer plays on both sides at full
// volume and SetPan cuts one of them - and miniaudio's balance mode is the same law (ma_stereo_balance_pcm_frames_f32: one
// side x (1 - pan), the other untouched). Until log 1089 the pan went to miniaudio's "pan" mode as pan / 10000, which at the
// side (1024) left the far side at 0.90 and raised the near one to 1.10: 1.8 dB apart where the original has 10.24 (0.31).
static float DSPanBalance(int32_t ds_pan) {
	if (!ds_pan)
		return 0.0f;

	const float cut = ma_volume_db_to_linear(-(float)abs(ds_pan) / 100.0f);
	return ds_pan > 0 ? 1.0f - cut : cut - 1.0f;
}

// The frequency rule of DSAdjustPitch, the pan rule of DSAdjustPan and the
// volume rule of DSChangeVolume, for a wet voice.
static void FxSetPitch(FX_VOICE *v, int32_t pitch) {
	ma_sound_set_pitch(&v->sound, (float)DSFrequency(pitch) / (float)DSSampleRate());
}

static void FxSetPan(FX_VOICE *v, int32_t pan) {
	ma_sound_set_pan_mode(&v->sound, ma_pan_mode_balance);
	ma_sound_set_pan(&v->sound, DSPanBalance(DSPanValue(pan)));
}

static void FxSetVolume(FX_VOICE *v, int32_t volume) {
	ma_sound_set_volume(&v->sound, ma_volume_db_to_linear(volume / 100.0f));
}

// The patch's part of DXStartSample (stub 0x818FA0), after the dry voice has
// been started on `channel`.
static void FxStart(int32_t channel, int32_t num, int32_t volume, int32_t pitch, int32_t pan, bool looping) {
	FX_VOICE *v = &fx_voices[channel];

	if (!NGFlepExePatches()->reverb || !fx_sample_eligible[num] || !ma_sample_buffers[num]) {
		if (FxTrace() && NGFlepExePatches()->reverb)
			fprintf(stderr, "REVERB: ch %d sample %d stays dry (a no-pan sound)\n", channel, num);
		return;
	}

	const int32_t value = FxRoomValue();
	I3DL2_REVERB_PARAMS p;
	if (value && !FxParamsForValue(value, &p)) {
		// SetPreset / SetAllParameters failed: the stub leaves without playing
		// the wet buffer and without the channel entry.
		if (FxTrace())
			fprintf(stderr, "REVERB: ch %d sample %d value %d REFUSED by the effect, no wet voice\n", channel, num, value);
		return;
	}

	const ma_audio_buffer_ref *ref = &ma_sample_buffers[num]->ref;
	if (ref->format != ma_format_s16 || ref->channels != 1)
		return;
	v->data = (const int16_t*)ref->pData;
	v->frames = ref->sizeInFrames;
	v->cursor = 0;
	v->rate = ref->sampleRate;
	if (!v->reverb)
		v->reverb = new I3DL2Reverb();
	// IDirectSoundFXI3DL2Reverb::SetQuality(0): half sample rate, the short
	// delay network.
	if (v->reverb->SampleRate() != v->rate)
		v->reverb->Init(v->rate, 0);
	v->have = 0;
	v->want.store(value);
	v->clear.store(true);
	v->peak.store(0);
	v->processed.store(0);

	ma_data_source_config base_config = ma_data_source_config_init();
	base_config.vtable = &fx_vtable;
	if (ma_data_source_init(&base_config, &v->base) != MA_SUCCESS)
		return;

	ma_sound_config config = ma_sound_config_init_2(&ma_samples_engine);
	config.pDataSource = &v->base;
	config.flags = MA_SOUND_FLAG_NO_SPATIALIZATION;
	if (ma_sound_init_ex(&ma_samples_engine, &config, &v->sound) != MA_SUCCESS) {
		ma_data_source_uninit(&v->base);
		return;
	}

	FxSetVolume(v, volume);
	FxSetPitch(v, pitch);
	FxSetPan(v, pan);
	ma_sound_set_looping(&v->sound, looping ? MA_TRUE : MA_FALSE);
	if (value)
		ma_sound_start(&v->sound);
	v->value = value;
	v->live = true;

	if (FxTrace()) {
		const int32_t rn = camera.pos.room_number;
		fprintf(stderr, "REVERB: ch %d sample %d %s value %d (%s) camera room %d type %u%s\n", channel, num, looping ? "looped" : "one-shot",
		        value, value < 0 ? I3DL2ReverbPresetName((uint32_t)(-value - 1)) : value > 0 ? "own set" : "none - wet voice idle",
		        rn, (room && rn >= 0 && rn < number_rooms) ? (uint32_t)room[rn].ReverbType : 0u, MonoScreenOn ? " (grey screen)" : "");
	}
}

// The patch's part of S_SoundSetPanAndVolume (stub 0x8193D0).
static void FxUpdate(int32_t channel, int32_t pan, int32_t volume) {
	FX_VOICE *v = &fx_voices[channel];

	if (!v->live || ma_voice_active[channel] < 0)
		return;

	const int32_t value = FxRoomValue();
	if (value != v->value) {
		const int32_t before = v->value;
		v->value = value;
		if (!value) {
			ma_sound_stop(&v->sound);
		} else {
			if (!before) {
				// Was idle: take the dry voice's position and its looping.
				ma_uint64 at = 0;
				ma_sound_get_cursor_in_pcm_frames(&ma_voices[channel], &at);
				v->clear.store(true);
				ma_sound_seek_to_pcm_frame(&v->sound, at);
				ma_sound_set_looping(&v->sound, ma_sound_is_looping(&ma_voices[channel]));
				ma_sound_start(&v->sound);
			}
			v->want.store(value);
		}
		if (FxTrace())
			fprintf(stderr, "REVERB: ch %d value %d -> %d (camera room %d)\n", channel, before, value, (int32_t)camera.pos.room_number);
	}

	FxSetVolume(v, volume);
	FxSetPan(v, pan);
}
#else
static LPDIRECTSOUNDBUFFER DSPrimary;
static IXAudio2MasteringVoice* XAMaster;
static IUnknown* XAEffect;
static IXAudio2SourceVoice* XA_Voices[MAX_VOICES];
static int32_t XA_Voice_Active[MAX_VOICES];
static float current_voice_samples_per_second = 0.0F;
static XAUDIO2_BUFFER XA_Buffers[MAX_SAMPLE_BUFFERS];
static float XA_SPS[MAX_SAMPLE_BUFFERS];
static MMRESULT mmresult;
static WAVEFORMATEX pcm_format;
static HACMSTREAM hACMStream;
static ACMSTREAMHEADER ACMStreamHeader;
static char* decompressed_samples_buffer;

static XAUDIO2FX_REVERB_I3DL2_PARAMETERS reverb_preset[4] = {
	{50.0F,-1000, -500, 0.0F, 2.31F, 0.64F, -711, 0.012F, -800, 0.017F, 100.0F, 100.0F, 5000.0F}, // Small Room
	{50.0F,-1000, -500, 0.0F, 2.31F, 0.64F, -711, 0.012F, -300, 0.017F, 100.0F, 100.0F, 5000.0F}, // Medium Room
	{50.0F,-1000, -500, 0.0F, 2.31F, 0.64F, -711, 0.012F, 200, 0.017F, 100.0F, 100.0F, 5000.0F}, // Large Room
	{50.0F,-1000, -500, 0.0F, 2.31F, 0.64F, -711, 0.012F, 700, 0.017F, 100.0F, 100.0F, 5000.0F} // Pipe
};
static XAUDIO2FX_REVERB_PARAMETERS reverb_type[4];

static int32_t current_reverb = -1;
#endif

bool DXChangeOutputFormat(int32_t nSamplesPerSec, bool force) {
#if defined(MA_AUDIO_SAMPLES) && defined(MA_AUDIO_ENGINE)
	if (!force && ma_samples_engine.sampleRate == nSamplesPerSec)
		return true;

	S_SoundStopAllSamples();

	ma_engine_config engineConfig = ma_engine_config_init();
	engineConfig.channels = 2;
	engineConfig.sampleRate = nSamplesPerSec;

	ma_engine_uninit(&ma_samples_engine);
	ma_result result = ma_engine_init(&engineConfig, &ma_samples_engine);
	if (result != MA_SUCCESS) {
		return false;
	}
	if (T4PAudioMuted())
		ma_device_set_master_volume(ma_engine_get_device(&ma_samples_engine), 0.0f);   // log 1194

	return true;
#elif _WIN32
	WAVEFORMATEX pcfxFormat = {};
	static int32_t lastSPC;

	if (!force && lastSPC == nSamplesPerSec)
		return 1;

	lastSPC = nSamplesPerSec;
	pcfxFormat.wFormatTag = WAVE_FORMAT_PCM;
	pcfxFormat.nChannels = 2;
	pcfxFormat.nSamplesPerSec = nSamplesPerSec;
	pcfxFormat.nAvgBytesPerSec = 4 * nSamplesPerSec;
	pcfxFormat.nBlockAlign = 4;
	pcfxFormat.wBitsPerSample = 16;
	pcfxFormat.cbSize = 0;
	S_SoundStopAllSamples();

	if (DSPrimary && DXAttempt(DSPrimary->SetFormat(&pcfxFormat)) != DS_OK) {
		Log(1, "Can't set sound output format to %d", pcfxFormat.nSamplesPerSec);
		return 0;
	}

	return 1;
#endif
}

void DSChangeVolume(int32_t num, int32_t volume) {
#if defined(MA_AUDIO_SAMPLES) && defined(MA_AUDIO_ENGINE)
	// Plain dB -> linear, exactly like the XAudio2 path's
	// XAudio2DecibelsToAmplitudeRatio(volume / 100). This line used to SQUARE
	// the linear gain afterwards, which doubles every dB of attenuation: at
	// SFXVolume 56 the CalcVolume result (~-22 dB) became ~-44 dB, and the
	// most continuously-attenuated sound in the game - a vehicle's engine
	// loop, always a camera-length away - fell below audibility while close
	// full-scale one-shots survived (log 423: "the jeep has no engine sound").
	float miniaudio_volume = ma_volume_db_to_linear(volume / 100.0f);

	ma_sound_set_volume(&ma_voices[num], miniaudio_volume);
#elif _WIN32
	float fvolume;

	if (XA_Voices[num]) {
		fvolume = XAudio2DecibelsToAmplitudeRatio(volume / 100.0F);
		XA_Voices[num]->SetChannelVolumes(1, &fvolume, XAUDIO2_COMMIT_NOW);
	}
#endif
}

void DSAdjustPitch(int32_t num, int32_t pitch) {
#if defined(MA_AUDIO_SAMPLES) && defined(MA_AUDIO_ENGINE)
	// A sample's buffer is made at DSSampleRate (DXCreateSample), as each of the exe's: the frequency as a ratio of it.
	ma_sound_set_pitch(&ma_voices[num], (float)DSFrequency(pitch) / (float)DSSampleRate());
#elif _WIN32
	uint32_t frequency;

	if (XA_Voices[num]) {
		frequency = uint32_t((float)pitch / 65536.0F * current_voice_samples_per_second);

		if (frequency < 100)
			frequency = 100;
		else if (frequency > 100000)
			frequency = 100000;

		XA_Voices[num]->SetFrequencyRatio(frequency / (float)DSSampleRate(), XAUDIO2_COMMIT_NOW);
	}
#endif
}

void DSAdjustPan(int32_t num, int32_t pan) {
#if defined(MA_AUDIO_SAMPLES) && defined(MA_AUDIO_ENGINE)
	ma_sound_set_pan_mode(&ma_voices[num], ma_pan_mode_balance);
	ma_sound_set_pan(&ma_voices[num], DSPanBalance(DSPanValue(pan)));
#elif _WIN32
	float matrix[2] = {0.0f, 0.0f};

	if (XA_Voices[num]) {
		pan = DSPanValue(pan);

		if (!pan) {
			matrix[0] = 1.0F;
			matrix[1] = 1.0F;
		} else if (pan < 0) {
			matrix[0] = 1.0F;
			matrix[1] = XAudio2DecibelsToAmplitudeRatio(pan / 100.0F);
		} else {
			matrix[0] = XAudio2DecibelsToAmplitudeRatio(-pan / 100.0F);
			matrix[1] = 1.0F;
		}

		XA_Voices[num]->SetOutputMatrix(0, 1, 2, matrix, XAUDIO2_COMMIT_NOW);
	}
#endif
}

bool DXSetOutputFormat() {
#ifdef MA_AUDIO_SAMPLES
	return true;
#elif _WIN32
	DSBUFFERDESC desc;

	Log(2, "DXSetOutputFormat");
	memset(&desc, 0, sizeof(desc));
	desc.dwSize = sizeof(desc);
	desc.dwFlags = DSBCAPS_PRIMARYBUFFER;

	if (DXAttempt(App.dx.lpDS->CreateSoundBuffer(&desc, &DSPrimary, 0)) == DS_OK) {
		DXChangeOutputFormat(sfx_frequencies[SoundQuality], 0);
		DSPrimary->Play(0, 0, DSBPLAY_LOOPING);
		return 1;
	}

	Log(1, "Can't Get Primary Sound Buffer");
	return 0;
#endif
}

#if defined(MA_AUDIO_SAMPLES) && defined(MA_AUDIO_ENGINE)
// T4P_DEBUG_SFX_DUMP=<file>: every sound effect as it is mixed, 32-bit floats, two channels, at the engine's rate - before the
// device's volume, so a muted run dumps too (log 1322). The music has T4P_DEBUG_MUSIC_DUMP.
static void SfxDump(void *user, float *frames, ma_uint64 count) {
	fwrite(frames, 2 * sizeof(float), (size_t)count, (FILE*)user);
}
#endif

bool DXDSCreate() {
#if defined(MA_AUDIO_SAMPLES) && defined(MA_AUDIO_ENGINE)
	Log(2, "DXDSCreate");

	ma_engine_config engineConfig = ma_engine_config_init();
	engineConfig.channels = 2;
	engineConfig.sampleRate = sfx_frequencies[SoundQuality];
	if (const char *path = T4P_GETENV("T4P_DEBUG_SFX_DUMP")) {
		if (FILE *f = fopen(path, "wb")) {
			engineConfig.onProcess = SfxDump;
			engineConfig.pProcessUserData = f;
			fprintf(stderr, "SFX_DUMP: %s, %d Hz, samples are taken at %u Hz\n", path, engineConfig.sampleRate, DSSampleRate());
		}
	}

	ma_result result = ma_engine_init(&engineConfig, &ma_samples_engine);
	if (result != MA_SUCCESS) {
		return false;
	}
	if (T4PAudioMuted())
		ma_device_set_master_volume(ma_engine_get_device(&ma_samples_engine), 0.0f);   // log 1194

	for (int32_t i = 0; i < MAX_SAMPLE_BUFFERS; i++) {
		if (ma_sample_buffers[i]) {
			ma_sample_buffers[i] = nullptr;
		}
	}

	for (int32_t i = 0; i < MAX_VOICES; i++) {
		ma_voice_active[i] = -1;
	}

	sound_active = true;
	return true;
#elif _WIN32
	XAUDIO2_EFFECT_DESCRIPTOR chaind = {};
	XAUDIO2_EFFECT_CHAIN chain = {};

	pcm_format.wFormatTag = WAVE_FORMAT_PCM;
	pcm_format.cbSize = 0;
	pcm_format.nChannels = 1;
	pcm_format.nAvgBytesPerSec = 44100;
	pcm_format.nSamplesPerSec = 22050;
	pcm_format.nBlockAlign = 2;
	pcm_format.wBitsPerSample = 16;
	DXAttempt(DirectSoundCreate8(G_dxinfo->DSInfo[G_dxinfo->nDS].lpGuid, &App.dx.lpDS, 0));
	DXAttempt(App.dx.lpDS->SetCooperativeLevel(App.hWnd, DSSCL_EXCLUSIVE));
	DXSetOutputFormat();
	DXAttempt(XAudio2Create(&App.dx.lpXA, 0, XAUDIO2_DEFAULT_PROCESSOR));
	DXAttempt(XAudio2CreateReverb(&XAEffect, 0));
	chaind.pEffect = XAEffect;
	chaind.InitialState = TRUE;
	chaind.OutputChannels = 2;
	chain.EffectCount = 1;
	chain.pEffectDescriptors = &chaind;
	DXAttempt(App.dx.lpXA->CreateMasteringVoice(&XAMaster, 2, 44100, 0, 0, &chain, AudioCategory_GameEffects));

	for (int32_t i = 0; i < MAX_VOICES; i++)
		DXAttempt(App.dx.lpXA->CreateSourceVoice(&XA_Voices[i], &pcm_format, 0, XAUDIO2_MAX_FREQ_RATIO, 0, 0, 0));

	for (int32_t i = 0; i < 4; i++)
		ReverbConvertI3DL2ToNative(&reverb_preset[i], &reverb_type[i], FALSE);

	for (int32_t i = 0; i < MAX_VOICES; i++) {
		XA_Voice_Active[i] = -1;
	}

	sound_active = true;
	return true;
#endif
}

bool InitSampleDecompress() {
#if !defined(MA_AUDIO_SAMPLES) || !defined(MA_AUDIO_ENGINE)
	mmresult = acmStreamOpen(&hACMStream, hACMDriver, (LPWAVEFORMATEX)source_pcm_format, &pcm_format, 0, 0, 0, 0);

	if (mmresult != DS_OK)
		Log(1, "Stream Open %d", mmresult);

	decompressed_samples_buffer = (int8_t*)SYSTEM_MALLOC(DECOMPRESS_BUFFER_LEN);
	samples_buffer = (char*)SYSTEM_MALLOC(DECOMPRESS_BUFFER_LEN + 0x5A);
	samples_buffer_size = samples_buffer ? DECOMPRESS_BUFFER_LEN + 0x5A : 0;
	memset(&ACMStreamHeader, 0, sizeof(ACMStreamHeader));
	ACMStreamHeader.pbSrc = (uint8_t*)(samples_buffer + 0x5A);
	ACMStreamHeader.cbStruct = 84;
	ACMStreamHeader.cbSrcLength = DECOMPRESS_BUFFER_LEN;
	ACMStreamHeader.cbDstLength = DECOMPRESS_BUFFER_LEN;
	ACMStreamHeader.pbDst = (uint8_t*)decompressed_samples_buffer;
	mmresult = acmStreamPrepareHeader(hACMStream, &ACMStreamHeader, 0);

	if (mmresult != DS_OK)
		Log(1, "Prepare Stream %d", mmresult);
#else
	samples_buffer = (char*)SYSTEM_MALLOC(DECOMPRESS_BUFFER_LEN + 0x5A);
	samples_buffer_size = samples_buffer ? DECOMPRESS_BUFFER_LEN + 0x5A : 0;
#endif

	return 1;
}

bool FreeSampleDecompress() {
#if !defined(MA_AUDIO_SAMPLES) || !defined(MA_AUDIO_ENGINE)
	ACMStreamHeader.cbSrcLength = DECOMPRESS_BUFFER_LEN;
	mmresult = acmStreamUnprepareHeader(hACMStream, &ACMStreamHeader, 0);

	if (mmresult != DS_OK)
		Log(1, "UnPrepare Stream %d", mmresult);

	mmresult = acmStreamClose(hACMStream, 0);

	if (mmresult != DS_OK)
		Log(1, "Stream Close %d", mmresult);

	SYSTEM_FREE(decompressed_samples_buffer);
	SYSTEM_FREE(samples_buffer);
#else
	SYSTEM_FREE(samples_buffer);
#endif
	samples_buffer = nullptr;
	samples_buffer_size = 0;

	return 1;
}

bool DXCreateSample(char* data, int32_t size, int32_t samples_per_second, int32_t num) {
	Log(8, "DXCreateSample - %u", num);

#if defined(MA_AUDIO_SAMPLES) && defined(MA_AUDIO_ENGINE)
	// FLEP's "Reverb base" (log 756, stub 0x818E50): find the SAMPLE_INFO this
	// sample belongs to - the first whose `number + count` lies above it, the
	// patch's own walk - and from its flags whether the sample may reverberate
	// (not 0x1000) and whether it gets a second of silence behind it (not
	// looped). The second is 2 * 22050 bytes whatever the sample's rate.
	std::vector<char> with_tail;
	if (num >= 0 && num < MAX_SAMPLE_BUFFERS)
		fx_sample_eligible[num] = 0;
	if (NGFlepExePatches()->reverb && num >= 0 && num < MAX_SAMPLE_BUFFERS) {
		bool eligible = false, tail = false;
		for (int32_t i = 0; i < sample_info_count; i++) {
			const SAMPLE_INFO *info = &sample_infos[i];
			if (info->number == -1)
				continue;
			if (num >= info->number + ((info->flags >> 2) & 0xF))
				continue;
			eligible = !(info->flags & 0x1000);
			tail = eligible && (info->flags & 3) != 3;
			break;
		}
		fx_last_eligible = eligible;
		fx_sample_eligible[num] = eligible;
		if (FxTrace())
			fprintf(stderr, "REVERB: sample %d %s%s (%d bytes)\n", num, eligible ? "may reverberate" : "stays dry", tail ? ", one second of silence appended" : "", size);
		if (tail) {
			with_tail.assign(data, data + size);
			with_tail.resize((size_t)size + 2 * 22050, 0);
			data = with_tail.data();
			size = (int32_t)with_tail.size();
		}
	}

	ma_audio_buffer_config bufferConfig = ma_audio_buffer_config_init(
	        ma_format_s16,
	        1,
	        size / 2,
	        data,
	        NULL);
	bufferConfig.sampleRate = DSSampleRate();

	ma_result result = ma_audio_buffer_alloc_and_init(&bufferConfig, &ma_sample_buffers[num]);
	if (result != MA_SUCCESS) {
		return false;
	}

	return true;
#elif _WIN32
	if (!App.dx.lpDS)
		return 0;

	if (samples_per_second != 22050)
		Log(1, "Incorrect SamplesPerSec");

	XA_Buffers[num].pAudioData = (BYTE*)SYSTEM_MALLOC(size);

	XA_SPS[num] = (float)DSSampleRate();
	if (XA_Buffers[num].pAudioData) {
		memcpy((void*)XA_Buffers[num].pAudioData, data, size);
		XA_Buffers[num].AudioBytes = size;

		return true;
	}

	return false;
#endif
}

bool DXCreateSampleADPCM(char* data, int32_t comp_size, int32_t uncomp_size, int32_t num) {
	Log(8, "DXCreateSampleADPCM");

	bool result = false;

	// Load the ADPCM data into a buffer
	ma_uint8* pPCMData = nullptr;
	ma_uint8* pADPCMData = (ma_uint8*)SYSTEM_MALLOC(comp_size);
	ma_decoder decoder;

	if (pADPCMData) {
		memcpy(pADPCMData, data, comp_size);

		// Create a decoder
		ma_decoder_config config = ma_decoder_config_init(ma_format_s16, 1, 22050);
		if (ma_decoder_init_memory(pADPCMData, comp_size, &config, &decoder) == MA_SUCCESS) {
			// Decode the ADPCM data into PCM
			ma_uint8* pPCMData = (ma_uint8*)SYSTEM_MALLOC(uncomp_size);
			ma_uint64 frameCount;
			ma_result decoder_result = ma_decoder_read_pcm_frames(&decoder, pPCMData, uncomp_size / ma_get_bytes_per_frame(config.format, config.channels), &frameCount);

			if (decoder_result == MA_SUCCESS) {
#ifdef MA_AUDIO_SAMPLES
				// Now you can use the PCM data with MiniAudio
				ma_audio_buffer_config bufferConfig = ma_audio_buffer_config_init(
				        ma_format_s16,
				        1,
				        frameCount,
				        pPCMData,
				        NULL);
				bufferConfig.sampleRate = 22050;

				ma_result audio_buffer_alloc_result = ma_audio_buffer_alloc_and_init(&bufferConfig, &ma_sample_buffers[num]);
				if (audio_buffer_alloc_result == MA_SUCCESS) {
					result = true;
				}
#elif _WIN32
				XA_Buffers[num].pAudioData = (BYTE*)SYSTEM_MALLOC(uncomp_size - 32);
				if (XA_Buffers[num].pAudioData) {
					XA_SPS[num] = 22050;
					memcpy((void*)XA_Buffers[num].pAudioData, pPCMData, uncomp_size - 32);
					XA_Buffers[num].AudioBytes = uncomp_size - 32;

					result = true;
				}
#endif
			}
		} else {
			Log(1, "Failed to initialize decoder.");
		}
	}

	// Clean up
	if (pADPCMData)
		SYSTEM_FREE(pADPCMData);
	if (pPCMData)
		SYSTEM_FREE(pPCMData);

	ma_decoder_uninit(&decoder);

	return result;
}

void DXStopSample(int32_t channel) {
	if (channel >= 0 && channel < MAX_VOICES) {
#if defined(MA_AUDIO_SAMPLES) && defined(MA_AUDIO_ENGINE)
		ma_sound_stop(& ma_voices[channel]);
		ma_voice_active[channel] = -1;
		FxRelease(channel);
#elif _WIN32
		if (XA_Voices[channel]) {
			DXAttempt(XA_Voices[channel]->Stop(0, XAUDIO2_COMMIT_NOW));
			DXAttempt(XA_Voices[channel]->FlushSourceBuffers());

			XA_Voice_Active[channel] = -1;
		}
#endif
	}
}

bool DSIsChannelPlaying(int32_t channel) {
	if (channel >= 0 && channel < MAX_VOICES) {
#if defined(MA_AUDIO_SAMPLES) && defined(MA_AUDIO_ENGINE)
		return ma_voice_active[channel] >= 0;
#elif _WIN32
		XAUDIO2_VOICE_STATE state;

		if (XA_Voices[channel]) {
			XA_Voices[channel]->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);

			if (state.BuffersQueued)
				return 1;
		}
#endif
	}

	return false;
}

int32_t DSGetFreeChannel() {
	for (int32_t i = 0; i < MAX_VOICES; i++) {
		if (!DSIsChannelPlaying(i))
			return i;
	}

	return -1;
}

bool DSIsSamplePlaying(int32_t sample_id) {
#if defined(MA_AUDIO_SAMPLES) && defined(MA_AUDIO_ENGINE)
	for (int32_t i = 0; i < MAX_VOICES; i++) {
		// Indexed by VOICE, compared against the sample: this used to read
		// ma_voice_active[sample_id], which only ever matched when a sample
		// happened to play on the voice slot of its own number - so TRNG
		// condition 85 ("the <#>sound effect is playing") answered false
		// almost always. Movement At The Monastery gates its hanging-bowl
		// flyby on exactly that condition.
		if (ma_voice_active[i] == sample_id) {
			return true;
		}
	}
#elif _WIN32
	for (int32_t i = 0; i < MAX_VOICES; i++) {
		if (DSIsChannelPlaying(i)) {
			if (XA_Voice_Active[i] == sample_id) {
				return true;
			}
		}
	}
#endif

	return false;
}


#if defined(MA_AUDIO_SAMPLES) && defined(MA_AUDIO_ENGINE)
// Resets the voice active flag upon ending so that the channel can be reused.
void ma_sample_end_callback(void* pUserData, ma_sound* pSound) {
	*(int*)pUserData = -1;
}
#endif

int32_t DXStartSample(int32_t num, int32_t volume, int32_t pitch, int32_t pan, uint32_t flags) {
#if defined(MA_AUDIO_SAMPLES) && defined(MA_AUDIO_ENGINE)
	int32_t channel;

	channel = DSGetFreeChannel();

	if (channel < 0)
		return -1;

	if (!ma_sample_buffers[num])
		return -1;

	ma_sound_uninit(&ma_voices[channel]);
	// A one-shot that ran out left its wet voice behind (the exe drops it when
	// the channel is next found idle).
	FxRelease(channel);

	bool is_looping = flags & 0xff ? MA_TRUE : MA_FALSE;

	ma_audio_buffer_config bufferConfig = ma_audio_buffer_config_init(
	        ma_sample_buffers[num]->ref.format,
	        ma_sample_buffers[num]->ref.channels,
	        ma_sample_buffers[num]->ref.sizeInFrames,
	        ma_sample_buffers[num]->ref.pData,
	        NULL);
	bufferConfig.sampleRate = ma_sample_buffers[num]->ref.sampleRate;

	ma_result buffer_result = ma_audio_buffer_init(&bufferConfig, &ma_voice_buffers[channel]);
	if (buffer_result != MA_SUCCESS) {
		return -1;
	}

	ma_sound_config config = ma_sound_config_init_2(&ma_samples_engine);
	config.pDataSource = &ma_voice_buffers[channel];
	config.flags = MA_SOUND_FLAG_DECODE | MA_SOUND_FLAG_NO_SPATIALIZATION;
	config.pInitialAttachment = NULL;
	config.endCallback = &ma_sample_end_callback;
	config.pEndCallbackUserData = &ma_voice_active[channel];

	ma_result sound_init_result = ma_sound_init_ex(&ma_samples_engine, &config, &ma_voices[channel]);
	if (sound_init_result != MA_SUCCESS) {
		return -1;
	}

	DSChangeVolume(channel, volume);
	DSAdjustPitch(channel, pitch);
	DSAdjustPan(channel, pan);

	ma_sound_set_looping(&ma_voices[channel], is_looping ? MA_TRUE : MA_FALSE);
	ma_audio_buffer_seek_to_pcm_frame(ma_sample_buffers[num], 0);
	ma_sound_set_start_time_in_pcm_frames(&ma_voices[channel], 0);
	ma_sound_start(&ma_voices[channel]);
	ma_voice_active[channel] = num;
	FxStart(channel, num, volume, pitch, pan, is_looping);

	return channel;
#else
	IXAudio2SourceVoice* voice;
	XAUDIO2_BUFFER* buffer;
	int32_t channel;

	channel = DSGetFreeChannel();

	if (channel < 0)
		return -1;

	voice = XA_Voices[channel];
	if (voice) {
		current_voice_samples_per_second = XA_SPS[num];

		DSChangeVolume(channel, volume);
		DSAdjustPitch(channel, pitch);
		DSAdjustPan(channel, pan);
		buffer = &XA_Buffers[num];
		buffer->LoopCount = flags;
		DXAttempt(voice->SubmitSourceBuffer(buffer, 0));
		DXAttempt(voice->Start(0, XAUDIO2_COMMIT_NOW));
		return channel;
	}
	return -1;
#endif
}

int32_t CalcVolume(int32_t volume) {
	int32_t result;

	result = 8000 - int32_t(float(0x7FFF - volume) * 0.30518511F);

	if (result > 0)
		result = 0;
	else if (result < -10000)
		result = -10000;

	result -= (100 - (NGDemoMutesSfx() ? 0 : SFXVolume)) * 50;   // DEMF_MUTE_SFX (log 1236)

	if (result > 0)
		result = 0;

	if (result < -10000)
		result = -10000;

	return result;
}

void S_SoundStopAllSamples() {
	for (int32_t i = 0; i < MAX_VOICES; i++)
		DXStopSample(i);
}

void S_SoundStopSample(int32_t num) {
	DXStopSample(num);
}

int32_t S_SoundPlaySample(int32_t num, uint16_t volume, int32_t pitch, int16_t pan) {
	return DXStartSample(num, CalcVolume(volume), pitch, pan, 0);
}

int32_t S_SoundPlaySampleLooped(int32_t num, uint16_t volume, int32_t pitch, int16_t pan) {
#ifndef MA_AUDIO_SAMPLES
	return DXStartSample(num, CalcVolume(volume), pitch, pan, XAUDIO2_LOOP_INFINITE);
#else
	// This must cover every MA_AUDIO_SAMPLES platform ("#elif _WIN32" here
	// made non-Windows builds fall off the end: looped sounds never played
	// and the garbage return value indexed LaSlot out of bounds.
	return DXStartSample(num, CalcVolume(volume), pitch, pan, 0xff);
#endif
}

void DXFreeSounds() {
	S_SoundStopAllSamples();

#ifdef MA_AUDIO_SAMPLES
	for (int32_t i = 0; i < MAX_VOICES; i++)
		FxRelease(i);
	memset(fx_sample_eligible, 0, sizeof(fx_sample_eligible));

	for (int32_t i = 0; i < MAX_SAMPLE_BUFFERS; i++) {
		if (ma_sample_buffers[i]) {
			ma_audio_buffer_uninit_and_free(ma_sample_buffers[i]);
			ma_sample_buffers[i] = nullptr;
		}
	}
#elif _WIN32
	for (int32_t i = 0; i < MAX_SAMPLE_BUFFERS; i++) {
		if (XA_Buffers[i].pAudioData) {
			SYSTEM_FREE((void*)XA_Buffers[i].pAudioData);
			XA_Buffers[i].pAudioData = 0;
		}
	}
#endif
}

int32_t S_SoundSampleIsPlayingOnChannel(int32_t num) {
	if (sound_active && DSIsChannelPlaying(num))
		return 1;

	return 0;
}

void S_SoundSetPanAndVolume(int32_t num, int16_t pan, uint16_t volume) {
	if (sound_active) {
		DSChangeVolume(num, CalcVolume(volume));
		DSAdjustPan(num, pan);
#if defined(MA_AUDIO_SAMPLES) && defined(MA_AUDIO_ENGINE)
		if (num >= 0 && num < MAX_VOICES)
			FxUpdate(num, pan, CalcVolume(volume));
#endif
	}
}

void S_SoundSetPitch(int32_t num, int32_t pitch) {
	if (sound_active) {
#if defined(MA_AUDIO_SAMPLES) && defined(MA_AUDIO_ENGINE)
		// Stub 0x819580: the wet buffer's frequency follows.
		if (num >= 0 && num < MAX_VOICES && fx_voices[num].live && ma_voice_active[num] >= 0)
			FxSetPitch(&fx_voices[num], pitch);
#endif
		DSAdjustPitch(num, pitch);
	}
}

void S_SetReverbType(int32_t reverb) {
#ifdef MA_AUDIO_SAMPLES
	// Upstream's whole-mix reverb (XAudio2 builds only). tomb4.exe has no
	// reverb; a game that has FLEP's is served per voice, above (log 756).
	return;
#elif _WIN32
	if (App.SoundDisabled)
		return;

	if (tomb4.reverb == REVERB_OFF)
		reverb = 0;

	if (current_reverb != reverb) {
		if (reverb) {
			if (!current_reverb) {
				XAMaster->EnableEffect(0, XAUDIO2_COMMIT_NOW);
				XAMaster->SetVolume(2.0F, XAUDIO2_COMMIT_NOW);
			}

			XAMaster->SetEffectParameters(0, &reverb_type[reverb - 1], sizeof(XAUDIO2FX_REVERB_PARAMETERS), XAUDIO2_COMMIT_NOW);
		} else {
			XAMaster->DisableEffect(0, XAUDIO2_COMMIT_NOW);
			XAMaster->SetVolume(1.0F, XAUDIO2_COMMIT_NOW);
		}

		current_reverb = reverb;
	}
#endif
}

void S_SoundPauseSamples() {
#if defined(MA_AUDIO_SAMPLES) && defined(MA_AUDIO_ENGINE)
	for (int32_t i = 0; i < MAX_VOICES; i++) {
		if (ma_voice_active[i] >= 0) {
			ma_sound_stop(&ma_voices[i]);
			if (fx_voices[i].live && fx_voices[i].value)
				ma_sound_stop(&fx_voices[i].sound);
		}
	}
#endif
}

void S_SoundUnpauseSamples() {
#if defined(MA_AUDIO_SAMPLES) && defined(MA_AUDIO_ENGINE)
	for (int32_t i = 0; i < MAX_VOICES; i++) {
		if (ma_voice_active[i] >= 0) {
			// (starting a sound that has run out would replay it from the top)
			if (!ma_sound_at_end(&ma_voices[i]))
				ma_sound_start(&ma_voices[i]);
			if (fx_voices[i].live && fx_voices[i].value && !ma_sound_at_end(&fx_voices[i].sound))
				ma_sound_start(&fx_voices[i].sound);
		}
	}
#endif
}

void DXDSClose() {
#if defined(MA_AUDIO_SAMPLES) && defined(MA_AUDIO_ENGINE)
	Log(2, "DXDSClose");
	for (int32_t i = 0; i < MAX_VOICES; i++)
		FxRelease(i);
	ma_engine_uninit(&ma_samples_engine);
#elif _WIN32
	if (App.SoundDisabled)
		return;

	for (int32_t i = 0; i < MAX_VOICES; i++) {
		if (XA_Voices[i]) {
			XA_Voices[i]->DestroyVoice();
			XA_Voices[i] = 0;
		}
	}

	XAMaster->DestroyVoice();
	XAEffect->Release();
	App.dx.lpXA->Release();
#endif
}

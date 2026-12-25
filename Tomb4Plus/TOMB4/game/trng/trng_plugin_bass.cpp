// Plugin_BASS (log 1121; trng_plugin_bass.h). Read from the one build the games ship - 29,184 bytes, md5 abcb9d96..
// (Dark Secrets of Abydos, The Secret of the Sphinx, Legend of the Lion Prince, The Tale of Hatshepsut, Challenge of
// the High Priest); no source, no .trg. It calls bass.dll through TRNG's table of its functions ([Trng + 0x9eb94..]):
//
//   CB_INIT_PROGRAM      0x100010a0   memset(0x10046b70, 0, 0x101d): GLOBAL byte, LOCAL block, actions
//   CB_INIT_GAME         0x100010d0   the track table: for 0..999, the first file FindFirstFileA finds for
//                                     "audio\%03d_*.%s", then "audio\%03d.%s", each with ogg, mp3, wav -
//                                     "audio\" + its name, 260 bytes per track from 0x100073d0; and the music
//                                     volume of the moment (0x100073cc)
//   CB_INIT_LEVEL        0x10001240   every channel the LOCAL block calls active whose track has a file: its
//                                     volume and track taken, BASS_StreamCreateFile(.., BASS_STREAM_AUTOFREE), the
//                                     loop flag, BASS_ChannelSetPosition(the saved bytes), volume 0, BASS_ChannelPlay,
//                                     a 250 ms slide to music volume x its volume / 100
//   cbSaveMyData         0x10001390   each channel BASS calls playing: active 1, its track, its loop flag, its
//                                     position in bytes, its volume; any other: active 0, the rest left as it was.
//                                     Tokens: LOCAL {0x32, 2, 96 bytes}, the actions {3, 1, 0}, GLOBAL {3, 3, byte
//                                     + heap byte}, {0, 0}
//   cbLoadMyData         0x100015d0   GLOBAL: the byte; LOCAL: 0x60 bytes copied; actions: count x 32 bytes
//   cbInitLoadNewLevel   0x10001740   the LOCAL block 0, the actions none; each playing channel slides to -1 over
//                                     250 ms (silence, then BASS frees it); every channel's fields and handle 0
//   cbFlipEffectMine     0x100018b0   1-24 (map 0x10001b18): channel (n - 1) / 4; (n - 1) % 4 = 0 play once, 1 play
//                                     looped (the playing stream slides out over 250 ms; with a file for the track
//                                     Timer + 256 x Extra: volume 1, a new stream at volume 0, a 250 ms slide to
//                                     music volume / 100), 2 slide out, 3 volume = Timer / 100 and a 250 ms slide to
//                                     music volume x it / 100 (both only while it plays). TRET as the SDK template's.
//   0x10001000           a TRNG patch (type 0x12 at 0x47A61E): the options' music row ends in JMP ACMSetVolume,
//                                     now this - when the music volume has changed: ACMSetVolume, then every
//                                     playing channel set to music volume x its volume / 100 at once
//   Action, condition, customize, parameter and AssignSlot callbacks: the SDK template's.
//
// The LOCAL block (0x60 bytes from 0x10046b71): active[6] bytes, track[6] words, loop[6] bytes, position[6] u64
// (bytes), volume[6] floats. The GLOBAL byte (0x10046b70): no code but the load and CB_INIT_PROGRAM touches it.
// BASS's position for a stream made without BASS_SAMPLE_FLOAT counts 16-bit samples: frames x channels x 2.
//
// Not followed: a track number of 1000 or more (or a negative one, from a save) reads past the DLL's table - here
// it has no file. TRNG pauses all of bass.dll only when the game thread is suspended (the window loses its focus,
// Patch_6E / 6F); on Windows these channels play on under the inventory and the pause menu. The port holds them in the
// inventory with its own music (S_PauseAudio - the port's decision, deliberate-deviations.md "Music and sound").
//
// T4P_DEBUG_PLUGIN_BASS=1 prints each flipeffect, stream, chunk written and read.

#include "../../tomb4/pch.h"
#include "../../specific/audio.h"   // S_MusicVolumeNow
#include "trng_plugin_bass.h"
#include "trng.h"
#include "trng_cinv_savedata.h"   // NGTrngPluginNumber, NGPluginReadDll / NGPluginDllHas, the token helpers
#include "trng_script_parser.h"
#include "../../specific/LoadSave.h"
#include "../../specific/platform.h"
#include "../../specific/plugin_bass_audio.h"

#include <algorithm>
#include <filesystem>
#include <string>
#include <strings.h>
#include <vector>

#define PLUGIN_BASS_DLL "Plugin_BASS.dll"

namespace {

constexpr int32_t PB_CHANNELS = 6;
constexpr int32_t PB_TRACKS = 1000;
constexpr int32_t PB_LOCAL_BYTES = 0x60;
constexpr uint32_t PB_SLIDE_MS = 250;

// The LOCAL block, byte for byte as the plugin keeps it.
constexpr int32_t PB_ACTIVE = 0x00;    // 6 bytes
constexpr int32_t PB_TRACK = 0x06;     // 6 words
constexpr int32_t PB_LOOP = 0x12;      // 6 bytes
constexpr int32_t PB_POSITION = 0x18;  // 6 x u64
constexpr int32_t PB_VOLUME = 0x48;    // 6 floats

int32_t pb_known = -1;
uint8_t pb_local[PB_LOCAL_BYTES] = {};
uint8_t pb_global = 0;                       // 0x10046b70
uint32_t pb_handle[PB_CHANNELS] = {};        // 0x10007358
int16_t pb_cur_track[PB_CHANNELS] = {};      // 0x100073c0
float pb_cur_volume[PB_CHANNELS] = {};       // 0x10047b90
int32_t pb_last_music_volume = -1;           // 0x100073cc
std::vector<std::string> pb_paths;           // 0x100073d0: "" = no file

bool PbDebug() {
	return T4P_GETENV("T4P_DEBUG_PLUGIN_BASS") != NULL;
}

uint16_t PbTrack(int32_t ch) {
	return (uint16_t)(pb_local[PB_TRACK + 2 * ch] | (pb_local[PB_TRACK + 2 * ch + 1] << 8));
}

uint64_t PbPosition(int32_t ch) {
	uint64_t v = 0;
	for (int32_t i = 7; i >= 0; i--) {
		v = (v << 8) | pb_local[PB_POSITION + 8 * ch + i];
	}
	return v;
}

float PbVolume(int32_t ch) {
	float f;
	memcpy(&f, pb_local + PB_VOLUME + 4 * ch, 4);
	return f;
}

void PbSetTrack(int32_t ch, uint16_t t) {
	pb_local[PB_TRACK + 2 * ch] = (uint8_t)t;
	pb_local[PB_TRACK + 2 * ch + 1] = (uint8_t)(t >> 8);
}

void PbSetPosition(int32_t ch, uint64_t v) {
	for (int32_t i = 0; i < 8; i++) {
		pb_local[PB_POSITION + 8 * ch + i] = (uint8_t)(v >> (8 * i));
	}
}

void PbSetVolume(int32_t ch, float f) {
	memcpy(pb_local + PB_VOLUME + 4 * ch, &f, 4);
}

// The file of a track, or "" (no file, or a number outside the table).
const std::string &PbPath(int32_t track) {
	static const std::string none;
	return track >= 0 && track < (int32_t)pb_paths.size() ? pb_paths[track] : none;
}

// FindFirstFileA on NTFS: the first name in the folder's (case-blind) order that the pattern matches.
std::string PbFindFirst(const std::vector<std::string> &names, const char *prefix, const char *ext, bool any_middle) {
	const size_t np = strlen(prefix), ne = strlen(ext);
	std::string best;
	for (const std::string &n : names) {
		if (n.size() < np + ne + 1 || strncasecmp(n.c_str(), prefix, np) != 0 || n[n.size() - ne - 1] != '.' ||
		    strcasecmp(n.c_str() + n.size() - ne, ext) != 0) {
			continue;
		}
		if (!any_middle && n.size() != np + ne + 1) {
			continue;
		}
		if (best.empty() || strcasecmp(n.c_str(), best.c_str()) < 0) {
			best = n;
		}
	}
	return best;
}

// CB_INIT_GAME (0x100010d0).
int32_t PbScanTracks() {
	pb_paths.assign(PB_TRACKS, std::string());
	std::vector<std::string> names;
	const std::string dir = working_dir_path + "audio";
	std::error_code ec;
	for (const auto &e : std::filesystem::directory_iterator(dir, ec)) {
		if (!e.is_directory(ec)) {
			names.push_back(e.path().filename().string());
		}
	}
	static const char *const exts[] = {"ogg", "mp3", "wav"};
	int32_t found = 0;
	for (int32_t i = 0; i < PB_TRACKS; i++) {
		char num[8];
		snprintf(num, sizeof(num), "%03d", i);
		std::string name;
		for (int32_t pattern = 0; pattern < 2 && name.empty(); pattern++) {
			const std::string prefix = pattern == 0 ? std::string(num) + "_" : std::string(num);
			for (const char *ext : exts) {
				name = PbFindFirst(names, prefix.c_str(), ext, pattern == 0);
				if (!name.empty()) {
					break;
				}
			}
		}
		if (!name.empty()) {
			pb_paths[i] = dir + PATH_SEPARATOR + name;
			found++;
		}
	}
	pb_last_music_volume = S_MusicVolumeNow();
	return found;
}

void PbStart(int32_t ch, const std::string &path, bool loop, bool restore, uint64_t position) {
	const uint32_t h = S_PluginBassCreate(path.c_str());
	pb_handle[ch] = h;
	if (loop) {
		S_PluginBassSetLooping(h);
	}
	bool placed = true;
	if (restore) {
		placed = S_PluginBassSetPosition(h, position);
	}
	S_PluginBassSetVolume(h, 0.0f);
	S_PluginBassPlay(h);
	const float target = restore ? (float)S_MusicVolumeNow() * pb_cur_volume[ch] / 100.0f : (float)S_MusicVolumeNow() / 100.0f;
	S_PluginBassSlideVolume(h, target, PB_SLIDE_MS);
	if (!h) {
		NGLog(NG_LOG_TYPE_ERROR, "Plugin_BASS: channel %d - %s could not be opened", ch, path.c_str());
	}
	if (PbDebug()) {
		fprintf(stderr, "PLUGIN_BASS: channel %d %s track %d '%s'%s%s, volume %.2f -> slide to %.3f (stream %u)%s\n", ch,
		        restore ? "restarts" : "plays", (int32_t)pb_cur_track[ch], path.c_str(), loop ? " looped" : " once",
		        restore ? (placed ? " at its saved position" : " - its saved position is past the end: from the start") : "",
		        pb_cur_volume[ch], target, h, restore ? (" from byte " + std::to_string(position)).c_str() : "");
		fflush(stderr);
	}
}

void PbDebugWords(const char *what, const uint16_t *words, int32_t count, bool hub_block) {
	fprintf(stderr, "PLUGIN_BASS: chunk %s, plugin %u%s, %d words:", what, (uint32_t)words[0], hub_block ? " (hub block)" : "",
	        count);
	for (int32_t i = 1; i < count; i++) {
		fprintf(stderr, " %04x", (uint32_t)words[i]);
	}
	fprintf(stderr, "\n");
	fflush(stderr);
}

} // namespace

bool NGIsPluginBassName(const char *plugin_string) {
	return plugin_string && (!strcasecmp(plugin_string, "Plugin_BASS") || !strcasecmp(plugin_string, "Plugin_BASS.dll"));
}

int32_t NGPluginBassNumber() {
	return NGTrngPluginNumber(PLUGIN_BASS_DLL);
}

bool NGPluginBassPresent() {
	if (pb_known >= 0) {
		return pb_known > 0;
	}
	pb_known = 0;
	if (!ng_script_is_trng || NGPluginBassNumber() <= 0) {
		return false;
	}
	// cbSaveMyData's LOCAL token: push 60h; lea ecx,[esi+6]; push <LOCAL>; push ecx; mov dword [esi+2],00020032h.
	static const int16_t local_token[] = {0x6A, 0x60, 0x8D, 0x4E, 0x06, 0x68, -1, -1, -1, -1, 0x51, 0xC7, 0x46, 0x02, 0x32, 0x00, 0x02, 0x00};
	// Its loop flag: (BASS_ChannelFlags(h, 0, 0) >> 2) & 1 into loop[ch].
	static const int16_t save_loop[] = {0xC1, 0xE8, 0x02, 0x24, 0x01, 0x6A, 0x00, 0x88, 0x86, -1, -1, -1, -1};
	// cbLoadMyData's LOCAL: 18h dwords.
	static const int16_t load_local[] = {0xB9, 0x18, 0x00, 0x00, 0x00, 0x8B, 0xF0, 0xBF, -1, -1, -1, -1, 0xF3, 0xA5};
	// cbInitLoadNewLevel: memset(LOCAL, 0, 60h).
	static const int16_t level_start[] = {0x6A, 0x60, 0x33, 0xDB, 0x53, 0x68, -1, -1, -1, -1, 0xE8};
	// CB_INIT_LEVEL's stream: push 40000h (BASS_STREAM_AUTOFREE); push 0; fstp [volume]; push 0 x 3.
	static const int16_t init_level[] = {0x68, 0x00, 0x00, 0x04, 0x00, 0x6A, 0x00, 0xD9, 0x1C, 0xB5, -1, -1, -1, -1, 0x6A, 0x00, 0x6A, 0x00, 0x6A, 0x00};
	// cbFlipEffectMine: channel (n - 1) / 4; cmp ebx,17h; ja; movzx eax,byte [ebx+map]; jmp [eax*4+table] - and the map.
	static const int16_t flip_dispatch[] = {0x8B, 0xC3, 0x99, 0x83, 0xE2, 0x03, 0x8D, 0x34, 0x02, 0xC1, 0xFE, 0x02, 0x83, 0xFB, 0x17,
	                                        0x0F, 0x87, -1,   -1,   -1,   -1,   0x0F, 0xB6, 0x83, -1,   -1,   -1,   -1,   0xFF, 0x24, 0x85};
	static const int16_t flip_map[] = {0, 0, 1, 2, 0, 0, 1, 2, 0, 0, 1, 2, 0, 0, 1, 2, 0, 0, 1, 2, 0, 0, 1, 2};
	// The volume flipeffect: movzx eax,di (Timer); push 250; fild; fld qword [100.0].
	static const int16_t flip_volume[] = {0x0F, 0xB7, 0xC7, 0x89, 0x45, 0x08, 0xA1, -1, -1, -1, -1, 0x68, 0xFA, 0x00, 0x00, 0x00, 0xDB, 0x45, 0x08, 0xDD, 0x05};
	// The patch: [ebp-4] = 47A61Eh, [ebp-8] = the routine, [ebp-10h] = type 12h.
	static const int16_t patch[] = {0xC7, 0x45, 0xFC, 0x1E, 0xA6, 0x47, 0x00, 0xC7, 0x45, 0xF4, 0x00, 0x00, 0x00, 0x00,
	                                0xC7, 0x45, 0xF8, -1,   -1,   -1,   -1,   0xC7, 0x45, 0xF0, 0x12, 0x00, 0x00, 0x00};
	// The track names.
	static const int16_t name_a[] = {'a', 'u', 'd', 'i', 'o', '\\', '%', '0', '3', 'd', '_', '*', '.', '%', 's', 0};
	static const int16_t name_b[] = {'a', 'u', 'd', 'i', 'o', '\\', '%', '0', '3', 'd', '.', '%', 's', 0};
	struct Piece { const int16_t *pat; size_t n; };
	const Piece pieces[] = {{local_token, sizeof(local_token) / 2}, {save_loop, sizeof(save_loop) / 2},
	                        {load_local, sizeof(load_local) / 2},   {level_start, sizeof(level_start) / 2},
	                        {init_level, sizeof(init_level) / 2},   {flip_dispatch, sizeof(flip_dispatch) / 2},
	                        {flip_map, sizeof(flip_map) / 2},       {flip_volume, sizeof(flip_volume) / 2},
	                        {patch, sizeof(patch) / 2},             {name_a, sizeof(name_a) / 2},
	                        {name_b, sizeof(name_b) / 2}};
	std::vector<uint8_t> dll;
	bool known = NGPluginReadDll(PLUGIN_BASS_DLL, dll) && dll.size() == 29184;
	for (const Piece &p : pieces) {
		known = known && NGPluginDllHas(dll, p.pat, p.n);
	}
	if (!known) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
		      "Plugin_BASS: Plugin_BASS.dll is a build the port has not read - its six channels, flipeffects 1-24 and chunk 0x8046 "
		      "are left out");
		return false;
	}
	pb_known = 1;
	const int32_t tracks = PbScanTracks();
	NGLog(NG_LOG_TYPE_PRINT,
	      "Plugin_BASS: its six channels and flipeffects 1-24 (%d tracks under audio/); savegame data in TRNG's chunk 0x8046 as "
	      "plugin %d (what each channel plays)",
	      tracks, NGPluginBassNumber());
	return true;
}

void NGPluginBassLevelStart() {
	if (!NGPluginBassPresent()) {
		return;
	}
	memset(pb_local, 0, sizeof(pb_local));
	for (int32_t ch = 0; ch < PB_CHANNELS; ch++) {
		if (S_PluginBassIsPlaying(pb_handle[ch])) {
			S_PluginBassSlideVolume(pb_handle[ch], -1.0f, PB_SLIDE_MS);
			if (PbDebug()) {
				fprintf(stderr, "PLUGIN_BASS: level start - channel %d (track %d) fades out\n", ch, (int32_t)pb_cur_track[ch]);
				fflush(stderr);
			}
		}
		pb_cur_volume[ch] = 0.0f;
		pb_cur_track[ch] = 0;
		pb_handle[ch] = 0;
	}
}

void NGPluginBassInitLevel() {
	if (!NGPluginBassPresent()) {
		return;
	}
	for (int32_t ch = 0; ch < PB_CHANNELS; ch++) {
		if (!pb_local[PB_ACTIVE + ch]) {
			continue;
		}
		const int16_t track = (int16_t)PbTrack(ch);   // movsx
		const std::string &path = PbPath(track);
		if (path.empty()) {
			NGLog(NG_LOG_TYPE_PRINT, "Plugin_BASS: channel %d was playing track %d - no file for it under audio/, not restarted", ch,
			      (int32_t)track);
			continue;
		}
		pb_cur_volume[ch] = PbVolume(ch);
		pb_cur_track[ch] = track;
		PbStart(ch, path, pb_local[PB_LOOP + ch] != 0, true, PbPosition(ch));
	}
}

bool NGPluginBassFlipEffect(int32_t flip_number, int32_t timer, int32_t extra) {
	if (!NGPluginBassPresent()) {
		return false;
	}
	if (flip_number < 1 || flip_number > 24) {
		NGLog(NG_LOG_TYPE_ERROR, "Plugin_BASS: flipeffect %d has not been handled in cbFlipEffectMine() (it has 1-24)", flip_number);
		return false;
	}
	const int32_t ch = (flip_number - 1) / 4;
	const int32_t kind = (flip_number - 1) % 4;
	uint32_t &h = pb_handle[ch];
	if (PbDebug()) {
		fprintf(stderr, "PLUGIN_BASS: flipeffect %d (channel %d, %s), Timer %d, Extra %d; the channel %s\n", flip_number, ch,
		        kind == 0 ? "play once" : kind == 1 ? "play looped" : kind == 2 ? "fade out" : "volume", timer, extra,
		        S_PluginBassIsPlaying(h) ? "plays" : "is silent");
		fflush(stderr);
	}
	switch (kind) {
	case 0:
	case 1: {
		if (S_PluginBassIsPlaying(h)) {
			S_PluginBassSlideVolume(h, -1.0f, PB_SLIDE_MS);
		}
		const int32_t track = ((extra << 8) | timer) & 0xffff;
		const std::string &path = PbPath(track);
		if (path.empty()) {
			NGLog(NG_LOG_TYPE_PRINT, "Plugin_BASS: flipeffect %d - no file for track %d under audio/ (audio/%03d_*.ogg|mp3|wav or "
			      "audio/%03d.ogg|mp3|wav)", flip_number, track, track, track);
			break;
		}
		pb_cur_volume[ch] = 1.0f;
		pb_cur_track[ch] = (int16_t)track;
		PbStart(ch, path, kind == 1, false, 0);
		break;
	}
	case 2:
		if (S_PluginBassIsPlaying(h)) {
			S_PluginBassSlideVolume(h, -1.0f, PB_SLIDE_MS);
		}
		break;
	default:
		if (S_PluginBassIsPlaying(h)) {
			pb_cur_volume[ch] = (float)(timer & 0xffff) / 100.0f;
			S_PluginBassSlideVolume(h, pb_cur_volume[ch] * (float)S_MusicVolumeNow() / 100.0f, PB_SLIDE_MS);
		}
		break;
	}
	return true;
}

void NGPluginBassOptionsVolume() {
	if (pb_known <= 0 || pb_last_music_volume == S_MusicVolumeNow()) {
		return;
	}
	// ACMSetVolume has been called by the caller (LoadSave.cpp), as the exe's own row does.
	for (int32_t ch = 0; ch < PB_CHANNELS; ch++) {
		if (S_PluginBassIsPlaying(pb_handle[ch])) {
			S_PluginBassSetVolume(pb_handle[ch], pb_cur_volume[ch] * (float)S_MusicVolumeNow() / 100.0f);
		}
	}
	pb_last_music_volume = S_MusicVolumeNow();
}

bool NGPluginBassDataWritable() {
	return NGPluginBassPresent();
}

int32_t NGPluginBassDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global) {
	if (!NGPluginBassPresent()) {
		return 0;
	}
	// What plays now (cbSaveMyData's first loop - before the flags are looked at).
	for (int32_t ch = 0; ch < PB_CHANNELS; ch++) {
		const uint32_t h = pb_handle[ch];
		if (S_PluginBassIsPlaying(h)) {
			pb_local[PB_ACTIVE + ch] = 1;
			PbSetTrack(ch, (uint16_t)pb_cur_track[ch]);
			pb_local[PB_LOOP + ch] = S_PluginBassLooping(h) ? 1 : 0;
			PbSetPosition(ch, S_PluginBassPosition(h));
			PbSetVolume(ch, pb_cur_volume[ch]);
		} else {
			pb_local[PB_ACTIVE + ch] = 0;
		}
	}
	std::vector<uint16_t> w;
	w.push_back((uint16_t)NGPluginBassNumber());
	if (with_local) {
		w.push_back(2 + PB_LOCAL_BYTES / 2);
		w.push_back(2);
		for (int32_t i = 0; i < PB_LOCAL_BYTES; i += 2) {
			w.push_back((uint16_t)(pb_local[i] | (pb_local[i + 1] << 8)));
		}
		w.push_back(3); // the progressive actions: none (the plugin makes none)
		w.push_back(1);
		w.push_back(0);
	}
	if (with_global) {
		w.push_back(3);
		w.push_back(3);
		w.push_back(pb_global); // and 0 for the heap's byte
	}
	w.push_back(0); // AddTokenFinalSequence
	w.push_back(0);
	if ((int32_t)w.size() > max_words) {
		return 0;
	}
	memcpy(out, w.data(), w.size() * sizeof(uint16_t));
	if (PbDebug()) {
		PbDebugWords(with_local ? (with_global ? "written (LOCAL GLOBAL)" : "written (LOCAL)") : "written (GLOBAL)", w.data(),
		             (int32_t)w.size(), false);
	}
	return (int32_t)w.size();
}

bool NGReadPluginBassData(const uint16_t *words, int32_t count, bool hub_block) {
	if (!NGPluginBassPresent() || count < 1 || words[0] != (uint16_t)NGPluginBassNumber()) {
		return false;   // TRNG hands a chunk to a plugin by its number alone
	}
	std::vector<NGPluginTokenRef> toks;
	if (!NGPluginParseTokens(words, count, toks)) {
		return false;
	}
	const NGPluginTokenRef *local = nullptr;
	int32_t global = -1;
	for (const NGPluginTokenRef &t : toks) {
		switch (t.tag) {
		case 2:
			if (t.bytes != PB_LOCAL_BYTES) {
				return false;   // the plugin copies 0x60 bytes whatever the token holds
			}
			local = &t;
			break;
		case 1:
			if (t.bytes != 2 || t.data[0] != 0) {
				return false;   // the plugin never makes a progressive action
			}
			break;
		case 3:
			if (t.bytes < 1 || t.bytes > 2) {
				return false;
			}
			global = t.data[0] & 0xff;
			break;
		default:
			return false;
		}
	}
	if (!local && global < 0) {
		return false;
	}
	if (PbDebug()) {
		PbDebugWords("read", words, count, hub_block);
	}
	if (global >= 0) {
		pb_global = (uint8_t)global;
	}
	if (local) {
		memcpy(pb_local, local->data, PB_LOCAL_BYTES);
		for (int32_t ch = 0; ch < PB_CHANNELS; ch++) {
			if (pb_local[PB_ACTIVE + ch]) {
				NGLog(NG_LOG_TYPE_PRINT,
				      "Plugin_BASS: chunk 0x8046%s - channel %d was playing track %d%s from byte %llu at volume %.2f; it starts "
				      "again with the level",
				      hub_block ? " (hub block)" : "", ch, (int32_t)(int16_t)PbTrack(ch), pb_local[PB_LOOP + ch] ? " looped" : " once",
				      (unsigned long long)PbPosition(ch), (double)PbVolume(ch));
			}
		}
	}
	NGLog(NG_LOG_TYPE_PRINT, "Plugin_BASS: its data read from chunk 0x8046%s, plugin %u (%s)", hub_block ? " (hub block)" : "",
	      (uint32_t)words[0], local ? (global >= 0 ? "LOCAL and GLOBAL" : "LOCAL") : "GLOBAL");
	return true;
}

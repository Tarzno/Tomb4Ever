#include "../../tomb4/pch.h"
#include "trng_demo.h"

#include <algorithm>
#include <string>
#include <vector>

#include "../camera.h"
#include "../control.h"
#include "../gameflow.h"
#include "../items.h"
#include "../lara.h"
#include "../larafire.h"
#include "../newinv.h"
#include "../objects.h"
#include "../savegame.h"
#include "../spotcam.h"
#include "../text.h"
#include "../tomb4fx.h"
#include "../../specific/audio.h"
#include "../../specific/dxsound.h"
#include "../../specific/file.h"
#include "../../specific/function_stubs.h"
#include "../../specific/function_table.h"
#include "../../specific/input.h"
#include "../../tomb4/tomb4plus/t4plus_objects.h"
#include "trng.h"
#include "trng_extra_state.h"
#include "trng_flipeffect.h"
#include "trng_progressive_action.h"
#include "trng_script_parser.h"
#include "trng_speech.h"
#include "trng_triggergroup.h"

// See trng_demo.h for the sources. The names in capitals are the SDK's.

namespace {

enum DemoFlags {
	DEMF_PLAY_LEVEL_SEQUENCE = 0x0001,   // the next recording too, while it is one of the same level
	DEMF_PLAY_ALL_SEQUENCE = 0x0002,     // the next one, whatever its level
	DEMF_QUIT_WITH_ESCAPE = 0x0004,
	DEMF_CROSS_FADE = 0x0008,
	DEMF_RANDOM = 0x0010,                // the title's recordings in a random order
	DEMF_PLAY_ON_KEY = 0x0020,           // title: key 1..9, 0 for ten = a recording of that level
	DEMF_PERFORM_AT_START = 0x0040,
	DEMF_CINEMA_SCREEN = 0x0100,
	DEMF_MUTE_TRACK = 0x0200,
	DEMF_MUTE_SFX = 0x0400,
};

#define NG_FRAMES_A_SECOND 30

struct DemoScript {
	bool present = false;
	uint16_t flags = 0;
	int16_t info_text = -1;      // the title's
	int16_t legend = -1;         // while a demo plays
	int16_t waiting_time = -1;   // seconds
	std::vector<uint16_t> ids;
};

DemoScript scripts[MAX_NG_LEVELS];

// TRNG's StrDemo: pDemoTitle and pDemoLevel. The title's lives as long as the program (its
// record is read once), the level's as long as the level.
struct Demo {
	DemoScript script;
	std::vector<int32_t> played;     // how often each recording has been shown
	int32_t last_id = -1;
	bool in_progress = false;        // TestDemoInProgress
	bool load_and_play = false;      // TestLoadAndPlay: leave for the recording's level
	bool back_to_title = false;      // TestTornaATitle
	const NG_ORGANIZER *organizer = nullptr;
	bool loaded = false;             // the title's record has been taken over
	bool waiting = false;            // last_input is set
	int32_t last_input = 0;          // GnFrameCounter
};

Demo title_demo;
Demo level_demo;
bool title_start_done = false;       // TestDemoIntroDone: DEMF_PERFORM_AT_START, once a session

// The file: the status and the version, Lara's state (StrSalvaDatiLara, 0x89d bytes), the frame
// it stood at when it was saved, the number of frames, and the words. Offsets from the DLL
// (loader 0x100473bc, state 0x100803b6 ff.).
#define PAK_LEVEL 0x78
#define PAK_FRAMES 0x8a5
#define PAK_HEADER 0x8a9

struct Recording {
	int32_t number = -1;
	uint8_t state[PAK_HEADER] = {};
	std::vector<uint32_t> words;
	int32_t frame = 0;               // IndexFrame
	bool playing = false;            // Status
	bool started = false;            // the state of frame 0 is in
	uint32_t serial = 0;             // a new one was loaded
	int32_t organizer_frame = -1;    // the frame the organizer has seen
};

Recording recording;

bool mute_sfx = false;
bool mute_music = false;
bool leave_cycle = false;
bool owns_keyboard = false;
bool swallow_escape = false;
uint16_t digit_keys = 0;             // the recording's number keys of this frame, bit = DIK code
std::vector<int32_t> missing_logged;

bool Trace() {
	static const bool on = T4P_GETENV("T4P_DEBUG_DEMO") != nullptr;
	return on;
}

#define TRACE(...) do { if (Trace()) { fprintf(stderr, "DEMO: gc=%u ", (uint32_t)GlobalCounter); \
	fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); fflush(stderr); } } while (0)

int16_t S16(int32_t at) {
	return (int16_t)(recording.state[at] | (recording.state[at + 1] << 8));
}

int32_t S32(int32_t at) {
	return (int32_t)((uint32_t)recording.state[at] | ((uint32_t)recording.state[at + 1] << 8) |
	                 ((uint32_t)recording.state[at + 2] << 16) | ((uint32_t)recording.state[at + 3] << 24));
}

int32_t RecordedLevel() {
	return recording.state[PAK_LEVEL];
}

// The demo that has the controls.
Demo &Current() {
	return title_demo.in_progress ? title_demo : level_demo;
}

// CaricaDemo, 0x100473bc. A file that cannot be used leaves the recording in memory as it is.
bool ReadRecordingFile(int32_t number, std::vector<uint8_t> *out) {
	char name[64];
	snprintf(name, sizeof(name), "data/demo%d.pak", number);

	// T4P_DEBUG_DEMO_DIR=<folder>: the recordings from there, not from the game.
	if (const char *dir = T4P_GETENV("T4P_DEBUG_DEMO_DIR")) {
		const std::string path = std::string(dir) + "/demo" + std::to_string(number) + ".pak";
		FILE *f = fopen(path.c_str(), "rb");
		if (!f)
			return false;
		uint8_t block[4096];
		size_t got;
		while ((got = fread(block, 1, sizeof(block), f)) > 0)
			out->insert(out->end(), block, block + got);
		fclose(f);
		return true;
	}

	if (!T4PFileExists(name))
		return false;
	char *data = nullptr;
	const size_t size = T4PLoadFileAtRelativePath(name, &data);
	if (!size || !data)
		return false;
	out->assign((const uint8_t *)data, (const uint8_t *)data + size);
	SYSTEM_FREE(data);
	return true;
}

bool LoadRecording(int32_t number) {
	std::vector<uint8_t> data;
	const bool read = ReadRecordingFile(number, &data);
	if (!read || data.size() < PAK_HEADER) {
		// Named once: the title asks again and again.
		if (std::find(missing_logged.begin(), missing_logged.end(), number) == missing_logged.end()) {
			missing_logged.push_back(number);
			NGLog(NG_LOG_TYPE_ERROR, "Demo: data/demo%d.pak %s", number,
			      read ? "is too short to be a recording" : "cannot be read - the script names it, the game does not ship it");
		}
		return false;
	}

	recording.number = number;
	memcpy(recording.state, data.data(), PAK_HEADER);
	const size_t in_file = (data.size() - PAK_HEADER) / sizeof(uint32_t);
	int32_t frames = S32(PAK_FRAMES);
	if (frames < 0 || frames > NG_MAX_DEMO_FRAMES || (size_t)frames > in_file) {
		NGLog(NG_LOG_TYPE_ERROR, "Demo: data/demo%d.pak says %d frames and holds %u", number, frames, (uint32_t)in_file);
		frames = (int32_t)std::min<size_t>(in_file, NG_MAX_DEMO_FRAMES);
	}
	recording.words.resize((size_t)frames);
	for (int32_t i = 0; i < frames; i++) {
		const uint8_t *p = &data[PAK_HEADER + (size_t)i * 4];
		recording.words[i] = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
	}
	recording.frame = 0;
	recording.playing = false;
	recording.started = false;
	recording.organizer_frame = -1;
	recording.serial++;
	TRACE("demo%d.pak: version %d, level %d, %d frames, Lara (%d,%d,%d) room %d", number, (int32_t)S16(2), RecordedLevel(),
	      frames, S32(0x1e), S32(0x22), S32(0x26), (int32_t)S16(0x12));
	return true;
}

void Play() {
	recording.playing = true;
	recording.started = false;
	recording.frame = 0;
	recording.organizer_frame = -1;
}

void SetMute(bool sfx, bool music) {
	// TRNG sets the player's own two volumes to 0 and back, and can lose them on the way (trng_demo.h).
	const bool changed = music != mute_music;
	mute_sfx = sfx;
	mute_music = music;
	if (changed)
		ACMSetVolume();
}

void StopTracks() {
	S_CDStopExt(0);
	S_CDStopExt(1);
}

void FadeIn() {
	ScreenFading = 0;
	SetScreenFadeIn(16);
}

// GestioneDemoOrganizer, 0x1007f8de. The script's times are frames of the demo here, as they
// stand - not seconds, not added up (the parser keeps them so). Each frame once: a group with
// flipeffect 380 in it runs twice there, the end asking for the same frame again.
void RunOrganizer(const Demo &demo) {
	const NG_ORGANIZER *organizer = demo.organizer;
	if (!organizer || recording.frame == recording.organizer_frame)
		return;
	const int32_t frame = recording.frame;
	recording.organizer_frame = frame;
	for (uint32_t i = 0; i < organizer->appointment_count; i++) {
		if (organizer->appointments[i].time == frame) {
			TRACE("organizer: frame %d, TriggerGroup %d", frame, (int32_t)organizer->appointments[i].trigger_group);
			NGTriggerGroupFunction((uint16_t)organizer->appointments[i].trigger_group, TRIGGER_GROUP_EXECUTION_MULTIPLE);
		}
		if (organizer->appointments[i].time > frame)
			break;
	}
}

// The start of GestioneDemoInProgress, 0x1007fa29.
void StartEffects(Demo &demo) {
	demo.organizer = nullptr;
	NG_LEVEL_RECORD_DATA *records = ng_levels[gfCurrentLevel].records;
	for (int32_t i = 0; records && i < (int32_t)records->organizer_count; i++) {
		const NG_ORGANIZER &o = records->organizer_table[i].record;
		if ((o.flags & NG_FO_DEMO_ORGANIZER) && (uint16_t)o.parameters == recording.number) {
			demo.organizer = &o;
			break;
		}
	}

	const uint16_t flags = demo.script.flags;
	if (flags & DEMF_MUTE_SFX)
		S_SoundStopAllSamples();
	if (flags & DEMF_MUTE_TRACK)
		StopTracks();
	SetMute((flags & DEMF_MUTE_SFX) != 0, (flags & DEMF_MUTE_TRACK) != 0);
	if (flags & DEMF_CROSS_FADE)
		FadeIn();
	if (flags & DEMF_CINEMA_SCREEN)
		camera_set_cinema_effect_type_for_seconds(2, 0);
}

int16_t *MeshOfRecording(int32_t index) {
	// The file has the distance of each mesh from Lara's first one in the original's memory;
	// savegame.cpp's table knows where the original had each.
	const int32_t first = objects[T4PlusGetLaraSlotID()].mesh_index;
	int16_t *const own = meshes[first + index * 2];
	const uint32_t base = (uint32_t)((uint8_t *)meshes[first] - (uint8_t *)mesh_base);
	uint32_t first_x32 = 0;
	bool found = false;
	for (size_t j = 0; j < mesh_mapping_table_count && !found; j++) {
		if (mesh_mapping_table[j].mesh_native_ptr == base) {
			first_x32 = mesh_mapping_table[j].mesh_x32_ptr;
			found = true;
		}
	}
	if (!found)
		return own;
	const uint32_t wanted = first_x32 + (uint32_t)S32(0x38 + index * 4);
	for (size_t j = 0; j < mesh_mapping_table_count; j++) {
		if (mesh_mapping_table[j].mesh_x32_ptr == wanted)
			return (int16_t *)((uint8_t *)mesh_base + mesh_mapping_table[j].mesh_native_ptr);
	}
	TRACE("Lara's mesh %d: offset %d is no mesh of this level - her own", index, S32(0x38 + index * 4));
	return own;
}

// The gun in her hands that is an item of its own (shotgun, grenade launcher, crossbow): the file has
// the number that item had in the recorded game. Here it is drawn anew, unless she holds it already.
void RestoreWeaponItem() {
	int16_t gun_status = S16(0x89), gun_type = S16(0x8b);
	if (gun_status < LG_NO_ARMS || gun_status > LG_FLARE || gun_type < WEAPON_NONE || gun_type > WEAPON_TORCH ||
	    (gun_type != WEAPON_NONE && !objects[WeaponObject(gun_type)].loaded)) {
		TRACE("gun %d, status %d: not in this level", (int32_t)gun_type, (int32_t)gun_status);
		gun_status = LG_NO_ARMS;
		gun_type = WEAPON_NONE;
	}
	const bool own_item = S16(0x95) != NO_ITEM && gun_type != WEAPON_NONE;
	const bool same = own_item && lara.weapon_item != NO_ITEM && lara.gun_type == gun_type;

	if (!same && lara.weapon_item != NO_ITEM) {
		KillItem(lara.weapon_item);
		lara.weapon_item = NO_ITEM;
	}
	lara.gun_status = gun_status;
	lara.gun_type = gun_type;
	if (own_item && !same)
		lara.gun_status = LG_DRAW_GUNS;
}

// Lara as she was, 0x100803b6 .. 0x100806fc.
bool RestoreStart() {
	const int16_t room_number = S16(0x12), anim = S16(0x0e), frame = S16(0x10);
	if (room_number < 0 || room_number >= number_rooms || anim < 0 || anim >= num_anims) {
		NGLog(NG_LOG_TYPE_ERROR, "Demo: demo%d.pak names room %d and animation %d, which level %d does not have - not played",
		      recording.number, (int32_t)room_number, (int32_t)anim, (int32_t)gfCurrentLevel);
		return false;
	}

	camera.bounce = S32(0xab);
	// A fly-by under way ends. TRNG clears the one word; its bars, its view and its hold on Lara's
	// controls would stay, and the recorded keys do nothing - so it ends here as one that is over
	// (the end of CalculateSpotCams). The file can also say that one ran - which, it does not.
	if (bUseSpotCam && !S32(0xb1)) {
		SetFadeClip(0, 1);
		SpotcamResetFOV();
		bUseSpotCam = 0;
		bDisableLaraControl = 0;
	}
	savegame.Level.Timer = S32(0xa7);
	lara.left_arm.flash_gun = S16(0xa5);
	const int32_t general = S32(0xa1);
	if (general == NO_ITEM || (general >= 0 && general < level_items))
		lara.GeneralPtr = (uint32_t)general;
	RestoreWeaponItem();
	const int16_t requested = S16(0x8d), selected = S16(0x8f);
	lara.request_gun_type = requested >= WEAPON_NONE && requested <= WEAPON_TORCH ? requested : (int16_t)WEAPON_NONE;
	lara.last_gun_type = selected >= WEAPON_NONE && selected <= WEAPON_TORCH ? selected : (int16_t)WEAPON_NONE;
	lara.water_status = S16(0x91);
	lara.air = S16(0xaf);
	const int16_t vehicle = S16(0x93);
	lara.vehicle = vehicle >= 0 && vehicle < level_items ? vehicle : (int16_t)NO_ITEM;
	lara.poisoned = S16(0x97);
	lara.dpoisoned = S16(0x99);

	const uint32_t bits = recording.state[0x9b] | ((uint32_t)recording.state[0x9c] << 8);
	lara.flare_control_left = (bits >> 0) & 1;
	lara.Unused1 = (bits >> 1) & 1;
	lara.look = (bits >> 2) & 1;
	lara.burn = (bits >> 3) & 1;
	lara.keep_ducked = (bits >> 4) & 1;
	lara.IsMoving = (bits >> 5) & 1;
	lara.CanMonkeySwing = (bits >> 6) & 1;
	lara.Unused2 = (bits >> 7) & 1;
	lara.OnBeetleFloor = (bits >> 8) & 1;
	lara.BurnGreen = (bits >> 9) & 1;
	lara.IsDucked = (bits >> 10) & 1;
	lara.has_fired = (bits >> 11) & 1;
	lara.Busy = (bits >> 12) & 1;
	lara.LitTorch = (bits >> 13) & 1;
	lara.IsClimbing = (bits >> 14) & 1;
	lara.Fired = (bits >> 15) & 1;
	lara.water_surface_dist = S32(0x9d);

	// Fourteen words from 0x80DF62: her turn, head and torso, then the left arm - whose first two
	// are an address of the recorded game, which the animation gives anew.
	lara.turn_rate = S16(0xb5);
	lara.move_angle = S16(0xb7);
	lara.head_y_rot = S16(0xb9);
	lara.head_x_rot = S16(0xbb);
	lara.head_z_rot = S16(0xbd);
	lara.torso_y_rot = S16(0xbf);
	lara.torso_x_rot = S16(0xc1);
	lara.torso_z_rot = S16(0xc3);
	lara.left_arm.frame_number = S16(0xc9);
	lara.left_arm.anim_number = S16(0xcb);
	lara.left_arm.lock = S16(0xcd);
	lara.left_arm.y_rot = S16(0xcf);
	if (lara.left_arm.anim_number >= 0 && lara.left_arm.anim_number < num_anims)
		lara.left_arm.frame_base = anims[lara.left_arm.anim_number].frame_ptr;
	else
		lara.left_arm.anim_number = 0;

	for (int32_t i = 0; i < LARA_MESH_PTR_COUNT; i++)
		lara.mesh_ptrs[i] = MeshOfRecording(i);
	lara.electric = recording.state[0x79];
	for (int32_t i = 0; i < WET_COUNT; i++)
		lara.wet[i] = recording.state[0x7a + i];
	GLOBAL_lastinvitem = S32(0x74);

	// AggiornaPositioneLara, 0x100828b1, without its change of height.
	lara_item->pos.x_pos = S32(0x1e);
	lara_item->pos.y_pos = S32(0x22);
	lara_item->pos.z_pos = S32(0x26);
	int16_t probe_room = room_number;
	FLOOR_INFO *floor = GetFloor(lara_item->pos.x_pos, lara_item->pos.y_pos - 128, lara_item->pos.z_pos, &probe_room);
	lara_item->floor = GetHeight(floor, lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos);
	if (lara_item->room_number != room_number)
		ItemNewRoom(lara.item_number, room_number);
	InitialiseCamera();

	lara_item->anim_number = anim;
	lara_item->frame_number = frame >= anims[anim].frame_base && frame <= anims[anim].frame_end ? frame : anims[anim].frame_base;
	const uint32_t item_bits = (uint32_t)S32(0x30);   // all but "active": the list of the active items is this game's
	lara_item->status = (item_bits >> 1) & 3;
	lara_item->gravity_status = (item_bits >> 3) & 1;
	lara_item->hit_status = (item_bits >> 4) & 1;
	lara_item->collidable = (item_bits >> 5) & 1;
	lara_item->looked_at = (item_bits >> 6) & 1;
	lara_item->dynamic_light = (item_bits >> 7) & 1;
	lara_item->poisoned = (item_bits >> 8) & 1;
	lara_item->ai_bits = (item_bits >> 9) & 0x1f;
	lara_item->really_active = (item_bits >> 14) & 1;
	lara_item->meshswap_meshbits = (uint32_t)S32(0x34);
	lara_item->required_anim_state = S16(0x0c);
	lara_item->carried_item = S16(0x1a);
	lara_item->mesh_bits = (uint32_t)S32(0x04);
	lara_item->pos.x_rot = S16(0x2a);
	lara_item->pos.y_rot = S16(0x2c);
	lara_item->pos.z_rot = S16(0x2e);
	lara_item->current_anim_state = S16(0x08);
	lara_item->goal_anim_state = S16(0x0a);
	lara_item->after_death = S16(0x1c);
	lara_item->speed = S16(0x14);
	lara_item->fallspeed = S16(0x16);
	lara_item->hit_points = S16(0x18);
	return true;
}

// Everything a demo has set goes back, however it ends.
void EndEffects(Demo &demo) {
	const uint16_t flags = demo.script.flags;
	if (mute_sfx)
		S_SoundStopAllSamples();
	if (mute_music)
		StopTracks();
	SetMute(false, false);
	if (flags & DEMF_CINEMA_SCREEN)
		NGCurtainStop(false);   // flipeffect 369 with type 0
}

enum EndReason {
	END_OF_RECORDING,
	END_ESCAPE,
	END_TRIGGER,
};

// The end of GestioneDemoInProgress, 0x1007fc2a. True: the next recording of this level is loaded
// and plays on at once.
bool End(Demo &demo, EndReason reason) {
	const bool from_title = &demo == &title_demo;
	TRACE("demo%d.pak ends at frame %d of %d: %s", recording.number, recording.frame, (int32_t)recording.words.size(),
	      reason == END_OF_RECORDING ? "over" : reason == END_ESCAPE ? "Escape" : "flipeffect 380");

	recording.playing = false;
	NGEndAllSpeech();
	demo.in_progress = false;
	demo.load_and_play = false;
	demo.back_to_title = false;
	EndEffects(demo);
	const uint32_t serial = recording.serial;
	RunOrganizer(demo);
	if (recording.serial != serial && recording.playing)
		return true;   // its last TriggerGroup has started another one

	if (reason == END_OF_RECORDING && (demo.script.flags & (DEMF_PLAY_LEVEL_SEQUENCE | DEMF_PLAY_ALL_SEQUENCE))) {
		// A level's demo starts with no number noted (flipeffect 379 and the level's start do not
		// write LastIdPlayed), so this is the title's alone - there as here.
		size_t i = 0;
		while (i < demo.script.ids.size() && demo.script.ids[i] != demo.last_id)
			i++;
		i++;
		if (demo.last_id >= 0 && i < demo.script.ids.size() && LoadRecording(demo.script.ids[i])) {
			const bool same_level = RecordedLevel() == gfCurrentLevel;
			if (same_level || ((demo.script.flags & DEMF_PLAY_ALL_SEQUENCE) && GFLevelExists(RecordedLevel()))) {
				demo.last_id = demo.script.ids[i];
				demo.played[i]++;
				if (same_level) {
					demo.in_progress = true;
					Play();
					return true;
				}
				demo.load_and_play = true;
				return false;
			}
		}
	}

	if (from_title)
		demo.back_to_title = true;
	if (demo.script.flags & DEMF_CROSS_FADE)
		FadeIn();
	return false;
}

// DecodeGameCommand, 0x10080089: a word with its highest bit set is not the game's keys but the ten
// number keys, 1 to 0 - bit 10 is the key 1 and bit 1 the key 0 (ReadCurrentGameCommands, 0x1007ffac).
int32_t Decode(uint32_t word) {
	digit_keys = 0;
	if (!(word & 0x80000000))
		return (int32_t)word;
	for (int32_t key = T4P_KEY_1; key <= T4P_KEY_0; key++) {
		if ((word >> (12 - key)) & 1)
			digit_keys |= (uint16_t)(1u << key);
	}
	return 0;
}

// The recording shown least often, the first of them (ScegliDemoTitle, 0x1005f6f7) - of those that can
// be played. `level` > 0: only of that one (DEMF_PLAY_ON_KEY).
bool StartTitleDemo(int32_t level) {
	Demo &demo = title_demo;
	std::vector<bool> tried(demo.script.ids.size(), false);
	for (;;) {
		int32_t best = -1;
		for (size_t i = 0; i < demo.script.ids.size(); i++) {
			if (!tried[i] && (best < 0 || demo.played[i] < demo.played[best]))
				best = (int32_t)i;
		}
		if (best < 0)
			return false;
		tried[best] = true;
		if (!LoadRecording(demo.script.ids[best]))
			continue;
		if (level > 0 && RecordedLevel() != level)
			continue;
		if (!GFLevelExists(RecordedLevel())) {
			NGLog(NG_LOG_TYPE_ERROR, "Demo: demo%d.pak was recorded in level %d, which the game does not have", demo.script.ids[best], RecordedLevel());
			continue;
		}
		demo.played[best]++;
		demo.last_id = demo.script.ids[best];
		demo.load_and_play = true;
		NGEndAllSpeech();
		TRACE("the title starts demo%d.pak, level %d (shown %d times)", demo.last_id, RecordedLevel(), demo.played[best]);
		return true;
	}
}

int32_t SecondsLeft() {
	return title_demo.script.waiting_time - (GnFrameCounter - title_demo.last_input) / NG_FRAMES_A_SECOND;
}

// GestioneDemoTitle, 0x1005f814: once a frame of the title.
bool TitleCycle() {
	Demo &demo = title_demo;
	const DemoScript &script = demo.script;

	if (!title_start_done && (script.flags & DEMF_PERFORM_AT_START)) {
		title_start_done = true;
		if (StartTitleDemo(0))
			return true;
	}

	if (!demo.waiting) {
		demo.waiting = true;
		demo.last_input = GnFrameCounter;
	}

	if (script.waiting_time != -1) {
		// Any key of the game starts the time anew. So do the credits (the port's ruling, log 1236).
		if (linput || bDoCredits)
			demo.last_input = GnFrameCounter;
		if (SecondsLeft() <= 0) {
			if (StartTitleDemo(0))
				return true;
			demo.last_input = GnFrameCounter;   // none can be read: not every frame
		}
	}

	if (script.flags & DEMF_PLAY_ON_KEY) {
		static bool key_was_down = false;
		int32_t level = 0;
		for (int32_t key = T4P_KEY_1; key <= T4P_KEY_0 && !level; key++) {
			if (InputRawKeyDown(key))
				level = key - T4P_KEY_1 + 1;
		}
		// T4P_DEBUG_DEMO_TITLE_KEY="<frame of the title>:<1..10>": as if that key went down.
		if (const char *dbg = T4P_GETENV("T4P_DEBUG_DEMO_TITLE_KEY")) {
			static int32_t frame = 0;
			int32_t at = 0, key = 0;
			if (sscanf(dbg, "%d:%d", &at, &key) == 2 && ++frame == at)
				level = key;
		}
		const bool pressed = level && !key_was_down;
		key_was_down = level != 0;
		if (pressed && StartTitleDemo(level))
			return true;
	}

	return false;
}

// "A demo will start in %d seconds": the first conversion of the script's text is the number.
std::string InfoText(const char *text) {
	std::string out;
	bool used = false;
	for (const char *p = text; *p; p++) {
		if (*p != '%') {
			out += *p;
			continue;
		}
		if (p[1] == '%') {
			out += '%';
			p++;
			continue;
		}
		const char *q = p + 1;
		while (*q == '0' || *q == '-' || *q == '+' || *q == ' ')
			q++;
		int32_t width = 0;
		while (*q >= '0' && *q <= '9' && width < 10)
			width = width * 10 + (*q++ - '0');
		if (!used && width < 64 && (*q == 'd' || *q == 'i' || *q == 'u')) {
			const std::string spec = std::string(p, (size_t)(q - p)) + "d";
			char number[96];
			snprintf(number, sizeof(number), spec.c_str(), SecondsLeft());
			out += number;
			used = true;
			p = q;
			continue;
		}
		out += '%';
	}
	return out;
}

void DrawText(const char *text) {
	const NG_PRINT_STYLE style = NGCurrentPrintStyle();
	if (text && *text && NGRecordRuns(false) && !NGTextBlinkHidden(NULL, style.blink))
		NGDrawPrintStringText(text, style);
}

void Take(Demo &demo, const DemoScript &script) {
	demo.script = script;
	demo.played.assign(script.ids.size(), 0);
	demo.last_id = -1;
}

}   // namespace

void NGResetDemoScripts() {
	for (DemoScript &s : scripts)
		s = DemoScript();
	title_demo = Demo();
	level_demo = Demo();
}

bool NGRegisterDemoScript(int32_t level, const uint16_t *words, uint32_t word_count) {
	if (level < 0 || level >= MAX_NG_LEVELS)
		return false;
	if (word_count < 5) {
		NGLog(NG_LOG_TYPE_ERROR, "Demo=: the record has %u words, 5 needed - dropped (level %d)", word_count, level);
		return false;
	}
	// A second record of the title is not looked at; one of a level replaces the first (0x1006e07b).
	DemoScript &s = scripts[level];
	if (level == 0 && s.present)
		return false;
	s = DemoScript();
	s.present = true;
	s.flags = words[0] == 0xffff ? 0 : words[0];
	s.info_text = (int16_t)words[2];
	s.legend = (int16_t)words[3];
	s.waiting_time = (int16_t)words[4];
	for (uint32_t i = 5; i < word_count && s.ids.size() < NG_MAX_DEMO_IDS; i++)
		s.ids.push_back(words[i]);
	const uint16_t known = 0x077f;
	if (s.flags & ~known)
		NGLog(NG_LOG_TYPE_ERROR, "Demo=: flags %#x - TRNG knows only %#x of them (level %d)", s.flags, s.flags & known, level);
	NGLog(NG_LOG_TYPE_PRINT, "NGReadNGGameflowInfo: Demo flags %#x, texts %d / %d, waiting time %d s, %d recordings (level %d)",
	      s.flags, (int32_t)s.info_text, (int32_t)s.legend, (int32_t)s.waiting_time, (int32_t)s.ids.size(), level);
	return true;
}

// 0x100b3e1b and the script's reader 0x1006e07b.
void NGDemoLevelSetup() {
	title_demo.waiting = false;
	owns_keyboard = false;
	digit_keys = 0;
	leave_cycle = false;

	if (!title_demo.load_and_play) {
		// TRNG stops the recording and leaves the rest as the last level had it: the volumes, and
		// the title's demo "in progress" (trng_demo.h).
		recording.playing = false;
		recording.frame = 0;
		recording.words.clear();
		title_demo.in_progress = false;
		title_demo.back_to_title = false;
	}
	SetMute(false, false);
	title_demo.organizer = nullptr;

	level_demo = Demo();
	if (gfCurrentLevel > 0 && gfCurrentLevel < MAX_NG_LEVELS)
		Take(level_demo, scripts[gfCurrentLevel]);

	if (!title_demo.loaded && scripts[0].present) {
		title_demo.loaded = true;
		Take(title_demo, scripts[0]);
		if (title_demo.script.flags & DEMF_RANDOM) {
			std::vector<uint16_t> &ids = title_demo.script.ids;
			for (size_t k = 0; k < ids.size() && ids.size() > 1; k++)
				std::swap(ids[k], ids[(size_t)rand() % ids.size()]);
		}
	}
}

// PreparaLivello, 0x100d10c6.
void NGDemoLevelStart(bool from_save_or_hub) {
	if (title_demo.load_and_play) {
		// The level of a title demo, whether the hub knows it or not (trng_demo.h).
		title_demo.load_and_play = false;
		if (RecordedLevel() == gfCurrentLevel) {
			title_demo.in_progress = true;
			Play();
		}
		return;
	}
	if (!from_save_or_hub && (level_demo.script.flags & DEMF_PERFORM_AT_START) && !level_demo.script.ids.empty() &&
	    LoadRecording(level_demo.script.ids[0])) {
		level_demo.in_progress = true;
		Play();
	}
}

bool NGDemoTitleChainRuns() {
	return title_demo.load_and_play;
}

// GestioneDemo, 0x100801fa, which TRNG runs in every read of the keyboard - the inventory's own too.
bool NGDemoReadInput(int32_t *word) {
	if (swallow_escape && !InputEscapeDown())
		swallow_escape = false;

	digit_keys = 0;
	owns_keyboard = false;
	if (!recording.playing)
		return false;

	*word = 0;
	owns_keyboard = true;
	// A demo can hand over to the next one in the same frame, more than once only by a script in a circle.
	for (int32_t turns = 0; turns < 8 && recording.playing; turns++) {
		Demo &demo = Current();

		if (!recording.started) {
			// TRNG has the bars, the mute and the fade on before it looks at the level.
			if (RecordedLevel() != gfCurrentLevel) {
				NGLog(NG_LOG_TYPE_ERROR, "Demo: demo%d.pak was recorded in level %d, this is level %d - not played", recording.number,
				      RecordedLevel(), (int32_t)gfCurrentLevel);
				recording.playing = false;
				demo.in_progress = false;
				demo.back_to_title = &demo == &title_demo;
				return true;
			}
			if (!RestoreStart()) {
				recording.playing = false;
				demo.in_progress = false;
				demo.back_to_title = &demo == &title_demo;
				return true;
			}
			StartEffects(demo);
			recording.started = true;
			TRACE("demo%d.pak starts (%s), flags %#x, organizer %s", recording.number, &demo == &title_demo ? "title" : "level",
			      demo.script.flags, demo.organizer ? "yes" : "no");
		}

		if (recording.frame >= (int32_t)recording.words.size()) {
			if (!End(demo, END_OF_RECORDING))
				return true;
			continue;
		}

		if ((demo.script.flags & DEMF_CROSS_FADE) && (int32_t)recording.words.size() - recording.frame == 30)
			SetScreenFadeOut(16, 0);

		const uint32_t serial = recording.serial;
		RunOrganizer(demo);
		if (!recording.playing)
			return true;
		if (recording.serial != serial)
			continue;   // a TriggerGroup has started another recording

		*word = Decode(recording.words[recording.frame++]);

		// A demo that a script started can be left with Escape only where it says so.
		if ((demo.script.flags & DEMF_QUIT_WITH_ESCAPE) && InputEscapeDown()) {
			swallow_escape = true;
			*word = 0;
			digit_keys = 0;
			if (End(demo, END_ESCAPE))
				continue;
		}
		return true;
	}
	return true;
}

bool NGDemoOwnsKeyboard() {
	return owns_keyboard;
}

bool NGDemoKeyDown(int32_t t4p_key) {
	return t4p_key >= T4P_KEY_1 && t4p_key <= T4P_KEY_0 && ((digit_keys >> t4p_key) & 1);
}

bool NGDemoSwallowsEscape() {
	return swallow_escape;
}

bool NGDemoCycleEnd() {
	leave_cycle = false;
	if (gfCurrentLevel == 0 && title_demo.script.present && TitleCycle()) {
		gfLevelComplete = (uint8_t)RecordedLevel();
		leave_cycle = true;
	} else if (title_demo.load_and_play) {
		gfLevelComplete = (uint8_t)RecordedLevel();
		leave_cycle = true;
	} else if (title_demo.back_to_title) {
		title_demo.back_to_title = false;
		gfLevelComplete = 0;
		leave_cycle = true;
	}
	if (leave_cycle)
		TRACE("level %d is left for level %d", (int32_t)gfCurrentLevel, (int32_t)gfLevelComplete);
	return leave_cycle;
}

bool NGDemoTakeExit() {
	const bool leave = leave_cycle;
	leave_cycle = false;
	return leave;
}

void NGDemoPerform(int32_t entry) {
	if (level_demo.script.ids.empty()) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 379: the level has no Demo= record");
		return;
	}
	if (entry < 1 || entry > (int32_t)level_demo.script.ids.size()) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 379: entry %d of the Demo= record, which has %d", entry, (int32_t)level_demo.script.ids.size());
		return;
	}
	if (!LoadRecording(level_demo.script.ids[entry - 1]))
		return;
	level_demo.in_progress = true;
	Play();
}

void NGDemoStop() {
	if (!recording.playing) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 380: no demo is playing");
		return;
	}
	// TRNG takes the bars and the mute away and lets the recorded keys run on (trng_demo.h).
	End(Current(), END_TRIGGER);
}

bool NGDemoIsPlaying() {
	return recording.playing;
}

bool NGDemoIsTitles() {
	return title_demo.in_progress || title_demo.back_to_title || title_demo.load_and_play;
}

int32_t NGDemoFrame() {
	return recording.frame;
}

bool NGDemoMutesSfx() {
	return mute_sfx;
}

bool NGDemoMutesMusic() {
	return mute_music;
}

void NGDemoDraw() {
	if (gfCurrentLevel == 0) {
		const DemoScript &script = title_demo.script;
		if (!script.present || script.info_text == -1 || !title_demo.waiting || bDoCredits)
			return;
		const char *text = NGGetString(script.info_text);
		if (const char *dbg = T4P_GETENV("T4P_DEBUG_DEMO_TEXT"))   // in the place of the script's text
			text = dbg;
		if (text)
			DrawText(script.waiting_time != -1 ? InfoText(text).c_str() : text);
		return;
	}
	if (!recording.playing || !recording.started)
		return;
	const Demo &demo = Current();
	if (demo.in_progress && demo.script.legend != -1 &&
	    (!bUseSpotCam || get_game_mod_level_misc_info(gfCurrentLevel)->draw_legend_on_flyby))
		DrawText(NGGetString(demo.script.legend));
}

// T4P_DEBUG_DEMO_RECORD="<first read>-<last read>:<file>" - write what TRNG's recorder writes
// (SalvaDatiInizioDemo 0x1007f516, SalvaDemo 0x10047860) from this run's input, reads of the keys
// counted in the level. For tests; TRNG's own recorder is not built.
void NGDemoDebugRecord(int32_t word) {
	static const char *const spec = T4P_GETENV("T4P_DEBUG_DEMO_RECORD");
	if (!spec || gfCurrentLevel == 0 || recording.playing)
		return;
	static int32_t first = 0, last = 0, at = 0, level = -1;
	static char path[1024] = "";
	static std::vector<uint8_t> out;
	if (!path[0] && sscanf(spec, "%d-%d:%1023s", &first, &last, path) != 3)
		return;
	if (level != gfCurrentLevel) {
		level = gfCurrentLevel;
		at = 0;
	}
	at++;
	if (at < first || at > last)
		return;

	const auto p16 = [](int32_t o, int32_t v) { out[o] = (uint8_t)v; out[o + 1] = (uint8_t)(v >> 8); };
	const auto p32 = [](int32_t o, int32_t v) { for (int32_t i = 0; i < 4; i++) out[o + i] = (uint8_t)((uint32_t)v >> (8 * i)); };
	if (at == first) {
		out.assign(PAK_HEADER, 0);
		p16(0x02, 100);
		p32(0x04, (int32_t)lara_item->mesh_bits);
		p16(0x08, lara_item->current_anim_state);
		p16(0x0a, lara_item->goal_anim_state);
		p16(0x0c, lara_item->required_anim_state);
		p16(0x0e, lara_item->anim_number);
		p16(0x10, lara_item->frame_number);
		p16(0x12, lara_item->room_number);
		p16(0x14, lara_item->speed);
		p16(0x16, lara_item->fallspeed);
		p16(0x18, lara_item->hit_points);
		p16(0x1a, lara_item->carried_item);
		p16(0x1c, lara_item->after_death);
		p32(0x1e, lara_item->pos.x_pos);
		p32(0x22, lara_item->pos.y_pos);
		p32(0x26, lara_item->pos.z_pos);
		p16(0x2a, lara_item->pos.x_rot);
		p16(0x2c, lara_item->pos.y_rot);
		p16(0x2e, lara_item->pos.z_rot);
		p32(0x30, lara_item->active | lara_item->status << 1 | lara_item->gravity_status << 3 | lara_item->hit_status << 4 |
		              lara_item->collidable << 5 | lara_item->looked_at << 6 | lara_item->dynamic_light << 7 |
		              lara_item->poisoned << 8 | lara_item->ai_bits << 9 | lara_item->really_active << 14);
		p32(0x34, (int32_t)lara_item->meshswap_meshbits);
		uint32_t x32[LARA_MESH_PTR_COUNT + 1] = {};
		const int32_t first_mesh = objects[T4PlusGetLaraSlotID()].mesh_index;
		for (int32_t i = 0; i <= LARA_MESH_PTR_COUNT; i++) {
			const int16_t *const mesh = i < LARA_MESH_PTR_COUNT ? lara.mesh_ptrs[i] : meshes[first_mesh];
			for (size_t j = 0; j < mesh_mapping_table_count; j++) {
				if (mesh_mapping_table[j].mesh_native_ptr == (uint32_t)((uint8_t *)mesh - (uint8_t *)mesh_base)) {
					x32[i] = mesh_mapping_table[j].mesh_x32_ptr;
					break;
				}
			}
		}
		for (int32_t i = 0; i < LARA_MESH_PTR_COUNT; i++)
			p32(0x38 + i * 4, (int32_t)(x32[i] - x32[LARA_MESH_PTR_COUNT]));
		p32(0x74, GLOBAL_lastinvitem);
		out[PAK_LEVEL] = (uint8_t)gfCurrentLevel;
		out[0x79] = lara.electric;
		for (int32_t i = 0; i < WET_COUNT; i++)
			out[0x7a + i] = lara.wet[i];
		p16(0x89, lara.gun_status);
		p16(0x8b, lara.gun_type);
		p16(0x8d, lara.request_gun_type);
		p16(0x8f, lara.last_gun_type);
		p16(0x91, lara.water_status);
		p16(0x93, lara.vehicle);
		p16(0x95, lara.weapon_item);
		p16(0x97, lara.poisoned);
		p16(0x99, lara.dpoisoned);
		out[0x9b] = (uint8_t)(lara.flare_control_left | lara.Unused1 << 1 | lara.look << 2 | lara.burn << 3 | lara.keep_ducked << 4 |
		                      lara.IsMoving << 5 | lara.CanMonkeySwing << 6 | lara.Unused2 << 7);
		out[0x9c] = (uint8_t)(lara.OnBeetleFloor | lara.BurnGreen << 1 | lara.IsDucked << 2 | lara.has_fired << 3 | lara.Busy << 4 |
		                      lara.LitTorch << 5 | lara.IsClimbing << 6 | lara.Fired << 7);
		p32(0x9d, lara.water_surface_dist);
		p32(0xa1, (int32_t)lara.GeneralPtr);
		p16(0xa5, lara.left_arm.flash_gun);
		p32(0xa7, (int32_t)savegame.Level.Timer);
		p32(0xab, camera.bounce);
		p16(0xaf, lara.air);
		p32(0xb1, bUseSpotCam);
		const int16_t turn[14] = { lara.turn_rate, lara.move_angle, lara.head_y_rot, lara.head_x_rot, lara.head_z_rot, lara.torso_y_rot,
		                           lara.torso_x_rot, lara.torso_z_rot, 0, 0, lara.left_arm.frame_number, lara.left_arm.anim_number,
		                           lara.left_arm.lock, lara.left_arm.y_rot };
		for (int32_t i = 0; i < 14; i++)
			p16(0xb5 + i * 2, turn[i]);
	}

	// ReadCurrentGameCommands, 0x1007ffac: the number keys take the place of the word.
	uint32_t value = (uint32_t)word;
	uint32_t digits = 0;
	for (int32_t key = T4P_KEY_1; key <= T4P_KEY_0; key++) {
		if (IsKeyPressed(key))
			digits |= 1u << (12 - key);
	}
	if (digits)
		value = digits | 0x80000000;
	for (int32_t i = 0; i < 4; i++)
		out.push_back((uint8_t)(value >> (8 * i)));

	if (at == last) {
		const int32_t frames = last - first + 1;
		p32(0x8a1, frames);
		p32(PAK_FRAMES, frames);
		FILE *f = fopen(path, "wb");
		const bool written = f && fwrite(out.data(), 1, out.size(), f) == out.size();
		if (f)
			fclose(f);
		fprintf(stderr, "T4P_DEBUG_DEMO_RECORD: %d frames %s %s\n", frames, written ? "written to" : "NOT written to", path);
		fflush(stderr);
	}
}

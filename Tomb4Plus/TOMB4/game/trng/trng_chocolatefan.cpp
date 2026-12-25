#include "../../tomb4/pch.h"
#include "trng_chocolatefan.h"
#include "trng_assign_slot.h"
#include "trng_script_parser.h"
#include "../items.h"
#include "../objects.h"
#include "../control.h"
#include "../draw.h"
#include "../gameflow.h"
#include "../collide.h"
#include "../sphere.h"
#include "../tomb4fx.h"
#include "../lara.h"
#include "../lara_states.h"
#include "../../specific/file.h"
#include "../../specific/function_stubs.h"
#include "trng.h"
#include "trng_cinv_savedata.h"   // NGTrngPluginNumber, NGPluginReadDll, the token helpers (log 1117)

#include <cstring>
#include <vector>

// See trng_chocolatefan.h. Reimplements Plugin_AODfanChocolateFanTR1 object
// "type 3" (TR1 crumbling floor tile), reverse-engineered from the plugin DLL:
//   initialise 0x10002040 : state 0, first anim.
//   floor      0x100022c0 : while state <= 1, floor = item.y + frame.minY (top).
//   control    0x100020b0 : state 0 idle; when Lara stands on the tile, arm it
//                           (after the delay of its Customize record - 0 in
//                           every installed level, so it arms at once and the
//                           visible pause is the state-1 shake anim);
//                           state 2 falls under gravity and lands as state 3.
// Slot 507's own animation graph (level2-coldinside) supplies the timing:
//   0 idle -> 1 shake(35f, crumble SFX) -> 2 fall -> 3 land(KILL removes it).
// The plugin has no collision handler and leaves the tile inactive until a level
// trigger runs its control.

static const char *const TR1_DLL = "Plugin_AODfanChocolateFanTR1.dll";

// What the level's Customize= records may change (below): the tile's delay, the spike's five settings, by the type's
// number within its range; and which number a slot has.
struct TR1SpikeSettings {
	int16_t damage = 15;
	bool fall_kills = true;
	bool impale_damage = true;
	bool impale_fall = true;
	int16_t anim = LARA_ANIM_SPIKED;
};
static int16_t tr1_tile_delay[8];
static TR1SpikeSettings tr1_spike[8];
static uint8_t tr1_slot_index[NUMBER_OBJECTS];

// While intact (state 0 idle, 1 shake) the tile gives Lara a floor at its mesh
// top; once falling/fallen (state >= 2) it offers nothing, so Lara drops.
static void NGChocolateFanCrumbleTileFloor(ITEM_INFO* item, int32_t x, int32_t y, int32_t z, int32_t* height) {
	if (item->current_anim_state > 1) {
		return;
	}
	if (((x ^ item->pos.x_pos) & ~(BLOCK_SIZE - 1)) || ((z ^ item->pos.z_pos) & ~(BLOCK_SIZE - 1))) {
		return;
	}
	int16_t* frame = GetBestFrame(item);
	int32_t top = item->pos.y_pos + frame[2]; // frame.minY = the tile's top surface

	if (y <= top) {
		*height = top;
		height_type = WALL;
		OnObject = 1;
	}
}

static void NGChocolateFanCrumbleTileCeiling(ITEM_INFO* item, int32_t x, int32_t y, int32_t z, int32_t* height) {
	if (item->current_anim_state > 1) {
		return;
	}
	if (((x ^ item->pos.x_pos) & ~(BLOCK_SIZE - 1)) || ((z ^ item->pos.z_pos) & ~(BLOCK_SIZE - 1))) {
		return;
	}
	int16_t* frame = GetBestFrame(item);
	int32_t bottom = item->pos.y_pos + frame[3]; // frame.maxY = the tile's underside

	if (y > bottom) {
		*height = bottom + CLICK_SIZE;
	}
}

// Control 0x100020b0 (1.0.0.7; the same in the other builds). It runs from the trigger on that switches the tile on, as
// any object's: one no trigger has reached holds. (Until log 1265 the port armed every tile Lara stood on, from a
// collision routine the plugin does not have; all 74 tiles of the two installed games have a trigger on their sector.)
static void NGChocolateFanCrumbleTileControl(int16_t item_number) {
	ITEM_INFO* item = &items[item_number];
	int16_t* frame = GetBestFrame(item);
	int16_t room_number = item->room_number;

	// The room floor the tile is currently over (re-queried as it falls).
	item->floor = GetHeight(GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number),
	                        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

	if (item->current_anim_state == 0) {
		const PHD_3DPOS* l = &lara_item->pos;
		if (l->y_pos == item->pos.y_pos + frame[2] && !((l->x_pos ^ item->pos.x_pos) & ~(BLOCK_SIZE - 1)) &&
		        !((l->z_pos ^ item->pos.z_pos) & ~(BLOCK_SIZE - 1))) {
			// Customize 3 (3-10): the frames she stands on it first, counted in the item's first free word.
			if (item->item_flags[0] == tr1_tile_delay[tr1_slot_index[item->object_number] & 7]) {
				item->goal_anim_state = 1; // begin the crumble (state 1 shake -> 2 fall -> 3 land/KILL)
			} else {
				item->item_flags[0]++;
			}
		}
	} else if (item->current_anim_state == 2 && item->goal_anim_state != 3) { // falling
		item->gravity_status = 1;

		if (item->room_number != room_number) {
			ItemNewRoom(item_number, room_number);
		}
		if (item->pos.y_pos + frame[3] > item->floor) { // frame.maxY = underside: the floor below is reached
			item->gravity_status = 0;
			item->fallspeed = 0;
			item->pos.y_pos = item->floor - frame[3];
			item->goal_anim_state = 3;                  // land (state-3 anim carries ACMD_KILL)
		}
	} else if (item->current_anim_state == 2 || item->current_anim_state == 3) {
		item->pos.y_pos = item->floor - frame[3];
	}

	AnimateItem(item);

	// The state-3 landing animation's KILL command deactivates the item.
	if (item->status == ITEM_DEACTIVATED) {
		RemoveActiveItem(item_number);
	}
}

static void NGChocolateFanCrumbleTileInit(int16_t item_number) {
	ITEM_INFO* item = &items[item_number];
	OBJECT_INFO* obj = &objects[item->object_number];

	item->anim_number = obj->anim_index;
	item->frame_number = anims[item->anim_number].frame_base;
	item->current_anim_state = 0;
	item->goal_anim_state = 0;
}

// AssignSlot install handler: install the crumbling-tile control/floor/ceiling
// and savegame flags on one bound, loaded game slot. Called by the
// general AssignSlot framework (NGAssignSlotSetupObjects) from InitialiseObjects,
// after the stock object setup and BEFORE the savegame restore (so the save
// flags are in place when the item stream is read back). The framework has
// already confirmed objects[slot].loaded.
static void NGChocolateFanInstallTile(int32_t slot) {
	OBJECT_INFO* obj = &objects[slot];
	obj->initialise = NGChocolateFanCrumbleTileInit;
	obj->control = NGChocolateFanCrumbleTileControl;
	obj->collision = nullptr;
	obj->floor = NGChocolateFanCrumbleTileFloor;
	obj->ceiling = NGChocolateFanCrumbleTileCeiling;
	obj->save_position = 1;
	obj->save_flags = 1;
	obj->save_anim = 1;

	if (T4P_GETENV("T4P_DEBUG_CHOCOLATEFAN")) {
		fprintf(stderr, "CHOCOLATEFAN: slot %d set up as TR1 crumbling tile\n", slot);
	}
}

// Object "type 4" of build 1.0.0.3 (types 11-18 of the later ones): a static TR1-style spike, reverse-engineered from
// Kitten Adventure's build (collision 0x10002300; 1.0.0.7 0x100023c0, 1.0.0.8 0x10003210: the same but for the range
// and height tests below). No control - initialise and collision only, control / floor / ceiling null - so it never
// animates and gives Lara no floor. Its five settings are Customize 4 (11-18); the defaults are what both installed
// levels have:
//   - falling onto it (gravity_status, fallspeed > 6) kills at once, 20 splats (setting 2 on);
//   - else the damage of setting 1 (15; 0 = harmless), 2-6 splats - on the ground only from a speed of 30;
//   - Lara dead by it: IMPALED (setting 5, animation 149) after damage if setting 3 is on, after the fall if setting 4
//     is - gravity and speed off, so she stays where the spikes took her. Until log 1265 this ending was noted as "not
//     fully traced" and missing: in Kitten Adventure she fell through the spikes into her ordinary death.
static void NGChocolateFanSpikeHazardCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	ITEM_INFO* item = &items[item_number];

	if (NGChocolateFanTR1Build() != NG_TR1_BUILD_1003 &&
	        (abs(l->pos.x_pos - item->pos.x_pos) > 1024 || abs(l->pos.y_pos - item->pos.y_pos) > 1024 ||
	         abs(l->pos.z_pos - item->pos.z_pos) > 1024)) {
		return;
	}
	if (!TestBoundsCollide(item, l, coll->radius) || !TestCollision(item, l)) {
		return;
	}
	if (lara.water_status == LW_FLYCHEAT) {
		return;
	}

	const TR1SpikeSettings* s = &tr1_spike[tr1_slot_index[item->object_number] & 7];
	int32_t splat_count;

	if (l->gravity_status && s->fall_kills && l->fallspeed > 6) {
		l->hit_points = 0;
		splat_count = 20;
	} else if (!s->damage || !l->gravity_status && l->speed < 30) {
		return;
	} else {
		l->hit_points -= s->damage;
		splat_count = (GetRandomControl() % 5) + 2;
	}

	// The blood: anywhere in the height the two bodies share (0x1000251e).
	int16_t* frame = GetBestFrame(item);
	int32_t top = item->pos.y_pos + frame[2];
	int32_t bottom = item->pos.y_pos + frame[3];
	frame = GetBestFrame(l);
	if (top < l->pos.y_pos + frame[2]) {
		top = l->pos.y_pos + frame[2];
	}
	if (bottom > l->pos.y_pos + frame[3]) {
		bottom = l->pos.y_pos + frame[3];
	}
	int32_t height = abs(bottom - top);
	if (height < 64) {
		height = 64;   // 1.0.0.3 divides by the plain difference
	}
	const int32_t base = (top + bottom - height) / 2;

	for (int32_t i = 0; i < splat_count; i++) {
		const int32_t angle = GetRandomControl() + GetRandomControl();
		const int32_t z = (GetRandomControl() & 0x7F) + l->pos.z_pos - 64;
		const int32_t y = GetRandomControl() % height + base;
		const int32_t x = (GetRandomControl() & 0x7F) + l->pos.x_pos - 64;
		TriggerBlood(x, y, z, angle, 1);
	}

	const bool impaled = l->hit_points <= 0 && (splat_count == 20 ? s->impale_fall : s->impale_damage) && s->anim < num_anims;
	if (impaled) {
		l->gravity_status = 0;
		l->speed = 0;
		l->anim_number = s->anim;
		l->frame_number = anims[s->anim].frame_base;
		l->current_anim_state = anims[s->anim].current_anim_state;
		l->goal_anim_state = anims[s->anim].current_anim_state;
	}

	if (T4P_GETENV("T4P_DEBUG_CHOCOLATEFAN")) {
		fprintf(stderr, "CHOCOLATEFAN: slot %d spike hazard hit, hit_points=%d splats=%d%s\n",
		        item->object_number, l->hit_points, splat_count, impaled ? " - Lara impaled" : "");
	}
}

// AssignSlot install handler for the spike: collision only, no animation. Mirrors
// the DLL's own CB_INIT_OBJECTS exactly - it explicitly clears control/floor/
// ceiling rather than leaving whatever the slot's stock/WAD defaults were.
static void NGChocolateFanInstallSpikeHazard(int32_t slot) {
	OBJECT_INFO* obj = &objects[slot];
	obj->initialise = NGChocolateFanCrumbleTileInit; // same init shape: state 0, first anim
	obj->control = nullptr;
	obj->floor = nullptr;
	obj->ceiling = nullptr;
	obj->collision = NGChocolateFanSpikeHazardCollision;

	if (T4P_GETENV("T4P_DEBUG_CHOCOLATEFAN")) {
		fprintf(stderr, "CHOCOLATEFAN: slot %d set up as TR1 spike hazard\n", slot);
	}
}

// --- The build, the type numbers, the script settings (log 1265) --------------------------------------------
//
// The three installed builds number their types, and their Customize records with them, differently
// (CB_ASSIGN_SLOT_MINE 0x100019d0 / 0x10001aa0 / 0x10002310, CB_CUSTOMIZE_MINE 0x10001710 / 0x100017c0 / 0x10001c80):
//
//                                    crystals   tile      spike    TriggerGroup crystal
//   1.0.0.3 Kitten Adventure           1, 2     3         4        -
//   1.0.0.7 Another Bloody Christmas   1, 2     3 - 10    11 - 18  -
//   1.0.0.8 Easter Gardens             1, 2     3 - 10    11 - 18  19 - 26
//
// A build the port has not read is taken for the newest. Without the DLL in the folder TRNG runs nothing of it.

NGTR1Build NGChocolateFanTR1Build() {
	static int32_t build = -1;
	if (build < 0) {
		build = NG_TR1_BUILD_NONE;
		std::vector<uint8_t> dll;
		if (ng_script_is_trng && NGTrngPluginNumber(TR1_DLL) > 0 && NGPluginReadDll(TR1_DLL, dll)) {
			build = dll.size() == 31744 ? NG_TR1_BUILD_1003 : dll.size() == 32256 ? NG_TR1_BUILD_1007 : NG_TR1_BUILD_1008;
			if (dll.size() != 31744 && dll.size() != 32256 && dll.size() != 37888) {
				NGLog(NG_LOG_TYPE_PRINT, "AODfanChocolateFanTR1: %s (%d bytes) is a build the port has not read - taken for 1.0.0.8",
				      TR1_DLL, (int32_t)dll.size());
			}
		}
	}
	return (NGTR1Build)build;
}

// The level's Customize= records, as written; applied at the level's start, which puts the defaults back first
// (cbInitLoadNewLevel). A plugin's [Title] record never reaches a level (log 901).
struct TR1Customize {
	int32_t level;
	int32_t category;
	std::vector<int16_t> words;
};
static std::vector<TR1Customize> tr1_customize;

void NGChocolateFanTR1Customize(int32_t level, int32_t category, const int16_t* words, int32_t count) {
	tr1_customize.push_back({level, category, std::vector<int16_t>(words, words + count)});
}

static void NGChocolateFanTR1ApplyCustomize(const TR1Customize& c, NGTR1Build build) {
	const int16_t* w = c.words.data();
	const int32_t count = (int32_t)c.words.size();
	const bool one_each = build == NG_TR1_BUILD_1003;

	if (c.category == 1 || c.category == 2 || c.category >= 19 && c.category <= 26) {
		NGTR1CrystalsCustomize(c.category, w, count, build == NG_TR1_BUILD_1008);
	} else if (c.category >= 3 && c.category <= (one_each ? 3 : 10)) {
		// the tile: the frames Lara stands on it before it begins to shake
		tr1_tile_delay[c.category - 3] = count == 1 && w[0] >= 0 ? w[0] : 0;
	} else if (c.category >= (one_each ? 4 : 11) && c.category <= (one_each ? 4 : 18)) {
		TR1SpikeSettings s;
		if (count == 5) {
			s.damage = w[0] < 0 ? 15 : w[0];
			s.fall_kills = w[1] != 0;
			s.impale_damage = w[2] != 0;
			s.impale_fall = w[3] != 0;
			s.anim = w[4] < 0 ? LARA_ANIM_SPIKED : w[4];
		}
		tr1_spike[c.category - (one_each ? 4 : 11)] = s;
	}
}

void NGChocolateFanLevelStart() {
	const NGTR1Build build = NGChocolateFanTR1Build();
	memset(tr1_slot_index, 0, sizeof(tr1_slot_index));
	for (int32_t i = 0; i < 8; i++) {
		tr1_tile_delay[i] = 0;
		tr1_spike[i] = TR1SpikeSettings();
	}
	NGTR1CrystalsLevelStart(build == NG_TR1_BUILD_1008);
	if (build == NG_TR1_BUILD_NONE) {
		return;
	}
	for (const TR1Customize& c : tr1_customize) {
		if (c.level == gfCurrentLevel) {
			NGChocolateFanTR1ApplyCustomize(c, build);
		}
	}
}

static void NGChocolateFanInstall(int32_t slot, int32_t plugin_id, int32_t obj_type) {
	(void)plugin_id;
	const NGTR1Build build = NGChocolateFanTR1Build();
	const bool one_each = build == NG_TR1_BUILD_1003;

	if (build == NG_TR1_BUILD_NONE) {
		NGLog(NG_LOG_TYPE_PRINT, "AODfanChocolateFanTR1: slot %d (type %d) stays scenery - the game does not ship %s", slot, obj_type,
		      TR1_DLL);
	} else if (obj_type == 1 || obj_type == 2 || build == NG_TR1_BUILD_1008 && obj_type >= 19 && obj_type <= 26) {
		NGTR1CrystalsInstall(slot, obj_type);
	} else if (obj_type >= 3 && obj_type <= (one_each ? 3 : 10)) {
		tr1_slot_index[slot] = (uint8_t)(obj_type - 3);
		NGChocolateFanInstallTile(slot);
	} else if (obj_type >= (one_each ? 4 : 11) && obj_type <= (one_each ? 4 : 18)) {
		tr1_slot_index[slot] = (uint8_t)(obj_type - (one_each ? 4 : 11));
		NGChocolateFanInstallSpikeHazard(slot);
	} else {
		NGLog(NG_LOG_TYPE_PRINT, "AODfanChocolateFanTR1: slot %d stays scenery - the plugin's build has no type %d", slot, obj_type);
	}
}

void NGChocolateFanRegisterAssignSlotHandler() {
	NGAssignSlotRegisterHandler("AODfanChocolateFanTR1", -1, NGChocolateFanInstall);
}

// ---------------------------------------------------------------------------------------------------------
// The plugin's savegame data in TRNG's chunk 0x8046 (log 1117). Read in the three builds the installed games
// ship - no source, no .trg (DLL addresses: Another Bloody Christmas / Kitten / Easter Gardens):
//
//   32,256 bytes md5 29a7ad78.. (Another Bloody Christmas), 31,744 bytes md5 7d0c922e.. (Kitten Adventure),
//   37,888 bytes md5 a11d6fea.. (Easter Gardens)
//     CB_INIT_PROGRAM      0x100010b0 / 0x100010b0 / 0x100011b0   memset(the data, 0, 0xfc6)
//     cbSaveMyData         0x10001130 / 0x10001120 / 0x10001330
//     cbLoadMyData         0x100012f0 / 0x100012e0 / 0x100014f0
//     cbInitLoadNewLevel   0x10001470 / 0x10001460 / 0x10001670   LOCAL 0, the actions none, the script's
//                          per-level settings back to their defaults - and the GLOBAL struct to -1, 0, 0, 0, 0
//     CB_INIT_LEVEL        0x100010f0 / 0x100010e0 / 0x100011e0
//     CB_INPUT_MANAGER     0x100028d0 / 0x10002720 / 0x10003d50
//     CB_NUMERIC_TRNG_PATCH 0x72  0x10002940 / 0x10002790 / 0x10003dc0
//     GLOBAL 0x100083f0 / 0x100083e8 / 0x100095a8 (9 bytes), LOCAL +9 (one byte), the action count +0xa, next
//     +0xe, 100 records of 32 bytes from +0x12
//
// The chunk is the SDK template's but for GLOBAL: {3, 2, LOCAL byte + heap byte} {3, 1, 0}
// {7, 3, the 9 bytes + one} {0, 0} (AddNGToken warns that 9 is odd and rounds up; the tenth byte is 0 in every
// Windows save at hand). The LOCAL byte and the actions are the template's: every reference to them is in the four
// routines, nothing gives the byte a value or makes an action (CB_PROGR_ACTION_MINE is the SDK's empty `ret`).
// GLOBAL is the plugin's TR1-style SAVE CRYSTALS:
//   +0 word   the crystal item Lara is using (-1 none) - type 1's control sets it with +7
//   +2 dword  the crystals she holds, up to 255 - type 2's collision counts one up; a save made with the
//             counter on counts one down (the numeric patch); flipeffect 2 / 1 copy it from / to a TRNG value
//   +6 byte   F5 was pressed for a crystal (CB_INPUT_MANAGER), +7 a crystal asks for the save panel
//   +8 byte   saving is barred: CB_INPUT_MANAGER clears F5 (scan code 0x3f) every frame while it is set;
//             CB_INIT_LEVEL sets it in a level with a type-1 crystal, or with the counter on and none held
// Object types 1 and 2 are the crystals in all three builds (CB_ASSIGN_SLOT_MINE; slot word 0x360 each); the
// flipeffects run only from a script TriggerGroup (SCANF_SCRIPT_TRIGGER); the numeric patch only in a level with a
// crystal. No installed game binds type 1 or 2 or uses the plugin's flipeffects (Another Bloody Christmas: type 3 on
// slot 507 in level 3; Kitten: 3 on 442 and 4 on 441 in level 1, 4 on 441 in level 3; Easter Gardens: none), so in
// all three games GLOBAL stays as cbInitLoadNewLevel leaves it: -1, 0, 0, 0, 0 - as the four Windows saves of
// Another Bloody Christmas at hand have it. Since log 1265 the port runs the crystals (trng_tr1_crystals.cpp) and GLOBAL
// is theirs, both ways; its last byte is worked out anew, not read (the ruling there).
//
// T4P_DEBUG_AODFANTR1_SAVEDATA=1 prints each chunk written and read.

namespace {

int32_t tr1_known = -1; // -1 unread, 0 absent / disabled / another build, 1 one of the three builds read

bool TR1Debug() {
	return T4P_GETENV("T4P_DEBUG_AODFANTR1_SAVEDATA") != NULL;
}

int32_t TR1Number() {
	return NGTrngPluginNumber(TR1_DLL);
}

// The one place the pattern is in the DLL, or -1 (none, or more than one); -1 in the pattern matches any byte.
int64_t TR1FindOnce(const std::vector<uint8_t> &dll, const int16_t *pat, size_t n) {
	int64_t found = -1;
	for (size_t i = 0; i + n <= dll.size(); i++) {
		size_t k = 0;
		while (k < n && (pat[k] < 0 || dll[i + k] == (uint8_t)pat[k])) {
			k++;
		}
		if (k == n) {
			if (found >= 0) {
				return -1;
			}
			found = (int64_t)i;
		}
	}
	return found;
}

uint32_t TR1Address(const std::vector<uint8_t> &dll, int64_t at, int32_t offset) {
	const size_t i = (size_t)at + (size_t)offset;
	if (at < 0 || i + 4 > dll.size()) {
		return 0;
	}
	return (uint32_t)dll[i] | ((uint32_t)dll[i + 1] << 8) | ((uint32_t)dll[i + 2] << 16) | ((uint32_t)dll[i + 3] << 24);
}

bool TR1Writable() {
	if (tr1_known >= 0) {
		return tr1_known > 0;
	}
	tr1_known = 0;
	if (!ng_script_is_trng || TR1Number() <= 0) {
		return false;
	}
	// CB_INIT_PROGRAM: push 0FC6h; push 0; push <the data>.
	static const int16_t init_program[] = {0x68, 0xC6, 0x0F, 0x00, 0x00, 0x6A, 0x00, 0x68, -1, -1, -1, -1};
	// cbSaveMyData's LOCAL token: mov dword [eax+2],00020003h; mov dl,[LOCAL]; mov [eax+6],dl.
	static const int16_t save_local[] = {0xC7, 0x40, 0x02, 0x03, 0x00, 0x02, 0x00, 0x8A, 0x15, -1, -1, -1, -1, 0x88, 0x50, 0x06};
	// Its actions: push <records>; push 20h; push edx; push 1; mov [next],0; mov [count],edx.
	static const int16_t save_actions[] = {0x68, -1,   -1,   -1, -1, 0x6A, 0x20, 0x52, 0x6A, 0x01, 0xC7,
	                                       0x05, -1,   -1,   -1, -1, 0x00, 0x00, 0x00, 0x00, 0x89, 0x15};
	// Its GLOBAL token: mov dword [eax+esi*2],00030007h; the dword at +0, the dword at +4, the byte at +8; add esi,7.
	static const int16_t save_global[] = {0xC7, 0x04, 0x70, 0x07, 0x00, 0x03, 0x00, 0x8B, 0x15, -1,   -1,   -1,   -1,   0x89,
	                                      0x54, 0x70, 0x04, 0x8B, 0x15, -1,   -1,   -1,   -1,   0x89, 0x54, 0x70, 0x08, 0x8A,
	                                      0x15, -1,   -1,   -1,   -1,   0x88, 0x54, 0x70, 0x0C, 0x83, 0xC6, 0x07};
	// cbLoadMyData's three cases: GLOBAL (two dwords and a byte), LOCAL, the records (count << 5 bytes).
	static const int16_t load_global[] = {0x8B, 0x4C, 0x46, 0x02, 0x89, 0x0D, -1,   -1,   -1,   -1,   0x8B,
	                                      0x4C, 0x46, 0x06, 0x89, 0x0D, -1,   -1,   -1,   -1,   0x8A, 0x44,
	                                      0x46, 0x0A, 0x03, 0xFA, 0xA2, -1,   -1,   -1,   -1};
	static const int16_t load_local[] = {0x8A, 0x4C, 0x46, 0x02, 0x03, 0xFA, 0x88, 0x0D, -1, -1, -1, -1};
	static const int16_t load_actions[] = {0x0F, 0xB7, 0x5C, 0x46, 0x02, 0x8B, 0xD3, 0xC1, 0xE2, 0x05,
	                                       0x52, 0x8D, 0x44, 0x46, 0x04, 0x50, 0x68, -1,   -1,   -1,   -1};
	// cbInitLoadNewLevel: mov eax,[count]; push ebx; xor ebx,ebx; push esi; push edi; mov [LOCAL],bl.
	static const int16_t init_level[] = {0xA1, -1, -1, -1, -1, 0x53, 0x33, 0xDB, 0x56, 0x57, 0x88, 0x1D, -1, -1, -1, -1};
	std::vector<uint8_t> dll;
	bool known = NGPluginReadDll(TR1_DLL, dll);
	// The crystals were read in these builds only.
	known = known && (dll.size() == 32256 || dll.size() == 31744 || dll.size() == 37888);
	if (known) {
		const int64_t a_prog = TR1FindOnce(dll, init_program, sizeof(init_program) / 2);
		const int64_t a_slocal = TR1FindOnce(dll, save_local, sizeof(save_local) / 2);
		const int64_t a_sact = TR1FindOnce(dll, save_actions, sizeof(save_actions) / 2);
		const int64_t a_sglob = TR1FindOnce(dll, save_global, sizeof(save_global) / 2);
		const int64_t a_lglob = TR1FindOnce(dll, load_global, sizeof(load_global) / 2);
		const int64_t a_llocal = TR1FindOnce(dll, load_local, sizeof(load_local) / 2);
		const int64_t a_lact = TR1FindOnce(dll, load_actions, sizeof(load_actions) / 2);
		const int64_t a_init = TR1FindOnce(dll, init_level, sizeof(init_level) / 2);
		// The eight pieces address ONE struct: GLOBAL's 9 bytes at the data's start, LOCAL after them, then the
		// action count, the next index and the records.
		const uint32_t g = TR1Address(dll, a_prog, 8);
		known = g != 0 && a_slocal >= 0 && a_sact >= 0 && a_sglob >= 0 && a_lglob >= 0 && a_llocal >= 0 && a_lact >= 0 &&
		        a_init >= 0 && TR1Address(dll, a_sglob, 9) == g && TR1Address(dll, a_sglob, 19) == g + 4 &&
		        TR1Address(dll, a_sglob, 29) == g + 8 && TR1Address(dll, a_lglob, 6) == g &&
		        TR1Address(dll, a_lglob, 16) == g + 4 && TR1Address(dll, a_lglob, 27) == g + 8 &&
		        TR1Address(dll, a_slocal, 9) == g + 9 && TR1Address(dll, a_llocal, 8) == g + 9 &&
		        TR1Address(dll, a_init, 12) == g + 9 && TR1Address(dll, a_init, 1) == g + 0xa &&
		        TR1Address(dll, a_sact, 22) == g + 0xa && TR1Address(dll, a_sact, 12) == g + 0xe &&
		        TR1Address(dll, a_sact, 1) == g + 0x12 && TR1Address(dll, a_lact, 17) == g + 0x12;
	}
	if (!known) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
		      "AODfanChocolateFanTR1: %s is a build the port has not read - its chunk 0x8046 is left out", TR1_DLL);
		return false;
	}
	tr1_known = 1;
	NGLog(NG_LOG_TYPE_PRINT,
	      "AODfanChocolateFanTR1: savegame data in TRNG's chunk 0x8046 as plugin %d (the save crystals' state; LOCAL a byte no "
	      "code uses; no progressive action)",
	      TR1Number());
	return true;
}

void TR1DebugWords(const char *what, const uint16_t *words, int32_t count, bool hub_block) {
	fprintf(stderr, "AODFANTR1_SAVEDATA: %s plugin %u%s, %d words:", what, (uint32_t)words[0], hub_block ? " (hub block)" : "",
	        count);
	for (int32_t i = 1; i < count; i++) {
		fprintf(stderr, " %04x", (uint32_t)words[i]);
	}
	fprintf(stderr, "\n");
	fflush(stderr);
}

} // namespace

int32_t NGChocolateFanTR1Number() {
	return TR1Number();
}

bool NGChocolateFanTR1DataWritable() {
	return TR1Writable();
}

int32_t NGChocolateFanTR1DataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global) {
	if (!TR1Writable()) {
		return 0;
	}
	std::vector<uint16_t> w;
	w.push_back((uint16_t)TR1Number());
	if (with_local) {
		w.push_back(3); // LOCAL: its byte, 0 (only cbInitLoadNewLevel and a load set it), and 0 for the heap's
		w.push_back(2);
		w.push_back(0);
		w.push_back(3); // the progressive actions: none
		w.push_back(1);
		w.push_back(0);
	}
	if (with_global) {
		w.push_back(7); // GLOBAL: the save crystals' state, and the tenth byte
		w.push_back(3);
		uint8_t g[10];
		NGTR1CrystalsGetGlobal(g);
		for (int32_t i = 0; i < 10; i += 2) {
			w.push_back((uint16_t)(g[i] | (g[i + 1] << 8)));
		}
	}
	w.push_back(0); // AddTokenFinalSequence
	w.push_back(0);
	if ((int32_t)w.size() > max_words) {
		return 0;
	}
	memcpy(out, w.data(), w.size() * sizeof(uint16_t));
	if (TR1Debug()) {
		TR1DebugWords(with_local ? (with_global ? "write (LOCAL GLOBAL)" : "write (LOCAL)") : "write (GLOBAL)", w.data(),
		              (int32_t)w.size(), false);
	}
	return (int32_t)w.size();
}

bool NGReadChocolateFanTR1Data(const uint16_t *words, int32_t count, bool hub_block) {
	if (!TR1Writable() || count < 1) {
		return false;
	}
	// TRNG hands a chunk to a plugin by its number alone.
	if (words[0] != (uint16_t)TR1Number()) {
		return false;
	}
	std::vector<NGPluginTokenRef> toks;
	if (!NGPluginParseTokens(words, count, toks)) {
		return false;
	}
	int32_t local = -1;              // the LOCAL byte, -1 when the chunk has none
	const uint16_t *global = NULL;   // GLOBAL's five words
	for (const NGPluginTokenRef &t : toks) {
		switch (t.tag) {
		case 2:
			if (t.bytes != 2) {
				return false; // the plugin writes its one byte in a one-word token
			}
			local = t.data[0] & 0xff;
			break;
		case 1:
			if (t.bytes != 2 || t.data[0] != 0) {
				return false; // the plugin never makes a progressive action
			}
			break;
		case 3:
			if (t.bytes != 10) {
				return false; // its 9-byte struct, rounded up
			}
			global = t.data;
			break;
		default:
			return false;
		}
	}
	if (local < 0 && !global) {
		return false;
	}
	if (TR1Debug()) {
		TR1DebugWords("read", words, count, hub_block);
	}
	if (global) {
		uint8_t g[10];
		for (int32_t i = 0; i < 5; i++) {
			g[2 * i] = (uint8_t)(global[i] & 0xff);
			g[2 * i + 1] = (uint8_t)(global[i] >> 8);
		}
		NGTR1CrystalsSetGlobal(g);
		static const uint8_t at_start[9] = {0xff, 0xff, 0, 0, 0, 0, 0, 0, 0};   // cbInitLoadNewLevel's
		if (memcmp(g, at_start, 9) != 0) {
			NGLog(NG_LOG_TYPE_PRINT,
			      "AODfanChocolateFanTR1: chunk 0x8046%s, plugin %u, holds the save crystals' state crystal item %d, %u held, "
			      "F5 pressed %u / asked %u, saving barred %u",
			      hub_block ? " (hub block)" : "", (uint32_t)words[0], (int32_t)(int16_t)(g[0] | (g[1] << 8)),
			      (uint32_t)(g[2] | (g[3] << 8) | (g[4] << 16) | ((uint32_t)g[5] << 24)), (uint32_t)g[6], (uint32_t)g[7],
			      (uint32_t)g[8]);
		}
	}
	if (local > 0) {
		NGLog(NG_LOG_TYPE_PRINT,
		      "AODfanChocolateFanTR1: chunk 0x8046%s, plugin %u, holds LOCAL byte %d - no code of the plugin reads it or makes "
		      "anything but 0; the port writes 0",
		      hub_block ? " (hub block)" : "", (uint32_t)words[0], local);
	}
	NGLog(NG_LOG_TYPE_PRINT, "AODfanChocolateFanTR1: its data read from chunk 0x8046%s, plugin %u (%s)",
	      hub_block ? " (hub block)" : "", (uint32_t)words[0],
	      local >= 0 ? (global ? "LOCAL and GLOBAL" : "LOCAL") : "GLOBAL");
	return true;
}

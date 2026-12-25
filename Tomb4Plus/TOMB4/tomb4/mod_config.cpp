#include <string>
#include <filesystem>

#include "../tomb4/pch.h"
#include "legacy_saves.h"
#include "mod_config.h"
#include "tomb4plus/t4plus_weather.h"
#include "../game/trng/trng_flep_patches.h"
#include "../game/trep/trep_extras.h"
#include "../specific/file.h"

#include "tiny-json.h"
#include "../specific/function_stubs.h"
#include "../game/gameflow.h"
#include "../game/sound.h"
#include "../game/control.h"
#include "../game/draw.h"
#include "../game/objects.h"
#include "../game/trng/trng.h"
#include "tomb4plus/t4plus_mirror.h"
#include "../game/trng/trng_script_parser.h"
#include "tomb4plus/t4plus_inventory.h"
#include "../game/trng/trng_inventory.h"
#include "../game/lara.h"

#include "../game/trep/furr.h"

#include "../specific/audio.h"
#include "../specific/cmdline.h"
#include "../specific/function_table.h"
#include "../specific/output.h"
#include "../specific/3dmath.h"
#include "../specific/platform.h"
#include "../specific/registry.h"
#include "../game/objects/general/tightrope.h"

int32_t global_string_table_size = 0;
char** global_string_table = nullptr;

#define READ_JSON_INTEGER_CAST(value_name, json, my_struct, my_type) { const json_t* value_name = json_getProperty(json, #value_name); \
    if (value_name && JSON_INTEGER == json_getType(value_name)) { \
        (my_struct)->value_name = (my_type)json_getInteger(value_name); } \
    }

#define READ_JSON_SINT8(value_name, json, my_struct) { const json_t* value_name = json_getProperty(json, #value_name); \
    if (value_name && JSON_INTEGER == json_getType(value_name)) { \
        (my_struct)->value_name = (int8_t)json_getInteger(value_name); } \
    }

#define READ_JSON_SINT16(value_name, json, my_struct) { const json_t* value_name = json_getProperty(json, #value_name); \
    if (value_name && JSON_INTEGER == json_getType(value_name)) { \
        (my_struct)->value_name = (int16_t)json_getInteger(value_name); } \
    }

#define READ_JSON_SINT32(value_name, json, my_struct) { const json_t* value_name = json_getProperty(json, #value_name); \
    if (value_name && JSON_INTEGER == json_getType(value_name)) { \
        (my_struct)->value_name = (int32_t)json_getInteger(value_name); } \
    }

#define READ_JSON_UINT8(value_name, json, my_struct) { const json_t* value_name = json_getProperty(json, #value_name); \
    if (value_name && JSON_INTEGER == json_getType(value_name)) { \
        (my_struct)->value_name = (uint8_t)json_getInteger(value_name); } \
    }

#define READ_JSON_UINT16(value_name, json, my_struct) { const json_t* value_name = json_getProperty(json, #value_name); \
    if (value_name && JSON_INTEGER == json_getType(value_name)) { \
        (my_struct)->value_name = (uint16_t)json_getInteger(value_name); } \
    }

#define READ_JSON_UINT32(value_name, json, my_struct) { const json_t* value_name = json_getProperty(json, #value_name); \
    if (value_name && JSON_INTEGER == json_getType(value_name)) { \
        (my_struct)->value_name = (uint32_t)json_getInteger(value_name); } \
    }

#define READ_JSON_BOOL(value_name, json, my_struct) { const json_t* value_name = json_getProperty(json, #value_name); \
    if (value_name && JSON_BOOLEAN == json_getType(value_name)) { \
        (my_struct)->value_name = (bool)json_getBoolean(value_name); } \
    }

#define READ_JSON_BOOL_AND_SET_FLAG(value_name, json, my_struct, flag) { const json_t* value_name = json_getProperty(json, #value_name); \
    if (value_name && JSON_BOOLEAN == json_getType(value_name)) { \
        (my_struct)->value_name = (bool)json_getBoolean(value_name); } \
    } \
    flag = true;

#define READ_JSON_FLOAT32(value_name, json, my_struct) { const json_t* value_name = json_getProperty(json, #value_name); \
    if (value_name && JSON_REAL == json_getType(value_name)) { \
        (my_struct)->value_name = (float)json_getReal(value_name); } \
    }

#define READ_JSON_ARGB(value_name, json, my_struct) { \
    const json_t* value_name = json_getProperty(json, #value_name); \
    if (value_name && JSON_OBJ == json_getType(value_name)) {\
    const json_t* r = json_getProperty(value_name, "r"); \
    if (r && JSON_INTEGER == json_getType(r)) { \
        uint8_t r8 = (uint8_t)json_getInteger(r); \
        (my_struct)->value_name &= ~(0x00ff0000); \
        (my_struct)->value_name |= (((uint32_t)r8) << 16) & 0x00ff0000; \
    } \
    const json_t* g = json_getProperty(value_name, "g"); \
    if (g && JSON_INTEGER == json_getType(g)) { \
        uint8_t g8 = (uint8_t)json_getInteger(g); \
        (my_struct)->value_name &= ~(0x0000ff00); \
        (my_struct)->value_name |= (((uint32_t)g8) << 8) & 0x0000ff00; \
    } \
    const json_t* b = json_getProperty(value_name, "b"); \
    if (b && JSON_INTEGER == json_getType(b)) { \
        uint8_t b8 = (uint8_t)json_getInteger(b); \
        (my_struct)->value_name &= ~(0x000000ff); \
        (my_struct)->value_name |= (((uint32_t)b8)) & 0x000000ff; \
    } \
    const json_t* a = json_getProperty(value_name, "a"); \
    if (a && JSON_INTEGER == json_getType(a)) { \
        uint8_t a8 = (uint8_t)json_getInteger(a); \
        (my_struct)->value_name &= ~(0xff000000); \
        (my_struct)->value_name |= (((uint32_t)a8) << 24) & 0xff000000; \
    } \
    } \
    }


#define READ_JSON_STRING(value_name, json, my_struct) { const json_t* value_name = json_getProperty(json, #value_name); \
    if (value_name && JSON_TEXT == json_getType(value_name)) { \
        char *temp = (char *)json_getValue(value_name); \
        if (temp) { \
        (my_struct)->value_name = T4PlusAllocateString(temp); } \
        else { \
            (my_struct)->value_name = nullptr; \
        } \
    } \
};

#define READ_JSON_STRING_TEMP(value_name, json, ptr) { const json_t* value_name = json_getProperty(json, #value_name); \
    if (value_name && JSON_TEXT == json_getType(value_name)) { \
        ptr = (char *)json_getValue(value_name); \
    } \
};

// The folder that holds every game's own folder (saves/, screenshots/, log.txt): game_data/ in the
// data folder - or the one config.ini names as [paths] game_data (log 1278; the game manager's
// "savegames folder"). A full path, or one that begins with "~/". With a problem the result is ""
// and `problem` says what is wrong.
//
// A folder that was CHOSEN is never made here: a disk that is not connected, or a folder that was
// renamed, must stop the game with a sentence - not start it with an empty save list in a new
// folder of the same name.
std::string T4PGameDataRoot(std::string* problem) {
	std::string chosen = REG_PeekString("paths", "game_data");
	while (!chosen.empty() && (chosen.back() == ' ' || chosen.back() == '\t' || chosen.back() == *PATH_SEPARATOR))
		chosen.pop_back();
	if (chosen.empty())
		return platform_get_userdata_path() + "game_data" + PATH_SEPARATOR;

#ifndef _WIN32
	if (chosen.compare(0, 2, "~/") == 0) {
		const char* home = getenv("HOME");
		chosen = std::string(home ? home : "") + chosen.substr(1);
	}
#endif
	if (!std::filesystem::path(chosen).is_absolute()) {
		if (problem)
			*problem = "The savegame folder in config.ini ([paths] game_data = " + chosen + ") is not a full path.";
		return "";
	}
	std::error_code ec;
	if (!std::filesystem::is_directory(chosen, ec)) {
		if (problem)
			*problem = "The savegame folder '" + chosen + "' does not exist. If it is on a disk that is not connected, connect "
			           "the disk and start the game again; otherwise choose the folder again in the settings (config.ini, [paths] game_data).";
		return "";
	}
	return chosen + PATH_SEPARATOR;
}

bool SetupUserDirectories() {
	// INFO=json only reports: it makes no folder (log 1276).
	if (platform_info_mode && game_mod_config.global_info.game_user_dir_name)
		return true;

	if (game_mod_config.global_info.game_user_dir_name) {
		std::string game_data_problem;
		const std::string game_data_root = T4PGameDataRoot(&game_data_problem);
		if (game_data_root.empty()) {
			platform_fatal_error("%s", game_data_problem.c_str());
			return false;
		}
		std::string new_game_user_dir_path = game_data_root + game_mod_config.global_info.game_user_dir_name + PATH_SEPARATOR;
		if (platform_create_directory(new_game_user_dir_path.c_str())) {
			game_user_dir_path = new_game_user_dir_path;

			// Saves
			std::string game_user_saves_dir_name = game_user_dir_path + "saves" + PATH_SEPARATOR;
			if (platform_create_directory(game_user_saves_dir_name.c_str())) {
				savegame_dir_path = game_user_saves_dir_name;
			} else {
				platform_fatal_error("Failed to create game user saves directory at path '%s'.", game_user_saves_dir_name.c_str());
				return false;
			}

			// Screenshots
			std::string game_user_screenshots_dir_name = game_user_dir_path + "screenshots" + PATH_SEPARATOR;
			if (platform_create_directory(game_user_screenshots_dir_name.c_str())) {
				screenshots_dir_path = game_user_screenshots_dir_name;
			} else {
				platform_fatal_error("Failed to create game user screenshots directory at path '%s'.", game_user_screenshots_dir_name.c_str());
				return false;
			}
		} else {
			platform_fatal_error("Failed to create game user directory at path '%s'.", new_game_user_dir_path.c_str());
			return false;
		}
	} else {
		platform_fatal_error("game_mod_config.json manifest is missing field 'game_user_dir_name'.");
		return false;
	}

	GlobalLog("Starting Tomb4Ever game: %s...", game_mod_config.global_info.game_user_dir_name);
	return true;
}

char *T4PlusAllocateString(char* str) {
	if (global_string_table_size < MAX_T4PLUS_STRINGS) {
		for (int32_t i = 0; i < global_string_table_size; i++) {
			if (strcmp(str, global_string_table[i]) == 0) {
				return global_string_table[i];
			}
		}

		char *new_string = (char*)SYSTEM_MALLOC(strlen(str) + 1);
		if (!new_string) {
			platform_fatal_error("Memory allocation failed!");
			return nullptr;
		}

		memcpy(new_string, str, strlen(str) + 1);
		global_string_table[global_string_table_size] = new_string;
		global_string_table_size++;

		return new_string;
	} else {
		Log(2, "Maximum T4Plus Strings allocated!");
	}

	return nullptr;
}

void T4PlusFreeAllStrings() {
	for (int32_t i = 0; i < global_string_table_size; i++) {
		SYSTEM_FREE(global_string_table[i]);
	}
	SYSTEM_FREE(global_string_table);
}

// Full overrides
bool scorpion_poison_override_found = false;

GAME_MOD_CONFIG game_mod_config;

// The level's OWN anim_index for every slot, recorded before AssignSlot copies
// the source slot's over it (see setup_custom_slots_for_level). -1 = the slot
// is not reassigned in the current level.
static int16_t assigned_slot_own_anim_index[NUMBER_OBJECTS];

void setup_custom_slots_for_level(int32_t level, OBJECT_INFO* current_object_info_array) {
	OBJECT_INFO* backup_object_info_array = (OBJECT_INFO* )SYSTEM_MALLOC(sizeof(OBJECT_INFO) * NUMBER_OBJECTS);

	if (backup_object_info_array) {
		memcpy(backup_object_info_array, current_object_info_array, sizeof(OBJECT_INFO) * NUMBER_OBJECTS);

		// T4P_DEBUG_SLOTS - which slots does this level re-point, and did the
		// behaviour actually come across? `AssignSlot=` in the script is how a
		// custom slot (NEW_SLOT13 and friends) gets an engine object's
		// behaviour, and a silent failure here looks exactly like "the object
		// has no collision" with nothing else to go on.
		bool dbg_slots = T4P_GETENV("T4P_DEBUG_SLOTS") != nullptr;

		for (int32_t i = 0; i < NUMBER_OBJECTS; i++) {
			assigned_slot_own_anim_index[i] = -1;
			if (game_mod_config.level_info[level].objects_info.slot_override[i] != i) {
				assigned_slot_own_anim_index[i] = current_object_info_array[i].anim_index;
				if (dbg_slots) {
					int32_t src = game_mod_config.level_info[level].objects_info.slot_override[i];
					fprintf(stderr, "SLOTOVERRIDE: level %d: slot %d <- slot %d  (src loaded=%d control=%p collision=%p floor=%p ceiling=%p initialise=%p)\n",
					        level, i, src,
					        (int32_t)backup_object_info_array[src].loaded,
					        (void *)backup_object_info_array[src].control,
					        (void *)backup_object_info_array[src].collision,
					        (void *)backup_object_info_array[src].floor,
					        (void *)backup_object_info_array[src].ceiling,
					        (void *)backup_object_info_array[src].initialise);
					fflush(stderr);
				}
				// TRNG's AssignSlot applier (Tomb_NextGeneration.dll 0x100bb6f6,
				// one record at a time) saves the FIRST 12 BYTES of the destination
				// entry - nmeshes, mesh_index, bone_index, frame_base - memcpy's all
				// 0x40 bytes of the source entry over it, and puts those 12 back.
				// Everything else comes from the source, INCLUDING anim_index: a
				// reassigned enemy keeps its own meshes and skeleton but plays the
				// source slot's animations. That is why the manual insists "both
				// slots must be present in the wad".
				//
				// anim_index used to be restored here too, so the item kept its own
				// animation set while every `objects[<source>].anim_index + N` in
				// the control code (InitialiseSas's +12, the aim/fire anims) came
				// from the source: two animation sets on one item. Coyote Creek 2
				// "Battle for Coyote Creek" puts BADDY_1-animated men in the DOG,
				// SCORPION and WILD_BOAR slots with `AssignSlot=<slot>, SAS`; the
				// SAS death (`objects[item->object_number].anim_index + 19`, the
				// exe's own form) then played BADDY_1's animation 19 - a 20-frame
				// turn that loops back into the idle - so a man with no hit points
				// stood up, shuffled forward and never died.
				int16_t original_nmeshes = current_object_info_array[i].nmeshes;
				int16_t original_mesh_index = current_object_info_array[i].mesh_index;
				int32_t original_bone_index = current_object_info_array[i].bone_index;
				int16_t *original_frame_base = current_object_info_array[i].frame_base;

				memcpy(&current_object_info_array[i], &backup_object_info_array[game_mod_config.level_info[level].objects_info.slot_override[i]], sizeof(OBJECT_INFO));

				current_object_info_array[i].nmeshes = original_nmeshes;
				current_object_info_array[i].mesh_index = original_mesh_index;
				current_object_info_array[i].bone_index = original_bone_index;
				current_object_info_array[i].frame_base = original_frame_base;
			}
		}
		SYSTEM_FREE(backup_object_info_array);
	}
}

int32_t T4PlusGetAssignedSlotOwnAnimIndex(int32_t slot) {
	if (slot < 0 || slot >= NUMBER_OBJECTS) {
		return -1;
	}
	return assigned_slot_own_anim_index[slot];
}

void assign_slot_for_level(int32_t level, int32_t dest_slot, int32_t src_slot) {
	if (src_slot >= 0 && src_slot < NUMBER_OBJECTS && dest_slot >= 0 && dest_slot < NUMBER_OBJECTS && level >= 0 && level < MOD_LEVEL_COUNT) {
		game_mod_config.level_info[level].objects_info.slot_override[dest_slot] = src_slot;
	} else {
		printf("Invalid slot assignment!\n");
	}
}

// TRNG Enemy= NEF_SET_AS_CREATURE (log 803). The DLL's loop over the Enemy=
// records (1.3.0.7 0x100bc439, numeric patch 0x0D at the end of the exe's object
// loading 0x473514 - "modify the slot values just initialised", so BEFORE the
// level's items are set up) does `Flags |= 0x72` on the slot: intelligent,
// save_hitpoints, save_flags, save_anim; and Vitality = 0x30 when the record's
// HP is 0. An item of such a slot therefore starts hidden like any enemy until
// a trigger activates it, gets a creature slot then, and can be aimed at and
// shot. The four bits also decide the layout of the slot's records in a
// savegame, so the bits a slot had BEFORE are kept: a save written by an older
// build of the port holds records in that layout (sgRestoreLevelData tries it
// when the stream does not parse).
//
// Enemy= TombFlags (log 804): the same loop first writes the field over the
// slot's WHOLE flags word (+0x32) when it is not 0xffff, and the NEF changes
// are laid on the result. Mists of Avalon gives its scorpions 0x472 - the
// manual's "value for Big SCORPION", which lacks `loaded` and `save_position`
// - so the original saves them without a position. The port follows the word
// (the savegame layout is the original's) except for `loaded`, which decides
// no layout and which the port's own code asks in places the exe does not;
// the position such a slot lost is carried in private chunk 0x846A.
struct T4PEnemyChangedSlot {
	int16_t slot;
	uint8_t stock_bits;
	uint8_t scripted_bits;
};
static T4PEnemyChangedSlot enemy_changed_slots[32];
static int32_t enemy_changed_slot_count = 0;
static OBJECT_INFO* enemy_changed_object_array = nullptr;

// The bits that decide the layout of a slot's records in the item stream.
static uint8_t EnemySaveBits(const OBJECT_INFO* obj) {
	return (uint8_t)((obj->intelligent ? 1 : 0) | (obj->save_hitpoints ? 2 : 0) | (obj->save_flags ? 4 : 0) |
	                 (obj->save_anim ? 8 : 0) | (obj->save_position ? 16 : 0) | (obj->save_mesh ? 32 : 0));
}

#if T4P_LEGACY_SAVES
static void EnemySetSaveBits(OBJECT_INFO* obj, uint8_t bits) {
	obj->intelligent = (bits & 1) ? 1 : 0;
	obj->save_hitpoints = (bits & 2) ? 1 : 0;
	obj->save_flags = (bits & 4) ? 1 : 0;
	obj->save_anim = (bits & 8) ? 1 : 0;
	obj->save_position = (bits & 16) ? 1 : 0;
	obj->save_mesh = (bits & 32) ? 1 : 0;
}
#endif

// TRNG Enemy= NEF_SET_AS_BRIDGE_FLAT / _TILT1 / _TILT2 (0x20 / 0x40 / 0x80; log 941).
// The DLL's Enemy= loop (kit DLL da4285a5 0x100bc61d..0x100bc753) makes the slot a
// bridge after every other NEF change, so it has the last word: the flags word
// becomes 0x200 (using_drawanimating_item and nothing else), hit_points 0xC000
// (INFINITE_HEALTH, "not a target"), radius 10, no control, no collision, no extra
// draw routine, DrawAnimatingItem (0x44F600), and tomb4.exe's own bridge floor /
// ceiling (objects.cpp, StockBridge*). initialise, anim_index, pivot_length,
// shadow_size, bite_offset and the meshes are not touched. The three tests run in
// that order, so of two bits the later bridge's routines stay.
//
// Two deviations. `loaded` stays, as for TombFlags (log 804). And TILT1's floor:
// TRNG writes 0x455390, which in the TRNG-patched exe is SubBridgeTilt, the helper
// the tilt routines call (the exe's own BRIDGE_TILT1 floor is 0x4553D0, set up at
// 0x45D517) - it writes no height, so TRNG's TILT1 bridge would have no floor at
// all. The port gives it the exe's TILT1 floor. No installed game sets TILT1 or TILT2.
static void EnemySetAsBridge(OBJECT_INFO* obj, uint16_t nef) {
	obj->intelligent = 0;
	obj->non_lot = 0;
	obj->save_position = 0;
	obj->save_hitpoints = 0;
	obj->save_flags = 0;
	obj->save_anim = 0;
	obj->semi_transparent = 0;
	obj->water_creature = 0;
	obj->using_drawanimating_item = 1;
	obj->HitEffect = 0;
	obj->undead = 0;
	obj->save_mesh = 0;
	obj->hit_points = INFINITE_HEALTH;
	obj->radius = 10;
	obj->control = nullptr;
	obj->collision = nullptr;
	obj->draw_routine_extra = nullptr;
	obj->draw_routine = DrawAnimatingItem;
	if (nef & NEF_SET_AS_BRIDGE_FLAT) {
		obj->floor = StockBridgeFlatFloor;
		obj->ceiling = StockBridgeFlatCeiling;
	}
	if (nef & NEF_SET_AS_BRIDGE_TILT1) {
		obj->floor = StockBridgeTilt1Floor;
		obj->ceiling = StockBridgeTilt1Ceiling;
	}
	if (nef & NEF_SET_AS_BRIDGE_TILT2) {
		obj->floor = StockBridgeTilt2Floor;
		obj->ceiling = StockBridgeTilt2Ceiling;
	}
}

int32_t T4PlusEnemyChangedSlotCount() {
	return enemy_changed_slot_count;
}

bool T4PlusIsEnemyChangedSlot(int32_t slot) {
	for (int32_t i = 0; i < enemy_changed_slot_count; i++) {
		if (enemy_changed_slots[i].slot == slot)
			return true;
	}
	return false;
}

bool T4PlusEnemySlotLostSavePosition(int32_t slot) {
	for (int32_t i = 0; i < enemy_changed_slot_count; i++) {
		if (enemy_changed_slots[i].slot == slot)
			return (enemy_changed_slots[i].stock_bits & 16) && !(enemy_changed_slots[i].scripted_bits & 16);
	}
	return false;
}

#if T4P_LEGACY_SAVES
// stock = true: give the slots the bits they had before the Enemy= record, to
// read a save of an older build; false: the bits TRNG gives them.
// (Deleted together with it: the field stock_bits.)
void T4PlusEnemyChangedSlotsUseStockBits(bool stock) {
	if (!enemy_changed_object_array)
		return;
	for (int32_t i = 0; i < enemy_changed_slot_count; i++) {
		EnemySetSaveBits(&enemy_changed_object_array[enemy_changed_slots[i].slot],
		                 stock ? enemy_changed_slots[i].stock_bits : enemy_changed_slots[i].scripted_bits);
	}
}
#endif

void T4PlusSetupObjectsForLevel(int32_t level, OBJECT_INFO* current_object_info_array) {
	setup_custom_slots_for_level(level, current_object_info_array);
	enemy_changed_slot_count = 0;
	enemy_changed_object_array = current_object_info_array;

	// A flare lifetime patched into the exe (Quest of Gold: 2700, the same at all six sites - log 1131). Not in a TRNG
	// game: at every level start TRNG writes its own value over all six (zPatchesTomb4.cpp ~6968, the shipped DLLs at
	// 0x100ba2e5) - the level's CUST_FLARE seconds * 30, else the title's, else 900 - so a FLEP lifetime never reaches
	// play there. No installed TRNG game patches it.
	MOD_LEVEL_FLARE_INFO *flare_info = &game_mod_config.level_info[level].flare_info;
	if (flare_info->flare_lifetime_in_ticks == DEFAULT_FLARE_LIFETIME_IN_TICKS && !ng_script_is_trng)
		flare_info->flare_lifetime_in_ticks = NGFlepExePatches()->flare_lifetime;
	// The same for the red of the steady light (log 784; Quest of Gold and
	// Himalayan Mysteries: 192) and for the exe's weapon table.
	if (flare_info->light_color_r == 128)
		flare_info->light_color_r = NGFlepExePatches()->flare_r_base;
	// The same for the green (AoD Redux 0x42F1B4: 192 -> 0, a purple light; log 785).
	if (flare_info->light_color_g == 192 && NGFlepExePatches()->flare_g_base != 192)
		flare_info->light_color_g = NGFlepExePatches()->flare_g_base;
	NGFlepApplyWeaponTable(level);

	// A hand-patched exe's own enemy flag words (Himalayan Mysteries, log 820):
	// applied first, as the exe's InitialiseObjects does, so a script record
	// below still has the last word.
	for (int32_t i = 0; i < 4; i++) {
		const int32_t bits = NGFlepExePatches()->enemy_flag_bits[i];
		const int32_t slot = NGFlepExePatches()->enemy_flag_slot[i];

		if (bits < 0 || slot < 0 || slot >= NUMBER_OBJECTS)
			continue;

		current_object_info_array[slot].HitEffect = (bits >> 10) & 3;
		current_object_info_array[slot].undead = (bits >> 12) & 1;
	}
	TrepExtrasObjectFlags();   // T4Larson's two games: more of them, the keypad's slot (log 1300)

	for (int32_t i = 0; i < NUMBER_OBJECTS; i++) {
		MOD_LEVEL_OBJECT_CUSTOMIZATION *cust = &game_mod_config.level_info[level].objects_info.object_customization[i];

		// The order is the DLL's: TombFlags, HP, then the NEF changes.
		const uint8_t enemy_stock_bits = EnemySaveBits(&current_object_info_array[i]);
		if (cust->tomb_flags != 0xffff) {
			OBJECT_INFO* obj = &current_object_info_array[i];
			const uint16_t tf = cust->tomb_flags;
			obj->intelligent = (tf >> 1) & 1;
			obj->non_lot = (tf >> 2) & 1;
			obj->save_position = (tf >> 3) & 1;
			obj->save_hitpoints = (tf >> 4) & 1;
			obj->save_flags = (tf >> 5) & 1;
			obj->save_anim = (tf >> 6) & 1;
			obj->semi_transparent = (tf >> 7) & 1;
			obj->water_creature = (tf >> 8) & 1;
			obj->using_drawanimating_item = (tf >> 9) & 1;
			obj->HitEffect = (tf >> 10) & 3;
			obj->undead = (tf >> 12) & 1;
			obj->save_mesh = (tf >> 13) & 1;
		}

		if (cust->override_hit_points) {
			current_object_info_array[i].hit_points = cust->hit_points;
		}

		if (cust->nef_flags & NEF_SET_AS_CREATURE) {
			OBJECT_INFO* obj = &current_object_info_array[i];
			if (cust->override_hit_points && cust->hit_points == 0)
				obj->hit_points = 0x30;
			obj->intelligent = 1;
			obj->save_hitpoints = 1;
			obj->save_flags = 1;
			obj->save_anim = 1;
		}

		// TRNG Enemy= NEF_ flags. These land on the slot's flags word, which is
		// this bitfield - see the mapping comment in trng_script_parser.cpp.
		//
		// `undead` is the one that matters most: it is the gate in HitTarget
		// that decides whether Lara's shots subtract anything at all, so a
		// level that makes a demigod mortal (NEF_SET_AS_MORTAL) and gives it a
		// health bar is asking for exactly this bit to be cleared. Without it
		// the enemy simply cannot be hurt, however long you shoot at it.
		if (cust->override_undead) {
			current_object_info_array[i].undead = cust->is_undead ? 1 : 0;
			if (T4P_GETENV("T4P_DEBUG_ENEMY")) {
				fprintf(stderr, "ENEMY: applied slot=%d undead=%d hit_points=%d (level %d)\n",
				        i, (int32_t)current_object_info_array[i].undead,
				        (int32_t)current_object_info_array[i].hit_points, level);
				fflush(stderr);
			}
		}
		if (cust->override_hit_type) {
			current_object_info_array[i].HitEffect = cust->hit_type;
		}

		// Last, as in the DLL: a bridge overrides every change above.
		if (cust->nef_flags & (NEF_SET_AS_BRIDGE_FLAT | NEF_SET_AS_BRIDGE_TILT1 | NEF_SET_AS_BRIDGE_TILT2)) {
			EnemySetAsBridge(&current_object_info_array[i], cust->nef_flags);
			if (T4P_GETENV("T4P_DEBUG_ENEMY")) {
				fprintf(stderr, "ENEMY: slot=%d set as a bridge (nef %#x): stock %s routines, hit_points=%d (level %d)\n",
				        i, (uint32_t)cust->nef_flags,
				        (cust->nef_flags & NEF_SET_AS_BRIDGE_TILT2) ? "TILT2" : (cust->nef_flags & NEF_SET_AS_BRIDGE_TILT1) ? "TILT1" : "FLAT",
				        (int32_t)current_object_info_array[i].hit_points, level);
				fflush(stderr);
			}
		}

		// After every change above (a bridge clears the save bits too): a slot
		// whose save bits changed is remembered with both sets, for the reader of
		// an older build's save.
		const uint8_t enemy_scripted_bits = EnemySaveBits(&current_object_info_array[i]);
		if (enemy_scripted_bits != enemy_stock_bits && enemy_changed_slot_count < 32) {
			enemy_changed_slots[enemy_changed_slot_count].slot = (int16_t)i;
			enemy_changed_slots[enemy_changed_slot_count].stock_bits = enemy_stock_bits;
			enemy_changed_slots[enemy_changed_slot_count].scripted_bits = enemy_scripted_bits;
			enemy_changed_slot_count++;
			if (T4P_GETENV("T4P_DEBUG_ENEMY")) {
				fprintf(stderr, "ENEMY: slot=%d save bits %#x -> %#x (tomb_flags %#x, nef %#x, hit_points=%d, level %d)\n",
				        i, (uint32_t)enemy_stock_bits, (uint32_t)enemy_scripted_bits, (uint32_t)cust->tomb_flags,
				        (uint32_t)cust->nef_flags, (int32_t)current_object_info_array[i].hit_points, level);
				fflush(stderr);
			}
		}

		// NOT save_mesh. `objects[].save_*` decide what sgSaveLevelData WRITES
		// and sgRestoreLevelData READS, so flipping one changes the savegame's
		// item stream layout. Doing it here from `cust->save_mesh` - a field
		// the manifest sets for its own reasons, not only from
		// NEF_SAVE_MESH_VISIBILITY - desynced the restore of an existing save
		// and every item after the first affected one came back as garbage
		// ("Fatal Error: GetBoundsAccurate: item animation data is invalid").
		// If a level ever needs the flag it wants its own override bit AND a
		// savegame-compatibility answer, not a one-liner here.
	}
}

extern MOD_GLOBAL_INFO *get_game_mod_global_info() {
	return &game_mod_config.global_info;
}

MOD_LEVEL_AUDIO_INFO *get_game_mod_level_audio_info(int32_t level) {
	return &game_mod_config.level_info[level].audio_info;
}

MOD_LEVEL_BARS_INFO *get_game_mod_level_bars_info(int32_t level) {
	return &game_mod_config.level_info[level].bars_info;
}

MOD_LEVEL_ENVIRONMENT_INFO *get_game_mod_level_environment_info(int32_t level) {
	return &game_mod_config.level_info[level].environment_info;
}

extern MOD_LEVEL_FONT_INFO *get_game_mod_level_font_info(int32_t level) {
	return &game_mod_config.level_info[level].font_info;
}

extern MOD_LEVEL_CAMERA_INFO *get_game_mod_level_camera_info(int32_t level) {
	return &game_mod_config.level_info[level].camera_info;
}

MOD_LEVEL_CREATURE_INFO *get_game_mod_level_creature_info(int32_t level) {
	return &game_mod_config.level_info[level].creature_info;
}

MOD_LEVEL_GFX_INFO *get_game_mod_level_gfx_info(int32_t level) {
	return &game_mod_config.level_info[level].gfx_info;
}

MOD_LEVEL_LARA_INFO *get_game_mod_level_lara_info(int32_t level) {
	return &game_mod_config.level_info[level].lara_info;
}

MOD_LEVEL_STAT_INFO *get_game_mod_level_stat_info(int32_t level) {
	return &game_mod_config.level_info[level].stat_info;
}

MOD_LEVEL_FLARE_INFO *get_game_mod_level_flare_info(int32_t level) {
	return &game_mod_config.level_info[level].flare_info;
}

MOD_LEVEL_WEAPON_INFO *get_game_mod_level_weapon_info(int32_t level) {
	return &game_mod_config.level_info[level].weapon_info;
}

MOD_LEVEL_AMMO_INFO *get_game_mod_current_lara_ammo_info(MOD_LEVEL_WEAPON_INFO *weapon_info) {
	// Keyed on gun_type; this switched on lara.weapon_item (an ITEM INDEX)
	// until 2026-08-17, which never mattered because the function had no
	// callers - it does now (FireWeapon's hitscan damage).
	switch (lara.gun_type) {
		case WEAPON_REVOLVER:
			return &weapon_info->six_shooter_ammo_info;
		case WEAPON_UZI:
			return &weapon_info->uzi_ammo_info;
		case WEAPON_SHOTGUN:
			if (lara.shotgun_type_carried & W_AMMO1)
				return &weapon_info->shotgun_1_ammo_info;
			else
				return &weapon_info->shotgun_2_ammo_info;
		case WEAPON_GRENADE:
			if (lara.grenade_type_carried & W_AMMO1)
				return &weapon_info->grenade_1_ammo_info;
			else if (lara.grenade_type_carried & W_AMMO2)
				return &weapon_info->grenade_2_ammo_info;
			else
				return &weapon_info->grenade_3_ammo_info;

			break;
		case WEAPON_CROSSBOW:
			if (lara.crossbow_type_carried & W_AMMO1)
				return &weapon_info->crossbow_1_ammo_info;
			else if (lara.crossbow_type_carried & W_AMMO2)
				return &weapon_info->crossbow_2_ammo_info;
			else
				return &weapon_info->crossbow_3_ammo_info;
		default:
			return &weapon_info->pistol_ammo_info;
	}
}

MOD_LEVEL_OBJECTS_INFO *get_game_mod_level_objects_info(int32_t level) {
	return &game_mod_config.level_info[level].objects_info;
}

MOD_LEVEL_OBJECT_CUSTOMIZATION *get_game_mod_level_object_customization_for_slot(int32_t level, int32_t slot) {
	if (slot < NUMBER_OBJECTS) {
		return &get_game_mod_level_objects_info(level)->object_customization[slot];
	} else {
		return nullptr;
	}
}

int16_t get_game_mod_enemy_damage(int32_t slot, int32_t field, int16_t stock) {
	const MOD_LEVEL_OBJECT_CUSTOMIZATION *cust = get_game_mod_level_object_customization_for_slot(gfCurrentLevel, slot);

	if (!cust || !(cust->damage_set & (1 << (field - 1))))
		return stock;

	return field == 1 ? cust->damage_1 : field == 2 ? cust->damage_2 : cust->damage_3;
}

MOD_LEVEL_MISC_INFO *get_game_mod_level_misc_info(int32_t level) {
	return &game_mod_config.level_info[level].misc_info;
}

MOD_LEVEL_STATICS_INFO* get_game_mod_level_statics_info(int32_t level) {
	return &game_mod_config.level_info[level].statics_info;
}

void LoadGameModLevelAudioInfo(const json_t* audio, MOD_LEVEL_AUDIO_INFO* audio_info) {
	READ_JSON_BOOL(new_audio_system, audio, audio_info);
	READ_JSON_BOOL(old_cd_trigger_system, audio, audio_info);

	READ_JSON_SINT32(sample_rate, audio, audio_info);

	// Stock tomb4.exe loops a CD-trigger track only for 105..111 (plus 102 and
	// 97): TriggerNormalCDTrack at 0x44BE20 is `CMP CX,69h / JL; CMP CX,6Fh /
	// JLE`, and TRNG leaves it alone. TREP's "change looped audio track range"
	// patch NOPs the upper test (0x4BE2C..0x4BE3C), which is what the feature
	// extractor detects and reports as `first_looped_audio_track` alone; with
	// the upper bound gone every track from there up loops. So a manifest that
	// names a first track without a last one means "no upper bound", and one
	// that names neither means stock. The old default of 127 for everyone
	// turned Coyote Creek 2's 20-second timed-run cue (track 122) into a
	// background loop that never ended (log 620).
	READ_JSON_SINT16(first_looped_audio_track, audio, audio_info);
	if (json_getProperty(audio, "first_looped_audio_track") && !json_getProperty(audio, "last_looped_audio_track")) {
		audio_info->last_looped_audio_track = 127;
	}
	READ_JSON_SINT16(last_looped_audio_track, audio, audio_info);

	READ_JSON_SINT16(boat_track, audio, audio_info);
	READ_JSON_SINT16(inside_jeep_track, audio, audio_info);
	READ_JSON_SINT16(outside_jeep_track, audio, audio_info);
	READ_JSON_SINT16(secret_track, audio, audio_info);

	READ_JSON_SINT16(lara_hit_sfx_id, audio, audio_info);
	READ_JSON_SINT16(no_ammo_sfx_id, audio, audio_info);
}

void LoadGameModLevelRectColorInfo(const json_t* rect_color, MOD_LEVEL_RECT_COLOR_INFO *rect_color_info) {
	READ_JSON_ARGB(upper_left_color, rect_color, rect_color_info);
	READ_JSON_ARGB(upper_right_color, rect_color, rect_color_info);
	READ_JSON_ARGB(lower_right_color, rect_color, rect_color_info);
	READ_JSON_ARGB(lower_left_color, rect_color, rect_color_info);
}

void LoadGameModLevelBarInfo(const json_t* bar, MOD_LEVEL_BAR_INFO* bar_info) {
	const json_t* lower_rect = json_getProperty(bar, "lower_rect");
	if (lower_rect && JSON_OBJ == json_getType(lower_rect)) {
		LoadGameModLevelRectColorInfo(lower_rect, &bar_info->lower_rect);
		bar_info->manifest_colors = true;
	}

	const json_t* upper_rect = json_getProperty(bar, "upper_rect");
	if (upper_rect && JSON_OBJ == json_getType(upper_rect)) {
		LoadGameModLevelRectColorInfo(upper_rect, &bar_info->upper_rect);
		bar_info->manifest_colors = true;
	}

	const json_t* border_rect = json_getProperty(bar, "border_rect");
	if (border_rect && JSON_OBJ == json_getType(border_rect)) {
		LoadGameModLevelRectColorInfo(border_rect, &bar_info->border_rect);
		bar_info->manifest_colors = true;
	}

	const json_t* background_rect = json_getProperty(bar, "background_rect");
	if (background_rect && JSON_OBJ == json_getType(background_rect)) {
		LoadGameModLevelRectColorInfo(background_rect, &bar_info->background_rect);
		bar_info->manifest_colors = true;
	}

	READ_JSON_UINT32(border_size, bar, bar_info);
	READ_JSON_UINT32(x, bar, bar_info);
	READ_JSON_UINT32(y, bar, bar_info);
	READ_JSON_UINT32(width, bar, bar_info);
	READ_JSON_UINT32(height, bar, bar_info);
	// An explicit manifest position replaces the engine's live formula.
	if (json_getProperty(bar, "x")) bar_info->stock_x = false;
	if (json_getProperty(bar, "y")) bar_info->stock_y = false;
}

void LoadGameModLevelBarsInfo(const json_t* bars, MOD_LEVEL_BARS_INFO *bars_info) {
	const json_t* health_bar_info = json_getProperty(bars, "health_bar");
	if (health_bar_info && JSON_OBJ == json_getType(health_bar_info)) {
		LoadGameModLevelBarInfo(health_bar_info, &bars_info->health_bar);
	}

	const json_t* poison_bar_info = json_getProperty(bars, "poison_bar");
	if (poison_bar_info && JSON_OBJ == json_getType(poison_bar_info)) {
		LoadGameModLevelBarInfo(poison_bar_info, &bars_info->poison_bar);
	}

	const json_t* air_bar_info = json_getProperty(bars, "air_bar");
	if (air_bar_info && JSON_OBJ == json_getType(air_bar_info)) {
		LoadGameModLevelBarInfo(air_bar_info, &bars_info->air_bar);
	}

	const json_t* sprint_bar_info = json_getProperty(bars, "sprint_bar");
	if (sprint_bar_info && JSON_OBJ == json_getType(sprint_bar_info)) {
		LoadGameModLevelBarInfo(sprint_bar_info, &bars_info->sprint_bar);
	}

	const json_t* loading_bar_info = json_getProperty(bars, "loading_bar");
	if (loading_bar_info && JSON_OBJ == json_getType(loading_bar_info)) {
		LoadGameModLevelBarInfo(loading_bar_info, &bars_info->loading_bar);
	}

	const json_t* enemy_bar_info = json_getProperty(bars, "enemy_bar");
	if (enemy_bar_info && JSON_OBJ == json_getType(enemy_bar_info)) {
		LoadGameModLevelBarInfo(enemy_bar_info, &bars_info->enemy_bar);
	}
}

void LoadGameModLevelEnvironmentInfo(const json_t* environment, MOD_LEVEL_ENVIRONMENT_INFO* environment_info) {
	READ_JSON_UINT32(fog_start_range, environment, environment_info);
	READ_JSON_UINT32(fog_end_range, environment, environment_info);
	READ_JSON_UINT32(far_view, environment, environment_info);
	READ_JSON_BOOL(force_train_fog, environment, environment_info);
	READ_JSON_BOOL(disable_distance_limit, environment, environment_info);
	READ_JSON_BOOL(enable_multi_color_fog_bulbs, environment, environment_info);

	READ_JSON_UINT32(room_swamp_flag, environment, environment_info);
	READ_JSON_UINT32(room_cold_flag, environment, environment_info);
	READ_JSON_UINT32(room_damage_flag, environment, environment_info);
}

void LoadGameModLevelFontInfo(const json_t* font, MOD_LEVEL_FONT_INFO* font_info) {
	READ_JSON_STRING(narration_ttf_font, font, font_info);
	READ_JSON_SINT32(custom_glyph_scale_width, font, font_info);
	READ_JSON_SINT32(custom_glyph_scale_height, font, font_info);
	READ_JSON_FLOAT32(custom_vertical_spacing, font, font_info);

	READ_JSON_ARGB(main_font_main_color, font, font_info);
	READ_JSON_ARGB(main_font_fade_color, font, font_info);
	READ_JSON_ARGB(options_title_font_main_color, font, font_info);
	READ_JSON_ARGB(options_title_font_fade_color, font, font_info);
	READ_JSON_ARGB(inventory_title_font_main_color, font, font_info);
	READ_JSON_ARGB(inventory_title_font_fade_color, font, font_info);
	READ_JSON_ARGB(inventory_item_font_main_color, font, font_info);
	READ_JSON_ARGB(inventory_item_font_fade_color, font, font_info);

	READ_JSON_SINT32(narration_classic_font, font, font_info);

	const json_t* char_table = json_getProperty(font, "custom_font_table");
	if (char_table && JSON_ARRAY == json_getType(char_table)) {
		json_t const *char_table_entry;
		int32_t char_table_index = 0;
		for (char_table_entry = json_getChild(char_table); char_table_entry != 0; char_table_entry = json_getSibling(char_table_entry)) {
			if (char_table_index >= CHAR_TABLE_COUNT)
				break;

			READ_JSON_FLOAT32(u, char_table_entry, &font_info->custom_font_table[char_table_index]);
			READ_JSON_FLOAT32(v, char_table_entry, &font_info->custom_font_table[char_table_index]);

			READ_JSON_SINT16(w, char_table_entry, &font_info->custom_font_table[char_table_index]);
			READ_JSON_SINT16(h, char_table_entry, &font_info->custom_font_table[char_table_index]);
			READ_JSON_SINT16(y_offset, char_table_entry, &font_info->custom_font_table[char_table_index]);

			READ_JSON_SINT8(top_shade, char_table_entry, &font_info->custom_font_table[char_table_index]);
			READ_JSON_SINT8(bottom_shade, char_table_entry, &font_info->custom_font_table[char_table_index]);

			char_table_index++;
		}
	}
}

void LoadGameModLevelCameraInfo(const json_t* camera, MOD_LEVEL_CAMERA_INFO* camera_info) {
	READ_JSON_SINT32(chase_camera_distance, camera, camera_info);
	READ_JSON_SINT32(chase_camera_vertical_orientation, camera, camera_info);
	READ_JSON_SINT32(chase_camera_horizontal_orientation, camera, camera_info);

	READ_JSON_SINT32(combat_camera_distance, camera, camera_info);
	READ_JSON_SINT32(combat_camera_vertical_orientation, camera, camera_info);

	READ_JSON_SINT32(look_camera_distance, camera, camera_info);
	READ_JSON_SINT32(look_camera_height, camera, camera_info);

	READ_JSON_SINT32(camera_speed, camera, camera_info);
	READ_JSON_SINT32(add_on_battle_camera_top, camera, camera_info);

	READ_JSON_BOOL(disable_battle_camera, camera, camera_info);
}

typedef struct {
	const char* name;
	int32_t value;
} StringEnumPair;

// Function to map string to enum
int32_t MapStringToEnum(const char* str, const StringEnumPair* table, int32_t default_value) {
	for (int32_t i = 0; table[i].name != NULL; i++) {
		if (strcmp(str, table[i].name) == 0) {
			return table[i].value;
		}
	}
	return default_value;
}

#define READ_JSON_STRING_TO_ENUM(value_name, json, ptr, table, default_value) { \
    const json_t* value_name = json_getProperty(json, #value_name); \
    if (value_name && JSON_TEXT == json_getType(value_name)) { \
        const char* temp_ptr = json_getValue(value_name); \
        ptr = MapStringToEnum(temp_ptr, table, default_value); \
    } \
}

#define READ_JSON_STRING_TO_ENUM_GENERIC(enum_type, value_name, json, ptr, table, default_value) { \
    int32_t temp = default_value; \
    READ_JSON_STRING_TO_ENUM(value_name, json, temp, table, default_value) \
    ptr = (enum_type) temp; \
}

void LoadGameModLevelLaraInfo(const json_t* level, MOD_LEVEL_LARA_INFO *lara_info) {
	static const StringEnumPair hair_type_table[] = {
		{"braid", LARA_HAIR_TYPE_BRAID},
		{"pigtails", LARA_HAIR_TYPE_PIGTAILS},
		{"none", LARA_HAIR_TYPE_NONE},
	};

	READ_JSON_STRING_TO_ENUM_GENERIC(LARA_HAIR_TYPE, hair_type, level, lara_info->hair_type, hair_type_table, lara_info->hair_type);

	READ_JSON_SINT32(hair_gravity, level, lara_info);

	READ_JSON_SINT32(braid_x, level, lara_info);
	READ_JSON_SINT32(braid_y, level, lara_info);
	READ_JSON_SINT32(braid_z, level, lara_info);

	READ_JSON_SINT32(pigtail_left_x, level, lara_info);
	READ_JSON_SINT32(pigtail_left_y, level, lara_info);
	READ_JSON_SINT32(pigtail_left_z, level, lara_info);

	READ_JSON_SINT32(pigtail_right_x, level, lara_info);
	READ_JSON_SINT32(pigtail_right_y, level, lara_info);
	READ_JSON_SINT32(pigtail_right_z, level, lara_info);

	READ_JSON_SINT32(crawlspace_jump_animation, level, lara_info);
	READ_JSON_SINT32(crawlspace_jump_pit_deepness_threshold, level, lara_info);

	READ_JSON_BOOL(use_tr5_swimming_collision, level, lara_info);
	READ_JSON_BOOL(disable_hardcoded_breath_sound, level, lara_info);

	READ_JSON_SINT32(ledge_to_jump_state, level, lara_info);
	READ_JSON_SINT32(ledge_to_down_state, level, lara_info);
}

void LoadGameModLevelCreatureInfo(const json_t* creature, MOD_LEVEL_CREATURE_INFO *creature_info) {
	READ_JSON_BOOL_AND_SET_FLAG(small_scorpion_is_poisonous, creature, creature_info, scorpion_poison_override_found);
	READ_JSON_SINT32(small_scorpion_poison_strength, creature, creature_info);

	READ_JSON_BOOL(use_voncroy_racing_behaviour, creature, creature_info);

	READ_JSON_BOOL(remove_knights_templar_sparks, creature, creature_info);

	READ_JSON_BOOL(remove_ahmet_death_flames, creature, creature_info);
	READ_JSON_BOOL(remove_ahmet_death_loop, creature, creature_info);
	READ_JSON_BOOL(disable_ahmet_heavy_trigger, creature, creature_info);

	READ_JSON_BOOL(remove_mummy_stun_animations, creature, creature_info);

	READ_JSON_BOOL(disable_sentry_flame_attack, creature, creature_info);
}

static void LoadGameModVaporColor(const json_t* entry, const char* name, uint8_t* r, uint8_t* g, uint8_t* b) {
	const json_t* color = json_getProperty(entry, name);
	if (color && JSON_OBJ == json_getType(color)) {
		const json_t* prop;
		prop = json_getProperty(color, "r");
		if (prop && JSON_INTEGER == json_getType(prop))
			*r = (uint8_t)json_getInteger(prop);
		prop = json_getProperty(color, "g");
		if (prop && JSON_INTEGER == json_getType(prop))
			*g = (uint8_t)json_getInteger(prop);
		prop = json_getProperty(color, "b");
		if (prop && JSON_INTEGER == json_getType(prop))
			*b = (uint8_t)json_getInteger(prop);
	}
}

static void LoadGameModVaporTable(const json_t* vapor_info, const char* table_name, MOD_LEVEL_VAPOR_CUSTOMIZATION* table) {
	const json_t* array = json_getProperty(vapor_info, table_name);
	if (!array || JSON_ARRAY != json_getType(array))
		return;

	int32_t index = 0;
	for (const json_t* entry = json_getChild(array); entry != 0; entry = json_getSibling(entry)) {
		if (index >= MAX_VAPOR_OCB_CUSTOMIZATIONS)
			break;

		MOD_LEVEL_VAPOR_CUSTOMIZATION* vapor = &table[index];

		LoadGameModVaporColor(entry, "start_color", &vapor->start_color_r, &vapor->start_color_g, &vapor->start_color_b);
		LoadGameModVaporColor(entry, "end_color", &vapor->end_color_r, &vapor->end_color_g, &vapor->end_color_b);

		READ_JSON_SINT16(start_time, entry, vapor);
		READ_JSON_SINT16(end_time, entry, vapor);
		READ_JSON_SINT16(blending_mode, entry, vapor);
		READ_JSON_SINT16(lifetime, entry, vapor);
		// start_time/end_time/lifetime are single unsigned bytes (0..255) in
		// the original TRNG vapor-emitter customize-object data; a raw value
		// over 127 sign-extends to negative once parsed as int16_t (e.g. this
		// level's own OCB 4 preset has lifetime -56, which is really 200).
		// Undo that by reinterpreting a negative parse as its unsigned-byte
		// equivalent, rather than treating it as invalid data.
		if (vapor->start_time < 0) vapor->start_time += 256;
		if (vapor->end_time < 0) vapor->end_time += 256;
		if (vapor->lifetime < 0) vapor->lifetime += 256;
		READ_JSON_SINT16(size_variation_lower_byte, entry, vapor);
		READ_JSON_SINT16(size_variation_higher_byte, entry, vapor);
		READ_JSON_SINT16(size_multiplier, entry, vapor);
		READ_JSON_SINT16(rotation, entry, vapor);
		READ_JSON_SINT16(flags, entry, vapor);
		READ_JSON_SINT16(sprite_id, entry, vapor);
		READ_JSON_SINT16(horizontal_speed, entry, vapor);
		READ_JSON_SINT16(horizontal_curve, entry, vapor);
		READ_JSON_SINT16(vertical_speed_1, entry, vapor);
		READ_JSON_SINT16(vertical_speed_2, entry, vapor);
		READ_JSON_SINT16(spawn_interval, entry, vapor);
		// the mask byte of `test al,imm8` at 0x436148 (the stub's `push imm8`)
		if (vapor->spawn_interval < 0) vapor->spawn_interval += 256;
		vapor->present = json_getProperty(entry, "spawn_interval") != NULL;

		index++;
	}
}

void LoadGameModLevelGFXInfo(const json_t* gfx, MOD_LEVEL_GFX_INFO *gfx_info) {
	const json_t* vapor_info = json_getProperty(gfx, "vapor_info");
	if (vapor_info && JSON_OBJ == json_getType(vapor_info)) {
		LoadGameModVaporTable(vapor_info, "steam_emitters_for_ocb", gfx_info->steam_emitter_customization_for_OCB);
		LoadGameModVaporTable(vapor_info, "white_smoke_emitters_for_ocb", gfx_info->white_smoke_emitter_customization_for_OCB);
		LoadGameModVaporTable(vapor_info, "black_smoke_emitters_for_ocb", gfx_info->black_smoke_emitter_customization_for_OCB);
	}

	static const StringEnumPair cold_breath_table[] = {
		{"disabled", COLD_BREATH_DISABLED},
		{"enabled_in_cold_rooms_only", COLD_BREATH_ENABLED_IN_COLD_ROOMS},
		{"enabled_outside_and_in_cold_rooms", COLD_BREATH_ENABLED_OUTSIDE_AND_IN_COLD_ROOMS},
	};

	READ_JSON_STRING_TO_ENUM_GENERIC(
	    T4PColdBreath,
	    cold_breath,
	    gfx,
	    gfx_info->cold_breath,
	    cold_breath_table,
	    gfx_info->cold_breath);

	READ_JSON_SINT16(default_envmap_sprite_index, gfx, gfx_info);
	READ_JSON_SINT16(pickup_envmap_sprite_index, gfx, gfx_info);

	const json_t* mirror_customization = json_getProperty(gfx, "mirror_customization");
	if (mirror_customization && JSON_ARRAY == json_getType(mirror_customization)) {
		json_t const* mirror_customization_json;
		int32_t mirror_customization_index = 0;
		for (mirror_customization_json = json_getChild(mirror_customization); mirror_customization_json != 0; mirror_customization_json = json_getSibling(mirror_customization_json)) {
			if (mirror_customization_index >= MAX_MIRRORS - 1)
				break;


			READ_JSON_SINT16(room_number, mirror_customization_json, &gfx_info->mirror_customization[mirror_customization_index]);
			READ_JSON_SINT32(plane_position, mirror_customization_json, &gfx_info->mirror_customization[mirror_customization_index]);

			static const StringEnumPair plane_direction_table[] = {
				{"x", T4_MIR_PLANE_X},
				{"y", T4_MIR_PLANE_Y},
				{"z", T4_MIR_PLANE_Z},
			};
			READ_JSON_STRING_TO_ENUM_GENERIC(
			    T4PlusMirrorDirection,
			    plane_direction,
			    mirror_customization_json,
			    gfx_info->mirror_customization[mirror_customization_index].plane_direction,
			    plane_direction_table,
			    gfx_info->mirror_customization[mirror_customization_index].plane_direction);

			mirror_customization_index++;
		}
	}
}

void LoadGameModObjectCustomizationInfo(const json_t* object_customization_json, MOD_LEVEL_OBJECT_CUSTOMIZATION *object_customization) {
	{
		const json_t* prop = json_getProperty(object_customization_json, "hit_points");
		if (prop && JSON_INTEGER == json_getType(prop)) {
			(object_customization)->override_hit_points = true;
			(object_customization)->hit_points = (int32_t)json_getInteger(prop);
		}
	};

	READ_JSON_SINT32(damage_1, object_customization_json, object_customization);
	READ_JSON_SINT32(damage_2, object_customization_json, object_customization);
	READ_JSON_SINT32(damage_3, object_customization_json, object_customization);
}

void LoadGameModLevelObjectsInfo(const json_t* objects, MOD_LEVEL_OBJECTS_INFO* objects_info) {
	READ_JSON_SINT16(lara_slot, objects, objects_info);

	READ_JSON_SINT16(lara_pistols_animations_slot, objects, objects_info);
	READ_JSON_SINT16(lara_uzi_animations_slot, objects, objects_info);
	READ_JSON_SINT16(lara_shotgun_animations_slot, objects, objects_info);
	READ_JSON_SINT16(lara_crossbow_animations_slot, objects, objects_info);
	READ_JSON_SINT16(lara_grenade_gun_animations_slot, objects, objects_info);
	READ_JSON_SINT16(lara_revolver_animations_slot, objects, objects_info);
	READ_JSON_SINT16(lara_flare_animations_slot, objects, objects_info);

	READ_JSON_SINT16(lara_skin_slot, objects, objects_info);
	READ_JSON_SINT16(lara_skin_joints_slot, objects, objects_info);
	READ_JSON_SINT16(lara_scream_slot, objects, objects_info);
	READ_JSON_SINT16(lara_crossbow_laser, objects, objects_info);
	READ_JSON_SINT16(lara_revolver_laser, objects, objects_info);

	READ_JSON_SINT16(lara_holsters, objects, objects_info);
	READ_JSON_SINT16(lara_holsters_pistols, objects, objects_info);
	READ_JSON_SINT16(lara_holsters_uzis, objects, objects_info);
	READ_JSON_SINT16(lara_holsters_revolver, objects, objects_info);

	READ_JSON_SINT16(lara_hair_slot, objects, objects_info);

	READ_JSON_SINT16(motorbike_slot, objects, objects_info);
	READ_JSON_SINT16(jeep_slot, objects, objects_info);
	READ_JSON_SINT16(motorbike_extra_slot, objects, objects_info);
	READ_JSON_SINT16(jeep_extra_slot, objects, objects_info);

	READ_JSON_SINT16(meshswap_1_slot, objects, objects_info);
	READ_JSON_SINT16(meshswap_2_slot, objects, objects_info);
	READ_JSON_SINT16(meshswap_3_slot, objects, objects_info);
	READ_JSON_SINT16(bubbles_slot, objects, objects_info);
	READ_JSON_SINT16(default_sprites_slot, objects, objects_info);

	READ_JSON_SINT16(horizon_slot, objects, objects_info);
	READ_JSON_SINT16(sky_graphics_slot, objects, objects_info);
	READ_JSON_SINT16(binocular_graphics_slot, objects, objects_info);
	READ_JSON_SINT16(target_graphics_slot, objects, objects_info);

	READ_JSON_SINT16(nitrous_oxide_feeder_slot, objects, objects_info);
	READ_JSON_SINT16(jeep_key_slot, objects, objects_info);

	READ_JSON_SINT16(darts_interval, objects, objects_info);
	READ_JSON_SINT16(darts_speed, objects, objects_info);
	READ_JSON_SINT16(falling_block_timer, objects, objects_info);
	READ_JSON_SINT16(falling_block_tremble, objects, objects_info);

	READ_JSON_UINT32(raising_block_1_height, objects, objects_info);
	READ_JSON_UINT32(raising_block_2_height, objects, objects_info);

	READ_JSON_SINT16(whitelight_teleport_ocb, objects, objects_info);

	const json_t *object_customization = json_getProperty(objects, "object_customization");
	if (object_customization && JSON_ARRAY == json_getType(object_customization)) {
		json_t const* object_customization_json;
		for (object_customization_json = json_getChild(object_customization); object_customization_json != 0; object_customization_json = json_getSibling(object_customization_json)) {
			int32_t object_customization_index = -1;
			const json_t* prop = json_getProperty(object_customization_json, "object_id");
			if (prop && JSON_INTEGER == json_getType(prop)) {
				object_customization_index = (int32_t)json_getInteger(prop);
			}

			if (object_customization_index >= NUMBER_OBJECTS || object_customization_index < 0)
				break;

			LoadGameModObjectCustomizationInfo(object_customization_json, &objects_info->object_customization[object_customization_index]);

			object_customization_index++;
		}
	}
}

void LoadGameModLevelMiscInfo(const json_t *misc, MOD_LEVEL_MISC_INFO *misc_info) {
	READ_JSON_INTEGER_CAST(override_fog_mode, misc, misc_info, T4POverrideFogMode);
	READ_JSON_INTEGER_CAST(rain_type, misc, misc_info, T4PWeatherType);
	READ_JSON_INTEGER_CAST(snow_type, misc, misc_info, T4PWeatherType);

	READ_JSON_BOOL(draw_legend_on_flyby, misc, misc_info);
	READ_JSON_UINT32(legend_timer, misc, misc_info);
	READ_JSON_BOOL(lara_impales_on_spikes, misc, misc_info);
	READ_JSON_BOOL(enable_ricochet_sound_effect, misc, misc_info);
	READ_JSON_BOOL(caption_scripted_pickups, misc, misc_info);
	READ_JSON_BOOL(enable_smashing_and_killing_rolling_balls, misc, misc_info);
	READ_JSON_BOOL(enable_standing_pushables, misc, misc_info);
	READ_JSON_BOOL(darts_poison_fix, misc, misc_info);
	READ_JSON_BOOL(disable_motorbike_headlights, misc, misc_info);
	READ_JSON_BOOL(always_exit_from_statistics_screen, misc, misc_info);

	// TREP
	READ_JSON_BOOL(trep_switch_maker, misc, misc_info);

	READ_JSON_SINT32(trep_switch_on_ocb_1_anim, misc, misc_info);
	READ_JSON_SINT32(trep_switch_off_ocb_1_anim, misc, misc_info);
	READ_JSON_SINT32(trep_switch_on_ocb_2_anim, misc, misc_info);
	READ_JSON_SINT32(trep_switch_off_ocb_2_anim, misc, misc_info);
	READ_JSON_SINT32(trep_switch_on_ocb_3_anim, misc, misc_info);
	READ_JSON_SINT32(trep_switch_off_ocb_3_anim, misc, misc_info);
	READ_JSON_SINT32(trep_switch_on_ocb_4_anim, misc, misc_info);
	READ_JSON_SINT32(trep_switch_off_ocb_4_anim, misc, misc_info);
	READ_JSON_SINT32(trep_switch_on_ocb_5_anim, misc, misc_info);
	READ_JSON_SINT32(trep_switch_off_ocb_5_anim, misc, misc_info);
	READ_JSON_SINT32(trep_switch_on_ocb_6_anim, misc, misc_info);
	READ_JSON_SINT32(trep_switch_off_ocb_6_anim, misc, misc_info);

	READ_JSON_BOOL(enable_teeth_spikes_kill_enemies, misc, misc_info);
}

void LoadGameModLevelStatInfo(const json_t* stats, MOD_LEVEL_STAT_INFO* stat_info) {
	READ_JSON_UINT32(secret_count, stats, stat_info);

	int32_t equipment_modifier_index = 0;
	const json_t* equipment_modifiers = json_getProperty(stats, "equipment_modifiers");
	if (equipment_modifiers && JSON_ARRAY == json_getType(equipment_modifiers)) {
		const json_t* equipment_modifier;
		for (equipment_modifier = json_getChild(equipment_modifiers); equipment_modifier != nullptr; equipment_modifier = json_getSibling(equipment_modifier)) {
			if (equipment_modifier_index >= MAX_EQUIPMENT_MODIFIERS) {
				break;
			}

			MOD_EQUIPMENT_MODIFIER* mod_equipment_modifier = &stat_info->equipment_modifiers[equipment_modifier_index];

			READ_JSON_SINT32(object_id, equipment_modifier, mod_equipment_modifier);
			READ_JSON_SINT32(amount, equipment_modifier, mod_equipment_modifier);

			equipment_modifier_index++;
		}
	}
}

void LoadGameModLevelWeaponInfo(const json_t* stats, MOD_LEVEL_WEAPON_INFO* weapon_info) {

}

void LoadGameModLevel(const json_t *level, MOD_LEVEL_INFO *level_info) {
	const json_t* audio_info = json_getProperty(level, "audio_info");
	if (audio_info && JSON_OBJ == json_getType(audio_info)) {
		LoadGameModLevelAudioInfo(audio_info, &level_info->audio_info);
	}

	const json_t* bars_info = json_getProperty(level, "bars_info");
	if (bars_info && JSON_OBJ == json_getType(bars_info)) {
		LoadGameModLevelBarsInfo(bars_info, &level_info->bars_info);
	}

	const json_t* camera_info = json_getProperty(level, "camera_info");
	if (camera_info && JSON_OBJ == json_getType(camera_info)) {
		LoadGameModLevelCameraInfo(camera_info, &level_info->camera_info);
	}

	const json_t* environment_info = json_getProperty(level, "environment_info");
	if (environment_info && JSON_OBJ == json_getType(environment_info)) {
		LoadGameModLevelEnvironmentInfo(environment_info, &level_info->environment_info);
	}

	const json_t* font_info = json_getProperty(level, "font_info");
	if (font_info && JSON_OBJ == json_getType(font_info)) {
		LoadGameModLevelFontInfo(font_info, &level_info->font_info);
	}

	const json_t* lara_info = json_getProperty(level, "lara_info");
	if (lara_info && JSON_OBJ == json_getType(lara_info)) {
		LoadGameModLevelLaraInfo(lara_info, &level_info->lara_info);
	}

	const json_t* creature_info = json_getProperty(level, "creature_info");
	if (creature_info && JSON_OBJ == json_getType(creature_info)) {
		LoadGameModLevelCreatureInfo(creature_info, &level_info->creature_info);
	}

	const json_t* gfx_info = json_getProperty(level, "gfx_info");
	if (gfx_info && JSON_OBJ == json_getType(gfx_info)) {
		LoadGameModLevelGFXInfo(gfx_info, &level_info->gfx_info);
	}

	const json_t* objects_info = json_getProperty(level, "objects_info");
	if (objects_info && JSON_OBJ == json_getType(objects_info)) {
		LoadGameModLevelObjectsInfo(objects_info, &level_info->objects_info);
	}

	const json_t* stat_info = json_getProperty(level, "stat_info");
	if (stat_info && JSON_OBJ == json_getType(stat_info)) {
		LoadGameModLevelStatInfo(stat_info, &level_info->stat_info);
	}

	const json_t* weapon_info = json_getProperty(level, "weapon_info");
	if (weapon_info && JSON_OBJ == json_getType(weapon_info)) {
		LoadGameModLevelWeaponInfo(weapon_info, &level_info->weapon_info);
	}

	const json_t* misc_info = json_getProperty(level, "misc_info");
	if (misc_info && JSON_OBJ == json_getType(misc_info)) {
		LoadGameModLevelMiscInfo(misc_info, &level_info->misc_info);
	}
}

void SetupDefaultFontInfoForLevel(MOD_LEVEL_INFO* level_info) {
	level_info->font_info.custom_glyph_scale_width = 512;
	level_info->font_info.custom_glyph_scale_height = 240;
	level_info->font_info.custom_vertical_spacing = 0.075f;

	level_info->font_info.main_font_main_color = 0xff808080;
	level_info->font_info.main_font_fade_color = 0xff808080;

	level_info->font_info.options_title_font_main_color = 0xffc08040;
	level_info->font_info.options_title_font_fade_color = 0xff401000;

	level_info->font_info.inventory_title_font_main_color = 0xffe0c000;
	level_info->font_info.inventory_title_font_fade_color = 0xff402000;

	level_info->font_info.inventory_item_font_main_color = 0xff808080;
	level_info->font_info.inventory_item_font_fade_color = 0xff101010;

	memcpy(level_info->font_info.custom_font_table, DEFAULT_CHAR_TABLE, sizeof(CHARDEF) * CHAR_TABLE_COUNT);
}

void SetupDefaultSlotInfoForLevel(MOD_LEVEL_INFO* level_info) {
	for (int32_t i = 0; i < NUMBER_OBJECTS; i++) {
		level_info->objects_info.slot_override[i] = i;
	}
}

void SetupDefaultStaticsInfoForLevel(MOD_LEVEL_INFO* level_info) {
	for (int32_t i = 0; i < NUMBER_STATIC_OBJECTS; i++) {
		if (i >= SHATTER0) {
			if (i <= SHATTER9) {
				level_info->statics_info.static_info[i].large_objects_can_shatter = true;
				level_info->statics_info.static_info[i].creatures_can_shatter = true;
				level_info->statics_info.static_info[i].record_shatter_state_in_savegames = true;
			}
			if (i < SHATTER8) {
				level_info->statics_info.static_info[i].lara_guns_can_shatter = true;
			}
		}

		level_info->statics_info.static_info[i].shatter_sound_id = SFX_HIT_ROCK;
		level_info->statics_info.static_info[i].hard_collision = false;
	}
}

void SetupDefaultWeaponInfoForLevel(MOD_LEVEL_INFO* level_info) {
	// Pistols
	level_info->weapon_info.pistol_ammo_info.damage = 1;
	level_info->weapon_info.pistol_ammo_info.fire_rate = 9;
	level_info->weapon_info.pistol_ammo_info.dispertion = 1456;
	level_info->weapon_info.pistol_ammo_info.flash_duration = 3;

	level_info->weapon_info.pistol_ammo_info.weapon_pickup_amount = 40;
	level_info->weapon_info.pistol_ammo_info.ammo_pickup_amount = 40;

	level_info->weapon_info.pistol_ammo_info.add_pistol_shell = true;

	// Uzis
	level_info->weapon_info.uzi_ammo_info.damage = 1;
	level_info->weapon_info.uzi_ammo_info.fire_rate = 3;
	level_info->weapon_info.uzi_ammo_info.dispertion = 1456;
	level_info->weapon_info.uzi_ammo_info.flash_duration = 3;

	level_info->weapon_info.uzi_ammo_info.weapon_pickup_amount = 30;
	level_info->weapon_info.uzi_ammo_info.ammo_pickup_amount = 30;

	level_info->weapon_info.uzi_ammo_info.add_pistol_shell = true;

	// Six-Shooter
	level_info->weapon_info.six_shooter_ammo_info.damage = 21;
	level_info->weapon_info.six_shooter_ammo_info.fire_rate = 16;
	level_info->weapon_info.six_shooter_ammo_info.dispertion = 728;
	level_info->weapon_info.six_shooter_ammo_info.flash_duration = 3;

	level_info->weapon_info.six_shooter_ammo_info.weapon_pickup_amount = 6;
	level_info->weapon_info.six_shooter_ammo_info.ammo_pickup_amount = 6;

	// Shotgun (Normal ammo)
	level_info->weapon_info.shotgun_1_ammo_info.shots = 6;
	level_info->weapon_info.shotgun_1_ammo_info.damage = 3;
	level_info->weapon_info.shotgun_1_ammo_info.fire_rate = 32;
	level_info->weapon_info.shotgun_1_ammo_info.dispertion = 0; // TODO: softcode wideshot vs normal support
	level_info->weapon_info.shotgun_1_ammo_info.flash_duration = 3;

	level_info->weapon_info.shotgun_1_ammo_info.weapon_pickup_amount = 6;
	level_info->weapon_info.shotgun_1_ammo_info.ammo_pickup_amount = 6;

	level_info->weapon_info.shotgun_1_ammo_info.add_shotgun_shell = true;

	// Shotgun (Wideshot ammo)
	level_info->weapon_info.shotgun_2_ammo_info.shots = 6;
	level_info->weapon_info.shotgun_2_ammo_info.damage = 3;
	level_info->weapon_info.shotgun_2_ammo_info.fire_rate = 32;
	level_info->weapon_info.shotgun_2_ammo_info.dispertion = 0; // TODO: softcode wideshot vs normal support
	level_info->weapon_info.shotgun_2_ammo_info.flash_duration = 3;

	level_info->weapon_info.shotgun_2_ammo_info.weapon_pickup_amount = 6;
	level_info->weapon_info.shotgun_2_ammo_info.ammo_pickup_amount = 6;

	level_info->weapon_info.shotgun_2_ammo_info.add_shotgun_shell = true;

	// Grenade gun
	// Normal
	level_info->weapon_info.grenade_1_ammo_info.shots = 1;
	level_info->weapon_info.grenade_1_ammo_info.damage = 20;

	level_info->weapon_info.grenade_1_ammo_info.dispertion = 1456;

	// Super
	level_info->weapon_info.grenade_2_ammo_info.shots = 1;
	level_info->weapon_info.grenade_2_ammo_info.damage = 20;

	level_info->weapon_info.grenade_2_ammo_info.dispertion = 1456;

	// Flash
	level_info->weapon_info.grenade_3_ammo_info.shots = 1;
	level_info->weapon_info.grenade_3_ammo_info.damage = 20;

	level_info->weapon_info.grenade_3_ammo_info.dispertion = 1456;

	// Crossbow
	// Normal
	level_info->weapon_info.crossbow_1_ammo_info.shots = 1;
	level_info->weapon_info.crossbow_1_ammo_info.damage = 5;

	level_info->weapon_info.crossbow_1_ammo_info.dispertion = 1456;

	// Poison
	level_info->weapon_info.crossbow_2_ammo_info.shots = 1;
	level_info->weapon_info.crossbow_2_ammo_info.damage = 5;
	level_info->weapon_info.crossbow_2_ammo_info.explosion_damage = 1;   // TRNG: the poison a bolt leaves, per tick (log 1060)

	level_info->weapon_info.crossbow_2_ammo_info.dispertion = 1456;

	// Explosive
	level_info->weapon_info.crossbow_3_ammo_info.shots = 1;
	level_info->weapon_info.crossbow_3_ammo_info.damage = 5;

	level_info->weapon_info.crossbow_3_ammo_info.dispertion = 1456;


}

void SetupDefaultObjectInfoForLevel(MOD_LEVEL_INFO* level_info) {

	MOD_LEVEL_OBJECT_CUSTOMIZATION *level_object_customization = level_info->objects_info.object_customization;

	for (int32_t i = 0; i < NUMBER_OBJECTS; i++) {
		MOD_LEVEL_OBJECT_CUSTOMIZATION* cust = &level_object_customization[i];
		cust->hit_points = INFINITE_HEALTH;
		cust->damage_1 = 0;
		cust->damage_2 = 0;
		cust->damage_3 = 0;
		cust->damage_set = 0;
		cust->override_hit_points = false;
		cust->override_hit_type = false;
		// Must be reset here with its siblings. These are bitfields in a struct
		// whose other members carry default member initialisers, so an
		// un-listed bit is NOT reliably zero - leaving `override_undead` out
		// made T4PlusSetupObjectsForLevel clear `undead` on a dozen slots that
		// no script had said anything about, skeletons and mummies among them.
		cust->override_undead = false;
		cust->is_undead = false;
		cust->death_animation = -1;
		cust->explode_immediately = false;
		cust->explode_after_death_animation = false;
		cust->hit_type = HIT_NONE;
		cust->explosive_death_only = false;
		cust->non_target = false;
		cust->nef_flags = 0;
		cust->tomb_flags = 0xffff;
	}

	// Trap damages the Enemy= command can override (ABC's "Violent Night"
	// sets PLOUGH to 1000 and COG to 80). Defaults are the stock constants
	// their control/collision routines used to hard-code.
	level_object_customization[PLOUGH].damage_1 = 50;
	level_object_customization[COG].damage_1 = 10;

	level_object_customization[SKELETON].damage_1 = 80;

	level_object_customization[BADDY_1].damage_1 = 15;
	level_object_customization[BADDY_1].damage_2 = 120;

	level_object_customization[BADDY_2].damage_1 = 15;
	level_object_customization[BADDY_2].damage_2 = 120;

	level_object_customization[SETHA].damage_1 = 200;
	level_object_customization[SETHA].damage_2 = 250;

	level_object_customization[MUMMY].damage_1 = 100;

	level_object_customization[SPHINX].damage_1 = 200;

	level_object_customization[CROCODILE].damage_1 = 120;

	level_object_customization[HORSEMAN].damage_1 = 10; //TODO
	level_object_customization[HORSEMAN].damage_2 = 20; // TODO
	level_object_customization[HORSEMAN].damage_3 = 150; // TODO

	level_object_customization[SCORPION].damage_1 = 120;

	level_object_customization[TROOPS].damage_1 = 23;
	level_object_customization[TROOPS].damage_2 = 15;

	level_object_customization[KNIGHTS_TEMPLAR].damage_1 = 120;

	level_object_customization[HORSE].damage_1 = 150; // TODO
	level_object_customization[HORSE].damage_2 = 250; // TODO
	level_object_customization[HORSE].damage_3 = 100; // TODO

	level_object_customization[BABOON_NORMAL].damage_1 = 70;
	level_object_customization[WILD_BOAR].damage_1 = 30;

	level_object_customization[HARPY].damage_1 = 10;
	level_object_customization[HARPY].damage_2 = 100;

	level_object_customization[LITTLE_BEETLE].damage_1 = 1;

	// TRNG's fish (log 928): "Damage of single fish", the DLL's word 0x1015321a.
	level_object_customization[FISH_EMITTER].damage_1 = 5;

	// TRNG's frogman harpoon (log 1061): "DamageUomoRana", the DLL's word 0x10153218.
	level_object_customization[FROG_MAN_HARPOON].damage_1 = 120;

	// TRNG's mini-sub torpedo (log 1102): "DamageTorpedo", 100 (manual: Enemy= 488). A hit
	// costs this plus TR5's own 200.
	level_object_customization[SUB_MARINE_MISSLE].damage_1 = 100;

	level_object_customization[BIG_BEETLE].damage_1 = 50;

	//level_object_customization[WRAITH1].damage_1 = ?;
	//level_object_customization[WRAITH2].damage_1 = ?;
	//level_object_customization[WRAITH3].damage_1 = ?;
	//level_object_customization[WRAITH4].damage_1 = ?;

	level_object_customization[BAT].damage_1 = 2;

	level_object_customization[DOG].damage_1 = 10;
	level_object_customization[DOG].damage_2 = 20;

	level_object_customization[HAMMERHEAD].damage_1 = 120;

	level_object_customization[SAS].damage_1 = 15;
	// Any blast that reaches Lara, her own included (DoGrenadeDamageOnBaddie).
	level_object_customization[SAS].damage_2 = 50;

	level_object_customization[AHMET].damage_1 = 80;
	level_object_customization[AHMET].damage_2 = 120;

	level_object_customization[LARA_DOUBLE].damage_1 = 1000;

	level_object_customization[SMALL_SCORPION].damage_1 = 20;

	level_object_customization[FISH].damage_1 = 3;

	level_object_customization[DARTS].damage_1 = 25;

	level_object_customization[FALLING_CEILING].damage_1 = 300;

	level_object_customization[ROLLINGBALL].damage_1 = 8;

	level_object_customization[TEETH_SPIKES].damage_1 = 8;

	// Fill in the rest...

	level_object_customization[SENTRY_GUN].damage_1 = 5;

	// The hydra's bite - TRNG's own default for its slot (DLL 0x10153226, the
	// manual's DAMAGE list: "484: HYDRA ... Default=120").
	level_object_customization[HYDRA].damage_1 = 120;
}

void SetupDefaultBarsInfoForLevel(MOD_LEVEL_INFO* level_info) {
	// White: the frame of tomb4's own DoBar (0x47B316 `or ecx,-1`). These rect
	// colours are only drawn for a bar the MANIFEST colours (DoBarCustom); a bar
	// without manifest colours goes through the game's own DoBar (drawbars.cpp,
	// log 752).
	//
	// This was "gold, a little darker along the bottom - the classic TR4
	// border" from log 174 until log 752, measured off a reference frame of
	// Movement At The Monastery. That frame showed FLEP's "Stylish static bars"
	// with that game's own border tints (c49228 / d8b62e / 9b6f2d / 3c3c3c),
	// not anything stock - and every game got it.
	const uint32_t BORDER_COLOR_TOP = 0xffffffff;
	const uint32_t BORDER_COLOR_BOTTOM = 0xffffffff;
	const uint32_t BACKGROUND_COLOR = 0xff000000;
	const uint32_t BORDER_SIZE = 1;

	// Health
	const uint32_t HEALTH_BAR_COLOR = 0xffff0000;
	const uint32_t HEALTH_BAR_FADE = 0xff000000;

	level_info->bars_info.health_bar.x = 8;
	level_info->bars_info.health_bar.y = 8;
	level_info->bars_info.health_bar.width = 150;
	level_info->bars_info.health_bar.height = 12;

	level_info->bars_info.health_bar.border_rect.upper_left_color = BORDER_COLOR_TOP;
	level_info->bars_info.health_bar.border_rect.upper_right_color = BORDER_COLOR_TOP;
	level_info->bars_info.health_bar.border_rect.lower_right_color = BORDER_COLOR_BOTTOM;
	level_info->bars_info.health_bar.border_rect.lower_left_color = BORDER_COLOR_BOTTOM;

	level_info->bars_info.health_bar.background_rect.upper_left_color = BACKGROUND_COLOR;
	level_info->bars_info.health_bar.background_rect.upper_right_color = BACKGROUND_COLOR;
	level_info->bars_info.health_bar.background_rect.lower_right_color = BACKGROUND_COLOR;
	level_info->bars_info.health_bar.background_rect.lower_left_color = BACKGROUND_COLOR;

	level_info->bars_info.health_bar.border_size = BORDER_SIZE;

	level_info->bars_info.health_bar.lower_rect.upper_left_color = HEALTH_BAR_COLOR;
	level_info->bars_info.health_bar.lower_rect.upper_right_color = HEALTH_BAR_COLOR;
	level_info->bars_info.health_bar.lower_rect.lower_right_color = HEALTH_BAR_FADE;
	level_info->bars_info.health_bar.lower_rect.lower_left_color = HEALTH_BAR_FADE;

	level_info->bars_info.health_bar.upper_rect.upper_left_color = HEALTH_BAR_FADE;
	level_info->bars_info.health_bar.upper_rect.upper_right_color = HEALTH_BAR_FADE;
	level_info->bars_info.health_bar.upper_rect.lower_right_color = HEALTH_BAR_COLOR;
	level_info->bars_info.health_bar.upper_rect.lower_left_color = HEALTH_BAR_COLOR;

	// Poisoned
	const uint32_t POISON_BAR_COLOR = 0xffffff00;
	const uint32_t POISON_BAR_FADE = 0xff000000;

	level_info->bars_info.poison_bar.x = 8;
	level_info->bars_info.poison_bar.y = 8;
	level_info->bars_info.poison_bar.width = 150;
	level_info->bars_info.poison_bar.height = 12;

	level_info->bars_info.poison_bar.border_rect.upper_left_color = BORDER_COLOR_TOP;
	level_info->bars_info.poison_bar.border_rect.upper_right_color = BORDER_COLOR_TOP;
	level_info->bars_info.poison_bar.border_rect.lower_right_color = BORDER_COLOR_BOTTOM;
	level_info->bars_info.poison_bar.border_rect.lower_left_color = BORDER_COLOR_BOTTOM;

	level_info->bars_info.poison_bar.background_rect.upper_left_color = BACKGROUND_COLOR;
	level_info->bars_info.poison_bar.background_rect.upper_right_color = BACKGROUND_COLOR;
	level_info->bars_info.poison_bar.background_rect.lower_right_color = BACKGROUND_COLOR;
	level_info->bars_info.poison_bar.background_rect.lower_left_color = BACKGROUND_COLOR;

	level_info->bars_info.poison_bar.border_size = BORDER_SIZE;

	level_info->bars_info.poison_bar.lower_rect.upper_left_color = POISON_BAR_COLOR;
	level_info->bars_info.poison_bar.lower_rect.upper_right_color = POISON_BAR_COLOR;
	level_info->bars_info.poison_bar.lower_rect.lower_right_color = POISON_BAR_FADE;
	level_info->bars_info.poison_bar.lower_rect.lower_left_color = POISON_BAR_FADE;

	level_info->bars_info.poison_bar.upper_rect.upper_left_color = POISON_BAR_FADE;
	level_info->bars_info.poison_bar.upper_rect.upper_right_color = POISON_BAR_FADE;
	level_info->bars_info.poison_bar.upper_rect.lower_right_color = POISON_BAR_COLOR;
	level_info->bars_info.poison_bar.upper_rect.lower_left_color = POISON_BAR_COLOR;

	// Air
	const uint32_t AIR_BAR_COLOR = 0xff0000ff;
	const uint32_t AIR_BAR_FADE = 0xff000000;

	level_info->bars_info.air_bar.x = 8;
	level_info->bars_info.air_bar.y = 25;
	level_info->bars_info.air_bar.width = 150;
	level_info->bars_info.air_bar.height = 12;

	level_info->bars_info.air_bar.border_rect.upper_left_color = BORDER_COLOR_TOP;
	level_info->bars_info.air_bar.border_rect.upper_right_color = BORDER_COLOR_TOP;
	level_info->bars_info.air_bar.border_rect.lower_right_color = BORDER_COLOR_BOTTOM;
	level_info->bars_info.air_bar.border_rect.lower_left_color = BORDER_COLOR_BOTTOM;

	level_info->bars_info.air_bar.background_rect.upper_left_color = BACKGROUND_COLOR;
	level_info->bars_info.air_bar.background_rect.upper_right_color = BACKGROUND_COLOR;
	level_info->bars_info.air_bar.background_rect.lower_right_color = BACKGROUND_COLOR;
	level_info->bars_info.air_bar.background_rect.lower_left_color = BACKGROUND_COLOR;

	level_info->bars_info.air_bar.border_size = BORDER_SIZE;

	level_info->bars_info.air_bar.lower_rect.upper_left_color = AIR_BAR_COLOR;
	level_info->bars_info.air_bar.lower_rect.upper_right_color = AIR_BAR_COLOR;
	level_info->bars_info.air_bar.lower_rect.lower_right_color = AIR_BAR_FADE;
	level_info->bars_info.air_bar.lower_rect.lower_left_color = AIR_BAR_FADE;

	level_info->bars_info.air_bar.upper_rect.upper_left_color = AIR_BAR_FADE;
	level_info->bars_info.air_bar.upper_rect.upper_right_color = AIR_BAR_FADE;
	level_info->bars_info.air_bar.upper_rect.lower_right_color = AIR_BAR_COLOR;
	level_info->bars_info.air_bar.upper_rect.lower_left_color = AIR_BAR_COLOR;

	// Sprint
	const uint32_t SPRINT_BAR_COLOR = 0xff00ff00;
	const uint32_t SPRINT_BAR_FADE = 0xff000000;

	level_info->bars_info.sprint_bar.x = 8;
	level_info->bars_info.sprint_bar.y = 8;
	level_info->bars_info.sprint_bar.width = 150;
	level_info->bars_info.sprint_bar.height = 12;

	level_info->bars_info.sprint_bar.border_rect.upper_left_color = BORDER_COLOR_TOP;
	level_info->bars_info.sprint_bar.border_rect.upper_right_color = BORDER_COLOR_TOP;
	level_info->bars_info.sprint_bar.border_rect.lower_right_color = BORDER_COLOR_BOTTOM;
	level_info->bars_info.sprint_bar.border_rect.lower_left_color = BORDER_COLOR_BOTTOM;

	level_info->bars_info.sprint_bar.background_rect.upper_left_color = BACKGROUND_COLOR;
	level_info->bars_info.sprint_bar.background_rect.upper_right_color = BACKGROUND_COLOR;
	level_info->bars_info.sprint_bar.background_rect.lower_right_color = BACKGROUND_COLOR;
	level_info->bars_info.sprint_bar.background_rect.lower_left_color = BACKGROUND_COLOR;

	level_info->bars_info.sprint_bar.border_size = BORDER_SIZE;

	level_info->bars_info.sprint_bar.lower_rect.upper_left_color = SPRINT_BAR_COLOR;
	level_info->bars_info.sprint_bar.lower_rect.upper_right_color = SPRINT_BAR_COLOR;
	level_info->bars_info.sprint_bar.lower_rect.lower_right_color = SPRINT_BAR_FADE;
	level_info->bars_info.sprint_bar.lower_rect.lower_left_color = SPRINT_BAR_FADE;

	level_info->bars_info.sprint_bar.upper_rect.upper_left_color = SPRINT_BAR_FADE;
	level_info->bars_info.sprint_bar.upper_rect.upper_right_color = SPRINT_BAR_FADE;
	level_info->bars_info.sprint_bar.upper_rect.lower_right_color = SPRINT_BAR_COLOR;
	level_info->bars_info.sprint_bar.upper_rect.lower_left_color = SPRINT_BAR_COLOR;

	// Loading
	const uint32_t LOADING_BAR_COLOR = 0xff9f1f80;
	const uint32_t LOADING_BAR_FADE = 0xff000000;

	level_info->bars_info.loading_bar.border_rect.upper_left_color = BORDER_COLOR_TOP;
	level_info->bars_info.loading_bar.border_rect.upper_right_color = BORDER_COLOR_TOP;
	level_info->bars_info.loading_bar.border_rect.lower_right_color = BORDER_COLOR_BOTTOM;
	level_info->bars_info.loading_bar.border_rect.lower_left_color = BORDER_COLOR_BOTTOM;

	level_info->bars_info.loading_bar.background_rect.upper_left_color = BACKGROUND_COLOR;
	level_info->bars_info.loading_bar.background_rect.upper_right_color = BACKGROUND_COLOR;
	level_info->bars_info.loading_bar.background_rect.lower_right_color = BACKGROUND_COLOR;
	level_info->bars_info.loading_bar.background_rect.lower_left_color = BACKGROUND_COLOR;

	level_info->bars_info.loading_bar.border_size = BORDER_SIZE;

	level_info->bars_info.loading_bar.lower_rect.upper_left_color = LOADING_BAR_COLOR;
	level_info->bars_info.loading_bar.lower_rect.upper_right_color = LOADING_BAR_COLOR;
	level_info->bars_info.loading_bar.lower_rect.lower_right_color = LOADING_BAR_FADE;
	level_info->bars_info.loading_bar.lower_rect.lower_left_color = LOADING_BAR_FADE;

	level_info->bars_info.loading_bar.upper_rect.upper_left_color = LOADING_BAR_FADE;
	level_info->bars_info.loading_bar.upper_rect.upper_right_color = LOADING_BAR_FADE;
	level_info->bars_info.loading_bar.upper_rect.lower_right_color = LOADING_BAR_COLOR;
	level_info->bars_info.loading_bar.upper_rect.lower_left_color = LOADING_BAR_COLOR;

	// Enemy
	const uint32_t ENEMY_BAR_COLOR = 0xffffa000;
	const uint32_t ENEMY_BAR_FADE = 0xff000000;

	level_info->bars_info.enemy_bar.x = 8;
	level_info->bars_info.enemy_bar.y = 25;
	level_info->bars_info.enemy_bar.width = 150;
	level_info->bars_info.enemy_bar.height = 12;

	level_info->bars_info.enemy_bar.border_rect.upper_left_color = BORDER_COLOR_TOP;
	level_info->bars_info.enemy_bar.border_rect.upper_right_color = BORDER_COLOR_TOP;
	level_info->bars_info.enemy_bar.border_rect.lower_right_color = BORDER_COLOR_BOTTOM;
	level_info->bars_info.enemy_bar.border_rect.lower_left_color = BORDER_COLOR_BOTTOM;

	level_info->bars_info.enemy_bar.background_rect.upper_left_color = BACKGROUND_COLOR;
	level_info->bars_info.enemy_bar.background_rect.upper_right_color = BACKGROUND_COLOR;
	level_info->bars_info.enemy_bar.background_rect.lower_right_color = BACKGROUND_COLOR;
	level_info->bars_info.enemy_bar.background_rect.lower_left_color = BACKGROUND_COLOR;

	level_info->bars_info.enemy_bar.border_size = BORDER_SIZE;

	level_info->bars_info.enemy_bar.lower_rect.upper_left_color = ENEMY_BAR_COLOR;
	level_info->bars_info.enemy_bar.lower_rect.upper_right_color = ENEMY_BAR_COLOR;
	level_info->bars_info.enemy_bar.lower_rect.lower_right_color = ENEMY_BAR_FADE;
	level_info->bars_info.enemy_bar.lower_rect.lower_left_color = ENEMY_BAR_FADE;

	level_info->bars_info.enemy_bar.upper_rect.upper_left_color = ENEMY_BAR_FADE;
	level_info->bars_info.enemy_bar.upper_rect.upper_right_color = ENEMY_BAR_FADE;
	level_info->bars_info.enemy_bar.upper_rect.lower_right_color = ENEMY_BAR_COLOR;
	level_info->bars_info.enemy_bar.upper_rect.lower_left_color = ENEMY_BAR_COLOR;
}

void SetupDefaultStatInfoForLevel(MOD_LEVEL_INFO* level_info) {
	level_info->stat_info.secret_count = 70;
	if (get_game_mod_global_info()->tr_times_exclusive) {
		level_info->stat_info.secret_count = 2;
	}
}

void SetupLevelDefaults() {
	for (int32_t i = 0; i < MOD_LEVEL_COUNT; i++) {
		if (i != 1) {
			game_mod_config.level_info[i].creature_info.use_voncroy_racing_behaviour = true;
		} else {
			game_mod_config.level_info[i].creature_info.use_voncroy_racing_behaviour = false;
		}

		if (i <= 3) {
			if (!scorpion_poison_override_found)
				game_mod_config.level_info[i].creature_info.small_scorpion_is_poisonous = false;
		}

		if (!get_game_mod_global_info()->tr_level_editor) {
			if (i == 5 || i == 6) {
				game_mod_config.level_info[i].environment_info.force_train_fog = true;
			}
		}
	}
}

void SetupGlobalDefaults() {
	MOD_GLOBAL_INFO* mod_global_info = &game_mod_config.global_info;

#ifdef TIMES_LEVEL
	mod_global_info->tr_times_exclusive = true;
	mod_global_info->tr_level_editor = false;
	mod_global_info->tr_use_adpcm_audio = true;
#endif

#ifndef LEVEL_EDITOR
	mod_global_info->tr_level_editor = false;
	mod_global_info->tr_use_adpcm_audio = true;
#endif
}

#define CLEANUP_JSON_MEMORY if (json_buf) {SYSTEM_FREE(json_buf);} if (mem) {SYSTEM_FREE(mem);}

// tiny-json's json_create() returns NULL for BOTH "the pool ran out of nodes"
// and "this is not valid JSON", and both call sites used to report the former
// unconditionally. That is how a malformed manifest came to be diagnosed as a
// memory-sizing problem: 'Trouble In Paradise' ships a game_mod_config.json
// whose font_info block was dumped from uninitialised memory (two literal NaN
// values - not legal JSON at all - and a 35-digit integer that overflows
// int64), and it needed 1993 nodes against a pool of 32768.
//
// Driving the parse through our own pool lets us tell the two apart, so the
// message names the real fault. Everything else is unchanged: the pool is the
// same fixed array the callers already allocate.
struct T4PJsonPool {
	jsonPool_t pool;      // must stay first - tiny-json passes this pointer back
	json_t* mem;
	unsigned int qty;
	unsigned int used;
	bool exhausted;
};

static json_t* T4PJsonPoolTake(T4PJsonPool* self) {
	if (self->used >= self->qty) {
		self->exhausted = true;
		return NULL;
	}
	return &self->mem[self->used++];
}

static json_t* T4PJsonPoolInit(jsonPool_t* pool) {
	T4PJsonPool* self = (T4PJsonPool*)pool;
	self->used = 0;
	self->exhausted = false;
	return T4PJsonPoolTake(self);
}

static json_t* T4PJsonPoolAlloc(jsonPool_t* pool) {
	return T4PJsonPoolTake((T4PJsonPool*)pool);
}

// Parse a manifest, reporting precisely why it failed. `used_out` receives the
// node count actually consumed, which is what makes a "raise the pool" verdict
// checkable rather than guessed.
static const json_t* T4PParseModConfig(char* json_buf, json_t* mem, unsigned int qty,
                                       bool* out_pool_exhausted, unsigned int* out_used) {
	T4PJsonPool pool;
	pool.pool.init = T4PJsonPoolInit;
	pool.pool.alloc = T4PJsonPoolAlloc;
	pool.mem = mem;
	pool.qty = qty;
	pool.used = 0;
	pool.exhausted = false;

	const json_t* root = json_createWithPool(json_buf, &pool.pool);

	if (out_pool_exhausted) *out_pool_exhausted = pool.exhausted;
	if (out_used) *out_used = pool.used;
	return root;
}

bool LoadGameModConfigFirstPass() {
	char* json_buf = NULL;
	if (T4PLoadFileAtRelativePath("game_mod_config.json", &json_buf) <= 0) {
		platform_fatal_error("Missing 'game_mod_config.json' game manifest from working directory \"%s\". Please examine README.md file for further information about how to create a game manifest.", working_dir_path.c_str());
		return false;
	}

	SetupGlobalDefaults();

	const json_t* level = nullptr;

	FURROpcode *furr_command_list = (FURROpcode * )SYSTEM_MALLOC(MAX_FURR_COMMANDS * sizeof(FURROpcode));

	json_t* mem = NULL;
	if (json_buf) {
		mem = (json_t*)SYSTEM_MALLOC(MAXIMUM_JSON_ALLOCATION_BLOCKS * sizeof(json_t));
		if (mem) {
			bool pool_exhausted = false;
			unsigned int nodes_used = 0;
			const json_t* root_json = T4PParseModConfig(json_buf, mem, MAXIMUM_JSON_ALLOCATION_BLOCKS,
			                                           &pool_exhausted, &nodes_used);
			if (root_json) {
				const json_t* global = json_getProperty(root_json, "global_info");
				if (global && JSON_OBJ == json_getType(global)) {
					MOD_GLOBAL_INFO* mod_global_info = &game_mod_config.global_info;

					READ_JSON_SINT32(manifest_compatibility_version, global, mod_global_info);
					if (mod_global_info->manifest_compatibility_version < ENGINE_MANIFEST_VERSION) {
						CLEANUP_JSON_MEMORY
						platform_fatal_error("game_mod_config manifest version (%i) is incompatible with the ENGINE_MANIFEST_VERSION (%i). Update the manifest and try running again.", mod_global_info->manifest_compatibility_version, ENGINE_MANIFEST_VERSION);
						return false;
					} else if (mod_global_info->manifest_compatibility_version > ENGINE_MANIFEST_VERSION) {
						CLEANUP_JSON_MEMORY
						platform_fatal_error("game_mod_config manifest version (%i) is incompatible with the ENGINE_MANIFEST_VERSION (%i). Update the engine to a newer version and try running again.", mod_global_info->manifest_compatibility_version, ENGINE_MANIFEST_VERSION);
						return false;
					}

					READ_JSON_STRING(game_name, global, mod_global_info);
					READ_JSON_STRING(authors, global, mod_global_info);
					READ_JSON_STRING(game_user_dir_name, global, mod_global_info);
					READ_JSON_STRING(flep_exe_file, global, mod_global_info);

					READ_JSON_UINT32(tr_engine_version, global, mod_global_info);
					READ_JSON_BOOL(tr_level_editor, global, mod_global_info);
					READ_JSON_BOOL(tr_times_exclusive, global, mod_global_info);
					READ_JSON_BOOL(tr_use_adpcm_audio, global, mod_global_info);

					// TRNG
					READ_JSON_UINT8(trng_version_major, global, &mod_global_info->trng_engine_version);
					READ_JSON_UINT8(trng_version_minor, global, &mod_global_info->trng_engine_version);
					READ_JSON_UINT8(trng_version_maintainence, global, &mod_global_info->trng_engine_version);
					READ_JSON_UINT8(trng_version_build, global, &mod_global_info->trng_engine_version);

					const json_t* furr_data = json_getProperty(global, "furr_data");
					if (furr_data && JSON_OBJ == json_getType(furr_data)) {
						const json_t* furr_flipeffects = json_getProperty(furr_data, "furr_flipeffects");
						if (furr_flipeffects && JSON_ARRAY == json_getType(furr_flipeffects)) {
							json_t const* furr_flipeffect;
							int32_t furr_flipeffect_index = 47;
							for (furr_flipeffect = json_getChild(furr_flipeffects); furr_flipeffect != nullptr; furr_flipeffect = json_getSibling(furr_flipeffect)) {
								if (furr_flipeffect_index >= LAST_FURR_FLIPEFFECT) {
									Log(1, "LoadGameModConfigFirstPass: FURR flipeffect overflow!");
									break;
								}
								if (furr_flipeffect && JSON_ARRAY == json_getType(furr_flipeffect)) {
									json_t const* furr_flipeffect_block;
									int32_t furr_flipeffect_block_index = 0;

									//
									int32_t furr_command_count = 0;
									int32_t furr_command_buffer_size = 0;

									// First pass to determine the required size of the bytecode buffer
									for (furr_flipeffect_block = json_getChild(furr_flipeffect); furr_flipeffect_block != nullptr; furr_flipeffect_block = json_getSibling(furr_flipeffect_block)) {
										if (furr_flipeffect_block && JSON_ARRAY == json_getType(furr_flipeffect_block)) {
											json_t const* furr_flipeffect_data;
											int32_t furr_flipeffect_data_index = 0;
											// Count the data
											for (furr_flipeffect_data = json_getChild(furr_flipeffect_block); furr_flipeffect_data != nullptr; furr_flipeffect_data = json_getSibling(furr_flipeffect_data)) {
												if (furr_flipeffect_data_index == 0) {
													if (furr_flipeffect_data && JSON_TEXT == json_getType(furr_flipeffect_data)) {
														const char *name = furr_flipeffect_data->u.value;
														int32_t opcode_id = furr_get_opcode_for_command_string(name);
														if (opcode_id >= 0) {
															int32_t furr_command_arg_count = furr_get_arg_count_for_opcode((FURROpcode)opcode_id);
															// -1 = a named opcode with no implementation row. Its token
															// still goes into the stream (the interpreter reports it and
															// stops there), so it needs its one slot.
															if (furr_command_arg_count < 0)
																furr_command_arg_count = 0;

															furr_command_list[furr_command_count] = (FURROpcode)opcode_id;

															furr_command_count++;
															if (furr_command_count >= MAX_FURR_COMMANDS) {
																platform_fatal_error("LoadGameModConfigFirstPass: Exceed maximum allowed FURR commands in flipeffect!");
																SYSTEM_FREE(furr_command_list);
																CLEANUP_JSON_MEMORY
																return false;
															}
															furr_command_buffer_size += (1 + furr_command_arg_count);
														} else {
															// Named (log 1276): "an unknown opcode" told nobody which FURR dialect a new game needs.
															platform_fatal_error("The manifest names the FURR command '%s', which this engine does not have - the game cannot be started yet.", name);
															SYSTEM_FREE(furr_command_list);
															CLEANUP_JSON_MEMORY
															return false;
														}
													}
												} else {
													break;
												}
												furr_flipeffect_data_index++;
											}

										}
										furr_flipeffect_block_index++;
									}

									furr_flipeffect_block_index = 0;
									furr_allocate_flipeffect_buffer(furr_flipeffect_index, furr_command_buffer_size);

									// The second pass must select exactly the blocks the first
									// one counted - an array whose first element is a known
									// opcode name - and emit exactly 1 + arg_count tokens for
									// each, because the buffer was sized from that and the
									// interpreter reads a fixed number of arguments per opcode.
									// It used to index the opcode list by BLOCK number (so one
									// malformed block shifted every later opcode), emit tokens
									// for blocks the first pass had skipped, and pad a short
									// block with at most one zero (code review, log 713).
									int32_t furr_command_index = 0;


									//
									// Second pass to populate the bytecode buffer
									for (furr_flipeffect_block = json_getChild(furr_flipeffect); furr_flipeffect_block != nullptr; furr_flipeffect_block = json_getSibling(furr_flipeffect_block)) {
										if (furr_flipeffect_block && JSON_ARRAY == json_getType(furr_flipeffect_block)) {
											json_t const* furr_flipeffect_data;
											int32_t furr_flipeffect_data_index = 0;
											int32_t furr_command_arg_count = 0;

											json_t const* furr_first = json_getChild(furr_flipeffect_block);
											if (!furr_first || JSON_TEXT != json_getType(furr_first) || furr_command_index >= furr_command_count) {
												furr_flipeffect_block_index++;
												continue;
											}

											// Count the data
											for (furr_flipeffect_data = furr_first; furr_flipeffect_data != nullptr; furr_flipeffect_data = json_getSibling(furr_flipeffect_data)) {
												if (furr_flipeffect_data_index != 0) {
													if (furr_flipeffect_data_index <= furr_command_arg_count) {
														if (furr_flipeffect_data && JSON_INTEGER == json_getType(furr_flipeffect_data)) {
															int32_t argument_value = (int32_t)json_getInteger(furr_flipeffect_data);
															furr_add_flipeffect_token(furr_flipeffect_index, argument_value);
														} else {
															furr_add_flipeffect_token(furr_flipeffect_index, 0);
														}
													}
												} else {
													furr_command_arg_count = furr_get_arg_count_for_opcode(furr_command_list[furr_command_index]);
													furr_add_flipeffect_token(furr_flipeffect_index, furr_command_list[furr_command_index]);
												}
												furr_flipeffect_data_index++;
											}
											furr_command_index++;

											// Missing arguments: one zero for EACH (data_index counts
											// the opcode too, so a complete block ends at arg_count + 1).
											while (furr_flipeffect_data_index < furr_command_arg_count + 1) {
												furr_add_flipeffect_token(furr_flipeffect_index, 0);
												furr_flipeffect_data_index++;
											}

										}
										furr_flipeffect_block_index++;
									}
								}
								furr_flipeffect_index++;
							}
						}
					}

					const json_t* plugins = json_getProperty(global, "plugins");
					if (plugins && JSON_ARRAY == json_getType(plugins)) {
						json_t const* plugin;
						for (plugin = json_getChild(plugins); plugin != 0; plugin = json_getSibling(plugin)) {
							if (JSON_OBJ == json_getType(plugin)) {
								MOD_GLOBAL_PLUGIN mod_global_plugin {};

								READ_JSON_STRING(plugin_name, plugin, &mod_global_plugin);
								READ_JSON_STRING(plugin_type, plugin, &mod_global_plugin);
								READ_JSON_STRING(plugin_source, plugin, &mod_global_plugin);

								if (mod_global_plugin.plugin_type && mod_global_plugin.plugin_name && mod_global_plugin.plugin_source) {
									if (strcmp(mod_global_plugin.plugin_type, "builtin") == 0) {
										T4PlusRegisterBuiltinPlugin(mod_global_plugin.plugin_name, mod_global_plugin.plugin_source);
									}
								}
							}
						}
					}
				}
				level = json_getProperty(root_json, "global_level_info");
			} else if (pool_exhausted) {
				platform_fatal_error(
					"game_mod_config.json is too large for this build: its node pool holds %d entries "
					"and this manifest needs more. Raise MAXIMUM_JSON_ALLOCATION_BLOCKS.",
					MAXIMUM_JSON_ALLOCATION_BLOCKS);
				return false;
			} else {
				platform_fatal_error(
					"game_mod_config.json in \"%s\" is not valid JSON - parsing stopped after %u of %d "
					"available nodes, so this is a syntax problem in the manifest and not a size limit. "
					"Common causes are literal NaN or Infinity values (neither is legal JSON) and integers "
					"too large for a 64-bit signed value.",
					working_dir_path.c_str(), nodes_used, MAXIMUM_JSON_ALLOCATION_BLOCKS);
				return false;
			}
		} else {
			platform_fatal_error("Failed to allocate memory for JSON buffer!");
			return false;
		}
	}

	SYSTEM_FREE(furr_command_list);

	MOD_LEVEL_INFO global_level_info;

	SetupDefaultFontInfoForLevel(&global_level_info);
	SetupDefaultSlotInfoForLevel(&global_level_info);
	SetupDefaultStaticsInfoForLevel(&global_level_info);
	SetupDefaultObjectInfoForLevel(&global_level_info);
	SetupDefaultBarsInfoForLevel(&global_level_info);
	SetupDefaultStatInfoForLevel(&global_level_info);
	// Written alongside the CUST_AMMO parser but never called, so every
	// MOD_LEVEL_AMMO_INFO kept its member-initializer damage of 0. That was
	// invisible while nothing read the struct; when FireWeapon's hitscan
	// damage moved onto it (engineering log 348), every pistol/uzi/shotgun/
	// revolver hit silently did zero damage on any level without its own
	// Customize=CUST_AMMO record - ABC's henchmen shrugged off whole clips.
	SetupDefaultWeaponInfoForLevel(&global_level_info);

	if (level && JSON_OBJ == json_getType(level)) {
		LoadGameModLevel(level, &global_level_info);
	}
	// (<=: the table's last entry answers for a level past the limit.)
	for (int32_t i = 0; i <= MOD_LEVEL_COUNT; i++) {
		memcpy(&game_mod_config.level_info[i], &global_level_info, sizeof(MOD_LEVEL_INFO));

		// Reset equipment modifiers.
		if (i > 0) {
			for (int32_t j = 0; j < MAX_EQUIPMENT_MODIFIERS; j++) {
				game_mod_config.level_info[i].stat_info.equipment_modifiers[j].object_id = -1;
				game_mod_config.level_info[i].stat_info.equipment_modifiers[j].amount = 0;
				game_mod_config.level_info[i].stat_info.equipment_modifiers[j].trng_equipment = false;
			}
		}
	}

	CLEANUP_JSON_MEMORY

	SetupLevelDefaults();
	if (!SetupUserDirectories()) {
		return false;
	}

	return true;
}

void LoadGameModConfigSecondPass() {
	char* json_buf = NULL;
	if (T4PLoadFileAtRelativePath("game_mod_config.json", &json_buf) <= 0) {
		platform_fatal_error("Missing 'game_mod_config.json' game manifest from working directory \"%s\". Please examine README.md file for further information about how to create a game manifest.", working_dir_path.c_str());
		return;
	}

	json_t *mem = NULL;

	if (json_buf) {
		mem = (json_t*)SYSTEM_MALLOC(MAXIMUM_JSON_ALLOCATION_BLOCKS * sizeof(json_t));
		if (mem) {
			bool pool_exhausted = false;
			unsigned int nodes_used = 0;
			const json_t* root_json = T4PParseModConfig(json_buf, mem, MAXIMUM_JSON_ALLOCATION_BLOCKS,
			                                           &pool_exhausted, &nodes_used);
			if (root_json) {
				const json_t* global = json_getProperty(root_json, "global_info");
				if (global && JSON_OBJ == json_getType(global)) {
					MOD_GLOBAL_INFO* mod_global_info = &game_mod_config.global_info;

					READ_JSON_UINT32(tr_engine_version, global, mod_global_info);
					READ_JSON_BOOL(tr_level_editor, global, mod_global_info);
					READ_JSON_BOOL(tr_times_exclusive, global, mod_global_info);
					READ_JSON_BOOL(tr_use_adpcm_audio, global, mod_global_info);

					// TRNG
					READ_JSON_UINT8(trng_version_major, global, &mod_global_info->trng_engine_version);
					READ_JSON_UINT8(trng_version_minor, global, &mod_global_info->trng_engine_version);
					READ_JSON_UINT8(trng_version_maintainence, global, &mod_global_info->trng_engine_version);
					READ_JSON_UINT8(trng_version_build, global, &mod_global_info->trng_engine_version);

					READ_JSON_BOOL(trng_savegames, global, mod_global_info);
					READ_JSON_BOOL(trng_new_triggers, global, mod_global_info);
					READ_JSON_BOOL(trng_anim_commands_enabled, global, mod_global_info);
					READ_JSON_BOOL(trng_rollingball_extended_ocb, global, mod_global_info);
					READ_JSON_BOOL(trng_statics_extended_ocb, global, mod_global_info);
					READ_JSON_BOOL(trng_pushable_extended_ocb, global, mod_global_info);
					READ_JSON_BOOL(trng_switch_extended_ocb, global, mod_global_info);
					READ_JSON_BOOL(trng_hack_allow_meshes_with_exactly_256_vertices, global, mod_global_info);
					READ_JSON_BOOL(trng_advanced_block_raising_behaviour, global, mod_global_info);
					READ_JSON_BOOL(trng_pushables_have_gravity, global, mod_global_info);

					READ_JSON_BOOL(trep_using_extended_saves, global, mod_global_info);

					// Tomo
					READ_JSON_BOOL(tomo_enable_weather_flipeffect, global, mod_global_info);
					READ_JSON_BOOL(tomo_swap_whitelight_for_teleporter, global, mod_global_info);

					// Patcher Bug Fixes
					READ_JSON_BOOL(grenades_damage_lara, global, mod_global_info);
					READ_JSON_BOOL(spinning_debris, global, mod_global_info);
					READ_JSON_BOOL(fix_rope_glitch, global, mod_global_info);
					READ_JSON_BOOL(fix_lara_small_switch_rotation, global, mod_global_info);
					READ_JSON_BOOL(fix_lara_hands_free_flipeffect_bugs, global, mod_global_info);

					// Misc
					READ_JSON_BOOL(show_logo_in_title, global, mod_global_info);
					READ_JSON_BOOL(show_lara_in_title, global, mod_global_info);
					READ_JSON_UINT16(max_particles, global, mod_global_info);
				}

				const json_t* levels = json_getProperty(root_json, "levels");
				if (levels && JSON_ARRAY == json_getType(levels)) {
					json_t const* level;
					int32_t level_index = 0;
					for (level = json_getChild(levels); level != nullptr; level = json_getSibling(level)) {
						if (level_index >= MOD_LEVEL_COUNT) {
							Log(1, "LoadGameModConfigSecondPass: the manifest lists more than %d levels - the rest are ignored.",
							    MOD_LEVEL_COUNT);
							break;
						}
						if (JSON_OBJ == json_getType(level)) {
							LoadGameModLevel(level, &game_mod_config.level_info[level_index]);
						}
						level_index++;
					}
				}
			} else if (pool_exhausted) {
				Log(1, "LoadGameModConfigSecondPass: game_mod_config.json needs more than %d JSON nodes.",
				    MAXIMUM_JSON_ALLOCATION_BLOCKS);
			} else {
				Log(1, "LoadGameModConfigSecondPass: game_mod_config.json is not valid JSON (stopped after "
				       "%u of %d nodes - a syntax problem, not a size limit).",
				    nodes_used, MAXIMUM_JSON_ALLOCATION_BLOCKS);
			}
		} else {
			Log(1, "LoadGameModConfigSecondPass: Failed to allocate memory for JSON buffer!");
		}
	}

	CLEANUP_JSON_MEMORY
}

// A level start. TREP's saved block - FURR's one-shot flags, its weather, its
// bar - is NOT a level's: the exe clears it at the title only (log 785;
// TrepStateResetAtTitle), so a one-shot stays spent in the next level and the
// snow of one level is still falling in the next.
void T4PlusLevelReset() {
	ClearWeatherFX();
	InitWeatherFX();
}

// The far plane (log 966, open-list entry 18a) and the near plane (log 967,
// 18b). The exe sets both once, with InitWindow's `push znear` / `push zfar`
// (0x47510B / 0x475106, again at 0x48CE37 / 0x48CE32): phd_znear, phd_zfar,
// f_mznear, f_mzfar and the depth range. Beyond the far plane, while no sky is
// in view, an object is not drawn (S_GetObjectBounds 0x47DD06) and the room walk
// stops at a doorway (GetRoomBounds 0x44EF45); effects stop at it too
// (0x44F211). Nearer than the near plane, geometry is clipped (ZClipper).
// tomb4 pushes 20 / 20480; The Quest of Gold's Gold.exe 20 / 81920, AoD
// Redux's 20 / 28160, Himalayan's 20 / 26000. The two TREP exes' plane is
// shorter than most of their levels' own far view (FarWorld 0x4B249C, eSSe's
// record +0: up to 65536 / 80000), so objects would vanish inside a room still
// in view - the port's ruling: the longer of the two (literal
// wherever the two agree).
// TRNG (log 967) rewrites both pushes while its DLL loads - before the exe's
// first InitWindow - from the script's WorldFarView= (0x1005f6c6, see
// NGScriptWorldFarViewRecord): far = sectors << 10, near = the low byte of
// sectors (NG_Center allows 1-127), so far / near stays 1024 as in tomb4 and
// the depth buffer keeps tomb4's precision. Without the record TRNG leaves both
// alone. Per level TRNG moves only FarWorld (ClipRange here), never the plane.
static void T4PlusApplyFarPlane(int32_t current_level) {
	const NG_FLEP_EXE_PATCHES *exe = NGFlepExePatches();
	int32_t zfar = exe->window_zfar;
	int32_t znear = exe->window_znear;
	float far_world = 0.0F;
	uint16_t record = 0xffff;
	if (ng_script_is_trng) {
		record = NGScriptWorldFarViewRecord();
		if (record != 0xffff) {
			zfar = (int32_t)record << 10;
			// A byte TRNG would push as zero or negative (a value NG_Center
			// refuses) would wreck the clipper: keep the exe's near plane then.
			if ((int8_t)(record & 0xff) >= 1)
				znear = (int8_t)(record & 0xff);
		}
	} else {
		far_world = exe->far_world;
		if (far_world > (float)zfar)
			zfar = (int32_t)far_world;
	}
	if (zfar > 131071)   // phd_zfar is zfar << 14 in an int32
		zfar = 131071;
	if (zfar << W2V_SHIFT != phd_zfar || znear << W2V_SHIFT != phd_znear)
		SetupZRange(znear << W2V_SHIFT, zfar << W2V_SHIFT);
	if (T4P_GETENV("T4P_DEBUG_FLEP_PATCHES")) {
		if (ng_script_is_trng)
			fprintf(stderr, "FLEP_PATCHES: far plane (966, 967): level %d -> %d, near plane %d (TRNG: WorldFarView record %s%d)\n",
			        current_level, zfar, znear, record == 0xffff ? "absent, exe push " : "", record == 0xffff ? exe->window_zfar : (int32_t)record);
		else
			fprintf(stderr, "FLEP_PATCHES: far plane (966, 967): level %d -> %d, near plane %d (exe push %d, far world %.0f)\n",
			        current_level, zfar, znear, exe->window_zfar, (double)far_world);
		fflush(stderr);
	}
}

void T4PlusLevelSetup(int32_t current_level) {
	S_Reset(); // Reset audio channels.

	T4PlusApplyFarPlane(current_level);

	// The level's own fog mode, before a savegame or the hub puts its own over it
	// (log 1030; TRNG: RipristinaLevelSettings, then the level's flags). Until then
	// only a level's first visit set it (T4PlusEnterLevel): a savegame loaded from the
	// title, and a hub level entered again, kept the mode of where the player came
	// from unless their save said "distance" - Easter Gardens forces distance fog
	// in its title and Volumetric FX in its levels.
	t4_override_fog_mode = get_game_mod_level_misc_info(current_level)->override_fog_mode;

	MOD_LEVEL_AUDIO_INFO *audio_info = get_game_mod_level_audio_info(current_level);

	SetUsingNewAudioSystem(audio_info->new_audio_system);
	SetUsingOldTriggerMode(audio_info->old_cd_trigger_system);
	// TRNG's music fades (log 940): a TRNG game's new sound engine only.
	SetNGMusicFades(ng_script_is_trng && audio_info->new_audio_system, audio_info->ng_long_fade_ms, audio_info->ng_short_fade_ms);

	MOD_LEVEL_ENVIRONMENT_INFO *environment_info = get_game_mod_level_environment_info(current_level);

	using_multi_color_fog_bulbs = environment_info->enable_multi_color_fog_bulbs;

	SetupLaraTightropeExtraState();

	NGLevelSetup();

	T4PResetMirrors();
	if (gfMirrorRoom >= 0) {
		t4p_script_mirror_index = t4p_mirror_count;
		T4PInsertMirror(gfMirrorRoom, gfMirrorZPlane, T4_MIR_PLANE_Z);
	}

	for (int32_t i = 0; i < MAX_MIRRORS - 1; i++) {
		MOD_LEVEL_MIRROR_CUSTOMIZATION* mirror_customization = &get_game_mod_level_gfx_info(current_level)->mirror_customization[i];

		if (mirror_customization->room_number >= 0) {
			// A manifest entry that repeats a mirror already registered is the
			// same mirror, not a second one (log 1004): Himalayan Mysteries'
			// level 5 has room 125 at z 73728 both as its script's Mirror= and
			// in `mirror_customization`, and every per-mirror loop - the image,
			// the gun flash, the flare and shot lights - ran twice in that
			// room. Its exe draws that mirror once.
			bool already = false;
			for (int32_t j = 0; j < t4p_mirror_count && !already; j++) {
				already = (int32_t)t4p_mirror_info[j].mirror_room == mirror_customization->room_number &&
				          t4p_mirror_info[j].pivot_point == mirror_customization->plane_position &&
				          t4p_mirror_info[j].direction == mirror_customization->plane_direction;
			}
			if (!already)
				T4PInsertMirror(mirror_customization->room_number, mirror_customization->plane_position, mirror_customization->plane_direction);
		}
	}

	// TRNG's `MirrorEffect=` script command. Its plane is measured from the
	// two rooms the record names rather than given as a number - see
	// T4PInsertMirrorForRoomPair.
	for (int32_t i = 0; i < NGMirrorEffectCount(); i++) {
		const NG_MIRROR_EFFECT *mirror_effect = NGGetMirrorEffect(i);
		if (!mirror_effect || (mirror_effect->level != 0 && mirror_effect->level != current_level)) {
			continue;
		}
		int32_t mirror_index = T4PInsertMirrorForRoomPair(mirror_effect->in_front_room,
		                                                  mirror_effect->hidden_room,
		                                                  mirror_effect->mirror_type);
		// The record's trailing animating array: the objects whose twin in the
		// hidden room has to follow them. Without this a mirror reflects Lara
		// and nothing else, so a pushable the player shoves stays put in the
		// reflection - which is what TRBiohazard's "The Castle - Upperfloors"
		// mirror hint showed.
		if (mirror_index >= 0 && mirror_effect->animating_count > 0) {
			T4PSetupMirrorAnimatings(mirror_index, mirror_effect->animatings,
			                         mirror_effect->animating_count);
		}
	}

	// TEMP DEBUG (Kitten5 doppelganger repro): what mirrors this level got,
	// and from where.
	if (T4P_GETENV("T4P_DEBUG_MIRRORS")) {
		fprintf(stderr, "MIRRORS: level %d gfMirrorRoom=%d gfMirrorZPlane=%d count=%d\n",
		        current_level, (int32_t)gfMirrorRoom, gfMirrorZPlane, t4p_mirror_count);
		for (int32_t i = 0; i < t4p_mirror_count; i++) {
			fprintf(stderr, "MIRRORS:   [%d] room=%u pivot=%d dir=%d", i,
			        t4p_mirror_info[i].mirror_room, t4p_mirror_info[i].pivot_point,
			        (int32_t)t4p_mirror_info[i].direction);
			if (t4p_mirror_info[i].direction == T4_MIR_DOUBLE)
				fprintf(stderr, " (double: x about %d)", t4p_mirror_info[i].pivot_x);
			fprintf(stderr, "\n");
		}
		fflush(stderr);
	}

}

// A script's Equipment= record goes through TRNG's routine; a manifest entry
// (the non-TRNG games: Quest of Gold, Himalayan Mysteries, AoD Redux) sets the
// count as it always did (log 759).
static void T4PlusApplyEquipmentModifier(const MOD_EQUIPMENT_MODIFIER *modifier) {
	if (modifier->trng_equipment) {
		NGApplyEquipment(modifier->object_id, modifier->amount);
	} else {
		T4PlusSetInventoryCount(modifier->object_id, modifier->amount, true);
	}
}

// TODO: check if the equipment commands are valid on hub re-entry.
void T4PlusEnterLevel(int32_t current_level, bool initial_entry) {
	if (initial_entry) {
		t4_override_fog_mode = get_game_mod_level_misc_info(current_level)->override_fog_mode;
		UpdateDistanceFogColor();

		t4p_rain_type = get_game_mod_level_misc_info(current_level)->rain_type;
		t4p_snow_type = get_game_mod_level_misc_info(current_level)->snow_type;
		// (a "tomo" weather game keeps the weather it had - log 784)
		T4PlusTomoWeatherApply();
		// ...and so does a TREP game (log 965): the exe draws by its weather byte
		// (0xC43F40), which only the title clears, so the snow of one level falls
		// on in the next until a CHANGE_WEATHER - AoD Redux's caves -> vilca
		// (switched off in its room 84), Himalayan's HM2 -> HM4. Until log 965
		// the level's first entry put the manifest's "none" over it. A byte of 0
		// leaves the level's own weather (TrepWeatherApply).
		TrepWeatherApply();
	}
	if (T4PlusTomoWeatherActive() && T4P_GETENV("T4P_DEBUG_TOMO_WEATHER")) {
		fprintf(stderr, "TOMO_WEATHER: level %d entered (%s): weather %d, rain type %d, snow type %d\n", current_level,
		        initial_entry ? "first entry" : "restore", T4PlusTomoWeatherGet(), (int32_t)t4p_rain_type, (int32_t)t4p_snow_type);
		fflush(stderr);
	}
	if (T4P_GETENV("T4P_DEBUG_TREP_WEATHER_TRACE")) {   // log 965
		fprintf(stderr, "TREP_WEATHER: level %d entered (%s): byte %d, rain type %d, snow type %d\n", current_level,
		        initial_entry ? "first entry" : "restore", (int32_t)trep_weather, (int32_t)t4p_rain_type, (int32_t)t4p_snow_type);
		fflush(stderr);
	}
	if (initial_entry) {

		MOD_EQUIPMENT_MODIFIER *equipment_modifiers = get_game_mod_level_stat_info(current_level)->equipment_modifiers;
		for (int32_t i = 0; i < MAX_EQUIPMENT_MODIFIERS; i++) {
			if (equipment_modifiers[i].object_id != -1) {
				T4PlusApplyEquipmentModifier(&equipment_modifiers[i]);
			} else {
				break;
			}
		}
	}
}

void T4PlusInitializeLara() {
	MOD_EQUIPMENT_MODIFIER *equipment_modifiers = get_game_mod_level_stat_info(0)->equipment_modifiers;
	for (int32_t i = 0; i < MAX_EQUIPMENT_MODIFIERS; i++) {
		if (equipment_modifiers[i].object_id != -1) {
			T4PlusApplyEquipmentModifier(&equipment_modifiers[i]);
		} else {
			break;
		}
	}
}

void T4PlusCleanup() {
	NGCleanup();

	furr_free_all_flipeffect_buffers();

	T4PlusFreeAllStrings();
}

extern void T4PlusInit() {
	global_string_table = (char **)SYSTEM_MALLOC(MAX_T4PLUS_STRINGS * sizeof(int8_t*));

	NGInit();
}

bool is_source_trng_version_equal_or_greater_than_target(TRNG_ENGINE_VERSION source_version, TRNG_ENGINE_VERSION target_version) {
	if (source_version.trng_version_major < target_version.trng_version_major) {
		return false;
	} else if (source_version.trng_version_major > target_version.trng_version_major) {
		return true;
	}

	if (source_version.trng_version_minor < target_version.trng_version_minor) {
		return false;
	} else if (source_version.trng_version_minor > target_version.trng_version_minor) {
		return true;
	}

	if (source_version.trng_version_maintainence < target_version.trng_version_maintainence) {
		return false;
	} else if (source_version.trng_version_maintainence > target_version.trng_version_maintainence) {
		return true;
	}

	if (source_version.trng_version_build < target_version.trng_version_build) {
		return false;
	} else if (source_version.trng_version_build > target_version.trng_version_build) {
		return true;
	}

	return true;
}

bool is_mod_trng_version_equal_or_greater_than_target(
    uint8_t target_major_version,
    uint8_t target_minor_version,
    uint8_t target_maintainence_version,
    uint8_t target_build_version) {

	TRNG_ENGINE_VERSION target_version;
	target_version.trng_version_major = target_major_version;
	target_version.trng_version_minor = target_minor_version;
	target_version.trng_version_maintainence = target_maintainence_version;
	target_version.trng_version_build = target_build_version;

	return is_source_trng_version_equal_or_greater_than_target(get_game_mod_global_info()->trng_engine_version, target_version);
}
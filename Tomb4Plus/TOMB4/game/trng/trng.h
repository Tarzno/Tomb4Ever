#pragma once
#include "../../tomb4/legacy_saves.h"

#include <vector>

#include <string.h>

#include "../../global/types.h"
#include "../../tomb4/mod_config.h"

#define NGLE_INDEX 0x4000
#define MASK_NGLE_INDEX  0x3FFF

#define NGLE_START_SIGNATURE 0x474e
#define NGLE_END_SIGNATURE 0x454c474e

#define NG_TICKS_PER_SECOND 30

// Read
//
// These were multi-statement macros (`value; offset += n`), which had two traps
// (code review 2026-11-13):
//  - `NG_READ_16` sign-extended its HIGH byte on a signed buffer (the savegame
//    buffer is int8_t) and had no outer parentheses, so used inside a larger
//    expression - the extended chunk size, `hi * 65536 + NG_READ_16(...)` - a
//    low word >= 0x8000 OR-ed 0xFFxx00 into the result and the reader lost
//    every chunk after it;
//  - under a brace-less `if` the offset advance ran unconditionally.
// They are single expressions now. NG_READ_8 keeps returning the buffer's own
// element type, so its signedness at each call site is unchanged.
template <typename B, typename O>
static inline B NGRead8(B *src_buffer, O &src_offset) {
	B value = src_buffer[src_offset];
	src_offset += sizeof(int8_t);
	return value;
}

template <typename B, typename O>
static inline uint16_t NGRead16(B *src_buffer, O &src_offset) {
	uint16_t value = (uint16_t)((uint16_t)(uint8_t)src_buffer[src_offset] |
	                            ((uint16_t)(uint8_t)src_buffer[src_offset + 1] << 8));
	src_offset += sizeof(int16_t);
	return value;
}

template <typename B, typename O>
static inline uint32_t NGRead32(B *src_buffer, O &src_offset) {
	uint32_t value = ((uint32_t)(uint8_t)src_buffer[src_offset]) |
	                 (((uint32_t)(uint8_t)src_buffer[src_offset + 1]) << 8) |
	                 (((uint32_t)(uint8_t)src_buffer[src_offset + 2]) << 16) |
	                 (((uint32_t)(uint8_t)src_buffer[src_offset + 3]) << 24);
	src_offset += sizeof(int32_t);
	return value;
}

template <typename B, typename O>
static inline float NGReadFloat(B *src_buffer, O &src_offset) {
	float value;
	memcpy(&value, &src_buffer[src_offset], sizeof(float));
	src_offset += sizeof(float);
	return value;
}

#define NG_READ_8(src_buffer, src_offset) NGRead8((src_buffer), (src_offset))
#define NG_READ_16(src_buffer, src_offset) NGRead16((src_buffer), (src_offset))
#define NG_READ_32(src_buffer, src_offset) NGRead32((src_buffer), (src_offset))
#define NG_READ_FLOAT(src_buffer, src_offset) NGReadFloat((src_buffer), (src_offset))

#define NG_READ_FIXED_STRING(src_buffer, dst_buffer, buffer_size, src_offset) memcpy(dst_buffer, src_buffer + src_offset, buffer_size); src_offset += buffer_size

// Write
//
// `value` is parenthesised at every use. It was not, and a ternary argument
// (`flag ? 1 : 0`) bound as `flag ? 1 : (0 >> 8)` in the high-byte line, writing
// 0x0101 for "true". Every such word is one of our own chunks and is read back
// with `!= 0`, so nothing misbehaved - but the next one might be compared (log 706).
#define NG_WRITE_8(dst_buffer, dst_offset, value) dst_buffer[dst_offset] = (uint8_t)(value); \
dst_offset += sizeof(int8_t)

#define NG_WRITE_16(dst_buffer, dst_offset, value) dst_buffer[dst_offset] = (uint8_t)((value) & 0xFF); \
dst_buffer[dst_offset + 1] = (uint8_t)(((value) >> 8) & 0xFF); \
dst_offset += sizeof(uint16_t)

#define NG_WRITE_32(dst_buffer, dst_offset, value) dst_buffer[dst_offset] = (uint8_t)((value) & 0xFF); \
dst_buffer[dst_offset + 1] = (uint8_t)(((value) >> 8) & 0xFF); \
dst_buffer[dst_offset + 2] = (uint8_t)(((value) >> 16) & 0xFF); \
dst_buffer[dst_offset + 3] = (uint8_t)(((value) >> 24) & 0xFF); \
dst_offset += sizeof(uint32_t)

#define NG_WRITE_FLOAT(dst_buffer, dst_offset, value) *(float*)&dst_buffer[dst_offset] = value; \
dst_offset += sizeof(float)

#define NG_WRITE_FIXED_STRING(dst_buffer, src_buffer, buffer_size, dst_offset) memcpy(dst_buffer + dst_offset, src_buffer, buffer_size); \
dst_offset += buffer_size

#define SILENCE_EXCESSIVE_LOGS // Debug macro to silence log commands which are commonly called every frame.

#define NG_DEGREE(i) (DEGREES_TO_ROTATION(i))

#define SCANF_HEAVY				0x100
#define SCANF_TEMP_ONE_SHOT		0x200
#define SCANF_BUTTON_ONE_SHOT	0x400
#define SCANF_YET_TO_PERFORM    0x800
#define SCANF_SCRIPT_TRIGGER	0x1000
#define SCANF_DIRECT_CALL		0x2000
#define SCANF_FLOOR_DATA		0x4000
#define SCANF_ANIM_COMMAND		0x8000

struct NGOldTrigger {
	uint16_t flags;
	size_t offset_floor_data;
};

enum NG_DIRECTIONS {
	NG_NORTH = 0,
	NG_EAST,
	NG_SOUTH,
	NG_WEST,
	NG_UP,
	NG_DOWN
};

struct NGLevelInfo {
	bool ngle_footer_found = false;
	bool is_ngle_level = false;
	bool is_using_ngle_triggers = false;
	bool is_using_global_sound_map = false;
};

// What each level FILE says about itself, for every level number a script can
// have (255), not for MOD_LEVEL_COUNT of them: without these flags a level past
// the 64th read its 2048-entry sound map as one of 370 and ended the program
// with "out of memory" (log 1225).
#define NG_LEVEL_FILE_COUNT 255
extern T4PLevelTable<NGLevelInfo, NG_LEVEL_FILE_COUNT> ng_level_info;

// NG chunk 0x8048: one byte per floordata WORD, the LEVEL's id of the plugin
// whose trigger that word is (0 = a TRNG trigger). ng_floor_id_size = the
// chunk's own count. NGGetPluginIDForFloorData (trng_extra_state.cpp) reads it.
extern int32_t ng_floor_id_size;
extern char *ng_floor_id_table;

// NG chunk 0x8047: the level's own plugin list, numbered as NGLE numbered the
// plugins when it built the map - not the script's numbering (log 844).
#define NG_MAX_LEVEL_PLUGINS 256
#define NG_LEVEL_PLUGIN_NAME_SIZE 84
struct NGLevelPlugin {
	int32_t id;
	char name[NG_LEVEL_PLUGIN_NAME_SIZE];
};
extern int32_t ng_level_plugin_count;
extern NGLevelPlugin ng_level_plugins[NG_MAX_LEVEL_PLUGINS];

#define NG_MAX_FLIP_ROOMS 512

extern int32_t ng_total_flip_rooms;
extern int16_t ng_flip_rooms[NG_MAX_FLIP_ROOMS];

extern int32_t ng_script_id_count;
extern int32_t ng_room_remap_count;
#define NG_ROOM_WATER_INTENSITY_SIZE 1024
extern uint8_t ng_room_water_intensity[NG_ROOM_WATER_INTENSITY_SIZE];
extern int32_t ng_static_id_count;

struct NGAnimatedTexture {
	bool test;
	uint8_t total_uv_rotations;
	uint16_t total_range_ng;
	uint16_t total_info_range_animation[40];
	uint16_t from_tex[40];
	uint16_t to_tex[40];
	uint16_t size_default;
};

extern NGAnimatedTexture ng_animated_texture;

// Level chunk 0x8018 "Remap Tails": which editor tile a texture of the level was made
// from (bit 0x1000: a triangle cut from it). Level chunk 0x8017 "Tex Partial": the
// fragments of scrolling tiles. Both serve the animated textures (log 1038).
struct NGTailRemap {
	uint16_t tom;   // the editor's tile and flag bits
	uint16_t tr4;   // the texture in the level (textinfo index)
};
extern std::vector<NGTailRemap> ng_tail_remap;

struct NGPartialTexture {
	uint16_t range;
	uint16_t full;       // editor tile
	uint16_t fragment;   // editor tile of the fragment
	uint16_t off_x;
	uint16_t off_y;
};
extern std::vector<NGPartialTexture> ng_partial_textures;

#define NG_SCRIPT_ID_TABLE_SIZE 8192
struct NGScriptIDTableEntry {
	int16_t script_index;
};
extern NGScriptIDTableEntry ng_script_id_table[NG_SCRIPT_ID_TABLE_SIZE];

// An NGLE (script) moveable id -> engine item index, or NO_ITEM (-1) when the id
// is outside the table or names an object this level does not have. Use this
// rather than indexing ng_script_id_table[] with a raw script value: such a
// value is 16 bits wide, the table holds 8192 entries, and 0xffff is NGLE's
// "ignore" (code review 2026-11-13).
static inline int32_t NGScriptItemIndex(int32_t ngle_id) {
	if (ngle_id < 0 || ngle_id >= NG_SCRIPT_ID_TABLE_SIZE)
		return -1;
	return ng_script_id_table[ngle_id].script_index;
}

#define NG_ROOM_REMAP_TABLE_SIZE 2048
struct NGRoomRemapTableEntry {
	int16_t room_index;
};
extern NGRoomRemapTableEntry ng_room_remap_table[NG_ROOM_REMAP_TABLE_SIZE];

#define NG_STATIC_ID_TABLE_SIZE 8192
struct NGStaticTableEntry {
	int16_t remapped_room_index;
	int16_t mesh_id;
};
extern NGStaticTableEntry ng_static_id_table[NG_STATIC_ID_TABLE_SIZE];

// Resolve an NGLE static id to the live MESH_INFO it names, or NULL.
//
// NULL means "this id does not address a static in this level": the id is out
// of the table's range, the level leaves it unassigned (the 0x8021 chunk stores
// {remapped_room_index 0, mesh_id -1} for those, and there are thousands per
// level), its remapped room is out of range or does not exist, or its mesh
// index is outside that room's mesh array. Every one of those was previously
// checked at some call sites and not others; `mesh_id` in particular is signed
// and so is ROOM_INFO::num_meshes, so the common `num_meshes > mesh_id` test
// passes for -1 and indexes mesh[-1].
//
// room_number_out is optional and is set to -1 when the call returns NULL.
extern MESH_INFO *NGResolveStaticMesh(uint32_t static_id, int32_t *room_number_out);

extern void NGPreloadAllLevelInfo(uint32_t valid_level_count);
// The level uses TRNG's global sound map (2048 entries): chunk 0x800d bit 1, or
// the word before the sound map (TRNG's Patch_62; log 1139).
extern void NGLevelSetGlobalSoundMap(int32_t level);
extern void NGLoadLevelInfo(FILE* level_fp);

// The plugin of a floordata trigger, as the SCRIPT numbers it (ng_plugins[]):
// 0 = a TRNG trigger, 0xffff = the level names a plugin that does not load.
extern int32_t NGGetPluginIDForFloorData(size_t floor_index, bool test_condition);
// A LEVEL plugin id (chunk 0x8047) -> the script's id of that plugin, if it
// loads; 0xffff (and TRNG's error line) if not.
extern int32_t NGResolveLevelPluginID(int32_t level_plugin_id);


// Move the item in a direction by the number of units
extern void NGMoveItemByUnits(uint16_t item_id, NG_DIRECTIONS direction, int32_t units);
extern void NGMoveItemHorizontalByUnits(uint16_t item_id, int16_t angle, int32_t units);
extern void NGMoveItemVerticalByUnits(uint16_t item_id, int32_t units);

extern void NGRotateItemX(uint16_t item_id, int16_t rotation);
extern void NGRotateItemY(uint16_t item_id, int16_t rotation);

// Statics

// Move the item in an angle by the number of units
extern void NGStaticItemByUnits(uint16_t static_id, NG_DIRECTIONS direction, int32_t units);
extern void NGMoveStaticHorizontalByUnits(uint16_t static_id, int16_t angle, int32_t units);
extern void NGMoveStaticVerticalByUnits(uint16_t static_id, int32_t units);

extern GAME_VECTOR NGGetGameVectorForStatic(uint16_t static_id);

extern void NGRotateStaticX(uint16_t static_id, int16_t rotation);
extern void NGRotateStaticY(uint16_t static_id, int16_t rotation);

extern int32_t NGFloat2Int(float x);
extern bool NGIsSourcePositionNearTargetPos(PHD_3DPOS *source_pos, PHD_3DPOS *target_pos, int32_t distance, bool ignore_y);
extern bool NGIsSourcePositionLessThanDistanceToTargetPosition(PHD_3DPOS *source_pos, PHD_3DPOS *target_pos, int32_t distance, bool ignore_y);

extern void NGSetItemAnimation(uint16_t item_id, uint32_t animation, bool update_state_id, bool update_next_state_id, bool update_speed, bool force_reset);

extern void NGLevelSetup();
extern void NGResetStandby();

extern void NGUpdateAllItems();
extern void NGUpdateAllStatics();
extern void NGDrawPhase();

extern bool NGIsItemFrozen(uint32_t item_num);
extern int32_t NGGetItemFrozenTimer(uint32_t item_num);

extern void NGFrameStart();
extern void NGPreFrameFinish();
extern void NGFrameFinish();

extern bool NGIsUsingNGNewTriggers();
extern void NGShatterFireHeavyTriggers(int32_t x, int32_t y, int32_t z, int16_t room_number);
extern void NGShatterRevealNearbyContent(int32_t x, int32_t y, int32_t z, int16_t static_number, int32_t level);

// Native TOMB4 "standby" idle tracking (ENV_PLAYER_IS_SLEEPING/ENV_PLAYER_WOKE_UP,
// values 60/61 - see trng_env_condition.cpp). Threshold confirmed via real
// playtesting: 60 real seconds of zero input.
extern void NGProcessStandby();
// TRNG flipeffects 91 / 92 / 93: "Lara invulnerable for <&>time with (E)effect",
// "remove flames" and "remove invulnerable status" - TRNG's record type 0x10,
// AZ_LARA_IMMORTAL (log 949; trng.cpp). Movement At The Monastery's bell-push
// ramp sets Lara invulnerable and then deliberately sets her on fire (flip
// 63 way 2) purely for the visual - without 91 the scripted fire simply
// kills her. `seconds` 0 means "until explicitly removed". NGSetLaraInvulnerable
// does nothing while Lara's burn bit is set (TRNG's refusal).
extern void NGSetLaraInvulnerable(int32_t seconds, int32_t effect);
// The protection's state alone, as a level start drops it (no bit touched).
extern void NGClearLaraInvulnerable();
// Flipeffect 93 (0x1009eaf6): the protection ends, Lara's burn bit is cleared.
extern void NGEndLaraInvulnerable();
// Flipeffect 92 (0x1009ea20): false when Lara has no flame (TRNG then does nothing).
extern bool NGRemoveLaraFlame();
extern bool NGIsLaraInvulnerable();
// Per-frame enforcement; call once per game frame.
extern void NGProcessLaraInvulnerability();
// The burn bit the shared save area gets: while the protection holds the bit, whether
// Lara really has a flame - so neither engine sets a merely protected Lara alight on load.
extern bool NGLaraBurnForSave();
// TRNG's patch 0xCB (exe 0x45A4B6): the restore of a file relights Lara whose saved burn
// bit is set, unless the save holds the protection. RestoreLaraData defers the relight of
// a TRNG game to NGRestoreLaraBurnAfterLoad, called once the TRNG chunks are read.
extern void NGDeferLaraRelight();
extern void NGRestoreLaraBurnAfterLoad();
// Savegame persistence (chunk 0x8436).
extern int32_t NGGetLaraInvulnerableFrames();
extern int32_t NGGetLaraInvulnerableEffect();
// For chunk 0x8436: the transparency record's intensity when it is flipeffect 91's, else 255.
extern int32_t NGGetLaraInvulnerableAlpha();
extern void NGRestoreLaraInvulnerableFrames(int32_t frames, int32_t effect, int32_t alpha);
// Flipeffects 91 and 411 as TRNG's progressive records 16 / 15 (log 1051).
struct NGProgressiveAction;
extern int32_t NGSynthesizeLaraProtectionRecords(NGProgressiveAction *out, int32_t max_out);
extern void NGRestoreLaraProtectionRecord(const NGProgressiveAction *rec);

// TRNG's transparency record of Lara, type 15 (log 1132): flipeffect 91's (E) effect and flipeffect 411 write the ONE
// record, the later trigger replacing the earlier; 411 with <&>=255 (0xff) and 93 free it. NGProcessLaraTransparency()
// runs once per game frame; DrawLara asks NGLaraTransparencyShown() (patch 0x59: her look-fade value is the record's
// intensity, and after the record she fades back in by 8 a drawn frame); the world draw asks
// NGLaraTransparencyHidesLara() (patch 0x113 of TRNG 1.3: intensity 0 is not drawn).
extern void NGSetLaraOpacity(int32_t alpha, int32_t seconds);
extern void NGClearLaraOpacity();
extern bool NGLaraIsTransparent();
extern void NGProcessLaraTransparency();
extern bool NGLaraTransparencyShown(int32_t *intensity);
extern bool NGLaraTransparencyHidesLara();

// TRNG's typed cheats KILL / ROOM / IAIR / GODS / DOOR / STAR - the "cheats" step of TRNG's
// frame routine (0x1005cdfe; log 897). Only with FlyCheat=ENABLED and Diagnostic=ENABLED.
extern void NGProcessTypedCheats();
extern void NGResetTypedCheats();
// GODS's "on" marker - bit 8 of TRNG's StatusNG word (0x10269a79 & 8). Flipeffects 92, 93 and
// 411 (opacity removed) clear it, and so does the end of Lara's transparency record.
// TRNG's CounterGame (BaseScriptOrganizer +2): frames of the game, not of the
// inventory or a pause; 0 at a level start, carried by the savegame and by the
// hub's Lara block. Its organizers tell the time by it (log 1051).
extern uint32_t ng_game_counter;
extern void NGSetGameClock(uint32_t value);   // by a script: savegame memory 0x56 (log 1253)
// TRNG's CounterGame - StartFromGame: game frames since this level was entered or a save
// loaded (zPatchesTomb4.cpp, set at the end of the level-start routine). Log 1060.
extern uint32_t ng_frames_since_entry;
extern bool NGTypedCheatGodsMarker();
extern void NGTypedCheatSetGodsMarker(bool on);

extern bool NGIsPlayerSleeping(int32_t frames);
extern bool NGIdleFlybyRuns();   // the fly-by of a level's idle "screensaver" sequence

// Tells the idle-"screensaver" bookkeeping that a script CD-play flipeffect
// targeted this channel, so that when the idle sequence ends its own music
// can be told apart from the scene's (see NGProcessStandby).
extern void NGNoteStandbyCdPlay(uint8_t channel_id);
extern bool NGDidPlayerJustWakeUp();

// TRNG damage rooms and cold water rooms (Damage= command): TRNG's two bar
// records, the fields that live (see NGProcessRoomBar in trng.cpp, log 912).
#define NG_ROOM_BAR_FULL 10000
enum NG_ROOM_BAR_STATE {
	NG_RBS_SHOWN = 0x01,       // the bar is on screen
	NG_RBS_BLINKING = 0x02,    // at or below the blink percentage
	NG_RBS_RESTORING = 0x04,   // out of the room, climbing back (DMG_SLOW_DISAPPEARING)
	NG_RBS_EMPTY = 0x10,       // the bar ran out: Lara loses 11 hit points a frame
	NG_RBS_BURNT = 0x20,       // DMG_BURNING_DEATH set her on fire
	NG_RBS_BLINK_PHASE = 0x40, // the half of the blink drawn in the inverted colour
	NG_RBS_NAMED = 0x80,       // the bar's name has been put on screen (NGShowRoomBarName)
};
struct NG_ROOM_BAR {
	int32_t value;       // record +0xc: 10000 = full .. 0
	int32_t blink_timer; // record +0x10
	uint16_t state;      // record +0x14: NG_RBS_*
};
struct NG_DAMAGE_SETUP;
extern NG_ROOM_BAR ng_damage_bar;
extern NG_ROOM_BAR ng_cold_bar;
extern int32_t NGRoomBarPercent(const NG_ROOM_BAR *bar, const NG_DAMAGE_SETUP *setup);
extern void NGResetDamageState();
extern void NGResetColdWaterState();
extern void NGRechargeDamageBar(int32_t recharge);
extern void NGRechargeColdBar(int32_t recharge);
extern void NGProcessDamageRooms();
extern void NGProcessColdWater();

// TRNG replaces the vanilla "ridden vehicle in a water room -> explode and kill
// Lara" reaction outright, so a TRNG level must not run it. See the definition
// for the patch addresses this is derived from.
extern void NGSwampRoomsAreNotWater();
extern void NGNonHangableSide(int32_t side);
extern bool NGLaraFacesNonHangableSide();
// TRNG's filter of the input just read (DLL 0x10080879, called from the exe's
// S_UpdateInput at 0x475D27 "PatchLeggiInput1", after the keys are read and
// before the debounce): the number keys, the inventory and the pause key by what
// is on the screen (log 1214), flipeffect 330's ACTION drop and the harpoon's
// HRP_NO_SWIM_UNDERWATER (log 887), the "dummy false" forward block (log 950).
// Returns the filtered input word.
extern int32_t NGFilterReadInput(int32_t linput);
// A key byte that filter blanked in the exe's key array (DIK code = T4P key):
// the raw-scancode readers (condition 12, GT_KEYBOARD_CODE) see it released
// until the next input read.
extern bool NGKeyBlankedByTRNG(int32_t t4p_key);
// The byte a GT_KEYBOARD_CODE GlobalTrigger with FGT_REMOVE_INPUT blanks.
extern void NGClearRemovedKeys();
extern void NGRemoveKeyUntilNextRead(int32_t t4p_key);
// Numeric patches 0x1A (lara_as_stop) and 0x125 (LaraCollideStop): when a
// conditional dummy's condition read false in a height query this frame, take
// FORWARD away while WALK + FORWARD stay held (log 950). `site` names the
// caller for T4P_DEBUG_DUMMY_FORWARD.
extern void NGArmDummyForwardBlock(const char *site);
#if T4P_LEGACY_SAVES
extern bool NGSwampRoomKeepsNoWaterFlag(int32_t room_index);
#endif
extern bool NGLaraFeetInQuicksand();
extern bool NGVehicleExplodesInWater(ITEM_INFO *item, bool is_jeep);
// Save writer (log 792): is this item written as a bare "cleared body" word?
extern bool NGSaveWritesClearedBody(ITEM_INFO *item);

extern bool NGIsUsingNGAnimCommands();
// An animation's SETPOS command that is one of TRNG's triggers (first word 0x8000..0xBFFF), not a movement; and
// what it does on `frame` (counted from the animation's first) - log 1055.
extern bool NGAnimCommandIsTrigger(const int16_t* cmd);
extern void NGRunAnimCommandTrigger(ITEM_INFO* item, const int16_t* cmd, int32_t frame);
extern void NGDebugInjectAnimCommand(ITEM_INFO* item);
extern bool NGIsUsingNGTimerfields();


extern int32_t NGFindIndexForLaraStartPosWithMatchingOCB(uint32_t ocb);

extern bool NGLaraHasInfiniteAir();

extern bool NGTestSelectedInventoryObjectAndManagementReplaced(int32_t inventory_object_id);
extern void NGSetUsedSmallMedipack();
extern void NGSetUsedLargeMedipack();

extern void NGInit();
extern void NGCleanup();

enum NGLogType {
	NG_LOG_TYPE_PRINT,
	NG_LOG_TYPE_POSSIBLE_INACCURACY,
	NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
	NG_LOG_TYPE_ERROR,
	// A script construct we deliberately do nothing about because TRNG does
	// nothing about it either, or because the message is structural and fires
	// for every game. It still belongs in the log - just not at a level that
	// makes a clean load look broken. Above the default T4P_LOG_LEVEL, so
	// `T4P_LOG_LEVEL=3` brings the whole set back.
	NG_LOG_TYPE_NOTE,
};

#if defined(__GNUC__) || defined(__clang__)
// Format-checked: a `%s` handed an integer crashed inside the log call instead
// of reporting the error it was written for (code review 2026-11-13).
extern void NGLog(NGLogType type, const char *s, ...) __attribute__((format(printf, 2, 3)));
#else
extern void NGLog(NGLogType type, const char *s, ...);
#endif
// Set around a read that is repeated every frame and whose complaint is written already (log 1254).
extern bool ng_log_silent;

extern void NGStoreLastFloorAddress(int16_t *p_floor_last_address);
extern int16_t *NGGetLastFloorAddress();

extern void NGStoreFloorTriggerNow(int16_t *p_trigger_now);
extern int16_t *NGGetFloorTriggerNow();

extern void NGStoreIsHeavyTesting(bool p_is_heavy_testing);
extern bool NGGetIsHeavyTesting();

extern void NGStoreLastItemMovedIndex(int16_t item_num);
extern int16_t NGGetLastMovedItemIndex();

extern void NGStoreItemIndexEnabledTrigger(int16_t item_num);
extern int16_t NGGetItemIndexEnabledTrigger();

extern void NGStoreItemIndexCurrent(int16_t item_num);
extern int16_t NGGetItemIndexCurrent();
extern void NGStoreItemIndexAnimCommand(int16_t item_num);
extern int16_t NGGetItemIndexAnimCommand();

extern void NGStoreItemIndexConditional(int16_t index);
int16_t NGGetItemIndexConditional();

// TRNG's ItemIndexUsedByLara (1.3.0.7 0x1036c19e): the item Lara is using - a vehicle or keypad
// (every frame), the switch, rope, pole, pushable, parallel bar or rolling ball she took hold of.
// Read by TGROUP_USE_ITEM_USED_BY_LARA_INDEX (log 1206).
extern void NGStoreItemIndexUsedByLara(int16_t item_num);
extern int16_t NGGetItemIndexUsedByLara();
extern void NGFindItemUsedByLara();
// TRNG's ItemIndexTgroup (0x1036c196): the moveable a TriggerGroup's item flags chose, -1 = none.
// Cleared at the start of every frame (0x1007b826), NOT per group (log 1206).
extern int16_t ng_item_index_tgroup;

// TRNG 1.3.1.0's IndexNgleStaticCondition (0x103ec859), savegame memory 0x5E: the NGLE number of the static a GlobalTrigger
// GT_DISTANCE_FROM_STATIC or GT_COLLIDE_STATIC_SLOT found last. The first of the two stores the static's place in its
// room (0x1005f4df); corrected by the port's ruling (log 1253).
extern int16_t ng_last_static_found;

extern void NGStoreInsideConditionCount(int32_t count);
extern int32_t NGGetInsideConditionCount();

extern void NGStoreIsInsideDummyTrigger(bool is_dummy);
extern bool NGGetIsInsideDummyTrigger();

extern void NGStoreLastTriggerTimer(int32_t timer);
extern int32_t NGGetLastTriggerTimer();
extern int32_t NGGetFloorTriggerTimer();
extern void NGClearFloorTriggerTimer();

extern void NGStoreTestConditionsFound(bool found);
extern bool NGGetTestConditionsFound();

extern void NGStoreSaveTriggerButtons(uint32_t trigger_buttons);
extern uint32_t NGGetSaveTriggerButtons();

extern void NGStoreTestDummyFailed(bool failed);
extern bool NGGetTestDummyFailed();

extern int32_t stored_condition_count;
extern bool stored_is_inside_dummy_trigger;
extern int16_t *stored_last_floor_address;
extern int16_t *stored_base_floor_trigger_now;
extern bool stored_is_heavy_testing;
extern int16_t stored_last_item_index;
extern int16_t stored_item_index_enabled_trigger;
extern int16_t stored_item_index_current;
extern int16_t stored_item_index_used_by_lara;
extern int16_t stored_item_index_anim_command;
extern int16_t stored_item_index_conditional;
extern int32_t stored_last_trigger_timer;
extern bool stored_test_conditions_found;
extern uint32_t stored_save_trigger_buttons;
extern bool stored_test_dummy_failed;

extern int32_t NGCalculateTriggerTimer(int16_t *data, int32_t timer);
extern bool NGUsingLegacyNGTriggerBehaviour();

#define NG_MAX_SAVED_COORDINATES 1024

extern int32_t moved_item_indicies_count;
extern int16_t moved_item_indicies[NG_MAX_SAVED_COORDINATES];

extern void NGAddItemMoved(int32_t item_id);

extern int32_t NGFindIndexForRoom(int32_t room_index);
extern bool NGIsFlipAlternateRoom(int32_t room_index);
extern void NGInitializeFlipMaps();
extern void NGLaraAnimWatchReport(const char *where);
extern void NGLaraAnimWatchCheckpoint(const char *where);

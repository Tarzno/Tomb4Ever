#pragma once

#include "trng_extra_state.h"

#include "../objects.h"
#include "../../tomb4/mod_config.h"   // T4PLevelTable

#define MAX_NG_STRINGS 16384
#define MAX_NG_LEVELS 64
// The type word that follows a level block's size word in the NG chunk
// (the options header is 0x800b, the version block 0x8016).
#define NG_LEVEL_BLOCK_TYPE 0x800c
#define MAX_NG_PLUGINS 256

#define NG_DEFINE_RECORD(CLASS_NAME) struct CLASS_NAME##_RECORD { \
	uint16_t record_id = 0; \
	CLASS_NAME record; \
};

#define NG_DEFINE_RECORD_DATA_ENTRY(CLASS_NAME, VAR_NAME) int32_t VAR_NAME##_count = 0; \
	CLASS_NAME##_RECORD* VAR_NAME##_table = NULL; \

struct NG_PLUGIN {
	bool is_enabled = false;
	// Does the plugin's DLL actually SIT IN THE GAME FOLDER? The script's
	// [Options] Plugin= list is what NGLE recorded at build time; the real
	// engine loads `<name>.dll` from beside tomb4.exe, so a declared plugin
	// whose DLL was never shipped simply does not run. Mists Of Avalon
	// declares eight and ships three.
	bool dll_present = false;
	// Plugin= ... MPS_DISABLE: TRNG leaves the DLL out of its list, so it also
	// takes no number there (NGTrngPluginNumber, log 1103).
	bool disabled_by_script = false;
	int32_t ng_plugin_string_id = 0;
	int32_t t4plus_plugin = -1;
};

enum NG_PARAM_ENUMS {
	PARAM_MOVE_ITEM = 0x02,
	PARAM_ROTATE_ITEM = 0x03,
	PARAM_COLOR_ITEM = 0x04,
	PARAM_PRINT_TEXT = 0x05,
	PARAM_SET_CAMERA = 0x06,
	PARAM_BIG_NUMBERS = 0x07,
	PARAM_SCALE_ITEM = 0x08,
	PARAM_SHOW_SPRITE = 0x09,
	PARAM_TRIANGLE = 0x0a,
	PARAM_QUADRILATERAL = 0x0b,
	PARAM_CIRCLE = 0x0c,
	PARAM_LIGHTNING = 0x0d,
	PARAM_WTEXT = 0x0e,
	PARAM_RECT = 0x0f,
	PARAM_SWAP_ANIMATIONS = 0x10,
	PARAM_ACTOR_SPEECH = 0x11,
	PARAM_INPUT_BOX = 0x12,
	PARAM_SCALE_MOV_ITEM = 0x13,   // TRNG 1.3.1.0 (log 1251)
	PARAM_TRANSFORMER = 0x14,      // TRNG 1.3.1.0 (log 1252)
};

enum NG_FMOV_ENUMS {
	FMOV_INFINITE_LOOP = 0x1,
	FMOV_HEAVY_AT_END = 0x2,
	FMOV_TRIGGERS_ALL = 0x4,
	FMOV_HEAVY_ALL = 0x8,
	FMOV_USE_LEADING_ACTOR_INDEX = 0x10,
	FMOV_USE_EXTRA_ACTOR_INDEX = 0x20,
	FMOV_IGNORE_FLOOR_COLLISION = 0x40,
	FMOV_WAIT_STAND_ON_FLOOR = 0x80,
	FMOV_FROG_JUMP_GRAVITY = 0x100,
	FMOV_LEAF_GRAVITY = 0x200,
	FMOV_EXPLOSION_GRAVITY = 0x300,
	FMOV_APPLE_GRAVITY = 0x400,
	FMOV_APOLLO_GRAVITY = 0x500,
	FMOV_MAN_GRAVITY = 0x600,
	FMOV_ANVIL_GRAVITY = 0x700,
	FMOV_EXPLOSION_SPEED = 0x1000,
	FMOV_MAGNET_SPEED = 0x2000,
	FMOV_CAR_SPEED = 0x3000,
	// The gravity and speed selectors are FIELDS, not flags - SDK
	// Tomb_NextGeneration.h defines these two masks alongside the values above.
	FMOV_MASK_GRAVITY = 0x0F00,
	FMOV_MASK_SPEED = 0xF000
};

enum NG_DIR_ENUMS {
	DIR_NORTH = 0x0,
	DIR_EAST = 0x1,
	DIR_SOUTH = 0x2,
	DIR_WEST = 0x3,
	DIR_UP = 0x10,
	DIR_DOWN = 0x11,
	DIR_FORWARD = 0x12,
	DIR_TURNING_LEFT_90 = 0x13,
	DIR_TURNING_LEFT_45 = 0x14,
	DIR_LU_TURNING_180 = 0x15,
	DIR_TURNING_RIGHT_45 = 0x16,
	DIR_TURNING_RIGHT_90 = 0x17,
	DIR_RU_TURNING_180 = 0x18,
	DIR_LARA_FACING = 0x19,
	DIR_LEADING_ACTOR_FACING = 0x1a,
	DIR_DIRECTION_LARA_LEADING_ACTOR = 0x1b,
	DIR_HEAD_FOR_LARA = 0x1c,
	DIR_HEAD_FOR_LEADING_ACTOR = 0x1d,
	DIR_HEAD_FOR_EXTRA_ACTOR = 0x1e,

	DIR_INVERT_DIRECTION = 0x100,
};

enum NG_CUST_ENUMS {
	CUST_DISABLE_SCREAMING_HEAD = 0x01,
	CUST_SET_SECRET_NUMBER = 0x02,
	CUST_SET_CREDITS_LEVEL = 0x03,
	CUST_DISABLE_FORCING_ANIM_96 = 0x04,
	CUST_ROLLINGBALL_PUSHING = 0x05,
	CUST_NEW_SOUND_ENGINE = 0x06,
	CUST_SPEED_MOVING = 0x07,
	CUST_SHATTER_RANGE = 0x08,
	CUST_WEAPON = 0x09,
	CUST_AMMO = 0x0a,
	CUST_SHOW_AMMO_COUNTER = 0x0b,
	CUST_SET_INV_ITEM = 0x0c,
	CUST_SET_JEEP_KEY_SLOT = 0x0d,
	CUST_STATIC_TRANSPARENCY = 0x0e,
	CUST_SET_STATIC_DAMAGE = 0x0f,
	CUST_LOOK_TRANSPARENT = 0x10,
	CUST_HAIR_TYPE = 0x11,
	CUST_KEEP_DEAD_ENEMIES = 0x12,
	CUST_SET_OLD_CD_TRIGGER = 0x13,
	CUST_ESCAPE_FLY_CAMERA = 0x14,
	CUST_PAUSE_FLY_CAMERA = 0x15,
	CUST_TEXT_ON_FLY_SCREEN = 0x16,
	CUST_TEXT_ON_FIXED_CAMERA = 0x38,
	CUST_CD_SINGLE_PLAYBACK = 0x17,
	CUST_ADD_DEATH_ANIMATION = 0x18,
	CUST_BAR = 0x19,
	CUST_NO_TIME_IN_SAVELIST = 0x1a,
	CUST_PARALLEL_BARS = 0x1b,
	CUST_CAMERA = 0x1c,
	CUST_DISABLE_MISSING_SOUNDS = 0x1d,
	CUST_INNER_SCREENSHOT = 0x1e,
	CUST_FMV_CUTSCENE = 0x1f,
	CUST_FIX_WATER_FOG_BUG = 0x20,
	CUST_SAVE_LOCUST = 0x21,
	CUST_LIGHT_OBJECT = 0x22,
	CUST_HARPOON = 0x23,
	CUST_SCREENSHOT_CAPTURE = 0x24,
	CUST_RAIN = 0x25,
	CUST_TR5_UNDERWATER_COLLISIONS = 0x26,
	CUST_DARTS = 0x27,
	CUST_FLARE = 0x28,
	CUST_SET_TEXT_COLOR = 0x29,
	CUST_SET_STILL_COLLISION = 0x2a,
	CUST_WATERFALL_SPEED = 0x2b,
	CUST_ROLLING_BOAT = 0x2c,
	CUST_SFX = 0x2d,
	CUST_TITLE_FMV = 0x2e,
	CUST_KEEP_LARA_HP = 0x2f,
	CUST_BIKE_VS_ENEMIES = 0x30,   // was named CUST_BINOCULARS here until log 1060 (the SDK: 48)
	CUST_BACKGROUND = 0x31,
	CUST_DISABLE_PUSH_AWAY_ANIMATION = 0x32,
	CUST_BINOCULARS = 0x33,
	CUST_SLOT_FLAGS = 0x34,
	CUST_FIX_BUGS = 0x35,
	CUST_SHATTER_SPECIFIC = 0x36
};

enum NG_BUGF_ENUMS {
	BUGF_TRANSPARENT_WHITE_ON_FOG = 0x01,
	BUGF_DART_NO_POISON_LARA = 0x02,
	BUGF_LAND_WATER_SFX_ENEMIES = 0x04
};

enum NG_TGROUP_FLAGS {
	TGROUP_USE_FOUND_ITEM_INDEX = 0x01,
	TGROUP_USE_TRIGGER_ITEM_INDEX = 0x02,
	TGROUP_COMMAND = 0x03,
	TGROUP_USE_OWNER_ANIM_ITEM_INDEX = 0x04,
	TGROUP_SINGLE_SHOT_RESUMED = 0x08, // Post 1.2.2.7
	TGROUP_AND = 0x08, // Pre 1.2.2.7
	TGROUP_OR = 0x10,
	TGROUP_NOT = 0x20,
	TGROUP_ELSE = 0x40,
	TGROUP_USE_EXECUTOR_ITEM_INDEX = 0x100,
	// "non eseguirlo piu'" - the RUNTIME "already performed" state of a
	// TGROUP_SINGLE_SHOT group. TRNG sets it in the group's FIRST command's
	// flags word when the group runs, refuses to perform a group carrying it,
	// persists it in savegame chunk 0x803F and clears it in flipeffect 345.
	// No installed level authors it in its script; it is purely runtime.
	TGROUP_DISABLED = 0x200,
	TGROUP_SINGLE_SHOT = 0x400,
	TGROUP_USE_ITEM_USED_BY_LARA_INDEX = 0x800,

	TGROUP_MOVEABLE = 0x1000,
	TGROUP_FLIPEFFECT = 0x2000,
	TGROUP_ACTION = 0x4000,
	TGROUP_CONDITION_TRIGGER = 0x8000,

};

enum NG_AMMO_FLAGS {
	AMMO_PUSH_TARGET = 0x02,
	AMMO_AMMO_PUSH_LARA = 0x04,
	AMMO_SET_GRENADE_TIMER = 0x08,
	AMMO_ADD_GUN_SHELL = 0x10,
	AMMO_ADD_SHOTGUN_SHELL = 0x20,
	AMMO_REMOVE_SHOTGUN_SHELL = 0x40
};

struct NG_MULTI_ENV_TRIPLET {
	uint16_t env_condition;
	int16_t distance_for_env;
	uint16_t extra;
};

struct NG_GLOBAL_TRIGGER {
	uint16_t flags = 0x0;
	uint16_t type = 0x00;
	int32_t parameter = 0x00;
	uint16_t condition_trigger_group = 0x00;
	uint16_t perform_trigger_group = 0x00;
	uint16_t on_false_trigger_group = 0x00;
};

struct NG_TRIGGER_GROUP_DATA {
	uint16_t plugin_id = 0;
	uint16_t flags = 0x00;
	uint16_t object = 0x00;
	uint16_t timer = 0x00;
};

#define NG_TRIGGER_GROUP_DATA_SIZE 0xff
struct NG_TRIGGER_GROUP {
	int32_t data_size = 0;
	NG_TRIGGER_GROUP_DATA data[NG_TRIGGER_GROUP_DATA_SIZE] = {};

	bool oneshot_triggered = false;
	bool was_executed = false;
};

struct NG_ORGANIZER_APPOINTMENT {
	int32_t time = 0;
	int16_t trigger_group = 0;
};

#define NG_ORGANIZER_MAX_APPOINTMENTS 4096
#define NG_FO_DEMO_ORGANIZER 0x0008   // run by the demo player alone, its times frames of the demo (trng_demo.cpp)
struct NG_ORGANIZER {
	int16_t flags = 0;
	int16_t parameters = 0; // NG_FO_DEMO_ORGANIZER: the recording's number; else unused
	uint32_t appointment_count = 0;
	NG_ORGANIZER_APPOINTMENT appointments[NG_ORGANIZER_MAX_APPOINTMENTS] = {};
};

#define NG_ITEM_GROUP_MAX_LIST 4096
struct NG_ITEM_GROUP {
	int16_t item_count = 0;
	int16_t item_list[NG_ITEM_GROUP_MAX_LIST] = {};
};

#define NG_ANIMATION_CONDTION_MAX_SIZE 4096
struct NG_ANIMATION {
	uint16_t animation_index = 0;
	uint16_t key_1 = 0;
	uint16_t key_2 = 0;
	uint16_t fan_flags = 0;
	NG_MULTI_ENV_TRIPLET environment = {};
	uint16_t state_or_animation_condition_count = 0;
	int16_t state_or_animation_condition_array[NG_ANIMATION_CONDTION_MAX_SIZE] = {};
};

#define NG_MULTI_ENV_CONDITION_MAX_TRIPLETS 128
struct NG_MULTI_ENV_CONDITION {
	int32_t env_condition_triplet_count = 0;
	NG_MULTI_ENV_TRIPLET env_condition_triplet_array[NG_MULTI_ENV_CONDITION_MAX_TRIPLETS] = {};
};

struct NG_TEST_POSITION {
	uint16_t flags = 0;
	uint16_t moveable_slot = 0;
	int16_t x_distance_min = 0;
	int16_t x_distance_max = 0;
	int16_t y_distance_min = 0;
	int16_t y_distance_max = 0;
	int16_t z_distance_min = 0;
	int16_t z_distance_max = 0;
	int16_t h_orient_diff_min = 0;
	int16_t h_orient_diff_max = 0;
	int16_t v_orient_diff_min = 0;
	int16_t v_orient_diff_max = 0;
	int16_t r_orient_diff_min = 0;
	int16_t r_orient_diff_max = 0;
};

// Params
// Parameters=PARAM_MOVE_ITEM, IdParamList, Flags (FMOV_), IndexItem,
// Direction (DIR_), Distance, Speed, MovingSound, FinalSound[, TurnSpeed]
//
// The manual (1.2.2.7) documents eight fields; newer NG_Center writes a NINTH,
// and TRNG's own loader (0x1006fee0) stores it BEFORE the two sounds in memory
// even though it comes last in the script. It is the yaw applied per frame by
// the DIR_TURNING_* directions, and the loader normalises IGNORE to 0 so each
// direction's own default takes over. Levels written against the older syntax
// simply have eight words and no turn speed - which is the same thing.
//
// `speed` is TWO fields for the profile mover: its low byte scales the
// horizontal profile and its high byte the gravity profile.
struct NG_MOVE_ITEM {
	uint16_t flags = 0;
	uint16_t index_item = 0;
	uint16_t direction = 0;
	uint16_t distance = 0;
	uint16_t speed = 0;
	int16_t moving_sound = 0;
	int16_t final_sound = 0;
	int16_t turn_speed = 0;
	bool defined = false;   // the level has a record of this id (log 1049) - an empty one names item or static 0
};

// Parameters=PARAM_COLOR_ITEM, IdParamList, ColorType (COLTYPE_), ItemIndex,
// Index1ColorRGB, Index2ColorRGB, SpeedChange   (manual, NG block 0x1b cat 4)
//
// The id is the lookup key, not a stored field, so what is kept per record is
// the six words after it - matching the DLL's own 14-byte stride and its field
// offsets (+4 = ItemIndex, +6 = Index1ColorRGB).
//
// The colour ids index the level's ColorRGB= palette (current_color_rgbs[]);
// Index2ColorRGB is 0xffff (IGNORE) unless the COLTYPE_ needs two colours.
struct NG_COLOR_ITEM {
	uint16_t flags = 0;
	uint16_t color_type = 0;      // COLTYPE_ 1 SET_COLOR / 2 SET_PULSE / 3 SHADE_COLORS
	uint16_t index_item = 0;      // an NGLE static id, as for PARAM_ROTATE_ITEM
	uint16_t color1_id = 0xffff;
	uint16_t color2_id = 0xffff;
	uint16_t speed = 0;           // frames per cycle, for the animated types
};

// COLTYPE_ constants (manual page 256).
#define NG_COLTYPE_SET_COLOR    1
#define NG_COLTYPE_SET_PULSE    2
#define NG_COLTYPE_SHADE_COLORS 3

struct NG_ROTATE_ITEM {
	bool defined = false;   // as NG_MOVE_ITEM's
	uint16_t flags = 0;
	uint16_t index_item = 0;

	uint16_t dir_h_rotation = 0;
	uint16_t h_rotation_angle = 0;
	uint16_t speed_h_rotation = 0;

	uint16_t dir_v_rotation = 0;
	uint16_t v_rotation_angle = 0;
	uint16_t speed_v_rotation = 0;

	int16_t moving_sound = 0;
	int16_t final_sound = 0;
};

// Parameters=PARAM_LIGHTNING (flipeffect 359 / 362). Field order and IGNORE
// defaults are the DLL loader's (0x10071ee0, a 0x1c-byte record): flags
// IGNORE->0, intensity ->32, size ->24, particle_durate ->24, interval <1 ->1,
// alfa ->1, beta ->5. The colour is a ColorRGB= id, resolved into a packed
// 0x00RRGGBB (`color`, IGNORE = white) when the level's records are published,
// because the palette is only the level's own at that point; the DLL resolves
// it at load, and LGTN_RANDOM_COLOR then mutates that copy in place, which is
// why `color` is runtime state here too. source/target keep their OTYPE_ bits:
// 0x2000 static, 0x4000 AI null-mesh OCB, none = NGLE moveable index.
enum NG_LIGHTNING_FLAGS {
	LGTN_PLAY_SOUND = 0x0001, LGTN_FLASH_SCREEN = 0x0002, LGTN_ADD_GLOVE_LIGHT = 0x0004, LGTN_EXPLODE_TARGET = 0x0008, LGTN_FIRE_LARA = 0x0010, LGTN_LARA_SCREAM = 0x0020,
	LGTN_KILL_TARGET = 0x0040, LGTN_GLOBAL_SOUND = 0x0080, LGTN_RANDOM_COLOR = 0x1000, LGTN_INCLINED_RANDOM = 0x2000, LGTN_HEARTHQUAKE = 0x4000
};

struct NG_LIGHTNING {
	uint16_t flags = 0;
	int16_t source = -1;
	int16_t target = -1;
	uint16_t color_id = 0xffff;
	uint32_t color = 0x00ffffff;
	int16_t intensity = 32;
	int16_t sound = -1;
	int16_t size = 24;
	int16_t particle_durate = 24;
	int16_t alfa = 1;
	int16_t beta = 5;
	int16_t interval = 1;
};

struct NG_BIG_NUMBER {
	uint16_t big_number = 0;
};

// CL_ constants (official TRNG Script Reference Manual, Mnemonics
// Section) - named colors used by PARAM_PRINT_TEXT's Color field (and
// other script commands that take a "Color (CL_...)" argument). The
// manual names these but doesn't give exact RGB values - NGResolveClColor
// (trng_script_parser.cpp) provides reasonable, visually-tuned RGB
// approximations for each.
enum NG_CL_COLOR {
	CL_BLINKING_WHITE = 1,
	CL_WHITE = 2,
	CL_RED = 3,
	CL_BLUE = 4,
	CL_METAL = 5,
	CL_GOLD = 6,
	CL_DARKMETAL = 7,
	CL_YELLOW = 8,
};

// FT_ constants (official TRNG Script Reference Manual, Mnemonics
// Section) - used by PARAM_PRINT_TEXT's FontType field. The low nibble
// (values 1-11) is a mutually-exclusive alignment preset that OVERRIDES
// the record's own X/Y position when non-zero (per the manual: "To use a
// FT_ prefixed position type IGNORE in the X_Position and Y_Position
// fields"); the higher bits are independently-combinable relative size/
// style modifiers.
enum NG_FT_TYPE {
	FT_ALIGNMENT_MASK = 0x000F,
	FT_BOTTOM_CENTER = 1,
	FT_TOP_CENTER = 2,
	FT_CENTER_CENTER = 3,
	FT_TOP_LEFT = 4,
	FT_TOP_RIGHT = 5,
	FT_BOTTOM_LEFT = 6,
	FT_BOTTOM_RIGHT = 7,
	FT_UNDER_LEFT_BARS = 10,
	FT_UNDER_RIGHT_BARS = 11,

	FT_SIZE_HALF_WIDTH = 0x0010,
	FT_SIZE_HALF_HEIGHT = 0x0020,
	FT_SIZE_HALF_CHAR = 0x0030,
	FT_SIZE_DOUBLE_WIDTH = 0x0040,
	FT_SIZE_DOUBLE_HEIGHT = 0x0080,
	FT_SIZE_DOUBLE_CHAR = 0x00C0,
	FT_SIZE_MICRO_CHAR = 0x0100,
	FT_SIZE_NO_BORDER = 0x0400,   // an accented letter is drawn without its mark (text.h)
	FT_SIZE_ATOMIC_CHAR = 0x0800,
	FT_NARROW_CHARS = 0x1000,
	FT_BLINK_CHARS = 0x2000,
};

// Diagnostic=ENABLED in the script's [Options] (FlagOptions bit 0; log 897).
extern bool NGScriptDiagnosticsEnabled();

// Resolves a CL_ constant to a real 24-bit RGB color (0x00RRGGBB).
// Returns a mid-gray for an unrecognized/zero value rather than failing,
// so a record with an unexpected color field still renders as *something*
// visible.
extern uint32_t NGResolveClColor(uint16_t cl_color);
// The same, WITHOUT the level's FLEP palette repaint applied - the port's tuned
// value for an unpatched game.
extern uint32_t NGResolveClColorStock(uint16_t cl_color);

// The current level's TextFormat= command (NG block 0x06). Per the manual its
// syntax is `TextFormat=Color (CL_), FormatFlags (FT_), BlinkTime,
// SizeCharacterMenu (SC_)`, the Color is "the default color for the print
// string flip-effect" and the FormatFlags set "the default position of text" -
// i.e. these are the level-wide defaults for the narration/subtitle flipeffects
// (64, 67, 203, 207, 208) whenever no PARAM_PRINT_TEXT record supplies its own.
//
// The manual's documented defaults when a level sets no TextFormat at all are
// `CL_WHITE, FT_BOTTOM_CENTER`. `0xffff` means IGNORE in any field.
//
// Worth knowing: every level in this collection that sets TextFormat sets the
// same thing - CL_GOLD with FT_TOP_CENTER (Movement At The Monastery, Lair Of
// The Monkey King, Another Bloody Christmas, Coyote Creek 2, by four different
// authors), so that pairing is effectively the community's narration style.
// Records exist per level (a script has one per [Level]/[Title] section), so they
// are collected per level at parse time and the pair for the level being played
// is published by NGLoadTablesForLevel.
#define NG_TEXT_FORMAT_IGNORE 0xffff
// Customize=CUST_STATIC_TRANSPARENCY, GlassOpacity, IceOpacity - percentages
// from 0 (invisible) to 100 (opaque), applied to statics carrying OCB bit 8
// (glass) or 16 (ice). The manual's documented defaults when a level sets no
// such command are Glass 50 / Ice 81.
// OCBS_ATTIVO: the static is whole (the exe's own bit; a shatter clears it).
// OCBS_SALVARE: a TRNG trigger changed it - set by every trigger that touches a
// static (move, rotate, colour, 160-165, 180-190, scale, the mine) and the test,
// with !ACTIVE, that puts a static into the savegame's 0x8022 list (log 1129).
#define NG_STATIC_OCB_ACTIVE       0x0001
#define NG_STATIC_OCB_SAVE         0x0002
#define NG_STATIC_OCB_NO_COLLISION 0x0004
#define NG_STATIC_OCB_GLASS        0x0008
#define NG_STATIC_OCB_ICE          0x0010
#define NG_STATIC_OCB_SCALE        0x1000
// The contact OCBs (TRNG's handler 0x1005c767, log 971): Lara touching the
// static loses CUST_SET_STATIC_DAMAGE's hit points (32), catches fire (64),
// sets it off as a mine (128), is poisoned (256), or runs the heavy triggers
// of its sector (2048). The first four only when NG_STATIC_OCB_SCALE is clear
// (the scale shares the bits); the heavy test is `Flags & 0x1800`, so every
// SCALED static Lara touches runs its sector's heavy triggers as well.
#define NG_STATIC_OCB_DAMAGE       0x0020
#define NG_STATIC_OCB_BURN         0x0040
#define NG_STATIC_OCB_MINE         0x0080
#define NG_STATIC_OCB_POISON       0x0100
#define NG_STATIC_OCB_HEAVY        0x0800
// TRNG masks the scale magnitude with 0x0FF8 (NOT 0x0FFF) - it discards the low
// 3 bits, which conveniently also drops the engine's runtime "visible" bit 0.
// Verified against Tomb_NextGeneration.dll @0x100ced2f (and ..cec48 for bbox):
// scale = (flags & 0x0FF8) / 400.0, i.e. stored 400 == 1.0x.
#define NG_STATIC_OCB_SCALE_MASK   0x0ff8
#define NG_STATIC_OCB_SCALE_IDENTITY 400
// The SDK's OCBS_SHATTER_SPECIFIC: this static instance breaks only by the
// ammo types listed in Customize=CUST_SHATTER_SPECIFIC (see NG_LEVEL).
#define NG_STATIC_OCB_SHATTER_SPECIFIC 0x2000
// The SDK's OCBS_HARD_SHATTER - only when NG_STATIC_OCB_SCALE is clear (the
// scale magnitude shares the bit). Rules: NGShatterAllows* (log 833).
#define NG_STATIC_OCB_HARD_SHATTER 0x0400
// Customize=CUST_STATIC_TRANSPARENCY of the current level, as the alpha TRNG
// draws a glass / ice static with (0..255; factory 0x80 / 0xd0 - log 901).
uint16_t NGStaticGlassAlpha();
uint16_t NGStaticIceAlpha();

// Customize=CUST_SET_TEXT_COLOR, <TT_ text type>, <CL_ colour>.
//
// The colour is a CL_ constant, and TRNG's CL_ constants ARE tomb4's own
// PrintString colour indices - the whole list lines up one for one with the
// exe's `VetColoriFont` palette (CL_RED 3, CL_BLUE 4, CL_METAL 5, CL_GOLD 6,
// CL_DARKMETAL 7, CL_YELLOW 8), so a CL_ value needs no translation: it IS the
// index to pass to PrintString. What the index PAINTS is the level's business -
// a game that repaints the palette through FLEP (Mists of Avalon, Kitten
// Adventure) changes what CL_METAL looks like without changing this number.
//
// 0xff = the type keeps its stock colour. A [Title] record applies to every
// level, per the manual's own remark.
#define NG_TT_COUNT 28
#define NG_TT_ITEM_NAME 0
#define NG_TT_MAIN_MENU_OFF 11   // the title menu's other entries (exe 0x4518E2 ..; stock colour 2)
#define NG_TT_MAIN_MENU_ON 26    // its selected entry (exe 0x4518DB ..; stock colour 1)
#define NG_TT_SAVEGAME_DESCRIPTION_OFF 16   // a save list line (Patch_C3; stock colour 2)
#define NG_TT_SAVEGAME_DESCRIPTION_ON 17    // the selected one (stock colour 1)
#define NG_TT_COLOR_UNSET 0xff
extern uint8_t ng_text_type_color_per_level[MAX_NG_LEVELS][NG_TT_COUNT];
extern uint8_t ng_text_type_color[NG_TT_COUNT];
// The PrintString colour index for a TT_ text type, or `stock_color` when the
// level set none.
extern int32_t NGTextTypeColor(int32_t text_type, int32_t stock_color);

extern uint16_t ng_text_format_color_cl_per_level[MAX_NG_LEVELS];
extern uint16_t ng_text_format_blink_time_per_level[MAX_NG_LEVELS];
extern uint16_t ng_text_format_flags_ft_per_level[MAX_NG_LEVELS];
// TextFormat's 4th field, SizeCharacterMenu (SC_): the size of TRNG's
// "default texts" - the title menu, options, inventory item names, the
// save/load list - NOT the print-text flipeffects (they carry their own SC_)
// and NOT the legend. The manual warns it is a GLOBAL that keeps "the last
// level played"'s value, so it is published sticky: a level that says IGNORE
// leaves it alone (log 591). Movement At The Monastery sets SC_HALF_SIZE in
// both its levels, which is why its menu is half the NG-font law.
extern uint16_t ng_text_format_size_sc_per_level[MAX_NG_LEVELS];
extern uint16_t ng_menu_size_sc;
// Width / height factors for the current ng_menu_size_sc (1.0 when unset).
float NGMenuSizeScaleW();
float NGMenuSizeScaleH();
// TRNG's size byte for an SC_ value - the DLL's table 0x10168818.
uint8_t NGSizeByteForSC(uint16_t sc_value);
// The size byte TextFormat='s menu size and the ammo counter get: the reader's
// switch (0x1006c2bd), which agrees with the table for 0..6 and gives 0 for the
// rest (log 763, log 901).
uint8_t NGSizeByteForTextFormatSC(uint16_t sc_value);
extern uint16_t ng_text_format_color_cl;
extern uint16_t ng_text_format_blink_time;
extern uint16_t ng_text_format_flags_ft;

// Customize=CUST_SHOW_AMMO_COUNTER, Color, FormatFlags (FT_), BlinkTime,
// SizeCharacter (SC_), ShowCounterFlags (SHOWC_).
//
// Shows the current weapon's ammo on screen while Lara holds a weapon. The
// first four fields are exactly TextFormat='s, read by the same routine, which
// stores an IGNORE as colour 2, FT 1, blink 0x10, SC 0 - so once `enabled`, no
// field here is IGNORE (log 901). Same per-level collection and
// NGLoadTablesForLevel publish as the TextFormat fields above.
//
// FormatFlags' low nibble is the FT_ position (1-11; any other number - the 14 of
// Beyond the Basics' kit, the Monastery and TRBiohazard - is TRNG's top left corner,
// log 1230), its 0x1000 / 0x2000 the narrow letters and the blink. The size is
// SizeCharacter's (SC_, log 560). See DrawNGAmmoCounter.
//
// The two picture flags put ONE character of the level's font in the name's place - the
// weapon's wins when both are set (log 1230).
#define NG_SHOWC_OMIT_AMMO_NAME     0x0001
#define NG_SHOWC_USE_GRAPHIC_AMMO   0x0002
#define NG_SHOWC_USE_GRAPHIC_WEAPON 0x0004

struct NG_AMMO_COUNTER_SETTINGS {
	bool enabled = false;
	uint16_t color_cl = NG_TEXT_FORMAT_IGNORE;
	uint16_t flags_ft = NG_TEXT_FORMAT_IGNORE;
	uint16_t blink_time = NG_TEXT_FORMAT_IGNORE;
	uint16_t size_sc = NG_TEXT_FORMAT_IGNORE;
	uint16_t showc_flags = 0;
};
extern NG_AMMO_COUNTER_SETTINGS ng_ammo_counter_per_level[MAX_NG_LEVELS];
extern NG_AMMO_COUNTER_SETTINGS ng_ammo_counter;

// Customize=CUST_BAR, BarType (BAR_), FlagsBar (FBAR_), XOrigin, YOrigin,
// XSize, YSize, IdColor1, IdColor2, Extra
//
// Origin/size are pixels against a 640x480 reference - the same reference
// GetRenderScale already assumes - so they transfer to MOD_LEVEL_BAR_INFO
// unscaled. IGNORE in any of the four preserves the engine default.
//
// IdColor1/IdColor2 are **ColorRGB= palette ids**, not CL_ constants. They are
// resolved as TRNG does it, while the record is read, against the ColorRGB= lines
// above it (rgb1 / rgb2) - the manual's own warning: a colour typed below the
// CUST_BAR line is not known yet (green). Until log 1049 they were resolved when
// the level was published, so that such a colour worked here.
// BAR_DAMAGE/BAR_COLD and NG_BAR_TYPE_COUNT=10 are NOT in the cached 1.2.2.7
// manual, which only documents the four standard bars plus BAR_CUSTOM1..4 -
// but the PLUGIN SDK's own Tomb_NextGeneration.h (every cached plugin source,
// e.g. resources/PLUGIN_SDK_STORE/Plugin/plugin_trng_final_vc2010_sources)
// spells out the full, later list: HEALTH=0, DASH=1, AIR=2, LOAD_LEVEL=3,
// CUSTOM1..4=4..7, **DAMAGE=8, COLD=9**, BAR_CUST_TOT=10 - CUST_BAR's BarType
// field can customize the geometry/colour of the damage-room and cold-water
// indirect bars too, not just the four standard bars and four customs.
// Confirmed against Kitten Adventure's own Tomb_NextGeneration.dll 1.3.0.7:
// its bar-record reset loop (disassembled at 0x100ba782) zeroes ten 0x19-byte
// records (`cmp ..., 0xa; jge`), matching BAR_CUST_TOT=10 exactly. The
// level's own script customizes BarType 8 (log 409) - our old
// NG_BAR_TYPE_COUNT=8 rejected it as "unknown BarType 8" and silently dropped
// the big bottom-of-screen geometry it authored for its damage-room-driven
// shooting-challenge bar (see NG_DAMAGE_SETUP's org_x/org_y/size_x/size_y).
enum NG_BAR_TYPE {
	BAR_HEALTH = 0,
	BAR_DASH = 1,
	BAR_AIR = 2,
	BAR_LOAD_LEVEL = 3,
	BAR_CUSTOM1 = 4,
	BAR_CUSTOM2 = 5,
	BAR_CUSTOM3 = 6,
	BAR_CUSTOM4 = 7,
	BAR_DAMAGE = 8,
	BAR_COLD = 9,
	NG_BAR_TYPE_COUNT = 10,
};
// FlagsBar (log 1232). A record's IGNORE sets nothing: TRNG's store is skipped (1.3.0.7
// 0x1006ab83, 1.2.2.6 0x10055d97) and the word is the 0 each level's records start with,
// or the [Title]'s. Until log 1232 the port kept IGNORE as 0xffff - every flag - and then
// took a bar with bit 4 for a countdown of its show time, a mode TRNG does not have: the
// enemy health bars of the Louvre and Shadow of Darkness and Wadi El-Rayan's boss bar stood
// at 100 for good.
//
// SOUND_BAR_ANIM: tomb4's audio slider (DoSlider) in the bar's place, Extra = the ColorRGB
// of its mask (IGNORE = 808080) - the four engine bars in every build (patches 0xBA-0xBD),
// the damage, cold and custom ones from 1.2.2.7.
#define NG_FBAR_SOUND_BAR_ANIM 0x0001
#define NG_FBAR_SHOW_BAR_NAME  0x0002
// From 1.2.2.7 too, a custom bar only (the SDK header's name; the manual has no such flag):
// Extra is the size of the boat's tank, the value Local Long Delta in percent of it.
#define NG_FBAR_USED_FOR_BOAT_FUEL 0x0004

// Enemy= NEF_ flags. Where these overlap the slot structure's own Flags word
// (offset 0x32, the OBJECT_INFO bitfield here) they ARE that word's bits, which
// is why NEF_HIT_* land exactly on HitEffect and NEF_ONLY_EXPLODE exactly on
// `undead`. Confirmed against the SDK's FSLOT_ constants and against TRNG's own
// Enemy= application loop - see trng_script_parser.cpp.
#define NEF_EXPLODE               0x0001
#define NEF_EXPLODE_AFTER         0x0002
#define NEF_NON_TARGET            0x0004
#define NEF_HIT_DEFAULT           0x0008   // "leave the hit response alone"
#define NEF_SET_AS_CREATURE       0x0010
#define NEF_SET_AS_BRIDGE_FLAT    0x0020
#define NEF_SET_AS_BRIDGE_TILT1   0x0040
#define NEF_SET_AS_BRIDGE_TILT2   0x0080
#define NEF_EASY_HEAVY_ENABLING   0x0100
#define NEF_HIT_MASK              0x0C00   // HIT_BLOOD 0x400, HIT_SMOKE 0x800, HIT_FRAGMENTS 0xC00
#define NEF_ONLY_EXPLODE          0x1000   // immune to everything but explosives
#define NEF_SET_AS_MORTAL         0x2000   // clears that immunity
#define NEF_SAVE_MESH_VISIBILITY  0x4000

struct NG_CUST_BAR {
	bool set = false;
	uint16_t flags = 0;
	int16_t org_x = -1;
	int16_t org_y = -1;
	int16_t size_x = -1;
	int16_t size_y = -1;
	uint16_t id_color1 = 0xffff;   // 0xffff: the bar's own colour
	uint16_t id_color2 = 0xffff;
	uint32_t rgb1 = 0;             // what the two ids named when the record was read (0xRRGGBB, log 1049)
	uint32_t rgb2 = 0;
	uint16_t extra = 0xffff;
	uint32_t extra_long = 0;       // TRNG's second form of Extra: the slider's mask colour, or the tank's size
	bool from_title = false;   // the record is [Title]'s, carried to this level (for the trace only)
};
extern NG_CUST_BAR ng_cust_bars_per_level[MAX_NG_LEVELS][NG_BAR_TYPE_COUNT];
// The colour of a bar's IdColor1 (which = 1) or IdColor2 (2); false for IGNORE, the bar's
// own colour. TRNG turns the id into a colour while it reads the record (DLL 1.3.0.7
// 0x1006ac2d / 0x1006ac8d -> 0x1007cda2), so a record inherited from [Title] carries the
// TITLE's colours into every level, and an id nothing above the line defines is green.
bool NGCustBarColor(const NG_CUST_BAR &bar, int32_t which, uint32_t *rgb);
// Make a level's loading bar ready before the level is loaded - TRNG reads the new
// level's script first (0x10081791 at tomb4's 0x450E07), then the level loads under
// the new level's bar (log 1034).
void NGPublishLoadingBar(int32_t level);
// FlagsBar bit 8, FBAR_DRAW_ALWAYS in the SDK header and absent from the
// manual: the health, dash and air bar of the level are drawn all the time
// (DLL 1.3.0.7: 0x100d2035 keeps tomb4's health-bar counter at 2, 0x100d1f9d
// hands the dash bar 119 for a full 120, 0x100d1f5d is the first test of
// DrawAirBar's patch 0x16). Log 836.
#define NG_FBAR_DRAW_ALWAYS 0x0008
bool NGBarDrawAlways(NG_BAR_TYPE bar_type);

// Customize=CUST_PARALLEL_BARS FlagsParallelBar (PB_...) values (manual page 404)
#define PB_PROGRESSIVE_CHARGE   0x0001
#define PB_LARA_CAN_SLIDE       0x0002
#define PB_MULTIPLE_ENDINGS     0x0004
#define PB_DOUBLE_FACE          0x0008
#define PB_SHOW_CHARGE_BAR      0x0010
#define PB_SHOW_CHARGE_COUNTER  0x0020

// Customize=CUST_PARALLEL_BARS, FlagsParallelBar (PB_...), SpeedForSlide
// The TRNG DLL keeps one flags word per level and lara_as_pbleapoff tests it
// (handler 0x1001c754: flags & PB_DOUBLE_FACE skips the facing comparison, so
// the strong OCB/100 jump applies from both sides of the bar). The PB_ values
// are defined above.

struct NG_CUST_PARALLEL_BARS {
	bool set = false;
	uint16_t flags = 0;
	int16_t speed_for_slide = -1;
	int16_t max_turns = 10;      // MaxTurns, the manual's default (log 825)
};
extern NG_CUST_PARALLEL_BARS ng_cust_parallel_bars_per_level[MAX_NG_LEVELS];

// PARAM_PRINT_TEXT record ($0005) - confirmed field layout from the
// official TRNG Script Reference Manual (Parameters=PARAM_PRINT_TEXT
// section): "IdPrintText, Color (CL_...), FontType (FT_...), BlinkTime,
// DurateTime, X_Position, Y_Position". Used by the "Text. Print
// formatted ... string" flip effect family (203/207/208/363 etc, all
// implemented via NGShowSubtitle).
//
// The parse leaves the fields as TRNG's does (ScansioneTextFormat, 1.3.0.7
// 0x1006c19b, log 1220): an IGNORE colour is CL_WHITE (2), an IGNORE FT word 1
// (FT_BOTTOM_CENTER, no size, no flags); every other value - 0 included - is
// the record's. A record's colour, format and size are its own: the level's
// TextFormat= styles only prints WITHOUT a record. `defined` tells a record the
// level has from an id it does not - TRNG resets its id table to -1 at each
// level load (0x1006d83b) and a print naming a missing id shows nothing
// (flipeffects 203 / 207-210: "ERROR: missing PARAM_PRINT_TEXT with id=%d",
// 0x100a28b6; 205 / 206 silently, 0x100a2b75 / 0x100a2e5a).
struct NG_PRINT_TEXT {
	bool defined = false;             // the level's script has this id (NGPrintTextDefined)
	uint16_t color_cl = 0;            // CL_ constant (see NGResolveClColor) - the record's OWN authored color, not a caller-supplied default; IGNORE is stored as CL_WHITE
	uint16_t font_type_ft = 0;        // FT_ constants: low nibble (1-11) = position preset (x/y, when BOTH are given, win over it - TRNG's AggiornaPosStringa), high bits = size modifiers (FT_SIZE_*, FT_NARROW_CHARS, FT_BLINK_CHARS); IGNORE is stored as FT_BOTTOM_CENTER
	int16_t blink_time = -1;          // the record's BlinkTime, raw (-1 = IGNORE). TRNG's parse makes IGNORE 16 but its draw never reads a record's blink time (the global speed of flipeffect 75 / TextFormat= blinks every line) - the open list
	int16_t duration_seconds = -1;    // seconds to show on screen; -1 = forever (caller must flip364/204 to remove)
	int16_t x_position = -1;          // pixels at a 1024x768 reference resolution, scaled proportionally to actual resolution; -1 = use font_type_ft's alignment preset instead
	int16_t y_position = -1;          // same reference resolution; -1 = use alignment preset. When set, this is the character BASELINE, not the top.
};

// AddEffect= command (NG block 0x0e):
//   AddEffect=Id, EffectType (ADD_), FlagsEffect (FADD_), JointType (JOINT_),
//             DispX, DispY, DispZ, DurateEmit, DuratePause, <per-type extras>
// A per-object effect (light, flame, smoke, mist, blood) attached to a moveable
// by ACTION 48 and removed by ACTION 49 - note those are actions, not
// flipeffects. Movement At The Monastery defines 65 of these and performs 256
// attach/detach operations, so it is a level-wide system: the yellow-green halo
// around the title screen's boulder is ADD_LIGHT_GLOVE with intensity 1000.
struct NG_ADD_EFFECT {
	uint16_t effect_type = 0;              // NG_ADD_EFFECT_TYPE (0 = NG_ADD_NOTHING; that enum is declared further down this header)
	uint16_t flags_fadd = 0;               // FADD_: 0x0002 IGNORE_STATUS (run even for a non-active item), 0x0100 CONTINUE_EMIT (emit every frame, ignore the durations)
	uint16_t joint_type = 0;               // JOINT_: mesh/bone the effect hangs off (0 = single mesh / pubis)
	int16_t disp_x = 0;                    // displacement from that joint, in the moveable's own axes
	int16_t disp_y = 0;                    // negative is UP
	int16_t disp_z = 0;                    // positive is FORWARD
	uint16_t durate_emit = 0;              // frames of emission, then...
	uint16_t durate_pause = 0;             // ...frames of pause (both ignored when FADD_CONTINUE_EMIT is set)
	// Per-type extras. For the four light types the script order is
	// Intensity, MaxSpotlightDistance, LightColor.
	uint16_t light_intensity = 0;
	uint16_t light_max_spot_distance = 0;
	uint16_t light_color = 0;              // a colour index, NOT an RGB triple; appears to share the documented MIST_COL_ numbering (see trng_add_effect.cpp)
	// ADD_MIST extras: "Size of Mist Ball" (default 12), "Number of Mist Balls"
	// (1-4), "Color of Mist" (a MIST_COL_ value) and "Persistence of Mist"
	// (default 6, longer values leave a wake behind a moving object).
	uint16_t mist_size = 0;
	uint16_t mist_ball_count = 0;
	uint16_t mist_color = 0;
	uint16_t mist_persistence = 0;
	// ADD_FLAME extras.
	uint16_t flame_intensity = 0;
	uint16_t flame_burn_lara = 0;
	uint16_t flame_direction = 0;
};

// Elevator= command (NG block 0x0c):
//   Elevator=ElevatorIndex, ClickFloorDistance, NumberOfFloors, ElevatorFlags
//            (EF_...), FirstDoorIndex, InnerKeyPadIndex, Speed, Frame items array
// A multi-floor NGLE-scripted lift - see trng_elevator.h for the runtime
// side (the 8-state machine, floordata actions 27/28,
// GT_ELEVATOR_STARTS_FROM_FLOOR/STOPS_AT_FLOOR). Confirmed real compiled
// records across 3 installed games (TRBiohazard, TheTeam-CoyoteCreek2,
// Titak-MistsOfAvalon-final): the 7 fixed fields below plus a variable
// FrameItems tail whose length is simply block.size_words - 7 (no separate
// count field) - each entry an NGLE id for an auxiliary cage mesh/item that
// must move in lockstep with the main elevator item. Doors are NEVER listed
// here - EF_MULTI_DOORS/EF_SINGLE_DOOR auto-discover them (see
// trng_elevator.cpp) by scanning for a DOOR_TYPE-range item at
// FirstDoorIndex's room/X/Z with Y matching each computed floor's height.
#define EF_MULTI_DOORS      0x0001
#define EF_SINGLE_DOOR      0x0002
#define EF_INNER_KEYPAD     0x0004
#define EF_MODE_YO_YO       0x0008
#define EF_MODE_STOP_AND_GO 0x0010
#define EF_DOUBLE_DOOR      0x0020

// TRNG keeps the frame items as words at record + 0x58, up to the field at
// + 0x1FA, and its parser has no bound of its own (DLL 0x1006f72f): 209 fit.
// Was 32, and Challenge of the High Priest's last level links 33 items to one
// elevator (log 916).
#define MAX_NG_ELEVATOR_FRAME_ITEMS 209
#define MAX_NG_ELEVATORS 32 // manual: "up to 20 elevators for a level" (line 24986)

struct NG_ELEVATOR {
	uint16_t elevator_ngle_id = 0xffff;
	uint16_t click_floor_distance = 0;
	uint16_t number_of_floors = 0;
	uint16_t elevator_flags = 0;
	uint16_t first_door_ngle_id = 0xffff;
	uint16_t inner_keypad_ngle_id = 0xffff;
	uint16_t speed = 0xffff;
	uint16_t frame_item_ngle_id[MAX_NG_ELEVATOR_FRAME_ITEMS] = {};
	uint16_t frame_item_count = 0;
};

// ColorRGB= command (NG block 0x1a) - a small level-defined color palette,
// referenced by id from WindowsFont records (color_rgb_id/shadow_color_rgb_id)
// and, generically, anywhere else a script command takes a "ColorRgbId"
// argument. Confirmed real: Movement At The Monastery's id 5 = dark red
// (136,0,21), id 6 = warm tan (163,105,48), matching the reference TRNG
// engine's title-card colors exactly.
struct NG_COLOR_RGB {
	uint8_t r = 0;
	uint8_t g = 0;
	uint8_t b = 0;
	bool defined = false;   // the level has a ColorRGB= of this id; false = black by accident (log 1049)
};

// WindowsFont= command (NG block 0x20) - defines a font the original engine
// renders via real Windows/GDI TrueType support (as opposed to the classic
// bitmap DEFAULT_CHAR_TABLE font, or a level-custom WAD-baked bitmap font -
// see the manual's own "Do not confuse the common game font... with the
// Windows Font" remark). Confirmed via the official TRNG Script Reference
// Manual + this level's own data:
// - window_font_name is a STANDARD string-table id (resolved via
//   NGGetString with the id used as-is, NOT OR'd with 0x8000/ng_strings):
//   the language file's own index, as TRNG's GetString reads it. This
//   level's id 81 is "Maiandra GD" (font 2) and 84 "Verdana" (fonts 1, 3),
//   matching the manual's own remark "The name in this field is also in the
//   Strings section." CORRECTION (log 1219): until then NGGetString read a
//   standard id 3 strings early, and this comment said 84 was "Maiandra GD".
//   The name may carry a character set, "204:Arial" (NGWindowsFontFaceName).
//   Resolving the face generically (by name, not a hardcoded file) is
//   specific/trng_ttf_font.cpp's job.
// - windows_font_flags are real WFF_ bits (WFF_BOLD=1, WFF_ULTRA_BOLD=2,
//   WFF_LIGHT=4, WFF_SHADOW=8, WFF_ITALIC=16, WFF_UNDERLINE=32,
//   WFF_LEFT_ALIGN=128, WFF_RIGHT_ALIGN=256, WFF_CENTER_ALIGN=512,
//   WFF_FORCE_FIXED_PITCH=1024, ...) - confirmed against this level's own
//   id 1 (0x499 = WFF_BOLD+WFF_SHADOW+WFF_ITALIC+WFF_LEFT_ALIGN+
//   WFF_FORCE_FIXED_PITCH), matching the reference's bold italic "Movement"
//   title exactly.
// - size_font is in pixels at a 1024x768 reference resolution (per the
//   manual), scaled proportionally to actual resolution - same convention
//   as NG_PRINT_TEXT's x/y, NOT the 0-1000 convention used elsewhere.
// - color_rgb_id / shadow_color_rgb_id are ColorRGB= ids; 0xffff = unset. What is
//   drawn is text_rgb / shadow_rgb (0xRRGGBB): TRNG turns the ids into colours while
//   it reads the record (1.3.0.7 0x10072476 / 0x100724cb -> 0x1006c3e9), white for a
//   text id it does not know, black for a shadow's - and a colour typed BELOW the
//   font it does not know yet (log 1049).
struct NG_WINDOWS_FONT {
	uint16_t window_font_name = 0xffff;
	uint16_t windows_font_flags = 0;
	uint16_t size_font = 0;
	uint16_t color_rgb_id = 0xffff;
	uint16_t shadow_color_rgb_id = 0xffff;
	uint32_t text_rgb = 0x00ffffff;
	uint32_t shadow_rgb = 0x00000000;
};

// TRNG Damage= command (damage rooms / cold water rooms customization).
#define DMG_INDIRECT_BAR 0x0001
#define DMG_ONLY_PAD 0x0002
#define DMG_INCREASE_BAR 0x0004
#define DMG_COLD_WATER 0x0008
#define DMG_POISON_LARA 0x0010
#define DMG_BURNING_DEATH 0x0020
#define DMG_SLOW_DISAPPEARING 0x0040
#define DMG_BURNING_SCREAM 0x0080
#define DMG_ALERT_BEEP 0x0100
#define DMG_LITTLE_TEXT 0x0200

// The defaults are TRNG's for a DAMAGE room in a level with no Damage= command
// (DLL 1.3.0.7 0x100692d9, and the manual's "Default values"): indirect bar +
// slow disappearing + alert beep, 16 seconds, 6 to restore, yellow, no name,
// blinking from 20 %. Until log 912 they were 30 / 10 seconds, the indirect bar
// alone and 15 % - Kitten's two damage rooms gave Lara twice their time.
struct NG_DAMAGE_SETUP {
	bool is_set = false;
	uint16_t flags = DMG_INDIRECT_BAR | DMG_SLOW_DISAPPEARING | DMG_ALERT_BEEP;
	uint16_t seconds_for_death = 16;
	uint16_t seconds_for_restore = 6;
	uint32_t bar_color = 0x00F6F923; // TRNG default for damage rooms
	uint16_t bar_name_string = 0xffff;
	uint16_t blink_percentage = 20;

	// Geometry from Customize=CUST_BAR, BarType BAR_DAMAGE/BAR_COLD (see
	// NG_BAR_TYPE) - -1 means IGNORE, i.e. keep this port's own default rect
	// (S_DrawNGDamageBar/S_DrawNGColdBar). Damage= itself carries no geometry
	// fields (the manual is explicit: position/size are not among its
	// arguments), so a level that wants this bar somewhere other than the
	// small under-health default customizes it via CUST_BAR instead, exactly
	// like the four standard bars.
	int16_t org_x = -1;
	int16_t org_y = -1;
	int16_t size_x = -1;
	int16_t size_y = -1;

	// The same CUST_BAR record's two colours (log 1049). TRNG's routine (1.3.0.7
	// 0x100bf0d2): a colour 1 other than the bar's own takes the place of the
	// Damage= colour - of the inverted one too, so such a bar does not flash - and
	// colour 2 is the bar's other colour (IGNORE = black).
	bool has_bar_rgb1 = false;
	uint32_t bar_rgb1 = 0;
	uint32_t bar_rgb2 = 0;

	// FBAR_SOUND_BAR_ANIM (0x100bf201): the slider's mask colour.
	bool slider = false;
	uint32_t slider_mask = 0;
};

extern NG_DAMAGE_SETUP current_damage_room_setup;
extern NG_DAMAGE_SETUP current_cold_water_setup;

// TRNG Image= command + Customize=CUST_BACKGROUND (background pictures for
// inventory/pause/load-save/loading-level screens, shown via a BMP in the
// level's Pix folder) and the IMAGES_SHOW_IMAGE_WITH_DATA_IN_X_IMAGE_
// SCRIPT_COMMAND_FOR_SECONDS flip effect (a transient on-screen popup image,
// e.g. an achievement/rank-up card). Levels can define dozens of these
// (Movement At The Monastery goes up to id 57), well past the original 32.
#define MAX_NG_IMAGE_COMMANDS 2000   // TRNG's id table (VetID[MAX_IMAGES * 10], 1.3.0.7 block +0x1454); 64 until log 1212

struct NG_IMAGE_COMMAND {
	bool is_set = false;
	uint16_t image_file = 0xffff;
	uint16_t flags = 0;
	// Position/size are in the script's 0-1000 normalized screen-space unit
	// (confirmed against this level's own values, e.g. x=715,y=500 for a
	// card sitting right-of-center - out of range for a raw-pixel or
	// GetRenderScale(640x480-reference) interpretation, but a clean
	// fraction of screen width/height at 0-1000).
	uint16_t x_position = 0;
	uint16_t y_position = 0;
	uint16_t size_x = 0;
	uint16_t size_y = 0;
	uint16_t audio_track = 0xffff;
	// EffectTime: frames the IF_EFFECT_* entry takes. The manual's default for
	// IGNORE is 30 ("one second"); resolved at parse time (log 588). A typed 0
	// stays 0 and runs as one frame, as TRNG's PreparaEffetti does (log 1014).
	uint16_t effect_time = 30;
};

// IF_ constants (Image= ImageFlags field), from the script manual's own list.
//
// IF_POP_IMAGE is the one that decides HOW flipeffect 217 shows the image, and
// it is not a detail: without it the image is NOT an overlay at all. The manual
// splits the two modes explicitly - "a pop up image will be drawn over the game
// screen as the game goes on. A non pop up image will be drawn over the game
// screen when the game is paused" - so a non-pop-up image freezes the game and
// holds until its time runs out or (with IF_QUIT_ESCAPE) the player dismisses
// it. Movement At The Monastery's two intro screens are non-pop-up, which is
// why their own artwork reads "--- Press escape to exit ---".
#define IF_TRANSPARENCE 0x0001
#define IF_POP_IMAGE 0x0002
#define IF_FULL_SCREEN 0x0004
#define IF_OVER_FLYBY 0x0008
#define IF_QUIT_ESCAPE 0x0010
#define IF_EFFECT_ZOOM 0x0020
#define IF_EFFECT_FROM_TOP 0x0040
#define IF_EFFECT_FROM_BOTTOM 0x0080
#define IF_EFFECT_FROM_LEFT 0x0100
#define IF_EFFECT_FROM_RIGHT 0x0200
#define IF_PLAY_AUDIO_TRACK 0x0400
#define IF_PRELOAD 0x0800
#define IF_OVER_FIXED_CAMERA 0x1000
#define IF_LOOP_AUDIO_TRACK 0x2000
// The plugin SDK's Tomb_NextGeneration.h: IF_CRYPTIC is 0x4000 and 0x8000 is
// IF_EFFECT_CROSS_FADE (the manual's constant table lists 16384 for CRYPTIC
// too). 0x8000 was CRYPTIC here until log 588.
#define IF_CRYPTIC 0x4000
#define IF_EFFECT_CROSS_FADE 0x8000
#define IF_EFFECT_ANY (IF_EFFECT_ZOOM | IF_EFFECT_FROM_TOP | IF_EFFECT_FROM_BOTTOM | IF_EFFECT_FROM_LEFT | IF_EFFECT_FROM_RIGHT | IF_EFFECT_CROSS_FADE)

// BKGDT_ constants (Customize=CUST_BACKGROUND BackGroundType field).
#define BKGDT_INVENTORY 1
#define BKGDT_LOADING_LEVEL 2
#define BKGDT_TITLE 3
#define BKGDT_BINOCULAR 4
#define BKGDT_LASER_SIGHT 5
#define MAX_NG_BACKGROUND_TYPES 6

// BKGDF_ constants (Customize=CUST_BACKGROUND Flags field).
// The script manual documents only the first five; the rest are from the SDK's
// own Tomb_NextGeneration.h, which is the authority for these constants.
#define BKGDF_HIDE_LOADING_BAR 0x0001
#define BKGDF_MINIMAL_LOADING_TIME 0x0002
#define BKGDF_HIDE_SPRITE_LASER_SIGHT 0x0004
#define BKGDF_COLORIZE 0x0008
#define BKGDF_KEEP_GAME_SCREEN 0x0010
#define BKGDF_ADD_COLOR_OR 0x0020
#define BKGDF_ADD_COLOR_AND 0x0040
#define BKGDF_ADD_COLOR_XOR 0x0080
#define BKGDF_ADD_NEGATIVE_EFFECT 0x0100
#define BKGDF_ADD_DARKNESS 0x0200   // the inventory's: Parameter - 3 of 255 darker (log 981, trng_background.cpp)
// The background image is blended rather than drawn solid; the Parameter field
// carries how strongly. ABC's inventory sets 0x0410 (KEEP_GAME_SCREEN +
// SEMI_TRANSPARENT) with Parameter 95, which is why its Christmas border is a
// faint overlay in the original and was a solid one here.
#define BKGDF_SEMI_TRANSPARENT 0x0400
#define BKGDF_SKIP_LOADING_TIME 0x0800

struct NG_BACKGROUND_INFO {
	bool is_set = false;
	uint16_t flags = 0;
	uint16_t parameter = 0xffff;
	int16_t image_command_id = -1;
};

// Diary= IdDiary, SlotDiaryItem, LaraDiaryFlags (LDF_), BackGroundImageId,
// DefaultPageLayout (PL_), FirstString, TitleWFontId, CommonTextWFontId
//
// "There can be up to 10 different Diaries in the same level" (manual), and the
// levels that use one define 1-2.
#define MAX_NG_DIARIES 10

// LDF_ flags, values from the manual's mnemonics section. (Until 2026-10-19
// these read 0x1/0x2/0x4/0x8 - invented, and never used.) LDF_PLAY_TRACK carries
// the track number in its low byte: LDF_PLAY_TRACK + 104 plays 104.
#define LDF_SILENT           0x0100
#define LDF_PLAY_TRACK       0x0200
#define LDF_SOUND_EFFECTS    0x0400
#define LDF_ZOOM_START       0x0800
#define LDF_TRANSPARENT_BKG  0x2000

struct NG_DIARY {
	bool is_set = false;
	uint16_t item_slot = 0xffff;     // inventory item that opens it (a QUEST_ITEM)
	uint16_t flags = 0;              // LDF_
	uint16_t background_image = 0;   // n -> IMAGEn.bmp
	uint16_t page_layout = 0;        // PL_
	uint16_t first_string = 0xffff;  // NG string shown as the diary's opening page
	uint16_t title_font_id = 0;      // WindowsFont= ids
	uint16_t text_font_id = 0;
};

extern void NGSetDiary(int32_t level, uint16_t id, uint16_t item_slot, uint16_t flags,
                       uint16_t background_image, uint16_t page_layout, uint16_t first_string,
                       uint16_t title_font_id, uint16_t text_font_id);
// Returns nullptr when this level defines no diary with that id.
extern const NG_DIARY* NGGetDiary(int16_t id);

// SavegamePanel= SavegamePanelFlags (SPF_), BackGroundImageId, NumberOfSave,
// NumberOfVisibleSave, SavegamePanelLayout (SPL_), InfoFormatString,
// IdListWindowsFont, IdInfoWindowsFont, IdTitleWindowsFont
//
// TRNG's replacement for tomb4's own load/save screen: a background picture,
// a scrolling list of slots, an optional information frame formatted from an
// NG string, and three WindowsFont= ids. One per [Level] section - unlike
// Diary=, the record carries no id.
//
// Mists of Avalon sets it in eleven of its level blocks (the title level
// included, so even the main-menu Load Game is skinned), which is why its
// load/save screens are meant to match its PDA.
#define SPF_NO_TIME_IN_LIST   0x0001
#define SPF_SCROLL_PAGE       0x0002
#define SPF_BLINK_SELECTED    0x0004
#define SPF_NO_PANEL_TITLE    0x0008
#define SPF_PRELOAD_BKG_IMAGE 0x0010

// "The maximum number that can be set is 100" (manual). Ours is the engine's
// own slot count - see NGSavegamePanelSlotCount(), which clamps and says so.
#define NG_SAVEGAME_PANEL_DEFAULT_SAVES 15

struct NG_SAVEGAME_PANEL {
	bool is_set = false;
	uint16_t flags = 0;                    // SPF_
	uint16_t background_image = 0;         // n -> IMAGEn.bmp
	uint16_t number_of_saves = NG_SAVEGAME_PANEL_DEFAULT_SAVES;
	uint16_t number_of_visible_saves = NG_SAVEGAME_PANEL_DEFAULT_SAVES;
	uint16_t layout = 0;                   // SPL_, 1..7
	uint16_t info_format_string = 0xffff;  // NG string with the ()-placeholders
	uint16_t list_font_id = 0xffff;        // WindowsFont= ids
	uint16_t info_font_id = 0xffff;
	uint16_t title_font_id = 0xffff;
};

// Customize=CUST_INNER_SCREENSHOT, QualityScreenshotFlags (QSF_...)
//
// "all savegames will be saved with a screenshot image inside" (manual) - the
// picture a SavegamePanel= shows for the selected save. The low bits are a size
// index; QSF_TRUE_COLOR asks for 24-bit rather than a 256-colour compressed
// form. Mists of Avalon sets 0x0105 = QSF_SIZE_640x480 + QSF_TRUE_COLOR in the
// same eleven level blocks as its panel, and is the only installed game that
// sets this at all.
#define QSF_SIZE_MASK    0x00ff
#define QSF_TRUE_COLOR   0x0100

struct NG_INNER_SCREENSHOT {
	bool is_set = false;
	uint16_t flags = 0;
};

// Rebuild weapons[] for the current level: stock values + its CUST_WEAPON overrides.
extern void NGApplyWeaponCustomization();
// Apply the level's WindowTitle= caption (default when it has none).
extern void NGApplyWindowTitle();
extern void NGSetInnerScreenshot(int32_t level, uint16_t flags);
// Returns nullptr when the current level asks for no inner screenshot, which is
// the signal to write a savegame without one.
extern const NG_INNER_SCREENSHOT* NGGetInnerScreenshot();

extern void NGSetSavegamePanel(int32_t level, uint16_t flags, uint16_t background_image,
                               uint16_t number_of_saves, uint16_t number_of_visible_saves,
                               uint16_t layout, uint16_t info_format_string,
                               uint16_t list_font_id, uint16_t info_font_id,
                               uint16_t title_font_id);
// Returns nullptr when this level configures no custom panel, which is the
// signal to draw the classic tomb4 one.
extern const NG_SAVEGAME_PANEL* NGGetSavegamePanel();

extern void NGSetImageCommand(int32_t level, uint16_t id, uint16_t image_file, uint16_t flags,
                               uint16_t x_position, uint16_t y_position, uint16_t size_x, uint16_t size_y, uint16_t audio_track,
                               uint16_t effect_time);
extern void NGSetBackgroundInfo(int32_t level, uint16_t background_type, uint16_t flags, uint16_t parameter, int16_t image_command_id);
// Returns nullptr if no background has been customized for this type in the current level.
// `level` -1 is the level being played.
extern const NG_BACKGROUND_INFO* NGGetBackgroundInfo(uint16_t background_type, int32_t level = -1);
extern const NG_IMAGE_COMMAND* NGGetImageCommand(int16_t id, int32_t level = -1);   // -1: the current level's

// TRNG `StaticMIP=` (NG script block 0x2d): per-STATIC-slot distance LOD.
// Record = (StaticSlot, Dist1, MipSlot1, Dist2, MipSlot2), distances in
// SECTORS from the camera (full 3D euclidean, >>10), 0xffff = field absent.
// Semantics, decoded from Tomb_NextGeneration.dll (reader 0x10074260, cull
// test 0x100c1e82, slot swap 0x100c1e40):
//   d >= Dist2 (if given)  -> draw MipSlot2 instead, or CULL if MipSlot2 absent
//   d >= Dist1             -> draw MipSlot1 instead, or CULL if MipSlot1 absent
//   else                   -> draw the original static
// The DLL caps the table at 160 records per level (its error string fires at
// that count; Movement At The Monastery ships exactly 160).
#define MAX_NG_STATIC_MIPS 160
// The static slot the renderer should draw for this room-static instance:
// the instance's own slot, a MIP replacement, or -1 for "not drawn at all".
extern int32_t NGStaticMipEffectiveSlot(int32_t static_number, int32_t x, int32_t y, int32_t z);

// CombineItems= (block 0x26): an extra inventory-combine rule per record,
// "FirstItem + SecondItem -> FinalItem", all three OBJECT slots of inventory
// items (manual p.537: any two inventory items, any inventory item as the
// result, so a chain of rules can build a weapon from several pieces). Stock
// tomb4 only knows its fixed 23-row combine table; a level that relies on this
// command has an item pair the ring will never offer COMBINE for. Consumed by
// the stock ring in newinv.cpp - `is_item_currently_combinable`,
// `do_these_objects_combine` and `combine_these_two_objects`.
#define MAX_NG_COMBINE_ITEMS 32
struct NG_COMBINE_ITEMS {
	int16_t first_slot;
	int16_t second_slot;
	int16_t final_slot;
	bool one_way = false;   // it cannot be taken apart again (Plugin_Drones' battery, log 1318)
};
extern int32_t NGCombineItemsCount(int32_t level);
extern const NG_COMBINE_ITEMS *NGGetCombineItems(int32_t level, int32_t index);

// ClassicInventory config (rings, item assignment/display, camera) lives in
// trng_classic_inventory.{h,cpp}. NGGetClassicInventoryItemScale() (the per-item
// render-scale reader used by the current linear inventory) is declared there.

NG_DEFINE_RECORD(NG_GLOBAL_TRIGGER);
NG_DEFINE_RECORD(NG_TRIGGER_GROUP);
NG_DEFINE_RECORD(NG_ORGANIZER);
NG_DEFINE_RECORD(NG_ITEM_GROUP);
NG_DEFINE_RECORD(NG_ANIMATION);
NG_DEFINE_RECORD(NG_MULTI_ENV_CONDITION);
NG_DEFINE_RECORD(NG_TEST_POSITION);
NG_DEFINE_RECORD(NG_ELEVATOR);

// Params
NG_DEFINE_RECORD(NG_MOVE_ITEM);
NG_DEFINE_RECORD(NG_ROTATE_ITEM);
NG_DEFINE_RECORD(NG_COLOR_ITEM);
NG_DEFINE_RECORD(NG_BIG_NUMBER);
NG_DEFINE_RECORD(NG_LIGHTNING);
NG_DEFINE_RECORD(NG_PRINT_TEXT);
NG_DEFINE_RECORD(NG_ADD_EFFECT);
NG_DEFINE_RECORD(NG_COLOR_RGB);
NG_DEFINE_RECORD(NG_WINDOWS_FONT);

struct NG_LEVEL_RECORD_DATA {
	NG_DEFINE_RECORD_DATA_ENTRY(NG_GLOBAL_TRIGGER, global_trigger);
	NG_DEFINE_RECORD_DATA_ENTRY(NG_TRIGGER_GROUP, trigger_group);
	NG_DEFINE_RECORD_DATA_ENTRY(NG_ORGANIZER, organizer);
	NG_DEFINE_RECORD_DATA_ENTRY(NG_ITEM_GROUP, item_group);
	NG_DEFINE_RECORD_DATA_ENTRY(NG_ANIMATION, animation);
	NG_DEFINE_RECORD_DATA_ENTRY(NG_MULTI_ENV_CONDITION, multi_env_condition);
	NG_DEFINE_RECORD_DATA_ENTRY(NG_TEST_POSITION, test_position);
	NG_DEFINE_RECORD_DATA_ENTRY(NG_ELEVATOR, elevator);

	// Params
	NG_DEFINE_RECORD_DATA_ENTRY(NG_MOVE_ITEM, move_item);
	NG_DEFINE_RECORD_DATA_ENTRY(NG_ROTATE_ITEM, rotate_item);
	NG_DEFINE_RECORD_DATA_ENTRY(NG_COLOR_ITEM, color_item);
	NG_DEFINE_RECORD_DATA_ENTRY(NG_BIG_NUMBER, big_number);
	NG_DEFINE_RECORD_DATA_ENTRY(NG_LIGHTNING, lightning);
	NG_DEFINE_RECORD_DATA_ENTRY(NG_PRINT_TEXT, print_text);
	NG_DEFINE_RECORD_DATA_ENTRY(NG_ADD_EFFECT, add_effect);
	NG_DEFINE_RECORD_DATA_ENTRY(NG_COLOR_RGB, color_rgb);
	NG_DEFINE_RECORD_DATA_ENTRY(NG_WINDOWS_FONT, windows_font);
};

// One `MirrorEffect= InFrontRoom, HiddenRoom, MIR_type, [animatings...]` record.
// A plain per-level list, not one of the id-keyed record tables: MirrorEffect
// records carry no record id, so nothing ever looks one up by number.
// TRNG's own per-record array is 256 entries wide (the mirror record's
// stride makes that exact); no installed level lists more than one.
#define MAX_NG_MIRROR_ANIMATINGS 64

struct NG_MIRROR_EFFECT {
	int32_t level;
	int16_t in_front_room;
	int16_t hidden_room;
	int16_t mirror_type;
	int16_t animating_count; // the clone-animating array's length; see the parser
	// The array as the script stores it: an NGLE MOVEABLE id in the low 12
	// bits (FMIR_MASK_INDEX) plus FMIR_ flags in 0x7000. Resolved to engine
	// item indices at level setup, not here - the id tables are a level's,
	// and the script is parsed before any level is loaded.
	uint16_t animatings[MAX_NG_MIRROR_ANIMATINGS];
};

// Idempotent across the gameflow's repeated script parses.
extern void NGRegisterMirrorEffect(int32_t level, int16_t in_front_room, int16_t hidden_room,
                                   int16_t mirror_type, int16_t animating_count,
                                   const uint16_t *animatings);
extern int32_t NGMirrorEffectCount();
extern const NG_MIRROR_EFFECT *NGGetMirrorEffect(int32_t index);

struct NG_LEVEL_RECORD_TABLES {
	uint32_t level_global_trigger_count = 0;
	uint32_t level_trigger_group_count = 0;
	uint32_t level_organizer_count = 0;
	uint32_t level_item_group_count = 0;
	uint32_t level_animation_count = 0;
	uint32_t level_multi_env_condition_count = 0;
	uint32_t level_test_position_count = 0;
	uint32_t level_elevator_count = 0;

	// Params
	uint32_t level_move_item_count = 0;
	uint32_t level_rotate_item_count = 0;
	uint32_t level_color_item_count = 0;
	uint32_t level_big_number_count = 0;
	uint32_t level_lightning_count = 0;
	uint32_t level_print_text_count = 0;
	uint32_t level_add_effect_count = 0;
	uint32_t level_color_rgb_count = 0;
	uint32_t level_windows_font_count = 0;

	NG_GLOBAL_TRIGGER_RECORD* level_global_triggers_table = NULL;
	NG_TRIGGER_GROUP_RECORD* level_trigger_group_table = NULL;
	NG_ORGANIZER_RECORD* level_organizer_table = NULL;
	NG_ITEM_GROUP_RECORD* level_item_group_table = NULL;
	NG_ANIMATION_RECORD* level_animation_table = NULL;
	NG_MULTI_ENV_CONDITION_RECORD* level_multi_env_condition_table = NULL;
	NG_TEST_POSITION_RECORD* level_test_position_table = NULL;
	NG_ELEVATOR_RECORD* level_elevator_table = NULL;

	// Params
	NG_MOVE_ITEM_RECORD* level_move_item_table = NULL;
	NG_ROTATE_ITEM_RECORD* level_rotate_item_table = NULL;
	NG_COLOR_ITEM_RECORD* level_color_item_table = NULL;
	NG_BIG_NUMBER_RECORD* level_big_number_table = NULL;
	NG_LIGHTNING_RECORD* level_lightning_table = NULL;
	NG_PRINT_TEXT_RECORD* level_print_text_table = NULL;
	NG_ADD_EFFECT_RECORD* level_add_effect_table = NULL;
	NG_COLOR_RGB_RECORD* level_color_rgb_table = NULL;
	NG_WINDOWS_FONT_RECORD* level_windows_font_table = NULL;
};

struct NG_LEVEL {
	NG_LEVEL_RECORD_DATA *records = NULL;

	int32_t first_shatter_id = SHATTER0;
	int32_t last_shatter_id = SHATTER9;

	// Customize=CUST_SPEED_MOVING, Speed — the units-per-frame the ACTION
	// move-triggers (30-35) use for every moveable that is NOT an ANIMATING
	// with a non-zero OCB. The manual: "the TRNG engine uses a default speed
	// value of 32 ... To modify the default speed used by all moveables other
	// than Animating use the CUST_SPEED_MOVING constant."
	int32_t move_action_speed = 32;

	// Customize=CUST_SHATTER_SPECIFIC — the list of AMMO SLOT numbers that
	// may break statics whose NGLE OCB carries bit 0x2000
	// (NG_STATIC_OCB_SHATTER_SPECIFIC). Decoded from ABC's DLL: the shatter
	// dispatch (0x100d6c6a) sends flagged statics to a list-membership check
	// (0x100d394e) whose weapon switch maps the gun in Lara's hands to its
	// ammo slot (pistols->PISTOLS_AMMO_ITEM, revolver->SIXSHOOTER_AMMO_ITEM,
	// uzi->UZI_AMMO_ITEM, shotgun->SHOTGUN_AMMO1/2 by loaded shell type; the
	// projectile weapons resolve the projectile item's own slot). A flagged
	// static with an empty list breaks by nothing.
	// AnotherBloodyChristmas lists exactly {367} = SIXSHOOTER_AMMO_ITEM: its
	// flagged statics are revolver-only.
	int32_t shatter_specific_count = 0;
	uint16_t shatter_specific_ammo[16] = {};
};

static_assert(MAX_NG_LEVELS == MOD_LEVEL_COUNT, "T4PLevelTable is sized by MOD_LEVEL_COUNT");
extern T4PLevelTable<NG_LEVEL> ng_levels;

// NG_STATIC_OCB_SHATTER_SPECIFIC gates - see the shatter_specific_* field
// comment above for the decoded semantics.
extern bool NGShatterSpecificAllowsGunfire(MESH_INFO *mesh);
extern bool NGShatterSpecificAllowsSweep(MESH_INFO *mesh);
extern bool NGShatterAllowsBolt(MESH_INFO *mesh);
extern bool NGShatterAllowsGrenade(MESH_INFO *mesh, ITEM_INFO *grenade);
extern bool NGShatterAllowsCreature(MESH_INFO *mesh, int32_t slot);
extern bool NGShatterAllowsVehicle(MESH_INFO *mesh);

enum NG_ADD_EFFECT_TYPE {
	NG_ADD_NOTHING,
	NG_ADD_FLAME,
	NG_ADD_SMOKE,
	NG_ADD_BLOOD,
	NG_ADD_MIST,
	NG_ADD_LIGHT_FLAT,
	NG_ADD_LIGHT_BLINK,
	NG_ADD_LIGHT_SPOT,
	NG_ADD_LIGHT_GLOVE,
};

// NOTE the sizing rule for every `current_*` array below: `NG_LOAD_RECORD_TABLE`
// scatters records into them **by record id**, so each one must span the id
// ceiling its parse-time check enforces — NOT the record-table capacity. Size
// one by the capacity and a legal high id becomes an out-of-bounds `memcpy`.
extern NG_GLOBAL_TRIGGER current_global_triggers[MAX_NG_GLOBAL_TRIGGER_ID];

// Trigger groups are the one record type that cannot follow that rule: a group
// is ~2 KB, so spanning the u16 id space would cost 134 MB. Ids are sparse
// (Another Bloody Christmas defines 198 groups with ids up to 2004), so the
// storage is a compact pool plus an id -> slot map, reached through the
// accessors rather than by subscripting.
#define NG_TRIGGER_GROUP_NO_SLOT 0xffff
extern NG_TRIGGER_GROUP ng_trigger_group_pool[MAX_NG_TRIGGER_GROUPS];
extern uint16_t ng_trigger_group_slot_for_id[MAX_NG_TRIGGER_GROUP_ID];
// Reverse of the map above, so a pass over every DEFINED group can recover each
// one's id. Iterating the pool rather than the id space is what keeps the id
// ceiling free: 65536 ids, but only as many slots as the level actually uses.
extern uint16_t ng_trigger_group_id_for_slot[MAX_NG_TRIGGER_GROUPS];
extern int32_t ng_trigger_group_pool_count;

// NULL when this level defines no group with that id.
NG_TRIGGER_GROUP *NGGetTriggerGroup(uint32_t id);
// Never NULL: an undefined id yields a shared, permanently empty group, which is
// what the execute path used to get from a zeroed array slot.
NG_TRIGGER_GROUP *NGGetTriggerGroupOrEmpty(uint32_t id);
// Allocates a pool slot for the id, or NULL if the pool is full.
NG_TRIGGER_GROUP *NGCreateTriggerGroup(uint32_t id);
void NGResetTriggerGroupPool();
extern NG_ORGANIZER current_organizers[MAX_NG_ORGANIZERS];
extern NG_ITEM_GROUP current_item_groups[MAX_NG_ITEM_GROUPS];
extern NG_ANIMATION current_animations[MAX_NG_ANIMATIONS];
extern NG_MULTI_ENV_CONDITION current_multi_env_conditions[MAX_NG_MULTI_ENV_CONDITIONS];
extern NG_TEST_POSITION current_test_positions[MAX_NG_TEST_POSITIONS];

#define MAX_NG_MOVE_ITEMS 9999
#define MAX_NG_ROTATE_ITEMS 9999
#define MAX_NG_COLOR_ITEMS 9999
#define MAX_NG_BIG_NUMBERS 9999
#define MAX_NG_LIGHTNINGS 256   // the trigger's <&> is a byte; the DLL's id table is 1000 wide
#define NG_LIGHTNING_SLOTS (MAX_NG_LIGHTNINGS + 16)   // and those a plugin makes while the level runs (NGStartLightningBetween)
#define MAX_NG_PRINT_TEXTS 9999
// Ids observed up to 76 in Movement At The Monastery, and they ARE reachable:
// ACTION 48's (E) is a full 8 bits (see NGPerformTRNGAction), so 0-255 is
// addressable. Do not confuse this with the SDK's note that a *condition's*
// extra is 5 bits - actions do not share that limit.
#define MAX_NG_ADD_EFFECTS 128
#define MAX_NG_COLOR_RGB 256
#define MAX_NG_WINDOWS_FONTS 64

// Params
extern NG_MOVE_ITEM current_move_items[MAX_NG_MOVE_ITEMS];
extern NG_ROTATE_ITEM current_rotate_items[MAX_NG_ROTATE_ITEMS];
extern NG_COLOR_ITEM current_color_items[MAX_NG_COLOR_ITEMS];
extern NG_BIG_NUMBER current_big_numbers[MAX_NG_BIG_NUMBERS];
extern NG_LIGHTNING current_lightnings[NG_LIGHTNING_SLOTS];
extern bool current_lightning_defined[NG_LIGHTNING_SLOTS];
extern bool ng_script_is_trng;
// Customize=CUST_FIX_BUGS BUGF_LAND_WATER_SFX_ENEMIES for this level ([Title]'s and its own; log 1060).
extern bool NGFixBugsLandWaterSfx(int32_t level);
// The script's Settings= word as written (options block 0x10), 0 in a script
// without one. Readers: the inventory cheats (0x0001, log 895), the savegame
// writer (0x0002 SET_BLIND_SAVEGAMES, log 953) and chunk 0x8024's flags.
uint16_t NGScriptSettingsFlags();
// The script's WorldFarView= as written, 0xffff without one: TRNG's far and near
// plane (log 967, T4PlusApplyFarPlane).
uint16_t NGScriptWorldFarViewRecord();

// Customize=CUST_SFX: the TS_ sound types (manual, "TS_ constants") and the
// sound a feature plays for one - the level's record or TRNG's default.
#define NG_TS_COUNT 20
#define NG_TS_DIARY_CHANGE_PAGE 1
#define NG_TS_DIARY_NO_PAGE 2
#define NG_TS_DIARY_ZOOM_START 3
#define NG_TS_AFTER_FALLING_AS_INVULNERABLE 6   // default 1 (0x100bb060); log 949
#define NG_TS_SAVEGAME_PANEL_SELECTED 7
#define NG_TS_DAMAGE_ROOM_SCREAM_BURNING 8
#define NG_TS_DAMAGE_ROOM_BEEP_ALERT 9
#define NG_TS_WHIRLPOOL_SINKED_LARA 10
#define NG_TS_MISSING_REQUIRED_ITEM 11
#define NG_TS_ELEVATOR_SQUASHED_LARA 15  // default 31; a lift pushes Lara down (log 1157)
#define NG_TS_MIST_EMITTER_WITH_OCB 16   // default 79, the waterfall loop (log 1062)
#define NG_TS_BINOCULAR_ZOOM 18          // default 309 (log 1215)
#define NG_TS_BINOCULAR_LIGHT 19         // default 369
struct NG_ROLL_BOAT_SCRIPT {
	uint16_t slot, flags;
	int16_t speed_swing, speed_pitch, sound;
};
#define NG_ROLL_BOAT_SCRIPT_MAX 40
// Customize=CUST_DARTS, IdCustDarts, DRT_ flags, IdAddEffect, Speed, EmittingTimer,
// PrimaryColorIDRgb, SecondaryColorIDRgb, IdTriggerGroup (log 882). TRNG's 0x14-byte
// record (1.3.0.7 parser case 0x1006b0a3, customize +0x701 count / +0x703 records, at
// most 50; CC2's 1.2.2.6 0x1005628f, +0x6cb / +0x6cd, the same): flags IGNORE -> 0,
// speed IGNORE -> 256, timer IGNORE -> 24, the two colours resolved at parse time in
// the ColorRGB records typed ABOVE the line (0x1007cda2: an unknown id is 0x00ff00)
// and OR 0xff000000; the defaults are 0xff783c14 / 0xff000000. A [Title] record is
// also every level's (the default block, log 798). See trng_darts.cpp.
struct NG_CUST_DARTS {
	int16_t id;              // the dart emitter's OCB that asks for it (0 = none)
	uint16_t flags;          // DRT_
	int16_t add_effect;      // AddEffect id, DRT_ADD_EFFECT
	int16_t speed;           // the dart's speed
	int16_t timer;           // frames between two darts
	uint32_t primary;        // the dart's colour (D3D ARGB)
	uint32_t secondary;      // its other end and both ends' specular
	int16_t trigger_group;   // DRT_PERFORM_TRIGGERGROUP
};
#define NG_DRT_NO_POISON 0x01
#define NG_DRT_ADD_EFFECT 0x02
#define NG_DRT_PERFORM_TRIGGERGROUP 0x04
#define NG_DRT_NO_SMOKE 0x08
#define NG_DRT_HIDE_DART 0x10
#define NG_DRT_FIX_POISON_BUG 0x20
#define NG_CUST_DARTS_MAX 50
extern NG_ROLL_BOAT_SCRIPT ng_roll_boat_script[][NG_ROLL_BOAT_SCRIPT_MAX];
extern uint8_t ng_roll_boat_script_count[];
extern NG_CUST_DARTS ng_cust_darts[][NG_CUST_DARTS_MAX];
extern uint8_t ng_cust_darts_count[];
void NGCustLevelItemsReset();   // level start: rebuild the rocking-boat list on the next frame
void NGRollBoatsFrame();        // Customize=CUST_ROLLING_BOAT, every frame
#define NG_RB_PUSH_FIELDS 7
extern int16_t ng_rb_push[][NG_RB_PUSH_FIELDS];
int32_t NGCustRollingBallPush(int32_t field, int32_t fallback);   // Customize=CUST_ROLLINGBALL_PUSHING
#define NG_SLOT_FLAGS_MAX 500   // TRNG's MAX_SLOT_FLAGS
extern uint16_t ng_slot_flags[][NG_SLOT_FLAGS_MAX][2];
extern uint16_t ng_slot_flags_count[];
bool NGSlotFlagNoPushableBlock(int32_t slot);   // Customize=CUST_SLOT_FLAGS, flag 1
extern bool ng_disable_missing_sounds[];
bool NGDisableMissingSounds();   // Customize=CUST_DISABLE_MISSING_SOUNDS
#define NG_STILL_SLOTS 520   // the DLL's table: 0x20c bytes less its two words
extern int8_t ng_still_slot_override[][NG_STILL_SLOTS];
int32_t NGStillSlotOverride(int32_t slot);   // CUST_SET_STILL_COLLISION's MoveableArray: 1 added, -1 removed, 0 not named
extern bool ng_disable_push_away[];   // Customize=CUST_DISABLE_PUSH_AWAY_ANIMATION, per level
#define NG_CUST_RAIN_WORDS 10
extern int16_t ng_cust_rain[][NG_CUST_RAIN_WORDS];
extern bool ng_cust_rain_set[];
const int16_t *NGCustRain(int32_t level);   // Customize=CUST_RAIN of a level, or nullptr
#define NG_KEEP_HP_MAX_TARGETS 100   // TRNG's MAX_TARGET_LEVELS
extern int16_t ng_keep_hp_targets[][NG_KEEP_HP_MAX_TARGETS];
extern uint8_t ng_keep_hp_count[];
void NGKeepLaraHpFrame();   // records Lara's hit points every frame
void NGLaraStartPosApply(); // after InitialiseLara's refill, before the above: LaraStartPos= (log 942)
void NGKeepLaraHpApply();   // after InitialiseLara's refill: Customize=CUST_KEEP_LARA_HP
extern int16_t ng_cust_sfx[][NG_TS_COUNT];
extern uint32_t ng_cust_sfx_set[];
extern int32_t NGCustSfx(int32_t type_sound);
extern NG_PRINT_TEXT current_print_texts[MAX_NG_PRINT_TEXTS];
// Does the current level's script define PARAM_PRINT_TEXT `id`? (TRNG's VetID[id] != -1.)
extern bool NGPrintTextDefined(uint32_t id);
// For a print trigger: true when record `id` exists; otherwise TRNG's own log
// line (flipeffects 203 / 207-210, 0x100a28b6) and false - the print shows nothing.
extern bool NGPrintTextRequire(uint32_t id);
extern NG_ADD_EFFECT current_add_effects[MAX_NG_ADD_EFFECTS];
extern NG_COLOR_RGB current_color_rgbs[MAX_NG_COLOR_RGB];
extern NG_WINDOWS_FONT current_windows_fonts[MAX_NG_WINDOWS_FONTS];

// PARAM_WTEXT records (NG block 0x1b, category 0x0e). Flipeffects 363/364
// ("print/remove NG string with WINDOWS FONT and formatting data in the (E)
// Parameters command") name one of these, and it in turn names a WindowsFont=
// record - which is where the per-line size and colour of a title card live.
//
// Movement At The Monastery's intro card is exactly this: three fonts driving
// four lines - font 1 (size 70, ColorRGB 5 = dark red 136,0,21, gold shadow)
// for "Movement", font 2 (size 50, same dark red) for "At The Monastery", and
// font 3 (size 50, ColorRGB 6 = warm gold 163,105,48) for the two gold lines.
//
// Body: id, flags, windows_font_id, <unused 0xffff>, then a screen rect. Only
// the font link is modelled; the rect is stored but not used, because these
// records place their text with the same PARAM_PRINT_TEXT placement path.
// PARAM_WTEXT record flags (SDK header: WTF_...). Decoded from the DLL's
// per-frame WText renderer (0x100be01a):
#define NG_WTF_FLYING_TEXT   0x0001  // scale-in: size starts at 2.0 and multiplies by 1.15/frame up to the authored size
#define NG_WTF_PULSING_TEXT  0x0002
#define NG_WTF_CHANGE_COLOR  0x0004
// The OVER_ flags keep a line on screen in a state that otherwise hides it
// (renderer 0x100be0e1; see NGWTextHidden in gameflow.cpp).
#define NG_WTF_OVER_INVENTORY 0x0008
#define NG_WTF_OVER_IMAGE     0x0010
#define NG_WTF_OVER_FLYCAMERA 0x0020
#define NG_WTF_OVER_FIXCAMERA 0x0040
#define NG_WTF_OVER_BINOCULAR 0x0080
#define NG_WTF_OVER_LASER_SIGHT 0x0100

// WindowsFont= flags (SDK header: WFF_...). The DLL maps these onto GDI
// DrawText DT_ flags (helper 0x100236b5): LEFT adds nothing, RIGHT -> DT_RIGHT,
// CENTER -> DT_CENTER; the H-alignment applies WITHIN the WTEXT rect.
#define NG_WFF_BOLD          0x0001
#define NG_WFF_ULTRA_BOLD    0x0002
// LOGFONT weight 300, tested after BOLD / ULTRA_BOLD and winning over both:
// draws the regular face (NGWindowsFontBold, specific/trng_ttf_font.h).
#define NG_WFF_LIGHT         0x0004
#define NG_WFF_SHADOW        0x0008
#define NG_WFF_ITALIC        0x0010
// LOGFONT lfUnderline (CreaWindowsFont, DLL 1.3.0.7 0x10023493): every drawn line is
// underlined (NGSetTrueTypeWindowsFontFace).
#define NG_WFF_UNDERLINE     0x0020
#define NG_WFF_LEFT_ALIGN    0x0080
#define NG_WFF_RIGHT_ALIGN   0x0100
#define NG_WFF_CENTER_ALIGN  0x0200
// Sets LOGFONT.lfPitchAndFamily = FIXED_PITCH. That is an input to GDI's font
// MAPPER, not a metrics override: a face name that resolves is used with its
// own (proportional) advances and the pitch request is simply outscored by the
// exact name match. It only bites when the name does NOT resolve, where it
// steers the fallback to a fixed-pitch face - Courier New in practice. See
// NGSetTrueTypeWindowsFontFace (specific/trng_ttf_font.h).
#define NG_WFF_FORCE_FIXED_PITCH 0x0400
// The text turned by a quarter: CreaWindowsFont (DLL 0x100234be) gives the
// LOGFONT escapement and orientation -900 (clockwise) for ROTATE_90 and +900
// for ROTATE_INV_90, the second test overwriting the first - both bits set is
// the INV turn. StampaTestoWindows (0x10023d0f) then prints with TextOut at the
// rect's top-left corner (no DrawText: no wrap, no alignment, no vertical
// centring). NGWindowsFontQuarterTurn (specific/trng_ttf_font.h) reads them.
#define NG_WFF_ROTATE_90     0x0800
#define NG_WFF_ROTATE_INV_90 0x1000
#define NG_WFF_FROM_RIGHT_TO_LEFT 0x2000
#define NG_WFF_UNICODE       0x4000
#define NG_WFF_UTF8          0x8000
// The last three say what letters a text's bytes are (specific/trng_unicode_text.h, log 1324):
//   WFF_FROM_RIGHT_TO_LEFT - DT_RTLREADING in CreaFlagDT (DLL 0x100236b5): the line is
//     laid out from the right. (The manual's "ABCDEF" -> "FEDCBA" is not what it does.)
//   WFF_UNICODE - StampaTestoWindows (0x10023d0f) hands the bytes to DrawTextW / TextOutW
//     as UTF-16, written in the script as a hex string ("&CB30..." - ConvertiStringaBinaria
//     0x10023829, which converts a text starting with '&' for any WindowsFont).
//   WFF_UTF8 - in the manual and the SDK header, but read by no TRNG build. Honoured here.

struct NG_WTEXT {
	// Tagged with its level and looked up by NGGetWText rather than published
	// into a "current" array: these are stored at SCRIPT-PARSE time, which
	// happens once for every level, while the per-level publish step runs
	// later and would wipe them.
	uint32_t level = 0xffffffff;
	uint16_t id = 0xffff;
	uint16_t flags = 0;
	uint16_t windows_font_id = 0xffff;
	// Duration in FRAMES (the DLL decrements the raw value once per rendered
	// frame); 0xffff = forever, removed by flipeffect 364.
	uint16_t duration_frames = 0xffff;
	// Rect in THOUSANDTHS of the screen (DLL 0x100221f1 scales by dim/1000.0);
	// 0xffff left = no rect. The text draws inside it: H-alignment from the
	// font's WFF_ flags, vertically at the TOP - except a FLYING/PULSING
	// single-line text, which centres vertically (DT_SINGLELINE|DT_VCENTER,
	// DLL 0x10023e78).
	uint16_t left = 0xffff, top = 0xffff, right = 0xffff, bottom = 0xffff;
};

// Returns the record with this id for the CURRENT level, or NULL.
const NG_WTEXT *NGGetWText(uint16_t id);

extern char *NGGetString(int16_t string_id);
extern char *ng_strings[MAX_NG_STRINGS];
// fngl_CutScene, bit 0x40 of the level's flags word: asked by condition 25, the level's own part (input off,
// weapons put away) is not built.
extern bool NGLevelHasCutsceneFlag(int32_t level);
extern char *NGGetPluginString(int32_t plugin_id);
extern NG_PLUGIN ng_plugins[MAX_NG_PLUGINS];
bool NGLevelDeclaresPlugin(const char *plugin_name);
// Declared AND its DLL is in the game folder - i.e. the plugin actually runs.
// This is the gate for anything that reproduces plugin behaviour; see the
// definition in trng_script_parser.cpp.
bool NGLevelPluginIsLoaded(const char *plugin_name);
extern int32_t NGGetT4PluginID(int32_t plugin_id);

extern void NGScriptInit(char* gfScriptFile, size_t offset, size_t len);
extern void NGScriptCleanup();
extern void NGLoadTablesForLevel(uint32_t level);
extern void NGReadNGGameflowInfo(char* gfScriptFile, size_t offset, size_t len);
extern void NGReadNGExtraStrings(char* gfLanguageFile, size_t offset, size_t len);
#pragma once
#include "../../global/types.h"

// The exe's table has 1024 slots (0xC13000, the one-shot stub behind it): flipeffects 47..1070. A floor
// trigger can name one up to 1023; The Jerusalem Project's go to 546 (log 1299: this was 512).
#define FIRST_FURR_FLIPEFFECT 47
#define LAST_FURR_FLIPEFFECT (FIRST_FURR_FLIPEFFECT + 1024)
// Their one-shot flags are bytes 0..0x1FF of TREP's block, byte n - 47 for flipeffect n. From 559 on a flag
// lies among the block's other fields, as in the exe (furr_oneshot_get).
#define FURR_ONESHOT_END (FIRST_FURR_FLIPEFFECT + 0x200)

#define MAX_FURR_COMMANDS 4096

extern uint8_t furr_oneshot_buffer[FURR_ONESHOT_END];   // by flipeffect number; a counter in T4Larson's exes

enum FURROpcode : int32_t {
	FURR_ONESHOT = 0,
	FURR_EQUIP,
	FURR_HOLSTER_WEAPONS,
	FURR_INC_HP,
	FURR_DEC_HP,
	FURR_INC_AIR,
	FURR_DEC_AIR,
	FURR_INC_SPRINT,
	FURR_DEC_SPRINT,
	FURR_SET_POISON,
	FURR_KILL_LARA,
	FURR_REMOVE_PISTOLS,
	FURR_SET_BINOCULARS,
	FURR_SET_CROWBAR,
	FURR_SET_LASERSIGHT,
	FURR_DEACTIVATE_WEAPONS,
	FURR_ACTIVATE_PISTOLS,
	FURR_ACTIVATE_UZIS,
	FURR_ACTIVATE_REVOLVER,
	FURR_ACTIVATE_SHOTGUN,
	FURR_ACTIVATE_GRENADEGUN,
	FURR_ACTIVATE_CROSSBOW,
	FURR_EMPTY_HOLSTERS,
	FURR_FILL_HOLSTERS,
	FURR_EMPTY_BACKDRAW,
	FURR_FILL_BACKDRAW,
	FURR_REMOVE_ALL_GUNS,
	FURR_CALL_FLIP,
	FURR_MOV_BYTE,
	FURR_MOV_WORD,
	FURR_MOV_DWORD,
	FURR_ADD_KEY,
	FURR_REMOVE_KEY,
	FURR_ADD_QUESTITEM,
	FURR_REMOVE_QUESTITEM,
	FURR_ADD_EXAMINE1,
	FURR_REMOVE_EXAMINE1,
	FURR_ADD_EXAMINE2,
	FURR_REMOVE_EXAMINE2,
	FURR_ADD_EXAMINE3,
	FURR_REMOVE_EXAMINE3,
	FURR_SET_WATERSKIN1,
	FURR_SET_WATERSKIN2,
	FURR_SET_PUZZLEITEM,
	FURR_ADD_PUZZLEITEM,
	FURR_ADD_PUZZLECOMBO,
	FURR_SET_SUPPLY,
	FURR_ADD_SUPPLY,
	FURR_ADD_WEAPON,
	FURR_REMOVE_WEAPON,
	FURR_START_TIMER,
	FURR_START_TIMER_FROM,
	FURR_SET_TIMER,
	FURR_STOP_TIMER,
	FURR_FREEZE_NORMAL_TIMER,
	FURR_FREEZE_INVERTED_TIMER,
	FURR_LOAD_LEVEL,
	FURR_FLASH_RED,
	FURR_FLASH_ORANGE,
	FURR_FLASH_YELLOW,
	FURR_FLASH_GREEN,
	FURR_FLASH_LIGHTGREEN,
	FURR_FLASH_BLUE,
	FURR_SHAKE_CAMERA,
	FURR_SHAKE_CAMERA_SOFT,
	FURR_SHAKE_CAMERA_MEDIUM,
	FURR_SHAKE_CAMERA_HEAVY,
	FURR_LARA_DRIPS,
	FURR_SET_LEGEND_TIME,
	FURR_SET_LEGEND_STRING,
	FURR_PLAY_ANIM,
	FURR_ORIENTATE,
	FURR_ROTATE,
	FURR_CHANGE_POSITION_X,
	FURR_CHANGE_POSITION_Y,
	FURR_CHANGE_POSITION_Z,
	FURR_CHANGE_ACCEL,
	FURR_CHANGE_VERT_ACCEL,
	FURR_CHANGE_ROOM,
	FURR_ADD_POSITION,
	FURR_UVROTATE,
	FURR_MOVE_ITEM_X,
	FURR_MOVE_ITEM_Y,
	FURR_MOVE_ITEM_Z,
	FURR_KILL_ITEM,
	FURR_SET_HP,
	FURR_SPEEDDN,
	FURR_SPEEDUP,
	FURR_CAMERA_FOLLOW,
	FURR_LOCK_CONTROLS,
	FURR_UNLOCK_CONTROLS,
	FURR_MOVE_MIRROR,
	FURR_ONESHOT_STATE,
	FURR_SWAP_INVENTORY,
	FURR_CHANGE_WEATHER,
	FURR_SWAP_LARA_MESH,
	FURR_RETURN_TRUE,
	FURR_STOP,
	FURR_RESET,
	FURR_RET,
	FURR_RETN,
	FURR_NOP,
	FURR_USE_BINOCULARS,
	FURR_ADD_DIARY,
	FURR_ACTIVATE_BAR,
	FURR_DEACTIVATE_BAR,
	FURR_CALL,
	FURR_SHATTER_ITEM,
	FURR_LARA_ON_FIRE,
	FURR_BLEED,
	FURR_SHOW_STATS,
	FURR_DRAW_BMP,
	FURR_PLAY_SAMPLE,
	FURR_PLAY_SOUNDTRACK,
	FURR_SAVE_GAME,
	FURR_LOAD_GAME,
	FURR_PICKUP_ITEM,
	FURR_DRAW_ITEM,
	FURR_FADEOUT,
	FURR_SHOW_INVENTORY,
	FURR_PLAY_FMV,
	FURR_ACTIVATE_ITEM,
	FURR_DAMP_LOOPED,
	FURR_ONLY_IN_WATER,
	FURR_ONLY_ON_LAND,
	FURR_ENVIRONMENT,
	FURR_NO_FADEOUT,

	FURR_IF_PRESSED,
	FURR_IF_NOT_PRESSED,

	FURR_IF_LARA_EQUAL, // ==
	FURR_IF_LARA_NOT, // !=
	FURR_IF_LARA_GREATER_THAN, // >
	FURR_IF_LARA_LESS_THAN, // <
	FURR_IF_LARA_EQUAL_OR_GREATER_THAN, // >=
	FURR_IF_LARA_EQUAL_OR_LESS_THAN, // <=

	FURR_IF_CARRY_GUNS,
	FURR_IF_NOT_CARRY_GUNS,

	FURR_BYTE_IF_EQL, // ==
	FURR_BYTE_IF_NOT, // !=
	FURR_BYTE_IF_GT, // >
	FURR_BYTE_IF_LT, // <
	FURR_BYTE_IF_ELT, // <=   (the syntax files' order: =, !=, >, <, <=, >=)
	FURR_BYTE_IF_EGT, // >=

	FURR_WORD_IF_EQL, // ==
	FURR_WORD_IF_NOT, // !=
	FURR_WORD_IF_GT, // >
	FURR_WORD_IF_LT, // <
	FURR_WORD_IF_ELT, // <=   (the syntax files' order: =, !=, >, <, <=, >=)
	FURR_WORD_IF_EGT, // >=

	FURR_DWORD_IF_EQL, // ==
	FURR_DWORD_IF_NOT, // !=
	FURR_DWORD_IF_GT, // >
	FURR_DWORD_IF_LT, // <
	FURR_DWORD_IF_ELT, // <=   (the syntax files' order: =, !=, >, <, <=, >=)
	FURR_DWORD_IF_EGT, // >=

	// Log 1299: T4Larson's commands, most of them in the final TREP too. The conditionals (IF_ACTIVE,
	// _AND_POS_X>=, _OR_ROOM ...) have no number here: furr_condition_token.
	FURR_CHANGE_POSITION,
	FURR_TRIGGER,
	FURR_TRIGGER_OS,
	FURR_ANTITRIGGER,
	FURR_FLYBY_START,
	FURR_FLYBY_STOP,
	FURR_FLIPMAP,
	FURR_FLIPON,
	FURR_FLIPOFF,
	FURR_IFTRIGGERED_TRIGGER,
	FURR_IFACTIVE_TRIGGER,
	FURR_IFTRIGGERED_ANTITRIGGER,
	FURR_IFACTIVE_ANTITRIGGER,
	FURR_DEC_ONESHOT,
	FURR_INC_ONESHOT,
	FURR_THEN_DEC_ONESHOT,
	FURR_THEN_INC_ONESHOT,
	FURR_ELSE,
	FURR_THEN_CALL_FE,
	FURR_THEN_RETURN,
	FURR_CALL_FE,
	FURR_THEN_TRIGGER,
	FURR_THEN_TRIGGER_OS,
	FURR_THEN_ANTITRIGGER,
	FURR_SET_MOVIEBARS,
	FURR_PLAY_ITEM_ANIM,
	FURR_PLAY_ITEM_FRAME,
	FURR_SET_ITEM_STATE,
	FURR_SET_ITEM_NEXTSTATE,
	FURR_PLAY_SOUNDTRACK_LOOP,
	FURR_LOAD_LEVEL_POS,
	FURR_SET_HANDMESH,
	FURR_START_SCROLLER,
	FURR_REMOVE_PUZZLECOMBO,
	FURR_STORE_WEAPONS,
	FURR_STORE_AMMO,
	FURR_RESTORE_WEAPONS,
	FURR_RESTORE_AMMO,
	FURR_TRY_MOVETO_LARA,
	FURR_SET_CWBEETLE_COUNTER,
	FURR_REMOVE_CWBEETLE,
	FURR_SHOW_TITLE_LOGO,

	FURR_OPCODE_COUNT
};

struct FURRNameTableEntry {
	const char *opcode_name;
	const FURROpcode opcode_token;
};

extern FURRNameTableEntry furr_name_table[];

enum FURRResult {
	FURR_RESULT_ERROR = -3,
	FURR_RESULT_UNIMPLEMENTED = -2,
	FURR_RESULT_RET = -1,
	FURR_RESULT_FAILED = 0,
	FURR_RESULT_OK = 1
};

struct FURRParameters {
	FURRResult previous_result;

	int32_t first_parameter = 0;
	int32_t second_parameter = 0;
	int32_t third_parameter = 0;
};

struct FURRDataTable {
	const int32_t arg_count;
	FURRResult (*func_ptr)(FURRParameters);
};

extern FURRDataTable furr_data_table[];

struct FURRFlipeffectTable {
	int32_t size = 0;
	int32_t capacity = 0;   // tokens allocated; furr_add_flipeffect_token stops there
	int32_t *tokens = nullptr;
};

extern int32_t furr_get_arg_count_for_opcode(const FURROpcode opcode);
extern int32_t furr_get_opcode_for_command_string(const char* command_name);

extern void furr_clear_oneshot_buffer();

// TREP's saved state beyond the one-shot flags (log 785) - see furr.cpp.
#define TREP_BAR_FULL 5000
extern int32_t trep_bar_value;
extern uint8_t trep_bar_on;
extern uint8_t trep_weather;
extern int32_t trep_bar_fall, trep_bar_rise, trep_bar_damage;
extern uint32_t trep_bar_colour_main, trep_bar_colour_back;
extern void TrepStateResetAtTitle();
extern void TrepWeatherApply();
extern void TrepWeatherSet(uint8_t weather);   // CHANGE_WEATHER: 0 is off (log 889)
extern void TrepBlockRawFromSave(const uint8_t *buffer, size_t size);
extern int32_t furr_take_pending_end();          // what ControlPhase returns: 2 LOAD_GAME / SHOW_INVENTORY chose a save (log 889), 1 the pause menu's "Exit to Title" (log 1322)
extern void TrepBarFrame();
extern int32_t FurrTriggeredFlipeffect(int32_t id);
extern void furr_execute_furr_flipeffect(int32_t id);
extern void furr_run_triggered(int32_t id);        // the flipeffect a trigger left running, once a frame
extern void furr_run_from_animation(int32_t id);   // an animation command's
extern bool furr_has_flipeffects();                // the manifest brought some
extern bool furr_saves_exe_layout();               // trepsave.N as the exe writes it (T4Larson's games)
extern void TrepBlockToSave(uint8_t *buffer, size_t size);
extern uint8_t trep_title_logo;                    // SHOW_TITLE_LOGO: 1, then the logo's alpha (trep_extras.cpp)
extern int32_t TrepDiaryCount();                   // ADD_DIARY's list (log 1300)
extern int32_t TrepDiaryPage();
extern void TrepDiarySetPage(int32_t page);
extern int32_t TrepDiaryEntry(int32_t page);
extern void furr_debug_test_frame();   // T4P_DEBUG_FURR_TEST (log 889)
extern void furr_allocate_flipeffect_buffer(int32_t flipeffect_id, int32_t size);
extern void furr_free_all_flipeffect_buffers();
extern void furr_add_flipeffect_token(int32_t flipeffect_id, int32_t token);

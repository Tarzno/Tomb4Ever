#include "../../tomb4/pch.h"
#include "../../tomb4/legacy_saves.h"
#include <strings.h>

#include "../../global/types.h"
#include "../../specific/function_stubs.h"
#include "trng_fmv.h"
#include "../../specific/3dmath.h"
#include "../control.h"
#include "../items.h"      // RoomHoldingItem
#include "../savegame.h"   // sgSavedItemNumber
#include "../gameflow.h"
#include "../effects.h"
#include "../objects.h"
#include "../lara.h"
#include "../tomb4fx.h"
#include "../sound.h"
#include "../effect2.h"
#include "../camera.h"
#include "../switch.h"
#include "../../tomb4/mod_config.h"
#include "../text.h"
#include "../spotcam.h"
#include "../deltapak.h"   // GLOBAL_playing_cutseq, cutseq_num
#include "../../specific/drawbars.h"
#include "../../specific/output.h"

#include "trng.h"
#include "trng_keypad.h"
#include "trng_custom_bar.h"
#include "trng_show_sprite.h"
#include "trng_elevator.h"
#include "trng_action.h"
#include "trng_extra_state.h"
#include "trng_script_table.h"
#include "trng_binoculars.h"
#include "trng_demo.h"
#include "trng_standby.h"
#include "trng_animation.h"
#include "trng_condition.h"
#include "trng_flipeffect.h"
#include "trng_script_parser.h"
#include "trng_organizer.h"
#include "trng_triggergroup.h"
#include "trng_globaltrigger.h"
#include "trng_progressive_action.h"
#include "trng_savegame.h"
#include "trng_cutscene_camera.h"
#ifdef __APPLE__
#include <execinfo.h>
#endif
#include "../../specific/file.h"
#include "../../tomb4/tomb4plus/t4plus_environment.h"
#include "../../tomb4/tomb4plus/t4plus_items.h"
#include "../../tomb4/tomb4plus/t4plus_objects.h"

int32_t resumed_trigger_group_count;
uint16_t resumed_trigger_groups[MAX_NG_TRIGGER_GROUPS];
int32_t last_performed_trigger_group = -1;
uint16_t performed_trigger_groups[MAX_NG_TRIGGER_GROUPS];

bool ng_loaded_savegame = false;
bool ng_after_reloading_variables = false;

int16_t ng_camera_target_id = NO_ITEM;

uint32_t ng_room_offset_table[0xff];

// One move on TRNG's SECOND mover ("mode 2"), for PARAM_MOVE_ITEM records that
// carry a gravity or speed PROFILE or a direction relative to the item's own
// facing - one of TRNG's 32-byte progressive records (type 30 for an item, 29 for
// a static). TRNG picks between its two integrators when the move is armed
// (`StartMoveItem`, 0x1009a173): the simple one in NG_MOVEMENT_INFO's lanes, which
// walks a fixed number of units per frame along a compass axis, and this one,
// which carries an independent horizontal and vertical velocity and can turn as it
// goes. The fields are named for what the DLL does with them; see
// NGStepProfileMovement.
//
// Several can run on one thing at once (log 1143): TRNG adds a record per move,
// and two DIFFERENT records on one object move it together. Its "already running"
// test compares the running record's +0x0c - for this form the PARAM_MOVE_ITEM id
// - with the NEW record's DIRECTION word (Peak Pyramid's DLL da4285a5,
// 0x1009a38a..0x1009a39e; Paolone's CreaMoveItem), so the same move fired again
// is almost never refused and runs twice. CORRECTED by the port's ruling
// (docs/deliberate-deviations.md): a move already running on the object is not
// started again (NGProfileMoveRefused).
struct NG_PROFILE_MOVE {
	bool active = false;
	// TRNG's record does not hold the direction, flags, distance or sounds: it
	// keeps the PARAM_MOVE_ITEM id at +0x0c and reads them from the script record
	// every frame (log 1136; log 509 had +0x0c as the direction). Copied here when
	// the move is armed or restored.
	uint16_t param_id = 0xffff;   // +0x0c; 0xffff = armed by a build before 1136
	uint16_t direction = 0;       // the record's DIR_ value
	uint16_t flags = 0;           // the record's FMOV_ flags (the three trigger bits too)
	uint16_t distance = 0;        // the record's Distance
	int16_t moving_sound = -1;    // the record's two sounds
	int16_t final_sound = -1;
	int16_t arm_room = 0;         // +0x04: the room it was armed in (an item's; a static's own)
	int16_t angle = 0;            // +0x06, the heading it travels on
	uint16_t travelled = 0;       // +0x08, horizontal units done so far
	int16_t v_speed = 0;          // +0x0e, current fall speed
	int16_t v_accel = 0;          // +0x10, gravity per frame
	int16_t v_max = 0;            // +0x12, terminal speed
	int16_t h_speed = 0;          // +0x14, current horizontal speed
	int16_t h_accel = 0;          // +0x16
	int16_t h_max = 0;            // +0x18
	uint16_t turn_total = 0;      // +0x1a, total yaw the move applies
	int16_t turn_step = 0;        // +0x1c, yaw per frame (signed)
	uint16_t turn_done = 0;       // +0x1e, yaw applied so far
};

// TRNG's limit is its whole list (MAX_ACTIONS, 100 records); four on one thing
// is more than any installed level needs - the most is one.
#define NG_PROFILE_MOVES_PER_OBJECT 4

static bool NGAnyProfileMove(const struct NG_MOVEMENT_INFO &m);

struct NG_MOVEMENT_INFO {
	int16_t horizontal_movement_speed = 0;
	int16_t vertical_movement_speed = 0;
	int16_t movement_in_progress_sound = -1;
	int16_t movement_finished_sound = -1;
	int16_t move_horizontal_angle = 0;
	int32_t move_horizontal_remaining_units = 0;
	int32_t move_vertical_remaining_units = 0;
	int32_t move_horizontal_repeat_units = 0;
	int32_t move_vertical_repeat_units = 0;
	// A SECOND horizontal lane. TRNG's click-move creator (0x1003f533) keeps
	// one 32-byte record per (item, axis): its "already moving" scan
	// (0x1003f57f..0x1003f5dd) refuses a new record only when an existing one
	// for the same item overlaps its AXIS MASK (table 0x10041252: actions
	// 32/34 = X, 33/35 = Z), so an X move and a Z move on one item run at the
	// same time and the item travels diagonally. With a single lane the
	// second arm was silently dropped: Mists of Avalon's devil horns
	// (TriggerGroup 29: "east 2 clicks" + "south 2 clicks" in one frame)
	// moved only along Z and hung beside their pedestal (log 581). Lane 1
	// takes the second axis; NGArmItemHorizontalMove picks the lane.
	int16_t move_horizontal2_angle = 0;
	int32_t move_horizontal2_remaining_units = 0;
	int32_t move_horizontal2_repeat_units = 0;
	int16_t horizontal2_movement_speed = 0;
	// A SECOND vertical lane, for PARAM_MOVE_ITEM moves only (flipeffects
	// 166 / 167). StartMoveItem (DLL 0x1009a173, scan 0x1009a324..0x1009a3a5)
	// refuses a new record only when one of the same type exists for the same
	// thing, in the same room, with the SAME DIRECTION WORD - so a "down"
	// record fired while the "up" record of the same object is still running
	// is ADDED, and the two run side by side until each has counted its
	// frames (the object ends where two complete moves put it). With one
	// lane the second was dropped: the vertical twin of Coyote Creek 2's
	// bottle (review round 2, entry 14; 55 objects in the installed games
	// have such an up / down pair of records). Invariant: lane 2 is only
	// ever busy while the first is - when the first ends, the tick moves
	// this one into it, so every "is it moving vertically" test that reads
	// the first lane stays right.
	int32_t move_vertical2_remaining_units = 0;
	int32_t move_vertical2_repeat_units = 0;
	int16_t vertical2_movement_speed = 0;
	bool trigger_heavy_at_end = false;
	bool trigger_normal_when_moving = false;
	bool trigger_heavy_when_moving = false;
	bool ignore_floor_collision = false;   // saved (0x8445 bit 8), no longer consulted - see NGHandleItemMovement

	// Which lanes carry a PARAM_MOVE_ITEM move (flipeffect 167) rather than a
	// click move (actions 30-35). TRNG keeps them as different progressive
	// record TYPES (0x1e vs 13), and flipeffect 178 ("stop motions of all
	// moveables in room") removes only the 0x1e ones (DLL 0x100a163e) - a
	// click move keeps going. Saved as 0x8445 flags bits 0x10/0x20/0x40 (log
	// 629).
	bool lane0_param_move = false;
	bool lane1_param_move = false;
	bool vertical_param_move = false;

	// The Parameters=PARAM_MOVE_ITEM record this move came from, or 0xffff.
	// Our mover does not need it - it copies the record's direction/speed/
	// distance into the lanes above when the move is armed - but TRNG's
	// progressive record for a STATIC move (type 29) is built AROUND the id:
	// the parameters stay in the script and the record only references them.
	// Retained so the savegame can emit that record (log 615).
	uint16_t move_param_id = 0xffff;

	// TRNG's SECOND mover ("mode 2"): the profile moves running on this thing,
	// each one of TRNG's records (log 1143; see NG_PROFILE_MOVE).
	NG_PROFILE_MOVE profile[NG_PROFILE_MOVES_PER_OBJECT];
};

// NG_ITEM_EXTRADATA is persistent supplementary data used by TRNG triggers.
// The state here can subsequently be serialized as additional data for save games.
struct NG_ITEM_EXTRADATA {
	uint16_t frozen_ticks = 0;

	// NG action 59 (E)=2/3, the progressive thaw. thaw_ticks counts DOWN and
	// zero means "not thawing"; thaw_effect is the raw (E) so the expiry can
	// tell 2 (quiet) from 3 (explode); thaw_base_y is the item's Y at schedule
	// time, which the shake displaces and the expiry restores.
	uint16_t thaw_ticks = 0;
	uint16_t thaw_effect = 0;
	int32_t thaw_base_y = 0;

	bool collison_disabled = false; // Will only disable the ObjectCollision routine. Doors and enemies still have collision.
	int16_t fade_override = 0;

	NG_MOVEMENT_INFO movement_info;
};

NG_ITEM_EXTRADATA *ng_items_extradata = NULL;
NG_MOVEMENT_INFO *ng_statics_movement_info = NULL;

void NGResetMovementInfo(NG_MOVEMENT_INFO* movement_info) {
	movement_info->horizontal_movement_speed = 0;
	movement_info->vertical_movement_speed = 0;
	movement_info->movement_in_progress_sound = -1;
	movement_info->movement_finished_sound = -1;
	movement_info->move_horizontal_angle = 0;
	movement_info->move_horizontal_remaining_units = 0;
	movement_info->move_vertical_remaining_units = 0;
	movement_info->move_horizontal_repeat_units = 0;
	movement_info->move_vertical_repeat_units = 0;
	movement_info->move_horizontal2_angle = 0;
	movement_info->move_horizontal2_remaining_units = 0;
	movement_info->move_horizontal2_repeat_units = 0;
	movement_info->horizontal2_movement_speed = 0;
	movement_info->move_vertical2_remaining_units = 0;
	movement_info->move_vertical2_repeat_units = 0;
	movement_info->vertical2_movement_speed = 0;

	for (NG_PROFILE_MOVE &p : movement_info->profile)
		p = NG_PROFILE_MOVE();
	movement_info->move_param_id = 0xffff;
	movement_info->lane0_param_move = false;
	movement_info->lane1_param_move = false;
	movement_info->vertical_param_move = false;
}

static bool NGAnyProfileMove(const NG_MOVEMENT_INFO &m) {
	for (const NG_PROFILE_MOVE &p : m.profile) {
		if (p.active)
			return true;
	}
	return false;
}

static void NGEndAllProfileMoves(NG_MOVEMENT_INFO &m) {
	for (NG_PROFILE_MOVE &p : m.profile)
		p.active = false;
}

void NGResetItemExtraData(int32_t item_number) {
	NG_ITEM_EXTRADATA *current_extradata = &ng_items_extradata[item_number];

	if (current_extradata) {
		current_extradata->frozen_ticks = 0;
		current_extradata->thaw_ticks = 0;
		current_extradata->thaw_effect = 0;
		current_extradata->thaw_base_y = 0;
		current_extradata->collison_disabled = false; // Will only disable the ObjectCollision routine. Doors and enemies still have collision.

		current_extradata->fade_override = 0;

		NGResetMovementInfo(&current_extradata->movement_info);
	} else {
		NGLog(NG_LOG_TYPE_ERROR, "NGResetItemExtraData: invalid item_number!");
	}
}

int32_t ng_animation_target_item = -1;
// TRNG's TriggerGroupInProgress (1.3.0.7 0x1023b5d8): the group an Animation= record last performed (log 1181).
int16_t ng_animation_trigger_group_in_progress = -1;
int32_t ng_animation_target_test_position = -1;

NG_GLOBAL_TRIGGER_STATE ng_global_trigger_states[MAX_NG_GLOBAL_TRIGGER_ID];
NG_TRIGGER_GROUP_STATE ng_trigger_group_states[MAX_NG_TRIGGER_GROUP_ID];
NG_ORGANIZER_STATE ng_organizer_states[MAX_NG_ORGANIZERS];

// Action 52's countdowns (log 951). TRNG gives each ITEM its own record (type
// 0x24, 1.3.0.7 0x1003fa9f): the action does nothing at all for an item that
// already has one - no new linger, no new format - and makes one otherwise, in
// the first free slot of its record list (0x1003aa64; 100 slots). Each frame
// every record formats its item's timer into ONE static buffer (0x103df75c)
// and hands it to the print-string record maker (0x100754c4), which reuses the
// record of the same text pointer - so with two countdowns running the screen
// shows the one processed LAST, and when that one ends the other shows again.
// The port keeps the countdowns in a list of their own; TRNG's list also holds
// the turns, moves and the like, so a countdown that lands in a gap they left
// may stand earlier in TRNG's order than here. Until log 951 the port had ONE
// countdown: another item's replaced it, and the same item's restarted it.
//
// A save holds one type-0x24 record per countdown, as TRNG's does (log 1051; the
// one on screen alone before).
#define TIMER_TRACKER_TIMEOUT 30
#define NG_MAX_COUNTDOWN_DISPLAYS 100
struct NGCountdownDisplay {
	int32_t item;                  // -1: free
	NGTimerTrackerType type;
	int32_t remaining_until_timeout;
};
static NGCountdownDisplay ng_countdowns[NG_MAX_COUNTDOWN_DISPLAYS];
static int32_t ng_countdown_count = 0;
// The slot the last frame showed (-1: none).
static int32_t ng_countdown_shown = -1;

static void NGResetCountdownDisplays() {
	for (int32_t i = 0; i < NG_MAX_COUNTDOWN_DISPLAYS; i++)
		ng_countdowns[i].item = -1;
	ng_countdown_count = 0;
	ng_countdown_shown = -1;
}

int32_t lara_damage_resistence = 1000;

bool ng_lara_infinite_air = false;

// Flipeffect 365 (handler 0x100a6ed6 in Tomb_NextGeneration.dll 1.3.0.7): sets
// StatusNG |= 0x200 and calls TRNG's AggiornaBinocoloSuper, which writes 0x800
// (else 0x600) into the two operands of the exe's zoom limit, 0x444F03 (`cmp eax,
// 600h`) and 0x444F0F (`mov [ZoomFactor], 600h`) - camera.cpp's 1536. TRNG
// clears StatusNG at every level start (InizializzaStartLivello) and re-applies
// the limit after a load has restored it, so a save keeps the zoom and a new
// level does not; the Lara block of a hub (0x8036) masks the bit out. Paolone's
// source and the DLL agree (log 1189). Customize=CUST_BINOCULARS' BINF_SUPER_ZOOM
// is the other way to the same limit (log 1215).
bool ng_super_binoculars = false;

int32_t NGBinocularMaxRange() {
	return ng_super_binoculars || NGBinocularSuperZoom() ? 2048 : 1536;
}

// Timers
int32_t ng_global_timer = 0;
int8_t ng_global_timer_frame_increment = 0;
NGTimerPosition ng_global_timer_position = NG_TIMER_POSITION_INVISIBLE;
int32_t ng_global_timer_time_until_hide = 0;
bool ng_global_timer_by_flyby = false;

int32_t ng_local_timer = 0;
int8_t ng_local_timer_frame_increment = 0;
NGTimerPosition ng_local_timer_position = NG_TIMER_POSITION_INVISIBLE;
int32_t ng_local_timer_time_until_hide = 0;
bool ng_local_timer_by_flyby = false;

// TEMP DEBUG (nine-bells timer repro): one line whenever anything about
// either TRNG timer changes other than the value ticking by its own
// increment. That distinguishes the three ways a timer can look "stopped":
// never given a value, never started, or started and then silently halted.
void NGDebugTimerTrace(const char* where) {
	static const char* enabled = nullptr;
	static bool checked = false;
	if (!checked) {
		checked = true;
		enabled = T4P_GETENV("T4P_DEBUG_TIMER_TRACE");
	}
	if (!enabled)
		return;

	static int32_t last_local = -1, last_global = -1;
	static int8_t last_local_inc = 0, last_global_inc = 0;
	static int32_t last_local_pos = -1, last_global_pos = -1;
	static int32_t last_local_hide = -2, last_global_hide = -2;

	bool changed = (ng_local_timer_frame_increment != last_local_inc ||
	                ng_global_timer_frame_increment != last_global_inc ||
	                (int32_t)ng_local_timer_position != last_local_pos ||
	                (int32_t)ng_global_timer_position != last_global_pos ||
	                ng_local_timer_time_until_hide != last_local_hide ||
	                ng_global_timer_time_until_hide != last_global_hide);

	// Also report a value jump that the increment cannot explain (i.e. a
	// flipeffect reinitialised the timer).
	if (ng_local_timer != last_local + last_local_inc ||
	        ng_global_timer != last_global + last_global_inc) {
		changed = true;
	}

	if (changed) {
		fprintf(stderr, "TIMER[%s] gc=%u local=%d inc=%d pos=%d hide=%d | global=%d inc=%d pos=%d hide=%d\n",
		        where, (uint32_t)GlobalCounter,
		        ng_local_timer, (int32_t)ng_local_timer_frame_increment,
		        (int32_t)ng_local_timer_position, ng_local_timer_time_until_hide,
		        ng_global_timer, (int32_t)ng_global_timer_frame_increment,
		        (int32_t)ng_global_timer_position, ng_global_timer_time_until_hide);
		fflush(stderr);
	}

	last_local = ng_local_timer;
	last_global = ng_global_timer;
	last_local_inc = ng_local_timer_frame_increment;
	last_global_inc = ng_global_timer_frame_increment;
	last_local_pos = (int32_t)ng_local_timer_position;
	last_global_pos = (int32_t)ng_global_timer_position;
	last_local_hide = ng_local_timer_time_until_hide;
	last_global_hide = ng_global_timer_time_until_hide;
}

// Level
int32_t pending_level_load_timer = -1;
int32_t pending_level_load_id = 0;

// Variables
int32_t ng_current_value = 0;
int32_t ng_selected_item_index = 0;
int32_t ng_selected_slot_index = 0;
int32_t ng_selected_animation_index = 0;

// Flipeffect 86 writes the classic screen timer's value (savegame.Level.Timer) and
// nothing else (log 1198) - no state of its own here.
int32_t ng_global_alfa = 0;
int32_t ng_global_beta = 0;
int32_t ng_global_delta = 0;
int32_t ng_local_alfa = 0;
int32_t ng_local_beta = 0;
int32_t ng_local_delta = 0;
int32_t ng_last_input_number = 0;

int32_t ng_store_variables[STORE_VARIABLE_COUNT];

int8_t ng_last_text_input[REGULAR_TEXT_BUFFER_SIZE];

int8_t ng_string1[REGULAR_TEXT_BUFFER_SIZE];
int8_t ng_string2[REGULAR_TEXT_BUFFER_SIZE];
int8_t ng_string3[REGULAR_TEXT_BUFFER_SIZE];
int8_t ng_string4[REGULAR_TEXT_BUFFER_SIZE];

int8_t ng_text_big[BIG_TEXT_ROOM_SIZE];

// Visual

NG_DRAW_STATE ng_drawing_state = NG_DRAW_STATE_ACTIVE;

// Inventory
uint8_t ng_selected_inventory_item_memory = 0;
bool ng_used_large_medipack = false;
bool ng_used_small_medipack = false;

int32_t ng_input_to_simulate = 0;
int32_t ng_input_to_disable = 0;
uint16_t ng_disabled_skills = 0;

bool NGCombatCameraDisabled() {
	// TRNG's patch 0x6A asks both: the skills word of flipeffect 121 and the
	// byte a running camera mode with FSCAM_DISABLE_COMBAT_CAM sets (0x1023b4d3).
	return (ng_disabled_skills & NG_SKILL_COMBAT_CAMERA) != 0 || NGSetCameraDisablesCombatCam();
}

// Flipeffect 121 skill 0. TRNG's per-frame hook (0x10080f30) runs AFTER the
// exe's S_UpdateInput has composed the input word and clears the whole word
// when IN_LOOK is in it - `mov dword ptr [input], 0`, not `and ~IN_LOOK`: a
// frame that holds LOOK loses every other key with it. Applied at the point
// S_UpdateInput publishes `input`, so an injected T4P_DEBUG_INPUT LOOK is
// stripped the way a real key is (the blocked-input filter runs before the
// injection and would miss it).
int32_t NGApplyDisabledSkillsToInput(int32_t input) {
	if ((ng_disabled_skills & NG_SKILL_LOOK) && (input & IN_LOOK)) {
		return 0;
	}
	return input;
}
int32_t ng_single_input_to_simulate = 0;

// CutScene= (trng_extra_state.h).
static uint32_t ng_cutscene_keys = 0;
static uint32_t ng_cutscene_keys_timed = 0;
static bool ng_cutscene_take_weapons = false;
static NG_CUTSCENE_LEVEL_SAVE ng_cutscene_read;
static bool ng_cutscene_was_read = false;

// TRNG 1.3.0.7 0x100388e1: for a condition the byte of the word after the
// trigger's; an index at or past the table's count is a TRNG trigger (0, no
// message - NGLE's table need not reach the end of the floordata); the byte is
// read unsigned (movzx). A nonzero byte is the LEVEL's id of the plugin
// (chunk 0x8047), turned into a loaded plugin by name (0x10038810 mode 2).
// Until log 844 the raw byte was returned as if it were the script's id, read
// signed, from a table two bytes off; no installed level has a nonzero byte.
int32_t NGGetPluginIDForFloorData(size_t floor_index, bool test_condition) {
	if (test_condition) {
		floor_index++;
	}

	if (!ng_floor_id_table || floor_index >= (size_t)ng_floor_id_size) {
		return 0;
	}

	const int32_t level_plugin_id = (uint8_t)ng_floor_id_table[floor_index];
	if (level_plugin_id == 0) {
		return 0;
	}
	return NGResolveLevelPluginID(level_plugin_id);
}

// TRNG 0x10038810 mode 2: the loaded plugin whose name matched the level's
// record of that id (case-insensitive, 0x10144770), else "ERROR: cannot find
// the plugin library linked with ngle/tr4 Plugin ID %d" and -1, which every
// performer then reports as an invalid plugin id. A loaded plugin is one the
// script declares whose DLL is in the game folder and that the script does not
// disable (ng_plugins[].dll_present carries both).
int32_t NGResolveLevelPluginID(int32_t level_plugin_id) {
	for (int32_t i = 0; i < ng_level_plugin_count; i++) {
		if (ng_level_plugins[i].id != level_plugin_id) {
			continue;
		}
		for (int32_t script_id = 1; script_id < MAX_NG_PLUGINS; script_id++) {
			if (!ng_plugins[script_id].is_enabled || !ng_plugins[script_id].dll_present) {
				continue;
			}
			const char *name = NGGetPluginString((int16_t)script_id);
			if (name && strcasecmp(name, ng_level_plugins[i].name) == 0) {
				return script_id;
			}
		}
		break;
	}

	NGLog(NG_LOG_TYPE_ERROR, "cannot find the plugin library linked with ngle/tr4 Plugin ID %d", level_plugin_id);
	return 0xffff;
}

NG_DRAW_STATE NGGetDrawState() {
	return ng_drawing_state;
}

bool NGScreenHidden() {
	return ng_script_is_trng && ng_drawing_state != NG_DRAW_STATE_ACTIVE;
}

// WHEN THE HUD RESTS (log 1231). Two tests of the original, and one choice of the port's.
//
// The exe's HUD routine (0x4521C0, the same bytes in every installed exe) returns while a
// cutscene plays (0x4BFB54), while Lara's controls are taken (0x4BF5C0, bDisableLaraControl)
// and on the title. It does NOT ask for a fly-by (0x4BF5BC, bUseSpotCam): one whose first
// camera lacks flag 0x400 leaves Lara to the player - a camera that follows her, a view
// held for a whole room - and the bars stay up, as the player needs them. From log 174 to
// 1230 the port hid the HUD in every fly-by.
//
// The port's choice: the Monastery's idle "screensaver" fly-by, which leaves the controls
// too, stays bare (docs/deliberate-deviations.md).
bool NGHudRests() {
	return GLOBAL_playing_cutseq || bDisableLaraControl || gfGameMode == GF_GAME_MODE_TITLE || NGIdleFlybyRuns();
}

// TRNG draws, and counts on, all its on-screen records in one pass (EseguiAzioniTesto;
// 1.3.0.7 0x100beec6): the print strings, the two timers, sprites, custom bars, both
// scrolls, then the parallel bars' turn counter and the ammo counter, which ask for a
// fly-by of their own accord. Its head does nothing while the letterbox bars (their height
// 0x4BF258 or target 0x4BF25A) or a cutscene (0x4BFB4C) are on, unless the level has
// CUST_TEXT_ON_FLY_SCREEN. Who calls it: the HUD routine above (0x100d3e96) - so it rests
// with that one; the drawing of a fly-by, with CUST_TEXT_ON_FLY_SCREEN only (0x100d6f8c);
// the title (0x100d86da). A fly-by that leaves Lara her controls, in a level with that
// setting, reaches it twice a frame in 1.3.0.7 and counts twice as fast - Paolone's later
// source counts once, and so does the port.
bool NGTextPassRuns() {
	const bool on_fly_screen = get_game_mod_level_misc_info(gfCurrentLevel)->draw_legend_on_flyby;
	if (!on_fly_screen && (DestFadeScreenHeight || FadeScreenHeight || cutseq_num))
		return false;
	if (gfGameMode == GF_GAME_MODE_TITLE)
		return true;
	return (!GLOBAL_playing_cutseq && !bDisableLaraControl) || (bUseSpotCam && on_fly_screen);
}

// THE PORT'S CHOICE for the records (the port's ruling, log 1231): what stood on screen
// before a fly-by that takes the controls - an icon and its counter, a boss bar, a timer -
// is hidden until it ends, as the health bar is, in a level with CUST_TEXT_ON_FLY_SCREEN
// too. TRNG leaves it over the scene there, cut by the letterbox bars. What the fly-by puts
// up itself is its caption and is shown. The same for the Monastery's idle fly-by. A hidden
// record waits: it does not count on.
bool NGFlybyPutsUp() {
	return GLOBAL_playing_cutseq || bDisableLaraControl || NGIdleFlybyRuns();
}

bool NGRecordRuns(bool put_up_by_flyby) {
	if (!NGTextPassRuns())
		return false;
	return put_up_by_flyby || gfGameMode == GF_GAME_MODE_TITLE || !NGFlybyPutsUp();
}

void NGNoteFlybyEnd() {
	static bool last = false;
	const bool now = NGFlybyPutsUp();
	if (last && !now) {
		ng_global_timer_by_flyby = ng_local_timer_by_flyby = false;
		NGCustomBarOutlivesFlyby();
		NGShowSpritesOutliveFlyby();
		NGSubtitlesOutliveFlyby();
	}
	last = now;
}

// T4P_DEBUG_TEXT_PASS=1: a line whenever one of the three changes, with what they read.
void NGDebugTextPassTrace() {
	static int32_t last = -1;
	const int32_t now = (NGHudRests() ? 1 : 0) | (NGTextPassRuns() ? 2 : 0) | (NGRecordRuns(false) ? 4 : 0);
	if (now == last || !T4P_GETENV("T4P_DEBUG_TEXT_PASS"))
		return;
	last = now;
	fprintf(stderr, "TEXT_PASS: gc=%u HUD %s, texts %s, HUD records %s (controls taken %d, fly-by %d, idle %d, bars %d to %d, cutscene %d, on fly screen %d)\n",
	        (uint32_t)GlobalCounter, (now & 1) ? "RESTS" : "on", (now & 2) ? "on" : "REST", (now & 4) ? "on" : "REST",
	        (int32_t)bDisableLaraControl, (int32_t)bUseSpotCam, (int32_t)NGIdleFlybyRuns(), (int32_t)FadeScreenHeight,
	        (int32_t)DestFadeScreenHeight, (int32_t)cutseq_num, (int32_t)get_game_mod_level_misc_info(gfCurrentLevel)->draw_legend_on_flyby);
	fflush(stderr);
}

uint32_t NGGetDisabledInput() {
	return (uint32_t)ng_input_to_disable;
}

void NGSetDisabledInput(uint32_t mask) {
	ng_input_to_disable = mask;
}

// The keys that do not count now: Lara's mask and the level's, or all of them while the screen
// darkens for a cross-faded picture (log 1212) or a video is on its way (log 1269).
static int32_t DisabledInputNow() {
	return NGCrossFadeHoldsKeys() || NGFmvOnItsWay() ? (int32_t)IN_ALL : ng_input_to_disable | (int32_t)ng_cutscene_keys;
}

uint32_t NGGetBlockedInputNow() {
	return (uint32_t)DisabledInputNow();
}

// T4P_DEBUG_CUTSCENE_LEVEL=1
static void CutsceneLevelTrace(const char *what) {
	if (!T4P_GETENV("T4P_DEBUG_CUTSCENE_LEVEL"))
		return;
	fprintf(stderr, "CUTSCENE_LEVEL: gc=%u level %d %s - the level blocks %#x (timed %#x), Lara's mask %#x, gun status %d type %d\n",
	        (uint32_t)GlobalCounter, (int32_t)gfCurrentLevel, what, ng_cutscene_keys, ng_cutscene_keys_timed,
	        (uint32_t)ng_input_to_disable, (int32_t)lara.gun_status, (int32_t)lara.gun_type);
	fflush(stderr);
}

static void CutsceneLevelReset() {
	ng_cutscene_keys = 0;
	ng_cutscene_keys_timed = 0;
	ng_cutscene_take_weapons = false;
	ng_cutscene_was_read = false;
}

// TRNG's PreparaCutscene (1.3.0.7 0x100b810a), once the level is loaded and a savegame or the
// hub has been read. A level visited before comes back as it was left: the trigger that gave
// the keys back will not run again.
void NGCutsceneLevelStart(bool level_known, bool from_savegame) {
	if (!NGLevelHasCutsceneFlag(gfCurrentLevel))
		return;

	if (ng_cutscene_was_read) {
		ng_cutscene_keys = ng_cutscene_read.keys;
		ng_cutscene_keys_timed = ng_cutscene_read.keys_timed;
		if (from_savegame)
			ng_input_to_disable = (int32_t)ng_cutscene_read.laras_keys;
		ng_cutscene_was_read = false;
	} else if (from_savegame) {
		// A save of the original: one mask, and all of it is the level's (0x100b1c4b).
		if (ng_input_to_disable == (int32_t)IN_ALL) {
			ng_cutscene_keys = (uint32_t)IN_ALL;
			ng_input_to_disable = 0;
		}
	} else if (!level_known) {
		ng_cutscene_keys = (uint32_t)IN_ALL;
	}

	// TRNG empties her hands after a load as well; a load is no new start, and a scene may
	// have put the weapon there.
	ng_cutscene_take_weapons = !from_savegame && NGCutsceneLevelLocked();
	CutsceneLevelTrace(from_savegame ? "loaded" : level_known ? "entered again" : "entered");
}

// Between the organizers and the damage rooms, as TRNG (0x100600c7).
void NGProcessCutsceneLevel() {
	if (!ng_cutscene_take_weapons)
		return;
	ng_cutscene_take_weapons = false;
	CutsceneLevelTrace("empties Lara's hands");
	NGTakeWeaponsFromLarasHands();
}

bool NGCutsceneLevelLocked() {
	return ng_cutscene_keys == (uint32_t)IN_ALL;
}

bool NGCutsceneLevelForSave(NG_CUTSCENE_LEVEL_SAVE *out) {
	if (!ng_script_is_trng || !NGLevelHasCutsceneFlag(gfCurrentLevel))
		return false;
	out->keys = ng_cutscene_keys;
	out->keys_timed = ng_cutscene_keys_timed;
	out->laras_keys = (uint32_t)ng_input_to_disable;
	return true;
}

void NGCutsceneLevelReadSave(const NG_CUTSCENE_LEVEL_SAVE &in) {
	ng_cutscene_read = in;
	ng_cutscene_was_read = true;
}

// The time of a flipeffect 51 is over. In TRNG's one mask that gives back what the level had
// blocked, too - an author saw it so -, but only here, where the flipeffect ran: a block
// that came along with Lara ends alone.
void NGTimedInputBlockEnds(uint32_t mask) {
	ng_input_to_disable &= ~mask;
	if (ng_cutscene_keys & ng_cutscene_keys_timed & mask) {
		ng_cutscene_keys &= ~(ng_cutscene_keys_timed & mask);
		CutsceneLevelTrace("a timed block ended");
	}
	ng_cutscene_keys_timed &= ~mask;
}

// TRNG's KeysStopped: the game keys as they were read, while some of them are blocked; else none.
static uint32_t ng_stopped_keys = 0;

uint32_t NGGetStoppedKeys() {
	return ng_stopped_keys;
}

int32_t NGValidateAgainstBlockedInput(int32_t input) {
	ng_stopped_keys = DisabledInputNow() ? (uint32_t)input : 0;
	if (DisabledInputNow()) {
		int32_t modified_blocked_input = DisabledInputNow();
		if (modified_blocked_input == IN_ALL) {
			input = 0;
		} else {
			// ACTION disabled takes the Enter key's SELECT with it (TRNG
			// 1.3.0.7 0x100811df: `or mask, 0x100000`).
			if (modified_blocked_input & IN_ACTION)
				modified_blocked_input |= IN_SELECT;
			input &= ~modified_blocked_input;
		}
	}

	return input;
}

int32_t NGApplySimulatedInput(int32_t input) {
	input |= ng_single_input_to_simulate;

	if (ng_input_to_simulate) {
		int32_t modified_simulated_input = ng_input_to_simulate;
		if (modified_simulated_input != IN_ALL) {
			if (modified_simulated_input & IN_SAVE) { // SAVE_GAME
				//
			}

			if (modified_simulated_input & IN_LOAD) { // LOAD_GAME

			}

			if (modified_simulated_input & 0x10000000) { // WEAPON_KEYS
				for (int32_t i = 0; i < 6; i++) {

				}

				modified_simulated_input &= ~0x10000000;
			}
		}

		input |= modified_simulated_input;
	}

	return input;
}

bool NGValidateInputSavegame() {
	if (DisabledInputNow()) {
		int32_t modified_blocked_input = DisabledInputNow();
		if (modified_blocked_input == IN_ALL) {
			return false;
		} else {
			if (modified_blocked_input & IN_SAVE) {
				return false;
			}
		}
	}
	return true;
}

bool NGValidateInputLoadgame() {
	if (DisabledInputNow()) {
		int32_t modified_blocked_input = DisabledInputNow();
		if (modified_blocked_input == IN_ALL) {
			return false;
		} else {
			if (modified_blocked_input & IN_LOAD) {
				return false;
			}
		}
	}
	return true;
}

bool NGIsSimulatingInputSavegame() {
	if (ng_input_to_simulate & IN_SAVE) {
		return true;
	}
	return false;
}

bool NGIsSimulatingInputLoadgame() {
	if (ng_input_to_simulate & IN_LOAD) {
		return true;
	}
	return false;
}

bool NGValidateInputWeaponHotkeys() {
	if (DisabledInputNow()) {
		int32_t modified_blocked_input = DisabledInputNow();
		if (modified_blocked_input == IN_ALL) {
			return false;
		} else {
			if (modified_blocked_input & 0x10000000) {
				return false;
			}
		}
	}
	return true;
}

// The exe reads the medipack keys 0 and 9 from the keyboard's own table (0x475ED3, 0x475F76),
// behind TRNG's input hook, which empties the table when every key is blocked - and only then
// (1.3.0.7 0x10081104). Until log 1244 they healed Lara here all the same.
bool NGValidateInputMedipackHotkeys() {
	return DisabledInputNow() != (int32_t)IN_ALL;
}

void NGDisableInputForTime(uint32_t mask, int32_t ticks) {
	ng_input_to_disable |= mask;

	if (ticks == 0) {
		return;
	}

	ng_cutscene_keys_timed |= ng_cutscene_keys & mask;

	NGProgressiveAction *prog_action = nullptr;
	for (int32_t i = 0; i < progressive_action_count; i++) {
		if (progressive_actions[i].type == AZ_RESET_DISABLED_INPUT && progressive_actions[i].argument2_i32[0] == mask) {
			prog_action = &progressive_actions[i];
		}
	}

	if (!prog_action) {
		prog_action = NGCreateProgressiveAction();
	}

	if (prog_action) {
		prog_action->type = AZ_RESET_DISABLED_INPUT;
		prog_action->argument2_i32[0] = mask;
		prog_action->duration = ticks;
	}
}

// SRV_F_DisableSaving (Paolone's DisableGameSaving): the save key rests for so many frames. A block that runs on longer keeps its end,
// one without an end is left alone.
void NGDisableSaving(int32_t frames) {
	for (int32_t i = 0; i < progressive_action_count; i++) {
		if (progressive_actions[i].type == AZ_RESET_DISABLED_INPUT && progressive_actions[i].argument2_i32[0] == IN_SAVE) {
			if (frames > progressive_actions[i].duration)
				progressive_actions[i].duration = (uint16_t)frames;
			return;
		}
	}
	if (!(ng_input_to_disable & IN_SAVE))
		NGDisableInputForTime(IN_SAVE, frames);
}

void NGEnableInput(uint32_t mask) {
	if (mask == -1) {
		ng_input_to_disable = 0;
	} else {
		ng_input_to_disable &= (mask ^ -1);
	}

	if (ng_cutscene_keys & mask) {
		ng_cutscene_keys &= ~mask;
		CutsceneLevelTrace("a trigger gave keys back");
	}
}

void NGSimulateInputForTime(uint32_t mask, int32_t ticks) {
	if (T4P_GETENV("T4P_DEBUG_DRAW_SOURCE")) {
		fprintf(stderr, "SIMINPUT: gc=%u mask=%#x ticks=%d (IN_DRAW=%d)\n",
		        (uint32_t)GlobalCounter, mask, ticks, (mask & IN_DRAW) ? 1 : 0);
		fflush(stderr);
	}

	// A ticks==0 request is a SINGLE-FRAME press: it must set ONLY the
	// single-frame simulated-input word, which S_UpdateInput clears every frame
	// (NGClearSimulatedSingleInputForFrame). The persistent ng_input_to_simulate
	// is only ever cleared by the AZ_RESET_SIMULATED_INPUT progressive action
	// scheduled below - which this early return skips. The old code set the
	// persistent word BEFORE this check, so a ticks==0 press left the key held
	// forever: ABC's bartender scene simulates the Draw key (flipeffect 53) with
	// time-option 0 to arm Lara, and that stuck IN_DRAW on, flipping her weapons
	// draw/holster every frame with no way to clear it.
	if (ticks == 0) {
		ng_single_input_to_simulate = mask;
		return;
	}

	ng_input_to_simulate |= mask;

	NGProgressiveAction* prog_action = NGCreateProgressiveAction();

	if (prog_action) {
		prog_action->type = AZ_RESET_SIMULATED_INPUT;
		prog_action->argument2_i32[0] = mask;
		prog_action->duration = ticks;
	}
}

void NGClearSimulatedSingleInputForFrame() {
	ng_single_input_to_simulate = 0;
}

// See the comment on the declaration in trng_extra_state.h. Prints the item's
// position alongside its movement state, because a looping move is anchored at
// the position it was armed from - the trigger only supplies the distance.
// T4P_DEBUG_MOVE_RECORD="<id>:<flags>,<direction>,<distance>,<speed>[;...]"
// (log 1141, hex or decimal): rewrites the level's PARAM_MOVE_ITEM record when
// flipeffect 167 arms it and when a save's move is restored - and for good, so
// a loop's later legs read the same - to try a profile no installed record uses.
void NGDebugOverrideMoveRecord(uint16_t id, NG_MOVE_ITEM *record) {
	const char *spec = T4P_GETENV("T4P_DEBUG_MOVE_RECORD");
	if (!spec || !record)
		return;
	for (const char *p = spec; p && *p; ) {
		unsigned int rid, flags, dir, dist, speed, object = 0xffffffffu;
		// An optional sixth field (log 1143) names the object: the NGLE index of
		// the item, or the static's - two records on one thing.
		const int fields = sscanf(p, "%i:%i,%i,%i,%i,%i", &rid, &flags, &dir, &dist, &speed, &object);
		if (fields >= 5 && rid == id) {
			record->flags = (uint16_t)flags;
			record->direction = (uint16_t)dir;
			record->distance = (uint16_t)dist;
			record->speed = (uint16_t)speed;
			if (fields == 6)
				record->index_item = (uint16_t)object;
			fprintf(stderr, "MOVE_RECORD: record %u now flags %#06x direction %#06x distance %u speed %#06x object %u\n",
			        rid, flags, dir, dist, speed, (unsigned int)record->index_item);
			fflush(stderr);
		}
		p = strchr(p, ';');
		if (p)
			p++;
	}
}

// One profile move of an item (log 1143), behind the same switch and list.
static bool NGDebugTraceItemListed(int32_t item_id) {
	const char *spec = T4P_GETENV("T4P_DEBUG_MOVEITEM");
	if (!spec)
		return false;
	if (strcmp(spec, "all") == 0)
		return true;
	char buf[256];
	strncpy(buf, spec, sizeof(buf) - 1);
	buf[sizeof(buf) - 1] = 0;
	for (char *tok = strtok(buf, ","); tok; tok = strtok(NULL, ",")) {
		if (atoi(tok) == item_id)
			return true;
	}
	return false;
}

static void NGDebugTraceItemProfile(const char *what, int32_t item_id, int32_t slot) {
	if (!NGDebugTraceItemListed(item_id) || !ng_items_extradata || item_id < 0 || item_id >= ITEM_COUNT ||
	        slot < 0 || slot >= NG_PROFILE_MOVES_PER_OBJECT)
		return;
	ITEM_INFO *item = T4PlusGetItemInfoForID(item_id);
	const NG_PROFILE_MOVE &pm = ng_items_extradata[item_id].movement_info.profile[slot];
	char slot_text[16] = "";
	if (slot > 0)
		snprintf(slot_text, sizeof(slot_text), " slot=%d", slot);
	fprintf(stderr, "MOVEITEM %-15s gc=%u item=%d obj=%d pos=(%d,%d,%d) room=%d yrot=%d | PROFILE id=%d dir=%#06x flags=%#06x angle=%d travelled=%d/%d | v=%d+%d<=%d | h=%d+%d<=%d | turn=%d/%d step=%d%s\n",
	        what, (uint32_t)GlobalCounter, item_id,
	        item ? (int32_t)item->object_number : -1,
	        item ? item->pos.x_pos : 0, item ? item->pos.y_pos : 0, item ? item->pos.z_pos : 0,
	        item ? (int32_t)item->room_number : -1,
	        item ? (int32_t)item->pos.y_rot : 0,
	        (int32_t)(int16_t)pm.param_id, pm.direction, pm.flags, (int32_t)pm.angle,
	        (int32_t)pm.travelled, (int32_t)pm.distance,
	        (int32_t)pm.v_speed, (int32_t)pm.v_accel, (int32_t)pm.v_max,
	        (int32_t)pm.h_speed, (int32_t)pm.h_accel, (int32_t)pm.h_max,
	        (int32_t)pm.turn_done, (int32_t)pm.turn_total, (int32_t)pm.turn_step, slot_text);
	fflush(stderr);
}

void NGDebugTraceItemMovement(const char *what, int32_t item_id) {
	if (!NGDebugTraceItemListed(item_id))
		return;

	ITEM_INFO *item = T4PlusGetItemInfoForID(item_id);

	// The profile mover keeps entirely separate state, so a trace that prints
	// only the simple mover's fields reports zeros for it - which reads as
	// "nothing is moving" at exactly the moment something is. One line per
	// profile move; " slot=N" only past the first, so a one-move trace reads as
	// it did before log 1143.
	if (ng_items_extradata && item_id >= 0 && item_id < ITEM_COUNT &&
	        NGAnyProfileMove(ng_items_extradata[item_id].movement_info)) {
		for (int32_t k = 0; k < NG_PROFILE_MOVES_PER_OBJECT; k++) {
			if (ng_items_extradata[item_id].movement_info.profile[k].active)
				NGDebugTraceItemProfile(what, item_id, k);
		}
		return;
	}

	const NG_MOVEMENT_INFO &m2 = ng_items_extradata[item_id].movement_info;
	fprintf(stderr, "MOVEITEM %-8s gc=%u item=%d obj=%d pos=(%d,%d,%d) room=%d | vert speed=%d remaining=%d repeat=%d | horz speed=%d remaining=%d repeat=%d angle=%d | horz2 speed=%d remaining=%d repeat=%d angle=%d | vert2 speed=%d remaining=%d repeat=%d\n",
	        what, (uint32_t)GlobalCounter, item_id,
	        item ? (int32_t)item->object_number : -1,
	        item ? item->pos.x_pos : 0,
	        item ? item->pos.y_pos : 0,
	        item ? item->pos.z_pos : 0,
	        item ? (int32_t)item->room_number : -1,
	        NGGetItemVerticalMovementSpeed(item_id),
	        NGGetItemVerticalMovementRemainingUnits(item_id),
	        NGGetItemVerticalMovementRepeatUnits(item_id),
	        NGGetItemHorizontalMovementSpeed(item_id),
	        NGGetItemHorizontalMovementRemainingUnits(item_id),
	        NGGetItemHorizontalMovementRepeatUnits(item_id),
	        (int32_t)NGGetItemHorizontalMovementAngle(item_id),
	        (int32_t)m2.horizontal2_movement_speed, m2.move_horizontal2_remaining_units,
	        m2.move_horizontal2_repeat_units, (int32_t)m2.move_horizontal2_angle,
	        (int32_t)m2.vertical2_movement_speed, m2.move_vertical2_remaining_units, m2.move_vertical2_repeat_units);
	fflush(stderr);
}

// ---------------------------------------------------------------------------
// TRNG's PROFILE mover ("mode 2"), transcribed from Tomb_NextGeneration.dll.
//
// `StartMoveItem` (0x1009a173) chooses between two integrators. The simple one
// - the rest of this file - moves a fixed number of units per frame along a
// compass axis. TRNG falls back to THIS one whenever the record asks for
// something that cannot be expressed that way:
//
//   * a direction of DIR_FORWARD or higher (>= 0x12), i.e. one relative to the
//     item's own facing rather than to the world axes,
//   * any SPEED profile (flags & FMOV_MASK_SPEED),
//   * a GRAVITY profile (flags & FMOV_MASK_GRAVITY) on a DIR_UP/DIR_DOWN move.
//
// Note the third condition: a gravity profile on a HORIZONTAL move does NOT by
// itself select this mover in TRNG. It is the relative direction that does, and
// the gravity then rides along. Both of TRBiohazard level7's two records land
// here through the direction, not the flags.
//
// The per-frame step is 0x1004be51 and the completion test is in its caller
// (0x10051ef1 onwards). Everything below is that code; the comments name the
// slot offsets it reads so the two can be compared line for line.

// `ScaleBySpeed`, 0x1004c2cb. The gravity and speed profiles are authored as
// constants that the record's Speed field scales as a PERCENTAGE - and a factor
// of 0 means "no scaling", not "zero". The last clause is the DLL's: a non-zero
// base never rounds away to nothing.
static int16_t NGProfileScale(int32_t base, int32_t percent) {
	if (percent == 0)
		return (int16_t)base;

	int32_t result = (int32_t)lroundf((float)base * (float)percent / 100.0f);
	if (result == 0 && base != 0)
		result = (base < 0) ? -1 : 1;

	return (int16_t)result;
}

// TRNG's InitFrogVSpeed (1.3.0.7 0x1004c331): the frog jump's {start, gravity,
// terminal} vertical speeds, scaled by the HIGH byte of the record's Speed.
static void NGProfileFrogJump(int32_t vertical_percent, int16_t *v_speed, int16_t *v_accel, int16_t *v_max) {
	*v_speed = NGProfileScale(-0x5a, vertical_percent);
	*v_accel = NGProfileScale(5, vertical_percent);
	*v_max = NGProfileScale(0x40, vertical_percent);
}

// True when TRNG would arm this record on the profile mover rather than the
// simple one. Transcribed from 0x1009a17d..0x1009a1ef.
bool NGItemMovementNeedsProfileMover(uint16_t flags, uint16_t direction) {
	uint16_t direction_low = direction & 0xff;

	if (direction_low >= DIR_FORWARD)
		return true;
	if (flags & FMOV_MASK_SPEED)
		return true;
	if ((direction_low == DIR_UP || direction_low == DIR_DOWN) && (flags & FMOV_MASK_GRAVITY))
		return true;

	return false;
}

// What the profile mover moves: TRNG's StrPosAndFacing. An item and a static
// (log 1142) run the same arming, step and loop on it; the caller copies the
// position in and out (Paolone's AZ_MOVE_MOVEABLE / AZ_MOVE_STATIC cases). The
// room is where GetFloor starts: an item's current room, a static's own.
struct NGProfilePos {
	int32_t x = 0, y = 0, z = 0;
	int16_t y_rot = 0;
	int16_t room = 0;
};

// Arms the profile mover on one position. Returns false when the record cannot
// run (a direction no TRNG case covers, a role unset), leaving the caller to
// report it - the alternative, moving with the wrong physics, is worse.
static bool NGArmProfileMovement(NG_PROFILE_MOVE &m, const NGProfilePos &pos, const NG_MOVE_ITEM *record, uint16_t param_id) {

	uint16_t direction_low = (uint16_t)(record->direction & 0xff);
	int32_t horizontal_percent = record->speed & 0xff;
	int32_t vertical_percent = (record->speed >> 8) & 0xff;

	// The heading. 0x1009a630.. - note TRNG's own axis convention here, which is
	// the one the simple mover in this file already uses: EAST is angle 0 and
	// NORTH is 0xC000.
	int16_t angle = 0;
	switch (direction_low) {
		case DIR_NORTH: angle = (int16_t)0xC000; break;
		case DIR_EAST:  angle = 0; break;
		case DIR_SOUTH: angle = (int16_t)0x4000; break;
		case DIR_WEST:  angle = (int16_t)0x8000; break;
		case DIR_UP:
			// The vertical directions carry their sense in the SIGN of the
			// horizontal speed, not in an angle (0x1009a65c).
			horizontal_percent = -horizontal_percent;
			break;
		case DIR_DOWN:
			break;
		case DIR_FORWARD:
		case DIR_TURNING_LEFT_90:
		case DIR_TURNING_LEFT_45:
		case DIR_LU_TURNING_180:
		case DIR_TURNING_RIGHT_45:
		case DIR_TURNING_RIGHT_90:
		case DIR_RU_TURNING_180:
			// Relative to the item's own facing, re-read every frame while it
			// turns (0x1009a670, and 0x1004c00b in the step).
			angle = pos.y_rot;
			break;
		case DIR_LARA_FACING:
			// Lara's facing at the moment the move starts (0x1009a67d); the
			// step keeps this heading, it does not follow her afterwards.
			if (!lara_item)
				return false;
			angle = lara_item->pos.y_rot;
			break;
		case DIR_HEAD_FOR_LARA:
			// Toward where Lara stands now (0x1009a764): the exe's mGetAngle
			// from the item to her, plus the quarter turn that makes it a
			// heading. Also fixed at arming. No installed game uses it.
			if (!lara_item)
				return false;
			angle = (int16_t)(mGetAngle(pos.x, pos.z, lara_item->pos.x_pos, lara_item->pos.z_pos) + 0x4000);
			break;
		case DIR_LEADING_ACTOR_FACING:
		case DIR_DIRECTION_LARA_LEADING_ACTOR:
		case DIR_HEAD_FOR_LEADING_ACTOR:
		case DIR_HEAD_FOR_EXTRA_ACTOR: {
			// The cutscene actors of NG action 87 (log 1138; 0x1009a68d /
			// 0x1009a6db / 0x1009a799 / 0x1009a819): 0x1a the leading actor's
			// facing, 0x1b the way from Lara to the leading actor, 0x1d / 0x1e
			// toward the leading / extra actor from the item. All fixed at
			// arming, like Lara's. With the role unset TRNG logs its error and
			// drops the record (ActionType = 0), so the item does not move.
			// Peak Pyramid level 1 uses 0x1e (records 15 - 17); the other three
			// have no installed customer.
			const bool extra = (direction_low == DIR_HEAD_FOR_EXTRA_ACTOR);
			int16_t actor_number = NGCutsceneActorItem(extra ? 1 : 0);
			ITEM_INFO *actor = (actor_number != NO_ITEM) ? T4PlusGetItemInfoForID(actor_number) : nullptr;
			if (!actor) {
				NGLog(NG_LOG_TYPE_ERROR, extra ? "ERROR: index of Extra Actor is not valid (-1)"
				                               : "ERROR: index of Leading Actor is not valid (-1)");
				return false;
			}
			if (direction_low == DIR_LEADING_ACTOR_FACING) {
				angle = actor->pos.y_rot;
			} else if (direction_low == DIR_DIRECTION_LARA_LEADING_ACTOR) {
				if (!lara_item)
					return false;
				angle = (int16_t)(mGetAngle(lara_item->pos.x_pos, lara_item->pos.z_pos, actor->pos.x_pos, actor->pos.z_pos) + 0x4000);
			} else {
				angle = (int16_t)(mGetAngle(pos.x, pos.z, actor->pos.x_pos, actor->pos.z_pos) + 0x4000);
			}
			break;
		}
		default:
			// 0x04 - 0x0f and above 0x1e (with a speed profile): TRNG's switch
			// sets no heading at all (0x1009a618 / byte 0x0c -> 0x1009a896), so
			// its local is whatever the stack held - an error, not copied. No
			// record in an installed game has one.
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
			      "PARAM_MOVE_ITEM: direction %#06x is not implemented by the profile mover", record->direction);
			return false;
	}

	if (record->direction & DIR_INVERT_DIRECTION)
		angle = (int16_t)(angle + (int16_t)0x8000);

	// The turning directions (0x1009a8de..0x1009a99f). The record's NINTH field
	// is the yaw applied per frame; when it is left at IGNORE the parser has
	// already turned it into 0, and each direction supplies its own default.
	uint16_t turn_total = 0;
	int16_t turn_step = 0;
	if (direction_low >= DIR_TURNING_LEFT_90 && direction_low <= DIR_RU_TURNING_180) {
		int16_t rate = record->turn_speed;
		switch (direction_low) {
			case DIR_TURNING_LEFT_90:  if (!rate) rate = 0x200; turn_total = 0x4000; turn_step = (int16_t)-rate; break;
			case DIR_TURNING_LEFT_45:  if (!rate) rate = 0x100; turn_total = 0x2000; turn_step = (int16_t)-rate; break;
			case DIR_LU_TURNING_180:   if (!rate) rate = 0x400; turn_total = 0x8000; turn_step = (int16_t)-rate; break;
			case DIR_TURNING_RIGHT_45: if (!rate) rate = 0x100; turn_total = 0x2000; turn_step = rate; break;
			case DIR_TURNING_RIGHT_90: if (!rate) rate = 0x200; turn_total = 0x4000; turn_step = rate; break;
			case DIR_RU_TURNING_180:   if (!rate) rate = 0x400; turn_total = 0x8000; turn_step = rate; break;
			default: break;
		}
	}

	// The GRAVITY profile: {initial fall speed, gravity per frame, terminal
	// speed}, each scaled by the HIGH byte of Speed (0x1009a9b6..0x1009abcf).
	int16_t v_speed = 0, v_accel = 0, v_max = 0;
	switch (record->flags & FMOV_MASK_GRAVITY) {
		case 0:
			break;
		case FMOV_LEAF_GRAVITY:
			v_speed = 0;
			v_accel = 1;
			v_max = NGProfileScale(8, vertical_percent);
			break;
		case FMOV_APPLE_GRAVITY:
			v_speed = 5;
			v_accel = NGProfileScale(8, vertical_percent);
			v_max = NGProfileScale(0xb4, vertical_percent);
			break;
		case FMOV_MAN_GRAVITY:
			v_speed = NGProfileScale(0xa, vertical_percent);
			v_accel = NGProfileScale(0xc, vertical_percent);
			v_max = NGProfileScale(0xc8, vertical_percent);
			break;
		// The other four (log 1141), read in DLL 1.3.0.7 (TRBiohazard's,
		// 0x1009aa49 / 0x1009ab5f / 0x1009ab97 / 0x1009ab13) and the same in
		// Paolone's source. No installed record uses any of them.
		case FMOV_FROG_JUMP_GRAVITY:
			// InitFrogVSpeed (0x1004c331): a hop, up at 90 and falling back.
			// CORRECTED (log 1141, docs/deliberate-deviations.md): TRNG calls it
			// and then overwrites the slot with the switch's locals, which this
			// case left at 0 (0x1009acf6..0x1009ad0c) - so in the original the
			// first leg does not hop at all, only a loop's later legs do.
			NGProfileFrogJump(vertical_percent, &v_speed, &v_accel, &v_max);
			break;
		case FMOV_EXPLOSION_GRAVITY:
			// Thrown up at 200 (not scaled), then falling.
			v_speed = -200;
			v_accel = NGProfileScale(0x14, vertical_percent);
			v_max = NGProfileScale(0x40, vertical_percent);
			break;
		case FMOV_APOLLO_GRAVITY:
			// Rising ever faster, a rocket.
			v_speed = 0;
			v_accel = NGProfileScale(-5, vertical_percent);
			v_max = NGProfileScale(-0xb4, vertical_percent);
			break;
		case FMOV_ANVIL_GRAVITY:
			v_speed = NGProfileScale(0xf, vertical_percent);
			v_accel = NGProfileScale(0xf, vertical_percent);
			v_max = NGProfileScale(0xf0, vertical_percent);
			break;
		default:
			// 0x800 - 0xf00 name no profile: TRNG's switch has no case for them
			// and leaves the three at 0 (0x1009aa44), so the move has no gravity.
			NGLog(NG_LOG_TYPE_ERROR,
			      "PARAM_MOVE_ITEM: gravity %#06x is no TRNG profile - moved without gravity, as TRNG does",
			      record->flags & FMOV_MASK_GRAVITY);
			break;
	}

	// The SPEED profile, scaled by the LOW byte of Speed (0x1009abe5..).
	int16_t h_speed = (int16_t)horizontal_percent;
	int16_t h_accel = 0;
	int16_t h_max = (int16_t)horizontal_percent;
	switch (record->flags & FMOV_MASK_SPEED) {
		case 0:
			break;
		case FMOV_EXPLOSION_SPEED:
			h_speed = NGProfileScale(0x12c, horizontal_percent);
			h_accel = NGProfileScale(-0xa, horizontal_percent);
			h_max = NGProfileScale(0x50, horizontal_percent);
			break;
		case FMOV_MAGNET_SPEED:
			h_speed = 0;
			h_accel = NGProfileScale(3, horizontal_percent);
			h_max = NGProfileScale(0xc8, horizontal_percent);
			break;
		case FMOV_CAR_SPEED:
			h_speed = 0;
			h_accel = NGProfileScale(1, horizontal_percent);
			h_max = NGProfileScale(0x50, horizontal_percent);
			break;
		default:
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
			      "PARAM_MOVE_ITEM: speed profile %#06x is not implemented", record->flags & FMOV_MASK_SPEED);
			return false;
	}

	m.active = true;
	m.param_id = param_id;
	m.direction = record->direction;
	m.flags = record->flags;
	m.distance = record->distance;
	m.moving_sound = record->moving_sound;
	m.final_sound = record->final_sound;
	m.arm_room = pos.room;
	m.angle = angle;
	m.travelled = 0;
	m.v_speed = v_speed;
	m.v_accel = v_accel;
	m.v_max = v_max;
	m.h_speed = h_speed;
	m.h_accel = h_accel;
	m.h_max = h_max;
	m.turn_total = turn_total;
	m.turn_step = turn_step;
	m.turn_done = 0;

	return true;
}

// One frame of the profile mover. Returns true once the move is over.
//
// The integrator is 0x1004be51 and the completion test 0x10051f79; `landed` is
// that function's return value, which is what FMOV_WAIT_STAND_ON_FLOOR waits
// for. Without that flag the move ends purely on distance, so a falling item
// simply stops in mid-air when its authored distance runs out.
static bool NGStepProfileMovement(NGProfilePos &pos, NG_PROFILE_MOVE &m) {
	bool landed = false;

	// The turn (0x1004be7c). It is applied to the item's facing, and the
	// relative directions then take their heading from that facing below, so
	// the item curves.
	if (m.turn_step != 0 && m.turn_done != m.turn_total) {
		int32_t step = abs((int32_t)m.turn_step);
		if ((int32_t)m.turn_done + step > (int32_t)m.turn_total)
			step = (int32_t)m.turn_total - (int32_t)m.turn_done;
		if (m.turn_step < 0)
			step = -step;
		m.turn_done = (uint16_t)(m.turn_done + abs(step));
		pos.y_rot = (int16_t)(pos.y_rot + (int16_t)step);
	}

	int32_t speed = m.h_speed;
	int32_t travelled = m.travelled;
	int32_t total = m.distance;
	uint16_t direction_low = (uint16_t)(m.direction & 0xff);

	int32_t dx = 0, dz = 0;

	if (direction_low == DIR_UP || direction_low == DIR_DOWN) {
		// A vertical move spends its distance budget on Y (0x1004bf52).
		// NOT reproduced (log 1137, open list): when this frame's step lands
		// EXACTLY on the distance, TRNG skips the Y step (`je 0x1004bfbb`,
		// Paolone's `if (DistanzaFatta != DistanzaFinale)`), so a move of
		// k * speed ends one step short. No installed record is affected.
		travelled += abs(speed);
		if (travelled != total && travelled > total) {
			int32_t rest = abs(total - (int32_t)m.travelled);
			speed = (speed > 0) ? rest : -rest;
			travelled = total;
		}
		pos.y += speed;
	} else {
		// NOT reproduced (log 1137, open list): once travelled EQUALS the
		// distance TRNG neither adds nor clamps (`je 0x1004c002`), so the
		// speed is never zeroed and a WAIT_STAND_ON_FLOOR move slides on at
		// full speed until it lands. Here it stops sideways.
		travelled += speed;
		if (travelled > total) {
			speed = total - (int32_t)m.travelled;
			travelled = total;
			m.h_accel = 0;
			m.h_speed = 0;
		}

		// A relative direction re-reads the item's facing every frame; an
		// absolute one keeps the heading it was armed with (0x1004c002).
		int16_t angle = m.angle;
		if (direction_low >= DIR_FORWARD && direction_low <= DIR_RU_TURNING_180)
			angle = pos.y_rot;

		// TRNG's own step, 0x1005731f (log 1137): truncated toward zero. The
		// `speed * phd_sin >> W2V_SHIFT` used before rounded a negative step
		// down - TRBiohazard's grenade gun landed 6 units off Windows's spot.
		if (speed != 0) {
			NGCircularOffset((uint16_t)angle, speed, &dx, &dz);
			pos.x += dx;
			pos.z += dz;
		}
	}

	// The vertical velocity runs independently of the distance budget - for
	// up / down too (0x1004bfbb jumps to 0x1004c073; log 1137). Until 1137 it
	// was added in the horizontal branch only, so a gravity profile on
	// DIR_UP / DIR_DOWN - the very case that picks this mover - did nothing.
	pos.y += m.v_speed;

	if (!(m.flags & FMOV_IGNORE_FLOOR_COLLISION)) {
		int16_t probe_room = pos.room;
		FLOOR_INFO *floor = GetFloor(pos.x, pos.y, pos.z, &probe_room);
		int32_t height = GetHeight(floor, pos.x, pos.y, pos.z);

		if (height == NO_HEIGHT) {
			// It has travelled into a wall: take the horizontal step back and
			// end the move where it stood (0x1004c0e9).
			pos.x -= dx;
			pos.z -= dz;
			travelled = total;
			m.h_speed = 0;
			m.h_accel = 0;
			landed = true;
		} else {
			if (pos.y >= height) {
				pos.y = height;
				landed = true;
				m.v_speed = 0;
			}

			// Gravity. The DLL runs the same clamp twice, once for an item
			// that is still falling towards its floor and once for one that is
			// rising or at rest, so a NEGATIVE gravity (something drifting up)
			// clamps against its terminal speed the same way.
			bool accelerate = (m.v_speed > 0 && pos.y < height) ||
			                  (m.v_speed <= 0);
			if (accelerate) {
				m.v_speed = (int16_t)(m.v_speed + m.v_accel);
				if (m.v_accel > 0) {
					if (m.v_speed > m.v_max)
						m.v_speed = m.v_max;
				} else if (m.v_speed < m.v_max) {
					m.v_speed = m.v_max;
				}
			}
		}
	}

	m.travelled = (uint16_t)travelled;

	// The horizontal ramp (0x1004c248).
	if (m.h_speed != m.h_max && travelled < total) {
		m.h_speed = (int16_t)(m.h_speed + m.h_accel);
		if (m.h_accel > 0) {
			if (m.h_speed > m.h_max)
				m.h_speed = m.h_max;
		} else if (m.h_speed < m.h_max) {
			m.h_speed = m.h_max;
		}
	}

	// 0x10051f79: distance alone finishes the move, unless the record asked to
	// wait for the floor.
	bool finished = travelled >= total;
	if ((m.flags & FMOV_WAIT_STAND_ON_FLOOR) && !landed)
		finished = false;

	return finished;
}

// FMOV_INFINITE_LOOP on the profile mover (log 1141): at the end of each leg
// TRNG calls GestioneLoopMoveItem (1.3.0.7 0x1004c3b9, from the tick at
// 0x100521f8; Paolone's source ~15880) instead of ending the move, and the leg
// starts again from where the item stands. No installed record loops on this
// mover. Returns false when the move has to end instead (an actor role unset).
//
// Four things are CORRECTED here, each an error of the original that nobody
// would want (docs/deliberate-deviations.md, log 1141):
//   * TRNG turns a heading round by 0x7fff, not 0x8000, so a back-and-forth
//     path swings 2 units further round on every return trip - here 0x8000;
//   * on DIR_UP / DIR_DOWN it reverses only the gravity speed, not the travel,
//     so the item never comes back (a rise goes on rising every leg) - here the
//     travel speed reverses too;
//   * it re-arms the frog jump on `flags & 0x100`, which also catches EXPLOSION,
//     APOLLO and ANVIL (0x300 / 0x500 / 0x700) and hops them like a frog -
//     here the frog jump alone.
//   (The fourth, the frog's first leg, is at the arming.)
static bool NGLoopProfileMovement(NGProfilePos &pos, NG_PROFILE_MOVE &m) {
	const uint16_t direction_low = (uint16_t)(m.direction & 0xff);

	// Every leg: travel from zero, and keep the speed reached (0x1004c3bf..).
	m.travelled = 0;
	m.h_accel = 0;
	m.h_max = m.h_speed;

	switch (direction_low) {
		case DIR_UP:
		case DIR_DOWN:
			// TRNG: the vertical speed reversed and held (0x1004c41a).
			m.v_speed = (int16_t)-m.v_speed;
			m.v_accel = 0;
			m.v_max = m.v_speed;
			// The correction: the travel, which carries the direction here.
			m.h_speed = (int16_t)-m.h_speed;
			m.h_max = m.h_speed;
			break;
		case DIR_FORWARD:
			// The item turns round and goes back (0x1004c446).
			pos.y_rot = (int16_t)(pos.y_rot + (int16_t)0x8000);
			m.angle = (int16_t)(m.angle + (int16_t)0x8000);
			break;
		case DIR_NORTH:
		case DIR_EAST:
		case DIR_SOUTH:
		case DIR_WEST:
		case DIR_LARA_FACING:
		case DIR_LEADING_ACTOR_FACING:
		case DIR_DIRECTION_LARA_LEADING_ACTOR:
			// Back along the heading it was armed with (0x1004c46f / 0x1004c494).
			m.angle = (int16_t)(m.angle + (int16_t)0x8000);
			break;
		case DIR_TURNING_LEFT_90:
		case DIR_TURNING_LEFT_45:
		case DIR_LU_TURNING_180:
		case DIR_TURNING_RIGHT_45:
		case DIR_TURNING_RIGHT_90:
		case DIR_RU_TURNING_180:
			// The same turn again (0x1004c486): four quarter turns close a circle.
			m.turn_done = 0;
			break;
		case DIR_HEAD_FOR_LARA:
		case DIR_HEAD_FOR_LEADING_ACTOR:
		case DIR_HEAD_FOR_EXTRA_ACTOR: {
			// Toward the target again, from where the item now stands
			// (0x1004c4ac..0x1004c5c9) - it follows the target, it does not
			// come back.
			ITEM_INFO *target = nullptr;
			if (direction_low == DIR_HEAD_FOR_LARA) {
				target = lara_item;
			} else {
				const bool extra = (direction_low == DIR_HEAD_FOR_EXTRA_ACTOR);
				int16_t actor_number = NGCutsceneActorItem(extra ? 1 : 0);
				if (actor_number != NO_ITEM)
					target = T4PlusGetItemInfoForID(actor_number);
				if (!target) {
					// The DLL's own strings (0x1015f9c4 / 0x1015f9f8); it ends the move.
					NGLog(NG_LOG_TYPE_ERROR, extra ? "ERROR: Index of Extra Actor it has not been set"
					                               : "ERROR: Index of Leading Actor it has not been set");
					return false;
				}
			}
			if (!target)
				return false;
			int16_t angle = (int16_t)(mGetAngle(pos.x, pos.z, target->pos.x_pos, target->pos.z_pos) + 0x4000);
			if (m.direction & DIR_INVERT_DIRECTION)
				angle = (int16_t)(angle + (int16_t)0x8000);
			m.angle = angle;
			if (T4P_GETENV("T4P_DEBUG_MOVEITEM")) {
				fprintf(stderr, "MOVEITEM profile-loop target at (%d,%d,%d) - heading %d\n",
				        target->pos.x_pos, target->pos.y_pos, target->pos.z_pos, angle);
				fflush(stderr);
			}
			break;
		}
		default:
			// 0x04 - 0x0f: nothing (the DLL's table sends them past the switch).
			break;
	}

	// The frog hops again on every leg (0x1004c5cd).
	if ((m.flags & FMOV_MASK_GRAVITY) == FMOV_FROG_JUMP_GRAVITY) {
		int32_t vertical_percent = 0;
		if (m.param_id < MAX_NG_MOVE_ITEMS && current_move_items[m.param_id].defined)
			vertical_percent = (current_move_items[m.param_id].speed >> 8) & 0xff;
		NGProfileFrogJump(vertical_percent, &m.v_speed, &m.v_accel, &m.v_max);
	}

	return true;
}


static NGProfilePos NGProfilePosOfItem(const ITEM_INFO *item) {
	NGProfilePos p;
	p.x = item->pos.x_pos;
	p.y = item->pos.y_pos;
	p.z = item->pos.z_pos;
	p.y_rot = item->pos.y_rot;
	p.room = item->room_number;
	return p;
}

static void NGProfilePosToItem(const NGProfilePos &p, ITEM_INFO *item) {
	item->pos.x_pos = p.x;
	item->pos.y_pos = p.y;
	item->pos.z_pos = p.z;
	item->pos.y_rot = p.y_rot;
}

// Is this move already running on the thing? (log 1143)
//
// TRNG's scan (StartMoveItem 0x1009a324..0x1009a3a5; Paolone's CreaMoveItem):
// a record of the same type for the same thing, in the same room, whose +0x0c
// equals the new record's DIRECTION word. A profile record keeps its
// PARAM_MOVE_ITEM id there, so against one of those the test compares an id
// with a direction, and the same move fired again almost always runs a second
// time on top of the first (Peak Pyramid level 1: record 17, Lara's 512-unit
// walk, is fired again by Organizer 13 sixty frames into it). CORRECTED by the
// port's ruling (docs/deliberate-deviations.md): the same PARAM_MOVE_ITEM id
// refuses it. The room is left out for the same reason - it is the room the
// running record was ARMED in, so for an item that has since left it TRNG's
// test can never match.
//
// Against a SIMPLE record, whose +0x0c IS a direction word, TRNG's test works
// as written and is kept: a profile move is refused while a PARAM_MOVE_ITEM
// move of the simple mover runs the same way on the thing - compared as the
// simple arming compares it (the lane's angle, or the sign of a vertical one;
// NGLaneRefusesArm), so "north, inverted" and "south" count as one. The
// reverse needs nothing: TRNG compares a running profile record's id with a
// new simple move's direction, which is the error again, and the simple
// arming here never looks at the profile moves.
static bool NGLaneRefusesArm(NGMoveArmRule rule, int16_t lane_angle, int16_t angle);
static bool NGVerticalLaneSameDirection(int32_t lane_speed, int32_t speed);

static bool NGProfileMoveRefused(const NG_MOVEMENT_INFO &m, const NG_MOVE_ITEM *record, uint16_t param_id,
                                 bool is_static, const char **why) {
	for (const NG_PROFILE_MOVE &p : m.profile) {
		if (p.active && p.param_id == param_id) {
			*why = "the same move is already running";
			return true;
		}
	}

	const uint16_t direction_low = (uint16_t)(record->direction & 0xff);
	const bool inverted = (record->direction & DIR_INVERT_DIRECTION) != 0;
	int16_t angle = 0;
	switch (direction_low) {
		case DIR_NORTH: angle = (int16_t)0xC000; break;
		case DIR_EAST:  angle = 0; break;
		case DIR_SOUTH: angle = (int16_t)0x4000; break;
		case DIR_WEST:  angle = (int16_t)0x8000; break;
		case DIR_UP:
		case DIR_DOWN: {
			int32_t sign = (direction_low == DIR_UP) ? -1 : 1;
			if (inverted)
				sign = -sign;
			// An item's lane 0 also carries the click moves (actions 30-35,
			// TRNG's type 13); its second vertical lane only PARAM_MOVE_ITEM
			// ones. Every lane of a static is flipeffect 166's.
			const bool lane0_param = is_static || m.vertical_param_move;
			if (m.move_vertical_remaining_units && lane0_param && NGVerticalLaneSameDirection(m.vertical_movement_speed, sign)) {
				*why = "a simple move runs the same way";
				return true;
			}
			if (m.move_vertical2_remaining_units && NGVerticalLaneSameDirection(m.vertical2_movement_speed, sign)) {
				*why = "a simple move runs the same way";
				return true;
			}
			return false;
		}
		default:
			return false;   // no simple record has a relative direction
	}
	if (inverted)
		angle = (int16_t)(angle + (int16_t)0x8000);
	const bool lane0_param = is_static || m.lane0_param_move;
	const bool lane1_param = is_static || m.lane1_param_move;
	if ((m.move_horizontal_remaining_units && lane0_param &&
	     NGLaneRefusesArm(NG_MOVE_ARM_SAME_DIRECTION, m.move_horizontal_angle, angle)) ||
	    (m.move_horizontal2_remaining_units && lane1_param &&
	     NGLaneRefusesArm(NG_MOVE_ARM_SAME_DIRECTION, m.move_horizontal2_angle, angle))) {
		*why = "a simple move runs the same way";
		return true;
	}
	return false;
}

// The first free profile slot, or -1 with the line that says so.
static int32_t NGFreeProfileSlot(const NG_MOVEMENT_INFO &m, const char *what, uint32_t index, uint16_t param_id) {
	for (int32_t k = 0; k < NG_PROFILE_MOVES_PER_OBJECT; k++) {
		if (!m.profile[k].active)
			return k;
	}
	NGLog(NG_LOG_TYPE_ERROR, "PARAM_MOVE_ITEM %d: %s %u already runs %d profile moves - this one is dropped",
	      (int32_t)param_id, what, index, NG_PROFILE_MOVES_PER_OBJECT);
	return -1;
}

// Arms the profile mover for one item (flipeffect 167). False when nothing was
// armed: refused, no slot, or a record the mover cannot run (logged there).
bool NGStartItemProfileMovement(uint32_t item_num, const NG_MOVE_ITEM *record, uint16_t param_id) {
	if (!ng_items_extradata || item_num >= (uint32_t)ITEM_COUNT || !record)
		return false;
	ITEM_INFO *item = T4PlusGetItemInfoForID((int32_t)item_num);
	if (!item)
		return false;
	NG_MOVEMENT_INFO &m = ng_items_extradata[item_num].movement_info;
	const char *why = "";
	if (NGProfileMoveRefused(m, record, param_id, false, &why)) {
		if (NGDebugTraceItemListed((int32_t)item_num)) {
			fprintf(stderr, "MOVEITEM arm-refused   gc=%u item=%d PARAM_MOVE_ITEM %d: %s\n",
			        (uint32_t)GlobalCounter, (int32_t)item_num, (int32_t)param_id, why);
			fflush(stderr);
		}
		return false;
	}
	const int32_t slot = NGFreeProfileSlot(m, "item", item_num, param_id);
	if (slot < 0)
		return false;
	if (!NGArmProfileMovement(m.profile[slot], NGProfilePosOfItem(item), record, param_id))
		return false;
	NGDebugTraceItemProfile("arm-profile", (int32_t)item_num, slot);
	return true;
}

static bool NGStepItemProfileMovement(ITEM_INFO *item, NG_PROFILE_MOVE &m) {
	NGProfilePos p = NGProfilePosOfItem(item);
	const bool over = NGStepProfileMovement(p, m);
	NGProfilePosToItem(p, item);
	return over;
}

static bool NGLoopItemProfileMovement(uint32_t item_num, int32_t slot, ITEM_INFO *item, NG_PROFILE_MOVE &m) {
	NGProfilePos p = NGProfilePosOfItem(item);
	const bool goes_on = NGLoopProfileMovement(p, m);
	NGProfilePosToItem(p, item);
	if (goes_on)
		NGDebugTraceItemProfile("profile-loop", (int32_t)item_num, slot);
	return goes_on;
}

// The profile mover on a STATIC (flipeffect 166; log 1142). TRNG runs a static's
// record on the same mover when it asks for a profile or a relative direction
// (Paolone's CreaMoveItem ~trng_flipeffects.cpp 612 with TestStatic, the
// AZ_MOVE_STATIC case ~Tomb_NextGeneration.cpp 18961; 1.3.0.7's static tick
// 0x100516f0..0x10051c1d). The static starts from its own position and facing
// (its "forward" is its y_rot); GetFloor starts in its own room, which never
// changes; the mesh's x, y, z and y_rot are written back every frame.
static void NGTraceStaticProfile(const char *what, uint32_t static_num, const NGProfilePos &p, const NG_PROFILE_MOVE &m,
                                 int32_t slot) {
	if (!T4P_GETENV("T4P_DEBUG_STATIC_MOVE"))
		return;
	char slot_text[16] = "";
	if (slot > 0)
		snprintf(slot_text, sizeof(slot_text), " slot=%d", slot);
	fprintf(stderr, "STATICMOVE: %-13s gc=%u static=%u pos=(%d,%d,%d) room=%d yrot=%d | PROFILE id=%u dir=%#06x flags=%#06x "
	        "angle=%d travelled=%u/%u | v=%d+%d<=%d | h=%d+%d<=%d | turn=%u/%u step=%d%s\n",
	        what, (uint32_t)GlobalCounter, static_num, p.x, p.y, p.z, (int32_t)p.room, (int32_t)p.y_rot,
	        (uint32_t)m.param_id, m.direction, m.flags, (int32_t)m.angle,
	        (uint32_t)m.travelled, (uint32_t)m.distance, m.v_speed, m.v_accel,
	        m.v_max, m.h_speed, m.h_accel, m.h_max, (uint32_t)m.turn_done,
	        (uint32_t)m.turn_total, (int32_t)m.turn_step, slot_text);
	fflush(stderr);
}

static NGProfilePos NGProfilePosOfStatic(const MESH_INFO *mesh, int32_t room_number) {
	NGProfilePos p;
	p.x = mesh->x;
	p.y = mesh->y;
	p.z = mesh->z;
	p.y_rot = mesh->y_rot;
	p.room = (int16_t)room_number;
	return p;
}

static void NGProfilePosToStatic(const NGProfilePos &p, MESH_INFO *mesh) {
	mesh->x = p.x;
	mesh->y = p.y;
	mesh->z = p.z;
	mesh->y_rot = p.y_rot;
}

// Arms the profile mover for one static (flipeffect 166), under the item's rules.
bool NGStartStaticProfileMovement(uint32_t static_num, const NG_MOVE_ITEM *record, uint16_t param_id) {
	if (!ng_statics_movement_info || static_num >= NG_STATIC_ID_TABLE_SIZE || !record)
		return false;
	int32_t room_number = -1;
	MESH_INFO *mesh = NGResolveStaticMesh(static_num, &room_number);
	if (!mesh)
		return false;
	NG_MOVEMENT_INFO &m = ng_statics_movement_info[static_num];
	const char *why = "";
	if (NGProfileMoveRefused(m, record, param_id, true, &why)) {
		if (T4P_GETENV("T4P_DEBUG_STATIC_MOVE")) {
			fprintf(stderr, "STATICMOVE: arm-refused   gc=%u static=%u PARAM_MOVE_ITEM %d: %s\n",
			        (uint32_t)GlobalCounter, static_num, (int32_t)param_id, why);
			fflush(stderr);
		}
		return false;
	}
	const int32_t slot = NGFreeProfileSlot(m, "static", static_num, param_id);
	if (slot < 0)
		return false;
	if (!NGArmProfileMovement(m.profile[slot], NGProfilePosOfStatic(mesh, room_number), record, param_id))
		return false;
	// TRNG marks a static it starts moving (`OCB |= OCBS_SALVARE`, 2), as the
	// simple mover here does (NGArmStaticHorizontalMove).
	mesh->Flags |= 2;
	NGTraceStaticProfile("arm-profile", static_num, NGProfilePosOfStatic(mesh, room_number), m.profile[slot], slot);
	return true;
}

// One frame of a static's profile move, in TRNG's order for statics: the step,
// the moving sound and the "when moving" triggers, then the end test - the final
// sound, and either the end trigger or a loop's turn. The sounds and the three
// trigger flags are the move's own record's, as TRNG reads them by its id.
static void NGStepStaticProfileMovement(uint32_t static_num, MESH_INFO *mesh, int32_t room_number, NG_PROFILE_MOVE &m,
                                        int32_t slot) {
	NGProfilePos p = NGProfilePosOfStatic(mesh, room_number);
	const bool leg_over = NGStepProfileMovement(p, m);
	NGProfilePosToStatic(p, mesh);

	PHD_3DPOS sound_pos = {};
	sound_pos.x_pos = mesh->x;
	sound_pos.y_pos = mesh->y;
	sound_pos.z_pos = mesh->z;
	if (m.moving_sound != -1)
		SoundEffect(m.moving_sound, &sound_pos, 0);
	if (m.flags & FMOV_TRIGGERS_ALL)
		TestTriggersAtXYZ(mesh->x, mesh->y, mesh->z, room_number, false, 0);
	if (m.flags & FMOV_HEAVY_ALL)
		TestTriggersAtXYZ(mesh->x, mesh->y, mesh->z, room_number, true, 0);

	if (!leg_over) {
		NGTraceStaticProfile("profile-step", static_num, p, m, slot);
		return;
	}
	if (m.final_sound != -1)
		SoundEffect(m.final_sound, &sound_pos, 0);
	if (m.flags & FMOV_INFINITE_LOOP) {
		const bool goes_on = NGLoopProfileMovement(p, m);
		mesh->y_rot = p.y_rot;   // the tick writes back the facing only (0x10051c19)
		if (!goes_on)
			m.active = false;
		NGTraceStaticProfile(goes_on ? "profile-loop" : "profile-stop", static_num, p, m, slot);
		return;
	}
	NGTraceStaticProfile("profile-stop", static_num, p, m, slot);
	m.active = false;
	if (m.flags & FMOV_HEAVY_AT_END)
		TestTriggersAtXYZ(mesh->x, mesh->y, mesh->z, room_number, true, 0);
}

// Arm an axis-aligned horizontal move the way TRNG's click-move creator does
// (0x1003f533): refuse only when THIS item already has a move in flight on the
// SAME axis (0x1003f5c2: existing record's axis mask & new mask), otherwise
// take a free lane. Angle 0/0x8000 is the Z axis, 0x4000/0xC000 the X axis.
// Returns false when nothing was armed, so the caller skips its per-item
// sound/trigger bookkeeping exactly as it did behind the old
// "remaining units != 0" guard.
void NGResetItemMovementLanes(int32_t item_num) {
	if (ng_items_extradata && item_num >= 0 && item_num < ITEM_COUNT)
		NGResetMovementInfo(&ng_items_extradata[item_num].movement_info);
}

// Zero the lanes only - sounds and trigger flags stay, the entries that
// follow rewrite them.
void NGClearItemMovementLanes(uint32_t item_num) {
	if (!ng_items_extradata || item_num >= ITEM_COUNT)
		return;
	NG_MOVEMENT_INFO &m = ng_items_extradata[item_num].movement_info;
	m.move_horizontal_remaining_units = 0;
	m.move_horizontal_repeat_units = 0;
	m.move_horizontal2_remaining_units = 0;
	m.move_horizontal2_repeat_units = 0;
	m.move_vertical_remaining_units = 0;
	m.move_vertical_repeat_units = 0;
	m.move_vertical2_remaining_units = 0;
	m.move_vertical2_repeat_units = 0;
	// The lanes' origin tags go with them: the 0x8445 reader relies on a
	// lane-1 flag surviving only from THIS chunk's lane-0 entry (log 658).
	m.lane0_param_move = false;
	m.lane1_param_move = false;
	m.vertical_param_move = false;
}

bool NGItemHasContinuousHorizontalMove(uint32_t item_num) {
	if (!ng_items_extradata || item_num >= ITEM_COUNT)
		return false;
	const NG_MOVEMENT_INFO &m = ng_items_extradata[item_num].movement_info;
	return m.move_horizontal_repeat_units != 0 || m.move_horizontal2_repeat_units != 0;
}

// The two "already moving" rules TRNG applies before adding a record. The
// click-move creator (actions 30-35, 0x1003f533) refuses a new record when an
// existing one for the same item overlaps its AXIS MASK. The PARAM_MOVE_ITEM
// starter (flipeffects 166/167, StartMoveItem 0x1009a173, loop at
// 0x1009a324..0x1009a3a5) refuses only a record of the same type for the same
// thing with the SAME DIRECTION WORD (record +0x0c against the param's
// direction) - so an opposite-direction move on the same axis is ADDED and the
// two run concurrently. Coyote Creek 2's theatre bottle is exactly that: two
// PARAM_MOVE_ITEM records (west 6 sectors, east 6 sectors) fired alternately
// by a rolling ball that visits its two heavy triggers ~190 frames apart,
// while each leg takes 192 frames. Under the axis rule the return leg was
// refused every time and the bottle walked off the stage 6 sectors per cycle.
static bool NGLaneRefusesArm(NGMoveArmRule rule, int16_t lane_angle, int16_t angle) {
	if (rule == NG_MOVE_ARM_SAME_AXIS)
		return (((uint16_t)lane_angle & 0x4000) != 0) == (((uint16_t)angle & 0x4000) != 0);
	return (uint16_t)lane_angle == (uint16_t)angle;
}

bool NGArmItemHorizontalMove(uint32_t item_num, int16_t angle, int32_t units, int32_t repeat_units, int32_t speed, NGMoveArmRule rule) {
	if (!ng_items_extradata || item_num >= ITEM_COUNT)
		return false;
	NG_MOVEMENT_INFO &m = ng_items_extradata[item_num].movement_info;
	const bool lane0_busy = m.move_horizontal_remaining_units != 0;
	const bool lane1_busy = m.move_horizontal2_remaining_units != 0;
	if (lane0_busy && NGLaneRefusesArm(rule, m.move_horizontal_angle, angle))
		return false;
	if (lane1_busy && NGLaneRefusesArm(rule, m.move_horizontal2_angle, angle))
		return false;
	// A PARAM_MOVE_ITEM arm is the only caller using SAME_DIRECTION; tag the
	// lane so flipeffect 178 can tell it from a click move.
	const bool from_param = (rule == NG_MOVE_ARM_SAME_DIRECTION);
	if (!lane0_busy) {
		m.move_horizontal_angle = angle;
		m.move_horizontal_remaining_units = units;
		m.move_horizontal_repeat_units = repeat_units;
		m.horizontal_movement_speed = (int16_t)speed;
		m.lane0_param_move = from_param;
		return true;
	}
	if (!lane1_busy) {
		m.move_horizontal2_angle = angle;
		m.move_horizontal2_remaining_units = units;
		m.move_horizontal2_repeat_units = repeat_units;
		m.horizontal2_movement_speed = (int16_t)speed;
		m.lane1_param_move = from_param;
		return true;
	}
	return false;
}

// A vertical PARAM_MOVE_ITEM arm under StartMoveItem's rule (see the second
// vertical lane in NG_MOVEMENT_INFO): refused only while a vertical move in
// the SAME direction is in flight, otherwise it takes the free lane. The
// direction is compared as the sign of the lane's speed - like the angle of
// a horizontal lane, that is the direction word without DIR_INVERT_DIRECTION
// told apart ("up, inverted" and "down" count as one).
//
// `signed_units` and `signed_speed` carry the direction (negative is up).
// A looping move reverses at each end, so its next leg is the same length
// the other way: the item lanes keep that leg SIGNED in `repeat` (the tick
// reloads `remaining` from it and negates it), the static lanes keep its
// length and re-sign it from the speed.
static bool NGVerticalLaneSameDirection(int32_t lane_speed, int32_t speed) {
	return (lane_speed < 0) == (speed < 0);
}

bool NGArmItemVerticalParamMove(uint32_t item_num, int32_t signed_units, bool loops, int32_t signed_speed) {
	if (!ng_items_extradata || item_num >= ITEM_COUNT || !signed_units)
		return false;
	NG_MOVEMENT_INFO &m = ng_items_extradata[item_num].movement_info;
	const bool lane0_busy = m.move_vertical_remaining_units != 0;
	const bool lane1_busy = m.move_vertical2_remaining_units != 0;
	if (lane0_busy && NGVerticalLaneSameDirection(m.vertical_movement_speed, signed_speed))
		return false;
	if (lane1_busy && NGVerticalLaneSameDirection(m.vertical2_movement_speed, signed_speed))
		return false;
	if (!lane0_busy) {
		m.move_vertical_remaining_units = signed_units;
		m.vertical_movement_speed = (int16_t)signed_speed;
		m.move_vertical_repeat_units = loops ? -signed_units : 0;
		m.vertical_param_move = true;
		return true;
	}
	if (!lane1_busy) {
		m.move_vertical2_remaining_units = signed_units;
		m.vertical2_movement_speed = (int16_t)signed_speed;
		m.move_vertical2_repeat_units = loops ? -signed_units : 0;
		return true;
	}
	return false;
}

bool NGArmStaticVerticalMove(uint32_t static_num, int32_t signed_units, bool loops, int32_t signed_speed) {
	if (!ng_statics_movement_info || static_num >= NG_STATIC_ID_TABLE_SIZE || !signed_units)
		return false;
	NG_MOVEMENT_INFO &m = ng_statics_movement_info[static_num];
	const bool lane0_busy = m.move_vertical_remaining_units != 0;
	const bool lane1_busy = m.move_vertical2_remaining_units != 0;
	if (lane0_busy && NGVerticalLaneSameDirection(m.vertical_movement_speed, signed_speed))
		return false;
	if (lane1_busy && NGVerticalLaneSameDirection(m.vertical2_movement_speed, signed_speed))
		return false;
	if (!lane0_busy) {
		m.move_vertical_remaining_units = signed_units;
		m.vertical_movement_speed = (int16_t)signed_speed;
		m.move_vertical_repeat_units = loops ? abs(signed_units) : 0;
	} else if (!lane1_busy) {
		m.move_vertical2_remaining_units = signed_units;
		m.vertical2_movement_speed = (int16_t)signed_speed;
		m.move_vertical2_repeat_units = loops ? abs(signed_units) : 0;
	} else {
		return false;
	}
	// StartMoveItem marks the mesh as moving whatever the direction
	// (0x1009ad84); the bit travels in the 0x8022 statics chunk.
	int32_t room_number = -1;
	MESH_INFO *mesh = NGResolveStaticMesh((uint16_t)static_num, &room_number);
	if (mesh)
		mesh->Flags |= 2;
	return true;
}

// When the first vertical lane has ended and the second is still running,
// the second becomes the first (the invariant in NG_MOVEMENT_INFO).
static void NGPromoteVerticalLane2(NG_MOVEMENT_INFO &m, bool item_lane) {
	if (m.move_vertical_remaining_units || !m.move_vertical2_remaining_units)
		return;
	m.move_vertical_remaining_units = m.move_vertical2_remaining_units;
	m.move_vertical_repeat_units = m.move_vertical2_repeat_units;
	m.vertical_movement_speed = m.vertical2_movement_speed;
	if (item_lane)
		m.vertical_param_move = true;
	m.move_vertical2_remaining_units = 0;
	m.move_vertical2_repeat_units = 0;
	m.vertical2_movement_speed = 0;
}

// Flipeffect 178: TRNG walks its progressive-action records and zeroes every
// type-0x1e one (a PARAM_MOVE_ITEM move of a moveable) whose room word equals
// <&> (DLL 0x100a163e..0x100a16cc). Click moves (type 13) are another type and
// survive; the profile mover's moves are type 0x1e as well (log 1136 - until then
// they survived here). The record's room is the item's room when the move was
// armed; we use the item's current room.
int32_t NGStopItemParamMovesInRoom(int32_t room_number) {
	if (!ng_items_extradata)
		return 0;
	int32_t stopped = 0;
	for (int32_t i = 0; i < level_items; i++) {
		if (items[i].room_number != room_number)
			continue;
		NG_MOVEMENT_INFO &m = ng_items_extradata[i].movement_info;
		bool any = false;
		if (NGAnyProfileMove(m)) {
			NGEndAllProfileMoves(m);
			any = true;
		}
		if (m.lane0_param_move && m.move_horizontal_remaining_units) {
			m.move_horizontal_remaining_units = 0;
			m.move_horizontal_repeat_units = 0;
			any = true;
		}
		if (m.lane1_param_move && m.move_horizontal2_remaining_units) {
			m.move_horizontal2_remaining_units = 0;
			m.move_horizontal2_repeat_units = 0;
			any = true;
		}
		if (m.vertical_param_move && m.move_vertical_remaining_units) {
			m.move_vertical_remaining_units = 0;
			m.move_vertical_repeat_units = 0;
			any = true;
		}
		if (m.move_vertical2_remaining_units) {   // the second lane is param-only
			m.move_vertical2_remaining_units = 0;
			m.move_vertical2_repeat_units = 0;
			any = true;
		}
		NGPromoteVerticalLane2(m, true);
		if (any)
			stopped++;
	}
	return stopped;
}

// NG action 47's share of the movement state: every lane of ONE item, click
// moves and param moves alike (the action cancels records of every type).
int32_t NGStopAllItemMoves(int32_t item_index) {
	if (!ng_items_extradata || item_index < 0 || item_index >= level_items)
		return 0;
	NG_MOVEMENT_INFO &m = ng_items_extradata[item_index].movement_info;
	int32_t stopped = 0;
	if (m.move_horizontal_remaining_units || m.move_horizontal_repeat_units) {
		m.move_horizontal_remaining_units = 0;
		m.move_horizontal_repeat_units = 0;
		stopped++;
	}
	if (m.move_horizontal2_remaining_units || m.move_horizontal2_repeat_units) {
		m.move_horizontal2_remaining_units = 0;
		m.move_horizontal2_repeat_units = 0;
		stopped++;
	}
	if (m.move_vertical_remaining_units || m.move_vertical_repeat_units) {
		m.move_vertical_remaining_units = 0;
		m.move_vertical_repeat_units = 0;
		stopped++;
	}
	if (m.move_vertical2_remaining_units || m.move_vertical2_repeat_units) {
		m.move_vertical2_remaining_units = 0;
		m.move_vertical2_repeat_units = 0;
		stopped++;
	}
	return stopped;
}

// The action-52 countdown display is a record on the original (type 0x24);
// action 47 on its item removes it.
bool NGCancelCountdownDisplayForItem(int32_t item_index) {
	if (item_index < 0)
		return false;
	bool cancelled = false;
	for (int32_t i = 0; i < ng_countdown_count; i++) {
		if (ng_countdowns[i].item == item_index) {
			ng_countdowns[i].item = -1;
			cancelled = true;
		}
	}
	return cancelled;
}

// One horizontal lane's per-frame step. Lane 0 is the historic single
// channel, lane 1 the second axis (see NG_MOVEMENT_INFO). Sounds and the
// trigger flags are per item, so a diagonal move plays/tests them from both
// lanes - the same double-fire TRNG's two records produce.
static void NGStepItemHorizontalLane(uint32_t item_num, int16_t &angle, int32_t &remaining, int32_t &repeat, int16_t &speed) {
	if (!remaining)
		return;
	ITEM_INFO* item = T4PlusGetItemInfoForID(item_num);
	if (!item)
		return;

	int32_t move_by_amount = speed;
	int32_t remaining_movement_units = remaining;
	if (
	    (remaining_movement_units >= 0 && move_by_amount > remaining_movement_units) ||
	    (remaining_movement_units < 0 && move_by_amount < remaining_movement_units)) {
		move_by_amount = remaining_movement_units;
	}

	NGMoveItemHorizontalByUnits(item_num, angle, move_by_amount);
	remaining = remaining_movement_units - move_by_amount;

	if (remaining == 0) {
		if (NGGetItemMovementFinishedSound(item_num) != -1) {
			SoundEffect(NGGetItemMovementFinishedSound(item_num), &item->pos, 0);
		}

		if (NGGetItemMovementTriggerHeavyAtEnd(item_num)) {
			TestTriggersAtXYZ(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, true, 0);
		}

		// Reset everything or loop
		if (repeat != 0) {
			remaining = repeat;
			// Exactly half a turn: NG_DEGREE(180) is 180*182 = 32760, and the
			// 8-unit shortfall per bounce skewed a Z-axis oscillation into a
			// -1/frame X creep every second leg (log 584). TRNG keeps the
			// axis and negates the speed.
			angle = (int16_t)(angle + 0x8000);
		} else {
			speed = 0;
		}
	} else {
		if (NGGetItemMovementInProgressSound(item_num) != -1) {
			SoundEffect(NGGetItemMovementInProgressSound(item_num), &item->pos, 0);
		}

		if (NGGetItemMovementTriggerNormalWhenMoving(item_num)) {
			TestTriggersAtXYZ(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, false, 0);
		}

		if (NGGetItemMovementTriggerHeavyWhenMoving(item_num)) {
			TestTriggersAtXYZ(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, true, 0);
		}
	}
	NGRehomeItem(item_num, -HALF_CLICK_SIZE);
}

void NGHandleItemMovement(uint32_t item_num) {
	// The profile moves first, each in its slot's order - TRNG steps its records
	// in the order of its list (log 1143: several can run on one item).
	for (int32_t k = 0; ng_items_extradata && k < NG_PROFILE_MOVES_PER_OBJECT; k++) {
		NG_PROFILE_MOVE &m = ng_items_extradata[item_num].movement_info.profile[k];
		if (!m.active)
			continue;
		ITEM_INFO *item = T4PlusGetItemInfoForID((int32_t)item_num);
		bool leg_over = false;
		if (!item) {
			m.active = false;
		} else if ((leg_over = NGStepItemProfileMovement(item, m)) && !(m.flags & FMOV_INFINITE_LOOP)) {
			// Traced BEFORE the flag is cleared - the trace prints only the
			// moves that are running.
			NGDebugTraceItemProfile("profile-stop", (int32_t)item_num, k);
			m.active = false;

			// The sounds and the trigger flags are the move's own record's, as
			// TRNG reads them by its id every frame (log 1143; until then the
			// item's, shared with the simple lanes).
			if (m.final_sound != -1)
				SoundEffect(m.final_sound, &item->pos, 0);

			if (m.flags & FMOV_HEAVY_AT_END)
				TestTriggersAtXYZ(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, true, 0);

			NGRehomeItem(item_num, -HALF_CLICK_SIZE);
		} else {
			// A looping move at the end of a leg (log 1141): TRNG's tick plays
			// the final sound, turns the move round and then goes on as on any
			// moving frame, sound and triggers included (0x1005206c..0x10052289).
			if (leg_over) {
				if (m.final_sound != -1)
					SoundEffect(m.final_sound, &item->pos, 0);
				if (!NGLoopItemProfileMovement(item_num, k, item, m))
					m.active = false;
			}
			NGDebugTraceItemProfile("profile-step", (int32_t)item_num, k);

			if (m.moving_sound != -1)
				SoundEffect(m.moving_sound, &item->pos, 0);

			if (m.flags & FMOV_TRIGGERS_ALL)
				TestTriggersAtXYZ(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, false, 0);

			if (m.flags & FMOV_HEAVY_ALL)
				TestTriggersAtXYZ(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, true, 0);

			NGRehomeItem(item_num, -HALF_CLICK_SIZE);
		}
	}

	if (ng_items_extradata) {
		NG_MOVEMENT_INFO &m = ng_items_extradata[item_num].movement_info;
		NGStepItemHorizontalLane(item_num, m.move_horizontal_angle, m.move_horizontal_remaining_units,
		                         m.move_horizontal_repeat_units, m.horizontal_movement_speed);
		NGStepItemHorizontalLane(item_num, m.move_horizontal2_angle, m.move_horizontal2_remaining_units,
		                         m.move_horizontal2_repeat_units, m.horizontal2_movement_speed);
	}

	if (NGGetItemVerticalMovementRemainingUnits(item_num)) {
		ITEM_INFO *item = T4PlusGetItemInfoForID(item_num);
		if (item) {
			int32_t move_by_amount = NGGetItemVerticalMovementSpeed(item_num);
			int32_t remaining_movement_units = NGGetItemVerticalMovementRemainingUnits(item_num);
			if (
			    (remaining_movement_units >= 0 && move_by_amount > remaining_movement_units) ||
			    (remaining_movement_units < 0 && move_by_amount < remaining_movement_units)) {
				move_by_amount = remaining_movement_units;
			}

			// No floor test here, deliberately. TRNG's SIMPLE mover (the record
			// type 0x1e case at 0x10051c22 of Tomb_NextGeneration.dll, stepping
			// at 0x10051ea3..0x10051ee9) adds its per-frame step to one axis
			// and then only re-homes the item (GetFloor/GetHeight/ItemNewRoom
			// at 0x10082a15 - it STORES item->floor, it never clamps to it).
			// FMOV_IGNORE_FLOOR_COLLISION is read by the PROFILE mover alone
			// (0x1004be51, NGStartItemProfileMovement here). A clamp added on
			// 2026-08-09 for a Kitten Adventure coconut assumed the original
			// stopped a fall at the floor; it does not - that coconut lands
			// right in TRNG because the simple mover travels
			// floor(distance / speed) * speed (NGSimpleMoverTravel), 3230 of
			// the record's 3405 units. The clamp's "equality still stops" case
			// was exactly what a level relies on to sink a barrier standing on
			// the floor INTO the floor: Mists of Avalon's *Good and Evil?*
			// button (item 107, TriggerGroup 17 / record 10, DIR_DOWN 1024 at
			// 32) armed the move and this clamp ended it the same frame at
			// 0 units, so the barrier never lowered (log 580).
			NGMoveItemVerticalByUnits(item_num, move_by_amount);
			NGSetItemVerticalMovementRemainingUnits(item_num, remaining_movement_units - move_by_amount);

			if (NGGetItemVerticalMovementRemainingUnits(item_num) == 0) {
				if (NGGetItemMovementFinishedSound(item_num) != -1) {
					SoundEffect(NGGetItemMovementFinishedSound(item_num), &item->pos, 0);
				}

				if (NGGetItemMovementTriggerHeavyAtEnd(item_num)) {
					TestTriggersAtXYZ(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, true, 0);
				}

				// Reset everything or loop
				if (NGGetItemVerticalMovementRepeatUnits(item_num) != 0) {
					NGSetItemVerticalMovementSpeed(item_num, -NGGetItemVerticalMovementSpeed(item_num));
					NGSetItemVerticalMovementRemainingUnits(item_num, NGGetItemVerticalMovementRepeatUnits(item_num));
					NGSetItemVerticalMovementRepeatUnits(item_num, -NGGetItemVerticalMovementRepeatUnits(item_num));
					NGDebugTraceItemMovement("v-turn", (int32_t)item_num);
				} else {
					NGSetItemVerticalMovementSpeed(item_num, 0);
					NGDebugTraceItemMovement("v-stop", (int32_t)item_num);
				}
			} else {
				if (NGGetItemMovementInProgressSound(item_num) != -1) {
					SoundEffect(NGGetItemMovementInProgressSound(item_num), &item->pos, 0);
				}

				if (NGGetItemMovementTriggerNormalWhenMoving(item_num)) {
					TestTriggersAtXYZ(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, false, 0);
				}

				if (NGGetItemMovementTriggerHeavyWhenMoving(item_num)) {
					TestTriggersAtXYZ(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, true, 0);
				}
			}
			NGRehomeItem(item_num, -HALF_CLICK_SIZE);
		}
	}

	// The second vertical lane (a PARAM_MOVE_ITEM move running beside the
	// first): the same step, on its own counters.
	if (ng_items_extradata && ng_items_extradata[item_num].movement_info.move_vertical2_remaining_units) {
		NG_MOVEMENT_INFO &m = ng_items_extradata[item_num].movement_info;
		ITEM_INFO *item = T4PlusGetItemInfoForID(item_num);
		if (item) {
			int32_t move_by_amount = m.vertical2_movement_speed;
			const int32_t remaining_movement_units = m.move_vertical2_remaining_units;
			if ((remaining_movement_units >= 0 && move_by_amount > remaining_movement_units) ||
			    (remaining_movement_units < 0 && move_by_amount < remaining_movement_units)) {
				move_by_amount = remaining_movement_units;
			}

			NGMoveItemVerticalByUnits(item_num, move_by_amount);
			m.move_vertical2_remaining_units = remaining_movement_units - move_by_amount;

			if (m.move_vertical2_remaining_units == 0) {
				if (m.movement_finished_sound != -1)
					SoundEffect(m.movement_finished_sound, &item->pos, 0);
				if (m.trigger_heavy_at_end)
					TestTriggersAtXYZ(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, true, 0);

				if (m.move_vertical2_repeat_units != 0) {
					m.vertical2_movement_speed = (int16_t)-m.vertical2_movement_speed;
					m.move_vertical2_remaining_units = m.move_vertical2_repeat_units;
					m.move_vertical2_repeat_units = -m.move_vertical2_repeat_units;
					NGDebugTraceItemMovement("v2-turn", (int32_t)item_num);
				} else {
					m.vertical2_movement_speed = 0;
					NGDebugTraceItemMovement("v2-stop", (int32_t)item_num);
				}
			} else {
				if (m.movement_in_progress_sound != -1)
					SoundEffect(m.movement_in_progress_sound, &item->pos, 0);
				if (m.trigger_normal_when_moving)
					TestTriggersAtXYZ(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, false, 0);
				if (m.trigger_heavy_when_moving)
					TestTriggersAtXYZ(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, true, 0);
			}
			NGRehomeItem(item_num, -HALF_CLICK_SIZE);
		}
	}
	if (ng_items_extradata)
		NGPromoteVerticalLane2(ng_items_extradata[item_num].movement_info, true);
}

// Statics

// ---------------------------------------------------------------------------
// TRNG interop for in-flight STATIC movement (log 615, record shape corrected
// in log 620), the sibling of the item translation above - but NOT the same
// record.
//
// Flipeffect 166 (`0x100a10a6`) resolves a `Parameters=PARAM_MOVE_ITEM` id and
// hands the script record to StartMoveItem (`0x1000269e` -> `0x1009a173`),
// which builds a type-29 `AZ_MOVE_STATIC` progressive record in one of TWO
// forms (`0x1009a3e2`): the SIMPLE one for a record with no speed profile
// (flags & 0xF000), no gravity profile on a vertical leg (flags & 0x0F00) and
// an absolute direction (< 0x12), otherwise the PROFILE one. Every move our
// static lanes can carry is the simple form, and that is what TRNG itself
// writes for them - log 615 emitted the profile form (kind 2, the param id at
// +0x0c) for the same records, which the real engine would have stepped with
// its profile integrator. The simple form, from `0x1009a3f3..0x1009a4f8` and
// its tick `0x10051626`:
//
//     +0x00 u16  type = 29
//     +0x02 s16  the static's index WITHIN ITS ROOM   (tick: imul 0x14)
//     +0x04 s16  room number                          (tick: imul 0x94)
//     +0x06 u16  frames REMAINING (counts down; the leg ends at 0)
//     +0x08 s16  signed units per frame: negated for NORTH/WEST/UP, and
//                again by DIR_INVERT_DIRECTION (0x100)
//     +0x0a s16  kind = 1
//     +0x0c u16  the record's direction word (StartMoveItem's dedupe key)
//     +0x0e u16  the record's FMOV_ flags
//     +0x10 s16  moving sound      +0x12 s16  final sound
//     +0x14 u16  frames TOTAL, reloaded into +0x06 by the loop
//     +0x16 u16  0
//
// The tick adds +0x08 to the mesh's x (NORTH/SOUTH), z (EAST/WEST) or y
// (UP/DOWN) - table `0x10052c2a` - and decrements +0x06; at zero it plays the
// final sound, then with FMOV_INFINITE_LOOP reloads +0x06 from +0x14 and
// negates +0x08 (`0x10051bc3`), otherwise fires the heavy trigger for
// FMOV_HEAVY_AT_END and frees the slot. That is exactly our lane in other
// units: `remaining_units = frames * |speed|`, and the loop's negated speed is
// our half-turned angle / re-signed vertical speed.
//
// Only the four cardinal headings are emitted; an oblique heading (a rotated
// DIR_INVERT edge case aside, none of ours) has no direction word.

static bool NGStaticDirectionForAngle(int16_t angle, uint16_t *out_direction, int32_t *out_sign) {
	switch ((uint16_t)angle) {
		case 0xC000: *out_direction = DIR_NORTH; *out_sign = -1; return true;
		case 0x0000: *out_direction = DIR_EAST;  *out_sign = 1;  return true;
		case 0x4000: *out_direction = DIR_SOUTH; *out_sign = 1;  return true;
		case 0x8000: *out_direction = DIR_WEST;  *out_sign = -1; return true;
		default: return false;
	}
}

static int32_t NGStaticMoveDistanceBudget(uint16_t param_id) {
	if (param_id >= MAX_NG_MOVE_ITEMS)
		return 0;
	const NG_MOVE_ITEM *rec = &current_move_items[param_id];
	if (rec->speed == 0)
		return 0;
	// NGSimpleMoverTravel: the mover walks whole steps only.
	return (int32_t)(rec->distance / rec->speed) * (int32_t)rec->speed;
}

static uint16_t NGStaticMoveFlagsWord(const NG_MOVEMENT_INFO &m, bool loops) {
	return (uint16_t)((loops ? FMOV_INFINITE_LOOP : 0) |
	                  (m.trigger_heavy_at_end ? FMOV_HEAVY_AT_END : 0) |
	                  (m.trigger_normal_when_moving ? FMOV_TRIGGERS_ALL : 0) |
	                  (m.trigger_heavy_when_moving ? FMOV_HEAVY_ALL : 0));
}

// One simple-form record. `remaining`/`repeat` are in units, `speed` is the
// signed units-per-frame the tick will add.
static void NGFillStaticMoveRecord(NGProgressiveAction *rec, int32_t index_in_room, int32_t room_number,
                                   const NG_MOVEMENT_INFO &m, uint16_t direction, int32_t speed,
                                   int32_t remaining, int32_t repeat, int32_t budget) {
	const int32_t step = abs(speed) ? abs(speed) : 1;
	int32_t frames_remaining = (abs(remaining) + step - 1) / step;
	int32_t frames_total = repeat ? (abs(repeat) + step - 1) / step
	                              : (budget ? (budget + step - 1) / step : frames_remaining);
	if (frames_remaining > 0xffff) frames_remaining = 0xffff;
	if (frames_total > 0xffff) frames_total = 0xffff;

	memset(rec, 0, sizeof(*rec));
	rec->type = AZ_MOVE_STATIC;
	rec->item_index = (int16_t)index_in_room;              // +0x02
	rec->duration = (uint16_t)room_number;                 // +0x04
	rec->argument1_u16 = (uint16_t)frames_remaining;       // +0x06
	rec->argument2_s16[0] = (int16_t)speed;                // +0x08
	rec->argument2_s16[1] = 1;                             // +0x0a, the simple form
	rec->argument2_u16[2] = direction;                     // +0x0c
	rec->argument2_u16[3] = NGStaticMoveFlagsWord(m, repeat != 0); // +0x0e
	rec->argument2_s16[4] = m.movement_in_progress_sound;  // +0x10
	rec->argument2_s16[5] = m.movement_finished_sound;     // +0x12
	rec->argument2_u16[6] = (uint16_t)frames_total;        // +0x14
}

// TRNG's profile form of a move record, the same for an item (type 30) and a
// static (type 29; log 1142) - the field map is at NGFillItemProfileMoveRecord.
// +0x02 is the item, or the static's index in its room; +0x04 the room. One
// record per move (log 1143: several can run on one thing).
static void NGFillProfileMoveRecord(NGProgressiveAction *rec, NGProgressiveActionType type, int32_t index, int32_t room_number,
                                    const NG_PROFILE_MOVE &m) {
	memset(rec, 0, sizeof(*rec));
	rec->type = type;
	rec->item_index = (int16_t)index;
	rec->duration = (uint16_t)room_number;
	rec->argument1_u16 = (uint16_t)m.angle;
	rec->argument2_u16[0] = m.travelled;
	rec->argument2_s16[1] = 2;
	rec->argument2_u16[2] = m.param_id;
	rec->argument2_s16[3] = m.v_speed;
	rec->argument2_s16[4] = m.v_accel;
	rec->argument2_s16[5] = m.v_max;
	rec->argument2_s16[6] = m.h_speed;
	rec->argument2_s16[7] = m.h_accel;
	rec->argument2_s16[8] = m.h_max;
	rec->argument2_u16[9] = m.turn_total;
	rec->argument2_s16[10] = m.turn_step;
	rec->argument2_u16[11] = m.turn_done;
}

// The record back into a profile move, with what it does not hold taken from the
// level's PARAM_MOVE_ITEM record by its id, as TRNG reads it every frame.
static void NGTakeProfileMoveRecord(NG_PROFILE_MOVE &m, const NGProgressiveAction *rec, uint16_t id, const NG_MOVE_ITEM &p) {
	m.active = true;
	m.param_id = id;
	m.direction = p.direction;
	m.flags = p.flags;
	m.distance = p.distance;
	m.moving_sound = p.moving_sound;
	m.final_sound = p.final_sound;
	m.arm_room = (int16_t)rec->duration;
	m.angle = (int16_t)rec->argument1_u16;
	m.travelled = rec->argument2_u16[0];
	m.v_speed = rec->argument2_s16[3];
	m.v_accel = rec->argument2_s16[4];
	m.v_max = rec->argument2_s16[5];
	m.h_speed = rec->argument2_s16[6];
	m.h_accel = rec->argument2_s16[7];
	m.h_max = rec->argument2_s16[8];
	m.turn_total = rec->argument2_u16[9];
	m.turn_step = rec->argument2_s16[10];
	m.turn_done = rec->argument2_u16[11];
}

// Where a profile move read from a save goes: the slot already running the same
// PARAM_MOVE_ITEM id (the same move - NGProfileMoveRefused keeps it to one per
// thing), else the first free one; -1 with the line that says so when all are
// busy.
static int32_t NGProfileSlotForRestore(const NG_MOVEMENT_INFO &m, uint16_t id, const char *what, uint32_t index) {
	for (int32_t k = 0; k < NG_PROFILE_MOVES_PER_OBJECT; k++) {
		if (m.profile[k].active && m.profile[k].param_id == id)
			return k;
	}
	return NGFreeProfileSlot(m, what, index, id);
}

int32_t NGSynthesizeStaticMovementRecords(NGProgressiveAction *out, int32_t max_records) {
	int32_t used = 0;
	if (!ng_statics_movement_info || !out || max_records <= 0)
		return 0;

	for (uint32_t sid = 0; sid < NG_STATIC_ID_TABLE_SIZE && used < max_records; sid++) {
		const NG_MOVEMENT_INFO &m = ng_statics_movement_info[sid];
		const bool lane0 = m.move_horizontal_remaining_units || m.move_horizontal_repeat_units;
		const bool lane1 = m.move_horizontal2_remaining_units || m.move_horizontal2_repeat_units;
		const bool vertical = m.move_vertical_remaining_units || m.move_vertical_repeat_units;
		if (!lane0 && !lane1 && !vertical && !NGAnyProfileMove(m))
			continue;

		int32_t room_number = -1;
		MESH_INFO *mesh = NGResolveStaticMesh((uint16_t)sid, &room_number);
		if (!mesh || room_number < 0 || room_number >= number_rooms)
			continue;
		const int32_t index_in_room = (int32_t)(mesh - room[room_number].mesh);
		if (index_in_room < 0 || index_in_room > 0x7fff)
			continue;

		// The profile mover (log 1142): TRNG's own record is the only place it
		// is kept - chunk 0x844C holds the simple lanes only. One record per
		// move (log 1143).
		for (const NG_PROFILE_MOVE &pm : m.profile) {
			if (pm.active && used < max_records)
				NGFillProfileMoveRecord(&out[used++], AZ_MOVE_STATIC, index_in_room, room_number, pm);
		}
		if (used >= max_records)
			break;

		// The budget only matters for a non-looping leg's +0x14, which the
		// tick never reads again; the param id is a convenience, not a need.
		const int32_t budget = NGStaticMoveDistanceBudget(m.move_param_id);

		// Each horizontal lane is its own record - that is how TRNG runs two
		// directions at once (StartMoveItem adds a record per direction).
		const int16_t lane_angle[2] = { m.move_horizontal_angle, m.move_horizontal2_angle };
		const int32_t lane_remaining[2] = { m.move_horizontal_remaining_units, m.move_horizontal2_remaining_units };
		const int32_t lane_repeat[2] = { m.move_horizontal_repeat_units, m.move_horizontal2_repeat_units };
		const int16_t lane_speed[2] = { m.horizontal_movement_speed, m.horizontal2_movement_speed };
		const bool lane_active[2] = { lane0, lane1 };
		for (int32_t lane = 0; lane < 2 && used < max_records; lane++) {
			if (!lane_active[lane])
				continue;
			uint16_t direction = 0; int32_t sign = 1;
			if (!NGStaticDirectionForAngle(lane_angle[lane], &direction, &sign)) {
				NGLog(NG_LOG_TYPE_POSSIBLE_INACCURACY,
				      "NGSynthesizeStaticMovementRecords: static %u travels on the oblique angle %d, "
				      "which TRNG's record cannot express - the real engine will not see this move",
				      sid, (int32_t)lane_angle[lane]);
				continue;
			}
			NGFillStaticMoveRecord(&out[used++], index_in_room, room_number, m, direction,
			                       sign * abs(lane_speed[lane]), lane_remaining[lane], lane_repeat[lane], budget);
		}

		if (vertical && used < max_records) {
			// Our vertical lane signs the speed itself: negative is up.
			const int32_t speed = m.vertical_movement_speed;
			const uint16_t direction = speed < 0 ? DIR_UP : DIR_DOWN;
			NGFillStaticMoveRecord(&out[used++], index_in_room, room_number, m, direction, speed,
			                       m.move_vertical_remaining_units, m.move_vertical_repeat_units, budget);
		}
		if (m.move_vertical2_remaining_units && used < max_records) {
			// The second vertical lane is a record of its own, as on TRNG.
			const int32_t speed = m.vertical2_movement_speed;
			NGFillStaticMoveRecord(&out[used++], index_in_room, room_number, m, speed < 0 ? DIR_UP : DIR_DOWN, speed,
			                       m.move_vertical2_remaining_units, m.move_vertical2_repeat_units, budget);
		}
	}

	if (used >= max_records) {
		NGLog(NG_LOG_TYPE_ERROR,
		      "NGSynthesizeStaticMovementRecords: more than %d moving statics - the rest will not "
		      "reach the real engine (our own chunk 0x844C still carries them)", max_records);
	}

	return used;
}

// Back to an NG static id: the id table is what every other static call goes
// through, so resolve each candidate rather than inverting by hand.
static int32_t NGStaticIdForRoomMesh(int32_t room_number, int32_t index_in_room) {
	for (uint32_t i = 0; i < NG_STATIC_ID_TABLE_SIZE; i++) {
		int32_t candidate_room = -1;
		MESH_INFO *mesh = NGResolveStaticMesh((uint16_t)i, &candidate_room);
		if (mesh && candidate_room == room_number &&
		    (int32_t)(mesh - room[candidate_room].mesh) == index_in_room) {
			return (int32_t)i;
		}
	}
	return -1;
}

void NGRestoreStaticMovementFromProgressiveRecord(const NGProgressiveAction *rec) {
	if (!rec || !ng_statics_movement_info || rec->type != AZ_MOVE_STATIC)
		return;

	const int32_t index_in_room = (int16_t)rec->item_index;
	const int32_t room_number = (uint16_t)rec->duration;
	if (room_number < 0 || room_number >= number_rooms)
		return;
	const int32_t sid = NGStaticIdForRoomMesh(room_number, index_in_room);
	if (sid < 0)
		return;
	NG_MOVEMENT_INFO &m = ng_statics_movement_info[sid];

	if (rec->argument2_s16[1] == 1) {
		// TRNG's simple form (also ours since log 620).
		const int32_t frames_remaining = rec->argument1_u16;
		const int32_t speed = rec->argument2_s16[0];
		const uint16_t direction = rec->argument2_u16[2] & 0xff;
		const uint16_t flags = rec->argument2_u16[3];
		const int32_t frames_total = rec->argument2_u16[6];
		const int32_t step = abs(speed);
		if (!step || !frames_remaining)
			return;
		const bool loops = (flags & FMOV_INFINITE_LOOP) != 0;
		const int32_t remaining = frames_remaining * step;
		const int32_t repeat = loops ? frames_total * step : 0;

		m.movement_in_progress_sound = rec->argument2_s16[4];
		m.movement_finished_sound = rec->argument2_s16[5];
		m.trigger_heavy_at_end = (flags & FMOV_HEAVY_AT_END) != 0;
		m.trigger_normal_when_moving = (flags & FMOV_TRIGGERS_ALL) != 0;
		m.trigger_heavy_when_moving = (flags & FMOV_HEAVY_ALL) != 0;

		if (direction == DIR_UP || direction == DIR_DOWN) {
			// A second vertical record for a static whose first lane this
			// load has already filled, running the other way, is the second
			// lane (StartMoveItem never keeps two in one direction).
			if (m.move_vertical_remaining_units && (m.vertical_movement_speed < 0) != (speed < 0)) {
				m.vertical2_movement_speed = (int16_t)speed;
				m.move_vertical2_remaining_units = speed < 0 ? -remaining : remaining;
				m.move_vertical2_repeat_units = repeat;
				return;
			}
			m.vertical_movement_speed = (int16_t)speed;
			m.move_vertical_remaining_units = speed < 0 ? -remaining : remaining;
			m.move_vertical_repeat_units = repeat;
			return;
		}
		// The sign the tick adds decides the heading: a negated NORTH is a
		// SOUTH move, which is how DIR_INVERT_DIRECTION reaches the mesh.
		int16_t angle; int32_t natural_sign;
		switch (direction) {
			case DIR_NORTH: angle = (int16_t)0xC000; natural_sign = -1; break;
			case DIR_EAST:  angle = 0x0000;          natural_sign = 1;  break;
			case DIR_SOUTH: angle = 0x4000;          natural_sign = 1;  break;
			case DIR_WEST:  angle = (int16_t)0x8000; natural_sign = -1; break;
			default: return;
		}
		if ((speed < 0) != (natural_sign < 0))
			angle = (int16_t)(angle + 0x8000);
		if (!m.move_horizontal_remaining_units) {
			m.move_horizontal_angle = angle;
			m.move_horizontal_remaining_units = remaining;
			m.move_horizontal_repeat_units = repeat;
			m.horizontal_movement_speed = (int16_t)step;
		} else if (!m.move_horizontal2_remaining_units) {
			m.move_horizontal2_angle = angle;
			m.move_horizontal2_remaining_units = remaining;
			m.move_horizontal2_repeat_units = repeat;
			m.horizontal2_movement_speed = (int16_t)step;
		}
		return;
	}

	if (rec->argument2_s16[1] != 2)
		return;
	// TRNG's profile form (log 1142; the item's at NGFillItemProfileMoveRecord):
	// a static on the profile mover. The port's builds of logs 615 - 619 wrote
	// this form, in a layout of their own, for SIMPLE moves; those saves carry the
	// same moves in chunk 0x844C, read after this one, so a record whose
	// PARAM_MOVE_ITEM record would not run on the profile mover is left alone.
	const uint16_t id = rec->argument2_u16[2];
	if (id >= MAX_NG_MOVE_ITEMS || !current_move_items[id].defined) {
		NGLog(NG_LOG_TYPE_ERROR,
		      "savegame: static %d's move names Parameters=PARAM_MOVE_ITEM %d, which this level does not "
		      "have - the move ends here", sid, (int32_t)(int16_t)id);
		return;
	}
	NGDebugOverrideMoveRecord(id, &current_move_items[id]);   // T4P_DEBUG_MOVE_RECORD (log 1141)
	const NG_MOVE_ITEM &p = current_move_items[id];
	if (!NGItemMovementNeedsProfileMover(p.flags, p.direction))
		return;
	const int32_t slot = NGProfileSlotForRestore(m, id, "static", (uint32_t)sid);
	if (slot < 0)
		return;
	NGTakeProfileMoveRecord(m.profile[slot], rec, id, p);
	int32_t mesh_room = -1;
	MESH_INFO *mesh = NGResolveStaticMesh((uint32_t)sid, &mesh_room);
	if (mesh)
		NGTraceStaticProfile("profile-restore", (uint32_t)sid, NGProfilePosOfStatic(mesh, mesh_room), m.profile[slot], slot);
}

// Record which PARAM_MOVE_ITEM record armed this static's move, so the
// savegame can build TRNG's type-29 record for it (log 615).
void NGSetStaticMoveParamId(uint32_t static_num, uint16_t param_id) {
	if (ng_statics_movement_info && static_num < NG_STATIC_ID_TABLE_SIZE)
		ng_statics_movement_info[static_num].move_param_id = param_id;
}

// Flipeffect 166's arming rule is StartMoveItem's (see NGLaneRefusesArm):
// refuse only a move in the SAME direction, otherwise take a free lane. TRNG
// also flags the mesh (0x1009ad84: `or Flags, 2`) when it starts a static
// moving; that bit travels in the 0x8022 statics chunk, so set it as the DLL
// does.
bool NGArmStaticHorizontalMove(uint32_t static_num, int16_t angle, int32_t units, int32_t repeat_units, int32_t speed) {
	if (!ng_statics_movement_info || static_num >= NG_STATIC_ID_TABLE_SIZE)
		return false;
	NG_MOVEMENT_INFO &m = ng_statics_movement_info[static_num];
	const bool lane0_busy = m.move_horizontal_remaining_units != 0;
	const bool lane1_busy = m.move_horizontal2_remaining_units != 0;
	if (lane0_busy && NGLaneRefusesArm(NG_MOVE_ARM_SAME_DIRECTION, m.move_horizontal_angle, angle))
		return false;
	if (lane1_busy && NGLaneRefusesArm(NG_MOVE_ARM_SAME_DIRECTION, m.move_horizontal2_angle, angle))
		return false;
	if (!lane0_busy) {
		m.move_horizontal_angle = angle;
		m.move_horizontal_remaining_units = units;
		m.move_horizontal_repeat_units = repeat_units;
		m.horizontal_movement_speed = (int16_t)speed;
	} else if (!lane1_busy) {
		m.move_horizontal2_angle = angle;
		m.move_horizontal2_remaining_units = units;
		m.move_horizontal2_repeat_units = repeat_units;
		m.horizontal2_movement_speed = (int16_t)speed;
	} else {
		return false;
	}
	int32_t room_number = -1;
	MESH_INFO *mesh = NGResolveStaticMesh((uint16_t)static_num, &room_number);
	if (mesh)
		mesh->Flags |= 2;
	return true;
}

// The lanes only: chunk 0x844C's reader clears what it is about to restore, and a
// profile move restored from chunk 0x8007 just before must survive it (log 1142).
void NGClearStaticMovementLanes(uint32_t static_num) {
	if (!ng_statics_movement_info || static_num >= NG_STATIC_ID_TABLE_SIZE)
		return;
	NG_MOVEMENT_INFO &m = ng_statics_movement_info[static_num];
	m.move_horizontal_remaining_units = 0;
	m.move_horizontal_repeat_units = 0;
	m.move_horizontal2_remaining_units = 0;
	m.move_horizontal2_repeat_units = 0;
	m.move_vertical_remaining_units = 0;
	m.move_vertical_repeat_units = 0;
	m.move_vertical2_remaining_units = 0;
	m.move_vertical2_repeat_units = 0;
}

// Every move of the static ends - TRNG's stops drop each of its records, a profile
// one included (log 1142).
void NGStopStaticMovement(uint32_t static_num) {
	if (!ng_statics_movement_info || static_num >= NG_STATIC_ID_TABLE_SIZE)
		return;
	NGClearStaticMovementLanes(static_num);
	NGEndAllProfileMoves(ng_statics_movement_info[static_num]);
}

// NG action 47's reach into the static movers. The action compares the word
// at +2 of EVERY progressive record with the item's index and asks nothing
// about the record's type (DLL 0x1003f92b..0x1003f95e). In a static move's
// record (type 29) that word is the static's index WITHIN ITS ROOM, so a
// static whose room index happens to equal the item's index is stopped with
// the item - an accident of the original, followed because a level built
// against it was tested with it. Returns how many statics were stopped.
int32_t NGStopStaticMovesWithRoomIndex(int32_t index_in_room) {
	if (!ng_statics_movement_info || index_in_room < 0)
		return 0;
	int32_t stopped = 0;
	for (int32_t sid = 0; sid < ng_static_id_count && sid < NG_STATIC_ID_TABLE_SIZE; sid++) {
		const NG_MOVEMENT_INFO &m = ng_statics_movement_info[sid];
		if (!m.move_horizontal_remaining_units && !m.move_horizontal2_remaining_units &&
		    !m.move_vertical_remaining_units && !m.move_vertical2_remaining_units && !NGAnyProfileMove(m))
			continue;
		int32_t room_number = -1;
		MESH_INFO *mesh = NGResolveStaticMesh((uint16_t)sid, &room_number);
		if (!mesh || room_number < 0 || room_number >= number_rooms)
			continue;
		if ((int32_t)(mesh - room[room_number].mesh) != index_in_room)
			continue;
		NGStopStaticMovement((uint32_t)sid);
		stopped++;
	}
	return stopped;
}

bool NGStaticHasHorizontalMoveInFlight(uint32_t static_num) {
	if (!ng_statics_movement_info || static_num >= NG_STATIC_ID_TABLE_SIZE)
		return false;
	const NG_MOVEMENT_INFO &m = ng_statics_movement_info[static_num];
	return m.move_horizontal_remaining_units != 0 || m.move_horizontal2_remaining_units != 0;
}

// One horizontal lane of a static's move. Sounds and trigger flags are per
// static, exactly as on the item side.
static void NGStepStaticHorizontalLane(uint32_t static_num, int16_t &angle, int32_t &remaining, int32_t &repeat, int16_t &speed) {
	if (!remaining)
		return;
	GAME_VECTOR game_vector = NGGetGameVectorForStatic(static_num);

	int32_t move_by_amount = speed;
	int32_t remaining_movement_units = remaining;
	if (
	    (remaining_movement_units >= 0 && move_by_amount > remaining_movement_units) ||
	    (remaining_movement_units < 0 && move_by_amount < remaining_movement_units)) {
		move_by_amount = remaining_movement_units;
	}

	NGMoveStaticHorizontalByUnits(static_num, angle, move_by_amount);
	remaining = remaining_movement_units - move_by_amount;

	if (remaining == 0) {
		if (NGGetStaticMovementFinishedSound(static_num) != -1) {
			PHD_3DPOS pos;
			pos.x_pos = game_vector.x;
			pos.y_pos = game_vector.y;
			pos.z_pos = game_vector.z;
			SoundEffect(NGGetStaticMovementFinishedSound(static_num), &pos, 0);
		}

		if (NGGetStaticMovementTriggerHeavyAtEnd(static_num)) {
			TestTriggersAtXYZ(game_vector.x, game_vector.y, game_vector.z, game_vector.room_number, true, 0);
		}

		// Reset everything or loop
		if (repeat > 0) {
			remaining = repeat;
			angle = (int16_t)(angle + 0x8000); // exact half turn, see the item lane (584)
		} else {
			speed = 0;
		}
	} else {
		if (NGGetStaticMovementInProgressSound(static_num) != -1) {
			PHD_3DPOS pos;
			pos.x_pos = game_vector.x;
			pos.y_pos = game_vector.y;
			pos.z_pos = game_vector.z;
			SoundEffect(NGGetStaticMovementInProgressSound(static_num), &pos, 0);
		}

		if (NGGetStaticMovementTriggerNormalWhenMoving(static_num)) {
			TestTriggersAtXYZ(game_vector.x, game_vector.y, game_vector.z, game_vector.room_number, false, 0);
		}

		if (NGGetStaticMovementTriggerHeavyWhenMoving(static_num)) {
			TestTriggersAtXYZ(game_vector.x, game_vector.y, game_vector.z, game_vector.room_number, true, 0);
		}
	}
}

void NGHandleStaticMovement(uint32_t static_num) {
	NG_MOVEMENT_INFO &m = ng_statics_movement_info[static_num];

	// TRNG's tick (0x10051703) drops the record of a static whose Flags bit 0
	// is clear - one that has been shattered - so a shot bottle does not go
	// on firing its end-of-move triggers from wherever it would have been.
	if (m.move_horizontal_remaining_units || m.move_horizontal2_remaining_units || m.move_vertical_remaining_units ||
	    m.move_vertical2_remaining_units || NGAnyProfileMove(m)) {
		int32_t room_number = -1;
		MESH_INFO *mesh = NGResolveStaticMesh((uint16_t)static_num, &room_number);
		if (mesh && !(mesh->Flags & 1)) {
			NGStopStaticMovement(static_num);
			return;
		}
		// A move on a static the level does not have can no longer be armed
		// (flipeffect 166 refuses it, log 711), but a savegame written before
		// that may carry one. There is nothing to move and nowhere to fire its
		// triggers from, so drop it.
		if (!mesh) {
			NGStopStaticMovement(static_num);
			return;
		}
	}

	// The profile moves (log 1142; several since log 1143), before the simple
	// lanes - a static rarely has both; TRNG steps its records in the order they
	// were made.
	for (int32_t k = 0; k < NG_PROFILE_MOVES_PER_OBJECT; k++) {
		NG_PROFILE_MOVE &pm = m.profile[k];
		if (!pm.active)
			continue;
		int32_t room_number = -1;
		MESH_INFO *mesh = NGResolveStaticMesh((uint16_t)static_num, &room_number);
		if (mesh)
			NGStepStaticProfileMovement(static_num, mesh, room_number, pm, k);
		else
			pm.active = false;
	}

	NGStepStaticHorizontalLane(static_num, m.move_horizontal_angle, m.move_horizontal_remaining_units,
	                           m.move_horizontal_repeat_units, m.horizontal_movement_speed);
	NGStepStaticHorizontalLane(static_num, m.move_horizontal2_angle, m.move_horizontal2_remaining_units,
	                           m.move_horizontal2_repeat_units, m.horizontal2_movement_speed);

	if (NGGetStaticVerticalMovementRemainingUnits(static_num)) {
		GAME_VECTOR game_vector = NGGetGameVectorForStatic(static_num);

		int32_t move_by_amount = NGGetStaticVerticalMovementSpeed(static_num);
		int32_t remaining_movement_units = NGGetStaticVerticalMovementRemainingUnits(static_num);
		if (
		    (remaining_movement_units >= 0 && move_by_amount > remaining_movement_units) ||
		    (remaining_movement_units < 0 && move_by_amount < remaining_movement_units)) {
			move_by_amount = remaining_movement_units;
		}

		NGMoveStaticVerticalByUnits(static_num, move_by_amount);
		NGSetStaticVerticalMovementRemainingUnits(static_num, remaining_movement_units - move_by_amount);

		if (NGGetStaticVerticalMovementRemainingUnits(static_num) == 0) {
			if (NGGetStaticMovementFinishedSound(static_num) != -1) {
				PHD_3DPOS pos;
				pos.x_pos = game_vector.x;
				pos.y_pos = game_vector.y;
				pos.z_pos = game_vector.z;
				SoundEffect(NGGetStaticMovementFinishedSound(static_num), &pos, 0);
			}

			if (NGGetStaticMovementTriggerHeavyAtEnd(static_num)) {
				TestTriggersAtXYZ(game_vector.x, game_vector.y, game_vector.z, game_vector.room_number, true, 0);
			}

			// Reset everything or loop.
			//
			// The remaining-units counter is SIGNED and is counted down by
			// `remaining -= move`, so its sign must match the direction of
			// travel or the subtraction walks away from zero instead of
			// towards it. Reversing therefore has to re-sign the reload.
			//
			// This used to reload the raw (positive) repeat distance while
			// flipping the speed negative, so the return stroke computed
			// 256 - (-1) = 257 and counted UP for ever: the static rose
			// without limit and never came back. On Movement At The
			// Monastery's title screen that is the "wind" sway of the
			// foreground bushes - three of them climbed ~2.4 blocks over a
			// couple of minutes and swallowed the camera's view, which reads
			// as the camera sinking. Its sibling (the horizontal branch
			// above) never had the bug because it reverses by adding 180
			// degrees to an angle and keeps the distance positive.
			if (NGGetStaticVerticalMovementRepeatUnits(static_num) > 0) {
				int32_t reversed_speed = -NGGetStaticVerticalMovementSpeed(static_num);
				int32_t repeat_units = NGGetStaticVerticalMovementRepeatUnits(static_num);

				NGSetStaticVerticalMovementSpeed(static_num, reversed_speed);
				NGSetStaticVerticalMovementRemainingUnits(static_num, reversed_speed >= 0 ? repeat_units : -repeat_units);
			} else {
				NGSetStaticVerticalMovementSpeed(static_num, 0);
			}
		} else {
			if (NGGetStaticMovementInProgressSound(static_num) != -1) {
				PHD_3DPOS pos;
				pos.x_pos = game_vector.x;
				pos.y_pos = game_vector.y;
				pos.z_pos = game_vector.z;
				SoundEffect(NGGetStaticMovementInProgressSound(static_num), &pos, 0);
			}

			if (NGGetStaticMovementTriggerNormalWhenMoving(static_num)) {
				TestTriggersAtXYZ(game_vector.x, game_vector.y, game_vector.z, game_vector.room_number, false, 0);
			}

			if (NGGetStaticMovementTriggerHeavyWhenMoving(static_num)) {
				TestTriggersAtXYZ(game_vector.x, game_vector.y, game_vector.z, game_vector.room_number, true, 0);
			}
		}
	}

	// The second vertical lane (see NG_MOVEMENT_INFO): the same step on its
	// own counters.
	if (m.move_vertical2_remaining_units) {
		GAME_VECTOR game_vector = NGGetGameVectorForStatic(static_num);
		PHD_3DPOS pos;
		pos.x_pos = game_vector.x;
		pos.y_pos = game_vector.y;
		pos.z_pos = game_vector.z;

		int32_t move_by_amount = m.vertical2_movement_speed;
		const int32_t remaining_movement_units = m.move_vertical2_remaining_units;
		if ((remaining_movement_units >= 0 && move_by_amount > remaining_movement_units) ||
		    (remaining_movement_units < 0 && move_by_amount < remaining_movement_units)) {
			move_by_amount = remaining_movement_units;
		}

		NGMoveStaticVerticalByUnits(static_num, move_by_amount);
		m.move_vertical2_remaining_units = remaining_movement_units - move_by_amount;

		if (m.move_vertical2_remaining_units == 0) {
			if (m.movement_finished_sound != -1)
				SoundEffect(m.movement_finished_sound, &pos, 0);
			if (m.trigger_heavy_at_end)
				TestTriggersAtXYZ(game_vector.x, game_vector.y, game_vector.z, game_vector.room_number, true, 0);

			if (m.move_vertical2_repeat_units > 0) {
				const int32_t reversed_speed = -m.vertical2_movement_speed;
				m.vertical2_movement_speed = (int16_t)reversed_speed;
				m.move_vertical2_remaining_units =
				    reversed_speed >= 0 ? m.move_vertical2_repeat_units : -m.move_vertical2_repeat_units;
			} else {
				m.vertical2_movement_speed = 0;
			}
		} else {
			if (m.movement_in_progress_sound != -1)
				SoundEffect(m.movement_in_progress_sound, &pos, 0);
			if (m.trigger_normal_when_moving)
				TestTriggersAtXYZ(game_vector.x, game_vector.y, game_vector.z, game_vector.room_number, false, 0);
			if (m.trigger_heavy_when_moving)
				TestTriggersAtXYZ(game_vector.x, game_vector.y, game_vector.z, game_vector.room_number, true, 0);
		}
	}
	NGPromoteVerticalLane2(m, false);
}

static void NGHandleItemThaw(int32_t item_num);

// NG flipeffect 406's camera lock. -1 in ng_infinite_camera_number means "no
// lock held", matching TRNG's "is there a type 0x42 record?" test.
static int16_t ng_infinite_camera_number = -1;
static int16_t ng_infinite_camera_item = NO_ITEM;

void NGSetInfiniteCameraLock(int16_t camera_number, ITEM_INFO* camera_item) {
	ng_infinite_camera_number = camera_number;
	ng_infinite_camera_item = camera_item ? (int16_t)(camera_item - items) : (int16_t)NO_ITEM;

	if (T4P_GETENV("T4P_DEBUG_CAMERA_LOCK")) {
		fprintf(stderr, "CAMERALOCK: held on camera %d target item %d\n",
		        (int32_t)ng_infinite_camera_number, (int32_t)ng_infinite_camera_item);
		fflush(stderr);
	}
}

void NGClearInfiniteCameraLock() {
	ng_infinite_camera_number = -1;
	ng_infinite_camera_item = NO_ITEM;
}

bool NGIsInfiniteCameraLocked() {
	return ng_infinite_camera_number != -1;
}

bool NGGetInfiniteCameraLockSaveData(uint16_t* out_camera, uint16_t* out_item) {
	if (!NGIsInfiniteCameraLocked()) {
		return false;
	}
	*out_camera = (uint16_t)ng_infinite_camera_number;
	*out_item = (uint16_t)ng_infinite_camera_item;
	return true;
}

void NGRestoreInfiniteCameraLock(uint16_t camera_number, uint16_t item_index) {
	ng_infinite_camera_number = (int16_t)camera_number;
	ng_infinite_camera_item = (int16_t)item_index;
}

// Mirrors progressive-action type 0x42 (0x1004c71e): while the same camera and
// the same target are still current, keep re-arming the timer; the moment
// either changes, the lock drops itself. TRNG re-arms on the dropping frame
// too - the write is below the branch, not inside it - so this does as well.
void NGUpdateInfiniteCameraLock() {
	if (!NGIsInfiniteCameraLocked()) {
		return;
	}

	int16_t current_item = camera.item ? (int16_t)(camera.item - items) : (int16_t)NO_ITEM;
	if (current_item != ng_infinite_camera_item || camera.number != ng_infinite_camera_number) {
		NGClearInfiniteCameraLock();
	}

	camera.timer = 10;
}

void NGUpdateAllItems() {
	if (T4P_GETENV("T4P_DEBUG_ITEM_MOVEMENT")) {
		static int32_t tick = 0;
		if ((tick++ % 30) == 0) {
			int32_t moving = 0, first = -1;
			for (int32_t i = 0; i < ITEM_COUNT; i++) {
				if (NGGetItemHorizontalMovementRemainingUnits(i) || NGGetItemVerticalMovementRemainingUnits(i) ||
				    ng_items_extradata[i].movement_info.move_horizontal2_remaining_units) {
					if (first < 0) first = i;
					moving++;
				}
			}
			fprintf(stderr, "ITEMMOVE-TICK: %d item(s) with movement, first=%d\n", moving, first);
			fflush(stderr);
		}
	}

	NGUpdateInfiniteCameraLock();

	for (int32_t i = 0; i < ITEM_COUNT; i++) {
		if (ng_items_extradata[i].frozen_ticks > 0 && ng_items_extradata[i].frozen_ticks != 0xffff) {
			ng_items_extradata[i].frozen_ticks--;
		}

		// NG action 59 (E)=2/3. Ticked here rather than beside the freeze
		// countdown above because the last frame LIFTS the freeze, and doing
		// that from inside the same statement that decrements it reads as a
		// coincidence rather than as the effect it is.
		if (ng_items_extradata[i].thaw_ticks > 0) {
			NGHandleItemThaw(i);
		}

		// The profile mover has to be in this gate too: it keeps its own
		// state and never touches the simple mover's remaining-units fields,
		// so testing only those left it armed and never stepped.
		if (NGGetItemHorizontalMovementRemainingUnits(i) || NGGetItemVerticalMovementRemainingUnits(i) ||
		    ng_items_extradata[i].movement_info.move_horizontal2_remaining_units ||
		    NGAnyProfileMove(ng_items_extradata[i].movement_info)) {
			NGHandleItemMovement(i);
		}
	}
}

void NGUpdateAllStatics() {
	int32_t moving = 0;

	for (int32_t i = 0; i < ng_static_id_count; i++) {
		if (NGStaticHasHorizontalMoveInFlight(i) || NGGetStaticVerticalMovementRemainingUnits(i) ||
		    (ng_statics_movement_info && NGAnyProfileMove(ng_statics_movement_info[i]))) {
			NGHandleStaticMovement(i);
			moving++;
		}
	}

	// The "is this state saved?" oracle: a level whose statics are drifting
	// before a save must still be drifting after the reload. Counting here
	// rather than at the trigger catches the case the trigger cannot see - a
	// movement that was started long ago and only has to survive.
	if (T4P_GETENV("T4P_DEBUG_STATIC_MOVE") && (GlobalCounter % 30) == 0) {
		fprintf(stderr, "STATICMOVE: gc=%u %d static(s) moving (of %d ids)\n",
		        (uint32_t)GlobalCounter, moving, ng_static_id_count);
		fflush(stderr);
	}
}

NGItemCollision ng_lara_moveable_collisions[MAX_LARA_COLLISONS];
int32_t ng_lara_moveable_collision_size = 0;

int32_t ng_lara_static_collisions[MAX_LARA_STATIC_COLLISONS];
int32_t ng_lara_static_collision_size = 0;


void NGAddLaraItemCollision(ITEM_INFO *item_info, int32_t flags) {
	if (ng_lara_moveable_collision_size >= MAX_LARA_COLLISONS-1)
		return;

	for (int32_t i = 0; i < ng_lara_moveable_collision_size; i++) {
		if (ng_lara_moveable_collisions[i].item_info == item_info) {
			ng_lara_moveable_collisions[i].flags |= flags;
			return;
		}
	}

	ng_lara_moveable_collisions[ng_lara_moveable_collision_size].item_info = item_info;
	ng_lara_moveable_collisions[ng_lara_moveable_collision_size].flags = flags;
	ng_lara_moveable_collision_size++;
}

extern void NGAddLaraStaticCollision(int32_t room_number, int32_t mesh_number) {
	if (ng_lara_static_collision_size >= MAX_LARA_STATIC_COLLISONS-1)
		return;

	int32_t current_static_id = -1;

	// Very slow, replace this with caching
	for (int32_t i = 0; i < NG_STATIC_ID_TABLE_SIZE; i++) {
		if (ng_room_remap_table[ng_static_id_table[i].remapped_room_index].room_index == room_number && ng_static_id_table[i].mesh_id == mesh_number) {
			current_static_id = i;
			break;
		}
	}

	if (current_static_id >= 0) {
		for (int32_t i = 0; i < ng_lara_static_collision_size; i++) {
			if (ng_lara_static_collisions[i] == current_static_id) {
				return;
			}
		}

		ng_lara_static_collisions[ng_lara_static_collision_size] = current_static_id;
		ng_lara_static_collision_size++;
	}
}

void NGClearLaraCollisions() {
	ng_lara_moveable_collision_size = 0;
	ng_lara_static_collision_size = 0;
}

ITEM_INFO * NGIsLaraCollidingWithItem(ITEM_INFO *item, int32_t mask) {
	if (!item)
		return nullptr;

	for (int32_t i = 0; i < ng_lara_moveable_collision_size; i++) {
		if (ng_lara_moveable_collisions[i].item_info == item) {
			if ((ng_lara_moveable_collisions[i].flags & mask) != 0)
				return ng_lara_moveable_collisions[i].item_info;
			else
				return nullptr;
		}
	}

	return nullptr;
}

ITEM_INFO *NGIsLaraCollidingWithMoveableSlot(int32_t slot_number, int32_t mask) {
	for (int32_t i = 0; i < ng_lara_moveable_collision_size; i++) {
		if (ng_lara_moveable_collisions[i].item_info->object_number == slot_number) {
			if ((ng_lara_moveable_collisions[i].flags & mask) != 0)
				return ng_lara_moveable_collisions[i].item_info;
		}
	}

	return nullptr;
}

bool NGIsObjectMortalType(int32_t object_id) {
	if (object_id == BADDY_1 ||
	        object_id == BADDY_2 ||
	        (object_id >= CROCODILE && object_id <= SCORPION) ||
	        object_id == TROOPS ||
	        object_id == BABOON_NORMAL ||
	        object_id == WILD_BOAR ||
	        object_id == HARPY ||
	        object_id == BIG_BEETLE ||
	        object_id == BAT ||
	        object_id == DOG ||
	        object_id == SAS ||
	        object_id == SAS_CAPTAIN ||
	        object_id == SMALL_SCORPION) {
		return true;
	} else {
		return false;
	}
}

bool NGIsObjectImmortalType(int32_t object_id) {
	if (object_id == SKELETON ||
	        object_id == SETHA ||
	        object_id == MUMMY ||
	        object_id == SPHINX ||
	        object_id == KNIGHTS_TEMPLAR ||
	        object_id == MUTANT ||
	        object_id == BIG_BEETLE ||
	        object_id == HORSE ||
	        (object_id >= DEMIGOD1 && object_id <= LITTLE_BEETLE) ||
	        (object_id >= WRAITH1 && object_id <= WRAITH4) ||
	        object_id == HAMMERHEAD ||
	        object_id == AHMET ||
	        object_id == FISH) {
		return true;
	} else {
		return false;
	}
}

bool NGIsObjectFriendType(int32_t object_id) {
	if (object_id == VON_CROY || object_id == GUIDE || object_id == JEAN_YVES) {
		return true;
	} else {
		return false;
	}
}

ITEM_INFO *NGIsLaraCollidingWithCreature(NGCreatureType creature_type, int32_t mask) {
	for (int32_t i = 0; i < ng_lara_moveable_collision_size; i++) {
		switch (creature_type) {
			case NG_CREATURE_TYPE_ANY: {
				if ((ng_lara_moveable_collisions[i].flags & mask) != 0)
					return ng_lara_moveable_collisions[i].item_info;
				break;
			}
			case NG_CREATURE_TYPE_MORTAL: {
				int32_t object_id = ng_lara_moveable_collisions[i].item_info->object_number;

				if(NGIsObjectMortalType(object_id)) {
					if ((ng_lara_moveable_collisions[i].flags & mask) != 0)
						return ng_lara_moveable_collisions[i].item_info;
				}
				break;
			}
			case NG_CREATURE_TYPE_IMMORTAL: {
				int32_t object_id = ng_lara_moveable_collisions[i].item_info->object_number;

				if(NGIsObjectImmortalType(object_id)) {
					if ((ng_lara_moveable_collisions[i].flags & mask) != 0)
						return ng_lara_moveable_collisions[i].item_info;
				}
				break;
			}
			case NG_CREATURE_TYPE_FRIEND: {
				int32_t object_id = ng_lara_moveable_collisions[i].item_info->object_number;

				if(NGIsObjectFriendType(object_id)) {
					if ((ng_lara_moveable_collisions[i].flags & mask) != 0)
						return ng_lara_moveable_collisions[i].item_info;
				}
				break;
			}
			default: {
				NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGIsLaraCollidingWithCreature: creature_type %u unimplemented!", creature_type);
				break;
			}
		}
	}

	return nullptr;
}

int32_t NGIsLaraCollidingWithStaticID(int32_t id) {
	for (int32_t i = 0; i < ng_lara_static_collision_size; i++) {
		if (ng_lara_static_collisions[i] == id) {
			return ng_lara_static_collisions[i];
		}
	}

	return -1;
}

int32_t NGIsLaraCollidingWithStaticSlot(int32_t slot) {
	for (int32_t i = 0; i < ng_lara_static_collision_size; i++) {
		int32_t static_id = ng_lara_static_collisions[i];

		if (static_id >= 0) {
			NGStaticTableEntry* entry = &ng_static_id_table[static_id];

			if (entry->remapped_room_index >= 0 && entry->remapped_room_index < NG_ROOM_REMAP_TABLE_SIZE) {
				if (ng_room_remap_table[entry->remapped_room_index].room_index >= 0 && ng_room_remap_table[entry->remapped_room_index].room_index < number_rooms) {

					if (entry->mesh_id >= 0 && room[ng_room_remap_table[entry->remapped_room_index].room_index].num_meshes) {

						if (room[ng_room_remap_table[entry->remapped_room_index].room_index].mesh[entry->mesh_id].static_number == slot) {
							return static_id;
						}
					}
				}
			}
		}
	}

	return -1;
}

// The weapon cases require the gun DRAWN (LG_READY): "Holding_X" means in
// Lara's hands right now. An equality-only reading (gun_type match without
// LG_READY) was tried on 2026-08-05 and is WRONG - it made Movement At The
// Monastery's dark-area controller (TG 233) take its Holding_Pistols branch
// for HOLSTERED pistols, swapping the pistol-hand mesh into Lara's right
// hand and blocking the flashlight branch. The walkthrough video settled
// it: in dark areas the original gives free-handed Lara a FLASHLIGHT (right
// hand, donor slot 101) with the forward throw-lights (AddEffects 13/14) -
// the branch is meant to pass whenever no gun is DRAWN, torch or flare in
// the left hand included. What looked like a stray "light without a torch"
// earlier was this feature working as authored.
bool NGIsLaraHolding(int32_t hold_type) {
	switch (hold_type) {
		case 1: {
			return (lara.gun_type == WEAPON_PISTOLS && lara.gun_status == LG_READY);
			break;
		}
		case 2: {
			return (lara.gun_type == WEAPON_REVOLVER && lara.gun_status == LG_READY);
			break;
		}
		case 3: {
			return (lara.gun_type == WEAPON_UZI && lara.gun_status == LG_READY);
			break;
		}
		case 4: {
			return (lara.gun_type == WEAPON_SHOTGUN && lara.gun_status == LG_READY);
			break;
		}
		case 5: {
			return (lara.gun_type == WEAPON_GRENADE && lara.gun_status == LG_READY);
			break;
		}
		case 6: {
			return (lara.gun_type == WEAPON_CROSSBOW && lara.gun_status == LG_READY);
			break;
		}
		case 7: {
			return (lara.gun_type == WEAPON_FLARE);
			break;
		}
		case 8: {
			return (lara.gun_type == WEAPON_TORCH && !lara.LitTorch);
			break;
		}
		case 9: {
			return (lara.gun_type == WEAPON_TORCH && lara.LitTorch);
			break;
		}
		case 10: {
			if (lara.vehicle != NO_ITEM)
				return (T4PlusGetItemInfoForID(lara.vehicle)->object_number == T4PlusGetJeepSlotID());
			break;
		}
		case 11: {
			if (lara.vehicle != NO_ITEM)
				return (T4PlusGetItemInfoForID(lara.vehicle)->object_number == T4PlusGetMotorbikeSlotID());
			break;
		}
		case 12: {
			if (lara.vehicle != NO_ITEM)
				return (T4PlusGetItemInfoForID(lara.vehicle)->object_number == T4PlusGetRubberBoatSlotID());
			break;
		}
		case 13: {
			if (lara.vehicle != NO_ITEM)
				return (T4PlusGetItemInfoForID(lara.vehicle)->object_number == T4PlusGetMotorBoatSlotID());
			break;
		}
		case 14: {
			return (lara.RopePtr != -1);
			break;
		}
		case 15: {
			return (lara_item->current_anim_state == AS_POLESTAT ||
			        lara_item->current_anim_state == AS_POLEUP ||
			        lara_item->current_anim_state == AS_POLEDOWN ||
			        lara_item->current_anim_state == AS_POLELEFT ||
			        lara_item->current_anim_state == AS_POLERIGHT);
			break;
		}
		case 16: {
			return (lara.gun_type == WEAPON_TORCH);
			break;
		}
		case 17: {
			if (lara.vehicle != NO_ITEM)
				return (T4PlusGetItemInfoForID(lara.vehicle)->object_number == KAYAK);
			break;
		}
		default: {
			NGLog(NG_LOG_TYPE_ERROR, "Invalid HOLD_ id %u.", hold_type);
			return false;
		}
	}

	return false;
}

// T4P_DEBUG_SET_ITEM_STATUS="gc:item:status[;...]" (log 1200): at that GlobalCounter
// the item's status becomes 0-3 (inactive / active / deactivated / invisible) and the
// item is printed, together with T4P_DEBUG_ITEM_STATUS_AT="gc[,gc...]:item[,item...]"
// which only prints ("first" = the first frame) - the state a save and a load hand on (chunk 0x8006's "invisible"
// word is the status's high bit).
static void NGDebugItemStatus() {
	if (const char *spec = T4P_GETENV("T4P_DEBUG_SET_ITEM_STATUS")) {
		for (const char *e = spec; e && *e; ) {
			int32_t gc, item, status;
			if (sscanf(e, "%d:%d:%d", &gc, &item, &status) == 3 && (int32_t)GlobalCounter == gc &&
			        item >= 0 && item < level_items && status >= 0 && status <= 3) {
				items[item].status = status;
				Log(0, "ITEMSTATUS: gc=%d item %d (slot %d) status set to %d", gc, item,
				    (int32_t)items[item].object_number, status);
			}
			e = strchr(e, ';');
			if (e) e++;
		}
	}
	if (const char *spec = T4P_GETENV("T4P_DEBUG_ITEM_STATUS_AT")) {
		char gcs[256] = {0};
		const char *colon = strchr(spec, ':');
		if (!colon || (size_t)(colon - spec) >= sizeof(gcs))
			return;
		memcpy(gcs, spec, (size_t)(colon - spec));
		// "first" = the first frame this switch runs in (after a load the counter
		// goes on from the save's).
		static bool first_seen = false;
		bool now = false;
		for (char *t = strtok(gcs, ","); t; t = strtok(NULL, ","))
			if ((!strcmp(t, "first") && !first_seen) || atoi(t) == (int32_t)GlobalCounter) now = true;
		first_seen = true;
		if (!now)
			return;
		for (const char *t = colon + 1; t && *t; ) {
			const int32_t item = atoi(t);
			if (item >= 0 && item < level_items) {
				ITEM_INFO *it = &items[item];
				Log(0, "ITEMSTATUS: gc=%u item %d (slot %d) status %d at (%d,%d,%d) room %d y rotation %d flags 0x%04x",
				    (uint32_t)GlobalCounter, item, (int32_t)it->object_number, (int32_t)it->status,
				    it->pos.x_pos, it->pos.y_pos, it->pos.z_pos, (int32_t)it->room_number, (int32_t)it->pos.y_rot,
				    (uint32_t)(uint16_t)it->flags);
			}
			t = strchr(t, ',');
			if (t) t++;
		}
	}
}

// T4P_DEBUG_GT_RETYPE="id:type:parameter:flags:perform[;...]" (log 1199): makes the
// current level's GlobalTrigger record `id` (the script's id) a record of another type,
// with that parameter, flags and perform group, before every pass - so a type no
// installed script uses can be run in a real level. 0xffff as perform = none.
static void NGDebugRetypeGlobalTriggers() {
	const char *spec = T4P_GETENV("T4P_DEBUG_GT_RETYPE");
	if (!spec || !ng_levels[gfCurrentLevel].records)
		return;
	NG_LEVEL_RECORD_DATA *records = ng_levels[gfCurrentLevel].records;
	const char *p = spec;
	while (p && *p) {
		long id = 0, type = 0, parameter = 0, flags = 0, perform = 0;
		if (sscanf(p, "%li:%li:%li:%li:%li", &id, &type, &parameter, &flags, &perform) == 5) {
			for (int32_t i = 0; i < records->global_trigger_count; i++) {
				if (records->global_trigger_table[i].record_id == (int32_t)id) {
					NG_GLOBAL_TRIGGER &gt = records->global_trigger_table[i].record;
					gt.type = (uint16_t)type;
					gt.parameter = (int32_t)parameter;
					gt.flags = (uint16_t)flags;
					gt.perform_trigger_group = (uint16_t)perform;
					gt.condition_trigger_group = 0xffff;
					gt.on_false_trigger_group = 0xffff;
				}
			}
		}
		p = strchr(p, ';');
		if (p)
			p++;
	}
}

bool NGProcessGlobalTriggers(int32_t selected_inventory_object_id) {
	bool management_replaced = false;
	NGDebugRetypeGlobalTriggers();
	NGDebugItemStatus();
	if (ng_levels[gfCurrentLevel].records) {
		int32_t global_trigger_count = ng_levels[gfCurrentLevel].records->global_trigger_count;
		for (int32_t i = 0; i < global_trigger_count; i++) {
			if (NGExecuteSingleGlobalTrigger(i, selected_inventory_object_id)) {
				management_replaced = true;
			}
		}
	}

	// Consumed by this pass, so every record in it sees the same answer and
	// none sees it twice.
	ng_after_reloading_variables = false;

	return management_replaced;
}

void NGFrameStartExtraState() {
	//ng_triggered_items_for_timerfield_count = 0;

	if (pending_level_load_timer >= 0) {
		if (pending_level_load_timer == 0) {
			if (T4P_GETENV("T4P_DEBUG_FLIP82")) {   // was unconditional until log 933
				fprintf(stderr, "PENDING_LEVEL_LOAD_FIRE: gc=%u pending_level_load_id=%d\n",
				        (uint32_t)GlobalCounter, pending_level_load_id);
				fflush(stderr);
			}
			gfLevelComplete = pending_level_load_id;
			gfRequiredStartPos = 0;
		}
		pending_level_load_timer--;
	}

	NGDebugTimerTrace("pre-reset");

	// A COUNTDOWN that has run out stops at zero. An INCREASING timer must
	// not be stopped for being at zero - flipeffect 264's (E) list is
	// "0: Increasing Timer / 1: Decreasing Timer (Countdown)", and every
	// count-up timer starts from zero, so testing the value alone killed the
	// increment on the very next frame and no increasing timer could ever
	// leave 0.
	//
	// Movement At The Monastery uses an increasing local timer as a "has this
	// condition held for 20 frame ticks" latch (GlobalTrigger 71 -> TriggerGroup
	// 204 sets the local timer to 0 and starts it counting up; GlobalTrigger 118
	// waits for it to read 20 and then runs TriggerGroup 309, which disables
	// both). With the increment wiped every frame the latch never completed, so
	// GlobalTrigger 71 stayed live for the rest of the level and kept resetting
	// the local timer to 0 - which is the same timer the nine-bells river
	// challenge counts down, so its on-screen timer sat at 00:00:0 for ever.
	if (ng_local_timer <= 0 && ng_local_timer_frame_increment < 0)
		ng_local_timer_frame_increment = 0;
	if (ng_global_timer <= 0 && ng_global_timer_frame_increment < 0)
		ng_global_timer_frame_increment = 0;

	NGDebugTimerTrace("post-reset");

	NGClearLaraCollisions();

	// Looping sounds (flipeffects 70/71) are progressive-action records of type
	// AZ_SOUND_SAMPLE since log 709 - see NGExecuteProgressiveAction.

	// Timers
	ng_global_timer += ng_global_timer_frame_increment;
	if (ng_global_timer < 0)
		ng_global_timer = 0;

	ng_local_timer += ng_local_timer_frame_increment;
	if (ng_local_timer < 0)
		ng_local_timer = 0;
}

// Flipeffect 270: how long a timer stays on screen (the timers themselves run on). TRNG's
// record of a timer shown, AZ_SHOW_TIMER_TRNG, counts where it is drawn - see NGTextPassRuns.
void NGCountTimerDisplays() {
	if (ng_global_timer_time_until_hide > 0 && NGRecordRuns(ng_global_timer_by_flyby))
		ng_global_timer_time_until_hide--;
	if (ng_local_timer_time_until_hide > 0 && NGRecordRuns(ng_local_timer_by_flyby))
		ng_local_timer_time_until_hide--;
}

// The band the positioner keeps clear while the letterbox bars are on (log
// 986; 1.3.0.7 0x1007ba9f..0x1007bb3d). It reads the bars' height through
// StrGlobAddress +0x200, the SDK's `DWORD *pFadeCurtain` = &ValoreFadeClip
// (0x4BF258), as a DWORD - so the word above it, ValoreMaxFadeClip (the
// bars' TARGET, this port's DestFadeScreenHeight), is the high half:
//   v = FadeScreenHeight | DestFadeScreenHeight << 16
//   band = v ? trunc((Schermo_SizeY_Reale - 1.0) * v / 256.0) + 1 : 0
// Top positions start `band` lower; bottom and centre ones are computed from
// a screen `band` shorter. With the bars only retreating (target 0) the band
// is their height + 1 and the text sits just inside them; while they have a
// target (a flyby with the "disable Lara controls" flag, a cutscene's bars)
// it is millions of pixels and the text is off the screen - TRNG's own hiding,
// followed as it behaves. The black curtain of flipeffect 367 (target 0, a
// height of up to 7800) is taller than the screen too. The DLL keeps the low
// 32 bits of _ftol's 64-bit result; here anything above 2^30 counts as "off
// the screen" (no installed target makes a band that large).
static int32_t NGTimerLetterboxBand() {
	const uint32_t v = (uint32_t)(uint16_t)FadeScreenHeight | ((uint32_t)(uint16_t)DestFadeScreenHeight << 16);
	if (!v)
		return 0;
	const double band = ((double)phd_winheight - 1.0) * (double)v / 256.0;
	return band >= (double)(1 << 30) ? (1 << 30) : (int32_t)band + 1;
}

// Where TRNG puts a text that has a position number: the positioner every NG
// screen text goes through (1.3.0.7 0x1007ba75 = AggiornaPosStringa of Paolone's
// source; y by jump table 0x1007bf1b, x and alignment by 0x1007bf47, both indexed
// position - 1) - the timers since log 822, the print strings since log 1016.
//   y: bottom (1, 6, 7)  winymax - 4 - 16 per line, in PIXELS
//      centre (3)        (winymax - font_height) / 2 - 16 * (lines / 2)
//      top (2, 4, 5)     font_height
//   x: left 4, centre winxmax / 2, right winxmax - 4
//   8 / 9: the place of the Damage= / cold bar's name
//   10 / 11: x = font_height / 4, resp. 490 - font_height / 4, in 640-units; y = 65
//      resp. 83 480-units (55 / 73 for a little text) plus font_height. The DLL
//      adds font_height - PIXELS - to the units and converts the sum (0x1007bca2),
//      which is exact at 480 lines and pushes the text down the screen above that
//      (44 units too low at 1080). An error of the original: here the units are
//      converted first.
// y is the first line's BASELINE (tomb4's PrintString). `lines` is the number of
// '\n' in the text plus one - the BLANK lines a script puts behind a text count,
// and that is how a level lifts a text off the bottom edge: Peak Pyramid's
// narration ends in six to fifteen of them. `band` is what the letterbox bars take
// (positions 1-7 only).
void NGTextPresetPlace(int32_t position, int32_t lines, int32_t band, bool little_text,
                       int32_t *out_x, int32_t *out_y, uint16_t *out_align) {
	int32_t x = 4, y = font_height + band;
	uint16_t align = 0;
	switch (position) {
		case NG_TIMER_POSITION_BOTTOM_CENTER:
		case NG_TIMER_POSITION_BOTTOM_LEFT:
		case NG_TIMER_POSITION_BOTTOM_RIGHT:
			y = phd_winymax - band - 4 - lines * 16;
			break;
		case NG_TIMER_POSITION_CENTER_CENTER:
			y = band + (phd_winymax - band - font_height) / 2 - (lines / 2) * 16;
			break;
		case NG_TIMER_POSITION_DOWN_DAMAGE_BAR:
			// 8-11 set their own y: the band does not reach them.
			S_NGBarNamePosition(false, little_text, current_damage_room_setup.org_x, current_damage_room_setup.org_y,
			                    current_damage_room_setup.size_y, &x, &y);
			break;
		case NG_TIMER_POSITION_DOWN_COLD_BAR:
			S_NGBarNamePosition(true, little_text, current_cold_water_setup.org_x, current_cold_water_setup.org_y,
			                    current_cold_water_setup.size_y, &x, &y);
			break;
		case NG_TIMER_POSITION_DOWN_LEFT_BARS:
			x = GetRenderScaleWidth(font_height / 4);
			y = GetRenderScaleHeight(little_text ? 55 : 65) + font_height;
			break;
		case NG_TIMER_POSITION_DOWN_RIGHT_BARS:
			x = GetRenderScaleWidth(490 - font_height / 4);
			y = GetRenderScaleHeight(little_text ? 73 : 83) + font_height;
			break;
		default:
			break;
	}
	switch (position) {
		case NG_TIMER_POSITION_BOTTOM_CENTER:
		case NG_TIMER_POSITION_TOP_CENTER:
		case NG_TIMER_POSITION_CENTER_CENTER:
			x = phd_winxmax / 2;
			align = FF_CENTER;
			break;
		case NG_TIMER_POSITION_TOP_RIGHT:
		case NG_TIMER_POSITION_BOTTOM_RIGHT:
			x = phd_winxmax - 4;
			align = FF_RJUSTIFY;
			break;
		default:
			break;
	}
	*out_x = x;
	*out_y = y;
	*out_align = align;
}

void NGDrawTimer(int32_t timer, NGTimerPosition timer_position, int32_t timer_time_until_hide) {
	if (timer_time_until_hide != 0) {
		if (timer_position != NG_TIMER_POSITION_INVISIBLE) {
			char format_buffer[80];
			int32_t remainder = timer % 30;
			int32_t seconds = timer / 30;

			snprintf(format_buffer, sizeof(format_buffer), "%.2d:%.2d:%.1d", seconds / 60, seconds % 60, (334 * (remainder)) / 1000);

			int32_t x, y;
			uint16_t align;
			// Not followed: the "little" row of positions 8-11 - a timer's record
			// has no little flag.
			NGTextPresetPlace((int32_t)timer_position, 1, NGTimerLetterboxBand(), false, &x, &y, &align);
			// A band taller than the screen puts it out of sight (TRNG's hiding).
			if (y > -font_height && y < phd_winheight + font_height)
				PrintString(x, y, 0, format_buffer, align);
		}
	}
}

void NGDrawPhase() {
	NGStandbyDraw();
	if (ng_script_is_trng)
		NGDemoDraw();

	// T4P_DEBUG_FADE_CLIP="<gc>:<height>[,<speed>];..." (log 986): SetFadeClip at
	// that GlobalCounter - the letterbox bars without a flyby (whose timers
	// this port hides anyway), for the positioner's band.
	if (const char *fc = T4P_GETENV("T4P_DEBUG_FADE_CLIP")) {
		static int32_t fc_done = 0;
		int32_t index = 0;
		for (const char *p = fc; *p;) {
			int32_t gc = 0, height = 0, speed = 1, used = 0;
			const int32_t got = sscanf(p, "%d:%d%n,%d%n", &gc, &height, &used, &speed, &used);
			if (got < 2 || used <= 0)
				break;
			if (index >= fc_done && (int32_t)GlobalCounter >= gc) {
				SetFadeClip((int16_t)height, (int16_t)speed);
				fc_done = index + 1;
				fprintf(stderr, "T4P_DEBUG_FADE_CLIP: gc=%u SetFadeClip(%d, %d) - now %d, target %d\n",
				        (uint32_t)GlobalCounter, height, speed, (int32_t)FadeScreenHeight, (int32_t)DestFadeScreenHeight);
				fflush(stderr);
			}
			p += used;
			if (*p == ';')
				p++;
			index++;
		}
	}

	// Everything this function PRINTS is one of TRNG's on-screen records (NGRecordRuns).
	// The countdowns below step on all the same: TRNG steps their records elsewhere, in
	// every frame.
	const bool draw_hud = NGGetDrawState() != NG_DRAW_STATE_BLANK;

	// Action 52's countdown - TRNG's record type 0x24, stepped every frame by
	// 0x10052890 (1.3.0.7): it shows the item's RAW, SIGNED timer (ITEM+0x26)
	// for at least its first 30 frames (+4, set by the action at 0x1003fb38),
	// and after that until the timer is exactly 0 or -1. So a NEGATIVE timer -
	// TR4's "count up to activation" form - is shown with its sign: TR
	// Requiem's final run to the Grail reads -314.3 (log 663). The text is
	// then printed as an ordinary print-string record with the CURRENT
	// flip-66 style (0x100754c4), which is why it sits wherever the level last
	// put its print strings.
	// Every countdown in slot order, each into the one buffer: the last one
	// processed is the one printed (see NGCountdownDisplay).
	char format_buffer[64];
	format_buffer[0] = 0;
	ng_countdown_shown = -1;
	for (int32_t slot = 0; slot < ng_countdown_count; slot++) {
		NGCountdownDisplay *countdown = &ng_countdowns[slot];
		if (countdown->item < 0)
			continue;
		ITEM_INFO *time_tracker_item = T4PlusGetItemInfoForID(countdown->item);
		if (!time_tracker_item) {
			countdown->item = -1;
		} else if (countdown->remaining_until_timeout == 0 &&
		           (time_tracker_item->timer == 0 || time_tracker_item->timer == -1)) {
			countdown->item = -1;
		} else {
			if (countdown->remaining_until_timeout > 0)
				countdown->remaining_until_timeout--;

			const NGTimerTrackerType timer_tracker_type = countdown->type;
			const int32_t t = time_tracker_item->timer;
			switch (timer_tracker_type) {
				case TTT_ONLY_SHOW_SECONDS:
					snprintf(format_buffer, sizeof(format_buffer), "%d", t / 30);
					break;
				case TTT_SECONDS_WITH_THREE_NOUGHTS:
					snprintf(format_buffer, sizeof(format_buffer), "%03d", t / 30);
					break;
				case TTT_SECONDS_AND_ONE_DECIMAL_POINT_SEPERATOR:
				case TTT_SECONDS_AND_ONE_DECIMAL_COLON_SEPERATOR:
					snprintf(format_buffer, sizeof(format_buffer), "%0.1f", (double)((float)t / 30.0F));
					break;
				case TTT_SECONDS_AND_TWO_DECIMAL_POINT_SEPERATOR:
				case TTT_SECONDS_AND_TWO_DECIMAL_COLON_SEPERATOR:
					snprintf(format_buffer, sizeof(format_buffer), "%0.2f", (double)((float)t / 30.0F));
					break;
				default:
					// TRNG's table has six formats (0x1015fa28); a larger
					// (E) skips the formatting (0x52a38) - this record then
					// prints nothing of its own.
					continue;
			}
			// Formats 3 and 4 turn the FIRST '.' into ':' (0x100529cf).
			if (timer_tracker_type == TTT_SECONDS_AND_ONE_DECIMAL_COLON_SEPERATOR ||
			    timer_tracker_type == TTT_SECONDS_AND_TWO_DECIMAL_COLON_SEPERATOR) {
				if (char *dot = strchr(format_buffer, '.'))
					*dot = ':';
			}
			ng_countdown_shown = slot;
		}
	}
	if (draw_hud && NGRecordRuns(false) && format_buffer[0]) {
		// The countdown's record is placed again every frame it is shown (TRNG's
		// source: the external-string routine ends in AggiornaPosStringa).
		const NG_PRINT_STYLE countdown_style = NGCurrentPrintStyle();
		if (!NGTextBlinkHidden(NULL, countdown_style.blink))
			NGDrawPrintStringText(format_buffer, countdown_style);
	}
	// T4P_DEBUG_COUNTDOWN=1: a line whenever the countdown on screen changes.
	static int32_t last_shown_item = -2;
	const int32_t shown_item = ng_countdown_shown >= 0 ? ng_countdowns[ng_countdown_shown].item : -1;
	if (shown_item != last_shown_item && T4P_GETENV("T4P_DEBUG_COUNTDOWN")) {
		int32_t live = 0;
		for (int32_t i = 0; i < ng_countdown_count; i++)
			live += ng_countdowns[i].item >= 0;
		fprintf(stderr, "NG_COUNTDOWN: gc=%u shows item %d (slot %d, %d live) text \"%s\"\n",
		        (uint32_t)GlobalCounter, shown_item, ng_countdown_shown, live, shown_item >= 0 ? format_buffer : "");
		fflush(stderr);
	}
	last_shown_item = shown_item;

	// Timers
	if (draw_hud && NGRecordRuns(ng_local_timer_by_flyby))
		NGDrawTimer(ng_local_timer, ng_local_timer_position, ng_local_timer_time_until_hide);
	if (draw_hud && NGRecordRuns(ng_global_timer_by_flyby))
		NGDrawTimer(ng_global_timer, ng_global_timer_position, ng_global_timer_time_until_hide);

	// TRNG keypad: the typed digits (and, a T4Plus addition, the selected
	// key). Not gated on draw_hud - input is stolen while the pad is up, so
	// the idle flyby cannot start over it.
	NGKeypadDraw();
}

bool NGIsItemFrozen(uint32_t item_num) {
	if ((uint16_t)(ng_items_extradata[item_num].frozen_ticks) > 0) {
		return true;
	}

	return false;
}

int32_t NGGetItemFrozenTimer(uint32_t item_num) {
	return ng_items_extradata[item_num].frozen_ticks;
}

void NGSetItemFreezeTimer(uint32_t item_num, uint32_t ticks) {
	// TEMP DEBUG (smoke repro): backtrace whoever freezes a watched item.
	if (const char* dbg_watch = T4P_GETENV("T4P_DEBUG_WATCH_ITEM")) {
		char needle[16];
		snprintf(needle, sizeof(needle), ",%u,", item_num);
		char haystack[256];
		snprintf(haystack, sizeof(haystack), ",%s,", dbg_watch);
		if (strstr(haystack, needle)) {
			fprintf(stderr, "WATCH: NGSetItemFreezeTimer(%u, %u)\n", item_num, ticks);
#ifdef __APPLE__
			void* frames[16];
			int32_t frame_count = backtrace(frames, 16);
			backtrace_symbols_fd(frames, frame_count, fileno(stderr));
#endif
			fflush(stderr);
		}
	}

	ng_items_extradata[item_num].frozen_ticks = ticks;
}

// ---------------------------------------------------------------------------
// NG action 59 (E)=2/3: the progressive thaw.
//
// Transcribed from Tomb_NextGeneration.dll. Action 59 (handler 0x1004000a)
// does NOT unfreeze for (E) 2 or 3 - it allocates a progressive-action record
// of type 0x31 {counter 0x78, (E), item, amplitude 0xf, item->pos.y_pos} and
// returns. The per-record tick (0x1004dd14, reached from the progressive-action
// dispatcher at 0x1004c6a9 via table 0x10052a4e indexed by type-1) then runs:
//
//   if (counter != 0xffff) counter--;
//   if (counter == 0) {                     // expiry
//       free the record;
//       if ((E) == 3) { SoundEffect(105, &item->pos, 2);
//                       TriggerExplosionSparks(x,y,z,3,-2,0,room);
//                       3x TriggerExplosionSparks(x,y,z,3,-1,0,room); }
//       remove the item from the freeze table;
//       item->pos.y_pos = saved_y;
//   } else {                                // one shake frame
//       x += rnd(A/2) - A/4;  z += rnd(A/2) - A/4;      // A = 15 -> [-3,+3]
//       SoundEffect(shake_sfx, &item->pos, 2);
//       if (y != saved_y) y = saved_y; else y -= rnd(A);
//   }
//
// So (E) reads: 0 = unfreeze now, 1 = unfreeze now + explode, 2 = shake for
// four seconds then unfreeze, 3 = shake then unfreeze + explode. Movement At
// The Monastery uses (E)=2 on nine ambush enemies at once (three harpies, three
// dogs, two crocodiles and an SAS) - they are meant to tremble for four seconds
// before coming alive, which is why unfreezing them instantly looked wrong.
//
// ONE DELIBERATE DEVIATION, flagged rather than hidden: the per-shake sound id
// is not a constant. TRNG reads it from a 16-entry sound table
// (*(WORD*)(<zone> + 0xec4)), whose default is initialised to 0 at 0x100bb054
// and which NOTHING in the DLL ever writes - no Customize= command reaches it,
// so for every level in this corpus it stays 0. Rather than blast sample 0 at
// thirty calls a second per item on the strength of a table entry that is
// plainly an unset placeholder, 0 is treated as "no sound". Set
// T4P_DEBUG_THAW_SFX to hear a specific id if this ever needs revisiting.
void NGScheduleItemThaw(uint32_t item_num, uint16_t effect) {
	ITEM_INFO* item = T4PlusGetItemInfoForID(item_num);
	if (!item) {
		NGLog(NG_LOG_TYPE_ERROR, "NGScheduleItemThaw: no such moveable %u", item_num);
		return;
	}

	ng_items_extradata[item_num].thaw_ticks = NG_THAW_TICKS;
	ng_items_extradata[item_num].thaw_effect = effect;
	ng_items_extradata[item_num].thaw_base_y = item->pos.y_pos;

	if (T4P_GETENV("T4P_DEBUG_THAW")) {
		fprintf(stderr, "THAW: scheduled item %u (obj %d) effect=%u base_y=%d\n",
		        item_num, (int32_t)item->object_number, effect, item->pos.y_pos);
		fflush(stderr);
	}
}

int32_t NGGetThawingItemCount() {
	int32_t count = 0;
	for (int32_t i = 0; i < level_items; i++) {
		if (ng_items_extradata[i].thaw_ticks > 0) {
			count++;
		}
	}
	return count;
}

bool NGGetThawSaveData(int32_t index, uint16_t* out_item, uint16_t* out_ticks,
                       uint16_t* out_effect, int32_t* out_base_y) {
	int32_t seen = 0;
	for (int32_t i = 0; i < level_items; i++) {
		if (ng_items_extradata[i].thaw_ticks == 0) {
			continue;
		}
		if (seen++ != index) {
			continue;
		}
		*out_item = (uint16_t)i;
		*out_ticks = ng_items_extradata[i].thaw_ticks;
		*out_effect = ng_items_extradata[i].thaw_effect;
		*out_base_y = ng_items_extradata[i].thaw_base_y;
		return true;
	}
	return false;
}

void NGRestoreItemThaw(uint32_t item_num, uint16_t ticks, uint16_t effect, int32_t base_y) {
	ng_items_extradata[item_num].thaw_ticks = ticks;
	ng_items_extradata[item_num].thaw_effect = effect;
	ng_items_extradata[item_num].thaw_base_y = base_y;
}

// One frame of the shake, or the expiry. Mirrors 0x1004dd14 exactly, including
// the order: decrement first, and treat reaching zero as the expiry frame (so a
// 120 record shakes 119 times and thaws on the 120th).
static void NGHandleItemThaw(int32_t item_num) {
	NG_ITEM_EXTRADATA* extra = &ng_items_extradata[item_num];
	ITEM_INFO* item = T4PlusGetItemInfoForID(item_num);
	if (!item) {
		extra->thaw_ticks = 0;
		return;
	}

	extra->thaw_ticks--;

	if (extra->thaw_ticks == 0) {
		if (extra->thaw_effect == 3) {
			SoundEffect(105, &item->pos, 2);
			TriggerExplosionSparks(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
			                       3, -2, 0, item->room_number);
			for (int32_t i = 0; i < 3; i++) {
				TriggerExplosionSparks(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
				                       3, -1, 0, item->room_number);
			}
		}

		NGSetItemFreezeTimer(item_num, 0);
		item->pos.y_pos = extra->thaw_base_y;

		if (T4P_GETENV("T4P_DEBUG_THAW")) {
			fprintf(stderr, "THAW: item %d thawed (effect=%u)\n", item_num, extra->thaw_effect);
			fflush(stderr);
		}
		return;
	}

	const int32_t amplitude = NG_THAW_SHAKE_AMPLITUDE;
	item->pos.x_pos += (GetRandomControl() % (amplitude / 2)) - (amplitude / 4);
	item->pos.z_pos += (GetRandomControl() % (amplitude / 2)) - (amplitude / 4);

	int32_t shake_sfx = 0;
	if (const char* forced = T4P_GETENV("T4P_DEBUG_THAW_SFX")) {
		shake_sfx = atoi(forced);
	}
	if (shake_sfx > 0) {
		SoundEffect(shake_sfx, &item->pos, 2);
	}

	if (item->pos.y_pos != extra->thaw_base_y) {
		item->pos.y_pos = extra->thaw_base_y;
	} else {
		item->pos.y_pos -= GetRandomControl() % amplitude;
	}

	// The shake is the whole point of (E)=2/3, so make it measurable rather
	// than something to squint at: dumping the remaining ticks with the live
	// offsets is what confirms 119 shake frames and a thaw on the 120th.
	if (T4P_GETENV("T4P_DEBUG_THAW")) {
		fprintf(stderr, "THAW-TICK: item %d ticks_left=%u dx=%d dy=%d dz=%d\n",
		        item_num, extra->thaw_ticks,
		        item->pos.x_pos, item->pos.y_pos - extra->thaw_base_y, item->pos.z_pos);
		fflush(stderr);
	}
}

// Items

int16_t NGGetItemHorizontalMovementAngle(uint32_t item_num) {
	return ng_items_extradata[item_num].movement_info.move_horizontal_angle;
}

int32_t NGGetItemHorizontalMovementRemainingUnits(uint32_t item_num) {
	return ng_items_extradata[item_num].movement_info.move_horizontal_remaining_units;
}

int32_t NGGetItemVerticalMovementRemainingUnits(uint32_t item_num) {
	return ng_items_extradata[item_num].movement_info.move_vertical_remaining_units;
}

void NGSetItemVerticalMovementRemainingUnits(uint32_t item_num, int32_t units) {
	ng_items_extradata[item_num].movement_info.move_vertical_remaining_units = units;
}

int32_t NGGetItemHorizontalMovementRepeatUnits(uint32_t item_num) {
	return ng_items_extradata[item_num].movement_info.move_horizontal_repeat_units;
}

int32_t NGGetItemVerticalMovementRepeatUnits(uint32_t item_num) {
	return ng_items_extradata[item_num].movement_info.move_vertical_repeat_units;
}

void NGSetItemVerticalMovementRepeatUnits(uint32_t item_num, int32_t units) {
	ng_items_extradata[item_num].movement_info.move_vertical_repeat_units = units;
}

int32_t NGGetItemHorizontalMovementSpeed(uint32_t item_num) {
	return ng_items_extradata[item_num].movement_info.horizontal_movement_speed;
}

int32_t NGGetItemVerticalMovementSpeed(uint32_t item_num) {
	return ng_items_extradata[item_num].movement_info.vertical_movement_speed;
}

void NGSetItemVerticalMovementSpeed(uint32_t item_num, uint32_t movement_speed) {
	ng_items_extradata[item_num].movement_info.vertical_movement_speed = movement_speed;
}

int32_t NGGetItemMovementInProgressSound(uint32_t item_num) {
	return ng_items_extradata[item_num].movement_info.movement_in_progress_sound;
}

void NGSetItemMovementInProgressSound(uint32_t item_num, int32_t sound_effect_id) {
	ng_items_extradata[item_num].movement_info.movement_in_progress_sound = sound_effect_id;
}

int32_t NGGetItemMovementFinishedSound(uint32_t item_num) {
	return ng_items_extradata[item_num].movement_info.movement_finished_sound;
}

void NGSetItemMovementFinishedSound(uint32_t item_num, int32_t sound_effect_id) {
	ng_items_extradata[item_num].movement_info.movement_finished_sound = sound_effect_id;
}

bool NGGetItemMovementTriggerHeavyAtEnd(uint32_t item_num) {
	return ng_items_extradata[item_num].movement_info.trigger_heavy_at_end;
}

void NGSetItemMovementTriggerHeavyAtEnd(uint32_t item_num, bool trigger_heavy_at_end) {
	ng_items_extradata[item_num].movement_info.trigger_heavy_at_end = trigger_heavy_at_end;
}

bool NGGetItemMovementTriggerNormalWhenMoving(uint32_t item_num) {
	return ng_items_extradata[item_num].movement_info.trigger_normal_when_moving;
}

void NGSetItemMovementTriggerNormalWhenMoving(uint32_t item_num, bool trigger_normal_when_moving) {
	ng_items_extradata[item_num].movement_info.trigger_normal_when_moving = trigger_normal_when_moving;
}

bool NGGetItemMovementTriggerHeavyWhenMoving(uint32_t item_num) {
	return ng_items_extradata[item_num].movement_info.trigger_heavy_when_moving;
}

void NGSetItemMovementTriggerHeavyWhenMoving(uint32_t item_num, bool trigger_heavy_when_moving) {
	ng_items_extradata[item_num].movement_info.trigger_heavy_when_moving = trigger_heavy_when_moving;
}

void NGSetItemMovementIgnoreFloorCollision(uint32_t item_num, bool ignore_floor_collision) {
	ng_items_extradata[item_num].movement_info.ignore_floor_collision = ignore_floor_collision;
}


// Statics

//
int32_t NGGetStaticVerticalMovementRemainingUnits(uint32_t static_num) {
	return ng_statics_movement_info[static_num].move_vertical_remaining_units;
}

void NGSetStaticVerticalMovementRemainingUnits(uint32_t static_num, int32_t units) {
	ng_statics_movement_info[static_num].move_vertical_remaining_units = units;
}

int32_t NGGetStaticHorizontalMovementRepeatUnits(uint32_t static_num) {
	return ng_statics_movement_info[static_num].move_horizontal_repeat_units;
}

int32_t NGGetStaticVerticalMovementRepeatUnits(uint32_t static_num) {
	return ng_statics_movement_info[static_num].move_vertical_repeat_units;
}

int32_t NGGetStaticVerticalMovementSpeed(uint32_t static_num) {
	return ng_statics_movement_info[static_num].vertical_movement_speed;
}

void NGSetStaticVerticalMovementSpeed(uint32_t static_num, uint32_t movement_speed) {
	ng_statics_movement_info[static_num].vertical_movement_speed = movement_speed;
}

int32_t NGGetStaticMovementInProgressSound(uint32_t static_num) {
	return ng_statics_movement_info[static_num].movement_in_progress_sound;
}

void NGSetStaticMovementInProgressSound(uint32_t static_num, int32_t sound_effect_id) {
	ng_statics_movement_info[static_num].movement_in_progress_sound = sound_effect_id;
}

int32_t NGGetStaticMovementFinishedSound(uint32_t static_num) {
	return ng_statics_movement_info[static_num].movement_finished_sound;
}

void NGSetStaticMovementFinishedSound(uint32_t static_num, int32_t sound_effect_id) {
	ng_statics_movement_info[static_num].movement_finished_sound = sound_effect_id;
}

bool NGGetStaticMovementTriggerHeavyAtEnd(uint32_t static_num) {
	return ng_statics_movement_info[static_num].trigger_heavy_at_end;
}

void NGSetStaticMovementTriggerHeavyAtEnd(uint32_t static_num, bool trigger_heavy_at_end) {
	ng_statics_movement_info[static_num].trigger_heavy_at_end = trigger_heavy_at_end;
}

bool NGGetStaticMovementTriggerNormalWhenMoving(uint32_t static_num) {
	return ng_statics_movement_info[static_num].trigger_normal_when_moving;
}

void NGSetStaticMovementTriggerNormalWhenMoving(uint32_t static_num, bool trigger_normal_when_moving) {
	ng_statics_movement_info[static_num].trigger_normal_when_moving = trigger_normal_when_moving;
}

bool NGGetStaticMovementTriggerHeavyWhenMoving(uint32_t static_num) {
	return ng_statics_movement_info[static_num].trigger_heavy_when_moving;
}

void NGSetStaticMovementTriggerHeavyWhenMoving(uint32_t static_num, bool trigger_heavy_when_moving) {
	ng_statics_movement_info[static_num].trigger_heavy_when_moving = trigger_heavy_when_moving;
}

//

bool NGIsItemCollisionDisabled(uint32_t item_num) {
	return ng_items_extradata[item_num].collison_disabled;
}

void NGDisableItemCollision(uint32_t item_num) {
	ng_items_extradata[item_num].collison_disabled = true;
}

void NGEnableItemCollision(uint32_t item_num) {
	ng_items_extradata[item_num].collison_disabled = false;
}

void NGToggleItemMeshVisibilityMaskBit(uint32_t item_num, uint32_t mask_bit, bool enabled) {
	ITEM_INFO *item = T4PlusGetItemInfoForID(item_num);
	if (!item) {
		return;
	}

	if (enabled)
		item->mesh_bits |= (1u << (mask_bit & 31));
	else
		item->mesh_bits &= ~(1u << (mask_bit & 31));
}

// An organizer id arrives as a 16-bit trigger parameter; the state table has
// MAX_NG_ORGANIZERS entries. The three accessors refuse anything outside it.
void NGToggleOrganizer(int32_t organizer_id, bool is_enabled) {
	if (organizer_id < 0 || organizer_id >= MAX_NG_ORGANIZERS)
		return;
	if (is_enabled && !ng_organizer_states[organizer_id].is_enabled)
		ng_organizer_states[organizer_id].clock_shift = 0;   // its wait starts by the clock as it is now
	ng_organizer_states[organizer_id].is_enabled = is_enabled;
}

bool NGIsOrganizerEnabled(int32_t organizer_id) {
	if (organizer_id < 0 || organizer_id >= MAX_NG_ORGANIZERS)
		return false;
	return ng_organizer_states[organizer_id].is_enabled;
}

void NGResetOrganizer(int32_t organizer_id) {
	if (organizer_id < 0 || organizer_id >= MAX_NG_ORGANIZERS)
		return;
	// "From the beginning" means both halves of the schedule position.
	ng_organizer_states[organizer_id].current_tick = 0;
	ng_organizer_states[organizer_id].next_appointment = 0;
	ng_organizer_states[organizer_id].clock_shift = 0;
}

extern bool NGIsTriggerGroupContinuous(int32_t trigger_group_id) {
	return ng_trigger_group_states[trigger_group_id].continuous;
}

extern void NGSetTriggerGroupContinuous(int32_t trigger_group_id, bool is_continuous) {
	ng_trigger_group_states[trigger_group_id].continuous = is_continuous;
}

void NGSetDisplayTimerForMoveableWithType(int32_t item_id, NGTimerTrackerType new_timer_tracker_type) {
	if (item_id < 0)
		return;
	// An item that already has a countdown: nothing (0x1003fab8..0x1003fb05).
	int32_t free_slot = -1;
	for (int32_t i = 0; i < ng_countdown_count; i++) {
		if (ng_countdowns[i].item == item_id)
			return;
		if (free_slot < 0 && ng_countdowns[i].item < 0)
			free_slot = i;
	}
	if (free_slot < 0) {
		if (ng_countdown_count >= NG_MAX_COUNTDOWN_DISPLAYS) {
			NGLog(NG_LOG_TYPE_ERROR, "Action 52: more than %d countdowns at once - item %d gets none", NG_MAX_COUNTDOWN_DISPLAYS, item_id);
			return;
		}
		free_slot = ng_countdown_count++;
	}
	NGCountdownDisplay *countdown = &ng_countdowns[free_slot];
	countdown->item = item_id;
	countdown->type = new_timer_tracker_type;
	// The record's +4 (0x1003fb38): shown for at least 30 frames regardless.
	countdown->remaining_until_timeout = TIMER_TRACKER_TIMEOUT;
	if ((int32_t)new_timer_tracker_type > (int32_t)TTT_SECONDS_WITH_THREE_NOUGHTS) {
		NGLog(NG_LOG_TYPE_ERROR, "Action 52: countdown format %d is outside TRNG's six (0-5)", (int32_t)new_timer_tracker_type);
	}
}

// The countdowns a save keeps, one a call (log 1051).
bool NGGetDisplayTimerState(int32_t *slot, int32_t* item_id, uint16_t* timer_type, uint16_t* remaining_timeout) {
	for (; *slot < ng_countdown_count; (*slot)++) {
		const NGCountdownDisplay &countdown = ng_countdowns[*slot];
		if (countdown.item < 0)
			continue;
		*item_id = countdown.item;
		*timer_type = (uint16_t)countdown.type;
		*remaining_timeout = (uint16_t)countdown.remaining_until_timeout;
		return true;
	}
	return false;
}

void NGRestoreDisplayTimerState(int32_t item_id, uint16_t timer_type, uint16_t remaining_timeout) {
	// Straight assignment, NOT NGSetDisplayTimerForMoveableWithType: the saved
	// values are the state as it was, and the draw site re-checks that the
	// item exists every frame anyway. Called once per type-0x24 record of the
	// save, in its order, after NGSetupLevelExtraState emptied the list - so a
	// Windows save holding several countdowns brings them all back.
	if (item_id < 0)
		return;
	for (int32_t i = 0; i < ng_countdown_count; i++) {
		if (ng_countdowns[i].item == item_id)
			return;
	}
	if (ng_countdown_count >= NG_MAX_COUNTDOWN_DISPLAYS)
		return;
	NGCountdownDisplay *countdown = &ng_countdowns[ng_countdown_count++];
	countdown->item = item_id;
	countdown->type = (NGTimerTrackerType)timer_type;
	countdown->remaining_until_timeout = remaining_timeout;
}

bool NGGetTimerDisplayState(int16_t* global_inc, uint16_t* global_pos, int32_t* global_hide,
                            int16_t* local_inc, uint16_t* local_pos, int32_t* local_hide) {
	if (ng_global_timer_frame_increment == 0 && ng_local_timer_frame_increment == 0 &&
	        ng_global_timer_position == NG_TIMER_POSITION_INVISIBLE &&
	        ng_local_timer_position == NG_TIMER_POSITION_INVISIBLE &&
	        ng_global_timer_time_until_hide == 0 && ng_local_timer_time_until_hide == 0) {
		return false;   // everything default; nothing to say
	}
	*global_inc = ng_global_timer_frame_increment;
	*global_pos = (uint16_t)ng_global_timer_position;
	*global_hide = ng_global_timer_time_until_hide;
	*local_inc = ng_local_timer_frame_increment;
	*local_pos = (uint16_t)ng_local_timer_position;
	*local_hide = ng_local_timer_time_until_hide;
	return true;
}

void NGRestoreTimerRunState(bool global_timer, int16_t increment) {
	if (global_timer) {
		ng_global_timer_frame_increment = (int8_t)increment;
	} else {
		ng_local_timer_frame_increment = (int8_t)increment;
	}
}

void NGRestoreTimerShowState(bool global_timer, uint16_t position, int32_t hide) {
	if (global_timer) {
		ng_global_timer_position = (NGTimerPosition)position;
		ng_global_timer_time_until_hide = hide;
	} else {
		ng_local_timer_position = (NGTimerPosition)position;
		ng_local_timer_time_until_hide = hide;
	}
}

#if T4P_LEGACY_SAVES
void NGRestoreTimerDisplayState(int16_t global_inc, uint16_t global_pos, int32_t global_hide,
                                int16_t local_inc, uint16_t local_pos, int32_t local_hide) {
	ng_global_timer_frame_increment = (int8_t)global_inc;
	ng_global_timer_position = (NGTimerPosition)global_pos;
	ng_global_timer_time_until_hide = global_hide;
	ng_local_timer_frame_increment = (int8_t)local_inc;
	ng_local_timer_position = (NGTimerPosition)local_pos;
	ng_local_timer_time_until_hide = local_hide;
}
#endif

extern void NGSetFadeOverride(int32_t item_id, int16_t fade_override) {
	ng_items_extradata[item_id].fade_override = fade_override;
}

extern int16_t NGGetFadeOverride(int32_t item_id) {
	if (!ng_items_extradata || item_id < 0 || item_id >= ITEM_COUNT)
		return 0;
	return ng_items_extradata[item_id].fade_override;
}

void NGSetupLevelExtraState() {
	ng_camera_target_id = NO_ITEM;

	ng_lara_infinite_air = false;
	ng_super_binoculars = false;

	// Animation
	ng_animation_target_item = -1;
	ng_animation_target_test_position = -1;
	ng_animation_trigger_group_in_progress = -1;   // InizializzaStartLivello (0x100b40f5)
	NGAnimationSlotsStartLevel();

	// Timers
	ng_global_timer = 0;
	ng_global_timer_frame_increment = 0;
	ng_global_timer_position = NG_TIMER_POSITION_INVISIBLE;
	ng_global_timer_time_until_hide = 0;
	ng_global_timer_by_flyby = false;

	ng_local_timer = 0;
	ng_local_timer_frame_increment = 0;
	ng_local_timer_position = NG_TIMER_POSITION_INVISIBLE;
	ng_local_timer_time_until_hide = 0;
	ng_local_timer_by_flyby = false;

	// Level
	pending_level_load_timer = -1;
	pending_level_load_id = 0;

	// Variables
	ng_current_value = 0;
	// ng_selected_item_index / ng_selected_slot_index / ng_selected_animation_index
	// are NOT reset here, and
	// ng_selected_inventory_item_memory is not reset further down (log 724,
	// review round 2 entry 7). In Tomb_NextGeneration.dll they are plain
	// globals at 0x1036c19c / 0x1036c1a0 / 0x1036c1a2 / 0x1036c1a4 (named by the savegame
	// memory-zone table 0x1014d010, fields 0x02, 0x54 and 0x55; log 1187), and the whole DLL
	// touches each from exactly three places: the memory reader 0x10020945,
	// the memory writer 0x1009baa4, and the trigger that sets it. No level
	// load resets them and no savegame chunk carries them - they keep their
	// value until the program ends, and start at 0. This port zeroed them at
	// every level load; "not saved" was already the original's behaviour.

	// The Global variables too, as TRNG does at every level start (the whole
	// 0x388-byte block: 1.3.0.7 0x100b415e, 1.2.2.6 0x10086d3a). What carries
	// them over an ordinary level change is the hub's Lara block and over a load
	// the file's chunk 0x8038, both read after this. A Reset-Hub level change
	// has emptied the hub, so there - and in a new game - they start from zero
	// (the port's ruling, log 1027; until then the port kept these three).
	ng_global_alfa = 0;
	ng_global_beta = 0;
	ng_global_delta = 0;

	ng_local_alfa = 0;
	ng_local_beta = 0;
	ng_local_delta = 0;
	ng_last_input_number = 0;
	ng_disabled_skills = 0;   // 0x1004a541: `and [skills], 0xfffc` at level init

	for (int32_t i = 0; i < STORE_VARIABLE_COUNT; i++) {
		ng_store_variables[i] = 0;
	}

	memset(ng_last_text_input, 0x00, REGULAR_TEXT_BUFFER_SIZE);

	memset(ng_string1, 0x00, REGULAR_TEXT_BUFFER_SIZE);
	memset(ng_string2, 0x00, REGULAR_TEXT_BUFFER_SIZE);
	memset(ng_string3, 0x00, REGULAR_TEXT_BUFFER_SIZE);
	memset(ng_string4, 0x00, REGULAR_TEXT_BUFFER_SIZE);

	memset(ng_text_big, 0x00, BIG_TEXT_ROOM_SIZE);

	// Visual. The default; a hide of flipeffect 54 that a level change carries is put back by
	// NGCarryHiddenScreen (trng.cpp, log 885).
	ng_drawing_state = NG_DRAW_STATE_ACTIVE;

	// Inventory (ng_selected_inventory_item_memory: see the note at "Variables" above)
	ng_used_large_medipack = false;
	ng_used_small_medipack = false;

	// Custom bars (BAR_CUSTOM1..4) - hidden until a flipeffect 331 shows one.
	NGCustomBarReset();

	// Action 52's countdowns
	NGResetCountdownDisplays();

	// Items
	ng_items_extradata = (NG_ITEM_EXTRADATA*)game_malloc(ITEM_COUNT * sizeof(NG_ITEM_EXTRADATA));
	for (int32_t i = 0; i < ITEM_COUNT; i++) {
		NGResetItemExtraData(i);
	}

	// Statics
	ng_statics_movement_info = (NG_MOVEMENT_INFO*)game_malloc(NG_STATIC_ID_TABLE_SIZE * sizeof(NG_MOVEMENT_INFO));
	for (int32_t i = 0; i < NG_STATIC_ID_TABLE_SIZE; i++) {
		NGResetMovementInfo(&ng_statics_movement_info[i]);
	}

	// Remember pristine static mesh state so moved statics can be saved (0x8022).
	NGSnapshotRoomMeshes();

	// Records
	NG_LEVEL_RECORD_DATA *current_record_data = ng_levels[gfCurrentLevel].records;

	// Global triggers
	{
		for (int32_t i = 0; i < MAX_NG_GLOBAL_TRIGGER_ID; i++) {
			ng_global_trigger_states[i].is_disabled = false;
			ng_global_trigger_states[i].is_halted = false;
		}

		if (current_record_data) {
			int32_t global_trigger_count = current_record_data->global_trigger_count;
			for (int32_t i = 0; i < global_trigger_count; i++) {
				NG_GLOBAL_TRIGGER* global_trigger = &current_record_data->global_trigger_table[i].record;
				int32_t record_id = current_record_data->global_trigger_table[i].record_id;
				if (global_trigger->flags != 0xffff) {
					if (global_trigger->flags & FGT_DISABLED) {
						ng_global_trigger_states[record_id].is_disabled = true;
					}
				}
			}
		}
	}

	// Trigger groups
	{
		for (int32_t i = 0; i < MAX_NG_TRIGGER_GROUP_ID; i++) {
			ng_trigger_group_states[i].continuous = false;
			ng_trigger_group_states[i].one_shot = false;
		}
	}

	// Organizers
	{
		ng_game_counter = 0;
		for (int32_t i = 0; i < MAX_NG_ORGANIZERS; i++) {
			ng_organizer_states[i].is_enabled = false;
			ng_organizer_states[i].current_tick = 0;
			ng_organizer_states[i].next_appointment = 0;
			ng_organizer_states[i].clock_shift = 0;
		}

		if (current_record_data) {
			int32_t organizer_count = current_record_data->organizer_count;
			if (T4P_GETENV("T4P_DEBUG_ORGANIZER_INIT_TRACE")) {
				fprintf(stderr, "ORGANIZER_INIT_TRACE: level=%d organizer_count=%d\n", gfCurrentLevel, organizer_count);
			}
			for (int32_t i = 0; i < organizer_count; i++) {
				NG_ORGANIZER* organizer = &current_record_data->organizer_table[i].record;
				int32_t record_id = current_record_data->organizer_table[i].record_id;
				if (T4P_GETENV("T4P_DEBUG_ORGANIZER_INIT_TRACE")) {
					fprintf(stderr, "  slot=%d record_id=%d flags=%#x appointment_count=%u\n",
					        i, record_id, organizer->flags, organizer->appointment_count);
				}
				// FO_ENABLED. An IGNORE flags word is already 0 (the parser,
				// NGReadNGGameflowInfo); the old `!= 0xffff` test on this int16_t
				// could never be false (log 986: a dead test, no change).
				if (organizer->flags & 0x0001) {
					ng_organizer_states[record_id].is_enabled = true;
				}
			}
			if (T4P_GETENV("T4P_DEBUG_ORGANIZER_INIT_TRACE")) {
				fprintf(stderr, "ORGANIZER_INIT_TRACE: organizer 10 is_enabled=%d after init\n",
				        (int32_t)ng_organizer_states[10].is_enabled);
				fflush(stderr);
			}
		}
	}



	// Input lock and simulator
	ng_input_to_simulate = 0;
	ng_input_to_disable = 0;
	ng_single_input_to_simulate = 0;
	CutsceneLevelReset();

	ng_lara_moveable_collision_size = 0;
	ng_lara_static_collision_size = 0;

	// Damage
	lara_damage_resistence = 1000;

	// Inventory
	ng_used_large_medipack = false;
	ng_used_small_medipack = false;
}

void NGFrameFinishExtraState() {
	// Savegame
	ng_loaded_savegame = false;
	ng_after_reloading_variables = false;
}
// --- savegame support for in-flight NG item movement (T4Plus chunk 0x8445) ---
//
// NG_ITEM_EXTRADATA's own comment says "The state here can subsequently be
// serialized as additional data for save games". It never was, and the movement
// half of it is load-bearing: NG actions 30-35 (move item up/down/N/S/E/W) do
// not move an item themselves, they set `move_*_remaining_units` and a speed and
// let NGHandleItemMovement() carry it out a few units per frame - and when
// `move_*_repeat_units` is non-zero the motion LOOPS forever.
//
// So an item mid-move, or looping, lost its motion entirely on save/load: the
// position was restored (items[] is saved) but the "still N units to travel at
// speed S, then repeat" was not. Movement At The Monastery's kitchen lift is
// exactly this - it runs up and down endlessly once the pushable is cleared off
// it, and after a reload it sat frozen partway down, which the level reads as
// the lift being blocked.
//
// Only items with something to say are written, so a level that never moves an
// item costs two words.

// The second horizontal lane (NG_MOVEMENT_INFO::move_horizontal2_*) is saved
// as a SEPARATE entry for the same item with bit 16 (0x10) set in its flags
// word and the vertical fields zero. Older saves have no such entries; a
// build from before log 581 reading a newer save would restore that entry
// over lane 0, which is no worse than the single-lane behaviour it had.
//
// Since review round 2, entry 14 the same entry also carries the SECOND
// VERTICAL lane, in the three slots that were written as zero: word 1 its
// speed, words 7/8 its remaining units, words 11/12 its repeat. A build from
// before that ignores them (it reads the horizontal fields of a lane-1 entry
// only), and an older save reads back as "no second vertical move".
static bool NGMovingItemLane1Active(const NG_MOVEMENT_INFO &m) {
	return m.move_horizontal2_remaining_units || m.move_horizontal2_repeat_units ||
	       m.move_vertical2_remaining_units || m.move_vertical2_repeat_units;
}

// ---------------------------------------------------------------------------
// TRNG interop for in-flight item movement (log 611).
//
// Our runtime keeps a move in NG_MOVEMENT_INFO and saves it in the T4Plus-
// PRIVATE chunk 0x8445 - which the real engine skips as unknown, so a save
// carried to Windows arrived with every moving item frozen. TRNG does not have
// a chunk for this because it does not keep it in one: a move IS a
// PROGRESSIVE-ACTION record, type 13 (AZ_MOVE_ANIMATING), in the array at
// 0x10376ea7 that chunk 0x8007 already stores raw.
//
// Record layout, from the builders (actions 30/31 at 0x1003f3fa, 29/36 at
// 0x1003f1a0) and the tick (jump table 0x10052a4e index type-1 -> 0x1004f1dc):
//
//     +0x00 u16  type = 13
//     +0x02 s16  item index
//     +0x06 u16  mask: 1 = X axis, 2 = Y axis, 4 = Z axis,
//                      8 = ping-pong on Y, 0x10 = ping-pong on X/Z
//     +0x08 s32  speed, SIGNED along that axis
//     +0x0c s32  target coordinate on that axis
//     +0x10 s32  leg length in units
//     +0x14 s32  one-time init flag (the tick sets it to 1)
//
// and the tick is, per selected axis A:
//
//     item->A += speed;
//     if ((speed > 0 && item->A >= target) || (speed < 0 && item->A <= target)) {
//         item->A = target;
//         if (mask & pingpong) { speed = -speed;
//                                target += (speed > 0) ? +leg : -leg; }
//     }
//
// We keep our own runtime and our own chunk (which carries sounds, the trigger
// flags and the second horizontal lane that TRNG's record has no room for) and
// translate at the save/load boundary: these records are SYNTHESISED into
// chunk 0x8007 on write, and converted back on read. 0x8007 is written before
// 0x8445, so for our own saves the richer chunk lands last and wins.
//
// The horizontal case is only emitted for the four CARDINAL angles, which is
// all actions 32-35 produce and what TRNG itself quantises action 29's facing
// to. An oblique angle has no representation in an axis-based record, and
// writing an approximation into a chunk the REAL engine consumes would be
// worse than omitting it - so it is skipped, loudly.

enum NGMoveRecordMask {
	NG_MOVE_MASK_X = 0x01,
	NG_MOVE_MASK_Y = 0x02,
	NG_MOVE_MASK_Z = 0x04,
	NG_MOVE_MASK_PINGPONG_Y = 0x08,
	NG_MOVE_MASK_PINGPONG_XZ = 0x10,
};

// The four cardinal headings NGMoveItemHorizontalByUnits travels on, as an
// (axis bit, sign) pair. Anything else returns false.
static bool NGCardinalAxisForAngle(int16_t angle, uint16_t *out_axis, int32_t *out_sign) {
	switch ((uint16_t)angle) {
		case 0x0000: *out_axis = NG_MOVE_MASK_Z; *out_sign =  1; return true;  // north, +Z
		case 0x4000: *out_axis = NG_MOVE_MASK_X; *out_sign =  1; return true;  // east,  +X
		case 0x8000: *out_axis = NG_MOVE_MASK_Z; *out_sign = -1; return true;  // south, -Z
		case 0xC000: *out_axis = NG_MOVE_MASK_X; *out_sign = -1; return true;  // west,  -X
		default: return false;
	}
}

static int32_t NGItemCoordinateOnAxis(const ITEM_INFO *item, uint16_t axis) {
	if (axis == NG_MOVE_MASK_X) return item->pos.x_pos;
	if (axis == NG_MOVE_MASK_Z) return item->pos.z_pos;
	return item->pos.y_pos;
}

static void NGFillMoveRecord(NGProgressiveAction *rec, int32_t item_num, uint16_t mask,
                             int32_t speed, int32_t target, int32_t leg) {
	memset(rec, 0, sizeof(*rec));
	rec->type = AZ_MOVE_ANIMATING;
	rec->item_index = (int16_t)item_num;
	rec->argument1_u16 = mask;
	rec->argument2_i32[0] = speed;
	rec->argument2_i32[1] = target;
	rec->argument2_i32[2] = leg;
	rec->argument2_i32[3] = 0;
}

// TRNG's record for a PARAM_MOVE_ITEM move of an item (flipeffect 167), type 30 =
// 0x1e, AZ_MOVE_MOVEABLE, in its simple form (log 1051; StartMoveItem 0x1009a173,
// Paolone's StartMoveItem and the AZ_MOVE_MOVEABLE case of the per-frame routine;
// the fields are the static's type 29's, NGFillStaticMoveRecord):
//
//     +0x02 item   +0x04 its room   +0x06 frames left   +0x08 s16 speed, signed
//     +0x0a 1 = the simple form     +0x0c the DIR_ word  +0x0e the FMOV_ flags
//     +0x10 / +0x12 the two sounds  +0x14 frames of one leg
//
// Counting frames and not looking for a target, two of them can pull one axis
// opposite ways; and it carries what a type-13 record has no room for - the end
// trigger (FMOV_HEAVY_AT_END) and the sounds. Until log 1051 the port wrote these
// moves as type 13 as well: on Windows the thing arrived and its trigger never
// fired.
static void NGFillItemParamMoveRecord(NGProgressiveAction *rec, int32_t item_num, const ITEM_INFO *item,
                                      const NG_MOVEMENT_INFO &m, uint16_t direction, int32_t speed,
                                      int32_t remaining, int32_t repeat) {
	NGFillStaticMoveRecord(rec, item_num, item->room_number, m, direction, speed, remaining, repeat, 0);
	rec->type = AZ_MOVE_MOVEABLE;
}

// TRNG's type 30 in its SECOND form, the profile mover's (log 1136; StartMoveItem
// 0x1009a4fd..0x1009ad4a of the DLL TRBiohazard ships, 89e32926 - the same as
// Paolone's CreaAzioneMoveItem and AggiornaMoveItem):
//
//     +0x02 item   +0x04 its room   +0x06 the heading (a relative direction re-reads
//     the item's facing instead)    +0x08 units travelled   +0x0a 2 = this form
//     +0x0c the PARAM_MOVE_ITEM id
//     +0x0e / +0x10 / +0x12 vertical speed, its change per frame, its limit
//     +0x14 / +0x16 / +0x18 the same horizontally
//     +0x1a the whole turn   +0x1c turn per frame, signed   +0x1e turned so far
//
// Direction, flags, distance and the two sounds are not in it: TRNG reads them from
// the script record by the id every frame. The room is the one the move was armed
// in, as TRNG's (log 1143; the item's room at the save until then) - its tick moves
// the item through its own room; only flipeffect 178 and the "already running"
// scan read this one.
static void NGFillItemProfileMoveRecord(NGProgressiveAction *rec, int32_t item_num, const NG_PROFILE_MOVE &m) {
	NGFillProfileMoveRecord(rec, AZ_MOVE_MOVEABLE, item_num, m.arm_room, m);
}

// One record per active axis lane. Returns how many were written.
// More of the port's own state as TRNG's progressive-action records (log 1053; see
// NGSynthesizeFlipeffectRecords). AZ_DELAY_TRIGGER 11 (flipeffect 82's level change on its
// way) and AZ_TRIGGER_GROUP_CONTINUO 35 (a TriggerGroup that goes on: 118 in way 2, 373)
// are the only place the port saves these two - until then a save made meanwhile lost
// the level change and stopped the group. 45 (action 53's transparency), 49 (action 59's
// thaw) and 66 (406's camera) have the port's own chunks as well.
int32_t NGSynthesizeExtraStateRecords(NGProgressiveAction *out, int32_t max_out) {
	int32_t n = 0;
	if (pending_level_load_timer >= 0 && n < max_out) {
		NGProgressiveAction *r = &out[n++];
		memset(r, 0, sizeof(*r));
		r->type = AZ_DELAY_TRIGGER;
		r->item_index = (int16_t)pending_level_load_id;
		r->duration = (uint16_t)(pending_level_load_timer + 1);   // TRNG fires on the frame that makes it 0
		r->argument1_u16 = 7;                                     // TO_FINISH
	}
	for (int32_t i = 0; i < MAX_NG_TRIGGER_GROUP_ID && n < max_out; i++) {
		if (!NGIsTriggerGroupContinuous(i))
			continue;
		NGProgressiveAction *r = &out[n++];
		memset(r, 0, sizeof(*r));
		r->type = AZ_TRIGGER_GROUP_CONTINUOUS;
		r->item_index = (int16_t)i;
	}
	uint16_t camera_number = 0, camera_item = 0;
	if (n < max_out && NGGetInfiniteCameraLockSaveData(&camera_number, &camera_item)) {
		NGProgressiveAction *r = &out[n++];
		memset(r, 0, sizeof(*r));
		r->type = (NGProgressiveActionType)66;   // AZ_CAMERA_INFINITE
		r->item_index = (int16_t)camera_number;
		r->duration = 0xffff;
		r->argument1_u16 = camera_item;
	}
	for (int32_t i = 0; ng_items_extradata && i < ITEM_COUNT && n < max_out; i++) {
		if (ng_items_extradata[i].fade_override == 0 && ng_items_extradata[i].thaw_ticks == 0)
			continue;
		if (i >= level_items && sgSavedItemNumber(i) < 0)   // made during play, and not in the save (log 1252)
			continue;
		if (ng_items_extradata[i].fade_override != 0) {
			NGProgressiveAction *r = &out[n++];
			memset(r, 0, sizeof(*r));
			r->type = AZ_TRANSPARENT_ENEMY;
			r->item_index = (int16_t)i;
			r->duration = (uint16_t)ng_items_extradata[i].fade_override;
		}
		if (ng_items_extradata[i].thaw_ticks != 0 && n < max_out) {
			NGProgressiveAction *r = &out[n++];
			memset(r, 0, sizeof(*r));
			r->type = AZ_RESUME_FROZEN;
			r->item_index = (int16_t)i;
			r->duration = ng_items_extradata[i].thaw_ticks;
			r->argument1_u16 = ng_items_extradata[i].thaw_effect;
			r->argument2_i32[0] = 15;   // how far it shakes
			r->argument2_i32[1] = ng_items_extradata[i].thaw_base_y;
		}
	}
	return n;
}

// The two that any save restores - the port's own has nothing else for them.
bool NGRestoreSharedStateRecord(const NGProgressiveAction *r) {
	if (r->type == AZ_DELAY_TRIGGER) {
		if (r->argument1_u16 == 7) {
			pending_level_load_timer = r->duration > 0 ? r->duration - 1 : 0;
			pending_level_load_id = r->item_index & 0xff;
		}
		return true;
	}
	if (r->type == AZ_TRIGGER_GROUP_CONTINUOUS) {
		NGSetTriggerGroupContinuous((uint16_t)r->item_index, true);
		return true;
	}
	return false;
}

// The rest, out of a save the Windows original wrote.
bool NGRestoreExtraStateRecord(const NGProgressiveAction *r) {
	const bool level_item = r->item_index >= 0 && (r->item_index < level_items || RoomHoldingItem(r->item_index) >= 0);
	if (r->type == AZ_TRANSPARENT_ENEMY) {
		if (level_item) {
			NGSetFadeOverride(r->item_index, (int16_t)r->duration);
			items[r->item_index].after_death = r->duration;
		}
		return true;
	}
	if (r->type == AZ_RESUME_FROZEN) {
		if (level_item && r->duration)
			NGRestoreItemThaw(r->item_index, r->duration, r->argument1_u16, r->argument2_i32[1]);
		return true;
	}
	if ((int32_t)r->type == 66) {
		NGRestoreInfiniteCameraLock((uint16_t)r->item_index, r->argument1_u16);
		return true;
	}
	return false;
}

int32_t NGSynthesizeItemMovementRecords(NGProgressiveAction *out, int32_t max_records) {
	int32_t used = 0;
	if (!ng_items_extradata || !out || max_records <= 0)
		return 0;

	for (int32_t i = 0; i < ITEM_COUNT && used < max_records; i++) {
		const NG_MOVEMENT_INFO &m = ng_items_extradata[i].movement_info;
		ITEM_INFO *item = T4PlusGetItemInfoForID(i);
		if (!item)
			continue;
		// The profile mover (log 1136; until then in the private 0x845D only),
		// one record per move (log 1143).
		for (const NG_PROFILE_MOVE &pm : m.profile) {
			if (!pm.active || used >= max_records)
				continue;
			if (pm.param_id != 0xffff) {
				NGFillItemProfileMoveRecord(&out[used++], i, pm);
			} else {
				NGLog(NG_LOG_TYPE_POSSIBLE_INACCURACY,
				      "NGSynthesizeItemMovementRecords: item %d's profile move came from a save of a "
				      "build before 1136 and names no PARAM_MOVE_ITEM record - the real engine will "
				      "not see it (our 0x845D still carries it)", i);
			}
		}
		if (used >= max_records)
			break;
		// An Elevator= under way: TRNG moves the cage and what rides on it out of the
		// elevator's own record (chunk 0x8012), so this would move them twice (log 1053).
		if (NGElevatorMovesItem((int16_t)i))
			continue;

		if (m.vertical_param_move && m.move_vertical_remaining_units && m.vertical_movement_speed) {
			const int32_t speed = m.vertical_movement_speed;
			NGFillItemParamMoveRecord(&out[used++], i, item, m, speed < 0 ? DIR_UP : DIR_DOWN, speed,
			                          m.move_vertical_remaining_units, m.move_vertical_repeat_units);
			if (used >= max_records)
				break;
		} else if (m.move_vertical_remaining_units || m.move_vertical_repeat_units) {
			const int32_t remaining = m.move_vertical_remaining_units;
			const int32_t leg = m.move_vertical_repeat_units ? abs(m.move_vertical_repeat_units)
			                                                 : abs(remaining);
			const uint16_t mask = (uint16_t)(NG_MOVE_MASK_Y |
			                                 (m.move_vertical_repeat_units ? NG_MOVE_MASK_PINGPONG_Y : 0));
			NGFillMoveRecord(&out[used++], i, mask, m.vertical_movement_speed,
			                 item->pos.y_pos + remaining, leg);
			if (used >= max_records)
				break;
		}
		if (m.move_vertical2_remaining_units && m.vertical2_movement_speed) {
			// The second vertical lane is always a PARAM_MOVE_ITEM move.
			const int32_t speed = m.vertical2_movement_speed;
			NGFillItemParamMoveRecord(&out[used++], i, item, m, speed < 0 ? DIR_UP : DIR_DOWN, speed,
			                          m.move_vertical2_remaining_units, m.move_vertical2_repeat_units);
			if (used >= max_records)
				break;
		}

		struct { int16_t angle; int32_t remaining; int32_t repeat; int16_t speed; bool param; } lanes[2] = {
			{ m.move_horizontal_angle,  m.move_horizontal_remaining_units,
			  m.move_horizontal_repeat_units,  m.horizontal_movement_speed, m.lane0_param_move },
			{ m.move_horizontal2_angle, m.move_horizontal2_remaining_units,
			  m.move_horizontal2_repeat_units, m.horizontal2_movement_speed, m.lane1_param_move },
		};
		for (int32_t l = 0; l < 2 && used < max_records; l++) {
			if (!lanes[l].remaining && !lanes[l].repeat)
				continue;
			uint16_t axis = 0;
			int32_t sign = 1;
			uint16_t direction = 0;
			if (lanes[l].param && lanes[l].remaining && lanes[l].speed &&
			        NGStaticDirectionForAngle(lanes[l].angle, &direction, &sign)) {
				NGFillItemParamMoveRecord(&out[used++], i, item, m, direction, sign * abs(lanes[l].speed),
				                          lanes[l].remaining, lanes[l].repeat);
				continue;
			}
			if (!NGCardinalAxisForAngle(lanes[l].angle, &axis, &sign)) {
				NGLog(NG_LOG_TYPE_POSSIBLE_INACCURACY,
				      "NGSynthesizeItemMovementRecords: item %d lane %d travels on the oblique angle "
				      "%d, which TRNG's axis-based type-13 record cannot express - the real engine "
				      "will not see this move", i, l, (int32_t)lanes[l].angle);
				continue;
			}
			const int32_t remaining = lanes[l].remaining * sign;
			const int32_t leg = lanes[l].repeat ? abs(lanes[l].repeat) : abs(lanes[l].remaining);
			const uint16_t mask = (uint16_t)(axis | (lanes[l].repeat ? NG_MOVE_MASK_PINGPONG_XZ : 0));
			NGFillMoveRecord(&out[used++], i, mask, lanes[l].speed * sign,
			                 NGItemCoordinateOnAxis(item, axis) + remaining, leg);
		}
	}

	if (used >= max_records) {
		// Silent truncation here would be a save that LOOKS fine and arrives on
		// the real engine with some items frozen - the exact failure this whole
		// translation exists to remove.
		NGLog(NG_LOG_TYPE_ERROR,
		      "NGSynthesizeItemMovementRecords: more than %d moving lanes - the rest will not reach "
		      "the real engine (our own chunk 0x8445 still carries them)", max_records);
	}

	return used;
}

// One simple type-30 record into an item's lanes. The item lanes keep the next leg
// of a loop SIGNED on the vertical axis (NGArmItemVerticalParamMove), which is where
// this differs from the static's.
static void NGRestoreItemParamMove(NG_MOVEMENT_INFO &m, const NGProgressiveAction *rec) {
	const int32_t speed = rec->argument2_s16[0];
	const int32_t step = abs(speed);
	const int32_t remaining = (int32_t)rec->argument1_u16 * step;
	const uint16_t direction = rec->argument2_u16[2] & 0xff;
	const uint16_t flags = rec->argument2_u16[3];
	const int32_t leg = (flags & FMOV_INFINITE_LOOP) ? (int32_t)rec->argument2_u16[6] * step : 0;
	if (!remaining)
		return;

	m.movement_in_progress_sound = rec->argument2_s16[4];
	m.movement_finished_sound = rec->argument2_s16[5];
	m.trigger_heavy_at_end = (flags & FMOV_HEAVY_AT_END) != 0;
	m.trigger_normal_when_moving = (flags & FMOV_TRIGGERS_ALL) != 0;
	m.trigger_heavy_when_moving = (flags & FMOV_HEAVY_ALL) != 0;

	if (direction == DIR_UP || direction == DIR_DOWN) {
		const int32_t signed_units = speed < 0 ? -remaining : remaining;
		const int32_t signed_leg = speed < 0 ? leg : -leg;
		if (!m.move_vertical_remaining_units) {
			m.move_vertical_remaining_units = signed_units;
			m.move_vertical_repeat_units = signed_leg;
			m.vertical_movement_speed = (int16_t)speed;
			m.vertical_param_move = true;
		} else if (!m.move_vertical2_remaining_units) {
			m.move_vertical2_remaining_units = signed_units;
			m.move_vertical2_repeat_units = signed_leg;
			m.vertical2_movement_speed = (int16_t)speed;
		}
		return;
	}

	// The sign the tick adds decides the heading, as for a static's.
	int16_t angle;
	int32_t natural_sign;
	switch (direction) {
		case DIR_NORTH: angle = (int16_t)0xC000; natural_sign = -1; break;
		case DIR_EAST:  angle = 0x0000;          natural_sign = 1;  break;
		case DIR_SOUTH: angle = 0x4000;          natural_sign = 1;  break;
		case DIR_WEST:  angle = (int16_t)0x8000; natural_sign = -1; break;
		default: return;
	}
	if ((speed < 0) != (natural_sign < 0))
		angle = (int16_t)(angle + 0x8000);
	if (!m.move_horizontal_remaining_units) {
		m.move_horizontal_angle = angle;
		m.move_horizontal_remaining_units = remaining;
		m.move_horizontal_repeat_units = leg;
		m.horizontal_movement_speed = (int16_t)step;
		m.lane0_param_move = true;
	} else if (!m.move_horizontal2_remaining_units) {
		m.move_horizontal2_angle = angle;
		m.move_horizontal2_remaining_units = remaining;
		m.move_horizontal2_repeat_units = leg;
		m.horizontal2_movement_speed = (int16_t)step;
		m.lane1_param_move = true;
	}
}

// A type-30 record in the profile form into the profile mover (log 1136; the
// field map is at NGFillItemProfileMoveRecord). What the record does not hold
// comes from the level's PARAM_MOVE_ITEM record, as TRNG takes it every frame;
// a record the level lacks ends the move, as TRNG's "lost Parameters" does.
// The step integrates whatever the record holds, so a profile or a direction the
// port cannot ARM (Lara's facing, the actors, the other gravities) resumes too.
static void NGRestoreItemProfileMove(int32_t item_num, const NGProgressiveAction *rec) {
	const uint16_t id = rec->argument2_u16[2];
	if (id >= MAX_NG_MOVE_ITEMS || !current_move_items[id].defined) {
		NGLog(NG_LOG_TYPE_ERROR,
		      "savegame: item %d's move names Parameters=PARAM_MOVE_ITEM %d, which this level does not "
		      "have - the move ends here", item_num, (int32_t)(int16_t)id);
		return;
	}
	NGDebugOverrideMoveRecord(id, &current_move_items[id]);   // T4P_DEBUG_MOVE_RECORD (log 1141)
	NG_MOVEMENT_INFO &m = ng_items_extradata[item_num].movement_info;
	const int32_t slot = NGProfileSlotForRestore(m, id, "item", (uint32_t)item_num);
	if (slot < 0)
		return;
	NGTakeProfileMoveRecord(m.profile[slot], rec, id, current_move_items[id]);
	NGAddItemMoved(item_num);
	NGDebugTraceItemProfile("profile-restore-8007", item_num, slot);
}

// The inverse: a type-13 record read out of chunk 0x8007 (ours, or a real
// TRNG save's) becomes runtime movement state. Our executor has no type-13
// handler, so without this an incoming TRNG save lost its moving items too.
//
// Or a type-30 one, in the simple form (log 1051) or the profile form (log 1136):
// what a real save has for flipeffect 167, and the port's own since then. False =
// not taken (a form TRNG does not write): the caller keeps the record as it is.
bool NGRestoreItemMovementFromProgressiveRecord(const NGProgressiveAction *rec) {
	if (!rec || !ng_items_extradata || (rec->type != AZ_MOVE_ANIMATING && rec->type != AZ_MOVE_MOVEABLE))
		return false;
	if (rec->type == AZ_MOVE_MOVEABLE && rec->argument2_s16[1] != 1 && rec->argument2_s16[1] != 2)
		return false;
	const int32_t item_num = (int16_t)rec->item_index;
	if (item_num < 0 || item_num >= ITEM_COUNT)
		return true;
	ITEM_INFO *item = T4PlusGetItemInfoForID(item_num);
	if (!item)
		return true;

	if (rec->type == AZ_MOVE_MOVEABLE) {
		if (rec->argument2_s16[1] == 2)
			NGRestoreItemProfileMove(item_num, rec);
		else
			NGRestoreItemParamMove(ng_items_extradata[item_num].movement_info, rec);
		return true;
	}

	const uint16_t mask = rec->argument1_u16;
	const int32_t speed = rec->argument2_i32[0];
	const int32_t target = rec->argument2_i32[1];
	const int32_t leg = rec->argument2_i32[2];
	NG_MOVEMENT_INFO &m = ng_items_extradata[item_num].movement_info;

	if (mask & NG_MOVE_MASK_Y) {
		const int32_t remaining = target - item->pos.y_pos;
		m.vertical_movement_speed = (int16_t)speed;
		m.move_vertical_remaining_units = remaining;
		// Our bounce reloads `remaining` from `repeat` and negates the speed,
		// so repeat is the NEXT leg - the same length, the other way.
		m.move_vertical_repeat_units =
		        (mask & NG_MOVE_MASK_PINGPONG_Y) ? ((remaining >= 0 ? -1 : 1) * abs(leg)) : 0;
		return true;
	}

	const uint16_t axis = (uint16_t)(mask & (NG_MOVE_MASK_X | NG_MOVE_MASK_Z));
	if (!axis)
		return true;
	const int32_t delta = target - NGItemCoordinateOnAxis(item, axis);
	const int32_t travel_sign = (delta >= 0) ? 1 : -1;
	int16_t angle;
	if (axis == NG_MOVE_MASK_X)
		angle = (int16_t)(travel_sign > 0 ? 0x4000 : (int16_t)0xC000);
	else
		angle = (int16_t)(travel_sign > 0 ? 0x0000 : (int16_t)0x8000);

	// Lane 0 unless it is already taken by the other axis this frame.
	const bool lane0_taken = (m.move_horizontal_remaining_units != 0 || m.move_horizontal_repeat_units != 0);
	if (!lane0_taken) {
		m.move_horizontal_angle = angle;
		m.move_horizontal_remaining_units = abs(delta);
		m.move_horizontal_repeat_units = (mask & NG_MOVE_MASK_PINGPONG_XZ) ? abs(leg) : 0;
		m.horizontal_movement_speed = (int16_t)abs(speed);
	} else {
		m.move_horizontal2_angle = angle;
		m.move_horizontal2_remaining_units = abs(delta);
		m.move_horizontal2_repeat_units = (mask & NG_MOVE_MASK_PINGPONG_XZ) ? abs(leg) : 0;
		m.horizontal2_movement_speed = (int16_t)abs(speed);
	}
	return true;
}

int32_t NGGetMovingItemCount() {
	int32_t count = 0;
	if (!ng_items_extradata)
		return 0;

	for (int32_t i = 0; i < ITEM_COUNT; i++) {
		const NG_MOVEMENT_INFO &m = ng_items_extradata[i].movement_info;
		if (m.move_horizontal_remaining_units || m.move_vertical_remaining_units ||
		    m.move_horizontal_repeat_units || m.move_vertical_repeat_units) {
			count++;
		}
		if (NGMovingItemLane1Active(m)) {
			count++;
		}
	}
	return count;
}

bool NGGetMovingItemSaveData(int32_t index, uint16_t *out_item, uint16_t *out_words) {
	if (!ng_items_extradata)
		return false;

	int32_t count = 0;
	for (int32_t i = 0; i < ITEM_COUNT; i++) {
		const NG_MOVEMENT_INFO &m = ng_items_extradata[i].movement_info;
		const bool lane0 = m.move_horizontal_remaining_units || m.move_vertical_remaining_units ||
		                   m.move_horizontal_repeat_units || m.move_vertical_repeat_units;
		bool write_lane1 = false;
		if (lane0 && count++ == index) {
			// fall through to the lane-0 entry below
		} else if (NGMovingItemLane1Active(m) && count++ == index) {
			write_lane1 = true;
		} else {
			continue;
		}

		*out_item = (uint16_t)i;
		int32_t w = 0;
		if (write_lane1) {
			out_words[w++] = (uint16_t)m.horizontal2_movement_speed;
			out_words[w++] = (uint16_t)m.vertical2_movement_speed;
			out_words[w++] = (uint16_t)m.movement_in_progress_sound;
			out_words[w++] = (uint16_t)m.movement_finished_sound;
			out_words[w++] = (uint16_t)m.move_horizontal2_angle;
			out_words[w++] = (uint16_t)(m.move_horizontal2_remaining_units & 0xffff);
			out_words[w++] = (uint16_t)((m.move_horizontal2_remaining_units >> 16) & 0xffff);
			out_words[w++] = (uint16_t)(m.move_vertical2_remaining_units & 0xffff);
			out_words[w++] = (uint16_t)((m.move_vertical2_remaining_units >> 16) & 0xffff);
			out_words[w++] = (uint16_t)(m.move_horizontal2_repeat_units & 0xffff);
			out_words[w++] = (uint16_t)((m.move_horizontal2_repeat_units >> 16) & 0xffff);
			out_words[w++] = (uint16_t)(m.move_vertical2_repeat_units & 0xffff);
			out_words[w++] = (uint16_t)((m.move_vertical2_repeat_units >> 16) & 0xffff);
			out_words[w++] = (uint16_t)(NG_ITEM_MOVEMENT_LANE1_ENTRY |
			                            (m.trigger_heavy_at_end ? 1 : 0) |
			                            (m.trigger_normal_when_moving ? 2 : 0) |
			                            (m.trigger_heavy_when_moving ? 4 : 0) |
			                            (m.lane1_param_move ? 0x20 : 0));
			return true;
		}
		out_words[w++] = (uint16_t)m.horizontal_movement_speed;
		out_words[w++] = (uint16_t)m.vertical_movement_speed;
		out_words[w++] = (uint16_t)m.movement_in_progress_sound;
		out_words[w++] = (uint16_t)m.movement_finished_sound;
		out_words[w++] = (uint16_t)m.move_horizontal_angle;
		out_words[w++] = (uint16_t)(m.move_horizontal_remaining_units & 0xffff);
		out_words[w++] = (uint16_t)((m.move_horizontal_remaining_units >> 16) & 0xffff);
		out_words[w++] = (uint16_t)(m.move_vertical_remaining_units & 0xffff);
		out_words[w++] = (uint16_t)((m.move_vertical_remaining_units >> 16) & 0xffff);
		out_words[w++] = (uint16_t)(m.move_horizontal_repeat_units & 0xffff);
		out_words[w++] = (uint16_t)((m.move_horizontal_repeat_units >> 16) & 0xffff);
		out_words[w++] = (uint16_t)(m.move_vertical_repeat_units & 0xffff);
		out_words[w++] = (uint16_t)((m.move_vertical_repeat_units >> 16) & 0xffff);
		// Bit 8 is ignore_floor_collision - kept in the word for layout
		// stability, but nothing reads it any more: the simple mover's floor
		// clamp it used to bypass was removed in log 580 (TRNG's simple mover
		// has no floor test). It was added in log 516, when a save taken
		// mid-move lost the permission and the clamp froze TRBiohazard's
		// fire-devil spiral 480 units into a 2560-unit sink; that case is now
		// covered by the clamp's absence. Still a BIT in the existing flags
		// word, so the record stride is unchanged and every save parses.
		out_words[w++] = (uint16_t)((m.trigger_heavy_at_end ? 1 : 0) |
		                            (m.trigger_normal_when_moving ? 2 : 0) |
		                            (m.trigger_heavy_when_moving ? 4 : 0) |
		                            (m.ignore_floor_collision ? 8 : 0) |
		                            (m.lane0_param_move ? 0x10 : 0) |
		                            (m.lane1_param_move ? 0x20 : 0) |
		                            (m.vertical_param_move ? 0x40 : 0));
		return true;
	}
	return false;
}

// ---------------------------------------------------------------------------
// PARAM_SET_CAMERA + flipeffect 214. See trng_extra_state.h for the record
// layout and for why this is unexercised by any installed level.

namespace {

struct NGSetCameraRecord {
	uint32_t level;
	uint16_t id;
	uint16_t flags;
	int16_t distance;
	int16_t v_orient;
	int16_t h_orient;
	int16_t speed;
	bool used;
};

NGScriptTable<NGSetCameraRecord> ng_set_camera_records;

struct {
	bool active;
	uint16_t record_id;
	int32_t frames_left;
} ng_set_camera_state;

const NGSetCameraRecord *NGFindSetCameraRecord(uint16_t id) {
	for (int32_t i = 0; i < ng_set_camera_records.Count(); i++) {
		if (ng_set_camera_records[i].id == id &&
		        ng_set_camera_records[i].level == (uint32_t)gfCurrentLevel) {
			return &ng_set_camera_records[i];
		}
	}
	return NULL;
}

// The record currently in force, or NULL. Every getter goes through this, so
// "no override" and "an override that leaves this field at IGNORE" both fall
// back to the level's own camera configuration by the same route.
const NGSetCameraRecord *NGActiveSetCameraRecord() {
	if (!ng_set_camera_state.active) {
		return NULL;
	}
	return NGFindSetCameraRecord(ng_set_camera_state.record_id);
}

} // namespace

bool NGRegisterSetCameraRecord(uint32_t level, const uint16_t *words, uint32_t word_count) {
	if (!words || word_count < 2) {
		return false;
	}


	NGSetCameraRecord &record = ng_set_camera_records.Add();
	record.level = level;
	record.id = words[0];
	record.flags = (word_count > 1 && words[1] != 0xffff) ? words[1] : 0;
	record.distance = (word_count > 2) ? (int16_t)words[2] : -1;
	record.v_orient = (word_count > 3) ? (int16_t)words[3] : -1;
	record.h_orient = (word_count > 4) ? (int16_t)words[4] : -1;
	record.speed = (word_count > 5) ? (int16_t)words[5] : -1;
	record.used = false;

	if (T4P_GETENV("T4P_DEBUG_SET_CAMERA")) {
		fprintf(stderr, "SET_CAMERA_REC: level=%u id=%u flags=%#06x distance=%d v_orient=%d h_orient=%d speed=%d\n",
		        level, record.id, record.flags, (int32_t)record.distance,
		        (int32_t)record.v_orient, (int32_t)record.h_orient, (int32_t)record.speed);
		fflush(stderr);
	}

	return true;
}

bool NGSetCameraStart(uint16_t record_id, int32_t seconds) {
	// One camera mode at a time: TRNG's handler (0x100a30ac) looks for a running
	// record of type 0x2B first and does nothing when there is one, so a 214
	// performed again neither restarts the clock nor changes the mode (log 1050;
	// the port let the later one win).
	if (ng_set_camera_state.active) {
		return false;
	}

	const NGSetCameraRecord *record = NGFindSetCameraRecord(record_id);
	if (!record) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 214: no PARAM_SET_CAMERA record %u in this level", record_id);
		return false;
	}

	ng_set_camera_state.active = true;
	ng_set_camera_state.record_id = record_id;
	// Zero seconds means "until something else replaces it": the manual gives
	// the (E) as a TIME_LIST duration and offers no explicit cancel trigger.
	ng_set_camera_state.frames_left = (seconds > 0) ? seconds * NG_TICKS_PER_SECOND : -1;

	// Logged through NGLog, not just the debug env var: an endless override
	// (seconds == 0) survives into every savegame and can only be lifted by
	// flipeffect 215, so a session that ends up with a permanently rotated
	// chase camera has to be able to say where the override came from. Finding
	// that out cost a whole investigation once (log 519).
	NGLog(NG_LOG_TYPE_PRINT, "Flipeffect 214: camera mode record %u for %d s (%s)",
	      record_id, seconds, ng_set_camera_state.frames_left < 0 ? "endless" : "timed");

	if (T4P_GETENV("T4P_DEBUG_SET_CAMERA")) {
		fprintf(stderr, "SET_CAMERA: gc=%u record=%u for %d s (%d frames) -> distance=%d v=%d h=%d speed=%d flags=%#06x\n",
		        (uint32_t)GlobalCounter, record_id, seconds, ng_set_camera_state.frames_left,
		        NGGetChaseCameraDistance(), NGGetChaseCameraVerticalOrientation(),
		        NGGetChaseCameraHorizontalOrientation(), NGGetCameraSpeed(), record->flags);
		fflush(stderr);
	}

	return true;
}

// Flipeffect 215's cancel, decoded from Tomb_NextGeneration.dll 0x100a317a:
// it walks the progressive-action slot array for the running type-0x2B ("set
// camera mode") record and writes 1 into its DURATION word - it does NOT free
// the slot itself. The type-0x2B updater (0x1004e433) then decrements that 1 to
// 0 on the next frame and takes the expiry branch, which clears the override
// flag (byte 0x1023b4d2), undoes the FSCAM_ combat-cam bit and frees the slot.
//
// So the cancel is "make it expire next update", not "switch it off now", and
// that is reproduced here rather than clearing `active` directly: the expiry
// path is the one that has to run.
//
// Without this, a 214 fired with (E) == 0 - which the DLL stores as the endless
// 0xffff duration - could NEVER be lifted. That is exactly what stranded
// TRBiohazard's "The Chase": its record 1 sets HOrientCam -26624, i.e. "look at
// Lara from her front-right", and the chase camera stayed there for the rest of
// the level (and through every savegame, chunk 0x845F). See log 519.
void NGSetCameraStop() {
	if (!ng_set_camera_state.active) {
		return;
	}

	ng_set_camera_state.frames_left = 1;

	if (T4P_GETENV("T4P_DEBUG_SET_CAMERA")) {
		fprintf(stderr, "SET_CAMERA: gc=%u record=%u cancelled (expires next update)\n",
		        (uint32_t)GlobalCounter, ng_set_camera_state.record_id);
		fflush(stderr);
	}
}

// The type-0x2B updater (0x1004e433): the clock first, then either the end or
// another frame of the mode. FSCAM_DISABLE_LOOK_CAM works through the skills
// word of flipeffect 121 - the LOOK bit is set in every frame and taken away at
// the end, whoever else had set it; FSCAM_DISABLE_COMBAT_CAM is asked for where
// the combat camera starts (NGCombatCameraDisabled). Both were parsed and never
// read until log 1050; no installed script sets either.
void NGUpdateSetCamera() {
	if (!ng_set_camera_state.active) {
		return;
	}

	const NGSetCameraRecord *record = NGActiveSetCameraRecord();
	const bool no_look = record && (record->flags & FSCAM_DISABLE_LOOK_CAM);

	if (ng_set_camera_state.frames_left >= 0 && --ng_set_camera_state.frames_left <= 0) {
		if (no_look) {
			ng_disabled_skills &= (uint16_t)~NG_SKILL_LOOK;
		}
		ng_set_camera_state.active = false;
		if (T4P_GETENV("T4P_DEBUG_SET_CAMERA")) {
			fprintf(stderr, "SET_CAMERA: gc=%u expired, skills word %#x\n", (uint32_t)GlobalCounter, (uint32_t)ng_disabled_skills);
			fflush(stderr);
		}
		return;
	}

	if (no_look) {
		ng_disabled_skills |= NG_SKILL_LOOK;
	}
}

void NGResetSetCamera() {
	memset(&ng_set_camera_state, 0, sizeof(ng_set_camera_state));
}

int32_t NGGetChaseCameraDistance() {
	if (NGStandbyCameraActive())   // StandBy= swaps in its own camera record (id 99)
		return NGStandbyCameraDistance();
	const NGSetCameraRecord *record = NGActiveSetCameraRecord();
	if (record && record->distance != -1) {
		return record->distance;
	}
	return get_game_mod_level_camera_info(gfCurrentLevel)->chase_camera_distance;
}

int32_t NGGetChaseCameraVerticalOrientation() {
	if (NGStandbyCameraActive())   // StandBy= swaps in its own camera record (id 99)
		return NGStandbyCameraVOrient();
	const NGSetCameraRecord *record = NGActiveSetCameraRecord();
	if (record && record->v_orient != -1) {
		return record->v_orient;
	}
	return get_game_mod_level_camera_info(gfCurrentLevel)->chase_camera_vertical_orientation;
}

int32_t NGGetChaseCameraHorizontalOrientation() {
	if (NGStandbyCameraActive())   // StandBy= swaps in its own camera record (id 99)
		return NGStandbyCameraHOrient();
	const NGSetCameraRecord *record = NGActiveSetCameraRecord();
	if (record && record->h_orient != -1) {
		return record->h_orient;
	}
	return get_game_mod_level_camera_info(gfCurrentLevel)->chase_camera_horizontal_orientation;
}

int32_t NGGetCameraSpeed() {
	if (NGStandbyCameraActive())   // StandBy= swaps in its own camera record (id 99)
		return NGStandbyCameraSpeed();
	const NGSetCameraRecord *record = NGActiveSetCameraRecord();
	if (record && record->speed != -1) {
		return record->speed;
	}
	return get_game_mod_level_camera_info(gfCurrentLevel)->camera_speed;
}

bool NGSetCameraDisablesCombatCam() {
	const NGSetCameraRecord *record = NGActiveSetCameraRecord();
	return record && (record->flags & FSCAM_DISABLE_COMBAT_CAM);
}

bool NGGetSetCameraSaveState(uint16_t *out_record, uint16_t *out_frames) {
	if (!ng_set_camera_state.active) {
		return false;
	}
	*out_record = ng_set_camera_state.record_id;
	*out_frames = (uint16_t)(ng_set_camera_state.frames_left < 0 ? 0xffff
	                         : (ng_set_camera_state.frames_left & 0xffff));
	return true;
}

void NGRestoreSetCameraSaveState(uint16_t record, uint16_t frames) {
	ng_set_camera_state.active = true;
	ng_set_camera_state.record_id = record;
	ng_set_camera_state.frames_left = (frames == 0xffff) ? -1 : (int32_t)frames;
}

// The profile mover's own save/restore (T4Plus chunk 0x845D). It is a separate
// integrator with separate state, so it got a separate chunk: widening 0x8445's
// fixed 14-word stride would make every save written before it decode as garbage.
//
// Since log 1136 every profile move armed by the port names its PARAM_MOVE_ITEM
// record and is saved as TRNG's own type-30 record in chunk 0x8007; builds 1136 -
// 1142 wrote each one here as well. Since log 1143 - several moves on one item -
// this chunk carries only the moves that name no record (armed by a build before
// 1136 and carried on through a load), and says so with NG_ITEM_MOVEMENT_CHUNK_V2
// on its count: an entry of a v2 chunk is never also in 0x8007.
static bool NGProfileMoveIsPrivateOnly(const NG_PROFILE_MOVE &p) {
	return p.active && p.param_id == 0xffff;
}

int32_t NGGetProfileMovingItemCount() {
	int32_t count = 0;
	if (!ng_items_extradata)
		return 0;

	for (int32_t i = 0; i < ITEM_COUNT; i++) {
		for (const NG_PROFILE_MOVE &p : ng_items_extradata[i].movement_info.profile) {
			if (NGProfileMoveIsPrivateOnly(p))
				count++;
		}
	}
	return count;
}

bool NGGetProfileMovingItemSaveData(int32_t index, uint16_t *out_item, uint16_t *out_words) {
	if (!ng_items_extradata)
		return false;

	int32_t count = 0;
	for (int32_t i = 0; i < ITEM_COUNT; i++) {
		for (const NG_PROFILE_MOVE &p : ng_items_extradata[i].movement_info.profile) {
			if (!NGProfileMoveIsPrivateOnly(p))
				continue;
			if (count++ != index)
				continue;

			*out_item = (uint16_t)i;
			int32_t w = 0;
			out_words[w++] = p.direction;
			out_words[w++] = p.flags;
			out_words[w++] = (uint16_t)p.angle;
			out_words[w++] = p.travelled;
			out_words[w++] = p.distance;
			out_words[w++] = (uint16_t)p.v_speed;
			out_words[w++] = (uint16_t)p.v_accel;
			out_words[w++] = (uint16_t)p.v_max;
			out_words[w++] = (uint16_t)p.h_speed;
			out_words[w++] = (uint16_t)p.h_accel;
			out_words[w++] = (uint16_t)p.h_max;
			out_words[w++] = p.turn_total;
			out_words[w++] = (uint16_t)p.turn_step;
			out_words[w++] = p.turn_done;
			return true;
		}
	}
	return false;
}

// `v2`: the chunk's count carried NG_ITEM_MOVEMENT_CHUNK_V2 (log 1143), so the
// entry is a move of its own. Without it (builds 1136 - 1142, and before) the
// entry may be the very move a type-30 record of 0x8007 - read first - has just
// restored; those builds ran one profile move per item, so an item that already
// has one gets this entry over it, as the single-slot reader did.
void NGRestoreProfileMovingItemSaveData(uint16_t item, const uint16_t *words, bool v2) {
	if (!ng_items_extradata || item >= (uint16_t)ITEM_COUNT)
		return;

	NG_MOVEMENT_INFO &m = ng_items_extradata[item].movement_info;
	int32_t slot = -1;
	if (!v2) {
		for (int32_t k = 0; k < NG_PROFILE_MOVES_PER_OBJECT && slot < 0; k++) {
			if (m.profile[k].active)
				slot = k;
		}
	}
	const bool fresh = (slot < 0);
	if (fresh)
		slot = NGFreeProfileSlot(m, "item", item, 0xffff);
	if (slot < 0)
		return;

	NG_PROFILE_MOVE &p = m.profile[slot];
	if (fresh) {
		p = NG_PROFILE_MOVE();
		ITEM_INFO *it = T4PlusGetItemInfoForID((int32_t)item);
		p.arm_room = it ? it->room_number : 0;
	}
	int32_t w = 0;
	p.direction = words[w++];
	p.flags = words[w++];
	p.angle = (int16_t)words[w++];
	p.travelled = words[w++];
	p.distance = words[w++];
	p.v_speed = (int16_t)words[w++];
	p.v_accel = (int16_t)words[w++];
	p.v_max = (int16_t)words[w++];
	p.h_speed = (int16_t)words[w++];
	p.h_accel = (int16_t)words[w++];
	p.h_max = (int16_t)words[w++];
	p.turn_total = words[w++];
	p.turn_step = (int16_t)words[w++];
	p.turn_done = words[w++];
	p.active = true;

	NGDebugTraceItemProfile("profile-restore", (int32_t)item, slot);
}

// The static sibling of the item movement above. Statics carry the identical
// NG_MOVEMENT_INFO, but in their own table indexed by NG static id, and their
// position rides along in the 0x8022 statics chunk - so all that was missing is
// the "still N units to go, then repeat" that NGHandleStaticMovement() steps.
//
// Without it every static flipeffect 166 had set moving stopped dead on reload.
// Movement At The Monastery's trigger group 205 alone starts 31 statics on
// endless loops, so a save taken anywhere after it silently froze all 31.
// A second-lane entry is flagged 0x10 in its flags word and carries the
// horizontal fields only, the same shape as the item chunk's (log 581).
// The second vertical lane rides in the same entry (words 1, 7/8, 11/12).
static bool NGMovingStaticLane1Active(const NG_MOVEMENT_INFO &m) {
	return m.move_horizontal2_remaining_units != 0 || m.move_horizontal2_repeat_units != 0 ||
	       m.move_vertical2_remaining_units != 0 || m.move_vertical2_repeat_units != 0;
}

int32_t NGGetMovingStaticCount() {
	int32_t count = 0;
	if (!ng_statics_movement_info)
		return 0;

	for (int32_t i = 0; i < ng_static_id_count; i++) {
		const NG_MOVEMENT_INFO &m = ng_statics_movement_info[i];
		if (m.move_horizontal_remaining_units || m.move_vertical_remaining_units ||
		    m.move_horizontal_repeat_units || m.move_vertical_repeat_units) {
			count++;
		}
		if (NGMovingStaticLane1Active(m))
			count++;
	}
	return count;
}

bool NGGetMovingStaticSaveData(int32_t index, uint16_t *out_static, uint16_t *out_words) {
	if (!ng_statics_movement_info)
		return false;

	int32_t count = 0;
	for (int32_t i = 0; i < ng_static_id_count; i++) {
		const NG_MOVEMENT_INFO &m = ng_statics_movement_info[i];
		const bool lane0 = m.move_horizontal_remaining_units || m.move_vertical_remaining_units ||
		                   m.move_horizontal_repeat_units || m.move_vertical_repeat_units;
		bool write_lane1 = false;
		if (lane0 && count++ == index) {
			// fall through to the lane-0 entry below
		} else if (NGMovingStaticLane1Active(m) && count++ == index) {
			write_lane1 = true;
		} else {
			continue;
		}

		*out_static = (uint16_t)i;
		int32_t w = 0;
		if (write_lane1) {
			out_words[w++] = (uint16_t)m.horizontal2_movement_speed;
			out_words[w++] = (uint16_t)m.vertical2_movement_speed;
			out_words[w++] = (uint16_t)m.movement_in_progress_sound;
			out_words[w++] = (uint16_t)m.movement_finished_sound;
			out_words[w++] = (uint16_t)m.move_horizontal2_angle;
			out_words[w++] = (uint16_t)(m.move_horizontal2_remaining_units & 0xffff);
			out_words[w++] = (uint16_t)((m.move_horizontal2_remaining_units >> 16) & 0xffff);
			out_words[w++] = (uint16_t)(m.move_vertical2_remaining_units & 0xffff);
			out_words[w++] = (uint16_t)((m.move_vertical2_remaining_units >> 16) & 0xffff);
			out_words[w++] = (uint16_t)(m.move_horizontal2_repeat_units & 0xffff);
			out_words[w++] = (uint16_t)((m.move_horizontal2_repeat_units >> 16) & 0xffff);
			out_words[w++] = (uint16_t)(m.move_vertical2_repeat_units & 0xffff);
			out_words[w++] = (uint16_t)((m.move_vertical2_repeat_units >> 16) & 0xffff);
			out_words[w++] = (uint16_t)(0x10 |
			                            (m.trigger_heavy_at_end ? 1 : 0) |
			                            (m.trigger_normal_when_moving ? 2 : 0) |
			                            (m.trigger_heavy_when_moving ? 4 : 0));
			return true;
		}
		out_words[w++] = (uint16_t)m.horizontal_movement_speed;
		out_words[w++] = (uint16_t)m.vertical_movement_speed;
		out_words[w++] = (uint16_t)m.movement_in_progress_sound;
		out_words[w++] = (uint16_t)m.movement_finished_sound;
		out_words[w++] = (uint16_t)m.move_horizontal_angle;
		out_words[w++] = (uint16_t)(m.move_horizontal_remaining_units & 0xffff);
		out_words[w++] = (uint16_t)((m.move_horizontal_remaining_units >> 16) & 0xffff);
		out_words[w++] = (uint16_t)(m.move_vertical_remaining_units & 0xffff);
		out_words[w++] = (uint16_t)((m.move_vertical_remaining_units >> 16) & 0xffff);
		out_words[w++] = (uint16_t)(m.move_horizontal_repeat_units & 0xffff);
		out_words[w++] = (uint16_t)((m.move_horizontal_repeat_units >> 16) & 0xffff);
		out_words[w++] = (uint16_t)(m.move_vertical_repeat_units & 0xffff);
		out_words[w++] = (uint16_t)((m.move_vertical_repeat_units >> 16) & 0xffff);
		out_words[w++] = (uint16_t)((m.trigger_heavy_at_end ? 1 : 0) |
		                            (m.trigger_normal_when_moving ? 2 : 0) |
		                            (m.trigger_heavy_when_moving ? 4 : 0));
		return true;
	}
	return false;
}

void NGRestoreMovingStaticSaveData(uint16_t static_id, const uint16_t *words) {
	// ng_static_id_count is the level's own count, so a save carried to a level
	// with fewer statics cannot write past the table. The table size is checked
	// as well because that count is read straight out of the level file.
	if (!ng_statics_movement_info || static_id >= ng_static_id_count ||
	    static_id >= NG_STATIC_ID_TABLE_SIZE) {
		return;
	}

	NG_MOVEMENT_INFO &m = ng_statics_movement_info[static_id];
	int32_t w = 0;
	if (words[13] & 0x10) {
		// A lane-1 entry (see NGGetMovingStaticSaveData): the second horizontal
		// lane and, since entry 14, the second vertical one.
		m.vertical2_movement_speed = (int16_t)words[1];
		m.move_vertical2_remaining_units = (int32_t)((uint32_t)words[7] | ((uint32_t)words[8] << 16));
		m.move_vertical2_repeat_units = (int32_t)((uint32_t)words[11] | ((uint32_t)words[12] << 16));
		m.horizontal2_movement_speed = (int16_t)words[0];
		m.move_horizontal2_angle = (int16_t)words[4];
		m.move_horizontal2_remaining_units = (int32_t)((uint32_t)words[5] | ((uint32_t)words[6] << 16));
		m.move_horizontal2_repeat_units = (int32_t)((uint32_t)words[9] | ((uint32_t)words[10] << 16));
		m.movement_in_progress_sound = (int16_t)words[2];
		m.movement_finished_sound = (int16_t)words[3];
		m.trigger_heavy_at_end = (words[13] & 1) != 0;
		m.trigger_normal_when_moving = (words[13] & 2) != 0;
		m.trigger_heavy_when_moving = (words[13] & 4) != 0;
		return;
	}
	m.horizontal_movement_speed = (int16_t)words[w++];
	m.vertical_movement_speed = (int16_t)words[w++];
	m.movement_in_progress_sound = (int16_t)words[w++];
	m.movement_finished_sound = (int16_t)words[w++];
	m.move_horizontal_angle = (int16_t)words[w++];
	m.move_horizontal_remaining_units = (int32_t)((uint32_t)words[w] | ((uint32_t)words[w + 1] << 16)); w += 2;
	m.move_vertical_remaining_units = (int32_t)((uint32_t)words[w] | ((uint32_t)words[w + 1] << 16)); w += 2;
	m.move_horizontal_repeat_units = (int32_t)((uint32_t)words[w] | ((uint32_t)words[w + 1] << 16)); w += 2;
	m.move_vertical_repeat_units = (int32_t)((uint32_t)words[w] | ((uint32_t)words[w + 1] << 16)); w += 2;
	uint16_t flags = words[w++];
	m.trigger_heavy_at_end = (flags & 1) != 0;
	m.trigger_normal_when_moving = (flags & 2) != 0;
	m.trigger_heavy_when_moving = (flags & 4) != 0;

	if (T4P_GETENV("T4P_DEBUG_STATIC_MOVE")) {
		fprintf(stderr, "STATICMOVE: restored static %u  vert rem=%d repeat=%d speed=%d | horz rem=%d repeat=%d speed=%d\n",
		        static_id, m.move_vertical_remaining_units, m.move_vertical_repeat_units, m.vertical_movement_speed,
		        m.move_horizontal_remaining_units, m.move_horizontal_repeat_units, m.horizontal_movement_speed);
		fflush(stderr);
	}
}

int32_t NGGetFadeOverrideCount() {
	if (!ng_items_extradata)
		return 0;

	int32_t count = 0;
	for (int32_t i = 0; i < ITEM_COUNT; i++) {
		if (ng_items_extradata[i].fade_override != 0)
			count++;
	}
	return count;
}

bool NGGetFadeOverrideSaveData(int32_t index, uint16_t *out_item, uint16_t *out_fade) {
	if (!ng_items_extradata)
		return false;

	int32_t count = 0;
	for (int32_t i = 0; i < ITEM_COUNT; i++) {
		if (ng_items_extradata[i].fade_override == 0)
			continue;
		if (count++ != index)
			continue;

		*out_item = (uint16_t)i;
		*out_fade = (uint16_t)ng_items_extradata[i].fade_override;
		return true;
	}
	return false;
}

void NGRestoreFadeOverride(uint16_t item, uint16_t fade) {
	if (!ng_items_extradata || item >= ITEM_COUNT)
		return;

	ng_items_extradata[item].fade_override = (int16_t)fade;
}

#if T4P_LEGACY_SAVES
// A pre-658 chunk (no NG_ITEM_MOVEMENT_CHUNK_V2 on its count word) used flag bit
// 0x10 for two things: the lane-1 ENTRY marker (log 620) and, from log 629, the
// lane-0 PARAM flag. The writer emits an item's lane-0 entry before its lane-1
// entry, so an item's SECOND entry is its lane-1 entry. A FIRST entry with 0x10
// is read as a lane-0 PARAM move: that keeps the saved speed and the
// flipeffect-178 tag, which a 629..657 save of a sideways F166/F167 move needs.
// The one case it misfiles - a lane-1-only entry (lane 0 already finished) -
// restores into lane 0 instead, which travels exactly the same path.
bool NGMovementEntryIsLane1Legacy(const uint16_t *words, bool item_seen_before) {
	if (!(words[13] & 0x10))
		return false;
	if (item_seen_before)
		return true;
	return false;
}
#endif

void NGRestoreMovingItemSaveData(uint16_t item, const uint16_t *words, bool lane1_entry) {
	if (!ng_items_extradata || item >= ITEM_COUNT)
		return;

	NG_MOVEMENT_INFO &m = ng_items_extradata[item].movement_info;
	int32_t w = 0;
	if (lane1_entry) {
		// A lane-1 entry (see NGGetMovingItemSaveData): the second horizontal
		// lane and, since entry 14, the second vertical one.
		m.vertical2_movement_speed = (int16_t)words[1];
		m.move_vertical2_remaining_units = (int32_t)((uint32_t)words[7] | ((uint32_t)words[8] << 16));
		m.move_vertical2_repeat_units = (int32_t)((uint32_t)words[11] | ((uint32_t)words[12] << 16));
		m.horizontal2_movement_speed = (int16_t)words[0];
		m.move_horizontal2_angle = (int16_t)words[4];
		m.move_horizontal2_remaining_units = (int32_t)((uint32_t)words[5] | ((uint32_t)words[6] << 16));
		m.move_horizontal2_repeat_units = (int32_t)((uint32_t)words[9] | ((uint32_t)words[10] << 16));
		// 0x20 on a lane-1 entry exists only in a v2 chunk. A legacy lane-1
		// entry never had it, but the same item's lane-0 entry (restored first)
		// has carried lane 1's param flag as its own 0x20 since log 629 - so
		// keep that rather than clearing it. A param move keeps its saved
		// speed, exactly as lane 0 does since log 657.
		m.lane1_param_move = m.lane1_param_move || (words[13] & 0x20) != 0;
		if (m.horizontal2_movement_speed != 0 && !m.lane1_param_move) {
			int32_t derived = NGGetMoveActionSpeed(item);
			m.horizontal2_movement_speed = (int16_t)(m.horizontal2_movement_speed > 0 ? derived : -derived);
		}
		m.movement_in_progress_sound = (int16_t)words[2];
		m.movement_finished_sound = (int16_t)words[3];
		m.trigger_heavy_at_end = (words[13] & 1) != 0;
		m.trigger_normal_when_moving = (words[13] & 2) != 0;
		m.trigger_heavy_when_moving = (words[13] & 4) != 0;
		NGDebugTraceItemMovement("restore-lane1", (int32_t)item);
		return;
	}
	m.horizontal_movement_speed = (int16_t)words[w++];
	m.vertical_movement_speed = (int16_t)words[w++];
	m.movement_in_progress_sound = (int16_t)words[w++];
	m.movement_finished_sound = (int16_t)words[w++];
	m.move_horizontal_angle = (int16_t)words[w++];
	m.move_horizontal_remaining_units = (int32_t)((uint32_t)words[w] | ((uint32_t)words[w + 1] << 16)); w += 2;
	m.move_vertical_remaining_units = (int32_t)((uint32_t)words[w] | ((uint32_t)words[w + 1] << 16)); w += 2;
	m.move_horizontal_repeat_units = (int32_t)((uint32_t)words[w] | ((uint32_t)words[w + 1] << 16)); w += 2;
	m.move_vertical_repeat_units = (int32_t)((uint32_t)words[w] | ((uint32_t)words[w + 1] << 16)); w += 2;
	uint16_t flags = words[w++];
	m.trigger_heavy_at_end = (flags & 1) != 0;
	m.trigger_normal_when_moving = (flags & 2) != 0;
	m.trigger_heavy_when_moving = (flags & 4) != 0;
	// Bit 8: see the comment beside the write. A pre-log-516 save has it clear,
	// which restores the old (wrong) behaviour for that save only - there is no
	// way to recover a permission the file never recorded.
	m.ignore_floor_collision = (flags & 8) != 0;
	// Bits 0x10/0x20/0x40: lane origin (log 629). A save from before them has
	// them clear, so its in-flight moves read as click moves and flipeffect
	// 178 leaves them alone until they finish - the pre-629 behaviour.
	m.lane0_param_move = (flags & 0x10) != 0;
	m.lane1_param_move = (flags & 0x20) != 0;
	m.vertical_param_move = (flags & 0x40) != 0;

	// The speed MAGNITUDE is derived state (the ANIMATING-OCB rule in
	// NGGetMoveActionSpeed), so re-derive it here and keep only the saved
	// DIRECTION. A save written while the engine still hardcoded 32 would
	// otherwise keep re-poisoning an OCB-tuned mover forever - Yeshe's
	// levitation stayed a vibration on reload even after the rule was fixed,
	// because his in-flight hover state restored speed 32 from the save.
	{
		// ...but ONLY for the click actions (30-35) that rule belongs to. A
		// PARAM_MOVE_ITEM move (flipeffects 166/167) runs at its script record's
		// own speed, which the save holds verbatim - re-deriving it made TR
		// Requiem's Inferno doppelganger (record speed 8) descend at 32 after
		// every reload, and from a mid-descent save a 32-unit step never lands
		// on the exact heights its pentagram TriggerGroups test for equality,
		// so the "burn Lara" penalty could never fire (log 657).
		int32_t derived = NGGetMoveActionSpeed(item);
		if (m.vertical_movement_speed != 0 && !m.vertical_param_move) {
			m.vertical_movement_speed = (int16_t)(m.vertical_movement_speed > 0 ? derived : -derived);
		}
		if (m.horizontal_movement_speed != 0 && !m.lane0_param_move) {
			m.horizontal_movement_speed = (int16_t)(m.horizontal_movement_speed > 0 ? derived : -derived);
		}
	}

	if (T4P_GETENV("T4P_DEBUG_ITEM_MOVEMENT")) {
		fprintf(stderr, "ITEMMOVE: restored item %u  vert rem=%d repeat=%d speed=%d | horz rem=%d repeat=%d speed=%d\n",
		        item, m.move_vertical_remaining_units, m.move_vertical_repeat_units, m.vertical_movement_speed,
		        m.move_horizontal_remaining_units, m.move_horizontal_repeat_units, m.horizontal_movement_speed);
		fflush(stderr);
	}

	NGDebugTraceItemMovement("restore", (int32_t)item);
}

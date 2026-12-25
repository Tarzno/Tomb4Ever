// Plugin_Drones by Paolone, from his TRNG Plugin SDK
// (http://www.trlevelmanager.eu/plugin_sdk.htm). The SDK states no licence;
// Paolone published its plugin sources for others to build on (TRNG 1.3.0.0,
// 2017) and in March 2024 all the sources of his TRNG tools, asking others to
// carry them on (http://www.trlevelmanager.eu/trng_source.htm, "Do a good action:
// adopt an Engine!"). Adapted for Tomb4Plus in 2026 (log 1318).

#include "../../tomb4/pch.h"

#include "trng_drones.h"
#include "trng.h"
#include "trng_action.h"
#include "trng_arithmetic.h"
#include "trng_cinv_savedata.h"     // NGTrngPluginNumber, the chunk-0x8046 token helpers
#include "trng_extra_state.h"
#include "trng_flipeffect.h"
#include "trng_globaltrigger.h"
#include "trng_inventory.h"
#include "trng_progressive_action.h" // NGCircularOffset - the SDK's GetIncrements; the turned camera
#include "trng_script_parser.h"
#include "trng_tokyosu_savedata.h"
#include "../box.h"
#include "../camera.h"
#include "../collide.h"
#include "../control.h"
#include "../delstuff.h"
#include "../draw.h"
#include "../effect2.h"
#include "../effects.h"
#include "../gameflow.h"
#include "../health.h"
#include "../items.h"
#include "../lara.h"
#include "../lara_states.h"
#include "../newinv.h"
#include "../objects.h"
#include "../savegame.h"
#include "../sound.h"
#include "../sphere.h"
#include "../../specific/3dmath.h"
#include "../../specific/file.h"
#include "../../specific/function_stubs.h"
#include "../../specific/input.h"
#include "../../specific/trng_background.h"
#include "../../tomb4/mod_config.h"

#include <algorithm>

// Plugin_Drones (log 1318): a quadcopter Lara flies with a remote control. The level has ONE real
// drone (slot 506); at the level's start the plugin puts a folded one in its place, a pickup item.
// Lara lays the folded drone on the floor from the inventory (slot 507's animation 0), takes out the
// controller (animation 1, then state 96), the drone opens its arms and she flies it: a view from the
// drone, one behind it, one of Lara looking at it; distance, height, battery, signal and compass as
// texts; landing on floor or water, return to home, a recovery of the last place with a good signal;
// shatters, a magnet for keys, triggers under it. In a cutscene triggers fly it, or it follows Lara.
//
// Transcribed from the plugin's C source (Plugin_Drones.cpp in the SDK, plugin_Drones_VC2010_sources,
// 5,100 lines without comments; its comments explain more than the ones here). The SDK's finished
// Plugin_Drones.dll (24.04.2021, a debug build) has the same record: 622 bytes at 0x10041be0, saved
// whole. The author's help page (plugin_drones.htm) and trigger list (Plugin_Drones.trg) say what a
// level builder expects; where the code does something else that is an error, it is corrected here, a
// `[port]` comment beside it, the list in docs/deliberate-deviations.md.
//
// DRONE's animations: 0 closed (state 0), 1 flying (state 2), 2 the propellers stop (.. state 1, ready),
// 3 shaking after an impact (state 3), 4 the arms close (.. state 7, closed), 5 the arms open (.. state
// 1), 7 rocking on water. DRONE_LARA's: 0 she lays it down (at frame 86), 1 takes the controller, 2
// holds it (state 96), 3 / 6 puts it away / at once when she is hurt, 4 / 5 turning, 7 picks it from
// the water (at frame 16).

enum {
	DRONE = 506,        // TRNG's names since 1.3.1.0; the port's enum calls them CLASSIC_ROLLINGBALL and NEW_SLOT6
	DRONE_LARA = 507,
	AS_DRONE_CONTROLLER = 96,
};

// ---- constants_mine.h
#define PROF_YGAP_TO_KEEP_HEIGHT 128       // how far it sinks before it rises again
#define PROF_GRAVITY_SPEED 5
#define PROF_VSPEED 15
#define PROF_HSPEED 40
#define PROF_MAX_FALLING_SPEED 64
#define PROF_ROTATE_SPEED 512
#define PROF_LARA_ROTATE_SPEED 256
#define PROF_FLOATING_VSPEED 2
#define PROF_GAP_SWINGING_ON_FLOATING 20   // times the room's water strength
#define PROF_FLOATING_PAUSE_ON_PEAK 3
#define PROF_DISTANCE_WATER_FOR_WAVES 512
#define PROF_DURANTE_PAUSE_BETWEEN_WAVES 10
#define PROF_TAKE_OFF_HEIGHT 512
#define PROF_MIN_DISTANCE_LARA_FOR_TAKE_OFF 512
#define PROF_HALF_SIZE_DRONE 100
#define PROF_FULL_HSIZE_DRONE 60
#define PROF_GAP_OVER_FLOOR 12
#define PROF_FLOAT_DISTANCE_MIN 150
#define PROF_FLOAT_DISTANCE_MAX 300
#define PROF_FLOAT_MAX_ORIENT_FACING 0x1800
#define PROF_FLOAT_PICKUP_MAX_SWING 0x800
#define PROF_FLOAT_SWING_SPEED 128
#define PROF_DRONE_MAX_TILT 0x0c00
#define PROF_DRONE_TILT_SPEED 160
#define PROF_SFX_LITTLE_HIT 310
#define PROF_SFX_BIG_HIT 306
#define PROF_SFX_MOTOR 308
#define PROF_MAX_MESSAGE_LIST 5
#define PROF_FRAME_LEAVE_DRONE 86
#define PROF_FRAME_PICKUP_FROM_WATER 16
#define PROF_MORE_DISTANCE_FOR_ONE_WALL 4
#define PROF_WARN_LEVEL_LOW_BATTERY 10
#define PROF_BATTERY_LEVEL_EMERGENCY_LANDING 5.0f
#define PROF_WARN_LEVEL_LOW_SIGNAL 20
#define PROF_SIGNAL_LEVEL_EMERGENCY 5
#define PROF_CONTROLLER_LARA_YGAP -654
#define PROF_FRAME_DURATE_WARNINGS 30
#define PROF_SHORT_TIME_WARNING_MSG 15
#define PROF_LONG_TIME_WARNING_MSG 50
#define PROF_BLINKING_TIME 15
#define PROF_SECONDS_FOR_HELP_HINT 3
#define PROF_CHASE_CAM_DISTANCE 600
#define PROF_CAM_MAX_TILT 0x38e0
#define PROF_CAM_MIN_TILT 0
#define PROF_SPEED_CAM_TILT 182
#define PROF_DRONE_CAM_DISTANCE 1024
#define MAX_LAST_TARGETS 4
#define DRONE_MAX_ACTIONS 100
#define DRONE_TEXT_SIZE 1024

// The game keys that fly it.
#define DRONE_KEY_FORWARD IN_FORWARD
#define DRONE_KEY_BACKWARD IN_BACK
#define DRONE_KEY_LEFT IN_LEFT
#define DRONE_KEY_RIGHT IN_RIGHT
#define DRONE_KEY_UP IN_SPRINT
#define DRONE_KEY_DOWN IN_DUCK
#define DRONE_KEY_TURN_LEFT (IN_WALK + IN_LEFT)
#define DRONE_KEY_TURN_RIGHT (IN_WALK + IN_RIGHT)
#define DRONE_KEY_CAM_DOWN_TILT (IN_WALK + IN_FORWARD)
#define DRONE_KEY_CAM_UP_TILT (IN_WALK + IN_BACK)
#define DRONE_KEY_TAKE_OFF_LANDING IN_SELECT
#define DRONE_KEY_SWAP_CAM IN_DRAW
#define DRONE_KEY_QUIT (IN_OPTION | IN_DESELECT)
#define DRONE_KEY_SWITCH_LIGHTS IN_JUMP

enum {   // the fields of Customize=CUST_DRONE
	ARG_Flags, ARG_CamViewFlags, ARG_DronePickupSlot, ARG_DroneFullPickupSlot, ARG_ControllerPickupSlot, ARG_BatteryPickupSlot,
	ARG_FirstDroneExtraString, ARG_HelpImageIndex, ARG_MaskImageIndex, ARG_BatteryTime, ARG_MaxDistance, ARG_SpriteCmdId, ARG_Extra1,
	ARG_Extra2, ARG_AMOUNT
};
enum {   // the drone's Extra NG strings, counted from the first
	MSG_HINT_FOR_HELP, MSG_DISTANCE, MSG_SHORT_DISTANCE, MSG_HEIGHT, MSG_SHORT_HEIGHT, MSG_BATTERY, MSG_SHORT_BATTERY, MSG_SIGNAL,
	MSG_SHORT_SIGNAL, MSG_COMPASS, MSG_SHORT_COMPASS, MSG_HELP_TEXT, MSG_LOW_SIGNAL, MSG_LOW_BATTERY, MSG_LOST_DRONE, MSG_EMERGENCY_LANDING,
	MSG_RETURN_TO_HOME, MSG_LOOKING_FOR_LANDING, MSG_TAKEN_ITEM, MSG_OBSTACLE, MSG_LANDING, MSG_READY, MSG_SAFE_RECOVERY, MSG_TAKE_OFF,
	MSG_FAILED_OPERATION, MSG_FALLING_DOWN, MSG_NO_BATTERY, MSG_IMPACT
};
enum {
	VIEW_NO_CAM = 0, VIEW_CAM_DRONE = 1, VIEW_CAM_CHASE_DRONE = 2, VIEW_CAM_LARA = 4, VIEW_CAM_ALL = 7, VIEW_CHAR_HALF = 8,
	VIEW_CHAR_MICRO = 0x10, VIEW_SHOW_TIP_FOR_HELP = 0x40, VIEW_USE_YARDS = 0x80, VIEW_NO_TELE_ON_CHASE_CAM = 0x100,
	VIEW_NO_WARNINGS_ON_CHASE_CAM = 0x200, VIEW_NO_WARNINGS_ON_LARA_CAM = 0x400
};
enum {   // what it is doing
	DP_DRONE_PICKUP = 0x1, DP_QUIT_DRONE_MODE = 0x2, DP_FLYING = 0x4, DP_LANDING = 0x8, DP_RETURN_TO_HOME = 0x10, DP_PREPARING_TO_FLY = 0x20,
	DP_READY = 0x40, DP_PREPARING_TO_PICKUP = 0x80, DP_NO_DRONES = 0x100, DP_TAKE_OFF = 0x200, DP_RECOVER_OLD_HEIGHT = 0x400,
	DP_CHASE_TARGET = 0x800, DP_REACH_Y_TARGET = 0x1000, DP_TURN_LARA = 0x2000, DP_REBOUND_ON_IMPACT = 0x4000, DP_LOST_DRONE = 0x8000,
	DP_NO_SIGNAL = 0x10000, DP_NO_BATTERY = 0x20000, DP_RECOVERING_SAFE_POSITION = 0x40000, DP_EMERGENCY_LANDING = 0x80000,
	DP_HELP_IN_PROGRESS = 0x100000, DP_CRASH_IN_PROGRESS = 0x200000, DP_FAILURE = 0x400000, DP_FLOATING = 0x800000,
	DP_NOISES_ON_SCREEN = 0x1000000, DP_FAILED_TAKE_OFF = 0x2000000
};
enum {
	COLL_NO_COLLISION = 0, COLL_WALL = 1, COLL_CEILING = 2, COLL_MOVEABLE_ITEM = 4, COLL_STATIC_ITEM = 8, COLL_BOX_SECTOR = 0x10, COLL_FLOOR = 0x20
};
enum {
	UCMD_LANDING = 1, UCMD_FALLING_DOWN, UCMD_SHAKE_AND_TROUBLE, UCMD_DIVERT_DRONE, UCMD_ROLLING, UCMD_FOLLOW_LARA, UCMD_QUIT_CUTSCENE
};
enum {
	DRF_FORBIDDEN_BOXES = 0x1, DRF_MAGNET_SKILL = 0x2, DRF_WALL_REDUCTION = 0x8, DRF_USE_BATTERIES = 0x10, DRF_SAFE_RECOVERY = 0x20,
	DRF_PROXIMITY_SENSOR = 0x40, DRF_ENGAGE_PAD_HEAVY = 0x80, DRF_ENGAGE_OVER_HEAVY = 0x100, DRF_ENGAGE_TGROUP_ON_ITEM_COLLISION = 0x200,
	DRF_DESTROY_SHATTERS = 0x400, DRF_NOISE_EFFECT_ON_NO_SIGNAL = 0x800, DRF_ENGAGE_TGROUP_ON_STATIC_COLLISION = 0x1000,
	DRF_NO_TRIGGERS_ON_FOLLOWME = 0x2000, DRF_DYNAMIC_ENGINE_SOUND = 0x4000
};
enum { OCB_MASK_FOR_PICKUP = 0x1ff, OCB_SET_EMPTY_BATTERY = 0x200, OCB_RESET_HUB = 0x400 };
enum { GT_DRONE_COLLIDE_STATIC = 180, GT_DRONE_COLLIDE_ITEM = 181 };
enum { AXN_FREE = 0, AXN_PUT_PICKUP_DRONE = 1, AXN_TILT_DRONE_CAMERA = 2 };
enum { TRIGGER_ALWAYS = 0, TRIGGER_ONCE = 1, TRIGGER_NEVER_MORE = 2 };   // the SDK's TRET_

// ---- structures_mine.h, byte for byte: the record is the plugin's GLOBAL data in a savegame
#pragma pack(push, 1)
struct DRONE_POS { int32_t x, y, z; int16_t room; };
struct DRONE_SPEED { int32_t speed; uint16_t direction; };
struct DRONE_WARNING { int16_t frames; int16_t type; };
struct DRONE_POINT { int32_t x, y; };
struct DRONE_DATA {
	bool test_present;              // the level has a drone and its script a CUST_DRONE
	bool test_just_loaded;
	uint16_t flags, view_flags;     // DRF_, VIEW_
	int32_t drone_phase;            // DP_
	int16_t extra1, extra2;
	int32_t level_now;
	int16_t slot_battery, slot_controller, pickup_drone_slot, pickup_full_drone_slot;
	int16_t first_string_index, help_image_index, mask_image_index;
	int16_t battery_minutes, max_distance, sprite_cmd_id;
	int16_t index_pickup_drone, index_real_drone;   // -1: none lies in the level
	int16_t picked_up_key;                          // the slot of what the magnet holds, -1 nothing
	bool test_stopped_keys;                         // Lara's keys fly the drone
	int32_t old_stop_mask;
	int32_t old_y_to_keep;
	DRONE_POS start_point, last_safe_point, last_position, last_lara_target_ok;
	bool test_suspend_take_off, test_suspend_quit, test_suspend_draw_weapon, test_suspend_help_key, test_suspend_rth_key;
	DRONE_POS target;
	int32_t target_y_only;
	int32_t collision_item_index;
	int16_t collision_static_room;
	int32_t collision_static_index;
	DRONE_SPEED speed_now, speed_old;
	int32_t speed_vertical;
	int32_t view_cam_now, view_cam_old;
	int16_t inc_rot;
	int32_t rebound_h_speed, rebound_v_speed;
	uint16_t rebound_h_direction;
	int32_t rebound_v_lose_height;
	uint16_t last_direction;
	int32_t index_camera;
	int16_t tilt_camera;
	bool test_already_showed_hint, test_visible_real_drone, test_started_save_load_game;
	bool test_suspend_enter, test_suspend_action, test_suspend_inventory, test_suspend_light_switch;
	int16_t index_string_distance, index_string_height, index_string_battery, index_string_signal, index_string_compass;
	int16_t index_string_warnings;
	int16_t warning_frame_durate;
	bool test_telemetry_on, test_wa_warn_telemetry_on;
	int16_t warning_last_msg;
	int32_t battery_level;          // frames
	int16_t tot_messages;
	DRONE_WARNING vet_messages[PROF_MAX_MESSAGE_LIST];
	float perc_battery, perc_signal;
	bool test_collision;
	char buf_last_msg[256];
	bool test_old_collision;
	int32_t falling_speed;
	int32_t blinking_counter;
	bool test_landing_lights;
	int32_t floating_inc_y, floating_pause, float_inc_rot_v, float_inc_rot_t;
	int32_t delay_for_waves;
	float user_change_walls, user_change_distance;
	int32_t user_change_dist_mode, user_change_wall_mode;
	int32_t user_msg_index, user_msg_mode;
	int32_t user_min_h_distnce, user_min_v_distance;
	bool test_user_command;
	int32_t user_command, user_parameter;   // UCMD_
	bool test_mask_image_on, test_cut_scene, test_user_change_pos, test_alitude_limit;
	int32_t altitude_limit;
	bool test_limit_forever;
	int32_t tot_last_targets;
	DRONE_POINT vet_last_target[MAX_LAST_TARGETS];
};
struct DRONE_PICKUP { int32_t index, x, y, z; int16_t room; uint16_t y_rot, slot; };   // the LOCAL data
struct DRONE_ACTION { uint16_t type; int16_t item; uint16_t arg1, arg2; int16_t words[12]; };
#pragma pack(pop)
static_assert(sizeof(DRONE_POS) == 14 && sizeof(DRONE_DATA) == 622 && offsetof(DRONE_DATA, index_pickup_drone) == 0x26 &&
              offsetof(DRONE_DATA, test_visible_real_drone) == 0xbf && offsetof(DRONE_DATA, vet_last_target) == 0x24e &&
              sizeof(DRONE_PICKUP) == 22 && sizeof(DRONE_ACTION) == 32, "Plugin_Drones' records");

static DRONE_DATA drone;            // BaseDrone
static DRONE_PICKUP drone_local;    // MyData.Save.Local
static bool drone_local_loaded;     // TestLoadedLocalData
static DRONE_ACTION drone_actions[DRONE_MAX_ACTIONS];
static int32_t drone_action_count;

// The level's Customize=CUST_DRONE, 14 words.
static int16_t drone_customize[MAX_NG_LEVELS][ARG_AMOUNT];
static uint8_t drone_customize_words[MAX_NG_LEVELS];

static const DRONE_POINT vet_inc_attempts[] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}, {1, -1}, {1, 1}, {-1, 1}, {-1, -1}, {0, 0}};
static const uint16_t vet_direction_attempt[] = {0x4000, 0x0000, 0xc000, 0x8000, 0x6000, 0x2000, 0xe000, 0xa000, 0x0000};
static ITEM_INFO TargetFakeItem;    // what the camera on the drone looks at
static bool drone_removed_cam;      // TestRemovedDroneCam

static bool DroneTrace() {
	static const bool on = T4P_GETENV("T4P_DEBUG_DRONE") != nullptr;
	return on;
}

static void DroneLog(const char *format, ...) {
	char text[512];
	va_list args;
	va_start(args, format);
	vsnprintf(text, sizeof(text), format, args);
	va_end(args);
	// A trigger held by Lara says the same every frame.
	static char last[512];
	if (!strcmp(last, text))
		return;
	snprintf(last, sizeof(last), "%s", text);
	NGLog(NG_LOG_TYPE_ERROR, "Drones: %s", text);
}

// ---- the services of the SDK (trng.cpp) the plugin works with

// CheckFloor and its FLOOR: what the last call found. Zero where the original's cleared structure is.
static struct {
	bool test_full_wall, test_gray_sector;
	int32_t floor_height, ceiling_height, water_height;
	int16_t room_index;
	int32_t middle_x, middle_z;
	int32_t slope_type, slope_click_grade;
} here;

static bool CheckFloor(int32_t x, int32_t y, int32_t z, int32_t room_number) {
	memset(&here, 0, sizeof(here));
	here.middle_x = (x & ~0x3ff) + 511;
	here.middle_z = (z & ~0x3ff) + 511;
	here.room_index = (int16_t)room_number;
	if (room_number < 0 || room_number >= number_rooms) {
		here.test_full_wall = true;
		return false;
	}
	FLOOR_INFO *floor = GetFloor(x, y, z, &here.room_index);
	here.floor_height = GetHeight(floor, x, y, z);
	if (here.floor_height == NO_HEIGHT) {
		here.test_full_wall = true;
		return false;
	}
	const int32_t slope_type = height_type, slope_x = tiltxoff, slope_z = tiltyoff;
	here.ceiling_height = GetCeiling(floor, x, y, z);
	here.water_height = GetWaterHeight(x, y, z, here.room_index);
	// [port] A gray square: a box creatures may not enter. A square without a box is gray for TRNG as well (IsBoxSettore) - in the
	// levels at hand that is every steep slope, and the drone with DRF_FORBIDDEN_BOXES would stop in the air above each of them.
	here.test_gray_sector = floor->box != 0x7ff && floor->box < num_boxes && ((uint16_t)boxes[floor->box].overlap_index & 0x8000);
	here.slope_type = slope_type;
	here.slope_click_grade = abs(slope_z) > abs(slope_x) ? abs(slope_z) : abs(slope_x);
	return true;
}

static void DroneIncrements(uint16_t facing, int32_t *inc_x, int32_t *inc_z, int32_t distance) {
	NGCircularOffset(facing, distance, inc_x, inc_z);
}

static uint16_t GetDirection(int32_t source_x, int32_t source_z, int32_t target_x, int32_t target_z) {
	return (uint16_t)(mGetAngle(source_x, source_z, target_x, target_z) + 0x4000);
}

static int32_t DroneRound(float x) {
	return (int32_t)(x > 0.0 ? x + 0.5 : x - 0.5);
}

static int32_t GetDistanceXZ(int32_t source_x, int32_t source_z, int32_t target_x, int32_t target_z) {
	const double dx = (float)source_x - (float)target_x, dz = (float)source_z - (float)target_z;
	return DroneRound((float)sqrt(dx * dx + dz * dz));
}

static int32_t GetDistanceXYZ(int32_t source_x, int32_t source_y, int32_t source_z, int32_t target_x, int32_t target_y, int32_t target_z) {
	const double dx = (float)source_x - (float)target_x, dy = (float)source_y - (float)target_y, dz = (float)source_z - (float)target_z;
	return DroneRound((float)sqrt(dx * dx + dz * dz + dy * dy));
}

static ITEM_INFO *DroneItem(int32_t index) {
	return index >= 0 && index < ITEM_COUNT ? &items[index] : nullptr;
}

static DRONE_POS DronePosOf(const ITEM_INFO *item) {
	return {item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number};
}

// For a try: the room's own list is not touched (DroneUpdateRoom).
static void DroneSetPos(ITEM_INFO *item, const DRONE_POS &pos) {
	item->pos.x_pos = pos.x;
	item->pos.y_pos = pos.y;
	item->pos.z_pos = pos.z;
	item->room_number = pos.room;
}

// The SDK's FITEM_CREATURE is a bit of the status: active, or not visible yet.
static bool DroneIsCreature(const ITEM_INFO *item) {
	return (item->status & 1) != 0;
}

// SRV_F_EseguiAnimNemico: an animation that runs goes on; the next state is left alone.
static void ForceAnimationForItem(ITEM_INFO *item, int32_t animation) {
	const int32_t anim = objects[item->object_number].anim_index + animation;
	if (item->anim_number == anim || anim < 0 || anim >= num_anims)
		return;
	item->frame_number = anims[anim].frame_base;
	item->current_anim_state = anims[anim].current_anim_state;
	item->anim_number = (int16_t)anim;
}

static void ForceNewAnimationAtFrame(ITEM_INFO *item, int32_t animation, int32_t frame) {
	ForceAnimationForItem(item, animation);
	item->frame_number += frame;
}

static void ForceAnimationForLaraFromSlot(int32_t animation, int32_t slot) {
	const int32_t anim = objects[slot].anim_index + animation;
	if (lara_item->anim_number == anim)
		return;
	if (!objects[slot].loaded || anim < 0 || anim >= num_anims) {
		DroneLog("the level has no animation %d in slot %d for Lara", animation, slot);
		return;
	}
	lara_item->frame_number = anims[anim].frame_base;
	lara_item->current_anim_state = lara_item->goal_anim_state = anims[anim].current_anim_state;
	lara_item->anim_number = (int16_t)anim;
}

static void DroneUpdateRoom(int32_t index) {
	ITEM_INFO *item = &items[index];
	int16_t room_number = item->room_number;
	GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	if (room_number != item->room_number)
		ItemNewRoom((int16_t)index, room_number);
}

static void ForceNewRoomForItem(int32_t index, int16_t new_room) {
	ITEM_INFO *item = &items[index];
	const bool in_loop = InItemControlLoop;
	InItemControlLoop = false;   // at once, not when the items' loop has ended
	GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &new_room);
	ItemNewRoom((int16_t)index, new_room);
	InItemControlLoop = in_loop;
	int16_t room_number = item->room_number;
	FLOOR_INFO *floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	item->floor = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
}

// Find(FIND_ITEMS_SECTOR) / (FIND_STATICS_SECTOR): the square of a place, in the room it is in.
template<class F> static void DroneItemsOnSector(int32_t x, int32_t y, int32_t z, int16_t room_number, F each) {
	GetFloor(x, y, z, &room_number);
	int32_t count = 0;
	for (int16_t i = room[room_number].item_number; i != NO_ITEM && count < ITEM_COUNT; count++) {
		const int16_t next = items[i].next_item;
		if (!((items[i].pos.x_pos ^ x) & ~0x3ff) && !((items[i].pos.z_pos ^ z) & ~0x3ff) && !each(i))
			return;
		i = next;
	}
}

template<class F> static void DroneStaticsOnSector(int32_t x, int32_t y, int32_t z, int16_t room_number, F each) {
	GetFloor(x, y, z, &room_number);
	for (int32_t i = 0; i < room[room_number].num_meshes; i++) {
		MESH_INFO *mesh = &room[room_number].mesh[i];
		if (!((mesh->x ^ x) & ~0x3ff) && !((mesh->z ^ z) & ~0x3ff) && !each(mesh))
			return;
	}
}

static void DroneFlip(int32_t number, int32_t arg1, int32_t arg2) {
	NGPerformTRNGFlipEffect((uint16_t)number, (int16_t)(arg1 | (arg2 << 8)), SCANF_DIRECT_CALL);
}

// TRNG's action 43, without a time.
static void DroneActivate() {
	NGActivateMoveable(drone.index_real_drone, 0, false);
}

// The camera record of its own (CreateNewCamera): one behind the level's.
static OBJECT_VECTOR *DroneCamera() {
	return &camera.fixed[number_cameras];
}

static void DroneBlockKeys() {
	NGSetDisabledInput((uint32_t)IN_ALL & ~(IN_SAVE | IN_LOAD));
}

// GetNewProgrAction
static DRONE_ACTION *DroneNewAction(int32_t type) {
	int32_t i = 0;
	while (i < drone_action_count && drone_actions[i].type != AXN_FREE)
		i++;
	if (i == DRONE_MAX_ACTIONS)
		i = 0;
	else if (i == drone_action_count)
		drone_action_count++;
	drone_actions[i] = DRONE_ACTION();
	drone_actions[i].type = (uint16_t)type;
	drone_actions[i].item = -1;
	return &drone_actions[i];
}

// [port] A place it could go back to: one the drone has been at. The original takes a record never written, at 0, 0, 0.
static bool DroneSafePointKnown() {
	return drone.last_safe_point.room >= 0 && (drone.last_safe_point.x || drone.last_safe_point.z);
}

// [port] The percentage goes with the charge at once. The original works it out in flight alone, so a drone with a fresh
// battery was "out of power" for flipeffects 61 and 73 and for the conditions, until it had flown.
static void DroneSetBattery(int32_t level) {
	drone.battery_level = level;
	drone.perc_battery = drone.battery_minutes > 0 ? (100.0f * level) / (drone.battery_minutes * 60 * 30) : 0;
}

static void RemoveMSG(int32_t type);
static void ShowMessage(bool now, int32_t type, int32_t frames, const char *argument);
static void RemoveMaskImage();
static void RemoveTelemetry();
static void RemoveWarningsTelemetry();
static void EnableWarningsTelemetry();
static void RemoveLastMessages();
static void DisplayShadow(const ITEM_INFO *item, bool show);
static int32_t FindIncrementsForTarget(const DRONE_POS &source, const DRONE_POS &target, int32_t max_inc, int32_t *inc_x, int32_t *inc_y, int32_t *inc_z);
static int32_t ConvertLinearUnitToGameUnits(int32_t meter_yards);
static float ConvertUnits(float game_units);
static float ComputeAmountOfWalls(const DRONE_POS &source, const DRONE_POS &target);
static bool FindTargetRTH(ITEM_INFO *drone_item, const DRONE_POS *new_target);
static void ManageFailure();
static int16_t drone_listed_room;      // the room whose list holds the real drone while its control tries places
static bool drone_signal_reduced;      // flipeffect 48 or 54, "while the drone is over the trigger", counted in this frame
bool ng_drone_quiet_splash;

// ---- texts

// The strings the plugin makes itself (CreateNewExtraString): the first free numbers, as TRNG gives them.
static char *DroneText(int32_t index) {
	return index > 0 && index < MAX_NG_STRINGS ? ng_strings[index] : nullptr;
}

static int16_t DroneNewText() {
	for (int32_t i = 1; i < 1024; i++) {
		if (ng_strings[i])
			continue;
		ng_strings[i] = (char *)SYSTEM_MALLOC(DRONE_TEXT_SIZE);
		ng_strings[i][0] = 0;
		return (int16_t)i;
	}
	return -1;
}

static void DroneFreeText(int16_t *index) {
	if (char *text = DroneText(*index)) {
		NGRemoveExtraStringFromScreen((uint16_t)*index);
		SYSTEM_FREE(text);
		ng_strings[*index] = nullptr;
	}
	*index = -1;
}

static int16_t drone_own_texts[6] = {-1, -1, -1, -1, -1, -1};

static void DroneNewTexts() {
	for (int16_t &index : drone_own_texts) {
		DroneFreeText(&index);
		index = DroneNewText();
	}
	drone.index_string_battery = drone_own_texts[0];
	drone.index_string_compass = drone_own_texts[1];
	drone.index_string_distance = drone_own_texts[2];
	drone.index_string_height = drone_own_texts[3];
	drone.index_string_signal = drone_own_texts[4];
	drone.index_string_warnings = drone_own_texts[5];
}

static void DroneSetText(int32_t index, const char *text) {
	if (char *to = DroneText(index))
		snprintf(to, DRONE_TEXT_SIZE, "%s", text);
}

// The author's string `number` (MSG_), nullptr when the level has none.
static const char *DroneString(int32_t number) {
	return drone.first_string_index == -1 ? nullptr : DroneText(drone.first_string_index + number);
}

// sprintf with the author's string as the format: it takes one text and one number at the most, whatever the string asks for.
static void DroneFormat(char *out, int32_t size, const char *format, const char *text, double value) {
	int32_t n = 0;
	while (*format && n < size - 1) {
		if (*format != '%') {
			out[n++] = *format++;
			continue;
		}
		if (format[1] == '%') {
			out[n++] = '%';
			format += 2;
			continue;
		}
		const char *c = format + 1;
		while (*c && strchr("+-0123456789. #", *c))
			c++;
		char one[24];
		const int32_t length = (int32_t)(c - format) + 1;
		if (!*c || length >= (int32_t)sizeof(one) || !strchr("sdiufgeE", *c)) {
			out[n++] = *format++;
			continue;
		}
		memcpy(one, format, length);
		one[length] = 0;
		int32_t added;
		if (*c == 's')
			added = snprintf(out + n, size - n, one, text ? text : "");
		else if (strchr("diu", *c))
			added = snprintf(out + n, size - n, one, (int32_t)value);
		else
			added = snprintf(out + n, size - n, one, value);
		n = added < 0 ? n : added >= size - n ? size - 1 : n + added;
		format = c + 1;
	}
	out[n] = 0;
}

// Flipeffect 81 with the size of VIEW_CHAR_, then 425. [port] The level's own size of letters is given back: the original
// leaves its own behind for every text the level prints later.
static void DronePrint(int32_t index, int32_t seconds) {
	if (!DroneText(index))
		return;
	const NG_PRINT_STYLE style = ng_persistent_print_style;
	NGSetPrintSizeCharacters(drone.view_flags & VIEW_CHAR_MICRO ? 3 : drone.view_flags & VIEW_CHAR_HALF ? 2 : 0);
	print_ngextra_x_string_on_screen_for_e_seconds((uint16_t)index, (uint8_t)seconds, true);
	ng_persistent_print_style = style;
}

static void DroneUnprint(int32_t index) {
	if (index >= 0)
		NGRemoveExtraStringFromScreen((uint16_t)index);
}

// The length of a string's own place, "#C499:130:"; 0 without one.
static int32_t DroneHeadLength(const char *text) {
	if (!text || text[0] != '#')
		return 0;
	int32_t colons = 0;
	for (int32_t i = 1; text[i]; i++) {
		if (text[i] == ':' && ++colons == 2)
			return i + 1;
	}
	return 0;
}

// ---- the pickup, the real drone, the level's start

static bool IsInventorySlot(int32_t slot) {
	return slot >= PUZZLE_ITEM1 && slot < SWITCH_TYPE1;
}

static bool DroneBatteryFull() {
	return drone.battery_level == drone.battery_minutes * 60 * 30;
}

static void SetDroneVisibility(bool visible) {
	objects[DRONE].draw_routine = visible ? DrawAnimatingItem : nullptr;
	drone.test_visible_real_drone = visible;
}

// Lara has both hands free. [port] The exe's own test for what she uses (0x424C8D) and no flare: the original's (the SDK's
// TestFreeHands) lets her take the controller with a torch in her hand, or while she draws or puts away a weapon.
static bool DroneLaraHandsFree() {
	return lara.gun_status == LG_NO_ARMS && lara.gun_type != WEAPON_FLARE && lara.vehicle == NO_ITEM;
}

// SelectedInventoryItem, TRNG's patch 0x53: the controller, or a folded drone, chosen in the inventory. True when it was used.
bool NGDronesUseItem(int32_t item_slot) {
	if (!drone.test_present)
		return false;
	if (lara_item->current_anim_state != AS_STOP || lara_item->anim_number != LARA_ANIM_BREATH || !DroneLaraHandsFree())
		return false;

	if (item_slot == drone.slot_controller) {
		if (drone.index_pickup_drone == -1) {
			// No folded drone lies there: only one that is out already can be taken over.
			// [port] And not in a cutscene: it answers no key then, and with flipeffect 73 Lara would hold the controller for ever.
			if (!(drone.drone_phase & (DP_FLYING | DP_READY)) || drone.test_cut_scene)
				return false;
			drone.drone_phase &= ~(DP_QUIT_DRONE_MODE | DP_LANDING | DP_EMERGENCY_LANDING | DP_PREPARING_TO_PICKUP | DP_CHASE_TARGET |
			                       DP_REACH_Y_TARGET);
		} else {
			drone.drone_phase |= DP_PREPARING_TO_FLY;
		}
		ForceAnimationForLaraFromSlot(1, DRONE_LARA);
		drone.old_stop_mask = (int32_t)NGGetDisabledInput();
		DroneBlockKeys();
		drone.test_stopped_keys = true;
		return true;
	}

	if (item_slot != drone.pickup_drone_slot && item_slot != drone.pickup_full_drone_slot)
		return false;
	if (item_slot != drone.pickup_full_drone_slot && drone.battery_level == 0) {
		if (DroneString(MSG_NO_BATTERY))   // [port] without a first text there is none; the original prints string 25 of the level's
			DronePrint(drone.first_string_index + MSG_NO_BATTERY, 3);
		return false;
	}

	int32_t inc_x, inc_z;
	DroneIncrements(lara_item->pos.y_rot, &inc_x, &inc_z, 256);
	const int32_t x = lara_item->pos.x_pos + inc_x, y = lara_item->pos.y_pos, z = lara_item->pos.z_pos + inc_z;
	const int16_t room_number = lara_item->room_number;
	if (!CheckFloor(x, y, z, room_number) || here.slope_type != 0 || here.floor_height != y || here.water_height != NO_HEIGHT)
		return false;
	bool free_place = true;
	DroneItemsOnSector(x, y, z, room_number, [&](int32_t i) {
		const ITEM_INFO *item = &items[i];
		if ((DroneIsCreature(item) && !TriggerActive(&items[i])) || item->object_number == DRONE || item->object_number == LARA ||
		        y - 760 > item->pos.y_pos + GetBestFrame(&items[i])[3])
			return true;
		free_place = false;
		return false;
	});
	DroneStaticsOnSector(x, y, z, room_number, [&](const MESH_INFO *mesh) {
		if ((mesh->Flags & 4) || !(mesh->Flags & 1) || y - 760 > mesh->y)
			return true;
		free_place = false;
		return false;
	});
	if (!free_place)
		return false;

	ForceAnimationForLaraFromSlot(0, DRONE_LARA);
	remove_inventory_item((int16_t)item_slot);
	DRONE_ACTION *action = DroneNewAction(AXN_PUT_PICKUP_DRONE);
	action->arg1 = (uint16_t)lara_item->anim_number;
	action->arg2 = PROF_FRAME_LEAVE_DRONE;
	if (item_slot == drone.pickup_full_drone_slot) {
		DroneSetBattery(drone.battery_minutes * 60 * 30);
		drone.drone_phase &= ~(DP_LOST_DRONE | DP_NO_BATTERY);
		RemoveMSG(MSG_LOW_BATTERY);
		RemoveMSG(MSG_LOST_DRONE);
		RemoveMSG(MSG_NO_BATTERY);
	}
	return true;
}

// The folded drone at a place, as TRNG makes an item; -1 when there is no room for one.
static int32_t DroneNewPickup(int32_t slot, const DRONE_POS &pos, int16_t y_rot) {
	const int16_t index = NGCreateNewMoveable((int16_t)slot, pos.x, pos.y, pos.z, pos.room);
	if (index == NO_ITEM) {
		DroneLog("no free item for the folded drone (slot %d)", slot);
		return -1;
	}
	ITEM_INFO *item = &items[index];
	item->pos.x_rot = item->pos.z_rot = 0;
	item->pos.y_rot = y_rot;
	item->shade = (int16_t)0xC210;
	return index;
}

static void DroneStartFloating() {
	drone.drone_phase |= DP_FLOATING;
	drone.float_inc_rot_t = PROF_FLOAT_SWING_SPEED;
	drone.float_inc_rot_v = -(PROF_FLOAT_SWING_SPEED / 2);
	drone.floating_inc_y = PROF_FLOATING_VSPEED;
}

static void RemoveLastMessages() {
	drone.drone_phase &= ~(DP_LANDING | DP_RETURN_TO_HOME | DP_REBOUND_ON_IMPACT | DP_NO_SIGNAL | DP_FAILURE |
									DP_RECOVERING_SAFE_POSITION | DP_EMERGENCY_LANDING | DP_CRASH_IN_PROGRESS);
	RemoveMSG(MSG_LOW_SIGNAL);
	RemoveMSG(MSG_EMERGENCY_LANDING);
	RemoveMSG(MSG_RETURN_TO_HOME);
	RemoveMSG(MSG_LOOKING_FOR_LANDING);
	RemoveMSG(MSG_OBSTACLE);
	RemoveMSG(MSG_LANDING);
	RemoveMSG(MSG_SAFE_RECOVERY);
	RemoveMSG(MSG_FAILED_OPERATION);
	RemoveMSG(MSG_FALLING_DOWN);
	RemoveMSG(MSG_IMPACT);
	RemoveMSG(MSG_NO_BATTERY);
}

static void TransformPickupToRealDrone() {
	ITEM_INFO *real_drone = &items[drone.index_real_drone];
	const ITEM_INFO *pickup = &items[drone.index_pickup_drone];
	real_drone->pos.x_pos = pickup->pos.x_pos;
	real_drone->pos.y_pos = pickup->pos.y_pos;
	real_drone->pos.z_pos = pickup->pos.z_pos;
	real_drone->pos.y_rot = pickup->pos.y_rot;
	real_drone->floor = pickup->floor;
	ForceNewRoomForItem(drone.index_real_drone, pickup->room_number);
	SetDroneVisibility(true);
	DisplayShadow(real_drone, true);
	KillItem((int16_t)drone.index_pickup_drone);
	drone.index_pickup_drone = -1;
	ForceAnimationForItem(real_drone, 5);
	drone.drone_phase |= DP_PREPARING_TO_FLY;
	drone.drone_phase &= ~(DP_NO_DRONES | DP_DRONE_PICKUP);
	RemoveLastMessages();
}

static int32_t TransformDroneToPickUp(int16_t ocb_value) {
	const ITEM_INFO *real_drone = &items[drone.index_real_drone];
	DRONE_POS pos = DronePosOf(real_drone);
	pos.y += PROF_GAP_OVER_FLOOR;
	const int32_t index = DroneNewPickup(DroneBatteryFull() ? drone.pickup_full_drone_slot : drone.pickup_drone_slot, pos, real_drone->pos.y_rot);
	if (index != -1)
		items[index].trigger_flags = ocb_value;
	SetDroneVisibility(false);
	if (drone.drone_phase & DP_HELP_IN_PROGRESS)
		DroneUnprint(drone.first_string_index + MSG_HELP_TEXT);
	if (CheckFloor(real_drone->pos.x_pos, real_drone->pos.y_pos, real_drone->pos.z_pos, real_drone->room_number) && here.water_height != NO_HEIGHT)
		drone.drone_phase |= DP_FLOATING;
	if (drone.drone_phase & DP_FLOATING)
		DroneStartFloating();
	if (index != -1)
		DisplayShadow(&items[index], !(drone.drone_phase & DP_FLOATING));
	drone.drone_phase &= (DP_QUIT_DRONE_MODE | DP_FLOATING);
	drone.drone_phase |= DP_DRONE_PICKUP;
	return index;
}

// [port] The end of whatever was going on when Lara left the last level, or of a drone thrown away (OCB 1024). The original keeps
// all of it: her keys stay dead for good when she flew the drone out of the level, its height limit and its last good place are
// coordinates of another level, a cutscene goes on with a drone that is not there, the mask picture never comes back.
static void DroneLeaveOldLevel() {
	if (drone.test_stopped_keys)
		NGSetDisabledInput((uint32_t)drone.old_stop_mask);
	drone.test_stopped_keys = false;
	drone.test_cut_scene = false;
	drone.test_user_command = false;
	drone.test_mask_image_on = false;
	drone.test_telemetry_on = false;
	drone.test_wa_warn_telemetry_on = false;
	drone.test_alitude_limit = false;
	drone.test_limit_forever = false;
	drone.test_started_save_load_game = false;
	drone.warning_frame_durate = 0;
	drone.last_safe_point = {0, 0, 0, -1};
	drone.last_lara_target_ok = {0, 0, 0, -1};
	drone_removed_cam = false;
	drone.level_now = -1;   // the way back into the same level is an arrival, too
}

// The folded drone of the savegame or of the hub: the port brings items made during play back itself (sgIsLaidItem), under a
// number of its own; the original makes a second one for a hub.
static int32_t DroneFindPickup(const DRONE_PICKUP *pick) {
	int32_t found = -1;
	if (pick->index >= level_items && pick->index < ITEM_COUNT) {
		const ITEM_INFO *item = &items[pick->index];
		if (item->active && item->object_number == pick->slot && item->pos.x_pos == pick->x && item->pos.z_pos == pick->z)
			return pick->index;
	}
	for (int32_t i = level_items; i < ITEM_COUNT; i++) {
		const ITEM_INFO *item = &items[i];
		if (!item->active || (item->object_number != drone.pickup_drone_slot && item->object_number != drone.pickup_full_drone_slot))
			continue;
		if (item->pos.x_pos == pick->x && item->pos.z_pos == pick->z)
			return i;
		found = i;
	}
	return found;
}

// InitializeDroneData, the plugin's cbInitLevel: after the level's items, and after a savegame's or the hub's data.
void NGDronesInitLevel() {
	const int32_t level = gfCurrentLevel;
	if (!NGDronesPresent() || !objects[DRONE].loaded || !drone_customize_words[level]) {
		// A level without a drone: the data waits for the next one that has one. [port] Lara does not wait for her keys. (A level with a drone
		// and no record of its own goes on below, with a savegame's data or the last level's.)
		if (NGDronesPresent() && (!objects[DRONE].loaded || !drone.test_just_loaded))
			DroneLeaveOldLevel();
		if (NGDronesPresent() && objects[DRONE].loaded && !drone.test_just_loaded)
			DroneLog("the level has a drone (slot %d) and no Customize=CUST_DRONE - it does not work", (int32_t)DRONE);
		if (!NGDronesPresent() || !objects[DRONE].loaded || !drone.test_just_loaded) {
			drone.test_present = false;
			return;
		}
	}

	int32_t index = -1;
	for (int32_t i = 0; i < level_items; i++) {
		if (items[i].object_number != DRONE)
			continue;
		if (index == -1)
			index = i;
		else
			DroneLog("another drone in room %d is ignored, the one in room %d is used", items[i].room_number, items[index].room_number);
	}
	if (index == -1) {
		DroneLog("the level has slot %d and no drone in its map", (int32_t)DRONE);
		DroneLeaveOldLevel();
		drone.test_present = false;
		return;
	}
	drone.index_real_drone = (int16_t)index;
	ITEM_INFO *item = &items[index];

	// [port] OCB 1024 throws the old data away when Lara comes here for the first time. The original looks at it again after a
	// savegame of this level or a return to it, and would make a second, full drone.
	if ((item->trigger_flags & OCB_RESET_HUB) && !drone_local_loaded) {
		DroneLeaveOldLevel();
		drone = DRONE_DATA();
		drone.test_visible_real_drone = true;
		drone.index_pickup_drone = -1;
		drone.index_real_drone = (int16_t)index;
	}
	drone.index_pickup_drone = drone_local_loaded ? (int16_t)drone_local.index : (int16_t)-1;
	drone.index_camera = number_cameras;   // [port] after a load as well: the original goes on with no camera record there

	if (drone.test_just_loaded) {
		const bool same_level = drone.level_now == level;
		drone.test_just_loaded = false;
		drone.test_started_save_load_game = false;
		drone.test_suspend_action = drone.test_suspend_enter = drone.test_suspend_inventory = false;
		DroneNewTexts();
		if (drone.index_pickup_drone != -1)
			drone.index_pickup_drone = (int16_t)DroneFindPickup(&drone_local);

		if (same_level) {
			drone_local_loaded = false;
			// The numbers of its texts are new ones, and nothing of them is on screen.
			drone.test_telemetry_on = drone.test_wa_warn_telemetry_on = false;
			if (drone.test_stopped_keys) {
				DroneBlockKeys();
				ShowMessage(true, MSG_READY, 2, nullptr);
				EnableWarningsTelemetry();
			}
			SetDroneVisibility(drone.test_visible_real_drone);
			if (drone.view_cam_now == VIEW_CAM_DRONE || drone.view_cam_now == VIEW_CAM_CHASE_DRONE)
				ShowMessage(true, MSG_READY, 2, nullptr);
			return;
		}

		DroneLeaveOldLevel();
		drone.drone_phase = 0;
		drone.view_cam_now = drone.view_cam_old = VIEW_NO_CAM;
		drone.collision_item_index = -1;
		drone.level_now = level;
		drone.speed_now.speed = drone.speed_old.speed = 0;
		drone.test_collision = drone.test_old_collision = false;
		drone.tot_messages = 0;
		drone.test_present = true;
		DroneActivate();
		SetDroneVisibility(false);
		if (drone_local_loaded) {
			drone_local_loaded = false;
			if (drone_local.index != -1) {
				drone.drone_phase |= DP_DRONE_PICKUP;
				if (drone.index_pickup_drone == -1)
					drone.index_pickup_drone = (int16_t)DroneNewPickup(drone_local.slot, {drone_local.x, drone_local.y, drone_local.z, drone_local.room},
					                                                   (int16_t)drone_local.y_rot);
				if (drone.index_pickup_drone == -1)
					return;
				ITEM_INFO *pickup = &items[drone.index_pickup_drone];
				if (CheckFloor(pickup->pos.x_pos, pickup->pos.y_pos, pickup->pos.z_pos, pickup->room_number) && here.water_height != NO_HEIGHT)
					DroneStartFloating();
				DisplayShadow(pickup, !(drone.drone_phase & DP_FLOATING));
			}
		}
		return;
	}
	drone_local_loaded = false;

	const int16_t *cust = drone_customize[level];
	if (drone_customize_words[level] != ARG_AMOUNT) {
		DroneLog("Customize=CUST_DRONE has %d fields, not %d - the drone does not work", (int32_t)drone_customize_words[level], (int32_t)ARG_AMOUNT);
		return;
	}
	drone.flags = cust[ARG_Flags] == -1 ? 0 : cust[ARG_Flags];
	drone.view_flags = cust[ARG_CamViewFlags] == -1 ? VIEW_CAM_ALL : cust[ARG_CamViewFlags];
	drone.battery_minutes = cust[ARG_BatteryTime] == -1 ? 5 : cust[ARG_BatteryTime];
	drone.max_distance = cust[ARG_MaxDistance] == -1 ? 50 : cust[ARG_MaxDistance];
	drone.sprite_cmd_id = cust[ARG_SpriteCmdId];
	drone.slot_controller = cust[ARG_ControllerPickupSlot];
	drone.slot_battery = cust[ARG_BatteryPickupSlot];
	drone.pickup_drone_slot = cust[ARG_DronePickupSlot];
	drone.pickup_full_drone_slot = cust[ARG_DroneFullPickupSlot];
	drone.first_string_index = cust[ARG_FirstDroneExtraString];
	drone.help_image_index = cust[ARG_HelpImageIndex];
	drone.mask_image_index = cust[ARG_MaskImageIndex];
	drone.extra1 = cust[ARG_Extra1];
	drone.extra2 = cust[ARG_Extra2];
	drone.level_now = level;

	const char *wrong = nullptr;
	if (!IsInventorySlot(drone.pickup_drone_slot))
		wrong = "the slot of the folded drone";
	else if (!IsInventorySlot(drone.slot_controller))
		wrong = "the slot of the controller";
	else if ((drone.flags & DRF_USE_BATTERIES) && !IsInventorySlot(drone.slot_battery))
		wrong = "the slot of the battery";
	else if ((drone.flags & DRF_USE_BATTERIES) && !IsInventorySlot(drone.pickup_full_drone_slot))
		wrong = "the slot of the full folded drone";
	else if (!(drone.view_flags & VIEW_CAM_ALL))
		wrong = "its VIEW_ flags: no view at all";
	else if (drone.battery_minutes < 1)
		wrong = "the battery's time";
	else if (drone.max_distance == 0)
		wrong = "the greatest distance";   // [port] the original divides by it
	if (wrong) {
		DroneLog("Customize=CUST_DRONE names something wrong as %s - the drone does not work", wrong);
		return;
	}
	if (!(drone.flags & DRF_USE_BATTERIES))
		drone.pickup_full_drone_slot = drone.pickup_drone_slot;
	else if (drone.slot_battery < PUZZLE_ITEM1 || drone.slot_battery > PUZZLE_ITEM12)
		DroneLog("Lara can hold only one battery in slot %d", drone.slot_battery);

	drone.battery_level = drone.battery_minutes * 60 * 30;
	drone.perc_battery = 100.0f;
	drone.perc_signal = 100.0f;
	drone.last_safe_point.room = -1;
	drone.picked_up_key = -1;
	const int16_t ocb = item->trigger_flags;
	item->trigger_flags = 0;
	if (ocb & OCB_SET_EMPTY_BATTERY)
		DroneSetBattery(0);
	DroneActivate();
	drone.index_pickup_drone = (int16_t)TransformDroneToPickUp(ocb & OCB_MASK_FOR_PICKUP);
	drone.test_present = true;
	DroneNewTexts();
	drone.user_msg_index = -1;
	if (DroneTrace()) {
		fprintf(stderr, "DRONE: level %d item %d flags %#x views %#x, folded in slots %d / %d, controller %d, battery %d (%d min), lies as item %d\n",
		        level, index, (uint32_t)drone.flags, (uint32_t)drone.view_flags, drone.pickup_drone_slot, drone.pickup_full_drone_slot,
		        drone.slot_controller, drone.slot_battery, drone.battery_minutes, drone.index_pickup_drone);
		fflush(stderr);
	}
}

// ---- the triggers

static void ChangeViewCam(int32_t force_new_view_cam) {
	const int32_t old_view = drone.view_cam_now;
	int32_t i = force_new_view_cam == -1 ? drone.view_cam_now >> 1 : (force_new_view_cam >> 1) + 1;
	// The next view downwards that the level has. [port] After one round there is none: VIEW_NO_CAM. The original goes round for
	// ever, the game stands - with the last VIEW_CAM_ flag taken away, or the view behind the drone the only one and the signal lost.
	const bool no_chase = (drone.drone_phase & DP_LOST_DRONE) && (drone.flags & DRF_NOISE_EFFECT_ON_NO_SIGNAL);
	int32_t tries = 0;
	do {
		if (--i < 0)
			i = 2;
		if (no_chase && (1 << i) == VIEW_CAM_CHASE_DRONE)
			i--;
	} while (!((1 << i) & drone.view_flags) && ++tries < 3);
	drone.view_cam_now = (1 << i) & drone.view_flags;
	RemoveMaskImage();
	RemoveTelemetry();
	RemoveWarningsTelemetry();
	if (drone.tilt_camera < PROF_CAM_MIN_TILT || drone.tilt_camera > PROF_CAM_MAX_TILT) {
		if (drone.view_cam_now == VIEW_CAM_CHASE_DRONE)
			drone.tilt_camera = (PROF_CAM_MIN_TILT + PROF_CAM_MAX_TILT) / 2;
		else if (drone.view_cam_now == VIEW_CAM_DRONE)
			drone.tilt_camera = PROF_CAM_MIN_TILT;
	}
	if (drone.view_cam_now == VIEW_CAM_LARA && (old_view == VIEW_CAM_DRONE || old_view == VIEW_CAM_CHASE_DRONE)) {
		// The camera comes back to Lara's head, ten steps of the way towards the drone.
		DRONE_POS head = DronePosOf(lara_item);
		head.y -= 700;
		int32_t inc_x, inc_y, inc_z;
		FindIncrementsForTarget(DronePosOf(&items[drone.index_real_drone]), head, 64, &inc_x, &inc_y, &inc_z);
		camera.pos.x = head.x + inc_x * 10;
		camera.pos.y = head.y + inc_y * 10;
		camera.pos.z = head.z + inc_z * 10;
		camera.pos.room_number = head.room;
	}
}

// A drone that follows Lara leaves the heavy triggers of its path alone (DRF_NO_TRIGGERS_ON_FOLLOWME).
static bool IgnoraTrigger() {
	return drone.test_user_command && drone.user_command == UCMD_FOLLOW_LARA && (drone.flags & DRF_NO_TRIGGERS_ON_FOLLOWME);
}

static bool DroneFollowsLara() {
	return drone.test_user_command && drone.user_command == UCMD_FOLLOW_LARA;
}

// The one LARA_START_POS with that OCB; nullptr and a line in the log when there is none, or more than one.
static const AIOBJECT *DroneFindStartPos(int32_t flipeffect, int32_t ocb) {
	const AIOBJECT *found = nullptr;
	int32_t count = 0;
	for (int32_t i = 0; i < nAIObjects; i++) {
		if (AIObjects[i].object_number != LARA_START_POS || AIObjects[i].trigger_flags != ocb)
			continue;
		if (!count++)
			found = &AIObjects[i];
	}
	if (count == 1)
		return found;
	DroneLog("flipeffect %d: the level has %d LARA_START_POS with OCB %d, not one", flipeffect, count, ocb);
	return nullptr;
}

// Flipeffects 61 and 73: the drone that can fly a scene now - the folded one on the ground or the real one -, nullptr if none.
static ITEM_INFO *DroneForCutscene(int32_t flipeffect, bool *pickup) {
	if ((drone.drone_phase & DP_NO_DRONES) || (drone.index_pickup_drone == -1 && !drone.test_visible_real_drone)) {
		DroneLog("flipeffect %d: no drone is out now", flipeffect);
		return nullptr;
	}
	if (drone.perc_battery == 0) {
		DroneLog("flipeffect %d: the battery is empty", flipeffect);
		return nullptr;
	}
	*pickup = drone.index_pickup_drone != -1;
	return DroneItem(*pickup ? drone.index_pickup_drone : drone.index_real_drone);
}

// It rises first, by `height` or as far as its goal asks for, then goes there.
static void DroneStartCutscene(const ITEM_INFO *drone_item, bool pickup, int32_t height) {
	drone.test_cut_scene = true;
	drone.drone_phase |= DP_CHASE_TARGET;
	drone.target_y_only = drone_item->pos.y_pos - height;
	if (drone.target.y - 256 < drone.target_y_only) {
		drone.target_y_only = drone.target.y - 256;
		if (pickup && drone.target_y_only > drone_item->pos.y_pos - 256)
			drone.target_y_only = drone_item->pos.y_pos - 256;
	}
	drone.drone_phase |= DP_REACH_Y_TARGET;
	if (pickup)
		TransformPickupToRealDrone();
	else if (!(drone.drone_phase & DP_FLYING))
		drone.drone_phase |= DP_TAKE_OFF;
	drone.drone_phase &= ~(DP_NO_SIGNAL | DP_LOST_DRONE);   // [port] the original clears these bits in the counter for the waves
}

// VetDroneFields: a field of the real drone as the original's item has it, for a variable. False: no such field.
static bool DroneField(ITEM_INFO *item, int32_t field, int32_t *value, bool write) {
	auto word = [&](int16_t &of) {
		if (write)
			of = (int16_t)*value;
		else
			*value = (uint16_t)of;
	};
	auto number = [&](int32_t &of) {
		if (write)
			of = *value;
		else
			*value = of;
	};
	switch (field) {
		case 0:
			if (write)
				item->touch_bits = (uint32_t)*value;
			else
				*value = (int32_t)item->touch_bits;
			return true;
		case 1:
			if (write)
				item->mesh_bits = (uint32_t)*value;
			else
				*value = (int32_t)item->mesh_bits;
			return true;
		case 2: word(item->current_anim_state); return true;
		case 3: word(item->goal_anim_state); return true;
		case 4:
			if (!write || (*value >= 0 && *value < num_anims))   // [port] only one the level has
				word(item->anim_number);
			return true;
		case 5: word(item->frame_number); return true;
		case 6:
			// [port] Through the rooms' lists, and only a room the level has.
			if (!write)
				word(item->room_number);
			else if (*value >= 0 && *value < number_rooms && *value != item->room_number)
				ItemNewRoom((int16_t)(item - items), (int16_t)*value);
			return true;
		case 7: word(item->trigger_flags); return true;
		case 8: word(item->after_death); return true;
		case 9: number(item->pos.x_pos); return true;
		case 10: number(item->pos.y_pos); return true;
		case 11: number(item->pos.z_pos); return true;
		case 12: word(item->pos.x_rot); return true;
		case 13: word(item->pos.y_rot); return true;
		case 14: word(item->pos.z_rot); return true;
		case 15: {
			if (write) {
				item->active = *value & 1;
				item->status = (*value >> 1) & 3;
				item->gravity_status = (*value >> 3) & 1;
				item->hit_status = (*value >> 4) & 1;
				item->collidable = (*value >> 5) & 1;
				item->looked_at = (*value >> 6) & 1;
				item->dynamic_light = (*value >> 7) & 1;
				item->poisoned = (*value >> 8) & 1;
				item->ai_bits = (*value >> 9) & 0x1f;
				item->really_active = (*value >> 14) & 1;
			} else {
				*value = item->active | item->status << 1 | item->gravity_status << 3 | item->hit_status << 4 | item->collidable << 5 |
				         item->looked_at << 6 | item->dynamic_light << 7 | item->poisoned << 8 | item->ai_bits << 9 | item->really_active << 14;
			}
			return true;
		}
		case 16:
			if (write)
				item->meshswap_meshbits = (uint32_t)*value;
			else
				*value = (int32_t)item->meshswap_meshbits;
			return true;
	}
	return false;
}

// cbFlipEffectMine. *answer: when the trigger may run again.
static bool DroneFlipEffect(int32_t number, int32_t timer, int32_t extra, uint32_t flags, int32_t *answer) {
	*answer = TRIGGER_ONCE;
	ITEM_INFO *drone_item = DroneItem(drone.index_real_drone);
	// [port] 61 and 73 start no cutscene while she takes the controller out, either.
	const bool lara_flies = lara_item->current_anim_state == AS_DRONE_CONTROLLER || (drone.test_stopped_keys && (number == 61 || number == 73));
	const bool own_view = drone.view_cam_now == VIEW_CAM_DRONE || drone.view_cam_now == VIEW_CAM_CHASE_DRONE;
	bool pickup = false;
	if (!drone_item && number >= 57)
		return true;   // [port] no level of this game has had a drone yet

	switch (number) {
		case 47:
			DroneSetBattery(drone.battery_minutes * 60 * 30 * timer / 100);
			break;
		case 48:
		case 49:
			drone.user_change_walls = (float)(number == 48 ? timer : -timer);
			drone.user_change_wall_mode = extra;
			if (extra == 2)
				*answer = TRIGGER_ALWAYS;
			break;
		case 54:
		case 55:
			drone.user_change_distance = (float)(number == 54 ? timer : -timer);
			drone.user_change_dist_mode = extra;
			if (extra == 2)
				*answer = TRIGGER_ALWAYS;
			break;
		case 50: drone.flags |= 1 << timer; break;
		case 51: drone.flags &= ~(1 << timer); break;
		case 52:
			drone.user_msg_index = timer;
			drone.user_msg_mode = extra;
			break;
		case 53:
			if (drone.user_msg_index != -1) {
				RemoveMSG(drone.user_msg_index);
				drone.user_msg_index = -1;
			}
			break;
		case 56:
		case 59: {
			const int32_t field = number == 59 ? timer : extra;
			const int16_t value = number == 59 ? (int16_t)NGNumericGetVariable(0x800) : (int16_t)timer;
			switch (field) {
				case ARG_Flags: drone.flags = (uint16_t)value; break;
				case ARG_CamViewFlags: drone.view_flags = (uint16_t)value; break;
				case ARG_DronePickupSlot: drone.pickup_drone_slot = value; break;
				case ARG_DroneFullPickupSlot: drone.pickup_full_drone_slot = value; break;
				case ARG_ControllerPickupSlot: drone.slot_controller = value; break;
				case ARG_BatteryPickupSlot: drone.slot_battery = value; break;
				case ARG_FirstDroneExtraString: drone.first_string_index = value; break;
				case ARG_HelpImageIndex: drone.help_image_index = value; break;
				case ARG_MaskImageIndex: drone.mask_image_index = value; break;
				case ARG_BatteryTime: drone.battery_minutes = value > 0 ? value : 1; break;   // [port] it is divided by
				case ARG_MaxDistance: drone.max_distance = value != 0 ? value : 1; break;
				case ARG_SpriteCmdId: drone.sprite_cmd_id = value; break;
				case ARG_Extra1: drone.extra1 = value; break;
				case ARG_Extra2: drone.extra2 = value; break;
			}
			break;
		}
		case 57:
		case 58:
			if (number == 57)
				drone.view_flags |= 1 << timer;
			else
				drone.view_flags &= ~(1 << timer);
			if (drone.test_stopped_keys)
				ChangeViewCam(drone.view_cam_now);
			break;
		case 60:
			if (IgnoraTrigger() || lara_flies || (timer == drone.view_cam_now && extra * 182 == drone.tilt_camera))
				break;
			if (timer == 0) {
				drone.view_cam_now = VIEW_NO_CAM;
				RemoveTelemetry();
				RemoveWarningsTelemetry();
				RemoveMaskImage();
			} else {
				ChangeViewCam(timer);
				drone.tilt_camera = (int16_t)(extra * 182);
			}
			break;
		case 61: {
			if (IgnoraTrigger())
				break;
			if (!drone.test_present) {
				DroneLog("the level has no working drone");
				*answer = TRIGGER_NEVER_MORE;
				break;
			}
			if (!drone.test_cut_scene && (drone.drone_phase & DP_FLYING))
				break;
			const AIOBJECT *goal = DroneFindStartPos(61, timer);
			if (!goal) {
				*answer = TRIGGER_NEVER_MORE;
				break;
			}
			// [port] While it follows Lara this is the "another cutscene trigger" that ends it (the help page); the original
			// sets the goal and overwrites it with Lara's place in the next frame.
			if (drone.test_cut_scene && !DroneFollowsLara() && goal->x == drone.target.x && goal->y == drone.target.y && goal->z == drone.target.z)
				break;
			if (lara_flies) {
				DroneLog("flipeffect 61: not while Lara flies the drone");
				break;
			}
			const ITEM_INFO *item = DroneForCutscene(61, &pickup);
			if (!item)
				break;
			if (DroneFollowsLara())
				drone.test_user_command = false;
			drone.target = {goal->x, goal->y, goal->z, goal->room_number};
			DroneStartCutscene(item, pickup, ConvertLinearUnitToGameUnits(extra));
			break;
		}
		case 62:
			if (!drone.test_cut_scene || IgnoraTrigger() || !(drone.drone_phase & DP_FLYING))
				break;
			drone_item->pos.y_pos += extra == 0 ? -timer : timer;
			drone.test_user_change_pos = true;
			*answer = TRIGGER_ALWAYS;
			break;
		case 63: {
			if (IgnoraTrigger() || lara_flies || !(drone.drone_phase & DP_FLYING) || !own_view)
				break;
			bool running = false;
			for (int32_t i = 0; i < drone_action_count; i++)
				running |= drone_actions[i].type == AXN_TILT_DRONE_CAMERA;
			if (running)
				break;
			DRONE_ACTION *action = DroneNewAction(AXN_TILT_DRONE_CAMERA);
			action->arg1 = (uint16_t)(extra * 30);
			action->arg2 = (uint16_t)(timer * 182);
			if (extra)   // [port] in 0 seconds is at once; the original divides by it
				action->words[0] = (int16_t)((timer * 182 - drone.tilt_camera) / (extra * 30));
			break;
		}
		case 64:
			if (IgnoraTrigger() || !(drone.drone_phase & DP_FLYING) || drone.test_user_command)
				break;
			drone.test_user_command = true;
			drone.user_command = timer;
			switch (timer) {
				case UCMD_LANDING:
					drone.drone_phase |= DP_LANDING | DP_EMERGENCY_LANDING;
					break;
				case UCMD_FALLING_DOWN:
					drone.drone_phase |= DP_LOST_DRONE | DP_CRASH_IN_PROGRESS | DP_NO_SIGNAL;
					drone.falling_speed = PROF_VSPEED;   // [port] as the plugin's other falls; the original goes on from the last one's
					break;
				case UCMD_SHAKE_AND_TROUBLE:
					drone.drone_phase |= DP_REBOUND_ON_IMPACT;
					ForceAnimationForItem(drone_item, 3);
					drone.rebound_h_direction = drone_item->pos.y_rot;
					drone.rebound_h_speed = drone.rebound_v_speed = 0;
					drone.rebound_v_lose_height = PROF_VSPEED * 3;
					break;
			}
			break;
		case 65: {
			if (drone.test_cut_scene || drone.test_user_command || !(drone.drone_phase & DP_FLYING))
				break;
			const AIOBJECT *goal = DroneFindStartPos(65, timer);
			if (!goal) {
				*answer = TRIGGER_NEVER_MORE;
				break;
			}
			drone.drone_phase &= ~DP_REACH_Y_TARGET;
			drone.test_user_command = true;
			drone.user_command = UCMD_DIVERT_DRONE;
			drone.target = {goal->x, extra == 0 ? drone_item->pos.y_pos : goal->y, goal->z, goal->room_number};
			drone.drone_phase |= DP_CHASE_TARGET;
			break;
		}
		case 66: {
			const int16_t slot = NGGetInventoryObjectIDForByte((uint8_t)timer);
			if (slot == drone.picked_up_key || slot == NO_ITEM)
				break;
			drone.picked_up_key = slot;
			if (extra == 0)
				ShowMessage(false, MSG_TAKEN_ITEM, PROF_LONG_TIME_WARNING_MSG, nullptr);
			break;
		}
		case 67:
			drone.altitude_limit = drone_item->floor - timer * 1024;
			drone.test_alitude_limit = true;
			drone.test_limit_forever = extra == 1;
			*answer = TRIGGER_ALWAYS;
			break;
		case 68:
			drone.test_alitude_limit = false;
			break;
		case 69: {
			if (!(drone.drone_phase & DP_FLYING) || IgnoraTrigger() || !own_view || extra == 0)   // [port] 0 seconds: it divides by them
				break;
			const int32_t inc_rot = 65536 / (extra * 30) * (timer == 1 ? -1 : 1);
			if (drone.test_user_command && drone.user_command == UCMD_ROLLING && drone.user_parameter == inc_rot)
				break;
			drone.test_user_command = true;
			drone.user_command = UCMD_ROLLING;
			drone.user_parameter = inc_rot;
			break;
		}
		case 70:
			// [port] -1 for the real drone while a folded one is there, as its description has it.
			NGNumericOperation32(NG_SET, timer, (uint32_t)(int32_t)(extra == 0 ? (drone.test_visible_real_drone ? drone.index_real_drone : -1)
			                                                                   : drone.index_pickup_drone));
			break;
		case 71:
		case 72: {
			int32_t value = number == 72 ? NGNumericGetVariable(timer) : 0;
			if (!DroneField(drone_item, extra, &value, number == 72))
				DroneLog("flipeffect %d: the drone has no field %d", number, extra);
			else if (number == 71)
				NGNumericOperation32(NG_SET, timer, (uint32_t)value);
			break;
		}
		case 73: {
			if (IgnoraTrigger())
				break;
			if (!drone.test_present) {
				DroneLog("the level has no working drone");
				*answer = TRIGGER_NEVER_MORE;
				break;
			}
			if (!drone.test_cut_scene && lara_flies)
				break;
			const ITEM_INFO *item = DroneForCutscene(73, &pickup);
			if (!item)
				break;
			drone.target = DronePosOf(lara_item);
			DroneStartCutscene(item, pickup, PROF_TAKE_OFF_HEIGHT);
			drone.test_user_command = true;
			drone.user_command = UCMD_FOLLOW_LARA;
			drone.user_min_h_distnce = ConvertLinearUnitToGameUnits(timer);
			drone.user_min_v_distance = ConvertLinearUnitToGameUnits(extra);
			drone.last_lara_target_ok.x = 0;
			break;
		}
		case 74:
			if (!drone.test_cut_scene)
				break;
			drone.test_user_command = true;
			drone.user_command = UCMD_QUIT_CUTSCENE;
			switch (timer) {
				case 0:
					drone.drone_phase |= DP_FAILURE | DP_CRASH_IN_PROGRESS;
					drone.falling_speed = PROF_VSPEED;
					break;
				case 1:
					drone.drone_phase |= DP_LANDING | DP_EMERGENCY_LANDING;
					break;
				case 2:
					drone.drone_phase |= DP_RETURN_TO_HOME;
					if (!FindTargetRTH(drone_item, nullptr))
						ManageFailure();
					break;
			}
			break;
		default:
			return false;
	}
	if (flags & SCANF_BUTTON_ONE_SHOT)
		*answer = TRIGGER_NEVER_MORE;
	return true;
}

// cbConditionMine
static bool DroneCondition(int32_t number, int32_t object, int32_t extra) {
	const bool pickup = (drone.drone_phase & DP_DRONE_PICKUP) != 0;
	const ITEM_INFO *item = DroneItem(pickup ? drone.index_pickup_drone : drone.index_real_drone);
	if (!item)
		return false;
	auto compare = [&](int32_t how, float value) { return how == 0 ? value < object : how == 1 ? value > object : (int32_t)value == object; };
	switch (number) {
		case 1: case 2: case 3:
			return compare(number - 1, drone.perc_signal);
		case 4: case 5: case 6:
			return compare(number - 4, drone.perc_battery);
		case 7: case 8: case 9:
			return compare(number - 7, (float)(int32_t)ConvertUnits((float)GetDistanceXYZ(lara_item->pos.x_pos, lara_item->pos.y_pos + PROF_CONTROLLER_LARA_YGAP,
			               lara_item->pos.z_pos, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos)));
		case 10: case 11: case 12:
			return compare(number - 10, pickup ? 0 : (float)(int32_t)ConvertUnits((float)(drone.start_point.y - item->pos.y_pos)));
		case 13: {
			// [port] The angle between the two directions, the short way round, and a tolerance of half a turn at the most: the
			// original takes the difference of the numbers, 0x8000 is not 0x7fff, a drone flying south is hardly ever "south".
			const int32_t tolerance = extra * 360 / 100 * 182;
			return abs((int16_t)(object * 0x2000 - item->pos.y_rot)) <= tolerance;
		}
		case 14: case 15: case 16:
			return compare(number - 14, pickup ? 0 : (float)(int32_t)ConvertUnits((float)GetDistanceXZ(item->pos.x_pos, item->pos.z_pos, drone.start_point.x,
			               drone.start_point.z)));
		case 17:
			return extra >= 0 && extra <= 2 && compare(extra, (float)drone.speed_now.speed);
		case 18: {
			const bool on_ground = drone.test_visible_real_drone && (drone.drone_phase & DP_READY) && !(drone.drone_phase & DP_FLYING);
			const bool floats = (drone.drone_phase & DP_FLOATING) != 0;
			switch (object) {
				case 0: return (drone.drone_phase & DP_FLYING) != 0;
				case 1: return on_ground && !floats;
				case 2: return !drone.test_visible_real_drone;
				case 3: return on_ground && floats;
				case 4: return !drone.test_visible_real_drone && pickup && !floats;
				case 5: return !drone.test_visible_real_drone && pickup && floats;
				case 6: return NGInventoryItemOp(drone.pickup_drone_slot, NG_INV_OP_GET, 0) > 0 || NGInventoryItemOp(drone.pickup_full_drone_slot, NG_INV_OP_GET, 0) > 0;
				case 7: return NGInventoryItemOp(drone.slot_controller, NG_INV_OP_GET, 0) > 0;
				case 8: return NGInventoryItemOp(drone.slot_battery, NG_INV_OP_GET, 0) > 0;
				case 9: return drone.battery_level == 0;
			}
			return false;
		}
	}
	return false;
}

static bool IsCamForTelemetry() {
	return drone.view_cam_now == VIEW_CAM_DRONE || (drone.view_cam_now == VIEW_CAM_CHASE_DRONE && !(drone.view_flags & VIEW_NO_TELE_ON_CHASE_CAM));
}

static void RemoveWarningsTelemetry() {
	if (!drone.test_wa_warn_telemetry_on || drone.index_string_warnings == -1)
		return;
	DroneUnprint(drone.index_string_warnings);
	drone.test_wa_warn_telemetry_on = false;
}

static void RemoveTelemetry() {
	if (!drone.test_telemetry_on)
		return;
	DroneUnprint(drone.index_string_distance);
	DroneUnprint(drone.index_string_height);
	DroneUnprint(drone.index_string_battery);
	DroneUnprint(drone.index_string_signal);
	DroneUnprint(drone.index_string_compass);
	drone.test_telemetry_on = false;
}

static void EnableWarningsTelemetry() {
	if (drone.test_wa_warn_telemetry_on || drone.index_string_warnings == -1)
		return;
	if (drone.view_cam_now == VIEW_CAM_CHASE_DRONE && (drone.view_flags & VIEW_NO_WARNINGS_ON_CHASE_CAM))
		return;
	if ((drone.view_cam_now == VIEW_CAM_LARA || drone.view_cam_now == VIEW_NO_CAM) && (drone.view_flags & VIEW_NO_WARNINGS_ON_LARA_CAM))
		return;
	if (drone.test_cut_scene && !IsCamForTelemetry())
		return;
	ShowMessage(true, MSG_READY, 2, nullptr);
	DronePrint(drone.index_string_warnings, 0);
	drone.test_wa_warn_telemetry_on = true;
}

static void EnableTelemetry() {
	if (drone.test_telemetry_on)
		return;
	drone.test_telemetry_on = true;
	if (drone.flags & DRF_USE_BATTERIES)
		DronePrint(drone.index_string_battery, 0);
	DronePrint(drone.index_string_compass, 0);
	DronePrint(drone.index_string_distance, 0);
	DronePrint(drone.index_string_height, 0);
	DronePrint(drone.index_string_signal, 0);
}

static void RemoveMSG(int32_t type) {
	if (drone.warning_last_msg == type)
		drone.warning_frame_durate = 0;
	int32_t n = 0;
	for (int32_t i = 0; i < drone.tot_messages; i++) {
		if (drone.vet_messages[i].type != type)
			drone.vet_messages[n++] = drone.vet_messages[i];
	}
	drone.tot_messages = (int16_t)n;
}

// A message's words without its place on the screen.
static const char *GetCleanText(int32_t type) {
	const char *text = DroneString(type);
	if (!text)
		return "Not Found";   // the original's says so too, in capitals
	while (*text == ' ' || *text == '\t')
		text++;
	return text + DroneHeadLength(text);
}

// Puts a message on the warnings' line, or into the queue of five. `argument`: what goes into its %s.
static void ShowMessage(bool now, int32_t type, int32_t frames, const char *argument) {
	const char *text = DroneString(type);
	if (!text || !DroneText(drone.index_string_warnings))
		return;
	if ((drone.warning_frame_durate == 0 && drone.tot_messages == 0) || argument)
		now = true;
	if (!now) {
		for (int32_t i = 0; i < drone.tot_messages; i++) {
			if (drone.vet_messages[i].type == type)
				return;
		}
		if (drone.tot_messages < PROF_MAX_MESSAGE_LIST) {
			drone.tot_messages++;
		} else {
			drone.warning_frame_durate = 0;
			memmove(drone.vet_messages, drone.vet_messages + 1, sizeof(drone.vet_messages[0]) * (PROF_MAX_MESSAGE_LIST - 1));
		}
		drone.vet_messages[drone.tot_messages - 1] = {(int16_t)frames, (int16_t)type};
		return;
	}

	char line[DRONE_TEXT_SIZE];
	if (argument) {
		DroneFormat(line, sizeof(line), text, argument, 0);
		snprintf(drone.buf_last_msg, sizeof(drone.buf_last_msg), "%s", line);
	} else {
		snprintf(line, sizeof(line), "%s", text);
		if (drone.test_cut_scene && type == MSG_READY && DroneHeadLength(line))
			line[DroneHeadLength(line)] = 0;   // "ready" is nothing to say in a cutscene
	}
	// [port] A message whose string names another place is put there (the author's own "Impact" stands lower than the rest): the
	// original leaves the line where its first text was, and cuts that text's head off the new one.
	const char *old = DroneText(drone.index_string_warnings);
	const int32_t head = DroneHeadLength(line);
	const bool moves = drone.test_wa_warn_telemetry_on && (head != DroneHeadLength(old) || strncmp(old, line, head));
	if (moves)
		DroneUnprint(drone.index_string_warnings);
	DroneSetText(drone.index_string_warnings, line);
	if (moves)
		DronePrint(drone.index_string_warnings, 0);
	drone.warning_frame_durate = (int16_t)frames;
	drone.warning_last_msg = (int16_t)type;
}

// The short string of a pair belongs to the mask picture of the view from the drone. [port] Without a mask the long one, as the
// help page has it.
static int32_t DronePairedString(int32_t type) {
	return drone.view_cam_now == VIEW_CAM_DRONE && drone.mask_image_index != -1 ? type + 1 : type;
}

static void UpdateTelemetricValue(int32_t type, int32_t index, const char *text, float value) {
	const char *format = IsCamForTelemetry() ? DroneString(DronePairedString(type)) : nullptr;
	if (!format)
		return;
	char line[DRONE_TEXT_SIZE];
	DroneFormat(line, sizeof(line), format, text, value);
	DroneSetText(index, line);
}

// Metres (or yards): half a square is one.
static float ConvertUnits(float game_units) {
	const float value = game_units / 512.0f;
	return drone.view_flags & VIEW_USE_YARDS ? value * 1.09361f : value;
}

static int32_t ConvertLinearUnitToGameUnits(int32_t meter_yards) {
	float value = (float)meter_yards;
	if (drone.view_flags & VIEW_USE_YARDS)
		value /= 1.09361f;
	return (int32_t)(value * 512.0f);
}

static const char * GetTextFailedPhase(int32_t failed_phase) {
	const char *text;
	switch (failed_phase) {
	case DP_LANDING:
		text = GetCleanText(MSG_LANDING);
		break;
	case DP_EMERGENCY_LANDING:
		text = GetCleanText(MSG_EMERGENCY_LANDING);
		break;
	case DP_RETURN_TO_HOME:
		text = GetCleanText(MSG_RETURN_TO_HOME);
		break;
	case DP_RECOVERING_SAFE_POSITION:
		text = GetCleanText(MSG_SAFE_RECOVERY);
		break;
	default:
		text = "To reach Target";
		break;
	}
	return text;
}

static void UpdateTelemetry(ITEM_INFO *drone_item) {
	float value;
	float max;
	float n_walls;
	int32_t i;
	const char *letter;
	int16_t direction;
	int16_t min_diff;
	int16_t diff_now;
	float distance_now;
	bool test_show_now;
	value = (float) GetDistanceXZ(drone.start_point.x, drone.start_point.z,
					drone_item->pos.x_pos, drone_item->pos.z_pos);
	value = ConvertUnits(value);
	UpdateTelemetricValue(MSG_DISTANCE, drone.index_string_distance, nullptr, value);
	value = (float) (drone.start_point.y - drone_item->pos.y_pos);
	value = ConvertUnits(value);
	UpdateTelemetricValue(MSG_HEIGHT, drone.index_string_height, nullptr, value);
	if (drone.flags & DRF_USE_BATTERIES) {
		max = (float) (drone.battery_minutes * 60 * 30);
		value = (100.0f * drone.battery_level) / max;
		UpdateTelemetricValue(MSG_BATTERY, drone.index_string_battery, nullptr, value);
		if (value < PROF_WARN_LEVEL_LOW_BATTERY) {
			ShowMessage(false, MSG_LOW_BATTERY, PROF_FRAME_DURATE_WARNINGS, nullptr);
		}
		drone.perc_battery = value;
	} else {
		drone.perc_battery = 100;
	}
	// [port] 0x4000 is east, as the plugin's own condition 13 has it; the original writes W there and E for west.
	direction = drone_item->pos.y_rot;
	min_diff = direction;
	letter = "N";
	diff_now = direction - 0x4000;
	if (abs(diff_now) < abs(min_diff)) {
		min_diff = diff_now;
		letter = "E";
	}
	diff_now = direction - 0x7fff;
	if (abs(diff_now) < abs(min_diff)) {
		min_diff = diff_now;
		letter = "S";
	}
	diff_now = direction + 0x4000;
	if (abs(diff_now) < abs(min_diff)) {
		min_diff = diff_now;
		letter = "W";
	}
	value = (float) min_diff;
	value /= (float) (65536.0f/360.0f);
	UpdateTelemetricValue(MSG_COMPASS, drone.index_string_compass, letter, value);
	distance_now = (float) GetDistanceXYZ(lara_item->pos.x_pos, lara_item->pos.y_pos + PROF_CONTROLLER_LARA_YGAP, lara_item->pos.z_pos,
									drone_item->pos.x_pos, drone_item->pos.y_pos, drone_item->pos.z_pos);
	if (distance_now < 512)
		distance_now = 256;
	value = ConvertUnits(distance_now);
	const float user_distance = drone.user_change_distance;
	value += user_distance;
	if (drone.user_change_dist_mode == 2) {
		drone_signal_reduced |= user_distance > 0;
		drone.user_change_distance = 0;
	}
	value = 100.0f - ((value *100.0f) / (float) drone.max_distance);
	if (value <= 1.000f)
		value = 0;
	if (value > 1.000f && (drone.flags & DRF_WALL_REDUCTION) != 0) {
		DRONE_POS hands = DronePosOf(lara_item);
		hands.y += PROF_CONTROLLER_LARA_YGAP;
		n_walls = ComputeAmountOfWalls(hands, DronePosOf(drone_item));
		if (drone.user_change_walls != 0) {
			n_walls = n_walls + (drone.user_change_walls / 4.0f);
			if (drone.user_change_wall_mode == 2) {
				drone_signal_reduced |= drone.user_change_walls > 0;
				drone.user_change_walls = 0;
			}
		}
		if (n_walls != 0) {
			distance_now += (n_walls * 1024.0f * PROF_MORE_DISTANCE_FOR_ONE_WALL);
			value = ConvertUnits(distance_now) + user_distance;   // [port] flipeffects 54 / 55 count here, too
			value = 100.0f - ((value *100.0f) / (float) drone.max_distance);
			if (value < 1.0f)
				value = 0;
		}
	}
	if (value > 100.0)
		value = 100.0;
	if (value < 0)
		value = 0;
	if (drone.test_cut_scene)
		value = 99.9f;
	drone.perc_signal = value;
	UpdateTelemetricValue(MSG_SIGNAL, drone.index_string_signal, nullptr, value);
	if (value < PROF_WARN_LEVEL_LOW_SIGNAL) {
		ShowMessage(false, MSG_LOW_SIGNAL, PROF_SHORT_TIME_WARNING_MSG, nullptr);
	} else {
		if ((drone.drone_phase & DP_NO_BATTERY) == 0) {
			RemoveMSG(MSG_LOST_DRONE);
		}
		RemoveMSG(MSG_LOW_SIGNAL);
	}
	if (drone.drone_phase & DP_CRASH_IN_PROGRESS) {
		ShowMessage(true, MSG_FALLING_DOWN, PROF_FRAME_DURATE_WARNINGS, nullptr);
	}
	if (drone.drone_phase & DP_RETURN_TO_HOME) {
		ShowMessage(false, MSG_RETURN_TO_HOME, PROF_FRAME_DURATE_WARNINGS, nullptr);
	}
	if (drone.drone_phase & DP_LOST_DRONE) {
		ShowMessage(false, MSG_LOST_DRONE, PROF_FRAME_DURATE_WARNINGS, nullptr);
	}
	if (drone.drone_phase & DP_EMERGENCY_LANDING) {
		ShowMessage(false, MSG_EMERGENCY_LANDING, PROF_FRAME_DURATE_WARNINGS, nullptr);
	}
	if ((drone.drone_phase & DP_CHASE_TARGET) != 0 && (drone.drone_phase & DP_LANDING) != 0) {
		ShowMessage(false, MSG_LOOKING_FOR_LANDING, PROF_SHORT_TIME_WARNING_MSG, nullptr);
	}
	if ((drone.drone_phase & DP_CHASE_TARGET) == 0 && (drone.drone_phase & DP_LANDING) != 0) {
		ShowMessage(false, MSG_LANDING, PROF_SHORT_TIME_WARNING_MSG, nullptr);
	}
	if (drone.drone_phase & DP_RECOVERING_SAFE_POSITION) {
		ShowMessage(false, MSG_SAFE_RECOVERY, PROF_LONG_TIME_WARNING_MSG, nullptr);
	}
	if (drone.drone_phase & DP_TAKE_OFF) {
		ShowMessage(false, MSG_TAKE_OFF, PROF_FRAME_DURATE_WARNINGS, nullptr);
	}
	if (drone.drone_phase & DP_REBOUND_ON_IMPACT) {
		ShowMessage(false, MSG_IMPACT, PROF_SHORT_TIME_WARNING_MSG, nullptr);
	}
	if (drone.user_msg_index != -1) {
		test_show_now = false;
		if (drone.user_msg_mode & 0x002)
			test_show_now = true;
		ShowMessage(test_show_now, drone.user_msg_index, PROF_LONG_TIME_WARNING_MSG, nullptr);
		if ((drone.user_msg_mode & 0x001) == 0)
			drone.user_msg_index = -1;
	}
	if (drone.warning_frame_durate > 0) {
		if ((drone.drone_phase & DP_NOISES_ON_SCREEN) == 0)
			drone.warning_frame_durate--;
	}
	if (drone.warning_frame_durate == 0) {
		if (drone.tot_messages > 0) {
			ShowMessage(true, drone.vet_messages[0].type, drone.vet_messages[0].frames, nullptr);
			for (i = 0;i < PROF_MAX_MESSAGE_LIST - 1; i++) {
				drone.vet_messages[i] = drone.vet_messages[i + 1];
			}
			drone.tot_messages--;
		}
	}
	if (drone.warning_frame_durate == 0 && drone.tot_messages == 0 && !drone.test_cut_scene) {
		ShowMessage(true, MSG_READY, PROF_SHORT_TIME_WARNING_MSG, nullptr);
	}
	if (!drone.test_telemetry_on && IsCamForTelemetry())
		EnableTelemetry();
	if (!drone.test_wa_warn_telemetry_on)
		EnableWarningsTelemetry();
}

// ---- pictures

static void ShowMaskImage() {
	if (drone.test_mask_image_on || drone.mask_image_index == -1)
		return;   // [port] IGNORE is "no mask picture" (the help page); the original takes the whole view away then
	NG_IMAGE_COMMAND *image = const_cast<NG_IMAGE_COMMAND *>(NGGetImageCommand(drone.mask_image_index));
	if (!image) {
		DroneLog("the level has no Image= with id %d, the drone's mask", drone.mask_image_index);
		return;
	}
	image->flags &= ~(IF_EFFECT_ZOOM | IF_EFFECT_FROM_TOP | IF_EFFECT_FROM_BOTTOM | IF_EFFECT_FROM_LEFT | IF_EFFECT_FROM_RIGHT | IF_EFFECT_CROSS_FADE);
	image->flags |= IF_POP_IMAGE | IF_OVER_FIXED_CAMERA;
	DroneFlip(217, drone.mask_image_index, 0);
	drone.test_mask_image_on = true;
}

static void RemoveMaskImage() {
	if (!drone.test_mask_image_on)
		return;
	DroneFlip(218, 0, 0);
	drone.test_mask_image_on = false;
}

static void ShowHelp() {
	NG_IMAGE_COMMAND *image = drone.help_image_index == -1 ? nullptr : const_cast<NG_IMAGE_COMMAND *>(NGGetImageCommand(drone.help_image_index));
	if (image) {
		RemoveTelemetry();
		RemoveWarningsTelemetry();
		image->flags &= ~(IF_EFFECT_ZOOM | IF_EFFECT_FROM_TOP | IF_EFFECT_FROM_BOTTOM | IF_POP_IMAGE | IF_EFFECT_FROM_LEFT | IF_EFFECT_FROM_RIGHT |
		                  IF_EFFECT_CROSS_FADE);
		image->flags |= IF_OVER_FIXED_CAMERA | IF_QUIT_ESCAPE;
		const uint32_t keys = NGGetDisabledInput();
		NGSetDisabledInput(0);   // the picture waits for a key
		DroneFlip(217, drone.help_image_index, 0);
		NGSetDisabledInput(keys);
		// [port] The Escape that closed the picture is not the one that puts the controller away.
		drone.test_suspend_quit = drone.test_suspend_inventory = true;
		EnableTelemetry();
		EnableWarningsTelemetry();
		return;
	}
	if (drone.help_image_index != -1)
		DroneLog("the level has no Image= with id %d, the drone's help", drone.help_image_index);
	if (DroneString(MSG_HELP_TEXT)) {
		DronePrint(drone.first_string_index + MSG_HELP_TEXT, 0);
		drone.drone_phase |= DP_HELP_IN_PROGRESS;
	}
}

static bool IsSomeTarget() {
	return (drone.drone_phase & (DP_CHASE_TARGET | DP_REACH_Y_TARGET)) != 0;
}

static bool IsAutomaticPhase() {
	if (drone.drone_phase & (DP_LANDING | DP_RETURN_TO_HOME | DP_PREPARING_TO_PICKUP |
									DP_TAKE_OFF | DP_CHASE_TARGET | DP_REACH_Y_TARGET |
									DP_REBOUND_ON_IMPACT | DP_LOST_DRONE | DP_CRASH_IN_PROGRESS |
									DP_RECOVERING_SAFE_POSITION))
		return true;
	return false;
}

static bool IsToKeepSpecialViewCam(ITEM_INFO *drone_item) {
	if (drone.view_cam_now != VIEW_CAM_DRONE && drone.view_cam_now != VIEW_CAM_CHASE_DRONE)
		return false;
	if (lara_item->current_anim_state != AS_DRONE_CONTROLLER && !drone.test_cut_scene)
		return false;
	if (drone_item->current_anim_state != 7)
		return true;
	if (drone.warning_last_msg != MSG_READY)
		return true;
	if (drone.tot_messages > 0)
		return true;
	return false;
}

static bool IsPhaseForCamView(ITEM_INFO *drone_item) {
	if (lara_item->current_anim_state != AS_DRONE_CONTROLLER && !drone.test_cut_scene)
		return false;
	if ((drone.drone_phase & (DP_FLYING | DP_READY)) == 0) {
		if (drone_item->current_anim_state != 3)
			return false;
	}
	return true;
}

// ---- the drone itself

static void ProcDroneInit(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];
	drone.drone_phase = 0;
	item->current_anim_state = item->goal_anim_state = 0;
	item->anim_number = objects[item->object_number].anim_index;
	item->frame_number = anims[item->anim_number].frame_base;
	item->active = item->gravity_status = item->hit_status = false;
	item->collidable = true;
	item->status = ITEM_INVISIBLE;
	item->pos.y_pos -= PROF_GAP_OVER_FLOOR;
}

// The propellers cut: 10 hit points a frame.
static void ProcDroneCollision(int16_t item_number, ITEM_INFO *l, COLL_INFO *coll) {
	ITEM_INFO *item = &items[item_number];
	if (!drone.test_visible_real_drone || !TriggerActive(item))
		return;
	const int32_t state = item->current_anim_state;
	if (state == 1 || state == 5 || state == 6 || state == 7)
		return;
	if (abs(item->pos.x_pos - l->pos.x_pos) > 1024 || abs(item->pos.y_pos - l->pos.y_pos) > 1024 || abs(item->pos.z_pos - l->pos.z_pos) > 1024)
		return;
	if (!TestBoundsCollide(item, l, coll->radius) || !TestCollision(item, l))
		return;
	if (l->hit_points > 0 && !l->hit_status) {
		l->hit_points -= 10;
		SoundEffect(SFX_LARA_INJURY, &l->pos, SFX_DEFAULT);
		l->hit_status = true;
	}
}

static void QuitDroneMode() {
	if (drone.drone_phase & DP_QUIT_DRONE_MODE)
		return;
	if (!drone.test_cut_scene)
		ForceAnimationForLaraFromSlot(lara_item->hit_status ? 6 : 3, DRONE_LARA);
	drone.drone_phase |= DP_QUIT_DRONE_MODE;
	drone.drone_phase &= ~(DP_READY | DP_TAKE_OFF);
	RemoveMSG(MSG_READY);
	RemoveMSG(MSG_TAKE_OFF);
	if (drone.drone_phase & DP_FLYING) {
		if (!(drone.drone_phase & DP_RETURN_TO_HOME))
			drone.drone_phase |= DP_LANDING;
		return;
	}
	ITEM_INFO *item = &items[drone.index_real_drone];
	if (item->current_anim_state == 1) {
		ForceAnimationForItem(item, 4);
		drone.drone_phase |= DP_PREPARING_TO_PICKUP;
	} else if (item->current_anim_state == 7 && drone.index_pickup_drone == -1) {   // [port] one that lies there already stays the only one
		drone.index_pickup_drone = (int16_t)TransformDroneToPickUp(0);
	}
}

static bool IsDroneMovingUp(int32_t now_y) {
	return now_y < drone.last_position.y;
}

static bool IsThereGeoCollision(int32_t *type_coll, int32_t cord_x, int32_t cord_y, int32_t cord_z, int32_t room) {
	if (!CheckFloor(cord_x, cord_y, cord_z, room)) {
		*type_coll |= COLL_WALL;
		return true;
	}
	if (drone.flags & DRF_FORBIDDEN_BOXES) {
		if (here.test_gray_sector) {
			*type_coll |= COLL_BOX_SECTOR;
			return true;
		}
	}
	if (here.floor_height < (cord_y - PROF_GAP_OVER_FLOOR)) {
		if (cord_y != drone.last_position.y) {
			*type_coll |= COLL_FLOOR;
		} else {
			*type_coll |= COLL_WALL;
		}
		return true;
	}
	if (here.ceiling_height > (cord_y - PROF_FULL_HSIZE_DRONE)) {
		if (IsDroneMovingUp(cord_y)) {
			*type_coll |= COLL_CEILING;
			return true;
		}
		*type_coll |= COLL_WALL;
		return true;
	}
	return false;
}

static void DroneCollidesWithItem(const ITEM_INFO *item, int32_t item_index) {
	NGStoreItemIndexConditional((int16_t)item_index);
	NGDetectedGlobalTriggerEvent(GT_DRONE_COLLIDE_ITEM, item->object_number, false);
	if ((drone.flags & DRF_ENGAGE_TGROUP_ON_ITEM_COLLISION) && item->object_number == drone.extra1) {
		NGStoreItemIndexConditional((int16_t)item_index);
		DroneFlip(371, drone.extra2, 0);
	}
}

static bool DroneIsShatter(int32_t slot) {
	return slot >= ng_levels[gfCurrentLevel].first_shatter_id && slot <= ng_levels[gfCurrentLevel].last_shatter_id;
}

// True when the static broke.
static bool DroneCollidesWithStatic(const MESH_INFO *mesh, int32_t static_id) {
	bool broken = false;
	ng_last_static_found = (int16_t)static_id;
	NGDetectedGlobalTriggerEvent(GT_DRONE_COLLIDE_STATIC, mesh->static_number, false);
	if ((drone.flags & DRF_DESTROY_SHATTERS) && DroneIsShatter(mesh->static_number) && static_id >= 0) {
		DroneFlip(160, static_id & 0xff, static_id >> 8);
		broken = true;
	}
	if ((drone.flags & DRF_ENGAGE_TGROUP_ON_STATIC_COLLISION) && mesh->static_number == drone.extra1) {
		ng_last_static_found = (int16_t)static_id;
		DroneFlip(371, drone.extra2, 0);
	}
	return broken;
}

// The static's room and place there, and its NGLE number (-1: the level's table does not name it).
static bool DroneStaticPlace(const MESH_INFO *mesh, int32_t *room_number, int32_t *index, int32_t *static_id) {
	for (int32_t r = 0; r < number_rooms; r++) {
		if (mesh < room[r].mesh || mesh >= room[r].mesh + room[r].num_meshes)
			continue;
		*room_number = r;
		*index = (int32_t)(mesh - room[r].mesh);
		*static_id = -1;
		for (int32_t i = 0; i < NG_STATIC_ID_TABLE_SIZE; i++) {
			if (ng_static_id_table[i].mesh_id == *index && ng_static_id_table[i].remapped_room_index == r) {
				*static_id = i;
				break;
			}
		}
		return true;
	}
	return false;
}

// What the drone runs into at its item's place, `geo` the point in front of it; test_main: the collision counts for the triggers.
static int32_t CheckCollisionForDrone(ITEM_INFO *drone_item, bool test_main, const DRONE_POS *geo, int32_t cmd_direction) {
	int32_t type_coll = COLL_NO_COLLISION;
	drone.collision_item_index = -1;
	if (IsThereGeoCollision(&type_coll, geo->x, geo->y, geo->z, geo->room))
		return type_coll;
	if ((cmd_direction & DRONE_KEY_FORWARD) == DRONE_KEY_FORWARD) {
		for (int32_t side = -0x4000; side <= 0x4000; side += 0x8000) {
			int32_t inc_x, inc_z;
			DroneIncrements((uint16_t)(drone_item->pos.y_rot + side), &inc_x, &inc_z, PROF_HALF_SIZE_DRONE);
			if (IsThereGeoCollision(&type_coll, geo->x + inc_x, geo->y, geo->z + inc_z, geo->room))
				return type_coll;
		}
	}

	ITEM_INFO *found_items[1024];   // the original's list is one pointer long, and what follows it on the stack
	MESH_INFO *found_statics[1024];
	found_items[0] = nullptr;
	found_statics[0] = nullptr;
	GetCollidedObjects(drone_item, 0, true, found_items, found_statics, true);

	ITEM_INFO *item = found_items[0];
	if (item && item->object_number != DRONE) {
		const int32_t item_index = (int32_t)(item - items);
		const int16_t *box = GetBestFrame(item);
		if (drone_item->pos.y_pos < box[2] + item->pos.y_pos || drone_item->pos.y_pos - PROF_FULL_HSIZE_DRONE > box[3] + item->pos.y_pos) {
			item = nullptr;
		} else if (item->object_number >= KEY_ITEM1 && item->object_number <= KEY_ITEM12) {
			if (test_main)
				DroneCollidesWithItem(item, item_index);
			item = nullptr;
		} else if (DroneIsCreature(item) && !TriggerActive(item)) {
			item = nullptr;
		}
		if (item) {
			type_coll |= COLL_MOVEABLE_ITEM;
			drone.collision_item_index = item_index;
			if (test_main)
				DroneCollidesWithItem(item, item_index);
		}
	}

	const MESH_INFO *mesh = found_statics[0];
	int32_t room_number, index, static_id;
	if (mesh && DroneStaticPlace(mesh, &room_number, &index, &static_id)) {
		bool ignore = !(mesh->Flags & 1);
		if (mesh->Flags & 4) {
			if (test_main)
				DroneCollidesWithStatic(mesh, static_id);
			ignore = true;
		} else if (!ignore && test_main && DroneCollidesWithStatic(mesh, static_id)) {
			ignore = true;
		}
		if (!ignore) {
			type_coll |= COLL_STATIC_ITEM;
			drone.collision_static_index = index;
			drone.collision_static_room = (int16_t)room_number;
			// [port] Once is enough: the original runs the event and the TriggerGroup a second time here.
		}
	}
	return type_coll;
}

static void ManageFailure() {
	const char *arg;
	drone.test_user_command = false;
	if (drone.test_cut_scene) {
		drone.drone_phase &= ~(DP_RETURN_TO_HOME | DP_READY | DP_TAKE_OFF | DP_CHASE_TARGET |
										DP_REACH_Y_TARGET | DP_REBOUND_ON_IMPACT | DP_RECOVERING_SAFE_POSITION);
		if (drone.perc_battery > 0 && (drone.drone_phase & DP_LANDING) == 0) {
			drone.drone_phase |= (DP_LANDING | DP_EMERGENCY_LANDING | DP_FAILURE);
			return;
		}
		drone.drone_phase |= (DP_CRASH_IN_PROGRESS | DP_FAILURE);
		drone.falling_speed = PROF_VSPEED;   // [port] here and below, as in the two other cases
		return;
	}
	if (drone.perc_signal == 0) {
		if ((drone.drone_phase & (DP_LANDING | DP_EMERGENCY_LANDING)) != 0) {
			drone.drone_phase &= ~(DP_LANDING | DP_RETURN_TO_HOME | DP_READY | DP_TAKE_OFF | DP_CHASE_TARGET |
										DP_REACH_Y_TARGET | DP_EMERGENCY_LANDING | DP_REBOUND_ON_IMPACT | DP_RECOVERING_SAFE_POSITION);
			drone.drone_phase |= (DP_CRASH_IN_PROGRESS | DP_FAILURE);
			drone.falling_speed = PROF_VSPEED;
			return;
		}
	}
	if ((drone.drone_phase & DP_LOST_DRONE) != 0 && drone.perc_battery < PROF_BATTERY_LEVEL_EMERGENCY_LANDING) {
		drone.falling_speed = PROF_VSPEED;
		drone.drone_phase &= ~(DP_LANDING | DP_RETURN_TO_HOME | DP_READY | DP_TAKE_OFF | DP_CHASE_TARGET |
										DP_REACH_Y_TARGET | DP_EMERGENCY_LANDING | DP_REBOUND_ON_IMPACT | DP_RECOVERING_SAFE_POSITION);
		drone.drone_phase |= (DP_CRASH_IN_PROGRESS | DP_FAILURE);
		return;
	}
	if (drone.drone_phase & DP_RETURN_TO_HOME) {
		arg = GetTextFailedPhase(DP_RETURN_TO_HOME);
		ShowMessage(true, MSG_FAILED_OPERATION, PROF_LONG_TIME_WARNING_MSG, arg);
		drone.drone_phase &= ~(DP_RETURN_TO_HOME | DP_LANDING | DP_EMERGENCY_LANDING | DP_CHASE_TARGET | DP_REACH_Y_TARGET);
		drone.drone_phase |= (DP_LANDING | DP_EMERGENCY_LANDING | DP_FAILURE);
		return;
	}
	if (drone.drone_phase & DP_RECOVERING_SAFE_POSITION) {
		arg = GetTextFailedPhase(DP_RECOVERING_SAFE_POSITION);
		ShowMessage(true, MSG_FAILED_OPERATION, PROF_LONG_TIME_WARNING_MSG, arg);
		drone.drone_phase &= ~(DP_RECOVERING_SAFE_POSITION | DP_LANDING | DP_EMERGENCY_LANDING | DP_CHASE_TARGET | DP_REACH_Y_TARGET);
		drone.drone_phase |= DP_FAILURE;
		return;
	}
	if ((drone.drone_phase & (DP_LANDING | DP_EMERGENCY_LANDING)) != 0) {
		arg = nullptr;
		if (drone.drone_phase & DP_EMERGENCY_LANDING)
			arg = GetTextFailedPhase(DP_EMERGENCY_LANDING);
		if (arg == nullptr) {
			arg = GetTextFailedPhase(DP_LANDING);
		}
		ShowMessage(true, MSG_FAILED_OPERATION, PROF_LONG_TIME_WARNING_MSG, arg);
		drone.drone_phase &= ~(DP_LANDING | DP_EMERGENCY_LANDING | DP_CHASE_TARGET | DP_REACH_Y_TARGET);
		drone.drone_phase |= DP_FAILURE;
		return;
	}
	if (drone.drone_phase & DP_REBOUND_ON_IMPACT) {
		drone.drone_phase |= DP_CRASH_IN_PROGRESS;
		drone.falling_speed = PROF_VSPEED;
		drone.drone_phase &= ~(DP_LANDING | DP_EMERGENCY_LANDING | DP_RETURN_TO_HOME | DP_READY | DP_TAKE_OFF | DP_CHASE_TARGET |
										DP_REACH_Y_TARGET | DP_REBOUND_ON_IMPACT | DP_RECOVERING_SAFE_POSITION);
		drone.drone_phase |= DP_FAILURE;
		return;
	}
	arg = "To reach target";
	ShowMessage(true, MSG_FAILED_OPERATION, PROF_LONG_TIME_WARNING_MSG, arg);
	drone.drone_phase &= ~(DP_CHASE_TARGET | DP_REACH_Y_TARGET);
	drone.drone_phase |= DP_FAILURE;
}

static void SaveLastTarget(int32_t x, int32_t z) {
	int32_t i;
	int32_t index;
	index = drone.tot_last_targets;
	if (index >= MAX_LAST_TARGETS) {
		for (i = 0;i < MAX_LAST_TARGETS - 1; i++) {
			drone.vet_last_target[i] = drone.vet_last_target[i + 1];
		}
		index = MAX_LAST_TARGETS - 1;
	}
	drone.vet_last_target[index].x = (int32_t) x;
	drone.vet_last_target[index].y = (int32_t) z;
	drone.tot_last_targets = index + 1;
}

static bool IsLastTarget(int32_t x, int32_t z) {
	int32_t i;
	for (i = 0; i < drone.tot_last_targets; i++) {
		if (drone.vet_last_target[i].x == x &&
			drone.vet_last_target[i].y == z)
			return true;
	}
	return false;
}

static bool FindRandomDirectionAsTarget(ITEM_INFO *drone_item) {
	int32_t inc_x;
	int32_t inc_z;
	int32_t i;
	DRONE_POS target;
	DRONE_POS old_pos;
	int32_t end_x, end_z;
	bool test_ok;
	uint16_t save_facing;
	if (CheckFloor(drone_item->pos.x_pos, drone_item->pos.y_pos, drone_item->pos.z_pos, drone_item->room_number)) {
		drone_item->pos.x_pos = here.middle_x;
		drone_item->pos.z_pos = here.middle_z;
	}
	old_pos = DronePosOf(drone_item);
	save_facing = drone_item->pos.y_rot;
	i = 0;
	do {
		inc_x = vet_inc_attempts[i].x;
		inc_z = vet_inc_attempts[i].y;
		drone_item->pos.y_rot = vet_direction_attempt[i];
		if (inc_x != 0 || inc_z != 0) {
			end_x = old_pos.x + inc_x * 1024 * 2;
			end_z = old_pos.z + inc_z * 1024 * 2;
			if (IsLastTarget(end_x, end_z)) {
				test_ok = false;
			} else {
				target = old_pos;
				test_ok = true;
				do {
					target.x += (256 * inc_x);
					target.z += (256 * inc_z);
					if (CheckFloor(target.x, target.y, target.z, target.room)) {
						target.room = here.room_index;
						DroneSetPos(drone_item, target);
						if (CheckCollisionForDrone(drone_item, false, &target, DRONE_KEY_FORWARD) != COLL_NO_COLLISION) {
							test_ok = false;
							break;
						}
					} else {
						test_ok = false;
						break;
					}
				} while (target.x != end_x || target.z != end_z);
			}
			if (test_ok) {
				drone.drone_phase |= DP_CHASE_TARGET;
				drone.target = target;
				SaveLastTarget(end_x, end_z);
				DroneSetPos(drone_item, old_pos);
				drone_item->pos.y_rot = save_facing;
				return true;
			}
		}
		i++;
	} while (inc_x != 0 || inc_z != 0);
	DroneSetPos(drone_item, old_pos);
	drone_item->pos.y_rot = save_facing;
	ManageFailure();
	return false;
}

static bool FindTargetForLanding(ITEM_INFO *drone_item) {
	DRONE_POS target;
	bool test_good_sector;
	ITEM_INFO *found_items[1024];
	MESH_INFO *found_statics[1024];
	DRONE_POS old_pos;
	int32_t i;
	int32_t index_attempt;
	int32_t inc_x, inc_z;
	bool test_stop_box = false;
	int32_t floor_type_temp;
	bool test_on_water;
	bool test_valid_floor;
	int32_t ground_y = 0;
	floor_type_temp = 0;
	old_pos = DronePosOf(drone_item);
	index_attempt = 0;
	target = DronePosOf(drone_item);
	test_good_sector = false;
	while (!test_good_sector) {
		test_on_water = false;
		if (!CheckFloor(target.x, target.y, target.z, target.room)) {
			test_valid_floor = false;
		} else {
			test_valid_floor = true;
			target.y = here.floor_height;
			target.room = here.room_index;
			target.x = here.middle_x;
			target.z = here.middle_z;
			ground_y = here.floor_height;
			if (here.water_height != NO_HEIGHT) {
				test_on_water = true;
				ground_y = here.water_height;
			}
			test_stop_box = false;
			if (drone.flags & DRF_FORBIDDEN_BOXES)
				test_stop_box = here.test_gray_sector;
		}
		if (test_valid_floor && !here.test_full_wall && !test_stop_box &&
						(test_on_water ||
							(here.slope_type == 0 || here.slope_type == floor_type_temp))) {
			test_good_sector = true;
			if (here.slope_type == 1 && !test_on_water) {
				if (here.slope_click_grade >= 2)
					test_good_sector = false;
			}
		}
		if (test_good_sector) {
			if (old_pos.y > ground_y || old_pos.y < here.ceiling_height)
				test_good_sector = false;
		}
		if (test_good_sector) {
			DroneItemsOnSector(target.x, target.y, target.z, target.room, [&](int32_t n) {
				ITEM_INFO *item = &items[n];
				if ((DroneIsCreature(item) && !TriggerActive(item)) || (item->object_number >= KEY_ITEM1 && item->object_number <= KEY_ITEM12) ||
				        item->object_number == DRONE)
					return true;
				test_good_sector = false;
				return false;
			});
			if (test_good_sector) {
				DroneSetPos(drone_item, target);
				found_statics[0] = nullptr;
				GetCollidedObjects(drone_item, 0, true, found_items, found_statics, true);
				// [port] The statics this call found: the original looks at a list another routine left behind, and lands on them.
				// (With a radius of 0 it stops at the first one and closes no list.)
				for (i = 0; i < 1 && found_statics[i]; i++) {
					if (!(found_statics[i]->Flags & 4)) {
						test_good_sector = false;
						break;
					}
				}
			}
		}
		if (!test_good_sector) {
			inc_x = vet_inc_attempts[index_attempt].x;
			inc_z = vet_inc_attempts[index_attempt].y;
			if (inc_x == 0 && inc_z == 0) {
				if (floor_type_temp == 0) {
					floor_type_temp = 1;
					index_attempt = -1;
					inc_x = 0;
					inc_z = 0;
				} else {
					DroneSetPos(drone_item, old_pos);
					FindRandomDirectionAsTarget(drone_item);
					return false;
				}
			}
			target.x = old_pos.x + inc_x * 1024;
			target.z = old_pos.z + inc_z * 1024;
			target.y = old_pos.y;
			target.room = old_pos.room;
			index_attempt++;
		}
	}
	DroneSetPos(drone_item, old_pos);
	if (drone_item->pos.x_pos != target.x || drone_item->pos.z_pos != target.z) {
		drone.drone_phase |= DP_CHASE_TARGET;
		drone.target = target;
	}
	return true;
}

static bool MoveToTarget(ITEM_INFO *drone_item) {
	int32_t inc_x, inc_y, inc_z;
	uint16_t h_direction;
	int32_t dif_y;
	int32_t dif_x, dif_z;
	int16_t inc_rotate;
	inc_x = 0;
	inc_y = 0;
	inc_z = 0;
	inc_rotate = 0;
	if (drone.drone_phase & DP_REACH_Y_TARGET) {
		dif_y = drone.target_y_only - drone_item->pos.y_pos;
		if (dif_y == 0) {
			drone.drone_phase &= ~DP_REACH_Y_TARGET;
		} else {
			if (dif_y != 0) {
				if (dif_y > 0) {
					inc_y = PROF_VSPEED;
					if (dif_y < inc_y)
						inc_y = dif_y;
				} else {
					inc_y = -PROF_VSPEED;
					if (abs(dif_y) < abs(inc_y))
						inc_y = dif_y;
				}
			}
		}
	}
	if ((drone.drone_phase & DP_REACH_Y_TARGET) == 0) {
		if (drone.drone_phase & DP_CHASE_TARGET) {
			dif_x = drone.target.x - drone_item->pos.x_pos;
			dif_z = drone.target.z - drone_item->pos.z_pos;
			inc_x = 0;
			inc_z = 0;
			inc_rotate = 0;
			if (dif_x != 0 || dif_z != 0) {
				if (abs(dif_x) <= PROF_HSPEED && abs(dif_z) <= PROF_HSPEED) {
					inc_x = dif_x;
					inc_z = dif_z;
				} else {
					h_direction = GetDirection(drone_item->pos.x_pos, drone_item->pos.z_pos, drone.target.x, drone.target.z);
					inc_rotate = h_direction - drone_item->pos.y_rot;
					if (inc_rotate != 0) {
						if (inc_rotate < 0) {
							if (abs(inc_rotate) > PROF_ROTATE_SPEED)
								inc_rotate = -PROF_ROTATE_SPEED;
						} else {
							if (abs(inc_rotate) > PROF_ROTATE_SPEED)
								inc_rotate = PROF_ROTATE_SPEED;
						}
					}
					if (abs(inc_rotate)< PROF_ROTATE_SPEED) {
						DroneIncrements(h_direction, &inc_x, &inc_z, PROF_HSPEED);
					}
				}
			}
			if (inc_x == 0 && inc_z == 0 && inc_rotate == 0) {
				drone.drone_phase &= ~DP_CHASE_TARGET;
			}
		}
	}
	drone_item->pos.x_pos += inc_x;
	drone_item->pos.y_pos += inc_y;
	drone_item->pos.z_pos += inc_z;
	drone_item->pos.y_rot += inc_rotate;
	if ((drone.drone_phase & (DP_CHASE_TARGET | DP_REACH_Y_TARGET)) == 0) {
		return true;
	}
	return false;
}

static int32_t FindIncrementsForTarget(const DRONE_POS &source, const DRONE_POS &target, int32_t max_inc, int32_t *inc_x, int32_t *inc_y, int32_t *inc_z) {
	int32_t x_distance;
	int32_t z_distance;
	int32_t y_distance;
	int32_t n_steps = 0;
	*inc_x = *inc_y = *inc_z = 0;   // [port] nothing to do: the original leaves them as they are
	x_distance = target.x - source.x;
	y_distance = target.y - source.y;
	z_distance = target.z - source.z;
	if (abs(x_distance) >= abs(y_distance) && abs(x_distance) >= abs(z_distance)) {
		n_steps = abs(x_distance) / max_inc;
	}
	if (abs(y_distance) >= abs(x_distance) && abs(y_distance) >= abs(z_distance)) {
		n_steps = abs(y_distance) / max_inc;
	}
	if (abs(z_distance) >= abs(x_distance) && abs(z_distance) >= abs(y_distance)) {
		n_steps = abs(z_distance) / max_inc;
	}
	if (n_steps == 0)
		return 0;
	*inc_x = x_distance / n_steps;
	*inc_y = y_distance / n_steps;
	*inc_z = z_distance / n_steps;
	return n_steps;
}

static float ComputeAmountOfWalls(const DRONE_POS &source, const DRONE_POS &target) {
	int32_t inc_x, inc_z;
	int32_t inc_y;
	int32_t n_steps;
	int32_t i;
	DRONE_POS pos;
	float n_walls;
	n_steps = FindIncrementsForTarget(source, target, 200, &inc_x, &inc_y, &inc_z);
	pos = source;
	n_walls = 0;
	for (i = 0; i < n_steps; i++) {
		if (!CheckFloor(pos.x, pos.y, pos.z, pos.room)) {
			n_walls++;
		} else {
			pos.room = here.room_index;
			if (here.floor_height < pos.y) {
				n_walls++;
			} else {
				if (here.ceiling_height > pos.y) {
					n_walls++;
				}
			}
		}
		pos.x += inc_x;
		pos.y += inc_y;
		pos.z += inc_z;
	}
	n_walls /= 4.0f;
	return n_walls;
}

static void UpdateSpeed(uint16_t direction) {
	if (direction == drone.speed_now.direction) {
		drone.speed_now.speed++;
		if (drone.speed_now.speed > PROF_HSPEED)
			drone.speed_now.speed = PROF_HSPEED;
		return;
	}
	if (drone.speed_now.speed > drone.speed_old.speed) {
		drone.speed_old = drone.speed_now;
	}
	drone.speed_now.direction = direction;
	drone.speed_now.speed = 1;
}

static int16_t GetLittlestRotation(int16_t start_rot, int16_t end_rot) {
	int16_t difference;
	if (start_rot == end_rot)
		return 0;
	if ((start_rot >= 16384 || start_rot <= -16384) &&
		(end_rot >= 16384 || end_rot <= -16384)) {
		start_rot += 0x7fff;
		end_rot += 0x7fff;
	}
	difference = end_rot-start_rot;
	return difference;
}

static bool FindTargetRTH(ITEM_INFO *drone_item, const DRONE_POS *new_target) {
	DRONE_POS old_pos;
	DRONE_POS pos_now;
	DRONE_POS geo_pos;
	int32_t attempt;
	int32_t y_end = 0;
	uint16_t save_facing;
	int32_t inc_x, inc_y = 0, inc_z;
	uint16_t direction;
	bool test_ok_h;
	bool test_ok_v;
	int32_t coll_type;
	DRONE_POS target_now;
	bool test_true_rth;
	if (new_target != nullptr) {
		target_now = *new_target;
		test_true_rth = false;
	} else {
		target_now = drone.start_point;
		test_true_rth = true;
	}
	old_pos = DronePosOf(drone_item);
	save_facing = drone_item->pos.y_rot;
	pos_now = DronePosOf(drone_item);
	for (attempt = 0; attempt< 3;attempt++) {
		DroneSetPos(drone_item, pos_now);
		if (!CheckFloor(pos_now.x, pos_now.y, pos_now.z, pos_now.room)) {
			return false;
		}
		test_ok_v = true;
		switch (attempt) {
		case 0:
			inc_y = 0;
			y_end = pos_now.y;
			if (y_end > target_now.y)
				test_ok_v = false;
			break;
		case 1:
			inc_y = -128;
			y_end = target_now.y - 1024 * 4;
			if (y_end < here.ceiling_height)
				y_end = here.ceiling_height + 256;
			if (y_end > target_now.y)
				test_ok_v = false;
			if (y_end > pos_now.y)
				test_ok_v = false;
			drone_item->pos.y_pos = target_now.y;
			if (test_ok_v && test_true_rth) {
				drone_item->pos.y_pos -= 128;
			}
			break;
		case 2:
			inc_y = +128;
			if (drone_item->pos.y_pos > target_now.y)
				test_ok_v = false;
			y_end = pos_now.y + 1024 * 4;
			if (y_end < target_now.y) {
				y_end = target_now.y - 1024;
			}
			if (y_end > here.floor_height)
				y_end = here.floor_height - 256;
			if (y_end < pos_now.y)
				test_ok_v = false;
			break;
		}
		while (test_ok_v) {
			drone_item->pos.y_pos += inc_y;
			direction = GetDirection(drone_item->pos.x_pos, drone_item->pos.z_pos, target_now.x, target_now.z);
			drone_item->pos.y_rot = direction;
			DroneIncrements(direction, &inc_x, &inc_z, 256);
			test_ok_h = true;
			// [port] Above the goal already: the original takes a step first, is past it and flies on to the next wall - "Failed: Return To Home".
			const bool there = abs(drone_item->pos.x_pos - target_now.x) < 200 && abs(drone_item->pos.z_pos - target_now.z) < 200;
			while (!there && test_ok_h) {
				drone_item->pos.x_pos += inc_x;
				drone_item->pos.z_pos += inc_z;
				if (CheckFloor(drone_item->pos.x_pos, drone_item->pos.y_pos, drone_item->pos.z_pos, drone_item->room_number)) {
					drone_item->room_number = here.room_index;
				}
				geo_pos = DronePosOf(drone_item);
				coll_type = CheckCollisionForDrone(drone_item, false, &geo_pos, DRONE_KEY_FORWARD);
				if (coll_type != COLL_NO_COLLISION) {
					test_ok_h = false;
				} else {
					if (abs(drone_item->pos.x_pos - target_now.x) < 200 &&
							abs(drone_item->pos.z_pos - target_now.z) < 200)
						break;
				}
			}
			if (test_ok_h) {
				drone.target = target_now;
				drone.target_y_only = drone_item->pos.y_pos;
				if (drone.target_y_only != drone.target.y) {
					drone.drone_phase |= DP_REACH_Y_TARGET;
				}
				drone.drone_phase |= DP_CHASE_TARGET;
				DroneSetPos(drone_item, old_pos);
				drone_item->pos.y_rot = save_facing;
				return true;
			}
			// [port] Past the end counts as well: under a ceiling just above the goal the original steps by it and never ends.
			if (abs(y_end - drone_item->pos.y_pos) < 200 || (inc_y < 0 && drone_item->pos.y_pos <= y_end) || (inc_y > 0 && drone_item->pos.y_pos >= y_end)) {
				break;
			}
			drone_item->pos.x_pos = pos_now.x;
			drone_item->pos.z_pos = pos_now.z;
			drone_item->room_number = pos_now.room;   // [port] the original keeps the room where the last try ended
		}
	}
	DroneSetPos(drone_item, old_pos);
	drone_item->pos.y_rot = save_facing;
	return false;
}

static void AvoidItemsForCrash(ITEM_INFO * drone_item) {
	int32_t coll_type;
	DRONE_POS geo;
	DRONE_POS old_pos;
	int32_t i;
	int32_t inc_x, inc_z;
	int32_t new_y;
	old_pos = DronePosOf(drone_item);
	new_y = drone_item->pos.y_pos;
	if ((new_y + PROF_GAP_OVER_FLOOR) > drone_item->floor)
		new_y = drone_item->floor - PROF_GAP_OVER_FLOOR;
	drone_item->pos.y_pos = new_y;
	if (CheckFloor(drone_item->pos.x_pos, drone_item->pos.y_pos, drone_item->pos.z_pos, drone_item->room_number)) {
		drone_item->pos.x_pos = here.middle_x;
		drone_item->pos.z_pos = here.middle_z;
	}
	i = 0;
	do {
		drone_item->pos.y_pos = new_y;
		geo = DronePosOf(drone_item);
		coll_type = CheckCollisionForDrone(drone_item, false, &geo, DRONE_KEY_DOWN);
		if (coll_type != COLL_NO_COLLISION) {
			DroneSetPos(drone_item, old_pos);
			inc_x = vet_inc_attempts[i].x * 1024;
			inc_z = vet_inc_attempts[i].y * 1024;
			if (inc_x == 0 && inc_z == 0) {
				DroneSetPos(drone_item, old_pos);
				return;
			}
			drone_item->pos.x_pos = old_pos.x + inc_x;
			drone_item->pos.z_pos = old_pos.z + inc_z;
			i++;
		}
	} while (coll_type != COLL_NO_COLLISION);
	drone_item->pos.y_pos = old_pos.y;
}

static void ChangeBackLight(ITEM_INFO *drone_item, bool test_switch_on) {
	if (test_switch_on) {
		drone_item->mesh_bits |= 2;
	} else {
		drone_item->mesh_bits &= ~2;
	}
}

static void BlinkBackLight(ITEM_INFO *drone_item) {
	drone.blinking_counter++;
	if (drone.blinking_counter >= PROF_BLINKING_TIME) {
		drone.blinking_counter = 0;
		if (drone_item->mesh_bits & 0x0002) {
			drone_item->mesh_bits &= ~2;
		} else {
			drone_item->mesh_bits |= 2;
		}
	}
}

static void AddRealLight(ITEM_INFO *drone_item) {
	int32_t inc_x, inc_z;
	int32_t x, z;
	int32_t y;
	if ((drone_item->mesh_bits & 0x2) == 0)
		return;
	if (drone_item->current_anim_state == 7)
		return;
	if (!drone.test_visible_real_drone)
		return;
	DroneIncrements(drone_item->pos.y_rot + 0x7fff, &inc_x, &inc_z, PROF_HALF_SIZE_DRONE);
	x = drone_item->pos.x_pos + inc_x;
	z = drone_item->pos.z_pos + inc_z;
	y = drone_item->pos.y_pos - (PROF_FULL_HSIZE_DRONE /2);
	TriggerDynamic(x, y, z, 16, 0, 200, 0);
}

static void FloatingDrone(DRONE_POS *drone_pos) {
	int32_t min;
	int32_t max;
	int32_t water_strenght;
	int32_t inc_y;
	int32_t y_base;
	drone.floating_pause--;
	if (drone.floating_pause > 0)
		return;
	drone.floating_pause = 0;
	if (!CheckFloor(drone_pos->x, drone_pos->y + 200, drone_pos->z, drone_pos->room))
		return;
	water_strenght = room[here.room_index].ReverbType;
	y_base = here.water_height + (PROF_FULL_HSIZE_DRONE / 2);
	min = y_base - (PROF_GAP_SWINGING_ON_FLOATING * water_strenght);
	max = y_base + (PROF_GAP_SWINGING_ON_FLOATING * water_strenght);
	inc_y = drone.floating_inc_y;
	if (inc_y > 0) {
		drone_pos->y += inc_y;
		if (drone_pos->y >= max) {
			drone_pos->y = max;
			drone.floating_inc_y = -PROF_FLOATING_VSPEED;
			drone.floating_pause = PROF_FLOATING_PAUSE_ON_PEAK;
			SetupRipple(drone_pos->x, here.water_height, drone_pos->z, PROF_HALF_SIZE_DRONE, 2);
		}
	}
	if (inc_y < 0) {
		drone_pos->y += inc_y;
		if (drone_pos->y < min) {
			drone_pos->y = min;
			drone.floating_inc_y = +PROF_FLOATING_VSPEED;
			drone.floating_pause = PROF_FLOATING_PAUSE_ON_PEAK;
		}
	}
}

static void DisplayShadow(const ITEM_INFO *item, bool show) {
	objects[item->object_number].shadow_size = show ? 128 : 0;
}

static void HandlePickupDrone() {
	DRONE_POS temp_pos;
	DRONE_POS new_pos;
	ITEM_INFO *drone_item;
	int32_t index;
	int32_t anim_index;
	int32_t frame_now;
	int32_t distance;
	int16_t direction;
	int32_t ideal_distance;
	int32_t inc_x, inc_z;
	bool test_ok;
	index = drone.index_pickup_drone;
	if (index == -1)
		return;
	drone_item = &items[index];
	temp_pos = DronePosOf(drone_item);
	FloatingDrone(&temp_pos);
	DroneSetPos(drone_item, temp_pos);
	anim_index = objects[DRONE_LARA].anim_index + 7;
	if (lara_item->anim_number == anim_index) {
		frame_now = lara_item->frame_number - anims[anim_index].frame_base;
		if (frame_now == PROF_FRAME_PICKUP_FROM_WATER) {
			const int16_t slot = drone_item->object_number;
			KillItem((int16_t)index);
			drone.index_pickup_drone = -1;
			drone.drone_phase &= ~(DP_DRONE_PICKUP | DP_FLOATING);
			drone.drone_phase |= DP_NO_DRONES;
			AddDisplayPickup(slot);   // [port] the one that swam there; the original always gives the not quite full one
			return;
		}
	} else {
		if (lara_item->anim_number == LARA_ANIM_SURF && (input & IN_ACTION)) {
			distance = GetDistanceXZ(lara_item->pos.x_pos, lara_item->pos.z_pos, drone_item->pos.x_pos, drone_item->pos.z_pos);
			if (distance >= PROF_FLOAT_DISTANCE_MIN && distance <= PROF_FLOAT_DISTANCE_MAX) {
				direction = GetDirection(lara_item->pos.x_pos, lara_item->pos.z_pos, drone_item->pos.x_pos, drone_item->pos.z_pos);
				direction = direction - lara_item->pos.y_rot;
				if (abs(direction) <= PROF_FLOAT_MAX_ORIENT_FACING) {
					ForceAnimationForLaraFromSlot(7, DRONE_LARA);
				}
			}
		}
	}
	if (lara.water_status == LW_SURFACE || lara.water_status == LW_WADE) {
		ideal_distance = (PROF_FLOAT_DISTANCE_MIN + PROF_FLOAT_DISTANCE_MAX) / 2;
		distance = GetDistanceXZ(lara_item->pos.x_pos, lara_item->pos.z_pos, drone_item->pos.x_pos, drone_item->pos.z_pos);
		if (distance < ideal_distance) {
			direction = GetDirection(lara_item->pos.x_pos, lara_item->pos.z_pos, drone_item->pos.x_pos, drone_item->pos.z_pos);
			new_pos = DronePosOf(drone_item);
			DroneIncrements(direction, &inc_x, &inc_z, ideal_distance);
			new_pos.x = lara_item->pos.x_pos + inc_x;
			new_pos.z = lara_item->pos.z_pos + inc_z;
			DroneIncrements(direction, &inc_x, &inc_z, PROF_HALF_SIZE_DRONE);
			test_ok = true;
			if (!CheckFloor(new_pos.x + inc_x, new_pos.y, new_pos.z + inc_z, new_pos.room)) {
				test_ok = false;
			}
			if (here.water_height == NO_HEIGHT) {
				test_ok = false;
			}
			if (test_ok) {
				DroneSetPos(drone_item, new_pos);
				DroneUpdateRoom(index);
			} else {
				DroneIncrements(direction + 0x7fff, &inc_x, &inc_z, ideal_distance);
				lara_item->pos.x_pos = drone_item->pos.x_pos + inc_x;
				lara_item->pos.z_pos = drone_item->pos.z_pos + inc_z;
			}
		}
	}
	drone_item->pos.x_rot += drone.float_inc_rot_v;
	drone_item->pos.z_rot += drone.float_inc_rot_t;
	if (drone.float_inc_rot_t > 0) {
		if (drone_item->pos.z_rot > PROF_FLOAT_PICKUP_MAX_SWING) {
			drone_item->pos.z_rot = PROF_FLOAT_PICKUP_MAX_SWING;
			drone.float_inc_rot_t = -drone.float_inc_rot_t;
		}
	} else {
		if (drone_item->pos.z_rot < -PROF_FLOAT_PICKUP_MAX_SWING) {
			drone_item->pos.z_rot = -PROF_FLOAT_PICKUP_MAX_SWING;
			drone.float_inc_rot_t = -drone.float_inc_rot_t;
		}
	}
	if (drone.float_inc_rot_v > 0) {
		if (drone_item->pos.x_rot > PROF_FLOAT_PICKUP_MAX_SWING) {
			drone_item->pos.x_rot = PROF_FLOAT_PICKUP_MAX_SWING;
			drone.float_inc_rot_v = -drone.float_inc_rot_v;
		}
	} else {
		if (drone_item->pos.x_rot < -PROF_FLOAT_PICKUP_MAX_SWING) {
			drone_item->pos.x_rot = -PROF_FLOAT_PICKUP_MAX_SWING;
			drone.float_inc_rot_v = -drone.float_inc_rot_v;
		}
	}
}

static bool IsOkForWaves(ITEM_INFO *drone_item) {
	int32_t i;
	int32_t inc_x;
	int32_t inc_z;
	DRONE_POS temp_pos;
	if (!CheckFloor(drone_item->pos.x_pos, drone_item->pos.y_pos, drone_item->pos.z_pos, drone_item->room_number))
		return false;
	if (here.water_height == NO_HEIGHT)
		return false;
	if ((here.water_height - drone_item->pos.y_pos) > PROF_DISTANCE_WATER_FOR_WAVES)
		return false;
	temp_pos = DronePosOf(drone_item);
	temp_pos.y = here.water_height;
	for (i = 0; i < 4; i++) {
		inc_x = vet_inc_attempts[i].x;
		inc_z = vet_inc_attempts[i].y;
		temp_pos.x = drone_item->pos.x_pos + inc_x * 1024;
		temp_pos.z = drone_item->pos.z_pos + inc_z * 1024;
		if (CheckFloor(temp_pos.x, temp_pos.y, temp_pos.z, temp_pos.room)) {
			if (here.water_height == NO_HEIGHT) {
				if (here.floor_height >= temp_pos.y)
					return false;
			}
		}
	}
	return true;
}

static void SetReboundDirection(ITEM_INFO *drone_item, DRONE_POS *new_pos, int32_t coll_type) {
	DRONE_POS *old;
	DRONE_POS save_pos;
	DRONE_POS geo;
	DRONE_POS next_pos;
	int32_t old_y_inc;
	uint16_t new_direction;
	int32_t h_speed;
	int32_t	v_speed;
	int32_t old_speed;
	int32_t old_x_inc;
	int32_t old_z_inc;
	int32_t inc_x, inc_z;
	bool test_only_vertical;
	old = &drone.last_position;
	old_x_inc = new_pos->x - old->x;
	old_z_inc = new_pos->z - old->z;
	old_y_inc = new_pos->y - old->y;
	test_only_vertical = false;
	if (coll_type == COLL_CEILING)
		test_only_vertical = true;
	old_speed = GetDistanceXZ(old->x, old->z, new_pos->x, new_pos->z);
	inc_x = old_x_inc;
	inc_z = old_z_inc;
	if (old_x_inc != 0 && !test_only_vertical) {
		save_pos = DronePosOf(drone_item);
		inc_x = -old_x_inc;
		inc_z = old_z_inc;
		drone_item->pos.x_pos = new_pos->x + inc_x;
		drone_item->pos.y_pos = new_pos->y;
		drone_item->pos.z_pos = new_pos->z + inc_z;
		drone_item->room_number = new_pos->room;
		geo = DronePosOf(drone_item);
		if (inc_x > 0) {
			geo.x += PROF_HALF_SIZE_DRONE;
		}
		if (inc_x < 0) {
			geo.x -= PROF_HALF_SIZE_DRONE;
		}
		if (inc_z > 0) {
			geo.z += PROF_HALF_SIZE_DRONE;
		}
		if (inc_z < 0) {
			geo.z -= PROF_HALF_SIZE_DRONE;
		}
		coll_type = CheckCollisionForDrone(drone_item, false, &geo, 0);
		if (coll_type != COLL_NO_COLLISION) {
			inc_x = old_x_inc;
		}
		DroneSetPos(drone_item, save_pos);
	}
	if (inc_x == old_x_inc && old_z_inc != 0 && !test_only_vertical) {
		inc_z = -old_z_inc;
	}
	next_pos = *new_pos;
	next_pos.x += inc_x;
	next_pos.z += inc_z;
	new_direction = GetDirection(new_pos->x, new_pos->z, next_pos.x, next_pos.z);
	h_speed = old_speed * 2;
	v_speed = 0;
	if (coll_type & COLL_CEILING) {
		v_speed = old_y_inc * -3;
	}
	drone.rebound_h_speed = h_speed;
	drone.rebound_h_direction = new_direction;
	drone.rebound_v_speed = v_speed;
	if (v_speed == 0) {
		drone.rebound_v_lose_height = PROF_VSPEED;
	} else {
		drone.rebound_v_lose_height = 0;
	}
	*new_pos = *old;
}

// The middle of a collision box: turned by quarter turns alone, as RuotaBoxSub has it. [port] For a moveable the original counts
// the middle's height twice - the drone beside a creature could not rise past it.
static DRONE_POS DroneBoxCentre(int32_t x, int32_t y, int32_t z, int16_t y_rot, const int16_t *box) {
	int32_t dx = box[0] + (box[1] - box[0]) / 2;
	int32_t dz = box[4] + (box[5] - box[4]) / 2;
	const int32_t turned = dx;
	switch ((uint16_t)y_rot) {
		case 0x4000: dx = dz; dz = -box[1] + (box[1] - box[0]) / 2; break;
		case 0x8000: dx = -box[1] + (box[1] - box[0]) / 2; dz = -box[5] + (box[5] - box[4]) / 2; break;
		case 0xC000: dx = -box[5] + (box[5] - box[4]) / 2; dz = turned; break;
	}
	return {x + dx, y + box[2] + (box[3] - box[2]) / 2, z + dz, 0};
}

static bool IsToIgnoreCollision(const DRONE_POS *old, const DRONE_POS *now, int32_t coll_type) {
	int32_t inc_x;
	int32_t inc_y;
	int32_t inc_z;
	DRONE_POS obj_pos = {};
	DRONE_POS next_pos;
	int32_t obj_inc_x;
	int32_t obj_inc_z;
	uint16_t direction;
	inc_y = now->y - old->y;
	inc_x = now->x - old->x;
	inc_z = now->z - old->z;
	if (inc_y == 0 && inc_x == 0 && inc_z == 0)
		return false;
	if (coll_type & COLL_MOVEABLE_ITEM) {
		const ITEM_INFO *item = &items[drone.collision_item_index];
		obj_pos = DroneBoxCentre(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->pos.y_rot, GetBestFrame(&items[drone.collision_item_index]));
	}
	if (coll_type & COLL_STATIC_ITEM) {
		const MESH_INFO *mesh = &room[drone.collision_static_room].mesh[drone.collision_static_index];
		obj_pos = DroneBoxCentre(mesh->x, mesh->y, mesh->z, mesh->y_rot, &static_objects[mesh->static_number].x_minc);
	}
	if ((coll_type & (COLL_MOVEABLE_ITEM | COLL_STATIC_ITEM)) != 0) {
		if (inc_y < 0 && obj_pos.y > now->y)
			return true;
		if (inc_y > 0 && obj_pos.y < now->y)
			return true;
		if (inc_y != 0)
			return false;
		obj_inc_x = now->x - obj_pos.x;
		obj_inc_z = now->z - obj_pos.z;
		if (obj_inc_x > 0 && inc_x > 0)
			return true;
		if (obj_inc_x < 0 && inc_x < 0)
			return true;
		if (inc_x != 0)
			return false;
		if (obj_inc_z > 0 && inc_z > 0)
			return true;
		if (obj_inc_z < 0 && inc_z < 0)
			return true;
		return false;
	}
	direction = GetDirection(old->x, old->z, now->x, now->z);
	DroneIncrements(direction, &inc_x, &inc_z, PROF_HALF_SIZE_DRONE + PROF_HSPEED);
	if (inc_y < 0) {
		inc_y -= PROF_FULL_HSIZE_DRONE;
	}
	next_pos.x = now->x + inc_x;
	next_pos.y = now->y + inc_y;
	next_pos.z = now->z + inc_z;
	next_pos.room = now->room;
	if (!CheckFloor(next_pos.x, next_pos.y, next_pos.z, next_pos.room)) {
		return false;
	}
	if (next_pos.y > here.floor_height)
		return false;
	if (next_pos.y < here.ceiling_height)
		return false;
	if (here.test_gray_sector && (drone.flags & DRF_FORBIDDEN_BOXES) != 0)
		return false;
	return true;
}

static void DisableCam() {
	camera.type = CHASE_CAMERA;
	camera.number = -1;
	camera.item = nullptr;
	NGSetCameraTurn(0);
	if (drone.drone_phase & DP_NOISES_ON_SCREEN) {
		drone.drone_phase &= ~DP_NOISES_ON_SCREEN;
		DroneFlip(358, drone.sprite_cmd_id, 0);
		DroneFlip(358, drone.sprite_cmd_id + 1, 0);
	}
}

static void SetTiltCamForFollowMe(ITEM_INFO *drone_item,  int32_t lara_x, int32_t lara_y, int32_t lara_z) {
	int32_t drone_x;
	int32_t drone_y;
	int32_t drone_z;
	int32_t inc_x, inc_z;
	int16_t direction;
	int32_t distance;
	DroneIncrements(drone_item->pos.y_rot, &inc_x, &inc_z, PROF_HALF_SIZE_DRONE);
	drone_x = drone_item->pos.x_pos + inc_x;
	drone_y = drone_item->pos.y_pos;
	drone_z = drone_item->pos.z_pos + inc_z;
	distance = GetDistanceXZ(drone_x, drone_z, lara_x, lara_z);
	lara_x = drone_x;
	lara_z = drone_z + distance;
	direction = GetDirection(drone_y, drone_z, lara_y, lara_z);
	direction += drone_item->pos.x_rot;
	if (direction < PROF_CAM_MIN_TILT)
		direction = PROF_CAM_MIN_TILT;
	if (direction > PROF_CAM_MAX_TILT)
		direction = PROF_CAM_MAX_TILT;
	drone.tilt_camera = direction;
}

// [port] A flipeffect 48 or 54 weakens the signal now, or did in this frame: not a place to come back to. (The original looks through
// the flipeffects of the square, too, for one that has not run yet.)
static bool IsReductionFlip() {
	const bool reduced = drone.user_change_distance > 0 || drone.user_change_walls > 0 || drone_signal_reduced;
	drone_signal_reduced = false;
	return reduced;
}

// EngageTriggersOnSector: the heavy triggers under the drone.
static void DroneHeavyTriggers(const ITEM_INFO *item) {
	int16_t room_number = item->room_number;
	FLOOR_INFO *floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	if (GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos) != NO_HEIGHT)
		TestTriggers(trigger_index, true, 0);
}

// T4P_DEBUG_DRONE=1: a line a frame while a drone is out.
static void DroneTraceFrame(const ITEM_INFO *item, int32_t keys, int32_t coll) {
	if (!DroneTrace())
		return;
	fprintf(stderr, "DRONE: gc=%u phase %#x state %d at %d,%d,%d r%d rot %d,%d,%d floor %d keys %#x coll %#x speed %d/%d vert %d keep %d signal %.1f battery %d view %d tilt %d cmd %d scene %d target %d,%d,%d msg %d '%s' key %d\n",
	        (uint32_t)GlobalCounter, (uint32_t)drone.drone_phase, item->current_anim_state, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number,
	        item->pos.x_rot, item->pos.y_rot, item->pos.z_rot, item->floor, (uint32_t)keys, (uint32_t)coll, drone.speed_now.speed, drone.speed_old.speed,
	        drone.speed_vertical, drone.old_y_to_keep, drone.perc_signal, drone.battery_level, drone.view_cam_now, drone.tilt_camera,
	        drone.test_user_command ? drone.user_command : 0, (int32_t)drone.test_cut_scene, drone.target.x, drone.target_y_only, drone.target.z,
	        drone.warning_last_msg, DroneText(drone.index_string_warnings) ? DroneText(drone.index_string_warnings) : "", drone.picked_up_key);
	fflush(stderr);
}

static void ProcDroneControl(int16_t item_index) {
	bool test_recompute;
	int32_t tot_attempts;
	bool test_no_directions;
	uint16_t state_id;
	int32_t y;
	int32_t pitch;
	bool test_sky;
	int32_t h_speed;
	int32_t y_cord_sky = 0;
	int32_t new_y;
	int32_t distance;
	int16_t old_roll;
	int32_t save_y;
	bool test_quit_user_cmd;
	int16_t inc_rot;
	int32_t fake_keys;
	int32_t dif_y;
	bool test_ok;
	bool test_inside_floor;
	bool test_inside_wall;
	int32_t cx, cz;
	int32_t cy;
	int32_t index_anim;
	DRONE_POS save_pos;
	int16_t dif_direction;
	uint16_t direction;
	bool test_same_position;
	bool test_update_moving;
	bool test_diagonals;
	uint16_t lara_state;
	int32_t old_inc_x, old_inc_z;
	bool test_mod_v_facing;
	bool test_mod_t_facing;
	int32_t back_up_keys;
	int32_t i;
	int32_t inc_v;
	int32_t inc_t;
	int32_t diff_v;
	int32_t diff_t;
	int32_t input_keys;
	int32_t inc_x = 0, inc_z = 0;
	DRONE_POS old_pos;
	DRONE_POS new_pos;
	DRONE_POS coll;
	int32_t inc_y;
	int16_t room_now;
	ITEM_INFO *drone_item;
	bool test_landing;
	int32_t coll_type;
	bool test_help;
	bool test_reached_target;
	bool test_rth_key;
	bool test_on_water;
	int32_t gap_y_over_floor;
	DRONE_POS follow_me_target;
	auto IsCmd = [&](int32_t keys) { return (input_keys & keys) == keys; };
	if (!drone.test_present)
		return;
	drone_item = &items[item_index];
	if (!drone.test_cut_scene) {
		if (!drone.test_visible_real_drone && lara_item->current_anim_state != AS_DRONE_CONTROLLER) {
			if (drone.index_pickup_drone != -1 && (drone.drone_phase & DP_FLOATING) != 0) {
				HandlePickupDrone();
			}
			return;
		}
	}
	drone_listed_room = drone_item->room_number;
	state_id = drone_item->current_anim_state;
	lara_state = lara_item->current_anim_state;
	test_no_directions = false;
	drone.test_collision = false;
	test_help = false;
	test_reached_target = false;
	test_rth_key = false;
	test_on_water = false;
	input_keys = (int32_t)NGGetStoppedKeys();
	// [port] The inventory key is both bits when it is Escape, and one when it is another key or a pad's button.
	if (input_keys & DRONE_KEY_QUIT)
		input_keys |= DRONE_KEY_QUIT;
	if (drone.test_cut_scene)
		input_keys = 0;
	if (drone.test_user_command && drone.user_command == UCMD_DIVERT_DRONE) {
		input_keys &= DRONE_KEY_QUIT;
	}
	if ((input_keys & (DRONE_KEY_UP | DRONE_KEY_DOWN | DRONE_KEY_LEFT | DRONE_KEY_RIGHT | DRONE_KEY_FORWARD | DRONE_KEY_BACKWARD)) == 0) {
		test_no_directions = true;
	}
	test_sky = false;
	if (IsCmd(DRONE_KEY_UP) != 0) {
		if (room[drone_item->room_number].flags & ROOM_OUTSIDE) {
			if (CheckFloor(drone_item->pos.x_pos, drone_item->pos.y_pos, drone_item->pos.z_pos, drone_item->room_number)) {
				y_cord_sky = here.ceiling_height;
				test_sky = true;
			}
		}
		if (drone.test_alitude_limit) {
			test_sky = true;
			y_cord_sky = drone.altitude_limit;
		}
		if (test_sky) {
			inc_y = PROF_YGAP_TO_KEEP_HEIGHT + 20;
			cy = drone_item->pos.y_pos;
			if (cy <= (y_cord_sky + inc_y * 3)) {
				input_keys &= ~DRONE_KEY_UP;
				drone.old_y_to_keep = y_cord_sky + inc_y * 2;
				if ((input_keys & (DRONE_KEY_UP | DRONE_KEY_DOWN | DRONE_KEY_LEFT | DRONE_KEY_RIGHT | DRONE_KEY_FORWARD | DRONE_KEY_BACKWARD)) == 0) {
					test_no_directions = true;
				}
			}
			if (drone.test_alitude_limit) {
				if (!drone.test_limit_forever)
					drone.test_alitude_limit = false;
			}
		}
	}
	if (drone.test_stopped_keys) {
		test_help = InputRawKeyDown(T4P_KEY_F8);
		test_rth_key = InputRawKeyDown(T4P_KEY_HOME);
	}
	if (IsCmd(DRONE_KEY_TAKE_OFF_LANDING) == 0)
		drone.test_suspend_take_off = false;
	if (IsCmd(DRONE_KEY_QUIT) == 0)
		drone.test_suspend_quit = false;
	if (IsCmd(DRONE_KEY_SWAP_CAM) == 0)
		drone.test_suspend_draw_weapon = false;
	if (IsCmd(IN_ACTION) == 0)
		drone.test_suspend_action = false;
	if (IsCmd(IN_SELECT) == 0)
		drone.test_suspend_enter = false;
	if (IsCmd(DRONE_KEY_QUIT) == 0)
		drone.test_suspend_inventory = false;
	if (!test_help)
		drone.test_suspend_help_key = false;
	if (!test_rth_key)
		drone.test_suspend_rth_key = false;
	if (IsCmd(DRONE_KEY_SWITCH_LIGHTS) == 0)
		drone.test_suspend_light_switch = false;
	if (IsAutomaticPhase()) {
		input_keys &= (DRONE_KEY_QUIT | IN_LOAD | IN_SAVE | DRONE_KEY_SWAP_CAM | DRONE_KEY_SWITCH_LIGHTS);
	}
	if (drone.test_suspend_action)
		input_keys &= ~IN_ACTION;
	if (drone.test_suspend_enter)
		input_keys &= ~IN_SELECT;
	if (drone.test_suspend_inventory)
		input_keys &= ~DRONE_KEY_QUIT;
	if (drone.test_suspend_light_switch)
		input_keys &= ~DRONE_KEY_SWITCH_LIGHTS;
	if (drone.test_suspend_help_key)
		test_help = false;
	if (drone.test_suspend_rth_key)
		test_rth_key = false;
	if (drone.test_started_save_load_game) {
		drone.test_started_save_load_game = false;
	}
	if (drone_removed_cam)
		test_help = true;   // [port] the second half of a short press: the mask is gone, the help is still to come
	if (test_help) {
		if (drone.view_cam_now == VIEW_CAM_DRONE && drone.mask_image_index != -1) {
			RemoveMaskImage();
			drone.view_cam_now = VIEW_CAM_CHASE_DRONE;
			drone_removed_cam = true;
		} else {
			drone.test_suspend_help_key = true;
			ShowHelp();
			if (drone_removed_cam) {
				ChangeViewCam(VIEW_CAM_DRONE);
				drone_removed_cam = false;
			}
		}
	}
	if ((input_keys & DRONE_KEY_QUIT) != 0 && (drone.drone_phase & DP_HELP_IN_PROGRESS) != 0) {
		i = drone.first_string_index + MSG_HELP_TEXT;
		DroneUnprint(i);
		drone.drone_phase &= ~DP_HELP_IN_PROGRESS;
		input_keys &= ~DRONE_KEY_QUIT;
		drone.test_suspend_inventory = true;
	}
	room_now = drone_item->room_number;
	gap_y_over_floor = PROF_GAP_OVER_FLOOR;
	if (CheckFloor(drone_item->pos.x_pos, drone_item->pos.y_pos, drone_item->pos.z_pos, room_now)) {
		if (here.water_height != NO_HEIGHT) {
			test_on_water = true;
			gap_y_over_floor = 0;
			drone_item->floor = here.water_height;
		} else {
			drone_item->floor = here.floor_height;
		}
		if ((drone.drone_phase & DP_FLOATING) == 0) {
			if (drone_item->pos.y_pos > (drone_item->floor -gap_y_over_floor)) {
				drone_item->pos.y_pos = (drone_item->floor -gap_y_over_floor);
			}
		}
	}
	new_pos = DronePosOf(drone_item);
	old_pos = DronePosOf(drone_item);
	if (drone.drone_phase & DP_FLYING) {
		if (IsCmd(DRONE_KEY_TURN_LEFT)) {
			drone_item->pos.y_rot -= PROF_ROTATE_SPEED;
			input_keys &= ~DRONE_KEY_TURN_LEFT;
		}
		if (IsCmd(DRONE_KEY_TURN_RIGHT)) {
			drone_item->pos.y_rot += PROF_ROTATE_SPEED;
			input_keys &= ~DRONE_KEY_TURN_RIGHT;
		}
		if (IsCmd(DRONE_KEY_CAM_DOWN_TILT)) {
			 drone.tilt_camera -= PROF_SPEED_CAM_TILT;
			 if (drone.tilt_camera < PROF_CAM_MIN_TILT) drone.tilt_camera = PROF_CAM_MIN_TILT;
			 input_keys &= ~DRONE_KEY_CAM_DOWN_TILT;
		}
		if (IsCmd(DRONE_KEY_CAM_UP_TILT)) {
			drone.tilt_camera += PROF_SPEED_CAM_TILT;
			if (drone.tilt_camera > PROF_CAM_MAX_TILT)
				drone.tilt_camera = PROF_CAM_MAX_TILT;
			input_keys &= ~DRONE_KEY_CAM_UP_TILT;
		}
	}
	if (!IsAutomaticPhase() &&
				test_no_directions && (drone.drone_phase & DP_FLYING) != 0) {
		inc_y = PROF_GRAVITY_SPEED;
		if ((drone.drone_phase & DP_RECOVER_OLD_HEIGHT) == 0) {
			inc_y += drone.speed_vertical;
			drone.speed_vertical++;
			if (drone.speed_vertical > 0)
				drone.speed_vertical = 0;
		}
		new_pos.y += inc_y;
	}
	if (lara_item->current_anim_state == AS_DRONE_CONTROLLER) {
		if (lara_item->hit_status || lara_item->hit_points <= 0) {   // [port] and when poison or a trigger has killed her
			if ((drone.drone_phase & DP_QUIT_DRONE_MODE) == 0) {
				if (drone.drone_phase & DP_TAKE_OFF) {
					drone.drone_phase |= DP_FAILED_TAKE_OFF;
					drone.drone_phase &= ~DP_TAKE_OFF;
				}
				QuitDroneMode();
				input_keys = 0;
			}
		}
	}
	if ((state_id >=2 && state_id <=4) || state_id == 8) {
		BlinkBackLight(drone_item);
	} else {
		if (drone.battery_level == (drone.battery_minutes * 60 * 30)) {
			ChangeBackLight(drone_item, true);
		} else {
			ChangeBackLight(drone_item, false);
		}
	}
	if (IsCmd(DRONE_KEY_SWITCH_LIGHTS)) {
		if (drone.test_landing_lights) {
			drone.test_landing_lights = false;
		} else {
			drone.test_landing_lights = true;
		}
		drone.test_suspend_light_switch = true;
	}
	if (drone.test_landing_lights || (drone.drone_phase & DP_LANDING) != 0) {
		AddRealLight(drone_item);
	}
	test_reached_target = false;
	if (drone.drone_phase & DP_FLYING) {
		if (drone.test_cut_scene && drone.test_user_command && drone.user_command == UCMD_FOLLOW_LARA &&
			(drone.drone_phase & DP_TAKE_OFF) == 0) {
			direction = GetDirection(drone_item->pos.x_pos, drone_item->pos.z_pos, lara_item->pos.x_pos, lara_item->pos.z_pos);
			distance = GetDistanceXZ(drone_item->pos.x_pos, drone_item->pos.z_pos, lara_item->pos.x_pos, lara_item->pos.z_pos);
			distance -= drone.user_min_h_distnce;
			if (distance > 256) {
				DroneIncrements(direction, &inc_x, &inc_z, distance);
				follow_me_target.x = drone_item->pos.x_pos + inc_x;
				follow_me_target.z = drone_item->pos.z_pos + inc_z;
				follow_me_target.room = lara_item->room_number;
				follow_me_target.y = lara_item->pos.y_pos - drone.user_min_v_distance;
				drone.drone_phase &= ~(DP_CHASE_TARGET | DP_REACH_Y_TARGET);
				if (!FindTargetRTH(drone_item, &follow_me_target)) {
					if (drone.last_lara_target_ok.x != 0) {
						follow_me_target = drone.last_lara_target_ok;
							FindTargetRTH(drone_item, &follow_me_target);
					}
				} else {
					drone.last_lara_target_ok = follow_me_target;
				}
			}
		}
		if (IsSomeTarget()) {
			save_pos = DronePosOf(drone_item);
			test_reached_target = MoveToTarget(drone_item);
			new_pos = DronePosOf(drone_item);
			DroneSetPos(drone_item, save_pos);
		}
		if (IsSomeTarget()) {
			if (drone.test_old_collision) {
				ManageFailure();
			}
		}
	}
	if ((drone.drone_phase & DP_FAILURE) != 0 && drone.perc_signal == 0) {
		if ((drone.drone_phase & (DP_EMERGENCY_LANDING | DP_CRASH_IN_PROGRESS | DP_RECOVERING_SAFE_POSITION |
										DP_CHASE_TARGET | DP_REACH_Y_TARGET | DP_LANDING)) == 0) {
			drone.drone_phase |= (DP_EMERGENCY_LANDING | DP_LANDING);
			if (drone.user_command == UCMD_FOLLOW_LARA)
				drone.test_user_command = false;
		}
	}
	if (drone.drone_phase & DP_RETURN_TO_HOME) {
		if (drone.test_old_collision) {
			ManageFailure();
		}
	}
	// [port] In the air only: on the ground the original sets out for home without its propellers, and takes no key any more.
	if (test_rth_key && (drone.drone_phase & DP_FLYING) && (drone.drone_phase & DP_RETURN_TO_HOME) == 0) {
		drone.test_suspend_rth_key = true;   // [port] once a press, as every other key
		drone.drone_phase |= DP_RETURN_TO_HOME;
		if (!FindTargetRTH(drone_item, nullptr)) {
			ManageFailure();
		}
	}
	if (test_reached_target && (drone.drone_phase & DP_RETURN_TO_HOME) != 0) {
		drone.drone_phase |= DP_LANDING;
		drone.drone_phase &= ~DP_RETURN_TO_HOME;
	}
	if (drone.test_cut_scene && test_reached_target) {
		if (drone.test_user_command && drone.user_command == UCMD_FOLLOW_LARA) {
			y = lara_item->pos.y_pos - drone.user_min_v_distance;
			if (abs(y - drone_item->pos.y_pos) > 100) {
				CheckFloor(drone_item->pos.x_pos, drone_item->pos.y_pos, drone_item->pos.z_pos, drone_item->room_number);
				if (y > (here.floor_height - 256))
					y = here.floor_height - 256;
				if (here.water_height != NO_HEIGHT) {
					if (y > (here.water_height - 256))
						y = here.water_height - 256;
				}
				if (y < (here.ceiling_height + 256))
					y = here.ceiling_height + 256;
				drone.target_y_only = y;
				drone.drone_phase |= DP_REACH_Y_TARGET;
			}
		} else {
			drone.drone_phase |= DP_LANDING;
		}
	}
	if (drone.test_user_command) {
		switch (drone.user_command) {
		case UCMD_FOLLOW_LARA:
			if (!IsSomeTarget()) {
				new_y = lara_item->pos.y_pos -drone.user_min_v_distance;
				CheckFloor(drone_item->pos.x_pos, drone_item->pos.y_pos, drone_item->pos.z_pos, drone_item->room_number);
				if ((new_y - PROF_FULL_HSIZE_DRONE - 100) < here.ceiling_height) {
					new_y = here.ceiling_height + PROF_FULL_HSIZE_DRONE + 100;
				}
				dif_y = drone_item->pos.y_pos - new_y;
				if (dif_y > 0) {
					if (drone.old_y_to_keep != new_y) {
						drone.old_y_to_keep = new_y;
						drone.drone_phase |= DP_RECOVER_OLD_HEIGHT;
					}
				}
			}
			test_ok = true;
			if ((drone.drone_phase & DP_REACH_Y_TARGET) == 0 && (drone.drone_phase & DP_CHASE_TARGET) != 0)
				test_ok = false;
			if ((drone.drone_phase & DP_FLYING) == 0 || (drone.drone_phase & DP_TAKE_OFF) != 0)
				test_ok = false;
			if (test_ok) {
				direction = GetDirection(drone_item->pos.x_pos, drone_item->pos.z_pos, lara_item->pos.x_pos, lara_item->pos.z_pos);
				dif_direction = GetLittlestRotation(drone_item->pos.y_rot, direction);
				if (abs(dif_direction) >= 0x1000) {
					if (dif_direction < 0) {
						inc_rot = -PROF_LARA_ROTATE_SPEED;
					} else {
						inc_rot = PROF_LARA_ROTATE_SPEED;
					}
					drone_item->pos.y_rot += inc_rot;
				}
			}
			if (ComputeAmountOfWalls(DronePosOf(drone_item), DronePosOf(lara_item)) == 0) {
				SetTiltCamForFollowMe(drone_item, lara_item->pos.x_pos, lara_item->pos.y_pos - 700, lara_item->pos.z_pos);
			}
			break;
		case UCMD_ROLLING:
			// [port] In no other view: the original turns the camera there by one step again and again, and no trigger can tell the
			// drone anything until the view changes.
			if (drone.view_cam_now != VIEW_CAM_DRONE && drone.view_cam_now != VIEW_CAM_CHASE_DRONE) {
				drone.test_user_command = false;
				break;
			}
			old_roll = NGGetCameraTurn();
			NGSetCameraTurn((int16_t)(NGGetCameraTurn() + drone.user_parameter));
			test_quit_user_cmd = false;
			if (drone.user_parameter > 0) {
				if (NGGetCameraTurn() >=0 && old_roll < 0) {
					test_quit_user_cmd = true;
				}
			} else {
				if (NGGetCameraTurn() <= 0 && old_roll > 0) {
					test_quit_user_cmd = true;
				}
			}
			if (test_quit_user_cmd) {
				drone.test_user_command = false;
				NGSetCameraTurn(0);
			}
		}
	}
	if (drone.test_user_command) {
		switch (drone.user_command) {
		case UCMD_LANDING:
			if ((drone.drone_phase & DP_LANDING) == 0) {
				drone.test_user_command = false;
			}
			break;
		case UCMD_FALLING_DOWN:
			if ((drone.drone_phase & DP_FLYING) == 0) {
				drone.test_user_command = false;
				drone.drone_phase &= ~(DP_LOST_DRONE | DP_CRASH_IN_PROGRESS | DP_NO_SIGNAL);
			}
			break;
		case UCMD_SHAKE_AND_TROUBLE:
			if ((drone.drone_phase & DP_REBOUND_ON_IMPACT) == 0) {
				drone.test_user_command = false;
			}
			break;
		case UCMD_DIVERT_DRONE:
			if (drone.drone_phase & DP_LANDING) {
				drone.test_user_command = false;
			}
			if (test_reached_target) {
				if ((drone.drone_phase & DP_REACH_Y_TARGET) == 0) {
					if (abs(drone.target.y - drone_item->pos.y_pos) < 10) {
						drone.test_user_command = false;
					} else {
						CheckFloor(drone_item->pos.x_pos, drone_item->pos.y_pos, drone_item->pos.z_pos, drone_item->room_number);
						if (here.floor_height == drone.target.y) {
							drone.drone_phase |= DP_LANDING;
						} else {
							drone.target_y_only = drone.target.y;
							drone.drone_phase |= DP_REACH_Y_TARGET;
						}
					}
				}
			}
			break;
		}
	}
	if ((drone.drone_phase & DP_LANDING) != 0 && drone.test_old_collision) {
		ManageFailure();
	}
	if ((new_pos.y + gap_y_over_floor) >= drone_item->floor && (drone.drone_phase & DP_LANDING) == 0) {
		test_landing = true;
		if (drone.drone_phase & DP_TAKE_OFF)
			test_landing = false;
		if (IsCmd(DRONE_KEY_UP))
			test_landing = false;
		if (state_id != 2 && state_id != 4)
			test_landing = false;
		if (test_landing) {
			drone.drone_phase |= DP_LANDING;
			ForceAnimationForItem(drone_item, 2);
			drone.old_y_to_keep = new_pos.y;
		}
	}
	if ((drone.drone_phase & DP_FLYING) && (drone.drone_phase & DP_TAKE_OFF) == 0) {
		if (!drone.test_suspend_take_off && IsCmd(DRONE_KEY_TAKE_OFF_LANDING)) {
			drone.drone_phase |= DP_LANDING;
			drone.test_suspend_take_off = true;
		}
	}
	if ((drone.drone_phase & DP_LANDING) != 0 && (drone.drone_phase & DP_FLYING) != 0) {
		if ((new_pos.y + gap_y_over_floor) >= drone_item->floor) {
			drone.drone_phase &= ~DP_FLYING;
			if (drone.flags & DRF_ENGAGE_PAD_HEAVY) {
				DroneHeavyTriggers(drone_item);
			}
			new_pos.y = drone_item->floor - gap_y_over_floor;   // [port] on the floor, not a frame below it
			if (test_on_water) {
				Splash(drone_item);
			}
			ForceAnimationForItem(drone_item, 2);
			// [port] It holds one key: a second one stays where it is. The original takes it and forgets the first for good.
			if ((drone.flags & DRF_MAGNET_SKILL) && drone.picked_up_key == -1) {
				DroneItemsOnSector(drone_item->pos.x_pos, drone_item->pos.y_pos, drone_item->pos.z_pos, drone_item->room_number, [](int32_t n) {
					if (items[n].trigger_flags != 512 || items[n].object_number < KEY_ITEM1 || items[n].object_number > KEY_ITEM12)
						return true;
					drone.picked_up_key = items[n].object_number;
					KillItem((int16_t)n);
					ShowMessage(false, MSG_TAKEN_ITEM, PROF_LONG_TIME_WARNING_MSG, nullptr);
					return false;
				});
			}
		}
	}
	if ((drone.drone_phase & DP_LANDING) != 0 && (drone.drone_phase & DP_FLYING) != 0) {
		if (!IsSomeTarget()) {
			if (drone.drone_phase & DP_FAILED_TAKE_OFF) {
				drone.target_y_only = drone_item->floor;
				drone.drone_phase |= DP_REACH_Y_TARGET;
			} else {
				FindTargetForLanding(drone_item);
			}
		}
		if (!IsSomeTarget()) {
			inc_y = 0;
			dif_y = drone_item->floor - new_pos.y;
			if (dif_y != 0) {
				if (dif_y > 0) {
					inc_y = PROF_VSPEED;
					if (inc_y > dif_y)
						inc_y = dif_y;
				} else {
					inc_y = -PROF_VSPEED;
					if (abs(inc_y) > abs(dif_y))
						inc_y = dif_y;
				}
			}
			new_pos.y += inc_y;
		}
	}
	if (drone.drone_phase & DP_LANDING) {
		if (state_id == 1) {
			drone.drone_phase &= ~(DP_EMERGENCY_LANDING | DP_LANDING);
			if (test_on_water) {
				drone.drone_phase |= DP_FLOATING;
				drone.floating_inc_y = PROF_FLOATING_VSPEED;
				DisplayShadow(drone_item, false);
				ForceNewAnimationAtFrame(drone_item, 7, 26);
			}
			drone.drone_phase &= ~(DP_FLYING | DP_REBOUND_ON_IMPACT | DP_RECOVERING_SAFE_POSITION |
											DP_CHASE_TARGET | DP_RETURN_TO_HOME | DP_REACH_Y_TARGET);
			if (lara_item->current_anim_state == AS_DRONE_CONTROLLER) {
				drone.drone_phase |= DP_READY;
			} else {
				drone.drone_phase |= DP_PREPARING_TO_PICKUP;
				ForceAnimationForItem(drone_item, 4);
			}
		}
	}
	if ((drone.drone_phase & DP_FLOATING) != 0 && (drone.drone_phase & DP_DRONE_PICKUP) == 0) {
		if ((drone.drone_phase & DP_TAKE_OFF) != 0 || IsCmd(DRONE_KEY_UP) != 0) {
			drone.drone_phase &= ~DP_FLOATING;
			DisplayShadow(drone_item, true);
		}
	}
	if (drone.drone_phase & DP_FLOATING) {
		FloatingDrone(&new_pos);
	}
	if ((drone.drone_phase & DP_FLYING) != 0) {
		if (IsOkForWaves(drone_item)) {
			drone.delay_for_waves--;
			if (drone.delay_for_waves < 0) {
				drone.delay_for_waves = PROF_DURANTE_PAUSE_BETWEEN_WAVES;
				save_y = drone_item->pos.y_pos;
				drone_item->pos.y_pos = drone_item->floor + 1;
				ng_drone_quiet_splash = true;   // the plugin's cbPlaySfx; [port] of this splash alone, not of Lara's
				Splash(drone_item);
				ng_drone_quiet_splash = false;
				drone_item->pos.y_pos = save_y;
			}
		}
	}
	if (drone.drone_phase & DP_RECOVERING_SAFE_POSITION) {
		if (test_reached_target) {
			drone.drone_phase &= ~DP_RECOVERING_SAFE_POSITION;
			drone.drone_phase &= ~DP_LOST_DRONE;
		} else {
			if (!IsSomeTarget()) {
				drone.drone_phase |= DP_CHASE_TARGET;
				drone.target = drone.last_safe_point;
				if (abs(drone.last_safe_point.y - drone_item->pos.y_pos) > 256) {
					drone.drone_phase |= DP_REACH_Y_TARGET;
					drone.target_y_only = drone.last_safe_point.y;
				}
			}
		}
	}
	if ((drone.drone_phase & DP_CRASH_IN_PROGRESS) == 0 && (drone.drone_phase & DP_FLYING) != 0) {
		if ((drone.flags & DRF_USE_BATTERIES) != 0 && drone.battery_level == 0) {
			drone.drone_phase |= (DP_CRASH_IN_PROGRESS | DP_LOST_DRONE | DP_NO_BATTERY);
			drone.falling_speed = PROF_VSPEED;
			drone.drone_phase &= ~(DP_RETURN_TO_HOME| DP_CHASE_TARGET | DP_READY |
											DP_REACH_Y_TARGET | DP_REBOUND_ON_IMPACT | DP_RECOVERING_SAFE_POSITION |
											DP_EMERGENCY_LANDING | DP_LANDING);
		}
	}
	if (drone.drone_phase & DP_CRASH_IN_PROGRESS) {
		drone.falling_speed++;
		if (drone.falling_speed > PROF_MAX_FALLING_SPEED)
			drone.falling_speed = PROF_MAX_FALLING_SPEED;
		new_pos.y += drone.falling_speed;
		DroneSetPos(drone_item, new_pos);
		AvoidItemsForCrash(drone_item);
		new_pos = DronePosOf(drone_item);
		if ((new_pos.y + gap_y_over_floor) >= drone_item->floor) {
			drone.drone_phase &= ~(DP_CRASH_IN_PROGRESS | DP_FLYING | DP_READY |DP_RETURN_TO_HOME| DP_CHASE_TARGET |
											DP_REACH_Y_TARGET | DP_REBOUND_ON_IMPACT | DP_RECOVERING_SAFE_POSITION |
											DP_EMERGENCY_LANDING | DP_LANDING);
			new_pos.y = drone_item->floor - gap_y_over_floor;
			DroneSetPos(drone_item, new_pos);
			QuitDroneMode();
		}
	}
	if (drone.test_stopped_keys) {
		if (!drone.test_suspend_quit && IsCmd(DRONE_KEY_QUIT)) {
			drone.test_suspend_quit = true;
			QuitDroneMode();
		}
	}
	if ((drone.drone_phase & DP_QUIT_DRONE_MODE) && drone.test_stopped_keys) {
		if (!drone.test_suspend_quit) {
			NGSetDisabledInput((uint32_t)drone.old_stop_mask);
			drone.test_stopped_keys = false;
		}
	}
	if (drone.drone_phase & DP_QUIT_DRONE_MODE) {
		if (drone.drone_phase & DP_DRONE_PICKUP) {
			if (drone.test_stopped_keys) {
				if (!drone.test_suspend_quit) {
					NGSetDisabledInput((uint32_t)drone.old_stop_mask);
					drone.test_stopped_keys = false;
				}
			}
		} else {
			switch (drone_item->current_anim_state) {
			case 1:
				ForceAnimationForItem(drone_item, 4);
				drone.drone_phase |= DP_PREPARING_TO_PICKUP;
				break;
			case 2:
				if ((drone.drone_phase & DP_LANDING) == 0) {
					ForceAnimationForItem(drone_item, 2);
				}
				break;
			}
		}
	}
	if (drone.drone_phase & DP_PREPARING_TO_PICKUP) {
		if (state_id == 7) {
			drone.drone_phase &= ~DP_PREPARING_TO_PICKUP;
			drone.index_pickup_drone = TransformDroneToPickUp(0);
			if (drone.test_cut_scene) {
				drone.test_cut_scene = false;
				// [port] UCMD_QUIT_CUTSCENE, too: after one flipeffect 74 the original takes no 64 and no 65 any more.
				if (drone.test_user_command && (drone.user_command == UCMD_FOLLOW_LARA || drone.user_command == UCMD_QUIT_CUTSCENE)) {
					drone.test_user_command = false;
				}
				DisableCam();
			}
		}
	}
	if (drone.drone_phase & DP_QUIT_DRONE_MODE) {
		if ((drone.drone_phase & DP_DRONE_PICKUP) && lara_item->current_anim_state != AS_DRONE_CONTROLLER) {
			drone.drone_phase &= ~DP_QUIT_DRONE_MODE;
			RemoveWarningsTelemetry();
		}
	}
	// [port] She took the controller while it was landing: it has folded since, and opens again. In the original she stands there with
	// a controller for nothing, and a second folded drone appears when she puts it away.
	if ((drone.drone_phase & DP_DRONE_PICKUP) && !(drone.drone_phase & DP_QUIT_DRONE_MODE) && !drone.test_cut_scene && lara_item->current_anim_state == AS_DRONE_CONTROLLER)
		drone.drone_phase |= DP_PREPARING_TO_FLY;
	if (drone.drone_phase & DP_PREPARING_TO_FLY) {
		if (lara_item->current_anim_state == AS_DRONE_CONTROLLER || drone.test_cut_scene) {
			if (drone.drone_phase & DP_DRONE_PICKUP) {
				TransformPickupToRealDrone();
				drone_listed_room = drone_item->room_number;
				new_pos = DronePosOf(drone_item);
				if (!drone.test_already_showed_hint) {
					if (drone.first_string_index != -1) {
						DronePrint(drone.first_string_index + MSG_HINT_FOR_HELP, PROF_SECONDS_FOR_HELP_HINT);
						if ((drone.view_flags & VIEW_SHOW_TIP_FOR_HELP) == 0) {
							drone.test_already_showed_hint = true;
						}
					}
				}
			} else {
				if (state_id == 1) {
					drone.drone_phase &= ~ DP_PREPARING_TO_FLY;
					drone.drone_phase |= DP_READY;
					drone.speed_now.direction = 0x1345;
					drone.speed_now.speed = 0;
					drone.speed_old.direction = 0x1345;
					drone.speed_old.speed = 0;
					EnableWarningsTelemetry();
					if (drone.drone_phase & DP_FLOATING) {
						ForceNewAnimationAtFrame(drone_item, 7, 26);
					}
				}
			}
		}
	}
	if (drone.drone_phase & DP_READY) {
		drone.tot_last_targets = 0;
		if ((IsCmd(DRONE_KEY_TAKE_OFF_LANDING) || drone.test_cut_scene) && !drone.test_suspend_take_off) {
			test_ok = true;
			if (drone.flags & DRF_PROXIMITY_SENSOR) {
				if (GetDistanceXZ(lara_item->pos.x_pos, lara_item->pos.z_pos, drone_item->pos.x_pos, drone_item->pos.z_pos) < PROF_MIN_DISTANCE_LARA_FOR_TAKE_OFF) {
					test_ok = false;
					ShowMessage(true, MSG_OBSTACLE, PROF_FRAME_DURATE_WARNINGS, nullptr);
				}
			}
			if (test_ok) {
				drone.drone_phase |= DP_FLYING | DP_TAKE_OFF;
				if (drone.view_cam_now == VIEW_NO_CAM && !drone.test_cut_scene)
					drone.view_cam_now = VIEW_CAM_LARA;
				drone.start_point = old_pos;
				drone.test_suspend_take_off = true;
			}
		}
		if (IsCmd(DRONE_KEY_UP)) {
			drone.drone_phase |= DP_FLYING;
			drone.start_point = old_pos;
		}
		if (drone.drone_phase & DP_FLYING) {
			drone.drone_phase &= ~DP_READY;
			ForceAnimationForItem(drone_item, 1);
			drone.last_position = DronePosOf(drone_item);
		}
	}
	// [port] Sent home, down or to a goal while it takes off: the take-off is over. In the original the one lifts it and the other lowers
	// it by the same step, for ever, and no key helps.
	if ((drone.drone_phase & (DP_RETURN_TO_HOME | DP_LANDING)) || (drone.test_user_command && drone.user_command == UCMD_DIVERT_DRONE))
		drone.drone_phase &= ~DP_TAKE_OFF;
	if (drone.drone_phase & DP_TAKE_OFF) {
		if ((drone_item->floor- new_pos.y) < PROF_TAKE_OFF_HEIGHT) {
			input_keys |= DRONE_KEY_UP;
		} else {
			drone.drone_phase &= ~DP_TAKE_OFF;
		}
	}
	if (lara_item->current_anim_state != AS_DRONE_CONTROLLER && !drone.test_cut_scene) {
		drone.view_cam_now = VIEW_NO_CAM;
		RemoveMaskImage();
		RemoveWarningsTelemetry();
	}
	if ((drone.view_cam_now == VIEW_CAM_CHASE_DRONE) != 0 &&
			(drone.flags & DRF_NOISE_EFFECT_ON_NO_SIGNAL) != 0) {
		if (drone.perc_signal == 0 && !drone.test_cut_scene) {
			drone.view_cam_now = VIEW_CAM_LARA;
			RemoveMaskImage();
		}
	}
	if (IsPhaseForCamView(drone_item) || IsToKeepSpecialViewCam(drone_item)) {
		if (IsCmd(DRONE_KEY_SWAP_CAM) && !drone.test_suspend_draw_weapon) {
			drone.test_suspend_draw_weapon = true;
			ChangeViewCam(-1);
		}
		if (!drone.test_cut_scene) {
			direction = GetDirection(lara_item->pos.x_pos, lara_item->pos.z_pos, drone_item->pos.x_pos, drone_item->pos.z_pos);
			dif_direction = GetLittlestRotation(lara_item->pos.y_rot, direction);
			if (abs(dif_direction) >= 0x2000) {
				drone.drone_phase |= DP_TURN_LARA;
				if (dif_direction < 0) {
					inc_rot = -PROF_LARA_ROTATE_SPEED;
					index_anim = 5;
				} else {
					inc_rot = PROF_LARA_ROTATE_SPEED;
					index_anim = 4;
				}
				drone.inc_rot = inc_rot;
				if (drone.view_cam_now != VIEW_CAM_LARA) {
					ForceAnimationForLaraFromSlot(index_anim, DRONE_LARA);
				}
			}
			if (drone.drone_phase & DP_TURN_LARA) {
				if (abs(dif_direction) < 0x1000) {
					ForceAnimationForLaraFromSlot(2, DRONE_LARA);
					drone.drone_phase &= ~DP_TURN_LARA;
				} else {
					lara_item->pos.y_rot += drone.inc_rot;
				}
			}
		}
		if (drone.view_cam_now == VIEW_CAM_LARA) {
			camera.type = LOOK_CAMERA;
			camera.item = drone_item;
			NGSetCameraTurn(0);
		}
		if (drone.view_cam_now == VIEW_CAM_DRONE) {
			ShowMaskImage();
			if (drone.tilt_camera < PROF_CAM_MIN_TILT)
				drone.tilt_camera = PROF_CAM_MIN_TILT;
			if (drone.tilt_camera > PROF_CAM_MAX_TILT)
				drone.tilt_camera = PROF_CAM_MAX_TILT;
			OBJECT_VECTOR *eye = DroneCamera();
			eye->flags = 0x80;
			camera.old_type = CHASE_CAMERA;
			camera.type = HEAVY_CAMERA;
			camera.last_item = nullptr;
			camera.item = &TargetFakeItem;
			camera.last = -1;
			camera.number = drone.index_camera;
			tot_attempts = 0;
			do {
				test_recompute = false;
				DroneIncrements(drone_item->pos.y_rot, &inc_x, &inc_z, PROF_HALF_SIZE_DRONE);
				eye->x = drone_item->pos.x_pos + inc_x;
				eye->y = drone_item->pos.y_pos;
				eye->z = drone_item->pos.z_pos + inc_z;
				eye->data = drone_item->room_number;
				cx = eye->x;
				cy = eye->y;
				cz = eye->z;
				direction = drone.tilt_camera - drone_item->pos.x_rot;
				DroneIncrements(direction, &inc_y, &inc_z, PROF_DRONE_CAM_DISTANCE / 2);
				cy += inc_y;
				if (abs(inc_z) > 0) {
					DroneIncrements(drone_item->pos.y_rot, &inc_x, &inc_z, abs(inc_z));
					cx += inc_x;
					cz += inc_z;
				}
				test_inside_floor = false;
				test_inside_wall = false;
				if (!CheckFloor(cx, cy, cz, drone_item->room_number)) {
					test_inside_wall = true;
				} else {
					if ((drone_item->pos.y_pos + PROF_DRONE_CAM_DISTANCE/2) > drone_item->floor && !test_on_water) {
						test_inside_floor = true;
					} else {
						if (here.floor_height < drone_item->pos.y_pos)
							test_inside_wall = true;
					}
				}
				if (test_inside_wall) {
					drone.tilt_camera = PROF_CAM_MAX_TILT;
					test_recompute = true;
				}
				if (test_inside_floor) {
 					drone.tilt_camera = PROF_CAM_MIN_TILT;
					test_recompute = true;
				}
				if (test_inside_floor && test_inside_wall) {
					drone.view_cam_now = VIEW_CAM_CHASE_DRONE;
					RemoveMaskImage();
					drone.tilt_camera = (PROF_CAM_MAX_TILT + PROF_CAM_MIN_TILT) / 2;
					test_recompute = false;
				}
				tot_attempts++;
			} while (test_recompute && tot_attempts < 2);
			TargetFakeItem.anim_number = drone_item->anim_number;
			TargetFakeItem.frame_number = drone_item->frame_number;
			TargetFakeItem.pos.x_pos = cx;
			TargetFakeItem.pos.y_pos = cy;
			TargetFakeItem.pos.z_pos = cz;
			TargetFakeItem.room_number = eye->data;
			TargetFakeItem.object_number = DRONE;
			if (!(drone.test_user_command && drone.user_command == UCMD_ROLLING)) {
				NGSetCameraTurn(drone_item->pos.z_rot);
			}
		}
		if (drone.view_cam_now == VIEW_CAM_CHASE_DRONE) {
			if (drone.tilt_camera > PROF_CAM_MAX_TILT)
				drone.tilt_camera = PROF_CAM_MAX_TILT;
			if (drone.tilt_camera < PROF_CAM_MIN_TILT)
				drone.tilt_camera = PROF_CAM_MIN_TILT;
			OBJECT_VECTOR *eye = DroneCamera();
			eye->flags = 0x80;
			camera.old_type = CHASE_CAMERA;
			camera.type = HEAVY_CAMERA;
			camera.last_item = nullptr;
			camera.item = drone_item;
			camera.last = -1;
			camera.number = drone.index_camera;
			test_recompute = false;
			tot_attempts = 0;
			do {
				cx = drone_item->pos.x_pos;
				cy = drone_item->pos.y_pos;
				cz = drone_item->pos.z_pos;
				direction = drone.tilt_camera;
				direction += 0x8000;
				DroneIncrements(direction, &inc_y, &inc_z, PROF_CHASE_CAM_DISTANCE);
				cy += inc_y;
				if (abs(inc_z) > 0) {
					DroneIncrements(drone_item->pos.y_rot + 0x7fff, &inc_x, &inc_z, abs(inc_z));
					cx += inc_x;
					cz += inc_z;
				}
				if (!CheckFloor(cx, cy, cz, drone_item->room_number)) {
					drone.tilt_camera = PROF_CAM_MAX_TILT;
					test_recompute = true;
				} else {
					if (cy < here.ceiling_height) {
						drone.tilt_camera = PROF_CAM_MIN_TILT;
						test_recompute = true;
					}
				}
				tot_attempts++;
			} while (test_recompute && tot_attempts < 2);
			eye->x = cx;
			eye->y = cy;
			eye->z = cz;
			eye->data = drone_item->room_number;
			if (drone.test_user_command && drone.user_command == UCMD_ROLLING) {
				drone_item->pos.z_rot = NGGetCameraTurn();
			} else {
				NGSetCameraTurn(0);
			}
		}
	} else {
		DisableCam();
		}
	if (drone.drone_phase & DP_RECOVER_OLD_HEIGHT) {
		if (IsAutomaticPhase() || !test_no_directions || (drone.drone_phase & DP_FLYING) == 0) {
			drone.drone_phase &= ~DP_RECOVER_OLD_HEIGHT;
		}
	}
	if ((drone.drone_phase & DP_RECOVER_OLD_HEIGHT) == 0) {
		if (!IsAutomaticPhase() && test_no_directions && (drone.drone_phase & DP_FLYING) != 0) {
			if (new_pos.y > drone.old_y_to_keep && abs(drone.old_y_to_keep - new_pos.y) > PROF_YGAP_TO_KEEP_HEIGHT) {
				drone.drone_phase |= DP_RECOVER_OLD_HEIGHT;
			}
		}
	}
	if (drone.drone_phase & DP_RECOVER_OLD_HEIGHT) {
		drone.speed_vertical --;
		if (drone.speed_vertical < -(PROF_GRAVITY_SPEED * 2)) {
			drone.speed_vertical = -(PROF_GRAVITY_SPEED * 2);
		}
		new_pos.y += drone.speed_vertical;
		if (new_pos.y <= drone.old_y_to_keep) {
			drone.drone_phase &= ~DP_RECOVER_OLD_HEIGHT;
		}
	}
	coll_type = COLL_NO_COLLISION;
	if ((drone.drone_phase & DP_FLYING) && (lara_item->current_anim_state == AS_DRONE_CONTROLLER || drone.test_cut_scene)) {
		if (IsCmd(DRONE_KEY_UP)) {
			new_pos.y -= PROF_VSPEED;
		}
		if (IsCmd(DRONE_KEY_DOWN)) {
			new_pos.y += PROF_VSPEED;
			if ((new_pos.y + gap_y_over_floor) >= drone_item->floor) {
				new_pos.y = drone_item->floor - gap_y_over_floor;
				drone.drone_phase |= DP_LANDING;
			}
		}
		test_diagonals = false;
		if (IsCmd(DRONE_KEY_FORWARD + DRONE_KEY_RIGHT)) {
			test_diagonals = true;
			direction = drone_item->pos.y_rot + 0x2000;
			UpdateSpeed(direction);
			DroneIncrements(direction, &inc_x, &inc_z, drone.speed_now.speed);
			new_pos.x += inc_x;
			new_pos.z += inc_z;
		}
		if (IsCmd(DRONE_KEY_FORWARD + DRONE_KEY_LEFT)) {
			test_diagonals = true;
			direction = drone_item->pos.y_rot - 0x2000;
			UpdateSpeed(direction);
			DroneIncrements(direction, &inc_x, &inc_z, drone.speed_now.speed);
			new_pos.x += inc_x;
			new_pos.z += inc_z;
		}
		if (IsCmd(DRONE_KEY_BACKWARD + DRONE_KEY_LEFT)) {
			test_diagonals = true;
			direction = drone_item->pos.y_rot + 0xA000;
			UpdateSpeed(direction);
			DroneIncrements(direction, &inc_x, &inc_z, drone.speed_now.speed);
			new_pos.x += inc_x;
			new_pos.z += inc_z;
		}
		if (IsCmd(DRONE_KEY_BACKWARD + DRONE_KEY_RIGHT)) {
			test_diagonals = true;
			direction = drone_item->pos.y_rot + 0x6000;
			UpdateSpeed(direction);
			DroneIncrements(direction, &inc_x, &inc_z, drone.speed_now.speed);
			new_pos.x += inc_x;
			new_pos.z += inc_z;
		}
		if (!test_diagonals) {
			if (IsCmd(DRONE_KEY_FORWARD)) {
				UpdateSpeed(drone_item->pos.y_rot);
				DroneIncrements(drone_item->pos.y_rot, &inc_x, &inc_z, drone.speed_now.speed);
				new_pos.x += inc_x;
				new_pos.z += inc_z;
			}
			if (IsCmd(DRONE_KEY_BACKWARD)) {
				UpdateSpeed(drone_item->pos.y_rot + 0x7fff);
				DroneIncrements(drone_item->pos.y_rot + 0x7fff, &inc_x, &inc_z, drone.speed_now.speed);
				new_pos.x += inc_x;
				new_pos.z += inc_z;
			}
			if (IsCmd(DRONE_KEY_LEFT)) {
				UpdateSpeed(drone_item->pos.y_rot - 0x4000);
				DroneIncrements(drone_item->pos.y_rot - 0x4000, &inc_x, &inc_z, drone.speed_now.speed);
				new_pos.x += inc_x;
				new_pos.z += inc_z;
			}
			if (IsCmd(DRONE_KEY_RIGHT)) {
				UpdateSpeed(drone_item->pos.y_rot + 0x4000);
				DroneIncrements(drone_item->pos.y_rot + 0x4000, &inc_x, &inc_z, drone.speed_now.speed);
				new_pos.x += inc_x;
				new_pos.z += inc_z;
			}
		}
		if (IsCmd(DRONE_KEY_FORWARD) == 0 && IsCmd(DRONE_KEY_BACKWARD) == 0 &&
			IsCmd(DRONE_KEY_LEFT) == 0 && IsCmd(DRONE_KEY_RIGHT) == 0) {
				if (drone.speed_now.speed > drone.speed_old.speed) {
					drone.speed_old = drone.speed_now;
				}
				drone.speed_now.speed = 0;
		}
		coll = new_pos;
		drone.speed_old.speed--;
		if (drone.speed_old.speed < 0)
			drone.speed_old.speed = 0;
		if (drone.speed_old.speed > 0) {
			DroneIncrements(drone.speed_old.direction, &old_inc_x, &old_inc_z, drone.speed_old.speed);
			new_pos.x += old_inc_x;
			new_pos.z += old_inc_z;
			coll = new_pos;
			if (IsCmd(DRONE_KEY_FORWARD) == 0 && IsCmd(DRONE_KEY_BACKWARD) == 0 &&   // [port] the original asks for FORWARD twice
				IsCmd(DRONE_KEY_LEFT) == 0 && IsCmd(DRONE_KEY_RIGHT) == 0) {
				DroneIncrements(drone.speed_old.direction, &old_inc_x, &old_inc_z, PROF_HALF_SIZE_DRONE);
				coll.x += old_inc_x;
				coll.z += old_inc_z;
			}
		}
		if (IsCmd(DRONE_KEY_FORWARD)) {
			DroneIncrements(drone_item->pos.y_rot, &inc_x, &inc_z, PROF_HALF_SIZE_DRONE);
			coll.x += inc_x;
			coll.z += inc_z;
		}
		if (IsCmd(DRONE_KEY_BACKWARD)) {
			DroneIncrements(drone_item->pos.y_rot + 0x7fff, &inc_x, &inc_z, PROF_HALF_SIZE_DRONE);
			coll.x += inc_x;
			coll.z += inc_z;
		}
		if (IsCmd(DRONE_KEY_LEFT)) {
			DroneIncrements(drone_item->pos.y_rot - 0x4000, &inc_x, &inc_z, PROF_HALF_SIZE_DRONE);
			coll.x += inc_x;
			coll.z += inc_z;
		}
		if (IsCmd(DRONE_KEY_RIGHT)) {
			DroneIncrements(drone_item->pos.y_rot + 0x4000, &inc_x, &inc_z, PROF_HALF_SIZE_DRONE);
			coll.x += inc_x;
			coll.z += inc_z;
		}
		if (IsDroneMovingUp(new_pos.y)) {
			coll.y -= PROF_FULL_HSIZE_DRONE;
		}
		save_pos = DronePosOf(drone_item);
		DroneSetPos(drone_item, new_pos);
		fake_keys = input_keys;
		if (test_no_directions) {
			if (new_pos.y > drone.last_position.y)
				fake_keys |= DRONE_KEY_DOWN;
			if (new_pos.y < drone.last_position.y)
				fake_keys |= DRONE_KEY_UP;
			if (old_pos.x != new_pos.x || old_pos.z != new_pos.z)
				fake_keys |= DRONE_KEY_FORWARD;
		}
		coll_type = CheckCollisionForDrone(drone_item, true, &coll, fake_keys);
		DroneSetPos(drone_item, save_pos);
		if (coll_type != COLL_NO_COLLISION) {
			if ((coll_type & COLL_FLOOR) != 0 && (drone.drone_phase & DP_LANDING) != 0) {
				coll_type &= ~COLL_FLOOR;
			}
		}
		if (coll_type != COLL_NO_COLLISION) {
			drone.test_collision = true;
		}
		if (coll_type & COLL_CEILING) {
			drone.old_y_to_keep = here.ceiling_height + 128;
			drone.drone_phase &= ~(DP_TAKE_OFF | DP_REACH_Y_TARGET);
		}
	}
	test_update_moving = true;
	test_same_position = false;
	if (drone.test_collision) {
		if (IsToIgnoreCollision(&old_pos, &new_pos, coll_type)) {
			coll_type = COLL_NO_COLLISION;
			drone.test_collision = false;
		}
	}
	if ((drone.drone_phase & DP_REBOUND_ON_IMPACT) == 0) {
		if (!drone.test_user_change_pos && old_pos.x == new_pos.x && old_pos.y == new_pos.y && old_pos.z == new_pos.z) {
			test_same_position = true;
			test_update_moving = false;
		}
	}
	fake_keys = input_keys;
	if (IsSomeTarget()) {
		if (new_pos.y > drone.last_position.y)
			fake_keys |= DRONE_KEY_DOWN;
		if (new_pos.y < drone.last_position.y)
			fake_keys |= DRONE_KEY_UP;
		if (old_pos.x != new_pos.x || old_pos.z != new_pos.z)
			fake_keys |= DRONE_KEY_FORWARD;
	}
	if (!test_same_position) {
		if (coll_type != COLL_NO_COLLISION) {
			if (drone.flags & DRF_PROXIMITY_SENSOR) {
				test_update_moving = false;
				drone.drone_phase &= ~DP_TAKE_OFF;   // [port] something is above it: no higher, instead of a take-off without an end
				drone.speed_now.speed = 0;
				drone.speed_old.speed = 0;
				ShowMessage(false, MSG_OBSTACLE, PROF_SHORT_TIME_WARNING_MSG, nullptr);
			}
		}
	}
	if (drone.drone_phase & DP_REBOUND_ON_IMPACT) {
		if (drone.test_collision) {
			ManageFailure();
			drone.drone_phase &= ~DP_REBOUND_ON_IMPACT;
		}
	}
	if ((drone.drone_phase & DP_REBOUND_ON_IMPACT) == 0) {
		if (drone.test_collision && (drone.flags & DRF_PROXIMITY_SENSOR) == 0) {
			if ((drone.drone_phase & (DP_QUIT_DRONE_MODE | DP_LANDING | DP_PREPARING_TO_PICKUP | DP_EMERGENCY_LANDING |
						DP_CRASH_IN_PROGRESS | DP_FAILURE | DP_FAILED_TAKE_OFF)) == 0) {
				SetReboundDirection(drone_item, &new_pos, coll_type);
				drone.drone_phase |= DP_REBOUND_ON_IMPACT;
				drone.speed_now.speed = 0;
				drone.speed_vertical = 0;
				drone.speed_old.speed = 0;
				ForceNewAnimationAtFrame(drone_item, 3, 0);
				test_update_moving = true;
			}
		}
	}
	if (drone.drone_phase & DP_REBOUND_ON_IMPACT) {
		if (drone.rebound_h_speed == 0 && drone.rebound_v_speed == 0 && drone.rebound_v_lose_height == 0) {
			drone.drone_phase &= ~DP_REBOUND_ON_IMPACT;
		} else {
			if (drone.rebound_h_speed > 0) {
				DroneIncrements(drone.rebound_h_direction, &inc_x, &inc_z, drone.rebound_h_speed);
				new_pos.x += inc_x;
				new_pos.z += inc_z;
			}
			new_pos.y += drone.rebound_v_speed;
			drone.rebound_h_speed -= 4;
			if (drone.rebound_h_speed < 0)
				drone.rebound_h_speed = 0;
			if (drone.rebound_v_speed != 0) {
				if (drone.rebound_v_speed > 0) {
					drone.rebound_v_speed -= 2;
					if (drone.rebound_v_speed < 0)
						drone.rebound_v_speed = 0;
				}
				if (drone.rebound_v_speed < 0) {
					drone.rebound_v_speed += 2;
					if (drone.rebound_v_speed > 0)
						drone.rebound_v_speed = 0;
				}
			}
			new_pos.y += drone.rebound_v_lose_height;
			drone.rebound_v_lose_height--;
			if (drone.rebound_v_lose_height < 0)
				drone.rebound_v_lose_height = 0;
		}
	}
	if (test_update_moving) {
		drone.last_direction = GetDirection(old_pos.x, old_pos.z, new_pos.x, new_pos.z);
		DroneSetPos(drone_item, new_pos);
	}
	if (drone.drone_phase & DP_FLYING) {
		// [port] DRF_NO_TRIGGERS_ON_FOLLOWME (constants_mine.h: "when drone is following lara the further heavy triggers will be not
		// triggered by drone"): the original keeps only its own flipeffects from running.
		if ((drone.flags & DRF_ENGAGE_OVER_HEAVY) && !IgnoraTrigger()) {
			DroneHeavyTriggers(drone_item);
		}
	}
	if (drone.drone_phase & DP_FLYING) {
		if ((drone.drone_phase & DP_REBOUND_ON_IMPACT) == 0) {
			pitch = 0x10000;
			if (drone.flags & DRF_DYNAMIC_ENGINE_SOUND) {
				h_speed = GetDistanceXZ(drone_item->pos.x_pos, drone_item->pos.z_pos, drone.last_position.x, drone.last_position.z);
				if (h_speed != 0) {
					pitch += (drone.speed_now.speed << 10);
				} else {
					if (pitch == 0x10000 && (drone.drone_phase & DP_CRASH_IN_PROGRESS)) {
						pitch -= 0x8000;
					}
					if (IsCmd(DRONE_KEY_UP) || (drone.drone_phase & DP_TAKE_OFF)) {
						pitch += 0x6000;
					}
					if (IsCmd(DRONE_KEY_DOWN)|| (drone.drone_phase & DP_LANDING)) {
						pitch -= 0x4000;
					}
				}
			}
			SoundEffect(PROF_SFX_MOTOR, &drone_item->pos, SFX_SETPITCH | (pitch << 8));
		}
	} else {
		if (drone_item->current_anim_state == 3) {
			StopSoundEffect(PROF_SFX_MOTOR);   // [port] the original names the sample, where a channel is asked for
		}
	}
	if (drone.drone_phase & DP_REBOUND_ON_IMPACT) {
		// [port] Each once until it has ended: the SDK's IsSfxPlaying asks TRNG about no sound at all.
		const int32_t hit = drone.rebound_h_speed >= PROF_HSPEED ? PROF_SFX_BIG_HIT : PROF_SFX_LITTLE_HIT;
		if (!SoundEffectIsPlaying(hit))
			SoundEffect(hit, &drone_item->pos, SFX_DEFAULT);
	}
	test_mod_v_facing = false;
	test_mod_t_facing = false;
	back_up_keys = input_keys;
	if (IsSomeTarget()) {
		input_keys = fake_keys;
		if (old_pos.x != new_pos.x || old_pos.z != new_pos.z) {
			test_update_moving = true;
		}
	}
	if (drone.drone_phase & DP_FLYING) {
		if (test_update_moving) {
			if (IsCmd(DRONE_KEY_BACKWARD)) {
				test_mod_v_facing = true;
				if (drone_item->pos.x_rot < 0)
					drone_item->pos.x_rot = 0;
				drone_item->pos.x_rot += PROF_DRONE_TILT_SPEED;
				if (drone_item->pos.x_rot > PROF_DRONE_MAX_TILT)
					drone_item->pos.x_rot = PROF_DRONE_MAX_TILT;
			}
			if (IsCmd(DRONE_KEY_FORWARD)) {
				test_mod_v_facing = true;
				if (drone_item->pos.x_rot > 0)
					drone_item->pos.x_rot = 0;
				drone_item->pos.x_rot -= PROF_DRONE_TILT_SPEED;
				if (drone_item->pos.x_rot < -PROF_DRONE_MAX_TILT)
					drone_item->pos.x_rot = -PROF_DRONE_MAX_TILT;
			}
			if (IsCmd(DRONE_KEY_LEFT)) {
				test_mod_t_facing = true;
				if (drone_item->pos.z_rot > 0)
					drone_item->pos.z_rot = 0;
				drone_item->pos.z_rot -= PROF_DRONE_TILT_SPEED;
				if (drone_item->pos.z_rot < -PROF_DRONE_MAX_TILT)
					drone_item->pos.z_rot = -PROF_DRONE_MAX_TILT;
			}
			if (IsCmd(DRONE_KEY_RIGHT)) {
				test_mod_t_facing = true;
				if (drone_item->pos.z_rot < 0)
					drone_item->pos.z_rot = 0;
				drone_item->pos.z_rot += PROF_DRONE_TILT_SPEED;
				if (drone_item->pos.z_rot > PROF_DRONE_MAX_TILT)
					drone_item->pos.z_rot = PROF_DRONE_MAX_TILT;
			}
		}
	}
	if (!test_mod_v_facing) {
		diff_v = 0 - drone_item->pos.x_rot;
		if (diff_v != 0) {
			if (diff_v > 0) {
				inc_v = PROF_DRONE_TILT_SPEED;
				if (inc_v > diff_v)
					inc_v = diff_v;
			} else {
				inc_v = -PROF_DRONE_TILT_SPEED;
				if (inc_v < diff_v)
					inc_v = diff_v;
			}
			drone_item->pos.x_rot += inc_v;
		}
	}
	if (!test_mod_t_facing) {
		diff_t = 0 - drone_item->pos.z_rot;
		if (diff_t != 0) {
			if (diff_t > 0) {
				inc_t = PROF_DRONE_TILT_SPEED;
				if (inc_t > diff_t)
					inc_t = diff_t;
			} else {
				inc_t = -PROF_DRONE_TILT_SPEED;
				if (inc_t < diff_t)
					inc_t = diff_t;
			}
			drone_item->pos.z_rot += inc_t;
		}
	}
	input_keys = back_up_keys;
	if (IsCmd(DRONE_KEY_UP) || IsCmd(DRONE_KEY_DOWN) || IsAutomaticPhase()) {
		if (drone.drone_phase & DP_FLYING) {
			drone.old_y_to_keep = new_pos.y;
		}
	}
	if (!IsCamForTelemetry()) {
		RemoveTelemetry();
	}
	if (drone.view_cam_now != drone.view_cam_old)
		RemoveTelemetry();
	if ((lara_state == AS_DRONE_CONTROLLER || drone.test_cut_scene) && (drone.drone_phase & (DP_FLYING | DP_READY)) != 0) {
		UpdateTelemetry(drone_item);
	}
	if (drone.perc_signal == 0) {
		drone.drone_phase |= (DP_LOST_DRONE | DP_NO_SIGNAL);
	} else {
		drone.drone_phase &= ~DP_NO_SIGNAL;
		if ((drone.drone_phase & DP_NO_BATTERY) == 0) {
			drone.drone_phase &= ~DP_LOST_DRONE;
		}
		if (drone.perc_signal > PROF_WARN_LEVEL_LOW_SIGNAL && (drone.drone_phase & DP_FLYING) != 0) {
			if (!IsReductionFlip() &&
					GetDistanceXZ(drone_item->pos.x_pos, drone_item->pos.z_pos, drone.last_safe_point.x, drone.last_safe_point.z) > 256) {
				drone.last_safe_point = DronePosOf(drone_item);
			}
		}
	}
	if (drone.flags & DRF_NOISE_EFFECT_ON_NO_SIGNAL) {
		if ((drone.drone_phase & DP_LOST_DRONE) != 0 && (drone.drone_phase & DP_NOISES_ON_SCREEN) == 0 && drone.view_cam_now == VIEW_CAM_DRONE) {
			if (drone.sprite_cmd_id != -1) {
				drone.drone_phase |= DP_NOISES_ON_SCREEN;
				DroneFlip(357, drone.sprite_cmd_id, 0);
				DroneFlip(357, drone.sprite_cmd_id + 1, 0);
			}
		}
		if (drone.drone_phase & DP_NOISES_ON_SCREEN) {
			if ((drone.perc_signal > 0 && (drone.drone_phase & DP_NO_BATTERY) == 0) || drone.view_cam_now != VIEW_CAM_DRONE) {
				drone.drone_phase &= ~DP_NOISES_ON_SCREEN;
				DroneFlip(358, drone.sprite_cmd_id, 0);
				DroneFlip(358, drone.sprite_cmd_id + 1, 0);
			}
		}
	}
	if ((drone.drone_phase & DP_FLYING) != 0 && (drone.flags & DRF_USE_BATTERIES) != 0) {
		drone.battery_level--;
		if (drone.battery_level < 0)
			drone.battery_level = 0;
	}
	if ((drone.drone_phase & DP_FLYING) == 0) {
		drone.drone_phase &= ~DP_FAILURE;
	}
	if ((drone.drone_phase & DP_FLYING) != 0 && (drone.drone_phase & DP_FAILURE) == 0 && test_no_directions &&
			(drone.drone_phase & DP_TAKE_OFF) == 0) {
		if ((drone.drone_phase & DP_LOST_DRONE) != 0 && (drone.drone_phase & DP_NO_BATTERY) == 0) {
			if ((drone.drone_phase & DP_LANDING) == 0 && (drone.flags & DRF_SAFE_RECOVERY) != 0 && DroneSafePointKnown()) {
				drone.drone_phase |= DP_RECOVERING_SAFE_POSITION;
			} else {
				drone.drone_phase |= (DP_EMERGENCY_LANDING | DP_LANDING);
				if (drone.user_command == UCMD_FOLLOW_LARA) {
					drone.test_user_command = false;
					drone.drone_phase &= ~(DP_CHASE_TARGET | DP_REACH_Y_TARGET);
				}
			}
		}
		if ((drone.drone_phase & DP_LOST_DRONE) == 0 && drone.perc_battery < PROF_BATTERY_LEVEL_EMERGENCY_LANDING) {
			drone.drone_phase |= (DP_EMERGENCY_LANDING | DP_LANDING);
			if (drone.test_user_command && drone.user_command == UCMD_FOLLOW_LARA) {
				drone.test_user_command = false;
				drone.drone_phase &= ~(DP_CHASE_TARGET | DP_REACH_Y_TARGET);
			}
		}
	}
	if ((drone.drone_phase & DP_FLYING) != 0 && (drone.drone_phase & DP_FAILURE) == 0 && test_no_directions &&
			!IsAutomaticPhase()) {
		if (drone.perc_signal < PROF_SIGNAL_LEVEL_EMERGENCY) {
			// [port] "If safe recovery was not active, the drone will land when signal is less than 5%" (the help page): the original
			// goes back without the flag as well.
			if ((drone.flags & DRF_SAFE_RECOVERY) && DroneSafePointKnown())
				drone.drone_phase |= DP_RECOVERING_SAFE_POSITION;
			else
				drone.drone_phase |= DP_EMERGENCY_LANDING | DP_LANDING;
		}
	}
	if (drone.flags & DRF_PROXIMITY_SENSOR) {
		if (drone.test_collision) {
			DroneSetPos(drone_item, drone.last_position);
		}
	}
	// [port] Into the room it is in now, out of the list it was in: the original writes the last place's room over the item's own
	// when the sensor stops it, and the item stays in another room's list.
	int16_t room_after = drone_item->room_number;
	drone_item->room_number = drone_listed_room;
	GetFloor(drone_item->pos.x_pos, drone_item->pos.y_pos, drone_item->pos.z_pos, &room_after);
	if (room_after != drone_listed_room)
		ItemNewRoom(item_index, room_after);
	AnimateItem(drone_item);
	drone.view_cam_old = drone.view_cam_now;
	drone.test_old_collision = drone.test_collision;
	if (!drone.test_collision) {
		drone.last_position = DronePosOf(drone_item);
	}
	drone.test_user_change_pos = false;
	DroneTraceFrame(drone_item, input_keys, coll_type);
}

// ---- the plugin's callbacks

// PerformMyProgrAction / cbProgrActionMine, once a frame with TRNG's progressive actions.
void NGDronesFrame() {
	for (int32_t i = 0; i < drone_action_count; i++) {
		DRONE_ACTION *action = &drone_actions[i];
		if (action->type == AXN_TILT_DRONE_CAMERA) {
			if (action->arg1 == 0) {
				drone.tilt_camera = (int16_t)action->arg2;
				action->type = AXN_FREE;
			} else {
				action->arg1--;
				drone.tilt_camera += action->words[0];
			}
		} else if (action->type == AXN_PUT_PICKUP_DRONE) {
			// [port] Something has broken off her animation (a shot, a fall): the drone is hers again. In the original it is gone from
			// the inventory and never comes to lie anywhere.
			if (lara_item->anim_number != (int16_t)action->arg1) {
				action->type = AXN_FREE;
				NGInventoryItemOp(DroneBatteryFull() ? drone.pickup_full_drone_slot : drone.pickup_drone_slot, NG_INV_OP_ADD, 0);
				continue;
			}
			if (lara_item->frame_number - anims[lara_item->anim_number].frame_base != action->arg2)
				continue;
			action->type = AXN_FREE;
			// In front of her: the SDK calls joint 14 the right wrist, it is her head, and the steps of 40 fit that.
			PHD_VECTOR head = {0, 0, 0};
			GetJointAbsPosition(lara_item, &head, LM_HEAD);
			int32_t ahead_x, ahead_z, right_x, right_z;
			DroneIncrements(lara_item->pos.y_rot, &ahead_x, &ahead_z, 40);
			DroneIncrements(lara_item->pos.y_rot + 0x4000, &right_x, &right_z, 40);
			const DRONE_POS pos = {head.x + ahead_x + right_x, lara_item->pos.y_pos - 12, head.z + ahead_z + right_z, lara_item->room_number};
			drone.index_pickup_drone = (int16_t)DroneNewPickup(DroneBatteryFull() ? drone.pickup_full_drone_slot : drone.pickup_drone_slot, pos, lara_item->pos.y_rot);
			if (drone.index_pickup_drone == -1)
				continue;
			drone.drone_phase |= DP_DRONE_PICKUP;
			drone.drone_phase &= ~DP_NO_DRONES;
			DisplayShadow(&items[drone.index_pickup_drone], true);
		}
	}
}

// cbTrngGlobalTriggers, GT_PICKED_UP_ITEM: with the drone Lara gets what its magnet holds.
void NGDronesPickedUp(int32_t object_number) {
	if (!drone.test_present || (object_number != drone.pickup_drone_slot && object_number != drone.pickup_full_drone_slot))
		return;
	if (DroneTrace())
		fprintf(stderr, "DRONE: gc=%u picked up, slot %d, with key %d\n", (uint32_t)GlobalCounter, object_number, drone.picked_up_key);
	drone.index_pickup_drone = -1;
	drone.drone_phase |= DP_NO_DRONES;
	drone.drone_phase &= ~(DP_FLOATING | DP_DRONE_PICKUP);
	if (drone.picked_up_key != -1) {
		const int16_t key = drone.picked_up_key;
		drone.picked_up_key = -1;
		AddDisplayPickup(key);
	}
}

// cbLoadSaveGamePanel: F5 and F6 work in flight, and their list needs the keys that fly the drone.
void NGDronesPanel(bool opens) {
	if (!drone.test_present || !drone.test_stopped_keys)
		return;
	const uint32_t keys = IN_ACTION | IN_SELECT | IN_BACK | IN_LEFT | IN_RIGHT | IN_FORWARD | DRONE_KEY_QUIT;
	if (opens) {
		NGSetDisabledInput(NGGetDisabledInput() & ~keys);
		drone.test_started_save_load_game = true;
	} else {
		NGSetDisabledInput(NGGetDisabledInput() | keys);
		drone.test_suspend_action = drone.test_suspend_enter = drone.test_suspend_inventory = true;
		drone.test_suspend_quit = drone.test_suspend_take_off = true;   // [port] and what these two keys do in flight
	}
}

// CreateCombineItem: a battery and a drone that is not full make the full one.
bool NGDronesCombineRule(int16_t *first, int16_t *second, int16_t *final_slot) {
	if (!drone.test_present || !(drone.flags & DRF_USE_BATTERIES))
		return false;
	*first = drone.slot_battery;
	*second = drone.pickup_drone_slot;
	*final_slot = drone.pickup_full_drone_slot;
	return true;
}

// [port] The battery is in: it counts as full from now on (condition 18, "the drone is empty"), not from the moment she lays it down.
void NGDronesCombined() {
	DroneSetBattery(drone.battery_minutes * 60 * 30);
	drone.drone_phase &= ~(DP_LOST_DRONE | DP_NO_BATTERY);
}

bool NGIsDronesPluginName(const char *plugin) {
	return plugin && strstr(plugin, "Plugin_Drones") && NGLevelPluginIsLoaded(plugin);
}

bool NGDronesPresent() {
	return NGLevelPluginIsLoaded("Plugin_Drones");
}

void NGDronesRegisterCustomize(int32_t level, const int16_t *words, int32_t count) {
	if (level < 0 || level >= MAX_NG_LEVELS)
		return;
	for (int32_t i = 0; i < ARG_AMOUNT; i++)
		drone_customize[level][i] = i < count ? words[i] : -1;
	drone_customize_words[level] = (uint8_t)count;
}

bool NGDronesHasTrigger(int32_t number, bool is_condition) {
	return is_condition ? number >= 1 && number <= 18 : number >= 47 && number <= 74;
}

bool NGDronesConditionHasExtra(int32_t number) {
	return number == 13 || number == 17;
}

bool NGDronesFlipEffect(int32_t number, uint16_t word, uint32_t flags, int32_t *answer) {
	if (!DroneFlipEffect(number, word & 0xff, (word >> 8) & 0x7f, flags, answer))
		return false;
	if (DroneTrace()) {
		fprintf(stderr, "DRONE: gc=%u flipeffect %d <&> %d (E) %d -> phase %#x cmd %d scene %d\n", (uint32_t)GlobalCounter, number, word & 0xff,
		        (word >> 8) & 0x7f, (uint32_t)drone.drone_phase, drone.test_user_command ? drone.user_command : 0, (int32_t)drone.test_cut_scene);
		fflush(stderr);
	}
	return true;
}

bool NGDronesCondition(int32_t number, int32_t object, int32_t extra) {
	return drone.test_present && DroneCondition(number, object, extra);
}

// InitSlotDrone, cbInitObjects.
void NGDronesSetupObjects() {
	drone.test_just_loaded = false;
	drone.test_started_save_load_game = false;
	drone.test_present = false;
	drone.test_already_showed_hint = false;
	drone.index_camera = -1;
	drone.index_pickup_drone = drone.index_real_drone = -1;
	if (!NGDronesPresent() || !objects[DRONE].loaded)
		return;
	OBJECT_INFO *obj = &objects[DRONE];
	obj->initialise = ProcDroneInit;
	obj->collision = ProcDroneCollision;
	obj->control = ProcDroneControl;
	obj->shadow_size = 128;
	obj->intelligent = obj->non_lot = obj->save_hitpoints = obj->semi_transparent = obj->save_mesh = false;
	obj->save_position = obj->save_flags = obj->save_anim = true;
	obj->water_creature = obj->using_drawanimating_item = obj->undead = true;
	obj->HitEffect = 0;
	SetDroneVisibility(true);
}

// The texts this level's drone made. By their own list: what a savegame names as the drone's may be a string of the level's.
static void DroneFreeTexts() {
	for (int16_t &index : drone_own_texts)
		DroneFreeText(&index);
	drone.index_string_battery = drone.index_string_compass = drone.index_string_distance = -1;
	drone.index_string_height = drone.index_string_signal = drone.index_string_warnings = -1;
}

// cbInitLoadNewLevel, before a savegame's or the hub's data; at the title and before a savegame, cbInitGame.
void NGDronesLevelStart() {
	DroneFreeTexts();
	drone_local = DRONE_PICKUP();
	drone_local.index = -1;
	drone_local_loaded = false;
	drone_action_count = 0;
	drone_signal_reduced = false;
	drone_removed_cam = false;
	if (gfCurrentLevel == 0 || gfGameMode == GF_GAME_MODE_SAVEGAME) {
		drone = DRONE_DATA();
		drone.index_pickup_drone = drone.index_real_drone = -1;
		drone.picked_up_key = -1;
		drone.user_msg_index = -1;
		DroneFreeTexts();
	}
}

// ---- the plugin's data in TRNG's chunk 0x8046: LOCAL 22 bytes (where the folded drone lies), its progressive actions, GLOBAL 622

int32_t NGDronesNumber() {
	return NGTrngPluginNumber("Plugin_Drones.dll");
}

// The game ships the DLL in a build with these sizes: the SDK's, or a builder's own with other constants (the help page's "Profiling").
bool NGDronesDataWritable() {
	static int32_t known = -1;
	if (known == -1) {
		known = 0;
		std::vector<uint8_t> dll;
		if (NGDronesNumber() > 0 && NGPluginReadDll("Plugin_Drones.dll", dll)) {
			int32_t locals = 0, globals = 0;
			const int32_t local_size = NGPluginTokenSizePush(dll, 2, &locals), global_size = NGPluginTokenSizePush(dll, 3, &globals);
			known = local_size == sizeof(DRONE_PICKUP) && global_size == sizeof(DRONE_DATA);
			NGLog(NG_LOG_TYPE_PRINT, "Drones: its data (LOCAL %d, GLOBAL %d bytes) %s, plugin %d", local_size, global_size,
			      known ? "is saved as the plugin does" : "has an unknown layout - not saved", NGDronesNumber());
		}
	}
	return known != 0;
}

int32_t NGDronesDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global) {
	if (!NGDronesDataWritable())
		return 0;
	std::vector<uint16_t> w;
	w.push_back((uint16_t)NGDronesNumber());
	// The folded drone by the number it will have after a load.
	const int32_t pickup = drone.index_pickup_drone == -1 ? -1 : sgSavedItemNumber(drone.index_pickup_drone);
	if (with_local) {
		DRONE_PICKUP local = {};
		local.index = pickup;
		if (pickup != -1) {
			const ITEM_INFO *item = &items[drone.index_pickup_drone];
			local = {pickup, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, (uint16_t)item->pos.y_rot, (uint16_t)item->object_number};
		} else if (!with_global && drone.test_present && drone.index_real_drone != -1 &&
		           std::none_of(drone_actions, drone_actions + drone_action_count, [](const DRONE_ACTION &a) { return a.type != AXN_FREE; }) &&
		           (drone.drone_phase & (DP_FLYING | DP_READY | DP_LANDING | DP_PREPARING_TO_FLY | DP_PREPARING_TO_PICKUP))) {
			// [port] Lara leaves the level while the drone is out: it lies folded under its place when she comes back. The original
			// forgets it there, and she has none for the rest of the game.
			const ITEM_INFO *item = &items[drone.index_real_drone];
			if (CheckFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number) && here.floor_height != NO_HEIGHT)
				local = {drone.index_real_drone, item->pos.x_pos, here.water_height != NO_HEIGHT ? here.water_height : here.floor_height, item->pos.z_pos,
				         here.room_index, (uint16_t)item->pos.y_rot, (uint16_t)(DroneBatteryFull() ? drone.pickup_full_drone_slot : drone.pickup_drone_slot)};
		}
		NGPluginAppendToken(w, 2, std::vector<uint8_t>((const uint8_t *)&local, (const uint8_t *)(&local + 1)));
		int32_t n = 0;
		for (int32_t i = 0; i < drone_action_count; i++) {
			if (drone_actions[i].type != AXN_FREE)
				drone_actions[n++] = drone_actions[i];
		}
		drone_action_count = n;
		std::vector<uint8_t> actions(2 + n * sizeof(DRONE_ACTION));
		const uint16_t count = (uint16_t)n;
		memcpy(actions.data(), &count, 2);
		if (n)
			memcpy(actions.data() + 2, drone_actions, n * sizeof(DRONE_ACTION));
		NGPluginAppendToken(w, 1, actions);
	}
	if (with_global) {
		DRONE_DATA data = drone;
		data.index_pickup_drone = (int16_t)pickup;
		NGPluginAppendToken(w, 3, std::vector<uint8_t>((const uint8_t *)&data, (const uint8_t *)(&data + 1)));
	}
	w.push_back(0);
	w.push_back(0);
	if ((int32_t)w.size() > max_words)
		return 0;
	memcpy(out, w.data(), w.size() * sizeof(uint16_t));
	return (int32_t)w.size();
}

bool NGReadDronesData(const uint16_t *words, int32_t count, bool hub_block) {
	std::vector<NGPluginTokenRef> tokens;
	if (!NGDronesDataWritable() || count < 1 || !NGPluginParseTokens(words, count, tokens))
		return false;
	// By the sizes: no other plugin the port knows has a GLOBAL of 622 bytes. A LOCAL of 22 alone (a hub's level) is one build of
	// TokyoSU's as well: there the number decides.
	const NGPluginTokenRef *local = nullptr, *global = nullptr, *actions = nullptr;
	for (const NGPluginTokenRef &t : tokens) {
		if (t.tag == 2 && t.bytes == sizeof(DRONE_PICKUP))
			local = &t;
		else if (t.tag == 3 && t.bytes == sizeof(DRONE_DATA))
			global = &t;
		else if (t.tag == 1 && t.bytes >= 2 && t.data[0] <= DRONE_MAX_ACTIONS && t.bytes == 2 + (int32_t)sizeof(DRONE_ACTION) * t.data[0])
			actions = &t;
		else
			return false;
	}
	if (!local && !global)
		return false;
	if (!global && words[0] != (uint16_t)NGDronesNumber() && NGTsuPluginDataWritable())
		return false;
	if (local) {
		memcpy(&drone_local, local->data, sizeof(drone_local));
		drone_local_loaded = true;
		if (drone_local.room < 0 || drone_local.slot >= NUMBER_OBJECTS)
			drone_local.index = -1;
	}
	if (actions) {
		drone_action_count = actions->data[0];
		if (drone_action_count)
			memcpy(drone_actions, actions->data + 1, drone_action_count * sizeof(DRONE_ACTION));
	}
	if (global) {
		memcpy(&drone, global->data, sizeof(drone));
		drone.test_just_loaded = true;
		drone.index_string_battery = drone.index_string_compass = drone.index_string_distance = -1;
		drone.index_string_height = drone.index_string_signal = drone.index_string_warnings = -1;
		drone.tot_messages = drone.tot_messages < 0 ? 0 : drone.tot_messages > PROF_MAX_MESSAGE_LIST ? PROF_MAX_MESSAGE_LIST : drone.tot_messages;
		drone.tot_last_targets = drone.tot_last_targets < 0 ? 0 : drone.tot_last_targets > MAX_LAST_TARGETS ? MAX_LAST_TARGETS : drone.tot_last_targets;
		drone.buf_last_msg[sizeof(drone.buf_last_msg) - 1] = 0;
		if (drone.battery_minutes < 1)
			drone.battery_minutes = 1;
		if (drone.max_distance == 0)
			drone.max_distance = 1;
	}
	if (DroneTrace()) {
		fprintf(stderr, "DRONE: read plugin %u%s:%s%s%s, phase %#x, folded %d at %d,%d,%d, key %d, battery %d\n", (uint32_t)words[0], hub_block ? " (hub)" : "",
		        local ? " LOCAL" : "", actions ? " actions" : "", global ? " GLOBAL" : "", (uint32_t)drone.drone_phase, drone_local.index, drone_local.x,
		        drone_local.y, drone_local.z, drone.picked_up_key, drone.battery_level);
		fflush(stderr);
	}
	return true;
}

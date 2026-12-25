#include "../../tomb4/pch.h"
#include "trng_sw_robot.h"
#include "trng.h"
#include "trng_cranes.h"               // NGCollideItemWithBox - the SDK's IsCollideWithStatic
#include "trng_extra_state.h"
#include "trng_flipeffect.h"
#include "trng_progressive_action.h"   // NGCircularOffset - the SDK's GetIncrements
#include "trng_script_parser.h"
#include "trng_triggergroup.h"
#include "../box.h"
#include "../collide.h"
#include "../control.h"
#include "../draw.h"
#include "../gameflow.h"
#include "../items.h"
#include "../lara.h"
#include "../objects.h"
#include "../sound.h"
#include "../sphere.h"
#include "../../specific/3dmath.h"
#include "../../specific/file.h"
#include "../../specific/input.h"
#include "../../tomb4/mod_config.h"

#include <cstdarg>
#include <vector>

// ---------------------------------------------------------------------------
// Plugin_SW_Robot: the "Star Wars Robot", Paolone's exercise 4 of the Plugin SDK (its help page builds it step by step). It walks
// from square to square, turns at walls, steep slopes, gray boxes and objects (left first, then right, then back), climbs slopes of
// one click and breaks shatterable statics in its way. With a mode set in the script it looks for Lara as it goes: in the middle of
// a flat square it stops, turns its head to the left and to the right where the way is open, and raises it to look over blocks of
// up to 1,109 units.
//
//   Customize=CUST_STAR_WARS_ROBOT, <robot's index | ANY_SW_ROBOT>, SWR_..., <extra>, <TriggerGroup>
//     SWR_SUPERVISORY 1  sees Lara: performs the TriggerGroup, every frame; without it
//     SWR_HURTING 2      a blue bolt every two seconds: 100 health, or Damage2 of Enemy=ROBOT_STAR_WARS
//     SWR_KILLING 4      a red one that sets her on fire
//     SWR_DISABLE_INSPECTION 8   looks ahead only, without stopping     SWR_INJURING_ON_TOUCH 16   20 health a frame, or Damage1
//   <extra> is "the damage for each frame of the shake" in the plugin's help; its code never reads it, and neither does the port:
//   levels were made with what the robot does.
//
// Transcribed from the plugin's own source (Plugin_SW_Robot.cpp, 2017-01-26). The two DLLs that come with it (45,568 bytes of
// 2016-12-13 in "Plugin Setup Files", 46,592 bytes of 2017-01-26 in "Release") have the robot's routines byte for byte alike; only
// the SDK's part differs. No installed game ships it. Slot 499, 23 animations (the enum); its turns of 90 and 180 degrees are TRNG's
// animation command "flipeffect 102", and 7, 8, 11 and 22 must lead to 19 (in the model of the SDK's debugger tutorial, older than
// the code, they lead to 0: that robot leaves the square's middle before it has looked for a wall).
//
// An ERROR of the original is corrected, its DESIGN followed; each correction is marked [port].
// ---------------------------------------------------------------------------

enum SWR_ANIMATION {
	SWR_WALK = 0, SWR_TO_RISING = 1, SWR_TO_DECLIVITY = 3, SWR_FROM_RISING = 5, SWR_FROM_DECLIVITY = 6, SWR_LOW_LEFT = 7, SWR_LOW_RIGHT = 8, SWR_UP_MIDDLE = 9, SWR_MIDDLE = 10,
	SWR_DOWN_MIDDLE = 11, SWR_UP_HIGH = 12, SWR_HIGH = 13, SWR_HIGH_LEFT = 14, SWR_HIGH_RIGHT = 15, SWR_TURN_LEFT = 16, SWR_TURN_RIGHT = 17, SWR_TURN_BACK = 18, SWR_STAND = 19,
	SWR_MIDDLE_LEFT = 20, SWR_MIDDLE_RIGHT = 21, SWR_DOWN_HIGH = 22
};

enum SWR_STATE { SWR_STATE_WALK = 0, SWR_STATE_FEET = 1, SWR_STATE_STAND = 6 };

enum SWR_FLAG { SWR_SUPERVISORY = 0x01, SWR_HURTING = 0x02, SWR_KILLING = 0x04, SWR_DISABLE_INSPECTION = 0x08, SWR_INJURING_ON_TOUCH = 0x10 };

// item_flags[0], where it is in looking round (LOOKSW_)
enum SWR_LOOK { LOOK_DISABLED = 0, LOOK_UP_AND_RIGHT = 1, LOOK_UP_AND_LEFT = 2, LOOK_AT_RIGHT = 3, LOOK_AT_LEFT = 4, LOOK_ENDED_LEFT_TRY_RIGHT = 5 };

// item_flags[1], what it looked at from the square before, and [2], from this one (OLDL_): 1, 2, 4 to the left with the head low, in
// the middle, high; 8, 16, 32 to the right. [3]: the frames until it may shoot again.

enum { SWR_SPEED = 32, ANY_SW_ROBOT = -2 };

struct SWR_CUSTOMIZE { int16_t robot; uint32_t flags; int16_t trigger_group; };
static std::vector<SWR_CUSTOMIZE> swr_customize[MAX_NG_LEVELS];

static bool SwrTrace() {
	return T4P_GETENV("T4P_DEBUG_SW_ROBOT") != NULL;
}

static bool swr_saw;   // for the trace line only

static void SwrLog(const char *format, ...) {
	if (!SwrTrace())
		return;
	va_list args;
	va_start(args, format);
	fprintf(stderr, "SWROBOT: gc=%u ", (uint32_t)GlobalCounter);
	vfprintf(stderr, format, args);
	fprintf(stderr, "\n");
	va_end(args);
}

SWR_FLOOR SwrCheckFloor(int32_t x, int32_t y, int32_t z, int16_t room_number) {
	SWR_FLOOR here = {};
	here.room_number = room_number;
	FLOOR_INFO *floor = GetFloor(x, y, z, &here.room_number);
	here.floor = GetHeight(floor, x, y, z);
	if (here.floor == NO_HEIGHT) {
		here.wall = true;
		return here;
	}
	const int32_t slope_x = tiltyoff, slope_z = tiltxoff;   // the plugin's x and z: which way the square rises
	here.slope_type = height_type;
	here.ceiling = GetCeiling(floor, x, y, z);
	here.gray = floor->box == 0x7ff || floor->box >= num_boxes || ((uint16_t)boxes[floor->box].overlap_index & 0x8000);
	if (slope_x && slope_z)
		here.slope_facing = slope_x > 0 ? (slope_z > 0 ? 0x2000 : 0x6000) : (slope_z > 0 ? -0x2000 : -0x6000);
	else
		here.slope_facing = slope_x > 0 ? 0x4000 : slope_x < 0 ? -0x4000 : slope_z > 0 ? 0 : slope_z < 0 ? -0x8000 : 9999;
	here.slope_clicks = abs(slope_x) > abs(slope_z) ? abs(slope_x) : abs(slope_z);
	return here;
}

// The floor it stands on. [port] Where a slope leads into the room above, its own room has a wall: it is looked for from the room
// over the place where the robot stood a step before.
static SWR_FLOOR SwrFloorUnder(const ITEM_INFO *robot) {
	const SWR_FLOOR here = SwrCheckFloor(robot->pos.x_pos, robot->pos.y_pos, robot->pos.z_pos, robot->room_number);
	if (!here.wall)
		return here;
	int32_t back_x, back_z;
	NGCircularOffset((uint16_t)robot->pos.y_rot, robot->speed + 1, &back_x, &back_z);
	int16_t above = robot->room_number;
	GetFloor(robot->pos.x_pos - back_x, robot->pos.y_pos - 256, robot->pos.z_pos - back_z, &above);
	return above == robot->room_number ? here : SwrCheckFloor(robot->pos.x_pos, robot->pos.y_pos - 256, robot->pos.z_pos, above);
}

static int32_t SwrAnimation(const ITEM_INFO *item) {
	return item->anim_number - objects[item->object_number].anim_index;
}

// SRV_F_EseguiAnimNemico: an animation that runs goes on, and the next state is left alone.
static void SwrForceAnimation(ITEM_INFO *item, int32_t animation) {
	const int32_t anim = objects[item->object_number].anim_index + animation;
	if (item->anim_number == anim || anim < 0 || anim >= num_anims)
		return;
	item->frame_number = anims[anim].frame_base;
	item->current_anim_state = anims[anim].current_anim_state;
	item->anim_number = (int16_t)anim;
}

static void SwrAnimationAndSpeed(ITEM_INFO *item, int32_t animation, int16_t speed) {
	SwrForceAnimation(item, animation);
	item->speed = speed;
}

// [port] TriggerActive without its side effect: each call takes a frame off an object's time, and the plugin asks it a second time
// while Lara is near, and of other objects on the robot's way - their time ran out too early.
bool SwrIsActive(const ITEM_INFO *item) {
	const bool reversed = (item->flags & IFL_REVERSE) != 0;
	return ((item->flags & IFL_CODEBITS) == IFL_CODEBITS && item->timer >= 0) != reversed;
}

// Is it in the middle of its square? [port] Measured along its way. The original takes the distance to the middle: a robot a step
// beside the line (moved by a trigger), or one exactly 16 units before and after it, was never "in the middle", looked for no wall
// and walked out of the level.
static bool SwrInMiddle(const ITEM_INFO *robot) {
	const int32_t dx = (robot->pos.x_pos & 0x3ff) - 511, dz = (robot->pos.z_pos & 0x3ff) - 511;
	const bool along_x = (uint16_t)(robot->pos.y_rot + 0x2000) & 0x4000;
	return abs(along_x ? dx : dz) <= 16;
}

// Its line in the script, or the one for any robot. [port] One that was made in the game has no NGLE index: the original gave it the
// first line, whoever that is for.
static const SWR_CUSTOMIZE *SwrSettings(int16_t item_number) {
	if (gfCurrentLevel >= MAX_NG_LEVELS)
		return nullptr;
	const std::vector<SWR_CUSTOMIZE> &list = swr_customize[gfCurrentLevel];
	const SWR_CUSTOMIZE *any = nullptr;
	for (const SWR_CUSTOMIZE &one : list) {
		if (one.robot >= 0 && NGScriptItemIndex(one.robot) == item_number)
			return &one;
		if (one.robot == ANY_SW_ROBOT && !any)
			any = &one;
	}
	return any;
}

static bool SwrIsDoor(int32_t slot) {
	return (slot >= TRAPDOOR1 && slot <= SCALING_TRAPDOOR) || (slot >= DOOR_TYPE1 && slot <= DOUBLE_DOORS);
}

// GET_INFO_ITEM's TestCollisions.
static bool SwrHasCollision(const ITEM_INFO *item) {
	switch (item->object_number) {
		case WRAITH1: case WRAITH2: case WRAITH3: case WRAITH4: case DART_EMITTER:
		case FLAME: case FLAME_EMITTER: case FLAME_EMITTER2: case FLAME_EMITTER3:
		case SMOKE_EMITTER_WHITE: case SMOKE_EMITTER_BLACK: case STEAM_EMITTER: case EARTHQUAKE: case BUBBLES: case WATERFALLMIST:
			return false;
	}
	if (SwrIsDoor(item->object_number) && item->current_anim_state != 0)   // an open one
		return false;
	return objects[item->object_number].collision != nullptr;
}

static bool SwrIsShatter(const MESH_INFO *mesh) {
	return mesh->static_number >= ng_levels[gfCurrentLevel].first_shatter_id && mesh->static_number <= ng_levels[gfCurrentLevel].last_shatter_id;
}

bool SwrIsFreeWay(int16_t item_number, int16_t direction, int32_t ahead, int32_t height, SWR_FLOOR *seen) {
	const ITEM_INFO *robot = &items[item_number];
	const int16_t facing = (int16_t)(robot->pos.y_rot + direction);
	int32_t inc_x, inc_z;
	NGCircularOffset((uint16_t)facing, ahead, &inc_x, &inc_z);
	const int32_t x = robot->pos.x_pos + inc_x, y = robot->pos.y_pos, z = robot->pos.z_pos + inc_z;
	const SWR_FLOOR next = SwrCheckFloor(x, y, z, robot->room_number);
	if (seen)
		*seen = next;
	if (next.wall || y - height < next.ceiling || next.gray)
		return false;
	if (next.slope_type != 0) {
		// one click, along its way
		if (next.slope_type != 1 || next.slope_clicks > 1 || ((int16_t)next.slope_facing != facing && (int16_t)next.slope_facing != (int16_t)(facing - 0x8000)))
			return false;
	}
	if (abs(next.floor - robot->pos.y_pos) > 200)
		return false;

	int16_t room_number = next.room_number;
	GetFloor(x, y, z, &room_number);
	int32_t count = 0;
	for (int16_t i = room[room_number].item_number; i != NO_ITEM && count < ITEM_COUNT; i = items[i].next_item, count++) {
		const ITEM_INFO *item = &items[i];
		if (((item->pos.x_pos ^ x) & ~0x3ff) || ((item->pos.z_pos ^ z) & ~0x3ff) || i == item_number || !SwrHasCollision(item))
			continue;
		// [port] One of the two robots that still waits, unseen, for its trigger is in nobody's way (log 1321).
		if (item->status == ITEM_INVISIBLE && (item->object_number == ROBOT_STAR_WARS || item->object_number == ROBOT_CLEANER))
			continue;
		if (objects[item->object_number].intelligent) {
			// a creature is walked through, but one nothing can kill
			if (SwrIsActive(item) && objects[item->object_number].hit_points == -16384)
				return false;
		} else if (-GetBestFrame((ITEM_INFO *)item)[2] >= 128) {
			return false;
		}
	}
	for (int32_t i = 0; i < room[room_number].num_meshes; i++) {
		const MESH_INFO *mesh = &room[room_number].mesh[i];
		if (((mesh->x ^ x) & ~0x3ff) || ((mesh->z ^ z) & ~0x3ff))
			continue;
		if ((mesh->Flags & NG_STATIC_OCB_ACTIVE) && !(mesh->Flags & NG_STATIC_OCB_NO_COLLISION) && !SwrIsShatter(mesh))
			return false;
	}
	return true;
}

// Can it go on to the next square in this direction?
static bool SwrIsFreeWay(int16_t item_number, int16_t direction) {
	const int32_t speed = items[item_number].speed;
	return SwrIsFreeWay(item_number, direction, (speed ? speed : SWR_SPEED) + 511, 1000);
}

// DetectCollisionWithStatics, and flipeffect 160 for what it finds. [port] Only a shatterable one breaks (the original broke any
// static that reached into its square from the next), and one that is broken already no longer hides the others.
static void SwrBreakStatics(ITEM_INFO *robot) {
	int16_t room_number = robot->room_number;
	GetFloor(robot->pos.x_pos, robot->pos.y_pos, robot->pos.z_pos, &room_number);
	for (int32_t i = 0; i < room[room_number].num_meshes; i++) {
		MESH_INFO *mesh = &room[room_number].mesh[i];
		if (!(mesh->Flags & NG_STATIC_OCB_ACTIVE) || !SwrIsShatter(mesh) || (!(mesh->Flags & NG_STATIC_OCB_SCALE) && (mesh->Flags & NG_STATIC_OCB_NO_COLLISION)))
			continue;
		const double dx = robot->pos.x_pos - mesh->x, dy = robot->pos.y_pos - mesh->y, dz = robot->pos.z_pos - mesh->z;
		if (sqrt(dx * dx + dy * dy + dz * dz) >= 2048.5)
			continue;
		const int16_t *box = &static_objects[mesh->static_number].x_minc;
		if ((box[2] || box[3]) && NGCollideItemWithBox(robot, mesh->x, mesh->y, mesh->z, box, mesh->y_rot, 0)) {
			SwrLog("item %d breaks static %d at (%d,%d,%d)", (int32_t)(robot - items), (int32_t)mesh->static_number, mesh->x, mesh->y, mesh->z);
			NGShatterStatic(mesh, room_number);
			return;
		}
	}
}

// DiscoverSectorType, as it goes over it.
enum SWR_SECTOR { SECTOR_FLAT, SECTOR_RISING, SECTOR_DECLIVITY };

static SWR_SECTOR SwrSectorType(const SWR_FLOOR &floor, int16_t facing) {
	return floor.slope_type == 0 ? SECTOR_FLAT : (int16_t)floor.slope_facing == facing ? SECTOR_RISING : SECTOR_DECLIVITY;
}

static void SwrMoveAndSteer(int16_t item_number) {
	ITEM_INFO *robot = &items[item_number];
	SwrBreakStatics(robot);
	const SWR_FLOOR here = SwrFloorUnder(robot);
	// [port] In a wall (a door that shut on it, a block raised under it) it keeps its height; the original put it to -32512, the top
	// of the world.
	int16_t room_number = robot->room_number;
	if (!here.wall) {
		robot->pos.y_pos = robot->floor = here.floor;
		room_number = here.room_number;
	}
	GetFloor(robot->pos.x_pos, robot->pos.y_pos, robot->pos.z_pos, &room_number);
	if (room_number != robot->room_number)
		ItemNewRoom(item_number, room_number);
	if (!SwrInMiddle(robot) || SwrIsFreeWay(item_number, 0))
		return;
	if (SwrIsFreeWay(item_number, -0x4000))
		SwrForceAnimation(robot, SWR_TURN_LEFT);
	else if (SwrIsFreeWay(item_number, 0x4000))
		SwrForceAnimation(robot, SWR_TURN_RIGHT);
	else
		SwrForceAnimation(robot, SWR_TURN_BACK);
}

// [port] After a turn, and when it sets out, the original walks without a look: into the wall it was put down in front of, into a door
// that shut while it turned. What it looks for here is only that, a wall or a rise of more than 384: gray boxes, slopes, steps down
// and objects it goes back over as before, it came from there. Where the way is shut and there is no other it stands (animation 19,
// with no looking round under way) until one opens - in a closet whose door is on its way up, too.
static bool SwrWayIsShut(const ITEM_INFO *robot) {
	int32_t inc_x, inc_z;
	NGCircularOffset((uint16_t)robot->pos.y_rot, SWR_SPEED + 511, &inc_x, &inc_z);
	const SWR_FLOOR next = SwrCheckFloor(robot->pos.x_pos + inc_x, robot->pos.y_pos, robot->pos.z_pos + inc_z, robot->room_number);
	return next.wall || robot->pos.y_pos - next.floor > 384;
}

static bool SwrWaits(const ITEM_INFO *robot) {
	return SwrAnimation(robot) == SWR_STAND && robot->item_flags[0] == LOOK_DISABLED;
}

static void SwrFindAWay(int16_t item_number) {
	ITEM_INFO *robot = &items[item_number];
	int32_t animation = SWR_STAND;
	if (!SwrWayIsShut(robot))
		animation = SWR_WALK;
	else if (SwrIsFreeWay(item_number, -0x4000))
		animation = SWR_TURN_LEFT;
	else if (SwrIsFreeWay(item_number, 0x4000))
		animation = SWR_TURN_RIGHT;
	else if (SwrIsFreeWay(item_number, -0x8000))
		animation = SWR_TURN_BACK;
	SwrAnimationAndSpeed(robot, animation, 0);
}

// AnimateItem; the frame in which a turn ends is the first step already.
static void SwrAnimate(int16_t item_number) {
	ITEM_INFO *robot = &items[item_number];
	const int32_t before = SwrAnimation(robot), x = robot->pos.x_pos, z = robot->pos.z_pos;
	AnimateItem(robot);
	if (before < SWR_TURN_LEFT || before > SWR_TURN_BACK || SwrAnimation(robot) != SWR_WALK)
		return;
	const int32_t next_x = robot->pos.x_pos, next_z = robot->pos.z_pos;
	robot->pos.x_pos = x;
	robot->pos.z_pos = z;
	if (SwrWayIsShut(robot)) {
		SwrFindAWay(item_number);
	} else {
		robot->pos.x_pos = next_x;
		robot->pos.z_pos = next_z;
	}
}

// The feet tilt when the point 288 ahead lies on a square of another kind.
static void SwrTurnFeet(ITEM_INFO *robot) {
	int32_t inc_x, inc_z;
	NGCircularOffset((uint16_t)robot->pos.y_rot, robot->speed + 256, &inc_x, &inc_z);
	const SWR_SECTOR first = SwrSectorType(SwrFloorUnder(robot), robot->pos.y_rot);
	const SWR_SECTOR next = SwrSectorType(SwrCheckFloor(robot->pos.x_pos + inc_x, robot->pos.y_pos, robot->pos.z_pos + inc_z, robot->room_number), robot->pos.y_rot);
	if (first == next)
		return;
	SwrForceAnimation(robot, next == SECTOR_RISING ? SWR_TO_RISING : next == SECTOR_DECLIVITY ? SWR_TO_DECLIVITY : first == SECTOR_RISING ? SWR_FROM_RISING : SWR_FROM_DECLIVITY);
}

// IsMissingWall: could it see over the next square to this side, and how high must the head be (0 - 2)?
static bool SwrCanLookOver(const ITEM_INFO *robot, int16_t direction, int32_t *head) {
	int32_t inc_x, inc_z;
	NGCircularOffset((uint16_t)(robot->pos.y_rot + direction), 1024, &inc_x, &inc_z);
	const SWR_FLOOR side = SwrCheckFloor(robot->pos.x_pos + inc_x, robot->pos.y_pos, robot->pos.z_pos + inc_z, robot->room_number);
	const int32_t height = robot->pos.y_pos - side.floor;
	*head = height < 730 ? 0 : height < 960 ? 1 : 2;
	return !side.wall && height < 1110;
}

// Begin to look to one side, but not to where it looked from the square before.
static bool SwrBeginLook(ITEM_INFO *robot, bool right) {
	int32_t head;
	if (!SwrCanLookOver(robot, right ? 0x4000 : -0x4000, &head))
		return false;
	const int16_t mark = (int16_t)((right ? 8 : 1) << head);
	if (robot->item_flags[1] & mark)
		return false;
	SwrAnimationAndSpeed(robot, head == 2 ? SWR_UP_HIGH : head == 1 ? SWR_UP_MIDDLE : right ? SWR_LOW_RIGHT : SWR_LOW_LEFT, 0);
	robot->item_flags[0] = head ? (right ? LOOK_UP_AND_RIGHT : LOOK_UP_AND_LEFT) : (right ? LOOK_AT_RIGHT : LOOK_AT_LEFT);
	robot->item_flags[2] |= mark;
	return true;
}

static void SwrLookAround(ITEM_INFO *robot) {
	const int32_t animation = SwrAnimation(robot);
	const int16_t phase = robot->item_flags[0];
	bool leaves = false;   // it goes on to the next square
	switch (phase) {
		case LOOK_DISABLED: {
			if (robot->current_anim_state != SWR_STATE_WALK && robot->current_anim_state != SWR_STATE_FEET) {
				leaves = true;
				break;
			}
			if (!SwrInMiddle(robot))
				return;
			leaves = SwrFloorUnder(robot).slope_type != 0 || !(SwrBeginLook(robot, false) || SwrBeginLook(robot, true));
			break;
		}
		case LOOK_UP_AND_LEFT:
		case LOOK_UP_AND_RIGHT: {
			const bool right = phase == LOOK_UP_AND_RIGHT;
			if (animation != SWR_MIDDLE && animation != SWR_HIGH)
				break;
			SwrAnimationAndSpeed(robot, animation == SWR_MIDDLE ? (right ? SWR_MIDDLE_RIGHT : SWR_MIDDLE_LEFT) : (right ? SWR_HIGH_RIGHT : SWR_HIGH_LEFT), 0);
			robot->item_flags[0] = right ? LOOK_AT_RIGHT : LOOK_AT_LEFT;
			break;
		}
		case LOOK_AT_LEFT:
		case LOOK_AT_RIGHT: {
			if (animation == SWR_MIDDLE) {
				SwrAnimationAndSpeed(robot, SWR_DOWN_MIDDLE, 0);
			} else if (animation == SWR_HIGH) {
				SwrAnimationAndSpeed(robot, SWR_DOWN_HIGH, 0);
			} else if (animation == SWR_STAND) {
				if (phase == LOOK_AT_LEFT) {
					robot->item_flags[0] = LOOK_ENDED_LEFT_TRY_RIGHT;
				} else {
					robot->item_flags[0] = LOOK_DISABLED;
					SwrAnimationAndSpeed(robot, SWR_WALK, SWR_SPEED);
					leaves = true;
				}
			}
			break;
		}
		case LOOK_ENDED_LEFT_TRY_RIGHT: {
			if (robot->current_anim_state != SWR_STATE_STAND)
				return;
			robot->item_flags[0] = LOOK_DISABLED;
			if (!SwrBeginLook(robot, true)) {
				SwrAnimationAndSpeed(robot, SWR_WALK, SWR_SPEED);
				leaves = true;
			}
			break;
		}
	}
	if (leaves) {
		robot->item_flags[1] = robot->item_flags[2];
		robot->item_flags[2] = 0;
	}
}

// FindHeadFacing: the head turns by a quarter in twenty frames, rests for twenty, and turns back.
static int16_t SwrHeadFacing(const ITEM_INFO *robot) {
	int32_t turn;
	switch (SwrAnimation(robot)) {
		case SWR_LOW_LEFT: case SWR_HIGH_LEFT: case SWR_MIDDLE_LEFT: turn = -0x4000; break;
		case SWR_LOW_RIGHT: case SWR_HIGH_RIGHT: case SWR_MIDDLE_RIGHT: turn = 0x4000; break;
		default: return robot->pos.y_rot;
	}
	int32_t frame = robot->frame_number - anims[robot->anim_number].frame_base;
	if (frame >= 21)
		frame = frame < 41 ? 20 : frame < 61 ? 61 - frame : 0;
	return (int16_t)(robot->pos.y_rot + frame * turn / 20);
}

// CheckDirection(robot, head, Lara, target, 0x2000, 0x2000): within 45 degrees to each side of where it looks, up and down as well,
// within ten squares, and nothing in between. [port] The SDK's angle up and down was right only towards -x and -z; the other way
// anything steeper than 22.5 degrees counted as unseen (TRNG's own slip, corrected in NGItemCanSeeLara, log 1207).
static bool SwrSees(ITEM_INFO *robot, int32_t head, int32_t target) {
	const int32_t dx = lara_item->pos.x_pos - robot->pos.x_pos, dz = lara_item->pos.z_pos - robot->pos.z_pos;
	const int32_t dy = lara_item->pos.y_pos + target - robot->pos.y_pos - head;
	const int16_t bearing = (int16_t)(mGetAngle(robot->pos.x_pos, robot->pos.z_pos, lara_item->pos.x_pos, lara_item->pos.z_pos) + 0x4000);
	if (abs((int16_t)(bearing - robot->pos.y_rot)) > 0x2000)
		return false;
	const int32_t across = abs(dx) > abs(dz) ? abs(dx) : abs(dz);
	if (abs((int16_t)(phd_atan(across, dy) - robot->pos.x_rot)) > (across < 2048 ? 0x4000 : 0x2000))
		return false;
	if (sqrt((double)dx * dx + (double)dz * dz) >= 10240.5)
		return false;

	GAME_VECTOR from, to;
	from.x = robot->pos.x_pos;
	from.y = robot->pos.y_pos + head;
	from.z = robot->pos.z_pos;
	from.room_number = robot->room_number;
	to.x = lara_item->pos.x_pos;
	to.y = lara_item->pos.y_pos + target;
	to.z = lara_item->pos.z_pos;
	to.room_number = lara_item->room_number;
	if (!LOS(&from, &to))
		return false;
	PHD_VECTOR hit_at;
	MESH_INFO *hit_static = nullptr;
	object_on_los_viewer = robot;
	const int32_t hit = ObjectOnLOS2(&from, &to, &hit_at, &hit_static);
	object_on_los_viewer = nullptr;
	return hit == 999 || hit == lara.item_number;
}

// ShootLightning: PARAM_LIGHTNING and ColorRGB records made for the moment, and flipeffect 359 for ten frames.
static void SwrShoot(ITEM_INFO *robot, bool kill) {
	if (lara_item->hit_points <= 0)
		return;
	NG_LIGHTNING bolt;
	bolt.flags = LGTN_PLAY_SOUND | LGTN_ADD_GLOVE_LIGHT;
	bolt.intensity = 32;
	bolt.sound = SFX_ELEC_ONE_SHOT;
	bolt.size = 16;
	bolt.particle_durate = 24;
	bolt.alfa = 1;
	bolt.beta = 5;
	bolt.interval = 1;
	if (kill) {
		bolt.color = 0x800000;
		bolt.flags |= LGTN_FIRE_LARA | LGTN_LARA_SCREAM;
	} else {
		bolt.color = 0x000080;
		lara_item->hit_points -= get_game_mod_enemy_damage(ROBOT_STAR_WARS, 2, 100);
		lara_item->hit_status = 1;
	}
	SwrLog("item %d shoots (%s), Lara %d", (int32_t)(robot - items), kill ? "kill" : "hurt", (int32_t)lara_item->hit_points);
	NGStartLightningBetween(bolt, robot, lara_item, 10);
	NGDisableSaving(11);
}

// While the items' loop runs KillItem only notes it down (KillMoveItems).
bool SwrIsKilled(const ITEM_INFO *item) {
	for (int32_t i = 0; i < ItemNewRoomNo; i++) {
		if ((uint16_t)ItemNewRooms[i][0] == (0x8000 | (uint16_t)(item - items)))
			return true;
	}
	return false;
}

// Did what the alarm set off take the robot out of the level?
static bool SwrIsGone(const ITEM_INFO *robot) {
	return !robot->active || SwrIsKilled(robot);
}

// RobotSW_DetectAndAttack, with the robot turned to where its head looks. False: it is gone.
static bool SwrLookForLara(ITEM_INFO *robot, const SWR_CUSTOMIZE *settings) {
	int32_t head, target = -730;
	switch (SwrAnimation(robot)) {
		case SWR_HIGH: case SWR_HIGH_LEFT: case SWR_HIGH_RIGHT: head = -1101; break;
		case SWR_MIDDLE: case SWR_MIDDLE_LEFT: case SWR_MIDDLE_RIGHT: head = -951; break;
		default: head = -725; break;
	}
	if (abs(lara_item->pos.x_pos - robot->pos.x_pos) <= 2048 && abs(lara_item->pos.z_pos - robot->pos.z_pos) <= 2048) {
		// near: at its own height, or at the end of her that is nearer to it
		const int32_t eye = robot->pos.y_pos + head, feet = lara_item->pos.y_pos, top = GetBestFrame(lara_item)[2];
		if (eye <= feet && eye >= feet + top)
			target = eye - feet;
		else
			target = abs(eye - feet - top) < abs(eye - feet) ? top : -256;
	}
	swr_saw = SwrSees(robot, head, target);
	if (!swr_saw)
		return true;
	if (settings->flags & SWR_SUPERVISORY) {
		if (settings->trigger_group >= 0)
			NGTriggerGroupFunction((uint32_t)settings->trigger_group, TRIGGER_GROUP_EXECUTION_MULTIPLE);
		return !SwrIsGone(robot);
	}
	if (robot->item_flags[3] == 0) {
		if (settings->flags & SWR_HURTING)
			SwrShoot(robot, false);
		if (settings->flags & SWR_KILLING)
			SwrShoot(robot, true);
		robot->item_flags[3] = 60;
	} else {
		lara_item->hit_status = 1;
		if ((settings->flags & SWR_HURTING) && lara_item->hit_points > 0 && robot->item_flags[3] > 50)
			SoundEffect(SFX_LARA_INJURY, &lara_item->pos, SFX_DEFAULT);
	}
	return true;
}

static bool SwrDetectAndAttack(ITEM_INFO *robot, const SWR_CUSTOMIZE *settings) {
	const int16_t facing = robot->pos.y_rot;
	robot->pos.y_rot = SwrHeadFacing(robot);   // for its TriggerGroup too, as in the original
	const bool there = SwrLookForLara(robot, settings);
	robot->pos.y_rot = facing;
	return there;
}

static void SwrControl(int16_t item_number) {
	ITEM_INFO *robot = &items[item_number];
	if (!TriggerActive(robot))
		return;
	if (robot->item_flags[3] != 0)
		robot->item_flags[3]--;
	const SWR_CUSTOMIZE *settings = SwrSettings(item_number);
	swr_saw = false;
	if (settings && (settings->flags & (SWR_SUPERVISORY | SWR_HURTING | SWR_KILLING))) {
		if (!(settings->flags & SWR_DISABLE_INSPECTION))
			SwrLookAround(robot);
		// [port] Its own alarm can take it away (a TriggerGroup that kills it): it must not go into a room's list again.
		if (!SwrDetectAndAttack(robot, settings))
			return;
	}
	if (SwrWaits(robot) || (robot->speed == 0 && SwrAnimation(robot) == SWR_WALK))   // or its very first step
		SwrFindAWay(item_number);
	else if (robot->speed > 0)
		SwrMoveAndSteer(item_number);
	if (robot->speed > 0 && (robot->current_anim_state == SWR_STATE_WALK || robot->current_anim_state == SWR_STATE_FEET))
		SwrTurnFeet(robot);
	SwrAnimate(item_number);
	if (SwrTrace())
		SwrLog("item %d pos=(%d,%d,%d) room=%d facing=%d head=%d anim=%d frame=%d state=%d speed=%d look=%d,%d,%d wait=%d sees=%d hp=%d", (int32_t)item_number, robot->pos.x_pos, robot->pos.y_pos,
		       robot->pos.z_pos, (int32_t)robot->room_number, (int32_t)robot->pos.y_rot, (int32_t)SwrHeadFacing(robot), SwrAnimation(robot), robot->frame_number - anims[robot->anim_number].frame_base,
		       (int32_t)robot->current_anim_state, (int32_t)robot->speed, (int32_t)robot->item_flags[0], (int32_t)robot->item_flags[1], (int32_t)robot->item_flags[2], (int32_t)robot->item_flags[3],
		       (int32_t)swr_saw, (int32_t)lara_item->hit_points);
}

static void SwrCollision(int16_t item_number, ITEM_INFO *l, COLL_INFO *coll) {
	ITEM_INFO *robot = &items[item_number];
	if (!SwrIsActive(robot) || abs(robot->pos.x_pos - l->pos.x_pos) > 1024 || abs(robot->pos.y_pos - l->pos.y_pos) > 1024 || abs(robot->pos.z_pos - l->pos.z_pos) > 1024)
		return;
	if (!TestBoundsCollide(robot, l, coll->radius) || !TestCollision(robot, l))
		return;
	const SWR_CUSTOMIZE *settings = SwrSettings(item_number);
	if (settings && (settings->flags & SWR_INJURING_ON_TOUCH)) {
		l->hit_points -= get_game_mod_enemy_damage(ROBOT_STAR_WARS, 1, 20);
		if (l->hit_points < 0)
			l->hit_points = 0;
		l->hit_status = 1;
	}
	ItemPushLara(robot, l, coll, 0, 1);
}

static void SwrInitialise(int16_t item_number) {
	ITEM_INFO *robot = &items[item_number];
	robot->current_anim_state = robot->goal_anim_state = SWR_STATE_WALK;
	robot->anim_number = objects[robot->object_number].anim_index;
	robot->frame_number = anims[robot->anim_number].frame_base;
	for (int16_t &flag : robot->item_flags)
		flag = 0;
	robot->gravity_status = robot->hit_status = robot->looked_at = robot->dynamic_light = robot->poisoned = 0;
	robot->ai_bits = 0;
	robot->really_active = 0;
	robot->collidable = 1;
	// Unseen until it is triggered. [port] One with all five buttons down in the editor walks from the start: the original forgot
	// that it is in the list of active objects already - it patrolled unseen, and a trigger put it there twice, a list that leads to
	// itself: the game stood still.
	robot->status = robot->active ? ITEM_ACTIVE : ITEM_INVISIBLE;
}

bool NGIsSwRobotPluginName(const char *plugin) {
	return plugin && strstr(plugin, "Plugin_SW_Robot") && NGLevelPluginIsLoaded(plugin);
}

bool NGSwRobotCustomize(int32_t level, int32_t category, const int16_t *words, int32_t count) {
	if (category == 2)   // CUST_SFX_DEMO: in this plugin's list of constants, read by the SDK's demo Plugin_trng only
		return true;
	if (category != 1)
		return false;
	if (level < 0 || level >= MAX_NG_LEVELS || count < 1)
		return true;
	// IGNORE as flags is every flag, as in the original
	swr_customize[level].push_back({words[0], count > 1 ? (uint32_t)(int32_t)words[1] : 0, (int16_t)(count > 3 ? words[3] : -1)});
	return true;
}

// The plugin's flag word 0x1368 leaves out "the slot is there" (0x01): that one stays.
void SwrSetupObject(OBJECT_INFO *obj) {
	obj->draw_routine = DrawAnimatingItem;
	obj->shadow_size = 256;
	obj->intelligent = obj->non_lot = obj->save_hitpoints = obj->semi_transparent = obj->save_mesh = false;
	obj->save_position = obj->save_flags = obj->save_anim = true;
	obj->water_creature = obj->using_drawanimating_item = obj->undead = true;
	obj->HitEffect = 0;
}

// cbInitObjects.
void NGSwRobotSetupObjects() {
	if (!NGLevelPluginIsLoaded("Plugin_SW_Robot") || !objects[ROBOT_STAR_WARS].loaded)
		return;
	OBJECT_INFO *obj = &objects[ROBOT_STAR_WARS];
	obj->initialise = SwrInitialise;
	obj->collision = SwrCollision;
	obj->control = SwrControl;
	SwrSetupObject(obj);
}

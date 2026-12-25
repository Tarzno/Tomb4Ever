#include "../../tomb4/pch.h"
#include "trng_mechwarrior.h"
#include "trng.h"
#include "trng_progressive_action.h"   // NGCircularOffset - the SDK's GetIncrements
#include "trng_script_parser.h"
#include "trng_test_position.h"
#include "../camera.h"
#include "../collide.h"
#include "../control.h"
#include "../draw.h"
#include "../items.h"
#include "../lara.h"
#include "../lara_states.h"
#include "../objects.h"
#include "../objects/vehicles/jeep.h"
#include "../sphere.h"
#include "../tomb4fx.h"
#include "../../specific/3dmath.h"
#include "../../specific/file.h"
#include "../../specific/input.h"

#include <cstdarg>

// ---------------------------------------------------------------------------
// Plugin_MechWarrior: "a vehicle where lara can get in to drive it", an object by Psiko, the code by Paolone, who calls it
// unfinished ("only basic skills"): it walks, turns, steps aside, climbs up and down two clicks, slides down slopes, falls. The
// arms' guns do not shoot, it sets off no triggers and it knows rooms only: it walks through creatures and objects.
//
// Transcribed from the plugin's own source (Plugin_MechWarrior.cpp, 2017-01-26). The two DLLs that come with it (43,520 bytes of
// 2016-12-13 in "Plugin Setup Files", 45,056 bytes of 2017-01-26 in "Release") have the machine's routines byte for byte alike,
// 0x10001000 - 0x10002dc0; only the SDK's part differs. No installed game ships it.
//
//   slot 500 MECH_WARRIOR, 501 MECH_WARRIOR_LARA: the same animations twice, the machine's and Lara's in it, frame for frame.
//   Which animation is which, and the states they lead to, is the code's own (the enums below); the model decides the rest - how
//   fast it goes, how it steps aside, where a two-click step ends (its ACMD_SETPOS).
//
//   ACTION in front of it: she gets in          UP / DOWN, with LEFT / RIGHT     ROLL: she gets out, where the floor ahead is level
//   LEFT / RIGHT alone: it turns on the spot    step left / right: it steps aside    ACTION + UP / DOWN: two clicks up / down (backwards)
//   WALK: nothing it could fall from            falling: over 120 it costs 100 health, over 200 it explodes; onto its side or its
//                                               back it always does
//
// An ERROR of the original is corrected, its DESIGN followed; each correction is marked [port].
// ---------------------------------------------------------------------------

enum MECH_ANIMATION {
	MECH_GET_IN = 0, MECH_GET_OUT = 1, MECH_IDLE = 2, MECH_RUN = 4, MECH_TO_REVERSE = 7, MECH_REVERSE = 8, MECH_FROM_REVERSE = 9, MECH_FROM_REVERSE2 = 10,
	MECH_TO_RIGHT = 11, MECH_RUN_RIGHT = 12, MECH_TO_LEFT = 16, MECH_RUN_LEFT = 17, MECH_CLIMB_UP = 21, MECH_CLIMB_DOWN = 22, MECH_TO_FALL = 23, MECH_FALL = 24, MECH_LAND = 25,
	MECH_PARKED = 30, MECH_SLIDE = 31, MECH_SLIDE2 = 34, MECH_TURN_LEFT = 38, MECH_TURN_RIGHT = 39, MECH_STEP_RIGHT = 44, MECH_STEP_LEFT = 45
};

enum MECH_STATE {
	MECH_STATE_PARKED = 2, MECH_STATE_RUN = 4, MECH_STATE_RUN_RIGHT = 5, MECH_STATE_IDLE = 6, MECH_STATE_RUN_LEFT = 7, MECH_STATE_CLIMB_UP = 8, MECH_STATE_REVERSE = 9, MECH_STATE_FALL = 10,
	MECH_STATE_SLIDE_RIGHT = 13, MECH_STATE_SLIDE_LEFT = 14, MECH_STATE_TURN_LEFT = 15, MECH_STATE_TURN_RIGHT = 16, MECH_STATE_STEP_RIGHT = 17, MECH_STATE_STEP_LEFT = 18
};

// What the room allows (Mech_CheckRoomCollisions).
enum MECH_ROOM {
	CRC_OK = 0x0001, CRC_TWO_CLICK_UPSTAIRS = 0x0002, CRC_TWO_CLICK_DOWNSTAIRS = 0x0004, CRC_SLIDE_AT_RIGHT = 0x0008, CRC_SLIDE_AT_LEFT = 0x0010, CRC_STEEP_GORGE = 0x0020, CRC_STOP = 0x0040,
	CRC_COLLIDE_LEFT = 0x0080, CRC_COLLIDE_MIDDLE = 0x0100, CRC_COLLIDE_RIGHT = 0x0200, CRC_FALLING_DOWN = 0x0400, CRC_FALLING_AT_RIGHT = 0x0800, CRC_FALLING_AT_LEFT = 0x1000, CRC_FALLING_STOP = 0x2000,
	CRC_FALLING_BACKWARD = 0x4000
};

enum MECH_CHECK { TCT_HORIZONTAL = 1, TCT_VERTICAL = 2, TCT_LATERAL = 3 };

static bool MechTrace() {
	return T4P_GETENV("T4P_DEBUG_MECHWARRIOR") != NULL;
}

static void MechLog(const char *format, ...) {
	if (!MechTrace())
		return;
	va_list args;
	va_start(args, format);
	fprintf(stderr, "MECH: gc=%u ", (uint32_t)GlobalCounter);
	vfprintf(stderr, format, args);
	fprintf(stderr, "\n");
	va_end(args);
}

// MechWarriorTestPosition (InitializeAll): Lara up to 200 beside the line ahead of the machine, 229 to 629 before it, within 100
// of its height, facing it within 22.5 degrees.
static NG_TEST_POSITION mech_test_position;

static void MechMakeTestPosition() {
	NG_TEST_POSITION *tp = &mech_test_position;
	tp->flags = TPOS_TURN_FACING_180;
	tp->moveable_slot = MECH_WARRIOR;
	tp->x_distance_min = -200;
	tp->x_distance_max = 200;
	tp->y_distance_min = -100;
	tp->y_distance_max = 100;
	tp->z_distance_min = 429 - 200;
	tp->z_distance_max = 429 + 200;
	tp->h_orient_diff_min = 0x7000;
	tp->h_orient_diff_max = (int16_t)0x9000;
	tp->v_orient_diff_min = tp->v_orient_diff_max = 0;
	tp->r_orient_diff_min = tp->r_orient_diff_max = 0;
}

// CheckFloor, what the machine asks of it.
struct MECH_FLOOR { int32_t floor, ceiling; int16_t room_number; };

static MECH_FLOOR MechCheckFloor(int32_t x, int32_t y, int32_t z, int16_t room_number) {
	MECH_FLOOR here = {0, 0, room_number};
	FLOOR_INFO *floor = GetFloor(x, y, z, &here.room_number);
	here.floor = GetHeight(floor, x, y, z);
	if (here.floor != NO_HEIGHT)
		here.ceiling = GetCeiling(floor, x, y, z);
	return here;
}

static int32_t MechAnimation(const ITEM_INFO *item) {
	return item->anim_number - objects[item->object_number].anim_index;
}

static bool MechHasAnimation(int32_t slot, int32_t animation) {
	const int32_t anim = objects[slot].anim_index + animation;
	return objects[slot].loaded && anim >= 0 && anim < num_anims;
}

// SRV_F_EseguiAnimNemico: an animation that runs goes on; the next state is left alone for -1.
static void MechForceAnimation(ITEM_INFO *item, int32_t animation, int32_t goal) {
	const int32_t anim = objects[item->object_number].anim_index + animation;
	if (item->anim_number == anim || !MechHasAnimation(item->object_number, animation))
		return;
	item->frame_number = anims[anim].frame_base;
	item->current_anim_state = anims[anim].current_anim_state;
	if (goal != -1)
		item->goal_anim_state = (int16_t)goal;
	item->anim_number = (int16_t)anim;
}

static void MechUpdateRoom(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];
	int16_t room_number = item->room_number;
	GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	if (room_number != item->room_number)
		ItemNewRoom(item_number, room_number);
}

// SetCamera: -1 leaves a value; the speed, and "no object looked at before", only where something changes (each frame starts with the
// chase camera's own values, so it always does).
static void MechCamera(int32_t distance, int32_t angle, int32_t elevation, int32_t speed) {
	bool changed = false;
	if (distance != -1 && camera.target_distance != distance) {
		camera.target_distance = distance;
		changed = true;
	}
	if (angle != -1 && camera.target_angle != (int16_t)angle) {
		camera.target_angle = (int16_t)angle;
		changed = true;
	}
	if (elevation != -1 && camera.target_elevation != (int16_t)elevation) {
		camera.target_elevation = (int16_t)elevation;
		changed = true;
	}
	if (changed) {
		camera.speed = (int16_t)speed;
		camera.last_item = nullptr;   // the exe's 0x7FE758
	}
}

// Mech_NormalizeCoordinate: Lara where the machine is, in the same animation of her own slot, at the same frame.
static void MechSeatLara(int16_t item_number) {
	const ITEM_INFO *mech = &items[item_number];
	ITEM_INFO *l = lara_item;
	const int32_t animation = MechAnimation(mech);
	const int32_t frame = mech->frame_number - anims[mech->anim_number].frame_base;

	l->pos = mech->pos;
	l->current_anim_state = mech->current_anim_state;
	l->goal_anim_state = mech->goal_anim_state;
	if (MechHasAnimation(MECH_WARRIOR_LARA, animation)) {
		l->anim_number = (int16_t)(objects[MECH_WARRIOR_LARA].anim_index + animation);
		l->frame_number = (int16_t)(anims[l->anim_number].frame_base + frame);
	}
	l->speed = mech->speed;
	l->fallspeed = mech->fallspeed;
	MechUpdateRoom(item_number);
	MechUpdateRoom(lara.item_number);
}

// SRV_F_ExplosionOnVehicle. [port] The service hands ExplodingDeath2 0xff as Lara's meshes: 8 of her 15 fly, the others are just
// gone. All of them, as with every other vehicle.
static void MechExplode(ITEM_INFO *mech) {
	MechLog("explodes at (%d,%d,%d) room %d", mech->pos.x_pos, mech->pos.y_pos, mech->pos.z_pos, (int32_t)mech->room_number);
	ExplodingDeath2(lara.item_number, -1, 256);
	lara_item->hit_points = 0;
	lara_item->flags |= IFL_INVISIBLE;
	JeepExplode(mech);
}

// Three points: ahead (or behind, for a distance below 0), below, or beside the machine, half_width to either side of the middle
// one. `points`: the floor of each, NO_HEIGHT in a wall. (What the original leaves in FLOOR for its caller is the last point's.)
struct MECH_POINTS { int32_t floor[3]; };

static int32_t MechCheckRoom(const ITEM_INFO *mech, int32_t distance, int32_t border, int32_t half_width, int32_t check, MECH_POINTS *points) {
	const int16_t *bounds = GetBestFrame((ITEM_INFO *)mech);
	// [port] Where its head is in the ceiling already (one animation's box is higher than that of the one it came in with) only a
	// lower ceiling stops it: every way was "stop", for good.
	const MECH_FLOOR own_place = MechCheckFloor(mech->pos.x_pos, mech->pos.y_pos - 256, mech->pos.z_pos, mech->room_number);
	const int32_t top = own_place.floor == NO_HEIGHT ? mech->pos.y_pos + bounds[2] : std::max(mech->pos.y_pos + bounds[2], own_place.ceiling);
	int16_t direction = mech->pos.y_rot;
	int32_t x = mech->pos.x_pos, z = mech->pos.z_pos, dx, dz;
	int32_t px[3], pz[3], y[3], ceiling[3];

	if (check == TCT_HORIZONTAL) {
		NGCircularOffset((uint16_t)direction, distance + border, &dx, &dz);
		x += dx;
		z += dz;
	} else if (check == TCT_LATERAL) {
		direction = (int16_t)(direction + (distance < 0 ? -0x4000 : 0x4000));
		NGCircularOffset((uint16_t)direction, abs(distance + border), &dx, &dz);
		x += dx;
		z += dz;
	}
	px[1] = x;
	pz[1] = z;
	NGCircularOffset((uint16_t)(direction - 0x4000), half_width, &dx, &dz);
	px[0] = x + dx;
	pz[0] = z + dz;
	NGCircularOffset((uint16_t)(direction + 0x4000), half_width, &dx, &dz);
	px[2] = x + dx;
	pz[2] = z + dz;

	const int32_t own = mech->pos.y_pos;
	int32_t side = CRC_COLLIDE_LEFT, stop = 0;
	for (int32_t i = 0; i < 3; i++) {
		const MECH_FLOOR here = MechCheckFloor(px[i], own - 256, pz[i], mech->room_number);
		if (!stop && (here.ceiling == NO_HEIGHT || top < here.ceiling || here.floor == NO_HEIGHT))
			stop = CRC_STOP | side;
		y[i] = here.floor;
		ceiling[i] = here.ceiling;
		side <<= 1;
	}
	if (check == TCT_VERTICAL && mech->fallspeed > 0) {
		// [port] In the air there is no "stop", the original's answer for a foot in a wall or under a ceiling lower than its head:
		// with that it neither touched the ground nor fell on by the rules - it went through the floor, without end, and took no
		// key. A foot in a wall has the ground of the middle, a middle in a wall is where it is.
		if (y[1] == NO_HEIGHT)
			y[1] = own;
		if (y[0] == NO_HEIGHT)
			y[0] = y[1];
		if (y[2] == NO_HEIGHT)
			y[2] = y[1];
		stop = 0;
	}
	for (int32_t i = 0; points && i < 3; i++)
		points->floor[i] = y[i];
	if (stop)
		return stop;

	if (check == TCT_LATERAL) {
		for (int32_t i = 0; i < 3; i++) {
			if (abs(own - y[i]) >= 128)
				return CRC_STOP;
		}
		return CRC_OK;
	}

	if (check == TCT_HORIZONTAL) {
		// [port] A step up, by itself or as a climb, only to where it can stand: the original asks for its height as it stands
		// now. Up there its head was in the ceiling, every way was "stop" and she could not get out either - for good.
		const bool stands = y[1] >= own || y[1] + bounds[2] >= ceiling[1];

		if (abs(own - y[0]) <= 400 && abs(own - y[1]) <= 400 && abs(own - y[2]) <= 400)
			return stands ? CRC_OK : CRC_STOP | CRC_COLLIDE_MIDDLE;

		int32_t flags = 0;
		side = CRC_COLLIDE_LEFT;
		for (int32_t i = 0; i < 3; i++) {
			if (own - 600 > y[i])
				flags |= CRC_STOP | side;
			side <<= 1;
		}
		if (flags)
			return flags;

		if (own + 600 <= y[0] && own + 600 <= y[1] && own + 600 <= y[2])
			return CRC_STEEP_GORGE;

		if (!stands)
			return CRC_STOP | CRC_COLLIDE_MIDDLE;
	}

	if (check == TCT_VERTICAL) {
		if (mech->fallspeed > 0) {
			int32_t flags = 0;
			if (own >= y[0])
				flags |= CRC_COLLIDE_LEFT;
			if (own >= y[1])
				flags |= CRC_COLLIDE_MIDDLE;
			if (own >= y[2])
				flags |= CRC_COLLIDE_RIGHT;
			if (!flags)
				return CRC_FALLING_DOWN;
			// It touches the ground; with one foot alone it tips over to the other side.
			if (flags == CRC_COLLIDE_LEFT)
				flags |= CRC_FALLING_AT_RIGHT;
			else if (flags == CRC_COLLIDE_RIGHT)
				flags |= CRC_FALLING_AT_LEFT;
			return flags | CRC_FALLING_STOP;
		}

		if (y[0] - own >= 400 && y[1] - own >= 400 && y[2] - own >= 400)
			return CRC_FALLING_DOWN;

		if (abs(y[0] - y[2]) > 300) {
			if (y[0] < y[2])
				return y[2] - own > 600 ? CRC_FALLING_AT_RIGHT : CRC_SLIDE_AT_RIGHT;
			return y[0] - own > 600 ? CRC_FALLING_AT_LEFT : CRC_SLIDE_AT_LEFT;
		}
	}

	if (abs(own + 512 - y[1]) < 200)
		return CRC_TWO_CLICK_DOWNSTAIRS;
	if (y[1] - own > 512)
		return CRC_STEEP_GORGE;

	if (check == TCT_HORIZONTAL) {
		if (abs(own - 512 - y[0]) <= 200 && abs(own - 512 - y[1]) <= 200 && abs(own - 512 - y[2]) <= 200)
			return CRC_TWO_CLICK_UPSTAIRS;
		if (abs(own + 512 - y[0]) <= 200 && abs(own + 512 - y[1]) <= 200 && abs(own + 512 - y[2]) <= 200)
			return CRC_TWO_CLICK_DOWNSTAIRS;
	}
	return CRC_OK;
}

// Mech_GetOut: it stands still, and 512 ahead of it there is dry floor of its own height and room above.
static bool MechCanGetOut(const ITEM_INFO *mech) {
	if (mech->speed != 0 || mech->fallspeed != 0 || MechAnimation(mech) != MECH_IDLE)
		return false;
	int32_t dx, dz;
	NGCircularOffset((uint16_t)mech->pos.y_rot, 512, &dx, &dz);
	const MECH_FLOOR here = MechCheckFloor(mech->pos.x_pos + dx, mech->pos.y_pos, mech->pos.z_pos + dz, mech->room_number);
	if (room[here.room_number].flags & ROOM_UNDERWATER || T4PlusIsRoomSwamp(&room[here.room_number]))
		return false;
	return here.floor == mech->pos.y_pos && here.ceiling <= mech->pos.y_pos - 1800;
}

// Mech_InputCommands.
static void MechKeys(ITEM_INFO *mech, int32_t keys) {
	if (mech->gravity_status)
		return;

	const int32_t animation = MechAnimation(mech);
	if (animation == MECH_CLIMB_UP || animation == MECH_CLIMB_DOWN)
		return;

	if (keys & IN_ROLL && MechCanGetOut(mech)) {
		MechLog("she gets out");
		MechForceAnimation(mech, MECH_GET_OUT, -1);
		mech->goal_anim_state = mech->current_anim_state;
		return;   // [port] another key held with ROLL left its state as the machine's next one, for the next ride
	}

	int16_t *goal = &mech->goal_anim_state;
	switch (animation) {
		case MECH_IDLE:
			if (keys & IN_FORWARD)
				*goal = MECH_STATE_RUN;
			// [port] The SDK's CMD_STEP_LEFT is WALK and step left in one (0x480): the keys for a step aside did nothing by
			// themselves, and a step begun with WALK + LEFT went on for as long as WALK alone was held.
			if (keys & IN_LSTEP)
				*goal = MECH_STATE_STEP_LEFT;
			if (keys & IN_RSTEP)
				*goal = MECH_STATE_STEP_RIGHT;
			if (keys & IN_LEFT)
				*goal = MECH_STATE_TURN_LEFT;
			if (keys & IN_RIGHT)
				*goal = MECH_STATE_TURN_RIGHT;
			if (keys & IN_BACK)
				*goal = MECH_STATE_REVERSE;
			break;

		case MECH_RUN:
			if (keys & IN_FORWARD) {
				if (keys & IN_LEFT)
					*goal = MECH_STATE_RUN_LEFT;
				if (keys & IN_RIGHT)
					*goal = MECH_STATE_RUN_RIGHT;
			} else {
				*goal = MECH_STATE_IDLE;
			}
			break;

		case MECH_REVERSE:
			if (!(keys & IN_BACK))
				*goal = MECH_STATE_IDLE;
			break;

		case MECH_RUN_RIGHT:
			if (!(keys & IN_FORWARD))
				*goal = MECH_STATE_IDLE;
			else if (!(keys & IN_RIGHT))
				*goal = MECH_STATE_RUN;
			break;

		case MECH_RUN_LEFT:
			if (!(keys & IN_FORWARD))
				*goal = MECH_STATE_IDLE;
			else if (!(keys & IN_LEFT))
				*goal = MECH_STATE_RUN;
			break;

		case MECH_TURN_LEFT:
			if (!(keys & IN_LEFT))
				*goal = MECH_STATE_IDLE;
			break;

		case MECH_TURN_RIGHT:
			if (!(keys & IN_RIGHT))
				*goal = MECH_STATE_IDLE;
			break;

		case MECH_STEP_RIGHT:
			if (!(keys & IN_RSTEP))
				*goal = MECH_STATE_IDLE;
			break;

		case MECH_STEP_LEFT:
			if (!(keys & IN_LSTEP))
				*goal = MECH_STATE_IDLE;
			break;
	}
}

// Mech_QuitDriving: Lara on her feet, 512 ahead.
static void MechQuitDriving() {
	lara.vehicle = NO_ITEM;
	lara.gun_status = LG_NO_ARMS;
	int32_t dx, dz;
	NGCircularOffset((uint16_t)lara_item->pos.y_rot, 512, &dx, &dz);
	lara_item->pos.x_pos += dx;
	lara_item->pos.z_pos += dz;
	MechUpdateRoom(lara.item_number);
	lara_item->anim_number = LARA_ANIM_BREATH;
	lara_item->frame_number = anims[LARA_ANIM_BREATH].frame_base;
	lara_item->current_anim_state = lara_item->goal_anim_state = AS_STOP;
	MechLog("she is out, at (%d,%d,%d)", lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos);
}

// Mech_UpdateAnimations; true: she has got out.
static bool MechAnimations(ITEM_INFO *mech, int32_t keys, int32_t ahead, int32_t below) {
	const int32_t animation = MechAnimation(mech);
	int16_t *goal = &mech->goal_anim_state;

	MechCamera(2200, -1, -7000, 1);

	switch (animation) {
		case MECH_GET_IN:
			MechCamera(-1, 0x8000, -1, 60);
			break;

		case MECH_GET_OUT:
			MechCamera(1500, 0x8000, 0, 1);
			break;

		case MECH_IDLE:
			if (ahead & CRC_TWO_CLICK_UPSTAIRS && keys & IN_FORWARD && keys & IN_ACTION)
				*goal = MECH_STATE_CLIMB_UP;
			if (ahead & CRC_TWO_CLICK_DOWNSTAIRS && keys & IN_BACK && keys & IN_ACTION)
				MechForceAnimation(mech, MECH_CLIMB_DOWN, MECH_STATE_REVERSE);
			break;

		case MECH_RUN:
			if (ahead & (CRC_STOP | CRC_TWO_CLICK_UPSTAIRS))
				*goal = MECH_STATE_IDLE;
			if (ahead & CRC_STEEP_GORGE)
				*goal = MECH_STATE_FALL;
			if (below & CRC_SLIDE_AT_RIGHT)
				*goal = MECH_STATE_SLIDE_RIGHT;
			if (below & CRC_SLIDE_AT_LEFT)
				*goal = MECH_STATE_SLIDE_LEFT;
			break;

		case MECH_TO_REVERSE:
		case MECH_REVERSE:
			if (ahead & (CRC_STOP | CRC_TWO_CLICK_UPSTAIRS))
				*goal = MECH_STATE_IDLE;
			MechCamera(2200, 0x8000, -7000, 1);
			break;

		case MECH_FROM_REVERSE:
		case MECH_FROM_REVERSE2:
			MechCamera(2200, 0x8000, -7000, 1);
			break;

		case MECH_TO_RIGHT:
			mech->pos.y_rot += 128;
			break;

		case MECH_TO_LEFT:
			mech->pos.y_rot -= 128;
			break;

		case MECH_RUN_RIGHT:
		case MECH_RUN_LEFT:
			if (ahead & (CRC_STOP | CRC_TWO_CLICK_UPSTAIRS))
				*goal = MECH_STATE_IDLE;
			mech->pos.y_rot += animation == MECH_RUN_RIGHT ? 300 : -300;
			break;

		case MECH_FALL:
			if (*goal != MECH_STATE_IDLE)
				mech->gravity_status = 1;
			break;

		case MECH_PARKED:
			MechQuitDriving();
			return true;

		case MECH_SLIDE:
		case MECH_SLIDE2:
			// [port] Only while the slope goes down to the side it slides to: at a cliff there it slid on into that, "a slope to the
			// other side", and stood on top of it a frame later.
			if (!(below & (mech->current_anim_state == MECH_STATE_SLIDE_RIGHT ? CRC_SLIDE_AT_RIGHT : mech->current_anim_state == MECH_STATE_SLIDE_LEFT ? CRC_SLIDE_AT_LEFT : CRC_SLIDE_AT_RIGHT | CRC_SLIDE_AT_LEFT)))
				*goal = MECH_STATE_IDLE;
			break;

		case MECH_TURN_LEFT:
			mech->pos.y_rot -= 128;
			break;

		case MECH_TURN_RIGHT:
			mech->pos.y_rot += 128;
			break;
	}

	// One side against a wall: it turns away from it.
	if (ahead & CRC_STOP && keys & IN_FORWARD) {
		const int32_t sides = ahead & (CRC_COLLIDE_LEFT | CRC_COLLIDE_RIGHT);
		if (sides == CRC_COLLIDE_LEFT)
			mech->pos.y_rot += 128;
		else if (sides == CRC_COLLIDE_RIGHT)
			mech->pos.y_rot -= 128;
	}
	return false;
}

// Mech_HandleFallingTurning.
static void MechTipOver(ITEM_INFO *mech, int32_t flags) {
	if (flags & CRC_FALLING_AT_RIGHT)
		mech->pos.z_rot = (int16_t)std::min(mech->pos.z_rot + 256, 0x4000);
	if (flags & CRC_FALLING_AT_LEFT)
		mech->pos.z_rot = (int16_t)std::max(mech->pos.z_rot - 256, -0x4000);
	if (flags & CRC_FALLING_BACKWARD)
		mech->pos.x_rot = (int16_t)std::min(mech->pos.x_rot + 512, 0x4000);
	mech->gravity_status = 1;
}

// Mech_VerticalAnalyse; true: it has exploded.
static bool MechVertical(ITEM_INFO *mech, int32_t ahead, int32_t *below) {
	const int32_t animation = MechAnimation(mech);
	int32_t mesh = 0;   // [port] on the first frame of a fall backwards; the original asks for whatever is in the variable (the animation's number)
	*below = CRC_OK;

	if (mech->pos.z_rot == 0 && mech->pos.x_rot == 0) {
		// Backwards over an edge, but for the step down: onto its back.
		if (ahead & (CRC_STEEP_GORGE | CRC_TWO_CLICK_DOWNSTAIRS) && mech->current_anim_state == MECH_STATE_REVERSE && animation != MECH_CLIMB_DOWN)
			ahead = CRC_FALLING_BACKWARD;
	}
	if (mech->pos.z_rot != 0) {
		ahead = mech->pos.z_rot > 0 ? CRC_FALLING_AT_RIGHT : CRC_FALLING_AT_LEFT;
		mesh = mech->pos.z_rot > 0 ? 21 : 18;   // an arm
	}
	if (mech->pos.x_rot != 0) {
		ahead = CRC_FALLING_BACKWARD;
		mesh = 15;                              // its back
	}

	if (ahead & (CRC_FALLING_AT_RIGHT | CRC_FALLING_AT_LEFT | CRC_FALLING_BACKWARD)) {
		PHD_VECTOR pos = {0, 0, 0};
		GetJointAbsPosition(mech, &pos, std::min(mesh, objects[mech->object_number].nmeshes - 1));   // [port] of the meshes it has
		if (pos.y >= MechCheckFloor(pos.x, pos.y, pos.z, mech->room_number).floor) {
			MechExplode(mech);
			return true;
		}
		MechTipOver(mech, ahead);
		return false;
	}

	MECH_POINTS feet = {};
	int32_t flags = MechCheckRoom(mech, 0, 0, 400, TCT_VERTICAL, &feet);
	if (ahead == CRC_STEEP_GORGE && flags & (CRC_FALLING_AT_LEFT | CRC_FALLING_AT_RIGHT))
		flags = CRC_STEEP_GORGE;
	*below = flags;

	if (flags & CRC_FALLING_STOP) {
		const int32_t speed = mech->fallspeed;
		// [port] On the ground it has touched. The original takes the last point it looked at, the right foot's: over an edge it
		// sank to the bottom beside it, and exploded there as it tipped over.
		mech->pos.y_pos = flags & CRC_COLLIDE_MIDDLE ? feet.floor[1] : !(flags & CRC_COLLIDE_RIGHT) ? feet.floor[0] : !(flags & CRC_COLLIDE_LEFT) ? feet.floor[2] : std::min(feet.floor[0], feet.floor[2]);
		mech->fallspeed = 0;
		mech->gravity_status = 0;
		MechLog("lands at speed %d, flags %#x, y %d", speed, flags, mech->pos.y_pos);

		if (speed > 200) {
			MechExplode(mech);
			return true;
		}
		if (speed > 120) {
			lara_item->hit_points -= 100;
			lara_item->hit_status = 1;
			// [port] If that kills her the original leaves it here, falling on the spot for as long as she lies dead in it.
		}
		if (flags & (CRC_FALLING_AT_RIGHT | CRC_FALLING_AT_LEFT)) {
			MechTipOver(mech, flags);
			return false;
		}
		// [port] And its next state is the landing's own - what the SDK says its call does for -1, and TRNG's does not: "fall" stayed
		// the next state, and with no key held the machine jumped, landed and jumped again, for ever.
		if (MechHasAnimation(MECH_WARRIOR, MECH_LAND))
			MechForceAnimation(mech, MECH_LAND, anims[objects[MECH_WARRIOR].anim_index + MECH_LAND].current_anim_state);
	}

	if (flags & (CRC_FALLING_AT_RIGHT | CRC_FALLING_AT_LEFT)) {
		MechTipOver(mech, flags);
		return false;
	}

	if (flags & CRC_FALLING_DOWN && !mech->gravity_status) {
		mech->gravity_status = 1;
		mech->goal_anim_state = MECH_STATE_FALL;
	}

	if (!mech->gravity_status && mech->goal_anim_state != MECH_STATE_FALL && animation != MECH_TO_FALL && animation != MECH_FALL) {
		const MECH_FLOOR here = MechCheckFloor(mech->pos.x_pos, mech->pos.y_pos, mech->pos.z_pos, mech->room_number);
		if (here.floor == NO_HEIGHT) {
			// [port] In a wall it stays at its height: the original put it at -32512, the top of the world, where every way is "stop".
		} else if (here.floor > mech->pos.y_pos + 600) {
			// [port] Over an edge in a turn, on its first steps or with one foot still on the ground it stood at the bottom at once,
			// however deep, and unhurt: only the run itself (animation 4) knows a fall ahead. It falls. Standing still with a foot
			// on the ground it stands.
			const auto off = [&](int32_t foot) { return foot == NO_HEIGHT || foot > mech->pos.y_pos + 600; };
			if (mech->speed && (off(feet.floor[0]) || off(feet.floor[2])))
				mech->goal_anim_state = MECH_STATE_FALL;
		} else {
			mech->pos.y_pos = here.floor;
			mech->floor = here.floor;
		}
	}
	return false;
}

static bool MechGoes(int32_t state) {
	return state == MECH_STATE_RUN || state == MECH_STATE_RUN_RIGHT || (state >= MECH_STATE_RUN_LEFT && state <= MECH_STATE_FALL) || (state >= MECH_STATE_SLIDE_RIGHT && state <= MECH_STATE_STEP_LEFT);
}

// Nobody drives it: it plays its animation. [port] One that Lara left on the way (the level changed and she came back, a trigger
// took her off) ran on for ever, through every wall, or fell without end: it stands still where it is.
static void MechAlone(ITEM_INFO *mech) {
	const int32_t animation = MechAnimation(mech);
	const bool own = animation == MECH_GET_IN || animation == MECH_GET_OUT || animation == MECH_PARKED;
	if (mech->gravity_status || mech->pos.x_rot || mech->pos.z_rot || (!own && (mech->speed || MechGoes(mech->current_anim_state)))) {
		MechForceAnimation(mech, own ? animation : MECH_IDLE, -1);
		const MECH_FLOOR here = MechCheckFloor(mech->pos.x_pos, mech->pos.y_pos, mech->pos.z_pos, mech->room_number);
		if (here.floor != NO_HEIGHT)
			mech->pos.y_pos = mech->floor = here.floor;
		mech->pos.x_rot = mech->pos.z_rot = 0;
		mech->speed = mech->fallspeed = 0;
		mech->gravity_status = 0;
		MechUpdateRoom((int16_t)(mech - items));
		MechLog("left alone in animation %d: it stands still", animation);
	}
	if (MechAnimation(mech) == MECH_IDLE)
		mech->goal_anim_state = MECH_STATE_IDLE;
	AnimateItem(mech);
}

static void MechTraceFrame(const ITEM_INFO *mech, int32_t keys, int32_t ahead, int32_t below) {
	if (!MechTrace())
		return;
	fprintf(stderr, "MECH: gc=%u pos=(%d,%d,%d) room=%d rot=(%d,%d,%d) anim=%d frame=%d state=%d goal=%d speed=%d fall=%d gravity=%d keys=%#x ahead=%#x below=%#x hp=%d lara=%d/%d cam=(%d,%d,%d)\n", (uint32_t)GlobalCounter,
	        mech->pos.x_pos, mech->pos.y_pos, mech->pos.z_pos, (int32_t)mech->room_number, (int32_t)mech->pos.x_rot, (int32_t)mech->pos.y_rot, (int32_t)mech->pos.z_rot, MechAnimation(mech),
	        mech->frame_number - anims[mech->anim_number].frame_base, (int32_t)mech->current_anim_state, (int32_t)mech->goal_anim_state, (int32_t)mech->speed, (int32_t)mech->fallspeed, (int32_t)mech->gravity_status,
	        (uint32_t)keys, (uint32_t)ahead, (uint32_t)below, (int32_t)lara_item->hit_points, (int32_t)lara_item->anim_number, (int32_t)lara_item->frame_number, (int32_t)camera.target_distance,
	        (int32_t)camera.target_angle, (int32_t)camera.target_elevation);
}

// ControlMech.
static void MechControl(int16_t item_number) {
	ITEM_INFO *mech = &items[item_number];

	if (lara.vehicle != item_number) {
		MechAlone(mech);
		return;
	}

	// [port] Dead in it, she drives no more.
	const int32_t keys = lara_item->hit_points > 0 ? input : 0;
	MechKeys(mech, keys);

	// The way it goes, or is about to go; where it stands still, the key.
	int32_t speed = mech->speed, check = TCT_HORIZONTAL, half_width = 600;
	if (speed == 0) {
		switch (mech->goal_anim_state) {
			case MECH_STATE_RUN:
				speed = 64;
				break;
			case MECH_STATE_REVERSE:
				speed = -64;
				break;
			case MECH_STATE_FALL:
				speed = 32;
				break;
			case MECH_STATE_STEP_RIGHT:
				speed = 8;
				check = TCT_LATERAL;
				half_width = 128;
				break;
			case MECH_STATE_STEP_LEFT:
				speed = -8;
				check = TCT_LATERAL;
				half_width = -128;
				break;
			default:
				if (keys & IN_FORWARD)
					speed = 64;
				if (keys & IN_BACK)
					speed = -64;
		}
	}
	int32_t ahead = CRC_OK;
	if (speed != 0) {
		const int32_t border = check == TCT_LATERAL ? (speed > 0 ? 512 : -512) : speed > 0 ? 256 : -200;
		ahead = MechCheckRoom(mech, speed, border, half_width, check, nullptr);
	}

	// WALK: any step that is not simply level is a wall. [port] Not in the air: it "stood" there, landing, until it touched ground.
	if (keys & IN_WALK && !(ahead & CRC_OK) && !mech->gravity_status) {
		ahead = CRC_STOP;
		mech->goal_anim_state = MECH_STATE_IDLE;
	}

	int32_t below;
	if (MechVertical(mech, ahead, &below))
		return;
	if (MechAnimations(mech, keys, ahead, below))
		return;

	MechSeatLara(item_number);

	const int32_t x = mech->pos.x_pos, z = mech->pos.z_pos, animation = MechAnimation(mech);
	AnimateItem(lara_item);
	AnimateItem(mech);

	// Against a wall it stays where it was; so it does while it climbs two clicks, but for the frame that ends the climb, whose
	// animation command puts it up there. [port] Nor does its middle go into a wall or onto a cliff - a corner between the three
	// points, a wall behind the two clicks it has climbed, the end of a slide: it was set on top of it, or of the world.
	const int32_t there = MechCheckFloor(mech->pos.x_pos, mech->pos.y_pos, mech->pos.z_pos, mech->room_number).floor;
	if (ahead & CRC_STOP || (ahead & CRC_TWO_CLICK_UPSTAIRS && (MechAnimation(mech) == MECH_CLIMB_UP || animation != MECH_CLIMB_UP)) || there == NO_HEIGHT || there < mech->pos.y_pos - 600) {
		mech->pos.x_pos = x;
		mech->pos.z_pos = z;
		if (mech->current_anim_state == MECH_STATE_SLIDE_RIGHT || mech->current_anim_state == MECH_STATE_SLIDE_LEFT)
			mech->goal_anim_state = MECH_STATE_IDLE;
	}
	MechSeatLara(item_number);
	MechTraceFrame(mech, keys, ahead, below);
}

// Mech_GetIn.
static void MechGetIn(int16_t item_number) {
	lara.vehicle = item_number;
	lara.gun_status = LG_HANDS_BUSY;
	MechForceAnimation(&items[item_number], MECH_GET_IN, 7);
	MechSeatLara(item_number);
	MechLog("she gets into item %d", (int32_t)item_number);
}

// CollisionMech.
static void MechCollision(int16_t item_number, ITEM_INFO *l, COLL_INFO *coll) {
	ITEM_INFO *mech = &items[item_number];

	if (lara.vehicle == item_number)
		return;
	if (abs(mech->pos.x_pos - l->pos.x_pos) > 1600 || abs(mech->pos.y_pos - l->pos.y_pos) > 1600 || abs(mech->pos.z_pos - l->pos.z_pos) > 1600)
		return;

	bool align = NGPluginAlignmentRuns(item_number);
	if (!align && input & IN_ACTION && l->current_anim_state == AS_STOP && l->anim_number == LARA_ANIM_BREATH && MechHasAnimation(MECH_WARRIOR_LARA, MECH_PARKED) && NGPluginLaraHandsFree() &&
	        NGTestLaraPosition(&mech_test_position, mech, l))
		align = true;
	if (align) {
		if (NGPluginAlignLara(&mech_test_position, item_number))
			MechGetIn(item_number);
		return;
	}

	if (TestBoundsCollide(mech, l, coll->radius) && TestCollision(mech, l))
		ItemPushLara(mech, l, coll, 0, 1);
}

// InitialiseMech: parked, open, and active from the start.
static void MechInitialise(int16_t item_number) {
	ITEM_INFO *mech = &items[item_number];
	if (MechHasAnimation(mech->object_number, MECH_PARKED)) {
		mech->anim_number = (int16_t)(objects[mech->object_number].anim_index + MECH_PARKED);
		mech->frame_number = anims[mech->anim_number].frame_base;
	}
	mech->current_anim_state = mech->goal_anim_state = MECH_STATE_PARKED;
	for (int16_t &flag : mech->item_flags)
		flag = 0;
	mech->status = ITEM_INACTIVE;
	mech->gravity_status = mech->hit_status = mech->looked_at = mech->dynamic_light = mech->poisoned = 0;
	mech->ai_bits = 0;
	mech->really_active = 0;
	mech->collidable = 1;
	// [port] One with all five buttons down in the editor is in the list already: the original forgets that and puts it there
	// twice, a list that leads to itself - the game stood still.
	if (!mech->active)
		AddActiveItem(item_number);
}

bool NGMechWarriorPresent() {
	return NGLevelPluginIsLoaded("Plugin_MechWarrior");
}

bool NGIsMechWarrior(const ITEM_INFO *item) {
	return item->object_number == MECH_WARRIOR && objects[MECH_WARRIOR].control == MechControl;
}

// cbInitObjects. The plugin's flag word 0x1378, which leaves out "the slot is there" (0x01): that one stays.
void NGMechWarriorSetupObjects() {
	if (!NGMechWarriorPresent() || !objects[MECH_WARRIOR].loaded)
		return;
	MechMakeTestPosition();
	OBJECT_INFO *obj = &objects[MECH_WARRIOR];
	obj->initialise = MechInitialise;
	obj->collision = MechCollision;
	obj->control = MechControl;
	obj->draw_routine = DrawAnimatingItem;
	obj->draw_routine_extra = nullptr;
	obj->floor = nullptr;
	obj->ceiling = nullptr;
	obj->intelligent = obj->non_lot = obj->semi_transparent = obj->save_mesh = false;
	obj->save_position = obj->save_hitpoints = obj->save_flags = obj->save_anim = true;
	obj->water_creature = obj->using_drawanimating_item = obj->undead = true;
	obj->HitEffect = 0;
	if (objects[MECH_WARRIOR_LARA].loaded) {
		obj = &objects[MECH_WARRIOR_LARA];
		obj->initialise = nullptr;
		obj->collision = nullptr;
		obj->control = nullptr;
		obj->draw_routine = nullptr;
		obj->draw_routine_extra = nullptr;
		obj->floor = nullptr;
		obj->ceiling = nullptr;
	} else {
		NGLog(NG_LOG_TYPE_ERROR, "Plugin_MechWarrior: the level has a machine (slot 500) but not Lara's animations for it (slot 501): she cannot get in");
	}
}

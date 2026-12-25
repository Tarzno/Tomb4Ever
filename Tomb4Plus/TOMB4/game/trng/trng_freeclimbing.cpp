// Plugin_FreeClimbing by Krys (KrysB4k), whose source is published under the GNU
// General Public License version 3 at https://github.com/KrysB4k/Plugin_FreeClimbing.
// This port was transcribed from the plugin's DLL as the game ships it (see
// below); adapted for Tomb4Plus in 2026.

#include "../../tomb4/pch.h"

#include "trng_freeclimbing.h"
#include "trng.h"
#include "trng_assign_slot.h"
#include "trng_script_parser.h"
#include "trng_flipeffect.h"
#include "trng_cinv_savedata.h"   // NGTrngPluginNumber, the 0x8046 token helpers (log 1125)
#include "../objects.h"
#include "../control.h"
#include "../collide.h"
#include "../items.h"
#include "../lara.h"
#include "../lara_states.h"
#include "../camera.h"
#include "../../specific/input.h"
#include "../../specific/file.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

// Plugin_Freeclimbing_Krystian, transcribed from the DLL (39424 bytes; no
// source and no .trg ship with it). It is the ancestor of TombEngine's
// "overhang" climbing, and TombEngine's public lara_overhang.cpp gave the
// names used here - but that file has since changed (other tilt signs, blocks
// commented out, new ones added), so every test below is the DLL's.
//
// HOW THE PLUGIN HOOKS IN
//   CB_INIT_GAME (0x10003970) writes nine control and nine collision routines
//   into TRNG's 256-entry Lara state tables, entries 130..138, and five
//   CB_STATE_ID_LARA_CTRL callbacks with CBT_AFTER extend the stock states 10
//   (hang), 11 (reach), 56 (ladder idle), 61 (ladder down) and 75 (monkey
//   idle): each runs right after that state's CONTROL routine. The script's
//   `AssignSlot= <slot>, 1` names the slot whose 38 animations the plugin
//   plays (CB_INIT_LEVEL, 0x10003a30); without one every extension returns at
//   once. One byte of Local save data says which leg Lara had forward when she
//   left the climbing pose for the hanging one; it is saved in TRNG's chunk
//   0x8046 as the plugin writes it (log 1125, at the end of this file).
//
// THE GEOMETRY
//   A climbable ceiling is a monkey-swing sector whose ceiling rises four
//   clicks over the sector along one axis (FcSlopeData gives the tilt wanted
//   for Lara's quadrant), or a BRIDGE_TILT4 object placed as one. Lara hangs
//   with her back to the high side: "up" is her position MINUS the offset of
//   her quadrant, and she is kept 532 below the ceiling above her.
//
// ANIMATIONS (relative to the slot's first)
//   0/1 idle, left / right leg forward      2/3 one step up      4/5 one step down
//   6/7 let go                              8/9 idle -> hanging  10/11 hanging -> idle
//   12 the grab out of a jump, 13 hanging   14 let go (hanging)
//   15/17 shimmy left / right, 16/18 their stops
//   19 onto the ledge above                 21 ladder -> slope above it
//   22 slope -> ladder below it             23 ladder -> slope below it
//   24 slope -> ladder above it             26 flat monkey -> slope (concave)
//   27 slope -> flat monkey (concave)       29 flat monkey -> slope (convex)
//   31 slope -> flat monkey (convex)        32..37 one-frame exits, see fc_as_sclimbend
//
// States: 130 idle, 131 up, 132 down, 133 falling, 134 hanging, 135 shimmy,
// 136 "start" transitions, 137 "stop" transitions, 138 exit.
//
// Debug: T4P_DEBUG_FREECLIMB=1 traces every animation the plugin sets,
// T4P_DEBUG_FREECLIMB_GRAB=<GlobalCounter> performs the grab of the monkey
// extension at that frame without its tests (Lara must be under a ceiling).

#define FC_PLUGIN_NAME "Plugin_Freeclimbing_Krystian"
#define FC_HEIGHT_ADJUST 532
#define FC_FIRST_STATE 130
#define FC_NUM_STATES 9

typedef void (*FcStateRoutine)(ITEM_INFO* item, COLL_INFO* coll);

// MyData of the plugin: the slot (0x100092fb) and Save.Local (0x100092f1, two
// bytes: the leg, then a byte no code of the plugin uses but the save, the load
// and the clear at a level start - written 0, log 1125).
static int16_t fc_slot = -1;
static uint8_t fc_leg_left = 0;

static bool fc_installed = false;
static FcStateRoutine fc_stock_control[FC_NUM_STATES];
static FcStateRoutine fc_stock_collision[FC_NUM_STATES];

struct FcSlope {
	int8_t goal_lo = 0;        // the tilt GetCeiling calls yoff (slope along x)
	int8_t goal_hi = 0;        // the tilt GetCeiling calls xoff (slope along z)
	int16_t climb_orient = 0;  // the floordata CLIMB bit of this quadrant
	int16_t goal_orient = 0;
	int32_t off_x = 0;
	int32_t off_z = 0;
};

struct FcTilt {
	int8_t lo = 0;
	int8_t hi = 0;
};

static bool FcTrace() {
	return T4P_GETENV("T4P_DEBUG_FREECLIMB") != NULL;
}

// 0x10001910.
static FcSlope FcSlopeData(int16_t facing) {
	FcSlope s;

	switch ((uint16_t)(facing + 0x2000) >> 14) {
		case 0:
			s.climb_orient = 0x100;
			s.goal_orient = 0;
			s.goal_hi = 4;
			s.off_z = 256;
			break;

		case 1:
			s.climb_orient = 0x200;
			s.goal_orient = 0x4000;
			s.goal_lo = -4;
			s.off_x = 256;
			break;

		case 2:
			s.climb_orient = 0x400;
			s.goal_orient = -0x8000;
			s.goal_hi = -4;
			s.off_z = -256;
			break;

		default:
			s.climb_orient = 0x800;
			s.goal_orient = -0x4000;
			s.goal_lo = 4;
			s.off_x = -256;
			break;
	}

	return s;
}

static bool FcTiltIsGoal(FcTilt tilt, const FcSlope& s) {
	return tilt.lo == s.goal_lo && tilt.hi == s.goal_hi;
}

static bool FcTiltIsFlat(FcTilt tilt) {
	return abs(tilt.lo) <= 2 && abs(tilt.hi) <= 2;
}

static FLOOR_INFO* FcRoomSector(uint8_t room_number, int32_t x, int32_t z) {
	ROOM_INFO* r = &room[room_number];
	return &r->floor[((x - r->x) >> 10) * r->x_size + ((z - r->z) >> 10)];
}

static FLOOR_INFO* FcLowestSector(FLOOR_INFO* floor, int32_t x, int32_t z) {
	while (floor->pit_room != 0xff) {
		if (CheckNoColFloorTriangle(floor, x, z) == 1) {
			break;
		}
		floor = FcRoomSector(floor->pit_room, x, z);
	}
	return floor;
}

// The plugin's own walk over a sector's floordata (three copies of it, one a
// routine). It knows the stock entry types only and reads a trigger's action
// list without TRNG's extra words - which is how the DLL reads it. A type it
// does not know never advances there (an endless loop); here it ends the walk.
enum FcWalk {
	FC_WALK_MONKEY,
	FC_WALK_CLIMB
};

static uint16_t FcWalkFloordata(FLOOR_INFO* floor, FcWalk what) {
	uint32_t index = floor->index;
	if (!index) {
		return 0;
	}

	const uint16_t* data = (const uint16_t*)floor_data;
	for (;;) {
		uint16_t word = data[index];
		uint32_t type = word & 0x1f;

		switch (type) {
			case 4: { // trigger: the setup word, then the action list
				index += 2;
				uint16_t action;
				do {
					action = data[index];
					uint32_t action_type = (action >> 10) & 0x1f;
					if (action_type == 1 || action_type == 12) {
						index++;
					}
					index++;
				} while (!(action & 0x8000));
				break;
			}

			case 5:
			case 20:
			case 21:
				index++;
				break;

			case 6:
				if (what == FC_WALK_CLIMB) {
					return word;
				}
				index++;
				break;

			case 19:
				if (what == FC_WALK_MONKEY) {
					return 1;
				}
				index++;
				break;

			default:
				if (type < 1 || type > 21) {
					return 0;
				}
				index += 2;
				break;
		}

		if (word & 0x8000) {
			return 0;
		}
	}
}

// 0x10001010.
static bool FcTestMonkey(FLOOR_INFO* floor, int32_t x, int32_t z) {
	if (!floor) {
		return false;
	}
	return FcWalkFloordata(FcLowestSector(floor, x, z), FC_WALK_MONKEY) != 0;
}

// 0x10001120: the sector's CLIMB entry as it stands in the floordata (the four
// direction bits are 0x100 north, 0x200 east, 0x400 south, 0x800 west).
static uint16_t FcClimbFlags(FLOOR_INFO* floor, int32_t x, int32_t z) {
	if (!floor) {
		return 0;
	}
	return FcWalkFloordata(FcLowestSector(floor, x, z), FC_WALK_CLIMB);
}

// 0x10001230: the two tilts GetCeiling works out for this point, without the
// height.
static FcTilt FcCeilingTilt(FLOOR_INFO* floor, int32_t x, int32_t z) {
	FcTilt tilt;
	if (!floor) {
		return tilt;
	}

	while (floor->sky_room != 0xff) {
		if (CheckNoColCeilingTriangle(floor, x, z) == 1) {
			break;
		}
		floor = FcRoomSector(floor->sky_room, x, z);
	}

	uint32_t index = floor->index;
	if (!index) {
		return tilt;
	}

	const uint16_t* data = (const uint16_t*)floor_data;
	for (;;) {
		uint16_t word = data[index];
		uint32_t type = word & 0x1f;

		switch (type) {
			case 3: {
				uint16_t roof = data[index + 1];
				tilt.lo = (int8_t)(roof & 0xff);
				tilt.hi = (int8_t)(roof >> 8);
				return tilt;
			}

			case 4: {
				index += 2;
				uint16_t action;
				do {
					action = data[index];
					uint32_t action_type = (action >> 10) & 0x1f;
					if (action_type == 1 || action_type == 12) {
						index++;
					}
					index++;
				} while (!(action & 0x8000));
				break;
			}

			case 5:
			case 6:
			case 19:
			case 20:
			case 21:
				index++;
				break;

			case 9:
			case 10:
			case 15:
			case 16:
			case 17:
			case 18: {
				uint16_t corners = data[index + 1];
				int32_t c0 = corners & 0xf;
				int32_t c1 = (corners >> 4) & 0xf;
				int32_t c2 = (corners >> 8) & 0xf;
				int32_t c3 = (corners >> 12) & 0xf;
				int32_t dx = x & 0x3ff;
				int32_t dz = z & 0x3ff;

				if (type == 9 || type == 15 || type == 16) {
					if (dx <= 0x400 - dz) {
						tilt.lo = (int8_t)(c2 - c3);
						tilt.hi = (int8_t)(c1 - c2);
					} else {
						tilt.lo = (int8_t)(c1 - c0);
						tilt.hi = (int8_t)(c0 - c3);
					}
				} else {
					if (dx <= dz) {
						tilt.lo = (int8_t)(c1 - c0);
						tilt.hi = (int8_t)(c1 - c2);
					} else {
						tilt.lo = (int8_t)(c2 - c3);
						tilt.hi = (int8_t)(c0 - c3);
					}
				}
				return tilt;
			}

			default:
				if (type < 1 || type > 21) {
					return tilt;
				}
				index += 2;
				break;
		}

		if (word & 0x8000) {
			return tilt;
		}
	}
}

static int32_t FcRelAnim() {
	if (fc_slot <= 0) {
		return -1;
	}
	return lara_item->anim_number - objects[fc_slot].anim_index;
}

static int32_t FcLaraFrame() {
	return lara_item->frame_number - anims[lara_item->anim_number].frame_base;
}

// 0x10001410.
static void FcSetAnimation(int32_t number) {
	if (fc_slot <= 0) {
		return;
	}

	int16_t anim = (int16_t)(objects[fc_slot].anim_index + number);
	if (FcTrace()) {
		fprintf(stderr, "FREECLIMB: gc=%u anim %d (rel %d) -> rel %d state %d  pos=(%d,%d,%d) yrot=%d\n",
		        (uint32_t)GlobalCounter, (int32_t)lara_item->anim_number, FcRelAnim(), number,
		        (int32_t)anims[anim].current_anim_state, lara_item->pos.x_pos, lara_item->pos.y_pos,
		        lara_item->pos.z_pos, (int32_t)lara_item->pos.y_rot);
		fflush(stderr);
	}

	lara_item->anim_number = anim;
	lara_item->frame_number = anims[anim].frame_base;
	lara_item->current_anim_state = anims[anim].current_anim_state;
	lara_item->goal_anim_state = anims[anim].current_anim_state;
	lara_item->pos.x_rot = 0;
}

// One of Lara's own animations (the exits and the ladder shimmy).
static void FcSetLaraAnimation(int16_t anim) {
	if (FcTrace()) {
		fprintf(stderr, "FREECLIMB: gc=%u anim %d (rel %d) -> Lara's anim %d\n", (uint32_t)GlobalCounter,
		        (int32_t)lara_item->anim_number, FcRelAnim(), (int32_t)anim);
		fflush(stderr);
	}

	lara_item->anim_number = anim;
	lara_item->frame_number = anims[anim].frame_base;
	lara_item->current_anim_state = anims[anim].current_anim_state;
	lara_item->goal_anim_state = anims[anim].current_anim_state;
}

// 0x100014b0.
static int32_t FcOrientDelta(int16_t orient1, int16_t orient2) {
	int32_t delta = orient1 - orient2;
	if (delta > 0x7fff) {
		delta -= 0x10000;
	}
	if (delta < -0x8000) {
		delta += 0x10000;
	}
	return (int16_t)delta;
}

// 0x100014e0: inside the strip [min, max] of the sector, measured from the
// edge Lara faces.
static bool FcInStrip(int32_t x, int32_t z, int16_t facing, int32_t min, int32_t max) {
	if (min > 0x3ff) {
		min = 0x3ff;
	}
	if (max > 0x3ff) {
		max = 0x3ff;
	}

	int32_t dx = x & 0x3ff;
	int32_t dz = z & 0x3ff;

	switch ((uint16_t)(facing + 0x2000) >> 14) {
		case 0:
			return dz >= 0x3ff - max && dz <= 0x3ff - min;
		case 1:
			return dx >= 0x3ff - max && dx <= 0x3ff - min;
		case 2:
			return dz >= min && dz <= max;
		default:
			return dx >= min && dx <= max;
	}
}

// 0x100015a0.
static void FcAlignToEdge(ITEM_INFO* item, uint16_t edge_dist) {
	if (edge_dist > 0x3ff) {
		edge_dist = 0x3ff;
	}

	item->pos.y_rot = (int16_t)((item->pos.y_rot + 0x2000) & 0xc000);

	switch (item->pos.y_rot) {
		case 0:
			item->pos.z_pos = (item->pos.z_pos & ~0x3ff) - edge_dist + 0x3ff;
			break;
		case 0x4000:
			item->pos.x_pos = (item->pos.x_pos & ~0x3ff) - edge_dist + 0x3ff;
			break;
		case -0x8000:
			item->pos.z_pos = (item->pos.z_pos & ~0x3ff) + edge_dist + 1;
			break;
		case -0x4000:
			item->pos.x_pos = (item->pos.x_pos & ~0x3ff) + edge_dist + 1;
			break;
	}
}

// 0x10001650: after a grab, onto the half-click grid of the hand holds; says
// which leg is forward there.
static void FcAlignToGrab(ITEM_INFO* item, uint8_t* leg_left) {
	item->pos.y_rot = (int16_t)((item->pos.y_rot + 0x2000) & 0xc000);

	switch (item->pos.y_rot) {
		case 0: {
			int32_t z = item->pos.z_pos;
			if (!(((z + 128) ^ z) & ~0x3ff)) {
				item->pos.z_pos = z + 128;
			}
			item->pos.z_pos = (item->pos.z_pos & ~0xff) + 155;
			*leg_left = ((item->pos.z_pos >> 8) & 1) ? 0 : 1;
			break;
		}

		case 0x4000: {
			int32_t x = item->pos.x_pos;
			if (!(((x + 128) ^ x) & ~0x3ff)) {
				item->pos.x_pos = x + 128;
			}
			item->pos.x_pos = (item->pos.x_pos & ~0xff) + 155;
			*leg_left = ((item->pos.x_pos >> 8) & 1) ? 0 : 1;
			break;
		}

		case -0x8000: {
			int32_t z = item->pos.z_pos;
			if (!(((z - 128) ^ z) & ~0x3ff)) {
				item->pos.z_pos = z - 128;
			}
			item->pos.z_pos = (item->pos.z_pos & ~0xff) + 101;
			*leg_left = (item->pos.z_pos >> 8) & 1;
			break;
		}

		case -0x4000: {
			int32_t x = item->pos.x_pos;
			if (!(((x - 128) ^ x) & ~0x3ff)) {
				item->pos.x_pos = x - 128;
			}
			item->pos.x_pos = (item->pos.x_pos & ~0xff) + 101;
			*leg_left = (item->pos.x_pos >> 8) & 1;
			break;
		}
	}
}

// 0x10001770: a bridge object of the given tilt grade standing in the sector of
// `pos`, turned so that it slopes Lara's way, whose underside is between min_y
// and max_y from pos[1]. With both limits 0 the height is not asked for.
// `height` is the caller's variable: a bridge routine writes it only when the
// point is under the bridge, and the test then uses whatever it held.
static int32_t FcFindBridge(int32_t tilt_grade, int16_t orient, const int32_t* pos, int32_t* height, int32_t min_y, int32_t max_y) {
	int16_t slot;

	switch (tilt_grade) {
		case 0:
			slot = BRIDGE_FLAT;
			break;
		case 1:
			slot = BRIDGE_TILT1;
			break;
		case 2:
			slot = BRIDGE_TILT2;
			break;
		case 3:
			slot = BRIDGE_TILT3;
			break;
		case 4:
			slot = BRIDGE_TILT4;
			break;
		default:
			slot = BRIDGE_CUSTOM;
			break;
	}

	int32_t x_min = pos[0] & ~0x3ff;
	int32_t z_min = pos[2] & ~0x3ff;

	for (int32_t i = 0; i < level_items; i++) {
		ITEM_INFO* bridge = &items[i];
		if (bridge->object_number != slot) {
			continue;
		}

		uint16_t delta = (uint16_t)(bridge->pos.y_rot - orient);
		if (delta != 0x4000 && slot != BRIDGE_FLAT) {
			if (slot != BRIDGE_TILT1 && slot != BRIDGE_TILT2) {
				continue;
			}
			if (abs((int32_t)(int16_t)delta) != 0x4000) {
				continue;
			}
		}

		if (bridge->pos.x_pos < x_min || bridge->pos.x_pos > x_min + 0x3ff ||
		        bridge->pos.z_pos < z_min || bridge->pos.z_pos > z_min + 0x3ff) {
			continue;
		}

		if (!min_y && !max_y) {
			return i;
		}

		if (!objects[slot].ceiling) {
			continue;
		}

		objects[slot].ceiling(bridge, pos[0], pos[1], pos[2], height);
		int32_t dist = *height - pos[1];
		if (dist >= min_y && dist <= max_y) {
			return i;
		}
	}

	return -1;
}

// The pitch trembles by one unit a frame while Lara is on the slope.
static void FcTremble(ITEM_INFO* item, bool start_stop) {
	bool odd = (GlobalCounter & 1) != 0;
	if (start_stop) {
		odd = !odd;
	}

	if (odd) {
		item->pos.x_rot--;
	} else {
		item->pos.x_rot++;
	}
}

// --- states 130..138 --------------------------------------------------------

// 0x100019e0.
static void fc_col_slopeclimb(ITEM_INFO* item, COLL_INFO* coll) {
	(void)coll;

	int32_t x = item->pos.x_pos;
	int32_t y = item->pos.y_pos;
	int32_t z = item->pos.z_pos;
	FcSlope s = FcSlopeData(item->pos.y_rot);
	int32_t up[3] = { x - s.off_x, y - 256, z - s.off_z };
	int32_t down[3] = { x + s.off_x, y + 256, z + s.off_z };
	int32_t rel = FcRelAnim();
	int32_t height = s.climb_orient;
	int16_t room_number;

	if (rel == 21) {
		return;
	}

	room_number = item->room_number;
	FLOOR_INFO* floor_now = GetFloor(x, y, z, &room_number);
	int32_t ceil_now = GetCeiling(floor_now, x, y, z);
	item->pos.y_pos = ceil_now + FC_HEIGHT_ADJUST;

	if (!(input & IN_ACTION)) {
		FcSetAnimation(rel != 0 ? 7 : 6);
		return;
	}

	if (input & (IN_LEFT | IN_RIGHT)) {
		fc_leg_left = rel == 0;
		FcSetAnimation(rel != 0 ? 9 : 8);
		return;
	}

	if (input & IN_FORWARD) {
		room_number = item->room_number;
		FLOOR_INFO* floor_up = GetFloor(up[0], up[1], up[2], &room_number);

		// A ledge over the top of the slope.
		if (floor_up->sky_room != 0xff) {
			int16_t ledge_room = floor_up->sky_room;
			int32_t ledge_y = y - 768;
			FLOOR_INFO* ledge = GetFloor(x, ledge_y, z, &ledge_room);
			int32_t ledge_ceiling = GetCeiling(ledge, x, ledge_y, z);
			int32_t ledge_floor = GetHeight(ledge, x, ledge_y, z);

			if (ledge_floor - ledge_ceiling >= 768 && abs(item->pos.y_pos - ledge_floor - 688) < 64) {
				FcAlignToEdge(item, 868);
				FcSetAnimation(19);
				return;
			}
		}

		// A ladder going on up from the top of the slope.
		if ((s.climb_orient & FcClimbFlags(floor_up, up[0], up[2])) &&
		        FcInStrip(item->pos.x_pos, item->pos.z_pos, item->pos.y_rot, 768, 1024) &&
		        TestWall(item, 0, 0, -1024)) {
			if (GetCeiling(floor_up, up[0], up[1], up[2]) - item->pos.y_pos <= 1456) {
				FcAlignToEdge(item, 868);
				FcSetAnimation(24);
			}
		}

		if (!FcTestMonkey(floor_up, up[0], up[2])) {
			return;
		}

		int32_t y_diff = GetCeiling(floor_up, up[0], up[1], up[2]) - ceil_now;
		FcTilt tilt = FcCeilingTilt(floor_up, up[0], up[2]);

		// Flat monkey bars at the top.
		int32_t bridge = FcFindBridge(0, s.goal_orient, up, &height, -576, -320);
		if (bridge < 0) {
			bridge = FcFindBridge(1, s.goal_orient, up, &height, -576, -320);
		}

		if (y_diff >= -255 && y_diff <= -128 && (FcTiltIsFlat(tilt) || bridge >= 0)) {
			FcSetAnimation(27);
		}

		// The slope goes on.
		bridge = FcFindBridge(4, item->pos.y_rot, up, &height, -640, -384);
		if (y_diff < -320 || y_diff > -192) {
			return;
		}
		if (!FcTiltIsGoal(tilt, s) && bridge < 0) {
			return;
		}

		// One more sector on: no wall and no step down in the ceiling, or her
		// head would end up in it.
		room_number = item->room_number;
		int32_t wall_x = up[0] - s.off_x;
		int32_t wall_y = up[1] - 256;
		int32_t wall_z = up[2] - s.off_z;
		FLOOR_INFO* wall = GetFloor(wall_x, wall_y, wall_z, &room_number);
		int32_t wall_ceiling = GetCeiling(wall, wall_x, wall_y, wall_z);

		if (wall->floor == -127 || ceil_now - wall_ceiling <= 64) {
			return;
		}

		TranslateItem(item, 0, -256, -256);
		FcSetAnimation(rel != 0 ? 3 : 2);
		return;
	}

	if (input & IN_BACK) {
		room_number = item->room_number;
		FLOOR_INFO* floor_down = GetFloor(down[0], down[1], down[2], &room_number);

		// A ladder going down from the foot of the slope.
		if ((s.climb_orient & FcClimbFlags(floor_now, item->pos.x_pos, item->pos.z_pos)) &&
		        FcInStrip(item->pos.x_pos, item->pos.z_pos, item->pos.y_rot, 0, 256)) {
			FcAlignToEdge(item, 100);
			FcSetAnimation(22);
			return;
		}

		if (!FcTestMonkey(floor_down, down[0], down[2])) {
			return;
		}

		FcTilt tilt = FcCeilingTilt(floor_down, down[0], down[2]);
		int32_t bridge = FcFindBridge(4, s.goal_orient, down, &height, -640, -384);
		int32_t y_diff = GetCeiling(floor_down, down[0], down[1], down[2]) - ceil_now;

		if (y_diff >= 192 && y_diff <= 320 && (FcTiltIsGoal(tilt, s) || bridge >= 0)) {
			FcSetAnimation(rel != 0 ? 5 : 4);
			return;
		}

		// Flat monkey bars at the foot.
		bridge = FcFindBridge(0, s.goal_orient, down, &height, -768, -512);
		if (bridge < 0) {
			bridge = FcFindBridge(1, s.goal_orient, down, &height, -768, -512);
		}

		if ((abs(y_diff) < 256 && FcTiltIsFlat(tilt)) || bridge >= 0) {
			FcSetAnimation(31);
		}
	}
}

// 0x10001fb0.
static void fc_as_slopeclimb(ITEM_INFO* item, COLL_INFO* coll) {
	GetLaraCollisionInfo(item, coll);
	FcTremble(item, false);
	camera.flags = 1;

	if (camera.type == CHASE_CAMERA) {
		camera.target_elevation = -3072;
		camera.target_distance = 1792;
		camera.speed = 15;
	}
}

// 0x10002020.
static void fc_as_slopefall(ITEM_INFO* item, COLL_INFO* coll) {
	GetLaraCollisionInfo(item, coll);
	item->gravity_status = 1;
	FcTremble(item, false);
	camera.flags = 1;

	if (camera.type == CHASE_CAMERA) {
		camera.target_elevation = -3072;
		camera.target_distance = 1792;
		camera.speed = 15;
	}
}

// Shared by the hanging pose and the shimmy: is the sector half a click to the
// side a slope she can hang from?
static bool FcShimmyPossible(FLOOR_INFO* floor, const int32_t* shimmy, int32_t ceil_now, const FcSlope& s, int32_t* height) {
	if (!FcTestMonkey(floor, shimmy[0], shimmy[2])) {
		return false;
	}

	FcTilt tilt = FcCeilingTilt(floor, shimmy[0], shimmy[2]);
	int32_t y_diff = GetCeiling(floor, shimmy[0], shimmy[1], shimmy[2]) - ceil_now;
	int32_t bridge = FcFindBridge(4, s.goal_orient, shimmy, height, -640, -384);

	return (FcTiltIsGoal(tilt, s) && abs(y_diff) < 64) || bridge >= 0;
}

// 0x100020a0.
static void fc_col_slopehang(ITEM_INFO* item, COLL_INFO* coll) {
	(void)coll;

	int32_t x = item->pos.x_pos;
	int32_t y = item->pos.y_pos;
	int32_t z = item->pos.z_pos;
	FcSlope s = FcSlopeData(item->pos.y_rot);
	int32_t in = input;
	int32_t rel = FcRelAnim();
	int16_t room_number = item->room_number;

	FLOOR_INFO* floor_now = GetFloor(x, y, z, &room_number);
	int32_t ceil_now = GetCeiling(floor_now, x, y, z);
	item->pos.y_pos = ceil_now + FC_HEIGHT_ADJUST;

	if (!(in & IN_ACTION)) {
		FcSetAnimation(14);
		return;
	}

	if (rel == 12) {
		return;
	}

	if (in & (IN_FORWARD | IN_BACK)) {
		FcSetAnimation(fc_leg_left ? 10 : 11);
	}

	if (!(in & (IN_LEFT | IN_RIGHT))) {
		return;
	}

	int32_t shimmy[3] = { x, y, z };
	int32_t direction;
	if (in & IN_LEFT) {
		shimmy[0] = x - s.off_z / 2;
		shimmy[2] = z + s.off_x / 2;
		direction = -0x4000;
	} else {
		shimmy[0] = x + s.off_z / 2;
		shimmy[2] = z - s.off_x / 2;
		direction = 0x4000;
	}

	room_number = item->room_number;
	FLOOR_INFO* floor = GetFloor(shimmy[0], y, shimmy[2], &room_number);
	int32_t height = in & 0xffff;

	if (FcShimmyPossible(floor, shimmy, ceil_now, s, &height)) {
		FcSetAnimation(direction >= 0 ? 17 : 15);
	}
}

// 0x100022c0.
static void fc_as_slopehang(ITEM_INFO* item, COLL_INFO* coll) {
	GetLaraCollisionInfo(item, coll);
	FcTremble(item, false);

	if (camera.type == CHASE_CAMERA) {
		camera.target_elevation = -1024;
		camera.target_distance = 1664;
		camera.speed = 15;
	}
}

// 0x10002330.
static void fc_col_slopeshimmy(ITEM_INFO* item, COLL_INFO* coll) {
	(void)coll;

	FcSlope s = FcSlopeData(item->pos.y_rot);
	int32_t rel = FcRelAnim();
	int16_t room_number = item->room_number;

	FLOOR_INFO* floor_now = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	int32_t ceil_now = GetCeiling(floor_now, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
	item->pos.y_pos = ceil_now + FC_HEIGHT_ADJUST;

	int32_t shimmy[3] = { item->pos.x_pos, item->pos.y_pos, item->pos.z_pos };
	if (rel == 15) {
		shimmy[0] -= s.off_z / 2;
		shimmy[2] += s.off_x / 2;
	} else {
		shimmy[0] += s.off_z / 2;
		shimmy[2] -= s.off_x / 2;
	}

	room_number = item->room_number;
	FLOOR_INFO* floor = GetFloor(shimmy[0], shimmy[1], shimmy[2], &room_number);
	int32_t height = 0;

	if (!FcShimmyPossible(floor, shimmy, ceil_now, s, &height)) {
		FcSetAnimation(rel != 15 ? 18 : 16);
	}
}

// 0x100024c0.
static void fc_as_slopeshimmy(ITEM_INFO* item, COLL_INFO* coll) {
	GetLaraCollisionInfo(item, coll);
	FcTremble(item, false);

	if (camera.type != CHASE_CAMERA) {
		return;
	}

	camera.target_elevation = -1024;
	camera.target_distance = 1664;
	camera.speed = 15;

	if (FcRelAnim() == 15) {
		lara.move_angle = item->pos.y_rot - 0x4000;
		camera.target_angle = -4096;
	} else {
		lara.move_angle = item->pos.y_rot + 0x4000;
		camera.target_angle = 4096;
	}
}

// Letting go half way through a step: Lara is put where the step has brought
// her and drops from there. As in the DLL this sits behind the camera test.
static void FcLetGoMidStep(ITEM_INFO* item, bool up) {
	if (input & IN_ACTION) {
		return;
	}

	int32_t frame = FcLaraFrame();
	int32_t length = anims[item->anim_number].frame_end - anims[item->anim_number].frame_base;
	if (!length) {
		return;
	}

	int32_t travelled = (frame << 8) / length;
	int32_t shift = up ? 256 - travelled : travelled;
	TranslateItem(item, 0, (int16_t)shift, (int16_t)shift);

	int32_t limit = up ? (2 * length) / 3 : length / 2;
	bool first_anim = FcRelAnim() == (up ? 2 : 4);
	if (first_anim) {
		FcSetAnimation(frame > limit ? 7 : 6);
	} else {
		FcSetAnimation(frame <= limit ? 7 : 6);
	}
}

// 0x10002590.
static void fc_as_slopeclimbup(ITEM_INFO* item, COLL_INFO* coll) {
	GetLaraCollisionInfo(item, coll);
	FcTremble(item, false);
	camera.flags = 1;

	if (camera.type != CHASE_CAMERA) {
		return;
	}

	camera.target_distance = 1792;
	camera.speed = 15;
	camera.target_elevation = 2048;
	FcLetGoMidStep(item, true);
}

// 0x100026f0.
static void fc_as_slopeclimbdown(ITEM_INFO* item, COLL_INFO* coll) {
	GetLaraCollisionInfo(item, coll);
	FcTremble(item, false);
	camera.flags = 1;

	if (camera.type != CHASE_CAMERA) {
		return;
	}

	camera.target_distance = 1664;
	camera.speed = 15;
	camera.target_elevation = -3072;
	FcLetGoMidStep(item, false);
}

static float FcAnimFraction(ITEM_INFO* item, double scale) {
	int32_t length = anims[item->anim_number].frame_end - anims[item->anim_number].frame_base;
	if (!length) {
		return 1.0f;
	}

	float fraction = (float)((double)FcLaraFrame() * scale / (double)length);
	return fraction > 1.0f ? 1.0f : fraction;
}

// 0x10002830: the camera swings round while Lara turns under the bars.
static void fc_as_sclimbstart(ITEM_INFO* item, COLL_INFO* coll) {
	GetLaraCollisionInfo(item, coll);

	if (FcRelAnim() == 29) {
		float fraction = FcAnimFraction(item, 1.5);
		camera.flags = 1;
		int16_t distance = TestWall(item, 0, 1536, 0) ? 1024 : 1664;

		if (item->frame_number < anims[item->anim_number].frame_end) {
			camera.target_distance = distance;
			camera.target_elevation = (int16_t)(int32_t)((double)fraction * 3072.0);
			camera.target_angle = (int16_t)(int32_t)((double)fraction * -32767.0);
		} else {
			camera.target_distance = distance;
			camera.target_elevation = 3072;
			camera.target_angle = 0;
		}
		camera.speed = 15;
	} else {
		camera.target_elevation = -2048;
		camera.target_distance = 1664;
		camera.speed = 15;
	}

	FcTremble(item, true);
}

// 0x10002a30.
static void fc_as_sclimbstop(ITEM_INFO* item, COLL_INFO* coll) {
	GetLaraCollisionInfo(item, coll);

	int32_t rel = FcRelAnim();
	if (rel == 31) {
		camera.flags = 1;
		camera.target_distance = 1664;
		camera.target_elevation = 2048;
		camera.speed = 15;
	} else if (rel == 27) {
		float fraction = FcAnimFraction(item, 1.25);
		camera.flags = 1;

		if (item->frame_number < anims[item->anim_number].frame_end) {
			camera.target_angle = (int16_t)(int32_t)((double)fraction * -16384.0);
			camera.target_distance = (int16_t)(1792 - (int16_t)(int32_t)((double)fraction * 512.0));
		} else {
			camera.target_angle = 0x4000;
			camera.target_distance = 1280;
		}
		camera.speed = 15;
	} else {
		camera.target_distance = 1664;
		camera.target_elevation = -2048;
		camera.speed = 15;
	}

	FcTremble(item, true);
}

// 0x10002c70: the one-frame exits hand over to one of Lara's own animations.
static void fc_as_sclimbend(ITEM_INFO* item, COLL_INFO* coll) {
	(void)coll;

	switch (FcRelAnim()) {
		case 32:
			FcSetLaraAnimation(236); // swinging forward on the bars
			break;
		case 33:
			FcSetLaraAnimation(234); // hanging from the bars
			break;
		case 34:
			FcSetLaraAnimation(164); // on the ladder
			break;
		case 35:
			FcSetLaraAnimation(102); // the end of the pull-up onto a ledge
			break;
		case 36:
			FcSetLaraAnimation(35);  // falling
			break;
		case 37:
			FcSetLaraAnimation(28);  // the jump up
			break;
	}

	item->pos.x_rot = 0;
}

// --- the extensions of stock states -----------------------------------------

// 0x10002e80, state 10 (hang): under a slope the ledge hang does not turn into
// ladder climbing; Up shimmies up the ladder instead.
static void FcSlopeHangExtra(ITEM_INFO* item) {
	FcSlope s = FcSlopeData(item->pos.y_rot);
	int32_t dx = item->pos.x_pos + s.off_x;
	int32_t dy = item->pos.y_pos + 256;
	int32_t dz = item->pos.z_pos + s.off_z;
	int16_t room_number = item->room_number;

	FLOOR_INFO* floor_down = GetFloor(dx, dy, dz, &room_number);
	int32_t ceil_dist = item->pos.y_pos - GetCeiling(floor_down, dx, dy, dz);

	if (item->goal_anim_state != AS_CLIMBSTNC) {
		return;
	}
	if (ceil_dist < 256 || ceil_dist > 511) {
		return;
	}

	FcTilt tilt = FcCeilingTilt(floor_down, dx, dz);
	if (tilt.lo / 3 != s.goal_lo / 3 && tilt.hi / 3 != s.goal_hi / 3) {
		return;
	}

	item->goal_anim_state = AS_HANG;
	if (input & IN_FORWARD) {
		FcSetLaraAnimation(187);
	}
}

// 0x10003000, state 11 (reach): a sloped monkey ceiling is grabbed only when
// Lara flies at it the right way round - otherwise Action is taken away for
// this frame, so the stock grab does not happen.
static void FcSlopeReachExtra(ITEM_INFO* item) {
	int32_t now[3] = { item->pos.x_pos, item->pos.y_pos, item->pos.z_pos };
	FcSlope s = FcSlopeData(item->pos.y_rot);
	int16_t room_number = item->room_number;

	FLOOR_INFO* floor_now = GetFloor(now[0], now[1], now[2], &room_number);
	int32_t ceil_dist = item->pos.y_pos - GetCeiling(floor_now, now[0], now[1], now[2]);

	if (!FcTestMonkey(floor_now, now[0], now[2]) || ceil_dist > 896) {
		return;
	}

	FcTilt tilt = FcCeilingTilt(floor_now, now[0], now[2]);
	int32_t height = ceil_dist;
	int32_t bridge = FcFindBridge(4, s.goal_orient, now, &height, -1024, -640);

	if (FcTiltIsFlat(tilt) && bridge < 0) {
		return;
	}

	if (FcTiltIsGoal(tilt, s) || bridge >= 0) {
		if (abs(FcOrientDelta(item->pos.y_rot, s.goal_orient)) < 0x1800) {
			return;
		}
	}

	input &= ~IN_ACTION;
}

// 0x10003140, state 56 (ladder idle): from a ladder onto the slope that starts
// above it, or onto the one that starts below.
static void FcSlopeClimbExtra(ITEM_INFO* item) {
	int32_t now[3] = { item->pos.x_pos, item->pos.y_pos, item->pos.z_pos };
	FcSlope s = FcSlopeData(item->pos.y_rot);
	int32_t down[3] = { now[0] + s.off_x, now[1] + 256, now[2] + s.off_z };
	int32_t in = input;
	int16_t room_number = item->room_number;

	FLOOR_INFO* floor_now = GetFloor(now[0], now[1], now[2], &room_number);

	if (item->anim_number != 164) {
		return;
	}

	if (in & IN_FORWARD) {
		int32_t ceiling = GetCeiling(floor_now, now[0], now[1], now[2]);
		int32_t ceil_dist = ceiling - item->pos.y_pos;

		if (FcTestMonkey(floor_now, now[0], now[2]) && ceil_dist >= -1024 && ceil_dist <= -768) {
			FcTilt tilt = FcCeilingTilt(floor_now, item->pos.x_pos, item->pos.z_pos);
			int16_t facing = (int16_t)((item->pos.y_rot + 0x2000) & 0xc000);
			int32_t height = ceil_dist;
			int32_t bridge = FcFindBridge(4, facing, now, &height, -1024, -768);

			if (FcTiltIsGoal(tilt, s) || bridge >= 0) {
				item->pos.y_pos = ceiling + 900;
				FcSetAnimation(21);
			}
		}
	}

	if (in & IN_BACK) {
		room_number = item->room_number;
		FLOOR_INFO* floor_down = GetFloor(down[0], down[1], down[2], &room_number);
		int32_t ceiling = GetCeiling(floor_down, down[0], down[1], down[2]);
		int32_t ceil_dist = ceiling - item->pos.y_pos;

		if (FcTestMonkey(floor_down, down[0], down[2]) && ceil_dist >= 0 && ceil_dist <= 256) {
			FcTilt tilt = FcCeilingTilt(floor_down, down[0], down[2]);
			int16_t facing = (int16_t)((item->pos.y_rot + 0x2000) & 0xc000);
			int32_t height = ceil_dist;
			int32_t bridge = FcFindBridge(4, facing, down, &height, -128, -64);

			if (FcTiltIsGoal(tilt, s) || bridge >= 0) {
				item->pos.y_pos = ceiling - 156;
				FcSetAnimation(23);
			}
		}
	}
}

// 0x10003380, state 61 (ladder down): stop at the height from which the slope
// below can be taken. The second frame number is read out of tomb4's own
// lara_col_climbdown (the byte at 0x42D24A, 29).
static void FcSlopeClimbDownExtra(ITEM_INFO* item) {
	FcSlope s = FcSlopeData(item->pos.y_rot);
	int32_t down[3] = { item->pos.x_pos + s.off_x, item->pos.y_pos + 256, item->pos.z_pos + s.off_z };

	if (item->anim_number != 168 || !(input & IN_BACK)) {
		return;
	}

	int16_t room_number = item->room_number;
	FLOOR_INFO* floor_down = GetFloor(down[0], down[1], down[2], &room_number);
	int32_t ceil_dist = GetCeiling(floor_down, down[0], down[1], down[2]) - item->pos.y_pos;

	if (!FcTestMonkey(floor_down, down[0], down[2])) {
		return;
	}

	FcTilt tilt = FcCeilingTilt(floor_down, down[0], down[2]);
	int32_t frame = FcLaraFrame();
	int32_t height = 0;

	if (!frame) {
		int32_t bridge = FcFindBridge(4, s.goal_orient, down, &height, -768, 1024);
		if (ceil_dist < 256 && (bridge >= 0 || FcTiltIsGoal(tilt, s))) {
			item->goal_anim_state = AS_CLIMBSTNC;
		}
	} else if (frame == 29) {
		int32_t bridge = FcFindBridge(4, s.goal_orient, down, &height, -512, 1280);
		if (ceil_dist < 512 && (bridge >= 0 || FcTiltIsGoal(tilt, s))) {
			item->pos.y_pos += 256;
			item->goal_anim_state = AS_CLIMBSTNC;
		}
	}
}

// The grab itself: onto the grid of the holds, up to the ceiling, the swing.
static void FcGrab(ITEM_INFO* item, FLOOR_INFO* floor_now) {
	FcAlignToGrab(item, &fc_leg_left);
	item->pos.y_pos = GetCeiling(floor_now, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos) + FC_HEIGHT_ADJUST;
	FcSetAnimation(12);
}

// 0x10003580, state 75 (monkey idle): the jump at a slope ends in the swing of
// the plugin, and from flat bars Up leads onto a slope that starts there.
static void FcSlopeMonkeyExtra(ITEM_INFO* item) {
	int32_t now[3] = { item->pos.x_pos, item->pos.y_pos, item->pos.z_pos };
	FcSlope s = FcSlopeData(item->pos.y_rot);
	int32_t down[3] = { now[0] + s.off_x, now[1] + 256, now[2] + s.off_z };
	int32_t in = input;
	int32_t height = 0;
	int16_t room_number = item->room_number;

	FLOOR_INFO* floor_now = GetFloor(now[0], now[1], now[2], &room_number);

	if (item->anim_number == 150 && !FcLaraFrame()) {
		int32_t ceil_dist = item->pos.y_pos - GetCeiling(floor_now, now[0], now[1], now[2]);

		if (FcTestMonkey(floor_now, now[0], now[2]) && ceil_dist <= 896) {
			FcTilt tilt = FcCeilingTilt(floor_now, now[0], now[2]);
			int16_t facing = (int16_t)((item->pos.y_rot + 0x2000) & 0xc000);
			int32_t bridge = FcFindBridge(4, facing, now, &height, -896, -640);

			if (FcTiltIsGoal(tilt, s) || bridge >= 0) {
				FcGrab(item, floor_now);
			}
		}
	}

	if (!(in & IN_FORWARD) || !FcTestMonkey(floor_now, now[0], now[2])) {
		return;
	}

	if (!((item->anim_number == 150 && FcLaraFrame() >= 54) || item->anim_number == 234)) {
		return;
	}

	if (abs(FcOrientDelta(s.goal_orient, item->pos.y_rot)) > 0x1400) {
		return;
	}

	if (!FcInStrip(item->pos.x_pos, item->pos.z_pos, item->pos.y_rot, 0, 128)) {
		return;
	}

	room_number = item->room_number;
	FLOOR_INFO* floor_down = GetFloor(down[0], down[1], down[2], &room_number);
	if (!FcTestMonkey(floor_down, down[0], down[2])) {
		return;
	}

	int32_t y_diff = GetCeiling(floor_down, down[0], now[1], down[2]) - GetCeiling(floor_now, now[0], now[1], now[2]);
	FcTilt tilt = FcCeilingTilt(floor_down, down[0], down[2]);

	// The slope goes down from the bars: Lara turns under them. The Up key is
	// then switched off for two seconds (TRNG's flipeffect 51).
	int32_t bridge = FcFindBridge(4, s.goal_orient, down, &height, -896, -640);
	if ((FcTiltIsGoal(tilt, s) && y_diff > 0 && y_diff < 256) || bridge >= 0) {
		FcAlignToEdge(item, 154);
		FcSetAnimation(26);
		NGPerformTRNGFlipEffect(51, 0x201, 0);
	}

	// The slope goes up from the bars.
	bridge = FcFindBridge(4, (int16_t)(s.goal_orient + 0x8000), down, &height, -1280, -1024);
	if ((tilt.lo == -s.goal_lo && tilt.hi == -s.goal_hi && y_diff > -256 && y_diff < 0) || bridge >= 0) {
		FcAlignToEdge(item, 154);
		FcSetAnimation(29);
	}
}

void NGFreeclimbAfterLaraControl(ITEM_INFO* item, COLL_INFO* coll) {
	(void)coll;

	if (fc_slot == -1) {
		return;
	}

	const char* grab = T4P_GETENV("T4P_DEBUG_FREECLIMB_GRAB");
	if (grab) {
		static uint32_t grab_done_at = 0xffffffff;
		uint32_t at = (uint32_t)atoi(grab);
		if ((uint32_t)GlobalCounter == at && grab_done_at != at) {
			grab_done_at = at;
			int16_t room_number = item->room_number;
			FcGrab(item, GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number));
			lara.gun_status = LG_HANDS_BUSY;
			item->gravity_status = 0;
			item->fallspeed = 0;
			item->speed = 0;
			return;
		}
	}

	switch (item->current_anim_state) {
		case AS_HANG:
			FcSlopeHangExtra(item);
			break;
		case AS_REACH:
			FcSlopeReachExtra(item);
			break;
		case AS_CLIMBSTNC:
			FcSlopeClimbExtra(item);
			break;
		case AS_CLIMBDOWN:
			FcSlopeClimbDownExtra(item);
			break;
		case AS_HANG2:
			FcSlopeMonkeyExtra(item);
			break;
	}
}

// --- set-up -------------------------------------------------------------------

static void FcInstallSlot(int32_t slot, int32_t plugin_id, int32_t obj_type) {
	(void)plugin_id;
	(void)obj_type;

	if (!fc_installed) {
		return;
	}

	fc_slot = (int16_t)slot;
	NGLog(NG_LOG_TYPE_PRINT, "Freeclimbing: slope climbing uses the %d animations from %d of slot %d",
	      38, (int32_t)objects[slot].anim_index, slot);
}

void NGFreeclimbRegisterAssignSlotHandler() {
	NGAssignSlotRegisterHandler("Freeclimbing", 1, FcInstallSlot);
}

void NGFreeclimbLevelSetup() {
	static const FcStateRoutine control[FC_NUM_STATES] = {
		fc_as_slopeclimb, fc_as_slopeclimbup, fc_as_slopeclimbdown, fc_as_slopefall, fc_as_slopehang,
		fc_as_slopeshimmy, fc_as_sclimbstart, fc_as_sclimbstop, fc_as_sclimbend
	};
	static const FcStateRoutine collision[FC_NUM_STATES] = {
		fc_col_slopeclimb, lara_default_col, lara_default_col, lara_default_col, fc_col_slopehang,
		fc_col_slopeshimmy, lara_default_col, lara_default_col, lara_default_col
	};

	fc_slot = -1;
	fc_leg_left = 0;   // cbInitLoadNewLevel (0x10003cf0) clears both bytes of Save.Local

	bool wanted = NGLevelPluginIsLoaded(FC_PLUGIN_NAME);
	if (wanted == fc_installed) {
		return;
	}

	for (int32_t i = 0; i < FC_NUM_STATES; i++) {
		if (wanted) {
			fc_stock_control[i] = lara_control_routines[FC_FIRST_STATE + i];
			fc_stock_collision[i] = lara_collision_routines[FC_FIRST_STATE + i];
			lara_control_routines[FC_FIRST_STATE + i] = control[i];
			lara_collision_routines[FC_FIRST_STATE + i] = collision[i];
		} else {
			lara_control_routines[FC_FIRST_STATE + i] = fc_stock_control[i];
			lara_collision_routines[FC_FIRST_STATE + i] = fc_stock_collision[i];
		}
	}

	fc_installed = wanted;
}

uint16_t NGFreeclimbGetSavedState() {
	return fc_leg_left ? 1 : 0;
}

void NGFreeclimbRestoreSavedState(uint16_t state) {
	fc_leg_left = (state & 1) ? 1 : 0;
}

// ---------------------------------------------------------------------------
// The plugin's chunk 0x8046 (log 1125), as its cbSaveMyData (0x10003a80) writes it - the SDK template's form with a
// two-byte LOCAL. The plugin registers its callbacks through the SDK's GetCallBack() kept as a function (a direct
// `call 0x10007590`, 0x10003e96..0x10003f5a): CB_SAVING_GAME 0x10003a80, CB_LOADING_GAME 0x10003bc0,
// CB_INIT_LOAD_NEW_LEVEL 0x10003cf0.
//   LOCAL   {3, 2, 1 word}  Save.Local (0x100092f1): the leg byte, then a byte nothing else uses
//   actions {3, 1, 0}       the template's progressive actions (count 0x100092f3, records 0x100092fd): no code of
//                           the plugin makes one - every reference is in the save, the load and the level start
//   GLOBAL  {2, 3}          Save.Global (0x100092f0) is ONE byte, and the SDK's AddNGToken (0x10007330) halves the
//                           size ("Size of structure for Tag=0x%X is not even" in its log): the token is empty and
//                           the byte is lost. Only the load reads it - the byte after the token - and nothing reads
//                           it after that
//   {0, 0}
// cbLoadMyData copies the LOCAL word back (0x10003bfa); cbInitLoadNewLevel clears both bytes and the actions at every
// level start and before a load. The second byte is written 0, as play leaves it: a save holding another value (only an
// edited one can) is named in a log line - the template bytes' rule (docs/deliberate-deviations.md); the original
// carries it on. The Windows saves of Cleopatra's Tomb at hand hold it as plugin 8 with 0 / 0. Until
// log 1125 the port kept the leg byte in its private chunk 0x8464, which older saves of ours still carry
// (trng_savegame.cpp reads it there when it is not 0).
#define FC_PLUGIN_DLL "Plugin_Freeclimbing_Krystian.dll"
#define FC_DLL_SIZE 39424

static int32_t fc_build_known = -1;

// The one build installed (Secrets of Cleopatra's Tomb: 39,424 bytes, md5 42826358). Another would be another
// program: its chunk is then neither written nor read, and a line says so.
static bool FcSaveDataBuildRead() {
	if (fc_build_known >= 0) {
		return fc_build_known > 0;
	}
	fc_build_known = 0;
	if (NGTrngPluginNumber(FC_PLUGIN_DLL) <= 0) {
		return false;
	}
	// cbSaveMyData's LOCAL token (0x10003ae4) and GLOBAL token (0x10003b74): `push <&count>; push <&buffer>;
	// push <data>; push <size>; push 10000h; push <tag>`.
	static const int16_t save_local[] = {0x8D, 0x45, 0xFC, 0x50, 0x68, 0xC0, 0xA2, 0x00, 0x10, 0x68, 0xF1, 0x92,
	                                     0x00, 0x10, 0x6A, 0x02, 0x68, 0x00, 0x00, 0x01, 0x00, 0x6A, 0x02};
	static const int16_t save_global[] = {0x8D, 0x55, 0xFC, 0x52, 0x68, 0xC0, 0xA2, 0x00, 0x10, 0x68, 0xF0, 0x92,
	                                      0x00, 0x10, 0x6A, 0x01, 0x68, 0x00, 0x00, 0x01, 0x00, 0x6A, 0x03};
	// cbLoadMyData's GLOBAL byte and LOCAL word (0x10003bed).
	static const int16_t load[] = {0x8B, 0x4D, 0xF0, 0x8A, 0x11, 0x88, 0x15, 0xF0, 0x92, 0x00, 0x10, 0xEB, 0x34, 0x8B,
	                               0x45, 0xF0, 0x66, 0x8B, 0x08, 0x66, 0x89, 0x0D, 0xF1, 0x92, 0x00, 0x10};
	// cbInitLoadNewLevel's clear of the two LOCAL bytes (0x10003cf2).
	static const int16_t clear[] = {0x6A, 0x02, 0x68, 0xF1, 0x92, 0x00, 0x10};
	std::vector<uint8_t> dll;
	if (NGPluginReadDll(FC_PLUGIN_DLL, dll) && dll.size() == FC_DLL_SIZE &&
	    NGPluginDllHas(dll, save_local, sizeof(save_local) / sizeof(save_local[0])) &&
	    NGPluginDllHas(dll, save_global, sizeof(save_global) / sizeof(save_global[0])) &&
	    NGPluginDllHas(dll, load, sizeof(load) / sizeof(load[0])) &&
	    NGPluginDllHas(dll, clear, sizeof(clear) / sizeof(clear[0]))) {
		fc_build_known = 1;
		NGLog(NG_LOG_TYPE_PRINT, "Freeclimbing: savegame data in TRNG's chunk 0x8046 as plugin %d (the leg byte)",
		      NGTrngPluginNumber(FC_PLUGIN_DLL));
	} else {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
		      "Freeclimbing: " FC_PLUGIN_DLL " is a build the port has not read (Cleopatra's Tomb's has %d bytes) - "
		      "its chunk 0x8046 is left out and a save's is stepped over", FC_DLL_SIZE);
	}
	return fc_build_known > 0;
}

static bool FcSaveDataDebug() {
	return T4P_GETENV("T4P_DEBUG_FREECLIMB_SAVEDATA") != NULL;
}

int32_t NGFreeclimbPluginNumber() {
	return NGTrngPluginNumber(FC_PLUGIN_DLL);
}

bool NGFreeclimbPluginDataWritable() {
	return ng_script_is_trng && FcSaveDataBuildRead();
}

int32_t NGFreeclimbPluginDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global) {
	if (!NGFreeclimbPluginDataWritable()) {
		return 0;
	}
	std::vector<uint16_t> w;
	w.push_back((uint16_t)NGFreeclimbPluginNumber());
	if (with_local) {
		w.push_back(3);   // LOCAL: the leg byte, the spare byte (0, above)
		w.push_back(2);
		w.push_back((uint16_t)fc_leg_left);
		w.push_back(3);   // the progressive actions: none
		w.push_back(1);
		w.push_back(0);
	}
	if (with_global) {
		w.push_back(2);   // GLOBAL: empty (above)
		w.push_back(3);
	}
	w.push_back(0);   // AddTokenFinalSequence
	w.push_back(0);
	if ((int32_t)w.size() > max_words) {
		return 0;
	}
	memcpy(out, w.data(), w.size() * sizeof(uint16_t));
	if (FcSaveDataDebug()) {
		fprintf(stderr, "FREECLIMB_SAVEDATA: written (%s%s):", with_local ? "LOCAL " : "", with_global ? "GLOBAL" : "");
		for (uint16_t one : w) {
			fprintf(stderr, " %04x", one);
		}
		fprintf(stderr, "\n");
		fflush(stderr);
	}
	return (int32_t)w.size();
}

bool NGReadFreeclimbPluginData(const uint16_t *words, int32_t count, bool hub_block) {
	if (!NGFreeclimbPluginDataWritable() || count < 1 || words[0] != (uint16_t)NGFreeclimbPluginNumber()) {
		return false;   // TRNG hands a chunk to a plugin by its number alone
	}
	std::vector<NGPluginTokenRef> toks;
	if (!NGPluginParseTokens(words, count, toks)) {
		return false;
	}
	const uint16_t *local = NULL;
	bool global = false;
	for (const NGPluginTokenRef &t : toks) {
		switch (t.tag) {
		case 2:
			if (t.bytes != 2) {
				return false;   // the plugin's LOCAL is one word
			}
			local = t.data;
			break;
		case 1:
			if (t.bytes != 2 || t.data[0] != 0) {
				return false;   // the plugin never makes a progressive action
			}
			break;
		case 3:
			if (t.bytes != 0) {
				return false;   // its AddNGToken leaves the one-byte GLOBAL out
			}
			global = true;
			break;
		default:
			return false;
		}
	}
	if (local) {
		fc_leg_left = (uint8_t)(local[0] & 0xff);   // stored as the plugin stores it; its tests are "== 0"
		if (local[0] >> 8) {
			NGLog(NG_LOG_TYPE_PRINT, "Freeclimbing: the save's second LOCAL byte is %u - no code of the plugin uses it; "
			      "written back as 0", (uint32_t)(local[0] >> 8));
		}
	}
	NGLog(NG_LOG_TYPE_PRINT, "Freeclimbing: its data read from chunk 0x8046%s, plugin %u (%s)", hub_block ? " (hub block)" : "",
	      (uint32_t)words[0], local ? (global ? "LOCAL and the empty GLOBAL" : "LOCAL") : (global ? "the empty GLOBAL" : "no token"));
	if (FcSaveDataDebug()) {
		fprintf(stderr, "FREECLIMB_SAVEDATA: read%s: %s leg %u spare %u\n", hub_block ? " from a hub block" : "",
		        local ? "LOCAL" : "no LOCAL", (uint32_t)fc_leg_left, local ? (uint32_t)(local[0] >> 8) : 0u);
		fflush(stderr);
	}
	return true;
}

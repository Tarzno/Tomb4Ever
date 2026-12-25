// Plugin_Cranes by Paolone, from his TRNG Plugin SDK
// (http://www.trlevelmanager.eu/plugin_sdk.htm). The SDK states no licence;
// Paolone published its plugin sources for others to build on (TRNG 1.3.0.0,
// 2017) and in March 2024 all the sources of his TRNG tools, asking others to
// carry them on (http://www.trlevelmanager.eu/trng_source.htm, "Do a good action:
// adopt an Engine!"). Adapted for Tomb4Plus in 2026 (logs 782, 894, 991, 992).

#include "../../tomb4/pch.h"

#include "trng_cranes.h"
#include "trng.h"
#include "trng_cinv_savedata.h"     // NGTrngPluginNumber, the chunk-0x8046 token helpers (log 1110)
#include "trng_assign_slot.h"
#include "trng_action.h"
#include "trng_globaltrigger.h"
#include "trng_progressive_action.h" // NGCircularOffset - the SDK's GetIncrements
#include "trng_script_parser.h"
#include "trng_test_position.h"
#include "../objects.h"
#include "../control.h"
#include "../collide.h"
#include "../sphere.h"
#include "../items.h"
#include "../effects.h"
#include "../effect2.h"
#include "../tomb4fx.h"
#include "../debris.h"
#include "../sound.h"
#include "../lara.h"
#include "../draw.h"
#include "../camera.h"
#include "../moveblok.h"
#include "../../specific/3dmath.h"
#include "../../specific/file.h"
#include "../../specific/input.h"
#include "../gameflow.h"

// Plugin_Cranes (logs 782, 894): object type 1, the SWINGING CRANE - a grab
// hanging 1200 units under the ceiling - and object type 2, its CONTROL PANEL.
//
// AUTOMATIC mode (OCB 1): the crane travels along the ceiling towards Lara,
// sixteen units a frame, choosing its direction in the middle of every sector,
// and when she stands under it, it drops on her; touching it costs 100 hit
// points a frame. Shadow of Darkness' level 2 crane (item 152, OCB 1037 =
// AUTOMATIC | SHADOW | PROP_SHADOW | a vertical limit of four sectors) is the
// one installed crane.
//
// MANUAL mode (OCB 2): Lara drives it from a control panel whose OCB is the
// crane's NGLE index. She steps up to the panel with ACTION, is aligned in
// front of it and plays animation 445; when that has ended she drives: the
// directions move the crane along the ceiling a sector at a time, ACTION with
// UP / DOWN raises and lowers it, JUMP drops it from the ceiling, DRAW opens
// the jaws, WALK closes them on an object (OCB 0x10, "hard grabbing"), ROLL
// ends the driving (animation 447). Lowered onto an object the crane grabs it
// (open jaws, the object near its pivot), stops on it, pushes or hurts a
// creature, kills one when it falls, shatters a SHATTER static when it falls;
// a grabbed object travels with it. With OCB 0x20 an object let go of more
// than 100 units above the floor falls (the "falling down item" action, which
// shakes the floor and kills a creature under it from 500 up). The start and
// the end of the driving are the plugin's GlobalTrigger events 300 / 301.
// Sounds: 306 jaws open, 309 moving, 312 turning, 314 floor, 283 an object
// set down, 151 the chain, 347 a static shattered.
//
// Transcribed from the plugin's own C source (Plugin_Cranes.cpp in the SDK,
// plugin_Cranes_VC2010_sources). That source is line for line the one the
// SDK's 2017-01-26 Release build was compiled from (its .cod listing embeds
// it), and every crane routine of that build is byte-identical, relocations
// aside, to the 2016-10-31 DLL Shadow of Darkness ships (log 894). The TRNG
// services it calls were read in Shadow of Darkness' Tomb_NextGeneration.dll
// (1.3.0.7; dispatcher 0x10030989, codes 0..62):
//   16 DetectedGlobalTriggerEvent 0x100cb839  -> NGDetectedGlobalTriggerEvent
//   21 VerificaTestPosition       0x10057b53  -> NGTestLaraPosition
//   23 IsCollisioneConItems       0x1004b58f  -> CraneIsCollidingWithSomeItem
//   25 EseguiAnimNemico           0x1005cbe5  -> CraneForceAnimation
//   38 AggiungiItemMosso          0x1004aa12  -> NGAddItemMoved
//   39 / 40 Start / EndMovePushable 0x10030677 / 0x1003073d -> NGPushableStartMove / EndMove
//
// The item's four spare words, as the plugin uses them:
//   item_flags[0]  the direction of travel (an angle)
//   item_flags[1]  the vertical speed: above 0 going down, below 0 going up
//   item_flags[2]  the grabbed item (manual mode), -1
//   item_flags[3]  manual-mode flags (CRANE_FLAG_*)

enum {
	CRANE_OCB_AUTOMATIC = 0x0001,
	CRANE_OCB_MANUAL = 0x0002,
	CRANE_OCB_SHADOW = 0x0004,
	CRANE_OCB_PROP_SHADOW = 0x0008,
	CRANE_OCB_HARD_GRABBING = 0x0010,
	CRANE_OCB_FALLING_DOWN_ITEM = 0x0020,
	CRANE_OCB_MASK_VERTICAL_LIMIT = 0x1F00,
};

// item_flags[3] of a manual crane (the source's Reserved_3A).
enum {
	CRANE_FLAG_MOVING_HORIZONTALLY = 0x0001,
	CRANE_FLAG_START_DRIVING = 0x0002,
	CRANE_FLAG_FALLING_DOWN = 0x0004,
	CRANE_FLAG_GRABBING_IN_PROGRESS = 0x0008,
	CRANE_FLAG_REQUIRES_SLIM_GRAB = 0x0010,
	CRANE_FLAG_ITEM_ON_FLOOR = 0x0020,
	CRANE_FLAG_REMOVED_NG_FROM_PUSH = 0x0040,
};

// What a crane makes of the object it runs into (ActionForObject).
enum {
	AFO_IGNORE = 0,
	AFO_GRAB_LARGE = 1,
	AFO_INJURY_CREATURE = 2,
	AFO_KILL_CREATURE = 3,
	AFO_STOP_ON_COLLISION = 4,
	AFO_SHATTER_OBJECT = 5,
	AFO_PUSH_AWAY_CREATURE = 6,
	AFO_GRAB_SLIM = 7,
};

// Flags of the falling-down-item action.
enum {
	FDI_EARTH_QUAKE = 0x0001,
	FDI_ENGAGE_ROLLINGBALL = 0x0002,
	FDI_EXPLODE_ITEM = 0x0004,
	FDI_KILL_ENEMY = 0x0008,
};

#define CRANE_GT_DRIVING_START 300
#define CRANE_GT_DRIVING_QUIT 301

#define CRANE_SFX_RELEASE_JAWS 306
#define CRANE_SFX_MOVING 309
#define CRANE_SFX_TOUCH_FLOOR 314
#define CRANE_SFX_BOX_HIT 283
#define CRANE_SFX_CHAIN 151
#define CRANE_SFX_BLADES_CLASH_LOUD 312
#define CRANE_SFX_SHATTER 0x15b
#define CRANE_HANG 1200

#define CRANE_LARA_ANIM_ENGAGE 445
#define CRANE_LARA_ANIM_QUIT 447

// TRNG's compass (ORIENT_ in the SDK): north is towards low X.
#define CRANE_NORTH ((int16_t)-16384)
#define CRANE_SOUTH ((int16_t)16384)
#define CRANE_EAST ((int16_t)0)
#define CRANE_WEST ((int16_t)-32768)

static bool CraneDebug() {
	return T4P_GETENV("T4P_DEBUG_CRANE") != NULL;
}

// The SDK's CheckFloor and the part of its FLOOR record the crane reads. Like
// the original it is ONE record that every call overwrites - the routines read
// what the LAST call left there, in the source's order.
static struct {
	int32_t floor_height;
	int32_t ceiling_height;
	int32_t water_height; // NO_HEIGHT = no water; 0 after a wall (a cleared record)
	int32_t radius;       // distance from the middle of the sector
	bool full_wall;
} crane_floor;

static void CraneCheckFloor(int32_t x, int32_t y, int32_t z, int16_t room_number) {
	crane_floor.floor_height = 0;
	crane_floor.ceiling_height = 0;
	crane_floor.water_height = 0;
	crane_floor.full_wall = false;

	// GetDistanceXZ to (origin + 511, origin + 511), rounded half up.
	const float dx = (float)x - (float)((x & ~0x3ff) + 511);
	const float dz = (float)z - (float)((z & ~0x3ff) + 511);
	crane_floor.radius = (int32_t)(sqrtf(dx * dx + dz * dz) + 0.5f);

	FLOOR_INFO* floor = GetFloor(x, y, z, &room_number);
	crane_floor.floor_height = GetHeight(floor, x, y, z);
	if (crane_floor.floor_height == NO_HEIGHT) {
		crane_floor.full_wall = true;
		return;
	}
	crane_floor.ceiling_height = GetCeiling(floor, x, y, z);
	crane_floor.water_height = GetWaterHeight(x, y, z, room_number);
}

// The SDK's UpdateItemRoom: the room the item's position lies in.
static void CraneUpdateItemRoom(int16_t item_number) {
	ITEM_INFO* item = &items[item_number];
	int16_t room_number = item->room_number;
	GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	if (room_number != item->room_number) {
		ItemNewRoom(item_number, room_number);
	}
}

// TRNG service 25, SRV_F_EseguiAnimNemico (0x1005cbe5): the slot's n-th
// animation from its first frame - unless the item already plays it, which
// leaves it alone. The goal state is set only when one is given.
static void CraneForceAnimation(ITEM_INFO* item, int32_t animation, int32_t next_state) {
	const int16_t anim = (int16_t)(objects[item->object_number].anim_index + animation);
	if (item->anim_number == anim) {
		return;
	}
	if (anim < 0 || anim >= num_anims) {
		return;
	}
	item->frame_number = anims[anim].frame_base;
	item->current_anim_state = anims[anim].current_anim_state;
	if (next_state != -1) {
		item->goal_anim_state = (int16_t)next_state;
	}
	item->anim_number = anim;
}

// The SDK's GetRelativeAnimation.
static int32_t CraneRelativeAnimation(ITEM_INFO* item) {
	return item->anim_number - objects[item->object_number].anim_index;
}

// The SDK's ForceAnimationForLara: Lara's n-th animation, unless she plays it
// already or the level has none of that number (its frame-size byte is 0).
static void CraneForceAnimationForLara(int32_t animation, int32_t next_state) {
	const int32_t anim = objects[LARA].anim_index + animation;
	if (lara_item->anim_number == anim) {
		return;
	}
	// The plugin reads the record without a bound; the port checks it.
	if (anim < 0 || anim >= num_anims || ((anims[anim].interpolation >> 8) & 0xff) == 0) {
		NGLog(NG_LOG_TYPE_ERROR, "Plugin_Cranes: missing animation number %d for Lara", animation);
		return;
	}
	lara_item->frame_number = anims[anim].frame_base;
	lara_item->current_anim_state = anims[anim].current_anim_state;
	lara_item->goal_anim_state = anims[anim].current_anim_state;
	if (next_state != -1) {
		lara_item->goal_anim_state = (int16_t)next_state;
	}
	lara_item->anim_number = (int16_t)anim;
}

static int32_t CraneVerticalLimit(uint16_t ocb) {
	uint16_t sectors = (ocb & CRANE_OCB_MASK_VERTICAL_LIMIT) >> 8;
	if (sectors == 0) {
		sectors = 5;
	}
	return (uint16_t)(sectors << 10);
}

// TRNG keeps VetRemapInverseObjects; the port looks the item up in the NGLE
// table (the first id naming it), -1 for an item the script cannot name.
static int32_t CraneNgleIndexOf(int16_t item_number) {
	for (int32_t i = 0; i < NG_SCRIPT_ID_TABLE_SIZE; i++) {
		if (ng_script_id_table[i].script_index == item_number) {
			return i;
		}
	}
	return -1;
}

static void CraneSoundAt(int32_t sfx, int32_t x, int32_t y, int32_t z) {
	PHD_3DPOS pos = {};
	pos.x_pos = x;
	pos.y_pos = y;
	pos.z_pos = z;
	SoundEffect(sfx, &pos, SFX_DEFAULT);
}

static bool CraneIsPushable(int32_t object_number) {
	return object_number >= PUSHABLE_OBJECT1 && object_number <= PUSHABLE_OBJECT5;
}

// The SDK's GetDistanceXZ (a float distance, rounded).
static int32_t CraneDistanceXZ(int32_t x1, int32_t z1, int32_t x2, int32_t z2) {
	const float dx = (float)x1 - (float)x2;
	const float dz = (float)z1 - (float)z2;
	return (int32_t)(sqrtf(dx * dx + dz * dz) + 0.5f);
}

// GetMaxDistance with heights (TRNG 0x100126a2): the largest of the three
// axis distances.
static uint32_t CraneMaxDistance(int32_t x1, int32_t y1, int32_t z1, int32_t x2, int32_t y2, int32_t z2) {
	uint32_t d = (uint32_t)abs(x1 - x2);
	const uint32_t dy = (uint32_t)abs(y1 - y2);
	const uint32_t dz = (uint32_t)abs(z1 - z2);
	if (dy > d) d = dy;
	if (dz > d) d = dz;
	return d;
}

// ---------------------------------------------------------------------------
// TRNG service 23, SRV_F_IsCollisioneConItems (0x1004b58f) - the SDK's
// IsCollidingWithSomeItem(). Put the item at (x, y, z) and find the first
// moveable or static it would collide with, in its room and the rooms its
// portals lead to (0x100bc765), moveables of a room before its statics.
// ---------------------------------------------------------------------------

// TRNG's CollisionLast (0x103df41c): what the last scan found.
static struct {
	int32_t item_index;
	int32_t static_index;
	int32_t static_room;
} crane_collide = { -1, -1, -1 };

// 0x100c1add: an axis-aligned box turned by a QUARTER turn; any other facing
// leaves it as it is.
static void CraneTurnBox(const int16_t* box, uint16_t orient, int16_t* out) {
	for (int32_t i = 0; i < 6; i++) {
		out[i] = box[i];
	}
	switch (orient) {
		case 0x4000:
			out[0] = box[4];
			out[1] = box[5];
			out[4] = (int16_t)-box[1];
			out[5] = (int16_t)-box[0];
			break;
		case 0x8000:
			out[0] = (int16_t)-box[1];
			out[1] = (int16_t)-box[0];
			out[4] = (int16_t)-box[5];
			out[5] = (int16_t)-box[4];
			break;
		case 0xC000:
			out[0] = (int16_t)-box[5];
			out[1] = (int16_t)-box[4];
			out[4] = box[0];
			out[5] = box[1];
			break;
		default:
			break;
	}
}

// TRNG's float-to-int (0x10038468): half away from zero.
static int32_t CraneRound(double f) {
	return (int32_t)(f > 0.0 ? f + 0.5 : f - 0.5);
}

// 0x10011305: a point turned about (cx, cz) - its distance kept, its direction
// (mGetAngle + a quarter, the SDK's GetDirection) turned by `orient`, the point
// put back with GetIncrements.
static void CraneTurnPoint(int32_t cx, int32_t cz, int32_t* px, int32_t* pz, int16_t orient) {
	if (orient == 0) {
		return;
	}
	const int32_t dx = cx - *px;
	const int32_t dz = cz - *pz;
	const float r = (float)sqrt((double)(dx * dx + dz * dz));
	const int32_t distance = CraneRound(r);
	const uint16_t angle = (uint16_t)(mGetAngle(cx, cz, *px, *pz) + 0x4000 + (uint16_t)orient);
	int32_t ix, iz;
	NGCircularOffset(angle, distance, &ix, &iz);
	*px = cx + ix;
	*pz = cz + iz;
}

// 0x10076bb9: (px, pz) inside the triangle (x0,z0) (x1,z1) (x2,z2), edges
// included, a degenerate triangle never.
static bool CranePointInTriangle(float px, float pz, const float* t) {
	const float a = (px - t[0]) * (t[5] - t[1]) - (pz - t[1]) * (t[4] - t[0]);
	const float b = (t[0] - px) * (t[3] - t[1]) - (t[1] - pz) * (t[2] - t[0]);
	const float d = (t[2] - t[0]) * (t[5] - t[1]) - (t[3] - t[1]) * (t[4] - t[0]);
	if (d == 0.0f) {
		return false;
	}
	const float u = a / d;
	const float v = b / d;
	if (u < 0.0f || v < 0.0f) {
		return false;
	}
	return u + v <= 1.0f;
}

// 0x1001147e: inside the quad c0 c1 c2 c3 (as two triangles c0 c1 c2, c1 c2 c3).
// The point arrives as an unsigned 32-bit number.
static bool CranePointInQuad(int32_t px, int32_t pz, const int32_t* corners) {
	const float fx = (float)(uint32_t)px;
	const float fz = (float)(uint32_t)pz;
	float t[6];
	for (int32_t i = 0; i < 6; i++) t[i] = (float)corners[i];
	if (CranePointInTriangle(fx, fz, t)) {
		return true;
	}
	for (int32_t i = 0; i < 6; i++) t[i] = (float)corners[i + 2];
	return CranePointInTriangle(fx, fz, t);
}

// TRNG's StrCustomItem: the other object as the collision test sees it.
struct CraneCustomBox {
	int32_t x, y, z;
	const int16_t* box; // min x, max x, min y, max y, min z, max z
	int16_t orient;
};

// TRNG service 22, SRV_F_CollideItemConCustom (0x10011568). The item's box is
// its animation frame's, turned by its facing (its four corners about its
// origin); the other box is turned by quarter turns only and widened by
// `tolerance` on x and z (the crane passes -128 or -64: narrower). Heights
// overlap plainly; then a corner of the item, its origin, the other's origin
// or a corner of the other's box inside the other shape.
static bool CraneCollideItemWithCustom(ITEM_INFO* item, const CraneCustomBox* other, int32_t tolerance) {
	const int16_t* frame = GetBestFrame(item);

	const int32_t item_min_y = item->pos.y_pos + frame[2];
	const int32_t item_max_y = item->pos.y_pos + frame[3];
	const int32_t other_min_y = other->y + other->box[2];
	const int32_t other_max_y = other->y + other->box[3];
	if (other_max_y < item_min_y) {
		return false;
	}
	if (other_min_y > item_max_y) {
		return false;
	}

	int16_t turned[6];
	CraneTurnBox(other->box, (uint16_t)other->orient, turned);
	const int32_t other_min_x = other->x + turned[0] - tolerance;
	const int32_t other_max_x = other->x + turned[1] + tolerance;
	const int32_t other_min_z = other->z + turned[4] - tolerance;
	const int32_t other_max_z = other->z + turned[5] + tolerance;

	const int32_t item_min_x = item->pos.x_pos + frame[0];
	const int32_t item_max_x = item->pos.x_pos + frame[1];
	const int32_t item_min_z = item->pos.z_pos + frame[4];
	const int32_t item_max_z = item->pos.z_pos + frame[5];

	// 0x100113d1: (min x, min z) (max x, min z) (min x, max z) (max x, max z).
	int32_t corners[8] = { item_min_x, item_min_z, item_max_x, item_min_z, item_min_x, item_max_z, item_max_x, item_max_z };
	for (int32_t i = 0; i < 4; i++) {
		CraneTurnPoint(item->pos.x_pos, item->pos.z_pos, &corners[i * 2], &corners[i * 2 + 1], item->pos.y_rot);
	}

	for (int32_t i = 0; i < 4; i++) {
		const int32_t cx = corners[i * 2], cz = corners[i * 2 + 1];
		if (cx >= other_min_x && cx <= other_max_x && cz >= other_min_z && cz <= other_max_z) {
			return true;
		}
	}
	if (item->pos.x_pos >= other_min_x && item->pos.x_pos <= other_max_x && item->pos.z_pos >= other_min_z &&
	        item->pos.z_pos <= other_max_z) {
		return true;
	}
	if (CranePointInQuad(other->x, other->z, corners)) return true;
	if (CranePointInQuad(other_min_x, other_min_z, corners)) return true;
	if (CranePointInQuad(other_min_x, other_max_z, corners)) return true;
	if (CranePointInQuad(other_max_x, other_min_z, corners)) return true;
	if (CranePointInQuad(other_max_x, other_max_z, corners)) return true;
	return false;
}

// `ignore_lara` is TRNG's TestIgnoraLara: Lara and the vehicle she rides are left out.
static bool CraneIsCollidingWithSomeItemEx(int16_t item_number, bool ignore_lara, int32_t x, int32_t y, int32_t z,
                                           int16_t room_number, uint32_t max_distance, int32_t min_larger_side,
                                           int32_t min_height, int32_t tolerance) {
	crane_collide.item_index = -1;
	crane_collide.static_index = -1;
	crane_collide.static_room = -1;

	if (item_number < 0 || item_number >= level_items || room_number < 0 || room_number >= number_rooms) {
		return false;
	}
	ITEM_INFO* item = &items[item_number];

	int16_t ignore[2];
	int32_t ignore_count = 0;
	if (ignore_lara) {
		ignore[ignore_count++] = lara.item_number;
		if (lara.vehicle != NO_ITEM) {
			ignore[ignore_count++] = lara.vehicle;
		}
	}

	const int32_t saved_x = item->pos.x_pos, saved_y = item->pos.y_pos, saved_z = item->pos.z_pos;
	item->pos.x_pos = x;
	item->pos.y_pos = y;
	item->pos.z_pos = z;

	// 0x100bc765: the room and every room a portal of it leads to, each once.
	int16_t rooms[64];
	int32_t room_count = 0;
	rooms[room_count++] = room_number;
	const int16_t* door = room[room_number].door;
	if (door) {
		const int32_t portals = door[0];
		for (int32_t i = 0; i < portals && room_count < 64; i++) {
			const int16_t adjoining = door[1 + i * 16];
			bool listed = false;
			for (int32_t k = 0; k < room_count; k++) {
				if (rooms[k] == adjoining) {
					listed = true;
					break;
				}
			}
			if (!listed && adjoining >= 0 && adjoining < number_rooms) {
				rooms[room_count++] = adjoining;
			}
		}
	}

	bool hit = false;
	for (int32_t r = 0; r < room_count && !hit; r++) {
		ROOM_INFO* rm = &room[rooms[r]];

		for (int16_t idx = rm->item_number; idx != NO_ITEM && !hit; idx = items[idx].next_item) {
			ITEM_INFO* other = &items[idx];
			bool skip = (other == item);
			for (int32_t k = 0; k < ignore_count; k++) {
				if (ignore[k] == idx) skip = true;
			}
			// A creature that is collidable and INVISIBLE.
			if (objects[other->object_number].intelligent && other->collidable && other->status == ITEM_INVISIBLE) {
				skip = true;
			}
			if (!objects[other->object_number].collision) {
				skip = true;
			}
			if (!skip && CraneMaxDistance(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, other->pos.x_pos,
			                              other->pos.y_pos, other->pos.z_pos) > max_distance) {
				skip = true;
			}
			const int16_t* bounds = NULL;
			if (!skip) {
				bounds = GetBestFrame(other);
				if (min_height != 0 && bounds[3] - bounds[2] < min_height) {
					skip = true;
				}
				if (min_larger_side != 0) {
					int32_t larger = bounds[5] - bounds[4];
					if (bounds[1] - bounds[0] > larger) larger = bounds[1] - bounds[0];
					if (larger < min_larger_side) skip = true;
				}
			}
			if (!skip) {
				CraneCustomBox custom = { other->pos.x_pos, other->pos.y_pos, other->pos.z_pos, bounds, other->pos.y_rot };
				if (CraneCollideItemWithCustom(item, &custom, tolerance)) {
					crane_collide.item_index = idx;
					hit = true;
				}
			}
		}
		if (hit) {
			break;
		}

		for (int32_t j = 0; j < rm->num_meshes; j++) {
			MESH_INFO* mesh = &rm->mesh[j];
			// OCBS_NO_COLLISION (4), unless OCBS_SCALABLE (0x1000).
			if (!(mesh->Flags & 0x1000) && (mesh->Flags & 4)) {
				continue;
			}
			// TRNG's scan does not ask the active bit, so a crane lowered onto
			// a shattered (or hidden) static stopped in mid-air on nothing.
			// Corrected as an error of the original (the port's ruling, log
			// 894): an inactive static is passed by, as the engine's own static
			// collision passes it.
			if (!(mesh->Flags & 1)) {
				continue;
			}
			if (mesh->static_number < 0 || mesh->static_number >= NUMBER_STATIC_OBJECTS) {
				continue;
			}
			STATIC_INFO* sinfo = &static_objects[mesh->static_number];
			if (sinfo->y_minc == 0 && sinfo->y_maxc == 0) {
				continue;
			}
			// OCBS_HUGE_COLLISION / OCBS_SCALABLE: no distance test.
			if (!(mesh->Flags & 0x1200) &&
			        CraneMaxDistance(mesh->x, mesh->y, mesh->z, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos) >= max_distance) {
				continue;
			}
			const int16_t* box = &sinfo->x_minc;
			if (min_height != 0 && box[3] - box[2] < min_height) {
				continue;
			}
			if (min_larger_side != 0) {
				int32_t larger = box[5] - box[4];
				if (box[1] - box[0] > larger) larger = box[1] - box[0];
				if (larger < min_larger_side) continue;
			}
			CraneCustomBox custom = { mesh->x, mesh->y, mesh->z, box, mesh->y_rot };
			if (CraneCollideItemWithCustom(item, &custom, tolerance)) {
				crane_collide.static_index = j;
				crane_collide.static_room = rooms[r];
				hit = true;
				break;
			}
		}
	}

	item->pos.x_pos = saved_x;
	item->pos.y_pos = saved_y;
	item->pos.z_pos = saved_z;
	return hit;
}

// The crane's calls: Lara and her vehicle are left out when the moving item is Lara.
static bool CraneIsCollidingWithSomeItem(int16_t item_number, int32_t x, int32_t y, int32_t z, int16_t room_number,
                                         uint32_t max_distance, int32_t min_larger_side, int32_t min_height,
                                         int32_t tolerance) {
	const bool ignore_lara = item_number >= 0 && item_number < level_items && items[item_number].object_number == LARA;
	return CraneIsCollidingWithSomeItemEx(item_number, ignore_lara, x, y, z, room_number, max_distance, min_larger_side,
	                                      min_height, tolerance);
}

// For TRNG's own callers (the motorbike's reactions, log 1067): CollideItemConCustom
// and IsCollisioneConItems are the DLL's routines the plugin reached as services.
bool NGCollideItemWithBox(ITEM_INFO* item, int32_t x, int32_t y, int32_t z, const int16_t* box, int16_t orient,
                          int32_t tolerance) {
	CraneCustomBox custom = { x, y, z, box, orient };
	return CraneCollideItemWithCustom(item, &custom, tolerance);
}

bool NGIsCollidingWithSomeItem(int16_t item_number, bool ignore_lara, int32_t x, int32_t y, int32_t z,
                               int16_t room_number, uint32_t max_distance) {
	return CraneIsCollidingWithSomeItemEx(item_number, ignore_lara, x, y, z, room_number, max_distance, 0, 0, 0);
}

// The scan with every item of `slot` left out: the plugin sets the slot's
// collision routine to NULL around the call.
static bool CraneScanIgnoringSlot(int32_t ignore_slot, int16_t item_number, int32_t x, int32_t y, int32_t z,
                                  int16_t room_number, uint32_t max_distance, int32_t min_larger_side,
                                  int32_t min_height, int32_t tolerance) {
	void (*saved)(int16_t, ITEM_INFO*, COLL_INFO*) = NULL;
	if (ignore_slot >= 0 && ignore_slot < NUMBER_OBJECTS) {
		saved = objects[ignore_slot].collision;
		objects[ignore_slot].collision = NULL;
	}
	const bool hit =
	    CraneIsCollidingWithSomeItem(item_number, x, y, z, room_number, max_distance, min_larger_side, min_height, tolerance);
	if (ignore_slot >= 0 && ignore_slot < NUMBER_OBJECTS) {
		objects[ignore_slot].collision = saved;
	}
	return hit;
}

// ---------------------------------------------------------------------------
// The plugin's helpers around a collision.
// ---------------------------------------------------------------------------

// Crane_ManagePushableItem: a grabbed NG pushable loses OPU_ENABLE_NG (0x40)
// while the crane carries it and gets it back when it is let go of.
static void CraneManagePushableItem(ITEM_INFO* crane, int16_t grabbed, bool start) {
	if (grabbed < 0 || grabbed >= level_items) {
		return;
	}
	ITEM_INFO* item = &items[grabbed];
	if (!CraneIsPushable(item->object_number)) {
		return;
	}
	if (start) {
		if (item->trigger_flags & 0x40) {
			crane->item_flags[3] |= CRANE_FLAG_REMOVED_NG_FROM_PUSH;
			item->trigger_flags &= ~0x40;
		}
	} else if (crane->item_flags[3] & CRANE_FLAG_REMOVED_NG_FROM_PUSH) {
		item->trigger_flags |= 0x40;
		crane->item_flags[3] &= ~CRANE_FLAG_REMOVED_NG_FROM_PUSH;
	}
}

// The SDK's SignalMovedItem + StartMoveItem.
static void CraneStartMoveItem(int16_t item_number) {
	NGAddItemMoved(item_number);
	NGPushableStartMove(item_number);
}

// DestroyShatterObject: the static breaks as a gun would break it - its debris,
// its heavy triggers through tomb4's smashed-mesh list, "saved" bit 2 for the
// statics chunk - with sound 347.
static void CraneDestroyShatterObject(int32_t index, int32_t room_number) {
	if (room_number < 0 || room_number >= number_rooms || index < 0 || index >= room[room_number].num_meshes) {
		return;
	}
	MESH_INFO* mesh = &room[room_number].mesh[index];
	if (!(mesh->Flags & 1)) {
		return;
	}
	ShatterObject(NULL, mesh, 0x80, (int16_t)room_number, -2);
	mesh->Flags &= ~1;
	CraneSoundAt(CRANE_SFX_SHATTER, mesh->x, mesh->y, mesh->z);
	// The plugin appends without a bound; the list holds 16 and is drained
	// once a frame. When it is full the heavy triggers run here instead, as
	// the port's other shatter paths do (log 819).
	if (SmashedMeshCount < 16) {
		SmashedMeshRoom[SmashedMeshCount] = (int16_t)room_number;
		SmashedMesh[SmashedMeshCount] = mesh;
		SmashedMeshCount++;
	} else {
		NGShatterFireHeavyTriggers(mesh->x, mesh->y, mesh->z, (int16_t)room_number);
	}
	mesh->Flags |= 2;
	if (CraneDebug()) {
		fprintf(stderr, "T4P_DEBUG_CRANE: gc=%u static %d of room %d shattered\n", (uint32_t)GlobalCounter, index, room_number);
	}
}

// KillSemigod: action 14 "explode creature", then action 14 "remove".
static void CraneKillSemigod(int16_t item_number) {
	NGPerformTRNGAction((uint16_t)((4 << 8) | KILL_OBJECT), (uint16_t)item_number, 0);
	NGPerformTRNGAction((uint16_t)((1 << 8) | KILL_OBJECT), (uint16_t)item_number, 0);
}

// GetItemSize: the top of the item's box and half its x extent.
static void CraneGetItemSize(int16_t item_number, int32_t* top_y, int32_t* radius) {
	ITEM_INFO* item = &items[item_number];
	const int16_t* frame = GetBestFrame(item);
	*top_y = item->pos.y_pos + frame[2];
	*radius = (frame[1] - frame[0]) / 2;
}

// ItemPushAwayItem: move the second item away from the first, 32 units at a
// time along the line between them, until their boxes no longer touch.
static void CranePushAwayItem(int16_t main_number, int16_t secondary_number) {
	int32_t top_y, radius;
	CraneGetItemSize(main_number, &top_y, &radius);
	ITEM_INFO* main_item = &items[main_number];
	ITEM_INFO* secondary = &items[secondary_number];

	const uint16_t direction = (uint16_t)(mGetAngle(main_item->pos.x_pos, main_item->pos.z_pos, secondary->pos.x_pos,
	                                                secondary->pos.z_pos) + 0x4000);
	int32_t inc_x, inc_z;
	NGCircularOffset(direction, 32, &inc_x, &inc_z);
	// The plugin loops without a bound; the boxes part long before this.
	for (int32_t guard = 0; guard < 4096 && TestBoundsCollide(main_item, secondary, radius); guard++) {
		secondary->pos.x_pos += inc_x;
		secondary->pos.z_pos += inc_z;
	}
	CraneUpdateItemRoom(secondary_number);
	CraneCheckFloor(secondary->pos.x_pos, secondary->pos.y_pos, secondary->pos.z_pos, secondary->room_number);
	secondary->floor = crane_floor.floor_height;
}

// ActionForObject: what to do with what the last scan found. `object_top_y`
// receives the top of that object's box. Statics: a falling crane shatters a
// SHATTER static; a small one at the pivot is ignored; any other stops it.
// Creatures: a moving crane (or one closing its jaws, animation 2) hurts them
// by 10, kills them when it falls (an immortal one or one only explosives kill
// is blown up); otherwise they are pushed away. Anything else: small at the
// pivot = ignored; under a crane going down slowly, its origin within 256 of
// the pivot = grabbed (large jaws above 700 units, slim below); else it stops
// the crane on its top. `for_crane` false = a falling item, which kills when
// `kill` is set and counts as fast from a speed of 64.
static int32_t CraneActionForObject(int16_t item_number, int32_t* object_top_y, int32_t vertical_speed, bool for_crane,
                                    bool kill) {
	ITEM_INFO* crane = &items[item_number];
	const int16_t* box;
	int32_t pos_x, pos_y, pos_z;
	bool is_static;
	MESH_INFO* mesh = NULL;
	ITEM_INFO* other = NULL;

	if (crane_collide.item_index != -1) {
		other = &items[crane_collide.item_index];
		box = GetBestFrame(other);
		pos_x = other->pos.x_pos;
		pos_y = other->pos.y_pos;
		pos_z = other->pos.z_pos;
		is_static = false;
	} else {
		mesh = &room[crane_collide.static_room].mesh[crane_collide.static_index];
		box = &static_objects[mesh->static_number].x_minc;
		pos_x = mesh->x;
		pos_y = mesh->y;
		pos_z = mesh->z;
		is_static = true;
	}
	const int32_t top_y = pos_y + box[2];
	*object_top_y = top_y;

	if (vertical_speed > 0) {
		// Going down: an object whose top is above the moving item's top is
		// ignored.
		const int16_t* own = GetBestFrame(crane);
		if (top_y < crane->pos.y_pos + own[2]) {
			return AFO_IGNORE;
		}
	}

	const int32_t size_x = box[1] - box[0];
	const int32_t size_z = box[5] - box[4];
	const int32_t min_size = size_z < size_x ? size_z : size_x;
	const int32_t max_size = size_z > size_x ? size_z : size_x;
	const int32_t distance = CraneDistanceXZ(crane->pos.x_pos, crane->pos.z_pos, pos_x, pos_z);

	bool fast;
	if (for_crane) {
		fast = (crane->item_flags[3] & CRANE_FLAG_FALLING_DOWN) != 0;
	} else {
		fast = vertical_speed >= 64;
	}

	if (is_static) {
		if (mesh->static_number >= ng_levels[gfCurrentLevel].first_shatter_id &&
		        mesh->static_number <= ng_levels[gfCurrentLevel].last_shatter_id) {
			if (fast) {
				CraneDestroyShatterObject(crane_collide.static_index, crane_collide.static_room);
				return AFO_SHATTER_OBJECT;
			}
		}
		if (min_size < 256 && distance < 128) {
			return AFO_IGNORE;
		}
		return AFO_STOP_ON_COLLISION;
	}

	OBJECT_INFO* obj = &objects[other->object_number];
	if (obj->intelligent) {
		const bool semigod = obj->hit_points == -16384;
		const bool only_explode = obj->undead;
		if ((for_crane && (vertical_speed != 0 || CraneRelativeAnimation(crane) == 2)) || (!for_crane && kill)) {
			if (semigod || only_explode) {
				if (fast) {
					CraneKillSemigod((int16_t)crane_collide.item_index);
					return AFO_KILL_CREATURE;
				}
				CranePushAwayItem(item_number, (int16_t)crane_collide.item_index);
				return AFO_PUSH_AWAY_CREATURE;
			}
			if (fast) {
				other->hit_points = 0;
				return AFO_KILL_CREATURE;
			}
			if (!only_explode) {
				other->hit_points -= 10;
			}
		}
		CranePushAwayItem(item_number, (int16_t)crane_collide.item_index);
		return AFO_INJURY_CREATURE;
	}

	if (min_size < 256 && distance < 128) {
		return AFO_IGNORE;
	}
	if (for_crane && !fast && vertical_speed != 0 && distance < 256) {
		return max_size > 700 ? AFO_GRAB_LARGE : AFO_GRAB_SLIM;
	}
	return AFO_STOP_ON_COLLISION;
}

// Crane_CheckRollingball: a grabbed rolling ball is centred under the crane
// and, when it was rolling, untriggered (action 44).
static void CraneCheckRollingball(ITEM_INFO* crane, int16_t item_number) {
	ITEM_INFO* item = &items[item_number];
	if (item->object_number != ROLLINGBALL) {
		return;
	}
	item->pos.x_pos = crane->pos.x_pos;
	item->pos.z_pos = crane->pos.z_pos;
	if (TriggerActive(item)) {
		NGPerformTRNGAction((uint16_t)UNTRIGGER_MOVEABLE_ACTIVATE_WITH_TIMER, (uint16_t)item_number, 0);
	}
}

// ---------------------------------------------------------------------------
// The falling-down-item action (AXN_FALLING_DOWN_ITEM): the plugin's own
// progressive action, one record per falling object, run every frame.
// ---------------------------------------------------------------------------

#define CRANE_MAX_FALLING_ITEMS 100 // MAX_MYPROGR_ACTIONS

struct CraneFallingItem {
	bool active;
	int16_t item_number;
	int32_t speed;   // VetArg[0]
	int32_t accel;   // VetArg[1]
	int32_t max_speed; // VetArg[2]
	int32_t sound;   // VetArg[3], -1 = none
	int32_t ignore_item; // VetArg[4], -1 = none
	uint16_t flags;  // Arg2, FDI_*
	int16_t saved_ocb; // VetArgShort[10]
};

static CraneFallingItem crane_falling[CRANE_MAX_FALLING_ITEMS];
static int32_t crane_falling_count = 0;
static int32_t crane_falling_steal = 0; // LastProgrActionIndex

// GetNewProgrAction: the first free record, a new one, or - all 100 in use -
// the oldest one stolen in turn.
static CraneFallingItem* CraneNewFallingItem() {
	for (int32_t i = 0; i < crane_falling_count; i++) {
		if (!crane_falling[i].active) {
			return &crane_falling[i];
		}
	}
	if (crane_falling_count < CRANE_MAX_FALLING_ITEMS) {
		return &crane_falling[crane_falling_count++];
	}
	CraneFallingItem* stolen = &crane_falling[crane_falling_steal];
	stolen->active = false;
	crane_falling_steal = (crane_falling_steal + 1) % CRANE_MAX_FALLING_ITEMS;
	return stolen;
}

// CreateFallingDownForItem. The item's OCB is kept in the record and cleared
// while it falls (a pushable's NG features off).
static void CraneCreateFallingDownForItem(int16_t item_number, int32_t ignore_item, int32_t speed, int32_t accel,
                                          int32_t max_speed, int32_t sound, uint16_t flags) {
	CraneFallingItem* f = CraneNewFallingItem();
	f->active = true;
	f->item_number = item_number;
	f->speed = speed;
	f->accel = accel;
	f->max_speed = max_speed;
	f->sound = sound;
	f->ignore_item = ignore_item;
	f->flags = flags;
	CraneStartMoveItem(item_number);
	f->saved_ocb = items[item_number].trigger_flags;
	items[item_number].trigger_flags = 0;
	if (CraneDebug()) {
		fprintf(stderr, "T4P_DEBUG_CRANE: gc=%u item %d starts to fall (flags %#x, sound %d)\n", (uint32_t)GlobalCounter,
		        (int32_t)item_number, (uint32_t)flags, sound);
	}
}

static void CraneTickFallingItem(CraneFallingItem* f) {
	const int16_t item_number = f->item_number;
	if (item_number < 0 || item_number >= level_items) {
		f->active = false;
		return;
	}
	ITEM_INFO* item = &items[item_number];

	int32_t new_y = item->pos.y_pos + f->speed;
	CraneCheckFloor(item->pos.x_pos, new_y, item->pos.z_pos, item->room_number);
	int32_t floor_y = crane_floor.floor_height;

	// The item to ignore (the crane that let go of it): its slot's collision
	// routine is NULL around the scan.
	int32_t ignore_slot = -1;
	if (f->ignore_item >= 0 && f->ignore_item < level_items) {
		ignore_slot = items[f->ignore_item].object_number;
	}
	if (CraneScanIgnoringSlot(ignore_slot, item_number, item->pos.x_pos, new_y, item->pos.z_pos, item->room_number, 3072, 128,
	                          128, -128)) {
		int32_t top_y;
		const int32_t what = CraneActionForObject(item_number, &top_y, f->speed, false, (f->flags & FDI_KILL_ENEMY) != 0);
		if (what == AFO_STOP_ON_COLLISION) {
			floor_y = top_y;
		}
	}

	const int16_t* frame = GetBestFrame(item);
	const int32_t base_y = new_y + frame[3];
	if (base_y >= floor_y) {
		if (CraneIsPushable(item->object_number)) {
			new_y = floor_y;
		} else {
			new_y = floor_y - frame[3];
		}
		if (f->sound != -1) {
			SoundEffect(f->sound, &item->pos, SFX_DEFAULT);
		}
		if (f->flags & FDI_EARTH_QUAKE) {
			effect_routines[1](lara_item);
		}
		if (f->flags & FDI_EXPLODE_ITEM) {
			NGPerformTRNGAction((uint16_t)((2 << 8) | KILL_OBJECT), (uint16_t)item_number, 0);
		}
		if (item->object_number == ROLLINGBALL && (f->flags & FDI_ENGAGE_ROLLINGBALL)) {
			NGPerformTRNGAction((uint16_t)TRIGGER_MOVEABLE_ACTIVATE_WITH_TIMER, (uint16_t)item_number, 0);
		}
		f->active = false;
		item->trigger_flags = f->saved_ocb;
		NGPushableEndMove(item_number);
		if (CraneDebug()) {
			fprintf(stderr, "T4P_DEBUG_CRANE: gc=%u item %d landed at y %d\n", (uint32_t)GlobalCounter, (int32_t)item_number, new_y);
		}
	}

	item->pos.y_pos = new_y;
	CraneUpdateItemRoom(item_number);
	item->floor = crane_floor.floor_height;

	if (crane_floor.water_height != NO_HEIGHT && new_y > crane_floor.water_height) {
		const int32_t distance_y = new_y - crane_floor.water_height;
		if (distance_y < 200) {
			int32_t top_y, radius;
			CraneGetItemSize(item_number, &top_y, &radius);
			if (f->speed >= 64) {
				if (radius < 200) {
					// The plugin passes the item's Y as the splash's Z; corrected
					// to its Z, as an error of the original (the port's ruling,
					// log 894). The ripple beside it has always had the Z.
					TriggerSmallSplash(item->pos.x_pos, crane_floor.water_height, item->pos.z_pos, radius * 2);
					SetupRipple(item->pos.x_pos, crane_floor.water_height, item->pos.z_pos, radius * 2, 4);
				} else {
					Splash(item);
				}
			}
		}
		f->speed = 16;
		f->accel = 0;
		f->max_speed = 16;
	}

	f->speed += f->accel;
	if (f->speed > f->max_speed) {
		f->speed = f->max_speed;
	}
}

void NGCranesTickFallingItems() {
	for (int32_t i = 0; i < crane_falling_count; i++) {
		if (crane_falling[i].active) {
			CraneTickFallingItem(&crane_falling[i]);
		}
	}
}

void NGCranesResetFallingItems() {
	for (int32_t i = 0; i < CRANE_MAX_FALLING_ITEMS; i++) {
		crane_falling[i].active = false;
	}
	crane_falling_count = 0;
	crane_falling_steal = 0;
}

int32_t NGCranesFallingItemCount() {
	int32_t n = 0;
	for (int32_t i = 0; i < crane_falling_count; i++) {
		if (crane_falling[i].active) n++;
	}
	return n;
}

// Savegame chunk 0x846F (see trng_savegame.cpp): per active record 11 words.
int32_t NGCranesWriteFallingItems(uint16_t* out, int32_t max_words) {
	int32_t w = 0;
	for (int32_t i = 0; i < crane_falling_count; i++) {
		const CraneFallingItem* f = &crane_falling[i];
		if (!f->active) continue;
		if (w + 11 > max_words) break;
		out[w++] = (uint16_t)f->item_number;
		out[w++] = (uint16_t)(f->speed & 0xffff);
		out[w++] = (uint16_t)((f->speed >> 16) & 0xffff);
		out[w++] = (uint16_t)(f->accel & 0xffff);
		out[w++] = (uint16_t)((f->accel >> 16) & 0xffff);
		out[w++] = (uint16_t)(f->max_speed & 0xffff);
		out[w++] = (uint16_t)((f->max_speed >> 16) & 0xffff);
		out[w++] = (uint16_t)(int16_t)f->sound;
		out[w++] = (uint16_t)(int16_t)f->ignore_item;
		out[w++] = f->flags;
		out[w++] = (uint16_t)f->saved_ocb;
	}
	return w;
}

void NGCranesRestoreFallingItem(const uint16_t* w) {
	const int16_t item_number = (int16_t)w[0];
	if (item_number < 0 || item_number >= level_items) {
		return;
	}
	CraneFallingItem* f = CraneNewFallingItem();
	f->active = true;
	f->item_number = item_number;
	f->speed = (int32_t)((uint32_t)w[1] | ((uint32_t)w[2] << 16));
	f->accel = (int32_t)((uint32_t)w[3] | ((uint32_t)w[4] << 16));
	f->max_speed = (int32_t)((uint32_t)w[5] | ((uint32_t)w[6] << 16));
	f->sound = (int16_t)w[7];
	f->ignore_item = (int16_t)w[8];
	f->flags = w[9];
	f->saved_ocb = (int16_t)w[10];
	NGPushableStartMove(item_number); // the "moved by a plugin" mark is not in the save
}

// ---------------------------------------------------------------------------
// TRNG's chunk 0x8046 (log 1110; docs/trng_savegame_format.md, "Plugin_Cranes'
// chunk"): what the plugin's cbSaveMyData writes. Its StrSavegameLocalData and
// StrSavegameGlobalData have no field (one byte each for MSVC), so the chunk
// carries only the progressive actions - the falling items - as the plugin's
// StrProgressiveAction records, 32 bytes each (pack(1); the SDK header's "size
// 36" is stale):
//   +0 ActionType (1, AXN_FALLING_DOWN_ITEM; 0 a free record)  +2 ItemIndex
//   +4 Arg1 (0xFFFF, endless)  +6 Arg2 = the FDI_ flags
//   +8 / +12 / +16 VetArg[0..2] = speed, acceleration, top speed
//   +20 VetArg[3] = the sound (-1 none)  +24 VetArg[4] = the item to ignore (-1)
//   +28 VetArgShort[10] = the OCB the item gets back  +30 never written
// The empty structs come out in two forms. The build Shadow of Darkness ships
// (2016) has an AddNGToken that gives an odd size no word for its last byte:
// LOCAL and GLOBAL are two-word tokens {2,2} / {2,3} (the byte is written where
// the next token's size word then goes). The SDK's own Release build (2017)
// gives the byte a word: {3,2,b} / {3,3,b}. Both are read from the DLL.
// ---------------------------------------------------------------------------

static const char* const CRANES_DLL = "Plugin_Cranes.dll";
enum { CRANE_AXN_FREE = 0, CRANE_AXN_FALLING_DOWN_ITEM = 1, CRANE_ACTION_RECORD_BYTES = 32 };
static int32_t cranes_token_words = -1; // -1 unread, 0 a build the port does not know, 2 or 3: the form above

static bool CraneSaveDataDebug() {
	return T4P_GETENV("T4P_DEBUG_CRANE_SAVEDATA") != NULL;
}

int32_t NGCranesPluginNumber() {
	return NGTrngPluginNumber(CRANES_DLL);
}

bool NGCranesPluginDataWritable() {
	if (cranes_token_words >= 0) {
		return cranes_token_words > 0;
	}
	cranes_token_words = 0;
	if (!ng_script_is_trng || NGCranesPluginNumber() <= 0) {
		return false;
	}
	// Both builds: the records 32 bytes - cbSaveMyData's push 20h; push edx; push 1 (call
	// AddNGToken), cbLoadMyData's movzx ebx,[count]; mov edx,ebx; shl edx,5 (the memcpy size).
	static const int16_t actions[] = {0x6A, 0x20, 0x52, 0x6A, 0x01};
	static const int16_t load[] = {0x0F, 0xB7, 0x5C, 0x46, 0x02, 0x8B, 0xD3, 0xC1, 0xE2, 0x05};
	// 2016: mov esi,1 (the word count, and the LOCAL size) ... push &Local; push esi; push 10000h;
	// push 2; call AddNGToken - whose odd-size branch logs and adds no word (test al,1; ...; cmp
	// ebx,7FFFh); GLOBAL inline: mov ecx,2; mov [eax+esi*2],cx; mov edx,3; mov [eax+esi*2+2],dx;
	// add esi,ecx.
	static const int16_t local16[] = {0xBE, 0x01, 0x00, 0x00, 0x00, 0xA3, -1,   -1,   -1,   -1,   0x66, 0x89, 0x08, 0x89, 0x75,
	                                  0xFC, 0xF6, 0xC3, 0x01, 0x0F, 0x84, -1,   -1,   -1,   -1,   0x8D, 0x55, 0xFC, 0x52, 0x68,
	                                  -1,   -1,   -1,   -1,   0x56, 0x68, 0x00, 0x00, 0x01, 0x00, 0x6A, 0x02, 0xE8};
	static const int16_t odd16[] = {0xA8, 0x01, 0x74, 0x16, 0x0F, 0xB7, 0x4D, 0x08, 0x50, 0x51, 0x68, -1,   -1,   -1,   -1,   0xE8,
	                                -1,   -1,   -1,   -1,   0x8B, 0x4D, 0xFC, 0x83, 0xC4, 0x0C, 0x81, 0xFB, 0xFF, 0x7F, 0x00, 0x00};
	static const int16_t global16[] = {0xB9, 0x02, 0x00, 0x00, 0x00, 0x66, 0x89, 0x0C, 0x70, 0xBA, 0x03,
	                                   0x00, 0x00, 0x00, 0x66, 0x89, 0x54, 0x70, 0x02, 0x03, 0xF1};
	// 2017: mov [eax+2],00020003h (LOCAL, its byte at +6); mov [eax+esi*2],00030003h; mov dl,[Global];
	// mov [eax+esi*2+4],dl; add esi,3.
	static const int16_t local17[] = {0xC7, 0x40, 0x02, 0x03, 0x00, 0x02, 0x00};
	static const int16_t global17[] = {0xC7, 0x04, 0x70, 0x03, 0x00, 0x03, 0x00, 0x8A, 0x15, -1,
	                                   -1,   -1,   -1,   0x88, 0x54, 0x70, 0x04, 0x83, 0xC6, 0x03};
	std::vector<uint8_t> dll;
	int32_t form = 0;
	if (NGPluginReadDll(CRANES_DLL, dll) && NGPluginDllHas(dll, actions, sizeof(actions) / 2) && NGPluginDllHas(dll, load, sizeof(load) / 2)) {
		const bool b16 = NGPluginDllHas(dll, local16, sizeof(local16) / 2) && NGPluginDllHas(dll, odd16, sizeof(odd16) / 2) &&
		                 NGPluginDllHas(dll, global16, sizeof(global16) / 2);
		const bool b17 = NGPluginDllHas(dll, local17, sizeof(local17) / 2) && NGPluginDllHas(dll, global17, sizeof(global17) / 2);
		if (b16 != b17) {
			form = b16 ? 2 : 3;
		}
	}
	if (!form) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
		      "Cranes: Plugin_Cranes.dll is a build whose save layout the port does not know - its chunk 0x8046 is neither "
		      "written nor read; the port's own chunk 0x846F carries the falling items");
		return false;
	}
	cranes_token_words = form;
	NGLog(NG_LOG_TYPE_PRINT,
	      "Cranes: savegame data in TRNG's chunk 0x8046 as plugin %d (the falling items, %d-byte progressive actions; LOCAL "
	      "and GLOBAL empty, %d-word tokens)",
	      NGCranesPluginNumber(), (int32_t)CRANE_ACTION_RECORD_BYTES, form);
	return true;
}

static void CranePutRecord(std::vector<uint16_t>& w, const CraneFallingItem* f) {
	auto put32 = [&w](int32_t v) {
		w.push_back((uint16_t)((uint32_t)v & 0xffff));
		w.push_back((uint16_t)((uint32_t)v >> 16));
	};
	w.push_back(f->active ? (uint16_t)CRANE_AXN_FALLING_DOWN_ITEM : (uint16_t)CRANE_AXN_FREE);
	w.push_back((uint16_t)f->item_number);
	w.push_back(0xffff); // Arg1: ENDLESS_DURATE
	w.push_back(f->flags);
	put32(f->speed);
	put32(f->accel);
	put32(f->max_speed);
	put32(f->sound);
	put32(f->ignore_item);
	w.push_back((uint16_t)f->saved_ocb);
	w.push_back(0); // VetArgShort[11]: no code of the plugin writes it
}

static void CraneDebugRecords(const char* what, const uint16_t* words, int32_t count, bool hub_block) {
	std::vector<NGPluginTokenRef> toks;
	NGPluginParseTokens(words, count, toks);
	fprintf(stderr, "CRANE_SAVEDATA: %s plugin %u%s, %d words:", what, (uint32_t)words[0], hub_block ? " (hub block)" : "", count);
	for (const NGPluginTokenRef& t : toks) {
		fprintf(stderr, " {tag %u, %d bytes}", (uint32_t)t.tag, t.bytes);
	}
	fprintf(stderr, "\n");
	for (const NGPluginTokenRef& t : toks) {
		if (t.tag != 1 || t.bytes < 2) {
			continue;
		}
		for (int32_t i = 0; i < (int32_t)t.data[0] && 2 + (i + 1) * CRANE_ACTION_RECORD_BYTES <= t.bytes; i++) {
			const uint16_t* r = t.data + 1 + i * (CRANE_ACTION_RECORD_BYTES / 2);
			auto i32 = [r](int32_t k) { return (int32_t)((uint32_t)r[k] | ((uint32_t)r[k + 1] << 16)); };
			// The item's height: at a write only - a read comes before the save's items are restored.
			const int16_t item = (int16_t)r[1];
			char y[24] = "";
			if (!strncmp(what, "write", 5) && item >= 0 && item < level_items) {
				snprintf(y, sizeof(y), " (y %d)", items[item].pos.y_pos);
			}
			fprintf(stderr,
			        "CRANE_SAVEDATA:   #%d type %u item %d%s duration %#x flags %#x speed %d accel %d max %d sound %d ignore %d "
			        "ocb %d spare %u\n",
			        i, (uint32_t)r[0], (int32_t)item, y, (uint32_t)r[2], (uint32_t)r[3], i32(4), i32(6), i32(8), i32(10), i32(12),
			        (int32_t)(int16_t)r[14], (uint32_t)r[15]);
		}
	}
	fflush(stderr);
}

int32_t NGCranesPluginDataWords(uint16_t* out, int32_t max_words, bool with_local, bool with_global) {
	if (!NGCranesPluginDataWritable()) {
		return 0;
	}
	std::vector<uint16_t> w;
	w.push_back((uint16_t)NGCranesPluginNumber());
	auto empty_struct = [&w](uint16_t tag) {
		w.push_back((uint16_t)cranes_token_words);
		w.push_back(tag);
		if (cranes_token_words == 3) {
			w.push_back(0); // the struct's byte (ClearMemory's 0)
		}
	};
	if (with_local) {
		empty_struct(2);
		// cbSaveMyData compacts the array before it writes it: the records in use move down in
		// their order, the count becomes theirs, the next record to steal is the first.
		int32_t n = 0;
		for (int32_t i = 0; i < crane_falling_count; i++) {
			if (crane_falling[i].active) {
				crane_falling[n++] = crane_falling[i];
			}
		}
		for (int32_t i = n; i < crane_falling_count; i++) {
			crane_falling[i].active = false;
		}
		crane_falling_count = n;
		crane_falling_steal = 0;
		w.push_back((uint16_t)(3 + n * (CRANE_ACTION_RECORD_BYTES / 2)));
		w.push_back(1);
		w.push_back((uint16_t)n);
		for (int32_t i = 0; i < n; i++) {
			CranePutRecord(w, &crane_falling[i]);
		}
	}
	if (with_global) {
		empty_struct(3);
	}
	w.push_back(0); // AddTokenFinalSequence
	w.push_back(0);
	if ((int32_t)w.size() > max_words) {
		return 0;
	}
	memcpy(out, w.data(), w.size() * sizeof(uint16_t));
	if (CraneSaveDataDebug()) {
		CraneDebugRecords(with_local ? (with_global ? "write (LOCAL GLOBAL)" : "write (LOCAL)") : "write (GLOBAL)", w.data(),
		                  (int32_t)w.size(), false);
	}
	return (int32_t)w.size();
}

bool NGReadCranesPluginData(const uint16_t* words, int32_t count, bool hub_block) {
	if (!NGCranesPluginDataWritable() || count < 1) {
		return false;
	}
	// The tokens of a plugin with empty structs are every such plugin's (Video, ObjectHelper,
	// footprints ... write {3,2,b} {3,1,0} {3,3,b} too): the chunk must carry Cranes' number. In
	// Shadow of Darkness, the one installed game with the plugin, its DLL is listed last, and TRNG's
	// sort never moves the last one: number 4 on every machine, whatever the files' dates.
	if (words[0] != (uint16_t)NGCranesPluginNumber()) {
		return false;
	}
	std::vector<NGPluginTokenRef> toks;
	if (!NGPluginParseTokens(words, count, toks)) {
		return false;
	}
	bool local = false, global = false;
	const NGPluginTokenRef* actions = nullptr;
	for (const NGPluginTokenRef& t : toks) {
		switch (t.tag) {
		case 2:
		case 3:
			if (t.bytes != 0 && t.bytes != 2) {
				return false;
			}
			(t.tag == 2 ? local : global) = true;
			break;
		case 1:
			if (t.bytes < 2 || t.data[0] > CRANE_MAX_FALLING_ITEMS || t.bytes != 2 + CRANE_ACTION_RECORD_BYTES * (int32_t)t.data[0]) {
				return false; // the plugin's cbLoadMyData would copy past its 100 records
			}
			for (int32_t i = 0; i < (int32_t)t.data[0]; i++) {
				const uint16_t type = t.data[1 + i * (CRANE_ACTION_RECORD_BYTES / 2)];
				if (type != CRANE_AXN_FREE && type != CRANE_AXN_FALLING_DOWN_ITEM) {
					return false;
				}
			}
			actions = &t;
			break;
		default:
			return false;
		}
	}
	if (!local && !global) {
		return false;
	}
	if (CraneSaveDataDebug()) {
		CraneDebugRecords("read", words, count, hub_block);
	}

	// cbLoadMyData: the records as the file has them, and their count; cbInitLoadNewLevel has
	// cleared the array at this level's start (NGCranesResetLevel).
	int32_t restored = 0, dropped = 0;
	if (actions) {
		const int32_t n = actions->data[0];
		for (int32_t i = 0; i < n; i++) {
			const uint16_t* r = actions->data + 1 + i * (CRANE_ACTION_RECORD_BYTES / 2);
			auto i32 = [r](int32_t k) { return (int32_t)((uint32_t)r[k] | ((uint32_t)r[k + 1] << 16)); };
			CraneFallingItem* f = &crane_falling[i];
			f->item_number = (int16_t)r[1];
			f->flags = r[3];
			f->speed = i32(4);
			f->accel = i32(6);
			f->max_speed = i32(8);
			f->sound = i32(10);
			f->ignore_item = i32(12);
			f->saved_ocb = (int16_t)r[14];
			f->active = r[0] == CRANE_AXN_FALLING_DOWN_ITEM;
			if (f->active && (f->item_number < 0 || f->item_number >= level_items)) {
				f->active = false; // the plugin would ask TRNG for an item that does not exist
				dropped++;
			}
			if (f->active) {
				NGPushableStartMove(f->item_number); // the "moved by a plugin" mark is not in the save
				restored++;
			}
		}
		crane_falling_count = n;
	}
	if (dropped) {
		NGLog(NG_LOG_TYPE_ERROR, "Cranes: %d falling item(s) of the save name no item of this level - not restored", dropped);
	}
	if (restored || CraneSaveDataDebug()) {
		NGLog(NG_LOG_TYPE_PRINT, "Cranes: its data read from chunk 0x8046%s, plugin %u - %d falling item(s)",
		      hub_block ? " of a hub block" : "", (uint32_t)words[0], restored);
	}
	return true;
}

// ---------------------------------------------------------------------------
// The crane.
// ---------------------------------------------------------------------------

static void NGCraneInitialise(int16_t item_number) {
	ITEM_INFO* item = &items[item_number];

	if (const char* ocb = T4P_GETENV("T4P_DEBUG_CRANE_OCB")) {
		// Test hook: another OCB for every crane (e.g. 0x22 = MANUAL | falling items).
		item->trigger_flags = (int16_t)strtol(ocb, NULL, 0);
	}

	item->current_anim_state = 0;
	item->goal_anim_state = 0;
	item->anim_number = objects[item->object_number].anim_index;
	item->frame_number = anims[item->anim_number].frame_base;

	// `FlagsMain = FITEM_NOT_YET_ENABLED`: the whole flag word becomes 0x20,
	// which in tomb4's item is "collidable" and nothing else.
	item->active = 0;
	item->status = ITEM_INACTIVE;
	item->gravity_status = 0;
	item->hit_status = 0;
	item->collidable = 1;
	item->looked_at = 0;
	item->dynamic_light = 0;
	item->poisoned = 0;
	item->ai_bits = 0;
	item->really_active = 0;

	// Hang it from the ceiling of where it was placed.
	CraneCheckFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number);
	item->floor = crane_floor.floor_height;
	item->pos.y_pos = crane_floor.ceiling_height + CRANE_HANG;

	item->item_flags[0] = item->pos.y_rot;
	item->item_flags[1] = 0;
	item->item_flags[2] = -1;
	item->item_flags[3] = 0;

	if (CraneDebug()) {
		fprintf(stderr, "T4P_DEBUG_CRANE: item %d set up at (%d,%d,%d) room %d: floor %d, ceiling %d, OCB %#x, direction %d\n",
		        (int32_t)item_number, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, (int32_t)item->room_number, item->floor,
		        crane_floor.ceiling_height, (uint32_t)(uint16_t)item->trigger_flags, (int32_t)item->item_flags[0]);
		// What the crane can run into in its room: every static with its
		// collision box.
		const ROOM_INFO* rm = &room[item->room_number];
		for (int32_t j = 0; j < rm->num_meshes; j++) {
			const MESH_INFO* m = &rm->mesh[j];
			const STATIC_INFO* si = &static_objects[m->static_number];
			fprintf(stderr, "T4P_DEBUG_CRANE:   room %d static %d: slot %d at (%d,%d,%d) rot %d flags %#x box x %d..%d y %d..%d z %d..%d\n",
			        (int32_t)item->room_number, j, (int32_t)m->static_number, m->x, m->y, m->z, (int32_t)m->y_rot,
			        (uint32_t)(uint16_t)m->Flags, si->x_minc, si->x_maxc, si->y_minc, si->y_maxc, si->z_minc, si->z_maxc);
		}
	}
}

static void NGCraneCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	ITEM_INFO* item = &items[item_number];

	if (!TriggerActive(item)) {
		return;
	}
	// GetMaxDistance, heights included.
	if (abs(item->pos.x_pos - l->pos.x_pos) > 1024 || abs(item->pos.y_pos - l->pos.y_pos) > 1024 ||
	        abs(item->pos.z_pos - l->pos.z_pos) > 1024) {
		return;
	}
	if (!TestBoundsCollide(item, l, coll->radius)) {
		return;
	}
	if (!TestCollision(item, l)) {
		return;
	}
	if (item->trigger_flags & CRANE_OCB_MANUAL) {
		ItemPushLara(item, l, coll, 0, 1);
	} else if (l->hit_points > 0) {
		// Every frame of contact.
		l->hit_points -= 100;
		SoundEffect(SFX_LARA_INJURY, &l->pos, SFX_DEFAULT);
		l->hit_status = 1;
		if (CraneDebug()) {
			fprintf(stderr, "T4P_DEBUG_CRANE: gc=%u item %d touches Lara: hit points %d\n", (uint32_t)GlobalCounter, (int32_t)item_number,
			        (int32_t)l->hit_points);
		}
	}
}

// One sector on in `direction`: no wall, the SAME ceiling height, and a floor
// that is not above the crane.
static bool CraneIsValidCeiling(ITEM_INFO* item, int16_t direction, int32_t base_ceiling) {
	int32_t dx, dz;

	NGCircularOffset((uint16_t)direction, 1024, &dx, &dz);
	CraneCheckFloor(item->pos.x_pos + dx, item->pos.y_pos, item->pos.z_pos + dz, item->room_number);

	if (crane_floor.full_wall) {
		return false;
	}
	if (crane_floor.ceiling_height != base_ceiling) {
		return false;
	}
	if (crane_floor.floor_height < item->pos.y_pos) {
		return false;
	}
	return true;
}

// The best legal direction to come closer to Lara. Lara further away along X
// than along Z: try that axis first; then Z; then straight on; and when even
// that is closed, a QUARTER turn - the source's comment says "invert current
// direction" and its code subtracts 16384, in the installed build too.
static void CraneSetNewDirection(ITEM_INFO* item) {
	CraneCheckFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number);
	const int32_t good_ceiling = crane_floor.ceiling_height;
	const int32_t distance_x = item->pos.x_pos - lara_item->pos.x_pos;
	const int32_t distance_z = item->pos.z_pos - lara_item->pos.z_pos;

	if (abs(distance_x) > abs(distance_z)) {
		const int16_t direction = distance_x < 0 ? CRANE_SOUTH : CRANE_NORTH;
		if (CraneIsValidCeiling(item, direction, good_ceiling)) {
			item->item_flags[0] = direction;
			return;
		}
	}
	if (distance_z < 0 && CraneIsValidCeiling(item, CRANE_EAST, good_ceiling)) {
		item->item_flags[0] = CRANE_EAST;
		return;
	}
	if (distance_z > 0 && CraneIsValidCeiling(item, CRANE_WEST, good_ceiling)) {
		item->item_flags[0] = CRANE_WEST;
		return;
	}
	if (CraneIsValidCeiling(item, item->item_flags[0], good_ceiling)) {
		return;
	}
	item->item_flags[0] -= 16384;
}

// Dropping (speed above 0: 8 a frame faster, 128 at most, down to the floor
// of where it was placed or to its vertical limit) and going back up (-32 a
// frame until it hangs again).
static void CraneMoveUpDown(ITEM_INFO* item) {
	int32_t speed = item->item_flags[1];

	if (speed > 0) {
		speed += 8;
		if (speed > 128) {
			speed = 128;
		}
		item->pos.y_pos += speed;

		if (item->pos.y_pos > item->floor) {
			item->pos.y_pos = item->floor;
			speed = -32;
			CraneForceAnimation(item, 2, -1);
			SoundEffect(CRANE_SFX_TOUCH_FLOOR, &item->pos, SFX_DEFAULT);
			// PerformFlipeffect(NULL, 1, 0, 0): tomb4's floor shake, run the
			// way TRNG runs an old flipeffect.
			effect_routines[1](lara_item);
		} else {
			// The ceiling here is what the LAST floor check left: the control
			// routine's, at the crane's own place.
			const int32_t limit = CraneVerticalLimit((uint16_t)item->trigger_flags) + crane_floor.ceiling_height;
			if (item->pos.y_pos >= limit) {
				item->pos.y_pos = limit;
				speed = -32;
				CraneForceAnimation(item, 2, -1);
				SoundEffect(CRANE_SFX_TOUCH_FLOOR, &item->pos, SFX_DEFAULT);
			}
		}
	} else {
		item->pos.y_pos += speed;
		CraneCheckFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number);
		const int32_t hanging = crane_floor.ceiling_height + CRANE_HANG;
		if (item->pos.y_pos < hanging) {
			item->pos.y_pos = hanging;
			speed = 0;
		} else {
			SoundEffect(CRANE_SFX_MOVING, &item->pos, SFX_DEFAULT);
		}
	}

	item->item_flags[1] = (int16_t)speed;
}

static void CraneControlAutomatic(int16_t item_number, ITEM_INFO* item) {
	int32_t dx, dz;

	if (item->item_flags[1] != 0) {
		CraneMoveUpDown(item);
		return;
	}

	CraneCheckFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number);
	if (crane_floor.radius < 16) {
		// In the middle of a sector. Lara under it - within 650 units along
		// both axes, not below this floor and not above the grab?
		const int32_t ax = abs(item->pos.x_pos - lara_item->pos.x_pos);
		const int32_t az = abs(item->pos.z_pos - lara_item->pos.z_pos);
		if ((ax > az ? ax : az) < 650 && lara_item->pos.y_pos <= crane_floor.floor_height &&
		        lara_item->pos.y_pos >= item->pos.y_pos) {
			item->item_flags[1] = 16;
			CraneForceAnimation(item, 1, -1);
			SoundEffect(CRANE_SFX_RELEASE_JAWS, &item->pos, SFX_DEFAULT);
			if (CraneDebug()) {
				fprintf(stderr, "T4P_DEBUG_CRANE: gc=%u item %d drops at (%d,%d,%d)\n", (uint32_t)GlobalCounter, (int32_t)item_number,
				        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
			}
			return;
		}
		const int16_t before = item->item_flags[0];
		CraneSetNewDirection(item);
		if (CraneDebug() && item->item_flags[0] != before) {
			fprintf(stderr, "T4P_DEBUG_CRANE: gc=%u item %d at (%d,%d,%d) turns from %d to %d\n", (uint32_t)GlobalCounter,
			        (int32_t)item_number, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, (int32_t)before,
			        (int32_t)item->item_flags[0]);
		}
	}

	NGCircularOffset((uint16_t)item->item_flags[0], 16, &dx, &dz);
	item->pos.x_pos += dx;
	item->pos.z_pos += dz;

	// UpdateItemRoom.
	int16_t room_number = item->room_number;
	GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	if (room_number != item->room_number) {
		ItemNewRoom(item_number, room_number);
	}
	SoundEffect(CRANE_SFX_MOVING, &item->pos, SFX_DEFAULT);
}

// ---------------------------------------------------------------------------
// The manual (driven) crane.
// ---------------------------------------------------------------------------

// T4P_DEBUG_CRANE_INPUT="from-to:KEY+KEY;from-to:KEY" (GlobalCounter frames;
// keys LEFT RIGHT UP DOWN ACTION JUMP DRAW WALK ROLL): replaces what the
// driven crane reads as input on those frames, and nothing else - the game's
// own input is not touched. A test hook.
static int32_t CraneDebugInput(int32_t real_input) {
	const char* spec = T4P_GETENV("T4P_DEBUG_CRANE_INPUT");
	if (!spec) {
		return real_input;
	}
	const uint32_t gc = (uint32_t)GlobalCounter;
	const char* p = spec;
	while (*p) {
		char* end;
		const long from = strtol(p, &end, 10);
		if (*end != '-') break;
		const long to = strtol(end + 1, &end, 10);
		if (*end != ':') break;
		p = end + 1;
		int32_t keys = 0;
		while (*p && *p != ';') {
			const char* k = p;
			while (*p && *p != '+' && *p != ';') p++;
			const size_t n = (size_t)(p - k);
			if (n == 4 && !strncmp(k, "LEFT", 4)) keys |= IN_LEFT;
			else if (n == 5 && !strncmp(k, "RIGHT", 5)) keys |= IN_RIGHT;
			else if (n == 2 && !strncmp(k, "UP", 2)) keys |= IN_FORWARD;
			else if (n == 4 && !strncmp(k, "DOWN", 4)) keys |= IN_BACK;
			else if (n == 6 && !strncmp(k, "ACTION", 6)) keys |= IN_ACTION;
			else if (n == 4 && !strncmp(k, "JUMP", 4)) keys |= IN_JUMP;
			else if (n == 4 && !strncmp(k, "DRAW", 4)) keys |= IN_DRAW;
			else if (n == 4 && !strncmp(k, "WALK", 4)) keys |= IN_WALK;
			else if (n == 4 && !strncmp(k, "ROLL", 4)) keys |= IN_ROLL;
			if (*p == '+') p++;
		}
		if (*p == ';') p++;
		if (gc >= (uint32_t)from && gc <= (uint32_t)to) {
			return keys;
		}
	}
	return 0;
}

// IsCraneFreeDirection.
static bool CraneIsFreeDirection(ITEM_INFO* item, int16_t direction, int32_t current_ceiling) {
	if (!CraneIsValidCeiling(item, direction, current_ceiling)) {
		return false;
	}
	item->item_flags[0] = direction;
	item->item_flags[3] |= CRANE_FLAG_MOVING_HORIZONTALLY;
	return true;
}

// Crane_QuitDriving: Lara's hands free, no vehicle, animation 447, event 301.
static void CraneQuitDriving(int16_t item_number, ITEM_INFO* item) {
	item->item_flags[3] &= ~CRANE_FLAG_START_DRIVING;
	lara.gun_status = LG_NO_ARMS;
	lara.vehicle = NO_ITEM;
	CraneForceAnimationForLara(CRANE_LARA_ANIM_QUIT, -1);
	if (CraneDebug()) {
		fprintf(stderr, "T4P_DEBUG_CRANE: gc=%u Lara stops driving crane %d\n", (uint32_t)GlobalCounter, (int32_t)item_number);
	}
	NGDetectedGlobalTriggerEvent(CRANE_GT_DRIVING_QUIT, CraneNgleIndexOf(item_number), false);
}

// Crane_InputHorizontalMov: a direction, when ACTION is not held and the crane
// hangs still at the ceiling, starts it moving that way (LEFT west, RIGHT east,
// UP north, DOWN south - TRNG's compass, the first that is free); a crane
// already moving keeps going while the next sector is free.
static void CraneInputHorizontal(ITEM_INFO* item, int32_t in, int32_t base_ceiling_y) {
	const int32_t saved_ceiling = crane_floor.ceiling_height;
	bool changed = false;

	if (!(in & IN_ACTION) && item->pos.y_pos == base_ceiling_y && item->item_flags[1] == 0) {
		if (in & IN_LEFT) {
			changed = CraneIsFreeDirection(item, CRANE_WEST, saved_ceiling);
		}
		if ((in & IN_RIGHT) && !changed) {
			changed = CraneIsFreeDirection(item, CRANE_EAST, saved_ceiling);
		}
		if ((in & IN_FORWARD) && !changed) {
			changed = CraneIsFreeDirection(item, CRANE_NORTH, saved_ceiling);
		}
		if ((in & IN_BACK) && !changed) {
			changed = CraneIsFreeDirection(item, CRANE_SOUTH, saved_ceiling);
		}
	}
	if (!changed && (item->item_flags[3] & CRANE_FLAG_MOVING_HORIZONTALLY)) {
		if (!CraneIsFreeDirection(item, item->item_flags[0], saved_ceiling)) {
			item->item_flags[3] &= ~CRANE_FLAG_MOVING_HORIZONTALLY;
		}
	}
}

// Crane_MoveCraneVertically. Going up: to the ceiling. Going down: a grabbed
// object stops the crane when IT meets something or the floor; without one the
// crane's own box is tested and ActionForObject decides (stop on it, grab it);
// the floor itself ends the move with the floor sound, and after a fall with
// a floor shake; the OCB's vertical limit stops it too. Falling: 8 a frame
// faster up to 128, 16 in water, a splash when it enters. Slow (16) in water:
// ripples.
static void CraneMoveVertically(int16_t item_number, ITEM_INFO* item, int32_t base_ceiling_y) {
	int16_t vspeed = item->item_flags[1];
	int16_t grabbed = item->item_flags[2];
	if (item->item_flags[3] & CRANE_FLAG_GRABBING_IN_PROGRESS) {
		grabbed = -1;
	}

	const int32_t vertical_limit = CraneVerticalLimit((uint16_t)item->trigger_flags) + crane_floor.ceiling_height;

	if (item->item_flags[3] & CRANE_FLAG_FALLING_DOWN) {
		vspeed += 8;
		if (vspeed > 128) vspeed = 128;
		if (crane_floor.water_height != NO_HEIGHT) {
			const int32_t top_y = item->pos.y_pos + GetBestFrame(item)[2];
			if (top_y > crane_floor.water_height) {
				vspeed = 16;
			}
			if (item->pos.y_pos > crane_floor.water_height) {
				if (item->pos.y_pos - crane_floor.water_height < 200) {
					Splash(item);
				}
			}
		}
	} else if (vspeed != 16 && vspeed != -16) {
		// A turn of direction starts at 1 and gathers speed.
		if (vspeed < 0) vspeed--;
		else vspeed++;
	}

	int32_t new_y = item->pos.y_pos + vspeed;

	if (crane_floor.water_height != NO_HEIGHT && (vspeed == -16 || vspeed == 16) && item->pos.y_pos >= crane_floor.water_height) {
		const int32_t water = crane_floor.water_height;
		const int32_t top_y = item->pos.y_pos + GetBestFrame(item)[2];
		if (abs(top_y - water) < 17) {
			SetupRipple(item->pos.x_pos, water, item->pos.z_pos, 1000, 4);
		}
		if (abs(item->pos.y_pos - water) < 300) {
			if (CraneRelativeAnimation(item) == 0) {
				SetupRipple(item->pos.x_pos, water, item->pos.z_pos, 128, 4);
			} else {
				// One under each of the four teeth.
				SetupRipple(item->pos.x_pos + 480, water, item->pos.z_pos + 480, 128, 4);
				SetupRipple(item->pos.x_pos + 480, water, item->pos.z_pos - 480, 128, 4);
				SetupRipple(item->pos.x_pos - 480, water, item->pos.z_pos + 480, 128, 4);
				SetupRipple(item->pos.x_pos - 480, water, item->pos.z_pos - 480, 128, 4);
			}
		}
	}

	if (vspeed < 0) {
		if (new_y <= base_ceiling_y) {
			vspeed = 0;
			new_y = base_ceiling_y;
		}
		item->item_flags[3] &= ~CRANE_FLAG_ITEM_ON_FLOOR;
	} else {
		int32_t floor_y = crane_floor.floor_height;

		if (grabbed != -1 && grabbed >= 0 && grabbed < level_items) {
			ITEM_INFO* g = &items[grabbed];
			const int32_t inc_y = new_y - item->pos.y_pos;
			bool collision = CraneScanIgnoringSlot(item->object_number, grabbed, g->pos.x_pos, g->pos.y_pos + inc_y, g->pos.z_pos,
			                                       g->room_number, 3072, 0, 256, -64);
			if (!collision) {
				const int32_t base_grabbed = g->pos.y_pos + GetBestFrame(g)[3];
				if (base_grabbed >= floor_y) {
					collision = true;
				}
			}
			if (collision) {
				new_y = item->pos.y_pos;
				vspeed = 0;
				if (!(item->item_flags[3] & CRANE_FLAG_ITEM_ON_FLOOR)) {
					SoundEffect(CRANE_SFX_BOX_HIT, &item->pos, SFX_DEFAULT);
				}
				item->item_flags[3] |= CRANE_FLAG_ITEM_ON_FLOOR;
			} else if (new_y >= vertical_limit) {
				vspeed = 0;
				new_y = vertical_limit;
			}
		} else {
			const int32_t box_bottom_y = new_y + GetBestFrame(item)[3];
			int32_t what = AFO_IGNORE;
			int32_t object_top_y = 0;
			if (!(item->item_flags[3] & CRANE_FLAG_GRABBING_IN_PROGRESS)) {
				if (CraneIsCollidingWithSomeItem(item_number, item->pos.x_pos, new_y, item->pos.z_pos, item->room_number, 3072, 250, 256,
				                                 -128)) {
					what = CraneActionForObject(item_number, &object_top_y, vspeed, true, true);
					if (CraneDebug()) {
						fprintf(stderr, "T4P_DEBUG_CRANE: gc=%u crane %d meets %s %d (room %d): action %d, its top %d\n", (uint32_t)GlobalCounter,
						        (int32_t)item_number, crane_collide.item_index != -1 ? "item" : "static",
						        crane_collide.item_index != -1 ? crane_collide.item_index : crane_collide.static_index,
						        crane_collide.static_room, what, object_top_y);
					}
				}
			}
			switch (what) {
				case AFO_STOP_ON_COLLISION:
					floor_y = object_top_y;
					break;
				case AFO_GRAB_LARGE:
				case AFO_GRAB_SLIM:
					if (item->trigger_flags & CRANE_OCB_HARD_GRABBING) {
						if (CraneRelativeAnimation(item) == 3) {
							item->item_flags[2] = (int16_t)crane_collide.item_index;
							grabbed = (int16_t)crane_collide.item_index;
							CraneStartMoveItem(grabbed);
							CraneManagePushableItem(item, grabbed, true);
							item->item_flags[3] |= CRANE_FLAG_GRABBING_IN_PROGRESS;
							if (what == AFO_GRAB_SLIM) {
								item->item_flags[3] |= CRANE_FLAG_REQUIRES_SLIM_GRAB;
							}
							item->item_flags[3] |= CRANE_FLAG_ITEM_ON_FLOOR;
							CraneCheckRollingball(item, grabbed);
						} else {
							floor_y = object_top_y;
						}
						break;
					}
					// Automatic grabbing: only with the jaws open (animation 5).
					if (CraneRelativeAnimation(item) == 5) {
						item->item_flags[2] = (int16_t)crane_collide.item_index;
						grabbed = (int16_t)crane_collide.item_index;
						CraneCheckRollingball(item, grabbed);
						CraneStartMoveItem(grabbed);
						CraneManagePushableItem(item, grabbed, true);
						if (what == AFO_GRAB_LARGE) {
							CraneForceAnimation(item, 3, 2);
						}
						if (what == AFO_GRAB_SLIM) {
							CraneForceAnimation(item, 12, 3);
						}
						item->item_flags[3] |= CRANE_FLAG_GRABBING_IN_PROGRESS;
						item->item_flags[3] |= CRANE_FLAG_ITEM_ON_FLOOR;
					} else {
						floor_y = object_top_y;
					}
					break;
				default:
					break;
			}
			if (CraneDebug() && (what == AFO_GRAB_LARGE || what == AFO_GRAB_SLIM) && item->item_flags[2] == crane_collide.item_index &&
			        crane_collide.item_index != -1) {
				fprintf(stderr, "T4P_DEBUG_CRANE: gc=%u crane %d grabs item %d (%s)\n", (uint32_t)GlobalCounter, (int32_t)item_number,
				        crane_collide.item_index, what == AFO_GRAB_LARGE ? "large" : "slim");
			}

			if (box_bottom_y >= floor_y) {
				vspeed = 0;
				new_y = floor_y;
				CraneForceAnimation(item, 2, 0);
				SoundEffect(CRANE_SFX_TOUCH_FLOOR, &item->pos, SFX_DEFAULT);
				if (item->item_flags[3] & CRANE_FLAG_FALLING_DOWN) {
					effect_routines[1](lara_item);
					item->item_flags[3] &= ~CRANE_FLAG_FALLING_DOWN;
				}
			} else if (new_y >= vertical_limit) {
				vspeed = 0;
				new_y = vertical_limit;
				item->item_flags[3] &= ~CRANE_FLAG_FALLING_DOWN;
			}
		}
	}

	item->item_flags[1] = vspeed;

	// The chain, while it slowly moves an object up or down.
	if (vspeed != 0 && !(item->item_flags[3] & CRANE_FLAG_FALLING_DOWN) && item->item_flags[2] != -1) {
		SoundEffect(CRANE_SFX_CHAIN, &item->pos, SFX_DEFAULT);
	}

	const int32_t inc_y = new_y - item->pos.y_pos;
	if (inc_y != 0) {
		item->pos.y_pos = new_y;
		CraneUpdateItemRoom(item_number);
		CraneCheckFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number);
		item->floor = crane_floor.floor_height;

		grabbed = item->item_flags[2];
		if (item->item_flags[3] & CRANE_FLAG_GRABBING_IN_PROGRESS) {
			grabbed = -1;
		}
		if (grabbed >= 0 && grabbed < level_items) {
			ITEM_INFO* g = &items[grabbed];
			g->pos.y_pos += inc_y;
			CraneCheckFloor(g->pos.x_pos, g->pos.y_pos, g->pos.z_pos, g->room_number);
			g->floor = crane_floor.floor_height;
			CraneUpdateItemRoom(grabbed);
		}
	}
}

// Crane_InputVerticalMov: ACTION + DOWN lowers it (16 a frame; from going up,
// a turn that starts at 1), ACTION + UP raises it (not past the ceiling);
// JUMP drops it, when it hangs at the ceiling with nothing grabbed. Any
// vertical move stops the horizontal one.
static void CraneInputVertical(ITEM_INFO* item, int32_t in, int32_t base_ceiling_y) {
	const int16_t grabbed = item->item_flags[2];

	if (in & IN_ACTION) {
		if (in & IN_BACK) {
			item->item_flags[1] = item->item_flags[1] >= 0 ? 16 : 1;
		}
		if (in & IN_FORWARD) {
			if (item->pos.y_pos <= base_ceiling_y) {
				item->pos.y_pos = base_ceiling_y;
				item->item_flags[1] = 0;
			} else {
				item->item_flags[1] = item->item_flags[1] > 0 ? -1 : -16;
			}
		}
	}
	if ((in & IN_JUMP) && grabbed == -1 && item->pos.y_pos == base_ceiling_y) {
		item->item_flags[1] = 1;
		item->item_flags[3] |= CRANE_FLAG_FALLING_DOWN;
		if (CraneDebug()) {
			fprintf(stderr, "T4P_DEBUG_CRANE: gc=%u crane falls from (%d,%d,%d)\n", (uint32_t)GlobalCounter, item->pos.x_pos, item->pos.y_pos,
			        item->pos.z_pos);
		}
	}
	if (item->item_flags[1] != 0) {
		item->item_flags[3] &= ~CRANE_FLAG_MOVING_HORIZONTALLY;
	}
}

// Crane_InputOthers: ROLL ends the driving (true); WALK closes the open jaws
// on an object (hard grabbing); DRAW opens grabbing jaws - when the object is
// down or the OCB lets it fall - and lets go of it: more than 100 units above
// the floor with OCB 0x20 it falls (from 500 up with a floor shake, sound 255
// and killing), otherwise it stays where it is.
static bool CraneInputOthers(int16_t item_number, ITEM_INFO* item, int32_t in) {
	int16_t grabbed = item->item_flags[2];

	if (in & IN_ROLL) {
		CraneQuitDriving(item_number, item);
		return true;
	}

	if ((item->trigger_flags & CRANE_OCB_HARD_GRABBING) && (in & IN_WALK)) {
		if (CraneRelativeAnimation(item) == 5) {
			CraneForceAnimation(item, 3, 2);
		}
	}

	const bool may_open = (item->trigger_flags & CRANE_OCB_FALLING_DOWN_ITEM) || (item->item_flags[3] & CRANE_FLAG_ITEM_ON_FLOOR);
	if (may_open && (in & IN_DRAW)) {
		switch (CraneRelativeAnimation(item)) {
			case 6:
				CraneForceAnimation(item, 4, 1);
				break;
			case 8:
				CraneForceAnimation(item, 9, 1);
				break;
			default:
				break;
		}

		if (grabbed != -1 && grabbed >= 0 && grabbed < level_items) {
			CraneManagePushableItem(item, grabbed, false);

			bool fall = false;
			int32_t sound = -1;
			uint16_t flags = FDI_ENGAGE_ROLLINGBALL;
			ITEM_INFO* g = &items[grabbed];
			const int32_t bottom_y = g->pos.y_pos + GetBestFrame(g)[3];
			CraneCheckFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number);
			const int32_t distance = crane_floor.floor_height - bottom_y;
			if (distance > 100) {
				fall = true;
			}
			if (distance > 500) {
				flags |= FDI_EARTH_QUAKE | FDI_KILL_ENEMY;
				sound = 255;
			}

			if (fall && (item->trigger_flags & CRANE_OCB_FALLING_DOWN_ITEM)) {
				CraneCreateFallingDownForItem(grabbed, item_number, 32, 16, 200, sound, flags);
				item->item_flags[1] = 0;
			} else {
				// "If the item is not falling, adjust its final position if it
				// is a pushable": the source asks the CRANE's slot here (its
				// GET.pItem is the crane again), never a pushable, so a box let
				// go of up to 100 units above the floor stayed in the air.
				// Corrected as an error of the original (the port's ruling, log
				// 894): the released pushable is put on the floor of the crane's
				// sector (its origin is within 256 of the crane's, which stands
				// in the middle of the sector) - when it is that close to it. A
				// box let go of higher up without OCB 0x20 rests on something
				// (it can only be let go of once it is down) and stays there.
				if (CraneIsPushable(g->object_number) && distance <= 100) {
					g->pos.y_pos = crane_floor.floor_height;
					g->floor = crane_floor.floor_height;
				}
				NGPushableEndMove(grabbed);
			}
			if (CraneDebug()) {
				fprintf(stderr, "T4P_DEBUG_CRANE: gc=%u crane %d lets go of item %d, %d above the floor%s (item now at y %d)\n",
				        (uint32_t)GlobalCounter, (int32_t)item_number, (int32_t)grabbed, distance,
				        fall && (item->trigger_flags & CRANE_OCB_FALLING_DOWN_ITEM) ? " - it falls" : "", g->pos.y_pos);
			}
			grabbed = -1;
			item->item_flags[2] = -1;
		}
	}
	return false;
}

// Crane_UpdateAnimations: the jaws follow the movement - open going down
// (animation 1 from 0), closed going up (2 from 5, 10 from a large grab that
// holds nothing); a grab that has closed ends the grabbing phase and stops the
// crane; a slim grab switches the large jaws to the slim ones (7).
static void CraneUpdateAnimations(ITEM_INFO* item) {
	const int32_t anim = CraneRelativeAnimation(item);

	switch (anim) {
		case 6:
			if (item->item_flags[1] < 0) {
				if (!(item->item_flags[3] & CRANE_FLAG_GRABBING_IN_PROGRESS) && item->item_flags[2] == -1) {
					CraneForceAnimation(item, 10, 0);
					break;
				}
			}
			if (item->item_flags[3] & CRANE_FLAG_REQUIRES_SLIM_GRAB) {
				CraneForceAnimation(item, 7, 3);
				item->item_flags[3] &= ~CRANE_FLAG_REQUIRES_SLIM_GRAB;
			}
			// fall through (as the source does)
		case 8:
			if (item->item_flags[3] & CRANE_FLAG_GRABBING_IN_PROGRESS) {
				item->item_flags[3] &= ~CRANE_FLAG_GRABBING_IN_PROGRESS;
				item->item_flags[1] = 0;
			}
			break;
		default:
			break;
	}

	if (item->item_flags[1] > 0) {
		if (anim == 0) {
			CraneForceAnimation(item, 1, 1);
		}
	}
	if (item->item_flags[1] < 0) {
		if (anim == 5) {
			CraneForceAnimation(item, 2, 0);
		}
	}
}

// Crane_MoveCraneHorizontally: 16 units a frame, the grabbed object with it;
// sound 309, or 312 on the frame it turns.
static void CraneMoveHorizontally(int16_t item_number, ITEM_INFO* item, int16_t old_direction) {
	int32_t inc_x, inc_z;
	NGCircularOffset((uint16_t)item->item_flags[0], 16, &inc_x, &inc_z);
	item->pos.x_pos += inc_x;
	item->pos.z_pos += inc_z;
	CraneUpdateItemRoom(item_number);
	CraneCheckFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number);
	item->floor = crane_floor.floor_height;
	if (old_direction == item->item_flags[0]) {
		SoundEffect(CRANE_SFX_MOVING, &item->pos, SFX_DEFAULT);
	} else {
		SoundEffect(CRANE_SFX_BLADES_CLASH_LOUD, &item->pos, SFX_DEFAULT);
	}

	const int16_t grabbed = item->item_flags[2];
	if (grabbed >= 0 && grabbed < level_items) {
		ITEM_INFO* g = &items[grabbed];
		g->pos.x_pos += inc_x;
		g->pos.z_pos += inc_z;
		CraneUpdateItemRoom(grabbed);
		CraneCheckFloor(g->pos.x_pos, g->pos.y_pos, g->pos.z_pos, g->room_number);
		g->floor = crane_floor.floor_height;
	}
}

// Crane_WaitEndEngageAnimation: the driving starts on the first frame Lara no
// longer plays animation 445 - and only then event 300.
static bool CraneWaitEndEngageAnimation(int16_t item_number, ITEM_INFO* item) {
	if (!(item->item_flags[3] & CRANE_FLAG_START_DRIVING)) {
		if (lara_item->anim_number != CRANE_LARA_ANIM_ENGAGE) {
			item->item_flags[3] |= CRANE_FLAG_START_DRIVING;
			if (CraneDebug()) {
				fprintf(stderr, "T4P_DEBUG_CRANE: gc=%u Lara drives crane %d\n", (uint32_t)GlobalCounter, (int32_t)item_number);
			}
			NGDetectedGlobalTriggerEvent(CRANE_GT_DRIVING_START, CraneNgleIndexOf(item_number), false);
		}
	}
	return (item->item_flags[3] & CRANE_FLAG_START_DRIVING) != 0;
}

// ControlCraneManual. While Lara drives (her vehicle is this crane) the crane
// animates her - tomb4's control leaves a vehicle it does not know alone. Input
// is read only in the middle of a sector, not while falling or grabbing.
static void CraneControlManual(int16_t item_number, ITEM_INFO* item) {
	if (lara.vehicle != item_number) {
		return;
	}
	AnimateItem(lara_item);

	if (!CraneWaitEndEngageAnimation(item_number, item)) {
		return;
	}

	const int32_t in = CraneDebugInput(input);

	CraneCheckFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number);
	const int32_t base_ceiling_y = crane_floor.ceiling_height + CRANE_HANG;
	const int16_t old_direction = item->item_flags[0];

	if (crane_floor.radius < 15 && !(item->item_flags[3] & CRANE_FLAG_FALLING_DOWN) &&
	        !(item->item_flags[3] & CRANE_FLAG_GRABBING_IN_PROGRESS)) {
		CraneInputVertical(item, in, base_ceiling_y);
		CraneInputHorizontal(item, in, base_ceiling_y);
		if (CraneInputOthers(item_number, item, in)) {
			return;
		}
	}

	CraneUpdateAnimations(item);

	if (item->item_flags[3] & CRANE_FLAG_MOVING_HORIZONTALLY) {
		CraneMoveHorizontally(item_number, item, old_direction);
	}
	if (item->item_flags[1] != 0) {
		CraneMoveVertically(item_number, item, base_ceiling_y);
	}
}

// The shadow is the SLOT's (objects[].shadow_size, the SDK's "FootStep"): a
// fixed 256, or - PROP_SHADOW - 64 while the crane hangs, growing to 256 as
// it comes down to the floor.
static void CraneShowShadow(ITEM_INFO* item) {
	OBJECT_INFO* obj = &objects[item->object_number];

	if (!(item->trigger_flags & CRANE_OCB_PROP_SHADOW)) {
		obj->shadow_size = 256;
		return;
	}
	CraneCheckFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number);
	const int32_t distance_max = crane_floor.floor_height - (crane_floor.ceiling_height + CRANE_HANG);
	const int32_t distance_now = crane_floor.floor_height - item->pos.y_pos;
	// The original divides without a test (a room exactly 1200 high would fault).
	obj->shadow_size = (int16_t)(192 - (distance_max ? distance_now * 192 / distance_max : 0) + 64);
}

static void NGCranesInstallControlPanel(int32_t slot, int32_t plugin_id, int32_t obj_type);

// T4P_DEBUG_CRANE_DRIVE=<item>[@<gc>]: Lara starts driving that crane at that
// GlobalCounter (default 60), as the control panel would make her - a test
// hook for levels without a panel.
static void CraneDebugEngage(int16_t item_number) {
	const char* spec = T4P_GETENV("T4P_DEBUG_CRANE_DRIVE");
	if (!spec) {
		return;
	}
	char* end;
	const long target = strtol(spec, &end, 10);
	long at = 60;
	if (*end == '@') {
		at = strtol(end + 1, NULL, 10);
	}
	if (target != item_number || (long)GlobalCounter != at || lara.vehicle != NO_ITEM) {
		return;
	}
	lara.vehicle = item_number;
	lara.gun_status = LG_HANDS_BUSY;
	NGPerformTRNGAction((uint16_t)TRIGGER_MOVEABLE_ACTIVATE_WITH_TIMER, (uint16_t)item_number, 0);
	CraneForceAnimationForLara(CRANE_LARA_ANIM_ENGAGE, -1);
	fprintf(stderr, "T4P_DEBUG_CRANE: gc=%u debug hook: Lara engages crane %d\n", (uint32_t)GlobalCounter, (int32_t)item_number);
}

static void NGCraneControl(int16_t item_number) {
	ITEM_INFO* item = &items[item_number];

	CraneCheckFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number);
	const int32_t hanging = crane_floor.ceiling_height + CRANE_HANG;

	// Lara above a crane that hangs at rest: its first mesh, the pole, is hidden.
	if (lara_item->pos.y_pos < item->pos.y_pos && item->pos.y_pos == hanging) {
		item->mesh_bits &= ~1u;
	} else {
		item->mesh_bits |= 1u;
	}

	if (item->trigger_flags & CRANE_OCB_SHADOW) {
		CraneShowShadow(item);
	} else {
		objects[item->object_number].shadow_size = 0;
	}

	if (!TriggerActive(item)) {
		return;
	}

	AnimateItem(item);

	if (item->trigger_flags & CRANE_OCB_AUTOMATIC) {
		CraneControlAutomatic(item_number, item);
	}
	if (item->trigger_flags & CRANE_OCB_MANUAL) {
		CraneControlManual(item_number, item);
	}

	if (CraneDebug() && (GlobalCounter % 30) == 0) {
		fprintf(stderr, "T4P_DEBUG_CRANE: gc=%u item %d at (%d,%d,%d) room %d direction %d speed %d anim %d flags %#x grabbed %d shadow %d, "
		        "Lara (%d,%d,%d) anim %d vehicle %d\n",
		        (uint32_t)GlobalCounter, (int32_t)item_number, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
		        (int32_t)item->room_number, (int32_t)item->item_flags[0], (int32_t)item->item_flags[1],
		        CraneRelativeAnimation(item), (uint32_t)(uint16_t)item->item_flags[3], (int32_t)item->item_flags[2],
		        (int32_t)objects[item->object_number].shadow_size, lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos,
		        (int32_t)lara_item->anim_number, (int32_t)lara.vehicle);
	}
}

bool NGCranesIsCrane(int16_t item_number) {
	return item_number >= 0 && item_number < level_items && objects[items[item_number].object_number].control == NGCraneControl;
}

// The crane's slot's control routine is only called while it is active; the
// test hook must be able to start an inactive crane.
void NGCranesDebugFrame() {
	// T4P_DEBUG_CRANE_HIDE_STATIC="<room>:<index>": that static loses its
	// active bit once (as a shatter or a hiding flipeffect leaves it) - a test
	// of the scan's active-bit rule.
	if (const char* hide = T4P_GETENV("T4P_DEBUG_CRANE_HIDE_STATIC")) {
		static int32_t hidden_level = -1;
		long r = -1, j = -1;
		if (hidden_level != (int32_t)gfCurrentLevel && sscanf(hide, "%ld:%ld", &r, &j) == 2 && r >= 0 && r < number_rooms && j >= 0 &&
		        j < room[r].num_meshes) {
			hidden_level = (int32_t)gfCurrentLevel;
			room[r].mesh[j].Flags &= ~1;
			fprintf(stderr, "T4P_DEBUG_CRANE: debug hook: static %ld of room %ld made inactive\n", j, r);
		}
	}
	// T4P_DEBUG_CRANE_FALL="<gc>:<item>[:<speed>,<accel>,<top speed>,<sound>,<flags>]": on that
	// frame the item starts to fall from where it is, as a crane lets go of it (CreateFallingDownForItem,
	// no item to ignore) - by default with the crane's values for a drop of more than 500 units
	// (32, 16, 200, sound 255, FDI_ENGAGE_ROLLINGBALL | FDI_EARTH_QUAKE | FDI_KILL_ENEMY). A test
	// of the falling items and their save without driving a crane (log 1110).
	if (const char* fall = T4P_GETENV("T4P_DEBUG_CRANE_FALL")) {
		long at = -1, item_number = -1, speed = 32, accel = 16, max_speed = 200, sound = 255,
		     flags = FDI_ENGAGE_ROLLINGBALL | FDI_EARTH_QUAKE | FDI_KILL_ENEMY;
		const int fields = sscanf(fall, "%ld:%ld:%ld,%ld,%ld,%ld,%li", &at, &item_number, &speed, &accel, &max_speed, &sound, &flags);
		if (fields >= 2 && at == (long)GlobalCounter && item_number >= 0 && item_number < level_items) {
			CraneCreateFallingDownForItem((int16_t)item_number, -1, (int32_t)speed, (int32_t)accel, (int32_t)max_speed, (int32_t)sound,
			                              (uint16_t)flags);
			fprintf(stderr, "T4P_DEBUG_CRANE: gc=%u debug hook: item %ld falls from y %d (speed %ld, accel %ld, max %ld, sound %ld, flags %#lx)\n",
			        (uint32_t)GlobalCounter, item_number, items[item_number].pos.y_pos, speed, accel, max_speed, sound, flags);
		}
	}
	// T4P_DEBUG_CRANE_GT_EVENT="<gc>:<type>:<parameter>[;...]": signal a GT_
	// event on that frame as the plugin's 300 / 301 are signalled - a test of
	// NGDetectedGlobalTriggerEvent with a level that has no crane records.
	if (const char* ev = T4P_GETENV("T4P_DEBUG_CRANE_GT_EVENT")) {
		const char* p = ev;
		while (*p) {
			long at = -1, type = 0, parameter = 0;
			if (sscanf(p, "%ld:%ld:%ld", &at, &type, &parameter) == 3 && at == (long)GlobalCounter) {
				const bool performed = NGDetectedGlobalTriggerEvent((int32_t)type, (int32_t)parameter, false);
				fprintf(stderr, "T4P_DEBUG_CRANE: gc=%u debug hook: GT event %ld (parameter %ld) - performed %d\n", (uint32_t)GlobalCounter,
				        type, parameter, (int32_t)performed);
			}
			const char* semi = strchr(p, ';');
			if (!semi) break;
			p = semi + 1;
		}
	}
	// T4P_DEBUG_CRANE_PANEL="<item>:<ocb>": that item's SLOT becomes a control
	// panel and the item's OCB the crane's NGLE index - a test hook for a level
	// that has no panel (every item of the slot gets the panel's collision).
	if (const char* panel = T4P_GETENV("T4P_DEBUG_CRANE_PANEL")) {
		static int32_t installed_level = -1;
		long item_number = -1, ocb = 0;
		if (installed_level != (int32_t)gfCurrentLevel && sscanf(panel, "%ld:%ld", &item_number, &ocb) == 2 && item_number >= 0 &&
		        item_number < level_items) {
			installed_level = (int32_t)gfCurrentLevel;
			const int32_t slot = items[item_number].object_number;
			NGCranesInstallControlPanel(slot, 0, 2);
			items[item_number].trigger_flags = (int16_t)ocb;
			fprintf(stderr, "T4P_DEBUG_CRANE: debug hook: item %ld (slot %d) is a control panel, OCB %ld\n", item_number, slot, ocb);
			const int16_t* b = GetBestFrame(&items[item_number]);
			fprintf(stderr, "T4P_DEBUG_CRANE:   its box x %d..%d y %d..%d z %d..%d, at (%d,%d,%d) facing %d\n", b[0], b[1], b[2], b[3], b[4],
			        b[5], items[item_number].pos.x_pos, items[item_number].pos.y_pos, items[item_number].pos.z_pos,
			        (int32_t)items[item_number].pos.y_rot);
		}
	}
	if (!T4P_GETENV("T4P_DEBUG_CRANE_DRIVE")) {
		return;
	}
	const long target = strtol(T4P_GETENV("T4P_DEBUG_CRANE_DRIVE"), NULL, 10);
	if (target >= 0 && target < level_items && objects[items[target].object_number].control == NGCraneControl) {
		CraneDebugEngage((int16_t)target);
	}
}

// InitSlotCrane. The plugin writes the slot's whole flag word: of tomb4's
// bits that is save_position, save_flags, save_anim, water_creature,
// using_drawanimating_item and undead (the SDK calls them CHANGE_POS_ITEM,
// SAVE_ALL_DATA, AFFECT_LARA_AT_CONTACT, SFX_LOCAL_SOUND, USE_COLLISION_BOX
// and NO_DAMAGE_FOR_NO_EXPLOSIVE_AMMO) - and it drops "loaded", which the
// port keeps, because its own code asks that bit about every slot.
static void NGCranesInstallSwingingCrane(int32_t slot, int32_t plugin_id, int32_t obj_type) {
	(void)plugin_id;
	(void)obj_type;

	OBJECT_INFO* obj = &objects[slot];
	obj->initialise = NGCraneInitialise;
	obj->collision = NGCraneCollision;
	obj->control = NGCraneControl;
	obj->draw_routine = DrawAnimatingItem;

	obj->intelligent = 0;
	obj->non_lot = 0;
	obj->save_position = 1;
	obj->save_hitpoints = 0;
	obj->save_flags = 1;
	obj->save_anim = 1;
	obj->semi_transparent = 0;
	obj->water_creature = 1;
	obj->using_drawanimating_item = 1;
	obj->HitEffect = 0;
	obj->undead = 1;
	obj->save_mesh = 0;

	if (CraneDebug()) {
		fprintf(stderr, "T4P_DEBUG_CRANE: slot %d set up as Plugin_Cranes' swinging crane\n", slot);
	}
}

// ---------------------------------------------------------------------------
// The control panel (object type 2).
// ---------------------------------------------------------------------------

// CtrlCraneTestPosition (InitializeAll): Lara 222 units either side of x -22,
// within 100 of the panel's height, z -113 .. 287, facing it within 1024;
// TPOS_TURN_FACING_90 turns that box a quarter (TRNG 0x10057c4a). Its slot is
// the panel's.
static NG_TEST_POSITION crane_panel_test_position;

static void CranePanelSetupTestPosition(int32_t slot) {
	NG_TEST_POSITION* tp = &crane_panel_test_position;
	tp->flags = TPOS_TURN_FACING_90;
	tp->moveable_slot = (uint16_t)slot;
	tp->x_distance_min = -22 - 200;
	tp->x_distance_max = -22 + 200;
	tp->y_distance_min = -100;
	tp->y_distance_max = 100;
	tp->z_distance_min = 87 - 200;
	tp->z_distance_max = 87 + 200;
	tp->h_orient_diff_min = -1024;
	tp->h_orient_diff_max = 1024;
	tp->v_orient_diff_min = 0;
	tp->v_orient_diff_max = 0;
	tp->r_orient_diff_min = 0;
	tp->r_orient_diff_max = 0;
}

// Crane_EngageDriving: the crane is the item the panel's OCB names (an NGLE
// index); Lara's vehicle is the crane, her hands busy, the crane triggered
// (action 43), animation 445.
static void CraneEngageDriving(int16_t panel_number) {
	ITEM_INFO* panel = &items[panel_number];
	const int32_t crane_number = NGScriptItemIndex((uint16_t)panel->trigger_flags);
	if (crane_number < 0 || crane_number >= level_items) {
		NGLog(NG_LOG_TYPE_ERROR, "Plugin_Cranes: unvalid value as swinging crane index set in OCB field of control panel for crane (panel %d, OCB %d)",
		      (int32_t)panel_number, (int32_t)panel->trigger_flags);
		return;
	}
	lara.vehicle = (int16_t)crane_number;
	lara.gun_status = LG_HANDS_BUSY;
	NGPerformTRNGAction((uint16_t)TRIGGER_MOVEABLE_ACTIVATE_WITH_TIMER, (uint16_t)crane_number, 0);
	CraneForceAnimationForLara(CRANE_LARA_ANIM_ENGAGE, -1);
	if (CraneDebug()) {
		fprintf(stderr, "T4P_DEBUG_CRANE: gc=%u Lara engages crane %d at panel %d\n", (uint32_t)GlobalCounter, crane_number,
		        (int32_t)panel_number);
	}
}

// T4P_DEBUG_CRANE_PANEL_ACTION="<from>-<to>" (GlobalCounter): the panel reads
// ACTION on those frames - only the panel; the game's input is not touched. A
// test hook, with T4P_DEBUG_CRANE_PANEL.
static bool CranePanelDebugAction() {
	const char* spec = T4P_GETENV("T4P_DEBUG_CRANE_PANEL_ACTION");
	if (!spec) {
		return false;
	}
	long from = 0, to = -1;
	if (sscanf(spec, "%ld-%ld", &from, &to) != 2) {
		return false;
	}
	return (long)GlobalCounter >= from && (long)GlobalCounter <= to;
}

// CollisionCtrlPanelCrane. Within 1024 of Lara: an alignment towards this
// panel goes on; ACTION from a standing Lara with free hands in the test
// position starts one; when it arrives the driving is engaged. Otherwise the
// panel pushes Lara out of its box.
static void NGCranePanelCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	ITEM_INFO* item = &items[item_number];

	if (abs(item->pos.x_pos - l->pos.x_pos) > 1024 || abs(item->pos.y_pos - l->pos.y_pos) > 1024 ||
	        abs(item->pos.z_pos - l->pos.z_pos) > 1024) {
		return;
	}

	if (NGPluginAlignmentRuns(item_number)) {
		if (!NGPluginAlignLara(&crane_panel_test_position, item_number)) {
			return;
		}
		CraneEngageDriving(item_number);
		return;
	}

	if ((input & IN_ACTION) || CranePanelDebugAction()) {
		if (CraneDebug()) {
			fprintf(stderr, "T4P_DEBUG_CRANE: gc=%u panel %d, ACTION: Lara state %d anim %d (wants 2 / 103), free hands %d, in the test position %d, at (%d,%d,%d) facing %d\n",
			        (uint32_t)GlobalCounter, (int32_t)item_number, (int32_t)l->current_anim_state, (int32_t)l->anim_number,
			        (int32_t)NGPluginLaraHandsFree(), (int32_t)NGTestLaraPosition(&crane_panel_test_position, item, l), l->pos.x_pos,
			        l->pos.y_pos, l->pos.z_pos, (int32_t)l->pos.y_rot);
		}
		if (l->current_anim_state == AS_STOP && l->anim_number == LARA_ANIM_BREATH) { // state 2, animation 103
			if (NGPluginLaraHandsFree()) {
				if (NGTestLaraPosition(&crane_panel_test_position, item, l)) {
					if (!NGPluginAlignLara(&crane_panel_test_position, item_number)) {
						return;
					}
					CraneEngageDriving(item_number);
					return;
				}
			}
		}
	}

	if (!TestBoundsCollide(item, l, coll->radius)) {
		return;
	}
	if (!TestCollision(item, l)) {
		return;
	}
	ItemPushLara(item, l, coll, 0, 1);
}

// InitSlotCtrlPanelCrane: the panel animates as an ANIMATING does
// (exe 0x4554F0, ControlAnimatingSlots) and draws as one (0x44F600); no
// initialise, floor or ceiling routine. Its flag word is left as it is.
static void NGCranesInstallControlPanel(int32_t slot, int32_t plugin_id, int32_t obj_type) {
	(void)plugin_id;
	(void)obj_type;

	CranePanelSetupTestPosition(slot);

	OBJECT_INFO* obj = &objects[slot];
	obj->collision = NGCranePanelCollision;
	obj->initialise = NULL;
	obj->control = ControlAnimatingSlots;
	obj->floor = NULL;
	obj->ceiling = NULL;
	obj->draw_routine = DrawAnimatingItem;
	obj->draw_routine_extra = NULL;

	if (CraneDebug()) {
		fprintf(stderr, "T4P_DEBUG_CRANE: slot %d set up as Plugin_Cranes' control panel\n", slot);
	}
}

void NGCranesResetLevel() {
	NGCranesResetFallingItems();
}

void NGCranesRegisterAssignSlotHandler() {
	NGAssignSlotRegisterHandler("Cranes", 1, NGCranesInstallSwingingCrane);
	NGAssignSlotRegisterHandler("Cranes", 2, NGCranesInstallControlPanel);
}

#include "../../../tomb4/pch.h"
#include "../../../tomb4/legacy_saves.h"
#include "../../../global/types.h"

#include "kayak.h"
#include "jeep.h"   // DoShift / GetCollisionAnim, shared by every vehicle here

#include "../../draw.h"
#include "../../control.h"
#include "../../items.h"
#include "../../collide.h"
#include "../../delstuff.h"
#include "../../laraswim.h"
#include "../../lara.h"
#include "../../laraflar.h"
#include "../../camera.h"
#include "../../effect2.h"
#include "../../effects.h"
#include "../../sphere.h"
#include "../../sound.h"
#include "../../gameflow.h"
#include "../../lara_states.h"
#include "../../objects.h"
#include "../../trng/trng.h"   // NGAddItemMoved (persist the hull's position via chunk 0x8006)

#include "../../../specific/function_stubs.h"
#include "../../../specific/3dmath.h"
#include "../../../specific/input.h"
#include "../../../specific/file.h"   // num_anims
#include "../../trng/trng_whirlpool.h"
#include "../../../tomb4/tomb4plus/t4plus_objects.h"

// ---------------------------------------------------------------------------
// The kayak (slots KAYAK 492 / KAYAK_LARA 493).
//
// This vehicle is NOT in tomb4.exe: the stock engine never touches slot 492 (no
// literal write to objects[492] exists anywhere in the patched-exe listing).
// TRNG installs it at runtime - `Tomb_NextGeneration.dll` 0x1009143f writes
// objects[492].initialise / .draw_routine / .collision and ORs 0x40|0x20|0x08
// into the bitfield word (save_anim | save_flags | save_position), and it sets
// NO control routine: like the minecart, the ride is driven from Lara's own
// control loop (see LaraControl).
//
// What TRNG installs is Tomb Raider 3's kayak, ported. Verified against the
// shipped DLL rather than assumed: its get-in test at 0x100196e0 is TR3's word
// for word - reject unless ACTION is held, the hands are free and Lara is not
// falling (`test [lara+0x15ea], 8`), reject when dx*dx + dz*dz > 130000
// (`cmp edx, 0x1FBD0`), reject a floor at or below -32000, then the two angle
// windows (-8190 < ang < 24570 with 8190 < temp_ang < 24570 -> mount LEFT,
// otherwise 40950 < temp_ang < 57330 -> mount RIGHT). The mount at 0x1001b883
// sets Lara's anim to objects[KAYAK_LARA].anim_index + 3 or + 28 and drops her
// into state 4, and 0x1001bc49 syncs the hull's animation off Lara's with the
// two slots' anim_index difference - the same shape as the boat here.
//
// Coordinates in this file follow the port's other vehicles: TestHeight(item,
// x, z) probes x units to the hull's RIGHT and z units FORWARD.
//
// SAVE COMPATIBILITY: the slot has TRNG's save_position | save_flags |
// save_anim since log 1099 (setup.cpp). Until then it had none, on the
// argument that a kayak's item record is the bare word anyway - it is only
// while the item has no activation bits, and Apache Rapids' very first sector
// (room 82, where Lara starts) activates the kayak: from the level's first
// frame TRNG writes it a whole record (place, animation, flags) and the port
// wrote the word alone. Every save of ours of that level then put Windows out
// of step from the kayak's record on - Lara's own record read as a bare word,
// so she stood in the water in her start room with animation 0 while still
// "on" the hull, and the hull took its animation from hers (log 1099; two
// loads on Windows). A save written before 1099 is read in the old
// layout (NGKayakSlotUsesPre1099Bits, RestoreLevelData's legacy dimensions).
// The parked hull's place also goes into TRNG's COORDINATES chunk (0x8006,
// NGAddItemMoved), which keeps it where no trigger ever activated the hull; a
// mid-ride save is re-seated by RestoreLaraVehicle()/KayakStart(), with the
// ride's state from TRNG's own chunk 0x8041 (log 1097; the port's 0x8462
// before that, still read).
//
// COMPARED WITH THE DLL ROUTINE BY ROUTINE in log 823 (Coyote Creek 2's build,
// the only installed game with a kayak; every address in this file is that
// build's). What TRNG ADDED to TR3's kayak and this file did not have until
// then: the get-in wrapper 0x10019816 (which water Lara may mount from, and
// the OCB's mount modes), its own get-out test 0x1001aa59, the pitch rule on
// the velocity, the OCB's trigger and look bits, TR4's boat ripple.
//
// The kayak's OCB (ITEM+0x2c), as the DLL reads it:
//     1     white-water trail behind the moving hull           (in)
//     2     Lara can JUMP into it from above (rider anim 33); also allows
//           getting out over water of middling depth
//     4     mount and dismount from LAND (rider anims 34 / 35)
//     8     the hull fires HEAVY triggers instead of normal ones
//     0x10  the collision burst
//     0x20  LOOK works while paddling
// All of it is in (log 824 added the two extra mounts and the look). Coyote
// Creek 2's two kayaks are OCB 1, so bits 2, 4, 8, 0x10 and 0x20 have no
// installed level to run in: transcribed, compiled, never exercised.
//
// ERRORS OF THE ORIGINAL that are NOT reproduced (log 823, the port's
// ruling): its wall shift zeroes the caller's saved position (a same-
// sector shift would send the hull to the map's corner; after a centre shift
// the velocity can flip to full reverse); its splash writes TR3's field order
// into TR4's structure; its rapids mist reads entry 0 of its offset table for
// every puff.
// ---------------------------------------------------------------------------

enum KAYAK_STATES {
	KAYAK_STATE_BACK,
	KAYAK_STATE_POSE,
	KAYAK_STATE_LEFT,
	KAYAK_STATE_RIGHT,
	KAYAK_STATE_CLIMBIN,
	KAYAK_STATE_DEATH,
	KAYAK_STATE_FORWARD,
	KAYAK_STATE_ROLL,
	KAYAK_STATE_DROWN,
	KAYAK_STATE_JUMPOUT,
	KAYAK_STATE_TURNL,
	KAYAK_STATE_TURNR,
	KAYAK_STATE_CLIMBIN_R,
	KAYAK_STATE_CLIMBOUT_L,
	KAYAK_STATE_CLIMBOUT_R
};

enum KAYAK_ANIMS {
	KAYAK_ANIM_PADDLE_BACK = 2,
	KAYAK_ANIM_MOUNT_RIGHT = 3,
	KAYAK_ANIM_SETTLE_IN = 4,
	KAYAK_ANIM_DEATH = 5,
	KAYAK_ANIM_DISMOUNT_START = 14,
	KAYAK_ANIM_DISMOUNT_LEFT = 24,
	KAYAK_ANIM_HOLD_LEFT = 26,
	KAYAK_ANIM_HOLD_RIGHT = 27,
	KAYAK_ANIM_MOUNT_LEFT = 28,
	KAYAK_ANIM_DISMOUNT_RIGHT = 32
};

#define KAYAK_COLLIDE_RADIUS 130000     // squared, the DLL's 0x1FBD0
#define KAYAK_MAX_VELOCITY 0x380000
#define KAYAK_MAX_TURN 0x1000000
#define KAYAK_TURN_BRAKE 0x50000
#define KAYAK_VELOCITY_BRAKE 0x8000

int16_t NGKayakSlot() {
	return objects[KAYAK].loaded ? (int16_t)KAYAK : (int16_t)-1;
}

int16_t NGKayakLaraSlot() {
	// Lara's paddling animations live in the companion slot; a wad that ships
	// only the hull has to fall back on it, as the boat does with its extra slot.
	return objects[KAYAK_LARA].loaded ? (int16_t)KAYAK_LARA : NGKayakSlot();
}

static int16_t KayakLaraRelativeAnim() {
	int16_t slot = NGKayakLaraSlot();
	if (slot < 0)
		return 0;

	return (int16_t)(lara_item->anim_number - objects[slot].anim_index);
}

static int16_t KayakRelativeFrame() {
	return (int16_t)(lara_item->frame_number - anims[lara_item->anim_number].frame_base);
}

static void KayakSetLaraAnim(int16_t relative_anim) {
	int16_t slot = NGKayakLaraSlot();
	if (slot < 0)
		return;

	lara_item->anim_number = (int16_t)(objects[slot].anim_index + relative_anim);
	lara_item->frame_number = anims[lara_item->anim_number].frame_base;
}

// The paddle is not an item: it is Lara's RIGHT HAND mesh, taken from the
// KAYAK_LARA object, and her hips and both legs are hidden while she sits in the
// hull so they cannot poke through it. Straight out of the DLL (0x1001b36d for
// the equip, 0x1001b3c0 for the undo):
//
//     lara.mesh_ptrs[LM_RHAND] = meshes[objects[KAYAK_LARA].mesh_index + 20];
//     lara_item->mesh_bits &= 0xFFFFFF80;        // meshes 0..6: hips + both legs
//     ... on the way out, the hand comes back from objects[LARA_SKIN] and
//     lara_item->mesh_bits |= 0x7F;
//
// `+ 20` is `LM_RHAND * 2` in the engine's two-entries-per-mesh indexing.
#define KAYAK_HIDDEN_MESHES 0x7F

static void KayakEquipPaddle(KAYAK_INFO* kayak, int32_t equip) {
	int16_t slot = equip ? NGKayakLaraSlot() : T4PlusGetLaraSkinSlotID();

	if (slot < 0)
		return;

	lara.mesh_ptrs[LM_RHAND] = meshes[objects[slot].mesh_index + LM_RHAND * 2];

	if (equip)
		lara_item->mesh_bits &= ~(uint32_t)KAYAK_HIDDEN_MESHES;
	else
		lara_item->mesh_bits |= KAYAK_HIDDEN_MESHES;

	if (kayak)
		kayak->paddle_equipped = (int8_t)(equip != 0);

	if (T4P_GETENV("T4P_DEBUG_KAYAK")) {
		fprintf(stderr, "KAYAK: paddle %s from slot %d (mesh_index %d) lara mesh_bits=%08x\n",
		        equip ? "ON" : "OFF", (int32_t)slot, (int32_t)objects[slot].mesh_index,
		        (uint32_t)lara_item->mesh_bits);
		fflush(stderr);
	}
}

// Probe the water (or, failing that, the floor) x units right of and z units
// forward from the hull's origin, taking the hull's pitch and roll into account.
static int32_t KayakTestHeight(ITEM_INFO* item, int32_t x, int32_t z, PHD_VECTOR* pos) {
	FLOOR_INFO* floor;
	int32_t s, c, h;
	int16_t room_number;

	s = phd_sin(item->pos.y_rot);
	c = phd_cos(item->pos.y_rot);
	pos->x = item->pos.x_pos + ((x * c + z * s) >> W2V_SHIFT);
	pos->y = item->pos.y_pos + ((x * phd_sin(item->pos.z_rot)) >> W2V_SHIFT) - ((z * phd_sin(item->pos.x_rot)) >> W2V_SHIFT);
	pos->z = item->pos.z_pos + ((z * c - x * s) >> W2V_SHIFT);

	room_number = item->room_number;
	GetFloor(pos->x, pos->y, pos->z, &room_number);
	h = GetWaterHeight(pos->x, pos->y, pos->z, room_number);

	if (h == NO_HEIGHT) {
		room_number = item->room_number;
		floor = GetFloor(pos->x, pos->y, pos->z, &room_number);
		h = GetHeight(floor, pos->x, pos->y, pos->z);

		if (h == NO_HEIGHT)
			return h;
	}

	return h - 5;
}

// The paddle's ripple. TRNG does not make TR3's ripple here but TR4's own boat
// wake (0x1001a98e): SetupRipple(x, the HULL's y, z, -2 - (random & 1), 0) with
// `init` cleared - a full-size ring that only fades - and only while the hull
// lies level and is not falling.
// Nor while a whirlpool pulls the hull under (0x1001aa23).
static void KayakDoRipple(ITEM_INFO* item, int32_t x_offset, int32_t z_offset) {
	RIPPLE_STRUCT* ripple;
	int32_t s, c, x, z, wh;
	int16_t room_number;

	s = phd_sin(item->pos.y_rot);
	c = phd_cos(item->pos.y_rot);
	x = item->pos.x_pos + ((x_offset * c + z_offset * s) >> W2V_SHIFT);
	z = item->pos.z_pos + ((z_offset * c - x_offset * s) >> W2V_SHIFT);

	room_number = item->room_number;
	GetFloor(x, item->pos.y_pos, z, &room_number);
	wh = GetWaterHeight(x, item->pos.y_pos, z, room_number);

	if (wh == NO_HEIGHT || item->pos.x_rot || item->gravity_status || ng_whirl_sinking)
		return;

	ripple = SetupRipple(x, item->pos.y_pos, z, -2 - (GetRandomControl() & 1), 0);

	if (ripple)
		ripple->init = 0;
}

// The values are TR3's, which is what the DLL's eleven words are (0x1001944b) -
// but it stores them one after the other into TR4's structure, which has a pad
// word after each ring, so its middle and outer rings get each other's numbers
// and the outer ring keeps what the last splash left. Not reproduced.
static void KayakSplash(ITEM_INFO* item, int32_t fallspeed, int32_t water) {
	splash_setup.x = item->pos.x_pos;
	splash_setup.y = water;
	splash_setup.z = item->pos.z_pos;
	splash_setup.InnerRad = 128;
	splash_setup.InnerSize = 48;
	splash_setup.InnerRadVel = 160;
	splash_setup.InnerYVel = (int16_t)(-fallspeed << 5);
	splash_setup.MiddleRad = 192;
	splash_setup.MiddleSize = 96;
	splash_setup.MiddleRadVel = 224;
	splash_setup.MiddleYVel = (int16_t)(-fallspeed << 4);
	splash_setup.OuterRad = 256;
	splash_setup.OuterSize = 128;
	splash_setup.OuterRadVel = 272;
	SetupSplash(&splash_setup);
	SplashCount = 16;      // 0x1001951e
}

// May Lara get out to this side? TRNG's own test (0x1001aa59), not TR3's: the
// hull must lie level (pitch and roll within 0x1000) and be at rest; the spot
// is 768 units to the side, through the hull's own joint 0;
//   - over a WATER room (while the hull floats): 500 deep or more always; up
//     to 128 deep only with OCB 4; anything between only with OCB 2;
//   - otherwise (land): only with OCB 4, 768 of headroom, the floor at most 256
//     below and 300 above the hull.
// `lr` is -1 for the STEP LEFT key and +1 for STEP RIGHT, and the DLL puts the
// spot at -lr * 768 on the JOINT's x axis - which is the hull's own left for
// -1: the hull's animation turns its mesh, so the joint's axes are not the
// item's (measured in Coyote Creek 2, log 823: hull heading north, the spot
// for STEP LEFT 725 units to the west). Go through the joint, as the DLL does;
// item-space arithmetic lands on the wrong side. T4P_DEBUG_KAYAK prints it.
// T4P_DEBUG_KAYAK (log 1175): each answer of the get-out test with its reason.
static int32_t KayakGetOutAnswer(int32_t lr, int32_t answer, const char* why, int32_t value) {
	if (T4P_GETENV("T4P_DEBUG_KAYAK")) {
		fprintf(stderr, "KAYAK: getout lr=%d -> %s (%s %d) gc=%u\n", lr, answer ? "YES" : "refused", why, value,
		        (uint32_t)GlobalCounter);
		fflush(stderr);
	}

	return answer;
}

static int32_t KayakCanGetOut(ITEM_INFO* item, int32_t lr) {
	KAYAK_INFO* kayak = (KAYAK_INFO*)item->data;
	PHD_VECTOR vec;
	FLOOR_INFO* floor;
	int32_t h, c, dy, depth;
	int16_t room_number;
	const int32_t ocb = item->trigger_flags;

	if (item->pos.x_rot > 0x1000 || item->pos.x_rot < -0x1000)
		return KayakGetOutAnswer(lr, 0, "pitched, x_rot", item->pos.x_rot);

	if (item->pos.z_rot > 0x1000 || item->pos.z_rot < -0x1000)
		return KayakGetOutAnswer(lr, 0, "rolled, z_rot", item->pos.z_rot);

	if (item->speed || item->gravity_status)
		return KayakGetOutAnswer(lr, 0, item->speed ? "moving, speed" : "falling, gravity", item->speed);

	vec.x = -lr * 768;
	vec.y = 0;
	vec.z = 0;
	GetJointAbsPosition(item, &vec, 0);

	room_number = item->room_number;
	floor = GetFloor(vec.x, vec.y, vec.z, &room_number);

	if (T4P_GETENV("T4P_DEBUG_KAYAK")) {
		fprintf(stderr, "KAYAK: getout lr=%d spot=(%d,%d,%d) hull=(%d,%d,%d) yrot=%d ocb=%d true_water=%d\n", lr,
		        vec.x, vec.y, vec.z, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, (int32_t)item->pos.y_rot,
		        ocb, kayak ? (int32_t)kayak->true_water : -1);
		fflush(stderr);
	}

	if (kayak && kayak->true_water) {
		floor = GetFloor(vec.x, vec.y + 200, vec.z, &room_number);

		if (room[room_number].flags & ROOM_UNDERWATER) {
			depth = GetWaterDepth(vec.x, vec.y + 200, vec.z, room_number);

			if (depth == NO_HEIGHT)
				return KayakGetOutAnswer(lr, 0, "water, no depth", 0);

			depth = abs(depth);

			if (depth >= 500)
				return KayakGetOutAnswer(lr, 1, "deep water, depth", depth);

			if (depth < 129 && (ocb & 4))
				return KayakGetOutAnswer(lr, 1, "shallow water with OCB 4, depth", depth);

			return KayakGetOutAnswer(lr, (ocb & 2) != 0, (ocb & 2) ? "middling water with OCB 2, depth" : "water too shallow without OCB 2, depth", depth);
		}
	}

	h = GetHeight(floor, vec.x, vec.y, vec.z);

	if (h == NO_HEIGHT)
		return KayakGetOutAnswer(lr, 0, "land, a wall", 0);

	dy = item->pos.y_pos - h;
	c = GetCeiling(floor, vec.x, vec.y, vec.z);

	if (item->pos.y_pos - c < 768)
		return KayakGetOutAnswer(lr, 0, "land, headroom", item->pos.y_pos - c);

	if (dy > 256)
		return KayakGetOutAnswer(lr, 0, "land too high, dy", dy);

	if (!(ocb & 4))
		return KayakGetOutAnswer(lr, 0, "land without OCB 4, dy", dy);

	if (dy < -300)
		return KayakGetOutAnswer(lr, 0, "land too low, dy", dy);

	return KayakGetOutAnswer(lr, 1, "land with OCB 4, dy", dy);
}

// ACTION as the get-in tests see it. T4P_DEBUG_KAYAK_GETIN=1 holds it for
// these two tests only - the headless way onto the hull without ACTION in the
// run, which never reaches anything else (log 989).
static bool KayakGetInAction() {
	return (input & IN_ACTION) || T4P_GETENV("T4P_DEBUG_KAYAK_GETIN");
}

// TR3's get-in test (0x100196cd): -1 mount from the hull's left, +1 from its
// right, 0 no. TRNG reaches it for a Lara in the water only - see the wrapper.
static int32_t KayakWaterGetIn(int16_t item_number) {
	ITEM_INFO* item;
	FLOOR_INFO* floor;
	int32_t dx, dz, dist, h;
	int16_t ang, room_number;
	uint16_t temp_ang;

	if (!KayakGetInAction() || lara.gun_status != LG_NO_ARMS || lara_item->gravity_status) {
		if (T4P_GETENV("T4P_DEBUG_KAYAK") && KayakGetInAction()) {
			fprintf(stderr, "KAYAK: getin refused gc=%u action=1 gun_status=%d gravity=%d\n",
			        (uint32_t)GlobalCounter, (int32_t)lara.gun_status, (int32_t)lara_item->gravity_status);
			fflush(stderr);
		}
		return 0;
	}

	item = &items[item_number];
	dx = lara_item->pos.x_pos - item->pos.x_pos;
	dz = lara_item->pos.z_pos - item->pos.z_pos;
	dist = SQUARE(dx) + SQUARE(dz);

	if (dist > KAYAK_COLLIDE_RADIUS)
		return 0;

	room_number = item->room_number;
	floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	h = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

	if (h <= -32000)
		return 0;

	ang = (int16_t)(mGetAngle(lara_item->pos.x_pos, lara_item->pos.z_pos, item->pos.x_pos, item->pos.z_pos) - item->pos.y_rot);
	temp_ang = (uint16_t)(lara_item->pos.y_rot - item->pos.y_rot);

	// The DLL's own windows (0xE002 / 0x5FFA / 0x1FFE / 0x9FF6 / 0xDFF2): 45 and
	// 135 degrees rounded the way NGLE rounds them, not the exact 0x2000/0x6000.
	int32_t side = 0;

	if (ang > -8190 && ang < 24570) {
		if (temp_ang > 8190 && temp_ang < 24570)
			side = -1;
	} else {
		if (temp_ang > 40950 && temp_ang < 57330)
			side = 1;
	}

	if (T4P_GETENV("T4P_DEBUG_KAYAK")) {
		fprintf(stderr, "KAYAK: getin item=%d dist=%d (max %d) floor=%d ang=%d temp_ang=%u -> side=%d"
		        " | lara=(%d,%d,%d) r%d yrot=%d | kayak=(%d,%d,%d) r%d yrot=%d\n",
		        (int32_t)item_number, dist, (int32_t)KAYAK_COLLIDE_RADIUS, h, (int32_t)ang,
		        (uint32_t)temp_ang, side,
		        lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos,
		        (int32_t)lara_item->room_number, (int32_t)lara_item->pos.y_rot,
		        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
		        (int32_t)item->room_number, (int32_t)item->pos.y_rot);
		fflush(stderr);
	}

	return side;
}

// The DLL's distance for these tests is the larger of |dx| and |dz| from Lara
// (0x1001370e).
static int32_t KayakLaraAxisDistance(int32_t x, int32_t z) {
	const int32_t dx = abs(x - lara_item->pos.x_pos);
	const int32_t dz = abs(z - lara_item->pos.z_pos);

	return dx > dz ? dx : dz;
}

// 0x1001952c: the extra mounts need rider animations the stock kayak set does
// not have. The DLL counts the rider slot's animations against the next slot's
// first and logs "MISSING ANIMATION GO IN: n".
static int32_t KayakRiderAnimMissing(int32_t relative_anim) {
	const int16_t slot = NGKayakLaraSlot();

	if (slot < 0)
		return 1;

	const int32_t end = (slot + 1 < NUMBER_OBJECTS && objects[slot + 1].loaded) ? objects[slot + 1].anim_index : num_anims;

	if (objects[slot].anim_index + relative_anim < end)
		return 0;

	Log(1, "Kayak: MISSING ANIMATION GO IN: %d (the rider slot has %d animations)", relative_anim,
	    end - objects[slot].anim_index);
	return 1;
}

// OCB 4, the mount from LAND (0x1001958f). side 0: Lara stands at (-280, 0, 200)
// of the hull's joint 0 with the hull turned half round, facing its heading
// + 0x4000, rider animation 34; side 1: (255, 0, 200), heading - 0x4000,
// animation 35. She must be within 64 of the spot and 0x800 of the facing; she
// is then put on the spot.
static int32_t KayakLandGetIn(ITEM_INFO* l, ITEM_INFO* item, int32_t side) {
	PHD_VECTOR vec;
	const int16_t target = (int16_t)(item->pos.y_rot + (side ? -0x4000 : 0x4000));

	// As the DLL computes it: the difference of the two sign-extended words,
	// its magnitude cut to a word again.
	if ((int16_t)abs((int32_t)l->pos.y_rot - (int32_t)target) > 0x800)
		return 0;

	vec.x = side ? 255 : -280;
	vec.y = 0;
	vec.z = 200;
	item->pos.y_rot += 0x7FFF;
	GetJointAbsPosition(item, &vec, 0);
	item->pos.y_rot -= 0x7FFF;

	// 0x100651f1: the straight-line distance, in floating point.
	{
		const double dx = (double)l->pos.x_pos - (double)vec.x;
		const double dz = (double)l->pos.z_pos - (double)vec.z;

		if ((int32_t)sqrt(dx * dx + dz * dz) > 64)
			return 0;
	}

	l->pos.x_pos = vec.x;
	l->pos.z_pos = vec.z;
	l->pos.y_rot = target;

	const int32_t anim = side ? 35 : 34;

	return KayakRiderAnimMissing(anim) ? 0 : anim;
}

// TRNG's get-in (0x10019816). Returns the rider animation to start, relative to
// the rider slot, or 0:
//    3 / 28  from the water, right / left (TR3's test) - Lara on the SURFACE,
//            or wading with the hull 500 or more above her feet;
//    33      OCB 2: Lara FALLS onto the hull - touching it, at or above it,
//            within 250 of joint 0's (0, 0, 80), facing within 0x1000 of its
//            heading;
//    34 / 35 OCB 4: from LAND - standing still (animation 103, state 2), or
//            wading up to 128 deep, within 128 of the hull's height.
static int32_t KayakCheckGetIn(int16_t item_number, COLL_INFO* coll) {
	ITEM_INFO* item = &items[item_number];
	ITEM_INFO* l = lara_item;
	const int32_t ocb = item->trigger_flags;

	if (lara.gun_status != LG_NO_ARMS)
		return 0;

	if (KayakLaraAxisDistance(item->pos.x_pos, item->pos.z_pos) > 800)
		return 0;

	if (l->gravity_status) {
		PHD_VECTOR vec;

		if (!(ocb & 2))
			return 0;

		vec.x = 0;
		vec.y = 0;
		vec.z = 80;
		GetJointAbsPosition(item, &vec, 0);

		const int32_t dist = KayakLaraAxisDistance(vec.x, vec.z);
		const int32_t dy = item->pos.y_pos - l->pos.y_pos;
		const int16_t dyaw = (int16_t)((int32_t)item->pos.y_rot - (int32_t)l->pos.y_rot);

		if (dyaw < -0x1000 || dyaw > 0x1000)
			return 0;

		if (TestBoundsCollide(item, l, coll->radius)) {
			if (dy < 0 || dist > 250)
				return 0;

			l->pos.x_pos = vec.x;
			l->pos.z_pos = vec.z;
			l->pos.y_rot = item->pos.y_rot;
			l->pos.x_rot = item->pos.x_rot;
			l->pos.z_rot = item->pos.z_rot;
			return KayakRiderAnimMissing(33) ? 0 : 33;
		}
		// not touching: the DLL goes on to the ACTION tests below
	}

	if (!KayakGetInAction())
		return 0;

	const int32_t ws = lara.water_status;
	const int32_t feet = l->pos.y_pos - item->pos.y_pos;

	if (ws == LW_ABOVE_WATER || (ws == LW_WADE && feet < 129)) {
		if (!(ocb & 4) || l->speed)
			return 0;

		if (l->anim_number != LARA_ANIM_BREATH || l->current_anim_state != AS_STOP)
			return 0;

		if (abs(feet) > 128)
			return 0;

		const int32_t anim = KayakLandGetIn(l, item, 0);

		return anim ? anim : KayakLandGetIn(l, item, 1);
	}

	if (ws == LW_SURFACE || ws == LW_WADE) {
		if (ws == LW_WADE && feet < 500)
			return 0;

		const int32_t side = KayakWaterGetIn(item_number);

		return side < 0 ? KAYAK_ANIM_MOUNT_LEFT : side > 0 ? KAYAK_ANIM_MOUNT_RIGHT : 0;
	}

	if (T4P_GETENV("T4P_DEBUG_KAYAK")) {
		fprintf(stderr, "KAYAK: getin refused gc=%u water_status=%d (under water)\n", (uint32_t)GlobalCounter, ws);
		fflush(stderr);
	}

	return 0;
}

void InitialiseKayak(int16_t item_number) {
	ITEM_INFO* item;
	KAYAK_INFO* kayak;

	item = &items[item_number];
	kayak = (KAYAK_INFO*)game_malloc(sizeof(KAYAK_INFO));
	item->data = kayak;
	kayak->turn_rot = 0;
	kayak->velocity = 0;
	kayak->front_fallspeed = 0;
	kayak->left_fallspeed = 0;
	kayak->right_fallspeed = 0;
	kayak->water = item->pos.y_pos;
	kayak->old_pos.x = item->pos.x_pos;
	kayak->old_pos.y = item->pos.y_pos;
	kayak->old_pos.z = item->pos.z_pos;
	kayak->stroke_count = 0;
	kayak->frame2_latched = 0;
	kayak->turn = 0;
	kayak->forward = 0;
	kayak->true_water = 1;
	kayak->paddle_equipped = 0;
	kayak->mist_counter = 0;

	// T4P_DEBUG_KAYAK_OCB=<n>: give every kayak this OCB - the only way to run
	// the modes no installed level sets (log 824).
	if (const char* ocb = T4P_GETENV("T4P_DEBUG_KAYAK_OCB")) {
		item->trigger_flags = (int16_t)atoi(ocb);
		fprintf(stderr, "KAYAK: item %d OCB forced to %d\n", (int32_t)item_number, (int32_t)item->trigger_flags);
		fflush(stderr);
	}

	// The parked hull stands on its animation 16 (0x1001b83f -> 0x100496b9).
	{
		const int16_t slot = item->object_number;
		const int16_t rider = NGKayakLaraSlot();

		if (rider != slot && objects[rider].anim_index - objects[slot].anim_index > 16) {
			item->anim_number = (int16_t)(objects[slot].anim_index + 16);
			item->frame_number = anims[item->anim_number].frame_base;
			item->current_anim_state = anims[item->anim_number].current_anim_state;
		}
	}
}

void KayakCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	ITEM_INFO* item;
	KAYAK_INFO* kayak;
	int32_t lr;

	if (l->hit_points < 0 || lara.vehicle != NO_ITEM)
		return;

	lr = KayakCheckGetIn(item_number, coll);

	if (!lr) {
		coll->enable_baddie_push = true;

		// TRNG clears tomb4's `TestWorkingOnMoveables` around this call
		// (0x1001b9f2 / 0x1001ba07), and that is not decoration: while the flag
		// is set, `ItemNewRoom` only QUEUES a room change. `ItemPushLara` ends
		// with `UpdateLaraRoom(l, -10)`, which for a surface-swimming Lara always
		// resolves the room ABOVE the water; `LaraSurface` undoes it two calls
		// later with its own `UpdateLaraRoom(item, 100)`. Deferred, the undo
		// looks at a room that has not changed yet, finds nothing to do, and the
		// queued flip is applied after it - so Lara brushing the hull ends the
		// frame in the air room, drops out of the swim state and falls back in.
		// Immediate, the pair cancels, which is what the original does.
		const bool saved_item_loop = InItemControlLoop;
		InItemControlLoop = false;

		int32_t before_y = l->pos.y_pos;
		int16_t before_room = l->room_number;

		ObjectCollision(item_number, l, coll);

		InItemControlLoop = saved_item_loop;

		if (T4P_GETENV("T4P_DEBUG_KAYAK")) {
			fprintf(stderr, "KAYAK: push gc=%u input=%08x lara=(%d,%d,%d) room %d->%d water_status=%d y %d->%d anim=%d state=%d fall=%d\n",
			        (uint32_t)GlobalCounter, (uint32_t)input, l->pos.x_pos, l->pos.y_pos, l->pos.z_pos,
			        (int32_t)before_room, (int32_t)l->room_number, (int32_t)lara.water_status, before_y, l->pos.y_pos,
			        (int32_t)l->anim_number, (int32_t)l->current_anim_state, (int32_t)l->fallspeed);
			fflush(stderr);
		}

		return;
	}

	lara.vehicle = item_number;
	item = &items[item_number];
	kayak = (KAYAK_INFO*)item->data;

	// Persist the hull's position across saves; see the SAVE COMPATIBILITY note.
	NGAddItemMoved(item_number);

	if (lara.gun_type == WEAPON_FLARE) {
		CreateFlare(FLARE_ITEM, 0);
		undraw_flare_meshes();
		lara.flare_control_left = 0;
		lara.gun_type = WEAPON_NONE;
		lara.request_gun_type = WEAPON_NONE;
		lara.flare_age = 0;
	}

	// The DLL leaves lara.gun_status alone: it is LG_NO_ARMS (the get-in asks
	// for that) until the dismount writes LG_NO_ARMS again. Weapons stay away
	// because the ride returns before LaraGun, there as here. Until log 824
	// this port set LG_HANDS_BUSY, TR3's way - which would also stop the torso
	// following the head in the OCB 0x20 look.
	KayakSetLaraAnim((int16_t)lr);
	l->current_anim_state = KAYAK_STATE_CLIMBIN;
	l->goal_anim_state = KAYAK_STATE_CLIMBIN;
	lara.water_status = LW_ABOVE_WATER;
	l->pos.x_pos = item->pos.x_pos;
	l->pos.y_pos = item->pos.y_pos;
	l->pos.z_pos = item->pos.z_pos;
	l->pos.x_rot = 0;
	l->pos.y_rot = item->pos.y_rot;
	l->pos.z_rot = 0;
	l->gravity_status = 0;
	l->speed = 0;
	l->fallspeed = 0;

	if (l->room_number != item->room_number)
		ItemNewRoom(lara.item_number, item->room_number);

	// 0x1001b9cf: her first frame is taken at once.
	AnimateItem(l);

	// The DLL resets the water level and the flags byte (stroke count, oar) and
	// nothing else: a hull left while it still glided keeps that velocity.
	if (kayak) {
		kayak->water = item->pos.y_pos;
		kayak->stroke_count = 0;
		kayak->frame2_latched = 0;
		kayak->paddle_equipped = 0;
	}

	// The mount ends here (0x1001b9cf..0x1001b9ea: ItemNewRoom, AnimateItem,
	// the water level and the flags byte). The port used to add the hull to
	// the active items and mark it ITEM_ACTIVE, from TR3's routine; the DLL
	// does neither - the hull has no control routine, so all that did was set
	// IFL_TRIGGERED and the status, which a TRNG condition on the item reads
	// (log 989, open list 27a).
}

// --- mid-ride save/restore (TRNG's chunk 0x8041; the port's 0x8462 before) --
// The KAYAK_INFO lives in a game_malloc'd block the item stream does not save,
// so without this a save taken mid-paddle reloaded at a dead stop in the middle
// of a rapid - the current would take her wherever it liked before the first
// stroke landed.
//
// TRNG saves the same thing (log 1097): while Lara sits in a kayak it copies the
// hull's data block whole - 0x2E bytes, TR3's KAYAKINFO - into NGTAG_KAYAK_EXTRA_DATA
// 0x8041 (Paolone's source: PreparaDatiKayak, `*pVehicleIndex` and slot 492; a
// savegame and a hub block), and on a load copies it back into the data block of
// the item Lara's saved vehicle names, at the end of the load. Its layout, as
// the DLL of Coyote Creek 2 uses it (InitialiseKayak 0x1001b7ae, the input
// routine 0x1001ae40.., the dynamics 0x1001a4fd.., the paddle 0x1001b363 /
// 0x1001b3ba, the mount's end 0x1001b9d7):
//     +0x00 int32 velocity (16.16)       +0x04 int32 turn rate (16.16)
//     +0x08 int32 front fall speed       +0x0C int32 left    +0x10 int32 right
//     +0x14 int32 the water level        +0x18 the hull's place at the frame's
//     start (x, y, z int32, x / y / z rotation int16)
//     +0x2A int8 turn   +0x2B int8 forward   +0x2C int8 true water
//     +0x2D flags: 0x80 = the oar in Lara's hand (no other bit is used)
// The stroke counter and its latch are a DLL global (0x101745f0) and the white
// water's countdown is TRNG's too: neither is in the record, so both start at 0
// after a load, as on Windows.
static KAYAK_INFO ng_restore_kayak;
static int16_t ng_restore_kayak_item = -1;   // NG_KAYAK_LARAS_VEHICLE: whatever hull Lara's saved vehicle names

#define NG_KAYAK_LARAS_VEHICLE (-2)

static void PutLE32(uint8_t* p, int32_t v) {
	const uint32_t u = (uint32_t)v;
	p[0] = (uint8_t)u;
	p[1] = (uint8_t)(u >> 8);
	p[2] = (uint8_t)(u >> 16);
	p[3] = (uint8_t)(u >> 24);
}

static int32_t GetLE32(const uint8_t* p) {
	return (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
}

int32_t NGKayakWriteTRNGRecord(uint8_t* out) {
	int16_t item_index;
	KAYAK_INFO k;

	if (!NGKayakGetRideState(&item_index, &k))
		return 0;

	const ITEM_INFO* item = &items[item_index];
	memset(out, 0, NG_KAYAK_TRNG_RECORD_SIZE);
	PutLE32(out + 0x00, k.velocity);
	PutLE32(out + 0x04, k.turn_rot);
	PutLE32(out + 0x08, k.front_fallspeed);
	PutLE32(out + 0x0C, k.left_fallspeed);
	PutLE32(out + 0x10, k.right_fallspeed);
	PutLE32(out + 0x14, k.water);
	// The port keeps the frame start's place, not its rotation: the hull's own
	// stands in for it. The DLL copies the whole place in at each frame's start
	// (0x1001a329) and reads back x, y, z only (the wall shift, 0x1001a8c0).
	PutLE32(out + 0x18, k.old_pos.x);
	PutLE32(out + 0x1C, k.old_pos.y);
	PutLE32(out + 0x20, k.old_pos.z);
	const int16_t rot[3] = { item->pos.x_rot, item->pos.y_rot, item->pos.z_rot };
	for (int32_t i = 0; i < 3; i++) {
		out[0x24 + 2 * i] = (uint8_t)((uint16_t)rot[i]);
		out[0x25 + 2 * i] = (uint8_t)((uint16_t)rot[i] >> 8);
	}
	out[0x2A] = (uint8_t)k.turn;
	out[0x2B] = (uint8_t)k.forward;
	out[0x2C] = (uint8_t)k.true_water;
	out[0x2D] = k.paddle_equipped ? 0x80 : 0;
	return 1;
}

void NGKayakReadTRNGRecord(const uint8_t* in) {
	KAYAK_INFO k = {};
	k.velocity = GetLE32(in + 0x00);
	k.turn_rot = GetLE32(in + 0x04);
	k.front_fallspeed = GetLE32(in + 0x08);
	k.left_fallspeed = GetLE32(in + 0x0C);
	k.right_fallspeed = GetLE32(in + 0x10);
	k.water = GetLE32(in + 0x14);
	k.old_pos.x = GetLE32(in + 0x18);
	k.old_pos.y = GetLE32(in + 0x1C);
	k.old_pos.z = GetLE32(in + 0x20);
	k.turn = (int8_t)in[0x2A];
	k.forward = (int8_t)in[0x2B];
	k.true_water = (int8_t)in[0x2C];
	k.paddle_equipped = (in[0x2D] & 0x80) ? 1 : 0;
	// TRNG takes the record for the hull Lara's saved vehicle names, whichever
	// item that is (zPatchesTomb4.cpp, after GT_AFTER_RELOADING_VARIABLES).
	NGKayakSetRestoreState(NG_KAYAK_LARAS_VEHICLE, &k);
}

int32_t NGKayakGetRideState(int16_t* item_index, KAYAK_INFO* out) {
	if (NGKayakSlot() < 0 || lara.vehicle == NO_ITEM)
		return 0;

	if (lara.vehicle < 0 || lara.vehicle >= level_items)
		return 0;

	ITEM_INFO* item = &items[lara.vehicle];

	if (item->object_number != NGKayakSlot() || !item->data)
		return 0;

	*item_index = lara.vehicle;
	*out = *(KAYAK_INFO*)item->data;
	return 1;
}

void NGKayakSetRestoreState(int16_t item_index, const KAYAK_INFO* in) {
	ng_restore_kayak_item = item_index;
	ng_restore_kayak = *in;
}

#if T4P_LEGACY_SAVES
// A save written before log 1099 holds the kayak's record without the slot's
// three save bits (see the head of this file). RestoreLevelData asks whether
// the level has a kayak with them, and reads with them off when only that
// parses.
bool NGKayakHasPre1099Question(int32_t level_items) {
	const OBJECT_INFO* obj = &objects[KAYAK];
	// T4P_DEBUG_KAYAK_AS_WINDOWS: read such a save as Windows does, in TRNG's layout.
	if (!obj->loaded || !obj->save_position || !obj->save_flags || !obj->save_anim || NGKayakAsWindows())
		return false;

	for (int32_t i = 0; i < level_items; i++) {
		if (items[i].object_number == KAYAK)
			return true;
	}

	return false;
}

void NGKayakSlotUsesPre1099Bits(bool old) {
	OBJECT_INFO* obj = &objects[KAYAK];
	if (!obj->loaded)
		return;

	obj->save_position = old ? 0 : 1;
	obj->save_flags = old ? 0 : 1;
	obj->save_anim = old ? 0 : 1;
}
#endif

// T4P_DEBUG_KAYAK_AS_WINDOWS=1 (log 1098) - a DIAGNOSTIC, never for play: the
// kayak as Coyote Creek 2's DLL runs it, to see on the Mac what a save does on
// Windows. TRNG's eight probes alone, the wall shift with its error (above), and
// a load as the DLL's: nothing re-seats the hull under Lara - it stays where
// chunk 0x8006 put it, with 0x8006's rotations in TRNG's order whatever block
// wrote them - and the 46 bytes of 0x8041 are copied into its data block
// (0x1009ce23), with no KayakStart. Since log 1099 a save from before 1099 is
// also read as Windows reads it: the kayak's record in TRNG's layout, no heal.
bool NGKayakAsWindows() {
	return T4P_GETENV("T4P_DEBUG_KAYAK_AS_WINDOWS") != NULL;
}

bool NGKayakRestoreAsWindows(ITEM_INFO* item) {
	if (!NGKayakAsWindows() || !item->data)
		return false;

	const bool waiting = ng_restore_kayak_item == (int16_t)(item - items) ||
	                     (ng_restore_kayak_item == NG_KAYAK_LARAS_VEHICLE && lara.vehicle == (int16_t)(item - items));
	if (waiting) {
		*(KAYAK_INFO*)item->data = ng_restore_kayak;
		ng_restore_kayak_item = -1;
	}

	fprintf(stderr, "KAYAK: AS WINDOWS - item %d left as 0x8006 put it (%d,%d,%d) room %d yrot %d xrot %d speed %d; "
	        "0x8041 %s\n", (int32_t)(item - items), item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
	        (int32_t)item->room_number, (int32_t)item->pos.y_rot, (int32_t)item->pos.x_rot, (int32_t)item->speed,
	        waiting ? "copied into its data" : "not in the save");
	fflush(stderr);
	return true;
}

// The state a save handed over is for THAT load. KayakStart takes it when the
// save also seats Lara in the hull; when it does not (a chunk without the
// ride, a level entered through the hub) it used to wait - for the next
// kayak, in any level, that happened to have the same item number. Called at
// every level setup, which runs before a save is read (log 774).
void NGKayakDiscardRestoreState() {
	if (ng_restore_kayak_item != -1 && T4P_GETENV("T4P_DEBUG_KAYAK")) {
		fprintf(stderr, "KAYAK: level %d set up - the ride state a save left for item %d was never taken, dropped\n",
		        (int32_t)gfCurrentLevel, (int32_t)ng_restore_kayak_item);
		fflush(stderr);
	}
	ng_restore_kayak_item = -1;
}

// Re-seat Lara after a load (savegame.cpp's RestoreLaraVehicle) - the hull is
// already round her by then, so only the ride's own state needs rebuilding.
void KayakStart(ITEM_INFO* item, ITEM_INFO* l) {
	KAYAK_INFO* kayak = (KAYAK_INFO*)item->data;

	if (!kayak)
		return;

	// RestoreLaraVehicle calls this for the hull Lara's saved vehicle names.
	const bool resumed = ng_restore_kayak_item == (int16_t)(item - items) ||
	                     (ng_restore_kayak_item == NG_KAYAK_LARAS_VEHICLE && lara.vehicle == (int16_t)(item - items));

	if (T4P_GETENV("T4P_DEBUG_KAYAK")) {
		fprintf(stderr, "KAYAK: start on item %d - %s (a save's state waits for item %d; -2 = Lara's vehicle)\n",
		        (int32_t)(item - items), resumed ? "resumed from the save" : "fresh", (int32_t)ng_restore_kayak_item);
		fflush(stderr);
	}

	bool paddle = true;

	if (resumed) {
		// A save written mid-ride: resume with the paddling state it had.
		*kayak = ng_restore_kayak;
		ng_restore_kayak_item = -1;
		item->speed = (int16_t)(kayak->velocity >> 16);
		// The oar as the save had it (log 1097): early in the climb-in it is not
		// in her hand yet, and late in the climb-out it is back on the hull.
		// Putting it in her hand there showed it, and hid her legs, for the
		// rest of the stand-up (the dismount's end takes it back here; TRNG's
		// takes it back only at frame 27 of the stand-up, with the flag set).
		paddle = kayak->paddle_equipped != 0;
	} else {
		kayak->velocity = 0;
		kayak->turn_rot = 0;
		kayak->front_fallspeed = 0;
		kayak->left_fallspeed = 0;
		kayak->right_fallspeed = 0;
		kayak->water = item->pos.y_pos;
		kayak->turn = 0;
		kayak->forward = 0;
		item->speed = 0;
		item->fallspeed = 0;
	}

	kayak->old_pos.x = item->pos.x_pos;
	kayak->old_pos.y = item->pos.y_pos;
	kayak->old_pos.z = item->pos.z_pos;
	lara.gun_status = LG_NO_ARMS;      // as the DLL's ride has it; older saves carry LG_HANDS_BUSY

	// She is seated in the restored save, so the oar belongs in her hand and
	// her legs stay hidden - the equip frame went by before the save was made.
	// A save with no record of the ride (written before the port saved one, or a
	// Windows save without 0x8041) leaves that to be assumed.
	kayak->paddle_equipped = 0;
	if (paddle)
		KayakEquipPaddle(kayak, 1);
}

static void KayakUserInput(ITEM_INFO* item, ITEM_INFO* l, KAYAK_INFO* kayak) {
	int16_t anim, frame;

	if (l->hit_points <= 0 && l->current_anim_state != KAYAK_STATE_DEATH) {
		KayakSetLaraAnim(KAYAK_ANIM_DEATH);
		l->current_anim_state = KAYAK_STATE_DEATH;
		l->goal_anim_state = KAYAK_STATE_DEATH;
	}

	anim = KayakLaraRelativeAnim();
	frame = KayakRelativeFrame();

	switch (l->current_anim_state) {
		case KAYAK_STATE_BACK:
			if (!(input & IN_BACK))
				l->goal_anim_state = KAYAK_STATE_POSE;

			if (anim == KAYAK_ANIM_PADDLE_BACK) {
				if (frame == 8) {
					kayak->turn_rot += 0x800000;
					kayak->velocity -= 0x180000;
				}

				if (frame == 31) {
					kayak->turn_rot -= 0x800000;
					kayak->velocity -= 0x180000;
				}

				if (frame < 15 && (frame & 1))
					KayakDoRipple(item, 384, -128);
				else if (frame >= 20 && frame <= 34 && (frame & 1))
					KayakDoRipple(item, -384, -128);
			}

			break;

		case KAYAK_STATE_POSE:
			// Dismount: WALK plus a STEP key, with no current running and the
			// hull at rest - decoded at 0x1001ad96 (`test al,0x80` = IN_WALK,
			// then the three current words, then `test ax,0x400` / `0x800`).
			// While WALK is held nothing else in this state responds, exactly
			// as the original's `else if` chain has it.
			// Not inside a whirlpool (0x1001adc0).
			if (input & IN_WALK && (input & (IN_LSTEP | IN_RSTEP)) && (lara.current_active || lara.current_xvel || lara.current_zvel || ng_whirl_caught) &&
			        T4P_GETENV("T4P_DEBUG_KAYAK")) {
				fprintf(stderr, "KAYAK: getout refused (%s: current=(%d,%d,act %d)) gc=%u\n", ng_whirl_caught ? "whirlpool" : "a current runs",
				        (int32_t)lara.current_xvel, (int32_t)lara.current_zvel, (int32_t)lara.current_active, (uint32_t)GlobalCounter);
				fflush(stderr);
			}

			if (input & IN_WALK && !lara.current_active && !lara.current_xvel && !lara.current_zvel && !ng_whirl_caught) {
				if (input & IN_LSTEP && KayakCanGetOut(item, -1)) {
					l->goal_anim_state = KAYAK_STATE_JUMPOUT;
					l->required_anim_state = KAYAK_STATE_CLIMBOUT_L;
				} else if (input & IN_RSTEP && KayakCanGetOut(item, 1)) {
					l->goal_anim_state = KAYAK_STATE_JUMPOUT;
					l->required_anim_state = KAYAK_STATE_CLIMBOUT_R;
				}
			} else if (input & IN_FORWARD) {
				l->goal_anim_state = KAYAK_STATE_RIGHT;
				kayak->turn = 0;
				kayak->forward = 1;
			} else if (input & IN_BACK) {
				l->goal_anim_state = KAYAK_STATE_BACK;
			} else if (input & IN_LEFT) {
				l->goal_anim_state = KAYAK_STATE_LEFT;
				kayak->turn = kayak->velocity ? 0 : 1;
				kayak->forward = 0;
			} else if (input & IN_RIGHT) {
				l->goal_anim_state = KAYAK_STATE_RIGHT;
				kayak->turn = kayak->velocity ? 0 : 1;
				kayak->forward = 0;
			} else if (input & IN_LSTEP && input & IN_WALK) {
				// WALK is in this test in the original too (0x1001aea4), which
				// is why the pivot-left is only reachable while a current is
				// running - the dismount branch above swallows WALK otherwise.
				// The pivot-right below asks for no such thing. Asymmetric, and
				// faithful: do not "fix" it.
				if (kayak->velocity || lara.current_xvel || lara.current_zvel)
					l->goal_anim_state = KAYAK_STATE_TURNL;
			} else if (input & IN_RSTEP) {
				if (kayak->velocity || lara.current_xvel || lara.current_zvel)
					l->goal_anim_state = KAYAK_STATE_TURNR;
			}

			break;

		case KAYAK_STATE_LEFT:
			if (!kayak->forward) {
				if (!(input & IN_LEFT))
					l->goal_anim_state = KAYAK_STATE_POSE;
			} else {
				if (!frame) {
					kayak->frame2_latched = 0;
					kayak->stroke_count = 0;
				}

				if (frame == 2 && !kayak->frame2_latched) {
					kayak->frame2_latched = 1;
					kayak->stroke_count++;
				} else if (frame > 2)
					kayak->frame2_latched = 0;

				if (!(input & IN_FORWARD))
					l->goal_anim_state = KAYAK_STATE_POSE;
				else if (!(input & IN_LEFT))
					l->goal_anim_state = KAYAK_STATE_RIGHT;
				else if (kayak->stroke_count >= 2)
					l->goal_anim_state = KAYAK_STATE_RIGHT;
			}

			if (frame == 7) {
				if (kayak->forward) {
					kayak->turn_rot -= 0x800000;

					if (kayak->turn_rot < -KAYAK_MAX_TURN)
						kayak->turn_rot = -KAYAK_MAX_TURN;

					kayak->velocity += 0x180000;
				} else if (kayak->turn) {
					kayak->turn_rot -= KAYAK_MAX_TURN;

					if (kayak->turn_rot < -KAYAK_MAX_TURN)
						kayak->turn_rot = -KAYAK_MAX_TURN;
				} else {
					kayak->turn_rot -= 0xC00000;

					if (kayak->turn_rot < -0xC00000)
						kayak->turn_rot = -0xC00000;

					kayak->velocity += 0x100000;
				}
			}

			if (frame > 6 && frame < 24 && (frame & 1))
				KayakDoRipple(item, -384, -64);

			break;

		case KAYAK_STATE_RIGHT:
			if (!kayak->forward) {
				if (!(input & IN_RIGHT))
					l->goal_anim_state = KAYAK_STATE_POSE;
			} else {
				if (!frame) {
					kayak->frame2_latched = 0;
					kayak->stroke_count = 0;
				}

				if (frame == 2 && !kayak->frame2_latched) {
					kayak->frame2_latched = 1;
					kayak->stroke_count++;
				} else if (frame > 2)
					kayak->frame2_latched = 0;

				if (!(input & IN_FORWARD))
					l->goal_anim_state = KAYAK_STATE_POSE;
				else if (!(input & IN_RIGHT))
					l->goal_anim_state = KAYAK_STATE_LEFT;
				else if (kayak->stroke_count >= 2)
					l->goal_anim_state = KAYAK_STATE_LEFT;
			}

			if (frame == 7) {
				if (kayak->forward) {
					kayak->turn_rot += 0x800000;

					if (kayak->turn_rot > KAYAK_MAX_TURN)
						kayak->turn_rot = KAYAK_MAX_TURN;

					kayak->velocity += 0x180000;
				} else if (kayak->turn) {
					kayak->turn_rot += KAYAK_MAX_TURN;

					if (kayak->turn_rot > KAYAK_MAX_TURN)
						kayak->turn_rot = KAYAK_MAX_TURN;
				} else {
					kayak->turn_rot += 0xC00000;

					if (kayak->turn_rot > 0xC00000)
						kayak->turn_rot = 0xC00000;

					kayak->velocity += 0x100000;
				}
			}

			if (frame > 6 && frame < 24 && (frame & 1))
				KayakDoRipple(item, 384, -64);

			break;

		case KAYAK_STATE_CLIMBIN:
			// Frame 24 of the settle-in animation is where the oar appears
			// (0x1001b345: anim_index + 4, frame 0x18, paddle flag clear).
			if (anim == KAYAK_ANIM_SETTLE_IN && frame == 24 && !kayak->paddle_equipped)
				KayakEquipPaddle(kayak, 1);

			break;

		case KAYAK_STATE_JUMPOUT:
			// ...and frame 27 of the stand-up is where it goes away again
			// (0x1001b3a4: anim_index + 14, frame 0x1b).
			if (anim == KAYAK_ANIM_DISMOUNT_START && frame == 27 && kayak->paddle_equipped)
				KayakEquipPaddle(kayak, 0);

			l->goal_anim_state = l->required_anim_state;
			break;

		case KAYAK_STATE_TURNL:
			if (!(input & IN_LSTEP) || (!kayak->velocity && !lara.current_xvel && !lara.current_zvel)) {
				l->goal_anim_state = KAYAK_STATE_POSE;
			} else if (anim == KAYAK_ANIM_HOLD_LEFT) {
				if (kayak->velocity >= 0) {
					kayak->turn_rot -= 0x200000;

					if (kayak->turn_rot < -KAYAK_MAX_TURN)
						kayak->turn_rot = -KAYAK_MAX_TURN;

					kayak->velocity -= KAYAK_VELOCITY_BRAKE;

					if (kayak->velocity < 0)
						kayak->velocity = 0;
				}

				if (kayak->velocity < 0) {
					kayak->velocity += KAYAK_VELOCITY_BRAKE;
					kayak->turn_rot += 0x200000;

					if (kayak->velocity > 0)
						kayak->velocity = 0;
				}

				if (!(wibble & 3))
					KayakDoRipple(item, -256, -256);
			}

			break;

		case KAYAK_STATE_TURNR:
			if (!(input & IN_RSTEP) || (!kayak->velocity && !lara.current_xvel && !lara.current_zvel)) {
				l->goal_anim_state = KAYAK_STATE_POSE;
			} else if (anim == KAYAK_ANIM_HOLD_RIGHT) {
				if (kayak->velocity >= 0) {
					kayak->turn_rot += 0x200000;

					if (kayak->turn_rot > KAYAK_MAX_TURN)
						kayak->turn_rot = KAYAK_MAX_TURN;

					kayak->velocity -= KAYAK_VELOCITY_BRAKE;

					if (kayak->velocity < 0)
						kayak->velocity = 0;
				}

				if (kayak->velocity < 0) {
					kayak->velocity += KAYAK_VELOCITY_BRAKE;
					kayak->turn_rot -= 0x200000;

					if (kayak->velocity > 0)
						kayak->velocity = 0;
				}

				if (!(wibble & 3))
					KayakDoRipple(item, 256, -256);
			}

			break;

		case KAYAK_STATE_CLIMBOUT_L:
		case KAYAK_STATE_CLIMBOUT_R: {
			int32_t left = l->current_anim_state == KAYAK_STATE_CLIMBOUT_L;

			// 0x1001b3ff / 0x1001b46a: frame 83 of the side's own animation, and
			// the spot is (0, 350, 500) from Lara's joint 2 as she was last DRAWN
			// (the exe's GetLaraJointPos, 0x41D890). The end of the animation is
			// this port's guard for a shorter one.
			if ((anim == (left ? KAYAK_ANIM_DISMOUNT_LEFT : KAYAK_ANIM_DISMOUNT_RIGHT) && frame == 83) ||
			        ((anim == KAYAK_ANIM_DISMOUNT_LEFT || anim == KAYAK_ANIM_DISMOUNT_RIGHT) &&
			         frame < 83 && l->frame_number >= anims[l->anim_number].frame_end)) {
				PHD_VECTOR pos;

				pos.x = 0;
				pos.y = 350;
				pos.z = 500;
				GetLaraJointPos(&pos, 2);
				l->pos.x_pos = pos.x;
				l->pos.y_pos = pos.y;
				l->pos.z_pos = pos.z;
				l->pos.x_rot = 0;
				l->pos.y_rot = (int16_t)(item->pos.y_rot + (left ? -0x4000 : 0x4000));
				l->pos.z_rot = 0;
				l->anim_number = LARA_ANIM_FASTFALL;
				l->frame_number = anims[l->anim_number].frame_base;
				l->current_anim_state = AS_FASTFALL;
				l->goal_anim_state = AS_FASTFALL;
				l->gravity_status = 1;
				l->fallspeed = 0;
				l->speed = 0;
				lara.gun_status = LG_NO_ARMS;
				lara.vehicle = NO_ITEM;

				// The oar normally goes back at frame 27 of the stand-up; this
				// is the belt and braces for any route that skipped it.
				if (kayak->paddle_equipped)
					KayakEquipPaddle(kayak, 0);

				if (T4P_GETENV("T4P_DEBUG_KAYAK")) {
					fprintf(stderr, "KAYAK: dismount %s -> lara=(%d,%d,%d) r%d yrot=%d anim=%d state=%d\n",
					        left ? "LEFT" : "RIGHT", l->pos.x_pos, l->pos.y_pos, l->pos.z_pos,
					        (int32_t)l->room_number, (int32_t)l->pos.y_rot,
					        (int32_t)l->anim_number, (int32_t)l->current_anim_state);
					fflush(stderr);
				}
			}

			break;
		}
	}

	if (kayak->velocity > 0) {
		kayak->velocity -= KAYAK_VELOCITY_BRAKE;

		if (kayak->velocity < 0)
			kayak->velocity = 0;
	} else if (kayak->velocity < 0) {
		kayak->velocity += KAYAK_VELOCITY_BRAKE;

		if (kayak->velocity > 0)
			kayak->velocity = 0;
	}

	if (kayak->velocity > KAYAK_MAX_VELOCITY)
		kayak->velocity = KAYAK_MAX_VELOCITY;
	else if (kayak->velocity < -KAYAK_MAX_VELOCITY)
		kayak->velocity = -KAYAK_MAX_VELOCITY;

	item->speed = (int16_t)(kayak->velocity >> 16);

	if (kayak->turn_rot < 0) {
		kayak->turn_rot += KAYAK_TURN_BRAKE;

		if (kayak->turn_rot > 0)
			kayak->turn_rot = 0;
	} else {
		kayak->turn_rot -= KAYAK_TURN_BRAKE;

		if (kayak->turn_rot < 0)
			kayak->turn_rot = 0;
	}
}

// The sink current, applied to the hull instead of to Lara. Same arithmetic as
// LaraWaterCurrent (laraswim.cpp) - the kayak rides the level's own sinks, which
// is what pushes it down the rapids.
static void KayakDoCurrent(ITEM_INFO* item) {
	int32_t angle, speed, sinkval, shifter, absvel;

	if (lara.current_active) {
		sinkval = lara.current_active - 1;
		speed = camera.fixed[sinkval].data;
		angle = ((mGetAngle(camera.fixed[sinkval].x, camera.fixed[sinkval].z, lara_item->pos.x_pos, lara_item->pos.z_pos) - 0x4000) >> 4) & 0xFFF;
		lara.current_xvel += int16_t((((speed * rcossin_tbl[2 * angle]) >> 2) - lara.current_xvel) >> 4);
		lara.current_zvel += int16_t((((speed * rcossin_tbl[2 * angle + 1]) >> 2) - lara.current_zvel) >> 4);
	} else {
		absvel = abs(lara.current_xvel);

		if (absvel > 16)
			shifter = 4;
		else if (absvel > 8)
			shifter = 3;
		else
			shifter = 2;

		lara.current_xvel -= lara.current_xvel >> shifter;

		if (abs(lara.current_xvel) < 4)
			lara.current_xvel = 0;

		absvel = abs(lara.current_zvel);

		if (absvel > 16)
			shifter = 4;
		else if (absvel > 8)
			shifter = 3;
		else
			shifter = 2;

		lara.current_zvel -= lara.current_zvel >> shifter;

		if (abs(lara.current_zvel) < 4)
			lara.current_zvel = 0;

		if (!lara.current_xvel && !lara.current_zvel)
			return;
	}

	item->pos.x_pos += lara.current_xvel >> 8;
	item->pos.z_pos += lara.current_zvel >> 8;
	lara.current_active = 0;
}

static int32_t KayakDoDynamics(int32_t height, int32_t fallspeed, int32_t* ypos) {
	int32_t kick;

	if (height <= *ypos) {
		kick = (height - *ypos) << 2;

		if (kick < -80)
			kick = -80;

		fallspeed += (kick - fallspeed) >> 3;

		if (*ypos > height)
			*ypos = height;
	} else {
		*ypos += fallspeed;

		if (*ypos <= height)
			fallspeed += 6;
		else {
			*ypos = height;
			fallspeed = 0;
		}
	}

	return fallspeed;
}

// The kayak's own wall shift (0x1001a02e): the shared one of the other vehicles
// but for the step back INTO the old sector, which is to its first unit (1024)
// where the jeep's goes one further. The boats' copy (0x10016daf) is this
// routine instruction for instruction, without the zeroing error, so they
// call it too (log 830). The DLL's copy also writes 0 into the
// caller's OLD position before it compares (x when the two x sectors agree, z
// when only the z sectors do) - an error: see the head of this file.
int32_t KayakDoShift(ITEM_INFO* item, PHD_VECTOR* newPos, PHD_VECTOR* oldPos) {
	FLOOR_INFO* floor;
	int32_t x, z, nX, nZ, oX, oZ, sX, sZ, h;
	int16_t room_number;

	nX = newPos->x >> WALL_SHIFT;
	nZ = newPos->z >> WALL_SHIFT;
	oX = oldPos->x >> WALL_SHIFT;
	oZ = oldPos->z >> WALL_SHIFT;
	sX = newPos->x & 0x3FF;
	sZ = newPos->z & 0x3FF;

	// T4P_DEBUG_KAYAK_AS_WINDOWS (log 1098): the DLL's error, for a run that
	// shows what Windows does - 0x1001a07b zeroes the old x when the x sectors
	// agree, 0x1001a0f8 the old z when only the z sectors do, both after the
	// sectors above were taken. Only the both-agree branch below reads the
	// zero: the hull's x becomes item x - probe x, next to the map's edge.
	if (NGKayakAsWindows()) {
		if (nX == oX)
			oldPos->x = 0;
		else if (nZ == oZ)
			oldPos->z = 0;
	}

	if (nX == oX) {
		if (nZ == oZ) {
			item->pos.z_pos += oldPos->z - newPos->z;
			item->pos.x_pos += oldPos->x - newPos->x;
			return 0;
		}

		if (nZ > oZ) {
			item->pos.z_pos += -1 - sZ;
			return newPos->x - item->pos.x_pos;
		}

		item->pos.z_pos += BLOCK_SIZE - sZ;
		return item->pos.x_pos - newPos->x;
	}

	if (nZ == oZ) {
		if (nX > oX) {
			item->pos.x_pos += -1 - sX;
			return item->pos.z_pos - newPos->z;
		}

		item->pos.x_pos += BLOCK_SIZE - sX;
		return newPos->z - item->pos.z_pos;
	}

	x = 0;
	z = 0;
	room_number = item->room_number;
	floor = GetFloor(oldPos->x, newPos->y, newPos->z, &room_number);
	h = GetHeight(floor, oldPos->x, newPos->y, newPos->z);

	if (h < oldPos->y - CLICK_SIZE)
		z = newPos->z > oldPos->z ? -1 - sZ : BLOCK_SIZE - sZ;

	room_number = item->room_number;
	floor = GetFloor(newPos->x, newPos->y, oldPos->z, &room_number);
	h = GetHeight(floor, newPos->x, newPos->y, oldPos->z);

	if (h < oldPos->y - CLICK_SIZE)
		x = newPos->x > oldPos->x ? -1 - sX : BLOCK_SIZE - sX;

	if (x && z) {
		item->pos.x_pos += x;
		item->pos.z_pos += z;
		return 0;
	}

	if (z) {
		item->pos.z_pos += z;
		return z > 0 ? item->pos.x_pos - newPos->x : newPos->x - item->pos.x_pos;
	}

	if (x) {
		item->pos.x_pos += x;
		return x > 0 ? newPos->z - item->pos.z_pos : item->pos.z_pos - newPos->z;
	}

	item->pos.x_pos += oldPos->x - newPos->x;
	item->pos.z_pos += oldPos->z - newPos->z;
	return 0;
}

// DELIBERATE DEVIATION (log 990, the port's ruling): five more
// probes on the bow. TRNG's eight (0x1001a2d6, its height test
// 0x10019b35: (0, 1024), (-+96, 512), (-+128, 128), (-+128, -320), (0, -640))
// have none between 512 and the bow tip, so a hull that meets a wall corner
// at a slant - its bow probe in the open sector beside the corner block - is
// held by the probe at 512 while the bow's flank stands in the block: up to 142
// units in Coyote Creek 2's Apache Rapids (log 990, T4P_DEBUG_KAYAK_HULL),
// more than looks right.
// The five sit on the hull's outline as Apache Rapids' kayak mesh has it (slot
// 492: the shoulders at 130 off the centre line 660 ahead, the tip at 877) -
// the shoulders, halfway along the taper and the tip (with the four flank
// probes alone the tip still slid 36 units past a corner's edge) - and are
// measured and tested like TRNG's own, in its order (stern to bow), before the
// bow probe at 1024.
// TRNG's eight are kept as they are. T4P_DEBUG_KAYAK_TRNG_PROBES=1 = TRNG's eight
// alone.
#define KAYAK_BOW_PROBES 5
static const int32_t kayak_bow_flank_probes[KAYAK_BOW_PROBES][2] = { { 130, 660 }, { -130, 660 }, { 65, 770 }, { -65, 770 }, { 0, 877 } };

static void KayakToBackground(ITEM_INFO* item, KAYAK_INFO* kayak) {
	PHD_VECTOR old[9], pos, fl, l, r;
	PHD_VECTOR flank_old[KAYAK_BOW_PROBES];
	int32_t heights[8], flank_heights[KAYAK_BOW_PROBES];
	const bool flank_probes = !T4P_GETENV("T4P_DEBUG_KAYAK_TRNG_PROBES") && !NGKayakAsWindows();
	int32_t front, left, right, h, old_x, old_z, rot, speed, dx, dz;
	int16_t room_number;
	FLOOR_INFO* floor;

	kayak->old_pos.x = item->pos.x_pos;
	kayak->old_pos.y = item->pos.y_pos;
	kayak->old_pos.z = item->pos.z_pos;

	heights[0] = KayakTestHeight(item, 0, 1024, &old[0]);
	heights[1] = KayakTestHeight(item, -96, 512, &old[1]);
	heights[2] = KayakTestHeight(item, 96, 512, &old[2]);
	heights[3] = KayakTestHeight(item, -128, 128, &old[3]);
	heights[4] = KayakTestHeight(item, 128, 128, &old[4]);
	heights[5] = KayakTestHeight(item, -128, -320, &old[5]);
	heights[6] = KayakTestHeight(item, 128, -320, &old[6]);
	heights[7] = KayakTestHeight(item, 0, -640, &old[7]);

	for (int32_t i = 0; i < 8; i++) {
		if (old[i].y > heights[i])
			old[i].y = heights[i];
	}

	if (flank_probes) {
		for (int32_t i = 0; i < KAYAK_BOW_PROBES; i++) {
			flank_heights[i] = KayakTestHeight(item, kayak_bow_flank_probes[i][0], kayak_bow_flank_probes[i][1], &flank_old[i]);

			if (flank_old[i].y > flank_heights[i])
				flank_old[i].y = flank_heights[i];
		}
	}

	old[8].x = item->pos.x_pos;
	old[8].y = item->pos.y_pos;
	old[8].z = item->pos.z_pos;

	front = KayakTestHeight(item, 0, 1024, &fl);
	left = KayakTestHeight(item, -128, 128, &l);
	right = KayakTestHeight(item, 128, 128, &r);

	item->pos.y_rot += (int16_t)(kayak->turn_rot >> 16);
	item->pos.x_pos += (item->speed * phd_sin(item->pos.y_rot)) >> W2V_SHIFT;
	item->pos.z_pos += (item->speed * phd_cos(item->pos.y_rot)) >> W2V_SHIFT;

	KayakDoCurrent(item);

	kayak->left_fallspeed = KayakDoDynamics(left, kayak->left_fallspeed, &l.y);
	kayak->right_fallspeed = KayakDoDynamics(right, kayak->right_fallspeed, &r.y);
	kayak->front_fallspeed = KayakDoDynamics(front, kayak->front_fallspeed, &fl.y);

	{
		int32_t ypos = item->pos.y_pos;
		item->fallspeed = (int16_t)KayakDoDynamics(kayak->water, item->fallspeed, &ypos);
		item->pos.y_pos = ypos;
	}

	h = (r.y + l.y) >> 1;
	item->pos.x_rot = (int16_t)phd_atan(1024, item->pos.y_pos - fl.y);
	item->pos.z_rot = (int16_t)phd_atan(128, h - l.y);

	old_x = item->pos.x_pos;
	old_z = item->pos.z_pos;
	rot = 0;

	h = KayakTestHeight(item, 0, -640, &pos);
	if (h < old[7].y - 64)
		rot = KayakDoShift(item, &pos, &old[7]);

	h = KayakTestHeight(item, 128, -320, &pos);
	if (h < old[6].y - 64)
		rot += KayakDoShift(item, &pos, &old[6]);

	h = KayakTestHeight(item, -128, -320, &pos);
	if (h < old[5].y - 64)
		rot += KayakDoShift(item, &pos, &old[5]);

	h = KayakTestHeight(item, 128, 128, &pos);
	if (h < old[4].y - 64)
		rot += KayakDoShift(item, &pos, &old[4]);

	h = KayakTestHeight(item, -128, 128, &pos);
	if (h < old[3].y - 64)
		rot += KayakDoShift(item, &pos, &old[3]);

	h = KayakTestHeight(item, 96, 512, &pos);
	if (h < old[2].y - 64)
		rot += KayakDoShift(item, &pos, &old[2]);

	h = KayakTestHeight(item, -96, 512, &pos);
	if (h < old[1].y - 64)
		rot += KayakDoShift(item, &pos, &old[1]);

	if (flank_probes) {
		for (int32_t i = 0; i < KAYAK_BOW_PROBES; i++) {
			h = KayakTestHeight(item, kayak_bow_flank_probes[i][0], kayak_bow_flank_probes[i][1], &pos);

			if (h < flank_old[i].y - 64)
				rot += KayakDoShift(item, &pos, &flank_old[i]);
		}
	}

	h = KayakTestHeight(item, 0, 1024, &pos);
	if (h < old[0].y - 64)
		rot += KayakDoShift(item, &pos, &old[0]);

	item->pos.y_rot += (int16_t)rot;

	room_number = item->room_number;
	floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	h = GetWaterHeight(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, room_number);

	if (h == NO_HEIGHT)
		h = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

	if (h < item->pos.y_pos - 64)
		KayakDoShift(item, (PHD_VECTOR*)&item->pos, &old[8]);

	// Nothing underfoot at all (a hull pushed through a wall by the current):
	// fall back to where it was at the top of the frame rather than walk a
	// garbage sector from here on.
	room_number = item->room_number;
	floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	h = GetWaterHeight(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, room_number);

	if (h == NO_HEIGHT) {
		h = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

		if (h == NO_HEIGHT) {
			// 0x1001a8bf: back to the frame's start, pushed 256 clear of the
			// walls (the exe's CameraCollisionBounds, 0x4445B0).
			GAME_VECTOR kpos;

			kpos.x = kayak->old_pos.x;
			kpos.y = kayak->old_pos.y;
			kpos.z = kayak->old_pos.z;
			kpos.room_number = item->room_number;
			CameraCollisionBounds(&kpos, 256, 0);
			item->pos.x_pos = kpos.x;
			item->pos.y_pos = kpos.y;
			item->pos.z_pos = kpos.z;

			if (kpos.room_number != item->room_number)
				ItemNewRoom((int16_t)(item - items), kpos.room_number);
		}
	}

	pos.x = old_x;
	pos.y = item->pos.y_pos;
	pos.z = old_z;

	if (GetCollisionAnim(item, &pos, nullptr)) {
		dx = item->pos.x_pos - old[8].x;
		dz = item->pos.z_pos - old[8].z;
		speed = ((dx * phd_sin(item->pos.y_rot) + dz * phd_cos(item->pos.y_rot)) >> W2V_SHIFT) << 8;

		if ((kayak->velocity > 0 && speed < kayak->velocity) || (kayak->velocity < 0 && speed > kayak->velocity))
			kayak->velocity = speed;

		if (kayak->velocity < -KAYAK_MAX_VELOCITY)
			kayak->velocity = -KAYAK_MAX_VELOCITY;
	}
}

// --- the white water the hull throws up -------------------------------------
//
// The original does this from its DRAW routine, not its control: 0x1001b84b sets
// a vehicle-kind byte (0x1017cb40 = 2 for the kayak) and calls a routine shared
// by three vehicles at 0x10016906, whose kayak branch drives two emitters. Both
// go through TRNG's own ADD_MIST worker (0x1004e0bf - the colour table it
// indexes, 0x10115938, is byte-identical to the one `TriggerAddMist` already
// uses here), so they are white mist puffs, NOT TR3's wake ribbon: that ribbon's
// spawn angles (+-30940 / +-27300) appear nowhere in this DLL's code (log 600).
//
//   TRAIL (0x10016da2)  - while the hull is ACTIVE, moving, and floating:
//       size 6, count 1, colour WHITE, persistence = |speed| / 3 clamped to
//       2..20 - the speed scaling the player sees as "it only shows above a
//       certain speed" - at joint 0's (0, 90, 0) and (0, 90, -900), or
//       (0, 90, +600) when reversing: through the turned joint that is mid-hull
//       and the BOW going forward, the stern in reverse (see KayakAddMist).
//   BURST (0x10016bf7) - while the hull sits grounded in a current (OCB 0x10,
//       not floating, a current running, not falling - nothing need strike it):
//       size 9, count 4, persistence 6, at (+-128, 0, 100), on a random on/off
//       cycle, with sound 18 on the FIRST frame of each burst (its count starts at 2
//       and the sound is at 3 - log 1175; this said "third frame" until then).
//
// The kayak record byte the original gates both on (data+0x2c: 1 for the trail,
// 0 for the burst) is read here as `true_water` - the same "floating on real
// water rather than grounded" distinction, which is what makes both branches
// consistent. That mapping is an inference; everything else is decoded.
// The offset goes through the hull's JOINT 0, as the worker does (0x1004e0bf ->
// 0x1004d09e -> GetJointAbsPosition), and the hull's animation turns that
// joint half round: measured in log 828, (0, 90, -900) lands 1010 units AHEAD
// of the origin - at the bow's tip - and (0, 90, 0) 120 ahead. So the "trail"
// is the white water at the end of the hull that cuts the water: the bow going
// forward, the stern (+600) in reverse. Until log 828 this used item-space
// arithmetic and put it 900 behind the stern.
static void KayakAddMist(ITEM_INFO* item, int32_t xoff, int32_t yoff, int32_t zoff,
                         int32_t count, int32_t size, int32_t persistence, int16_t turn = 0) {
	PHD_VECTOR pos;

	pos.x = xoff;
	pos.y = yoff;
	pos.z = zoff;
	GetJointAbsPosition(item, &pos, 0);
	TriggerAddMist(pos.x, pos.y, pos.z, ((int16_t)(item->pos.y_rot + turn) >> 4) & 0xFFF, count, size, 0, persistence);

	if (T4P_GETENV("T4P_DEBUG_KAYAK")) {
		fprintf(stderr, "KAYAK: mist off (%d,%d,%d) -> (%d,%d,%d) hull (%d,%d,%d) yrot %d speed %d\n", xoff, yoff, zoff,
		        pos.x, pos.y, pos.z, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, (int32_t)item->pos.y_rot,
		        (int32_t)item->speed);
		fflush(stderr);
	}
}

static void KayakDrawEffects(ITEM_INFO* item) {
	KAYAK_INFO* kayak = (KAYAK_INFO*)item->data;

	if (!kayak)
		return;

	// 0x10016923: nothing while nobody rides a vehicle.
	if (lara.vehicle == NO_ITEM)
		return;

	const int32_t speed = abs(item->speed);

	// The collision burst, on its own random cycle (0x101a6394..97 in the DLL).
	static int32_t burst_active = 0;
	static int16_t burst_timer = 0;
	static int32_t burst_count = 0;

	// A hull that a whirlpool pulls under bursts whatever its OCB, every frame
	// (0x10016942 / 0x1001696c.. in 1.2.2.6).
	const bool whirl = ng_whirl_caught && ng_whirl_sinking;

	if (((item->trigger_flags & 0x10) && !kayak->true_water && lara.current_active && !item->gravity_status) || whirl) {
		if (!burst_active && --burst_timer <= 0) {
			burst_active = 1;
			burst_count = 2;
			burst_timer = (int16_t)((GetRandomControl() & 3) + 10);
		}

		if (burst_active || whirl) {
			burst_count++;
			// The burst's flag word is 0x2001: thrown a quarter turn off the
			// hull's heading (FADD_ROTATE_90), where the trail's is 1.
			KayakAddMist(item, -128, 0, 100, 4, 9, 6, 0x4000);
			KayakAddMist(item, 128, 0, 100, 4, 9, 6, 0x4000);

			if (burst_count == 3)
				SoundEffect(18, &item->pos, SFX_DEFAULT);

			if (T4P_GETENV("T4P_DEBUG_KAYAK")) {
				fprintf(stderr, "KAYAK: burst gc=%u count=%d timer=%d%s%s\n", (uint32_t)GlobalCounter, burst_count,
				        (int32_t)burst_timer, burst_count == 3 ? " sound 18" : "", whirl ? " (whirlpool)" : "");
				fflush(stderr);
			}

			if (--burst_timer <= 0) {
				burst_active = 0;
				burst_timer = (int16_t)((GetRandomControl() & 0xF) + 10);
			}
		}
	}

	// The trail. The original's gate is the item's OCB, not its state: bit 0
	// enables the trail, bit 4 the burst above (the word at ITEM+0x2c, which is
	// the OCB - the engine's own bitfields live at +0x15EA, as `AddActiveItem`
	// at 0x453C10 and the get-in's gravity test both show). Coyote Creek 2 gives
	// both its kayaks OCB 1, so they trail and never burst.
	// At rest only inside a whirlpool that does not yet pull under (0x10016d4f).
	if (!(item->trigger_flags & 1) || (!speed && !(ng_whirl_caught && !ng_whirl_sinking)) || !kayak->true_water ||
	    item->gravity_status)
		return;

	int32_t life = speed / 3;

	if (life < 2)
		life = 2;
	else if (life > 20)
		life = 20;

	const int32_t behind = item->speed < 0 ? 600 : -900;

	KayakAddMist(item, 0, 90, 0, 1, 6, life);
	KayakAddMist(item, 0, 90, behind, 1, 6, life);

	if (T4P_GETENV("T4P_DEBUG_KAYAK")) {
		fprintf(stderr, "KAYAK: trail gc=%u speed=%d life=%d behind=%d at=(%d,%d,%d)\n",
		        (uint32_t)GlobalCounter, (int32_t)item->speed, life, behind,
		        item->pos.x_pos, item->pos.y_pos + 90, item->pos.z_pos);
		fflush(stderr);
	}
}

// The hull is drawn 32 units lower than its origin - the original's draw routine
// does exactly this (0x1001b84b: save y, `add [esi+0x44], 0x20`, draw, restore),
// which is also why Lara sits at item->y + 32 while she rides. What the draw
// adds after the hull is the white water of KayakDrawEffects above - TRNG has
// no wake ribbon (log 600; this line said otherwise until log 1175).
// T4P_DEBUG_KAYAK_HULL=1 (log 990): once a frame, every vertex of the hull as it
// is DRAWN (the engine's own joint transform, the 32 units of the draw added),
// tested against the room it stands in: a vertex in a wall sector, under a floor
// or over a ceiling is printed with its place on the hull and its depth past the
// sector line it crossed. Answers "does the hull go into the wall, and which part".
static void KayakHullWallCheck(ITEM_INFO* item) {
	static uint32_t last_gc = 0xFFFFFFFF;

	if (!T4P_GETENV("T4P_DEBUG_KAYAK_HULL") || last_gc == (uint32_t)GlobalCounter)
		return;

	last_gc = (uint32_t)GlobalCounter;

	MESH_DATA* mesh = (MESH_DATA*)meshes[objects[item->object_number].mesh_index];

	if (!mesh || !mesh->Buffer || mesh->nVerts <= 0)
		return;

	int32_t inside = 0, worst = 0, worst_i = -1;
	PHD_VECTOR worst_p = {};
	const char* worst_what = "";

	for (int32_t i = 0; i < mesh->nVerts; i++) {
		PHD_VECTOR p = { (int32_t)mesh->Buffer[i].x, (int32_t)mesh->Buffer[i].y, (int32_t)mesh->Buffer[i].z };

		GetJointAbsPosition(item, &p, 0);
		p.y += 32;

		int16_t rn = item->room_number;
		FLOOR_INFO* floor = GetFloor(p.x, p.y, p.z, &rn);
		const int32_t h = GetHeight(floor, p.x, p.y, p.z);
		const int32_t c = GetCeiling(floor, p.x, p.y, p.z);
		const char* what = nullptr;
		int32_t depth = 0;

		if (h == NO_HEIGHT) {
			// The shortest way out: the nearest of the sector's four edges whose
			// neighbour, at the vertex's height, is not a wall.
			what = "wall";

			const int32_t to_edge[4] = { (p.x & 0x3FF) + 1, BLOCK_SIZE - (p.x & 0x3FF), (p.z & 0x3FF) + 1, BLOCK_SIZE - (p.z & 0x3FF) };
			const int32_t step_x[4] = { -1, 1, 0, 0 };
			const int32_t step_z[4] = { 0, 0, -1, 1 };

			depth = 0x7FFF;

			for (int32_t e = 0; e < 4; e++) {
				const int32_t nx = p.x + step_x[e] * to_edge[e];
				const int32_t nz = p.z + step_z[e] * to_edge[e];
				int16_t nrn = item->room_number;
				FLOOR_INFO* nfloor = GetFloor(nx, p.y, nz, &nrn);
				const int32_t nh = GetHeight(nfloor, nx, p.y, nz);

				if (nh != NO_HEIGHT && to_edge[e] < depth)
					depth = to_edge[e];
			}
		} else if (p.y > h) {
			what = "under floor";
			depth = p.y - h;
		} else if (p.y < c) {
			what = "over ceiling";
			depth = c - p.y;
		}

		if (what) {
			inside++;

			if (depth > worst) {
				worst = depth;
				worst_i = i;
				worst_p = p;
				worst_what = what;
			}
		}
	}

	if (inside) {
		fprintf(stderr, "KAYAK_HULL: gc=%u hull at (%d,%d,%d) yrot %d room %d: %d of %d vertices inside; deepest vertex %d "
		        "(hull x %d y %d z %d) at (%d,%d,%d) %s by %d\n",
		        (uint32_t)GlobalCounter, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, (int32_t)item->pos.y_rot,
		        (int32_t)item->room_number, inside, (int32_t)mesh->nVerts, worst_i, (int32_t)mesh->Buffer[worst_i].x,
		        (int32_t)mesh->Buffer[worst_i].y, (int32_t)mesh->Buffer[worst_i].z, worst_p.x, worst_p.y, worst_p.z, worst_what, worst);
		fflush(stderr);
	}
}

void DrawKayak(ITEM_INFO* item) {
	int32_t y = item->pos.y_pos;

	KayakHullWallCheck(item);

	item->pos.y_pos += 32;
	DrawAnimatingItem(item);
	item->pos.y_pos = y;

	KayakDrawEffects(item);
}

// The hull's own hazard sweep: this room and everything through its portals, for
// the five slots the original tests. The list is TRNG's, read off the DLL at
// 0x1001b6af and checked against the SDK's SLOT_ names, NOT guessed from TR3's
// equivalents - two of them land on ANIMATING8_MIP / ANIMATING9_MIP, which is
// what TR3's spike and teeth-trap ids become in TR4's slot space. Damage is a
// flat 5 with a blood burst, exactly as at 0x1001b741.
static void KayakToBaddieCollision(ITEM_INFO* item) {
	ITEM_INFO* target;
	ROOM_INFO* r;
	int16_t* doors;
	int16_t rooms[22];
	int16_t room_count, item_number;
	int32_t dx, dy, dz, j;

	rooms[0] = item->room_number;
	room_count = 1;
	r = &room[rooms[0]];
	doors = r->door;

	if (doors) {
		for (int32_t i = *doors++; i > 0 && room_count < 20; i--, doors += 16) {
			for (j = 0; j < room_count; j++)
				if (rooms[j] == *doors)
					break;

			if (j == room_count) {
				rooms[room_count] = *doors;
				room_count++;
			}
		}
	}

	for (int32_t i = 0; i < room_count; i++) {
		item_number = room[rooms[i]].item_number;

		while (item_number != NO_ITEM) {
			target = &items[item_number];
			item_number = target->next_item;

			if (!target->collidable || target->status == ITEM_INVISIBLE)
				continue;

			if (!objects[target->object_number].collision)
				continue;

			int32_t is_hazard = target->object_number == ANIMATING8_MIP ||
			                    target->object_number == DARTS ||
			                    target->object_number == ANIMATING9_MIP ||
			                    (target->object_number == MOVING_BLADE && target->current_anim_state != 1) ||
			                    (target->object_number == FALLING_CEILING && target->current_anim_state != 3);

			if (!is_hazard)
				continue;

			dx = item->pos.x_pos - target->pos.x_pos;
			dy = item->pos.y_pos - target->pos.y_pos;
			dz = item->pos.z_pos - target->pos.z_pos;

			if (dx <= -BLOCK_SIZE * 2 || dx >= BLOCK_SIZE * 2 ||
			        dz <= -BLOCK_SIZE * 2 || dz >= BLOCK_SIZE * 2 ||
			        dy <= -BLOCK_SIZE * 2 || dy >= BLOCK_SIZE * 2)
				continue;

			if (!TestBoundsCollide(target, item, CLICK_SIZE))
				continue;

			DoLotsOfBlood(lara_item->pos.x_pos, lara_item->pos.y_pos - CLICK_SIZE, lara_item->pos.z_pos,
			              item->speed, item->pos.y_rot, lara_item->room_number, 3);
			// (No hit_status: TR3's routine sets it, the DLL's never does -
			// a TRNG condition reads it in Lara's flags word; log 989.)
			lara_item->hit_points -= 5;

			if (T4P_GETENV("T4P_DEBUG_KAYAK")) {
				fprintf(stderr, "KAYAK: hazard gc=%u item %d slot %d room %d at (%d,%d,%d) state %d: hit points %d\n",
				        (uint32_t)GlobalCounter, int32_t(target - items), (int32_t)target->object_number,
				        (int32_t)target->room_number, target->pos.x_pos, target->pos.y_pos, target->pos.z_pos,
				        (int32_t)target->current_anim_state, (int32_t)lara_item->hit_points);
				fflush(stderr);
			}
		}
	}
}

// The spray thrown up when the hull is grounded in a rapid rather than floating:
// ten fixed offsets along the hull, half of them each frame, rotated into the
// hull's frame. TR3's effect, which TRNG runs too (its matrix loop and the same
// ten offsets are at 0x1001bd40). In the DLL the two table reads lost their
// index (`movsx ebp, word [0x1010edb8]`), so all five puffs of a frame leave
// from the first offset, at the bow - an error, not reproduced.
static const int16_t kayak_mist_pos[10][2] = {
	{ 32, 900 }, { 96, 750 }, { 170, 600 }, { 220, 450 }, { 300, 300 },
	{ 400, 150 }, { 400, 0 }, { 300, -150 }, { 200, -300 }, { 64, -450 }
};

static void KayakTriggerRapidsMist(int32_t x, int32_t y, int32_t z) {
	SPARKS* sptr;
	int32_t n;

	n = GetFreeSpark();

	if (n < 0)
		return;

	sptr = &spark[n];
	sptr->Def = (uint8_t)objects[T4PlusGetDefaultSpritesSlotID()].mesh_index;   // 0x10019d7b: the slot's first sprite
	sptr->On = 1;
	sptr->sR = 128;
	sptr->sG = 128;
	sptr->sB = 128;
	sptr->dR = 192;
	sptr->dG = 192;
	sptr->dB = 192;
	sptr->ColFadeSpeed = 2;
	sptr->FadeToBlack = 4;
	sptr->TransType = 2;
	sptr->extras = 0;
	sptr->Life = (GetRandomControl() & 3) + 6;
	sptr->sLife = sptr->Life;
	sptr->Dynamic = -1;
	sptr->x = (int32_t)(x + (GetRandomControl() & 0xF) - 8);
	sptr->y = (int32_t)(y + (GetRandomControl() & 0xF) - 8);
	sptr->z = (int32_t)(z + (GetRandomControl() & 0xF) - 8);
	sptr->Xvel = (int16_t)((GetRandomControl() & 0xFF) - 128);
	sptr->Yvel = (int16_t)((GetRandomControl() & 0xFF) - 128);
	sptr->Zvel = (int16_t)((GetRandomControl() & 0xFF) - 128);
	sptr->Friction = 3;

	if (GetRandomControl() & 1) {
		sptr->Flags = SF_SCALE | SF_DEF | SF_ROTATE | SF_UNUSED2;
		sptr->RotAng = (int16_t)(GetRandomControl() & 0xFFF);

		if (GetRandomControl() & 1)
			sptr->RotAdd = (int8_t)(-16 - (GetRandomControl() & 0xF));
		else
			sptr->RotAdd = (int8_t)((GetRandomControl() & 0xF) + 16);
	} else {
		sptr->Flags = SF_SCALE | SF_DEF | SF_UNUSED2;
	}

	sptr->Scalar = 4;
	sptr->Gravity = 0;
	sptr->MaxYvel = 0;
	sptr->dSize = (uint8_t)((GetRandomControl() & 7) + 16);
	sptr->sSize = (uint8_t)(sptr->dSize >> 1);
	sptr->Size = sptr->sSize;
}

static void KayakDoRapidsMist(ITEM_INFO* item, KAYAK_INFO* kayak) {
	kayak->mist_counter ^= 1;

	for (int32_t i = kayak->mist_counter; i < 10; i += 2) {
		int32_t x = kayak_mist_pos[i][0] >> 1;
		int32_t z = kayak_mist_pos[i][1];
		PHD_VECTOR pos;

		if (GetRandomControl() & 1)
			x = -x;

		pos.x = x;
		pos.y = 50;
		pos.z = z;
		GetJointAbsPosition(item, &pos, 0);
		KayakTriggerRapidsMist(pos.x, pos.y, pos.z);
	}
}

void KayakControl() {
	ITEM_INFO* item;
	KAYAK_INFO* kayak;
	FLOOR_INFO* floor;
	int32_t h, wh, old_fallspeed, damage;
	int16_t room_number, kayak_slot, kayak_lara_slot, item_number;

	if (lara.vehicle == NO_ITEM)
		return;

	item_number = lara.vehicle;
	item = &items[item_number];
	kayak = (KAYAK_INFO*)item->data;

	if (!kayak)
		return;

	kayak_slot = item->object_number;
	kayak_lara_slot = NGKayakLaraSlot();

	// T4P_DEBUG_KAYAK_WARP="<gc>:x,y,z,yrot,room" (log 990): at that GlobalCounter
	// the RIDDEN hull and Lara are put there, level and still - a test of a stretch
	// of water (the rapids) without the paddling to it. Give a y at or a little
	// above the surface: the hull settles onto the water by itself.
	if (const char* warp = T4P_GETENV("T4P_DEBUG_KAYAK_WARP")) {
		uint32_t at;
		int32_t wx, wy, wz, wyrot, wroom;

		if (sscanf(warp, "%u:%d,%d,%d,%d,%d", &at, &wx, &wy, &wz, &wyrot, &wroom) == 6 && (uint32_t)GlobalCounter == at &&
		        wroom >= 0 && wroom < number_rooms) {
			item->pos.x_pos = wx;
			item->pos.y_pos = wy;
			item->pos.z_pos = wz;
			item->pos.x_rot = 0;
			item->pos.y_rot = (int16_t)wyrot;
			item->pos.z_rot = 0;
			item->speed = 0;
			item->fallspeed = 0;
			kayak->velocity = 0;
			kayak->turn_rot = 0;
			kayak->front_fallspeed = 0;
			kayak->left_fallspeed = 0;
			kayak->right_fallspeed = 0;
			kayak->old_pos.x = wx;
			kayak->old_pos.y = wy;
			kayak->old_pos.z = wz;
			lara_item->pos = item->pos;
			lara_item->pos.y_pos += 32;

			// The surface it rides on, from the NEW place: kayak->water still held
			// the old place's, and the next frame's dynamics pulled the hull toward
			// it (Apache Rapids: 2000 units up into room 33's air, then a fall).
			{
				int16_t wrn = (int16_t)wroom;
				FLOOR_INFO* wfloor = GetFloor(wx, wy, wz, &wrn);
				const int32_t wwh = GetWaterHeight(wx, wy, wz, wrn);

				if (wwh == NO_HEIGHT) {
					kayak->water = GetHeight(wfloor, wx, wy, wz);
					kayak->true_water = 0;
				} else {
					kayak->water = wwh - 5;
					kayak->true_water = 1;
				}
			}

			if (item->room_number != wroom)
				ItemNewRoom(item_number, (int16_t)wroom);

			if (lara_item->room_number != wroom)
				ItemNewRoom(lara.item_number, (int16_t)wroom);

			// The camera too (log 1175): until then it stayed where the ride had
			// been - across Apache Rapids' rock it never caught up, so the hull
			// was never drawn after a warp and nothing of its draw routine ran
			// (the trail, the collision burst). As InitialiseCamera puts it, in
			// the new room, the camera itself 256 above the hull.
			CameraReseatAt(wx, wy, wz, (int16_t)wroom);

			fprintf(stderr, "KAYAK_WARP: gc=%u hull %d and Lara put at (%d,%d,%d) yrot %d room %d\n", (uint32_t)GlobalCounter,
			        (int32_t)item_number, wx, wy, wz, wyrot, wroom);
			fflush(stderr);

			// The room change can be deferred to the end of the item loop: the
			// rest of this frame is skipped rather than run from the old room.
			return;
		}
	}

	// OCB 0x20 lets LOOK work while paddling (0x1001ba47): with the key, the
	// bodies of the exe's LookUpDown and LookLeftRight, entered PAST their "not
	// on a vehicle" test (0x4288FE, 0x4289FE); without it, the torso takes the
	// head's two rotations. Without the bit the DLL does nothing with LOOK.
	if (item->trigger_flags & 0x20) {
		if (input & IN_LOOK) {
			const int16_t vehicle = lara.vehicle;

			lara.vehicle = NO_ITEM;      // the two routines' own gate, which the DLL jumps over
			LookUpDown();
			LookLeftRight();
			lara.vehicle = vehicle;
		} else {
			lara.torso_y_rot = lara.head_y_rot;
			lara.torso_x_rot = lara.head_x_rot;
		}
	}

	old_fallspeed = item->fallspeed;
	KayakUserInput(item, lara_item, kayak);

	// 0x1001ba97, TRNG's own: a pitched hull loses its paddled speed. With a
	// pitch above 0x1000 a forward velocity, and with one below -0x800 a
	// backward velocity, has the high word of its 16.16 value cleared - which
	// leaves a backward one as a small FORWARD fraction, as in the DLL.
	{
		const int32_t vel_before = kayak->velocity;

		if (kayak->velocity < 0) {
			if (item->pos.x_rot < -0x800)
				kayak->velocity &= 0xFFFF;
		} else if (item->pos.x_rot > 0x1000) {
			kayak->velocity &= 0xFFFF;
		}

		if (kayak->velocity != vel_before && T4P_GETENV("T4P_DEBUG_KAYAK")) {
			fprintf(stderr, "KAYAK: pitch rule gc=%u x_rot=%d velocity %d -> %d\n", (uint32_t)GlobalCounter,
			        (int32_t)item->pos.x_rot, vel_before, kayak->velocity);
			fflush(stderr);
		}
	}

	KayakToBackground(item, kayak);

	// 0x1001bac1: a whirlpool that pulls under holds the hull and Lara at its
	// own height (trng_whirlpool.cpp, log 841).
	if (ng_whirl_sinking) {
		item->pos.y_pos = ng_whirl_hold_y;
		lara_item->pos.y_pos = ng_whirl_hold_y;
	}

	room_number = item->room_number;
	floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	h = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

	// The hull, not Lara, runs over the level's triggers while she rides, and
	// ONE kind of them (0x1001bb1b): the normal ones, or with OCB 8 the heavy
	// ones. Until log 823 this fired both, after the animation.
	{
		const int16_t vehicle_before = lara.vehicle;

		TestTriggers(trigger_index, (item->trigger_flags & 8) != 0, 0);

		// A trigger can end the ride (a level jump, a script that moves Lara).
		if (lara.vehicle != vehicle_before)
			return;
	}

	wh = GetWaterHeight(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, room_number);
	item->floor = h;

	if (wh == NO_HEIGHT) {
		kayak->water = h;
		kayak->true_water = 0;
	} else {
		kayak->water = wh - 5;
		kayak->true_water = 1;
	}

	damage = old_fallspeed - item->fallspeed;

	if (damage > 128 && !item->fallspeed && wh != NO_HEIGHT) {
		if (damage > 160) {
			lara_item->hit_points -= (damage - 160) << 3; // no hit_status, as the DLL (log 989)
		}

		if (T4P_GETENV("T4P_DEBUG_KAYAK")) {
			fprintf(stderr, "KAYAK: landing gc=%u fallspeed %d -> splash, hit points -%d -> %d\n", (uint32_t)GlobalCounter,
			        damage, damage > 160 ? (damage - 160) << 3 : 0, (int32_t)lara_item->hit_points);
			fflush(stderr);
		}

		KayakSplash(item, damage, wh);
	}

	if (lara.vehicle == NO_ITEM) {
		// The dismount fired inside KayakUserInput; the hull keeps the spot it
		// reached this frame and stops being driven.
		if (room_number != item->room_number)
			ItemNewRoom(item_number, room_number);

		return;
	}

	// A script forced Lara into an animation that is not one of the kayak's
	// while she paddles (see BikeControl's guard and T4PlusRiderAnimMirrors):
	// the mirror below would index anims[] in front of the table - the DLL's
	// copy of this routine has the same unchecked line. Same answer as the
	// bike's: she keeps the forced animation where the script put her, gets her
	// hand and legs back, and the hull stays where it floats (log 762).
	if (kayak_lara_slot >= 0 && lara_item->hit_points > 0 && !T4PlusRiderAnimMirrors(kayak_slot, kayak_lara_slot)) {
		Log(1, "KayakControl: Lara's animation %d is not one of the kayak's rider set (from %d) - a script moved her off the kayak; dismounting (log 762)",
		    (int32_t)lara_item->anim_number, (int32_t)objects[kayak_lara_slot].anim_index);
		NGLaraAnimWatchReport("KayakControl guard");
		KayakEquipPaddle(kayak, 0);
		kayak->velocity = 0;
		kayak->turn_rot = 0;
		lara.vehicle = NO_ITEM;
		lara.gun_status = LG_NO_ARMS;
		lara.hit_direction = -1;

		if (room_number != item->room_number)
			ItemNewRoom(item_number, room_number);

		return;
	}

	lara_item->pos.x_pos = item->pos.x_pos;

	if (ng_whirl_sinking)      // 0x1001bc0a
		item->pos.y_pos = ng_whirl_hold_y;

	lara_item->pos.y_pos = item->pos.y_pos + KAYAK_RIDER_BELOW;
	lara_item->pos.z_pos = item->pos.z_pos;
	lara_item->pos.x_rot = item->pos.x_rot;
	lara_item->pos.y_rot = item->pos.y_rot;
	lara_item->pos.z_rot = (int16_t)(item->pos.z_rot >> 1);

	AnimateItem(lara_item);

	if (kayak_lara_slot >= 0 && lara_item->hit_points > 0 && T4PlusRiderAnimMirrors(kayak_slot, kayak_lara_slot)) {
		item->anim_number = (int16_t)(objects[kayak_slot].anim_index + lara_item->anim_number - objects[kayak_lara_slot].anim_index);
		item->frame_number = (int16_t)(lara_item->frame_number + anims[item->anim_number].frame_base - anims[lara_item->anim_number].frame_base);
	}

	if (room_number != item->room_number) {
		ItemNewRoom(item_number, room_number);
		ItemNewRoom(lara.item_number, room_number);
	}

	camera.target_elevation = -DEGREES_TO_ROTATION(30);
	camera.target_distance = (BLOCK_SIZE * 2);

	// Spray while the hull is grounded in a rapid, and the hazards it can be
	// driven onto.
	if (wibble & 7 && !kayak->true_water && item->fallspeed < 20)
		KayakDoRapidsMist(item, kayak);

	KayakToBaddieCollision(item);

	if (T4P_GETENV("T4P_DEBUG_KAYAK")) {
		fprintf(stderr, "KAYAK: gc=%u item=%d pos=(%d,%d,%d) room=%d yrot=%d state=%d goal=%d anim=%d(rel %d) frame=%d "
		        "vel=%d turn=%d speed=%d fall=%d water=%d(true=%d) current=(%d,%d,act %d) input=%08x hp=%d\n",
		        (uint32_t)GlobalCounter, (int32_t)item_number, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
		        (int32_t)item->room_number, (int32_t)item->pos.y_rot,
		        (int32_t)lara_item->current_anim_state, (int32_t)lara_item->goal_anim_state,
		        (int32_t)lara_item->anim_number, (int32_t)KayakLaraRelativeAnim(), (int32_t)KayakRelativeFrame(),
		        kayak->velocity, kayak->turn_rot, (int32_t)item->speed, (int32_t)item->fallspeed,
		        kayak->water, (int32_t)kayak->true_water,
		        (int32_t)lara.current_xvel, (int32_t)lara.current_zvel, (int32_t)lara.current_active,
		        (uint32_t)input, (int32_t)lara_item->hit_points);
		if (item->trigger_flags & 0x20)
			fprintf(stderr, "KAYAK: look gc=%u head=(%d,%d) torso=(%d,%d)\n", (uint32_t)GlobalCounter,
			        (int32_t)lara.head_y_rot, (int32_t)lara.head_x_rot, (int32_t)lara.torso_y_rot, (int32_t)lara.torso_x_rot);
		fflush(stderr);
	}
}

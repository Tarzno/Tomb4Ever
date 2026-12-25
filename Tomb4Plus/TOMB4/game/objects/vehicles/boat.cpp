#include "../../../tomb4/pch.h"
#include "../../../global/types.h"

#include "boat.h"
#include "jeep.h"
#include "kayak.h"   // KayakDoShift: the DLL's boat shift (0x10016daf) is the same routine

#include "../../draw.h"
#include "../../control.h"
#include "../../items.h"
#include "../../collide.h"
#include "../../lara.h"
#include "../../gameflow.h"

#include "../../../specific/function_stubs.h"
#include "../../../tomb4/mod_config.h"
#include "../../../specific/3dmath.h"
#include "../../../specific/audio.h"
#include "../../../specific/input.h"
#include "../../sphere.h"
#include "../../../tomb4/tomb4plus/t4plus_objects.h"
#include "../../trng/trng.h"   // NGLaraAnimWatchReport
#include "../../trng/trng_whirlpool.h"
#include "../../trng/trng_extra_state.h"   // ng_local_delta, the fuel tank (log 1188)
#include "../../camera.h"
#include "../../lara_states.h"
#include "../../sound.h"
#include "../../laraflar.h"
#include "../../effect2.h"
#include "../../effects.h"
#include "../../objects.h"
#include "../../tomb4fx.h"

// Based on Troye's Tomb3 project - which is TR5's rubber boat. TRNG's two boats
// are that routine with changes of its own, and since log 827 this file has
// been read against the DLL (the 1.3.0.7 build of Movement At The Monastery,
// the only installed game with a boat: init 0x10016040, user control
// 0x100160b0, dynamics helper 0x100163a9, get-on test 0x100163f4, collision /
// mount 0x10016589, splash 0x10016844, get-off test 0x10016950, animation
// 0x10016a36, shift 0x10016daf, dynamics 0x100175a6, control 0x10017bd5).
//
// The two types. TRNG's "type 1" is RUBBER_BOAT (467; set-up 0x100bb1ad is
// called with 0x1d3 / 0x1d4), the other is MOTOR_BOAT (465):
//                      top    slow (WALK)   fast (SPRINT / DUCK)
//     rubber boat      110        36              185
//     motor boat       132        58              222
// and only the MOTOR boat can be left while it moves (WALK + a side key).
// Until log 827 both types ran with the rubber boat's numbers.
//
// The OCB, as the DLL reads it: 1 headlight, 2 no heavy triggers, 4 no normal
// triggers, 8 LOOK works on board, 0x10 engine off (no control, the boat runs
// down), 0x20 fuel management, 0x40 anchored, 0x80 "show fuel bar" (the SDK
// header's name, OCB_BOAT_SHOW_FUEL_BAR: with 0x20 the DLL shows bar 7, the fuel, at 1.3.0.7
// 0x100bf753 - BoatShowsFuelBar, log 1232; no installed boat sets both).
//
// FUEL (OCB 0x20, logs 829, 1188): the tank is counted down while a control key
// is held, and the engine is off (0x10 set) whenever it is empty. The tank is
// TRNG's Local Long Delta variable: the user control addresses it as 0x1054d348,
// and that is the DLL's variable block (pointer 0x101d9802 = 0x1054cfc8, set at
// 0x10044b5c) + 0x378 (the locals) + 8 (the third long) - so flipeffect 366
// ("move fuel to the boat tank") and every trigger or script that writes Local
// Long Delta fills it, a level start empties it and a save keeps it, as for any
// local variable. Log 829 searched only for the address itself, found five
// references and no writer, and called the feature unfinished: wrong. The
// source (1.3.1.0) names it outright, `Locals.VetNumeriLong[2]`.
// `T4P_DEBUG_BOAT_FUEL=<n>` fills the tank for a test, at the boat's first
// frame under Lara after the level (or a save) has loaded.
//
// ANCHORED (OCB 0x40, log 829): the DLL notes the ridden boat's position and
// heading at the start of every frame (0x1007b1bd) and the draw routine puts an
// anchored boat back on them (0x10015f60) - it cannot leave its place. The DLL
// leaves LARA where the frame's travel took her, so she would sit up to one
// frame's speed ahead of her boat; an error of the original, corrected here:
// she is put back with it.
//
// The water effects are in since log 828: the white water from the draw
// routine, the propeller's spray and bubbles, the headlight's beam.
// The headlight's white CONE (exe 0x463BD0, called by the DLL's draw routine)
// can never show for a boat: the routine draws only when the light flag at
// data +0x24 is set, the boats set it only with OCB 1, and TRNG's patch 0xEF
// leaves the routine at once for an item whose OCB has bit 1 (the motorbike's
// "no headlight"). Nothing to build (log 829).
// The light is in no save, in either engine: the boats' save bits are position,
// flags and animation (0x68), and the DLL's set-up (0x10016040) clears the light
// word (data +0x24) and the exe's lamp flag at every level load - after a load it
// is off until Lara gets on again (log 1177: read in the DLL, run in the port).
// The whirlpool (trng_whirlpool.cpp, log 841) reaches in at five places: the
// white water, the two ways off the boat and twice the height in the control.
// The "wake ribbon" is DEAD in the DLL: its points are made (0x10017033) and
// moved (0x10017200) but nothing reads the table to draw it - the white water
// one sees behind a TRNG boat is the mist above.

enum BOAT_TYPE {
	BOAT_TYPE_RUBBER,
	BOAT_TYPE_MOTOR
};

enum BOAT_STATES {
	BOAT_GETON,
	BOAT_STILL,
	BOAT_MOVING,
	BOAT_JUMPR,
	BOAT_JUMPL,
	BOAT_HIT,
	BOAT_FALL,
	BOAT_TURNR,
	BOAT_DEATH,
	BOAT_TURNL
};

// The headlight (OCB 1), the DLL's routine 0x1001597f: once Lara has left the
// get-on state, a torch beam from joint 0's (0, -300, 400) to (0, -300, 20780)
// along the boat's heading, flickering between 768 and 1023. The light is ON
// from the mount to the moment she starts to leave (data +0x24).
// (The exe's white cone never shows for a boat - see the file header.)
void TriggerBoatBeam(ITEM_INFO* item) {
	PHD_VECTOR s;
	PHD_VECTOR d;

	if (lara_item->current_anim_state == BOAT_GETON)
		return;

	s.x = 0;
	s.y = -300;
	s.z = 400;
	GetJointAbsPosition(item, &s, 0);
	d.x = 0;
	d.y = -300;
	d.z = 20780;
	GetJointAbsPosition(item, &d, 0);
	LaraTorch(&s, &d, item->pos.y_rot, (GetRandomControl() & 0xFF) + 768);
}

// TRNG's ADD_MIST worker as its vehicles call it (0x100619fc): a puff at an
// offset from one of the item's JOINTS - through the joint, whose axes are the
// mesh's, not the item's. `colour` is the MIST_COL index; every vehicle call
// passes FADD flag 1 (no sound).
static void BoatAddMist(ITEM_INFO* item, int32_t joint, int32_t x, int32_t y, int32_t z,
                        int32_t count, int32_t size, int32_t colour, int32_t persistence) {
	PHD_VECTOR pos;

	pos.x = x;
	pos.y = y;
	pos.z = z;
	GetJointAbsPosition(item, &pos, joint);
	TriggerAddMist(pos.x, pos.y, pos.z, ((uint16_t)item->pos.y_rot) >> 4, count, size, colour & 7, persistence);

	if (T4P_GETENV("T4P_DEBUG_BOAT")) {
		fprintf(stderr, "BOAT: mist joint %d off (%d,%d,%d) -> (%d,%d,%d) boat (%d,%d,%d) yrot %d size %d life %d\n", joint, x, y, z,
		        pos.x, pos.y, pos.z, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, (int32_t)item->pos.y_rot, size, persistence);
		fflush(stderr);
	}
}

// The white water a ridden boat throws up, from its DRAW routine (0x10015a1e,
// the routine the kayak's trail comes from too). Nothing while nobody rides a
// vehicle.
//   MOTOR boat, from speed 10: two white puffs astern at (+-380, 0, -512), size
//     speed / 20 + 1, and two further back and closer in at (+-130, 100, -700)
//     in MIST colour 5 (turquoise), size speed / 20 - 1 (1 when negative) - four
//     trails behind the boat, measured in the Monastery (log 828: for the
//     boat joint 0's axes ARE the item's, unlike the kayak's);
//   RUBBER boat, moving: two at (+-350, 0, -610), size speed / 30 + 1 - the left
//     one not on the boat's animation 19, the right one not on 9 - and one at
//     joint 2's (0, -50, 0), size speed / 30 - 2 (or 1).
// All last speed / 5 + 1.
// A boat that a whirlpool is pulling under throws it at rest too (0x10015a59).
static void BoatDrawEffects(ITEM_INFO* item) {
	int32_t speed = abs(item->speed);

	if (lara.vehicle == NO_ITEM)
		return;

	const int32_t life = (uint8_t)(speed / 5 + 1);
	const bool whirl = ng_whirl_caught && ng_whirl_sinking;

	if (item->object_number != T4PlusGetRubberBoatSlotID()) {
		if (speed < 10 && !whirl)
			return;

		int32_t size = speed / 20;
		int32_t small = size - 1;

		if (small < 0)
			small = 1;

		size++;
		BoatAddMist(item, 0, 380, 0, -512, 1, size, 0, life);
		BoatAddMist(item, 0, -380, 0, -512, 1, size, 0, life);
		BoatAddMist(item, 0, -130, 100, -700, 1, small, 5, life);
		BoatAddMist(item, 0, 130, 100, -700, 1, small, 5, life);
	} else {
		if (!speed && !whirl)
			return;

		int32_t size = speed / 30;
		int32_t small = size - 2;

		if (small < 0)
			small = 1;

		size++;

		const int32_t rel = item->anim_number - objects[item->object_number].anim_index;

		if (rel != 19)
			BoatAddMist(item, 0, -350, 0, -610, 1, size, 0, life);

		if (rel != 9)
			BoatAddMist(item, 0, 350, 0, -610, 1, size, 0, life);

		BoatAddMist(item, 2, 0, -50, 0, 1, small, 0, life);
	}
}

// The propeller's spray (type 0) and the dirt a grounded propeller kicks up
// (type 1) - one spark, DLL 0x10017332.
static void BoatSpray(int32_t x, int32_t y, int32_t z, int32_t speed, int16_t angle, int32_t type) {
	SPARKS* sptr;
	int32_t n, xv, zv;

	n = GetFreeSpark();

	if (n < 0)
		return;

	sptr = &spark[n];
	sptr->On = 1;
	sptr->sR = 0;
	sptr->sG = 0;
	sptr->sB = 0;
	sptr->dR = type ? 255 : 64;
	sptr->dG = sptr->dR;
	sptr->dB = sptr->dR;
	sptr->ColFadeSpeed = (uint8_t)((GetRandomControl() & 3) + 4);
	sptr->FadeToBlack = (uint8_t)(12 - (type << 3));
	sptr->TransType = 2;
	sptr->extras = 0;
	sptr->Life = (uint8_t)((GetRandomControl() & 3) + 20);
	sptr->sLife = sptr->Life;
	sptr->Dynamic = -1;
	sptr->x = x + (GetRandomControl() & 0xF) - 8;
	sptr->y = y + (GetRandomControl() & 0xF) - 8;
	sptr->z = z + (GetRandomControl() & 0xF) - 8;
	zv = (phd_cos(angle) * speed) >> 16;
	xv = (phd_sin(angle) * speed) >> 16;
	sptr->Yvel = (int16_t)(speed * 12);
	sptr->Xvel = (int16_t)((GetRandomControl() & 0x7F) + xv - 64);
	sptr->Zvel = (int16_t)((GetRandomControl() & 0x7F) + zv - 64);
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

	sptr->Def = (uint8_t)objects[T4PlusGetDefaultSpritesSlotID()].mesh_index;

	if (!type) {
		sptr->Scalar = 4;
		sptr->MaxYvel = 0;
		sptr->Gravity = 0;
		sptr->dSize = (uint8_t)((GetRandomControl() & 7) + (speed >> 1) + 16);
		sptr->sSize = (uint8_t)(sptr->dSize >> 2);
		sptr->Size = sptr->sSize;
	} else {
		sptr->Yvel = (int16_t)(-sptr->Yvel >> 5);
		sptr->Friction = 0;
		sptr->Scalar = 3;
		sptr->MaxYvel = 0;
		sptr->Gravity = (int16_t)((GetRandomControl() & 0x1F) + 32);
		sptr->dSize = (uint8_t)((GetRandomControl() & 7) + 16);
		sptr->sSize = sptr->dSize;
		sptr->Size = sptr->dSize;
	}
}

// The fuel tank is ng_local_delta (TRNG's Local Long Delta) - see the file
// header. T4P_DEBUG_BOAT_FUEL is applied once after InitialiseBoat, because the
// level start that follows the items' initialisation empties the locals.
static bool boat_fuel_debug_pending = false;

// Where the ridden boat stood at the start of the frame (DLL record 0x103de685:
// slot, heading, position) - what an ANCHORED boat is put back on.
static struct {
	int32_t slot;
	int16_t y_rot;
	int32_t x, y, z;
} boat_anchor = { -1, 0, 0, 0, 0 };

static int32_t TestWaterHeight(ITEM_INFO* item, int32_t z, int32_t x, PHD_VECTOR* pos) {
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
		floor = GetFloor(pos->x, pos->y, pos->z, &room_number);
		h = GetHeight(floor, pos->x, pos->y, pos->z);

		if (h == NO_HEIGHT)
			return h;
	}

	return h - 5;
}

static int32_t DoBoatDynamics(int32_t height, int32_t fallspeed, int32_t* ypos) {
	if (height <= *ypos) {
		fallspeed += (height - fallspeed - *ypos) >> 3;

		if (fallspeed < -20)      // 0x100163e1
			fallspeed = -20;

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

static int32_t BoatUserControl(ITEM_INFO* item) {
	BOAT_INFO* boat;
	int32_t no_turn, max_speed;

	boat = (BOAT_INFO*)item->data;
	no_turn = 1;

	// (The headlight is a flag in the DLL, set at the mount - see BoatGetOn.)

	if (item->pos.y_pos < boat->water - 128 || boat->water == NO_HEIGHT)
		return 1;

	// OCB 8: LOOK works on board (0x100160e8) - the bodies of the exe's two look
	// routines past their vehicle test, or the torso following the head.
	if (item->trigger_flags & BOAT_OCB_LOOK_AROUND) {
		if (input & IN_LOOK) {
			const int16_t vehicle = lara.vehicle;

			lara.vehicle = NO_ITEM;
			LookUpDown();
			LookLeftRight();
			lara.vehicle = vehicle;
		} else {
			lara.torso_y_rot = lara.head_y_rot;
			lara.torso_x_rot = lara.head_x_rot;
		}
	}

	// The get-off key is WALK in TRNG (`and edx, 0x80` at 0x1001612e), not TR5's
	// ROLL: standing still with WALK or LOOK held, a side key does not start
	// the boat.
	if ((input & IN_WALK || input & IN_LOOK) && !item->speed) {
		if (!(input & (IN_RSTEP | IN_RIGHT | IN_LSTEP | IN_LEFT)))
			item->speed = 0;
		else if (!(input & IN_WALK))
			item->speed = 20;
	} else {
		// The DLL works on a COPY of the keys from here on (eax); the keys
		// themselves stay whole for the get-off test that follows.
		int32_t in = input;
		bool turned = false;

		if (boat_fuel_debug_pending) {
			boat_fuel_debug_pending = false;
			if (const char* fuel = T4P_GETENV("T4P_DEBUG_BOAT_FUEL"))
				ng_local_delta = atoi(fuel);
		}

		// OCB 0x20: the engine runs while there is fuel (0x10016145).
		if (item->trigger_flags & BOAT_OCB_FUEL_MANAGEMENT) {
			if (ng_local_delta)
				item->trigger_flags &= ~BOAT_OCB_NO_FUEL;
			else
				item->trigger_flags |= BOAT_OCB_NO_FUEL;
		}

		// OCB 0x10: the engine is off - the boat runs down and takes no
		// control but the turn with the step keys (0x10016162).
		if (item->trigger_flags & BOAT_OCB_NO_FUEL) {
			if (item->speed)
				item->speed--;

			in &= ~(IN_ACTION | IN_JUMP | IN_RIGHT | IN_LEFT);
		}

		// A control key held burns fuel (0x1001617f).
		if ((item->trigger_flags & BOAT_OCB_FUEL_MANAGEMENT) && (in & (IN_ACTION | IN_JUMP | IN_RIGHT | IN_LEFT)))
			ng_local_delta--;

		if ((in & (IN_LSTEP | IN_LEFT)) && !(in & IN_JUMP) || (in & (IN_RSTEP | IN_RIGHT)) && in & IN_JUMP) {
			if (boat->boat_turn > 0)
				boat->boat_turn -= 45;
			else {
				boat->boat_turn -= 22;

				if (boat->boat_turn < -DEGREES_TO_ROTATION(4))
					boat->boat_turn = -DEGREES_TO_ROTATION(4);
			}

			turned = true;
		} else if ((in & (IN_RSTEP | IN_RIGHT)) && !(in & IN_JUMP) || (in & (IN_LSTEP | IN_LEFT)) && in & IN_JUMP) {
			if (boat->boat_turn < 0)
				boat->boat_turn += 45;
			else {
				boat->boat_turn += 22;

				if (boat->boat_turn > DEGREES_TO_ROTATION(4))
					boat->boat_turn = DEGREES_TO_ROTATION(4);
			}

			turned = true;
		}

		// After a turn the DLL reads the keys afresh (0x10016203); with the
		// engine off and no fuel only WALK and the two side keys are left, and
		// those only with WALK held.
		if (turned) {
			in = input;

			if ((item->trigger_flags & BOAT_OCB_NO_FUEL) && !ng_local_delta)
				in = (in & IN_WALK) ? in & (IN_WALK | IN_RIGHT | IN_LEFT) : 0;

			no_turn = 0;
		}

		if (in & IN_JUMP) {
			if (item->speed > 0)
				item->speed -= 5;
			else if (item->speed > -20)
				item->speed -= 2;
		} else if (in & IN_ACTION) {
			// 0x10016265: the numbers of the boat's own type; the fast one
			// with SPRINT or DUCK (`test eax, 0x60000000`) - and that burns
			// fuel a second time.
			const bool rubber = item->object_number == T4PlusGetRubberBoatSlotID();

			if (in & (IN_SPRINT | IN_DUCK)) {
				if ((item->trigger_flags & BOAT_OCB_FUEL_MANAGEMENT) && ng_local_delta)
					ng_local_delta--;

				max_speed = rubber ? 185 : 222;
			} else if (in & IN_WALK)
				max_speed = rubber ? 36 : 58;
			else
				max_speed = rubber ? 110 : 132;

			if (item->speed < max_speed)
				item->speed = int16_t(5 * item->speed / (2 * max_speed) + item->speed + 2);
			else if (item->speed > max_speed + 1)
				item->speed--;
		} else if (item->speed >= 0 && item->speed < 20 && (in & (IN_RSTEP | IN_RIGHT | IN_LSTEP | IN_LEFT))) {
			if (!item->speed && !(in & IN_ROLL))
				item->speed = 20;
		} else if (item->speed > 1)
			item->speed--;
		else
			item->speed = 0;
	}

	return no_turn;
}

// May Lara get off towards `angle`? (0x10016950; the DLL's argument is the
// angle itself.) Until log 827 this took a side and was CALLED with an angle,
// so for half of all headings it looked at the wrong side of the boat.
// Refused inside a whirlpool (0x10016946).
// T4P_DEBUG_BOAT=1 prints each answer and its reason (log 1176).
static int32_t BoatGetOffAnswer(int16_t angle, int32_t answer, const char* why, int32_t value, int32_t value2 = 0) {
	if (T4P_GETENV("T4P_DEBUG_BOAT")) {
		if (answer)
			fprintf(stderr, "BOAT: getoff angle=%d -> YES (floor dy %d, ceiling dy %d) gc=%u\n", (int32_t)angle, value, value2,
			        (uint32_t)GlobalCounter);
		else
			fprintf(stderr, "BOAT: getoff angle=%d -> refused (%s %d) gc=%u\n", (int32_t)angle, why, value, (uint32_t)GlobalCounter);

		fflush(stderr);
	}

	return answer;
}

static int32_t CanGetOff(int16_t angle) {
	ITEM_INFO* item;
	FLOOR_INFO* floor;
	int32_t x, y, z, h, c;
	int16_t room_number;

	if (ng_whirl_caught)
		return BoatGetOffAnswer(angle, 0, "whirlpool", 0);

	item = &items[lara.vehicle];
	x = item->pos.x_pos + ((BLOCK_SIZE * phd_sin(angle)) >> W2V_SHIFT);
	y = item->pos.y_pos;
	z = item->pos.z_pos + ((BLOCK_SIZE * phd_cos(angle)) >> W2V_SHIFT);
	room_number = item->room_number;
	floor = GetFloor(x, y, z, &room_number);
	h = GetHeight(floor, x, y, z);

	if (h - item->pos.y_pos < -HALF_BLOCK_SIZE)
		return BoatGetOffAnswer(angle, 0, "a wall or a step up, dy", h - item->pos.y_pos);

	if (height_type == BIG_SLOPE || height_type == DIAGONAL)
		return BoatGetOffAnswer(angle, 0, "a steep or diagonal slope, type", (int32_t)height_type);

	c = GetCeiling(floor, x, y, z);

	// 762, not three clicks: `cmp ecx, 0xfffffd06` / `cmp ecx, 0x2fa`.
	if (c - item->pos.y_pos > -762)
		return BoatGetOffAnswer(angle, 0, "a low ceiling, dy", c - item->pos.y_pos);

	if (h - c < 762)
		return BoatGetOffAnswer(angle, 0, "too little headroom, h-c", h - c);

	return BoatGetOffAnswer(angle, 1, "", h - item->pos.y_pos, c - item->pos.y_pos);
}

// What the DLL does the moment Lara starts to leave (0x10016be0): the WALK key is
// taken away, her hands are free again, the headlight goes out.
static void BoatLeave(BOAT_INFO* boat) {
	input &= ~IN_WALK;
	lara.gun_status = LG_NO_ARMS;
	boat->light_intensity = 0;
	bLaraTorch = 0;
}

// The landing splash (0x10016844). The DLL writes TR3's words one after the other
// into TR4's structure: its source maps them with a table that forgets TR4's pad
// after the inner ring, so from there on each field gets its neighbour's value
// (the pad 96, MiddleSize 224, MiddleRadVel the fall's -fs<<6, MiddleYVel 128,
// OuterRad 272; the outer ring's size and speed keep what the last splash left -
// re-read in log 1176). The kayak's splash has the same error. Not reproduced
// (log 823's ruling): these are the values by their meaning.
static void BoatSplash(ITEM_INFO* item, int32_t fallspeed, int32_t water) {
	splash_setup.x = item->pos.x_pos;
	splash_setup.y = water;
	splash_setup.z = item->pos.z_pos;
	splash_setup.InnerRad = 64;
	splash_setup.InnerSize = 48;
	splash_setup.InnerRadVel = 160;
	splash_setup.InnerYVel = (int16_t)(-fallspeed << 7);
	splash_setup.MiddleRad = 96;
	splash_setup.MiddleSize = 96;
	splash_setup.MiddleRadVel = 224;
	splash_setup.MiddleYVel = (int16_t)(-fallspeed << 6);
	splash_setup.OuterRad = 128;
	splash_setup.OuterSize = 128;
	splash_setup.OuterRadVel = 272;
	SetupSplash(&splash_setup);
	SplashCount = 16;
}

static void BoatAnimation(ITEM_INFO* item, int32_t collide) {
	BOAT_INFO* boat;

	boat = (BOAT_INFO*)item->data;

	int16_t boat_slot_id = NO_ITEM;
	int16_t boat_extra_slot_id = NO_ITEM;
	if (item->object_number == T4PlusGetMotorBoatSlotID()) {
		boat_extra_slot_id = T4PlusGetMotorBoatExtraSlotID();
	} else if (item->object_number == T4PlusGetRubberBoatSlotID()) {
		// Was the MOTOR boat's rider slot - a copy of the branch above; the
		// collision and control routines below use the rubber one (log 716).
		boat_extra_slot_id = T4PlusGetRubberBoatExtraSlotID();
	} else {
		return;
	}

	boat_slot_id = item->object_number;

	if (lara_item->hit_points <= 0) {
		if (lara_item->current_anim_state != BOAT_DEATH) {
			lara_item->anim_number = objects[boat_extra_slot_id].anim_index + 18;
			lara_item->frame_number = anims[lara_item->anim_number].frame_base;
			lara_item->current_anim_state = BOAT_DEATH;
			lara_item->goal_anim_state = BOAT_DEATH;
		}
	} else if (item->pos.y_pos < boat->water - 128 && item->fallspeed > 0) {
		if (lara_item->current_anim_state != BOAT_FALL) {
			lara_item->anim_number = objects[boat_extra_slot_id].anim_index + 15;
			lara_item->frame_number = anims[lara_item->anim_number].frame_base;
			lara_item->current_anim_state = BOAT_FALL;
			lara_item->goal_anim_state = BOAT_FALL;
		}
	} else if (collide) {
		if (lara_item->current_anim_state != BOAT_HIT) {
			lara_item->anim_number = int16_t(objects[boat_extra_slot_id].anim_index + collide);
			lara_item->frame_number = anims[lara_item->anim_number].frame_base;
			lara_item->current_anim_state = BOAT_HIT;
			lara_item->goal_anim_state = BOAT_HIT;
		}
	} else {
		switch (lara_item->current_anim_state) {
			case BOAT_STILL:
				// 0x10016b9d: WALK + a side key, at rest, where there is room.
				if (input & IN_WALK && !item->speed) {
					if (input & (IN_RSTEP | IN_RIGHT) && CanGetOff((int16_t)(item->pos.y_rot + 0x4000))) {
						BoatLeave(boat);
						lara_item->goal_anim_state = BOAT_JUMPR;
					} else if (input & (IN_LSTEP | IN_LEFT) && CanGetOff((int16_t)(item->pos.y_rot - 0x4000))) {
						BoatLeave(boat);
						lara_item->goal_anim_state = BOAT_JUMPL;
					}
				}

				if (!(item->trigger_flags & BOAT_OCB_NO_FUEL) && item->speed > 0)
					lara_item->goal_anim_state = BOAT_MOVING;

				break;

			case BOAT_MOVING:
				if ((item->trigger_flags & BOAT_OCB_NO_FUEL) || item->speed <= 0)
					lara_item->goal_anim_state = BOAT_STILL;
				else if (item->object_number != T4PlusGetRubberBoatSlotID() && !ng_whirl_caught && (input & IN_WALK) &&
				         (input & (IN_RSTEP | IN_RIGHT | IN_LSTEP | IN_LEFT))) {
					// 0x10016ca3: the MOTOR boat can be left while it moves -
					// WALK + a side key, and no test for room; not inside a
					// whirlpool (0x10016cb0).
					BoatLeave(boat);
					lara_item->goal_anim_state = (input & (IN_RSTEP | IN_RIGHT)) ? BOAT_JUMPR : BOAT_JUMPL;
				} else if (input & (IN_RSTEP | IN_RIGHT))
					lara_item->goal_anim_state = BOAT_TURNR;
				else if (input & (IN_LSTEP | IN_LEFT))
					lara_item->goal_anim_state = BOAT_TURNL;

				break;

			case BOAT_FALL:
				lara_item->goal_anim_state = BOAT_MOVING;
				break;

			case BOAT_TURNR:
				if ((item->trigger_flags & BOAT_OCB_NO_FUEL) || item->speed <= 0)
					lara_item->goal_anim_state = BOAT_STILL;
				else if (!(input & (IN_RSTEP | IN_RIGHT)))
					lara_item->goal_anim_state = BOAT_MOVING;

				break;

			case BOAT_TURNL:
				if ((item->trigger_flags & BOAT_OCB_NO_FUEL) || item->speed <= 0)
					lara_item->goal_anim_state = BOAT_STILL;
				else if (!(input & (IN_LSTEP | IN_LEFT)))
					lara_item->goal_anim_state = BOAT_MOVING;

				break;
		}
	}
}

static void DoBoatShift(int32_t item_number) {
	ITEM_INFO* item;
	ITEM_INFO* boat;
	int32_t item_num, x, z, dist;

	item = &items[item_number];

	for (item_num = room[item->room_number].item_number; item_num != NO_ITEM; item_num = boat->next_item) {
		boat = &items[item_num];

		if ((boat->object_number == T4PlusGetMotorBoatSlotID() || boat->object_number == T4PlusGetRubberBoatSlotID())
		        && item_num != item_number && lara.vehicle != item_num) {
			x = boat->pos.z_pos - item->pos.z_pos;
			z = boat->pos.x_pos - item->pos.x_pos;
			dist = SQUARE(x) + SQUARE(z);

			if (dist < 1000000) {
				item->pos.x_pos = boat->pos.x_pos - 1000000 * z / dist;
				item->pos.z_pos = boat->pos.z_pos - 1000000 * x / dist;
			}

			break;
		}
	}
}

static int32_t BoatDynamics(int16_t item_number) {
	ITEM_INFO* item;
	BOAT_INFO* boat;
	FLOOR_INFO* floor;
	PHD_VECTOR pos, newPos;
	PHD_VECTOR flPos, frPos, blPos, brPos, fmPos, flPos2, frPos2, blPos2, brPos2, fmPos2;
	int32_t front_left, front_right, back_left, back_right, front_mid, front_left2, front_right2, back_left2, back_right2, front_mid2;
	int32_t slip, shift, h, anim, dx, dz, speed;
	int16_t room_number;

	item = &items[item_number];
	boat = (BOAT_INFO*)item->data;
	item->pos.z_rot -= boat->tilt_angle;

	front_left = TestWaterHeight(item, 750, -300, &flPos);
	front_right = TestWaterHeight(item, 750, 300, &frPos);
	back_left = TestWaterHeight(item, -750, -300, &blPos);
	back_right = TestWaterHeight(item, -750, 300, &brPos);
	front_mid = TestWaterHeight(item, 1000, 0, &fmPos);
	pos.x = item->pos.x_pos;
	pos.y = item->pos.y_pos;
	pos.z = item->pos.z_pos;

	if (blPos.y > back_left)
		blPos.y = back_left;

	if (brPos.y > back_right)
		brPos.y = back_right;

	if (flPos.y > front_left)
		flPos.y = front_left;

	if (frPos.y > front_right)
		frPos.y = front_right;

	if (fmPos.y > front_mid)
		fmPos.y = front_mid;

	item->pos.y_rot += int16_t(boat->extra_rotation + boat->boat_turn);
	boat->tilt_angle = int16_t(6 * boat->boat_turn);

	item->pos.x_pos += (item->speed * phd_sin(item->pos.y_rot)) >> W2V_SHIFT;
	item->pos.z_pos += (item->speed * phd_cos(item->pos.y_rot)) >> W2V_SHIFT;

	if (item->speed < 0)
		boat->prop_rot += 6006;
	else
		boat->prop_rot += DEGREES_TO_ROTATION(3) * item->speed + DEGREES_TO_ROTATION(2);

	slip = (30 * phd_sin(item->pos.z_rot)) >> W2V_SHIFT;

	if (!slip && item->pos.z_rot)
		slip = item->pos.z_rot <= 0 ? -1 : 1;

	item->pos.x_pos += (slip * phd_cos(item->pos.y_rot)) >> W2V_SHIFT;
	item->pos.z_pos -= (slip * phd_sin(item->pos.y_rot)) >> W2V_SHIFT;

	slip = (10 * phd_sin(item->pos.x_rot)) >> W2V_SHIFT;

	if (!slip && item->pos.x_rot)
		slip = item->pos.x_rot <= 0 ? -1 : 1;

	item->pos.x_pos -= (slip * phd_sin(item->pos.y_rot)) >> W2V_SHIFT;
	item->pos.z_pos -= (slip * phd_cos(item->pos.y_rot)) >> W2V_SHIFT;

	newPos.x = item->pos.x_pos;
	newPos.z = item->pos.z_pos;
	DoBoatShift(item_number);

	shift = 0;
	back_left2 = TestWaterHeight(item, -750, -300, &blPos2);

	if (back_left2 < blPos.y - 128)
		shift = KayakDoShift(item, &blPos2, &blPos);

	back_right2 = TestWaterHeight(item, -750, 300, &brPos2);

	if (back_right2 < brPos.y - 128)
		shift += KayakDoShift(item, &brPos2, &brPos);

	front_left2 = TestWaterHeight(item, 750, -300, &flPos2);

	if (front_left2 < flPos.y - 128)
		shift += KayakDoShift(item, &flPos2, &flPos);

	front_right2 = TestWaterHeight(item, 750, 300, &frPos2);

	if (front_right2 < frPos.y - 128)
		shift += KayakDoShift(item, &frPos2, &frPos);

	if (!slip) {
		front_mid2 = TestWaterHeight(item, 1000, 0, &fmPos2);

		if (front_mid2 < fmPos.y - 128)
			KayakDoShift(item, &fmPos2, &fmPos);
	}

	room_number = item->room_number;
	floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	h = GetWaterHeight(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, room_number);

	if (h == NO_HEIGHT)
		h = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

	if (h < item->pos.y_pos - 128)
		KayakDoShift(item, (PHD_VECTOR*)&item->pos, &pos);

	boat->extra_rotation = (int16_t)shift;
	anim = GetCollisionAnim(item, &newPos, nullptr);

	if (slip || anim) {
		dx = item->pos.x_pos - pos.x;
		dz = item->pos.z_pos - pos.z;
		speed = (dx * phd_sin(item->pos.y_rot) + dz * phd_cos(item->pos.y_rot)) >> W2V_SHIFT;

		if (lara.vehicle == item_number && item->speed > RUBBER_BOAT_TOP_SPEED + 5 && speed < item->speed - 10) {
			lara_item->hit_points -= item->speed;
			lara_item->hit_status = 1;
			SoundEffect(SFX_LARA_INJURY, &lara_item->pos, SFX_DEFAULT);
			speed >>= 1;
			item->speed >>= 1;
		}

		if (slip) {
			if (item->speed <= RUBBER_BOAT_TOP_SPEED + 10)
				item->speed = (int16_t)speed;
		} else if (item->speed > 0 && speed < item->speed)
			item->speed = (int16_t)speed;
		else if (item->speed < 0 && speed > item->speed)
			item->speed = (int16_t)speed;

		if (item->speed < -20)
			item->speed = -20;
	}
	return anim;
}

static int32_t BoatCheckGeton(int16_t item_num, COLL_INFO *coll) {
	ITEM_INFO* item;
	int32_t dx, dz, pass;
	int16_t ang;

	if (lara.gun_status != LG_NO_ARMS)
		return 0;

	item = &items[item_num];
	dx = lara_item->pos.x_pos - item->pos.x_pos;
	dz = lara_item->pos.z_pos - item->pos.z_pos;

	if ((dz * phd_cos(-item->pos.y_rot) - dx * phd_sin(-item->pos.y_rot)) >> W2V_SHIFT > HALF_BLOCK_SIZE)
		return 0;

	pass = 0;
	ang = item->pos.y_rot - lara_item->pos.y_rot;

	if (lara.water_status == LW_SURFACE || lara.water_status == LW_WADE) {
		if (!(input & IN_ACTION) || lara_item->gravity_status || item->speed)
			return 0;

		if (ang > 0x2000 && ang < 0x6000)
			pass = 1;
		else if (ang > -0x6000 && ang < -0x2000)
			pass = 2;
	} else if (lara.water_status == LW_ABOVE_WATER) {
		if (lara_item->fallspeed > 0) {
			if (lara_item->pos.y_pos + HALF_BLOCK_SIZE > item->pos.y_pos)
				pass = 3;
		} else if (!lara_item->fallspeed) {
			if (ang > -0x6000 && ang < 0x6000) {
				if (lara_item->pos.x_pos == item->pos.x_pos &&
				        lara_item->pos.y_pos == item->pos.y_pos &&
				        lara_item->pos.z_pos == item->pos.z_pos)
					pass = 4;
				else
					pass = 3;
			}
		}
	}

	if (pass) {
		if (!TestBoundsCollide(item, lara_item, coll->radius))
			return 0;

		if (!TestCollision(item, lara_item))
			return 0;
	}

	return pass;
}

void InitialiseBoat(int16_t item_num) {
	ITEM_INFO* item;
	BOAT_INFO* boat;

	item = &items[item_num];
	boat = (BOAT_INFO*)game_malloc(sizeof(BOAT_INFO));
	item->data = boat;
	boat->boat_turn = 0;
	boat->right_fallspeed = 0;
	boat->left_fallspeed = 0;
	boat->tilt_angle = 0;
	boat->extra_rotation = 0;
	boat->water = 0;
	boat->pitch = 0;
	boat->light_intensity = 0;

	// T4P_DEBUG_BOAT_FUEL=<n>: fill the tank (Local Long Delta) for a test - at
	// the boat's first frame under Lara, after the level start has emptied it.
	if (T4P_GETENV("T4P_DEBUG_BOAT_FUEL"))
		boat_fuel_debug_pending = true;
}

void BoatCollision(int16_t item_num, ITEM_INFO* l, COLL_INFO* coll) {
	int32_t geton;

	if (l->hit_points < 0 || lara.vehicle != NO_ITEM)
		return;

	BOAT_INFO *boat = (BOAT_INFO*)items[item_num].data;
	// 0x100165d4: a boat whose light is on throws its beam from here too.
	if (boat->light_intensity)
		TriggerBoatBeam(&items[item_num]);

	geton = BoatCheckGeton(item_num, coll);

	if (!geton) {
		coll->enable_baddie_push = true;

		// As for the kayak (0x10016607): TRNG clears tomb4's "working on
		// moveables" byte around the push, so that the room change the push
		// makes for a surface-swimming Lara is not deferred past the one that
		// undoes it.
		const bool saved_item_loop = InItemControlLoop;

		InItemControlLoop = false;
		ObjectCollision(item_num, l, coll);
		InItemControlLoop = saved_item_loop;
		return;
	}

	BoatGetOn(item_num, l, geton);
}

// The mount itself, split out of BoatCollision unchanged so that
// T4P_DEBUG_MOUNT_VEHICLE can seat Lara in a boat without the approach test
// (log 718). `geton` is BoatCheckGeton's answer: 1 right, 2 left, 3 jump, 4 back.
void BoatGetOn(int16_t item_num, ITEM_INFO* l, int32_t geton) {
	ITEM_INFO* item;

	// T4P_DEBUG_BOAT_OCB here too (log 1177): a boat nobody rides has not run its
	// control yet, so the forced OCB must be in place before the OCB 1 test below.
	if (const char* ocb = T4P_GETENV("T4P_DEBUG_BOAT_OCB"))
		items[item_num].trigger_flags = (int16_t)atoi(ocb);

	// 0x10016629: a flare in hand is dropped, and Lara's hands are busy from
	// here until she starts to leave.
	if (lara.gun_type == WEAPON_FLARE) {
		CreateFlare(FLARE_ITEM, 0);
		undraw_flare_meshes();
		lara.flare_control_left = 0;
		lara.gun_type = WEAPON_NONE;
		lara.request_gun_type = WEAPON_NONE;
		lara.flare_age = 0;
	}

	lara.gun_status = LG_HANDS_BUSY;
	lara.vehicle = item_num;
	int16_t extra_animation_slot = NO_ITEM;

	if (items[item_num].object_number == T4PlusGetMotorBoatSlotID())
		extra_animation_slot = T4PlusGetMotorBoatExtraSlotID();
	else if (items[item_num].object_number == T4PlusGetRubberBoatSlotID())
		extra_animation_slot = T4PlusGetRubberBoatExtraSlotID();

	if (extra_animation_slot != NO_ITEM) {
		if (geton == 1)
			l->anim_number = objects[extra_animation_slot].anim_index + 8;
		else if (geton == 2)
			l->anim_number = objects[extra_animation_slot].anim_index;
		else if (geton == 3)
			l->anim_number = objects[extra_animation_slot].anim_index + 6;
		else
			l->anim_number = objects[extra_animation_slot].anim_index + 1;
	}

	lara.water_status = LW_ABOVE_WATER;
	item = &items[item_num];

	// 0x10016737: OCB 1 switches the headlight on.
	if (item->trigger_flags & BOAT_OCB_HEADLIGHT)
		((BOAT_INFO*)item->data)->light_intensity = 1;

	// 0x10016777: the boat is brought to rest and level.
	item->pos.z_rot = 0;
	item->pos.x_rot = 0;
	item->speed = 0;
	item->fallspeed = 0;

	l->pos.x_pos = item->pos.x_pos;
	l->pos.y_pos = item->pos.y_pos - 5;
	l->pos.z_pos = item->pos.z_pos;
	l->pos.x_rot = 0;
	l->pos.y_rot = item->pos.y_rot;
	l->pos.z_rot = 0;
	l->gravity_status = 0;
	l->speed = 0;
	l->fallspeed = 0;
	l->frame_number = anims[l->anim_number].frame_base;
	l->current_anim_state = 0;
	l->goal_anim_state = 0;

	if (l->room_number != item->room_number)
		ItemNewRoom(lara.item_number, item->room_number);

	AnimateItem(l);

	if (item->status != ITEM_ACTIVE) {
		AddActiveItem(item_num);
		item->status = ITEM_ACTIVE;
	}

	MOD_LEVEL_AUDIO_INFO *audio_info = get_game_mod_level_audio_info(gfCurrentLevel);
	if (audio_info->boat_track >= 0) {
		S_CDPlay(audio_info->boat_track, 0);
	}
}

void BoatControl(int16_t item_num, BOAT_TYPE boat_type) {
	ITEM_INFO* item;
	BOAT_INFO* boat;
	FLOOR_INFO* floor;
	PHD_3DPOS bubble;
	PHD_VECTOR flPos, frPos, pos;
	int32_t hitWall, driving, no_turn, front_left, front_right, h, wh, x, y, z, leaving, ceiling, pitch;
	int16_t room_number, fallspeed, x_rot, z_rot, ang;

	item = &items[item_num];
	boat = (BOAT_INFO*)item->data;
	no_turn = 1;
	driving = 0;

	// T4P_DEBUG_BOAT_OCB=<n>: give every boat this OCB, every frame (a loaded
	// save brings its own) - the only way to run the modes no installed level
	// sets (log 829).
	if (const char* ocb = T4P_GETENV("T4P_DEBUG_BOAT_OCB"))
		item->trigger_flags = (int16_t)atoi(ocb);

	// T4P_DEBUG_BOAT_WARP="<gc>:x,y,z,yrot,room[,speed]" (log 1176): at that
	// GlobalCounter the RIDDEN boat and Lara are put there, level and still, and the
	// camera with them (the kayak's warp left it behind until log 1175) - a test of a
	// place beside a wall, or of a drop onto water (give a y above the surface: the
	// boat falls by itself). The optional speed (log 1177) sets the boat going
	// without ACTION, which a run where Lara can die may not press.
	if (const char* warp = T4P_GETENV("T4P_DEBUG_BOAT_WARP")) {
		uint32_t at;
		int32_t wx, wy, wz, wyrot, wroom, wspeed = 0;
		const int32_t got = sscanf(warp, "%u:%d,%d,%d,%d,%d,%d", &at, &wx, &wy, &wz, &wyrot, &wroom, &wspeed);

		if (lara.vehicle == item_num && got >= 6 &&
		        (uint32_t)GlobalCounter == at && wroom >= 0 && wroom < number_rooms) {
			item->pos.x_pos = wx;
			item->pos.y_pos = wy;
			item->pos.z_pos = wz;
			item->pos.x_rot = 0;
			item->pos.y_rot = (int16_t)wyrot;
			item->pos.z_rot = 0;
			item->speed = (int16_t)wspeed;
			item->fallspeed = 0;
			boat->boat_turn = 0;
			boat->left_fallspeed = 0;
			boat->right_fallspeed = 0;
			boat->tilt_angle = 0;
			lara_item->pos = item->pos;

			if (item->room_number != wroom)
				ItemNewRoom(item_num, (int16_t)wroom);

			if (lara_item->room_number != wroom)
				ItemNewRoom(lara.item_number, (int16_t)wroom);

			CameraReseatAt(wx, wy, wz, (int16_t)wroom);
			fprintf(stderr, "BOAT_WARP: gc=%u boat %d and Lara put at (%d,%d,%d) yrot %d room %d speed %d\n", (uint32_t)GlobalCounter,
			        (int32_t)item_num, wx, wy, wz, wyrot, wroom, wspeed);
			fflush(stderr);
			return;      // the room change can be deferred to the end of the item loop
		}
	}

	// The DLL notes the ridden boat's place at the start of the frame
	// (0x1007b1bd, from its frame routine at 0x1007b571); nothing moves a boat
	// between there and its own control.
	if (lara.vehicle == item_num) {
		boat_anchor.slot = item->object_number;
		boat_anchor.y_rot = item->pos.y_rot;
		boat_anchor.x = item->pos.x_pos;
		boat_anchor.y = item->pos.y_pos;
		boat_anchor.z = item->pos.z_pos;
	}

	hitWall = BoatDynamics(item_num);
	front_left = TestWaterHeight(item, 750, -300, &flPos);
	front_right = TestWaterHeight(item, 750, 300, &frPos);

	// 0x10017c74: a whirlpool that pulls under holds the height - of every
	// boat whose control runs, as the DLL has it.
	if (ng_whirl_sinking)
		item->pos.y_pos = ng_whirl_hold_y;

	int16_t boat_slot_id = NO_ITEM;
	int16_t boat_extra_slot_id = NO_ITEM;
	if (boat_type == BOAT_TYPE_RUBBER) {
		boat_slot_id = T4PlusGetRubberBoatSlotID();
		boat_extra_slot_id = T4PlusGetRubberBoatExtraSlotID();
	} else if (boat_type == BOAT_TYPE_MOTOR) {
		boat_slot_id = T4PlusGetMotorBoatSlotID();
		boat_extra_slot_id = T4PlusGetMotorBoatExtraSlotID();
	} else {
		return;
	}

	boat_slot_id = items[item_num].object_number;

	room_number = item->room_number;
	floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	h = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
	ceiling = GetCeiling(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

	if (lara.vehicle == item_num) {
		if (!(item->trigger_flags & BOAT_OCB_SKIP_REGULAR_TRIGGERS)) {
			TestTriggers(trigger_index, false, 0);
			NGWhirlpoolDebugTrigger();      // T4P_DEBUG_WHIRL's at = 1 (log 1178)
		}
		if (!(item->trigger_flags & BOAT_OCB_SKIP_HEAVY_TRIGGERS))
			TestTriggers(trigger_index, true, 0);
	}

	boat->water = GetWaterHeight(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, room_number);
	wh = boat->water;

	if (lara.vehicle == item_num && lara_item->hit_points > 0) {
		if (lara_item->current_anim_state && (lara_item->current_anim_state <= BOAT_MOVING || lara_item->current_anim_state > BOAT_JUMPL)) {
			driving = 1;
			no_turn = BoatUserControl(item);
		}
	} else if (item->speed > 1)
		item->speed--;
	else
		item->speed = 0;

	if (no_turn) {
		if (boat->boat_turn < -45)
			boat->boat_turn += 45;
		else if (boat->boat_turn > 45)
			boat->boat_turn -= 45;
		else
			boat->boat_turn = 0;
	}

	item->floor = h - 5;

	if (boat->water == NO_HEIGHT)
		boat->water = h;
	else
		boat->water -= 5;

	boat->left_fallspeed = DoBoatDynamics(front_left, boat->left_fallspeed, &flPos.y);
	boat->right_fallspeed = DoBoatDynamics(front_right, boat->right_fallspeed, &frPos.y);

	fallspeed = item->fallspeed;
	item->fallspeed = (int16_t)DoBoatDynamics(boat->water, item->fallspeed, &item->pos.y_pos);

	// 0x10017e44: coming down hard onto water throws a splash.
	if (fallspeed - item->fallspeed > 32 && !item->fallspeed && wh != NO_HEIGHT) {
		BoatSplash(item, fallspeed - item->fallspeed, wh);

		if (T4P_GETENV("T4P_DEBUG_BOAT")) {
			fprintf(stderr, "BOAT: landing gc=%u fallspeed %d -> 0, splash at water %d (y %d)\n", (uint32_t)GlobalCounter,
			        (int32_t)fallspeed, wh, item->pos.y_pos);
			fflush(stderr);
		}
	}

	//if (fallspeed - item->fallspeed > 32 && !item->fallspeed && wh != NO_HEIGHT)
	//	BoatSplash(item, fallspeed - item->fallspeed, wh);

	h = frPos.y + flPos.y;

	if (h >= 0)
		h >>= 1;
	else
		h = -abs(h) >> 1;

	x_rot = (int16_t)phd_atan(750, item->pos.y_pos - h);
	z_rot = (int16_t)phd_atan(300, h - flPos.y);

	item->pos.x_rot += (x_rot - item->pos.x_rot) >> 1;
	item->pos.z_rot += (z_rot - item->pos.z_rot) >> 1;

	if (!x_rot && abs(item->pos.x_rot) < 4)
		item->pos.x_rot = 0;

	if (!z_rot && abs(item->pos.z_rot) < 4)
		item->pos.z_rot = 0;

	if (lara.vehicle == item_num) {
		if (ng_whirl_sinking)      // 0x10017fe1
			item->pos.y_pos = ng_whirl_hold_y;

		BoatAnimation(item, hitWall);

		if (boat->light_intensity)
			TriggerBoatBeam(item);

		if (room_number != item->room_number) {
			ItemNewRoom(item_num, room_number);
			ItemNewRoom(lara.item_number, room_number);
		}

		// A script forced Lara into an animation that is not one of the boat's
		// while she steers (see BikeControl's guard and T4PlusRiderAnimMirrors):
		// the mirror below would index anims[] in front of the table. Same
		// answer as the bike's: she keeps the forced animation where the
		// script put her, the boat drifts on without her (log 762).
		if (lara_item->hit_points > 0 && !T4PlusRiderAnimMirrors(boat_slot_id, boat_extra_slot_id)) {
			Log(1, "BoatControl: Lara's animation %d is not one of the boat's rider set (from %d) - a script moved her off the boat; dismounting (log 762)",
			    (int32_t)lara_item->anim_number, (int32_t)objects[boat_extra_slot_id].anim_index);
			NGLaraAnimWatchReport("BoatControl guard");
			boat->boat_turn = 0;
			lara.vehicle = NO_ITEM;
			lara.gun_status = LG_NO_ARMS;
			lara.hit_direction = -1;
			return;
		}

		item->pos.z_rot += boat->tilt_angle;
		lara_item->pos.x_pos = item->pos.x_pos;
		lara_item->pos.y_pos = item->pos.y_pos;
		lara_item->pos.z_pos = item->pos.z_pos;
		lara_item->pos.x_rot = item->pos.x_rot;
		lara_item->pos.y_rot = item->pos.y_rot;
		lara_item->pos.z_rot = item->pos.z_rot;

		AnimateItem(lara_item);

		if (lara_item->hit_points > 0 && T4PlusRiderAnimMirrors(boat_slot_id, boat_extra_slot_id)) {
			item->anim_number = objects[boat_slot_id].anim_index + lara_item->anim_number - objects[boat_extra_slot_id].anim_index;
			item->frame_number = lara_item->frame_number + anims[item->anim_number].frame_base - anims[lara_item->anim_number].frame_base;
		}

		camera.target_elevation = -DEGREES_TO_ROTATION(20);
		camera.target_distance = (BLOCK_SIZE * 2);
	} else {
		if (room_number != item->room_number)
			ItemNewRoom(item_num, room_number);

		item->pos.z_rot += boat->tilt_angle;
	}

	boat->pitch += (item->speed - boat->pitch) >> 2;

	// (The DLL moves the engine pitch once a frame, 0x10018149; the second,
	// ceiling-dependent step that stood here is not in it.)
	(void)ceiling;
	(void)pitch;

	if (boat_type == BOAT_TYPE_MOTOR) {
		if (item->speed > 8) {      // `cmp word [esi+0x1e], 8`, 0x1001815f
			int16_t sound_effect_id = get_game_mod_level_audio_info(gfCurrentLevel)->motorboat_moving_sfx_id;
			if (sound_effect_id >= 0)
				SoundEffect(sound_effect_id, &item->pos, SFX_SETPITCH + ((0x10000 - (MOTOR_BOAT_TOP_SPEED - boat->pitch) * 100) << 8));
		} else if (driving) {
			int16_t sound_effect_id = get_game_mod_level_audio_info(gfCurrentLevel)->motorboat_idle_sfx_id;
			if (sound_effect_id >= 0)
				SoundEffect(sound_effect_id, &item->pos, SFX_SETPITCH + ((0x10000 - (MOTOR_BOAT_TOP_SPEED - boat->pitch) * 100) << 8));
		}
	} else if (boat_type == BOAT_TYPE_RUBBER) {
		if (item->speed > 8) {      // `cmp word [esi+0x1e], 8`, 0x1001815f
			int16_t sound_effect_id = get_game_mod_level_audio_info(gfCurrentLevel)->rubber_boat_moving_sfx_id;
			if (sound_effect_id >= 0)
				SoundEffect(sound_effect_id, nullptr, SFX_SETPITCH + ((0x10000 - (RUBBER_BOAT_TOP_SPEED - boat->pitch) * 100) << 8));
		} else if (driving) {
			int16_t sound_effect_id = get_game_mod_level_audio_info(gfCurrentLevel)->rubber_boat_idle_sfx_id;
			if (sound_effect_id >= 0)
				SoundEffect(sound_effect_id, nullptr, SFX_SETPITCH + ((0x10000 - (RUBBER_BOAT_TOP_SPEED - boat->pitch) * 100) << 8));
		}
	}

	if (lara.vehicle == item_num && T4P_GETENV("T4P_DEBUG_BOAT")) {
		// head / torso as (x, y) - pitch, then yaw - and the camera's type (log 1177: OCB 8's look).
		fprintf(stderr, "BOAT: gc=%u item=%d slot=%d pos=(%d,%d,%d) yrot=%d speed=%d turn=%d state=%d goal=%d anim=%d input=%08x hands=%d ocb=%d"
		        " head=(%d,%d) torso=(%d,%d) cam=%d light=%d fuel=%d\n",
		        (uint32_t)GlobalCounter, (int32_t)item_num, (int32_t)item->object_number, item->pos.x_pos, item->pos.y_pos,
		        item->pos.z_pos, (int32_t)item->pos.y_rot, (int32_t)item->speed, boat->boat_turn,
		        (int32_t)lara_item->current_anim_state, (int32_t)lara_item->goal_anim_state, (int32_t)lara_item->anim_number,
		        (uint32_t)input, (int32_t)lara.gun_status, (int32_t)item->trigger_flags,
		        (int32_t)lara.head_x_rot, (int32_t)lara.head_y_rot, (int32_t)lara.torso_x_rot, (int32_t)lara.torso_y_rot,
		        (int32_t)camera.type, (int32_t)boat->light_intensity, ng_local_delta);
		fflush(stderr);
	}

	if (lara.vehicle != item_num)
		return;

	if ((lara_item->current_anim_state == BOAT_JUMPR || lara_item->current_anim_state == BOAT_JUMPL) &&
	        lara_item->frame_number == anims[lara_item->anim_number].frame_end) {
		if (lara_item->current_anim_state == BOAT_JUMPL)
			lara_item->pos.y_rot -= 0x4000;
		else
			lara_item->pos.y_rot += 0x4000;

		lara_item->anim_number = LARA_ANIM_JUMP_FORWARD;
		lara_item->frame_number = anims[lara_item->anim_number].frame_base;
		lara_item->current_anim_state = AS_FORWARDJUMP;
		lara_item->goal_anim_state = AS_FORWARDJUMP;
		lara_item->gravity_status = 1;
		lara_item->fallspeed = -40;
		lara_item->speed = 20;
		lara_item->pos.x_rot = 0;
		lara_item->pos.z_rot = 0;
		lara.vehicle = NO_ITEM;

		room_number = lara_item->room_number;
		x = lara_item->pos.x_pos + ((360 * phd_sin(lara_item->pos.y_rot)) >> W2V_SHIFT);
		y = lara_item->pos.y_pos - 90;
		z = lara_item->pos.z_pos + ((360 * phd_cos(lara_item->pos.y_rot)) >> W2V_SHIFT);
		floor = GetFloor(x, y, z, &room_number);

		if (GetHeight(floor, x, y, z) >= y - 256) {
			lara_item->pos.x_pos = x;
			lara_item->pos.z_pos = z;

			if (room_number != lara_item->room_number)
				ItemNewRoom(lara.item_number, room_number);
		}

		lara_item->pos.y_pos = y;
		item->anim_number = objects[boat_slot_id].anim_index;
		item->frame_number = anims[item->anim_number].frame_base;
	}

	room_number = item->room_number;
	GetFloor(item->pos.x_pos, item->pos.y_pos + 128, item->pos.z_pos, &room_number);
	wh = GetWaterHeight(item->pos.x_pos, item->pos.y_pos + 128, item->pos.z_pos, room_number);
	wh = wh <= item->pos.y_pos + 32 && wh != NO_HEIGHT;
	leaving = lara_item->current_anim_state == BOAT_JUMPR || lara_item->current_anim_state == BOAT_JUMPL;

	/*
	if (!(wibble & 0xF) && wh && !leaving)
	{
		DoWake(item, -(CLICK_SIZE + HALF_CLICK_SIZE), 0, 0);
		DoWake(item, (CLICK_SIZE + HALF_CLICK_SIZE), 0, 1);
	}

	if (!item->speed || !wh || leaving)
	{
		if (WakeShade)
			WakeShade--;
	}
	else if (WakeShade < 16)
		WakeShade++;
	*/

	pos.x = 0;
	pos.y = 0;
	pos.z = -80;
	GetJointAbsPosition(item, &pos, 2);
	room_number = item->room_number;
	floor = GetFloor(pos.x, pos.y, pos.z, &room_number);
	wh = GetWaterHeight(pos.x, pos.y, pos.z, room_number);

	if (!item->speed || wh >= pos.y || wh == NO_HEIGHT) {
		h = GetHeight(floor, pos.x, pos.y, pos.z);

		if (pos.y > h && !(room[room_number].flags & ROOM_UNDERWATER)) {
			for (int32_t i = (GetRandomControl() & 3) + 3; i > 0; i--) {
				ang = int16_t(item->pos.y_rot + GetRandomControl() + 0x4000);
				BoatSpray(pos.x, pos.y, pos.z, ((GetRandomControl() & 0xF) + 96) << 4, ang, 1);      // 0x10018673: clods from a grounded propeller
			}
		}
	} else {
		BoatSpray(pos.x, pos.y, pos.z, abs(item->speed), (int16_t)(item->pos.y_rot + 0x8000), 0);      // 0x10018589: the propeller's spray

		if (!(GetRandomControl() & 1)) {
			bubble.x_pos = (GetRandomControl() & 0x3F) + pos.x - 32;
			bubble.y_pos = pos.y + (GetRandomControl() & 0xF);
			bubble.z_pos = (GetRandomControl() & 0x3F) + pos.z - 32;
			room_number = item->room_number;
			GetFloor(bubble.x_pos, bubble.y_pos, bubble.z_pos, &room_number);
			CreateBubble(&bubble, room_number, 16, 8);
		}
	}

	//UpdateWakeFX();
}


bool BoatShowsFuelBar(const ITEM_INFO* item) {
	const OBJECT_INFO* obj = &objects[item->object_number];
	const int32_t both = BOAT_OCB_FUEL_MANAGEMENT | BOAT_OCB_SHOW_FUEL_BAR;

	return (obj->control == RubberBoatControl || obj->control == MotorBoatControl) && (item->trigger_flags & both) == both;
}

void RubberBoatControl(int16_t item_num) {
	BoatControl(item_num, BOAT_TYPE_RUBBER);
}

void MotorBoatControl(int16_t item_num) {
	BoatControl(item_num, BOAT_TYPE_MOTOR);
}

void DrawBoat(ITEM_INFO *item) {
	BOAT_INFO* boat;

	// OCB 0x40, anchored (0x10015fd6 -> 0x10015f60): the ridden boat goes back
	// to where the frame found it. Lara goes with it - the DLL leaves her a
	// frame's travel ahead of her boat, see the file header.
	if ((item->trigger_flags & BOAT_OCB_ANCHORED) && lara.vehicle != NO_ITEM && item == &items[lara.vehicle] &&
	    boat_anchor.slot == item->object_number) {
		const int32_t dx = boat_anchor.x - item->pos.x_pos;
		const int32_t dy = boat_anchor.y - item->pos.y_pos;
		const int32_t dz = boat_anchor.z - item->pos.z_pos;
		const int16_t dr = int16_t(boat_anchor.y_rot - item->pos.y_rot);

		if (T4P_GETENV("T4P_DEBUG_BOAT") && (dx || dy || dz || dr)) {
			fprintf(stderr, "BOAT: anchored - back by (%d,%d,%d) rot %d, speed %d\n", dx, dy, dz, (int32_t)dr, (int32_t)item->speed);
			fflush(stderr);
		}

		item->pos.x_pos = boat_anchor.x;
		item->pos.y_pos = boat_anchor.y;
		item->pos.z_pos = boat_anchor.z;
		item->pos.y_rot = boat_anchor.y_rot;
		lara_item->pos.x_pos += dx;
		lara_item->pos.y_pos += dy;
		lara_item->pos.z_pos += dz;
		lara_item->pos.y_rot += dr;
	}

	boat = (BOAT_INFO*)item->data;
	item->data = &boat->prop_rot;
	DrawAnimatingItem(item);
	item->data = boat;

	BoatDrawEffects(item);
}
#include "../../tomb4/pch.h"
#include "../../tomb4/legacy_saves.h"

#include "trng.h"
#include "trng_frogman.h"
#include "trng_script_parser.h"

#include "../../specific/function_stubs.h"
#include "../../specific/3dmath.h"
#include "../objects.h"
#include "../control.h"
#include "../box.h"
#include "../items.h"
#include "../draw.h"
#include "../lara.h"
#include "../collide.h"
#include "../effect2.h"
#include "../effects.h"

// ---------------------------------------------------------------------------
// TRNG's frogman: slot 489 FROG_MAN and slot 490 FROG_MAN_HARPOON (log 1061).
//
// TR3's diver, as TRNG put it into tomb4. Read in the DLL Shadow of Darkness
// ships (1.3.0.7, md5 89e32926...; the only installed game with a frogman: level
// 1, room 189, items 204 / 205, OCB 0, woken by Organizer 5) and beside Paolone's
// source of 1.3.1.0 (Oggetti.cpp `DiverControl`, `Harpoon`, `CambiaYSub` ...).
// Every address below is the 1.3.0.7 build's.
//
//   slot set-up           0x100bc341  control, CreatureCollision, shadow 128, 20 hit
//                                     points, radius 341, flags |= 0x17A, MIP 0,
//                                     pivot 10; slot 490: control = the enemy-
//                                     missile routine (TRNG's copy, 0x10014be3)
//   DiverControl          0x1001548e  TR3's diver with TRNG's additions
//   Harpoon               0x10015403  the effect, flag1 7
//   ShootAtLara           0x10015354  TR3's aim
//   CambiaYSub            0x1001fa0b  the swimming height (the frogman's half;
//                                     its mini-sub half is slot 486, not ported)
//   ModificaFloatSub      0x1001f9b9  OCB 8
//   VerificaKeepDistance  0x10014abd  OCB 0x10
//   AnalisiOcbFrogMan     0x10014b6b  OCB 1 / 4
//   DistanzaLaraDaXZ      0x1001264f  max(|dx|, |dz|) from Lara
//
// What TRNG changed from TR3. The slot gets tomb4's default LOT (InitialiseSlot,
// exe 0x454950, has no case for 489): step 256, drop -512, fly 0, the basic zone.
// With fly 0, CreatureAnimation moves nobody up or down, so CambiaYSub does it -
// 16 units a frame towards Lara's height, keeping 1024 from floor and ceiling -
// and `LOT.is_jumping` is set every frame so CreatureAnimation does not put the
// diver on the floor. TR3's "rise to the surface" test reads LOT+0x12, which in
// tomb4's LOT is `target_box`, not `fly` (+0x16): Paolone's own comment says
// "should be 1632h". Followed: `fly` is 0 here, and reading it would make the
// diver never surface, where TR3's design (and the target box's value, a box
// number) has him come up to shoot at a Lara out of the water.
//
// The OCB bits of 1.3.0.7 (1.3.1.0 adds 0x20 / 0x40, the dry rooms):
//     1     no harpoon from farther than (OCB >> 8) sectors
//     2     no harpoon at a Lara out of the water (unless he swims at the surface)
//     4     never a harpoon
//     8     with Lara on land, stay deep (do not surface)
//     0x10  do not swim into Lara
// Shadow of Darkness's two are OCB 0: the bits are transcribed, never run.
// ---------------------------------------------------------------------------

enum NG_FROGMAN_STATES {
	FROGMAN_EMPTY,
	FROGMAN_SWIM1,	// under water
	FROGMAN_SWIM2,	// at the surface
	FROGMAN_SHOOT1,
	FROGMAN_AIM1,
	FROGMAN_NULL1,
	FROGMAN_AIM2,
	FROGMAN_SHOOT2,
	FROGMAN_NULL2,
	FROGMAN_DEATH
};

#define FROGMAN_OCB_NO_SHOOT_FROM_FAR		0x0001
#define FROGMAN_OCB_NO_SHOOT_OFF_WATER		0x0002
#define FROGMAN_OCB_NEVER_SHOOTING			0x0004
#define FROGMAN_OCB_GO_DEEP_WATER			0x0008
#define FROGMAN_OCB_KEEP_DISTANCE			0x0010

#define FROGMAN_DEATH_ANIM		16
#define FROGMAN_SWIM_TURN		0x222	// 3 degrees
#define FROGMAN_SHOOT_ARC		0x2000

// DatiFireHarpoon (0x10154390): {17, 164, 44, mesh 18}, TR3's diver_poon.
static BITE_INFO frogman_harpoon_bite = { 17, 164, 44, 18 };

// What the slot had before this file (log 1061): nothing - an inert slot. A save of
// an older build holds the frogmen's records in that layout.
#if T4P_LEGACY_SAVES
static bool frogman_set_up = false;
static uint8_t frogman_old_bits = 0;
#endif

static uint8_t NGFrogmanPackBits(const OBJECT_INFO* obj) {
	return (obj->intelligent ? 1 : 0) | (obj->save_position ? 2 : 0) | (obj->save_hitpoints ? 4 : 0) |
	       (obj->save_flags ? 8 : 0) | (obj->save_anim ? 16 : 0);
}

static void NGFrogmanApplyBits(OBJECT_INFO* obj, uint8_t bits) {
	obj->intelligent = (bits & 1) != 0;
	obj->save_position = (bits & 2) != 0;
	obj->save_hitpoints = (bits & 4) != 0;
	obj->save_flags = (bits & 8) != 0;
	obj->save_anim = (bits & 16) != 0;
}

// The flags TRNG ORs in: 0x17A = intelligent, save_position, save_hitpoints,
// save_flags, save_anim, water_creature.
#define FROGMAN_TRNG_BITS (1 | 2 | 4 | 8 | 16)

void NGSetupFrogmanObjects() {
#if T4P_LEGACY_SAVES
	frogman_set_up = false;
#endif

	if (!ng_script_is_trng)
		return;

	OBJECT_INFO* obj = &objects[FROG_MAN];

	if (obj->loaded) {
#if T4P_LEGACY_SAVES
		frogman_old_bits = NGFrogmanPackBits(obj);
#endif
		obj->control = NGFrogmanControl;
		obj->collision = CreatureCollision;
		obj->shadow_size = 128;
		obj->hit_points = 20;
		obj->radius = 341;
		NGFrogmanApplyBits(obj, NGFrogmanPackBits(obj) | FROGMAN_TRNG_BITS);
		obj->water_creature = 1;
		obj->object_mip = 0;
		obj->pivot_length = 10;
#if T4P_LEGACY_SAVES
		frogman_set_up = true;
#endif
	}

	obj = &objects[FROG_MAN_HARPOON];

	if (obj->loaded)
		obj->control = ControlEnemyMissile;
}

#if T4P_LEGACY_SAVES
// Asked only while the slot has exactly the bits this file gave it: an Enemy=
// TombFlags record (none on slot 489 in an installed game) overwrites them as it
// did in the older build, and then the layout did not change.
bool NGFrogmanHasPre1061Question(int32_t level_items) {
	const uint8_t now = NGFrogmanPackBits(&objects[FROG_MAN]);

	if (!frogman_set_up || now == frogman_old_bits || now != (frogman_old_bits | FROGMAN_TRNG_BITS))
		return false;

	for (int32_t i = 0; i < level_items; i++) {
		if (items[i].object_number == FROG_MAN)
			return true;
	}

	return false;
}

void NGFrogmanSlotUsesPre1061Bits(bool old) {
	if (!frogman_set_up)
		return;

	NGFrogmanApplyBits(&objects[FROG_MAN], old ? frogman_old_bits : (frogman_old_bits | FROGMAN_TRNG_BITS));
}
#endif

// DistanzaLaraDaXZ (0x1001264f): the larger of the two distances along x and z.
static uint32_t NGFrogmanDistanceFromLaraXZ(int32_t x, int32_t z) {
	const uint32_t dx = (uint32_t)abs(x - lara_item->pos.x_pos);
	const uint32_t dz = (uint32_t)abs(z - lara_item->pos.z_pos);
	return dz > dx ? dz : dx;
}

// ShootAtLara (0x10015354): TR3's, with the exe's interpolated bounds (0x4504E0).
static void NGFrogmanShootAtLara(FX_INFO* fx) {
	const int32_t dx = lara_item->pos.x_pos - fx->pos.x_pos;
	int32_t dy = lara_item->pos.y_pos - fx->pos.y_pos;
	const int32_t dz = lara_item->pos.z_pos - fx->pos.z_pos;
	const int16_t* bounds = GetBoundsAccurate(lara_item);

	dy += bounds[3] + (bounds[2] - bounds[3]) * 3 / 4;
	// 32-bit products, as the DLL's imul.
	const uint32_t dist = phd_sqrt((uint32_t)dx * (uint32_t)dx + (uint32_t)dz * (uint32_t)dz);
	fx->pos.x_rot = (int16_t)-phd_atan((int32_t)dist, dy);
	fx->pos.y_rot = (int16_t)phd_atan(dz, dx);
	fx->pos.x_rot += (int16_t)((GetRandomControl() - 0x4000) / 64);
	fx->pos.y_rot += (int16_t)((GetRandomControl() - 0x4000) / 64);
}

// Harpoon (0x10015403): the speed CreatureEffect passes is not used.
static int16_t NGFrogmanHarpoon(int32_t x, int32_t y, int32_t z, int16_t speed, int16_t yrot, int16_t room_number) {
	const int16_t fx_number = CreateEffect(room_number);

	if (fx_number != NO_ITEM) {
		FX_INFO* fx = &effects[fx_number];
		fx->pos.x_pos = x;
		fx->pos.y_pos = y;
		fx->pos.z_pos = z;
		fx->room_number = room_number;
		fx->pos.z_rot = 0;
		fx->pos.x_rot = 0;
		fx->pos.y_rot = yrot;
		fx->speed = 150;
		fx->fallspeed = 0;
		fx->frame_number = objects[FROG_MAN_HARPOON].mesh_index;
		fx->object_number = FROG_MAN_HARPOON;
		fx->shade = 0xE00;
		fx->flag1 = NG_MISSILE_FROGMAN_HARPOON;
		NGFrogmanShootAtLara(fx);

		if (T4P_GETENV("T4P_DEBUG_FROGMAN")) {
			fprintf(stderr, "FROGMAN: gc=%u harpoon fx=%d at (%d,%d,%d) room=%d x_rot=%d y_rot=%d\n", (uint32_t)GlobalCounter,
			        (int32_t)fx_number, x, y, z, (int32_t)room_number, (int32_t)fx->pos.x_rot, (int32_t)fx->pos.y_rot);
			fflush(stderr);
		}
	}

	return fx_number;
}

// AnalisiOcbFrogMan (0x10014b6b): 0 stops the harpoon.
static int32_t NGFrogmanOcbAllowsShot(ITEM_INFO* item) {
	const uint16_t ocb = (uint16_t)item->trigger_flags;

	if (ocb & FROGMAN_OCB_NEVER_SHOOTING)
		return 0;

	if (ocb & FROGMAN_OCB_NO_SHOOT_FROM_FAR) {
		const uint32_t limit = (uint32_t)(ocb >> 8) << 10;

		if (NGFrogmanDistanceFromLaraXZ(item->pos.x_pos, item->pos.z_pos) > limit)
			return 0;
	}

	return 1;
}

// VerificaKeepDistance (0x10014abd): close to Lara and heading at her.
static bool NGFrogmanTooCloseToLara(ITEM_INFO* item) {
	if (abs(lara_item->pos.y_pos - item->pos.y_pos) > 765)
		return false;

	if (NGFrogmanDistanceFromLaraXZ(item->pos.x_pos, item->pos.z_pos) > 600)
		return false;

	const int16_t direction = (int16_t)((int16_t)mGetAngle(item->pos.x_pos, item->pos.z_pos, lara_item->pos.x_pos, lara_item->pos.z_pos) + 0x4000);

	if (abs((int32_t)direction - (int32_t)item->pos.y_rot) > 0x1000)
		return false;

	return true;
}

// ModificaFloatSub (0x1001f9b9): OCB 8 with Lara on land - out of the surface swim.
static void NGFrogmanStayDeep(ITEM_INFO* item) {
	if ((int32_t)(uint16_t)item->anim_number - (int32_t)(uint16_t)objects[item->object_number].anim_index == 1) {
		item->goal_anim_state = FROGMAN_SWIM1;
		item->pos.y_pos += 64;
	}
}

// CambiaYSub (0x1001fa0b), the frogman's half: 16 units a frame up or down towards
// Lara (50 above his origin), never nearer than 1024 to the floor or the ceiling
// (between the two when the room is lower than that), still within 256 of her
// height. The "water" CambiaYSub measures from is the ceiling for a frogman - its
// GetWaterHeight result is used only by the mini-sub.
static void NGFrogmanChangeHeight(ITEM_INFO* item) {
	const uint16_t ocb = (uint16_t)item->trigger_flags;
	const bool lara_on_land = (lara.water_status & 3) == 0;
	int32_t dy = (item->pos.y_pos - 50) - lara_item->pos.y_pos;
	int32_t distance = 256;
	bool ignore_lara = false;

	if ((ocb & FROGMAN_OCB_NO_SHOOT_OFF_WATER) && lara_on_land)
		distance = 1024;

	if ((ocb & FROGMAN_OCB_GO_DEEP_WATER) && lara_on_land)
		ignore_lara = true;

	const bool near_lara = abs(dy) < distance;
	int32_t step = dy > 0 ? -16 : 16;

	if (ignore_lara)
		step = 16;

	const int32_t y = item->pos.y_pos + step;
	int16_t room_number = item->room_number;
	FLOOR_INFO* floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	const int32_t height = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
	const int32_t ceiling = GetCeiling(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
	const bool near_ceiling = abs(y - ceiling) < 1024;
	const bool near_floor = abs(y - height) < 1024;

	if (near_floor && near_ceiling) {
		dy = (height - ceiling) / 2;
		item->pos.y_pos = height - dy + 500;
		return;
	}

	if (near_floor) {
		item->pos.y_pos -= 16;
		return;
	}

	if (near_ceiling) {
		item->pos.y_pos += 16;
		return;
	}

	if (near_lara && !ignore_lara)
		return;

	item->pos.y_pos += step;
}

// DiverControl (0x1001548e).
void NGFrogmanControl(int16_t item_number) {
	ITEM_INFO* item;
	CREATURE_INFO* diver;
	AI_INFO info;
	GAME_VECTOR start, target;
	int32_t shoot, water_level;
	int16_t angle, state;

	if (!CreatureActive(item_number))
		return;

	item = &items[item_number];
	diver = (CREATURE_INFO*)item->data;

	if (item->hit_points <= 0) {
		if (item->current_anim_state != FROGMAN_DEATH) {
			item->anim_number = objects[FROG_MAN].anim_index + FROGMAN_DEATH_ANIM;
			item->current_anim_state = FROGMAN_DEATH;
			item->frame_number = anims[item->anim_number].frame_base;
		}

		CreatureFloat(item_number);
		return;
	}

	const uint16_t ocb = (uint16_t)item->trigger_flags;
	const bool stay_deep = !(lara.water_status & 3) && (ocb & FROGMAN_OCB_GO_DEEP_WATER);

	CreatureAIInfo(item, &info);
	GetCreatureMood(item, &info, 0);
	CreatureMood(item, &info, 0);

	if (!(lara.water_status & 3)) {
		// Lara out of the water (or wading): TR3's look from 256 above him at her
		// chest, and she becomes his target if he sees her.
		start.x = item->pos.x_pos;
		start.y = item->pos.y_pos - 256;
		start.z = item->pos.z_pos;
		start.room_number = item->room_number;
		target.x = lara_item->pos.x_pos;
		target.y = lara_item->pos.y_pos - 612;
		target.z = lara_item->pos.z_pos;
		shoot = LOS(&start, &target);

		if (shoot) {
			diver->target.x = lara_item->pos.x_pos;
			diver->target.y = lara_item->pos.y_pos;
			diver->target.z = lara_item->pos.z_pos;
		}

		if (info.angle < -FROGMAN_SHOOT_ARC || info.angle > FROGMAN_SHOOT_ARC)
			shoot = 0;
	} else if (info.angle > -FROGMAN_SHOOT_ARC && info.angle < FROGMAN_SHOOT_ARC) {
		start.x = item->pos.x_pos;
		start.y = item->pos.y_pos;
		start.z = item->pos.z_pos;
		start.room_number = item->room_number;
		target.x = lara_item->pos.x_pos;
		target.y = lara_item->pos.y_pos;
		target.z = lara_item->pos.z_pos;
		shoot = LOS(&start, &target);
	} else {
		shoot = 0;
	}

	// TRNG's additions (0x10015621).
	if (shoot && ocb && item->object_number == FROG_MAN)
		shoot = NGFrogmanOcbAllowsShot(item);

	if (shoot) {
		bool height_test = false;

		if (lara_item->hit_points <= 0) {
			shoot = 0;
		} else if (lara.water_status == LW_UNDERWATER || lara.water_status == LW_SURFACE) {
			height_test = true;
		} else if (ocb & FROGMAN_OCB_NO_SHOOT_OFF_WATER) {
			shoot = 0;
		} else if (item->current_anim_state == FROGMAN_SWIM2 || item->current_anim_state == FROGMAN_AIM2 ||
		           item->current_anim_state == FROGMAN_SHOOT2) {
			// Lara out of the water: only from the surface.
			height_test = true;
		} else {
			shoot = 0;
		}

		if (height_test) {
			const int32_t dy = lara_item->pos.y_pos - item->pos.y_pos;

			if (dy > 1024 || dy <= -1024)
				shoot = 0;
		}
	}

	angle = CreatureTurn(item, diver->maximum_turn);
	water_level = GetWaterHeight(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number);
	state = item->current_anim_state;

	if (state == FROGMAN_SHOOT1 || state == FROGMAN_SWIM1 || state == FROGMAN_AIM1)
		NGFrogmanChangeHeight(item);

	water_level += 512;

	switch (state) {
	case FROGMAN_SWIM1:
		diver->maximum_turn = FROGMAN_SWIM_TURN;

		if (diver->target.y < water_level && item->pos.y_pos < water_level + diver->LOT.target_box && !stay_deep)
			item->goal_anim_state = FROGMAN_SWIM2;
		else if (diver->mood != ESCAPE_MOOD && shoot)
			item->goal_anim_state = FROGMAN_AIM1;

		break;

	case FROGMAN_AIM1:
		diver->flags = 0;

		if (!shoot || diver->mood == ESCAPE_MOOD ||
		        (diver->target.y < water_level && item->pos.y_pos < water_level + diver->LOT.target_box))
			item->goal_anim_state = FROGMAN_SWIM1;
		else
			item->goal_anim_state = FROGMAN_SHOOT1;

		break;

	case FROGMAN_SHOOT1:
	case FROGMAN_SHOOT2:
		if (!diver->flags) {
			CreatureEffect(item, &frogman_harpoon_bite, NGFrogmanHarpoon);
			diver->flags = 1;
		}

		break;

	case FROGMAN_SWIM2:
		diver->maximum_turn = FROGMAN_SWIM_TURN;

		if (diver->target.y > water_level)
			item->goal_anim_state = FROGMAN_SWIM1;
		else if (diver->mood != ESCAPE_MOOD && shoot)
			item->goal_anim_state = FROGMAN_AIM2;

		break;

	case FROGMAN_AIM2:
		diver->flags = 0;

		if (!shoot || diver->mood == ESCAPE_MOOD || diver->target.y > water_level)
			item->goal_anim_state = FROGMAN_SWIM2;
		else
			item->goal_anim_state = FROGMAN_SHOOT2;

		break;
	}

	// "So that he does not sink" (0x1001584d): CreatureAnimation leaves a jumping
	// creature's height alone above its floor.
	diver->LOT.is_jumping = 1;

	if (stay_deep)
		NGFrogmanStayDeep(item);

	bool keep_distance = false;
	int32_t kept_x = 0, kept_z = 0;

	if ((ocb & FROGMAN_OCB_KEEP_DISTANCE) && NGFrogmanTooCloseToLara(item)) {
		keep_distance = true;
		kept_x = item->pos.x_pos;
		kept_z = item->pos.z_pos;
	}

	CreatureAnimation(item_number, angle, 0);

	if (keep_distance) {
		item->pos.x_pos = kept_x;
		item->pos.z_pos = kept_z;
	}

	state = item->current_anim_state;

	if (state == FROGMAN_SWIM1 || state == FROGMAN_SHOOT1 || state == FROGMAN_AIM1)
		CreatureUnderwater(item, 512);
	else
		item->pos.y_pos = water_level - 512;

	// T4P_DEBUG_FROGMAN=1: every 15th frame per frogman.
	if (!(GlobalCounter % 15) && T4P_GETENV("T4P_DEBUG_FROGMAN")) {
		fprintf(stderr, "FROGMAN: gc=%u item=%d state=%d goal=%d anim=%d pos=(%d,%d,%d) room=%d hp=%d shoot=%d mood=%d "
		        "target_y=%d water+512=%d target_box=%d lara_ws=%d lara_hp=%d lara=(%d,%d,%d)\n",
		        (uint32_t)GlobalCounter, (int32_t)item_number, (int32_t)item->current_anim_state, (int32_t)item->goal_anim_state,
		        (int32_t)(item->anim_number - objects[item->object_number].anim_index), item->pos.x_pos, item->pos.y_pos,
		        item->pos.z_pos, (int32_t)item->room_number, (int32_t)item->hit_points, shoot, (int32_t)diver->mood,
		        diver->target.y, water_level, (int32_t)diver->LOT.target_box, (int32_t)lara.water_status,
		        (int32_t)lara_item->hit_points, lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos);
		fflush(stderr);
	}
}

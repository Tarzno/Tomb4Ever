#include "../tomb4/pch.h"
#include "trng/trng_inventory.h"
#include "trng/trng_classic_inventory.h"   // the flares' quantity in a ring inventory
#include "newinv.h"                        // INV_ indices
#include "trng/trng_harpoon.h"
#include "trng/trng_extra_state.h"   // NGCombatCameraDisabled - flipeffect 121 skill 1
#include "larafire.h"
#include "trng/trng_flep_patches.h"
#include "tomb4fx.h"
#include "box.h"
#include "lara_states.h"
#include "objects.h"
#include "lara2gun.h"
#include "lara1gun.h"
#include "laraflar.h"
#include "delstuff.h"
#include "draw.h"
#include "../specific/3dmath.h"
#include "control.h"
#include "trng/trng.h"
#include "trng/trng_flipeffect.h"
#include "trng/trng_script_parser.h"   // ng_script_is_trng
#include "../specific/function_stubs.h"
#include "sphere.h"
#include "effect2.h"
#include "sound.h"
#include "effects.h"
#include "items.h"
#include "flmtorch.h"
#include "camera.h"
#include "../specific/input.h"
#include "lara.h"
#include "savegame.h"
#include "lot.h"
#include "gameflow.h"
#include "../tomb4/mod_config.h"
#include "../tomb4/tomb4plus/t4plus_objects.h"
#include "trng/trng_tokyosu.h"
#include "trep/trep_extras.h"

WEAPON_INFO weapons[9] = {
	{
		0, 0, 0, 0,							//WEAPON_NONE
		0, 0, 0, 0,
		0, 0, 0, 0,
		0,
		0,
		0,
		0,
		0,
		0,
		0,
		0,
		0
	},

	{
		-10920, 10920, -10920, 10920,		//WEAPON_PISTOLS
		-30940, 10920, -14560, 14560,
		-10920, 30940, -14560, 14560,
		1820,
		1456,
		650,
		8192,
		1,
		9,
		3,
		0,
		SFX_LARA_FIRE
	},

	{
		-10920, 10920, -10920, 10920,		//WEAPON_REVOLVER
		-1820, 1820, -14560, 14560,
		0, 0, 0, 0,
		1820,
		728,
		650,
		8192,
		21,
		16,
		3,
		0,
		SFX_DESERT_EAGLE_FIRE
	},

	{
		-10920, 10920, -10920, 10920,		//WEAPON_UZI
		-30940, 10920, -14560, 14560,
		-10920, 30940, -14560, 14560,
		1820,
		1456,
		650,
		8192,
		1,
		3,
		3,
		0,
		SFX_LARA_UZI_FIRE
	},

	{
		-10920, 10920, -10010, 10010,		//WEAPON_SHOTGUN
		-14560, 14560, -11830, 11830,
		-14560, 14560, -11830, 11830,
		1820,
		0,
		500,
		8192,
		3,
		9,
		3,
		10,
		SFX_LARA_SHOTGUN
	},

	{
		-10920, 10920, -10010, 10010,		//WEAPON_GRENADE
		-14560, 14560, -11830, 11830,
		-14560, 14560, -11830, 11830,
		1820,
		1456,
		500,
		8192,
		20,
		0,
		2,
		10,
		0
	},

	{
		-10920, 10920, -10010, 10010,		//WEAPON_CROSSBOW
		-14560, 14560, -11830, 11830,
		-14560, 14560, -11830, 11830,
		1820,
		1456,
		500,
		8192,
		5,
		0,
		2,
		10,
		0
	},

	{
		0, 0, 0, 0,							//WEAPON_FLARE
		0, 0, 0, 0,
		0, 0, 0, 0,
		0,
		0,
		0,
		0,
		0,
		0,
		0,
		0,
		0
	},

	{
		-5460, 5460, -10010, 10010,			//WEAPON_TORCH
		-5460, 5460, -10010, 10010,
		-5460, 5460, -10010, 10010,
		1820,
		1456,
		400,
		8192,
		3,
		0,
		2,
		0,
		SFX_LARA_UZI_FIRE
	},
};

// The states in which a lit flare keeps Lara's LEFT arm (the body animation
// drives only the right). Transcribed from tomb4.exe's table at VA 0x4AB988,
// scanned by CheckForHoldingState 0x42D9B0 - identical in all 16 shipped
// executables. This copy was missing AS_RUN, AS_PICKUP, AS_SWITCHON and
// AS_SWITCHOFF, so a flare-holding Lara ran with the flare swinging and pulled
// every switch - jump switches included - two-handed; the original pulls with
// the right hand and keeps the flare raised (log 659, TR Requiem walkthrough).
// A game's FLEP patches.bin may rewrite the table (ABC and Cleopatra's Tomb
// replace AS_RUN) - NGFlepExePatches()->hold_states then wins.
static int16_t HoldStates[] = {
	AS_WALK,
	AS_RUN,
	AS_STOP,
	AS_POSE,
	AS_TURN_R,
	AS_TURN_L,
	AS_BACK,
	AS_FASTTURN,
	AS_STEPLEFT,
	AS_STEPRIGHT,
	AS_WADE,
	AS_PICKUP,
	AS_SWITCHON,
	AS_SWITCHOFF,
	AS_DUCK,
	AS_DUCKROTL,
	AS_DUCKROTR,
	-1
};

const int16_t *NGStockHoldStates() {
	return HoldStates;
}

static PHD_3DPOS bum_view;
static GAME_VECTOR bum_vdest;
static GAME_VECTOR bum_vsrc;
static ITEM_INFO* TargetList[TARGET_LIST_SIZE];
static ITEM_INFO* LastTargets[TARGET_LIST_SIZE];

static int32_t CheckForHoldingState(int32_t state) {
	const int16_t* holds;

	NG_FLEP_EXE_PATCHES* flep = NGFlepExePatches();
	holds = flep->hold_states_patched ? flep->hold_states : HoldStates;

	while (*holds >= 0) {
		if (state == *holds)
			return 1;

		holds++;
	}

	return 0;
}

void InitialiseNewWeapon() {
	lara.right_arm.frame_number = 0;
	lara.left_arm.frame_number = 0;
	lara.left_arm.z_rot = 0;
	lara.left_arm.y_rot = 0;
	lara.left_arm.x_rot = 0;
	lara.right_arm.z_rot = 0;
	lara.right_arm.y_rot = 0;
	lara.right_arm.x_rot = 0;
	lara.target = 0;
	lara.right_arm.lock = 0;
	lara.left_arm.lock = 0;
	lara.right_arm.flash_gun = 0;
	lara.left_arm.flash_gun = 0;

	switch (lara.gun_type) {
		case WEAPON_PISTOLS:
		case WEAPON_UZI:
			lara.left_arm.frame_base = objects[T4PlusGetPistolsAnimSlotID()].frame_base;
			lara.right_arm.frame_base = objects[T4PlusGetPistolsAnimSlotID()].frame_base;

			if (lara.gun_status != LG_NO_ARMS)
				draw_pistol_meshes(lara.gun_type);

			break;

		case WEAPON_REVOLVER:
		case WEAPON_SHOTGUN:
		case WEAPON_GRENADE:
			lara.left_arm.frame_base = objects[WeaponObject(lara.gun_type)].frame_base;
			lara.right_arm.frame_base = objects[WeaponObject(lara.gun_type)].frame_base;

			if (lara.gun_status != LG_NO_ARMS)
				draw_shotgun_meshes(lara.gun_type);

			break;

		case WEAPON_FLARE:
			lara.left_arm.frame_base = objects[FLARE_ANIM].frame_base;
			lara.right_arm.frame_base = objects[FLARE_ANIM].frame_base;

			if (lara.gun_status != LG_NO_ARMS)
				draw_flare_meshes();

			break;

		default:
			lara.left_arm.frame_base = anims[lara_item->anim_number].frame_ptr;
			lara.right_arm.frame_base = anims[lara_item->anim_number].frame_ptr;
			break;
	}
}

void find_target_point(ITEM_INFO* item, GAME_VECTOR* target) {
	int32_t x, y, z, c, s;
	int16_t* bounds;

	bounds = GetBestFrame(item);
	x = (bounds[0] + bounds[1]) / 2;
	y = (bounds[2] + (bounds[3] - bounds[2]) / 3);
	z = (bounds[4] + bounds[5]) / 2;
	s = phd_sin(item->pos.y_rot);
	c = phd_cos(item->pos.y_rot);
	target->x = item->pos.x_pos + ((x * c + z * s) >> W2V_SHIFT);
	target->y = item->pos.y_pos + y;
	target->z = item->pos.z_pos + ((z * c - x * s) >> W2V_SHIFT);
	target->room_number = item->room_number;
}

void LaraTargetInfo(WEAPON_INFO* winfo) {
	GAME_VECTOR src, target;
	int16_t ang[2];

	// Stock: `if (!lara.target)`. Plugin_ObjectHelper patches this test (exe
	// 0x42db14) for Plugin_TokyoSU, which also refuses a target beyond the
	// weapon's range; without those two plugins the call is the stock test.
	if (!NGTokyoSUTargetInfoAccepts()) {
		lara.right_arm.lock = 0;
		lara.left_arm.lock = 0;
		lara.target_angles[1] = 0;
		lara.target_angles[0] = 0;
		return;
	}

	src.x = 0;
	src.y = 0;
	src.z = 0;
	GetLaraJointPos((PHD_VECTOR*)&src, LMX_HAND_R);
	src.x = lara_item->pos.x_pos;
	src.z = lara_item->pos.z_pos;
	src.room_number = lara_item->room_number;
	find_target_point(lara.target, &target);
	phd_GetVectorAngles(target.x - src.x, target.y - src.y, target.z - src.z, ang);
	ang[0] -= lara_item->pos.y_rot;
	ang[1] -= lara_item->pos.x_rot;

	int32_t dbg_los = LOS(&src, &target);

	// T4P_DEBUG_LOCK_TRACE - why is Lara not locking on? Decomposes a refused
	// lock into "LOS blocked" vs "outside the weapon's lock cone", with the
	// numbers on both sides. Built while chasing a 4%-hit-rate boss fight
	// (Kitten Adventure level 5): the shots-miss symptom is downstream of the
	// lock, and FireWeapon's own trace cannot see the difference.
	if (T4P_GETENV("T4P_DEBUG_LOCK_TRACE") && (GlobalCounter % 15) == 0) {
		fprintf(stderr, "LOCKTRACE: gc=%u target=%d los=%d ang=(%d,%d) lock_cone=[%d..%d, %d..%d] "
		        "src=(%d,%d,%d)r%d tgt=(%d,%d,%d)r%d\n",
		        (uint32_t)GlobalCounter, (int32_t)(lara.target - items), dbg_los,
		        (int32_t)ang[0], (int32_t)ang[1],
		        (int32_t)winfo->lock_angles[0], (int32_t)winfo->lock_angles[1],
		        (int32_t)winfo->lock_angles[2], (int32_t)winfo->lock_angles[3],
		        src.x, src.y, src.z, (int32_t)src.room_number,
		        target.x, target.y, target.z, (int32_t)target.room_number);
		fflush(stderr);
	}

	if (dbg_los) {
		if (ang[0] >= winfo->lock_angles[0] && ang[0] <= winfo->lock_angles[1] &&
		        ang[1] >= winfo->lock_angles[2] && ang[1] <= winfo->lock_angles[3]) {
			lara.left_arm.lock = 1;
			lara.right_arm.lock = 1;
			lara.target_angles[0] = ang[0];
			lara.target_angles[1] = ang[1];
			return;
		}

		if (lara.left_arm.lock) {
			if (ang[0] < winfo->left_angles[0] || ang[0] > winfo->left_angles[1] ||
			        ang[1] < winfo->left_angles[2] || ang[1] > winfo->left_angles[3])
				lara.left_arm.lock = 0;
		}

		if (lara.right_arm.lock) {
			if (ang[0] < winfo->right_angles[0] || ang[0] > winfo->right_angles[1] ||
			        ang[1] < winfo->right_angles[2] || ang[1] > winfo->right_angles[3]) {
				lara.right_arm.lock = 0;
				lara.target_angles[0] = ang[0];
				lara.target_angles[1] = ang[1];
				return;
			}
		}
	} else {
		lara.right_arm.lock = 0;
		lara.left_arm.lock = 0;
	}

	lara.target_angles[0] = ang[0];
	lara.target_angles[1] = ang[1];
}

int16_t* get_current_ammo_pointer(int32_t weapon_type) {
	int16_t* ammo;

	switch (weapon_type) {
		case WEAPON_REVOLVER:
			ammo = &lara.num_revolver_ammo;
			break;

		case WEAPON_UZI:
			ammo = &lara.num_uzi_ammo;
			break;

		case WEAPON_SHOTGUN:

			if (lara.shotgun_type_carried & W_AMMO1)
				ammo = &lara.num_shotgun_ammo1;
			else
				ammo = &lara.num_shotgun_ammo2;

			break;

		case WEAPON_GRENADE:

			if (lara.grenade_type_carried & W_AMMO1)
				ammo = &lara.num_grenade_ammo1;
			else if (lara.grenade_type_carried & W_AMMO2)
				ammo = &lara.num_grenade_ammo2;
			else
				ammo = &lara.num_grenade_ammo3;

			break;

		case WEAPON_CROSSBOW:

			// FLEP's HK (log 753) NOPs the first test (0x42F06A): one pool,
			// whichever fire mode is selected.
			if (lara.crossbow_type_carried & W_AMMO1 || NGFlepExePatches()->hk_gun)
				ammo = &lara.num_crossbow_ammo1;
			else if (lara.crossbow_type_carried & W_AMMO2)
				ammo = &lara.num_crossbow_ammo2;
			else
				ammo = &lara.num_crossbow_ammo3;

			break;

		default:
			ammo = &lara.num_pistols_ammo;
			break;
	}

	return ammo;
}

int32_t FireWeapon(int32_t weapon_type, ITEM_INFO* target, ITEM_INFO* src, int16_t* angles) {
	WEAPON_INFO* winfo;
	SPHERE* sptr;
	int16_t* ammo;
	int32_t r, nSpheres, bestdist, best;
	int16_t room_number;

	// TRNG's numeric patch 0x80 (0x42E1D0, "when the weapon has fired"),
	// ahead of the hand position and the ammunition test: AMMO_PUSH_LARA by
	// the record of `lara.last_gun_type` - log 886. TRNG pushes here before
	// the test below, so an empty FireWeapon (the second hand on the last
	// round) pushes too; the port does not (the port's ruling).
	NGAmmoPushLara(lara.last_gun_type, *get_current_ammo_pointer(weapon_type) != 0);

	bum_view.x_pos = 0;
	bum_view.y_pos = 0;
	bum_view.z_pos = 0;
	GetLaraJointPos((PHD_VECTOR*)&bum_view, LMX_HAND_R);
	ammo = get_current_ammo_pointer(weapon_type);

	// TEMP DEBUG (henchman no-damage repro): one line per trigger pull, from
	// empty-clip bail to HitTarget, so "shots do nothing" decomposes into
	// no-ammo / no-lock / no-sphere-hit / LOS-intercepted / zero-damage.
	if (T4P_GETENV("T4P_DEBUG_FIRE_TRACE")) {
		fprintf(stderr, "FIRETRACE: weapon=%d ammo=%d target=%d\n",
		        weapon_type, (int32_t)*ammo, target ? (int32_t)(target - items) : -1);
		fflush(stderr);
	}

	if (!*ammo)
		return 0;

	if (*ammo != -1)
		--*ammo;

	winfo = &weapons[weapon_type];

	bum_view.x_pos = src->pos.x_pos;
	bum_view.z_pos = src->pos.z_pos;
	bum_view.x_rot = int16_t(winfo->shot_accuracy * (GetRandomControl() - 0x4000) / 0x10000 + angles[1]);
	bum_view.y_rot = int16_t(winfo->shot_accuracy * (GetRandomControl() - 0x4000) / 0x10000 + angles[0]);
	bum_view.z_rot = 0;

	// TODO: implement this properly!
	if (!camera_frozen) {
		phd_GenerateW2V(&bum_view);
	}

	nSpheres = GetSpheres(target, Slist, 0);
	best = -1;
	bestdist = 0x7FFFFFFF;

	for (int32_t i = 0; i < nSpheres; i++) {
		sptr = &Slist[i];
		r = sptr->r;

		if (abs(sptr->x) < r && abs(sptr->y) < r && sptr->z > r && SQUARE(sptr->x) + SQUARE(sptr->y) <= SQUARE(r)) {
			if (sptr->z - r < bestdist) {
				bestdist = sptr->z - r;
				best = i;
			}
		}
	}

	lara.has_fired = 1;
	bum_vsrc.x = bum_view.x_pos;
	bum_vsrc.y = bum_view.y_pos;
	bum_vsrc.z = bum_view.z_pos;
	room_number = src->room_number;
	GetFloor(bum_view.x_pos, bum_view.y_pos, bum_view.z_pos, &room_number);
	bum_vsrc.room_number = room_number;

	if (best < 0) {
		bum_vdest.x = bum_vsrc.x + int32_t(0x5000 * mMXPtr[M20]);
		bum_vdest.y = bum_vsrc.y + int32_t(0x5000 * mMXPtr[M21]);
		bum_vdest.z = bum_vsrc.z + int32_t(0x5000 * mMXPtr[M22]);
		if (T4P_GETENV("T4P_DEBUG_FIRE_TRACE")) {
			fprintf(stderr, "FIRETRACE:   miss (nspheres=%d, no sphere on aim axis)\n", nSpheres);
			fflush(stderr);
		}
		GetTargetOnLOS(&bum_vsrc, &bum_vdest, 0, 1);
		return -1;
	} else {
		savegame.Game.AmmoHits++;
		bum_vdest.x = bum_vsrc.x + int32_t(bestdist * mMXPtr[M20]);
		bum_vdest.y = bum_vsrc.y + int32_t(bestdist * mMXPtr[M21]);
		bum_vdest.z = bum_vsrc.z + int32_t(bestdist * mMXPtr[M22]);

		int32_t los_intercept = GetTargetOnLOS(&bum_vsrc, &bum_vdest, 0, 1);
		int16_t hp_before = target->hit_points;
		int16_t damage = 0;

		if (!los_intercept) {
			// The hitscan damage comes from the CURRENT ammo's per-level
			// config (Customize=CUST_AMMO's Damage field), not the static
			// weapons[] table - the mod defaults reproduce the stock values
			// exactly (pistols/uzi 1, revolver 21, shotgun 3 per pellet), so
			// unauthored levels are unchanged. This is what TRNG does too:
			// its bolt-hit rewrite reads the live damage byte its CUST_AMMO
			// writer pokes.
			damage = get_game_mod_current_lara_ammo_info(
			             get_game_mod_level_weapon_info(gfCurrentLevel))->damage;
			HitTarget(target, &bum_vdest, damage, 0);
		}

		if (T4P_GETENV("T4P_DEBUG_FIRE_TRACE")) {
			fprintf(stderr, "FIRETRACE:   sphere hit best=%d dist=%d los_intercept=%d damage=%d undead=%d hp %d -> %d\n",
			        best, bestdist, los_intercept, (int32_t)damage,
			        (int32_t)objects[target->object_number].undead, (int32_t)hp_before, (int32_t)target->hit_points);
			fflush(stderr);
		}

		return 1;
	}
}

void AimWeapon(WEAPON_INFO* winfo, LARA_ARM* arm) {
	int16_t speed, x, y;

	speed = winfo->aim_speed;

	if (arm->lock) {
		y = lara.target_angles[0];
		x = lara.target_angles[1];
	} else {
		x = 0;
		y = 0;
	}

	if (arm->y_rot >= y - speed && arm->y_rot <= speed + y)
		arm->y_rot = y;
	else if (arm->y_rot < y)
		arm->y_rot += speed;
	else
		arm->y_rot -= speed;

	if (arm->x_rot >= x - speed && arm->x_rot <= speed + x)
		arm->x_rot = x;
	else if (arm->x_rot < x)
		arm->x_rot += speed;
	else
		arm->x_rot -= speed;

	arm->z_rot = 0;
}

void LaraGetNewTarget(WEAPON_INFO* winfo) {
	ITEM_INFO* item;
	ITEM_INFO* bestitem;
	CREATURE_INFO* creature;
	GAME_VECTOR src, target;
	int32_t x, y, z, slot, dist, maxdist, maxdist2, bestdist;
	int16_t ang[2];
	int16_t bestyrot, targets, match;

	if (BinocularRange) {
		lara.target = 0;
		return;
	}

	bestitem = 0;
	src.x = lara_item->pos.x_pos;
	src.y = lara_item->pos.y_pos - 650;
	src.z = lara_item->pos.z_pos;
	src.room_number = lara_item->room_number;
	bestyrot = 0x7FFF;
	bestdist = 0x7FFFFFFF;
	maxdist = winfo->target_dist;
	maxdist2 = SQUARE(maxdist);
	creature = baddie_slots;
	targets = 0;

	for (slot = 0; slot < MAXIMUM_BADDIES; slot++, creature++) {
		if (creature->item_num != NO_ITEM) {
			item = &items[creature->item_num];

			// TRNG Enemy= NEF_NON_TARGET: the slot is excluded from Lara's
			// auto-aim entirely (ABC's "Violent Night" flags DEMIGOD3, an
			// explosives-only set-piece the reticle would otherwise lock onto).
			if (get_game_mod_level_object_customization_for_slot(gfCurrentLevel, item->object_number)->non_target)
				continue;

			// TRNG Patch 0x95 (exe 0x42DD5A, right after the hit_points test)
			// has a second exclusion beside the NEF_NON_TARGET slot list: an
			// item on the FROZEN-ENEMY list (action 58 "Enemy. Freeze", the
			// {index, ticks} table whose count is at DLL 0x101d8269 / 1.2.2.6
			// 0x101ad388) is skipped as if it were not there. Coyote Creek 2
			// keeps two aliens "in stasis" this way - activated AND frozen by
			// one TriggerGroup - and without this the reticle locked onto the
			// alien behind its alcove wall instead of the SHATTER cover Lara
			// has to shoot.
			if (NGIsItemFrozen(creature->item_num))
				continue;

			if (item->hit_points > 0) {
				x = item->pos.x_pos - src.x;
				y = item->pos.y_pos - src.y;
				z = item->pos.z_pos - src.z;

				if (abs(x) <= maxdist && abs(y) <= maxdist && abs(z) <= maxdist) {
					dist = SQUARE(x) + SQUARE(y) + SQUARE(z);

					if (dist < maxdist2) {
						find_target_point(item, &target);

						if (LOS(&src, &target)) {
							phd_GetVectorAngles(target.x - src.x, target.y - src.y, target.z - src.z, ang);
							ang[0] -= (lara.torso_y_rot + lara_item->pos.y_rot);
							ang[1] -= (lara.torso_x_rot + lara_item->pos.x_rot);

							if (ang[0] >= winfo->lock_angles[0] && ang[0] <= winfo->lock_angles[1] &&
							        ang[1] >= winfo->lock_angles[2] && ang[1] <= winfo->lock_angles[3]) {
								TargetList[targets] = item;
								targets++;

								if (abs(ang[0]) < bestyrot + DEGREES_TO_ROTATION(15) && dist < bestdist) {
									bestdist = dist;
									bestyrot = abs(ang[0]);
									bestitem = item;
								}
							}
						}
					}
				}
			}
		}
	}

	TargetList[targets] = 0;

	if (TargetList[0]) {
		for (slot = 0; slot < TARGET_LIST_SIZE; slot++) {
			if (!TargetList[slot])
				lara.target = 0;

			if (TargetList[slot] == lara.target)
				break;
		}

		if (savegame.AutoTarget || input & IN_TARGET) {
			if (!lara.target) {
				lara.target = bestitem;
				LastTargets[0] = 0;
			} else if (input & IN_TARGET) {
				lara.target = 0;

				for (match = 0; match < TARGET_LIST_SIZE; match++) {
					if (!TargetList[match])
						break;

					for (slot = 0; slot < TARGET_LIST_SIZE; slot++) {
						if (!LastTargets[slot]) {
							slot = TARGET_LIST_SIZE;
							break;
						}

						if (LastTargets[slot] == TargetList[match])
							break;
					}

					if (slot == TARGET_LIST_SIZE) {
						lara.target = TargetList[match];
						break;
					}
				}

				if (!lara.target) {
					lara.target = bestitem;
					LastTargets[0] = 0;
				}
			}
		}
	} else
		lara.target = 0;

	if (lara.target != LastTargets[0]) {
		for (slot = 7; slot > 0; slot--)
			LastTargets[slot] = LastTargets[slot - 1];

		LastTargets[0] = lara.target;
	}

	LaraTargetInfo(winfo);
}

void HitTarget(ITEM_INFO* item, GAME_VECTOR* hitpos, int32_t damage, int32_t grenade) {
	OBJECT_INFO* obj;

	// TRNG's numeric patch 0x7C sits here, ahead of everything else: the
	// loaded ammunition's "TriggerGroup when it hits an enemy" (log 781).
	NGAmmoHitTarget(item);

	// Plugin_ObjectHelper's stub at 0x42E4A6 (mask9 bit 4): TokyoSU's Spear
	// Guardian while it is still all stone takes no hit at all (log 872).
	if (NGTokyoSUHitSkipped(item))
		return;

	obj = &objects[item->object_number];
	item->hit_status = 1;

	if (item->data && item != lara_item)
		((CREATURE_INFO*)item->data)->hurt_by_lara = 1;

	if (hitpos && obj->HitEffect) {
		switch (obj->HitEffect) {
			case 1:

				if (item->object_number == BADDY_2 && (item->current_anim_state == 8 || GetRandomControl() & 1) &&
				        (lara.gun_type == WEAPON_PISTOLS || lara.gun_type == WEAPON_SHOTGUN || lara.gun_type == WEAPON_UZI)) {
					SoundEffect(SFX_BAD_SWORD_RICO, &item->pos, SFX_DEFAULT);
					TriggerRicochetSpark(hitpos, lara_item->pos.y_rot, NGFlepExePatches()->ricochet_sparks_hit, 0);   // 3 (0x42E539.., log 784)
					return;
				}

				DoBloodSplat(hitpos->x, hitpos->y, hitpos->z, (GetRandomControl() & 3) + 3, item->pos.y_rot, item->room_number);
				break;

			case 2:
				TriggerRicochetSpark(hitpos, lara_item->pos.y_rot, NGFlepExePatches()->ricochet_sparks_hit, -5);
				break;

			case 3:
				TriggerRicochetSpark(hitpos, lara_item->pos.y_rot, NGFlepExePatches()->ricochet_sparks_hit, 0);
				break;
		}
	}

	if (!obj->undead || grenade || item->hit_points == -0x4000) {
		if (item->hit_points > 0 && item->hit_points <= damage)
			savegame.Level.Kills++;

		item->hit_points -= (int16_t)damage;

		// AoD Redux (0x42E5E1 stub, log 785): four creatures burst when a shot
		// takes their last hit point - HARPY, DEMIGOD1, DEMIGOD2, AHMET there.
		const NG_FLEP_EXE_PATCHES* flep = NGFlepExePatches();

		if (flep->shot_dead_explode_slots[0] >= 0 && item->hit_points <= 0 && item->hit_points > -0x4000) {
			for (int32_t i = 0; i < 4; i++) {
				if (item->object_number != flep->shot_dead_explode_slots[i])
					continue;

				CreatureDie((int16_t)(item - items), 1);
				SoundEffect(flep->shot_dead_explode_sfx, &item->pos, SFX_DEFAULT);
				item->hit_points = -0x4000;
				FlashFadeR = 255;
				FlashFadeG = 92;
				FlashFader = 32;
				break;
			}
		}
	}
}

int32_t WeaponObject(int32_t weapon_type) {
	switch (weapon_type) {
		case WEAPON_REVOLVER:
			return T4PlusGetRevolverAnimSlotID();

		case WEAPON_UZI:
			return T4PlusGetUziAnimSlotID();

		case WEAPON_SHOTGUN:
			return T4PlusGetShotgunAnimSlotID();

		case WEAPON_GRENADE:
			return T4PlusGetGrenadeGunAnimSlotID();

		case WEAPON_CROSSBOW:
			return T4PlusGetCrossbowAnimSlotID();

		default:
			return T4PlusGetPistolsAnimSlotID();
	}
}

int32_t WeaponObjectMesh(int32_t weapon_type) {
	switch (weapon_type) {
		case WEAPON_REVOLVER:
			if (lara.sixshooter_type_carried & W_LASERSIGHT)
				return T4PlusGetLaraRevolverLaserSlotID();
			else
				return T4PlusGetRevolverAnimSlotID();

		case WEAPON_UZI:
			return T4PlusGetUziAnimSlotID();

		case WEAPON_SHOTGUN:
			return T4PlusGetShotgunAnimSlotID();

		case WEAPON_GRENADE:
			return T4PlusGetGrenadeGunAnimSlotID();

		case WEAPON_CROSSBOW:

			if (lara.crossbow_type_carried & W_LASERSIGHT)
				return T4PlusGetLaraCrossbowLaserSlotID();
			else
				return T4PlusGetCrossbowAnimSlotID();

		default:
			return T4PlusGetPistolsAnimSlotID();
	}
}

void DoProperDetection(int16_t item_number, int32_t x, int32_t y, int32_t z, int32_t xv, int32_t yv, int32_t zv) {
	ITEM_INFO* item;
	FLOOR_INFO* floor;
	int32_t ceiling, height, oldtype, oldonobj, oldheight, bs, yang, xs;
	int16_t room_number;

	item = &items[item_number];

	room_number = item->room_number;
	floor = GetFloor(x, y, z, &room_number);
	oldheight = GetHeight(floor, x, y, z);

	room_number = item->room_number;
	floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	height = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

	if (item->pos.y_pos >= height) {
		bs = 0;
		oldtype = height_type;

		if ((oldtype == BIG_SLOPE || oldtype == DIAGONAL) && oldheight < height) {
			yang = (uint16_t)item->pos.y_rot;

			if (tiltyoff < 0 && yang >= 0x8000 || tiltyoff > 0 && yang <= 0x8000 ||
			        tiltxoff < 0 && yang >= 0x4000 && yang <= 0xC000 || tiltxoff > 0 && (yang <= 0x4000 || yang >= 0xC000))
				bs = 1;
		}

		if (y > height + 32 && !bs && ((item->pos.x_pos ^ x) & ~0x3FF || (item->pos.z_pos ^ z) & ~0x3FF)) {
			xs = (item->pos.x_pos ^ x) & ~0x3FF && (item->pos.z_pos ^ z) & ~0x3FF ? abs(x - item->pos.x_pos) < abs(z - item->pos.z_pos) : 1;
			item->pos.y_rot = (item->pos.x_pos ^ x) & ~0x3FF && xs ? -item->pos.y_rot : -0x8000 - item->pos.y_rot;
			item->pos.x_pos = x;
			item->pos.y_pos = y;
			item->pos.z_pos = z;
			item->speed >>= 1;
		} else if (oldtype != BIG_SLOPE && oldtype != DIAGONAL) {
			if (item->fallspeed > 0) {
				if (item->fallspeed > 16) {
					if (item->object_number == GRENADE)
						item->fallspeed = (item->fallspeed >> 1) - item->fallspeed;
					else {
						item->fallspeed = -(item->fallspeed >> 2);

						if (item->fallspeed < -100)
							item->fallspeed = -100;
					}
				} else {
					item->fallspeed = 0;

					if (item->object_number == GRENADE) {
						item->speed--;
						item->required_anim_state = 1;
						item->pos.x_rot = 0;
					} else
						item->speed -= 3;

					if (item->speed < 0)
						item->speed = 0;
				}
			}

			item->pos.y_pos = height;
		} else {
			item->speed -= item->speed >> 2;

			if (tiltyoff < 0 && abs(tiltyoff) - abs(tiltxoff) >= 2) {
				if ((uint16_t)item->pos.y_rot > 0x8000) {
					item->pos.y_rot = -1 - item->pos.y_rot;

					if (item->fallspeed > 0)
						item->fallspeed = -(item->fallspeed >> 1);
				} else {
					if (item->speed < 32) {
						item->speed -= int16_t(2 * tiltyoff);

						if ((uint16_t)item->pos.y_rot > 0x4000 && (uint16_t)item->pos.y_rot < 0xC000) {
							item->pos.y_rot -= 0x1000;

							if ((uint16_t)item->pos.y_rot < 0x4000)
								item->pos.y_rot = 0x4000;
						} else if ((uint16_t)item->pos.y_rot < 0x4000) {
							item->pos.y_rot += 0x1000;

							if ((uint16_t)item->pos.y_rot > 0x4000)
								item->pos.y_rot = 0x4000;
						}
					}

					item->fallspeed = item->fallspeed > 0 ? -(item->fallspeed >> 1) : 0;
				}
			} else if (tiltyoff > 0 && abs(tiltyoff) - abs(tiltxoff) >= 2) {
				if ((uint16_t)item->pos.y_rot < 0x8000) {
					item->pos.y_rot = -1 - item->pos.y_rot;

					if (item->fallspeed > 0)
						item->fallspeed = -(item->fallspeed >> 1);
				} else {
					if (item->speed < 32) {
						item->speed += int16_t(2 * tiltyoff);

						if ((uint16_t)item->pos.y_rot > 0xC000 || (uint16_t)item->pos.y_rot < 16384) {
							item->pos.y_rot -= 0x1000;

							if ((uint16_t)item->pos.y_rot < 0xC000)
								item->pos.y_rot = -0x4000;
						} else if ((uint16_t)item->pos.y_rot < 0xC000) {
							item->pos.y_rot += 0x1000;

							if ((uint16_t)item->pos.y_rot > 0xC000)
								item->pos.y_rot = -0x4000;
						}
					}

					item->fallspeed = item->fallspeed > 0 ? -(item->fallspeed >> 1) : 0;
				}
			} else if (tiltxoff < 0 && abs(tiltxoff) - abs(tiltyoff) >= 2) {
				if ((uint16_t)item->pos.y_rot > 0x4000 && (uint16_t)item->pos.y_rot < 0xC000) {
					item->pos.y_rot = 0x8000 - item->pos.y_rot;

					if (item->fallspeed > 0)
						item->fallspeed = -(item->fallspeed >> 1);
				} else {
					if (item->speed < 32) {
						item->speed -= int16_t(2 * tiltxoff);

						if ((uint16_t)item->pos.y_rot < 0x8000) {
							item->pos.y_rot -= 0x1000;

							if ((uint16_t)item->pos.y_rot > 61440)
								item->pos.y_rot = 0;
						} else {
							item->pos.y_rot += 0x1000;

							if ((uint16_t)item->pos.y_rot < 4096)
								item->pos.y_rot = 0;
						}
					}

					item->fallspeed = item->fallspeed > 0 ? -(item->fallspeed >> 1) : 0;
				}
			} else if (tiltxoff > 0 && abs(tiltxoff) - abs(tiltyoff) >= 2) {
				if ((uint16_t)item->pos.y_rot > 0xC000 || (uint16_t)item->pos.y_rot < 0x4000) {
					item->pos.y_rot = (0x8000 - 1) - item->pos.y_rot;

					if (item->fallspeed > 0)
						item->fallspeed = -(item->fallspeed >> 1);
				} else {
					if (item->speed < 32) {
						item->speed += int16_t(2 * tiltxoff);

						if ((uint16_t)item->pos.y_rot > 0x8000) {
							item->pos.y_rot -= 0x1000;

							if ((uint16_t)item->pos.y_rot < 0x8000)
								item->pos.y_rot = -0x8000;
						} else if ((uint16_t)item->pos.y_rot < 0x8000) {
							item->pos.y_rot += 0x1000;

							if ((uint16_t)item->pos.y_rot > 0x8000)
								item->pos.y_rot = -0x8000;
						}
					}

					item->fallspeed = item->fallspeed > 0 ? -(item->fallspeed >> 1) : 0;
				}
			} else if (tiltyoff < 0 && tiltxoff < 0) {
				if ((uint16_t)item->pos.y_rot > 24576 && (uint16_t)item->pos.y_rot < 57344) {
					item->pos.y_rot = -16385 - item->pos.y_rot;

					if (item->fallspeed > 0)
						item->fallspeed = -(item->fallspeed >> 1);
				} else {
					if (item->speed < 32) {
						item->speed -= int16_t(tiltxoff + tiltyoff);

						if ((uint16_t)item->pos.y_rot > 0x2000 && (uint16_t)item->pos.y_rot < 0xa000) {
							item->pos.y_rot -= 0x1000;

							if ((uint16_t)item->pos.y_rot < 0x2000)
								item->pos.y_rot = 0x2000;
						} else if (item->pos.y_rot != 0x2000) {
							item->pos.y_rot += 0x1000;

							if ((uint16_t)item->pos.y_rot > 0x2000)
								item->pos.y_rot = 0x2000;
						}
					}

					item->fallspeed = item->fallspeed > 0 ? -(item->fallspeed >> 1) : 0;
				}
			} else if (tiltyoff < 0 && tiltxoff > 0) {
				if ((uint16_t)item->pos.y_rot > 0xa000 || (uint16_t)item->pos.y_rot < 0x2000) {
					item->pos.y_rot = (0x4000 - 1) - item->pos.y_rot;

					if (item->fallspeed > 0)
						item->fallspeed = -(item->fallspeed >> 1);
				} else {
					if (item->speed < 32) {
						item->speed += int16_t(tiltxoff - tiltyoff);

						if ((uint16_t)item->pos.y_rot < 0xe000 && (uint16_t)item->pos.y_rot > 0x6000) {
							item->pos.y_rot -= 0x1000;

							if ((uint16_t)item->pos.y_rot < 0x6000)
								item->pos.y_rot = 0x6000;
						} else if (item->pos.y_rot != 0x6000) {
							item->pos.y_rot += 0x1000;

							if ((uint16_t)item->pos.y_rot > 0x6000)
								item->pos.y_rot = 0x6000;
						}
					}

					item->fallspeed = item->fallspeed > 0 ? -(item->fallspeed >> 1) : 0;
				}
			} else if (tiltyoff > 0 && tiltxoff > 0) {
				if ((uint16_t)item->pos.y_rot > 0xe000 || (uint16_t)item->pos.y_rot < 0x6000) {
					item->pos.y_rot = -16385 - item->pos.y_rot;

					if (item->fallspeed > 0)
						item->fallspeed = -(item->fallspeed >> 1);
				} else {
					if (item->speed < 32) {
						item->speed += int16_t(tiltxoff + tiltyoff);

						if ((uint16_t)item->pos.y_rot < 0x2000 || (uint16_t)item->pos.y_rot > 0xa000) {
							item->pos.y_rot -= 0x1000;

							if ((uint16_t)item->pos.y_rot < 0xa000)
								item->pos.y_rot = -0x6000;
						} else if (item->pos.y_rot != -0x6000) {
							item->pos.y_rot += 0x1000;

							if ((uint16_t)item->pos.y_rot > 0xa000)
								item->pos.y_rot = -0x6000;
						}
					}

					item->fallspeed = item->fallspeed > 0 ? -(item->fallspeed >> 1) : 0;
				}
			} else if (tiltyoff > 0 && tiltxoff < 0) {
				if ((uint16_t)item->pos.y_rot > 0x2000 && (uint16_t)item->pos.y_rot < 0xa000) {
					item->pos.y_rot = (0x4000 - 1) - item->pos.y_rot;

					if (item->fallspeed > 0)
						item->fallspeed = -(item->fallspeed >> 1);
				} else {
					if (item->speed < 32) {
						item->speed += int16_t(tiltyoff - tiltxoff);

						if ((uint16_t)item->pos.y_rot < 0x6000 || (uint16_t)item->pos.y_rot > 0xe000) {
							item->pos.y_rot -= 0x1000;

							if ((uint16_t)item->pos.y_rot < 0xe000)
								item->pos.y_rot = -0x2000;
						} else if (item->pos.y_rot != -0x2000) {
							item->pos.y_rot += 0x1000;

							if ((uint16_t)item->pos.y_rot > 0xe000)
								item->pos.y_rot = -0x2000;
						}
					}

					item->fallspeed = item->fallspeed > 0 ? -(item->fallspeed >> 1) : 0;
				}
			}

			item->pos.x_pos = x;
			item->pos.y_pos = y;
			item->pos.z_pos = z;
		}
	} else {
		if (yv >= 0) {
			room_number = item->room_number;
			floor = GetFloor(item->pos.x_pos, y, item->pos.z_pos, &room_number);
			height = GetHeight(floor, item->pos.x_pos, y, item->pos.z_pos);

			oldonobj = OnObject;

			room_number = item->room_number;
			floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
			GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

			if (item->pos.y_pos >= height && oldonobj) {
				if (item->fallspeed > 0) {
					if (item->fallspeed > 16) {
						if (item->object_number == GRENADE)
							item->fallspeed = (item->fallspeed >> 1) - item->fallspeed;
						else {
							item->fallspeed = -(item->fallspeed >> 2);

							if (item->fallspeed < -100)
								item->fallspeed = -100;
						}
					} else {
						item->fallspeed = 0;

						if (item->object_number == GRENADE) {
							item->speed--;
							item->required_anim_state = 1;
							item->pos.x_rot = 0;
						} else
							item->speed -= 3;

						if (item->speed < 0)
							item->speed = 0;
					}
				}

				item->pos.y_pos = height;
			}
		}

		room_number = item->room_number;
		floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
		ceiling = GetCeiling(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

		if (item->pos.y_pos < ceiling) {
			if (y < ceiling && ((item->pos.x_pos ^ x) & ~0x3FF || (item->pos.z_pos ^ z) & ~0x3FF)) {
				item->pos.y_rot = (item->pos.x_pos ^ x) & ~0x3FF ? -item->pos.y_rot : -0x8000 - item->pos.y_rot;
				item->pos.x_pos = x;
				item->pos.y_pos = y;
				item->pos.z_pos = z;

				if (item->object_number == GRENADE)
					item->speed -= item->speed >> 3;
				else
					item->speed >>= 1;
			} else
				item->pos.y_pos = ceiling;

			if (item->fallspeed < 0)
				item->fallspeed = -item->fallspeed;
		}
	}

	room_number = item->room_number;
	GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);

	if (room_number != item->room_number)
		ItemNewRoom(item_number, room_number);
}

void LaraGun() {
	int16_t state;

	NGWeaponClearHeldShot();   // log 1223: a held-back shot is this frame's verdict only

	if (lara.left_arm.flash_gun > 0)
		lara.left_arm.flash_gun--;

	if (lara.right_arm.flash_gun > 0)
		lara.right_arm.flash_gun--;

	MOD_LEVEL_CAMERA_INFO *mod_camera_info = get_game_mod_level_camera_info(gfCurrentLevel);

	// T4P_DEBUG_MESH_RHAND=1 - every frame, what lara.mesh_ptrs[LM_RHAND] currently
	// IS, identified against the three candidate donors (Lara's own base hand, the
	// pistol slot's hand mesh, the currently-selected weapon's hand mesh), plus the
	// weapon state driving it. Written to catch a two-handed weapon's raw (swap-free)
	// mesh_ptrs overwrite racing against a cutscene's own pistol-attach swap - see
	// log 378/379.
	if (T4P_GETENV("T4P_DEBUG_MESH_RHAND")) {
		int16_t *cur = lara.mesh_ptrs[LM_RHAND];
		int16_t *base = meshes[objects[T4PlusGetLaraSlotID()].mesh_index + LM_RHAND * 2];
		int16_t *pistol = meshes[objects[T4PlusGetPistolsAnimSlotID()].mesh_index + LM_RHAND * 2];
		int16_t *weapon = (lara.gun_type != WEAPON_NONE && lara.gun_type != WEAPON_FLARE && lara.gun_type != WEAPON_TORCH)
		                       ? meshes[objects[WeaponObjectMesh(lara.gun_type)].mesh_index + LM_RHAND * 2] : nullptr;
		const char *ident = (cur == base) ? "BASE(empty)" : (cur == pistol) ? "PISTOL" : (weapon && cur == weapon) ? "CURRENT_WEAPON" : "OTHER";
		fprintf(stderr, "MESH_RHAND: gc=%u gun_status=%d gun_type=%d ident=%s cur=%p base=%p pistol=%p weapon=%p\n",
		        (uint32_t)GlobalCounter, lara.gun_status, lara.gun_type, ident, (void*)cur, (void*)base, (void*)pistol, (void*)weapon);
		fflush(stderr);
	}

	if (lara.gun_type == WEAPON_TORCH) {
		DoFlameTorch();
		return;
	}

	// TRNG flipeffect 107: "disable usage of weapons (the weapons will remain in
	// the inventory)". Three things have to be blocked, because there are three
	// ways to arm Lara: pressing Draw, picking a weapon in the inventory (which
	// arrives as a request_gun_type change), and simply already holding one.
	// Flares and the torch are NOT weapons and must keep working - the torch has
	// already returned above, and every test below spares WEAPON_FLARE.
	int32_t gun_input = input;

	// T4P_DEBUG_WEAPON_TRACE=1 - report every Draw press with the resulting arm
	// state. A screenshot cannot settle "did she draw?" reliably (the camera can
	// be anywhere, and the frame after a press still shows empty hands), whereas
	// gun_status says it exactly: 0 = no arms, 2 = drawing, 4 = ready.
	if (T4P_GETENV("T4P_DEBUG_WEAPON_TRACE") && (input & IN_DRAW)) {
		fprintf(stderr, "WEAPON: frame %u DRAW pressed - weapons_disabled=%d gun_status=%d gun_type=%d\n",
		        (uint32_t)GlobalCounter, (int32_t)NGAreLaraWeaponsDisabled(),
		        (int32_t)lara.gun_status, (int32_t)lara.gun_type);
		fflush(stderr);
	}

	// ... and every change of her hands, in any state (log 1261; T4P_DEBUG_GUN_STATUS sees her on land alone).
	if (T4P_GETENV("T4P_DEBUG_WEAPON_TRACE")) {
		static int32_t seen[4] = { -1, -1, -1, -1 };
		const int32_t now[4] = { lara.gun_status, lara.gun_type, lara.request_gun_type, lara.last_gun_type };
		if (memcmp(seen, now, sizeof(now))) {
			memcpy(seen, now, sizeof(now));
			fprintf(stderr, "WEAPON: gc=%u hands %d gun %d asked %d last %d (state %d, water %d, flares %d)\n", (uint32_t)GlobalCounter,
			        now[0], now[1], now[2], now[3], (int32_t)lara_item->current_anim_state, (int32_t)lara.water_status, (int32_t)lara.num_flares);
		}
	}

	if (NGAreLaraWeaponsDisabled()) {
		gun_input &= ~IN_DRAW;

		// A flare in her hand may be asked away (flipeffect 83, log 1244): TRNG's key press for
		// it comes behind the block on the weapons (1.3.0.7 0x10081211 after 0x10080ad1).
		if (lara.request_gun_type != WEAPON_FLARE && !(lara.gun_type == WEAPON_FLARE && lara.request_gun_type == WEAPON_NONE))
			lara.request_gun_type = lara.gun_type;

		// Already drawn: holster them rather than leave her able to shoot. This
		// is the same transition the engine performs when she enters deep water,
		// so it is a state the rest of the code already expects.
		if (lara.gun_status == LG_READY && lara.gun_type != WEAPON_FLARE)
			lara.gun_status = LG_UNDRAW_GUNS;
	}

	if (lara_item->hit_points <= 0)
		lara.gun_status = LG_NO_ARMS;
	else if (lara.gun_status == LG_NO_ARMS) {
		if (gun_input & IN_DRAW)
			lara.request_gun_type = lara.last_gun_type;
		else if (input & IN_FLARE && !(gfLevelFlags & GF_YOUNGLARA)) {
			if (lara_item->current_anim_state == AS_DUCK && lara_item->anim_number != LARA_ANIM_DUCKBREATHE)
				return;

			if (lara.gun_type == WEAPON_FLARE) {
				if (!lara.left_arm.frame_number)
					lara.gun_status = LG_UNDRAW_GUNS;
			} else if (lara.num_flares) {	// the key's own count in a ClassicInventory game too (log 1261)
				if (lara.num_flares != -1)
					lara.num_flares--;

				lara.request_gun_type = WEAPON_FLARE;
			}
		}

		if (gun_input & IN_DRAW || lara.request_gun_type != lara.gun_type) {
			state = lara_item->current_anim_state;

			if ((state == AS_DUCK || state == AS_DUCKROTL || state == AS_DUCKROTR) &&
			        (lara.request_gun_type == WEAPON_SHOTGUN || lara.request_gun_type == WEAPON_CROSSBOW || lara.request_gun_type == WEAPON_GRENADE)) {
				if (lara.gun_type == WEAPON_FLARE)
					lara.request_gun_type = WEAPON_FLARE;
			} else if (lara.request_gun_type != WEAPON_FLARE && (lara.vehicle != NO_ITEM || lara.water_status != LW_ABOVE_WATER &&
			           // TRNG's numeric patch 0xE7 (0x42D54B): the harpoon is drawn in any water.
			           !(lara.request_gun_type == WEAPON_CROSSBOW && NGHarpoonEnabled()) &&
			           (lara.water_status != LW_WADE || lara.water_surface_dist <= -weapons[lara.gun_type].gun_height))) {
				lara.last_gun_type = lara.request_gun_type;

				if (lara.gun_type != WEAPON_FLARE)
					lara.gun_type = lara.request_gun_type;
				else
					lara.request_gun_type = WEAPON_FLARE;
			} else {
				if (lara.gun_type == WEAPON_FLARE) {
					CreateFlare(FLARE_ITEM, 0);
					undraw_flare_meshes();
					lara.flare_control_left = 0;
					lara.flare_age = 0;
				}

				lara.gun_type = lara.request_gun_type;
				InitialiseNewWeapon();
				lara.gun_status = LG_DRAW_GUNS;
				lara.right_arm.frame_number = 0;
				lara.left_arm.frame_number = 0;
			}
		}
	} else if (lara.gun_status == LG_READY) {
		if (gun_input & IN_DRAW || lara.request_gun_type != lara.gun_type || lara.water_status != LW_ABOVE_WATER &&
		        // TRNG's numeric patch 0xE5 (0x42D655): ... and stays in her hands there.
		        !(lara.gun_type == WEAPON_CROSSBOW && NGHarpoonEnabled()) &&
		        (lara.water_status != LW_WADE || lara.water_surface_dist < -weapons[lara.gun_type].gun_height))
			lara.gun_status = LG_UNDRAW_GUNS;
	} else if (lara.gun_status == LG_HANDS_BUSY && input & IN_FLARE && lara_item->current_anim_state == AS_ALL4S && lara_item->anim_number == LARA_ANIM_ALL4S) {
		lara.request_gun_type = WEAPON_FLARE;
	}

	switch (lara.gun_status) {
		case LG_NO_ARMS:

			if (lara.gun_type == WEAPON_FLARE) {
				if (lara.vehicle == NO_ITEM && !CheckForHoldingState(lara_item->current_anim_state)) {
					lara.flare_control_left = 0;

					if (NGFlepExePatches()->flare_arm_reset)   // 0x42D88C -> 0x42D8C5 (log 1323)
						lara.left_arm.frame_number = 0;
				} else if (lara.flare_control_left) {
					if (lara.left_arm.frame_number) {
						lara.left_arm.frame_number++;

						if (lara.left_arm.frame_number == 110)
							lara.left_arm.frame_number = 0;
					}
				} else {
					lara.flare_control_left = 1;
					lara.left_arm.frame_number = 95;
				}

				DoFlareInHand(lara.flare_age);
				set_flare_arm(lara.left_arm.frame_number);
			}

			break;

		case LG_HANDS_BUSY:

			if (lara.gun_type == WEAPON_FLARE && lara.mesh_ptrs[LM_LHAND] == meshes[objects[FLARE_ANIM].mesh_index + LM_LHAND * 2]) {
				lara.flare_control_left = lara.vehicle != NO_ITEM || CheckForHoldingState(lara_item->current_anim_state);
				DoFlareInHand(lara.flare_age);
				set_flare_arm(lara.left_arm.frame_number);
			}

			break;

		case LG_DRAW_GUNS:

			if (lara.gun_type != WEAPON_FLARE && lara.gun_type != WEAPON_NONE)
				lara.last_gun_type = lara.gun_type;

			switch (lara.gun_type) {
				case WEAPON_PISTOLS:
				case WEAPON_REVOLVER:
				case WEAPON_UZI:

					if (camera.type != CINEMATIC_CAMERA && camera.type != LOOK_CAMERA && camera.type != HEAVY_CAMERA && !mod_camera_info->disable_battle_camera && !NGCombatCameraDisabled())
						camera.type = COMBAT_CAMERA;

					draw_pistols(lara.gun_type);
					break;

				case WEAPON_SHOTGUN:
				case WEAPON_GRENADE:
				case WEAPON_CROSSBOW:

					if (camera.type != CINEMATIC_CAMERA && camera.type != LOOK_CAMERA && camera.type != HEAVY_CAMERA && !mod_camera_info->disable_battle_camera && !NGCombatCameraDisabled())
						camera.type = COMBAT_CAMERA;

					draw_shotgun(lara.gun_type);
					break;

				case WEAPON_FLARE:
					draw_flare();
					break;

				default:
					lara.gun_status = LG_NO_ARMS;
					break;
			}

			break;

		case LG_UNDRAW_GUNS:
			lara.mesh_ptrs[LM_HEAD] = meshes[objects[T4PlusGetLaraSlotID()].mesh_index + LM_HEAD * 2];

			if (T4P_GETENV("T4P_DEBUG_UNDRAW_STUCK")) {
				static uint32_t dbg_calls = 0;
				if ((dbg_calls++ % 30) == 0) {
					ITEM_INFO* wi = (lara.weapon_item != NO_ITEM) ? &items[lara.weapon_item] : nullptr;
					fprintf(stderr, "UNDRAW_STUCK: gc=%u gun_type=%d weapon_item=%d water_status=%d"
					        " wi_state=%d wi_goal=%d wi_status=%d wi_anim=%d wi_frame=%d lara_anim_state=%d lara_anim=%d\n",
					        (uint32_t)GlobalCounter, lara.gun_type, lara.weapon_item, lara.water_status,
					        wi ? wi->current_anim_state : -1, wi ? wi->goal_anim_state : -1,
					        wi ? wi->status : -1, wi ? wi->anim_number : -1, wi ? wi->frame_number : -1,
					        lara_item->current_anim_state, lara_item->anim_number);
					fflush(stderr);
				}
			}

			switch (lara.gun_type) {
				case WEAPON_PISTOLS:
				case WEAPON_REVOLVER:
				case WEAPON_UZI:
					undraw_pistols(lara.gun_type);
					break;

				case WEAPON_SHOTGUN:
				case WEAPON_GRENADE:
				case WEAPON_CROSSBOW:
					undraw_shotgun(lara.gun_type);
					break;

				case WEAPON_FLARE:
					undraw_flare();
					break;
			}

			break;

		case LG_READY:
			if (input & IN_ACTION && T4PlusGetLaraScreamSlotID() >= 0)
				lara.mesh_ptrs[LM_HEAD] = meshes[objects[T4PlusGetLaraScreamSlotID()].mesh_index + LM_HEAD * 2];
			else
				lara.mesh_ptrs[LM_HEAD] = meshes[objects[T4PlusGetLaraSlotID()].mesh_index + LM_HEAD * 2];

			if (camera.type != CINEMATIC_CAMERA && camera.type != LOOK_CAMERA && camera.type != HEAVY_CAMERA && !mod_camera_info->disable_battle_camera && !NGCombatCameraDisabled())
				camera.type = COMBAT_CAMERA;

			if (input & IN_ACTION) {
				// TRNG's numeric patch 0x7F (0x42D7FA), NGWeaponReadyWithFireKey: CUST_WEAPON's
				// WEAP_DISABLE_AUTO_SHOT (log 1223), then the empty gun. Without pistols to
				// change to (log 1056), or with WEAP_DISABLE_CHANGE_WEAPON (log 1223), she
				// keeps the empty gun in her hands. TRNG leaves LaraGun here in those cases and
				// so freezes her arms while the key stays down; the port runs the handler on
				// and holds back only the shot (the port's rulings).
				const int32_t ready = NGWeaponReadyWithFireKey(lara.gun_type, !*get_current_ammo_pointer(lara.gun_type),
				                                               !NGFlepExePatches()->empty_weapon_holsters);
				if (ready == 2) {
					SoundEffect(get_game_mod_level_audio_info(gfCurrentLevel)->no_ammo_sfx_id, &lara_item->pos, SFX_DEFAULT);

					// TRLE: Fix for automatically changing back to pistols if we don't have them.
					// AoD Redux (0x42D81C, log 785) asks for no weapon at all.
					// T4Larson's games (0xC49942, log 1300): only pistols that have a shot left.
					if ((lara.pistols_type_carried & W_PRESENT) && !NGFlepExePatches()->empty_weapon_holsters &&
					        (!trep_extras.empty_gun_asks_pistols || lara.num_pistols_ammo)) {
						lara.request_gun_type = WEAPON_PISTOLS;
					} else {
						lara.request_gun_type = WEAPON_NONE;
					}
					return;
				}
			}

			switch (lara.gun_type) {
				case WEAPON_PISTOLS:
				case WEAPON_UZI:
					PistolHandler(lara.gun_type);
					break;

				case WEAPON_REVOLVER:
				case WEAPON_SHOTGUN:
				case WEAPON_GRENADE:
				case WEAPON_CROSSBOW:
					RifleHandler(lara.gun_type);
					break;
			}

			break;

		case LG_FLARE:
			draw_flare();
			break;
	}
}

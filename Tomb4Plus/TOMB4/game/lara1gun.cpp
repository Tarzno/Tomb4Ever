// Portions of this file (FLEP's "HK Gun" routines) are transcribed from FLEP's C patches - the source a game's patches.dll
// carries, published as Plugin_FlexiblePatcher/source/plugin_patcher/patches.cpp
// in https://github.com/FlexiblePatcher/FlexiblePatcher under the GNU General
// Public License version 3 (Plugin_FlexiblePatcher/source/LICENSE.txt).
// Adapted for Tomb4Plus in 2026 (logs 991 / 992).

#include "../tomb4/pch.h"
#include "lara1gun.h"
#include "traps.h"
#include "objects.h"
#include "larafire.h"
#include "box.h"
#include "items.h"
#include "delstuff.h"
#include "control.h"
#include "sound.h"
#include "../specific/function_stubs.h"
#include "tomb4fx.h"
#include "lara2gun.h"
#include "effect2.h"
#include "sphere.h"
#include "switch.h"
#include "collide.h"
#include "debris.h"
#include "../specific/polyinsert.h"
#include "../specific/3dmath.h"
#include "../specific/file.h"
#include "camera.h"
#include "../specific/input.h"
#include "lara.h"
#include "savegame.h"
#include "gameflow.h"
#include "../tomb4/mod_config.h"
#include "../tomb4/tomb4plus/t4plus_objects.h"
#include "../tomb4/tomb4.h"
#include "trng/trng_inventory.h"
#include "trng/trng_harpoon.h"
#include "trng/trng_tokyosu.h"
#include "trng/trng_script_parser.h"
#include "trng/trng.h"
#include "trng/trng_flep_patches.h"
#include "trng/trng_flep_weapons.h"

void DoGrenadeDamageOnBaddie(ITEM_INFO* baddie, ITEM_INFO* item) {
	if (baddie->flags & 0x8000)
		return;

	if (T4P_GETENV("T4P_DEBUG_GRENADE_DMG")) {
		fprintf(stderr, "GRENADE_DMG: baddie item=%d obj=%d hp=%d intelligent=%d tokyosu=%d\n",
		        (int32_t)(baddie - items), baddie->object_number, (int32_t)baddie->hit_points,
		        objects[baddie->object_number].intelligent ? 1 : 0,
		        NGTokyoSUIsDrivenNPCSlot(baddie->object_number) ? 1 : 0);
		fflush(stderr);
	}

	if (baddie == lara_item && lara_item->hit_points > 0) {
		// Himalayan Mysteries (0x42B27A, log 795): no hit points left at all.
		if (NGFlepExePatches()->own_explosion_kills_lara)
			lara_item->hit_points = 0;
		else {
			// 50 - or the second damage of the script's Enemy=SAS: TRNG's
			// numeric patch 0x2E (0x42B27A) takes it for EVERY blast that
			// reaches her (log 1033; Coyote Creek 2's last fight: 200).
			lara_item->hit_points -= get_game_mod_level_object_customization_for_slot(gfCurrentLevel, SAS)->damage_2;
		}

		// tomb4 asks the GRENADE's room; the same patch leaves ECX on Lara, so
		// TRNG asks hers - no burning under water from a blast above it.
		const int16_t blast_room = ng_script_is_trng ? lara_item->room_number : item->room_number;

		if (T4P_GETENV("T4P_DEBUG_GRENADE_DMG")) {
			fprintf(stderr, "GRENADE_DMG: Lara's hit points are now %d\n", (int32_t)lara_item->hit_points);
			fflush(stderr);
		}

		if (!(room[blast_room].flags & ROOM_UNDERWATER) && lara_item->hit_points <= 50) {
			// Himalayan Mysteries (0x42B2B2 -> 0xC40035, log 988): first its own
			// death animation, 438 - the stub sets the number and the first
			// frame only, the state follows from the animation's end.
			// DELIBERATE DEVIATION (log 988, asked): only when the animation can
			// be played - in HM7-frozen and HM8-frozen2, the two levels with most
			// of the game's explosive bolts, 438 is two frames long and loops to
			// frame 162 of itself, past its own end, where the exe draws frame
			// data that is not Lara's (headless: she vanished). There she takes
			// the ordinary death, as before log 988.
			const int16_t death_anim = NGFlepExePatches()->own_explosion_death_anim;
			bool playable = death_anim >= 0 && death_anim < num_anims;
			if (playable) {
				const ANIM_STRUCT *da = &anims[death_anim];
				playable = da->jump_anim_num >= 0 && da->jump_anim_num < num_anims &&
				           da->jump_frame_num >= anims[da->jump_anim_num].frame_base &&
				           da->jump_frame_num <= anims[da->jump_anim_num].frame_end;
				if (T4P_GETENV("T4P_DEBUG_GRENADE_DMG")) {
					fprintf(stderr, "GRENADE_DMG: Lara's own explosion - death animation %d (frames %d..%d, then anim %d frame %d)%s, state %d\n",
					        (int32_t)death_anim, (int32_t)da->frame_base, (int32_t)da->frame_end, (int32_t)da->jump_anim_num,
					        (int32_t)da->jump_frame_num, playable ? "" : " - its loop leaves its frames, NOT played",
					        (int32_t)lara_item->current_anim_state);
					fflush(stderr);
				}
				if (T4P_GETENV("T4P_DEBUG_OWN_EXPLOSION_ANIM_ORIGINAL"))
					playable = true;
			}

			if (playable) {
				lara_item->anim_number = death_anim;
				lara_item->frame_number = anims[death_anim].frame_base;
			}

			LaraBurn();
		}
	} else if (!item->item_flags[2]) {
		baddie->hit_status = 1;

		// TRNG replaces the stock undead/skeleton/mummy/ahmet gate with its
		// numeric Patch 0x142 ("controllo flag speciali slot e danno munizione
		// esplosiva", installed over tomb4.exe 0x42B2DE): the slot's RAW
		// Enemy= NEF_ flags word decides first, and only a slot with no record
		// falls back to the stock rule. 0x8000 = never damaged by explosions;
		// NEF_SET_AS_MORTAL|NEF_ONLY_EXPLODE|NEF_SET_AS_CREATURE = damaged AND
		// gibbed regardless of the stock exclusions (ABC gives its AHMET
		// reskins NEF_SET_AS_CREATURE precisely so the Lucille can blow them
		// up). The patch also counts the AmmoHit BEFORE deciding, so a blast
		// near an immune enemy still registers as a hit.
		uint16_t nef = get_game_mod_level_objects_info(gfCurrentLevel)->object_customization[baddie->object_number].nef_flags;
		bool nef_bypass = (nef & (NEF_SET_AS_MORTAL | NEF_ONLY_EXPLODE | NEF_SET_AS_CREATURE)) != 0;

		// (plain tomb4 counts it below, for an enemy that can be hurt: 0x42B311)
		if (baddie != lara_item && ng_script_is_trng)
			savegame.Game.AmmoHits++;

		if (!(nef & 0x8000) &&
		        (nef_bypass ||
		         ((!objects[baddie->object_number].undead || baddie->object_number == SKELETON || baddie->object_number == MUMMY) &&
		          baddie->object_number != AHMET))) {
			// The amount is the CUST_AMMO record's DamageForExplosion in a
			// TRNG game (the same patch, getter 0x100caf86; default 30).
			HitTarget(baddie, 0, NGExplosionDamage(), 1);

			if (baddie != lara_item) {
				if (!ng_script_is_trng)
					savegame.Game.AmmoHits++;

				if (baddie->hit_points <= 0) {
					savegame.Level.Kills++;

					// The original grenade launcher blows enemies to pieces.
					// TokyoSU NPCs are re-typed creatures (intelligent since log
					// 851, as the plugin makes them); a normal-weapon kill runs their death
					// animation (which drops their co-located pickups at ACMD_KILL),
					// but an explosive kill gibs them AND fires that same drop up
					// front - see NGTokyoSUGibNPC. Native intelligent enemies gib
					// via CreatureDie; the NEF bypass also skips the stock baboon
					// exception, exactly as Patch 0x142 does.
					if (NGTokyoSUIsDrivenNPCSlot(baddie->object_number))
						NGTokyoSUGibNPC(int32_t(baddie - items));
					else if (nef_bypass ||
					         (baddie->object_number != BABOON_NORMAL && baddie->object_number != BABOON_INV && baddie->object_number != BABOON_SILENT))
						CreatureDie(int16_t(baddie - items), 1);
				}
			}
		}
	}
}

void FireCrossbow(PHD_3DPOS* pos) {
	ITEM_INFO* item;
	FLOOR_INFO* floor;
	PHD_VECTOR vec;
	int16_t* ammo;
	int32_t h;
	int16_t item_number;

	ammo = get_current_ammo_pointer(WEAPON_CROSSBOW);

	if (!*ammo)
		return;

	lara.has_fired = 1;
	item_number = CreateItem();

	if (item_number != NO_ITEM) {
		item = &items[item_number];
		item->object_number = CROSSBOW_BOLT;
		item->shade = -0x3DF0;

		if (pos) {
			item->room_number = lara_item->room_number;
			item->pos.x_pos = pos->x_pos;
			item->pos.y_pos = pos->y_pos;
			item->pos.z_pos = pos->z_pos;
			InitialiseItem(item_number);
			item->pos.x_rot = pos->x_rot;
			item->pos.y_rot = pos->y_rot;
			item->pos.z_rot = pos->z_rot;
		} else {
			if (*ammo != -1)
				--*ammo;

			// CUST_WEAPON's OrigX / OrigY / OrigZ (log 1223), this level's own -
			// TRNG wrote them into these operands at a level load and kept them
			// (NGWeaponProjectileOrigin).
			int32_t odx, ody, odz;
			NGWeaponProjectileOrigin(WEAPON_CROSSBOW, &odx, &ody, &odz);
			vec.x = 0 + odx;
			vec.y = 228 + ody;
			vec.z = 32 + odz;
			GetLaraJointPos(&vec, LMX_HAND_R);
			item->room_number = lara_item->room_number;
			floor = GetFloor(vec.x, vec.y, vec.z, &item->room_number);
			h = GetHeight(floor, vec.x, vec.y, vec.z);

			if (h >= vec.y) {
				item->pos.x_pos = vec.x;
				item->pos.y_pos = vec.y;
				item->pos.z_pos = vec.z;
			} else {
				item->pos.x_pos = lara_item->pos.x_pos;
				item->pos.y_pos = vec.y;
				item->pos.z_pos = lara_item->pos.z_pos;
				item->room_number = lara_item->room_number;
			}

			InitialiseItem(item_number);
			item->pos.x_rot = lara.left_arm.x_rot + lara_item->pos.x_rot;
			item->pos.y_rot = lara.left_arm.y_rot + lara_item->pos.y_rot;
			item->pos.z_rot = 0;

			if (!lara.left_arm.lock) {
				item->pos.x_rot += lara.torso_x_rot;
				item->pos.y_rot += lara.torso_y_rot;
			}
		}

		item->speed = HALF_BLOCK_SIZE;
		// TRNG's numeric patch 0x78 (0x42A08D), between the speed and
		// AddActiveItem: the loaded bolt type's CUST_AMMO record - log 780.
		NGCustomizeFiredBolt(item);
		AddActiveItem(item_number);

		if (lara.crossbow_type_carried & W_AMMO1)
			// Stock 1 = the plain bolt. ABC's patches.bin remaps this branch to
			// 3 (FireCrossbow 0x42a0a5): the level's normal bolts - including
			// the Lucille's coals fired through NGFlepFireCrossbowGrenade -
			// are EXPLOSIVE. Byte-detected per game in trng_flep_patches.cpp.
			item->item_flags[0] = (int16_t)NGFlepExePatches()->crossbow_ammo1_type;
		else if (lara.crossbow_type_carried & W_AMMO2)
			item->item_flags[0] = 2;
		else
			item->item_flags[0] = 3;

		// The FLEP fire_crossbow_sound patch: no stock crossbow twang when the
		// bolt was launched by the grenade gun (it plays its own configured SFX).
		if (!NGFlepInCrossbowGrenade())
			SoundEffect(SFX_LARA_CROSSBOW, 0, SFX_DEFAULT);
		savegame.Game.AmmoUsed++;
	}
}

void draw_shotgun_meshes(int32_t weapon_type) {
	lara.back_gun = 0;
	lara.mesh_ptrs[LM_RHAND] = meshes[objects[WeaponObjectMesh(weapon_type)].mesh_index + 2 * LM_RHAND];
}

void undraw_shotgun_meshes(int32_t weapon_type) {
	lara.back_gun = (int16_t)WeaponObject(weapon_type);
	lara.mesh_ptrs[LM_RHAND] = meshes[objects[T4PlusGetLaraSlotID()].mesh_index + 2 * LM_RHAND];
}

void ready_shotgun(int32_t weapon_type) {
	lara.gun_status = LG_READY;
	lara.target = 0;

	lara.left_arm.x_rot = 0;
	lara.left_arm.y_rot = 0;
	lara.left_arm.z_rot = 0;
	lara.left_arm.frame_number = 0;
	lara.left_arm.lock = 0;
	lara.left_arm.frame_base = objects[WeaponObject(weapon_type)].frame_base;

	lara.right_arm.x_rot = 0;
	lara.right_arm.y_rot = 0;
	lara.right_arm.z_rot = 0;
	lara.right_arm.frame_number = 0;
	lara.right_arm.lock = 0;
	lara.right_arm.frame_base = lara.left_arm.frame_base;
}

void FireShotgun() {
	PHD_VECTOR pos;
	PHD_VECTOR pos2;
	int32_t fired, scatter;
	int16_t angles[2];
	int16_t dangles[2];

	angles[0] = lara.left_arm.y_rot + lara_item->pos.y_rot;
	angles[1] = lara.left_arm.x_rot;

	if (!lara.left_arm.lock) {
		angles[0] += lara.torso_y_rot;
		angles[1] += lara.torso_x_rot;
	}

	fired = 0;

	if (lara.shotgun_type_carried & W_AMMO1)
		scatter = 1820;
	else
		scatter = 5460;

	for (int32_t i = 0; i < 6; i++) {
		dangles[0] = int16_t(angles[0] + scatter * (GetRandomControl() - 0x4000) / 0x10000);
		dangles[1] = int16_t(angles[1] + scatter * (GetRandomControl() - 0x4000) / 0x10000);

		if (FireWeapon(WEAPON_SHOTGUN, lara.target, lara_item, dangles))
			fired = 1;
	}

	if (fired) {
		pos.x = 0;
		pos.y = 228;
		pos.z = 32;
		GetLaraJointPos(&pos, LMX_HAND_R);

		pos2.x = 0;
		pos2.y = 1508;
		pos2.z = 32;
		GetLaraJointPos(&pos2, LMX_HAND_R);

		SmokeCountL = 32;
		SmokeWeapon = WEAPON_SHOTGUN;

		if (lara_item->mesh_bits) {
			for (int32_t i = 0; i < 7; i++)
				TriggerGunSmoke(pos.x, pos.y, pos.z, pos2.x - pos.x, pos2.y - pos.y, pos2.z - pos.z, 1, SmokeWeapon, 32);

			//	for (int32_t i = 0; i < 12; i++)
			//empty func call here
		}

		lara.right_arm.flash_gun = weapons[WEAPON_SHOTGUN].flash_time;
		if (!NGFlepExePatches()->no_shot_thump_shotgun)   // FLEP "Disable add-on gun sound" (log 741)
			SoundEffect(SFX_EXPLOSION1, &lara_item->pos, 0x1400000 | SFX_SETPITCH);
		SoundEffect(weapons[WEAPON_SHOTGUN].sample_num, &lara_item->pos, SFX_DEFAULT);
		savegame.Game.AmmoUsed++;
	}
}

void FireGrenade() {
	ITEM_INFO* item;
	PHD_VECTOR pos;
	PHD_VECTOR pos2;
	int16_t* ammo;
	int32_t h;
	int16_t item_number;

	ammo = get_current_ammo_pointer(WEAPON_GRENADE);

	if (!*ammo)
		return;

	lara.has_fired = 1;
	item_number = CreateItem();

	if (item_number == NO_ITEM)
		return;

	item = &items[item_number];
	item->shade = -0x3DF0;
	item->object_number = GRENADE;
	item->room_number = lara_item->room_number;

	// CUST_WEAPON's OrigX / OrigY / OrigZ (log 1223): the grenade and its smoke
	// start from the moved point - TRNG moved only pos2 below (NGWeaponProjectileOrigin).
	int32_t odx, ody, odz;
	NGWeaponProjectileOrigin(WEAPON_GRENADE, &odx, &ody, &odz);
	pos.x = 0 + odx;
	pos.y = 276 + ody;
	pos.z = 80 + odz;
	GetLaraJointPos(&pos, LMX_HAND_R);
	item->pos.x_pos = pos.x;
	item->pos.y_pos = pos.y;
	item->pos.z_pos = pos.z;
	h = GetHeight(GetFloor(pos.x, pos.y, pos.z, &item->room_number), pos.x, pos.y, pos.z);

	if (h < pos.y) {
		item->pos.x_pos = lara_item->pos.x_pos;
		item->pos.y_pos = pos.y;
		item->pos.z_pos = lara_item->pos.z_pos;
		item->room_number = lara_item->room_number;
	}

	pos2.x = 0 + odx;
	pos2.y = 1204 + ody;
	pos2.z = 80 + odz;
	GetLaraJointPos(&pos2, LMX_HAND_R);

	SmokeCountL = 32;
	SmokeWeapon = 5;

	// Not while Lara is not drawn (0x42926B, log 1056).
	if (lara_item->mesh_bits) {
		for (int32_t i = 0; i < 5; i++)
			TriggerGunSmoke(pos.x, pos.y, pos.z, pos2.x - pos.x, pos2.y - pos.y, pos2.z - pos.z, 1, SmokeWeapon, SmokeCountL);
	}

	InitialiseItem(item_number);
	item->pos.x_rot = lara.left_arm.x_rot + lara_item->pos.x_rot;
	item->pos.y_rot = lara.left_arm.y_rot + lara_item->pos.y_rot;
	item->pos.z_rot = 0;

	if (!lara.left_arm.lock) {
		item->pos.x_rot += lara.torso_x_rot;
		item->pos.y_rot += lara.torso_y_rot;
	}

	item->speed = NGFlepExePatches()->grenade_speed;
	item->current_anim_state = item->pos.x_rot;
	item->fallspeed = (-128 * phd_sin(item->pos.x_rot)) >> W2V_SHIFT;
	item->goal_anim_state = item->pos.y_rot;
	item->required_anim_state = 0;
	// The 120-frame fuse - unless the game's patches.bin removes it (ABC sets
	// 0: coals never timer-explode, they burst on contact only). Detection in
	// trng_flep_patches.cpp; MatM verified stock.
	item->hit_points = (int16_t)NGFlepExePatches()->grenade_fuse;
	AddActiveItem(item_number);

	// TRNG's numeric patch 0x7B (0x429349): the loaded ammunition's CUST_AMMO
	// record sets the new grenade's speed and, when it has a Gravity, its fall
	// speed - log 780.
	NGCustomizeFiredGrenade(item);

	if (*ammo != -1)
		--*ammo;

	if (lara.grenade_type_carried & W_AMMO1)
		item->item_flags[0] = 1;
	else if (lara.grenade_type_carried & W_AMMO2)
		// Stock 2 = the super grenade (3-fragment split after the blast). ABC's
		// patches.bin remaps this to 4 - a single floor-contact explosive with a
		// fire trail ("Lucille - Fire Grenades").
		item->item_flags[0] = (int16_t)NGFlepExePatches()->grenade_ammo2_type;
	else
		// Stock 3 = the non-damaging FLASH grenade. ABC's patches.bin remaps it
		// to 5, which misses every `item_flags[0] == 3` gate in ControlGrenade
		// and so is a normal DAMAGING explosive ("Exploding Coal Ammo").
		//
		// An earlier version keyed this on NGIsUsingNGNewTriggers(), believing
		// the remap was TRNG-global. It is not: it is a FLEP per-game exe patch
		// (FireGrenade 0x429395), and MatM's patches.bin keeps the stock 3 -
		// so the remap now follows the game's own patch bytes.
		item->item_flags[0] = (int16_t)NGFlepExePatches()->grenade_ammo3_type;

	savegame.Game.AmmoUsed++;
}

// AnimateShotgun's two latches. File-level since log 753: FLEP's HK routines
// below are the patch's own functions and share them.
static int32_t m16_firing = 0;
static int32_t harpoon_fired = 0;

// ---- FLEP's "HK Gun" (log 753, Cleopatra): the crossbow as TR5's HK. These
// are the routines of the game's patches.dll source, by their names there;
// AnimateShotgun below calls them where the patched exe does (0x42AD80 ..
// 0x42B01A). The fire mode is the ammo type selected: `ammo1` of the level's
// CUST_FLEP_HK record = sniper (one shot, 12 frames), `ammo2` = burst (five
// shots, 12 frames), anything else = rapid.
static int8_t HKTimer = 0;
static int8_t HKShotsFired = 0;

static void play_sound_hk() {
	const NG_FLEP_HK_CONFIG *c = NGFlepHKConfig();
	if (c->sfx_fire != -1)
		SoundEffect(c->sfx_fire, &lara_item->pos, SFX_DEFAULT);
}

static void stop_sound_hk() {
	const NG_FLEP_HK_CONFIG *c = NGFlepHKConfig();
	if (c->sfx_fire != -1)
		StopSoundEffect(c->sfx_fire);
	if (c->sfx_stop != -1)
		SoundEffect(c->sfx_stop, &lara_item->pos, SFX_DEFAULT);
}

void NGFlepHKPlaySound() {
	play_sound_hk();
}

static void FireHK(int32_t running) {
	const NG_FLEP_HK_CONFIG *c = NGFlepHKConfig();
	int16_t angles[2];

	if (lara.crossbow_type_carried & c->ammo1)
		HKTimer = 12;
	else if (lara.crossbow_type_carried & c->ammo2) {
		HKShotsFired++;

		if (HKShotsFired == 5) {
			HKShotsFired = 0;
			HKTimer = 12;
		}
	}

	angles[0] = lara.left_arm.y_rot + lara_item->pos.y_rot;
	angles[1] = lara.left_arm.x_rot;

	// `!pPatchMap[169] && ...` in the source: patch 169 is off in Cleopatra,
	// the one game with this gun (byte 0x8130A9 of its image).
	if (!lara.left_arm.lock) {
		angles[0] += lara.torso_y_rot;
		angles[1] += lara.torso_x_rot;
	}

	if (running) {
		weapons[WEAPON_CROSSBOW].shot_accuracy = 2184;
		weapons[WEAPON_CROSSBOW].damage = 1;
	} else {
		weapons[WEAPON_CROSSBOW].shot_accuracy = 728;
		weapons[WEAPON_CROSSBOW].damage = 3;
	}

	const int32_t fired = FireWeapon(WEAPON_CROSSBOW, lara.target, lara_item, angles);
	if (fired) {
		SmokeCountL = 12;
		SmokeWeapon = WEAPON_CROSSBOW;
		TriggerGunShell(1, GUNSHELL, WEAPON_CROSSBOW);
		lara.right_arm.flash_gun = weapons[WEAPON_CROSSBOW].flash_time;
		savegame.Game.AmmoUsed++;
	}

	if (T4P_GETENV("T4P_DEBUG_FLEP_HK")) {
		fprintf(stderr, "FLEP_HK: gc=%u FireHK(%s) carried=%#x mode=%s fired=%d timer=%d burst=%d ammo=%d/%d/%d speed=%d\n",
		        (uint32_t)GlobalCounter, running ? "hip" : "aimed", (uint32_t)lara.crossbow_type_carried,
		        (lara.crossbow_type_carried & c->ammo1) ? "sniper" : (lara.crossbow_type_carried & c->ammo2) ? "burst" : "rapid",
		        fired, (int32_t)HKTimer, (int32_t)HKShotsFired,
		        (int32_t)lara.num_crossbow_ammo1, (int32_t)lara.num_crossbow_ammo2, (int32_t)lara.num_crossbow_ammo3, (int32_t)lara_item->speed);
	}
}

static void reset_hk(int32_t state) {
	if (!state || state == 6) {
		HKTimer = 0;
		HKShotsFired = 0;
	} else if (HKTimer) {
		m16_firing = 0;
		HKTimer--;
	}
}

// Replaces AnimateShotgun's three `lara.water_status != LW_UNDERWATER` tests:
// with the HK in hand a moving Lara counts like an underwater one, which sends
// the weapon item to its states 6..8 - there the hip-fire animations.
static bool get_shotgun_change() {
	return lara.water_status != LW_UNDERWATER && (lara.gun_type != WEAPON_CROSSBOW || !lara_item->speed);
}

static void handle_hk_fire(ITEM_INFO* item) {
	const NG_FLEP_HK_CONFIG *c = NGFlepHKConfig();
	if (!(lara.crossbow_type_carried & (c->ammo1 | c->ammo2)) || !HKTimer) {
		FireHK(0);
		m16_firing = 1;
		item->goal_anim_state = 2;
		play_sound_hk();
	} else
		item->goal_anim_state = 0;
}

// The weapon item's state 8, which stock AnimateShotgun leaves to the
// animation alone.
static void animate_hk(ITEM_INFO* item) {
	const NG_FLEP_HK_CONFIG *c = NGFlepHKConfig();

	if (item->frame_number == anims[item->anim_number].frame_base) {
		item->goal_anim_state = 7;

		if ((lara.water_status == LW_UNDERWATER ||
		        (lara.gun_type == WEAPON_CROSSBOW && (lara_item->speed || (c->still_hips_fire && input & IN_ACTION)))) && !harpoon_fired) {
			if (input & IN_ACTION) {
				if (NGWeaponShotHeldBack()) {   // log 1223
					if (!lara.target || lara.left_arm.lock)
						item->goal_anim_state = 6;
				} else if (!lara.target || lara.left_arm.lock) {
					if (!(lara.crossbow_type_carried & (c->ammo1 | c->ammo2)) || !HKTimer) {
						FireHK(1);
						m16_firing = 1;
						item->goal_anim_state = 8;
						play_sound_hk();
					} else
						item->goal_anim_state = 6;
				}
			} else if (lara.left_arm.lock)
				item->goal_anim_state = 6;
		}

		if (item->goal_anim_state != 8 && m16_firing) {
			stop_sound_hk();
			m16_firing = 0;
		}
	} else if (m16_firing)
		play_sound_hk();
}

// ---------------------------------------------------------------------------
// CUST_HARPOON (log 781): Tomb Raider 3's harpoon gun on the crossbow.
//
// FireHarpoon is DLL 0x1001b7f9: the bolt leaves Lara's hand at (0, 256, 80),
// aimed at the target's point when there is a target and along Lara's own
// pitch and heading plus her torso's otherwise; speed 256 * cos(pitch), or
// the record's; fall speed = the record's gravity (24 by default) - a
// constant that TRNG's bolt control adds to the height every frame. It does
// not go through tomb4's FireCrossbow, so there is no crossbow sound (only
// TRNG sound-table entry 20 under water, default 68) and no ammunition record.
static void FireHarpoon() {
	ITEM_INFO* item;
	GAME_VECTOR target;
	PHD_VECTOR pos;
	const NG_HARPOON* harpoon = NGHarpoon();
	int16_t* ammo;
	int32_t dx, dy, dz;
	int16_t item_number;

	ammo = get_current_ammo_pointer(WEAPON_CROSSBOW);

	if (!*ammo)
		return;

	item_number = CreateItem();

	if (item_number == NO_ITEM)
		return;

	item = &items[item_number];
	item->shade = -0x3DF0;
	item->object_number = CROSSBOW_BOLT;
	item->room_number = lara_item->room_number;
	pos.x = 0;
	pos.y = 256;
	pos.z = 80;
	GetLaraJointPos(&pos, LMX_HAND_R);
	item->pos.x_pos = pos.x;
	item->pos.y_pos = pos.y;
	item->pos.z_pos = pos.z;
	InitialiseItem(item_number);

	if (lara.water_status == LW_UNDERWATER)
		SoundEffect(68, &lara_item->pos, 2);

	if (lara.crossbow_type_carried & W_AMMO1)
		item->item_flags[0] = 1;
	else if (lara.crossbow_type_carried & W_AMMO2)
		item->item_flags[0] = 2;
	else
		item->item_flags[0] = 3;

	if (lara.target) {
		find_target_point(lara.target, &target);
		dx = target.x - item->pos.x_pos;
		dz = target.z - item->pos.z_pos;
		item->pos.y_rot = (int16_t)phd_atan(dz, dx);
		dy = target.y - item->pos.y_pos;
		item->pos.x_rot = (int16_t) - phd_atan(phd_sqrt(SQUARE(dz) + SQUARE(dx)), dy);
	} else {
		item->pos.x_rot = lara_item->pos.x_rot + lara.torso_x_rot;
		item->pos.y_rot = lara_item->pos.y_rot + lara.torso_y_rot;
	}

	item->pos.z_rot = 0;
	item->fallspeed = harpoon->gravity;
	item->speed = harpoon->speed != -1 ? harpoon->speed : (int16_t)((phd_cos(item->pos.x_rot) << 8) >> W2V_SHIFT);
	item->hit_points = 256;
	AddActiveItem(item_number);

	if (*ammo != -1)
		--*ammo;

	savegame.Game.AmmoUsed++;

	if (T4P_GETENV("T4P_DEBUG_HARPOON")) {
		fprintf(stderr, "T4P_DEBUG_HARPOON: gc=%u fired item %d at (%d,%d,%d) room %d: speed %d fall speed %d pitch %d heading %d, "
		        "bolt type %d, water %d, target %s, %d left\n", (uint32_t)GlobalCounter, (int32_t)item_number, item->pos.x_pos,
		        item->pos.y_pos, item->pos.z_pos, (int32_t)item->room_number, (int32_t)item->speed, (int32_t)item->fallspeed,
		        (int32_t)item->pos.x_rot, (int32_t)item->pos.y_rot, (int32_t)item->item_flags[0], (int32_t)lara.water_status,
		        lara.target ? "yes" : "no", (int32_t)*ammo);
	}
}

// DLL 0x1001ba19, called in place of AnimateShotgun while the harpoon is in
// Lara's hands: TR3's AnimateShotgun. tomb4's routine has the two aiming
// states (0 dry, 6 under water) and the dry firing state 2; this one has the
// under-water firing state 8 as well, fires through FireHarpoon, and asks for
// the reload animation (state 5) after every FOURTH shot - when the
// ammunition count has become a multiple of four.
//
// Kept from TR3 and never true here: `running` (TR3's M16, weapon type 5,
// fires while Lara moves). The smoke block reads SmokeCountR where tomb4
// reads SmokeWeapon and takes Lara's joint 1 where tomb4 takes her right
// hand; it only runs while smoke of ANOTHER weapon is still counting down
// (the harpoon makes none) and is followed as written.
void AnimateHarpoon(int32_t weapon_type) {
	ITEM_INFO* item;
	PHD_VECTOR pos;
	int16_t* ammo;
	int32_t running;

	ammo = get_current_ammo_pointer(WEAPON_CROSSBOW);

	if (SmokeCountL) {
		pos.x = 0;
		pos.y = 0;
		pos.z = 0;

		if (SmokeCountR == 6) {
			pos.y = 84;
			pos.z = 72;
		} else if (SmokeCountR == 7) {
			pos.y = 180;
			pos.z = 80;
		} else if (SmokeCountR == 4) {
			pos.x = -16;
			pos.y = 228;
			pos.z = 32;
		} else if (SmokeCountR == 5) {
			pos.y = 228;
			pos.z = 96;
		}

		GetLaraJointPos(&pos, 1);
		TriggerGunSmoke(pos.x, pos.y, pos.z, 0, 0, 0, 0, SmokeCountR, SmokeCountL);
	}

	item = &items[lara.weapon_item];
	running = weapon_type == WEAPON_GRENADE && lara_item->speed;
	const bool wet = lara.water_status == LW_UNDERWATER || running;
	const int16_t state_before = item->current_anim_state;

	switch (item->current_anim_state) {
		case 0:
			m16_firing = 0;

			if (harpoon_fired) {
				item->goal_anim_state = 5;
				harpoon_fired = 0;
			} else if (wet)
				item->goal_anim_state = 6;
			else if (input & IN_ACTION && !lara.target || lara.left_arm.lock)
				item->goal_anim_state = 2;
			else
				item->goal_anim_state = 4;

			break;

		case 6:
			m16_firing = 0;

			if (harpoon_fired) {
				item->goal_anim_state = 5;
				harpoon_fired = 0;
			} else if (!wet)
				item->goal_anim_state = 0;
			else if (input & IN_ACTION && !lara.target || lara.left_arm.lock)
				item->goal_anim_state = 8;
			else
				item->goal_anim_state = 7;

			break;

		case 2:

			if (item->frame_number == anims[item->anim_number].frame_base) {
				item->goal_anim_state = 4;

				if (!wet && !harpoon_fired) {
					if (input & IN_ACTION) {
						if (NGWeaponShotHeldBack()) {
							// An empty harpoon she keeps (log 1223; the auto-shot flag never
							// holds the harpoon back - NGWeaponBlocksAutoShot): back to aiming.
							if (!lara.target || lara.left_arm.lock)
								item->goal_anim_state = 0;
						} else if (!lara.target || lara.left_arm.lock) {
							if (weapon_type == WEAPON_CROSSBOW) {
								FireHarpoon();

								if (!(*ammo & 3))
									harpoon_fired = 1;
							}

							item->goal_anim_state = 2;
						}
					} else if (lara.left_arm.lock)
						item->goal_anim_state = 0;
				}

				if (item->goal_anim_state != 2 && m16_firing) {
					SoundEffect(SFX_EXPLOSION1, &lara_item->pos, 0x5000000 | SFX_SETPITCH);
					m16_firing = 0;
				}
			} else if (m16_firing) {
				SoundEffect(SFX_EXPLOSION1, &lara_item->pos, 0x5000000 | SFX_SETPITCH);
				SoundEffect(SFX_MP5_FIRE, &lara_item->pos, SFX_DEFAULT);
			} else if (weapon_type == WEAPON_SHOTGUN && !(input & IN_ACTION) && !lara.left_arm.lock)
				item->goal_anim_state = 4;

			if (item->frame_number - anims[item->anim_number].frame_base == 12 && weapon_type == WEAPON_SHOTGUN)
				TriggerGunShell(1, SHOTGUNSHELL, 4);

			break;

		case 8:

			if (item->frame_number == anims[item->anim_number].frame_base) {
				item->goal_anim_state = 7;

				if (wet && !harpoon_fired) {
					if (input & IN_ACTION) {
						if (NGWeaponShotHeldBack()) {   // log 1223, as state 2
							if (!lara.target || lara.left_arm.lock)
								item->goal_anim_state = 6;
						} else if (!lara.target || lara.left_arm.lock) {
							if (weapon_type == WEAPON_CROSSBOW) {
								FireHarpoon();

								if (!(*ammo & 3))
									harpoon_fired = 1;
							}

							item->goal_anim_state = 8;
						}
					} else if (lara.left_arm.lock)
						item->goal_anim_state = 6;
				}
			}

			if (weapon_type == WEAPON_GRENADE && item->goal_anim_state == 8) {
				SoundEffect(SFX_EXPLOSION1, &lara_item->pos, 0x4000000 | SFX_SETPITCH);
				SoundEffect(SFX_MP5_FIRE, &lara_item->pos, SFX_DEFAULT);
			}

			break;
	}

	if (T4P_GETENV("T4P_DEBUG_HARPOON")) {
		static int16_t last_state = -1, last_goal = -1;
		if (state_before != last_state || item->goal_anim_state != last_goal) {
			fprintf(stderr, "T4P_DEBUG_HARPOON: gc=%u weapon state %d goal %d (anim %d frame %d), water %d, lock %d\n",
			        (uint32_t)GlobalCounter, (int32_t)state_before, (int32_t)item->goal_anim_state, (int32_t)item->anim_number,
			        (int32_t)(item->frame_number - anims[item->anim_number].frame_base), (int32_t)lara.water_status,
			        (int32_t)lara.left_arm.lock);
			last_state = state_before;
			last_goal = item->goal_anim_state;
		}
	}

	AnimateItem(item);
	lara.right_arm.frame_base = anims[item->anim_number].frame_ptr;
	lara.right_arm.frame_number = item->frame_number - anims[item->anim_number].frame_base;
	lara.right_arm.anim_number = item->anim_number;
	lara.left_arm.frame_base = lara.right_arm.frame_base;
	lara.left_arm.frame_number = lara.right_arm.frame_number;
	lara.left_arm.anim_number = lara.right_arm.anim_number;
}

void AnimateShotgun(int32_t weapon_type) {
	ITEM_INFO* item;
	// The exe leaves `pos` unset for the smoke of any other weapon.
	PHD_VECTOR pos = { 0, 228, 32 };
	const bool hk = NGFlepExePatches()->hk_gun;

	item = &items[lara.weapon_item];

	if (SmokeCountL) {
		if (hk && SmokeWeapon == WEAPON_CROSSBOW) {   // stub 0x84C90D
			pos.x = 0;
			pos.y = 228;
			pos.z = 96;
		} else if (SmokeWeapon == WEAPON_GRENADE) {
			pos.x = 0;
			pos.y = 180;
			pos.z = 80;
		} else if (SmokeWeapon == WEAPON_SHOTGUN) {
			pos.x = -16;
			pos.y = 228;
			pos.z = 32;
		}

		GetLaraJointPos(&pos, LMX_HAND_R);

		if (lara_item->mesh_bits)
			TriggerGunSmoke(pos.x, pos.y, pos.z, 0, 0, 0, 0, SmokeWeapon, SmokeCountL);
	}

	// Stub 0x84C8E0, in front of the state switch: reset_hk, and state 8 goes
	// to animate_hk. `dry` stands for the three water tests the patch
	// replaced by get_shotgun_change.
	if (hk) {
		reset_hk(item->current_anim_state);

		if (T4P_GETENV("T4P_DEBUG_FLEP_HK")) {
			static int16_t last_state = -1;
			if (item->current_anim_state != last_state) {
				fprintf(stderr, "FLEP_HK: gc=%u weapon item state %d -> %d (anim %d, Lara speed %d, water %d)\n",
				        (uint32_t)GlobalCounter, (int32_t)last_state, (int32_t)item->current_anim_state,
				        (int32_t)item->anim_number, (int32_t)lara_item->speed, (int32_t)lara.water_status);
				last_state = item->current_anim_state;
			}
		}
	}
	const bool dry = hk ? get_shotgun_change() : lara.water_status != LW_UNDERWATER;

	switch (item->current_anim_state) {
		case 8:
			if (hk)
				animate_hk(item);
			break;

		case 0:
			m16_firing = 0;

			if (harpoon_fired) {
				item->goal_anim_state = 5;
				harpoon_fired = 0;
			}

			else if (!dry)
				item->goal_anim_state = 6;
			else if (input & IN_ACTION && !lara.target || lara.left_arm.lock)
				item->goal_anim_state = 2;
			else
				item->goal_anim_state = 4;

			break;

		case 2:

			if (item->frame_number == anims[item->anim_number].frame_base) {
				item->goal_anim_state = 4;

				if (dry && !harpoon_fired) {
					if (input & IN_ACTION) {
						if (NGWeaponShotHeldBack()) {
							// A shot held back (CUST_WEAPON, log 1223): what a lock without
							// the key does - back to aiming.
							if (!lara.target || lara.left_arm.lock)
								item->goal_anim_state = 0;
						} else if (!lara.target || lara.left_arm.lock) {
							if (weapon_type == WEAPON_GRENADE) {
								// FLEP hooks this exact call (exe 0x42aed3):
								// with a crossbow-grenade table authored, the
								// grenade gun fires per-ammo projectiles
								// (ABC's coal bolts / fire grenades) instead
								// of a plain grenade.
								if (NGFlepCrossbowGrenadeActive())
									NGFlepFireCrossbowGrenade();
								else
									FireGrenade();
							} else if (weapon_type == WEAPON_CROSSBOW) {
								if (hk)
									handle_hk_fire(item);   // 0x42AEE5: sets the goal itself
								else
									FireCrossbow(0);
							} else
								FireShotgun();

							if (!(hk && weapon_type == WEAPON_CROSSBOW))
								item->goal_anim_state = 2;
						}
					} else if (lara.left_arm.lock)
						item->goal_anim_state = 0;
				}

				if (item->goal_anim_state != 2) {
					if (m16_firing) {
						if (hk)
							stop_sound_hk();   // 0x42AF2F
						else
							SoundEffect(SFX_EXPLOSION1, &lara_item->pos, 0x5000000 | SFX_SETPITCH);
						m16_firing = 0;
					}
				}
			} else if (m16_firing) {
				if (hk)
					play_sound_hk();   // 0x42AF47
				else {
					SoundEffect(SFX_EXPLOSION1, &lara_item->pos, 0x5000000 | SFX_SETPITCH);
					SoundEffect(SFX_MP5_FIRE, &lara_item->pos, SFX_DEFAULT);
				}
			} else if (weapon_type == 4 && !(input & IN_ACTION) && !lara.left_arm.lock)
				item->goal_anim_state = 4;
			if (item->frame_number - anims[item->anim_number].frame_base == 12) {
				// TRNG's numeric patch 0xF6 (0x42AFB0): the AMMO_ flags of the loaded
				// ammunition decide about the shell - log 1056.
				if (!NGAmmoEjectShell(weapon_type) && weapon_type == WEAPON_SHOTGUN)
					TriggerGunShell(1, SHOTGUNSHELL, 4);
			}

			break;

		case 6:
			m16_firing = 0;

			if (harpoon_fired) {
				item->goal_anim_state = 5;
				harpoon_fired = 0;
			} else if (dry)
				item->goal_anim_state = 0;
			else if (input & IN_ACTION && !lara.target || lara.left_arm.lock)
				item->goal_anim_state = 8;
			else
				item->goal_anim_state = 7;

			break;
	}

	AnimateItem(item);
	lara.right_arm.frame_base = anims[item->anim_number].frame_ptr;
	lara.right_arm.frame_number = item->frame_number - anims[item->anim_number].frame_base;
	lara.right_arm.anim_number = item->anim_number;
	lara.left_arm.frame_base = lara.right_arm.frame_base;
	lara.left_arm.frame_number = lara.right_arm.frame_number;
	lara.left_arm.anim_number = lara.right_arm.anim_number;
}

void RifleHandler(int32_t weapon_type) {
	WEAPON_INFO* winfo;
	PHD_VECTOR pos;
	int32_t r, g, b;

	winfo = &weapons[weapon_type];

	// Plugin_ObjectHelper patches these two lines (exe 0x42b866 / 0x428bd6)
	// and hands them to Plugin_TokyoSU, whose target-lock option replaces them.
	if (!NGTokyoSUWeaponTargeting(winfo)) {
		LaraGetNewTarget(winfo);

		if (input & IN_ACTION)
			LaraTargetInfo(winfo);
	}

	AimWeapon(winfo, &lara.left_arm);

	if (lara.left_arm.lock) {
		lara.torso_x_rot = lara.left_arm.x_rot;
		lara.torso_y_rot = lara.left_arm.y_rot;

		if (camera.old_type != LOOK_CAMERA && !BinocularRange) {
			lara.head_y_rot = 0;
			lara.head_x_rot = 0;
		}
	}

	if (weapon_type == WEAPON_REVOLVER)
		AnimatePistols(weapon_type);
	else if (NGHarpoonInHand())   // exe 0x428C51 -> DLL stub 0x100dc427
		AnimateHarpoon(weapon_type);
	else
		AnimateShotgun(weapon_type);

	if (lara.right_arm.flash_gun) {
		if (weapon_type == WEAPON_SHOTGUN || (weapon_type == WEAPON_CROSSBOW && NGFlepExePatches()->hk_gun)) {   // the HK lights like the shotgun (0x428C6A)
			// 128 taken off x and z (0x428DAB / 0x428DFB), so that the light lies round
			// the muzzle and not always on one side of it - log 1056.
			b = GetRandomControl() & 0x3F;
			g = (GetRandomControl() & 0x1F) + 128;
			r = (GetRandomControl() & 0x3F) + 192;
			pos.z = (GetRandomControl() & 0xFF) + (phd_cos(lara_item->pos.y_rot) >> 4) + lara_item->pos.z_pos - 128;
			pos.y = ((GetRandomControl() & 0x7F) - 575) + lara_item->pos.y_pos;
			pos.x = (GetRandomControl() & 0xFF) + (phd_sin(lara_item->pos.y_rot) >> 4) + lara_item->pos.x_pos - 128;

			TriggerDynamic(pos.x, pos.y, pos.z, NGFlepExePatches()->shotgun_flash_light, r, g, b);   // 12, a Customizer constant (log 745)

			for (int32_t i = 0; i < t4p_mirror_count; i++) {
				if (lara_item->room_number == t4p_mirror_info[i].mirror_room) {
					PHD_VECTOR mirrored_pos = T4PMirrorVectorOnPlane(&t4p_mirror_info[i], pos);

					TriggerDynamic(mirrored_pos.x, mirrored_pos.y, mirrored_pos.z, NGFlepExePatches()->shotgun_flash_light, r, g, b);
				}
			}
		} else if (weapon_type == WEAPON_REVOLVER) {
			pos.x = (GetRandomControl() & 0xFF) - 128;
			pos.y = (GetRandomControl() & 0x7F) - 63;
			pos.z = (GetRandomControl() & 0xFF) - 128;
			GetLaraJointPos(&pos, LMX_HAND_R);
			b = GetRandomControl() & 0x3F;
			g = (GetRandomControl() & 0x1F) + 128;
			r = (GetRandomControl() & 0x3F) + 192;

			TriggerDynamic(pos.x, pos.y, pos.z, NGFlepExePatches()->revolver_flash_light, r, g, b);   // 12, a Customizer constant (log 745)

			for (int32_t i = 0; i < t4p_mirror_count; i++) {
				if (lara_item->room_number == t4p_mirror_info[i].mirror_room) {
					PHD_VECTOR mirrored_pos = T4PMirrorVectorOnPlane(&t4p_mirror_info[i], pos);

					TriggerDynamic(mirrored_pos.x, mirrored_pos.y, mirrored_pos.z, NGFlepExePatches()->revolver_flash_light, r, g, b);
				}
			}
		}
	}
}

void CrossbowHitSwitchType78(ITEM_INFO* item, ITEM_INFO* target, int32_t MustHitLastNode) {
	SPHERE* ptr1;
	int32_t dx, dy, dz, num1, cs, cd, speed;
	int16_t TriggerItems[8];
	int16_t NumTrigs, room_number;

	if (target->flags & IFL_SWITCH_ONESHOT && target->object_number != SKELETON)
		return;

	if (!MustHitLastNode) {
		num1 = objects[target->object_number].nmeshes;
		cs = num1 - 1;
	} else {
		num1 = GetSpheres(target, Slist, 1);
		cs = -1;
		cd = 0x7FFFFFFF;

		if (target->object_number == SKELETON) {
			for (int32_t i = 0; i < 8; i++) {
				speed = item->speed * phd_cos(item->pos.x_rot) >> W2V_SHIFT;
				item->pos.x_pos += speed * phd_sin(item->pos.y_rot) >> 17;
				item->pos.y_pos += item->speed * phd_sin(-item->pos.x_rot) >> 17;
				item->pos.z_pos += speed * phd_cos(item->pos.y_rot) >> 17;
				ptr1 = Slist;

				for (int32_t j = 0; j < num1; j++) {
					dx = ptr1->x - item->pos.x_pos;
					dy = ptr1->y - item->pos.y_pos;
					dz = ptr1->z - item->pos.z_pos;
					dy = SQUARE(dx) + SQUARE(dy) + SQUARE(dz);

					if (dy < SQUARE(ptr1->r)) {
						cs = j;
						break;
					}

					ptr1++;
				}

				if (cs != -1)
					break;
			}
		} else {
			ptr1 = Slist;

			for (int32_t i = 0; i < num1; i++) {
				dx = ptr1->x - item->pos.x_pos;
				dy = ptr1->y - item->pos.y_pos;
				dz = ptr1->z - item->pos.z_pos;
				dy = SQUARE(dx) + SQUARE(dy) + SQUARE(dz) - SQUARE(ptr1->r);

				if (dy < cd) {
					cd = dy;
					cs = i;
				}

				ptr1++;
			}
		}
	}

	if (target->object_number == SKELETON) {
		if (cs != -1 && objects[target->object_number].explodable_meshbits & 1 << cs) {
			ExplodeItemNode(target, cs, 0, 0x40);
			target->mesh_bits &= ~(1 << cs);
		}
	} else {
		if (cs == num1 - 1) {
			if (target->flags & IFL_CODEBITS && (target->flags & IFL_CODEBITS) != IFL_CODEBITS) {
				room_number = target->room_number;
				GetHeight(GetFloor(target->pos.x_pos, target->pos.y_pos - CLICK_SIZE, target->pos.z_pos, &room_number),
				          target->pos.x_pos, target->pos.y_pos - CLICK_SIZE, target->pos.z_pos);
				TestTriggers(trigger_index, true, target->flags & IFL_CODEBITS);
			} else {
				NumTrigs = (int16_t)GetSwitchTrigger(target, TriggerItems, 1);

				// the last one first, as the exe (log 1056)
				for (int32_t i = NumTrigs - 1; i >= 0; i--) {
					AddActiveItem(TriggerItems[i]);
					items[TriggerItems[i]].status = ITEM_ACTIVE;
					items[TriggerItems[i]].flags |= IFL_CODEBITS;
				}
			}

			if (target->object_number == SWITCH_TYPE7)
				ExplodeItemNode(target, objects[SWITCH_TYPE7].nmeshes - 1, 0, 0x40);

			AddActiveItem(int16_t(target - items));
			target->flags |= IFL_CODEBITS | IFL_SWITCH_ONESHOT;
			target->status = ITEM_ACTIVE;
		}
	}
}

void TriggerUnderwaterExplosion(ITEM_INFO* item, int32_t vehicle) {
	int32_t x, y, z, wh;

	if (vehicle) {
		x = (GetRandomControl() & 0x1FF) + item->pos.x_pos - CLICK_SIZE;
		z = (GetRandomControl() & 0x1FF) + item->pos.z_pos - CLICK_SIZE;
		TriggerExplosionBubble(x, item->pos.y_pos, z, item->room_number);
		TriggerExplosionSparks(x, item->pos.y_pos, z, 2, -1, 1, item->room_number);
		wh = GetWaterHeight(x, item->pos.y_pos, z, item->room_number);

		if (wh != NO_HEIGHT)
			TriggerSmallSplash(x, wh, z, 8);
	} else {
		TriggerExplosionBubble(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number);
		TriggerExplosionSparks(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, 2, -2, 1, item->room_number);

		for (int32_t i = 0; i < 3; i++)
			TriggerExplosionSparks(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, 2, -1, 1, item->room_number);

		wh = GetWaterHeight(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number);

		if (wh != NO_HEIGHT) {
			y = item->pos.y_pos - wh;

			if (y < (BLOCK_SIZE * 2)) {
				splash_setup.x = item->pos.x_pos;
				splash_setup.y = wh;
				splash_setup.z = item->pos.z_pos;
				wh = (BLOCK_SIZE * 2) - y;
				splash_setup.InnerRadVel = 160;
				splash_setup.MiddleSize = 224;
				splash_setup.OuterRad = 272;
				splash_setup.InnerRad = int16_t((wh >> 6) + 16);
				splash_setup.InnerSize = int16_t((wh >> 6) + 12);
				splash_setup.InnerYVel = int16_t((-HALF_BLOCK_SIZE - wh) << 3);
				splash_setup.pad1 = int16_t((wh >> 6) + 24);
				splash_setup.MiddleRad = int16_t((wh >> 6) + 24);
				splash_setup.MiddleRadVel = int16_t((-(HALF_BLOCK_SIZE + CLICK_SIZE) - wh) << 2);
				splash_setup.MiddleYVel = int16_t((wh >> 6) + 32);
				splash_setup.pad2 = int16_t((wh >> 6) + 32);
				SetupSplash(&splash_setup);
			}
		}
	}
}

void draw_shotgun(int32_t weapon_type) {
	ITEM_INFO* item;

	if (lara.weapon_item == NO_ITEM) {
		lara.weapon_item = CreateItem();
		item = &items[lara.weapon_item];
		item->object_number = (int16_t)WeaponObject(weapon_type);

		if (weapon_type == WEAPON_GRENADE)
			item->anim_number = objects[GRENADE_GUN_ANIM].anim_index;
		else
			item->anim_number = objects[item->object_number].anim_index + 1;

		item->frame_number = anims[item->anim_number].frame_base;
		item->status = ITEM_ACTIVE;
		item->current_anim_state = 1;
		item->goal_anim_state = 1;
		item->room_number = 255;
		lara.left_arm.frame_base = objects[item->object_number].frame_base;
		lara.right_arm.frame_base = objects[item->object_number].frame_base;
	} else
		item = &items[lara.weapon_item];

	AnimateItem(item);

	if (!item->current_anim_state || item->current_anim_state == 6)
		ready_shotgun(weapon_type);
	else if (item->frame_number - anims[item->anim_number].frame_base == weapons[weapon_type].draw_frame)
		draw_shotgun_meshes(weapon_type);
	else if (lara.water_status == LW_UNDERWATER)
		item->goal_anim_state = 6;

	lara.left_arm.frame_base = anims[item->anim_number].frame_ptr;
	lara.right_arm.frame_base = anims[item->anim_number].frame_ptr;
	lara.left_arm.frame_number = item->frame_number - anims[item->anim_number].frame_base;
	lara.right_arm.frame_number = item->frame_number - anims[item->anim_number].frame_base;
	lara.left_arm.anim_number = item->anim_number;
	lara.right_arm.anim_number = item->anim_number;
}

void undraw_shotgun(int32_t weapon_type) {
	ITEM_INFO* item;

	item = &items[lara.weapon_item];

	if (lara.water_status == LW_SURFACE)
		item->goal_anim_state = 9;
	else
		item->goal_anim_state = 3;

	AnimateItem(item);

	if (item->status == ITEM_DEACTIVATED) {
		lara.gun_status = LG_NO_ARMS;
		lara.target = 0;
		lara.right_arm.lock = 0;
		lara.left_arm.lock = 0;
		KillItem(lara.weapon_item);
		lara.weapon_item = NO_ITEM;
		lara.right_arm.frame_number = 0;
		lara.left_arm.frame_number = 0;
	} else if (item->current_anim_state == 3 &&
	           // frame 21 for every gun, as the exe (0x42ACF3); upstream put the grenade gun away at 16 (log 1041).
	           // TRNG's patch 0x7D (0x42ACDB): CUST_WEAPON's FrameToLetWeapon instead (log 1223).
	           anims[item->anim_number].frame_base == item->frame_number - NGHeavyWeaponLetFrame(weapon_type)) {
		if (T4P_GETENV("T4P_DEBUG_CUST_WEAPON"))
			fprintf(stderr, "CUST_WEAPON: gc=%u gun %d stowed at frame %d of its undraw\n", (uint32_t)GlobalCounter, weapon_type,
			        item->frame_number - anims[item->anim_number].frame_base);
		undraw_shotgun_meshes(weapon_type);
	}

	lara.right_arm.frame_base = anims[item->anim_number].frame_ptr;
	lara.left_arm.frame_base = lara.right_arm.frame_base;
	lara.right_arm.frame_number = item->frame_number - anims[item->anim_number].frame_base;
	lara.left_arm.frame_number = lara.right_arm.frame_number;
	lara.right_arm.anim_number = item->anim_number;
	lara.left_arm.anim_number = lara.right_arm.anim_number;
}

// Force an in-progress two-handed-weapon undraw to finish immediately, instead
// of leaving it running in the background for however many more frames
// items[lara.weapon_item]'s own animation needs. The one caller this exists
// for: a script forcing Lara's body into a new, scripted animation (flip
// 77/80, NGLE "Force Lara Animation") while LG_UNDRAW_GUNS is still in
// flight. Without this, undraw_shotgun()'s mesh restore - which fires once,
// whenever items[lara.weapon_item]'s own animation happens to cross a
// specific frame, entirely independent of the script's own timeline - can
// land AFTER the script's own hand-mesh setup for the new scene and silently
// wipe it out a few frames later.
//
// ABC's L6 "gun to Santa's head" cutscene hits exactly this if Lara is still
// holstering Lucille (killed him with it in hand, not already unarmed) when
// the cutscene locks her animation: the level's own pistol-attach
// animcommand fires correctly, then the still-running undraw clobbers it
// back to an empty hand for the rest of the scene. Confirmed against two
// real Windows-engine walkthroughs (both show the pistol correctly in this
// exact situation), so this is a port bug, not a faithful timing quirk -
// see engineering log 381.
//
// The fix: a newer, authoritative animation event should not be at the mercy
// of an older one that has not finished - so finish the older one on the
// same frame the newer one begins, by doing exactly what undraw_shotgun()'s
// own ITEM_DEACTIVATED branch does, just without waiting for
// items[lara.weapon_item] to get there on its own schedule. Pistols/uzi/
// revolver undraw through their own self-contained frame countdown
// (lara2gun.cpp), not items[lara.weapon_item], so nothing here applies to
// them - they were never observed to race this way, and this is scoped to
// leave them untouched.
void NGFinishInterruptedTwoHandedWeaponUndraw() {
	if (lara.gun_status != LG_UNDRAW_GUNS || lara.weapon_item == NO_ITEM) {
		return;
	}

	switch (lara.gun_type) {
		case WEAPON_SHOTGUN:
		case WEAPON_GRENADE:
		case WEAPON_CROSSBOW:
			break;
		default:
			return;
	}

	if (T4P_GETENV("T4P_DEBUG_UNDRAW_STUCK")) {
		fprintf(stderr, "UNDRAW_STUCK: gc=%u finishing interrupted undraw early (gun_type=%d weapon_item=%d) before a forced Lara animation begins\n",
		        (uint32_t)GlobalCounter, lara.gun_type, lara.weapon_item);
		fflush(stderr);
	}

	undraw_shotgun_meshes(lara.gun_type);

	lara.gun_status = LG_NO_ARMS;
	lara.target = 0;
	lara.right_arm.lock = 0;
	lara.left_arm.lock = 0;
	KillItem(lara.weapon_item);
	lara.weapon_item = NO_ITEM;
	lara.right_arm.frame_number = 0;
	lara.left_arm.frame_number = 0;
}

void ControlCrossbow(int16_t item_number) {
	ITEM_INFO** itemlist;
	MESH_INFO** meshlist;
	ITEM_INFO* item;
	ITEM_INFO* target;
	MESH_INFO* mesh;
	FLOOR_INFO* floor;
	ROOM_INFO* r;
	PHD_VECTOR oldPos;
	int32_t abovewater, exploded, collided, rad, j;
	int16_t room_number;

	abovewater = 0;
	exploded = 0;
	collided = 0;
	item = &items[item_number];

	oldPos.x = item->pos.x_pos;
	oldPos.y = item->pos.y_pos;
	oldPos.z = item->pos.z_pos;

	// CUST_HARPOON (log 781). TRNG's own bolt control (0x1001b0ba) asks
	// "harpoon in hand" once at its top and then differs from tomb4's in four
	// places: the bolt sinks by its fall speed every frame (half of it in
	// water) - a constant drift, nothing accelerates it; water neither slows
	// it down for good nor makes bubbles; its step in water is three quarters
	// of its speed; and it makes no splash going in.
	const bool harpoon = NGHarpoonInHand();
	const bool in_water = (room[item->room_number].flags & ROOM_UNDERWATER) != 0;
	int32_t step = item->speed;

	if (harpoon) {
		// `shr` on the sign-extended fall speed, as the DLL has it.
		item->pos.y_pos += in_water ? (int32_t)((uint32_t)(int32_t)item->fallspeed >> 1) : item->fallspeed;
	}

	if (in_water && !harpoon) {
		if (item->speed > QUARTER_CLICK_SIZE)
			item->speed -= item->speed >> 4;

		if (GlobalCounter & 1)
			CreateBubble(&item->pos, item->room_number, 4, 7);

		step = item->speed;
	} else
		abovewater = 1;

	if (in_water && harpoon) {
		step = (int32_t)((uint32_t)step >> 1);
		step += (int32_t)((uint32_t)step >> 1);
	}

	item->pos.x_pos += (((step * phd_cos(item->pos.x_rot)) >> W2V_SHIFT) * phd_sin(item->pos.y_rot)) >> W2V_SHIFT;
	item->pos.y_pos += (step * phd_sin(-item->pos.x_rot)) >> W2V_SHIFT;
	item->pos.z_pos += (((step * phd_cos(item->pos.x_rot)) >> W2V_SHIFT) * phd_cos(item->pos.y_rot)) >> W2V_SHIFT;

	// Himalayan Mysteries (exe 0x42A5DF -> 0xC400F1, log 820): every bolt
	// burns - a row of flames beside it and a light on it, each frame, in
	// air and in water alike.
	if (NGFlepExePatches()->bolt_flame_trail) {
		const NG_FLEP_EXE_PATCHES* flep = NGFlepExePatches();

		for (int32_t o = flep->bolt_flame_step; o <= flep->bolt_flame_limit + flep->bolt_flame_step; o += flep->bolt_flame_step)
			TriggerFireFlame(item->pos.x_pos + o, item->pos.y_pos, item->pos.z_pos + o, -1, 1);

		TriggerDynamic(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, flep->bolt_light_falloff, flep->bolt_light_r,
		               flep->bolt_light_g, flep->bolt_light_b);
	}

	room_number = item->room_number;
	floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);

	if (GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos) < item->pos.y_pos ||
	        GetCeiling(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos) > item->pos.y_pos) {
		item->pos.x_pos = oldPos.x;
		item->pos.y_pos = oldPos.y;
		item->pos.z_pos = oldPos.z;

		if (item->item_flags[0] == 3)
			exploded = 1;
		else {
			ExplodeItemNode(item, 0, 0, 0x100);
			KillItem(item_number);
			return;
		}
	}

	if (item->room_number != room_number)
		ItemNewRoom(item_number, room_number);

	r = &room[room_number];

	if (r->flags & ROOM_UNDERWATER && !harpoon && abovewater) {
		TriggerSmallSplash(item->pos.x_pos, r->maxceiling, item->pos.z_pos, 8);
		SetupRipple(item->pos.x_pos, r->maxceiling, item->pos.z_pos, (GetRandomControl() & 7) + 8, 0);
	}

	if (exploded)
		rad = (BLOCK_SIZE * 2);
	else
		rad = HALF_CLICK_SIZE;

	for (int32_t i = 0; i < 2; i++) {
		itemlist = (ITEM_INFO**)&tsv_buffer[0x2000];
		meshlist = (MESH_INFO**)&tsv_buffer[0x3000];
		GetCollidedObjects(item, rad, 1, itemlist, meshlist, 1);

		// TRNG's routine steps over a first entry of slot LARA (0x1001b39b;
		// tomb4's has no such test - log 833): alone in the list it stops
		// nothing, and the bolt flies on.
		if (ng_script_is_trng && *itemlist && (*itemlist)->object_number == LARA)
			itemlist++;

		if (!*itemlist && !*meshlist)
			break;

		collided = 1;

		if (item->item_flags[0] != 3 || exploded) {
			j = 0;
			target = itemlist[j];

			while (target) {
				if (exploded) {
					if (target->object_number >= SMASH_OBJECT1 && target->object_number <= SMASH_OBJECT8) {
						TriggerExplosionSparks(target->pos.x_pos, target->pos.y_pos, target->pos.z_pos, 3, -2, 0, target->room_number);
						target->pos.y_pos -= 128;
						TriggerShockwave((PHD_VECTOR*)&target->pos, 0x1300030, 96, 0x18806000, 0);
						target->pos.y_pos += 128;
						ExplodeItemNode(target, 0, 0, 128);
						SmashObject(int16_t(target - items));
						KillItem(int16_t(target - items));
					} else if (target->object_number == SWITCH_TYPE7 || target->object_number == SWITCH_TYPE8)
						CrossbowHitSwitchType78(item, target, 0);
					else if (objects[target->object_number].intelligent || NGTokyoSUIsDrivenNPCSlot(target->object_number))
						DoGrenadeDamageOnBaddie(target, item);
				} else if (target->object_number == SWITCH_TYPE7 || target->object_number == SWITCH_TYPE8 || target->object_number == SKELETON)
					CrossbowHitSwitchType78(item, target, 1);
				else if (objects[target->object_number].intelligent || NGTokyoSUIsDrivenNPCSlot(target->object_number)) {
					// Per-ammo direct-hit damage (Customize=CUST_AMMO's Damage
					// field) keyed on the BOLT's own type. A DEVIATION, kept as a
					// repair (log 833): TRNG (0x100ca9f6) asks what Lara holds
					// when the bolt ARRIVES - the crossbow's loaded ammunition,
					// the shotgun's record if she has drawn that meanwhile, stock
					// 5 with anything else. Equal whenever she still holds the
					// crossbow as she fired it. Mod defaults are the stock 5.
					MOD_LEVEL_WEAPON_INFO *cwi = get_game_mod_level_weapon_info(gfCurrentLevel);
					int16_t bolt_damage = item->item_flags[0] == 2 ? cwi->crossbow_2_ammo_info.damage
					                    : item->item_flags[0] == 3 ? cwi->crossbow_3_ammo_info.damage
					                    : cwi->crossbow_1_ammo_info.damage;
					HitTarget(target, (GAME_VECTOR*)&item->pos, bolt_damage, 0);

					if (item->item_flags[0] == 2 && !objects[target->object_number].undead)
						target->poisoned = 1;
				}

				j++;
				target = itemlist[j];
			}

			j = 0;
			mesh = meshlist[0];

			while (mesh) {
				MOD_LEVEL_STATIC_INFO* static_info = &get_game_mod_level_statics_info(gfCurrentLevel)->static_info[mesh->static_number];
				T4PDebugShatterLogHit("crossbow", mesh, item->room_number, static_info->lara_guns_can_shatter != 0,
				                      item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
				// TRNG's bolt asks the static's two OCB rules as well (0x1001b5d0,
				// log 833): "shatter specific" and "hard shatter".
				if (static_info->lara_guns_can_shatter && NGShatterAllowsBolt(mesh)) {
					if (exploded) {
						TriggerExplosionSparks(mesh->x, mesh->y, mesh->z, 3, -2, 0, item->room_number);
						mesh->y -= 128;
						TriggerShockwave((PHD_VECTOR*)&mesh->x, 0xB00028, QUARTER_CLICK_SIZE, 0x10806000, 0);
						mesh->y += 128;
					}

					ShatterObject(0, mesh, -128, item->room_number, 0);
					SmashedMeshRoom[SmashedMeshCount] = item->room_number;
					SmashedMesh[SmashedMeshCount] = mesh;
					SmashedMeshCount++;
					mesh->Flags &= ~1;
				}

				j++;
				mesh = meshlist[j];
			}

			break;
		}

		exploded = 1;
		rad = (BLOCK_SIZE * 2);
	}

	if (exploded) {
		if (room[item->room_number].flags & ROOM_UNDERWATER)
			TriggerUnderwaterExplosion(item, 0);
		else {
			item->pos.y_pos -= 128;
			TriggerShockwave((PHD_VECTOR*)&item->pos, 0x1300030, 96, 0x18806000, 0);
			item->pos.y_pos += 128;
			TriggerExplosionSparks(oldPos.x, oldPos.y, oldPos.z, 3, -2, 0, item->room_number);

			for (int32_t i = 0; i < 2; i++)
				TriggerExplosionSparks(oldPos.x, oldPos.y, oldPos.z, 3, -1, 0, item->room_number);
		}

		AlertNearbyGuards(item);
		SoundEffect(SFX_EXPLOSION1, &item->pos, 0x1800000 | SFX_SETPITCH);
		SoundEffect(SFX_EXPLOSION2, &item->pos, SFX_DEFAULT);
	}

	if (collided || exploded) {
		ExplodeItemNode(item, 0, 0, 0x100);
		KillItem(item_number);
	}
}

void ControlGrenade(int16_t item_number) {
	ITEM_INFO** itemlist;
	MESH_INFO** meshlist;
	ITEM_INFO* item;
	ITEM_INFO* item2;
	ITEM_INFO* target;
	MESH_INFO* mesh;
	FLOOR_INFO* floor;
	PHD_VECTOR oldPos;
	PHD_VECTOR pos;
	int32_t abovewater, xv, yv, zv, exploded, rad, j;
	int16_t new_num, yrot, room_number, NumTrigs;
	int16_t TriggerItems[8];

	item = &items[item_number];

	if (item->item_flags[1]) {
		item->item_flags[1]--;

		if (!item->item_flags[1]) {
			KillItem(item_number);
			return;
		}

		if (item->item_flags[0] == 3) {
			if (item->item_flags[1] == 1) {
				FlashFader = 32;
				FlashFadeR = 255;
				FlashFadeG = 255;
				FlashFadeB = 255;
				lara.blindTimer = 120;
			} else {
				FlashFader = 32;
				FlashFadeR = (GetRandomControl() & 0x1F) + 224;
				FlashFadeG = FlashFadeR - (GetRandomControl() & 0x1F);
				FlashFadeB = FlashFadeG;
			}

			if (IsVolumetric() &&
			        (
			            tomb4.volumetric_flash_grenades == VOLUMETRIC_FLASH_GRENADES_VOLUMETRIC_ONLY
			        )) {
				FlashFader = 0;
			}

			TriggerFlashSmoke(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number);
			TriggerFlashSmoke(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number);
		} else {
			new_num = CreateItem();

			if (new_num != NO_ITEM) {
				item2 = &items[new_num];
				item2->shade = -0x3DF0;
				item2->object_number = GRENADE;
				item2->room_number = item->room_number;
				item2->pos.x_pos = (GetRandomControl() & 0x1FF) + item->pos.x_pos - CLICK_SIZE;
				item2->pos.y_pos = item->pos.y_pos - CLICK_SIZE;
				item2->pos.z_pos = (GetRandomControl() & 0x1FF) + item->pos.z_pos - CLICK_SIZE;
				InitialiseItem(new_num);
				item2->pos.x_rot = (GetRandomControl() & 0x3FFF) + 0x2000;
				item2->pos.y_rot = int16_t(GetRandomControl() * 2);
				item2->pos.z_rot = 0;
				item2->speed = QUARTER_CLICK_SIZE;
				item2->fallspeed = (-QUARTER_CLICK_SIZE * phd_sin(item2->pos.x_rot)) >> W2V_SHIFT;
				item2->current_anim_state = item2->pos.x_rot;
				item2->goal_anim_state = item2->pos.y_rot;
				item2->required_anim_state = 0;
				AddActiveItem(new_num);
				item2->status = ITEM_INVISIBLE;
				item2->item_flags[0] = 4;
				item2->item_flags[2] = item->item_flags[2];

				if (room[item2->room_number].flags & ROOM_UNDERWATER)
					item2->hit_points = 1;
				else
					item2->hit_points = 3000;
			}
		}

		return;
	}

	oldPos.x = item->pos.x_pos;
	oldPos.y = item->pos.y_pos;
	oldPos.z = item->pos.z_pos;
	item->shade = -0x3DF0;

	if (room[item->room_number].flags & ROOM_UNDERWATER) {
		abovewater = 0;
		item->fallspeed += (5 - item->fallspeed) >> 1;
		item->speed -= item->speed >> 2;

		if (item->speed) {
			item->pos.z_rot += DEGREES_TO_ROTATION(1) * ((item->speed >> 4) + 3);

			if (item->required_anim_state)
				item->pos.y_rot += DEGREES_TO_ROTATION(1) * ((item->speed >> 2) + 3);
			else
				item->pos.x_rot += DEGREES_TO_ROTATION(1) * ((item->speed >> 2) + 3);
		}
	} else {
		abovewater = 1;
		// ABC's patches.bin removes this gravity add (ControlGrenade 0x42966e):
		// coals fly in a straight line - which is also what keeps the type-5
		// sub-grenade burst an upward FIREWORK there instead of raining back
		// down. (The exe patch also wipes the speed load feeding the tumble
		// rotation, leaving a stale register - meaningless bit-for-bit, so the
		// rotation is left on the real speed here.)
		if (!NGFlepExePatches()->grenade_no_gravity)
			item->fallspeed += 3;

		// FLEP's "Disable Grenade Rotation" (TRBiohazard) loads 0 where the exe
		// loads the speed for this test, so the grenade does not tumble (log 738).
		if (item->speed && !NGFlepExePatches()->grenade_no_rotation) {
			item->pos.z_rot += DEGREES_TO_ROTATION(1) * ((item->speed >> 2) + 7);

			if (item->required_anim_state)
				item->pos.y_rot += DEGREES_TO_ROTATION(1) * ((item->speed >> 1) + 7);
			else
				item->pos.x_rot += DEGREES_TO_ROTATION(1) * ((item->speed >> 1) + 7);
		}
	}

	if (item->speed && abovewater) {
		phd_PushUnitMatrix();
		phd_SetTrans(0, 0, 0);
		phd_RotYXZ(item->pos.y_rot + 0x8000, item->pos.x_rot, item->pos.z_rot);
		phd_TranslateRel(0, 0, -QUARTER_CLICK_SIZE);
		pos.x = (int32_t)mMXPtr[M03];
		pos.y = (int32_t)mMXPtr[M13];
		pos.z = (int32_t)mMXPtr[M23];
		phd_PopMatrix();

		TriggerRocketSmoke(item->pos.x_pos + pos.x, item->pos.y_pos + pos.y, item->pos.z_pos + pos.z, -1);
	}

	xv = (item->speed * phd_sin(item->goal_anim_state)) >> W2V_SHIFT;
	yv = item->fallspeed;
	zv = (item->speed * phd_cos(item->goal_anim_state)) >> W2V_SHIFT;
	item->pos.x_pos += xv;
	item->pos.y_pos += yv;
	item->pos.z_pos += zv;

	// Stock: only the type-4 fragment bursts on crossing the floor/ceiling;
	// everything else bounces via DoProperDetection. ABC's patches.bin NOPs
	// the type gate (ControlGrenade 0x429796), so EVERY grenade takes the
	// contact-burst path - and never the bounce - which is what makes the
	// coals burst where they land.
	if (item->item_flags[0] == 4 || NGFlepExePatches()->grenade_contact_explode_all) {
		room_number = item->room_number;
		floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);

		if (GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos) < item->pos.y_pos ||
		        GetCeiling(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos) > item->pos.y_pos)
			item->hit_points = 1;
	} else {
		yrot = item->pos.y_rot;
		item->pos.y_rot = item->goal_anim_state;
		DoProperDetection(item_number, oldPos.x, oldPos.y, oldPos.z, xv, yv, zv);
		item->goal_anim_state = item->pos.y_rot;
		item->pos.y_rot = yrot;
	}

	room_number = item->room_number;
	GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);

	if (room[room_number].flags & ROOM_UNDERWATER && abovewater) {
		splash_setup.x = item->pos.x_pos;
		splash_setup.y = room[room_number].maxceiling;
		splash_setup.z = item->pos.z_pos;
		splash_setup.InnerRad = 32;
		splash_setup.InnerSize = 8;
		splash_setup.InnerRadVel = 320;
		splash_setup.InnerYVel = -40 * item->fallspeed;
		splash_setup.pad1 = 48;
		splash_setup.MiddleRad = 32;
		splash_setup.MiddleSize = 480;
		splash_setup.MiddleYVel = 32;
		splash_setup.MiddleRadVel = -20 * item->fallspeed;
		splash_setup.pad2 = 128;
		splash_setup.OuterRad = 544;
		SetupSplash(&splash_setup);

		if (item->item_flags[0] == 4)
			item->hit_points = 1;
	}

	if (item->item_flags[0] == 4)
		TriggerFireFlame(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, -1, 1);

	exploded = 0;
	rad = 0;

	if (item->hit_points) {
		item->hit_points--;

		if (!item->hit_points) {
			rad = (BLOCK_SIZE * 2);
			exploded = 1;
		} else if (item->hit_points > 118)
			return;
	}

	if (item->item_flags[0] != 3 || !exploded) {
		for (int32_t i = 0; i < 2; i++) {
			itemlist = (ITEM_INFO**)&tsv_buffer[0x2000];
			meshlist = (MESH_INFO**)&tsv_buffer[0x3000];
			GetCollidedObjects(item, rad, 1, itemlist, meshlist, 1);

			if (exploded) {
				j = 0;
				target = itemlist[j];

				while (target) {
					if (target->object_number >= SMASH_OBJECT1 && target->object_number <= SMASH_OBJECT8) {
						TriggerExplosionSparks(target->pos.x_pos, target->pos.y_pos, target->pos.z_pos, 3, -2, 0, target->room_number);
						target->pos.y_pos -= 128;
						TriggerShockwave((PHD_VECTOR*)&target->pos, 0x1300030, 96, 0x18806000, 0);
						target->pos.y_pos += 128;
						ExplodeItemNode(target, 0, 0, 128);
						SmashObject(int16_t(target - items));
						KillItem(int16_t(target - items));
					} else if ((target->object_number == SWITCH_TYPE7 || target->object_number == SWITCH_TYPE8) && !(target->flags & IFL_SWITCH_ONESHOT)) {
						if (!(target->flags & IFL_CODEBITS) || (target->flags & IFL_CODEBITS) == IFL_CODEBITS) {
							NumTrigs = (int16_t)GetSwitchTrigger(target, TriggerItems, 1);

							for (int32_t i = NumTrigs - 1; i >= 0; i--) {
								AddActiveItem(TriggerItems[i]);
								items[TriggerItems[i]].status = ITEM_ACTIVE;
								items[TriggerItems[i]].flags |= IFL_CODEBITS;
							}
						} else {
							room_number = item->room_number;
							GetHeight(GetFloor(target->pos.x_pos, target->pos.y_pos - CLICK_SIZE, target->pos.z_pos, &room_number),
							          target->pos.x_pos, target->pos.y_pos - CLICK_SIZE, target->pos.z_pos);
							TestTriggers(trigger_index, true, target->flags & IFL_CODEBITS);
						}

						if (target->object_number == SWITCH_TYPE7)
							ExplodeItemNode(target, objects[SWITCH_TYPE7].nmeshes - 1, 0, 0x40);

						AddActiveItem(int16_t(target - items));
						target->status = ITEM_ACTIVE;
						target->flags |= IFL_SWITCH_ONESHOT | IFL_CODEBITS;
					} else if (objects[target->object_number].intelligent || NGTokyoSUIsDrivenNPCSlot(target->object_number) || (target->object_number == T4PlusGetLaraSlotID() && get_game_mod_global_info()->grenades_damage_lara))
						DoGrenadeDamageOnBaddie(target, item);

					j++;
					target = itemlist[j];
				}

				j = 0;
				mesh = meshlist[0];

				while (mesh) {
					T4PDebugShatterLogHit("grenade", mesh, item->room_number,
					                      get_game_mod_level_statics_info(gfCurrentLevel)->static_info[mesh->static_number].lara_guns_can_shatter != 0,
					                      item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
					if (get_game_mod_level_statics_info(gfCurrentLevel)->static_info[mesh->static_number].lara_guns_can_shatter &&
					        NGShatterAllowsGrenade(mesh, item)) {
						Log(0, "Shatter");
						TriggerExplosionSparks(mesh->x, mesh->y, mesh->z, 3, -2, 0, item->room_number);
						mesh->y -= HALF_CLICK_SIZE;
						TriggerShockwave((PHD_VECTOR*)&mesh->x, 0xB00028, 64, 0x10806000, 0);
						mesh->y += HALF_CLICK_SIZE;
						ShatterObject(0, mesh, -HALF_CLICK_SIZE, item->room_number, 0);
						SmashedMeshRoom[SmashedMeshCount] = item->room_number;
						SmashedMesh[SmashedMeshCount] = mesh;
						SmashedMeshCount++;
						mesh->Flags &= ~1;
					}

					j++;
					mesh = meshlist[j];
				}
			} else {
				if (!itemlist[0] && !meshlist[0])
					break;

				exploded = 1;

				if (item->item_flags[0] == 3)
					break;

				rad = (BLOCK_SIZE * 2);
			}
		}
	}

	if (exploded && T4P_GETENV("T4P_DEBUG_GRENADE_DMG")) {
		int32_t tdx = lara.target ? (lara.target->pos.x_pos - item->pos.x_pos) : 0;
		int32_t tdz = lara.target ? (lara.target->pos.z_pos - item->pos.z_pos) : 0;
		int32_t tdist = lara.target ? (int32_t)phd_sqrt(SQUARE(tdx) + SQUARE(tdz)) : -1;
		fprintf(stderr, "GRENADE_EXPLODE: gc=%u item=%d pos=(%d,%d,%d) room=%d rad=%d flags0=%d target=%d dist_to_target=%d\n",
		        (uint32_t)GlobalCounter, item_number, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, rad,
		        item->item_flags[0], lara.target ? (int32_t)(lara.target - items) : -1, tdist);
		fflush(stderr);
	}

	if (exploded) {
		if (item->item_flags[0] == 3) {
			FlashFader = 32;
			FlashFadeR = 255;
			FlashFadeG = 255;
			FlashFadeB = 255;

			if (IsVolumetric() &&
			        (
			            tomb4.volumetric_flash_grenades == VOLUMETRIC_FLASH_GRENADES_DEFAULT ||
			            tomb4.volumetric_flash_grenades == VOLUMETRIC_FLASH_GRENADES_VOLUMETRIC_ONLY ||
			            tomb4.volumetric_flash_grenades == VOLUMETRIC_FLASH_GRENADES_VOLUMETRIC_AND_FLASH
			        )) {
				FlashFader = 0;
				TriggerFXFogBulb(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, 4096, 255, 255, 255, 255, item->room_number);
			}

			TriggerFlashSmoke(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number);
			TriggerFlashSmoke(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number);
		} else if (room[item->room_number].flags & ROOM_UNDERWATER)
			TriggerUnderwaterExplosion(item, 0);
		else {
			item->pos.y_pos -= 128;
			TriggerShockwave((PHD_VECTOR*)&item->pos, 0x1300030, 96, 0x18806000, 0);
			item->pos.y_pos += 128;
			TriggerExplosionSparks(oldPos.x, oldPos.y, oldPos.z, 3, -2, 0, item->room_number);

			for (int32_t i = 0; i < 2; i++)
				TriggerExplosionSparks(oldPos.x, oldPos.y, oldPos.z, 3, -1, 0, item->room_number);
		}

		AlertNearbyGuards(item);
		SoundEffect(SFX_EXPLOSION1, &item->pos, 0x1800004);
		SoundEffect(SFX_EXPLOSION2, &item->pos, 0);

		if (item->item_flags[0] == 1 || item->item_flags[0] == 4)
			KillItem(item_number);
		else {
			item->mesh_bits = 0;

			if (item->item_flags[0] == 2)
				item->item_flags[1] = 4;
			else
				item->item_flags[1] = 16;
		}
	}
}

// The CUST_FLEP_* weapon records' parse in this file is transcribed from FLEP's C patches - the source a game's patches.dll
// carries, published as Plugin_FlexiblePatcher/source/plugin_patcher/patches.cpp
// in https://github.com/FlexiblePatcher/FlexiblePatcher under the GNU General
// Public License version 3 (Plugin_FlexiblePatcher/source/LICENSE.txt).
// Adapted for Tomb4Plus in 2026 (logs 991 / 992).

#include "../../tomb4/pch.h"
#include "trng_flep_weapons.h"
#include "trng_flep_patches.h"
#include "../newinv.h"
#include "trng_script_parser.h"
#include "trng.h"
#include "trng_globaltrigger.h"
#include "../objects.h"
#include "../items.h"
#include "../control.h"
#include "../lara.h"
#include "../larafire.h"
#include "../lara1gun.h"
#include "../delstuff.h"
#include "../effect2.h"
#include "../tomb4fx.h"
#include "../sound.h"
#include "../gameflow.h"
#include "../savegame.h"
#include "../setup.h"
#include "../../specific/function_stubs.h"
#include "../../tomb4/tomb4plus/t4plus_objects.h"

// See trng_flep_weapons.h. The parse below is a line-for-line transcription of
// cbCustomizeMine case 3 from the C source embedded in ABC's patches.dll
// (including the -1 IGNORE handling and the slot normalisation that runs after
// each ammo's fields); the fire function is its fire_crossbow_grenade.

struct NG_FLEP_CROSSBOW_GRENADE {
	bool authored;
	int8_t animations;        // parsed for completeness; our grenade-gun
	                          // weapon-anim already uses its slot's own anims
	int8_t ammo[3];           // per grenade-ammo: 1 = grenade path, 0 = bolt path
	int16_t ammo_type[3];     // the W_AMMO bit the projectile fires WITH
	int16_t slot[3];          // projectile reskin slot
	int16_t sound[3];         // fire SFX (-1 = none)
	int8_t smoke[3];          // muzzle smoke flag
};

static NG_FLEP_CROSSBOW_GRENADE flep_cbg_per_level[MAX_NG_LEVELS];
static NG_FLEP_CROSSBOW_GRENADE flep_cbg;   // published for the current level
static bool flep_in_crossbow_grenade = false;

void NGFlepCrossbowGrenadeRegisterConfig(int32_t level, int32_t num_items, const int16_t *items_arr) {
	if (level < 0 || level >= MAX_NG_LEVELS)
		return;
	NG_FLEP_CROSSBOW_GRENADE *c = &flep_cbg_per_level[level];
	c->authored = true;

	if (num_items > 0 && items_arr[0] != -1)
		c->animations = (int8_t)items_arr[0];

	for (int32_t i = 0; i < 3; i++) {
		if (num_items > i + 1 && items_arr[i + 1] != -1)
			c->ammo[i] = items_arr[i + 1] != WEAPON_CROSSBOW;

		if (num_items > i + 4 && items_arr[i + 4] != -1)
			c->ammo_type[i] = (int16_t)(4 * (1u << (items_arr[i + 4] & 31)));

		if (num_items > i + 7 && items_arr[i + 7] != -1)
			c->slot[i] = items_arr[i + 7];
		else if (!c->ammo[i])
			c->slot[i] = CROSSBOW_BOLT;

		if (num_items > i + 10 && items_arr[i + 10] != -1)
			c->sound[i] = items_arr[i + 10];

		if (num_items > i + 13 && items_arr[i + 13] != -1)
			c->smoke[i] = (int8_t)items_arr[i + 13];

		// The patch's own normalisation: a "stock" slot on the wrong path is
		// swapped to the path's stock projectile.
		if (c->slot[i] == CROSSBOW_BOLT) {
			if (c->ammo[i])
				c->slot[i] = GRENADE;
		} else if (c->slot[i] == GRENADE) {
			if (!c->ammo[i])
				c->slot[i] = CROSSBOW_BOLT;
		}
	}

	if (T4P_GETENV("T4P_DEBUG_FLEP_WEAPONS")) {
		fprintf(stderr, "FLEP_CBG_CONFIG: level=%d anims=%d ammo={%d,%d,%d} type={%d,%d,%d} slot={%d,%d,%d} sound={%d,%d,%d} smoke={%d,%d,%d}\n",
		        level, c->animations, c->ammo[0], c->ammo[1], c->ammo[2],
		        c->ammo_type[0], c->ammo_type[1], c->ammo_type[2],
		        c->slot[0], c->slot[1], c->slot[2],
		        c->sound[0], c->sound[1], c->sound[2],
		        c->smoke[0], c->smoke[1], c->smoke[2]);
		fflush(stderr);
	}
}

bool NGFlepCrossbowGrenadeActive() {
	return flep_cbg.authored;
}

bool NGFlepInCrossbowGrenade() {
	return flep_in_crossbow_grenade;
}

// Publish the current level's config and give the reskin slots the stock
// projectile plumbing (setup_crossbow_grenade_ammo): the bolt-path slots run
// ControlCrossbow, the grenade-path slots ControlGrenade, both drawn as plain
// weapon missiles. Runs from InitialiseObjects, so a reloaded savegame's
// in-flight coals get their control back too.
void NGFlepCrossbowGrenadeSetup() {
	flep_cbg = (gfCurrentLevel < MAX_NG_LEVELS) ? flep_cbg_per_level[gfCurrentLevel]
	                                            : NG_FLEP_CROSSBOW_GRENADE();
	if (!flep_cbg.authored)
		return;

	for (int32_t i = 0; i < 3; i++) {
		int16_t slot = flep_cbg.slot[i];
		if (slot != CROSSBOW_BOLT && slot != GRENADE && slot >= 0 && slot < NUMBER_OBJECTS) {
			OBJECT_INFO *obj = &objects[slot];
			obj->initialise = 0;
			obj->control = flep_cbg.ammo[i] ? ControlGrenade : ControlCrossbow;
			obj->collision = 0;
			obj->draw_routine = DrawWeaponMissile;
			obj->using_drawanimating_item = 0;
		}
	}
}

// fire_crossbow_grenade, verbatim: fired from the grenade gun's fire frame in
// place of FireGrenade. Per the CURRENT grenade ammo it fires either a real
// grenade or a crossbow bolt - with the projectile's *_type_carried bit forced
// to the configured one for the duration of the shot (ammo backed up around it,
// the REAL grenade ammo decremented afterwards) - then reskins the spawned
// projectile and plays the configured SFX/smoke.
void NGFlepFireCrossbowGrenade() {
	PHD_VECTOR pos, pos2;
	int16_t *ammo, *grenade_ammo, backup_ammo, old_next_item_active;
	int32_t index;
	int16_t grenade_current_type, crossbow_current_type;

	grenade_current_type = lara.grenade_type_carried & (W_AMMO1 | W_AMMO2 | W_AMMO3);

	if (grenade_current_type & W_AMMO1)
		index = 0;
	else if (grenade_current_type & W_AMMO2)
		index = 1;
	else
		index = 2;

	old_next_item_active = next_item_active;

	if (flep_cbg.ammo[index]) {
		grenade_ammo = NULL;
		ammo = NULL;
		backup_ammo = 0;

		if (flep_cbg.ammo_type[index] != grenade_current_type) {
			grenade_ammo = get_current_ammo_pointer(WEAPON_GRENADE);

			if (!*grenade_ammo)
				return;

			lara.grenade_type_carried &= ~(W_AMMO1 | W_AMMO2 | W_AMMO3);
			lara.grenade_type_carried |= flep_cbg.ammo_type[index];
			ammo = get_current_ammo_pointer(WEAPON_GRENADE);
			backup_ammo = *ammo;
			*ammo = -1;
		}

		old_next_item_active = next_item_active;
		FireGrenade();

		if (flep_cbg.ammo_type[index] != grenade_current_type) {
			*ammo = backup_ammo;
			lara.grenade_type_carried &= ~(W_AMMO1 | W_AMMO2 | W_AMMO3);
			lara.grenade_type_carried |= grenade_current_type;

			if (next_item_active != old_next_item_active && *grenade_ammo != -1)
				(*grenade_ammo)--;
		}

		if (next_item_active != old_next_item_active && flep_cbg.slot[index] != GRENADE) {
			items[next_item_active].object_number = flep_cbg.slot[index];
			// Keep the birth slot visible to GT_CREATED_NEW_ITEM (the level may
			// watch the stock projectile slot, not the reskin).
			NGNotifyCreatedItemAliasSlot(next_item_active, GRENADE);
		}
	} else {
		grenade_ammo = get_current_ammo_pointer(WEAPON_GRENADE);

		if (!*grenade_ammo)
			return;

		crossbow_current_type = lara.crossbow_type_carried & (W_AMMO1 | W_AMMO2 | W_AMMO3);
		lara.crossbow_type_carried &= ~(W_AMMO1 | W_AMMO2 | W_AMMO3);
		lara.crossbow_type_carried |= flep_cbg.ammo_type[index];
		ammo = get_current_ammo_pointer(WEAPON_CROSSBOW);
		backup_ammo = *ammo;
		*ammo = -1;
		old_next_item_active = next_item_active;
		flep_in_crossbow_grenade = true;
		FireCrossbow(0);
		flep_in_crossbow_grenade = false;
		*ammo = backup_ammo;
		lara.crossbow_type_carried &= ~(W_AMMO1 | W_AMMO2 | W_AMMO3);
		lara.crossbow_type_carried |= crossbow_current_type;

		if (next_item_active != old_next_item_active) {
			if (*grenade_ammo != -1)
				(*grenade_ammo)--;

			if (flep_cbg.slot[index] != CROSSBOW_BOLT) {
				items[next_item_active].object_number = flep_cbg.slot[index];
				// ABC's GT 150 watches CROSSBOW_BOLT (360) to hang the burning-
				// coal flame+mist on every fired coal; without the alias the
				// frame-end GT pass only ever sees the coal reskin slot.
				NGNotifyCreatedItemAliasSlot(next_item_active, CROSSBOW_BOLT);
			}
		}
	}

	if (next_item_active != old_next_item_active) {
		if (T4P_GETENV("T4P_DEBUG_FLEP_WEAPONS")) {
			fprintf(stderr, "FLEP_CBG_FIRE: index=%d path=%s item=%d obj=%d flags0=%d\n",
			        index, flep_cbg.ammo[index] ? "grenade" : "bolt",
			        next_item_active, items[next_item_active].object_number,
			        items[next_item_active].item_flags[0]);
			fflush(stderr);
		}

		if (flep_cbg.sound[index] != -1)
			SoundEffect(flep_cbg.sound[index], 0, SFX_DEFAULT);

		if (flep_cbg.smoke[index]) {
			SmokeCountL = 32;
			SmokeWeapon = WEAPON_GRENADE;
			pos.x = 0;
			pos.y = 276;
			pos.z = 80;
			GetLaraJointPos(&pos, LMX_HAND_R);
			pos2.x = 0;
			pos2.y = 1204;
			pos2.z = 80;
			GetLaraJointPos(&pos2, LMX_HAND_R);

			for (int32_t i = 0; i < 5; i++)
				TriggerGunSmoke(pos.x, pos.y, pos.z, pos2.x - pos.x, pos2.y - pos.y, pos2.z - pos.z, 1, SmokeWeapon, SmokeCountL);
		}
	}
}

// ---- "HK Gun" (log 753): the script record and the per-level setup. The
// weapon itself is in lara1gun.cpp, its laser-sight fire in camera.cpp.

static NG_FLEP_HK_CONFIG flep_hk_per_level[MAX_NG_LEVELS];
static bool flep_hk_authored[MAX_NG_LEVELS];
static NG_FLEP_HK_CONFIG flep_hk;   // published for the current level

static void HKDefaults(NG_FLEP_HK_CONFIG *c) {
	c->gunflash_slot = GUN_FLASH;
	c->sfx_fire = -1;
	c->sfx_stop = -1;
	c->ammo1 = W_AMMO1;
	c->ammo2 = W_AMMO2;
	c->ammo3 = W_AMMO3;
	c->ammo_slot[0] = CROSSBOW_AMMO1_ITEM;
	c->ammo_slot[1] = CROSSBOW_AMMO2_ITEM;
	c->ammo_slot[2] = CROSSBOW_AMMO3_ITEM;
	c->still_hips_fire = 0;
}

void NGFlepHKRegisterConfig(int32_t level, int32_t num_items, const int16_t *items_arr) {
	if (level < 0 || level >= MAX_NG_LEVELS)
		return;
	NG_FLEP_HK_CONFIG *c = &flep_hk_per_level[level];
	if (!flep_hk_authored[level]) {
		HKDefaults(c);
		flep_hk_authored[level] = true;
	}

	if (num_items > 0 && items_arr[0] != -1)
		c->gunflash_slot = items_arr[0];
	if (num_items > 1 && items_arr[1] != -1)
		c->sfx_fire = items_arr[1];
	if (num_items > 2 && items_arr[2] != -1)
		c->sfx_stop = items_arr[2];
	if (num_items > 3 && items_arr[3] != -1)
		c->ammo1 = (int16_t)(4 * (1u << (items_arr[3] & 31)));
	if (num_items > 4 && items_arr[4] != -1)
		c->ammo2 = (int16_t)(4 * (1u << (items_arr[4] & 31)));
	if (num_items > 5 && items_arr[5] != -1)
		c->ammo3 = (int16_t)(4 * (1u << (items_arr[5] & 31)));
	for (int32_t i = 0; i < 3; i++) {
		if (num_items > 6 + i && items_arr[6 + i] != -1)
			c->ammo_slot[i] = items_arr[6 + i];
	}
	if (num_items > 9 && items_arr[9] != -1)
		c->still_hips_fire = (int8_t)items_arr[9];

	if (T4P_GETENV("T4P_DEBUG_FLEP_HK")) {
		fprintf(stderr, "FLEP_HK: level %d record: flash slot %d, sfx fire %d stop %d, mode bits %#x / %#x / %#x, ammo slots %d %d %d, still hips fire %d\n",
		        level, c->gunflash_slot, c->sfx_fire, c->sfx_stop, c->ammo1, c->ammo2, c->ammo3,
		        c->ammo_slot[0], c->ammo_slot[1], c->ammo_slot[2], c->still_hips_fire);
	}
}

const NG_FLEP_HK_CONFIG *NGFlepHKConfig() {
	return &flep_hk;
}

void NGFlepHKSetup() {
	if (gfCurrentLevel < MAX_NG_LEVELS && flep_hk_authored[gfCurrentLevel])
		flep_hk = flep_hk_per_level[gfCurrentLevel];
	else
		HKDefaults(&flep_hk);

	if (!NGFlepExePatches()->hk_gun)
		return;

	// cbInitLevel of the patch: the two crossbow items lie flat in the
	// inventory and the ammo items show the record's objects. (Its weapon
	// record defaults - 12288 / 3 / 16 - are in NGApplyWeaponCustomization,
	// under the level's CUST_WEAPON. The patch's cbInitLevel writes those three
	// fields of TRNG's crossbow record back into weapons[6], which TRNG's own
	// level load has just overwritten with a stock row - log 948.)
	inventry_objects_list[INV_CROSSBOW_ITEM].yrot = 0;
	inventry_objects_list[INV_CROSSBOW_ITEM].xrot = -16384;
	inventry_objects_list[INV_CROSSBOW_LASER_ITEM].yrot = 0;
	inventry_objects_list[INV_CROSSBOW_LASER_ITEM].xrot = -16384;
	inventry_objects_list[INV_CROSSBOW_AMMO1_ITEM].object_number = flep_hk.ammo_slot[0];
	inventry_objects_list[INV_CROSSBOW_AMMO2_ITEM].object_number = flep_hk.ammo_slot[1];
	inventry_objects_list[INV_CROSSBOW_AMMO3_ITEM].object_number = flep_hk.ammo_slot[2];
}

bool NGFlepHKTorsoFromWeapon(int16_t **pprot) {
	if (!NGFlepExePatches()->hk_gun || lara.weapon_item == NO_ITEM || lara.gun_type != WEAPON_CROSSBOW)
		return false;
	const int16_t state = items[lara.weapon_item].current_anim_state;
	if (state < 0 || state > 4)
		return false;
	*pprot = &lara.right_arm.frame_base[lara.right_arm.frame_number * (anims[lara.right_arm.anim_number].interpolation >> 8) + 9];
	return true;
}

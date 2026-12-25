// Portions transcribed from Plugin_ClassicInventory
// (https://github.com/jacquesmn/trng_plugin_classicinventory, release 1.2.0.0),
// Copyright (C) 2018 Jacques Niemand, GNU General Public License version 3 or
// later; adapted for Tomb4Plus in 2026. See trng_classic_inventory.h.

// What ClassicInventory does itself when an item is used from the ring (log 1261):
// action.cpp use_flare, use_binoculars, equip_weapon, exchange_waterskins (use_health:
// trng_cinv_health.cpp). Until log 1261 tomb4's use_current_item stood in for them.
//
// Read in the DLLs of all five builds the games ship; they do the same:
//
//                          1.1.0.0      1.1.1.0      1.2.0.0      1.2.0.1      1.2.0.2
//   use_flare              0x10002b20   0x10002b90   0x100031d0   0x100031c0   0x100031c0
//   use_binoculars         0x10002bc0   0x10002c30   0x10003270   0x10003260   0x10003250
//   equip_weapon           0x10002c90   0x10002cf0   0x10003330   0x10003320   0x10003350
//   exchange_waterskins    0x10002e40   0x10002e90   0x100034d0   0x100034c0   0x10003530
//   the caller (cleanup)   0x10041990   0x10042440   0x1004d0d0   0x1004d1b0   0x1004d280
//
// The FLARE KEY and F5 are tomb4's own in every one of them: ShortcutSystem and do_input
// know the two medipack keys alone (the word at scan code 10). The source in resources/
// is newer - its ShortcutSystem takes both keys too -, and no game ships it.

#include "../../tomb4/pch.h"

#include <cstdio>

#include "trng_classic_inventory.h"
#include "trng_extra_state.h"
#include "trng_harpoon.h"
#include "trng.h"
#include "../control.h"
#include "../camera.h"
#include "../lara.h"
#include "../lara_states.h"
#include "../larafire.h"
#include "../newinv.h"
#include "../sound.h"
#include "../../specific/input.h"
#include "trng_flipeffect.h"

namespace {

// Trng INFO_LARA's TestIsHoldingWeapon: a weapon in her hands, not a flare, not a torch.
bool HoldsWeapon() {
	return lara.gun_status == LG_READY && lara.gun_type >= WEAPON_PISTOLS && lara.gun_type <= WEAPON_CROSSBOW;
}

int32_t WeaponOf(int32_t inv_index) {
	switch (inv_index) {
		case INV_PISTOLS_ITEM:        return WEAPON_PISTOLS;
		case INV_UZI_ITEM:            return WEAPON_UZI;
		case INV_SHOTGUN_ITEM:        return WEAPON_SHOTGUN;
		case INV_REVOLVER_ITEM:
		case INV_REVOLVER_LASER_ITEM: return WEAPON_REVOLVER;
		case INV_CROSSBOW_ITEM:
		case INV_CROSSBOW_LASER_ITEM: return WEAPON_CROSSBOW;
		case INV_GRENADEGUN_ITEM:     return WEAPON_GRENADE;
	}
	return WEAPON_NONE;
}

// LaraGun's own test of the water (0x42D55D): the weapon would go back at once.
bool WaterKeepsItAway(int32_t weapon) {
	return lara.water_status != LW_ABOVE_WATER && !(weapon == WEAPON_CROSSBOW && NGHarpoonEnabled()) &&
	       (lara.water_status != LW_WADE || lara.water_surface_dist <= -weapons[weapon].gun_height);
}

const char *UseFlare() {
	if (lara.gun_type == WEAPON_FLARE)
		return "holds one already";
	if (lara.gun_status != LG_NO_ARMS) {
		SayNo();
		return "No: her hands are not free";
	}
	if (!NGCinvQtyDecrease(INV_FLARE_INV_ITEM, 1) && NGCinvQtyGet(INV_FLARE_INV_ITEM) != NG_CINV_QTY_UNLIMITED)
		return "none left";
	lara.request_gun_type = WEAPON_FLARE;
	return "taken out";
}

const char *UseBinoculars(bool *binoculars_up) {
	if (NGCinvQtyGet(INV_BINOCULARS_ITEM) == 0)
		return "none";
	// The plugin asks for the stand alone. Crouched as in tomb4 (0x43E24F: ducked, the crouch
	// key up - under a low ceiling, or let go in the ring) is the port's ruling.
	const bool crouched = lara.IsDucked && !(input & IN_DUCK);
	if (lara_item->current_anim_state != AS_STOP && !crouched) {
		SayNo();
		return "No: she neither stands nor crouches with the key up";
	}
	if (HoldsWeapon() || lara.gun_status == LG_DRAW_GUNS)
		lara.gun_status = LG_UNDRAW_GUNS;
	if (!BinocularRange)
		BinocularOldCamera = camera.old_type;   // tomb4's (0x43E29C); the plugin leaves the last one's
	BinocularRange = 128;
	*binoculars_up = true;
	return "up";
}

const char *EquipWeapon(int32_t inv_index, int32_t weapon) {
	if (NGCinvQtyGet(inv_index) == 0)
		return "none";
	if (NGAreLaraWeaponsDisabled() ||
	        (!HoldsWeapon() && lara.gun_type != WEAPON_FLARE && lara.gun_type != WEAPON_TORCH && lara.gun_status != LG_DRAW_GUNS &&
	         lara.gun_status != LG_UNDRAW_GUNS && lara.gun_status != LG_NO_ARMS)) {
		SayNo();
		return "No: weapons are disabled or her hands are busy";
	}
	if (lara.gun_type != weapon) {
		// Out of reach - in the water - LaraGun makes it the weapon she draws next.
		lara.request_gun_type = (int16_t)weapon;
		return "changes to it";
	}
	if (HoldsWeapon() || lara.gun_status == LG_DRAW_GUNS)
		return "holds it already";
	if (lara.gun_status == LG_UNDRAW_GUNS) {
		lara.request_gun_type = (int16_t)weapon;
		return "puts it away at the moment";
	}
	if (WaterKeepsItAway(weapon)) {
		// The plugin draws it all the same, and LaraGun puts it back as soon as it is out:
		// an error, corrected at the port's decision - it stays where it is and she
		// says nothing. It is the weapon she draws on land. The harpoon is drawn.
		return "stays holstered: she is in the water";
	}
	lara.gun_status = LG_DRAW_GUNS;
	return "draws it";
}

// The ring's selection (condition 103) becomes the skin as it is after the use.
void ExchangeWaterskins(int32_t inv_index) {
	if (lara_item->current_anim_state != AS_STOP)
		return;
	const bool small_skin = inv_index <= INV_WATERSKIN1_3_ITEM;
	const int32_t empty = small_skin ? INV_WATERSKIN1_EMPTY_ITEM : INV_WATERSKIN2_EMPTY_ITEM;
	const int32_t full = small_skin ? INV_WATERSKIN1_3_ITEM : INV_WATERSKIN2_5_ITEM;
	NGCinvSetSelectedInvItem((int16_t)(inv_index != full && lara.water_status != LW_ABOVE_WATER ? full : empty));
}

} // namespace

void NGCinvUseOwnAction(int32_t inv_index, bool *binoculars_up) {
	const char *what = nullptr;
	if (inv_index == INV_SMALLMEDI_ITEM || inv_index == INV_BIGMEDI_ITEM)
		NGCinvUseHealth(inv_index, false);
	else if (inv_index == INV_FLARE_INV_ITEM)
		what = UseFlare();
	else if (inv_index == INV_BINOCULARS_ITEM)
		what = UseBinoculars(binoculars_up);
	else if (WeaponOf(inv_index) != WEAPON_NONE)
		what = EquipWeapon(inv_index, WeaponOf(inv_index));
	else if (inv_index >= INV_WATERSKIN1_EMPTY_ITEM && inv_index <= INV_WATERSKIN2_5_ITEM)
		ExchangeWaterskins(inv_index);
	if (what && T4P_GETENV("T4P_DEBUG_CINV"))
		fprintf(stderr, "CINV_USE: gc=%u item %d: %s (state %d, gun_status %d gun_type %d request %d, water %d, flares %d)\n",
		        (uint32_t)GlobalCounter, inv_index, what, (int32_t)lara_item->current_anim_state, (int32_t)lara.gun_status,
		        (int32_t)lara.gun_type, (int32_t)lara.request_gun_type, (int32_t)lara.water_status, (int32_t)lara.num_flares);
}

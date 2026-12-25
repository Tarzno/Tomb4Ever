#include "../../tomb4/pch.h"

#include "../../game/lara.h"
#include "../../game/objects.h"
#include "../../specific/function_stubs.h"
#include "../../game/health.h"
#include "t4plus_inventory.h"
#include "../../game/control.h"
#include "t4plus_objects.h"

// Lara holds a weapon she no longer carries: put it away. "Carried" is the
// PRESENT bit - TRNG's inventory routine takes a weapon by clearing that bit
// alone and leaves the ammunition-type and lasersight bits (log 758).
void T4PlusSetValidLaraGunType() {
	bool clear_current_weapon = false;

	switch (lara.gun_type) {
		case WEAPON_PISTOLS:
			if (!(lara.pistols_type_carried & W_PRESENT)) {
				lara.last_gun_type = lara.request_gun_type = lara.gun_type = WEAPON_NONE;
				if (lara.holster == T4PlusGetLaraHolstersPistolsSlotID()) {
					lara.holster = T4PlusGetLaraHolstersSlotID();
				}

				clear_current_weapon = true;
			}
			break;
		case WEAPON_REVOLVER:
			if (!(lara.sixshooter_type_carried & W_PRESENT)) {
				lara.last_gun_type = lara.request_gun_type = lara.gun_type = WEAPON_NONE;
				lara.weapon_item = NO_ITEM;
				if (lara.holster == T4PlusGetLaraHolstersRevolverSlotID()) {
					lara.holster = T4PlusGetLaraHolstersSlotID();
				}

				clear_current_weapon = true;
			}
			break;
		case WEAPON_UZI:
			if (!(lara.uzis_type_carried & W_PRESENT)) {
				lara.last_gun_type = lara.request_gun_type = lara.gun_type = WEAPON_NONE;
				if (lara.holster == T4PlusGetLaraHolstersUzisSlotID()) {
					lara.holster = T4PlusGetLaraHolstersSlotID();
				}

				clear_current_weapon = true;
			}
			break;
		case WEAPON_SHOTGUN:
			if (!(lara.shotgun_type_carried & W_PRESENT)) {
				lara.last_gun_type = lara.request_gun_type = lara.gun_type = WEAPON_NONE;
				if (lara.back_gun == T4PlusGetShotgunAnimSlotID()) {
					lara.back_gun = 0;
				}

				clear_current_weapon = true;
			}
			break;
		case WEAPON_GRENADE:
			if (!(lara.grenade_type_carried & W_PRESENT)) {
				lara.last_gun_type = lara.request_gun_type = lara.gun_type = WEAPON_NONE;
				if (lara.back_gun == T4PlusGetGrenadeGunAnimSlotID()) {
					lara.back_gun = 0;
				}

				clear_current_weapon = true;
			}
			break;
		case WEAPON_CROSSBOW:
			if (!(lara.crossbow_type_carried & W_PRESENT)) {
				lara.last_gun_type = lara.request_gun_type = lara.gun_type = WEAPON_NONE;
				if (lara.back_gun == T4PlusGetCrossbowAnimSlotID()) {
					lara.back_gun = 0;
				}

				clear_current_weapon = true;
			}
			break;
		default:
			break;
	}

	if (clear_current_weapon) {
		if (lara.gun_status == LG_READY || lara.gun_status == LG_DRAW_GUNS || lara.gun_status == LG_UNDRAW_GUNS) {
			lara.gun_status = LG_NO_ARMS;
		}

		lara.weapon_item = NO_ITEM;

		lara.mesh_ptrs[LM_RHAND] = meshes[objects[T4PlusGetLaraSlotID()].mesh_index + LM_RHAND * 2];
		lara.mesh_ptrs[LM_LHAND] = meshes[objects[T4PlusGetLaraSlotID()].mesh_index + LM_LHAND * 2];

		lara.left_arm.frame_number = 0;
		lara.right_arm.frame_number = 0;
		lara.target = 0;
		lara.right_arm.lock = 0;
		lara.left_arm.lock = 0;
	}
}

// TODO: there may be some missing types still needing support

int32_t T4PlusGetInventoryCount(int16_t object_number) {
	if (object_number >= PUZZLE_ITEM1_COMBO1 && object_number <= PUZZLE_ITEM8_COMBO2)
		return (lara.puzzleitemscombo >> (object_number - PUZZLE_ITEM1_COMBO1)) & 1;
	else if (object_number >= PUZZLE_ITEM1 && object_number <= PUZZLE_ITEM12)
		return lara.puzzleitems[object_number - PUZZLE_ITEM1];
	else if (object_number >= KEY_ITEM1_COMBO1 && object_number <= KEY_ITEM8_COMBO2)
		return (lara.keyitemscombo >> (object_number - KEY_ITEM1_COMBO1)) & 1;
	else if (object_number >= KEY_ITEM1 && object_number <= KEY_ITEM12)
		return (lara.keyitems >> (object_number - KEY_ITEM1)) & 1;
	else if (object_number >= PICKUP_ITEM1_COMBO1 && object_number <= PICKUP_ITEM4_COMBO2)
		return (lara.pickupitemscombo >> (object_number - PICKUP_ITEM1_COMBO1)) & 1;
	else if (object_number >= PICKUP_ITEM1 && object_number <= PICKUP_ITEM4)
		return (lara.pickupitems >> (object_number - PICKUP_ITEM1)) & 1;
	else if (object_number >= QUEST_ITEM1 && object_number <= QUEST_ITEM6)
		return (lara.questitems >> (object_number - QUEST_ITEM1)) & 1;
	else if (object_number == CROWBAR_ITEM)
		return lara.crowbar;
	else if (object_number == PISTOLS_ITEM)
		return lara.pistols_type_carried;
	else if (object_number == PISTOLS_AMMO_ITEM)
		return lara.num_pistols_ammo;
	else if (object_number == SHOTGUN_ITEM)
		return lara.shotgun_type_carried;
	else if (object_number == SHOTGUN_AMMO1_ITEM)
		return lara.num_shotgun_ammo1;
	else if (object_number == SHOTGUN_AMMO2_ITEM)
		return lara.num_shotgun_ammo2;
	else if (object_number == SIXSHOOTER_ITEM)
		return lara.sixshooter_type_carried;
	else if (object_number == SIXSHOOTER_AMMO_ITEM)
		return lara.num_revolver_ammo;
	else if (object_number == UZI_ITEM)
		return lara.uzis_type_carried;
	else if (object_number == UZI_AMMO_ITEM)
		return lara.num_uzi_ammo;
	else if (object_number == CROSSBOW_ITEM)
		return lara.crossbow_type_carried;
	else if (object_number == CROSSBOW_AMMO1_ITEM)
		return lara.num_crossbow_ammo1;
	else if (object_number == CROSSBOW_AMMO2_ITEM)
		return lara.num_crossbow_ammo2;
	else if (object_number == CROSSBOW_AMMO3_ITEM)
		return lara.num_crossbow_ammo3;
	else if (object_number == GRENADE_GUN_ITEM)
		return lara.grenade_type_carried;
	else if (object_number == GRENADE_GUN_AMMO1_ITEM)
		return lara.num_grenade_ammo1;
	else if (object_number == GRENADE_GUN_AMMO2_ITEM)
		return lara.num_grenade_ammo2;
	else if (object_number == GRENADE_GUN_AMMO3_ITEM)
		return lara.num_grenade_ammo3;
	else if (object_number == SMALLMEDI_ITEM)
		return lara.num_small_medipack;
	else if (object_number == BIGMEDI_ITEM)
		return lara.num_large_medipack;
	else if (object_number == FLARE_ITEM)
		return lara.num_flares;
	else if (object_number == FLARE_INV_ITEM)
		return lara.num_flares;
	else if (object_number == LASERSIGHT_ITEM)
		return lara.lasersight;
	else if (object_number == BINOCULARS_ITEM)
		return lara.binoculars;
	else if (object_number == WATERSKIN1_EMPTY)
		return lara.small_water_skin == 1;
	else if (object_number == WATERSKIN1_1)
		return lara.small_water_skin == 2;
	else if (object_number == WATERSKIN1_2)
		return lara.small_water_skin == 3;
	else if (object_number == WATERSKIN1_3)
		return lara.small_water_skin == 4;
	else if (object_number == WATERSKIN2_EMPTY)
		return lara.big_water_skin == 1;
	else if (object_number == WATERSKIN2_1)
		return lara.big_water_skin == 2;
	else if (object_number == WATERSKIN2_2)
		return lara.big_water_skin == 3;
	else if (object_number == WATERSKIN2_3)
		return lara.big_water_skin == 4;
	else if (object_number == WATERSKIN2_4)
		return lara.big_water_skin == 5;
	else if (object_number == WATERSKIN2_5)
		return lara.big_water_skin == 6;
	else if (object_number == EXAMINE1)
		return lara.examine1;
	else if (object_number == EXAMINE2)
		return lara.examine2;
	else if (object_number == EXAMINE3)
		return lara.examine3;
	else
		Log(0, "T4PlusGetInventoryCount: unimplemented inventory item type (object slot %d)!", (int32_t)object_number);

	return 0;
}

// A waterskin slot is ONE FILL LEVEL of its skin (`level` 1 = empty, 4 / 6 =
// full), as the getter above reads it and as the stock pickup writes it
// (DEL_picked_up_object: WATERSKIN1_EMPTY -> 1). Until log 985 the setter
// stored the count itself as the fill, so "one WATERSKIN1_3" gave Lara an EMPTY
// small skin and "none" took away whichever skin she held. Now a count above 0
// puts the skin at this level (Lara holds one skin of each size, so it replaces
// the one she had) and 0 takes it away only while it is at this level: a skin
// at another level is another item, which this call does not name. TRNG's own
// routine (trng_inventory.cpp, the DLL's) takes the skin at any level; it serves
// the TRNG games and is not this one. No installed game reaches this branch:
// FURR has its own SET_WATERSKIN1/2 and no manifest names a waterskin.
static void T4PlusSetWaterskinCount(uint8_t *field, int32_t level, int32_t count) {
	if (count > 0)
		*field = (uint8_t)level;
	else if (*field == level)
		*field = 0;
}

void T4PlusSetInventoryCount(int16_t object_number, int32_t count, bool update_weapon_state) {
	// T4P_DEBUG_INVENTORY_TRACE - one line per grant/removal, naming the object
	// SLOT and the new count. This is the general form of the pistol trace below;
	// it is what turns "the level gave Lara something" into "the level gave Lara
	// slot 253", which is the question every inventory-id bug has come down to.
	if (T4P_GETENV("T4P_DEBUG_INVENTORY_TRACE")) {
		fprintf(stderr, "INVSET: slot=%d count=%d gc=%u\n",
		        (int32_t)object_number, count, (uint32_t)GlobalCounter);
		fflush(stderr);
	}
	if (T4P_GETENV("T4P_DEBUG_PISTOL_TRACE") && (object_number == PISTOLS_ITEM || object_number == PISTOLS_AMMO_ITEM)) {
		fprintf(stderr, "PISTOL_TRACE: T4PlusSetInventoryCount(object=%d, count=%d) gc=%u\n",
		        object_number, count, (uint32_t)GlobalCounter);
		fflush(stderr);
	}
	if (object_number >= PUZZLE_ITEM1_COMBO1 && object_number <= PUZZLE_ITEM8_COMBO2) {
		if (count)
			lara.puzzleitemscombo |= (1 << (object_number - PUZZLE_ITEM1_COMBO1));
		else
			lara.puzzleitemscombo &= ~(1 << (object_number - PUZZLE_ITEM1_COMBO1));
	} else if (object_number >= PUZZLE_ITEM1 && object_number <= PUZZLE_ITEM12) {
		lara.puzzleitems[object_number - PUZZLE_ITEM1] = count;
	} else if (object_number >= KEY_ITEM1_COMBO1 && object_number <= KEY_ITEM8_COMBO2) {
		if (count)
			lara.keyitemscombo |= (1 << (object_number - KEY_ITEM1_COMBO1));
		else
			lara.keyitemscombo &= ~(1 << (object_number - KEY_ITEM1_COMBO1));
	} else if (object_number >= KEY_ITEM1 && object_number <= KEY_ITEM12) {
		if (count)
			lara.keyitems |= (1 << (object_number - KEY_ITEM1));
		else
			lara.keyitems &= ~(1 << (object_number - KEY_ITEM1));
	} else if (object_number >= PICKUP_ITEM1_COMBO1 && object_number <= PICKUP_ITEM4_COMBO2) {
		if (count)
			lara.pickupitemscombo |= (1 << (object_number - PICKUP_ITEM1_COMBO1));
		else
			lara.pickupitemscombo &= ~(1 << (object_number - PICKUP_ITEM1_COMBO1));
	} else if (object_number >= PICKUP_ITEM1 && object_number <= PICKUP_ITEM4) {
		if (count)
			lara.pickupitems |= (1 << (object_number - PICKUP_ITEM1));
		else
			lara.pickupitems &= ~(1 << (object_number - PICKUP_ITEM1));
	} else if (object_number >= QUEST_ITEM1 && object_number <= QUEST_ITEM6) {
		if (count)
			lara.questitems |= (1 << (object_number - QUEST_ITEM1));
		else
			lara.questitems &= ~(1 << (object_number - QUEST_ITEM1));
	} else if (object_number == CROWBAR_ITEM)
		lara.crowbar = count;
	else if (object_number == PISTOLS_ITEM) {
		lara.pistols_type_carried = count;

		// Pistols never run dry once Lara owns them - the real floor pickup
		// (DEL_picked_up_object's PISTOLS_ITEM case, newinv.cpp) always pairs
		// granting the weapon with resetting ammo to -1 (unlimited), every
		// time, unconditionally. Without the same pairing here, a grant of
		// pistols through this routine instead of a floor pickup leaves
		// whatever ammo carried forward from an earlier level in place - which
		// can be 0 (log 435). (In log 435 the TRNG inventory flipeffects 47-50
		// and Equipment= came here; since logs 758 / 759 they go through TRNG's
		// own routine, trng_inventory.cpp. The callers left are a manifest's
		// equipment entry, FURR and T4P_DEBUG_GRANT_SLOT - log 985.)
		if (count) {
			lara.num_pistols_ammo = -1;
		}
	}
	else if (object_number == PISTOLS_AMMO_ITEM)
		lara.num_pistols_ammo = count;
	else if (object_number == SHOTGUN_ITEM)
		lara.shotgun_type_carried = count;
	else if (object_number == SHOTGUN_AMMO1_ITEM)
		lara.num_shotgun_ammo1 = count;
	else if (object_number == SHOTGUN_AMMO2_ITEM)
		lara.num_shotgun_ammo2 = count;
	else if (object_number == SIXSHOOTER_ITEM)
		lara.sixshooter_type_carried = count;
	else if (object_number == SIXSHOOTER_AMMO_ITEM)
		lara.num_revolver_ammo = count;
	else if (object_number == UZI_ITEM)
		lara.uzis_type_carried = count;
	else if (object_number == UZI_AMMO_ITEM)
		lara.num_uzi_ammo = count;
	else if (object_number == CROSSBOW_ITEM)
		lara.crossbow_type_carried = count;
	else if (object_number == CROSSBOW_AMMO1_ITEM)
		lara.num_crossbow_ammo1 = count;
	else if (object_number == CROSSBOW_AMMO2_ITEM)
		lara.num_crossbow_ammo2 = count;
	else if (object_number == CROSSBOW_AMMO3_ITEM)
		lara.num_crossbow_ammo3 = count;
	else if (object_number == GRENADE_GUN_ITEM)
		lara.grenade_type_carried = count;
	else if (object_number == GRENADE_GUN_AMMO1_ITEM)
		lara.num_grenade_ammo1 = count;
	else if (object_number == GRENADE_GUN_AMMO2_ITEM)
		lara.num_grenade_ammo2 = count;
	else if (object_number == GRENADE_GUN_AMMO3_ITEM)
		lara.num_grenade_ammo3 = count;
	else if (object_number == SMALLMEDI_ITEM)
		lara.num_small_medipack = count;
	else if (object_number == BIGMEDI_ITEM)
		lara.num_large_medipack = count;
	else if (object_number == FLARE_ITEM)
		lara.num_flares = count;
	else if (object_number == FLARE_INV_ITEM)
		lara.num_flares = count;
	else if (object_number == LASERSIGHT_ITEM) {
		lara.lasersight = count > 0 ? 1 : 0;
	} else if (object_number == BINOCULARS_ITEM) {
		lara.binoculars = count > 0 ? 1 : 0;
	} else if (object_number >= WATERSKIN1_EMPTY && object_number <= WATERSKIN1_3) {
		T4PlusSetWaterskinCount(&lara.small_water_skin, object_number - WATERSKIN1_EMPTY + 1, count);
	} else if (object_number >= WATERSKIN2_EMPTY && object_number <= WATERSKIN2_5) {
		T4PlusSetWaterskinCount(&lara.big_water_skin, object_number - WATERSKIN2_EMPTY + 1, count);
	} else if (object_number == EXAMINE1)
		lara.examine1 = count;
	else if (object_number == EXAMINE2)
		lara.examine2 = count;
	else if (object_number == EXAMINE3)
		lara.examine3 = count;
	else
		Log(0, "T4PlusSetInventoryCount: unimplemented inventory item type (object slot %d, count %d)!", (int32_t)object_number, count);

	if (update_weapon_state)
		T4PlusSetValidLaraGunType();
}

void T4ShowObjectPickup(int32_t object_number, int16_t displayable_lifetime, bool show_name, int16_t inv_index) {
	for (int32_t i = 0; i < MAX_PICKUP_DISPLAYABLE_COUNT; i++) {
		DISPLAYPU *pu = &pickups[i];

		if (pu->life < 0) {
			pu->life = displayable_lifetime;
			pu->object_number = object_number;
			pu->show_name = show_name;
			pu->inv_index = inv_index;
			break;
		}
	}
}
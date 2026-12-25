#include "../../tomb4/pch.h"

#include "trng_inventory.h"
#include "trng_script_parser.h"
#include "trng.h"
#include "trng_add_effect.h"
#include "trng_progressive_action.h"
#include "trng_triggergroup.h"
#include "trng_harpoon.h"
#include "trng_env_condition.h"
#include "../gameflow.h"
#include "../../specific/input.h"   // input (log 1223)
#include "../lara.h"
#include "../objects.h"
#include "../control.h"
#include "../draw.h"
#include "../tomb4fx.h"   // TriggerGunShell
#include "../../specific/3dmath.h"
#include "../../tomb4/tomb4plus/t4plus_inventory.h"
#include "trng_flep_patches.h"

// ---------------------------------------------------------------------------
// TRNG's inventory-item routine - Tomb_NextGeneration.dll 0x1003a063
// (slot, operation, value), log 758.
//
// A switch on the slot (byte map 0x1003a688, table 0x1003a5fc, slots 175..372)
// hands each inventory item to one of two helpers with the OFFSET of its field
// in tomb4's inventory block (lara.pistols_type_carried is offset 0) and, for
// an item that is one bit of a field, the bit number:
//
//   0x10039c8d  8-bit fields     0x10039e4e  16-bit fields
//
// Each helper has two operation tables. With no bit number ("whole field"):
//   0 get   1 set = value   2 add 1   3 subtract 1 unless 0   4 as 1   5 as 0
// With a bit number:
//   0 test  1 value ? on : off   2 on   3 off
// and operations 4 / 5 always take the whole-field path.
//
// What follows from the slot table:
//   - a WEAPON, the lasersight and the binoculars are BIT 0 of their byte.
//     "One more" of a weapon Lara holds changes nothing; "none" takes the
//     weapon and leaves its ammunition-type and lasersight bits alone;
//   - puzzle items, the examine items and the crowbar are byte COUNTERS;
//   - puzzle / key / pickup combos, keys, pickups, quest items and the three
//     clockwork-beetle states are bits;
//   - medipacks, flares and ammunition are 16-bit counters. The two shotgun
//     fields (offsets 0x33, 0x35) count in units of six: get divides by 6, set
//     multiplies, add / subtract move by 6 (subtract empties a count below 6);
//   - a 16-bit SET takes its value as a SIGNED BYTE (`movsx`), so 255 writes
//     -1 (unlimited) and 128..254 write a negative count;
//   - in the DLL a counter of -1 (unlimited) is not special: "one less" makes it
//     -2, "one more" makes it 0, "set to -1" leaves -6 shotgun shells (which the
//     inventory shows as "-1 x" and the next box ends) and unlimited shells read
//     0, "she has none"; a byte counter at 255 wraps to 0. ERRORS of the original,
//     corrected by the port's ruling (log 1246, which brought
//     flipeffect 412, "an infinite supply"): -1 stays -1, -1 shells are -1, 255
//     stays 255 when one is added. One less than 255 pieces is 254;
//   - a waterskin slot stands for one fill level of its skin (see below).
// Every other slot (the torch, FLARE_INV_ITEM, the load/save items ...) is the
// default case: nothing happens and the result is 0.
// ---------------------------------------------------------------------------

template <typename T>
static int32_t ng_inv_counter(T *field, int32_t op, int32_t value, bool is_word, bool shotgun) {
	switch (op) {
		case NG_INV_OP_GET:
		case NG_INV_OP_GET_FIELD:
			if (!is_word)
				return (uint8_t)*field;
			if (shotgun && (int16_t)*field != -1)
				return (uint16_t)((int16_t)*field / 6);
			return (uint16_t)*field;
		case NG_INV_OP_SET:
		case NG_INV_OP_SET_FIELD:
			if (!is_word)
				*field = (T)(uint8_t)value;
			else if (shotgun && (int8_t)value != -1)
				*field = (T)(int16_t)((int8_t)value * 6);
			else
				*field = (T)(int16_t)(int8_t)value;
			return 0;
		case NG_INV_OP_ADD:
			if (!is_word) {
				if ((uint8_t)*field != 255)
					*field = (T)(uint8_t)((uint8_t)*field + 1);
			} else if ((int16_t)*field != -1) {
				*field = (T)(int16_t)((int16_t)*field + (shotgun ? 6 : 1));
			}
			return 0;
		case NG_INV_OP_REMOVE:
			if (!is_word) {
				if ((uint8_t)*field != 0)
					*field = (T)(uint8_t)((uint8_t)*field - 1);
			} else if ((int16_t)*field == -1) {
				return 0;
			} else if (shotgun) {
				if ((int16_t)*field < 6)
					*field = 0;
				else
					*field = (T)(int16_t)((int16_t)*field - 6);
			} else if ((int16_t)*field != 0) {
				*field = (T)(int16_t)((int16_t)*field - 1);
			}
			return 0;
	}
	return 0;
}

template <typename T>
static int32_t ng_inv_bit(T *field, int32_t bit, int32_t op, int32_t value, bool is_word) {
	// Operations 4 and 5 drop the bit number (both helpers open with it).
	if (op == NG_INV_OP_SET_FIELD || op == NG_INV_OP_GET_FIELD)
		return ng_inv_counter(field, op, value, is_word, false);

	const T mask = (T)(1 << bit);

	switch (op) {
		case NG_INV_OP_GET:
			return (*field & mask) ? 1 : 0;
		case NG_INV_OP_SET:
			// Both helpers test the low BYTE of the value.
			if ((uint8_t)value)
				*field = (T)(*field | mask);
			else
				*field = (T)(*field & ~mask);
			return 0;
		case NG_INV_OP_ADD:
			*field = (T)(*field | mask);
			return 0;
		case NG_INV_OP_REMOVE:
			*field = (T)(*field & ~mask);
			return 0;
	}
	return 0;
}

// A waterskin slot is one fill level `level` (1 = empty skin) of the byte that
// holds the skin (0x1003a249 small, 0x1003a315 large; tables 0x1003a74e /
// 0x1003a766): get = "the skin is at this level", set = value ? this level :
// no skin, add = this level, remove = no skin - whatever level it was at.
static int32_t ng_inv_waterskin(uint8_t *field, int32_t level, int32_t op, int32_t value) {
	switch (op) {
		case NG_INV_OP_GET:
		case NG_INV_OP_GET_FIELD:
			return *field == level ? 1 : 0;
		case NG_INV_OP_SET:
		case NG_INV_OP_SET_FIELD:
			*field = (int8_t)value ? (uint8_t)level : 0;
			return 1;
		case NG_INV_OP_ADD:
			*field = (uint8_t)level;
			return 1;
		case NG_INV_OP_REMOVE:
			*field = 0;
			return 1;
	}
	return 1;
}

static int32_t ng_inv_dispatch(int32_t slot, int32_t op, int32_t value) {
	if (slot >= PUZZLE_ITEM1 && slot <= PUZZLE_ITEM12)
		return ng_inv_counter(&lara.puzzleitems[slot - PUZZLE_ITEM1], op, value, false, false);
	if (slot >= PUZZLE_ITEM1_COMBO1 && slot <= PUZZLE_ITEM8_COMBO2)
		return ng_inv_bit(&lara.puzzleitemscombo, slot - PUZZLE_ITEM1_COMBO1, op, value, true);
	if (slot >= KEY_ITEM1 && slot <= KEY_ITEM12)
		return ng_inv_bit(&lara.keyitems, slot - KEY_ITEM1, op, value, true);
	if (slot >= KEY_ITEM1_COMBO1 && slot <= KEY_ITEM8_COMBO2)
		return ng_inv_bit(&lara.keyitemscombo, slot - KEY_ITEM1_COMBO1, op, value, true);
	// Pickups, pickup combos and quest items go through the 8-BIT helper
	// (their bits all sit in the low byte); the port's fields are 16 bits wide,
	// so operate on the low byte and keep the high one.
	if ((slot >= PICKUP_ITEM1 && slot <= PICKUP_ITEM4) ||
	        (slot >= PICKUP_ITEM1_COMBO1 && slot <= PICKUP_ITEM4_COMBO2) ||
	        (slot >= QUEST_ITEM1 && slot <= QUEST_ITEM6)) {
		uint16_t *field;
		int32_t bit;
		if (slot >= QUEST_ITEM1) {
			field = (uint16_t*)&lara.questitems;
			bit = slot - QUEST_ITEM1;
		} else if (slot >= PICKUP_ITEM1_COMBO1) {
			field = &lara.pickupitemscombo;
			bit = slot - PICKUP_ITEM1_COMBO1;
		} else {
			field = &lara.pickupitems;
			bit = slot - PICKUP_ITEM1;
		}
		uint8_t low = (uint8_t)(*field & 0xFF);
		const int32_t result = ng_inv_bit(&low, bit, op, value, false);
		*field = (uint16_t)((*field & 0xFF00) | low);
		return result;
	}
	if (slot >= EXAMINE1 && slot <= EXAMINE3) {
		int8_t *field = slot == EXAMINE1 ? &lara.examine1 : slot == EXAMINE2 ? &lara.examine2 : &lara.examine3;
		return ng_inv_counter(field, op, value, false, false);
	}
	if (slot >= CLOCKWORK_BEETLE && slot <= CLOCKWORK_BEETLE_COMBO2)
		return ng_inv_bit(&lara.mechanical_scarab, slot - CLOCKWORK_BEETLE, op, value, false);
	if (slot >= WATERSKIN1_EMPTY && slot <= WATERSKIN1_3)
		return ng_inv_waterskin(&lara.small_water_skin, slot - WATERSKIN1_EMPTY + 1, op, value);
	if (slot >= WATERSKIN2_EMPTY && slot <= WATERSKIN2_5)
		return ng_inv_waterskin(&lara.big_water_skin, slot - WATERSKIN2_EMPTY + 1, op, value);

	switch (slot) {
		case CROWBAR_ITEM:           return ng_inv_counter(&lara.crowbar, op, value, false, false);

		case PISTOLS_ITEM:           return ng_inv_bit(&lara.pistols_type_carried, 0, op, value, false);
		case UZI_ITEM:               return ng_inv_bit(&lara.uzis_type_carried, 0, op, value, false);
		case SHOTGUN_ITEM:           return ng_inv_bit(&lara.shotgun_type_carried, 0, op, value, false);
		case CROSSBOW_ITEM:          return ng_inv_bit(&lara.crossbow_type_carried, 0, op, value, false);
		case GRENADE_GUN_ITEM:       return ng_inv_bit(&lara.grenade_type_carried, 0, op, value, false);
		case SIXSHOOTER_ITEM:        return ng_inv_bit(&lara.sixshooter_type_carried, 0, op, value, false);
		case LASERSIGHT_ITEM:        return ng_inv_bit(&lara.lasersight, 0, op, value, false);
		case BINOCULARS_ITEM:        return ng_inv_bit(&lara.binoculars, 0, op, value, false);

		case PISTOLS_AMMO_ITEM:      return ng_inv_counter(&lara.num_pistols_ammo, op, value, true, false);
		case UZI_AMMO_ITEM:          return ng_inv_counter(&lara.num_uzi_ammo, op, value, true, false);
		case SHOTGUN_AMMO1_ITEM:     return ng_inv_counter(&lara.num_shotgun_ammo1, op, value, true, true);
		case SHOTGUN_AMMO2_ITEM:     return ng_inv_counter(&lara.num_shotgun_ammo2, op, value, true, true);
		case CROSSBOW_AMMO1_ITEM:    return ng_inv_counter(&lara.num_crossbow_ammo1, op, value, true, false);
		case CROSSBOW_AMMO2_ITEM:    return ng_inv_counter(&lara.num_crossbow_ammo2, op, value, true, false);
		case CROSSBOW_AMMO3_ITEM:    return ng_inv_counter(&lara.num_crossbow_ammo3, op, value, true, false);
		case GRENADE_GUN_AMMO1_ITEM: return ng_inv_counter(&lara.num_grenade_ammo1, op, value, true, false);
		case GRENADE_GUN_AMMO2_ITEM: return ng_inv_counter(&lara.num_grenade_ammo2, op, value, true, false);
		case GRENADE_GUN_AMMO3_ITEM: return ng_inv_counter(&lara.num_grenade_ammo3, op, value, true, false);
		case SIXSHOOTER_AMMO_ITEM:   return ng_inv_counter(&lara.num_revolver_ammo, op, value, true, false);
		case BIGMEDI_ITEM:           return ng_inv_counter(&lara.num_large_medipack, op, value, true, false);
		case SMALLMEDI_ITEM:         return ng_inv_counter(&lara.num_small_medipack, op, value, true, false);
		case FLARE_ITEM:             return ng_inv_counter(&lara.num_flares, op, value, true, false);
	}

	return 0;
}

int32_t NGInventoryItemOp(int32_t slot, int32_t op, int32_t value) {
	const bool reads = op == NG_INV_OP_GET || op == NG_INV_OP_GET_FIELD;
	const int8_t pistols_before = lara.pistols_type_carried;
	const int32_t result = ng_inv_dispatch(slot, op, value) & 0xFFFF;

	if (!reads) {
		if (T4P_GETENV("T4P_DEBUG_INVENTORY_TRACE")) {
			fprintf(stderr, "INVOP: slot=%d op=%d value=%d -> now %d gc=%u\n", slot, op, value,
			        ng_inv_dispatch(slot, NG_INV_OP_GET, 0) & 0xFFFF, (uint32_t)GlobalCounter);
			fflush(stderr);
		}

		// Two things the port has always done after a TRNG inventory change
		// and keeps (they are ours, not the DLL's): pistols that ARRIVE this
		// way come with their unlimited ammunition, as a floor pickup's do
		// (log 435 - a count carried over from an earlier level can be 0), and
		// a weapon taken out of Lara's hands is put away.
		if (slot == PISTOLS_ITEM && !(pistols_before & W_PRESENT) && (lara.pistols_type_carried & W_PRESENT))
			lara.num_pistols_ammo = -1;

		T4PlusSetValidLaraGunType();
	}

	return result;
}

// ---------------------------------------------------------------------------
// Equipment= - Tomb_NextGeneration.dll 0x1003a8ea, called once from the level
// initialisation (0x100b41b8), log 759.
//
// The script reader (0x100735f0) keeps up to 100 records of {slot, amount};
// the routine reads the amount as ONE BYTE and hands each record to the
// inventory routine above:
//   - one of the six weapon slots: the WHOLE byte is written (operation 4) -
//     present bit, lasersight and the loaded ammunition as the manual's LOAD_
//     flags give them - and when none of the three ammunition bits (0x38) is
//     in the amount, the first type is loaded (`or 8`). `Equipment=
//     SHOTGUN_ITEM, 1` is therefore 9, and `..., 0` is 8: no weapon;
//   - every other slot: operation 1, "set" - a counter takes the amount as a
//     signed byte (shotgun shells times six), a bit is on for any amount but
//     0, and a slot the routine does not know (FLARE_INV_ITEM, the compass)
//     does nothing.
// Until this log the amount went into the weapon's byte as it was, so a
// weapon given with a bare 1 had no ammunition type loaded and the engine's
// "else" case chose for it - the LAST type. Installed weapon records: Kitten's
// shotgun (level 1) and Mists of Avalon's pistols (levels 1 and 5).
// ---------------------------------------------------------------------------
void NGApplyEquipment(int32_t slot, int32_t amount) {
	int32_t value = amount & 0xFF;
	int32_t op = NG_INV_OP_SET;

	switch (slot) {
		case PISTOLS_ITEM:
		case UZI_ITEM:
		case SHOTGUN_ITEM:
		case CROSSBOW_ITEM:
		case GRENADE_GUN_ITEM:
		case SIXSHOOTER_ITEM:
			if (!(value & (W_AMMO1 | W_AMMO2 | W_AMMO3)))
				value |= W_AMMO1;
			op = NG_INV_OP_SET_FIELD;
			break;
	}

	NGInventoryItemOp(slot, op, value);
}

// ---------------------------------------------------------------------------
// Pickup amounts for weapons and ammunition (log 779).
//
// tomb4's pickup routine (0x43E380) adds a fixed number of shots for each
// weapon and each box. TRNG makes every one of those numbers the level's:
//
//   * At every level load it WRITES its record's two amounts into the routine
//     (1.3.0.7 0x100b993a .. 0x100b9a36, 1.2.2.6 0x1008d7fd ..): one BYTE into
//     the operand of each `add word [counter], imm8` - which the processor
//     sign-extends, so an amount of 128..255 SUBTRACTS - and one WORD into the
//     `mov word [pistol ammunition], imm16` of the pistols.
//   * Four boxes share their `add` with the weapon in the stock routine (uzi,
//     normal shotgun shells, normal crossbow bolts, revolver bullets). Numeric
//     patch 0x76 at 0x43E563 (1.3.0.7 0x100ca712) takes those four out and
//     adds the record's `Pickup` as a whole word - and gives PISTOL
//     ammunition a case too, which tomb4 does not have.
//
// The record's defaults (0x100ba875 .. 0x100ba935, the same numbers in
// 1.2.2.6) are tomb4's amounts with ONE exception: a box of normal grenades
// gives 10 where tomb4 gives 4. The reader (0x100698ca) keeps an amount the
// script leaves IGNORE, turns any other negative one into -1 and multiplies a
// shotgun's by six (a shot uses six units).
//
// Under ClassicInventory none of this is reached: the plugin replaces the
// routine (NGCinvPickedUpObject runs first).
enum {
	NG_AMMO_PISTOLS, NG_AMMO_REVOLVER, NG_AMMO_SHOTGUN1, NG_AMMO_SHOTGUN2, NG_AMMO_UZI,
	NG_AMMO_CROSSBOW1, NG_AMMO_CROSSBOW2, NG_AMMO_CROSSBOW3,
	NG_AMMO_GRENADE1, NG_AMMO_GRENADE2, NG_AMMO_GRENADE3, NG_AMMO_KINDS
};

struct NG_AMMO_PICKUP {
	int16_t box;        // StrCustAmmo::Pickup (+4)
	int16_t gift;       // StrCustAmmo::PickupRegalo (+6) - what the WEAPON brings
	int16_t explosion;  // StrCustAmmo::DamageEsplosivo (+8) - DamageForExplosion
	int16_t speed;      // StrCustAmmo::Speed (+0xc)
	int16_t gravity;    // StrCustAmmo::Gravity (+0xe); -1 = leave the projectile as tomb4 launched it
	// Log 781. The DLL's defaults (0x100ba956 ..): no flags, IGNORE everywhere else.
	uint16_t flags = 0;      // StrCustAmmo::Flags (+0), AMMO_...
	int16_t extra = -1;      // StrCustAmmo::Extra (+0x14)
	int16_t tg_hit = -1;     // StrCustAmmo::IdTriggerHitEnemy (+0xa)
	int16_t add_effect = -1; // StrCustAmmo::IdAddEffect (+0x10)
	int16_t tg_end = -1;     // StrCustAmmo::IdTriggerAtEnd (+0x12)
};

#define NG_AMMO_SET_GRENADE_TIMER 0x0008

// 0x100ba875 .. 0x100bac40. The three flight fields exist for the grenades
// and the bolts only; the other records never have them read.
static const NG_AMMO_PICKUP ng_ammo_pickup_defaults[NG_AMMO_KINDS] = {
	{ -1, -1, 0, 0, -1 },    // pistols
	{ 6, 6, 0, 0, -1 },      // revolver
	{ 36, 36, 0, 0, -1 },    // normal shotgun shells
	{ 36, 0, 0, 0, -1 },     // wide shotgun shells (no weapon brings them)
	{ 30, 30, 0, 0, -1 },    // uzi
	{ 10, 10, 0, 512, -1 },  // crossbow, CROSSBOW_AMMO1_ITEM
	{ 10, 0, 1, 512, -1 },   // CROSSBOW_AMMO2_ITEM (record +0x18e: the poisoned bolt, "explosion" 1 = its poison)
	{ 10, 0, 30, 512, -1 },  // CROSSBOW_AMMO3_ITEM (record +0x178: the explosive bolt)
	{ 10, 10, 30, 128, -1 }, // normal grenades - tomb4's box gives 4
	{ 4, 0, 30, 128, -1 },   // GRENADE_GUN_AMMO2_ITEM
	{ 4, 0, 0, 128, -1 },    // GRENADE_GUN_AMMO3_ITEM
};

static NG_AMMO_PICKUP ng_ammo_pickup[MAX_NG_LEVELS][NG_AMMO_KINDS];
static bool ng_ammo_pickup_ready = false;

void NGResetAmmoPickups() {
	for (int32_t level = 0; level < MAX_NG_LEVELS; level++) {
		memcpy(ng_ammo_pickup[level], ng_ammo_pickup_defaults, sizeof(ng_ammo_pickup_defaults));
	}
	ng_ammo_pickup_ready = true;
}

// The reader's slot table (0x10069c12).
static int32_t NGAmmoKindForSlot(int32_t ammo_slot) {
	switch (ammo_slot) {
		case PISTOLS_AMMO_ITEM:      return NG_AMMO_PISTOLS;
		case UZI_AMMO_ITEM:          return NG_AMMO_UZI;
		case SHOTGUN_AMMO1_ITEM:     return NG_AMMO_SHOTGUN1;
		case SHOTGUN_AMMO2_ITEM:     return NG_AMMO_SHOTGUN2;
		case CROSSBOW_AMMO1_ITEM:    return NG_AMMO_CROSSBOW1;
		case CROSSBOW_AMMO2_ITEM:    return NG_AMMO_CROSSBOW2;
		case CROSSBOW_AMMO3_ITEM:    return NG_AMMO_CROSSBOW3;
		case GRENADE_GUN_AMMO1_ITEM: return NG_AMMO_GRENADE1;
		case GRENADE_GUN_AMMO2_ITEM: return NG_AMMO_GRENADE2;
		case GRENADE_GUN_AMMO3_ITEM: return NG_AMMO_GRENADE3;
		case SIXSHOOTER_AMMO_ITEM:   return NG_AMMO_REVOLVER;
		default:                     return -1;
	}
}

void NGSetAmmoPickup(int32_t level, int32_t ammo_slot, uint16_t shots_for_box, uint16_t shots_with_weapon) {
	if (!ng_ammo_pickup_ready) {
		NGResetAmmoPickups();
	}
	const int32_t kind = NGAmmoKindForSlot(ammo_slot);
	if (kind < 0 || level < 0 || level >= MAX_NG_LEVELS) {
		return;
	}
	const bool shotgun = kind == NG_AMMO_SHOTGUN1 || kind == NG_AMMO_SHOTGUN2;
	NG_AMMO_PICKUP *record = &ng_ammo_pickup[level][kind];
	// 0x10069ac5 / 0x10069b11: IGNORE keeps the value; a negative amount is
	// -1; a shotgun's is multiplied by six, in 16 bits.
	if (shots_for_box != 0xffff) {
		int16_t value = (int16_t)shots_for_box;
		record->box = value < 0 ? -1 : shotgun ? (int16_t)(value * 6) : value;
	}
	if (shots_with_weapon != 0xffff) {
		int16_t value = (int16_t)shots_with_weapon;
		record->gift = value < 0 ? -1 : shotgun ? (int16_t)(value * 6) : value;
	}
}

// `add word [counter], imm8`: the DLL stores the amount's low byte and the
// processor sign-extends it.
static int16_t NGAmmoImm8(int16_t amount) {
	return (int16_t)(int8_t)(amount & 0xff);
}

bool NGPickedUpWeaponOrAmmo(int16_t objnum) {
	if (!ng_script_is_trng) {
		return false;
	}
	if (!ng_ammo_pickup_ready) {
		NGResetAmmoPickups();
	}
	const NG_AMMO_PICKUP *amounts = ng_ammo_pickup[(gfCurrentLevel >= 0 && gfCurrentLevel < MAX_NG_LEVELS) ? gfCurrentLevel : 0];

	int16_t *counter = NULL;
	int16_t add = 0;
	int8_t *weapon = NULL; // set for a weapon: it becomes present with its first ammunition loaded

	switch (objnum) {
		// The weapons: the byte operand of their own `add`.
		case UZI_ITEM:
			weapon = &lara.uzis_type_carried;
			counter = &lara.num_uzi_ammo;
			add = NGAmmoImm8(amounts[NG_AMMO_UZI].gift);
			break;
		case SHOTGUN_ITEM:
			weapon = &lara.shotgun_type_carried;
			counter = &lara.num_shotgun_ammo1;
			add = NGAmmoImm8(amounts[NG_AMMO_SHOTGUN1].gift);
			break;
		case SIXSHOOTER_ITEM:
			weapon = &lara.sixshooter_type_carried;
			counter = &lara.num_revolver_ammo;
			add = NGAmmoImm8(amounts[NG_AMMO_REVOLVER].gift);
			break;
		case CROSSBOW_ITEM:
			weapon = &lara.crossbow_type_carried;
			counter = &lara.num_crossbow_ammo1;
			add = NGAmmoImm8(amounts[NG_AMMO_CROSSBOW1].gift);
			break;
		case GRENADE_GUN_ITEM:
			weapon = &lara.grenade_type_carried;
			counter = &lara.num_grenade_ammo1;
			add = NGAmmoImm8(amounts[NG_AMMO_GRENADE1].gift);
			break;

		// The pistols: their ammunition is SET, to the whole word (0x43E3EA).
		case PISTOLS_ITEM:
			if (!(lara.pistols_type_carried & W_PRESENT))
				lara.pistols_type_carried = W_PRESENT | W_AMMO1;
			lara.num_pistols_ammo = amounts[NG_AMMO_PISTOLS].gift;
			return true;

		// Numeric patch 0x76: the whole word.
		case PISTOLS_AMMO_ITEM:
			counter = &lara.num_pistols_ammo;
			add = amounts[NG_AMMO_PISTOLS].box;
			break;
		case UZI_AMMO_ITEM:
			counter = &lara.num_uzi_ammo;
			add = amounts[NG_AMMO_UZI].box;
			break;
		case SHOTGUN_AMMO1_ITEM:
			counter = &lara.num_shotgun_ammo1;
			add = amounts[NG_AMMO_SHOTGUN1].box;
			break;
		case CROSSBOW_AMMO1_ITEM:
			counter = &lara.num_crossbow_ammo1;
			add = amounts[NG_AMMO_CROSSBOW1].box;
			break;
		case SIXSHOOTER_AMMO_ITEM:
			counter = &lara.num_revolver_ammo;
			add = amounts[NG_AMMO_REVOLVER].box;
			break;

		// The other boxes: the byte operand of their own `add`.
		case SHOTGUN_AMMO2_ITEM:
			counter = &lara.num_shotgun_ammo2;
			add = NGAmmoImm8(amounts[NG_AMMO_SHOTGUN2].box);
			break;
		case CROSSBOW_AMMO2_ITEM:
			counter = &lara.num_crossbow_ammo2;
			add = NGAmmoImm8(amounts[NG_AMMO_CROSSBOW2].box);
			break;
		case CROSSBOW_AMMO3_ITEM:
			counter = &lara.num_crossbow_ammo3;
			add = NGAmmoImm8(amounts[NG_AMMO_CROSSBOW3].box);
			break;
		case GRENADE_GUN_AMMO1_ITEM:
			counter = &lara.num_grenade_ammo1;
			add = NGAmmoImm8(amounts[NG_AMMO_GRENADE1].box);
			break;
		case GRENADE_GUN_AMMO2_ITEM:
			counter = &lara.num_grenade_ammo2;
			add = NGAmmoImm8(amounts[NG_AMMO_GRENADE2].box);
			break;
		case GRENADE_GUN_AMMO3_ITEM:
			counter = &lara.num_grenade_ammo3;
			add = NGAmmoImm8(amounts[NG_AMMO_GRENADE3].box);
			break;

		default:
			return false;
	}

	if (weapon && !(*weapon & W_PRESENT)) {
		*weapon = W_PRESENT | W_AMMO1;
	}
	const int16_t before = *counter;
	if (*counter != -1) {
		*counter = (int16_t)(*counter + add);
	}
	if (T4P_GETENV("T4P_DEBUG_AMMO_PICKUP")) {
		fprintf(stderr, "T4P_DEBUG_AMMO_PICKUP: level %d slot %d adds %d: %d -> %d\n", gfCurrentLevel, (int32_t)objnum,
		        (int32_t)add, (int32_t)before, (int32_t)*counter);
	}
	return true;
}

// ---------------------------------------------------------------------------
// Speed, Gravity and DamageForExplosion of a CUST_AMMO record (log 780).
//
// All three act at two moments, and nowhere else:
//
//   * WHEN THE PROJECTILE IS FIRED. Numeric patch 0x7B sits in FireGrenade
//     behind AddActiveItem (0x429349, routine 0x100cafdf), patch 0x78 in
//     FireCrossbow behind `speed = 512` (0x42A08D, routine 0x100cad6a). Each
//     picks the record of the ammunition type Lara has LOADED and writes the
//     new item: speed = the record's Speed, always (its default is tomb4's
//     128 / 512); Gravity 0 = fall speed 0 and the item's gravity flag off;
//     Gravity above 0 = fall speed = that number (a bolt also gets the gravity
//     flag); Gravity IGNORE = untouched.
//   * WHEN AN EXPLOSION HITS A CREATURE. Patch 0x142 in
//     DoGrenadeDamageOnBaddie calls HitTarget with the record's
//     DamageForExplosion where tomb4 has 30 (getter 0x100caf86): the
//     explosive bolt's record when Lara holds the crossbow, else the normal
//     grenade's when normal grenades are loaded, else the power grenade's.
//
// So "Gravity" is NOT the acceleration the manual describes. tomb4's grenade
// control still adds its own 3 a frame (0x429672, untouched by TRNG): a
// Gravity of 0 launches the grenade FLAT, whatever Lara's aim, and any other
// value is the downward speed it starts with. A bolt's fall speed is read by
// TRNG's bolt control (0x1001b0ba) in CUST_HARPOON mode only, so for an
// ordinary bolt the field changes nothing that can be seen.
//
// The rest of the same two routines - the AddEffect, the grenade fuse and the
// TriggerGroup at the end - is NGCustomizeFiredProjectileTail (log 781).
void NGSetAmmoFlight(int32_t level, int32_t ammo_slot, uint16_t damage_for_explosion, uint16_t speed, uint16_t gravity) {
	if (!ng_ammo_pickup_ready) {
		NGResetAmmoPickups();
	}
	const int32_t kind = NGAmmoKindForSlot(ammo_slot);
	if (kind < 0 || level < 0 || level >= MAX_NG_LEVELS) {
		return;
	}
	NG_AMMO_PICKUP *record = &ng_ammo_pickup[level][kind];
	// 0x10069b85 .. 0x10069bcf: each is copied unless it is IGNORE.
	if (damage_for_explosion != 0xffff)
		record->explosion = (int16_t)damage_for_explosion;
	if (speed != 0xffff)
		record->speed = (int16_t)speed;
	if (gravity != 0xffff)
		record->gravity = (int16_t)gravity;
	if (T4P_GETENV("T4P_DEBUG_AMMO_FLIGHT") && (damage_for_explosion != 0xffff || speed != 0xffff || gravity != 0xffff)) {
		fprintf(stderr, "T4P_DEBUG_AMMO_FLIGHT: level %d slot %d record: explosion %d speed %d gravity %d\n", level, ammo_slot,
		        (int32_t)record->explosion, (int32_t)record->speed, (int32_t)record->gravity);
	}
}

// Flags, Extra and the three ids (reader 0x10069a94 .. 0x10069beb): Flags and
// Extra are kept when the script says IGNORE, the three ids are copied as
// they are - IGNORE is their "none".
void NGSetAmmoExtras(int32_t level, int32_t ammo_slot, uint16_t flags, uint16_t extra, uint16_t tg_hit, uint16_t add_effect,
                     uint16_t tg_end) {
	if (!ng_ammo_pickup_ready) {
		NGResetAmmoPickups();
	}
	const int32_t kind = NGAmmoKindForSlot(ammo_slot);
	if (kind < 0 || level < 0 || level >= MAX_NG_LEVELS) {
		return;
	}
	NG_AMMO_PICKUP *record = &ng_ammo_pickup[level][kind];
	if (flags != 0xffff)
		record->flags = flags;
	if (extra != 0xffff)
		record->extra = (int16_t)extra;
	record->tg_hit = (int16_t)tg_hit;
	record->add_effect = (int16_t)add_effect;
	record->tg_end = (int16_t)tg_end;
	if (T4P_GETENV("T4P_DEBUG_AMMO_FLIGHT") &&
	        ((record->flags & NG_AMMO_SET_GRENADE_TIMER) || record->tg_hit != -1 || record->add_effect != -1 || record->tg_end != -1)) {
		fprintf(stderr, "T4P_DEBUG_AMMO_FLIGHT: level %d slot %d record: flags %#x extra %d TriggerGroup on a hit %d, at the end %d, "
		        "AddEffect %d\n", level, ammo_slot, (uint32_t)record->flags, (int32_t)record->extra, (int32_t)record->tg_hit,
		        (int32_t)record->tg_end, (int32_t)record->add_effect);
	}
}

static const NG_AMMO_PICKUP *NGAmmoRecordsForLevel() {
	if (!ng_ammo_pickup_ready) {
		NGResetAmmoPickups();
	}
	int32_t level = gfCurrentLevel;
	// T4P_DEBUG_AMMO_FLIGHT_LEVEL=<n>: fly and explode by ANOTHER level's
	// records - a level whose own opening will not let Lara shoot can then
	// be tested from one that does.
	if (const char *other = T4P_GETENV("T4P_DEBUG_AMMO_FLIGHT_LEVEL")) {
		level = atoi(other);
	}
	// T4P_DEBUG_AMMO_EXTRAS="<ammo slot>,<flags>,<extra>,<group on a hit>,<AddEffect>,<group at the end>":
	// write those five fields into that slot's record of every level, once
	// (no installed script sets any of them).
	static bool extras_forced = false;
	if (!extras_forced) {
		extras_forced = true;
		if (const char *spec = T4P_GETENV("T4P_DEBUG_AMMO_EXTRAS")) {
			int32_t slot = 0, flags = 0, extra = -1, hit = -1, effect = -1, end = -1;
			if (sscanf(spec, "%d,%d,%d,%d,%d,%d", &slot, &flags, &extra, &hit, &effect, &end) == 6) {
				for (int32_t i = 0; i < MAX_NG_LEVELS; i++) {
					NGSetAmmoExtras(i, slot, (uint16_t)flags, (uint16_t)extra, (uint16_t)hit, (uint16_t)effect, (uint16_t)end);
				}
			}
		}
	}
	return ng_ammo_pickup[(level >= 0 && level < MAX_NG_LEVELS) ? level : 0];
}

// What both fire routines do behind speed and gravity (grenade 0x100cb0c4 ..,
// bolt 0x100caec2 ..) - log 781:
//
//   * IdAddEffectToAmmo: the DLL runs its own flipeffect 87 ("AnimCommand. Add
//     to current object the <&>Effect") on the new item - the attach routine
//     of action 48 (0x1007cc0d) with no duration.
//   * AMMO_SET_GRENADE_TIMER (grenades only, 0x100cb0f7): the fuse counter
//     tomb4 keeps in hit_points = Extra * 30, in 16 bits.
//   * IdTriggerGroupAtEnd: a progressive action of type 0x1c (AZ_WAIT_KILL)
//     that names the item and the group; its tick is in
//     trng_progressive_action.cpp.
//
// Between the second and the third the DLL adds a deviation word (+0x275 /
// +0x258 of the customize block) to the projectile's heading: CUST_WEAPON's
// OrigOrient of the grenade gun / the crossbow (log 1223, NGWeaponProjectileTurn).
static void NGCustomizeFiredProjectileTail(ITEM_INFO *item, const NG_AMMO_PICKUP *record, bool grenade) {
	const int16_t item_number = (int16_t)(item - items);
	if (record->add_effect != -1) {
		// The id travels as a flipeffect's timer byte, less one and plus one.
		NGAddEffectToItem(item_number, (uint8_t)((((int32_t)record->add_effect - 1) & 0xff) + 1));
	}
	if (grenade && (record->flags & NG_AMMO_SET_GRENADE_TIMER)) {
		item->hit_points = (int16_t)(record->extra * 30);
	}
	// OrigOrient (bolt 0x100caefb, grenade 0x100cb11c): added to the heading
	// (+0x4e) when it is not 0 - and to the word at 0x80DF6E, which the DLL's
	// source calls IncOrientH but is Lara's torso_x_rot (FireCrossbow adds it
	// to the bolt's PITCH, 0x42A077): every shot tipped her upper body by the
	// angle. The grenade's heading is added AFTER FireGrenade saved it in
	// goal_anim_state (0x42932F), the heading ControlGrenade flies by, so the
	// grenade's path did not turn at all - only its spinning model. Both are
	// errors of the original; the port turns the projectile, its path
	// included, and leaves Lara alone (the port's ruling).
	const int16_t turn = NGWeaponProjectileTurn(grenade ? WEAPON_GRENADE : WEAPON_CROSSBOW);
	if (turn) {
		item->pos.y_rot += turn;
		if (grenade) {
			item->goal_anim_state += turn;
		}
	}
	if (T4P_GETENV("T4P_DEBUG_CUST_WEAPON")) {
		fprintf(stderr, "CUST_WEAPON: gc=%u %s item %d at %d,%d,%d, turned by %d: heading %d, path %d (Lara %d, torso pitch %d)\n",
		        (uint32_t)GlobalCounter, grenade ? "grenade" : "bolt", (int32_t)item_number, item->pos.x_pos, item->pos.y_pos,
		        item->pos.z_pos, (int32_t)turn, (int32_t)(uint16_t)item->pos.y_rot,
		        (int32_t)(uint16_t)(grenade ? item->goal_anim_state : item->pos.y_rot), (int32_t)(uint16_t)lara_item->pos.y_rot,
		        (int32_t)lara.torso_x_rot);
	}
	if (record->tg_end != -1) {
		NGProgressiveAction *action = NGCreateProgressiveAction();
		if (action) {
			action->type = AZ_WAIT_KILL;
			action->item_index = item_number;
			action->duration = (uint16_t)record->tg_end; // the record's word at +4: the group
			action->argument1_u16 = 1;
		}
	}
	if (T4P_GETENV("T4P_DEBUG_AMMO_FLIGHT") &&
	        (record->add_effect != -1 || record->tg_end != -1 || (grenade && (record->flags & NG_AMMO_SET_GRENADE_TIMER)))) {
		fprintf(stderr, "T4P_DEBUG_AMMO_FLIGHT: item %d: AddEffect %d, fuse %d, TriggerGroup at the end %d\n", (int32_t)item_number,
		        (int32_t)record->add_effect, (int32_t)item->hit_points, (int32_t)record->tg_end);
	}
}

void NGCustomizeFiredGrenade(ITEM_INFO *item) {
	if (!ng_script_is_trng) {
		return;
	}
	// 0x100caffd, first of all: AMMO_PUSH_LARA by the grenade's record (log 886).
	NGAmmoPushLara(WEAPON_GRENADE, true);
	// 0x100cb00e: three separate tests, the last one that holds wins.
	int32_t kind = -1;
	if (lara.grenade_type_carried & W_AMMO1) kind = NG_AMMO_GRENADE1;
	if (lara.grenade_type_carried & W_AMMO2) kind = NG_AMMO_GRENADE2;
	if (lara.grenade_type_carried & W_AMMO3) kind = NG_AMMO_GRENADE3;
	if (kind < 0) {
		return;
	}
	const NG_AMMO_PICKUP *record = &NGAmmoRecordsForLevel()[kind];
	if (record->gravity == 0) {
		item->gravity_status = 0;
		item->fallspeed = 0;
	} else if (record->gravity > 0) {
		item->fallspeed = record->gravity;
	}
	item->speed = record->speed;
	if (T4P_GETENV("T4P_DEBUG_AMMO_FLIGHT")) {
		fprintf(stderr, "T4P_DEBUG_AMMO_FLIGHT: grenade item %d (loaded type bits %#x): speed %d fallspeed %d gravity flag %d "
		        "(record speed %d gravity %d)\n", (int32_t)(item - items), (uint32_t)(uint8_t)lara.grenade_type_carried,
		        (int32_t)item->speed, (int32_t)item->fallspeed, (int32_t)item->gravity_status, (int32_t)record->speed,
		        (int32_t)record->gravity);
	}
	NGCustomizeFiredProjectileTail(item, record, true);
}

void NGCustomizeFiredBolt(ITEM_INFO *item) {
	if (!ng_script_is_trng) {
		return;
	}
	// 0x100cad77, ahead of everything else: with CUST_HARPOON on, a bolt that
	// leaves tomb4's own FireCrossbow - the laser-sight shot; the weapon
	// routine fires through FireHarpoon - gets the harpoon's speed (256 when
	// the record says IGNORE) and fall speed, and nothing of its ammunition
	// record (log 781).
	if (NGHarpoonEnabled()) {
		const NG_HARPOON *harpoon = NGHarpoon();
		item->speed = harpoon->speed == -1 ? 256 : harpoon->speed;
		item->fallspeed = harpoon->gravity;
		return;
	}
	// 0x100cade9: AMMO_PUSH_LARA by the bolt's record (log 886).
	NGAmmoPushLara(WEAPON_CROSSBOW, true);
	// 0x100cadf3 - the same shape as the grenade's.
	int32_t kind = -1;
	if (lara.crossbow_type_carried & W_AMMO1) kind = NG_AMMO_CROSSBOW1;
	if (lara.crossbow_type_carried & W_AMMO2) kind = NG_AMMO_CROSSBOW2;
	if (lara.crossbow_type_carried & W_AMMO3) kind = NG_AMMO_CROSSBOW3;
	if (kind < 0) {
		return;
	}
	const NG_AMMO_PICKUP *record = &NGAmmoRecordsForLevel()[kind];
	item->speed = record->speed;
	if (record->gravity == 0) {
		item->fallspeed = 0;
		item->gravity_status = 0;
	} else if (record->gravity > 0) {
		item->fallspeed = record->gravity;
		item->gravity_status = 1;
	}
	if (T4P_GETENV("T4P_DEBUG_AMMO_FLIGHT")) {
		fprintf(stderr, "T4P_DEBUG_AMMO_FLIGHT: bolt item %d (loaded type bits %#x): speed %d fallspeed %d gravity flag %d\n",
		        (int32_t)(item - items), (uint32_t)(uint8_t)lara.crossbow_type_carried, (int32_t)item->speed,
		        (int32_t)item->fallspeed, (int32_t)item->gravity_status);
	}
	NGCustomizeFiredProjectileTail(item, record, false);
}

#define NG_AMMO_PUSH_TARGET 0x0002
#define NG_AMMO_PUSH_LARA   0x0004

// The record of the ammunition loaded in weapon `gun_type` - the same switch
// in the on-hit routine (0x100cb1e9) and the push-Lara routine (0x100caae2).
// NULL for any other weapon, and for a grenade launcher with no type bit set,
// where the DLL reads an uninitialised pointer.
static const NG_AMMO_PICKUP *NGAmmoRecordForGun(int32_t gun_type) {
	const NG_AMMO_PICKUP *records = NGAmmoRecordsForLevel();
	switch (gun_type) {
		case WEAPON_PISTOLS:  return &records[NG_AMMO_PISTOLS];
		case WEAPON_REVOLVER: return &records[NG_AMMO_REVOLVER];
		case WEAPON_UZI:      return &records[NG_AMMO_UZI];
		case WEAPON_SHOTGUN:
			return &records[(lara.shotgun_type_carried & W_AMMO1) ? NG_AMMO_SHOTGUN1 : NG_AMMO_SHOTGUN2];
		case WEAPON_GRENADE:
			if (lara.grenade_type_carried & W_AMMO1) return &records[NG_AMMO_GRENADE1];
			if (lara.grenade_type_carried & W_AMMO2) return &records[NG_AMMO_GRENADE2];
			if (lara.grenade_type_carried & W_AMMO3) return &records[NG_AMMO_GRENADE3];
			return NULL;
		case WEAPON_CROSSBOW:
			if (lara.crossbow_type_carried & W_AMMO1) return &records[NG_AMMO_CROSSBOW1];
			if (lara.crossbow_type_carried & W_AMMO2) return &records[NG_AMMO_CROSSBOW2];
			return &records[NG_AMMO_CROSSBOW3];
		default:
			return NULL;
	}
}

// TRNG's angle from `from` to the point (x, z) - Tomb_NextGeneration.dll
// 0x10041639, thunk 0x10001082. Not an arctangent: inside each 45-degree
// octant the angle grows LINEARLY with the ratio of the two distances (the
// smaller over the larger, times 8192), so it is exact on the eight axes and
// diagonals and up to about 4 degrees off between them. Truncated (_ftol).
uint16_t NGAngleTowardPoint(int32_t x, int32_t z, const ITEM_INFO *from) {
	int32_t dx = x - from->pos.x_pos;
	int32_t dz = z - from->pos.z_pos;
	if (dx == 0) {
		return dz > 0 ? 0 : 0x8000;
	}
	if (dz == 0) {
		return dx > 0 ? 0x4000 : 0xc000;
	}
	int32_t quadrant;
	if (dx > 0) {
		if (dz > 0) {
			quadrant = 1;
		} else {
			quadrant = 2;
			dz = -dz;
		}
	} else {
		dx = -dx;
		if (dz < 0) {
			quadrant = 3;
			dz = -dz;
		} else {
			quadrant = 4;
		}
	}
	float ratio;
	int32_t base = 0;
	if (dx > dz) {
		ratio = (float)dz / (float)dx;
		if (quadrant == 1 || quadrant == 3) {
			ratio = 1.0f - ratio;
			base = 0x2000;
		}
	} else {
		ratio = (float)dx / (float)dz;
		if (quadrant == 2 || quadrant == 4) {
			ratio = 1.0f - ratio;
			base = 0x2000;
		}
	}
	// Every step is stored as a float, but the quadrant is added on the FPU
	// stack and truncated from there - exact, so in double here.
	const float octant_part = (float)base + ratio * 8192.0f;
	const double angle = (double)((quadrant - 1) << 14) + (double)octant_part;
	return (uint16_t)(int32_t)angle;
}

// T4P_DEBUG_AMMO_PUSH_DLL=1: the two push flags exactly as TRNG has them -
// Lara pushed by an empty weapon too, the target pushed without any test, Lara
// tested one sector behind her (log 886).
static bool NGAmmoPushLiteral() {
	static const bool literal = T4P_GETENV("T4P_DEBUG_AMMO_PUSH_DLL") != NULL;
	return literal;
}

// The port's veto for both pushes (the port's ruling: neither
// Lara nor an enemy is ever pushed into a wall). The push (dx, dz) is walked
// from where `item` stands in steps of at most 128 units, out to `radius`
// beyond its end; it is refused - whole, as TRNG refuses Lara's - if any point
// is a wall (no floor), a floor more than `step` above the item's feet, or a
// ceiling lower than `height` above them. A drop is no wall: an item may be
// pushed over an edge. The room is followed point to point in a local, never
// in the item's own room number.
static char ng_push_refusal[96]; // what NGPushPathClear last found, for the trace

static bool NGPushPathClear(const ITEM_INFO *item, int32_t dx, int32_t dz, int32_t radius, int32_t step, int32_t height) {
	ng_push_refusal[0] = 0;
	const int32_t length = (int32_t)phd_sqrt((uint32_t)(dx * dx + dz * dz));
	if (length == 0) {
		return true;
	}
	const int32_t reach = length + (radius > 0 ? radius : 0);
	const int32_t y = item->pos.y_pos;
	int16_t room_number = item->room_number;
	for (int32_t d = reach < 128 ? reach : 128;; d = (d + 128 < reach) ? d + 128 : reach) {
		const int32_t x = item->pos.x_pos + (int32_t)((int64_t)dx * d / length);
		const int32_t z = item->pos.z_pos + (int32_t)((int64_t)dz * d / length);
		FLOOR_INFO *floor = GetFloor(x, y, z, &room_number);
		const int32_t floor_height = GetHeight(floor, x, y, z);
		if (floor_height == NO_HEIGHT || y - floor_height > step) {
			snprintf(ng_push_refusal, sizeof(ng_push_refusal), " (at (%d, %d) room %d: floor %d, feet %d)", x, z,
			         (int32_t)room_number, floor_height, y);
			return false;
		}
		const int32_t ceiling = GetCeiling(floor, x, y, z);
		if (ceiling > y - height) {
			snprintf(ng_push_refusal, sizeof(ng_push_refusal), " (at (%d, %d) room %d: ceiling %d, head %d)", x, z,
			         (int32_t)room_number, ceiling, y - height);
			return false;
		}
		if (d == reach) {
			return true;
		}
	}
}

// Numeric patch 0x7C at the top of HitTarget (0x42E497, routine 0x100cb1a7):
// whenever anything but Lara is hit, the record of the ammunition Lara has
// loaded in the weapon she HOLDS may name a TriggerGroup; the DLL makes the
// hit item the "found item" and performs the group. A grenade's blast comes
// through HitTarget too, so it runs once for every creature in the blast.
//
// Then AMMO_PUSH_TARGET (the routine's tail, 0x100cb38f): the target is moved
// Extra units along the line from Lara to it - its x and z only, no room
// change (log 886). TRNG makes the move without any test, so an enemy can be
// pushed into a wall; the port refuses a push that would end in one (below).
void NGAmmoHitTarget(ITEM_INFO *item) {
	if (!ng_script_is_trng || item == lara_item) {
		return;
	}
	const NG_AMMO_PICKUP *record = NGAmmoRecordForGun(lara.gun_type);
	if (!record) {
		return;
	}
	const int16_t item_number = (int16_t)(item - items);
	if (record->tg_hit != -1) {
		if (T4P_GETENV("T4P_DEBUG_AMMO_FLIGHT")) {
			fprintf(stderr, "T4P_DEBUG_AMMO_FLIGHT: item %d hit with weapon %d: TriggerGroup %d\n", (int32_t)item_number,
			        (int32_t)lara.gun_type, (int32_t)record->tg_hit);
		}
		NGStoreItemIndexConditional(item_number);
		NGTriggerGroupFunction((uint16_t)record->tg_hit, TRIGGER_GROUP_EXECUTION_MULTIPLE);
	}
	if (record->flags & NG_AMMO_PUSH_TARGET) {
		const uint16_t angle = NGAngleTowardPoint(item->pos.x_pos, item->pos.z_pos, lara_item);
		int32_t dx, dz;
		NGCircularOffset(angle, record->extra, &dx, &dz);
		bool moved = true;
		if (!NGAmmoPushLiteral()) {
			// The creature's own step and radius (CreatureAnimation / BadFloor);
			// anything without AI data steps a click.
			const CREATURE_INFO *creature = objects[item->object_number].intelligent ? (const CREATURE_INFO *)item->data : NULL;
			const int32_t step = creature ? creature->LOT.step : CLICK_SIZE;
			moved = NGPushPathClear(item, dx, dz, objects[item->object_number].radius, step, -GetBoundsAccurate(item)[2]);
		}
		if (moved) {
			item->pos.x_pos += dx;
			item->pos.z_pos += dz;
		}
		if (T4P_GETENV("T4P_DEBUG_AMMO_FLIGHT")) {
			fprintf(stderr, "T4P_DEBUG_AMMO_FLIGHT: item %d hit with weapon %d: pushed %d at angle %#x by (%d, %d)%s, at (%d, %d)\n",
			        (int32_t)item_number, (int32_t)lara.gun_type, (int32_t)record->extra, (uint32_t)angle, dx, dz,
			        moved ? "" : " - refused, a wall in the way", item->pos.x_pos, item->pos.z_pos);
			if (!moved && ng_push_refusal[0]) {
				fprintf(stderr, "T4P_DEBUG_AMMO_FLIGHT:   %s\n", ng_push_refusal + 1);
			}
		}
	}
}

// AMMO_PUSH_LARA - Tomb_NextGeneration.dll 0x100caab9 (thunk 0x10001316).
// Three callers: numeric patch 0x80 at the top of FireWeapon (0x42E1D0, stub
// 0x100d60d3), with `lara.last_gun_type` - so once for every FireWeapon, which
// is six times for one shotgun shot and once per hand for the pistols and the
// uzis, and ahead of FireWeapon's ammunition test; the grenade's fire routine
// with 5 and the bolt's with 6, the bolt's only when CUST_HARPOON is off. An
// empty weapon mostly never gets there - LaraGun clicks and switches to the
// pistols first - but the second hand on the last round does, and so does a
// shotgun count that is not a multiple of six.
//
// Lara is moved Extra units straight backwards (y_rot + 0x8000). TRNG makes a
// move that stays in her sector at once, and one that leaves it only when
// ENV_NO_BLOCK_BACK holds for her (0x1005821d(0xf, 0, -1, 0) with the
// "subject is Lara" byte 0x103d63c1 set): a floor no more than 768 above her
// feet and a ceiling at least 768 above them, ONE SECTOR BEHIND WHERE SHE
// STANDS - not where the push ends, so a long push can end inside a wall, and
// a short one can put her back against a wall's face. x and z only; her room
// follows from her own collision.
//
// The port, by the port's ruling (both are errors of the
// original): no push when the weapon is empty (`fires` false - FireWeapon
// with no ammunition), and the veto is the push's whole path tested for a
// wall with her standing limits (NGPushPathClear). The six pushes of one
// shotgun shot stay. T4P_DEBUG_AMMO_PUSH_DLL=1: TRNG's own behaviour.
void NGAmmoPushLara(int32_t gun_type, bool fires) {
	if (!ng_script_is_trng) {
		return;
	}
	// GestioneSparoArma (0x100caab9) begins with TestShootingInProgress = false,
	// whatever the weapon and its record: the WEAP_DISABLE_AUTO_SHOT state (log 1223).
	NGWeaponShotFired();
	const NG_AMMO_PICKUP *record = NGAmmoRecordForGun(gun_type);
	if (!record || !(record->flags & NG_AMMO_PUSH_LARA)) {
		return;
	}
	const bool literal = NGAmmoPushLiteral();
	if (!fires && !literal) {
		return;
	}
	int32_t dx, dz;
	NGCircularOffset((uint16_t)(lara_item->pos.y_rot + 0x8000), record->extra, &dx, &dz);
	const int32_t x = lara_item->pos.x_pos + dx;
	const int32_t z = lara_item->pos.z_pos + dz;
	bool moved = true;
	if (!literal) {
		// lara_col_stop's limits: a floor more than 384 above her feet is a
		// wall (bad_neg), the ceiling must clear her height, her radius is 100.
		moved = NGPushPathClear(lara_item, dx, dz, 100, CLICK_SIZE + HALF_CLICK_SIZE, LARA_STANDARD_HEIGHT);
	} else if ((x & ~0x3ff) != (lara_item->pos.x_pos & ~0x3ff) || (z & ~0x3ff) != (lara_item->pos.z_pos & ~0x3ff)) {
		NG_MULTI_ENV_TRIPLET no_block_back = { ENV_NO_BLOCK_BACK, -1, 0 };
		moved = TestEnvConditionTriplet(&no_block_back, false, -1).is_valid;
	}
	if (T4P_GETENV("T4P_DEBUG_AMMO_FLIGHT")) {
		fprintf(stderr, "T4P_DEBUG_AMMO_FLIGHT: weapon %d fired: Lara pushed %d by (%d, %d) from (%d, %d)%s%s\n", (int32_t)gun_type,
		        (int32_t)record->extra, dx, dz, lara_item->pos.x_pos, lara_item->pos.z_pos,
		        moved ? "" : " - refused, a wall in the way", literal ? " (TRNG's own test)" : "");
		if (!moved && !literal && ng_push_refusal[0]) {
			fprintf(stderr, "T4P_DEBUG_AMMO_FLIGHT:   %s\n", ng_push_refusal + 1);
		}
	}
	if (moved) {
		lara_item->pos.x_pos = x;
		lara_item->pos.z_pos = z;
	}
}

bool NGAmmoEjectShell(int32_t weapon_type) {
	if (!ng_script_is_trng)
		return false;

	// GetRecordCustAmmo: the weapon in her hands and its selected ammunition.
	const NG_AMMO_PICKUP *record = NGAmmoRecordForGun(lara.gun_type);
	const uint16_t flags = record ? record->flags : 0;

	if (weapon_type == WEAPON_SHOTGUN && !(flags & AMMO_REMOVE_SHOTGUN_SHELL))
		TriggerGunShell(1, SHOTGUNSHELL, weapon_type);

	if (flags & AMMO_ADD_GUN_SHELL)
		TriggerGunShell(1, GUNSHELL, weapon_type);
	else if (flags & AMMO_ADD_SHOTGUN_SHELL)
		TriggerGunShell(1, SHOTGUNSHELL, weapon_type);

	return true;
}

int32_t NGExplosionDamage() {
	if (!ng_script_is_trng) {
		return NGFlepExePatches()->explosive_damage; // tomb4's 30 at 0x42B2FC, or the game's own
	}
	const NG_AMMO_PICKUP *records = NGAmmoRecordsForLevel();
	int32_t damage;
	if (lara.gun_type == WEAPON_CROSSBOW) {
		damage = records[NG_AMMO_CROSSBOW3].explosion;
	} else if (lara.grenade_type_carried & W_AMMO1) {
		damage = records[NG_AMMO_GRENADE1].explosion;
	} else {
		damage = records[NG_AMMO_GRENADE2].explosion;
	}
	if (T4P_GETENV("T4P_DEBUG_AMMO_FLIGHT")) {
		fprintf(stderr, "T4P_DEBUG_AMMO_FLIGHT: explosion damage %d (gun type %d, grenade type bits %#x)\n", damage,
		        (int32_t)lara.gun_type, (uint32_t)(uint8_t)lara.grenade_type_carried);
	}
	return damage;
}

// ---------------------------------------------------------------------------
// CUST_WEAPON while the game runs (log 1223). The level load writes most of
// the record into the weapon tables (NGApplyWeaponCustomization); these
// fields TRNG 1.3.0.7 reads at the moment they matter, from the level's
// record (with its [Title]'s carried in, log 900):

static const MOD_LEVEL_WEAPON_CUSTOMIZATION *NGWeaponRecord(int32_t weapon_type) {
	if (!ng_script_is_trng || weapon_type < 0 || weapon_type >= 9) {
		return nullptr;
	}
	return &get_game_mod_level_weapon_info(gfCurrentLevel)->weapon_customization[weapon_type];
}

static int32_t NGWeaponFlags(int32_t weapon_type) {
	const MOD_LEVEL_WEAPON_CUSTOMIZATION *c = NGWeaponRecord(weapon_type);
	return (c && c->flags != -1) ? (uint16_t)c->flags : 0;
}

// WEAP_DISABLE_AUTO_SHOT - BloccaAutoShot (1.3.0.7 0x100cb48e), asked by
// numeric patch 0x7F (exe 0x42D7F6) in LaraGun's LG_READY on every frame the
// fire key is down, ahead of the ammunition test. Two DLL globals:
// TestShootingInProgress (0x10267cb4) - a press has begun and no shot has
// gone since - and FlagsKeysOld (0x10267cb0), the input word as the previous
// frame's FineCiclo left it. The first frame of a press arms the flag; while
// it is armed nothing is held back; the shot itself clears it
// (GestioneSparoArma 0x100caabf, NGWeaponShotFired), and so does a frame
// that ends without the key (FineCiclo 0x1005ff46, NGWeaponCycleEnd). A key
// held on past a shot is held back when the weapon has the flag. Only three
// routines count as a shot: FireWeapon (pistols, revolver, uzi, shotgun, the
// HK), the bolt and the grenade - not the harpoon of CUST_HARPOON, which
// therefore never holds back (the crossbow's CUST_WEAPON does not reach the
// harpoon in TRNG either - log 948).
static bool ng_shot_in_progress = false;
static int32_t ng_previous_input = 0;
static bool ng_shot_held_back = false;

static bool NGWeaponBlocksAutoShot(int32_t weapon_type) {
	if (ng_shot_in_progress) {
		return false;
	}
	if (!(ng_previous_input & IN_ACTION)) {
		ng_shot_in_progress = true;
		return false;
	}
	// A gun type outside 1..6 reads an unset local in the DLL; it has no
	// record here and so no flag.
	if (NGWeaponFlags(weapon_type) & NG_WEAP_DISABLE_AUTO_SHOT) {
		return true;
	}
	ng_shot_in_progress = true;
	return false;
}

void NGWeaponShotFired() {
	if (T4P_GETENV("T4P_DEBUG_CUST_WEAPON")) {
		fprintf(stderr, "CUST_WEAPON: gc=%u shot (gun %d) - the press is used up\n", (uint32_t)GlobalCounter, (int32_t)lara.gun_type);
	}
	ng_shot_in_progress = false;
}

void NGWeaponCycleEnd() {
	// InputExtGameCommands is the port's `input` (see NGDidPlayerJustWakeUp).
	ng_previous_input = input;
	if (!(ng_previous_input & IN_ACTION)) {
		ng_shot_in_progress = false;
	}
}

// Numeric patch 0x7F (exe 0x42D7F6, DLL 0x100d603b), for a TRNG game, with
// the fire key down in LG_READY. TRNG leaves LaraGun at once - the weapon's
// whole handling skipped - when BloccaAutoShot says so, and when the gun is
// empty and she does not change to the pistols (WEAP_DISABLE_CHANGE_WEAPON,
// or no pistols - log 1056): her arms and the weapon freeze in the pose they
// had for as long as the key stays down, and stop following a target. An
// error of the original: here the handling runs on and only the shot waits -
// she keeps aiming (the port's rulings, for the auto-shot and
// for both empty-gun cases). Returns:
//   0 - carry on as tomb4 (ammunition to fire, or not a TRNG game);
//   1 - hold the shot back this frame (NGWeaponShotHeldBack);
//   2 - the gun is empty and she changes to the pistols: tomb4's change.
static int32_t NGWeaponReadyVerdict(int32_t gun_type, bool empty, bool may_keep_empty_gun) {
	if (!ng_script_is_trng) {
		return empty ? 2 : 0;
	}
	if (NGWeaponBlocksAutoShot(gun_type)) {
		return 1;
	}
	if (!empty) {
		return 0;
	}
	// 0x100d60b9: the flag first, then 0x100d60c3: no pistols (0x80DFD2 bit 0).
	if (may_keep_empty_gun && ((NGWeaponFlags(gun_type) & NG_WEAP_DISABLE_CHANGE_WEAPON) || !(lara.pistols_type_carried & W_PRESENT))) {
		return 1;
	}
	return 2;
}

int32_t NGWeaponReadyWithFireKey(int32_t gun_type, bool empty, bool may_keep_empty_gun) {
	const bool armed_before = ng_shot_in_progress;
	const int32_t verdict = NGWeaponReadyVerdict(gun_type, empty, may_keep_empty_gun);
	ng_shot_held_back = verdict == 1;
	// T4P_DEBUG_CUST_WEAPON=1: one line a frame with the fire key down and a gun ready.
	if (T4P_GETENV("T4P_DEBUG_CUST_WEAPON")) {
		fprintf(stderr, "CUST_WEAPON: gc=%u fire key, gun %d%s: %s (press armed %d->%d, key last frame %d, flags %#x); "
		        "arms R %d L %d, lock %d, target %d\n",
		        (uint32_t)GlobalCounter, gun_type, empty ? " EMPTY" : "",
		        verdict == 0 ? "fires" : verdict == 1 ? "shot held back" : "change to the pistols",
		        (int32_t)armed_before, (int32_t)ng_shot_in_progress, (ng_previous_input & IN_ACTION) ? 1 : 0,
		        (uint32_t)NGWeaponFlags(gun_type), (int32_t)lara.right_arm.frame_number, (int32_t)lara.left_arm.frame_number,
		        (int32_t)lara.left_arm.lock, lara.target ? (int32_t)(lara.target - items) : -1);
	}
	return verdict;
}

void NGWeaponClearHeldShot() {
	ng_shot_held_back = false;
}

bool NGWeaponShotHeldBack() {
	return ng_shot_held_back;
}

// FrameToLetWeapon - numeric patch 0x7D (exe 0x42ACDB, DLL 0x100d5fde ->
// TrovaFrameArmaPesante 0x100cb427): the frame of the weapon item's undraw
// animation at which undraw_shotgun puts the shotgun, grenade gun or crossbow
// back, 21 in tomb4 (0x42ACF3). A byte (+9 of the DLL's record). The DLL picks
// the record by WeaponSelected (last_gun_type), which is the gun being put
// away (LaraGun sets it when the gun is drawn).
int32_t NGHeavyWeaponLetFrame(int32_t weapon_type) {
	const MOD_LEVEL_WEAPON_CUSTOMIZATION *c = NGWeaponRecord(weapon_type);
	if (c && c->frame_to_let_weapon != -1 &&
	        (weapon_type == WEAPON_SHOTGUN || weapon_type == WEAPON_GRENADE || weapon_type == WEAPON_CROSSBOW)) {
		return (uint8_t)c->frame_to_let_weapon;
	}
	return 21;
}

// OrigX / OrigY / OrigZ of the crossbow and the grenade gun: added to the
// point in Lara's right hand the projectile starts from.
//  - Crossbow: TRNG writes the three into FireCrossbow's operands (exe
//    0x429F94 / 0x429F9C / 0x429FA4: 0, 228, 32) at the level load
//    (0x100b9e3e), but only when one of OrigX / OrigY / OrigZ / OrigOrient is
//    not 0 - a later level without them kept the values of the last level
//    that had them, until the game restarted.
//  - Grenade gun: TRNG's patch 0x7E (0x429235, DLL 0x100d600f) moves the
//    SECOND hand point, (0, 1204, 80) - the far end of the gun smoke's
//    direction - and not the grenade's start, (0, 276, 80).
// Both errors of the original: here each level has its own values (0 when
// unset), and the grenade and its smoke start from the moved point, the
// smoke keeping its direction (the port's ruling).
void NGWeaponProjectileOrigin(int32_t weapon_type, int32_t *dx, int32_t *dy, int32_t *dz) {
	*dx = *dy = *dz = 0;
	if (weapon_type != WEAPON_CROSSBOW && weapon_type != WEAPON_GRENADE) {
		return;
	}
	const MOD_LEVEL_WEAPON_CUSTOMIZATION *c = NGWeaponRecord(weapon_type);
	if (!c) {
		return;
	}
	*dx = c->orig_x != -1 ? c->orig_x : 0;
	*dy = c->orig_y != -1 ? c->orig_y : 0;
	*dz = c->orig_z != -1 ? c->orig_z : 0;
	if (T4P_GETENV("T4P_DEBUG_CUST_WEAPON") && (*dx || *dy || *dz)) {
		fprintf(stderr, "CUST_WEAPON: gc=%u gun %d: the projectile starts %d,%d,%d off the stock point in her hand\n",
		        (uint32_t)GlobalCounter, weapon_type, *dx, *dy, *dz);
	}
}

// OrigOrient of the crossbow and the grenade gun: see the tail of the two
// fire routines above (NGCustomizeFiredProjectileTail).
int16_t NGWeaponProjectileTurn(int32_t weapon_type) {
	const MOD_LEVEL_WEAPON_CUSTOMIZATION *c = NGWeaponRecord(weapon_type);
	if (!c || c->orig_orient == -1 || (weapon_type != WEAPON_CROSSBOW && weapon_type != WEAPON_GRENADE)) {
		return 0;
	}
	return c->orig_orient;
}

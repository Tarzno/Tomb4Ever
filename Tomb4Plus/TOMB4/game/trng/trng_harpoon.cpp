#include "../../tomb4/pch.h"

#include "trng_harpoon.h"
#include "trng.h"
#include "trng_script_parser.h"
#include "../gameflow.h"
#include "../lara.h"
#include "../larafire.h"
#include "../newinv.h"

// CUST_HARPOON, TRNG 1.3.0.7. Where each piece of it lives in the original
// and here:
//
//   record            cust block +0x6ac, defaults 0x100ba5bd, reader 0x1006b603   this file
//   level load        0x100ba093: weapons[6] <- the table at 0x1016a39c, the two
//                     crossbow inventory entries, HRP_DISABLE_LASER_SIGHT         NGApplyHarpoonLevel
//   weapon routine    exe 0x428C51 -> stub 0x100dc427 -> 0x1001ba19 (TR3's
//                     AnimateShotgun, with the under-water states 6 / 7 / 8)      AnimateHarpoon, lara1gun.cpp
//   fire routine      0x1001b7f9 (TR3's FireHarpoon)                              FireHarpoon, lara1gun.cpp
//   the bolt          ControlCrossbow is TRNG's own (patch 0xE6, 0x1001b0ba);
//                     four tests of "harpoon in hand" at its top                  ControlCrossbow, lara1gun.cpp
//   exe FireCrossbow  patch 0x78's first branch (0x100cad77): the laser-sight
//                     shot gets the harpoon's speed and fall speed                NGCustomizeFiredBolt
//   draw under water  numeric patch 0xE7 (0x42D54B)                               LaraGun, larafire.cpp
//   keep under water  numeric patch 0xE5 (0x42D655)                               LaraGun, larafire.cpp
//   use from the ring numeric patch 0x65 (0x43E0C5)                               use_current_item, newinv.cpp
//   sight under water numeric patch 0xEC (0x448CDD, 0x100d8a90)                   ControlPhase, control.cpp
//   no swim           0x1008100e, a block of TRNG's input filter 0x10080879
//                     (exe S_UpdateInput 0x475D27): JUMP and the left-Alt byte   NGHarpoonNoSwim; NGFilterReadInput, trng.cpp
//
// NOT ported:
//   * HRP_SINGLE_AMMO / HRP_DOUBLE_AMMO: numeric patches in the STOCK
//     inventory's ammunition list (Patch_E8 and its neighbours in
//     NumericalTrngPatchesCode.txt). Shadow of Darkness sets SINGLE, but
//     runs ClassicInventory, which replaces that inventory.
//   * the under-water shot's sound is TRNG sound-table entry 20
//     (TS_SHOT_HARPOON_UW), which CUST_SFX can change; the port plays its
//     default, 68.
//
// The harpoon "in hand" is asked every frame, so a bolt in flight changes
// its rules the moment Lara puts the weapon away - as in the original.

static NG_HARPOON ng_harpoon[MAX_NG_LEVELS];
static bool ng_harpoon_ready = false;

static void NGResetHarpoons() {
	// 0x100ba5bd .. 0x100ba611.
	const NG_HARPOON defaults = { false, 0, 0x2000, 0x1000, 0, 0x480, -16, -1, 24 };
	for (int32_t i = 0; i < MAX_NG_LEVELS; i++) {
		ng_harpoon[i] = defaults;
	}
	ng_harpoon_ready = true;
}

void NGSetHarpoon(int32_t level, uint16_t flags, uint16_t top_border, uint16_t distance, uint16_t orient_x, uint16_t orient_y,
                  uint16_t orient_z, uint16_t speed, uint16_t gravity) {
	if (!ng_harpoon_ready) {
		NGResetHarpoons();
	}
	if (level < 0 || level >= MAX_NG_LEVELS) {
		return;
	}
	// 0x1006b603: every field but the speed is kept when the script says
	// IGNORE; the speed is copied as it is (IGNORE is its "by the pitch").
	// A [Title] record (level 0) is every level's: the case copies the record,
	// switched on, into the default block each level starts from (0x1006b6d9,
	// log 900).
	const int32_t last = level == 0 ? MAX_NG_LEVELS : level + 1;
	for (int32_t lvl = level; lvl < last; lvl++) {
		NG_HARPOON *h = &ng_harpoon[lvl];
		h->enabled = true;
		if (flags != 0xffff) h->flags = flags;
		if (top_border != 0xffff) h->top_border = (int16_t)top_border;
		if (distance != 0xffff) h->distance = (int16_t)distance;
		if (orient_x != 0xffff) h->orient_x = (int16_t)orient_x;
		if (orient_y != 0xffff) h->orient_y = (int16_t)orient_y;
		if (orient_z != 0xffff) h->orient_z = (int16_t)orient_z;
		h->speed = (int16_t)speed;
		if (gravity != 0xffff) h->gravity = (int16_t)gravity;
	}
}

const NG_HARPOON *NGHarpoon() {
	static const NG_HARPOON off = { false, 0, 0, 0, 0, 0, 0, -1, 0 };
	if (!ng_script_is_trng) {
		return &off;
	}
	if (!ng_harpoon_ready) {
		NGResetHarpoons();
	}
	// T4P_DEBUG_HARPOON_FLAGS=<n>: this level's record with other flags (and
	// switched on), e.g. 0 to try the laser sight Shadow of Darkness forbids.
	static NG_HARPOON forced;
	if (const char *spec = T4P_GETENV("T4P_DEBUG_HARPOON_FLAGS")) {
		forced = ng_harpoon[(gfCurrentLevel >= 0 && gfCurrentLevel < MAX_NG_LEVELS) ? gfCurrentLevel : 0];
		forced.enabled = true;
		forced.flags = (uint16_t)atoi(spec);
		return &forced;
	}
	return &ng_harpoon[(gfCurrentLevel >= 0 && gfCurrentLevel < MAX_NG_LEVELS) ? gfCurrentLevel : 0];
}

bool NGHarpoonInHand() {
	// 0x100dc403 -> 0x1005aeba(6), case 6 at 0x1005aeea: gun_status (table
	// +0x48 = 0x80dec2) == 4 and the REQUESTED weapon (+0x50 = 0x80dec6,
	// "ObjInLaraHandsNext") == 6. Log 781 read the second field as gun_type
	// (0x80dec4); the two differ only on the frame a switch to another weapon
	// is asked for while the harpoon is ready - from that frame on the
	// harpoon's rules are off (log 887). All three DLL users (the weapon
	// routine stub 0x100dc427, the bolt 0x1001b0ba, the sight 0x100d8a90) and
	// the no-swim block call this same routine.
	return NGHarpoon()->enabled && lara.gun_status == LG_READY && lara.request_gun_type == WEAPON_CROSSBOW;
}

bool NGHarpoonNoSwim() {
	// 0x1008100e: the "on" byte (cust +0x6ac) == 1, flags (+0x6ad) & 1,
	// water_status 1 (under water) or 2 (on the surface), 0x1005aeba(6).
	const NG_HARPOON *h = NGHarpoon();
	return h->enabled && (h->flags & NG_HRP_NO_SWIM_UNDERWATER) &&
	       (lara.water_status == LW_UNDERWATER || lara.water_status == LW_SURFACE) && NGHarpoonInHand();
}

// The table at 0x1016a39c: the crossbow aims further up and down, its arms
// follow less far to the left, and its (unused while it is held - the
// bolt's damage comes from the ammunition record) damage is 6.
static const WEAPON_INFO ng_harpoon_weapon = {
	-10920, 10920, -11830, 11830,
	-3640, 3640, -13650, 13650,
	-14560, 14560, -13650, 13650,
	1820,
	1456,
	500,
	8192,
	6,
	0,
	2,
	10,
	0
};

void NGApplyHarpoonLevel() {
	const NG_HARPOON *h = NGHarpoon();
	// The DLL writes the WHOLE record over whatever CUST_WEAPON had put
	// there a moment earlier (0x100b9da3 runs first); in a level without the
	// command it writes tomb4's own crossbow record the same way (0x100ba1d0).
	// Both are corrected (log 948, the port's ruling): this row is the BASE,
	// laid down before NGApplyWeaponCustomization applies the level's
	// CUST_WEAPON on top of it.
	if (h->enabled) {
		weapons[WEAPON_CROSSBOW] = ng_harpoon_weapon;
	}
	NGHarpoonApplyInventory(h);
	if (T4P_GETENV("T4P_DEBUG_HARPOON")) {
		fprintf(stderr, "T4P_DEBUG_HARPOON: level %d: %s, flags %#x, speed %d, gravity %d, top border %d, distance %d, "
		        "orientation %#x %#x %#x\n", gfCurrentLevel, h->enabled ? "ON" : "off", (uint32_t)h->flags, (int32_t)h->speed,
		        (int32_t)h->gravity, (int32_t)h->top_border, (int32_t)h->distance, (uint32_t)(uint16_t)h->orient_x,
		        (uint32_t)(uint16_t)h->orient_y, (uint32_t)(uint16_t)h->orient_z);
	}
}

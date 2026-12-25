#pragma once
#include <stdint.h>

// The FLEP "crossbow grenade" system - the per-ammo projectile table behind
// ABC's Lucille. Configured per level by the Plugin_FLEP Customize category 3
// record; the authoritative field order is `cbCustomizeMine` case 3 in the C
// source embedded in the level's patches.dll:
//
//   [0]      animations flag (the weapon-anim slot's own anims; our decompile
//            already behaves that way for the grenade gun, so it is only
//            parsed for the record's completeness)
//   [1..3]   per grenade-ammo i: fire as WEAPON_GRENADE (value != 6) or as a
//            WEAPON_CROSSBOW bolt (value == 6)
//   [4..6]   the *_type_carried W_AMMO bit the projectile is fired WITH,
//            encoded as an exponent: bit = 4 * (1 << value)
//   [7..9]   projectile reskin slot (CROSSBOW_BOLT / GRENADE = keep stock)
//   [10..12] fire SFX id (-1 = none)
//   [13..15] muzzle smoke flag
//
// So ABC's Lucille: "Coal Ammo" and "Exploding Coal Ammo" are EXPLOSIVE
// CROSSBOW BOLTS (single blast, straight flight) reskinned to the level's
// coal-lump slots, and only "Lucille - Fire Grenades" fires a true grenade
// (the type-5 firework). See port-changes.md "Lucille fires coal bolts".
void NGFlepCrossbowGrenadeRegisterConfig(int32_t level, int32_t num_items, const int16_t *items);

// True when the current level authored a category-3 record.
bool NGFlepCrossbowGrenadeActive();

// Per-level object setup for the reskin slots (control/draw like the stock
// projectiles) - call from InitialiseObjects, like MineCartSetup.
void NGFlepCrossbowGrenadeSetup();

// Replaces the AnimateShotgun grenade-fire FireGrenade() call when active -
// the verbatim port of the patch's fire_crossbow_grenade.
void NGFlepFireCrossbowGrenade();

// True while NGFlepFireCrossbowGrenade is inside FireCrossbow - suppresses
// the stock crossbow fire SFX (the patch's fire_crossbow_sound).
bool NGFlepInCrossbowGrenade();

// ---- FLEP's "HK Gun" (log 753): the crossbow is TR5's HK. The patch is found
// in the game's image (NGFlepExePatches()->hk_gun); this is its script side,
// `Customize=` category 1 of Plugin_FLEP (CUST_FLEP_HK), field order from
// `cbCustomizeMine` case 1 in the patches.dll source, -1 = keep:
//   [0] gun flash slot [GUN_FLASH]   [1] fire SFX [-1 = none]   [2] stop SFX [-1]
//   [3..5] which ammo type selects fire mode 1 (sniper: one shot, then 12
//          frames), 2 (burst: five shots, then 12 frames), 3 (rapid) - as an
//          exponent, bit = 4 * (1 << value) of crossbow_type_carried
//          [W_AMMO1, W_AMMO2, W_AMMO3]
//   [6..8] the inventory object of each ammo item
//   [9] hip fire also while standing still, with ACTION held
struct NG_FLEP_HK_CONFIG {
	int16_t gunflash_slot;
	int16_t sfx_fire;
	int16_t sfx_stop;
	int16_t ammo1, ammo2, ammo3;
	int16_t ammo_slot[3];
	int8_t still_hips_fire;
};
void NGFlepHKRegisterConfig(int32_t level, int32_t num_items, const int16_t *items);
// The current level's record (the patch's defaults without one).
const NG_FLEP_HK_CONFIG *NGFlepHKConfig();
// Per level, from InitialiseObjects: publishes the record and, with the patch
// on, lays the crossbow items flat in the inventory as the patch's cbInitLevel
// does.
void NGFlepHKSetup();
// The HK's fire sound (lara1gun.cpp's play_sound_hk), for the laser-sight fire
// in camera.cpp.
void NGFlepHKPlaySound();
// Lara's torso while the HK is in hand and its weapon item in states 0..4:
// the patch's special_hk_animation. True = *pprot now points into the weapon
// animation's frame and the caller reads joint 7 from there (skip 7).
bool NGFlepHKTorsoFromWeapon(int16_t **pprot);

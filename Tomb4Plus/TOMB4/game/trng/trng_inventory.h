#pragma once

// TRNG's inventory-item routine (Tomb_NextGeneration.dll 1.3.0.7, 0x1003a063,
// reached through the thunk 0x10004a7a). ONE routine serves the flipeffects
// 47..50 and 96 ("disarm Lara"), the four inventory conditions, Equipment= and
// the combine routine TRNG installs for every CombineItems= rule - so they all
// follow the same rules about what
// "one more", "one less" and "none" mean for a weapon, a box of shotgun shells
// or a waterskin. See trng_inventory.cpp for the decode.
//
// `slot` is an OBJECT slot (PUZZLE_ITEM1 .. FLARE_ITEM); any other slot does
// nothing and reads 0.
enum NG_INVENTORY_OP {
	NG_INV_OP_GET = 0,        // how many (a bit reads 0 / 1; shotgun shells = units / 6)
	NG_INV_OP_SET = 1,        // set to `value` (a bit: on for any non-zero value)
	NG_INV_OP_ADD = 2,        // one more (a bit: on; shotgun: 6 units)
	NG_INV_OP_REMOVE = 3,     // one less, never below none (a bit: off)
	NG_INV_OP_SET_FIELD = 4,  // write the whole field the item lives in
	NG_INV_OP_GET_FIELD = 5,  // read the whole field
};

// Returns the 16-bit result of a GET (0..65535 - an unlimited counter reads
// 65535), 0 for every other operation.
int32_t NGInventoryItemOp(int32_t slot, int32_t op, int32_t value);

// One Equipment= record (DLL 0x1003a8ea): a weapon slot gets its whole byte
// written, with the first ammunition type loaded when the amount names none;
// every other slot is NG_INV_OP_SET with the amount's low byte.
void NGApplyEquipment(int32_t slot, int32_t amount);

// ---------------------------------------------------------------------------
// What a weapon or a box of ammunition gives when it is picked up, in a TRNG
// game (log 779). TRNG keeps one record for each of eleven kinds of
// ammunition (StrCustAmmo: `Pickup` = Customize=CUST_AMMO's ShotsForBox,
// `PickupRegalo` = ShotsWithWeapon) and applies them to tomb4's pickup routine
// (0x43E380) at every level load - whether or not the level's script has a
// CUST_AMMO record, so its own DEFAULTS apply to every TRNG game. See
// trng_inventory.cpp for the decode.
void NGResetAmmoPickups();
// One CUST_AMMO record's two amounts, raw script words (0xffff = IGNORE).
void NGSetAmmoPickup(int32_t level, int32_t ammo_slot, uint16_t shots_for_box, uint16_t shots_with_weapon);
// tomb4's pickup routine asks this first. True = `objnum` was a weapon or a
// box of ammunition and was handled TRNG's way; false = not a TRNG game, or
// some other object - the caller goes on with tomb4's own rule.
bool NGPickedUpWeaponOrAmmo(int16_t objnum);

// The same records' Speed, Gravity and DamageForExplosion (log 780). Raw
// script words for the setter (0xffff = IGNORE).
void NGSetAmmoFlight(int32_t level, int32_t ammo_slot, uint16_t damage_for_explosion, uint16_t speed, uint16_t gravity);
// Flags (AMMO_SET_GRENADE_TIMER), Extra, IdTriggerGroupWhenHitEnemy, IdAddEffectToAmmo, IdTriggerGroupAtEnd - log 781.
void NGSetAmmoExtras(int32_t level, int32_t ammo_slot, uint16_t flags, uint16_t extra, uint16_t tg_hit, uint16_t add_effect,
                     uint16_t tg_end);
struct ITEM_INFO;
// The top of HitTarget: the loaded ammunition's "TriggerGroup when it hits an
// enemy", then AMMO_PUSH_TARGET (log 886).
void NGAmmoHitTarget(ITEM_INFO *item);
// AMMO_PUSH_LARA (log 886): Lara moves Extra units backwards when weapon
// `gun_type` fires. Called at the top of FireWeapon (`fires` = the weapon has
// ammunition) and from the two projectile routines below; nothing happens in
// a game that is not TRNG's.
void NGAmmoPushLara(int32_t gun_type, bool fires);
// FireGrenade, behind AddActiveItem / FireCrossbow, behind `speed = 512`.
// Nothing happens in a game that is not TRNG's.
void NGCustomizeFiredGrenade(ITEM_INFO *item);
void NGCustomizeFiredBolt(ITEM_INFO *item);
// TRNG's numeric patches 0xF6 (0x42AFB0: twelve frames into a two-handed gun's
// shot) and 0xF7 (0x42BC87: the revolver's shot) - log 1056: the shells that the
// loaded ammunition's AMMO_REMOVE_SHOTGUN_SHELL, AMMO_ADD_GUN_SHELL and
// AMMO_ADD_SHOTGUN_SHELL leave or add. False = not a TRNG game: tomb4's own rule.
bool NGAmmoEjectShell(int32_t weapon_type);

// CUST_WEAPON's fields that TRNG reads while the game runs (log 1223) - the
// level's record; nothing in a game that is not TRNG's.
#define NG_WEAP_DISABLE_AUTO_SHOT     0x0001
#define NG_WEAP_DISABLE_CHANGE_WEAPON 0x0002
// LaraGun, LG_READY with the fire key down (numeric patch 0x7F): 0 carry on,
// 1 the shot waits this frame (she keeps aiming), 2 the gun is empty and she
// changes to the pistols. `may_keep_empty_gun` false where the game's exe
// puts an empty gun away (AoD Redux).
int32_t NGWeaponReadyWithFireKey(int32_t gun_type, bool empty, bool may_keep_empty_gun);
void NGWeaponClearHeldShot();   // the top of LaraGun
bool NGWeaponShotHeldBack();    // asked where a weapon fires
void NGWeaponShotFired();       // GestioneSparoArma's first line - from NGAmmoPushLara's three callers
void NGWeaponCycleEnd();        // the end of a game cycle (TRNG's FineCiclo)
int32_t NGHeavyWeaponLetFrame(int32_t weapon_type);   // undraw_shotgun's frame, 21 in tomb4
void NGWeaponProjectileOrigin(int32_t weapon_type, int32_t *dx, int32_t *dy, int32_t *dz);
int16_t NGWeaponProjectileTurn(int32_t weapon_type);
// What an explosion takes from a creature: tomb4's 30, or the record's.
int32_t NGExplosionDamage();

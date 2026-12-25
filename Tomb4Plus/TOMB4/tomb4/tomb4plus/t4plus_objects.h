#pragma once

extern int16_t T4PlusGetLaraSlotID();

extern int16_t T4PlusGetPistolsAnimSlotID();
extern int16_t T4PlusGetUziAnimSlotID();
extern int16_t T4PlusGetShotgunAnimSlotID();
extern int16_t T4PlusGetCrossbowAnimSlotID();
extern int16_t T4PlusGetGrenadeGunAnimSlotID();
extern int16_t T4PlusGetRevolverAnimSlotID();
extern int16_t T4PlusGetFlareAnimSlotID();

extern int16_t T4PlusGetLaraSkinSlotID();
extern int16_t T4PlusGetLaraSkinJointsSlotID();
extern int16_t T4PlusGetLaraScreamSlotID();
extern int16_t T4PlusGetLaraCrossbowLaserSlotID();
extern int16_t T4PlusGetLaraRevolverLaserSlotID();

extern int16_t T4PlusGetLaraHolstersSlotID();
extern int16_t T4PlusGetLaraHolstersPistolsSlotID();
extern int16_t T4PlusGetLaraHolstersUzisSlotID();
extern int16_t T4PlusGetLaraHolstersRevolverSlotID();

extern int16_t T4PlusGetLaraHairSlotID();

extern int16_t T4PlusGetMotorbikeSlotID();
extern int16_t T4PlusGetJeepSlotID();
extern int16_t T4PlusGetMotorbikeExtraSlotID();
extern int16_t T4PlusGetJeepExtraSlotID();

// How many animations the level holds for an object slot (0 for a slot with none).
extern int32_t T4PlusObjectAnimCount(int32_t slot);
// A ridden vehicle takes its animation from its rider: vehicle animation =
// the vehicle slot's first + (Lara's animation - the rider slot's first). True
// when Lara's animation is one of the rider slot's AND the vehicle slot has
// that many - i.e. when the index the vehicle would use exists. Neither the
// exe nor TRNG checks; a script that forces a LARA animation on a rider
// (flipeffects 77 / 79 / 169 do not look at lara.vehicle) makes the index
// negative, and anims[] is then read in front of the table. Log 762.
extern bool T4PlusRiderAnimMirrors(int32_t vehicle_slot, int32_t rider_slot);

extern int16_t T4PlusGetMeshSwap1SlotID();
extern int16_t T4PlusGetMeshSwap2SlotID();
extern int16_t T4PlusGetMeshSwap3SlotID();
extern int16_t T4PlusGetBubblesSlotID();
extern int16_t T4PlusGetDefaultSpritesSlotID();

extern int16_t T4PlusGetHorizonSlotID();
extern int16_t T4PlusGetSkyGraphicsSlotID();
extern int16_t T4PlusGetBinocularGraphicsSlotID();
extern int16_t T4PlusGetTargetGraphicsSlotID();

extern int16_t T4PlusGetLightningConductorTargetSlotID();

extern int16_t T4PlusGetRubberBoatSlotID();
extern int16_t T4PlusGetMotorBoatSlotID();
extern int16_t T4PlusGetRubberBoatExtraSlotID();
extern int16_t T4PlusGetMotorBoatExtraSlotID();
extern int16_t T4PlusGetLaraDoubleSlotID();

extern int16_t T4PlusGetChefSlotID();

extern int16_t T4PlusGetHydraSlotID();
extern int16_t T4PlusGetHydraMissileSlotID();

extern int16_t T4PlusGetEnemyJeepSlotID();

extern void T4PlusSetupDefaultObjectCustomization();

bool T4ObjectControlRoutine(int16_t object_number, int16_t item_num);
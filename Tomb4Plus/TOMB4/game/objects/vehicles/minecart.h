#pragma once
#include "../../../tomb4/legacy_saves.h"
#include "../../../global/types.h"
#include <cstdint>

// TR3-style rideable minecart (a FLEP-plugin object; see minecart.cpp). The
// per-level configuration comes from the level's FLEP `Customize=` command,
// registered by the script parser and applied at object-init time.

// Register the minecart slot config for a level (FLEP Customize= category 4).
void NGMineCartRegisterConfig(int32_t level, int16_t minecart, int16_t vehicle_anim, int16_t mapper, int16_t animating2,
                              int16_t sfx_clunk, int16_t sfx_impact, int16_t sfx_brake, int16_t sfx_track, int16_t sfx_pully);
// Register one rollingball hazard slot for a level (FLEP Customize= category 5).
void NGMineCartRegisterHazards(int32_t level, int32_t count, const int16_t* values);
void NGMineCartRegisterAlignment(int32_t level, int16_t alignment);
void NGFlepVehicleLook();   // on the cart, a quad bike or a submarine

// Active minecart (cart-model) slot for the current level, or -1 if none.
int16_t NGMineCartSlot();

// The item stream (log 1051, minecart.cpp's SAVEGAMES).
#if T4P_LEGACY_SAVES
bool NGMineCartSlotHasSaveBits(int16_t object_number);
#endif
bool NGMineCartIsMapper(int16_t object_number);
bool NGMineCartSaved(const ITEM_INFO* item);          // a cart, its record ending with its CARTINFO
void NGMineCartSlotsUsePre1051Bits(bool old);

void MineCartSetup();       // from InitialiseObjects (after the stock object setup)
void MineCartInitialise(int16_t item_number);
void MineCartMapperInitialise(int16_t item_number);
void MineCartCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll);
bool MineCartControl();     // from LaraAboveWater while lara.vehicle is the cart; false: Lara has left it and goes on without it
void MineCartStart(ITEM_INFO* item, ITEM_INFO* l); // re-seat after savegame restore
void NGMineCartStopLoopingSounds(); // silence the ride loops when the menu opens mid-ride
void NGMineCartSetRestoreState(int16_t item_index, const CARTINFO* c); // stash chunk-0x8451 ride state for MineCartStart
void NGMineCartDiscardRestoreState(); // per level: a state no MineCartStart took is dropped

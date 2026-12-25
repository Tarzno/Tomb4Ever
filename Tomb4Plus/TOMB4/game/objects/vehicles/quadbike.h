#pragma once
#include "../../../global/types.h"
#include <cstdint>

// The quad bike of TR3, up to sixteen kinds of them in a level (an object of FLEP's plugins; see quadbike.cpp). A script names them with
// Customize= records of category 10 (the slots and the sounds), 11 (what hurts Lara on it) and 12 (the wheels and what it survives).

bool QuadBikeCustomize(int32_t level, const char* plugin, int32_t category, const int16_t* words, int32_t count);
void QuadBikeSetup();                                       // from InitialiseObjects, after the stock object setup

bool IsQuadBike(const ITEM_INFO* item);
bool IsOnQuadBike();                                        // Lara
bool QuadBikeControl();                                     // from LaraAboveWater while she is on one; false: she goes on without it
void QuadBikeSeat(ITEM_INFO* item, ITEM_INFO* l);           // she sits on it, at rest (T4P_DEBUG_MOUNT_VEHICLE)
void QuadBikeResume(ITEM_INFO* item);                       // the ride of a savegame goes on
void QuadBikeStopLoopingSounds();                           // when the menu opens

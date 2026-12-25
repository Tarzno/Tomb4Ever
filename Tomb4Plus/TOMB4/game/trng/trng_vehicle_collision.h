#pragma once
#include "../../global/types.h"

// TRNG's vehicle collision (log 1065): while Lara's jeep, motorbike or kayak runs its
// control routine, every floor height the engine asks for is raised to the top of a
// collidable moveable or static standing there - so a low object is driven over and a
// tall one is a wall. See trng_vehicle_collision.cpp.

// The flags of Customize=CUST_BIKE_VS_ENEMIES (Tomb_NextGeneration.h, HIT_*): the high
// six bits of each word, the slot in the low ten.
#define NG_HIT_KILL         0x0400
#define NG_HIT_PUSH_AWAY    0x0800
#define NG_HIT_HURT         0x1000
#define NG_HIT_WALL         0x2000
#define NG_HIT_EXPLODE      0x4000
#define NG_HIT_BIKE_EXPLODE 0x8000
#define NG_HIT_MASK_SLOT    0x03ff
#define NG_HIT_MASK_FLAGS   0xfc00

// The table per level: TRNG's twenty defaults (InitCustomize), then the script's
// records - a [Title] record reaches every level, a level's own only that level.
void NGBikeVsEnemiesReset();
void NGBikeVsEnemiesSet(uint32_t level, uint16_t value);
// The flags the current level gives the slot; false when the slot is not in the table.
bool NGBikeVsEnemiesFlags(int32_t slot, uint16_t* flags);

// Around the vehicle's control routine (TRNG's EseguiVeicoli, patch 0xE at exe 0x4209C9).
void NGVehicleCollisionBegin(int16_t vehicle_item_number);
void NGVehicleCollisionEnd();

// At the end of GetHeight (TRNG's AdvGetHeight, hook at exe 0x44A082): the floor height
// as the vehicle sees it. Only called while the collision is on.
extern bool ng_vehicle_collision_on;
int32_t NGVehicleCollisionFloor(int32_t height, int32_t x, int32_t y, int32_t z);

// Part 2 (log 1067): the motorbike's reactions, TRNG's patch 0x12D - called in BikeControl
// after its room change, before Lara takes the bike's place. May change the bike's place,
// speed and turn, `*hit_wall` (13 when it met something), Lara's and the object's health,
// and start an AZ_PUSH_AWAY record. Returns 1 when it blew the bike up.
int32_t NGCollBikeFinale(int32_t* hit_wall, int32_t killed);
// Patch 0x12E: may the bike's stock enemy routine run this slot's creature over?
bool NGBikeMayRunOver(int32_t slot);
// The AZ_PUSH_AWAY record's tick (progressive actions).
struct NGProgressiveAction;
void NGPushAwayTick(NGProgressiveAction* r);

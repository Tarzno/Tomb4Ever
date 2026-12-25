#pragma once
#include "../../../global/types.h"

void InitialiseBike(int16_t item_number);
// The exe's TriggerExhaustSmoke (0x4643A0, the bike's) for TRNG's AddEffect smoke (log 804).
void T4PlusTriggerBikeExhaustSmoke(int32_t x, int32_t y, int32_t z, int16_t angle, int32_t velocity, int32_t thing);
void DrawBikeExtras(ITEM_INFO* item);
// Is this bike / jeep item's speedometer drawn this frame (stock or TRNG's rule; bike.cpp).
bool VehicleSpeedoIsDrawn(ITEM_INFO* item, int32_t vehicle_slot);
void TriggerBikeBeam(ITEM_INFO* item);
int32_t GetOnBike(int16_t item_number, COLL_INFO* coll);
void DrawBikeBeam(ITEM_INFO* item);
void BikeExplode(ITEM_INFO* item);
// What blew the bike up, for T4P_DEBUG_BIKE (set before each BikeExplode).
extern const char* bike_explode_reason;
void AnimateBike(ITEM_INFO* item, int32_t hitWall, int32_t killed);
void BikeStart(ITEM_INFO* item, ITEM_INFO* l);
int32_t TestHeight(ITEM_INFO* item, int32_t z, int32_t x, PHD_VECTOR* pos);
void BikeCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll);
int32_t BikeBaddieCollision(ITEM_INFO* bike);
void BikeCollideStaticObjects(int32_t x, int32_t y, int32_t z, int16_t room_number, int32_t height);
int32_t BikeDynamics(ITEM_INFO* item);
void BikeControl(int16_t item_number);
void BikeStandStill(ITEM_INFO* item);

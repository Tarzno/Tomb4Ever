#pragma once
#include "../global/types.h"

int32_t GetMoveableBlockHeight(int16_t item_number);
void InitialiseMovingBlock(int16_t item_number);
void MovableBlock(int16_t item_number);
// `over`: which squares the trapdoor covers; without it a block must stand at its exact place, as TRNG asks.
void NGWakePushablesOnTrapdoor(ITEM_INFO *trapdoor, bool (*over)(ITEM_INFO *trapdoor, int32_t x, int32_t z) = nullptr);
void NGSyncPushablePlatforms();
void NGResetPushablePlatforms();
bool NGIsBridgeSlot(int32_t object_number);
void MovableBlockCollision(int16_t item_number, ITEM_INFO* laraitem, COLL_INFO* coll);
void InitialisePlanetEffect(int16_t item_number);
void ControlPlanetEffect(int16_t item_number);
void DrawPlanetEffect(ITEM_INFO* item);

// Apply / undo a climbable pushable's own floor raise. NOT interchangeable with
// AlterFloorHeight(-h)/AlterFloorHeight(+h) - see the comment on the definition
// in moveblok.cpp: the -127 sentinel makes that pair lossy.
// TRNG services 39 / 40 (StartMoveItem / EndMoveItem in the plugin SDK), log 894.
bool NGPushableStartMove(int16_t item_number);
void NGPushableEndMove(int16_t item_number);
bool NGPushableMovedByPlugin(int16_t item_number);
void NGClimbablePushableRaise(int16_t item_number, int32_t climbable_block_height);
void NGClimbablePushableUnraise(int16_t item_number, int32_t climbable_block_height);
bool NGClimbablePushableFloorIsRaised(int16_t item_number);
bool NGClimbablePushableFloorIsRaisedAt(int16_t item_number, FLOOR_INFO *floor);
void NGClimbablePushableSyncRaise(int16_t item_number, int32_t climbable_block_height);
void NGResetClimbablePushableRaises(void);
void NGClimbablePushableHealSunk(int16_t item_number);
void NGClimbablePushableHealSunkAll(void);

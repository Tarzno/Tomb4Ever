#pragma once
#include "../../../global/types.h"

extern void lara_as_parallelbars(ITEM_INFO* item, COLL_INFO* coll);
extern void lara_as_pbleapoff(ITEM_INFO* item, COLL_INFO* coll);

extern void ParallelBarsCollision(int16_t item_num, ITEM_INFO* l, COLL_INFO* coll);
// CUST_PARALLEL_BARS charge system (log 825).
void NGParallelBarsResetCharge();
// Savegame chunk 0x800F +0x42 / +0x44 (log 1051): the turns made, the frames swung.
void NGParallelBarsGetCharge(int32_t *turns, int32_t *frames);
void NGParallelBarsRestoreCharge(int32_t turns, int32_t frames);
void NGParallelBarsDrawHud();
// T4P_DEBUG_PB_ACTION=<n> (log 1180): whether Lara's own routines see ACTION this frame.
bool NGDebugParallelBarsAction(ITEM_INFO* l);
// Set by LaraAboveWater to that frame's decision, consumed by NGProcessAnimations (log 1181).
extern bool ng_debug_pb_action_for_records;

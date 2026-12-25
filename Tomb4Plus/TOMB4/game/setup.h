#pragma once
#include "../tomb4/legacy_saves.h"
#include "../global/types.h"

void ObjectObjects();
void TrapObjects();
void BaddyObjects();
void BuildOutsideTable();
void reset_cutseq_vars();
void ClearFootPrints();
void InitialiseGameFlags();
void InitialiseLara();
void InitialiseObjects();
void GetAIPickups();
void GetCarriedItems();
void InitTarget();
void SetupGame();

#if T4P_LEGACY_SAVES
// ANIMATING16_MIP's records in a save written before log 1101 (setup.cpp).
bool T4PlusMip16HasPre1101Question(int32_t level_items);
void T4PlusMip16UsesPre1101Bits(bool old);
#endif

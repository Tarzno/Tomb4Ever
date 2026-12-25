#pragma once
#include "../../global/types.h"

// TRNG's mini-sub (slot 486, ENEMY_SUB_MARINE), its far model (487,
// ENEMY_SUB_MARINE_MIP) and its torpedo (488, SUB_MARINE_MISSLE) - log 1102.
// See trng_minisub.cpp.

// From BaddyObjects: the three slots as TRNG sets them up (InitSlot; DLL 1.3.0.7
// 0x100bb614 and the C code around 0x100bc310).
void NGSetupMinisubObjects();
void NGMinisubControl(int16_t item_number);
void NGTorpedoControl(int16_t item_number);

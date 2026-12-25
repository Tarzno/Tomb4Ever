#pragma once
#include "../../tomb4/legacy_saves.h"

void NGSetupNGObjects();

#if T4P_LEGACY_SAVES
// Log 1100: TRNG's save bits on its panels and the laser head's base and crest.
bool NGTRNGSlotsHavePre1100Question(int32_t level_items); // a level with such an item, the slot still TRNG's
void NGTRNGSlotsUsePre1100Bits(bool old);                 // their old bits, for a save written before log 1100
#endif

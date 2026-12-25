#pragma once
#include "../../global/types.h"

// TRNG's mist emitter by OCB (log 1062) - see trng_mist_emitter.cpp.
//
// Called from WaterFall (the WATERFALLMIST control) after its distance test, where
// TRNG's patch 0x10D sits. True when the item was handled: a TRNG game and an OCB
// other than 0 - the stock mist and its sound are then skipped.
bool NGMistEmitterByOcb(ITEM_INFO *item);

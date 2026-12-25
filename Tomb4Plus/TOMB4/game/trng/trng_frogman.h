#pragma once
#include "../../tomb4/legacy_saves.h"
#include "../../global/types.h"

// TRNG's frogman (slot 489, FROG_MAN) and his harpoon (slot 490,
// FROG_MAN_HARPOON) - log 1061. See trng_frogman.cpp.

// The harpoon's kind in FX_INFO::flag1 - the enemy-missile routine's case 7.
#define NG_MISSILE_FROGMAN_HARPOON 7

// From BaddyObjects: the two slots as TRNG sets them up (DLL 1.3.0.7 0x100bc341).
void NGSetupFrogmanObjects();
void NGFrogmanControl(int16_t item_number);

#if T4P_LEGACY_SAVES
// The save reader: a save written before log 1061 holds the frogmen's records in
// the slot's old layout (no intelligent, no save bits) - see sgRestoreLevelData.
bool NGFrogmanHasPre1061Question(int32_t level_items);
void NGFrogmanSlotUsesPre1061Bits(bool old);
#endif

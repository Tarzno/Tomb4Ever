#pragma once
#include "../../tomb4/legacy_saves.h"
#include "../../global/types.h"

// TRNG's fish (slot 491, FISH_EMITTER) - log 928. See trng_fish.cpp.

// A swarm record (Scarabs[]) whose On byte is this value is a fish.
#define NG_SWARM_FISH 2

void NGInitialiseFishEmitter(int16_t item_number);
void NGFishEmitterControl(int16_t item_number);

// Once a frame before the swarm records are stepped (TRNG's patch 0xFE).
void NGFishPrepareFrame();
void NGUpdateFish(SCARAB_STRUCT* fx, int32_t index);
void NGDrawFish(SCARAB_STRUCT* fx);

// Level set-up (TRNG's patch 0xFC): every fish record is freed.
void NGClearFish();
// Flipeffect 343: free the fish of one FISH_TYPE_ (0 all ... 6 angel fish).
void NGFishClearType(int32_t type);

// Chunk 0x803E. A record is 18 bytes, TRNG's StrSalvaFish.
#define NG_FISH_SAVE_RECORD_SIZE 18
int32_t NGFishCount();
// Writes up to max_records records, returns how many.
int32_t NGFishWriteSaveRecords(uint8_t* out, int32_t max_records);
void NGFishRestoreBegin();
void NGFishRestoreRecord(const uint8_t* rec);

#if T4P_LEGACY_SAVES
// A save from before log 928 holds a triggered emitter as a bare record.
void NGFishEmitterTriggeredInOldSave(int16_t item_number);
#endif

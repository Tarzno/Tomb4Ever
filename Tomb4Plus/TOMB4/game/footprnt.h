#pragma once
#include "../global/types.h"

void AddFootPrint(ITEM_INFO* item);
void S_DrawFootPrints();

// PlugIn_footprints (log 685): its per-material table (plugin Customize= CUST 1,
// 7 items) and its two flipeffects.
void NGFootprintsRegisterMaterial(int32_t level, const int16_t *items, int32_t count);
bool NGFootprintsFlipEffect(int32_t flip_number, int32_t param);
void NGFootprintsResetList();

// Its data in TRNG's savegame chunk 0x8046 (log 1111): the maximum and the prints on the
// floor, as the plugin's cbSaveMyData / cbLoadMyData have them.
int32_t NGFootprintsPluginNumber();
bool NGFootprintsPluginDataWritable();
int32_t NGFootprintsPluginDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global);
bool NGReadFootprintsPluginData(const uint16_t *words, int32_t count, bool hub_block);

extern FOOTPRINT FootPrint[];
extern int32_t FootPrintNum;
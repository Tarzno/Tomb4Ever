#pragma once

#include <stdint.h>

// Plugin_Cranes (Paolone's SDK sample plugin; its source is in
// resources/PLUGIN_SDK_STORE/Plugin/plugin_Cranes_VC2010_sources): the swinging
// crane (object type 1, automatic or driven) and its control panel (type 2).
// Shadow of Darkness declares it for one automatic crane in its second level.
// See the .cpp (logs 782, 894).
void NGCranesRegisterAssignSlotHandler();

// Per level: no falling items.
void NGCranesResetLevel();
// Once a frame, with TRNG's progressive actions: the plugin's falling items.
void NGCranesTickFallingItems();
// T4P_DEBUG_CRANE_DRIVE: start driving a crane without a panel (test hook).
void NGCranesDebugFrame();
// Is this item Plugin_Cranes' swinging crane (a vehicle Lara can drive)?
bool NGCranesIsCrane(int16_t item_number);

// TRNG's CollideItemConCustom (0x10011568): does `item`'s animation box touch the box
// `box` (min x, max x, min y, max y, min z, max z) of an object at (x, y, z) turned by
// `orient` (quarter turns only), widened by `tolerance` in x and z?
struct ITEM_INFO;
bool NGCollideItemWithBox(ITEM_INFO* item, int32_t x, int32_t y, int32_t z, const int16_t* box, int16_t orient,
                          int32_t tolerance);
// TRNG's IsCollisioneConItems (0x1004b58f) with no size filters: would the item at
// (x, y, z) touch a moveable or static of its room or the rooms its portals join?
bool NGIsCollidingWithSomeItem(int16_t item_number, bool ignore_lara, int32_t x, int32_t y, int32_t z,
                               int16_t room_number, uint32_t max_distance);

// The port's own savegame chunk 0x846F: the falling items, 11 words each. Written only when the
// game's Plugin_Cranes.dll is a build whose save layout the port does not know; read from older saves.
int32_t NGCranesFallingItemCount();
int32_t NGCranesWriteFallingItems(uint16_t* out, int32_t max_words);
void NGCranesRestoreFallingItem(const uint16_t* words);

// TRNG's chunk 0x8046 (log 1110): the plugin's own save data - LOCAL and GLOBAL empty, the
// falling items as its 32-byte progressive-action records (the layout: the .cpp, and
// docs/trng_savegame_format.md, "Plugin_Cranes' chunk"). Writable when the game is a TRNG
// game whose folder has Plugin_Cranes.dll in one of the two builds the port knows (the
// shipped 2016 one, the SDK's 2017 one). The words after the chunk's tag (the number, the
// tokens, the end words), or 0; a chunk's words, true when they are Cranes' (by its number
// and the tokens' shapes) and were applied.
int32_t NGCranesPluginNumber();
bool NGCranesPluginDataWritable();
int32_t NGCranesPluginDataWords(uint16_t* out, int32_t max_words, bool with_local, bool with_global);
bool NGReadCranesPluginData(const uint16_t* words, int32_t count, bool hub_block);

#pragma once

#include <cstdint>

struct ITEM_INFO;
struct COLL_INFO;

// Plugin_Freeclimbing_Krystian (log 783): Lara climbs along 45-degree
// monkey-swing ceilings. Nine Lara states (130..138) with their own control
// and collision routines, five extensions of stock states, and the 38
// animations of the slot the script names with `AssignSlot= <slot>, 1`.
// Secrets of Cleopatra's Tomb declares it in all three levels. See the .cpp.

void NGFreeclimbRegisterAssignSlotHandler();

// Level load, before the AssignSlot handlers run: forgets the previous level's
// slot and the saved "left leg" byte, and puts the plugin's routines into (or
// takes them out of) the Lara state tables.
void NGFreeclimbLevelSetup();

// The plugin's five CB_STATE_ID_LARA_CTRL / CBT_AFTER callbacks (states 10, 11,
// 56, 61 and 75): call right after the state's control routine.
void NGFreeclimbAfterLaraControl(ITEM_INFO* item, COLL_INFO* coll);

// The plugin's Local save data, the leg byte - in the port's private chunk 0x8464 until log 1125, which older
// saves still carry; written there now only when the chunk below cannot be.
uint16_t NGFreeclimbGetSavedState();
void NGFreeclimbRestoreSavedState(uint16_t state);

// TRNG's chunk 0x8046 for the plugin (log 1125): its number (NGTrngPluginNumber), then LOCAL {3, 2, the leg byte
// and a spare byte}, the progressive actions {3, 1, 0}, an empty GLOBAL {2, 3} (the plugin's one-byte struct, which
// its AddNGToken leaves out) and {0, 0}. Writable only with the build read (39,424 bytes); a reader refuses another
// shape whole.
int32_t NGFreeclimbPluginNumber();
bool NGFreeclimbPluginDataWritable();
int32_t NGFreeclimbPluginDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global);
bool NGReadFreeclimbPluginData(const uint16_t *words, int32_t count, bool hub_block);

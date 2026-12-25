#pragma once

#include <stdint.h>

// Plugin_Drones (Paolone's SDK, resources/PLUGIN_SDK_STORE/Plugin/plugin_Drones_VC2010_sources), log 1318: a quadcopter Lara
// flies with a remote control, or triggers fly it. What it is and what the port corrects: the .cpp.

// Is this the plugin's name, and does the plugin run (its DLL in the game's folder)?
bool NGIsDronesPluginName(const char *plugin);
bool NGDronesPresent();

// Customize=CUST_DRONE (its number 1): the fourteen fields.
void NGDronesRegisterCustomize(int32_t level, const int16_t *words, int32_t count);

// Flipeffects 47 - 74 and conditions 1 - 18. `word`: Timer its low byte, (E) the next seven bits; *answer: when a floor trigger
// may run it again (0 always, 1 not while Lara stays, 2 never). False: the plugin has no such number.
bool NGDronesHasTrigger(int32_t number, bool is_condition);
bool NGDronesFlipEffect(int32_t number, uint16_t word, uint32_t flags, int32_t *answer);
bool NGDronesCondition(int32_t number, int32_t object, int32_t extra);
bool NGDronesConditionHasExtra(int32_t number);

// The level: the slots' routines; before a savegame's or the hub's data; when all of it is there.
void NGDronesSetupObjects();
void NGDronesLevelStart();
void NGDronesInitLevel();
// Once a frame, with TRNG's progressive actions.
void NGDronesFrame();

// An item chosen in the inventory (TRNG's patch 0x53): true when it was the controller or a folded drone and Lara uses it.
bool NGDronesUseItem(int32_t item_slot);
// An item has come into Lara's hands (GT_PICKED_UP_ITEM).
void NGDronesPickedUp(int32_t object_number);
// The savegame list opens or closes over the game.
void NGDronesPanel(bool opens);
// Battery + folded drone = full folded drone, one way (NGGetCombineItems); and that it was done.
bool NGDronesCombineRule(int16_t *first, int16_t *second, int16_t *final_slot);
void NGDronesCombined();
// The drone's own splash is a silent one (SetupSplash).
extern bool ng_drone_quiet_splash;

// TRNG's chunk 0x8046 (trng_cinv_savedata.h): where the folded drone lies, the running actions, the plugin's whole record.
int32_t NGDronesNumber();
bool NGDronesDataWritable();
int32_t NGDronesDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global);
bool NGReadDronesData(const uint16_t *words, int32_t count, bool hub_block);

#pragma once

#include <stdint.h>

struct ITEM_INFO;

// Plugin_Camera (log 1112; log 911 read its hooks): the one build fifteen Beyond the Basics games
// ship (27,648 bytes, no source, no .trg). While its switch is on, a camera of its own takes the
// place of the exe's ChaseCamera: the point B units from the camera's target along one axis, at the
// target's height, which the camera approaches by 1/C of the way each frame, looking at the target.
// Five flipeffects set it up; no installed level performs one, so in every installed game it stays
// off - built from the DLL for the levels that will (the port's ruling: a general
// engine). Its four settings are its savegame data, in TRNG's chunk 0x8046.

// The game folder ships the DLL, the script does not disable it, and it is the build read here.
bool NGPluginCameraPresent();
// True for the script's name of the plugin ("Plugin_Camera", any case, ".dll" or not).
bool NGIsPluginCameraName(const char* plugin_string);

void NGPluginCameraLevelStart();                                  // cbInitLoadNewLevel's tail (0x10001595)
bool NGPluginCameraFlipEffect(int32_t flip_number, int32_t timer); // cbFlipEffectMine (0x100015b0); false: not 1-5
bool NGPluginCameraChase(ITEM_INFO* item);                         // the call at 0x444490 (0x10001000); false: ChaseCamera
void NGPluginCameraAfterLaraControl();                             // CB_LARA_CONTROL, CBT_AFTER (0x10001810)

// TRNG's chunk 0x8046 (docs/trng_savegame_format.md, "Plugin_Camera's chunk").
int32_t NGPluginCameraNumber();
bool NGPluginCameraDataWritable();
int32_t NGPluginCameraDataWords(uint16_t* out, int32_t max_words, bool with_local, bool with_global);
bool NGReadPluginCameraData(const uint16_t* words, int32_t count, bool hub_block);

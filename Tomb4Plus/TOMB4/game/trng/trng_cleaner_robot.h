#pragma once

#include <stdint.h>

#include <vector>

// Plugin_Cleaner (Paolone's SDK, resources/PLUGIN_SDK_STORE/Plugin/plugin_cleaner_robot_vc2010_sources), log 1321: Tomb Raider 3's
// cleaning robot. What it is and what the port corrects: the .cpp. It has no trigger, no OCB and no line in the script.

void NGCleanerSetupObjects();    // cbInitObjects: slot 498
void NGCleanerResetLevel();      // cbInitLoadNewLevel: no sparks
void NGCleanerFrame();           // cbProgrActionMine: the sparks of its cables

// The sparks as the plugin's progressive actions, for its chunk 0x8046 (trng_plugin_template_data.cpp).
int32_t NGCleanerWriteSparks(std::vector<uint16_t> &out);                 // how many; `out` gets their records
bool NGCleanerReadSparks(const uint16_t *records, int32_t count);         // false: not the plugin's own

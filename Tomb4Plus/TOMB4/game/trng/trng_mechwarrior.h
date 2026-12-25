#pragma once

#include <stdint.h>

struct ITEM_INFO;

// Plugin_MechWarrior (Paolone's SDK, resources/PLUGIN_SDK_STORE/Plugin/plugin_MechWarrior_vc2010_sources), log 1319: a walking
// machine Lara drives. What it is and what the port corrects: the .cpp. It has no trigger, no script command and nothing of its
// own in a savegame (trng_plugin_template_data.h).

bool NGMechWarriorPresent();                      // the level loads the plugin
bool NGIsMechWarrior(const ITEM_INFO *item);      // the plugin runs, and the item is its machine
void NGMechWarriorSetupObjects();                 // cbInitObjects: slots 500 and 501

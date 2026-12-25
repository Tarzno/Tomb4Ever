#pragma once
#include "../../tomb4/legacy_saves.h"

#include "../../global/types.h"

// Plugin_Blade (BradTRe's AnotherBloodyChristmas, level 5 "Violent Night", and
// any other level shipping the DLL): the CATWALK_BLADE slot is repurposed
// into a spinning instant-kill blade, not the classic swinging one.
//
// The plugin's control (RE'd from Plugin_Blade.dll proc 0x10001680, installed
// via CB_INIT_OBJECTS onto slot CATWALK_BLADE with collision=NULL and the flag
// word 0x368 - its save bits, log 1116) spins the
// blade mesh and instant-kills Lara on contact while armed, and pushes her out
// as a solid body while disarmed. See trng_blade.cpp for the exact behaviour.
//
// Plugin_Blade defines no script triggers, so it never needs a "Plugin="
// script record - the gate is the DLL's presence in the level folder (see
// NGBladeIsInstalled in trng_blade.cpp for the RE evidence this matches how
// Tomb_NextGeneration.dll's own loader discovers it).

// The per-level object-table override. Call once per level setup, after the
// stock object table is built; a no-op unless the level ships Plugin_Blade.dll
// (or declares it via script, for the hypothetical level that does).
void NGBladeSetupSlot();

// The replacement control installed on the CATWALK_BLADE slot.
void NGBladeControl(int16_t item_number);

#if T4P_LEGACY_SAVES
// The slot carries the plugin's flag word 0x368 - save_position among it - since log 1116; a save the
// port wrote before holds an armed blade's record without its place. RestoreLevelData asks whether the
// level has a blade with the new bits, and reads with the old ones when only that parses.
bool NGBladeHasPre1116Question(int32_t level_items);
void NGBladeSlotUsesPre1116Bits(bool old);
#endif

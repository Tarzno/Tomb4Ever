#pragma once

#include <stdint.h>

// Plugin_DesertEagle (log 1128) - TRBiohazard's. The script does not declare it; TRNG loads it from the folder
// (number 4 there). What it does is keep a holstered pistol (or uzi) on Lara's left thigh while the revolver -
// the game's Desert Eagle - is out or holstered: TRBiohazard's LARA_HOLSTERS and LARA_HOLSTERS_SIXSHOOTER have
// empty holster meshes. Its savegame data in TRNG's chunk 0x8046: LOCAL 6 bytes {which of the two to show, "the
// level start has run", a 4-byte copy of a mesh pointer the plugin reads afresh every frame}, the template's
// GLOBAL byte, no progressive action. The trace and the layout: trng_deserteagle.cpp's head.
//
// T4P_DEBUG_DESERTEAGLE=1 prints each chunk written and read and every change of the state or of the two mesh
// entries it swaps.

// At a level start (TRNG's cbInitLoadNewLevel), before a savegame's or a hub block's data is read.
void NGDesertEagleLevelStart();
// The plugin's CB_INIT_LEVEL, after the savegame / hub restore (gameflow DoLevel, beside Plugin_BASS's).
void NGDesertEagleInitLevel();
// Its CB_CYCLE_BEGIN, every frame beside Plugin_Kitten's.
void NGDesertEagleCycleBegin();

int32_t NGDesertEagleNumber();
bool NGDesertEagleDataWritable();
int32_t NGDesertEagleDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global);
bool NGReadDesertEagleData(const uint16_t *words, int32_t count, bool hub_block);

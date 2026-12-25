#pragma once
#include <cstdint>

// Plugin_FLEP's own savegame data in TRNG's chunk 0x8046 (log 1108; docs/trng_savegame_format.md,
// "Plugin_FLEP's chunk"). The plugin compiles the C source the game's patches.dll carries (libtcc) at
// start-up and hands it two helpers, pWriteMyData / pReadMyData; what the LOCAL block holds is that
// source's cbSaveMyData - per game, not per plugin build. The port reads the same source:
//
//   twenty games (the sixteen Beyond the Basics games, Lair of the Monkey King, The Cursed Conundrum,
//   Cleopatra's Tomb, Another Bloody Christmas), LOCAL 14 bytes:
//     +0  long   patch_secret_counter_status - the "Level secrets counter" patch's switch: 1 from the
//                title's level load, set by flipeffect 1; that patch is on in no installed game
//     +4  long   camera_bounce_strength      - "Quake camera" (log 748): -66 at every level load,
//                -Timer by flipeffect 2, -Current Value by 3
//     +8  short  camera_bounce_item_number   - -1, or the item the quake is centred on (flipeffect 5)
//     +10 long   camera_bounce_status        - 1 while the quake runs (flipeffects 4 / 5), 0 (6)
//   Kitten, LOCAL 4 bytes: patch_secret_counter_status only.
//   GLOBAL, one byte, written by hand as a token {3, 3, byte} (the high byte of its word is what the
//     reallocated buffer held); never used. Progressive actions: the SDK's list, which no code of the
//     plugin fills - a count of 0.
//
// The three builds the games ship (1aadf35e: twenty games; e3210c29: Kitten; 3c2308b3: Mists of
// Avalon, whose script disables it) share this template - and pReadMyData (0x10001060 in all three)
// copies a field only when no more bytes remain than the field needs (`cmp [remaining], size; ja`), so
// the original reads nothing of a 14-byte block back: a load, or re-entering a hub level, leaves the
// earthquake at its level-load state. The port reads every field - a deliberate deviation (the port's
// ruling, docs/deliberate-deviations.md). Kitten's single field is read by both.

// The words of the plugin's chunk after its tag (the number first); 0 when the port writes none.
int32_t NGFlepPluginDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global);
// True when the game folder's Plugin_FLEP.dll runs (not disabled) and the game's patches.dll saves
// fields the port knows (it logs the plugin's number once).
bool NGFlepPluginDataWritable();
// ... and those fields include the earthquake's three (then the port's chunk 0x8467 is not written).
bool NGFlepPluginDataCarriesQuake();
int32_t NGFlepPluginNumber();
// A chunk 0x8046's words after its tag. True when they are FLEP's (its token sizes, plausible
// values) and were applied.
bool NGReadFlepPluginData(const uint16_t *words, int32_t count, bool hub_block);

// Plugin_FlexiblePatcher's (log 1127; docs/trng_savegame_format.md, "Plugin_FlexiblePatcher's chunk"):
// FLEP shipped as a TRNG plugin - the patches (patches.fpd) applied by the DLL, whose routines are compiled
// into it (no libtcc). One build, version 20 (375,296 bytes, md5 6f1c71a2), Easter Gardens only. Its
// pcbSaveMyData (DLL 0x10013670) writes one packed MY_DATA of 28 bytes through pWriteMyData:
//     +0  long   patch_secret_counter_status   } the same four fields as Plugin_FLEP's, kept in the
//     +4  long   camera_bounce_strength        } same port state (trng_flep_patches.h): 1 from the
//     +8  short  camera_bounce_item_number     } title's level load; -66, -1, 0 at every level load
//     +10 long   camera_bounce_status          }
//     +14 char   LaraElectric                  - flipeffects 12 / 13, the electricity on Lara
//     +15 short  LaraElectricIndex             - -1 or its Parameters= row (PARAM_FLEP_LARA_ELECTRIC)
//     +17 short  HeadlightIndex                - flipeffects 14 / 15: -1 or PARAM_FLEP_HEADLIGHT's row
//     +19 long   SubMaximumVelocity            - the TR3 submarine: 0x400000 at a level load
//     +23 short  SubWakeVehicle                - -1 or the submarine's item
//     +25 ushort TRNGCustHairOverride          - flipeffect 16; a load with it set hides TRNG's hair
//     +27 uchar  LaraBreath                    - the submarine's breath bubbles
// cbInitLoadNewLevel (0x10013830) resets all of them; its pcbLoadMyData (0x10013740) reads the 28 bytes
// at once (the same `<=` test as Plugin_FLEP's, which here passes: the block is exactly the size asked).
// GLOBAL: the template's one byte, written by hand as {3, 3, byte}; no progressive actions.
// In Easter Gardens nothing changes the 28 bytes: the script declares FlexiblePatcher (as number 2) and uses none of its
// flipeffects or objects, and no patch the game switches on calls a routine that reads them (log 1127 had it that the
// script did not declare it). Bytes 14-18 and 25-26 are the state of flipeffects 12-16, which the port runs
// since log 1311 (trng_flep_triggers.h), 19-24 and 27 the submarine's, which it has since log 1317 (submarine.h).
int32_t NGFlexPatcherDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global);
// True when the game folder's Plugin_FlexiblePatcher.dll is the build above (it logs the number once).
bool NGFlexPatcherDataWritable();
int32_t NGFlexPatcherNumber();
// A chunk 0x8046's words after its tag. True when they are FlexiblePatcher's and were applied.
bool NGReadFlexPatcherData(const uint16_t *words, int32_t count, bool hub_block);
// The plugin's cbInitLoadNewLevel for bytes 14-27 (the earthquake's reset is NGFlepQuakeReset's).
void NGFlexPatcherLevelStart();

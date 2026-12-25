#pragma once
#include "../global/types.h"

// OLD SAVEGAMES OF THIS PORT - SWITCHED OFF (log 1293, 2026-12-22).
//
// While the port's savegame format was being found (2026-07 .. 2026-12) it wrote forms that only its own
// later builds could read: item records in slot layouts since replaced by TRNG's, private chunks since
// replaced by TRNG's own, damage that a fault of the day left in a file. The player's savegames of that
// time were converted to today's format on 2026-12-21 (log 1292; the originals are in legacy_saves/), so
// the readers and heals for those forms are compiled only with
//
//     T4P_LEGACY_SAVES 1
//
// They wait here until play has shown that nothing needs them; then they are DELETED:
// `grep -rn T4P_LEGACY_SAVES TOMB4` names every place, and the `#if` half of each is what goes.
//
// With the switch at 0 an old form is not read, but NAMED: T4POldSaveForm() writes one log line per form
// and load ("unsupported old savegame: ..."), which the log greps, the sweep and the game manager count.
//
// WHAT IS NOT BEHIND THE SWITCH, and must not be deleted with it:
//  * every form the Windows original (stock exe, TREP, any TRNG or plugin build) writes - the short classic
//    struct of 15867 bytes, a creature's enemy as a pointer, TRNG's chunks in each DLL version's layout;
//  * the port's private chunks that are still written while a plugin's DLL is of a build whose data the port
//    does not know: 0x8438 0x8457 0x845C 0x8465 - 0x8469 0x846B - 0x846D 0x846F - 0x8471;
//  * tests that keep a count, an index or a size of the FILE within bounds;
//  * one repair that is on in every build: a single-shot GlobalTrigger saved as waiting (chunk 0x801A,
//    trng_savegame.cpp). The conversion of log 1292 had carried it over; the player's 83 savegames that held it were
//    converted once more on 2026-12-22, so THIS ONE GOES TOO when the switched-off readers are deleted;
//  * the names "LEGACY_SAVEGAME_INFO", "ReadLegacySavegameStruct" and their like: they mean the classic
//    32-bit layout, which is today's format.
//
// To convert an old savegame (CONVERT=<slot>, tools/saves_convert.py) the readers must be there: build
// with -DT4P_LEGACY_SAVES=1 or use the numbered engine tomb4plus_1292c.
#ifndef T4P_LEGACY_SAVES
#define T4P_LEGACY_SAVES 0
#endif

// A savegame is about to be read: forget what the last one held.
void T4POldSaveFormsReset();
// How many different old forms the savegame read last held (CONVERT= refuses such a file).
int32_t T4POldSaveForms();
// Names an old form met while reading - once per form and load.
void T4POldSaveForm(const char* form);
// Ends the program with a message: the file cannot be read any further without harm.
void T4POldSaveStop();

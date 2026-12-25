#pragma once

#include <cstdint>

// TRNG's `SavegamePanel=` - a level's own load/save screen, replacing the
// classic tomb4 list. See NG_SAVEGAME_PANEL in trng_script_parser.h for the
// record, and trng_savegame_panel.cpp for where every layout number came from.
//
// Mists of Avalon is the installed level that uses it: eleven of its level
// blocks (the title level included) ask for SPL_LEFT_IMAGE_BOTTTOM_INFO over
// image2.bmp, which is why its load/save screens are meant to match its PDA.

// True when the CURRENT level configures a panel. When it does, DoLoadSave
// hands the whole screen to NGSavegamePanelDo below.
bool NGSavegamePanelActive();

// How many slots this level's panel lists - the record's NumberOfSave, clamped
// to the engine's own MAX_SAVEGAMES. TRNG allows up to 100; we have 32, which
// covers every installed level (the largest asks for 30).
int32_t NGSavegamePanelSlotCount();

// The drop-in replacement for DoLoadSave's body, with the same contract:
// called once per frame while the load/save screen owns the display, draws it,
// and returns the chosen slot index or -1 to keep going.
int32_t NGSavegamePanelDo(int32_t load_or_save);

// Call when the load/save screen opens, so it always starts on a sane row
// (the classic panel keeps its selection in a function-static; this mirrors
// that, but the scroll window has to be re-derived from the selection).
void NGSavegamePanelReset();

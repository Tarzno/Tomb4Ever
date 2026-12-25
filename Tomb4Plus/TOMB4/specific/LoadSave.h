#pragma once
#include "../global/types.h"
#include <string>

#define MAX_SAVEGAMES 32

// Sub-screens of the pause menu, as used by S_DisplayPauseMenu's reset_menu
// argument and reported by S_GetPauseMenuLevel().
#define NG_PAUSE_MENU_ROOT       0
#define NG_PAUSE_MENU_OPTIONS    1
#define NG_PAUSE_MENU_STATISTICS 2

void DoOptions();
// ClassicInventory's OPTIONS / CONTROLS action (log 895): set the screen up as the
// plugin does before its first DoOptions call; then, before each further call,
// whether the player has left it.
void DoOptionsInventoryBegin(bool controls_only);
bool DoOptionsShowsKeys();   // the options are on the page of the keys, not on the first one (log 1308)
bool DoOptionsInventoryDone(bool controls_only);
void DisplayGameStats();
int32_t S_DisplayPauseMenu(int32_t reset_selection, int32_t reset_menu = -1);
int32_t DoLoadSave(int32_t LoadSave);
int32_t S_LoadSave(int32_t load_or_save, int32_t mono, int32_t inv_active);
void S_DisplayMonoScreen();
void S_FlushBackdropLayer();   // what is in the draw list, as the unfogged layer under the rest of the frame
void CreateMonoScreen();
void FreeMonoScreen();
void RGBM_Mono(uint8_t* r, uint8_t* g, uint8_t* b);
void CheckKeyConflicts();
int32_t S_PauseMenu(int32_t force_menu = 0, bool exit_when_submenu_closed = false);
int32_t S_GetPauseMenuLevel();
int32_t GetSaveLoadFiles();

extern int32_t sfx_frequencies[3];
extern int32_t SoundQuality;
extern int32_t MusicVolume;
extern int32_t SFXVolume;
extern int32_t ControlMethod;
extern bool MonoScreenOn;

// The load/save slot list as GetSaveLoadFiles() built it. Exposed for the TRNG
// SavegamePanel= renderer, which lists the same slots in the level's own layout
// (game/trng/trng_savegame_panel.cpp).
extern LEGACY_SAVEFILE_INFO SaveGames[MAX_SAVEGAMES];

#pragma once

// The game manager's savegame editor (log 1291): SAVE=info and SAVE=edit, two ways of starting the
// program that open no window. See save_edit.cpp.
//
// T4PSaveEditMode: 0 none, 1 SAVE=info, 2 SAVE=edit - set from the arguments (winmain.cpp).
extern int32_t platform_save_mode;

// Runs the mode asked for and returns the program's exit status. The script and the game's
// manifest must have been read (LoadGameflow, LoadGameModConfigSecondPass).
int32_t T4PSaveEditRun();

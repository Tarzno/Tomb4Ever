#pragma once

#include <cstdint>

// The start-up settings window (log 907): shown when Ctrl is held at launch or
// T4P_SETUP=1 is set, before the game window opens. Writes config.ini. Returns
// false when the player chose Quit. macOS only (setup_dialog.mm). game_dir_name is the
// manifest's game_user_dir_name, for the choice that applies to this game only (log 963).
bool T4PSetupDialogIfRequested(int32_t default_width, int32_t default_height, const char *game_dir_name);

// The game has videos and this Mac has no FFmpeg (log 1268): say so, with the way to install it. False when the
// player chooses Quit. Silent once "Do not show this message again" was ticked. Main thread, before the game starts.
bool T4PVideosWithoutFFmpeg();

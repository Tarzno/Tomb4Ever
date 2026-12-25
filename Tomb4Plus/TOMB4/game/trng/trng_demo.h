#pragma once

#include "../../global/types.h"

// TRNG's demo player (log 1236): the script command Demo=, the recordings Data\demoN.pak,
// flipeffects 379 / 380, conditions 86 / 87, value 5 of condition 25, the organizers with
// FO_DEMO_ORGANIZER and the speech command that waits for a frame of the demo. No installed
// game uses any of it.
//
// A recording holds Lara's state at its first frame and the game's input word of every frame
// after it. Playing one puts Lara there and feeds the words in the place of the player's keys -
// the level itself runs as ever.
//  - Demo= in [Title]: after a time without a key (WaitingTime), at a number key
//    (DEMF_PLAY_ON_KEY) or at once (DEMF_PERFORM_AT_START) the title gives way to the level a
//    recording was made in; at its end the title comes back, or the next recording plays.
//  - Demo= in a [Level]: a cutscene played with Lara herself - flipeffect 379, or the level's
//    start.
//
// Read in Paolone's source (Tomb_NextGeneration.cpp 13092, 26863-27020, 27202, 35351,
// 44554-45190; zPatchesTomb4.cpp 3507, 23825; trng_flipeffects.cpp 7586) and in the shipped
// 1.3.0.7, the same routine for routine: the file 0x100473bc, the title 0x1005f6f7 / 0x1005f814,
// the way out of the cycle 0x1005ffc1, the script 0x1006e07b, the conditions 0x10079e7a, the
// organizer 0x1007f8de, start / frame / end 0x1007f9ae, the input 0x100801fa, the triggers
// 0x100a76e8 / 0x100a77dd, the level's start 0x100b3e1b / 0x100d10c6.
//
// Four errors of the original are corrected (the port's ruling, log 1236): flipeffect 380 ends a
// level's demo (there the recorded keys play on); DEMF_MUTE_SFX / _TRACK never touch the player's
// volume settings (there they can stay at 0 for good); a title demo plays also in a level shown
// before (there A, B, A loads A for ever); the waiting time does not run during the credits.
//
// Not built: the RECORDING, a tool for level authors behind TRNG's diagnostic screen
// (EDGX_RECORDING_DEMO). T4P_DEBUG_DEMO_RECORD writes one for tests.

#define NG_MAX_DEMO_IDS 200        // MAX_DEMO_IDS
#define NG_MAX_DEMO_FRAMES 54000   // MAX_DEMO_FRAMES, half an hour

// The script's record: flags, parameter (unused), the title's text, the text during a demo, the
// waiting time in seconds, then the numbers of the recordings.
void NGResetDemoScripts();
bool NGRegisterDemoScript(int32_t level, const uint16_t *words, uint32_t word_count);

// A level or the title is set up (NGLevelSetup), and its loop is about to start.
void NGDemoLevelSetup();
void NGDemoLevelStart(bool from_save_or_hub);
// The title asked for the next level itself (a level left with it: keep no hub block of one
// that is shown again).
bool NGDemoTitleChainRuns();

// S_UpdateInput: one frame of the demo. True while a demo has the controls - `word` is then the
// game's input word, and the keyboard reads as the recording has it.
bool NGDemoReadInput(int32_t *word);
bool NGDemoOwnsKeyboard();
bool NGDemoKeyDown(int32_t t4p_key);
// The Escape key that ended a demo is still down: it must not open the inventory too.
bool NGDemoSwallowsEscape();
void NGDemoDebugRecord(int32_t word);

// The end of a game cycle: true when the demo leaves the title or the level (gfLevelComplete is
// set); the control loop then returns 3.
bool NGDemoCycleEnd();
bool NGDemoTakeExit();

// Flipeffects 379 (the entry of the level's Demo= record, from 1) and 380.
void NGDemoPerform(int32_t entry);
void NGDemoStop();

bool NGDemoIsPlaying();
bool NGDemoIsTitles();   // a demo the title has started, until the title is back
int32_t NGDemoFrame();
bool NGDemoMutesSfx();
bool NGDemoMutesMusic();

// The texts of the two records, in the drawing pass.
void NGDemoDraw();

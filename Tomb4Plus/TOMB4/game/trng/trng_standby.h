#pragma once
#include <stdint.h>

// TRNG's StandBy= command and flipeffect 346 (log 685), transcribed from
// Tomb_NextGeneration.dll 1.3.0.7: an automatic "screensaver" - after WaitTime
// seconds without input or movement the camera turns around Lara (TSB_MATRIX),
// swings past her (TSB_PORTRAIT) or roams (TSB_PANORAMA), optionally with text,
// music and trigger groups, until any key or movement ends it. Record id 1 is
// the automatic one; any other id runs only through flipeffect 346.
//
// The idle clock it runs on is ENV_PLAYER_IS_SLEEPING's too (log 687): see
// NGStandbyIdleFrames below.

// Parser: one StandBy= record (12 words) for `level`.
void NGStandbyRegister(int32_t level, const uint16_t *words);

// Level start / savegame load: load record 1 of the current level (if any) and
// arm it, clear the idle clock.
void NGStandbyLevelStart();

// The end of every in-level frame: the idle clock, the start and the stop.
void NGStandbyUpdate();

// The running stand-by's step - camera, frozen clocks, text, flipeffect 346's
// seconds - at TRNG's patch 0xC9 in CalculateCamera.
void NGStandbyCameraFrame();

// A running stand-by ends before a savegame is written, as in TRNG.
void NGStandbyBeforeSave();

// ... and is dropped, its key lock taken off, when the hub stores the level.
void NGStandbyLeaveLevel();

// HUD: the stand-by's text, if it has one and is running.
void NGStandbyDraw();

// Flipeffect 346: run StandBy record `id` for `seconds` (0 = endless).
void NGStandbyFlipEffect(int32_t id, int32_t seconds);

// The camera layer: while a stand-by with a camera type runs, these replace the
// chase-camera values (the DLL swaps in its own PARAM_SET_CAMERA, id 99).
bool NGStandbyCameraActive();
int32_t NGStandbyCameraDistance();
int32_t NGStandbyCameraVOrient();
int32_t NGStandbyCameraHOrient();
int32_t NGStandbyCameraSpeed();

// The idle clock (frames since the last game command or movement), which
// ENV_PLAYER_IS_SLEEPING reads too (TRNG 0x1005840E).
uint32_t NGStandbyIdleFrames();

// A fly-by frame restarts that clock (TRNG's patch 0xB0 at the head of
// CalculateSpotCams, log 1020).
void NGStandbyFlybyFrame();

// FSB_FREEZE_ENEMIES while running.
bool NGStandbyFreezesEnemies();

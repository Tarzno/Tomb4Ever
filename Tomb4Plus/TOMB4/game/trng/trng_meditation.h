#pragma once

// Movement At The Monastery's "Meditation Level" rank-up card (the on-screen
// "Meditation level increased! / <Rank>" text over a glowing lotus image,
// shown after resting on one of the level's meditation mats). See
// trng_meditation.cpp for the full story - in short: the level's own
// Global Delta variable already tracks the rank correctly (0-8, matching its
// own English.dat rank-name strings 55-63, Beginner..Arahat) via ordinary NG
// numeric-variable actions; the only real gap was the ON-SCREEN FEEDBACK,
// which this file supplies by watching that variable directly rather than
// reverse-engineering the level's AkyVMix01 plugin (whose condition/flip
// dispatch for this feature has no clean jump table, unlike AkyVMix02's).
//
// The rank is the LOW BYTE of ng_global_delta (TRNG numeric variable 8,
// "Global Delta Byte 1") - which is what the level's own scripts compare
// against. Read it through trng_meditation.cpp's GetMeditationRank(), never
// as the full 32-bit long; see that file's header comment for the savegame
// that proved the difference.
//
// Hand-authored and scoped to this specific level (by game_user_dir_name),
// same rationale as trng_akyvmix.cpp: this is level-specific presentation,
// not a reusable engine feature.

// Call once per frame from NGFrameFinish() - detects ng_global_delta
// increasing and arms the card + triggers the lotus popup image.
void NGProcessMeditationLevelUpdate();

// Call once per frame from DrawGameInfo() - draws the card's text while
// it's active. No-op otherwise.
void NGDrawMeditationLevelCard();

// Immediately clears any active/pending card so nothing is left queued to
// draw. Call when entering a state where DrawGameInfo won't run again on a
// predictable cadence (e.g. S_Death()'s modal Load Game/Exit to Title
// screen) - relying solely on a DeathMenuActive check inside
// NGDrawMeditationLevelCard was not enough to stop the card bleeding
// through that screen (confirmed via a real screenshot and a matching
// headless repro), most likely because the renderer keeps compositing from
// already-submitted draw state independent of the game-logic thread's
// current function; clearing the source state removes anything left to
// composite regardless of the exact mechanism.
void NGHideMeditationLevelCard();

// True when the currently running game is Movement At The Monastery
// (matched on game_user_dir_name, same convention as trng_akyvmix.cpp).
bool NGIsMovementAtTheMonastery();

// Call after a savegame's NG state has been restored (sgRestoreGame).
// Save-compatibility heal for saves made while the engine still had the
// SINGLE_SHOT_RESUMED re-arm bug: the level's staged Yeshe conversation
// (GlobalTrigger 100) could end up permanently dead in a state the
// original game can never produce - "monastery completed" (CurrentValue
// == 2, set by a consumed one-shot floordata trigger that cannot re-fire)
// but the conversation trigger disabled/latched and the reward rope never
// activated. Detects exactly that stranded state and revives the trigger;
// no-op everywhere else.
void NGApplyYesheSaveStateHeal();

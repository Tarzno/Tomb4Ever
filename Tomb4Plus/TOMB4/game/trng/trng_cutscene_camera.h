#pragma once

#include <cstdint>

// TRNG's scripted "cutscene camera" (flipeffects 381-392, plus NG action 87
// which nominates the moveable a shot is framed on).
//
// PROVENANCE. None of this family is in the cached TRNG Script Reference
// Manual - that manual is 1.2.2.7, its flipeffect list stops at 365, and it
// never mentions a cutscene camera, a "leading actor" or "demo frames". An
// earlier pass therefore reconstructed the behaviour from the trigger names
// and from how Movement At The Monastery uses them, and guessed the units.
// That guesswork has since been replaced: the semantics below are read
// straight out of Tomb_NextGeneration.dll, which ships with the level.
//
// The relevant routines in that DLL (ImageBase 0x10000000) are:
//
//   0x10099d61  allocate   - claims the first level camera object whose
//                            flags have bit 0 set, remembering its original
//                            contents so a reset can put them back. Logs
//                            "cann't allocate Cutscene camera. Not found
//                            any fixed camera in whole level" when there is
//                            none.
//   0x1009cd0c  start shot - stores the actor, the view-angle code and the
//                            distance, and fixes the camera's height at the
//                            TOP of the actor's bounding box.
//   0x1009ce1a  command    - the seven move/zoom/rotate/freeze commands.
//   0x1007e486  per-frame  - advances the moves and writes the hijacked
//                            camera object's position.
//   0x1003b591  reset      - restores the camera object and disengages.
//   0x100d1347  engage     - called from the DLL's camera patch (0x100d7fc1)
//                            while a shot runs: the engine's camera becomes
//                            a FIXED one on the borrowed object, with the
//                            shot's item as its target (log 929; the timer
//                            it sets, -10, and the exe's TestCameraAlternate
//                            it clears are not transcribed).
//
// The important consequences, each of which the earlier guess got wrong:
//
//   * The camera POSITION orbits the actor and the camera TARGET is the
//     actor too (0x100d1347 above; first seen in stills of the
//     original). TRNG only moves a level camera object and names
//     the target item, so this module drives the real fixed-camera path
//     instead of posing `camera` directly, and inherits its aiming and
//     smoothing for free.
//   * The camera position is the actor PLUS the polar offset, not minus it -
//     the earlier guess put every shot on the wrong side of its subject.
//   * The height is not an elevation angle. It is an absolute Y, seeded
//     from the top of the actor, and it does not follow the actor
//     afterwards - only the vertical commands move it.
//   * A view angle is a 4-bit code, not a fraction of a turn: the low three
//     bits pick one of eight compass directions and bit 3 means "relative
//     to the actor's own facing".
//   * A rotation amount is in 15-degree units (the DLL multiplies by
//     65536/24), and zero means one full turn. Each rotate command also
//     resets the accumulated rotation back to the base angle.
//
//   * A move is an increment and an END STAMP (a frame number), not a
//     countdown (log 930): a freeze does not stop a running move's clock,
//     and a move "over N frames" takes N steps of amount / (N + 1) (see
//     ArmMove). The stamps count game frames here; TRNG's count the exe's
//     FrameCounter, which also runs in the menus.
//
// This system only positions the camera and locks the LOOK key; it never
// freezes Lara. A shot stays until flipeffect 384 or 394 releases it, as in
// the original (until log 930 this engine released one after 60 seconds); one
// that runs longer than 60 seconds is named in the log, once. Setting
// T4P_DEBUG_DISABLE_CUTSCENE_CAMERA=1 disables the system outright.

// NG action 87: nominate `item_number` as the actor for role 0 (leading) or
// 1 (extra). Roles persist until overwritten.
void NGSetCutsceneActor(int16_t item_number, int32_t role);

// The item holding role 0 (leading) or 1 (extra), or NO_ITEM when none is set
// - TRNG's -1 (log 1138: the profile mover's directions 0x1a / 0x1b / 0x1d /
// 0x1e read these, as TRNG's do from StrBaseCutscene +0x477 / +0x47f). Logs
// nothing; the caller has its own message.
int16_t NGCutsceneActorItem(int32_t role);

// Flipeffects 381 / 382 / 383: frame a shot on the leading actor, the extra
// actor, or Lara. `view_angle` is the 4-bit direction code and `distance`
// the orbit radius in clicks. Engages the camera if it is not already.
void NGCutsceneLookAtActor(int32_t role, int32_t view_angle, int32_t distance);
void NGCutsceneLookAtLara(int32_t view_angle, int32_t distance);

// Flipeffects 395 / 396 (log 929): "the actor with X role will look at Lara"
// and "Lara will look at the actor with X role". Neither turns a head - both
// are a shot of the same camera with a flag (0x100a7c70 / 0x100a7d3e pass
// FCT_ 1 / 2 and 4 / 8 as the fourth argument of the start routine): the
// camera stands 300 units in FRONT of the WATCHER, level with the top of its
// bounding box, on the line to the one looked at, and aims at the one looked
// at (0x1007e6ed) - the watcher's own view; the watcher is behind the camera.
// The zoom, height and rotate commands do nothing while such a shot runs; a
// freeze holds it. `role` is 0 (leading) or 1 (extra). Anything else is
// ignored with an error line naming it (log 1222) - an ERROR of the original
// corrected: TRNG's switch has no case for it (NG_Center offers 0 and 1 only)
// and goes on with whatever its two locals - the item index and the flag -
// still hold on the stack from an earlier call (`i` / `FlagsFCT` of
// trng_flipeffects.cpp; [ebp-0x12c] / [ebp-0x108] in 1.3.0.7, [ebp-0x110] in
// Requiem's build): a stale shot, or for 396 an item index from nowhere.
void NGCutsceneActorLooksAtLara(int32_t role);
void NGCutsceneLaraLooksAtActor(int32_t role);

// Flipeffect 394 (0x100a7bc4), "free cutscene X resources": releases the
// camera as 384 does. The rest of the routine undoes what this engine does
// not build - see the definition.
void NGCutsceneFreeResources(int32_t what);

// While a shot holds a level camera TRNG keeps the LOOK skill switched off
// (bit 0 of the disabled-skills word, set at 0x10099e1c and cleared by the
// reset at 0x1003b5b8); the allocate and release routines do the same here.

// Savegame (log 930): TRNG's chunks 0x804B (the two roles, 32 bits each) and
// 0x804A (the shot, 138 bytes). WriteSave returns false when no shot is
// active - nothing is written then, as in the original. A reader hands the
// chunks to the two Restore routines in any order and calls AfterLoad once
// the whole NG block has been read (both restore paths).
#define NG_CUTSCENE_CAMERA_SAVE_SIZE 0x8a
bool NGCutsceneCameraWriteSave(int32_t roles[2], uint8_t* blob);
void NGCutsceneCameraRestoreRoles(int32_t leading, int32_t extra);
void NGCutsceneCameraRestoreShot(const uint8_t* blob);
void NGCutsceneCameraAfterLoad();

// Flipeffect 384: release the camera back to Lara's chase camera.
void NGCutsceneCameraReset();

// Flipeffects 385 / 386: raise / lower the camera by `clicks`, over `frames`.
void NGCutsceneCameraMoveVertical(int32_t clicks, int32_t frames, bool up);

// Flipeffects 387 / 388: close in / pull back by `distance` clicks, over
// `frames`.
void NGCutsceneCameraZoom(int32_t distance, int32_t frames, bool zoom_in);

// Flipeffects 389 / 390: orbit the actor by `amount` 15-degree steps over
// `frames`. An amount of zero means a full turn every `frames`, forever.
void NGCutsceneCameraRotate(int32_t amount, int32_t frames, bool right);

// Flipeffects 391 / 392: hold the current shot for `frames` (0 = until
// released), and release.
void NGCutsceneCameraFreeze(int32_t frames);
void NGCutsceneCameraUnfreeze();

// True while a shot is running; CalculateCamera hands it the view.
bool NGIsCutsceneCameraActive();

// The shot's frame: advances any running moves and repositions the borrowed
// camera object. Called once a frame at the top of the control loop, right
// after the frame counter is advanced - the place TRNG's own cycle has it
// (0x1007b53c, hooked on that increment), which decides how many steps a
// move gets: every trigger of a frame comes after that frame's step.
void NGStepCutsceneCamera();

// Points the engine at the borrowed camera object. Called from the top of
// CalculateCamera, which then runs its ordinary fixed-camera path (TRNG:
// 0x100d1347, from its camera patch).
void NGUpdateCutsceneCamera();

// Called at the end of CalculateCamera under T4P_DEBUG_CUTSCENE_CAMERA, to
// report where the engine actually put the camera versus where this module
// asked for it. Any mismatch means something downstream is overriding the
// shot, which is worth knowing about immediately rather than inferring from
// screenshots.
void NGTraceCutsceneCameraOutcome();

// T4P_DEBUG_SHOT_LIST=<file> (log 1036): starts shots at given frames, so that
// every shot of a level can be looked at in one run. A line of the file is
//   <frame> <actor> <view angle> <distance> [<move> <amount> <frames>] ...
// actor: L = Lara, a number = an NGLE id, i<number> = an item index; move: u d
// i o r l = up down in out right left, as flipeffects 385-390. "<frame> off"
// releases the camera; a # starts a comment.
void NGDebugCutsceneShotList();

// Drop all state (level start / load).
void NGResetCutsceneCamera();

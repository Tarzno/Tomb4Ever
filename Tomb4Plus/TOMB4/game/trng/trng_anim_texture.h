#pragma once
#include "../../tomb4/legacy_saves.h"

#include <cstdint>

// TRNG's animated textures (log 1038).
//
// TRNG does not run the exe's animated textures: it replaces the per-level set-up
// (PreparaUVRotating, 0x474670) and the per-frame step (S_AnimateTextures, 0x47E090)
// with routines of its own. From the level's range list (the classic one, aranges[])
// and NGLE's three tables in the level's NG block - 0x8002 the animation type of each
// range, 0x8018 which texture of the level came from which tile of the editor, 0x8017
// the fragments of a scrolling tile - it builds two lists:
//
//   the UV list      scrolling textures, each entry with its own speed, interval and
//                    height, extended by the transparent, mirrored, triangular and
//                    fragment copies of the tile;
//   the frame list   textures that take each other's place, each entry with its own
//                    interval in milliseconds.
//
// Read from Paolone's source (zPatchesTomb4.cpp: InizializzaAnimTexture /
// PatchAnimTextures) and from the DLLs: 0x100b54ee / 0x100c5552 of the two 1.3.0.7
// builds, 0x10088125 / 0x100990e8 of Coyote Creek 2's and 0x100a3b.. / 0x100b28..  of
// Requiem's - the same code in all four.
//
// Until log 1038 the port ran the exe's routine in TRNG games too: one scroll speed (the
// script's UVRotate=, usually 0, so most lava and waterfalls stood still), always 32
// pixels of the tile, and one speed for every frame range.
//
// A game without a TRNG script keeps the exe's routine (S_AnimateTextures).

// The level's lists. Call once the textures of a level are loaded and adjusted; does
// nothing (and leaves the exe's routine in charge) unless the game is a TRNG one.
// Returns false in that case.
bool NGBuildAnimatedTextures();

// One frame of TRNG's animation. False = not a TRNG game, run the exe's routine.
bool NGAnimateTextures(int32_t n);

// Flipeffects 56 / 57 / 60; `range` is the raw <&> byte, TRNG's range index (the
// number of the range in NGLE). Every list entry made from that range is meant.
void NGStopAnimatedTextureRange(uint8_t range, bool stop);
void NGInvertAnimatedTextureRange(uint8_t range);

// Flipeffects 58 / 59 - "set the <&>th frame in the (E)th position of the first /
// second p-range"; `which` is 0 or 1. A p-range is a frame range of type P-frames
// (FAN_P_FRAMES): it stands still and shows what the trigger puts there.
void NGSetPRangeFrame(int32_t which, uint8_t frame, uint8_t position);

// Condition 32: 1 = the range is animating, 0 = it is stopped, -1 = the level has no
// such range (the condition is false then, whatever its <E>).
int32_t NGAnimatedTextureRangeState(int32_t range);

// Savegame: TRNG's own chunk 0x8030 (NGTAG_STATUS_ANIM_RANGES; log 1012), one word per
// list entry - the UV list, then the frame list: bit 0 stopped, bit 1 (UV only) the
// scroll reversed.
int32_t NGAnimRangeCount();
uint16_t NGGetAnimRangeFlags(int32_t index);
void NGRestoreAnimRangeFlags(int32_t index, uint16_t flags);

#if T4P_LEGACY_SAVES
// The port's own chunk 0x843E of saves made before log 1038: flags per <&> byte of
// the triggers. Only read. `first` clears what the same save's 0x8030 set, which those
// versions wrote in the level's range order and not always in TRNG's.
void NGRestoreOldAnimTextureRange(uint16_t range, uint16_t flags, bool first);
#endif

// TRNG's Texture Sequences (log 1193): the script's `TextureSequence=` records (block
// 0x11) and flipeffects 94 / 95, which play one on a frame range - TRNG's progressive
// action AZ_TEXTURE_SEQUENCE (type 18), so chunk 0x8007 saves it in TRNG's own form.
// Read in Paolone's source (Tomb_NextGeneration.cpp ctn_TextureSequence ~37270, the
// executor ~18191; trng_flipeffects.cpp 94 / 95) and in 1.3.0.7: parser 0x10073d1a,
// executor 0x1004fd72, flipeffects 0x1009ebb8 / 0x1009ed6b.
//
// The record as the parser takes it: IdTexSeq, FPS (IGNORE / outside 1..30 = 30),
// SEQ_ flags (IGNORE = 0; LOOP_INVERSE implies LOOP), then BYTES - a count, then the
// pictures two to a byte, the low half first. A record with nothing after its flags
// has no pictures and takes no place in the level's list (its id then names the next).
void NGRegisterTextureSequence(uint32_t level, const uint16_t* words, uint32_t word_count);
void NGResetTextureSequences();   // before the script is read

// Flipeffect 94: play sequence <&> (its IdTexSeq) on the first frame-list entry of NGLE
// range (E). Flipeffect 95: stop sequence <&>.
void NGStartTextureSequence(uint8_t sequence_id, uint8_t range);
void NGStopTextureSequence(uint8_t sequence_id);

// One frame of an AZ_TEXTURE_SEQUENCE record (the progressive-action executor).
struct NGProgressiveAction;
void NGTextureSequenceStep(NGProgressiveAction* record);


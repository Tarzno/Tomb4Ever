#pragma once

#include <cstdint>

// TRNG's own on-screen sprite system - flipeffects 357 and 358:
//
//   357: Sprite. Show sprite with data in <&>Parameters for (E)Duration
//   358: Sprite. Remove from the screen the sprite with data in <&>Parameters
//
// The data is a `Parameters=PARAM_SHOW_SPRITE` record, NG block 0x1b with
// param category **9** and plugin_id 0 (it is an engine feature, not a plugin
// one - do not confuse it with the AkyVMix02 flipeffect-595 overlays in
// trng_akyvmix.h, which are a separate 5-channel plugin system that happens to
// draw the same kind of quad):
//
//   Parameters=PARAM_SHOW_SPRITE, IdParamShowSprite, Flags (FSS_...),
//             OriginX, OriginY, Width, Height, SlotSprite, SpriteIndex,
//             IdColorRGB, GridX, GridY, ExtraValue
//
// Origin/Width/Height are TRNG "micro units" - thousandths of the screen, with
// the origin at the TOP-LEFT corner.
//
// Movement At The Monastery uses two of these (ids 1 and 11) to decorate its
// objective panel, both animated 15-sprite loops out of CUSTOM_SPRITE_SEQUENCE.
// Before this they were logged as unimplemented and nothing was drawn.

// FSS_ constants (Flags Show Sprites).
#define FSS_SHOW_SPRITE_GRID   0x0001
#define FSS_TRANSPARENT        0x0002
#define FSS_CLONE_SPRITE       0x0004
#define FSS_EFFECT_ZOOM        0x0008
#define FSS_ANIMATE            0x0010
#define FSS_ANIMATE_FOR_BACK   0x0020
#define FSS_EFFECT_FROM_BOTTOM 0x0040
#define FSS_EFFECT_FROM_TOP    0x0080
#define FSS_EFFECT_FROM_LEFT   0x0100
#define FSS_EFFECT_FROM_RIGHT  0x0200
#define NG_FSS_SLIDE           (FSS_EFFECT_FROM_BOTTOM | FSS_EFFECT_FROM_TOP | FSS_EFFECT_FROM_LEFT | FSS_EFFECT_FROM_RIGHT)

// Sprites on screen at once. In TRNG each is one of its 100 progressive actions
// (1.3.0.7 0x1003aa64), which the level's other running effects share; 16 here
// until log 1228.
#define MAX_NG_SHOW_SPRITES 100

// Called by the script parser for each category-9 record.
// `rgb` is the colour its IdColorRGB named (0xRRGGBB), 0 = none.
bool NGRegisterShowSpriteRecord(uint32_t level, const uint16_t* words, uint32_t word_count, uint32_t rgb);

// Flipeffect 357. `duration` is (E) in game frames; 0 means "until removed".
bool NGShowSprite(uint16_t record_id, int32_t duration_frames);

// Flipeffect 358.
bool NGRemoveShowSprite(uint16_t record_id);

// Flipeffects 402 / 403 (log 1192): the stop picture of a sprite on screen -
// TRNG's byte +0x1B of its AZ_SHOW_SPRITE record (1.3.0.7 0x100a7fdb / 0x100a809b).
// An animated sprite holds - picture and countdown - while its picture number,
// counted in the SLOT like the record's own SpriteIndex, equals it; 255 = none.
// False when no sprite with that record is on screen (TRNG then logs).
bool NGSetShowSpriteStop(uint16_t record_id, uint8_t stop_picture);
// What only TRNG's own record of a sprite holds in a save, the stop byte and the
// frames of its entrance effect still to come (+6, log 1228): applied to the
// sprite if it is on screen already, else when the port's chunk 0x843C puts it
// there (either order).
struct NGProgressiveAction;
void NGRestoreShowSpriteDetails(const NGProgressiveAction* record);

// One sprite without a record of the script's, as ClassicInventory shows an item just
// picked up (render.cpp draw_pickups: a PARAM_SHOW_SPRITE record made on the spot,
// flipeffect 357 and at its end 358; log 1260). `frames` = how long it has been up. It
// is not in the list of sprites on screen: what a save made then would keep for good
// in the original is not kept here. False when the level has no such sprite.
bool NGDrawSpriteRecord(const uint16_t words[12], int32_t frames);

// Per-frame advance + draw. Call from the HUD pass.
void NGDrawShowSprites();

// The fly-by is over: a sprite it put up is an ordinary one from now on (NGNoteFlybyEnd).
void NGShowSpritesOutliveFlyby();

// Clears every visible sprite. Call on level setup, before the savegame
// restore.
void NGResetShowSprites();

// Savegame support (T4Plus chunk 0x843C) - a sprite shown by a trigger the
// player has already passed must survive a reload. The record CONTENTS come
// from the script; only which record is visible, and how far through its
// duration and animation it is, needs saving.
int32_t NGGetVisibleShowSpriteCount();
bool NGGetVisibleShowSprite(int32_t index, uint16_t* out_record, uint16_t* out_remaining, uint16_t* out_tick);
void NGRestoreVisibleShowSprite(uint16_t record, uint16_t remaining, uint16_t tick);

// A sprite on screen as TRNG's progressive-action record (log 1053).
int32_t NGSynthesizeSpriteRecords(NGProgressiveAction* out, int32_t max_out);
bool NGRestoreSpriteRecord(const NGProgressiveAction* record);

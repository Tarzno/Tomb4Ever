#pragma once

#include <cstdint>

// TRNG's `Customize=CUST_INNER_SCREENSHOT` - the picture stored INSIDE each
// savegame and shown by a `SavegamePanel=` for the selected slot. See
// trng_savegame_shot.cpp for the storage decisions and what they cost.
//
// Mists of Avalon is the only installed game that asks for one (11 level
// blocks, the same ones that carry its panel), so nothing else is affected:
// a game that does not set the customize writes exactly the bytes it always
// did.

// The stored image's pixel size for the current level's QSF_ flags.
// False when this level asks for no inner screenshot.
bool NGInnerScreenshotSize(int32_t *out_width, int32_t *out_height);

// Downscale the frozen game scene (BGFXSceneReadbackPixels) into the pending
// buffer, ready for the next savegame write. Called just before a save; a no-op
// when the level asks for no screenshot or the read-back has not landed.
void NGCaptureInnerScreenshot();

// The pending image for the savegame writer: 24-bit RGB, top row first,
// width*height*3 bytes. NULL when there is nothing to write.
const uint8_t *NGPendingInnerScreenshot(int32_t *out_width, int32_t *out_height);
void NGClearPendingInnerScreenshot();
bool NGCarryInnerScreenshotOfFile(const char *path);   // CONVERT= (log 1292)

// The savegame panel's side: make slot `slot`'s stored picture the one
// NGDrawInnerScreenshot draws. Reads it straight out of the save FILE (the
// panel only ever shows one at a time, so nothing is held for the other 31
// slots), and is cheap to call every frame - it caches the slot it has.
// False when that slot has no stored picture.
bool NGSelectInnerScreenshot(int32_t slot);

// Draw the currently selected slot's picture into a screen rect. `z` follows
// NGDrawImageFileRect's convention.
void NGDrawInnerScreenshot(int32_t x, int32_t y, int32_t w, int32_t h, float z);

// Drop the cached picture and its texture page - on LEVEL CHANGE, where the
// whole texture pool is rebuilt anyway.
void NGResetInnerScreenshotCache();

// Forget only which slot is currently shown, keeping the texture page for
// re-use. This is what a save-list rebuild wants: the just-written slot must be
// re-read rather than served from the cache, but allocating a fresh page every
// time a save is written would grow Textures[] once per save.
void NGForgetInnerScreenshotSlot();

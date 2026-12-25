#pragma once

#include <cstdint>
#include <vector>

// Draws the level's TRNG Customize=CUST_BACKGROUND (BKGDT_INVENTORY) image,
// if one is set for the current level, as a full-screen quad behind the
// currently-rendering inventory/pause/load-save screen. No-op if the level
// didn't customize a background. Must be called once per frame after
// S_InitialisePolyList() and before S_OutputPolyList(), same as the mono
// screen it piggybacks on.
void NGDrawInventoryBackground();

// Blit the captured "MonoScreen" still - the frozen game scene, rendered once
// into the offscreen scene framebuffer on the first inventory/pause frame - as
// a full-screen quad behind the ring. This is the authentic TR4 backdrop (the
// paused world shows through), the counterpart to NGDrawInventoryBackground's
// flat CUST_BACKGROUND picture. How bright: TRNG's composite where the level's record
// keeps the game screen (full, or its BKGDF_ADD_DARKNESS); else the exe's grey, with
// TRNG or without, unless inv_bg_mode is CLEAR (log 1039). No-op if no frame has been captured
// yet. Same draw-list requirements as the functions above (call after
// S_InitialisePolyList, before S_OutputPolyList).
void NGDrawMonoSceneBackdrop();
void NGResetMonoSceneTint();   // CreateMonoScreen: a TREP live backdrop starts its tint at black again

// TRNG's inventory background (Customize=CUST_BACKGROUND, BKGDT_INVENTORY), as its
// CreateMonoScreen composites it once (Tomb_NextGeneration.dll 1.3.0.7 0x100d25d9,
// log 977): the captured game screen is copied as it is (0x1003914b, BitBlt
// SRCCOPY); BKGDF_SEMI_TRANSPARENT then lays the picture over it with GDI AlphaBlend
// at a constant alpha of the Parameter's low byte (0x100d2861); without
// BKGDF_KEEP_GAME_SCREEN the picture is stretched over everything instead
// (0x100d290e, StretchBlt). BKGDF_ADD_DARKNESS then darkens the whole result by
// Parameter - 3 out of 255 (0x100d2557, the exe's screen fade run for one step; log
// 981 - each quad of the background takes the factor as its colour). Every phase that
// shows the background - the ring, the stock inventory, the pause screen, the load /
// save panels - draws the result BEHIND its own content.
//
// Log 1216: the colour effects on a kept screen (BKGDF_ADD_COLOR_OR / _AND / _XOR with ColorRGB=
// <Parameter>, BKGDF_ADD_NEGATIVE_EFFECT), a picture with IF_TRANSPARENCE (the game screen in
// its magenta) and the picture's own music (IF_PLAY_AUDIO_TRACK).
//
// The frozen game scene is part of the level's background - alone, under a blended picture, in a
// picture's holes, or as the exe's own backdrop where there is no composite.
bool NGInventoryBackgroundShowsScene();
// The picture over that scene: blended (KEEP_GAME_SCREEN + SEMI_TRANSPARENT), or with holes.
// No-op otherwise.
void NGDrawInventoryBackgroundPicture();
// CreateMonoScreen / FreeMonoScreen: the background's own music, and the level's held meanwhile
// (specific/audio.h, S_NGBackgroundMusicStart). Ending it twice does nothing.
void NGInventoryBackgroundMusicStart();
void NGInventoryBackgroundMusicEnd();

// TRNG's pop-up image: flipeffect 217 on an Image= command WITH IF_POP_IMAGE
// (IMAGES_SHOW_IMAGE_WITH_DATA_IN_X_IMAGE_SCRIPT_COMMAND_FOR_SECONDS) and
// flipeffect 218 (IMAGES_REMOVE_FROM_SCREEN_THE_CURRENT_POP_UP_IMAGE), drawn over
// play as it goes on. TRNG's rules since log 1014: one at a time and a second is
// REFUSED while one is up; hidden under a fixed camera unless IF_OVER_FIXED_CAMERA,
// in a flyby unless IF_OVER_FLYBY, and behind the inventory, pause, Load / Save
// list and diary; its time and entry effect run only while it is shown.
// `frames`: E * 30, or 0xFFFF for E = 0 ("until flipeffect 218"), as TRNG passes it.
void NGShowPopupImage(int16_t image_command_id, uint16_t frames);
// Flipeffect 218: the pop-up goes at its next shown frame.
void NGRemovePopupImage();
// A level start (as TRNG) and the death screen.
void NGResetPopupImage();
// Chunk 0x800F +0x48 / +0x4a / +0x4c (log 1015): the pop-up that is up, for the
// writer (false = none, which is also what a pop-up removed by 218 is written as);
// the reader's queue; and the reopening once every chunk is read, in both
// restore paths (TRNG's InitDopoLoadGame).
bool NGPopupImageForSave(uint16_t *counter, uint16_t *image_command_id);
void NGQueuePopupImageRestore(uint16_t test_pop_up, uint16_t counter, uint16_t image_command_id);
void NGPopupImageAfterLoad();
// Once per frame from DrawGameInfo, OUTSIDE its HUD gate (the pop-up decides by
// TRNG's own tests); same draw-list requirements as NGDrawInventoryBackground.
void NGDrawPopupImage();

// The meditation card's picture (trng_meditation.cpp), the port's own stand-in for
// an AkyVMix01 effect: an Image= command drawn at an explicit screen-centered rect
// (fractions of screen width/height, 0-1), on its own slot and under the HUD
// gate, independent of TRNG's pop-up (log 1014).
void NGShowCardImageCentered(int16_t image_command_id, int32_t duration_frames, float center_x_frac, float center_y_frac, float width_frac, float height_frac);
void NGHideCardImage();
void NGDrawCardImage();

// The OTHER half of flipeffect 217: an Image= command WITHOUT IF_POP_IMAGE is
// not an overlay, it is a modal screen. This runs its own render loop - frozen
// game scene, image on top - and does not return until the image's time is up
// or the player dismisses it, exactly like the pause and death-menu loops.
// `seconds` is the flipeffect's (E); 0 means "no time limit", which is only
// dismissable and therefore only sane with IF_QUIT_ESCAPE.
//
// Because it blocks, the rest of the TriggerGroup that fired it - and the whole
// game - stays suspended until it returns. That is the point: it is what makes
// two back-to-back 217s show as two pages rather than one overwriting the other.
//
// A picture with IF_EFFECT_CROSS_FADE is opened by NGCrossFadeImageStart
// (trng_progressive_action.h), which darkens the screen first (log 1212).
void NGShowBlockingImage(int16_t image_command_id, int32_t seconds);
// The same loop with TRNG's InputBox on the picture (flipeffect 409, trng_input_box.h).
void NGShowInputBoxImage(int16_t image_command_id);

// Draw IMAGEn.bmp across the whole screen. Used by the diary viewer, which has
// a raw image FILE number in its Diary= record rather than an Image= command id.
void NGDrawFullScreenImageFile(uint16_t image_file, uint32_t alpha);

// Customize=CUST_BACKGROUND, types 3 / 4 / 5 (log 1214): an author's picture over the
// title's scene, and in place of the binoculars' and the laser sight's mask. TRNG
// 1.3.0.7: RefreshTitleImage 0x100ca3ce (from patch 0x3E, after the scene's polygons),
// RefreshBinocularImage 0x100c9cb7 and RefreshLaserSightImage 0x100ca022 (from patch
// 0x136, after the flash), the exe's own mask left out by patch 0x134 (0x100da175), its
// red dot by patch 0x135 (0x100da1bd). The pictures fill the window; pure magenta is
// see-through - in the title's only when its Image= has IF_TRANSPARENCE.
//
// Rulings of log 1214: the title's picture lies BEHIND the menu (TRNG's covers one in
// the classic letters); BKGDF_KEEP_GAME_SCREEN keeps the title's moving scene (TRNG: a
// still of the loading screen) and means nothing to the other two (TRNG: a black view);
// the BKGDF_COLORIZE tint ends with the view, not a frame later.
//
// At the top of each pass, before anything is drawn: a picture's texture page goes in
// before the font's and the sky's, so none may be loaded in the middle of a frame.
void NGPrepareBackgroundPictures();
// The title has a picture to draw. DrawPhaseGame asks, and holds the menu back for it.
bool NGTitlePictureShown();
void NGDrawTitlePicture();
// Lara looks through the binoculars or the laser sight and the level has a picture for it.
bool NGViewPictureShown();
// Draws it, and sets the tint of BKGDF_COLORIZE for the next frame's flash.
void NGDrawViewPicture();
// Before the frame's flash is drawn: the tint of a view that is over.
void NGEndViewPictureTint();
// BKGDF_HIDE_SPRITE_LASER_SIGHT: the red dot is not drawn.
bool NGLaserSightDotHidden();

// Customize=CUST_BACKGROUND, BKGDT_LOADING_LEVEL (log 1217): an author's picture while a level
// loads, the title on the way back to it too. TRNG 1.3.0.7: AllocaImgLoadingLevel 0x100d20d0 (from
// patch 0xDC, just before the loading thread starts), RefreshImgLoadingLevel 0x100d23b0 (from patch
// 0xBA, under each step of the bar) and LiberaImgLoadingLevel 0x100d2496 (from patch 9, the level
// loaded: the minimal time). The first title, under load.bmp, has none.
//
// Rulings of log 1217: no load-camera view before it (TRNG means to leave that out, patch 0x58, and
// its 1.3 versions look the record up in the wrong words); the key that skips it does nothing in the
// new level; magenta stays see-through in a blended picture with IF_TRANSPARENCE, as behind the
// inventory (1216); a negative time is none.
struct NGLoadingPicture {
	bool on = false;
	int32_t image_file = -1;    // -1: the last screen alone (BKGDF_KEEP_GAME_SCREEN)
	uint32_t alpha = 255;       // BKGDF_SEMI_TRANSPARENT over the kept screen: the Parameter's low byte
	bool holes = false;         // IF_TRANSPARENCE: the last screen shows in its magenta
	bool last_screen = false;   // the last screen of the game is part of it
	uint32_t least_ms = 0;      // BKGDF_MINIMAL_LOADING_TIME: the Parameter, in seconds
	bool skip = false;          // BKGDF_SKIP_LOADING_TIME: Space, Control or Escape end that time
	bool hide_bar = false;      // BKGDF_HIDE_LOADING_BAR
};
// The record of a level that need not be loaded yet. Off without one, and when its picture's file is
// not there (TRNG drops the record then, its flags with it).
NGLoadingPicture NGLoadingPictureOf(int32_t level);
// Into the draw list: the last screen (its texture page, -1 for a black one) and the picture.
void NGDrawLoadingPicture(const NGLoadingPicture& picture, int32_t last_screen_page);

// Shared IMAGEn.bmp -> texture-page lookup. ALWAYS use this rather than caching
// an index yourself: a later load shifts every index handed out earlier.
int32_t NGGetImageTexturePage(uint16_t image_file);

// Source pixel dimensions of IMAGEn.bmp, loading it if needed. False (and both
// out-params untouched) if the level ships no such file. The diary needs the
// SOURCE aspect: TRNG draws a page's #POP_IMAGE# at its frame's WIDTH and
// derives the height from the bitmap's own ratio, ignoring the frame height
// entirely (Tomb_NextGeneration.dll 0x10024373).
bool NGGetImageSize(uint16_t image_file, int32_t *out_width, int32_t *out_height);

// The pixels of IMAGEn.bmp (BGRA, the top row first), magenta with alpha 0.
bool NGReadImageFilePixels(uint16_t image_file, int32_t *out_width, int32_t *out_height, std::vector<uint8_t> *out_bgra);

// Load the classic root load.bmp as a texture page (or -1 if the level ships
// none). Only for the pre-menu boot screen; see trng_background.cpp. MUST be
// paired with NGFreeBootBmpTexturePage (passing the nTextures value captured
// before the load) or the inserted page corrupts the title menu's textures.
int32_t NGLoadBootBmpTexturePage();
// The same page from a named BMP (path relative to the game folder, forward
// slashes); -1 when the file is missing. Freed by NGFreeBootBmpTexturePage.
int32_t NGLoadBmpFileTexturePage(const char* relative_path);
void NGFreeBootBmpTexturePage(int32_t old_count);

// Same, into an explicit screen rect - the diary's #POP_IMAGE# page content.
// `z` is the sort depth, and TWO separate rules apply to it - both learned the
// hard way, so read this before changing a value:
//
//  1. It must be NEARER than any world geometry on screen. drawtype 3 carries
//     BGFX_STATE_DEPTH_TEST_LESS (drawtype 2, additive, uses LEQUAL), so in a
//     small room - where walls and Lara are only tens of units away - a quad at
//     the popup image's then z = 200 fails the test and is silently discarded. That
//     is why the diary drew nothing while an identical additive quad drew fine.
//  2. Among quads drawn by this function, the LARGER z paints LAST, i.e. on
//     top: the blended pass goes through the sort list from its near end.
//
// `under_text` (log 1049) is for a page text is written on - a diary, the savegame
// panel. Text is drawtype 1, drawn in the sort list's FIRST pass; a drawtype-3
// picture comes in the second, after it, and only fills what the letters left
// free - so their soft edges had mixed with the scene behind (dark fringes on the
// paper), and the shadow of a WFF_SHADOW line, which lies farther away than the
// picture did, was painted over. With it the picture is drawtype 1 too, in the
// same pass, back to front as usual: there the SMALLER z is on top.
//
// NG_DIARY_BACKGROUND_Z / NG_DIARY_PAGE_Z below are for `under_text`.
void NGDrawImageFileRect(uint16_t image_file, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t alpha, float z, bool under_text = false);

// The savegame panel's picture (Customize=CUST_INNER_SCREENSHOT) as a real
// texture page in the shared Textures[] pool. Created on first use for the
// current level and updated in place afterwards; returns the tpage, or -1.
// It cannot be a sentinel tpage - see the definition.
// How many texture pages this port has inserted into the current pool ahead of
// the trailing font+sky pair (a `SavegamePanel=` background, a save's picture, a
// diary image...). The engine addresses the tail by counting back from
// `nTextures`, so any such reference to something that is NOT font (nTextures-2)
// or sky (nTextures-1) has to subtract this - `ShowTitle()`'s logo pair at
// nTextures-4/-3 is the one that exists, and it drew the savegame panel's own
// two images until 2026-09-06. See the long comment at the definition.
int32_t NGInsertedTexturePageCount();

// A texture page whose pixels are replaced in place: made by the first call, again after the
// pool was rebuilt. Returns its index. The first call must come at the top of a pass, as every
// load of a page.
struct NGPixelPage {
	int32_t page = -1;
	int32_t generation = -1;
	int32_t w = 0, h = 0;
};
int32_t NGSetPixelPage(NGPixelPage* page, const std::vector<uint8_t>& bgra, int32_t width, int32_t height);

int32_t NGSetSaveShotPixels(const uint8_t* rgb, int32_t width, int32_t height);
int32_t NGGetSaveShotTexturePage();
void NGForgetSaveShotPage();

// Any texture page across a screen rect, same pass and z rules as
// NGDrawImageFileRect - for a tpage that is not an IMAGEn.bmp.
void NGDrawTexturedRect(int32_t tpage, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t alpha, float z, bool under_text = false);

// A flat untextured rect in the same pass, for UI fills over one of these
// backgrounds (the savegame panel's selected-row highlight). Same z rules as
// NGDrawImageFileRect - see its definition for the two traps it shares.
void NGDrawFlatRect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t rgb, uint32_t alpha, float z);

// Nearer than any room geometry, and the page on top of the backdrop - counted
// from the NEAR PLANE, which is TRNG's own in a TRNG game (40..127 units, log
// 967). These were the literals 25 and 30, meant for tomb4's near plane of 20:
// from log 967 on they lay in front of the near plane, where nothing is drawn,
// and every diary page and savegame panel lost its pictures (found in 1049).
// Text lies at the near plane itself, its shadow 8 behind.
#define NG_DIARY_BACKGROUND_Z (f_mznear + 16.0F)
#define NG_DIARY_PAGE_Z       (f_mznear + 12.0F)
// A pop-up or modal Image= picture: over everything in the scene, as TRNG's
// blit is (until log 1049 at 200 units, where something nearer cut into it).
#define NG_IMAGE_OVER_SCENE_Z (f_mznear + 10.0F)
// A fill between the pictures and the text (NGDrawFlatRect).
#define NG_DIARY_HUD_FILL_Z   (f_mznear + 10.0F)

// TRNG's zoom of a picture or a page into its place (log 1227): after `step` of `frames` steps, from
// a tenth of the size about the rectangle's own centre (step 0) to the rectangle itself.
void NGZoomInRect(int32_t step, int32_t frames, float *x, float *y, float *w, float *h);

#pragma once
#include "../global/types.h"

void S_DrawHealthBar(int32_t pos);
void S_DrawNGParallelBarCharge(int32_t pos);
void S_DrawTrepBar(int32_t pos, uint32_t back, uint32_t main);   // TREP's extra bar under the health bar (log 785)
// The health bar's on-screen rect, for HUD elements that must sit relative to
// it. Honours every bars_pos mode, including the DEFAULT BARS_POS_CUSTOM which
// reads the geometry from the level's manifest - do not assume the
// GetRenderScale(8) original layout.
void S_GetHealthBarRect(int32_t *out_x, int32_t *out_y, int32_t *out_w, int32_t *out_h);
// org_x/org_y/size_x/size_y are the level's Customize=CUST_BAR BAR_DAMAGE
// override (640x480 reference units) - pass -1 for any/all of them to keep
// this port's own default rect (small, under the health bar).
void S_DrawNGDamageBar(int32_t pos, uint32_t rgb, uint32_t rgb2, int32_t org_x, int32_t org_y, int32_t size_x, int32_t size_y, const uint32_t* slider_mask = nullptr);
// TRNG custom bar (BAR_CUSTOM1..4). Unlike every other S_Draw*Bar, the caller
// supplies the whole rect, because a custom bar's geometry comes from its own
// Customize=CUST_BAR line and nothing else. x/y/width/height are in the same
// 640x480 reference units the manifest uses; height is the FULL height (the
// bar is drawn as two stacked halves, as the engine's own bars are). slider_mask, here
// and in the two room bars: FBAR_SOUND_BAR_ANIM's mask colour - tomb4's slider instead.
void S_DrawNGCustomBar(int32_t x, int32_t y, int32_t width, int32_t height, int32_t pos, uint32_t main_rgb, uint32_t back_rgb, const uint32_t* slider_mask = nullptr);
void S_DrawAirBar(int32_t pos);
// TRNG cold-water freeze bar. Mirrors the oxygen bar's position and stacks one
// row beneath it. rgb is the cold setup's $RRGGBB (pink by default).
// org_x/org_y/size_x/size_y: the Customize=CUST_BAR BAR_COLD override, same
// convention as S_DrawNGDamageBar's.
void S_DrawNGColdBar(int32_t pos, uint32_t rgb, uint32_t rgb2, int32_t org_x, int32_t org_y, int32_t size_x, int32_t size_y, const uint32_t* slider_mask = nullptr);
// Where TRNG prints a Damage=/cold bar's name (STRING_DOWN_DAMAGE_BAR /
// STRING_DOWN_COLD_BAR): device-pixel x and BASELINE y. See drawbars.cpp.
void S_NGBarNamePosition(bool cold, bool little_text, int32_t org_x, int32_t org_y, int32_t size_y, int32_t *out_x, int32_t *out_y);
void S_DrawDashBar(int32_t pos);
void S_DrawEnemyBar(int32_t pos);
void DrawPlainPanel(float x, float y, float w, float h);
void DoSlider(int32_t x, int32_t y, int32_t width, int32_t height, int32_t pos, int32_t c1, int32_t c2, int32_t c3);
void S_InitLoadBar(int32_t maxpos);
void S_LoadBar();
// Draw the loading bar at fill `pos` (0..100) into the current poly list, with
// no scene setup or present of its own - for the load-camera screen in
// RenderLoadPic, which is the frame actually shown while a level loads. `level` is
// the level being loaded, whose bar it is (log 1034).
void S_DrawLoadBar(int32_t pos, int32_t level);


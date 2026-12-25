#include "../tomb4/pch.h"
#include "LoadSave.h"
#include "function_table.h"
#include "3dmath.h"
#include "function_stubs.h"
#include "gamemain.h"
#include "output.h"
#include "../game/camera.h"
#include "../game/lara.h"
#include "../game/gameflow.h"
#include "../game/trng/trng_akyvmix03_tools.h"   // its other colours for the bars
#include "../game/text.h"   // font_height: the stock health-bar position is derived from it
#include "winmain.h"
#include "drawroom.h"
#include "polyinsert.h"
#include "../tomb4/tomb4.h"
#include "texture.h"
#include "../tomb4/mod_config.h"
#include "../game/trng/trng_flep_patches.h"

// Bars scale by WIDTH, not by min(width, height).
//
// GetRenderScale() returns min(w*unit/640, h*unit/480), so on a widescreen
// window the height term wins and the element comes out a smaller fraction of
// the screen than the real engine draws it. Measured against a reference frame
// of the original at 16:9: its health bar is 23.8% of the frame width, ours was
// 17.8%. The two agree exactly at 4:3 and diverge with the aspect ratio - at
// 1920x1081 the terms are 450 and 337, and 450/1920 = 23.4% is the original's
// number.
//
// Scoped to the bars deliberately. Changing GetRenderScale() itself would be
// the consistent fix, but it moves every HUD element in every level, and that
// is a bigger call than this one - the rest of the HUD still uses the min()
// form. The ammo counter follows automatically, because it positions itself off
// S_GetHealthBarRect().
#define BarScale GetRenderScaleWidth

// The Y of the health, sprint and air bar when the level gives one (a
// Customize=CUST_BAR's OrgY, or a manifest's `y`): TRNG converts it once at
// level load into the record's OrgYUpdated, (float)Schermo_SizeY_Reale / 480 *
// OrgY truncated (1.3.0.7 0x100b92cd..0x100b9306; Requiem's 1.2.2.x build
// 0x1008d217 the same), and the bar patches 0xBB / 0xBC / 0xBD hand that value
// to DoBar as CordY - which DoBar adds as PIXELS. So it scales with the
// window's HEIGHT, not with BarScale's width (log 986; the port took the width
// until then: 1.33x too low at 16:9). X stays in 640-units (DoBar scales it).
static int32_t BarOrgYPixels(uint32_t org_y) {
	return (int32_t)((float)phd_winheight / 480.0F * (float)(int32_t)org_y);
}

// The stock place of the sprint and air bar, the right-hand twin of the health
// bar's `font_height >> 2` (log 986): tomb4.exe 0x47B519 / 0x47B559 pass CordX
// = 490 - (font_height >> 2) in 640-units, and CordY = font_height >> 2 PIXELS
// for the sprint bar, (font_height >> 1) + (font_height >> 2) for the air bar
// - TRNG's patches 0xBD / 0xBC keep both unless the level's CUST_BAR sets a
// coordinate. At 480 lines that is (482, 8) and (482, 25); at 1080 lines x is
// 470 units and y 20 / 60 pixels. Every installed exe has this code (the hand-
// patched ones change only the two colours).
static int32_t StockRightBarX() {
	return BarScale(490 - (font_height >> 2));
}


static float loadbar_pos;
static int32_t loadbar_maxpos;

static GouraudBarColourSet healthBarColourSet = {
	{ 64, 96, 128, 96, 64 },
	{ 0, 0, 0, 0, 0 },
	{ 0, 0, 0, 0, 0 },
	{ 0, 0, 0, 0, 0 },
	{ 128, 192, 255, 192, 128 },
	{ 0, 0, 0, 0, 0 }
};

static GouraudBarColourSet poisonBarColourSet = {
	{ 64, 96, 128, 96, 64 },
	{ 0, 0, 0, 0, 0 },
	{ 0, 0, 0, 0, 0 },
	{ 64, 96, 128, 96, 64 },
	{ 0, 0, 0, 0, 0 },
	{ 128, 192, 255, 192, 128 }
};

static GouraudBarColourSet airBarColourSet = {
	{ 0, 0, 0, 0, 0 },
	{ 113, 146, 113, 93, 74 },
	{ 123, 154, 123, 107, 91 },
	{ 0, 0, 0, 0, 0 },
	{ 113, 146, 113, 93, 74 },
	{ 0, 0, 0, 0, 0 }
};

static GouraudBarColourSet dashBarColourSet = {
	{ 144, 192, 240, 192, 144 },
	{ 0, 0, 0, 0, 0 },
	{ 0, 0, 0, 0, 0 },
	{ 144, 192, 240, 192, 144 },
	{ 144, 192, 240, 192, 144 },
	{ 0, 0, 0, 0, 0 }
};

static GouraudBarColourSet loadBarColourSet = {
	{ 48, 96, 127, 80, 32 },
	{ 0, 0, 0, 0, 0 },
	{ 48, 96, 127, 80, 32 },
	{ 0, 0, 0, 0, 0 },
	{ 48, 96, 127, 80, 32 },
	{ 48, 96, 127, 80, 32 }
};

static GouraudBarColourSet enemyBarColourSet = {
	{ 128, 192, 255, 192, 128 },
	{ 64, 96, 128, 96, 64 },
	{ 0, 0, 0, 0, 0 },
	{ 0, 0, 0, 0, 0 },
	{ 123, 154, 123, 107, 91 },
	{ 0, 0, 0, 0, 0 }
};

static void DrawColoredRect(float x0, float y0, float x1, float y1, float z, uint32_t c0, uint32_t c1, uint32_t c2, uint32_t c3, TEXTURESTRUCT* tex) {
	GFXTLVERTEX* v;

	v = MyVertexBuffer;

	v[0].sx = x0;
	v[0].sy = y0;
	v[0].color = GFX_RGBA_SETALPHA(c0, 0xFF);

	v[1].sx = x1;
	v[1].sy = y0;
	v[1].color = GFX_RGBA_SETALPHA(c1, 0xFF);

	v[2].sx = x1;
	v[2].sy = y1;
	v[2].color = GFX_RGBA_SETALPHA(c2, 0xFF);

	v[3].sx = x0;
	v[3].sy = y1;
	v[3].color = GFX_RGBA_SETALPHA(c3, 0xFF);

	for (int i = 0; i < 4; i++) {
		v[i].sz = z;
		v[i].rhw = f_mpersp / z * f_moneopersp;
		v[i].specular = 0xFF000000;
	}

	AddQuadSorted(v, 0, 1, 2, 3, tex, 0);
}

static void S_DrawGouraudBar(int32_t x, int32_t y, int32_t width, int32_t height, int32_t pos, GouraudBarColourSet* colour, bool scaled) {
	TEXTURESTRUCT tex;
	float bar, max, h, x0, y0, x1, y1;
	int32_t p, r, g, b, c0, c1, c2, c3;

	nPolyType = 6;
	clipflags[0] = 0;
	clipflags[1] = 0;
	clipflags[2] = 0;
	clipflags[3] = 0;
	tex.drawtype = 0;
	tex.tpage = 0;

	h = (float)height / 3.0F;
	max = (float)pos / 100.0F;
	bar = (float)width * max;

	x0 = (float)x;
	y0 = (float)y;
	x1 = x + bar;
	y1 = y + h;

	r = colour->abLeftRed[0];
	g = colour->abLeftGreen[0];
	b = colour->abLeftBlue[0];
	r -= r >> 2;
	g -= g >> 2;
	b -= b >> 2;
	c2 = RGBONLY(r, g, b);

	r = (int32_t)((1 - max) * colour->abLeftRed[0] + max * colour->abRightRed[0]);
	g = (int32_t)((1 - max) * colour->abLeftGreen[0] + max * colour->abRightGreen[0]);
	b = (int32_t)((1 - max) * colour->abLeftBlue[0] + max * colour->abRightBlue[0]);
	r -= r >> 2;
	g -= g >> 2;
	b -= b >> 2;
	c3 = RGBONLY(r, g, b);

	DrawColoredRect(x0, y0, x1, y1, f_mznear, 0, 0, c3, c2, &tex);

	for (int i = 0; i < 4; i++) {
		c0 = RGBONLY(colour->abLeftRed[i], colour->abLeftGreen[i], colour->abLeftBlue[i]);
		r = (int32_t)((1 - max) * colour->abLeftRed[i] + max * colour->abRightRed[i]);
		g = (int32_t)((1 - max) * colour->abLeftGreen[i] + max * colour->abRightGreen[i]);
		b = (int32_t)((1 - max) * colour->abLeftBlue[i] + max * colour->abRightBlue[i]);
		c1 = RGBONLY(r, g, b);
		c2 = RGBONLY(colour->abLeftRed[i + 1], colour->abLeftGreen[i + 1], colour->abLeftBlue[i + 1]);
		r = (int32_t)((1 - max) * colour->abLeftRed[i + 1] + max * colour->abRightRed[i + 1]);
		g = (int32_t)((1 - max) * colour->abLeftGreen[i + 1] + max * colour->abRightGreen[i + 1]);
		b = (int32_t)((1 - max) * colour->abLeftBlue[i + 1] + max * colour->abRightBlue[i + 1]);
		c3 = RGBONLY(r, g, b);

		y0 += h;
		y1 += h;
		DrawColoredRect(x0, y0, x1, y1, f_mznear, c0, c1, c3, c2, &tex);
	}

	r = colour->abLeftRed[4];
	g = colour->abLeftGreen[4];
	b = colour->abLeftBlue[4];
	r -= r >> 2;
	g -= g >> 2;
	b -= b >> 2;
	c0 = RGBONLY(r, g, b);

	r = (int32_t)((1 - max) * colour->abLeftRed[4] + max * colour->abRightRed[4]);
	g = (int32_t)((1 - max) * colour->abLeftGreen[4] + max * colour->abRightGreen[4]);
	b = (int32_t)((1 - max) * colour->abLeftBlue[4] + max * colour->abRightBlue[4]);
	r -= r >> 2;
	g -= g >> 2;
	b -= b >> 2;
	c1 = RGBONLY(r, g, b);

	y0 += h;
	y1 += h;
	DrawColoredRect(x0, y0, x1, y1, f_mznear, c0, c1, 0, 0, &tex);

	x0 = (float)x;
	y0 = (float)y;
	x1 = float(x + width);
	y1 = y + (h * 6);

	if (scaled)
		p = BarScale(1);
	else
		p = GetFixedScale(1);

	DrawColoredRect(x0 - p, y0, x1 + p, y1, f_mznear + 1, 0, 0, 0, 0, &tex);
	DrawColoredRect(x0 - (2 * p), y0 - p, x1 + (2 * p), y1 + p, f_mznear + 2, 0xFF508282, 0xFFA0A0A0, 0xFF508282, 0xFFA0A0A0, &tex);
	DrawColoredRect(x0 - (3 * p), y0 + p, x1 + (3 * p), y1 - p, f_mznear + 3, 0xFF284141, 0xFF505050, 0xFF284141, 0xFF505050, &tex);
}

static void S_DoTR5Bar(int32_t x, int32_t y, int32_t width, int32_t height, int32_t pos, int32_t clr1, int32_t clr2, bool scaled) {
	TEXTURESTRUCT tex;
	float r1, g1, b1, r2, g2, b2, r, g, b, mul;
	int32_t bar, y2, p, lr, lg, lb, c0, c1, c2, c3;

	nPolyType = 6;
	clipflags[0] = 0;
	clipflags[1] = 0;
	clipflags[2] = 0;
	clipflags[3] = 0;
	tex.drawtype = 0;
	tex.tpage = 0;

	if (scaled)
		p = BarScale(1);
	else
		p = GetFixedScale(1);

	y2 = y + height;
	bar = width * pos / 100;

	r1 = (float)CLRR(clr1);
	g1 = (float)CLRG(clr1);
	b1 = (float)CLRB(clr1);
	r2 = (float)CLRR(clr2);
	g2 = (float)CLRG(clr2);
	b2 = (float)CLRB(clr2);

	mul = (float)bar / (float)width;
	r = r1 + ((r2 - r1) * mul);
	g = g1 + ((g2 - g1) * mul);
	b = b1 + ((b2 - b1) * mul);

	lr = (int32_t)r1;
	lg = (int32_t)g1;
	lb = (int32_t)b1;
	c0 = RGBONLY(lr >> 1, lg >> 1, lb >> 1);
	c2 = RGBONLY(lr, lg, lb);

	lr = (int32_t)r;
	lg = (int32_t)g;
	lb = (int32_t)b;
	c1 = RGBONLY(lr >> 1, lg >> 1, lb >> 1);
	c3 = RGBONLY(lr, lg, lb);

	DrawColoredRect((float)x, (float)y, float(x + bar), (float)y2, f_mznear, c0, c1, c3, c2, &tex);
	DrawColoredRect((float)x, (float)y2, float(x + bar), float(y2 + height), f_mznear, c2, c3, c1, c0, &tex);

	DrawColoredRect((float)x, (float)y, float(x + width), float(y2 + height), f_mznear + 1, 0, 0, 0, 0, &tex);
	DrawColoredRect(float(x - p), float(y - p), float(x + width + p), float(y2 + height + p), f_mznear + 2, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF, &tex);
}

// The stock frame is ONE PIXEL at any window size (log 986): the exe's DoBar
// draws it from (x - 1, y - 1) to (x + w + 1, y + 2h + 1) (0x47B302..0x47B331,
// `LEA ECX,[EDI-1]` / `INC EDI` / `INC EBX`), so the third-to-last argument no
// longer matters here. Every installed exe has these bytes; the port scaled
// the frame with the window until log 986 (3 pixels at 1920 wide).
static const int32_t STOCK_BAR_FRAME_PIXELS = 1;

static void DoBar(int32_t x, int32_t y, int32_t width, int32_t height, int32_t pos, int32_t c1, int32_t c2, bool /*scaled*/, uint32_t frame = 0xFFFFFF) {
	TEXTURESTRUCT tex;
	int32_t p, xw, y2, bar;

	nPolyType = 6;
	clipflags[0] = 0;
	clipflags[1] = 0;
	clipflags[2] = 0;
	clipflags[3] = 0;
	tex.drawtype = 0;
	tex.tpage = 0;

	p = STOCK_BAR_FRAME_PIXELS;

	xw = x + width;
	y2 = y + height;
	bar = width * pos / 100;

	DrawColoredRect((float)x, (float)y, float(x + bar), float(y2), f_mznear, c1, c1, c2, c2, &tex);
	DrawColoredRect((float)x, (float)y2, float(x + bar), float(y2 + height), f_mznear, c2, c2, c1, c1, &tex);

	DrawColoredRect((float)x, (float)y, (float)xw, float(y2 + height), f_mznear + 1, 0, 0, 0, 0, &tex);
	DrawColoredRect(float(x - p), float(y - p), float(xw + p), float(y2 + height + p), f_mznear + 2, frame, frame, frame, frame, &tex);
}

// One quad of FLEP's bar: the corners in the order the routine fills its four
// vertices (upper left, upper right, lower left, lower right), each colour with
// the alpha byte it comes with, and the layer's own TEXTURESTRUCT drawtype.
static void StylishBarQuad(float x0, float y0, float x1, float y1, float z, uint32_t ul, uint32_t ur, uint32_t ll, uint32_t lr, uint16_t drawtype) {
	TEXTURESTRUCT tex;
	GFXTLVERTEX* v = MyVertexBuffer;

	tex.drawtype = drawtype;
	tex.tpage = 0;

	v[0].sx = x0; v[0].sy = y0; v[0].color = ul;
	v[1].sx = x1; v[1].sy = y0; v[1].color = ur;
	v[2].sx = x1; v[2].sy = y1; v[2].color = lr;
	v[3].sx = x0; v[3].sy = y1; v[3].color = ll;

	for (int i = 0; i < 4; i++) {
		v[i].sz = z;
		v[i].rhw = f_mpersp / z * f_moneopersp;
		v[i].specular = 0xFF000000;
	}

	AddQuadSorted(v, 0, 1, 2, 3, &tex, 1);
}

// FLEP's "Stylish static bars" (log 752): the routine a patched game runs in
// place of DoBar, 0x814900, for EVERY bar - health, air, sprint, loading, and
// the ones TRNG's script makes. Transcribed from the image; checked against two
// frames of Another Bloody Christmas on the original engine (position, size,
// the 1-pixel frame, both colours, the edge shading and the clipped ramp).
//
//   background  (x, y) .. (x + w, y + 2h) at znear + 1, four corner tints
//   border      the same rect grown by `bar_border_size` PIXELS (a float the
//               exe adds to pixel coordinates - not scaled with the window),
//               at znear + 2, four corner tints
//   fill        two stacked halves at znear, w * pos / 100 wide. c1 is the
//               colour at the bar's LEFT end, c2 the colour at its right end
//               when full; the fill's right edge carries the mix at the fill
//               fraction, so a shortening bar clips the ramp. Each colour is
//               halved along the top and the bottom edge and full along the
//               middle (the exe builds the half as (c & FEh) >> 1 per channel).
//
// x, y, w are pixels and h is HALF the bar's height, as in DoBar.
static void DoBarStylish(float x, float y, float w, float h, int32_t pos, uint32_t c1, uint32_t c2) {
	const NG_FLEP_EXE_PATCHES *fp = NGFlepExePatches();
	const float y1 = y + h + h;
	const float x1 = x + w;
	const float b = fp->bar_border_size;

	nPolyType = 6;
	clipflags[0] = 0;
	clipflags[1] = 0;
	clipflags[2] = 0;
	clipflags[3] = 0;

	StylishBarQuad(x, y, x1, y1, f_mznear + 1.0F,
	               fp->bar_background_tint[0], fp->bar_background_tint[1], fp->bar_background_tint[2], fp->bar_background_tint[3],
	               fp->bar_background_type);
	StylishBarQuad(x - b, y - b, x1 + b, y1 + b, f_mznear + 2.0F,
	               fp->bar_border_tint[0], fp->bar_border_tint[1], fp->bar_border_tint[2], fp->bar_border_tint[3],
	               fp->bar_border_type);

	// 0x814C9C: bar = W * 0.01f * pos; frac = bar / W; the three channels of
	// the right-hand colour are c1 + (c2 - c1) * frac, truncated (_ftol).
	const float bar = w * 0.01F * (float)pos;
	const float frac = (w != 0.0F) ? bar / w : 0.0F;
	const int32_t r1 = (c1 >> 16) & 0xFF, g1 = (c1 >> 8) & 0xFF, b1 = c1 & 0xFF;
	const int32_t rm = (int32_t)(((float)(int32_t)((c2 >> 16) & 0xFF) - (float)r1) * frac + (float)r1);
	const int32_t gm = (int32_t)(((float)(int32_t)((c2 >> 8) & 0xFF) - (float)g1) * frac + (float)g1);
	const int32_t bm = (int32_t)(((float)(int32_t)(c2 & 0xFF) - (float)b1) * frac + (float)b1);

	// The exe leaves the alpha byte of the fill at 0. Its drawtypes (0, 2 and
	// FLEP's 10 in the installed games) do not read it; opaque here.
	const uint32_t left_full = 0xFF000000u | ((uint32_t)r1 << 16) | ((uint32_t)g1 << 8) | (uint32_t)b1;
	const uint32_t left_half = 0xFF000000u | ((uint32_t)(r1 >> 1) << 16) | ((uint32_t)(g1 >> 1) << 8) | (uint32_t)(b1 >> 1);
	const uint32_t right_full = 0xFF000000u | ((uint32_t)(rm & 0xFF) << 16) | ((uint32_t)(gm & 0xFF) << 8) | (uint32_t)(bm & 0xFF);
	const uint32_t right_half = 0xFF000000u | ((uint32_t)((rm & 0xFF) >> 1) << 16) | ((uint32_t)((gm & 0xFF) >> 1) << 8) | (uint32_t)((bm & 0xFF) >> 1);

	const float ym = y + h;
	StylishBarQuad(x, y, x + bar, ym, f_mznear, left_half, right_half, left_full, right_full, fp->bar_active_type);
	StylishBarQuad(x, ym, x + bar, y1, f_mznear, left_full, right_full, left_half, right_half, fp->bar_active_type);
}

// A bar as THIS GAME's exe draws it. tomb4 and TRNG send every bar through one
// routine, DoBar at 0x47AF60, with two colours; nine installed games replace
// that routine (see DoBarStylish), the others keep the stock one. So the look
// is a property of the game, and the two colours mean different things in the
// two routines - which is why nothing here interprets them.
static void DoBarGame(int32_t x, int32_t y, int32_t width, int32_t height, int32_t pos, uint32_t c1, uint32_t c2, bool scaled) {
	if (NGFlepExePatches()->stylish_bars)
		DoBarStylish((float)x, (float)y, (float)width, (float)height, pos, c1, c2);
	else
		DoBar(x, y, width, height, pos, (int32_t)c1, (int32_t)c2, scaled, NGFlepExePatches()->bar_frame_colour);
}

// The colour of a horizontal bar gradient at fill fraction pos (0..100):
// per-channel lerp between the row's left and right corner colours. Used so
// a shortened bar CLIPS its gradient in place - the fill's right edge shows
// the gradient value at the cut - instead of compressing the whole ramp
// into the remaining width. Confirmed against a real-TRNG capture of
// AnotherBloodyChristmas's red->green health bar at partial health: the
// visible part keeps its colours, the green end simply disappears. For the
// port's own default bars each row is a single colour, so this is a no-op.
static uint32_t BarColorAtFraction(uint32_t left, uint32_t right, int32_t pos) {
	uint32_t out = 0;
	for (int32_t shift = 0; shift < 32; shift += 8) {
		int32_t l = (int32_t)((left >> shift) & 0xff);
		int32_t r = (int32_t)((right >> shift) & 0xff);
		int32_t v = l + (r - l) * pos / 100;
		out |= ((uint32_t)v & 0xff) << shift;
	}
	return out;
}

static void DoBarCustom(
    int32_t x,
    int32_t y,
    int32_t width,
    int32_t height,
    int32_t pos,
    MOD_LEVEL_BAR_INFO* bar_info,
    bool /*scaled*/) {
	TEXTURESTRUCT tex;
	int32_t p, xw, y2, bar;

	nPolyType = 6;
	clipflags[0] = 0;
	clipflags[1] = 0;
	clipflags[2] = 0;
	clipflags[3] = 0;
	tex.drawtype = 0;
	tex.tpage = 0;

	// A manifest's own colours stand in for a hand-patched exe's DoBar (The
	// Quest of Gold, AoD Redux, Himalayan Mysteries - log 752), and those exes
	// have the stock frame code: one pixel (log 986).
	p = STOCK_BAR_FRAME_PIXELS;

	xw = x + width;
	y2 = y + height;
	bar = width * pos / 100;


	DrawColoredRect((float)x, (float)y, float(x + bar), float(y2), f_mznear,
	                bar_info->lower_rect.lower_left_color,
	                BarColorAtFraction(bar_info->lower_rect.lower_left_color, bar_info->lower_rect.lower_right_color, pos),
	                BarColorAtFraction(bar_info->lower_rect.upper_left_color, bar_info->lower_rect.upper_right_color, pos),
	                bar_info->lower_rect.upper_left_color, &tex);
	DrawColoredRect((float)x, (float)y2, float(x + bar), float(y2 + height), f_mznear,
	                bar_info->upper_rect.lower_left_color,
	                BarColorAtFraction(bar_info->upper_rect.lower_left_color, bar_info->upper_rect.lower_right_color, pos),
	                BarColorAtFraction(bar_info->upper_rect.upper_left_color, bar_info->upper_rect.upper_right_color, pos),
	                bar_info->upper_rect.upper_left_color, &tex);

	DrawColoredRect((float)x, (float)y, (float)xw, float(y2 + height), f_mznear + 1, bar_info->background_rect.lower_left_color, bar_info->background_rect.lower_right_color, bar_info->background_rect.upper_right_color, bar_info->background_rect.upper_left_color, &tex);
	DrawColoredRect(float(x - p), float(y - p), float(xw + p), float(y2 + height + p), f_mznear + 2, bar_info->border_rect.lower_left_color, bar_info->border_rect.lower_right_color, bar_info->border_rect.upper_right_color, bar_info->border_rect.upper_left_color, &tex);
}

// tomb4's slider (exe DoSlider 0x478D20): two rows of the sky page's top lines - they
// scroll, so the colours float -, c1 at the top and the bottom edge to c2 along the middle,
// a white frame of one pixel, and over the filled part the mask colour, added. x, y, w in
// pixels, h HALF the height, as in DoBar. `floating` false: the two colours without the
// sky's lines - the loading screen, where a level's pages come and go.
static void DrawSliderQuads(float x, float y, float w, float h, int32_t pos, uint32_t c1, uint32_t c2, uint32_t mask, bool floating) {
	TEXTURESTRUCT tex;
	static float V;

	nPolyType = 4;
	V += 0.01F;

	if (V > 0.99F)
		V = 0;

	clipflags[0] = 0;
	clipflags[1] = 0;
	clipflags[2] = 0;
	clipflags[3] = 0;

	tex.tpage = floating ? uint16_t(nTextures - 1) : 0;
	tex.drawtype = 0;
	tex.flag = 0;
	tex.u1 = 0;
	tex.v1 = V;
	tex.u2 = 1;
	tex.v2 = V;
	tex.u3 = 1;
	tex.v3 = V + 0.01F;
	tex.u4 = 0;
	tex.v4 = V + 0.01F;
	DrawColoredRect(x, y, x + w, y + h, f_mznear + 2, c1, c1, c2, c2, &tex);
	DrawColoredRect(x, y + h, x + w, y + (h * 2), f_mznear + 2, c2, c2, c1, c1, &tex);

	tex.tpage = 0;
	DrawColoredRect(x - 1, y - 1, x + w + 1, y + (h * 2) + 1, f_mznear + 4, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF, &tex);

	w = pos * w / 100;
	tex.drawtype = 2;
	DrawColoredRect(x, y, x + w + 1, y + (h * 2), f_mznear + 1, mask, mask, mask, mask, &tex);
}

// The enemy bar is this port's (upstream's), not the exe's: no operands to read.
static const uint32_t ENEMY_BAR_PAIR[2] = { 0xFF000000, 0xFFFFA000 };

// One of the engine's own bars in the "Custom" bar mode, i.e. as the game has
// it. A manifest that gives the bar rect colours keeps upstream's DoBarCustom;
// otherwise DoBar's two colours are the pair in the game's exe (`exe_pair`:
// stock black and red / green / blue / purple, other colours in a hand-patched
// exe - trng_flep_patches.h) or the pair a Customize=CUST_BAR put in their
// place, and the game's own DoBar draws them. `add` is the exe's poison term: S_DrawHealthBar (0x47B5A5) adds
// FF00h to the main colour while Lara is poisoned - red becomes yellow, and a
// scripted colour gets the same add (a hand-patched exe can add another
// number: bar_poison_add). With FBAR_SOUND_BAR_ANIM the same arguments go to the slider.
// `plugin_bar`: the bar's number for AkyVMix03's flipeffect 605, which writes over TRNG's two colours (log 1309); -1 none.
static void DrawEngineBar(int32_t x, int32_t y, int32_t w, int32_t h, int32_t pos, MOD_LEVEL_BAR_INFO* manifest_info, MOD_LEVEL_BAR_INFO* info, const uint32_t* exe_pair, uint32_t add, bool scaled, bool loading = false, int32_t plugin_bar = -1) {
	uint32_t main_rgb = 0, back_rgb = 0;
	const bool other_main = plugin_bar >= 0 && NGAkyVMix03BarFill(plugin_bar, &main_rgb), other_back = plugin_bar >= 0 && NGAkyVMix03BarBack(plugin_bar, &back_rgb);
	main_rgb |= 0xFF000000;
	back_rgb |= 0xFF000000;

	if (info && info->ng_slider) {
		DrawSliderQuads((float)x, (float)y, (float)w, (float)h, pos, other_back ? back_rgb : info->ng_c1, (other_main ? main_rgb : info->ng_c2) + add, info->ng_slider_mask, !loading);
		return;
	}

	if (manifest_info && manifest_info->manifest_colors && !other_main && !other_back) {
		DoBarCustom(x, y, w, h, pos, manifest_info, 1);
		return;
	}

	uint32_t c1 = exe_pair[0];
	uint32_t c2 = exe_pair[1];
	if (info && info->ng_colors) {
		c1 = info->ng_c1;
		c2 = info->ng_c2;
	}
	if (other_back)
		c1 = back_rgb;
	if (other_main)
		c2 = main_rgb;
	DoBarGame(x, y, w, h, pos, c1, c2 + add, scaled);
}

static void S_DrawHealthBar2(int32_t pos) {
	int32_t x = 0;
	int32_t y = 0;
	int32_t w = 0;
	int32_t h = 0;

	w = GetFixedScale(150);
	h = GetFixedScale(6);
	x = phd_centerx - GetFixedScale(75);
	y = GetFixedScale(100);

	if (tomb4.bar_mode == BAR_MODE_CUSTOM) {
		MOD_LEVEL_BARS_INFO* bars = get_game_mod_level_bars_info(gfCurrentLevel);
		DrawEngineBar(x, y, w, h, pos, lara.poisoned ? &bars->poison_bar : &bars->health_bar, &bars->health_bar,
		              NGFlepExePatches()->bar_colour_health, lara.poisoned ? NGFlepExePatches()->bar_poison_add : 0, 0);
	} else if (tomb4.bar_mode == BAR_MODE_PSX)
		S_DrawGouraudBar(x, y, w, h, pos, lara.poisoned ? &poisonBarColourSet : &healthBarColourSet, 0);
	else if (tomb4.bar_mode == BAR_MODE_IMPROVED)
		S_DoTR5Bar(x, y, w, h, pos, 0xA00000, lara.poisoned ? 0xA0A000 : 0x00A000, 0);
	else
		DoBar(x, y, w, h, pos, 0xFF000000, lara.poisoned ? 0xFFFFFF00 : 0xFFFF0000, 0);
}

static void S_DrawEnemyBar2(int32_t pos) {
	int32_t x = 0;
	int32_t y = 0;
	int32_t w = 0;
	int32_t h = 0;

	w = GetFixedScale(150);
	h = GetFixedScale(6);
	x = phd_centerx - GetFixedScale(75);
	y = GetFixedScale(117);

	if (tomb4.bar_mode == BAR_MODE_CUSTOM) {
		MOD_LEVEL_BAR_INFO* bar_info = &get_game_mod_level_bars_info(gfCurrentLevel)->enemy_bar;
		DrawEngineBar(x, y, w, h, pos, bar_info, bar_info, ENEMY_BAR_PAIR, 0, 0);
	} else if (tomb4.bar_mode == BAR_MODE_PSX)
		S_DrawGouraudBar(x, y, w, h, pos, &enemyBarColourSet, 0);
	else if (tomb4.bar_mode == BAR_MODE_IMPROVED)
		S_DoTR5Bar(x, y, w, h, pos, 0xA00000, 0xA0A000, 0);
	else
		DoBar(x, y, w, h, pos, 0xFF000000, 0xFFFFA000, 0);
}

// The health bar's on-screen rect, for callers that have to sit relative to it.
// Extracted from S_DrawHealthBar rather than duplicated because BARS_POS_CUSTOM
// - which is the DEFAULT (tomb4.cpp) - takes the geometry from the level's own
// manifest, so the BarScale(8) literals below are the exception, not the
// rule. Assuming them put the ammo counter behind the bar on a level that
// customises it.
void S_GetHealthBarRect(int32_t *out_x, int32_t *out_y, int32_t *out_w, int32_t *out_h) {
	int32_t w = BarScale(150);
	int32_t h = BarScale(6);
	int32_t x = 0;
	int32_t y = 0;

	if (tomb4.bars_pos == BARS_POS_ORIGINAL || tomb4.bars_pos == BARS_POS_IMPROVED) { //original or improved
		x = BarScale(8);
		y = BarScale(8);
	} else if (tomb4.bars_pos == BARS_POS_PSX) { // psx
		x = BarScale(36);
		x = phd_winwidth - w - x;
		y = BarScale(18);
	} else if (tomb4.bars_pos == BARS_POS_CUSTOM) { // custom
		MOD_LEVEL_BARS_INFO* bars_info = get_game_mod_level_bars_info(gfCurrentLevel);

		w = BarScale(bars_info->health_bar.width);
		h = GetRenderScaleHeight(bars_info->health_bar.height) / 2;   // SizeY scales by H/480 in the exe's DoBar, not by the width
		// The stock position is not (8,8). tomb4.exe passes `font_height >> 2`
		// for BOTH DoBar arguments (0x47B59F), and DoBar (0x47AF60) reads
		// CordX in 640-units - multiplied by (W-1)/640 - but adds CordY as
		// raw PIXELS. font_height is (H-1)*0.075 px, so at 480 lines the bar
		// lands at (8,9), at 1080 lines at x=20 units, y=20 PIXELS (~9 units):
		// x drifts inward with resolution, y stays put. That is what the
		// original draws at every resolution, TRNG included (its patch 0xBB
		// only substitutes a coordinate the level's CUST_BAR line sets), and
		// it is why a level author's custom bar authored at X=17 sits flush
		// under the health bar on their 900-line monitor: (899*0.075)>>2 = 16.
		// The manifest default (8,8) was this formula frozen at 480 lines.
		// (Height goes through GetRenderScaleHeight for the same reason: the
		// exe's DoBar multiplies SizeY by (H-1)/480. Width-scaling it made a
		// 12-unit bar 16 units tall at 16:9, taller than a custom bar of the
		// same SizeY drawn from its own record.)
		// A coordinate the level sets: x in 640-units as DoBar reads it, y
		// as TRNG's OrgYUpdated (BarOrgYPixels; log 986 - BarScale before).
		const int32_t stock = font_height >> 2;
		x = bars_info->health_bar.stock_x ? BarScale(stock) : BarScale(bars_info->health_bar.x);
		y = bars_info->health_bar.stock_y ? stock : BarOrgYPixels(bars_info->health_bar.y);
	}

	if (out_x) *out_x = x;
	if (out_y) *out_y = y;
	if (out_w) *out_w = w;
	if (out_h) *out_h = h;
}

// TRNG's charge bar of the parallel bars (PB_SHOW_CHARGE_BAR, DLL 0x100bf4a9):
// the exe's DoBar (0x47AF60) called with x 300, y (int)(screen height * 440.0
// / 480.0) - already in pixels -, width 40, height 12, black to green -
// whatever bar routine the game's exe has. DoBar scales x and the width by
// (W - 1) / 640 and HALF the height, `SAR ECX,1`, by (H - 1) / 480
// (0x4A7288 = 1/640, 0x4A7334 = 1/480), and draws two rows of that half: a
// box 12 units of 480 tall, 26 pixels at 1080 (two rows of 13). This port's DoBar takes the
// half; log 825 passed the whole 12, a box twice as tall (52 pixels at 1080),
// and y one pixel up (log 989).
void S_DrawNGParallelBarCharge(int32_t pos) {
	DoBarGame(300 * phd_winxmax / 640, (int32_t)((float)phd_winheight * 440.0F / 480.0F), 40 * phd_winxmax / 640,
	          (12 >> 1) * phd_winymax / 480, pos, 0xFF000000, 0xFF00FF00, 1);
}

void S_DrawHealthBar(int32_t pos) {
	int32_t x = 0;
	int32_t y = 0;
	int32_t w = 0;
	int32_t h = 0;

	if (!gfCurrentLevel)
		return;

	if (BinocularRange) {
		S_DrawHealthBar2(pos);
		return;
	}

	S_GetHealthBarRect(&x, &y, &w, &h);

	if (tomb4.bar_mode == BAR_MODE_IMPROVED)
		S_DoTR5Bar(x, y, w, h, pos, 0xA00000, lara.poisoned ? 0xA0A000 : 0x00A000, 1);
	else if (tomb4.bar_mode == BAR_MODE_PSX)
		S_DrawGouraudBar(x, y, w, h, pos, lara.poisoned ? &poisonBarColourSet : &healthBarColourSet, 1);
	else if (tomb4.bar_mode == BAR_MODE_CUSTOM) {
		MOD_LEVEL_BARS_INFO* bars = get_game_mod_level_bars_info(gfCurrentLevel);
		DrawEngineBar(x, y, w, h, pos, lara.poisoned ? &bars->poison_bar : &bars->health_bar, &bars->health_bar,
		              NGFlepExePatches()->bar_colour_health, lara.poisoned ? NGFlepExePatches()->bar_poison_add : 0, 1, false, 0);
	} else
		DoBar(x, y, w, h, pos, 0xFF000000, lara.poisoned ? 0xFFFFFF00 : 0xFFFF0000, 1);
}

// TREP's "multi-purpose bar" (AoD Redux, log 785): the exe calls its DoBar
// with the health bar's x and size, half a text line further down; the two
// colours are the stub's operands (black and 0xFFFFAA00 on disk).
void S_DrawTrepBar(int32_t pos, uint32_t back, uint32_t main) {
	int32_t x = 0, y = 0, w = 0, h = 0;

	S_GetHealthBarRect(&x, &y, &w, &h);
	DoBarGame(x, y + (font_height >> 1), w, h, pos, back, main, 1);
}

// TRNG damage-room bar (Damage= command); rgb is the script's $RRGGBB.
// Linear interpolation between two packed 0xRRGGBB colours, per channel.
static uint32_t LerpRGB(uint32_t a, uint32_t b, int32_t numerator, int32_t denominator) {
	if (denominator <= 0) {
		return b;
	}
	if (numerator < 0) numerator = 0;
	if (numerator > denominator) numerator = denominator;

	uint32_t out = 0;
	for (int32_t shift = 16; shift >= 0; shift -= 8) {
		int32_t ca = (a >> shift) & 0xff;
		int32_t cb = (b >> shift) & 0xff;
		int32_t c = ca + (cb - ca) * numerator / denominator;
		out |= ((uint32_t)c) << shift;
	}
	return out;
}

void S_DrawNGCustomBar(int32_t x, int32_t y, int32_t width, int32_t height, int32_t pos, uint32_t main_rgb, uint32_t back_rgb, const uint32_t* slider_mask) {
	// A script-made bar goes through the same DoBar as the engine's own, but
	// TRNG hands it the two colours the OTHER way round: its draw routine
	// pushes the record's second colour last (0x100bf38b: `push [rec+0Dh];
	// push [rec+9]; ... call DoBar`), so IdColor1 is DoBar's 6th argument and
	// IdColor2 the 7th - where for the health, air, sprint and loading bar
	// IdColor1 is written over the 7th (0x100b930a).
	//
	// What that looks like is the game's DoBar (DoBarGame): with FLEP's
	// "Stylish static bars" IdColor1 is the LEFT end and IdColor2 the right -
	// Movement At The Monastery's boss bar is blue (its ColorRGB 1) on the left
	// and red-purple (5) on the right, Another Bloody Christmas' Santa bar dark
	// red (7) to orange (8), the latter checked on a frame of the original.
	// With the stock DoBar (Shadow of Darkness) IdColor1 is the colour of the
	// top and bottom edge and IdColor2 the colour along the middle.
	//
	// x/width use the WIDTH scale (BarScale, matching every other bar in this
	// file); y/height must use the HEIGHT scale, not BarScale - a custom bar's
	// org_y is authored against the 640x480 reference's full height, and
	// BarScale's width-only factor overshoots it on a widescreen window (at
	// 1920x1080 it is 3x instead of 2.25x), pushing a bottom-anchored bar
	// below the visible screen entirely. See GetRenderScaleHeight's comment.
	int32_t sx = BarScale(x);
	int32_t sy = GetRenderScaleHeight(y);
	int32_t sw = BarScale(width);
	int32_t sh = GetRenderScaleHeight(height);

	if (pos < 0) pos = 0;
	if (pos > 100) pos = 100;

	const uint32_t c1 = 0xFF000000 | (main_rgb & 0xFFFFFF);
	const uint32_t c2 = 0xFF000000 | (back_rgb & 0xFFFFFF);

	// FBAR_SOUND_BAR_ANIM: DoSlider with the same arguments (0x100bf34c).
	if (slider_mask) {
		DrawSliderQuads((float)sx, (float)sy, (float)sw, float(sh / 2), pos, c1, c2, 0xFF000000 | (*slider_mask & 0xFFFFFF), true);
		return;
	}

	if (tomb4.bar_mode == BAR_MODE_CUSTOM) {
		// DoBar's height argument is the bar's whole SizeY; both routines draw
		// two halves of (SizeY >> 1) * H / 480.
		DoBarGame(sx, sy, sw, sh / 2, pos, c1, c2, 1);
		return;
	}

	// The port's other bar styles keep the look this routine always had: the
	// two colours across the bar, clipped at the fill, in a white frame.
	TEXTURESTRUCT tex;

	nPolyType = 6;
	clipflags[0] = 0;
	clipflags[1] = 0;
	clipflags[2] = 0;
	clipflags[3] = 0;
	tex.drawtype = 0;
	tex.tpage = 0;

	int32_t px = BarScale(1);
	int32_t py = GetRenderScaleHeight(1);
	int32_t bar = sw * pos / 100;

	uint32_t left = c1;
	uint32_t right = 0xFF000000 | (LerpRGB(main_rgb & 0xFFFFFF, back_rgb & 0xFFFFFF, pos, 100) & 0xFFFFFF);

	DrawColoredRect((float)sx, (float)sy, float(sx + sw), float(sy + sh), f_mznear + 1, 0, 0, 0, 0, &tex);
	if (bar > 0) {
		DrawColoredRect((float)sx, (float)sy, float(sx + bar), float(sy + sh), f_mznear, left, right, right, left, &tex);
	}
	DrawColoredRect(float(sx - px), float(sy - py), float(sx + sw + px), float(sy + sh + py), f_mznear + 2,
	                0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF, &tex);
}

// Where TRNG puts the Damage= / cold-water bar and the name text under it,
// decoded (1.3.0.7 DLL; the same constants are in Requiem's 2015 build).
//
// The bar (0x100bf0d2): with no Customize=CUST_BAR override - TRNG tests
// OrgX == -1 OR OrgY == -1 and then drops BOTH - the damage bar sits at
// x = font_height/4 in 640-units, y = 30 in 480-units, i.e. flush under the
// health bar (log 574's `font_height >> 2`); the cold bar at
// x = 490 - font_height/4, y = 45. The old (8, 28) and (482, 45) were those
// formulas frozen at 480 lines.
//
// The name (0x100549e8 registers it once as an NG screen text with position
// STRING_DOWN_DAMAGE_BAR 8 / STRING_DOWN_COLD_BAR 9; the positioner
// 0x1007ba75 cases 0x1007bcbf / 0x1007bdd3): same x as the bar, and a BASELINE
// at y = 65 (damage) / 83 (cold) 480-units, or OrgY + SizeY + 25 with an
// override - a fixed offset, NOT one derived from the font. DMG_LITTLE_TEXT
// takes 10 (resp. 11) units off. x converts through 0x1007b9ab
// ((W-1)/640, = BarScale), y through 0x1007b9e4 (H/480).
static void NGBarOrigin640(bool cold, int32_t org_x, int32_t org_y, int32_t *x640, int32_t *y480) {
	if (org_x >= 0 && org_y >= 0) {
		*x640 = org_x;
		*y480 = org_y;
	} else {
		*x640 = cold ? 490 - font_height / 4 : font_height / 4;
		*y480 = cold ? 45 : 30;
	}
}

void S_NGBarNamePosition(bool cold, bool little_text, int32_t org_x, int32_t org_y, int32_t size_y, int32_t *out_x, int32_t *out_y) {
	int32_t x640, y480;
	if (org_x >= 0 && org_y >= 0) {
		x640 = org_x;
		y480 = org_y + ((size_y >= 0) ? size_y : 0) + (little_text ? 14 : 25);
	} else {
		NGBarOrigin640(cold, org_x, org_y, &x640, &y480);
		y480 = cold ? (little_text ? 73 : 83) : (little_text ? 55 : 65);
	}
	*out_x = BarScale(x640);
	*out_y = GetRenderScaleHeight(y480);
}

void S_DrawNGDamageBar(int32_t pos, uint32_t rgb, uint32_t rgb2, int32_t org_x, int32_t org_y, int32_t size_x, int32_t size_y, const uint32_t* slider_mask) {
	int32_t w = BarScale(150);
	int32_t h = BarScale(6);
	int32_t x640, y480;
	NGBarOrigin640(false, org_x, org_y, &x640, &y480);
	int32_t x = BarScale(x640);
	int32_t y = GetRenderScaleHeight(y480);

	// Customize=CUST_BAR, BarType BAR_DAMAGE overrides this port's own default
	// rect (see NG_DAMAGE_SETUP). size_y halves like every other bar's SizeY -
	// DoBar/DoBarCustom draw two stacked half-height rects.
	//
	// org_y/size_y go through GetRenderScaleHeight, NOT BarScale (=WIDTH) -
	// the same trap trng_custom_bar.cpp's bar-name text already hit: BarScale
	// is deliberately width-scaled for the four small top-anchored bars (see
	// the comment above this file's BarScale macro), which barely matters
	// near y=8. A level authoring a BAR_DAMAGE bar near the BOTTOM of the
	// 640x480 reference (y~440-460) is exactly the case that trap bites hard
	// - at 1920x1080 the width factor is 3.0 against the correct height
	// factor of 2.25, so y=440 lands at 1320px, off the bottom of a 1080px
	// window entirely (log 409).
	if (size_x >= 0)
		w = BarScale(size_x);
	if (size_y >= 0)
		h = GetRenderScaleHeight(size_y) / 2;

	if (slider_mask)   // 0x100bf20c
		DrawSliderQuads((float)x, (float)y, (float)w, (float)h, pos, 0xFF000000 | (rgb2 & 0xFFFFFF), 0xFF000000 | (rgb & 0xFFFFFF), 0xFF000000 | (*slider_mask & 0xFFFFFF), true);
	else if (tomb4.bar_mode == BAR_MODE_CUSTOM)
		DoBarGame(x, y, w, h, pos, 0xFF000000 | (rgb2 & 0xFFFFFF), 0xFF000000 | (rgb & 0xFFFFFF), 1);
	else
		DoBar(x, y, w, h, pos, 0xFF000000 | (rgb2 & 0xFFFFFF), 0xFF000000 | (rgb & 0xFFFFFF), 1);
}

void S_DrawAirBar(int32_t pos) {
	int32_t x = 0;
	int32_t y = 0;
	int32_t w = 0;
	int32_t h = 0;

	if (!gfCurrentLevel)
		return;

	w = BarScale(150);
	h = BarScale(6);

	if (tomb4.bars_pos == BARS_POS_ORIGINAL) { //original
		x = phd_winwidth - w - BarScale(8);
		y = BarScale(25);
	} else if (tomb4.bars_pos == BARS_POS_IMPROVED) { //improved
		x = phd_winwidth - w - BarScale(8);
		y = BarScale(8);
	} else if (tomb4.bars_pos == BARS_POS_PSX) { // PSX
		x = BarScale(36);
		x = phd_winwidth - w - x;
		y = BarScale(43);
	} else if (tomb4.bars_pos == BARS_POS_CUSTOM) { //custom
		// As the game has it (log 986): the AIR bar's own record - its size,
		// and its position where the level sets one - else the exe's place
		// (StockRightBarX). Until log 986 this took the health bar's size and
		// a fixed (W - w - 8, 25), so a level's CUST_BAR for the air bar moved
		// nothing (The Cursed Conundrum, Mists of Avalon, Kitten, Monkey King,
		// Coyote Creek 2).
		const MOD_LEVEL_BAR_INFO* air = &get_game_mod_level_bars_info(gfCurrentLevel)->air_bar;

		w = BarScale(air->width);
		h = GetRenderScaleHeight(air->height) / 2;   // SizeY scales by H/480 in the exe's DoBar, not by the width
		x = air->stock_x ? StockRightBarX() : BarScale(air->x);
		y = air->stock_y ? (font_height >> 1) + (font_height >> 2) : BarOrgYPixels(air->y);
	}

	if (tomb4.bar_mode == BAR_MODE_IMPROVED)
		S_DoTR5Bar(x, y, w, h, pos, 0x0000A0, 0x0050A0, 1);
	else if (tomb4.bar_mode == BAR_MODE_PSX)
		S_DrawGouraudBar(x, y, w, h, pos, &airBarColourSet, 1);
	else if (tomb4.bar_mode == BAR_MODE_CUSTOM) {
		MOD_LEVEL_BAR_INFO* bar_info = &get_game_mod_level_bars_info(gfCurrentLevel)->air_bar;
		DrawEngineBar(x, y, w, h, pos, bar_info, bar_info, NGFlepExePatches()->bar_colour_air, 0, 1, false, 2);
	} else
		DoBar(x, y, w, h, pos, 0xFF000000, 0xFF0000FF, 1);
}

// TRNG cold-water freeze bar. The oxygen bar is on the right while Lara is in
// deep water; the freeze bar stacks directly beneath it, so its geometry mirrors
// S_DrawAirBar and drops one bar-and-gap lower. rgb is the cold setup's colour
// ($f924f1 pink by default).
void S_DrawNGColdBar(int32_t pos, uint32_t rgb, uint32_t rgb2, int32_t org_x, int32_t org_y, int32_t size_x, int32_t size_y, const uint32_t* slider_mask) {
	int32_t x = 0;
	int32_t y = 0;
	int32_t w = 0;
	int32_t h = 0;

	if (!gfCurrentLevel)
		return;

	w = BarScale(150);
	h = BarScale(6);

	if (tomb4.bars_pos == BARS_POS_ORIGINAL) { // original
		x = phd_winwidth - w - BarScale(8);
		y = BarScale(25);
	} else if (tomb4.bars_pos == BARS_POS_IMPROVED) { // improved
		x = phd_winwidth - w - BarScale(8);
		y = BarScale(8);
	} else if (tomb4.bars_pos == BARS_POS_PSX) { // PSX
		x = BarScale(36);
		x = phd_winwidth - w - x;
		y = BarScale(43);
	} else if (tomb4.bars_pos == BARS_POS_CUSTOM) { // custom
		MOD_LEVEL_BARS_INFO* bars_info = get_game_mod_level_bars_info(gfCurrentLevel);

		w = BarScale(bars_info->air_bar.width);
		h = GetRenderScaleHeight(bars_info->air_bar.height) / 2;   // SizeY scales by H/480 in the exe's DoBar, not by the width
		x = phd_winwidth - w - BarScale(8);
		y = BarScale(25);
	}

	// Directly under the oxygen bar - the same body-plus-gap the left column
	// puts between the health and Damage= bars (2*h + a margin).
	y += h * 2 + BarScale(8);

	// The original layout is TRNG's own position (see NGBarOrigin640); the
	// port's alternative layouts keep stacking under their own oxygen bar.
	// A Customize=CUST_BAR, BarType BAR_COLD override with both origins set
	// replaces either, with the GetRenderScaleHeight-not-BarScale trap for
	// org_y/size_y (log 409).
	if ((tomb4.bars_pos == BARS_POS_ORIGINAL || tomb4.bars_pos == BARS_POS_CUSTOM) || (org_x >= 0 && org_y >= 0)) {
		int32_t x640, y480;
		NGBarOrigin640(true, org_x, org_y, &x640, &y480);
		x = BarScale(x640);
		y = GetRenderScaleHeight(y480);
	}
	if (size_x >= 0)
		w = BarScale(size_x);
	if (size_y >= 0)
		h = GetRenderScaleHeight(size_y) / 2;

	if (slider_mask)   // 0x100bf20c
		DrawSliderQuads((float)x, (float)y, (float)w, (float)h, pos, 0xFF000000 | (rgb2 & 0xFFFFFF), 0xFF000000 | (rgb & 0xFFFFFF), 0xFF000000 | (*slider_mask & 0xFFFFFF), true);
	else if (tomb4.bar_mode == BAR_MODE_CUSTOM)
		DoBarGame(x, y, w, h, pos, 0xFF000000 | (rgb2 & 0xFFFFFF), 0xFF000000 | (rgb & 0xFFFFFF), 1);
	else
		DoBar(x, y, w, h, pos, 0xFF000000 | (rgb2 & 0xFFFFFF), 0xFF000000 | (rgb & 0xFFFFFF), 1);
}

void S_DrawDashBar(int32_t pos) {
	int32_t x = 0;
	int32_t y = 0;
	int32_t w = 0;
	int32_t h = 0;

	if (!gfCurrentLevel)
		return;

	w = BarScale(150);
	h = BarScale(6);

	if (tomb4.bars_pos == BARS_POS_ORIGINAL) { //original
		x = phd_winwidth - w - BarScale(8);
		y = BarScale(8);
	} else if (tomb4.bars_pos == BARS_POS_IMPROVED) { //improved
		x = phd_winwidth - w - BarScale(8);
		y = BarScale(25);
	} else if (tomb4.bars_pos == BARS_POS_PSX) { //psx
		x = BarScale(36);
		x = phd_winwidth - w - x;
		y = BarScale(68);
	} else if (tomb4.bars_pos == BARS_POS_CUSTOM) { //custom
		// As the game has it (log 986): the SPRINT bar's own record, else the
		// exe's place. Until log 986 this mirrored the health bar's record
		// across the screen - The Cursed Conundrum's sprint bar (460, 90)
		// came out at the top LEFT, at the health bar's height.
		const MOD_LEVEL_BAR_INFO* sprint = &get_game_mod_level_bars_info(gfCurrentLevel)->sprint_bar;

		w = BarScale(sprint->width);
		h = GetRenderScaleHeight(sprint->height) / 2;   // SizeY scales by H/480 in the exe's DoBar, not by the width
		x = sprint->stock_x ? StockRightBarX() : BarScale(sprint->x);
		y = sprint->stock_y ? (font_height >> 2) : BarOrgYPixels(sprint->y);
	}

	if (tomb4.bar_mode == BAR_MODE_IMPROVED)
		S_DoTR5Bar(x, y, w, h, pos, 0xA0A000, 0x00A000, 1);
	else if (tomb4.bar_mode == BAR_MODE_PSX)
		S_DrawGouraudBar(x, y, w, h, pos, &dashBarColourSet, 1);
	else if (tomb4.bar_mode == BAR_MODE_CUSTOM) {
		MOD_LEVEL_BAR_INFO* bar_info = &get_game_mod_level_bars_info(gfCurrentLevel)->sprint_bar;
		DrawEngineBar(x, y, w, h, pos, bar_info, bar_info, NGFlepExePatches()->bar_colour_dash, 0, 1, false, 1);
	} else
		DoBar(x, y, w, h, pos, 0xFF000000, 0xFF00FF00, 1);
}

void S_DrawEnemyBar(int32_t pos) {
	int32_t x = 0;
	int32_t y = 0;
	int32_t w = 0;
	int32_t h = 0;

	if (BinocularRange) {
		S_DrawEnemyBar2(pos);
		return;
	}

	w = BarScale(150);
	h = BarScale(6);

	if (tomb4.bars_pos == BARS_POS_ORIGINAL || tomb4.bars_pos == BARS_POS_IMPROVED) { //original or improved
		x = BarScale(8);
		y = BarScale(25);
	} else if (tomb4.bars_pos == BARS_POS_PSX) { //psx
		x = BarScale(36);
		x = phd_winwidth - w - x;
		y = BarScale(93);
	} else if (tomb4.bars_pos == BARS_POS_CUSTOM) { //custom
		MOD_LEVEL_BARS_INFO* bars_info = get_game_mod_level_bars_info(gfCurrentLevel);

		w = BarScale(bars_info->enemy_bar.width);
		h = GetRenderScaleHeight(bars_info->enemy_bar.height) / 2;   // SizeY scales by H/480 in the exe's DoBar, not by the width
		x = BarScale(bars_info->enemy_bar.x);
		y = BarScale(bars_info->enemy_bar.y);
	}

	if (tomb4.bar_mode == BAR_MODE_PSX)
		S_DrawGouraudBar(x, y, w, h, pos, &enemyBarColourSet, 1);
	else if (tomb4.bar_mode == BAR_MODE_IMPROVED)
		S_DoTR5Bar(x, y, w, h, pos, 0xA00000, 0xA0A000, 1);
	else if (tomb4.bar_mode == BAR_MODE_CUSTOM) {
		MOD_LEVEL_BAR_INFO* bar_info = &get_game_mod_level_bars_info(gfCurrentLevel)->enemy_bar;
		DrawEngineBar(x, y, w, h, pos, bar_info, bar_info, ENEMY_BAR_PAIR, 0, 1);
	} else
		DoBar(x, y, w, h, pos, 0xFF000000, 0xFFFFA000, 1);
}

// The slider with no colours and nothing filled, as TREP's screens use it for a panel (log 1300): black in a white line.
// x, w in 640ths of the width, h in 480ths of the height, as DoSlider takes them; y in pixels.
void DrawPlainPanel(float x, float y, float w, float h) {
	const float sx = (float)phd_winwidth / 640.0F, sy = (float)phd_winheight / 480.0F;
	DrawSliderQuads(floorf(x * sx), y, floorf(w * sx), floorf(floorf(h / 2.0F) * sy), 0, 0, 0, 0, true);
}

void DoSlider(int32_t x, int32_t y, int32_t width, int32_t height, int32_t pos, int32_t c1, int32_t c2, int32_t c3) {
	DrawSliderQuads((float)x * (float)phd_winxmax / 640.0F, (float)y, (float)GetFixedScale(width), (float)GetFixedScale(height >> 1), pos, c1, c2, c3, true);
}

void S_InitLoadBar(int32_t maxpos) {
	loadbar_pos = 0;
	loadbar_maxpos = maxpos;
}

// Draw the loading bar at a given fill (0..100) into the CURRENT poly list -
// no scene setup, no present. This is the whole visual (TR4/TR5 geometry, the
// bar-mode style, and any per-level custom colours); it is split out of
// S_LoadBar so RenderLoadPic can draw the bar on the load-camera screen it
// actually presents. (S_LoadBar itself runs on the level-loading thread, which
// never presents on this port, so the bar was drawn but never seen - the reason
// the loading screen showed only the backdrop. See docs/port-changes.md.)
//
// `level` is the level the bar is for - the one being LOADED, which on the loading
// screen is not yet gfCurrentLevel (log 1034; NGPublishLoadingBar makes its record
// ready).
void S_DrawLoadBar(int32_t pos, int32_t level) {
	int32_t x, y, w, h;

	if (level < 0 || level >= MOD_LEVEL_COUNT)
		level = gfCurrentLevel;

	if (pos < 0)
		pos = 0;
	if (pos > 100)
		pos = 100;

	if (tomb4.tr5_loadbar) {
		x = GetFixedScale(170);
		w = phd_winwidth - (x << 1);
		h = GetFixedScale(5);
		y = phd_winheight - h - GetFixedScale(20);

		if (tomb4.bar_mode == BAR_MODE_CUSTOM) {
			MOD_LEVEL_BAR_INFO* bar_info = &get_game_mod_level_bars_info(level)->loading_bar;
			DrawEngineBar(x, y, w, h, pos, bar_info, bar_info, NGFlepExePatches()->bar_colour_load, 0, 0, true);
		} else if (tomb4.bar_mode == BAR_MODE_PSX)
			S_DrawGouraudBar(x, y, w, h, pos, &loadBarColourSet, 0);
		else if (tomb4.bar_mode == BAR_MODE_IMPROVED)
			S_DoTR5Bar(x, y, w, h, pos, 0x0000A0, 0x0000F0, 0);
		else
			DoBar(x, y, w, h, pos, 0xFF000000, 0xFF9F1F80, 0);
	} else {
		if (tomb4.bars_pos == BARS_POS_CUSTOM) {
			// As the game has it (log 1005): tomb4.exe 0x47B680..0x47B69A calls
			// DoBar(20, phd_winymax - font_height, 600, 15, ...) - x and the
			// width in 640-units, y in PIXELS, and DoBar halves SizeY and
			// scales the half by H / 480 (two rows of it). AoD Redux' exe
			// pushes 20 for SizeY (0x47B68E; its manifest's `height`); TRNG
			// writes a CUST_BAR's SizeX / SizeY over those operands and its
			// patch 0xBA swaps in OrgX / OrgYUpdated where the record sets them
			// (Paolone's Patch_BA). Until log 1005 the port drew upstream's bar
			// (the branch below) in every game: 21 pixels lower and 30 wider
			// than the exe's at 1920 x 1080, and 15 tall in Redux.
			// DoBar's own arithmetic (x (W - 1) / 640, x (H - 1) / 480,
			// truncated - 0x47AFD7 / 0x47B01C, _ftol), as in
			// S_DrawNGParallelBarCharge: the rounding scale helpers made
			// Redux' bar 2 pixels taller than the exe's at 1080 lines.
			const MOD_LEVEL_BAR_INFO* load = &get_game_mod_level_bars_info(level)->loading_bar;
			const int32_t size_x = load->width ? (int32_t)load->width : 600;
			const int32_t size_y = load->height ? (int32_t)load->height : 15;
			const int32_t cord_x = load->stock_x ? 20 : (int32_t)load->x;

			x = cord_x * phd_winxmax / 640;
			w = size_x * phd_winxmax / 640;
			h = (size_y >> 1) * phd_winymax / 480;
			y = load->stock_y ? phd_winymax - font_height : BarOrgYPixels(load->y);
		} else {
			x = GetFixedScale(20);
			w = phd_winwidth - (x << 1);
			h = GetFixedScale(7);
			y = phd_winheight - h - GetFixedScale(20);
		}

		if (tomb4.bar_mode == BAR_MODE_CUSTOM) {
			MOD_LEVEL_BAR_INFO* bar_info = &get_game_mod_level_bars_info(level)->loading_bar;
			DrawEngineBar(x, y, w, h, pos, bar_info, bar_info, NGFlepExePatches()->bar_colour_load, 0, 0, true);
		} else if (tomb4.bar_mode == BAR_MODE_PSX)
			S_DrawGouraudBar(x, y, w, h, pos, &loadBarColourSet, 0);
		else if (tomb4.bar_mode == BAR_MODE_IMPROVED)
			S_DoTR5Bar(x, y, w, h, pos, 0xFF7F007F, 0xFF007F7F, 0);
		else
			DoBar(x, y, w, h, pos, 0xFF000000, 0xFF9F1F80, 0);
	}
}

void S_LoadBar() {
	if (gfCurrentLevel || App.dx.Flags & DXF_HWR) {
		_BeginScene();
		InitBuckets();
		InitialiseSortList();
		loadbar_pos += 100 / loadbar_maxpos;
		S_DrawLoadBar((int32_t)loadbar_pos, gfCurrentLevel);
	}
}

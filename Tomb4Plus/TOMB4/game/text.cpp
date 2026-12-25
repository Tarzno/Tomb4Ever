#include "../tomb4/pch.h"
#include "text.h"
#include "trng/trng_default_font.h"
#include "trng/trng_font.h"
#include "trng/trng_script_parser.h"
#include "trng/trng_flep_patches.h"
#include "../specific/polyinsert.h"
#include "../specific/specificfx.h"
#include "../specific/texture.h"
#include "../specific/3dmath.h"
#include "../specific/function_stubs.h"
#include "../specific/gamemain.h"
#include "../specific/function_table.h"
#include "../tomb4/mod_config.h"
#include "gameflow.h"

int32_t stash_font_height;
int32_t smol_font_height;
int32_t savegame_font_height;
int32_t small_font;
float small_font_factor = 0.75F;   // the title menu of The Jerusalem Project has its own (log 1300)
int32_t font_height;
int32_t GnFrameCounter;

static CVECTOR FontShades[10][32];
static uint8_t ScaleFlag;

// What a code of the accent table with no letter advances the pen by: the
// width of the "glyph" the exe reads in front of its table (0x4ACD88).
#define ACCENT_BLANK_ADVANCE 3

int8_t AccentTable[46][2] = {
	{'{', ' '},
	{'u', '^'},
	{'e', '\\'},
	{'a', ']'},
	{'a', '^'},
	{'a', '['},
	{'a', '\\'},
	{'{', ' '},
	{'e', ']'},
	{'e', '^'},
	{'e', '['},
	{'|', '^'},
	{'|', ']'},
	{'|', '['},
	{'A', '^'},
	{'A', ']'},
	{'E', '\\'},
	{' ', ' '},
	{' ', ' '},
	{'o', ']'},
	{'o', '^'},
	{'o', '['},
	{'u', ']'},
	{'u', '['},
	{'y', '^'},
	{'O', '^'},
	{'U', '^'},
	{' ', ' '},
	{'O', '\\'},
	{' ', ' '},
	{' ', ' '},
	{' ', ' '},
	{'a', '\\'},
	{'|', '\\'},
	{'o', '\\'},
	{'u', '\\'},
	{'n', '_'},
	{'N', '_'},
	{' ', ' '},
	{' ', ' '},
	{'}', ' '},
	{' ', ' '},
	{' ', ' '},
	{' ', ' '},
	{' ', ' '},
	{'~', ' '}
};

int32_t custom_glyph_scale_width = 512;
int32_t custom_glyph_scale_height = 240;

#pragma warning(push)
#pragma warning(disable : 4838)
#pragma warning(disable : 4309)
static CVECTOR ShadeFromTo[10][2] = {
	{ {(int8_t)128, (int8_t)128, (int8_t)128, 0}, {(int8_t)128, (int8_t)128, (int8_t)128, 0} },
	{ {(int8_t)128, (int8_t)128, (int8_t)128, 0}, {(int8_t)128, (int8_t)128, (int8_t)128, 0} },
	{ {(int8_t)128, (int8_t)128, (int8_t)128, 0}, {(int8_t)128, (int8_t)128, (int8_t)128, 0} },
	{ {(int8_t)128, 0, 0, 0}, {64, 0, 0, 0} },
	{ {0, 0, (int8_t)160, 0}, {0, 0, 80, 0} },
	{ {(int8_t)128, (int8_t)128, (int8_t)128, 0}, {16, 16, 16, 0} },
	{ {(int8_t)192, (int8_t)128, 64, 0}, {64, 16, 0, 0} },
	{ {16, 16, 16, 0}, {(int8_t)128, (int8_t)128, (int8_t)128, 0} },
	{ {(int8_t)224, (int8_t)192, 0, 0}, {64, 32, 0, 0} },
	// Slot 9: NG-extra subtitle text (narration/dialogue - flip 64/363/etc,
	// see gameflow.cpp). Unused elsewhere in the engine (not overwritten by
	// InitFont() from any game_mod_config.json field, unlike slots
	// 2/5/6/8), so it's free to dedicate to a fixed warm yellow-orange
	// matching the reference TRNG engine's narration subtitle color (this
	// level's own script data has no clean per-line RGB value to read
	// instead).
	{ {(int8_t)224, (int8_t)176, 64, 0}, {96, 48, 0, 0} },
};
#pragma warning(pop)

static CHARDEF CharDef[CHAR_TABLE_COUNT];

// See text.h (PrintNoAccentMarksScope).
bool print_no_accent_marks = false;

// CharDef index for a character code, or -1 when the level's 106-entry table has
// no glyph for it.
//
// The two indexing rules below are stock tomb4's (`s + 74` for a control code,
// `s - '!'` otherwise, with 128-173 routed through AccentTable first), and
// neither is bounded: a latin-1 byte above 173 - an accented capital in a level
// string, say - indexes past the end of the table and reads whatever follows it
// as a glyph. Nothing hit that until the TrueType renderer started handing
// non-ASCII strings back to this path.
static int32_t CharDefIndex(int32_t s) {
	const int32_t index = (s < ' ') ? s + 74 : s - '!';
	return (index >= 0 && index < CHAR_TABLE_COUNT) ? index : -1;
}


// Recomputes FontShades[i][0..31] (the 16-step main->fade gradient, each
// step split into (color,specular) via CalcColorSplit - same pipeline the
// TL vertex color/specular split uses everywhere else in this engine) from
// ShadeFromTo[i]'s current main/fade CVECTORs. Extracted out of InitFont's
// own init loop so a shade slot can also be retinted on demand at runtime
// (see SetNGSubtitleFontColor) without re-running the whole font setup.
static void ComputeFontShadeGradient(int32_t i) {
	GFXTLVERTEX v;
	uint16_t r, g, b;
	uint8_t fr = ShadeFromTo[i][0].r;
	uint8_t fg = ShadeFromTo[i][0].g;
	uint8_t fb = ShadeFromTo[i][0].b;
	uint8_t tr = ShadeFromTo[i][1].r;
	uint8_t tg = ShadeFromTo[i][1].g;
	uint8_t tb = ShadeFromTo[i][1].b;

	for (int32_t j = 0; j < 16; j++) {
		r = ((tr * j) >> 4) + ((fr * (16 - j)) >> 4);
		g = ((tg * j) >> 4) + ((fg * (16 - j)) >> 4);
		b = ((tb * j) >> 4) + ((fb * (16 - j)) >> 4);

		if (r > 255)
			r = 255;

		if (g > 255)
			g = 255;

		if (b > 255)
			b = 255;

		CalcColorSplit(RGBONLY(b, g, r), &v.color);

		r = CLRR(v.color);
		g = CLRG(v.color);
		b = CLRB(v.color);
		FontShades[i][j << 1].r = (uint8_t)r;
		FontShades[i][j << 1].g = (uint8_t)g;
		FontShades[i][j << 1].b = (uint8_t)b;
		FontShades[i][j << 1].a = (uint8_t)0xFF;

		r = CLRR(v.specular);
		g = CLRG(v.specular);
		b = CLRB(v.specular);
		FontShades[i][(j << 1) + 1].r = (uint8_t)r;
		FontShades[i][(j << 1) + 1].g = (uint8_t)g;
		FontShades[i][(j << 1) + 1].b = (uint8_t)b;
		FontShades[i][(j << 1) + 1].a = (uint8_t)0xFF;
	}
}

// Retints FontShades slot 9 (the classic-font color reserved for TRNG
// NG-extra narration/subtitle text - see ShadeFromTo[9]'s own comment) to a
// specific 24-bit RGB, e.g. a PARAM_PRINT_TEXT record's own CL_-resolved
// color, instead of the fixed tuned default. Called per-line, right before
// drawing that line, since this classic-font pipeline has no per-call RGB
// parameter of its own - only a palette index into this shared slot table.
// Derives a darker "fade"/shadow tone from the same color (PARAM_PRINT_TEXT
// has no separate shadow color field), matching the proportion every other
// hand-authored ShadeFromTo entry in this table uses (fade approx. 40% of
// main).
//
// Deliberately does NOT go through ComputeFontShadeGradient/CalcColorSplit
// like every other slot - confirmed via an actual Metal GPU capture
// (2026-07-25) that doing so silently washes bright/saturated colors out
// toward white. CalcColorSplit's "double channels at/below half
// brightness, clamp brighter ones to 255 with the overflow shunted into
// .specular" trick is built for this engine's real 3D-lit geometry shader,
// which ADDS .specular back onto .color to recover the overflow. This
// classic-font shader (fs_vtl_tex_alpha_clipped_point/filter) never does
// that: it uses .color as a plain multiplicative texture tint, and
// separately repurposes .specular's ALPHA channel alone as an unrelated
// volumetric-fog blend factor. Every channel above half brightness was
// therefore clamped to 255 with its overflow going nowhere - e.g. a
// warm gold (224,176,64) rendered as (255,255,128), a washed-out pale
// yellow, regardless of the real input. Storing the RGB directly (still
// clamped to 255, just never doubled) and zeroing .specular's RGB (so the
// fog-mix term it now only gates via .a contributes nothing extra) fixes
// this without touching the shared gradient helper every other slot still
// relies on.
void SetNGSubtitleFontColor(uint32_t rgb_color) {
	uint8_t main_r = (uint8_t)((rgb_color >> 16) & 0xFF);
	uint8_t main_g = (uint8_t)((rgb_color >> 8) & 0xFF);
	uint8_t main_b = (uint8_t)(rgb_color & 0xFF);
	uint8_t fade_r = (uint8_t)((main_r * 2) / 5);
	uint8_t fade_g = (uint8_t)((main_g * 2) / 5);
	uint8_t fade_b = (uint8_t)((main_b * 2) / 5);

	for (int32_t j = 0; j < 16; j++) {
		uint16_t r = ((fade_r * j) >> 4) + ((main_r * (16 - j)) >> 4);
		uint16_t g = ((fade_g * j) >> 4) + ((main_g * (16 - j)) >> 4);
		uint16_t b = ((fade_b * j) >> 4) + ((main_b * (16 - j)) >> 4);

		if (r > 255) r = 255;
		if (g > 255) g = 255;
		if (b > 255) b = 255;

		// Stored STRAIGHT. An earlier version swapped r/b here, reasoning
		// from InitFont just below, which puts a packed colour's HIGH byte
		// into .b and its LOW byte into .r - so the struct looked like it
		// wanted BGR. That inference was wrong: InitFont's source is
		// mod_config's own colour, which is BGR-packed, so its apparent
		// swap is really just unpacking BGR into straight RGB fields.
		//
		// This function takes a true 0xRRGGBB (NGResolveClColor's output),
		// so swapping here inverts it. Settled by direct A/B on screen
		// (2026-08-02): CL_RED = 0x00DC2828 rendered BLUE with the swap and
		// RED without it. The swap also mis-coloured the NG subtitle
		// classic-font fallback, which shares this slot - that path is only
		// reached by a string the TrueType renderer declines, which is why
		// it went unnoticed.
		FontShades[9][j << 1].r = (uint8_t)r;
		FontShades[9][j << 1].g = (uint8_t)g;
		FontShades[9][j << 1].b = (uint8_t)b;
		FontShades[9][j << 1].a = (uint8_t)0xFF;

		FontShades[9][(j << 1) + 1].r = 0;
		FontShades[9][(j << 1) + 1].g = 0;
		FontShades[9][(j << 1) + 1].b = 0;
		FontShades[9][(j << 1) + 1].a = (uint8_t)0xFF;
	}
}

uint32_t NGSubtitleFontColorNow() {
	const CVECTOR &c = FontShades[9][0];
	return (uint32_t)(uint8_t)c.r << 16 | (uint32_t)(uint8_t)c.g << 8 | (uint32_t)(uint8_t)c.b;
}

void InitFont() {
	NGDefaultWindowsFontLevelStart((int32_t)gfCurrentLevel);

	MOD_LEVEL_FONT_INFO *font_info = get_game_mod_level_font_info(gfCurrentLevel);

	custom_glyph_scale_width = font_info->custom_glyph_scale_width;
	custom_glyph_scale_height = font_info->custom_glyph_scale_height;

	// Main font colour
	ShadeFromTo[2][0].b = (font_info->main_font_main_color & 0x00ff0000) >> 16;
	ShadeFromTo[2][0].g = (font_info->main_font_main_color & 0x0000ff00) >> 8;
	ShadeFromTo[2][0].r = (font_info->main_font_main_color & 0x000000ff);
	ShadeFromTo[2][1].b = (font_info->main_font_fade_color & 0x00ff0000) >> 16;
	ShadeFromTo[2][1].g = (font_info->main_font_fade_color & 0x0000ff00) >> 8;
	ShadeFromTo[2][1].r = (font_info->main_font_fade_color & 0x000000ff);

	// Option item colour
	ShadeFromTo[5][0].b = (font_info->inventory_item_font_main_color & 0x00ff0000) >> 16;
	ShadeFromTo[5][0].g = (font_info->inventory_item_font_main_color & 0x0000ff00) >> 8;
	ShadeFromTo[5][0].r = (font_info->inventory_item_font_main_color & 0x000000ff);
	ShadeFromTo[5][1].b = (font_info->inventory_item_font_fade_color & 0x00ff0000) >> 16;
	ShadeFromTo[5][1].g = (font_info->inventory_item_font_fade_color & 0x0000ff00) >> 8;
	ShadeFromTo[5][1].r = (font_info->inventory_item_font_fade_color & 0x000000ff);

	// Option title colour
	ShadeFromTo[6][0].b = (font_info->options_title_font_main_color & 0x00ff0000) >> 16;
	ShadeFromTo[6][0].g = (font_info->options_title_font_main_color & 0x0000ff00) >> 8;
	ShadeFromTo[6][0].r = (font_info->options_title_font_main_color & 0x000000ff);
	ShadeFromTo[6][1].b = (font_info->options_title_font_fade_color & 0x00ff0000) >> 16;
	ShadeFromTo[6][1].g = (font_info->options_title_font_fade_color & 0x0000ff00) >> 8;
	ShadeFromTo[6][1].r = (font_info->options_title_font_fade_color & 0x000000ff);

	// Option title colour
	ShadeFromTo[8][0].b = (font_info->inventory_title_font_main_color & 0x00ff0000) >> 16;
	ShadeFromTo[8][0].g = (font_info->inventory_title_font_main_color & 0x0000ff00) >> 8;
	ShadeFromTo[8][0].r = (font_info->inventory_title_font_main_color & 0x000000ff);
	ShadeFromTo[8][1].b = (font_info->inventory_title_font_fade_color & 0x00ff0000) >> 16;
	ShadeFromTo[8][1].g = (font_info->inventory_title_font_fade_color & 0x0000ff00) >> 8;
	ShadeFromTo[8][1].r = (font_info->inventory_title_font_fade_color & 0x000000ff);

	memcpy(CharDef, font_info->custom_font_table, sizeof(CHARDEF) * CHAR_TABLE_COUNT);

	// A game can repaint tomb4's whole classic-text palette through FLEP: the
	// exe's `VetColoriFont` table (VA 0x4ADEE8) is ten {main, border} colour
	// pairs, one pair per PrintString colour index, and a patched patches.bin
	// carries the author's replacements. Two installed games do it - Mists of
	// Avalon rewrites 16 of the 20 entries (its inventory-item colour becomes
	// the (100,180,180) turquoise its PDA names are drawn in) and Kitten
	// Adventure 10. This is where those land, AFTER the game_mod_config.json
	// fields above so an explicit mod-config colour still wins.
	//
	// Shade 9 is deliberately excluded: it is not a tomb4 colour at all, it is
	// the slot this port reserves for NG-extra narration/subtitle text (see
	// ShadeFromTo[9]'s comment), and the exe's entries 18/19 would overwrite it
	// with a dark red.
	// The exe's dwords are 0x00BBGGRR - the MIRROR of the 0x00RRGGBB the fields
	// above are packed in (game_mod_config.json's {r,g,b} lands r in bits
	// 16-23), so the two assignments are mirror images of each other. And note
	// what CVECTOR's members mean here: it is declared {b, g, r, a}, but this
	// table's value reaches the vertex through a second swap
	// (ComputeFontShadeGradient's `RGBONLY(b, g, r)` argument order), so it is
	// the `.b` MEMBER that ends up painting RED. Both halves are counter-
	// intuitive and they cancel; get one right and the other wrong and the
	// colour comes out reversed.
	//
	// The check that this is right: MoA's and Kitten Adventure's
	// game_mod_config.json each already carry their patched palette by hand,
	// as plain {r,g,b}, and both agree with what this reads out of their
	// patches.bin to the byte. So this path only matters for a game whose
	// json does NOT carry the palette - it is a safety net, not a correction.
	const NG_FLEP_EXE_PATCHES *flep = NGFlepExePatches();
	if (flep->font_colors_patched) {
		for (int32_t i = 0; i < 9; i++) {
			const uint32_t main_color = flep->font_colors[i * 2];
			const uint32_t fade_color = flep->font_colors[i * 2 + 1];
			ShadeFromTo[i][0].b = (uint8_t)(main_color & 0xff);          // the exe's RED byte
			ShadeFromTo[i][0].g = (uint8_t)((main_color >> 8) & 0xff);
			ShadeFromTo[i][0].r = (uint8_t)((main_color >> 16) & 0xff);  // the exe's BLUE byte
			ShadeFromTo[i][1].b = (uint8_t)(fade_color & 0xff);
			ShadeFromTo[i][1].g = (uint8_t)((fade_color >> 8) & 0xff);
			ShadeFromTo[i][1].r = (uint8_t)((fade_color >> 16) & 0xff);
		}
	}

	int16_t h, w, yoff;

	for (int32_t i = 0; i < 10; i++) {
		ComputeFontShadeGradient(i);
	}

	// Pre-scale CharDef[] in place from the RAW glyph table this call just
	// memcpy'd in - font_info->custom_font_table is always the current
	// level's own unscaled data, so read from it directly rather than from a
	// cached copy. A `static` "already captured the raw table" latch used to
	// live here, meant to survive InitFont() being called again for the SAME
	// level (e.g. a resolution change) without re-deriving raw values from an
	// already-scaled CharDef[]. But the raw source was never CharDef[] to
	// begin with - it's font_info->custom_font_table, re-read fresh on every
	// call regardless - so the cache was both unnecessary AND wrong: being
	// `static`, it populated once for the whole process (whichever level
	// happened to load first) and then silently kept EVERY subsequent
	// level's glyph sizing pinned to that first level's raw metrics, only
	// invisible when a level's own title screen and its gameplay levels
	// share the same custom_font_table.
	for (int32_t i = 0; i < 106; i++) {
		h = int16_t((float)font_info->custom_font_table[i].h * float(phd_winymax / 240.0F));
		w = int16_t((float)font_info->custom_font_table[i].w * float(phd_winxmax / 512.0F));
		yoff = int16_t((float)font_info->custom_font_table[i].y_offset * float(phd_winymax / 240.0F));
		CharDef[i].h = h;
		CharDef[i].w = w;
		CharDef[i].y_offset = yoff;
	}

	if (T4P_GETENV("T4P_DEBUG_FONT_METRICS")) {
		fprintf(stderr, "INITFONT_WINDOW: level=%d phd_winxmax=%d phd_winymax=%d CharDef[52].w(post-scale)=%d CharDef[52].h(post-scale)=%d custom_glyph_scale_width=%d custom_glyph_scale_height=%d\n",
		        (int32_t)gfCurrentLevel, phd_winxmax, phd_winymax, (int32_t)CharDef[52].w, (int32_t)CharDef[52].h,
		        custom_glyph_scale_width, custom_glyph_scale_height);
		fflush(stderr);
	}

	font_height = int32_t(float(phd_winymax * font_info->custom_vertical_spacing));
	stash_font_height = font_height;
	savegame_font_height = int32_t(float(3.0F * phd_winymax / 40.0F));
	// DefaultWindowsFont='s LineSpacing.
	font_height = int32_t((float)font_height * NGDefaultWindowsFontRowFactor());
	stash_font_height = font_height;
	savegame_font_height = int32_t((float)savegame_font_height * NGDefaultWindowsFontRowFactor());
	smol_font_height = int32_t(float(7.0F * phd_winymax / 120.0F));

	// T4P_DEBUG_FONT_METRICS: the level's OWN bitmap-font glyph dimensions, the
	// deterministic source the original engine sizes subtitle/menu text from.
	// Prints the raw (.tr4-authored) glyph heights so the subtitle scale can be
	// derived from the font instead of screenshot-measured.
	if (T4P_GETENV("T4P_DEBUG_FONT_METRICS")) {
		int16_t raw_max_h = 0, scaled_max_h = 0;
		int16_t raw_h_A = font_info->custom_font_table[0].h;   // slot 0 = 'A' in the classic TR font order
		for (int32_t i = 0; i < CHAR_TABLE_COUNT; i++) {
			if (font_info->custom_font_table[i].h > raw_max_h) raw_max_h = font_info->custom_font_table[i].h;
			if (CharDef[i].h > scaled_max_h) scaled_max_h = CharDef[i].h;
		}
		fprintf(stderr, "FONT_METRICS: level=%d winymax=%d glyph_scale_h=%d vspacing=%.4f font_height=%d "
		        "raw_h[A]=%d raw_max_h=%d scaled_CharDef_max_h=%d\n",
		        (int32_t)gfCurrentLevel, phd_winymax, custom_glyph_scale_height,
		        (double)font_info->custom_vertical_spacing, font_height,
		        raw_h_A, raw_max_h, scaled_max_h);
		fflush(stderr);
	}
}

// Vertical extent (in current screen pixels, before any glyph scaling) that
// the current font's glyphs can span within one text row. Used to fit rows
// into tight lists like the savegame screen.
int32_t GetFontGlyphSpan() {
	int32_t span_min = 0;
	int32_t span_max = 1;

	// The level's NG font, when it is the one PrintString will draw with: its
	// glyphs are placed cell-relative (see DrawNGFontChar), so the span is the
	// same expression, scaled the same way (log 590).
	if (ng_font_loaded) {
		for (int32_t c = 0; c < NG_FONT_CHAR_COUNT; c++) {
			const NG_FONT_GLYPH* g = NGFontGlyph(c);
			if (!g)
				continue;
			int32_t top, bottom;
			NGFontGlyphExtent(g, 1.0F, &top, &bottom);
			bottom = top + int32_t(g->h * NGFontScaleHeight());   // the ink alone
			if (top < span_min)
				span_min = top;
			if (bottom > span_max)
				span_max = bottom;
		}
		return span_max - span_min;
	}

	for (int32_t i = 0; i < CHAR_TABLE_COUNT; i++) {
		int32_t top = CharDef[i].y_offset;
		int32_t bottom = CharDef[i].y_offset + CharDef[i].h;

		if (top < span_min)
			span_min = top;

		if (bottom > span_max)
			span_max = bottom;
	}

	return span_max - span_min;
}

void UpdatePulseColour() {
	NGDefaultWindowsFontPulse();

	GFXTLVERTEX v;
	static uint8_t PulseCnt = 0;
	uint8_t c, r, g, b;

	PulseCnt = (PulseCnt + 1) & 0x1F;

	if (PulseCnt > 16)
		c = -PulseCnt;
	else
		c = PulseCnt;

	c <<= 3;
	CalcColorSplit(RGBONLY(c, c, c), &v.color);

	for (int32_t i = 0; i < 16; i++) {
		r = CLRR(v.color);
		g = CLRG(v.color);
		b = CLRB(v.color);
		FontShades[1][i << 1].r = r;
		FontShades[1][i << 1].g = g;
		FontShades[1][i << 1].b = b;

		r = CLRR(v.specular);
		g = CLRG(v.specular);
		b = CLRB(v.specular);
		FontShades[1][(i << 1) + 1].r = r;
		FontShades[1][(i << 1) + 1].g = g;
		FontShades[1][(i << 1) + 1].b = b;
	}
}

// TRNG's string conversion (Tomb_NextGeneration.dll 1.3.0.7, routine 0x100cd594
// through the thunk 0x10002c93, table 0x1016a1b8; the same 256 bytes are in the
// 1.2.2.6 and 1.2.2.7 builds). A TRNG language file holds Windows-1252 text, and
// tomb4's own font has its own codes: 0x80..0xAD are the accented letters of
// AccentTable, 0x14 and 0x18..0x1F the symbol glyphs, and the glyphs at
// { | } ~ are parts of accented letters, not those characters. So TRNG's
// replacements of PrintString (numeric patch 0xC0, 0x100d7279) and
// GetStringLength (0xC2, 0x100d7af9) first run the whole string through this
// table - e-acute 0xE9 becomes 0x82, a curly quote a straight one, { | } become
// ( ! ), the plugin arrow bytes 0x83..0x86 the arrows 0x18..0x1B - and draw the
// result. Two cases are left alone (0x100cd59c, 0x100cd5c3): a level with its
// own font (FONT_GRAPHICS: the byte indexes that font directly) and a script
// that is not a TRNG script.
//
// Nothing below 0x7B changes, so colour codes, tabs and newlines pass through.
// The table is NOT idempotent (0xE9 -> 0x82 -> 0x2C): a string is converted
// once, at the public entry, and the routines below that take a converted
// string must not be handed one twice. The DLL guards the same way, by
// refusing a pointer that already lies in its conversion buffer.
static const uint8_t trng_tomb4_font_codes[256] = {
	0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F,  // 00
	0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F,  // 10
	0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x2B, 0x2C, 0x2D, 0x2E, 0x2F,  // 20
	0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F,  // 30
	0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4A, 0x4B, 0x4C, 0x4D, 0x4E, 0x4F,  // 40
	0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5A, 0x5B, 0x5C, 0x5D, 0x5E, 0x5F,  // 50
	0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x6B, 0x6C, 0x6D, 0x6E, 0x6F,  // 60
	0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7A, 0x28, 0x21, 0x29, 0x5F, 0x1D,  // 70
	0x45, 0x1E, 0x2C, 0x18, 0x19, 0x1A, 0x1B, 0x2B, 0x5D, 0x25, 0x53, 0x3C, 0x45, 0x1F, 0x5A, 0x14,  // 80
	0x1C, 0x27, 0x27, 0x22, 0x22, 0x27, 0x2D, 0x2D, 0x5F, 0x20, 0x73, 0x3E, 0x20, 0x20, 0x7A, 0x79,  // 90
	0xA0, 0xAD, 0x63, 0x45, 0x23, 0x23, 0x21, 0x53, 0x5E, 0x40, 0x20, 0x3C, 0x20, 0x2D, 0x40, 0x2D,  // A0
	0x27, 0x2B, 0x20, 0x20, 0x2C, 0x75, 0x71, 0x27, 0x2C, 0x20, 0x20, 0x3E, 0x20, 0x20, 0x20, 0xA8,  // B0
	0x41, 0x41, 0x8F, 0x8F, 0x8E, 0x8F, 0x45, 0x87, 0x45, 0x90, 0x45, 0x45, 0x49, 0x49, 0x49, 0x49,  // C0
	0x44, 0xA5, 0x9C, 0x9C, 0x99, 0x99, 0x99, 0x78, 0x30, 0x55, 0x55, 0x9A, 0x9A, 0x98, 0x73, 0x42,  // D0
	0x85, 0x86, 0x83, 0x83, 0x84, 0xE5, 0x26, 0x80, 0x8A, 0x82, 0x88, 0x89, 0x8D, 0xA1, 0x8C, 0x8B,  // E0
	0x94, 0xA4, 0x95, 0xA2, 0x93, 0x94, 0x94, 0x2B, 0x30, 0x97, 0xA3, 0x96, 0x81, 0x79, 0x20, 0x98,  // F0
};

static const char* TrngStringForTomb4Font(const char* string) {
	if (!ng_script_is_trng || ng_font_loaded || T4P_GETENV("T4P_DEBUG_NO_STRING_CONVERSION"))
		return string;

	// Most strings are plain ASCII: hand those back untouched.
	const uint8_t* p = (const uint8_t*)string;
	while (*p && trng_tomb4_font_codes[*p] == *p)
		p++;
	if (!*p)
		return string;

	// The DLL's buffer is 0x10000 bytes and unbounded; this one cuts the
	// string there.
	static thread_local char converted[0x10000];
	size_t n = 0;
	for (p = (const uint8_t*)string; *p && n < sizeof(converted) - 1; p++)
		converted[n++] = (char)trng_tomb4_font_codes[*p];
	converted[n] = 0;

	if (T4P_GETENV("T4P_DEBUG_STRING_CONVERSION")) {
		static char last[96];
		if (strncmp(last, string, sizeof(last) - 1) != 0) {
			strncpy(last, string, sizeof(last) - 1);
			fprintf(stderr, "STRING_CONVERSION: \"");
			for (p = (const uint8_t*)string; *p && p - (const uint8_t*)string < 120; p++) {
				if (*p >= 0x20 && *p < 0x7F && trng_tomb4_font_codes[*p] == *p)
					fputc(*p, stderr);
				else if (*p == '\n')
					fputc('/', stderr);
				else
					fprintf(stderr, "<%02X:%02X>", *p, trng_tomb4_font_codes[*p]);
			}
			fprintf(stderr, "\"\n");
			fflush(stderr);
		}
	}
	return converted;
}

// The string is already converted (see TrngStringForTomb4Font).
static int32_t GetConvertedStringLengthScaled(const char* string, int32_t* top, int32_t* bottom, float glyph_scale_width, float glyph_scale_height);

// What TRNG's PrintString adds to every line advance besides tomb4's `bottom - top +
// 2`: half of the 'A''s bottom below the text's y at this text's size (1.3.0.7
// 0x100d74cd, `FixedHeight / 2`, set at the start of every PrintString by 0x100d35a9;
// the same in 1.2.2.6 and 1.2.2.7 - log 1017; log 661 read the routine and missed it).
// 2 pixels or so for tomb4's own font at 480 lines; for a game font whose capitals
// reach below row 32 it is what keeps the lines apart.
int32_t TrngLineExtraPx(float glyph_scale_width, float glyph_scale_height) {
	if (!ng_script_is_trng)
		return 0;
	int32_t top = 0, bottom = 0;
	GetConvertedStringLengthScaled("A", &top, &bottom, glyph_scale_width, glyph_scale_height);
	return bottom >> 1;
}

int32_t GetStringLengthScaled(const char* string, int32_t* top, int32_t* bottom, float glyph_scale_width, float glyph_scale_height) {
	if (NGDefaultWindowsFontActive())
		return NGDefaultWindowsFontLength(string, top, bottom);
	return GetConvertedStringLengthScaled(TrngStringForTomb4Font(string), top, bottom, glyph_scale_width, glyph_scale_height);
}

static int32_t GetConvertedStringLengthScaled(const char* signed_string, int32_t* top, int32_t* bottom, float glyph_scale_width, float glyph_scale_height) {
	// The exe reads a character UNSIGNED (0x462B9B: xor eax,eax / mov al,[ecx]),
	// and so does TRNG's replacement. Read through a plain char* a byte from
	// 0x80 up is negative on this platform, falls out of every test below and
	// is not measured at all - while PrintStringScaled draws it.
	const uint8_t* string = (const uint8_t*)signed_string;
	CHARDEF* def;
	int32_t s, accent, length, lowest, highest;
	// Did anything on this line contribute a vertical extent? The +/-BLOCK_SIZE
	// seeds below are "impossible" starting values that every real glyph
	// overwrites - but a line with NO glyphs (an empty line) leaves them, and
	// PrintStringScaled feeds them straight into `y += bottom - top + 2`. See
	// the clamp at the end of this function.
	bool measured = false;

	s = *string++;
	length = 0;
	accent = 0;
	lowest = -BLOCK_SIZE;
	highest = BLOCK_SIZE;
	bool trng_newline_measured = false;

	while (s) {
		if (trng_newline_measured)
			break;

		// The level font's alias and space records (log 979) - the same mapping
		// as PrintStringScaled, or centred text drifts.
		if (ng_font_loaded) {
			const int32_t drawn = NGFontCharacter(s);
			if (drawn == NG_FONT_DRAW_NOTHING) {
				// TRNG's record for it is all zero: no width either.
				s = *string++;
				continue;
			}
			s = drawn;
		}

		if (s == '\n') {
			if (!ng_script_is_trng)
				break;

			// TRNG's GetStringLength (patch 0xC2, 1.3.0.7 DLL 0x100d7b5c)
			// measures the newline that ends a line AS AN 'o' - its width and
			// its extents - and stops after it. So every line but the last is
			// centred one 'o' wide, and an EMPTY line has an 'o''s height,
			// which is what spaces TRNG's paragraphs (log 661).
			s = 'o';
			trng_newline_measured = true;
		}

		if (s == ' ') {
			length += int32_t((float(phd_winxmax + 1) / 640.0F) * 8.0F);
		} else if (s == '\t') {
			length += 40;
			measured = true;

			if (top) {
				if (highest > -12)
					highest = -12;
			}

			if (bottom) {
				if (lowest < 2)
					lowest = 2;
			}
		} else if (s >= 20) {
			measured = true;

			// Must mirror PrintStringScaled exactly - this is what every
			// centred and right-justified string is positioned by, so a
			// disagreement here shows up as text drifting off its anchor
			// rather than as a wrong width.
			if (const NG_FONT_GLYPH* ng_glyph = NGFontGlyph(s)) {
				if (T4P_GETENV("T4P_DEBUG_STRLEN_TRACE")) {
					fprintf(stderr, "STRLEN_NGFONT: s=%d('%c') glyph->w=%d glyph->h=%d\n",
					        s, (s >= 32 && s < 127) ? (char)s : '?', (int32_t)ng_glyph->w, (int32_t)ng_glyph->h);
					fflush(stderr);
				}
				// TRNG's CHARDEF for the glyph (trng_font.h, log 1017) - the same
				// numbers PrintStringScaled / DrawNGFontChar place it by; these must
				// agree or centred text drifts and anything positioning itself
				// from top/bottom (the ammo counter) lands wrong.
				const int32_t ng_width = NGFontGlyphAdvance(ng_glyph, glyph_scale_width);
				int32_t ng_top, ng_bottom;
				NGFontGlyphExtent(ng_glyph, glyph_scale_height, &ng_top, &ng_bottom);

				length += ScaleFlag ? ng_width - ng_width / 4 : ng_width;

				if (top && ng_top < highest)
					highest = ng_top;

				if (bottom && ng_bottom > lowest)
					lowest = ng_bottom;

				s = *string++;
				continue;
			}

			if (s >= 128 && s <= 173) {
				accent = 1;
				s = AccentTable[s - 128][0];

				if (s == ' ') {
					// See PrintStringScaled: three pixels, nothing drawn.
					length += ACCENT_BLANK_ADVANCE;
					s = *string++;
					continue;
				}
			}

			const int32_t char_def_index = CharDefIndex(s);
			if (char_def_index < 0) {
				// No glyph for this code: contributes no width and no extent,
				// exactly as PrintStringScaled draws none.
				s = *string++;
				continue;
			}
			def = &CharDef[char_def_index];

			float scaled_glypth_width = def->w * glyph_scale_width;
			float scaled_glypth_height = def->h * glyph_scale_height;

			if (ScaleFlag)
				length += int32_t(scaled_glypth_width - scaled_glypth_width / 4);
			else
				length += int32_t(scaled_glypth_width);

			if (T4P_GETENV("T4P_DEBUG_STRLEN_TRACE")) {
				fprintf(stderr, "STRLEN_CHAR: s=%d('%c') idx=%d def->w=%d def->h=%d glyph_scale_w=%.4f ScaleFlag=%d scaled_w=%.3f running_length=%d\n",
				        s, (s >= 32 && s < 127) ? (char)s : '?', (int32_t)(def - CharDef),
				        (int32_t)def->w, (int32_t)def->h, (double)glyph_scale_width, (int32_t)ScaleFlag,
				        (double)scaled_glypth_width, length);
				fflush(stderr);
			}

			int32_t scaled_y_offset = int32_t(def->y_offset * glyph_scale_height);

			if (top) {
				if (scaled_y_offset < highest)
					highest = int32_t(scaled_y_offset);
			}

			if (bottom) {
				if (int32_t(scaled_glypth_height) + scaled_y_offset > lowest)
					lowest = int32_t(scaled_glypth_height) + scaled_y_offset;
			}
		}

		s = *string++;
	}

	// An EMPTY line measured nothing, so highest/lowest are still the seeds
	// (+/-BLOCK_SIZE). tomb4.exe leaves them too (GetStringLength at 0x462b90
	// seeds ebx=0x400 / ebp=0xfffffc00), but it stores them through a SHORT
	// pointer into PrintString's LONG locals, so what the original actually
	// reads back for an empty line is not the value it wrote - undefined
	// behaviour we cannot and should not reproduce. Report a zero extent
	// instead: PrintStringScaled's `y += bottom - top + 2` then advances an
	// empty line by roughly the next line's ascent, which is what the original
	// is observed to do (ABC's "Santa's Diary", whose strings 201/202 both
	// START with a newline - passing the seed through moved the whole block a
	// BLOCK_SIZE off the top of the screen and the text was simply invisible).
	if (!measured) {
		highest = 0;
		lowest = 0;
	}

	if (top) {
		if (accent)
			highest -= 4;

		*top = highest;
	}

	if (bottom)
		*bottom = lowest;

	return length;
}

int32_t GetStringLength(const char* string, int32_t* top, int32_t* bottom) {
	// The unscaled entry is what menus, the inventory and the panels use;
	// TRNG's TextFormat SizeCharacterMenu applies here and nowhere else
	// (log 591). Narration/subtitles and the ammo counter call the Scaled
	// variants with their own sizes.
	float glyph_scale_width = (float)DEFAULT_GLYPH_SCALE_WIDTH / (float)custom_glyph_scale_width * NGMenuSizeScaleW();
	float glyph_scale_height = (float)DEFAULT_GLYPH_SCALE_HEIGHT / (float)custom_glyph_scale_height * NGMenuSizeScaleH();

	return GetStringLengthScaled(string, top, bottom, glyph_scale_width, glyph_scale_height);
}

// A level's own high-resolution font, when it ships one (game/trng/trng_font.cpp).
//
// This is a SEPARATE path rather than a rewrite of the classic one on purpose:
// only 7 of 17 installed levels carry such a font, and two of the ten that do
// not - Mists of Avalon and Kitten Adventure - hand-authored their classic font
// page instead. Anything that changed the classic path would break exactly the
// levels that took the most care over their text.
//
// The size difference: classic glyph sizes are texels at a 512x240 reference,
// these are texels at the font's own reference - 1024x540 in every installed
// font, chosen by its settings word (NGFontReferenceWidth / Height, log 980) -
// so converting to the classic path's units is a straight ratio per axis. The
// vertical ratio is not the horizontal one - 240/540 against 512/1024 - which
// is the font's own authoring, not an error here.
// The vertex colour `fraction` of the way from shade `a` to shade `b` (both packed
// as FontShades holds them), byte by byte - what the rasteriser's own linear
// interpolation reaches at that point of a quad whose ends are `a` and `b`.
static int32_t NGFontShadeBetween(const CVECTOR& a, const CVECTOR& b, float fraction) {
	CVECTOR c;
	c.b = (int8_t)(uint8_t)((float)(uint8_t)a.b + ((float)(uint8_t)b.b - (float)(uint8_t)a.b) * fraction + 0.5F);
	c.g = (int8_t)(uint8_t)((float)(uint8_t)a.g + ((float)(uint8_t)b.g - (float)(uint8_t)a.g) * fraction + 0.5F);
	c.r = (int8_t)(uint8_t)((float)(uint8_t)a.r + ((float)(uint8_t)b.r - (float)(uint8_t)a.r) * fraction + 0.5F);
	c.a = a.a;
	return *(int32_t*)&c;
}

static void DrawNGFontChar(int32_t x, int32_t y, uint16_t col, const NG_FONT_GLYPH* glyph,
                           float glyph_scale_width, float glyph_scale_height) {
	GFXTLVERTEX* v;
	TEXTURESTRUCT tex;
	int32_t tpage, tex_x, tex_y;

	if (!NGFontGlyphTexture(glyph, &tpage, &tex_x, &tex_y)) {
		return;
	}

	// The window ratio against the font's reference (1024x540 unless its
	// settings word says otherwise, log 980), exactly as
	// InitFont bakes phd_winxmax/512 and phd_winymax/240 into every classic
	// CHARDEF (log 587 - the earlier "no extra ratio here" note was calibrated
	// against our own draw, not the original; see trng_font.h). Then the
	// caller's per-string scale on top, as the classic path applies it.
	const float width_scale = NGFontScaleWidth() * glyph_scale_width;
	const float height_scale = NGFontScaleHeight() * glyph_scale_height;

	v = MyVertexBuffer;

	// TRNG's vertical place for the glyph (trng_font.h, log 1017). The quad here is
	// the ink; TRNG's is 3 empty texels larger right and down.
	int32_t y1, y2_unused;
	NGFontGlyphExtent(glyph, glyph_scale_height, &y1, &y2_unused);
	y1 += y + phd_winymin;
	int32_t y2 = y1 + int32_t(glyph->h * height_scale);

	// The save/load list's `small_font`: tomb4 squashes the whole screen-y of
	// every classic glyph by 0.75 (see DrawCharScaled). The NG path skipped it
	// until log 590, so Monastery's list rows stood at full pitch and full
	// height and overlapped.
	if (small_font) {
		y1 = int32_t((float)y1 * small_font_factor);
		y2 = int32_t((float)y2 * small_font_factor);
	}
	const int32_t x1 = x + phd_winxmin;
	const int32_t x2 = x1 + int32_t(glyph->w * width_scale);

	if (T4P_GETENV("T4P_DEBUG_NG_FONT_DRAW")) {
		static int32_t n = 0;
		if (n++ < 8) {
			fprintf(stderr, "NG_FONT_DRAW: glyph %ux%u scale w=%.3f h=%.3f -> quad %dx%d  (winx %d..%d)\n",
			        glyph->w, glyph->h, width_scale, height_scale, x2 - x1, y2 - y1, phd_winxmin, phd_winxmax);
			fflush(stderr);
		}
	}

	setXY4(v, x1, y1, x2, y1, x2, y2, x1, y2, (int32_t)f_mznear, clipflags);

	// Shaded from the colour's shade 1 at the top to its shade 11 at the bottom of
	// TRNG's quad, which reaches 3 texels below the ink - so the ink's own bottom
	// edge, where this quad ends, takes the tone h/(h+3) of the way down (trng_font.h,
	// NG_FONT_TOP_SHADE; log 978). Until log 978 the whole glyph was drawn flat in
	// shade 0: no change for a neutral colour (CL_WHITE's ramp is flat), but Ashes
	// Beyond Time's gold ring title came out one even yellow where the original runs
	// from yellow into orange.
	const int32_t top_shade = NG_FONT_TOP_SHADE;
	const int32_t bottom_shade = ((glyph->flags & 1) && ng_font_flag1_glyphs_flat) ? NG_FONT_TOP_SHADE : NG_FONT_BOTTOM_SHADE;
	// (a flag-1 glyph - a picture - is 2 texels taller than its ink, 0x100b15de)
	const float ink_fraction = float(glyph->h) / float(glyph->h + ((glyph->flags & 1) ? 2 : NG_FONT_QUAD_EXTRA_TEXELS));
	const int32_t top_colour = *(int32_t*)&FontShades[col][2 * top_shade];
	const int32_t top_specular = *(int32_t*)&FontShades[col][2 * top_shade + 1];
	const int32_t bottom_colour = NGFontShadeBetween(FontShades[col][2 * top_shade], FontShades[col][2 * bottom_shade], ink_fraction);
	const int32_t bottom_specular = NGFontShadeBetween(FontShades[col][2 * top_shade + 1], FontShades[col][2 * bottom_shade + 1], ink_fraction);

	v[0].color = top_colour;
	v[1].color = top_colour;
	v[2].color = bottom_colour;
	v[3].color = bottom_colour;
	v[0].specular = top_specular;
	v[1].specular = top_specular;
	v[2].specular = bottom_specular;
	v[3].specular = bottom_specular;

	// Straight texel rect - unlike the classic path, the source extent is not
	// derived from the on-screen size, because for this font they are different
	// things (the artwork is authored at twice the horizontal resolution).
	// The inset is 1/refW on both axes, as TRNG's (log 980).
	const float inset = NGFontTexelInset();
	const float u1 = float(tex_x) * (1.0F / 256.0F) + inset;
	const float v1 = float(tex_y) * (1.0F / 256.0F) + inset;
	const float u2 = float(tex_x + glyph->w) * (1.0F / 256.0F) - inset;
	const float v2 = float(tex_y + glyph->h) * (1.0F / 256.0F) - inset;

	tex.u1 = u1; tex.v1 = v1;
	tex.u2 = u2; tex.v2 = v1;
	tex.u3 = u2; tex.v3 = v2;
	tex.u4 = u1; tex.v4 = v2;

	tex.drawtype = 1;
	tex.tpage = uint16_t(tpage);
	tex.flag = 0;
	nPolyType = 4;
	AddQuadClippedSorted(v, 0, 1, 2, 3, &tex, 0);
}

void DrawCharScaled(int32_t x, int32_t y, uint16_t col, CHARDEF* def, float glyph_scale_width, float glyph_scale_height) {
	GFXTLVERTEX* v;
	TEXTURESTRUCT tex;
	float u1, v1, u2, v2;
	int32_t x1, y1, x2, y2, top, bottom;

	v = MyVertexBuffer;

	y1 = y + phd_winymin + int32_t(def->y_offset * glyph_scale_height);
	y2 = y + phd_winymin + int32_t((def->h * glyph_scale_height) + (def->y_offset * glyph_scale_height));

	if (small_font) {
		y1 = int32_t((float)y1 * small_font_factor);
		y2 = int32_t((float)y2 * small_font_factor);
	}

	x1 = x + phd_winxmin;
	x2 = x1 + int32_t(def->w * glyph_scale_width);
	setXY4(v, x1, y1, x2, y1, x2, y2, x1, y2, (int32_t)f_mznear, clipflags);

	top = *(int32_t*)&FontShades[col][2 * def->top_shade];
	bottom = *(int32_t*)&FontShades[col][2 * def->bottom_shade];
	v[0].color = top;
	v[1].color = top;
	v[2].color = bottom;
	v[3].color = bottom;

	top = *(int32_t*)&FontShades[col][(2 * def->top_shade) + 1];
	bottom = *(int32_t*)&FontShades[col][(2 * def->bottom_shade) + 1];
	v[0].specular = top;
	v[1].specular = top;
	v[2].specular = bottom;
	v[3].specular = bottom;

	u1 = def->u + (1.0F / 512.0F);
	v1 = def->v + (1.0F / 512.0F);
	u2 = 512.0F / float(phd_winxmax + 1) * (float)def->w * (1.0F / 256.0F) + def->u - (1.0F / 512.0F);
	v2 = 240.0F / float(phd_winymax + 1) * (float)def->h * (1.0F / 256.0F) + def->v - (1.0F / 512.0F);
	tex.u1 = u1;
	tex.v1 = v1;
	tex.u2 = u2;
	tex.v2 = v1;
	tex.u3 = u2;
	tex.v3 = v2;
	tex.u4 = u1;
	tex.v4 = v2;

	tex.drawtype = 1;
	tex.tpage = uint16_t(nTextures - 2);
	tex.flag = 0;
	nPolyType = 4;
	AddQuadClippedSorted(v, 0, 1, 2, 3, &tex, 0);
}

void DrawChar(int32_t x, int32_t y, uint16_t col, CHARDEF* def) {
	float glyph_scale_width = (float)DEFAULT_GLYPH_SCALE_WIDTH / (float)custom_glyph_scale_width;
	float glyph_scale_height = (float)DEFAULT_GLYPH_SCALE_HEIGHT / (float)custom_glyph_scale_height;

	DrawCharScaled(x, y, col, def, glyph_scale_width, glyph_scale_height);
}

void PrintStringScaled(int32_t x, int32_t y, uint8_t col, const char* string, uint16_t flags, float glyph_scale_width, float glyph_scale_height) {
	CHARDEF* def;
	CHARDEF* accent;
	int32_t x2, bottom, l, top, bottom2;
	uint8_t s;

	// TEMP DEBUG (text-scrambling repro): catch-all trace of every string
	// actually submitted to the classic font renderer, regardless of which
	// higher-level system (subtitle, legend, examine prompt, HUD toast, ...)
	// produced it - logs only on change to avoid spamming once per frame
	// while the same line is held on screen.
	if (T4P_GETENV("T4P_DEBUG_PRINTSTRING_TRACE")) {
		static char last_string[256] = {0};
		if (strncmp(last_string, string, sizeof(last_string) - 1) != 0) {
			strncpy(last_string, string, sizeof(last_string) - 1);
			fprintf(stderr, "PRINTSTRING_TRACE: x=%d y=%d col=%u flags=%#x text=\"%s\"\n", x, y, col, flags, string);
			fflush(stderr);
		}
	}

	// The exe's 0x10; in a TRNG game the print block's blink speed, which
	// TRNG's patch at 1.3.0.7 0x100d731e puts in its place (log 1221).
	if (flags & FF_BLINK && GnFrameCounter & NGPrintStringBlinkMask())
		return;

	// DefaultWindowsFont=: the text as it stands in the language file, in that font.
	if (NGDefaultWindowsFontPrint(x, y, col, string, flags))
		return;

	// TRNG converts the string once, here; everything below - the measuring
	// included - works on the converted bytes.
	string = TrngStringForTomb4Font(string);

	ScaleFlag = (flags & FF_SMALL) != 0;
	x2 = GetConvertedStringLengthScaled(string, 0, &bottom, glyph_scale_width, glyph_scale_height);

	if (flags & FF_CENTER)
		x2 = x - (x2 >> 1);
	else if (flags & FF_RJUSTIFY)
		x2 = x - x2;
	else
		x2 = x;

	s = *string++;

	while (s) {
		// What the level's font draws for this character: an alias record's
		// target (a curly quote as the font's straight one), a space record as a
		// space - see NGFontCharacter (log 979). Until then these fell through to
		// the stock AccentTable below: 0x92 (') as a blank 3-pixel gap, and
		// 0x93 / 0x94 (" ") as the stock font's 'ô' / 'ö', 0x96 (-) as 'û', 0xa0
		// (no-break space) as 'á'.
		if (ng_font_loaded) {
			const int32_t drawn = NGFontCharacter(s);
			if (drawn == NG_FONT_DRAW_NOTHING) {
				s = *string++;
				continue;
			}
			s = (uint8_t)drawn;
		}

		if (s == '\n') {
			// TRNG's PrintString (patch 0xC0, 1.3.0.7 DLL 0x100d745d) drops the
			// exe's blank-line case (`y += 16` raw pixels, 0x462D9F): every
			// newline advances by the NEXT line's measured extent, and an empty
			// line measures as an 'o' (see GetStringLengthScaled). A trailing
			// newline is measured from the newline itself (0x100d747e).
			if (*string == '\n' && !ng_script_is_trng) {
				bottom = 0;
				y += 16;
			} else {
				const char *next_line = (ng_script_is_trng && *string == 0) ? string - 1 : string;
				l = GetConvertedStringLengthScaled(next_line, &top, &bottom2, glyph_scale_width, glyph_scale_height);

				if (flags & FF_CENTER)
					x2 = x - (l >> 1);
				else if (flags & FF_RJUSTIFY)
					x2 = x - l;
				else
					x2 = x;

				y += bottom - top + 2 + TrngLineExtraPx(glyph_scale_width, glyph_scale_height);
				bottom = bottom2;
			}

			s = *string++;
			continue;
		}

		if (s == ' ') {
			if (ScaleFlag)
				x2 += 6;
			else
				x2 += int32_t(float(phd_winxmax + 1) / 640.0F * 8.0F);

			s = *string++;
			continue;
		}

		if (s == '\t') {
			x2 += 40;
			s = *string++;
			continue;
		}

		if (s < 20) {
			col = s - 1;
			s = *string++;
			continue;
		}

		// The level's own high-resolution font, if it has one. Indexed by the
		// raw character code, so it covers the accented range directly and
		// needs none of the AccentTable compositing below.
		if (const NG_FONT_GLYPH* ng_glyph = NGFontGlyph(s)) {
			DrawNGFontChar(x2, y, col, ng_glyph, glyph_scale_width, glyph_scale_height);

			const int32_t ng_width = NGFontGlyphAdvance(ng_glyph, glyph_scale_width);
			x2 += ScaleFlag ? ng_width - ng_width / 4 : ng_width;
			s = *string++;
			continue;
		}

		if (s >= 128 && s <= 173) {
			if (AccentTable[s - 128][0] == ' ') {
				// A code with no letter (fourteen of the 46). The exe indexes
				// its glyph table with ' ' - '!' = -1 and reads the 16 bytes in
				// front of it (0x4ACD88): a glyph 3 wide and 0 high - nothing
				// to see, three pixels of advance. Here that index would read
				// whatever the compiler put in front of CharDef.
				x2 += ACCENT_BLANK_ADVANCE;
				s = *string++;
				continue;
			}

			def = &CharDef[AccentTable[s - 128][0] - '!'];
			accent = &CharDef[AccentTable[s - 128][1] - '!'];
			DrawCharScaled(x2, y, col, def, glyph_scale_width, glyph_scale_height);

			// The mark sits over the middle of the letter AS DRAWN: TRNG's
			// PrintString (DLL 0x100d7620..0x100d766c) puts the letter's width
			// and y offset through its size transforms first and then takes
			// w / 2 + x - 3. With the letter's unscaled numbers the mark lands
			// beside the line whenever the string is not drawn at 1.0 - a
			// level with its own glyph reference, any smaller text.
			//
			// With TRNG's size bit 0x40 the mark is left out (0x100d763d).
			if (AccentTable[s - 128][1] != ' ' && !print_no_accent_marks)
				DrawCharScaled(int32_t(def->w * glyph_scale_width) / 2 + x2 - 3, y + int32_t(def->y_offset * glyph_scale_height),
				               col, accent, glyph_scale_width, glyph_scale_height);
		} else {
			const int32_t char_def_index = CharDefIndex(s);
			if (char_def_index < 0) {
				// See CharDefIndex: no glyph, so draw nothing and do not move
				// the pen. GetStringLengthScaled skips the same characters, so
				// centring stays in step with what is drawn.
				s = *string++;
				continue;
			}

			def = &CharDef[char_def_index];
			DrawCharScaled(x2, y, col, def, glyph_scale_width, glyph_scale_height);
		}

		float scaled_glypth_width = def->w * glyph_scale_width;

		if (ScaleFlag)
			x2 += int32_t(scaled_glypth_width - scaled_glypth_width / 4);
		else
			x2 += int32_t(scaled_glypth_width);

		s = *string++;
	}

	ScaleFlag = 0;
}

void PrintString(int32_t x, int32_t y, uint8_t col, const char* string, uint16_t flags) {
	// See GetStringLength: TextFormat's SizeCharacterMenu lives on this entry.
	const float glyph_scale_width = (float)DEFAULT_GLYPH_SCALE_WIDTH / (float)custom_glyph_scale_width * NGMenuSizeScaleW();
	const float glyph_scale_height = (float)DEFAULT_GLYPH_SCALE_HEIGHT / (float)custom_glyph_scale_height * NGMenuSizeScaleH();

	PrintStringScaled(x, y, col, string, flags, glyph_scale_width, glyph_scale_height);
}

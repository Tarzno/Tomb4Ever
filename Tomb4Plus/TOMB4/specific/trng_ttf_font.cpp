#include "../tomb4/pch.h"
#include "trng_ttf_font.h"
#include "trng_unicode_text.h"

#include <vector>
#include <string>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <algorithm>

#include "texture.h"
#include "function_table.h"
#include "3dmath.h"
#include "gamemain.h"
#include "bgfx.h"
#include "dxshell.h"
#include "specificfx.h"
#include "function_stubs.h"
#include "polyinsert.h"
#include "output.h"   // GlobalAlpha - the screen-fade alpha the vertex colour carries
#include "../tomb4/mod_config.h"   // narration_ttf_font override
#include "../game/gameflow.h"      // gfCurrentLevel
#include "../game/trng/trng_script_parser.h"
#include "../game/trng/trng.h"                 // NGLog
#include "../game/trng/trng_default_font.h"
#include "../game/control.h"

#if defined(__APPLE__)
#include <CoreText/CoreText.h>
#include <CoreFoundation/CoreFoundation.h>
#elif defined(_WIN32)
#include <windows.h>
#endif

#define STB_RECT_PACK_IMPLEMENTATION
#include <stb_rect_pack.h>
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include <stb_truetype.h>

// Real TrueType text rendering for TRNG's NG-extra narration/subtitle text.
//
// SCOPE: this renders
// latin-1 32-126 and 160-255 - and, for WindowsFont text, the Windows-1252
// characters at 128-159 (log 1219) - via whatever TrueType font is already installed on
// the host OS (never bundled - that would be a licensing problem for
// something like Arial), at a small fixed set of baked sizes. It is used
// ONLY by gameflow.cpp's NG-extra subtitle/legend call sites
// (ng_extra_legend_string_id branch + ng_subtitle_slots loop) - every other text
// call site in the engine (HUD, menus, inventory) still uses the classic
// bitmap font in text.cpp, untouched.
//
// Explicitly NOT attempted here (see trng_script_parser.h's NG_WINDOWS_FONT
// comment for the reasoning): resolving which WindowsFont/ColorRGB record
// applies to which specific piece of text (the exact binding mechanism is
// unconfirmed) - callers always pass an explicit color/size; anything
// outside latin-1 (falls back to the classic renderer per-string);
// dynamic/lazy per-size baking (a small fixed set is baked once, eagerly).

namespace {

const int32_t FIRST_CODEPOINT = 32;
// ASCII 32-126 plus the Latin-1 supplement 160-255, as ONE contiguous packed
// range (32..255). The level string tables are latin-1, so a byte IS its
// codepoint here.
//
// This used to stop at 126, and a single accented character then threw the
// WHOLE line onto the classic bitmap fallback - a different typeface at a
// different size. TRBiohazard has exactly one such line ("...the Goddess of
// Ireland \"Eriu\"..." with an E-acute, 0xC9), which is why it looked like a
// random subtitle deciding to render huge and off-screen.
//
// 127-159 are baked as WINDOWS-1252 (log 1219): the euro sign, the curly
// quotes, the dashes, the ellipsis, the trade mark ... (Cp1252ToUnicode). That
// is what GDI draws for these bytes in TRNG's WindowsFont text - its LOGFONT
// asks for character set 0 (ANSI), whose code page is 1252 - so StringInRange
// accepts them for WindowsFont text. Everywhere else they stay refused: the
// classic font's text this renderer substitutes for is converted to tomb4's own
// codes first (logs 759 / 760), where 0x8f is an arrow, not a letter, and the
// classic font's own handling stays the reference.
const int32_t NUM_CODEPOINTS = 224; // 32..255 inclusive

// The character a byte 127-159 is in code page 1252, as MultiByteToWideChar
// gives it: the five bytes 1252 leaves undefined (0x81, 0x8d, 0x8f, 0x90, 0x9d)
// come back as the C1 control of the same number, which a face draws as its
// .notdef glyph - so does 0x7f.
const uint16_t CP1252_80_9F[32] = {
	0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
	0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
	0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
	0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178,
};

int32_t AtlasCodepoint(int32_t byte) {
	return (byte >= 0x80 && byte <= 0x9f) ? (int32_t)CP1252_80_9F[byte - 0x80] : byte;
}

// The atlas also holds one small SOLID block (all coverage) after the glyphs,
// for anything drawn as a plain bar in the text's colour - the WFF_UNDERLINE
// line. Sampled at its centre, bilinear filtering reads full coverage.
const int32_t SOLID_BLOCK = 4;

// HOW GLYPHS ARE BAKED (changed 2026-09-19, TRRequiem's diary).
//
// This used to bake three fixed sizes (24/36/54 px, 2x2 oversampled) per face
// and draw every line by scaling the nearest one - 1.04x vertically and, for
// GDI text, ~1.9x HORIZONTALLY (the WidthStretch below). A bitmap magnified
// twice sideways through a bilinear filter can only come out soft and fat, and
// Requiem's diary read as a heavy slab face next to the original's crisp
// Times: our stems measured ~1.5x the reference's, the T-bar 3x. GDI never
// scales a bitmap - it rasterises the STRETCHED OUTLINE at the exact pixel
// size (lfHeight/lfWidth are outline scales), which is what this does now:
// one atlas per (face, pixel size, horizontal stretch), rasterised with
// stbtt_MakeGlyphBitmap at scale_x = scale_y * stretch, drawn 1:1. Atlases
// live in NG_TTF_ATLAS_SLOTS LRU'd texture slots; a size that is only ever
// asked for once costs one bake (~ms) and one slot.
const int32_t MAX_ATLAS_DIM = 4096;

struct NGGlyph {
	int16_t x0, y0, x1, y1;   // atlas texels
	float xoff, yoff;         // top-left of the bitmap relative to the pen/baseline, px
	float xadvance;           // px
};

struct NGSizeAtlas {
	bool valid;
	int32_t face;
	int32_t pixel_size;
	float x_stretch;
	// The bake may have had to shrink (a size whose 224 glyphs would not fit a
	// MAX_ATLAS_DIM square): every metric above is in BAKED pixels and the
	// draw multiplies by this to get back to the requested size. 1.0 normally.
	float draw_scale;
	int32_t width, height;
	uint32_t last_used;
	NGGlyph glyphs[224];
	int16_t solid_x0, solid_y0;   // the SOLID_BLOCK's top-left texel
};

// TWO faces: [0] = the level's WindowsFont face (the GDI/title-card lines),
// [1] = the optional NARRATION face from the mod config's narration_ttf_font -
// for levels whose bitmap font page is drawn from a known typeface. Narration
// falls back to face 0 when no override is configured or the named face is not
// installed.
//
// CORRECTION (2026-08-03): this used to assert "MatM's is ITC Kristen", and
// that is wrong twice over.
//
// The typeface is **Maiandra GD** - the level's own script names it in
// `WindowsFont= 2` (Verdana in 1 and 3), and it matches the reference frames'
// letterforms where Kristen does not; Kristen's only support was a same-size
// metric fit.
//
// And this override is not reproducing a font PAGE at all. MatM's page is the
// plain stock TR4 one - byte-identical in title.tr4 and MatM.tr4, and to the
// trle.net release (tools/tr4_font_page.py). What actually happens in the real
// engine is that **TRNG overwrites tomb4's PrintString at runtime** (a
// `mov ax,0xc0; jmp [TrngPatcher]` stub over 0x462d00, installed by the DLL and
// therefore absent from patches.bin) and renders the text itself. So overriding
// the classic renderer with a TrueType face, which is what this file does, is
// the right shape of fix - it just currently names the wrong face and only
// covers the PRINT_TEXT path. See docs/unimplemented-and-open.md.
// [0] level's authored WindowsFont face, [1] narration override,
// [2] fixed-pitch fallback (see NGSetTrueTypeWindowsFontFace).
#define NG_TTF_FACES 7
#define NG_TTF_FACE_FIXED_PITCH 2
// The face a WindowsFont record explicitly NAMES. Face 0 is only the level's
// FIRST named font, which is not the one every record wants: a level defines
// several WindowsFont records and they need not share a typeface. Mists of
// Avalon is the worked example - its font 1 is "Viner Hand ITC" and its
// savegame-panel fonts 2/3/4 are "Arial", and before this face existed the
// panel drew in Viner Hand in-level (where font 1 exists) while drawing
// correctly in Arial on the title level (where it does not).
//
// Four of them since log 1324: with DefaultWindowsFont= the menus' face and the faces of
// the texts on the screen take turns within a frame, and one place for both would load a
// font file per text.
#define NG_TTF_FACE_REQUESTED 3
#define NG_TTF_REQUESTED_FACES (NG_TTF_FACES - NG_TTF_FACE_REQUESTED)
uint32_t g_requested_face_used[NG_TTF_REQUESTED_FACES] = {};
uint32_t g_requested_face_clock = 0;
bool g_have_loaded_any_font[NG_TTF_FACES] = {};
bool g_font_available[NG_TTF_FACES] = {};
std::string g_loaded_font_name[NG_TTF_FACES]; // name actually resolved; "" is valid (no WindowsFont)

stbtt_fontinfo g_font_info[NG_TTF_FACES];
std::vector<uint8_t> g_font_file_data[NG_TTF_FACES]; // must stay resident - g_font_info points into it

// OS/2 xAvgCharWidth, in em units, per face - see WidthStretch(). -1.0 means
// "not measured yet"; 0.0 means the face has no usable value and the stretch
// falls back to 1.0 (draw at the face's natural proportions).
float g_face_avg_char_width_em[NG_TTF_FACES] = { -1.0F, -1.0F, -1.0F, -1.0F, -1.0F, -1.0F, -1.0F };

NGSizeAtlas g_size_atlases[NG_TTF_SIZE_ATLAS_SLOTS] = {};
uint32_t g_atlas_use_clock = 0;

// Which face the CURRENT draw/bake operates on. Set per NGPrintTrueTypeString
// call (from the one-shot style) and by the per-face init loop.
static int32_t g_active_face = 0;

// One-shot styling for the NEXT NGPrintTrueTypeString call (see the header).
// The call snapshots and resets these immediately, so a style never leaks onto
// an unrelated later line - the same ownership rule flipeffect 66's one-shot
// print style needed.
bool  g_style_bold = false;
float g_style_width_factor = 1.0F;
bool  g_style_italic = false;
bool  g_style_gradient = false;
bool  g_style_outline = false;
float g_style_z_bias = 0.0F;
// Same one-shot ownership: set by NGSetTrueTypeWindowsFontFace, consumed by the
// next draw. Selects the fixed-pitch fallback face instead of the usual one.
bool  g_style_fixed_pitch = false;
// One-shot: the next draw uses NG_TTF_FACE_REQUESTED, the face a WindowsFont
// record named for itself. Consumed and cleared like every other style bit. The face's
// index, 0 = none.
int32_t g_style_requested_face = 0;
// One-shot: this string comes from a `WindowsFont=` record, so it is GDI text
// in the original and gets GDI's horizontal stretch (see WidthStretch()). Text
// that has no WindowsFont record behind it - narration and subtitles above all,
// which the original draws with the CLASSIC bitmap font and this renderer only
// substitutes for - must NOT be stretched: its size here is derived from the
// classic font's metrics, and stretching it makes it run off the screen (MatM's
// intro narration, 2026-09-06).
bool  g_style_windows_font = false;
// One-shot WFF_UNDERLINE, armed by NGSetTrueTypeWindowsFontFace from the
// record's flags (CreaWindowsFont sets lfUnderline for it).
bool  g_style_underline = false;
// One-shot: the font's character set and WFF_FROM_RIGHT_TO_LEFT, for a text in another
// script (trng_unicode_text.h).
int32_t g_style_charset = 0;
bool  g_style_right_to_left = false;

// The family name of the font file each face is loaded from ("" = not asked yet) - what
// the renderer for other scripts opens the face by.
std::string g_face_family[NG_TTF_FACES];

// Per-PASS state consumed by DrawGlyphQuad, set by the pass driver in
// NGPrintTrueTypeString. The z bias pushes a background pass (outline, the
// WTEXT drop shadow) slightly FARTHER so the painter's sort reliably draws it
// underneath the main pass - both otherwise share f_mznear exactly and qsort
// decided their order by luck (which is how the title card's gold shadow
// ended up ON TOP of the red text).
static float g_pass_z_bias = 0.0F;
static float g_pass_shear = 0.0F;        // px shift of the glyph TOP edge (faux italic)
// WFF_UNDERLINE: the line's top, in whole px below the baseline, and its
// height; a height of 0 draws no line.
static int32_t g_pass_underline_top = 0;
static int32_t g_pass_underline_h = 0;
static uint32_t g_pass_color_bottom = 0; // 0 = flat colour; else vertical gradient
// One-shot quarter turn (NGSetTrueTypeQuarterTurn) and, per call, the turn and
// the screen point every pass of it turns about.
int32_t g_style_quarter_turn = 0;
static int32_t g_pass_turn = 0;
static float g_pass_turn_x = 0.0F, g_pass_turn_y = 0.0F;

bool LoadFontFile(const char* path, std::vector<uint8_t>* out_data) {
	FILE* fp = fopen(path, "rb");
	if (!fp) {
		return false;
	}

	fseek(fp, 0, SEEK_END);
	long size = ftell(fp);
	if (size <= 0) {
		fclose(fp);
		return false;
	}
	fseek(fp, 0, SEEK_SET);

	out_data->resize((size_t)size);
	size_t read = fread(out_data->data(), 1, (size_t)size, fp);
	fclose(fp);

	return read == (size_t)size;
}

// Generic, name-driven system-font lookup - deliberately never bundles a
// font file (licensing) and deliberately never hardcodes a font name/path
// specific to any one level. The level's own WindowsFont script data names
// the font it wants (see ResolveLevelPreferredFontName / NG_WINDOWS_FONT's
// comment in trng_script_parser.h) - this only resolves THAT name (or a
// small set of generic, manual-documented common fallback names, tried in
// the same by-name way) against whatever fonts happen to be installed on
// the host OS.
//
// Per-platform "resolve an installed font by family name" - each returns
// false (not just "some substitute font") when the exact family isn't
// actually installed, since CoreText/GDI otherwise silently hand back an
// unrelated default font for an unknown name rather than failing.
#if defined(__APPLE__)
bool ResolveSystemFontByName(const char* font_name, std::vector<uint8_t>* out_data) {
	CFStringRef cf_name = CFStringCreateWithCString(kCFAllocatorDefault, font_name, kCFStringEncodingUTF8);
	if (!cf_name) {
		return false;
	}

	CTFontRef font = CTFontCreateWithName(cf_name, 24.0, NULL);
	CFRelease(cf_name);
	if (!font) {
		return false;
	}

	bool matches = false;
	CFStringRef actual_name_cf = CTFontCopyName(font, kCTFontFamilyNameKey);
	if (actual_name_cf) {
		char actual_name[256] = {0};
		if (CFStringGetCString(actual_name_cf, actual_name, sizeof(actual_name), kCFStringEncodingUTF8)) {
			matches = strcasecmp(actual_name, font_name) == 0;
		}
		CFRelease(actual_name_cf);
	}

	bool ok = false;
	if (matches) {
		CFURLRef url = (CFURLRef)CTFontCopyAttribute(font, kCTFontURLAttribute);
		if (url) {
			char path[1024];
			if (CFURLGetFileSystemRepresentation(url, true, (UInt8*)path, sizeof(path))) {
				ok = LoadFontFile(path, out_data);
			}
			CFRelease(url);
		}
	}

	CFRelease(font);
	return ok;
}
#elif defined(_WIN32)
bool ResolveSystemFontByName(const char* font_name, std::vector<uint8_t>* out_data) {
	LOGFONTA lf = {};
	lf.lfCharSet = DEFAULT_CHARSET;
	lf.lfOutPrecision = OUT_TT_ONLY_PRECIS;
	strncpy(lf.lfFaceName, font_name, LF_FACESIZE - 1);

	HFONT hfont = CreateFontIndirectA(&lf);
	if (!hfont) {
		return false;
	}

	HDC hdc = CreateCompatibleDC(NULL);
	HFONT old_font = (HFONT)SelectObject(hdc, hfont);

	char actual_name[LF_FACESIZE] = {};
	GetTextFaceA(hdc, sizeof(actual_name), actual_name);
	bool matches = _stricmp(actual_name, font_name) == 0;

	bool ok = false;
	if (matches) {
		DWORD size = GetFontData(hdc, 0, 0, NULL, 0);
		if (size != GDI_ERROR && size > 0) {
			out_data->resize(size);
			DWORD read = GetFontData(hdc, 0, 0, out_data->data(), size);
			ok = (read == size);
		}
	}

	SelectObject(hdc, old_font);
	DeleteDC(hdc);
	DeleteObject(hfont);
	return ok;
}
#else
// Linux: fontconfig's own by-name resolver via the `fc-match` CLI, rather
// than adding a libfontconfig link dependency for this best-effort
// fallback platform. Unlike the macOS/Windows paths, this doesn't verify
// the match (fontconfig's own substitution behavior is treated as
// authoritative here) - if fc-match itself isn't installed, this simply
// fails and the caller moves on to the next candidate name.
bool ResolveSystemFontByName(const char* font_name, std::vector<uint8_t>* out_data) {
	std::string escaped;
	for (const char* p = font_name; *p; p++) {
		if (*p == '\'') {
			escaped += "'\"'\"'";
		} else {
			escaped += *p;
		}
	}

	std::string command = "fc-match -f '%{file}' '" + escaped + "' 2>/dev/null";
	FILE* pipe = popen(command.c_str(), "r");
	if (!pipe) {
		return false;
	}

	char path[1024] = {0};
	size_t n = fread(path, 1, sizeof(path) - 1, pipe);
	pclose(pipe);
	if (n == 0) {
		return false;
	}
	path[n] = '\0';

	return LoadFontFile(path, out_data);
}
#endif

// Common, widely pre-installed Windows font names the official TRNG Script
// Reference Manual itself lists as typical choices for WindowsFont= - a
// generic fallback chain applicable to any TRNG level, not specific to any
// one level's own authored font.
const char* COMMON_FALLBACK_FONT_NAMES[] = {
	"Arial", "Comic Sans MS", "Courier New", "Courier", "Ms Sans Serif", "Times New Roman", "Verdana"
};

// Does the host actually have a font by this name? Cached because the only way
// to answer it is to resolve (and on macOS/Windows, load) the font, and the
// question is asked once per drawn line. A linear scan is right here - a level
// has a handful of WindowsFont names at most.
bool SystemFontExists(const char *name) {
	static std::vector<std::pair<std::string, bool>> cache;
	for (size_t i = 0; i < cache.size(); i++) {
		if (cache[i].first == name) {
			return cache[i].second;
		}
	}
	std::vector<uint8_t> data;
	bool ok = ResolveSystemFontByName(name, &data);
	cache.push_back(std::make_pair(std::string(name), ok));
	return ok;
}

// What GDI's font mapper reaches for when a WindowsFont names a face that is
// not installed AND asks for FIXED_PITCH. On Windows that is Courier New in
// practice; the rest are the usual monospaced faces on the other hosts. This
// list is deliberately monospace-ONLY and is never merged with
// COMMON_FALLBACK_FONT_NAMES: falling through to a proportional face here
// would silently render "fixed pitch" text at proportional advances, which is
// exactly the bug this face exists to fix. If none resolve, the face stays
// unavailable and callers keep their previous (proportional) face.
const char* MONOSPACE_FALLBACK_FONT_NAMES[] = {
	"Courier New", "Courier", "Menlo", "Monaco", "DejaVu Sans Mono", "Liberation Mono", "Consolas"
};

// Absolute last resort, for hosts where by-name OS font matching itself
// isn't available at all (e.g. no fontconfig on a minimal Linux install) -
// generic "some sans-serif TrueType font, wherever it happens to live on
// this OS" paths, not tied to any level's content.
const char* RAW_FILE_FALLBACKS[] = {
#if defined(__APPLE__)
	"/System/Library/Fonts/Supplemental/Arial.ttf",
	"/System/Library/Fonts/Helvetica.ttc",
#elif defined(_WIN32)
	"C:\\Windows\\Fonts\\arial.ttf",
	"C:\\Windows\\Fonts\\segoeui.ttf",
#else
	"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
	"/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
#endif
};

// preferred_font_name is the current level's own WindowsFont-authored font
// name (resolved via ResolveLevelPreferredFontName), or "" if the level
// defines none. Tries that exact name first, then the generic common-font
// list above, then the raw file paths, all by the same "first real hit
// wins" rule.
bool FindAndLoadSystemFont(const char* preferred_font_name, std::vector<uint8_t>* out_data) {
	bool dbg_trace = T4P_GETENV("T4P_DEBUG_TTF_TRACE") != nullptr;

	if (preferred_font_name && *preferred_font_name) {
		if (ResolveSystemFontByName(preferred_font_name, out_data)) {
			if (dbg_trace) {
				fprintf(stderr, "TTF_TRACE: resolved level-authored font \"%s\" (%zu bytes)\n", preferred_font_name, out_data->size());
				fflush(stderr);
			}
			return true;
		}
		if (dbg_trace) {
			fprintf(stderr, "TTF_TRACE: level-authored font \"%s\" not installed, trying common fallbacks\n", preferred_font_name);
			fflush(stderr);
		}
	}

	for (size_t i = 0; i < sizeof(COMMON_FALLBACK_FONT_NAMES) / sizeof(COMMON_FALLBACK_FONT_NAMES[0]); i++) {
		if (ResolveSystemFontByName(COMMON_FALLBACK_FONT_NAMES[i], out_data)) {
			if (dbg_trace) {
				fprintf(stderr, "TTF_TRACE: resolved fallback font \"%s\" (%zu bytes)\n", COMMON_FALLBACK_FONT_NAMES[i], out_data->size());
				fflush(stderr);
			}
			return true;
		}
	}

	for (size_t i = 0; i < sizeof(RAW_FILE_FALLBACKS) / sizeof(RAW_FILE_FALLBACKS[0]); i++) {
		if (LoadFontFile(RAW_FILE_FALLBACKS[i], out_data)) {
			if (dbg_trace) {
				fprintf(stderr, "TTF_TRACE: loaded raw fallback font file %s (%zu bytes)\n", RAW_FILE_FALLBACKS[i], out_data->size());
				fflush(stderr);
			}
			return true;
		}
	}

	if (dbg_trace) {
		fprintf(stderr, "TTF_TRACE: no system font found by any resolution method\n");
		fflush(stderr);
	}
	return false;
}

// Scans the current level's own WindowsFont records for the first defined
// font name (see NG_WINDOWS_FONT's comment in trng_script_parser.h) -
// resolved via the standard string table, exactly like the real engine.
// Returns "" if the current level defines no WindowsFont at all.
std::string ResolveLevelPreferredFontName() {
	if (T4P_GETENV("T4P_DEBUG_WINDOWS_FONTS")) {
		for (int32_t i = 0; i < MAX_NG_WINDOWS_FONTS; i++) {
			const NG_WINDOWS_FONT &f = current_windows_fonts[i];
			if (!f.size_font && f.window_font_name == 0xffff) continue;
			const char *nm = NGWindowsFontFaceName((f.window_font_name != 0xffff) ? NGGetString((int16_t)f.window_font_name) : NULL);
			// Report the GDI font-mapper outcome this record would get, so the
			// FORCE_FIXED_PITCH rule can be checked against a level's real data
			// without having to reach the screen that draws it.
			bool installed = nm && *nm && SystemFontExists(nm);
			bool wants_fixed = (f.windows_font_flags & NG_WFF_FORCE_FIXED_PITCH) != 0;
			const char *face = !wants_fixed  ? "authored face"
			                 : installed     ? "authored face (name match outranks FIXED_PITCH)"
			                                 : "FIXED-PITCH FALLBACK (monospaced)";
			fprintf(stderr, "WINDOWSFONT[%d]: name_id=%u -> \"%.40s\"  size=%u flags=%#06x color=%u shadow=%u  installed=%d -> %s\n",
			        i, f.window_font_name, nm ? nm : "(null)", f.size_font, f.windows_font_flags,
			        f.color_rgb_id, f.shadow_color_rgb_id, installed ? 1 : 0, face);
		}
		fflush(stderr);
	}

	for (int32_t i = 0; i < MAX_NG_WINDOWS_FONTS; i++) {
		uint16_t name_id = current_windows_fonts[i].window_font_name;
		if (name_id != 0xffff) {
			// The face part of a "CharSet:FaceName" name (log 1219).
			const char *name = NGWindowsFontFaceName(NGGetString((int16_t)name_id));
			if (name && *name) {
				return std::string(name);
			}
		}
	}
	return std::string();
}

// Rasterise every codepoint of `face` at `pixel_size` with the horizontal
// stretch folded into the outline scale, shelf-pack the bitmaps into one
// coverage atlas and upload it as the BGRA8 page of slot `slot`. Returns
// false when the face cannot be baked at all.
static bool BakeSizeAtlas(int32_t slot, int32_t face, int32_t pixel_size, float x_stretch) {
	NGSizeAtlas &a = g_size_atlases[slot];
	a.valid = false;
	a.face = face;
	a.pixel_size = pixel_size;
	a.x_stretch = x_stretch;
	a.draw_scale = 1.0F;

	const stbtt_fontinfo *info = &g_font_info[face];
	int32_t bake_size = pixel_size;
	int32_t atlas_w = 0, atlas_h = 0;
	float sx = 0.0F, sy = 0.0F;
	int32_t glyph_index[NUM_CODEPOINTS];
	for (int32_t i = 0; i < NUM_CODEPOINTS; i++) {
		glyph_index[i] = stbtt_FindGlyphIndex(info, AtlasCodepoint(FIRST_CODEPOINT + i));
	}

	// Lay the glyphs out on shelves; shrink the bake until it fits the largest
	// atlas we are willing to allocate (a 400 px title stretched 1.9x is the
	// kind of request that does not).
	for (;;) {
		sy = stbtt_ScaleForPixelHeight(info, (float)bake_size);
		sx = sy * x_stretch;
		int32_t max_w = 0;
		int64_t area = 0;
		for (int32_t i = 0; i < NUM_CODEPOINTS; i++) {
			int32_t x0, y0, x1, y1;
			stbtt_GetGlyphBitmapBox(info, glyph_index[i], sx, sy, &x0, &y0, &x1, &y1);
			const int32_t w = x1 - x0 + 2, h = y1 - y0 + 2;   // 1 px guard each side
			if (w > max_w) max_w = w;
			area += (int64_t)w * h;
		}
		area += (int64_t)(SOLID_BLOCK + 2) * (SOLID_BLOCK + 2);
		atlas_w = 256;
		while (atlas_w < max_w || (int64_t)atlas_w * atlas_w < area * 5 / 4) {
			atlas_w *= 2;
			if (atlas_w > MAX_ATLAS_DIM) break;
		}
		if (atlas_w <= MAX_ATLAS_DIM) {
			// Shelf pack: rows of the atlas width, each as tall as its tallest glyph.
			int32_t pen_x = 1, pen_y = 1, row_h = 0;
			bool fits = true;
			for (int32_t i = 0; i < NUM_CODEPOINTS; i++) {
				int32_t x0, y0, x1, y1;
				stbtt_GetGlyphBitmapBox(info, glyph_index[i], sx, sy, &x0, &y0, &x1, &y1);
				const int32_t w = x1 - x0, h = y1 - y0;
				if (pen_x + w + 1 > atlas_w) {
					pen_x = 1;
					pen_y += row_h + 1;
					row_h = 0;
				}
				if (pen_y + h + 1 > MAX_ATLAS_DIM) {
					fits = false;
					break;
				}
				NGGlyph &g = a.glyphs[i];
				g.x0 = (int16_t)pen_x; g.y0 = (int16_t)pen_y;
				g.x1 = (int16_t)(pen_x + w); g.y1 = (int16_t)(pen_y + h);
				g.xoff = (float)x0; g.yoff = (float)y0;
				int32_t adv = 0, lsb = 0;
				stbtt_GetGlyphHMetrics(info, glyph_index[i], &adv, &lsb);
				g.xadvance = (float)adv * sx;
				pen_x += w + 1;
				if (h > row_h) row_h = h;
			}
			// The solid block, packed after the last glyph by the same rule.
			if (fits) {
				if (pen_x + SOLID_BLOCK + 1 > atlas_w) {
					pen_x = 1;
					pen_y += row_h + 1;
					row_h = 0;
				}
				if (pen_y + SOLID_BLOCK + 1 > MAX_ATLAS_DIM) {
					fits = false;
				} else {
					a.solid_x0 = (int16_t)pen_x;
					a.solid_y0 = (int16_t)pen_y;
					if (SOLID_BLOCK > row_h) row_h = SOLID_BLOCK;
				}
			}
			if (fits) {
				atlas_h = pen_y + row_h + 1;
				break;
			}
		}
		if (bake_size <= 8) {
			return false;
		}
		bake_size /= 2;
	}
	a.draw_scale = (float)pixel_size / (float)bake_size;
	a.width = atlas_w;
	a.height = (atlas_h + 3) & ~3;

	std::vector<uint8_t> coverage((size_t)a.width * (size_t)a.height, 0);
	for (int32_t i = 0; i < NUM_CODEPOINTS; i++) {
		const NGGlyph &g = a.glyphs[i];
		const int32_t w = g.x1 - g.x0, h = g.y1 - g.y0;
		if (w <= 0 || h <= 0) continue;
		stbtt_MakeGlyphBitmap(info, coverage.data() + (size_t)g.y0 * a.width + g.x0,
		                      w, h, a.width, sx, sy, glyph_index[i]);
	}
	for (int32_t y = 0; y < SOLID_BLOCK; y++) {
		memset(coverage.data() + (size_t)(a.solid_y0 + y) * a.width + a.solid_x0, 255, SOLID_BLOCK);
	}

	// T4P_DEBUG_TTF_ATLAS_DUMP=<path> writes each bake as <path>.face<F>.<size>px.pgm,
	// so "is the glyph heavy in the BAKE or in the DRAW?" is answered by looking
	// at the file instead of reasoning about it.
	if (const char *dump = T4P_GETENV("T4P_DEBUG_TTF_ATLAS_DUMP")) {
		char path[512];
		snprintf(path, sizeof(path), "%s.face%d.%dpx.pgm", dump, face, pixel_size);
		if (FILE *f = fopen(path, "wb")) {
			fprintf(f, "P5\n%d %d\n255\n", a.width, a.height);
			fwrite(coverage.data(), 1, coverage.size(), f);
			fclose(f);
			fprintf(stderr, "TTF_ATLAS_DUMP: wrote %s (bake %d px, stretch %.3f)\n", path, bake_size, x_stretch);
			fflush(stderr);
		}
	}

	// The atlas gets its own bgfx handle, deliberately NOT a Textures[] slot:
	// the old insert-and-shuffle scheme moved font/sky up by one and silently
	// broke every `nTextures - N` reference elsewhere in the engine. Sorted
	// draws address it via the NG_TTF_ATLAS_TPAGE - slot sentinel, which
	// AddBGFXDrawSortCommand resolves to this handle.
	std::vector<uint8_t> bgra((size_t)a.width * (size_t)a.height * 4);
	for (size_t i = 0; i < coverage.size(); i++) {
		bgra[i * 4 + 0] = 255;
		bgra[i * 4 + 1] = 255;
		bgra[i * 4 + 2] = 255;
		bgra[i * 4 + 3] = coverage[i];
	}
	const bgfx::Memory* mem = bgfx::copy(bgra.data(), (uint32_t)bgra.size());
	uint64_t atlas_tex_flags = T4P_GETENV("T4P_DEBUG_TTF_POINT_SAMPLE") ? BGFX_SAMPLER_POINT : BGFX_TEXTURE_NONE;
	if (bgfx::isValid(ng_ttf_atlas_texture[slot])) {
		bgfx::destroy(ng_ttf_atlas_texture[slot]);
	}
	ng_ttf_atlas_texture[slot] = bgfx::createTexture2D((uint16_t)a.width, (uint16_t)a.height, false, 1,
	                                                   bgfx::TextureFormat::BGRA8, atlas_tex_flags, mem);
	if (!bgfx::isValid(ng_ttf_atlas_texture[slot])) {
		return false;
	}

	if (T4P_GETENV("T4P_DEBUG_TEXTURE_POOL_TRACE") || T4P_GETENV("T4P_DEBUG_TTF_TRACE")) {
		fprintf(stderr, "TTF_TRACE: baked face %d \"%.24s\" at %d px (bake %d), stretch %.3f -> slot %d, %dx%d atlas\n",
		        face, g_loaded_font_name[face].c_str(), pixel_size, bake_size, x_stretch, slot, a.width, a.height);
		fflush(stderr);
	}
	a.valid = true;
	return true;
}

// The atlas for this (face, size, stretch), baking it into a free or
// least-recently-used slot when none matches. NULL when the face has no font.
static const NGSizeAtlas *GetSizeAtlas(int32_t face, int32_t pixel_size, float x_stretch) {
	if (!g_font_available[face] || pixel_size <= 0) {
		return nullptr;
	}
	int32_t victim = -1;
	uint32_t oldest = 0xffffffffu;
	for (int32_t i = 0; i < NG_TTF_SIZE_ATLAS_SLOTS; i++) {
		NGSizeAtlas &a = g_size_atlases[i];
		if (a.valid && a.face == face && a.pixel_size == pixel_size && fabsf(a.x_stretch - x_stretch) < 0.004F) {
			a.last_used = ++g_atlas_use_clock;
			return &a;
		}
		if (!a.valid) {
			if (victim < 0 || oldest != 0) { victim = i; oldest = 0; }
		} else if (oldest != 0 && a.last_used < oldest) {
			victim = i; oldest = a.last_used;
		}
	}
	if (victim < 0) {
		victim = 0;
	}
	if (!BakeSizeAtlas(victim, face, pixel_size, x_stretch)) {
		return nullptr;
	}
	g_size_atlases[victim].last_used = ++g_atlas_use_clock;
	return &g_size_atlases[victim];
}

// A face whose font data changed (or went away) invalidates every atlas baked
// from it. The textures are released lazily by the next bake into the slot.
static void InvalidateFaceAtlases(int32_t face) {
	for (int32_t i = 0; i < NG_TTF_SIZE_ATLAS_SLOTS; i++) {
		if (g_size_atlases[i].face == face) {
			g_size_atlases[i].valid = false;
		}
	}
}

// `windows_font`: the string is WindowsFont (GDI) text, which also takes the
// Windows-1252 bytes 127-159 (see NUM_CODEPOINTS).
bool StringInRange(const char* s, int32_t *out_offending_byte, int32_t *out_offset, bool windows_font = false) {
	for (const unsigned char* p = (const unsigned char*)s; *p; p++) {
		// '\n' and '\t' are layout, not glyphs: neither is in the baked atlas,
		// and both are handled explicitly by the renderer. Rejecting '\t' here
		// used to push the whole string onto the classic sprite font, so a line
		// with a tab in it silently changed typeface and size.
		if (*p == '\n' || *p == '\t') {
			continue;
		}
		// 127-159 are inside the baked range but accepted only for WindowsFont
		// text (see the NUM_CODEPOINTS comment) - elsewhere they fall back to
		// the classic font.
		if ((int32_t)*p < FIRST_CODEPOINT || (int32_t)*p >= FIRST_CODEPOINT + NUM_CODEPOINTS ||
		    (!windows_font && (int32_t)*p >= 127 && (int32_t)*p <= 159)) {
			// Reporting WHICH byte failed matters, because the classic font the
			// caller falls back to treats three sub-20 ranges differently
			// (PrintStringScaled): '\n' and '\t' are layout, but any OTHER byte
			// below 20 is its inline colour escape (`col = s - 1`), which
			// overrides whatever colour the caller had just set. Anything at or
			// above 20 is simply an out-of-atlas character.
			if (out_offending_byte) *out_offending_byte = (int32_t)*p;
			if (out_offset) *out_offset = (int32_t)(p - (const unsigned char*)s);
			return false;
		}
	}
	return true;
}

// How far a '\t' moves the pen. The classic font uses a flat, unscaled `x2 += 40`
// (PrintStringScaled), which cannot be copied literally here: this path renders
// at whatever size the level asked for, so a fixed pixel count would be a wide
// gap on a small line and a hairline on a large one. Four space-widths keeps the
// same proportion at every size and lands close to 40px at the usual subtitle
// size, which is what the levels using tabs were laid out against.
//
// Tabs are NOT in the baked atlas (it starts at ASCII 32), so every tab must be
// intercepted before anything indexes the glyph table with it - a raw '\t' would
// index at -23.
// TRNG's WindowsFont text is HORIZONTALLY STRETCHED, and the amount depends on
// the screen's ASPECT RATIO. Decoded from Tomb_NextGeneration.dll's own
// CreateFontIndirectA call site (0x100234b5..0x100235e1), which fills a LOGFONT
// with
//
//     lfHeight = size * screen_height / 768        (0x1002353c, 0x1005358d)
//     lfWidth  = (size * 50/100) * screen_width / 1024
//
// - the height follows the 768-line reference screen, the width follows the
// 1024-column one, so a level's text is stretched to the 1024x768 design grid
// however wide the real screen is. A non-zero lfWidth makes GDI scale the face
// horizontally until its AVERAGE character width is lfWidth, so the factor is
//
//     lfWidth / (xAvgCharWidth_em * em_px)
//       with em_px = lfHeight / ((ascent - descent) / upem)
//     = (W/H) * (768/2048) * (ascent - descent) / (upem * xAvgCharWidth_em)
//
// which is INDEPENDENT of the requested size. For Arial (ascent-descent =
// 1.1172 em, xAvgCharWidth = 0.4414 em) it is 0.949 * aspect: 1.27 on a 4:3
// screen, 1.69 on 16:9. The original is stretched even at 4:3, so this is not a
// widescreen artefact - drawing at the face's natural proportions (which is
// what this renderer did until 2026-09-06) is simply narrower than TRNG
// everywhere, and visibly so.
//
// Measured against a 16:9 capture of the real engine running Mists of Avalon's
// savegame panel: predicted row width 1177 px, measured 1174 px.
//
// T4P_DEBUG_TTF_NO_WIDTH_STRETCH=1 restores the old natural-width rendering for
// an A/B.
float FaceAvgCharWidthEm(int32_t face) {
	if (g_face_avg_char_width_em[face] >= 0.0F) {
		return g_face_avg_char_width_em[face];
	}

	// A face with no data yet is NOT a face without an OS/2 table: caching 0 for
	// it would latch "no stretch" for the rest of the process, which is exactly
	// what the first version of this did - the level-load diagnostic asked
	// before the face was loaded and every string afterwards drew unstretched.
	// Only a face that IS loaded gets an answer cached.
	const std::vector<uint8_t> &data = g_font_file_data[face];
	if (!g_font_available[face] || data.size() < 12) {
		return 0.0F;
	}

	g_face_avg_char_width_em[face] = 0.0F;   // "measured, and unusable"

	const uint8_t *d = data.data();
	int32_t base = stbtt_GetFontOffsetForIndex(d, 0);
	if (base < 0) {
		base = 0;
	}
	const size_t size = data.size();
	if ((size_t)base + 12 > size) {
		return 0.0F;
	}
	const uint32_t num_tables = ((uint32_t)d[base + 4] << 8) | d[base + 5];
	for (uint32_t i = 0; i < num_tables; i++) {
		const size_t rec = (size_t)base + 12 + 16 * (size_t)i;
		if (rec + 16 > size) {
			break;
		}
		if (memcmp(d + rec, "OS/2", 4) != 0) {
			continue;
		}
		const size_t off = ((uint32_t)d[rec + 8] << 24) | ((uint32_t)d[rec + 9] << 16) |
		                   ((uint32_t)d[rec + 10] << 8) | d[rec + 11];
		if (off + 4 > size) {
			break;
		}
		// xAvgCharWidth is the first int16 after the table's version word.
		const int16_t avg = (int16_t)(((uint32_t)d[off + 2] << 8) | d[off + 3]);
		const float em_to_px = stbtt_ScaleForMappingEmToPixels(&g_font_info[face], 1.0F);
		if (avg > 0 && em_to_px > 0.0F) {
			g_face_avg_char_width_em[face] = (float)avg * em_to_px;
		}
		break;
	}
	return g_face_avg_char_width_em[face];
}

// The face's underline in font units: the 'post' table's underlinePosition (the
// top of the line, above the baseline - negative is below it) and
// underlineThickness, which is where GDI's OUTLINETEXTMETRIC otmsUnderscore-
// Position / -Size come from for a TrueType face. A face without a usable post
// table gets a line half its descent down, a twentieth of its cell thick.
void FaceUnderlineMetrics(int32_t face, int32_t *out_pos, int32_t *out_thick) {
	int32_t ascent = 0, descent = 0, line_gap = 0;
	stbtt_GetFontVMetrics(&g_font_info[face], &ascent, &descent, &line_gap);
	*out_pos = descent / 2;
	*out_thick = (ascent - descent) / 20;

	stbtt_fontinfo *info = &g_font_info[face];
	const std::vector<uint8_t> &data = g_font_file_data[face];
	if (!g_font_available[face] || !info->data) {
		return;
	}
	const stbtt_uint32 post = stbtt__find_table(info->data, (stbtt_uint32)info->fontstart, "post");
	if (post == 0 || (size_t)post + 12 > data.size()) {
		return;
	}
	const int32_t thick = ttSHORT(info->data + post + 10);
	if (thick > 0) {
		*out_pos = ttSHORT(info->data + post + 8);
		*out_thick = thick;
	}
}

// The factor above, for the face that is currently active. 1.0 when it cannot
// be computed - a face with no usable OS/2 table draws at its own proportions
// rather than at a guessed stretch.
// TRNG's lfWidth x 0.833 for the GDI fonts it creates while a PL_FIX_WIDE_SCREEN
// diary is open (log 972; NGSetTrueTypeWindowsFontWidthScale). 1.0 otherwise.
static float g_windows_font_width_scale = 1.0F;

float GdiWidthStretch(float avg_em, float cell_em) {
	return ((float)phd_winwidth / (float)phd_winheight) *
	       (768.0F / 2048.0F) * cell_em / avg_em;
}

float WidthStretch(bool windows_font) {
	static const bool disabled = T4P_GETENV("T4P_DEBUG_TTF_NO_WIDTH_STRETCH") != nullptr;
	// Only GDI text gets it - see g_style_windows_font. Passed in rather than
	// read from the global so that an early return anywhere in the draw cannot
	// leave a one-shot armed for the NEXT string.
	if (!windows_font || disabled || phd_winheight <= 0 || phd_winwidth <= 0) {
		return 1.0F;
	}

	const float avg_em = FaceAvgCharWidthEm(g_active_face);
	if (avg_em <= 0.0F) {
		return 1.0F;
	}

	int32_t ascent = 0, descent = 0, line_gap = 0;
	stbtt_GetFontVMetrics(&g_font_info[g_active_face], &ascent, &descent, &line_gap);
	const float em_to_px = stbtt_ScaleForMappingEmToPixels(&g_font_info[g_active_face], 1.0F);
	const float cell_em = (float)(ascent - descent) * em_to_px;
	if (cell_em <= 0.0F) {
		return 1.0F;
	}

	const float stretch = GdiWidthStretch(avg_em, cell_em);

	// Reported from HERE, not from the level-load font dump: the face is only
	// loaded on first use, so anything asked earlier reports a face that does
	// not exist yet. Once per (face, value) pair, so it names a face change or
	// a resolution change and then goes quiet.
	if (T4P_GETENV("T4P_DEBUG_WINDOWS_FONTS")) {
		static int32_t reported_face = -1;
		static float reported_stretch = 0.0F;
		if (reported_face != g_active_face || reported_stretch != stretch) {
			reported_face = g_active_face;
			reported_stretch = stretch;
			fprintf(stderr, "WINDOWSFONT: screen %dx%d, face %d \"%.40s\": "
			        "avg_char_width=%.4f em, cell=%.4f em, width stretch %.4f "
			        "(GDI text only; narration draws unstretched)\n",
			        phd_winwidth, phd_winheight, g_active_face,
			        g_loaded_font_name[g_active_face].c_str(), avg_em, cell_em, stretch);
			fflush(stderr);
		}
	}

	return stretch * g_windows_font_width_scale;
}

// The face's family, from the font file itself: a face can be loaded under a name that
// is not installed (the common fallbacks), and the file knows what it is.
const std::string &FaceFamily(int32_t face) {
	std::string &family = g_face_family[face];
	if (!family.empty()) {
		return family;
	}
	family = "Arial";
#if defined(__APPLE__)
	const std::vector<uint8_t> &data = g_font_file_data[face];
	if (!data.empty()) {
		if (CFDataRef bytes = CFDataCreate(kCFAllocatorDefault, data.data(), (CFIndex)data.size())) {
			if (CTFontDescriptorRef descriptor = CTFontManagerCreateFontDescriptorFromData(bytes)) {
				if (CFStringRef name = (CFStringRef)CTFontDescriptorCopyAttribute(descriptor, kCTFontFamilyNameAttribute)) {
					char buf[256] = "";
					if (CFStringGetCString(name, buf, sizeof(buf), kCFStringEncodingUTF8) && buf[0]) {
						family = buf;
					}
					CFRelease(name);
				}
				CFRelease(descriptor);
			}
			CFRelease(bytes);
		}
	}
#endif
	return family;
}

NGUnicodeStyle UnicodeStyle(int32_t face, int32_t pixel_size, bool windows_font, float width_factor, bool bold, bool italic, bool underline,
                            int32_t charset, bool right_to_left) {
	NGUnicodeStyle s;
	s.family = FaceFamily(face);
	s.charset = charset;
	s.pixel_size = pixel_size;
	s.width_factor = width_factor;
	s.windows_font = windows_font;
	s.bold = bold;
	s.italic = italic;
	s.underline = underline;
	s.right_to_left = right_to_left;
	return s;
}

float TabAdvance(const NGSizeAtlas *a) {
	return 4.0F * a->glyphs[' ' - FIRST_CODEPOINT].xadvance * a->draw_scale;
}

// Measures one line's total advance width in screen px, up to '\n' or NUL.
float MeasureLineWidth(const char* s, const NGSizeAtlas *a, int32_t* out_chars_consumed) {
	float width = 0.0F;
	int32_t count = 0;
	for (const unsigned char* p = (const unsigned char*)s; *p && *p != '\n'; p++) {
		if (*p == '\t') {
			width += TabAdvance(a);
		} else if (*p >= FIRST_CODEPOINT) {
			width += a->glyphs[*p - FIRST_CODEPOINT].xadvance * a->draw_scale;
		}
		// A byte below 32 has no glyph: a MEASURE (NGMeasureTrueTypeString runs
		// no range test) gives it no width rather than reading in front of the
		// glyph table.
		count++;
	}
	if (out_chars_consumed) {
		*out_chars_consumed = count;
	}
	return width;
}

// Which face a draw with this style would use. Factored out so that measuring a
// string and drawing it cannot disagree about the face - they have different
// advances, so a mismatch silently mis-sizes anything laid out from a measured
// width (the meditation card's border and box edges, for one).
int32_t ChooseFace(bool gradient, bool outline, bool fixed_pitch, int32_t requested_face) {
	// An explicitly named, installed face outranks everything else - it is what
	// the record asked for. It also cannot collide with the fixed-pitch
	// substitute: NGSetTrueTypeWindowsFontFace only arms one of the two.
	if (requested_face && g_font_available[requested_face]) {
		return requested_face;
	}
	if (fixed_pitch && g_font_available[NG_TTF_FACE_FIXED_PITCH]) {
		return NG_TTF_FACE_FIXED_PITCH;
	}
	int32_t face = ((gradient || outline) && g_font_available[1]) ? 1 : 0;
	if (!g_font_available[face]) {
		face = g_font_available[0] ? 0 : 1;
	}
	return face;
}

void DrawGlyphQuad(float screen_x0, float screen_y0, float screen_x1, float screen_y1, float s0, float t0, float s1, float t1, uint32_t vertex_color, uint32_t vertex_specular, int32_t atlas_texture_index) {
	GFXTLVERTEX* v = MyVertexBuffer;

	// Background passes (outline / WTEXT shadow) carry a positive z bias:
	// setXY4 derives rhw from z, and the sorted-poly painter draws farther
	// quads first, so a biased pass reliably lands UNDER the main text.
	if (g_pass_turn == 0) {
		setXY4(v, (int32_t)screen_x0, (int32_t)screen_y0, (int32_t)screen_x1, (int32_t)screen_y0, (int32_t)screen_x1, (int32_t)screen_y1, (int32_t)screen_x0, (int32_t)screen_y1, (int32_t)(f_mznear + g_pass_z_bias), clipflags);

		// Faux italic: shear the quad by shifting its TOP edge right (vertex
		// order from setXY4 is TL, TR, BR, BL). GDI gets real italics from the
		// typeface; our baked atlas is upright, so approximate the lean.
		if (g_pass_shear != 0.0F) {
			v[0].sx += g_pass_shear;
			v[1].sx += g_pass_shear;
		}
	} else {
		// A turned string (WFF_ROTATE_90 / _INV_90): the same corners - whole
		// pixels, then the italic shear on the top edge - turned a quarter
		// about the call's reference point. A quarter turn of whole pixels
		// about a whole pixel stays on whole pixels, so the glyph keeps its
		// texel-for-pixel mapping; the texture corners stay with their
		// vertices, which is what turns the letter itself.
		float cx[4] = { (float)(int32_t)screen_x0 + g_pass_shear, (float)(int32_t)screen_x1 + g_pass_shear,
		                (float)(int32_t)screen_x1, (float)(int32_t)screen_x0 };
		float cy[4] = { (float)(int32_t)screen_y0, (float)(int32_t)screen_y0,
		                (float)(int32_t)screen_y1, (float)(int32_t)screen_y1 };
		for (int32_t i = 0; i < 4; i++) {
			const float dx = cx[i] - g_pass_turn_x, dy = cy[i] - g_pass_turn_y;
			// Clockwise on a y-down screen: right -> down, down -> left.
			cx[i] = g_pass_turn > 0 ? g_pass_turn_x - dy : g_pass_turn_x + dy;
			cy[i] = g_pass_turn > 0 ? g_pass_turn_y + dx : g_pass_turn_y - dx;
		}
		setXY4(v, (int32_t)cx[0], (int32_t)cy[0], (int32_t)cx[1], (int32_t)cy[1], (int32_t)cx[2], (int32_t)cy[2], (int32_t)cx[3], (int32_t)cy[3],
		       (int32_t)(f_mznear + g_pass_z_bias), clipflags);
		for (int32_t i = 0; i < 4; i++) {
			v[i].sx = cx[i];
			v[i].sy = cy[i];
		}
	}

	v[0].color = vertex_color;
	v[1].color = vertex_color;
	v[2].color = vertex_color;
	v[3].color = vertex_color;
	// Vertical gradient, same shape as the classic font's FontShades table
	// (top shade on the top vertices, fade shade on the bottom) - this is
	// what gives the original's bitmap-font narration its lit-from-above
	// look.
	if (g_pass_color_bottom) {
		v[2].color = g_pass_color_bottom;
		v[3].color = g_pass_color_bottom;
	}
	v[0].specular = vertex_specular;
	v[1].specular = vertex_specular;
	v[2].specular = vertex_specular;
	v[3].specular = vertex_specular;

	TEXTURESTRUCT tex = {};
	tex.drawtype = T4P_GETENV("T4P_DEBUG_TTF_DRAWTYPE") ? (uint16_t)atoi(T4P_GETENV("T4P_DEBUG_TTF_DRAWTYPE")) : 1;
	tex.tpage = (uint16_t)atlas_texture_index;
	tex.flag = 0;
	tex.u1 = s0; tex.v1 = t0;
	tex.u2 = s1; tex.v2 = t0;
	tex.u3 = s1; tex.v3 = t1;
	tex.u4 = s0; tex.v4 = t1;

	nPolyType = 4;
	AddQuadSorted(v, 0, 1, 2, 3, &tex, 0);
}

// One rendering pass over the whole (possibly multi-line) string: the layout
// loop, extracted so NGPrintTrueTypeString can drive several passes (outline,
// faux bold, main) over identical geometry. The atlas was baked at this
// line's own size and horizontal stretch, so the geometry is 1:1 (times
// draw_scale for a bake that had to shrink).
static void DrawStringPass(int32_t x, int32_t y, uint16_t flags, const char* string,
                           const NGSizeAtlas *a, int32_t slot, float ascent_scaled,
                           float line_advance, float blank_line_advance,
                           uint32_t vertex_color, uint32_t vertex_specular) {
	const char* line_start = string;
	float pen_y = (float)y + (float)phd_winymin;
	if (!(flags & NG_TTF_FLAG_BASELINE_Y)) {
		pen_y += ascent_scaled;
	}
	const float ds = a->draw_scale;
	const float inv_w = 1.0F / (float)a->width, inv_h = 1.0F / (float)a->height;

	while (true) {
		int32_t chars_in_line = 0;
		float line_width = MeasureLineWidth(line_start, a, &chars_in_line);

		float pen_x;
		if (flags & FF_CENTER) {
			pen_x = (float)x - (line_width / 2.0F);
		} else if (flags & FF_RJUSTIFY) {
			pen_x = (float)x - line_width;
		} else {
			pen_x = (float)x;
		}
		pen_x += (float)phd_winxmin;
		const float line_x0 = pen_x;

		const unsigned char* p = (const unsigned char*)line_start;
		for (int32_t i = 0; i < chars_in_line; i++, p++) {
			// A tab draws nothing and only moves the pen - and must be taken
			// before the atlas lookup below, which has no entry for it.
			if (*p == '\t') {
				pen_x += TabAdvance(a);
				continue;
			}

			const NGGlyph &g = a->glyphs[*p - FIRST_CODEPOINT];
			const float w = (float)(g.x1 - g.x0), h = (float)(g.y1 - g.y0);
			if (w > 0.0F && h > 0.0F) {
				// The bitmap is already at the requested size and stretch (or
				// a shrunken bake of it, hence ds), so the quad is the bitmap's
				// own box placed at the pen: no filtering-by-magnification.
				const float screen_x0 = pen_x + g.xoff * ds;
				const float screen_y0 = pen_y + g.yoff * ds;
				DrawGlyphQuad(screen_x0, screen_y0, screen_x0 + w * ds, screen_y0 + h * ds,
				              (float)g.x0 * inv_w, (float)g.y0 * inv_h, (float)g.x1 * inv_w, (float)g.y1 * inv_h,
				              vertex_color, vertex_specular, NG_TTF_ATLAS_TPAGE - slot);
			}

			pen_x += g.xadvance * ds;
		}

		// WFF_UNDERLINE: GDI draws the line under each line of text it outputs,
		// from the line's start to its end pen - spaces and tabs included - in
		// the colour of this pass, upright even in italic text. It is drawn
		// from the atlas's solid block so it sorts, fades and turns exactly as
		// the letters do.
		if (g_pass_underline_h > 0 && pen_x > line_x0) {
			const float y0 = (float)(int32_t)pen_y + (float)g_pass_underline_top;
			const float s_mid = ((float)a->solid_x0 + SOLID_BLOCK / 2) * inv_w;
			const float t_mid = ((float)a->solid_y0 + SOLID_BLOCK / 2) * inv_h;
			const float shear = g_pass_shear;
			g_pass_shear = 0.0F;
			DrawGlyphQuad(line_x0, y0, pen_x, y0 + (float)g_pass_underline_h, s_mid, t_mid, s_mid, t_mid,
			              vertex_color, vertex_specular, NG_TTF_ATLAS_TPAGE - slot);
			g_pass_shear = shear;
		}

		line_start += chars_in_line;
		if (*line_start == '\0') {
			break;
		}

		// *line_start == '\n' here.
		if (*(line_start + 1) == '\n') {
			pen_y += blank_line_advance;
			line_start++; // consume just this one; the next outer
			              // iteration measures an empty line at the
			              // second '\n' and repeats this check, matching
			              // PrintStringScaled's additive-blank-lines
			              // behavior for 3+ consecutive newlines.
		} else {
			pen_y += line_advance;
			line_start++;
		}
	}
}

// One pass over a text in another script: its lines are laid out already
// (NGLayoutUnicodeText), each glyph is a picture of its own on an atlas page.
static void DrawUnicodePass(int32_t x, int32_t y, uint16_t flags, const NGUnicodeLayout &layout, uint32_t vertex_color, uint32_t vertex_specular) {
	float pen_y = (float)y + (float)phd_winymin;
	if (!(flags & NG_TTF_FLAG_BASELINE_Y)) {
		pen_y += layout.ascent;
	}
	for (const NGUnicodeLine &line : layout.lines) {
		float pen_x = (float)x + (float)phd_winxmin;
		if (flags & FF_CENTER) {
			pen_x -= line.width / 2.0F;
		} else if (flags & FF_RJUSTIFY) {
			pen_x -= line.width;
		}
		const float base_y = floorf(pen_y);
		for (const NGUnicodeGlyph &g : line.glyphs) {
			// The pen in quarters of a pixel: joined Arabic letters must meet.
			const int32_t quarters = (int32_t)floorf((pen_x + g.x) * 4.0F + 0.5F);
			const int32_t whole = quarters >> 2;
			NGUnicodeImage image;
			if (!NGUnicodeGlyphImage(g.font, g.glyph, quarters & 3, &image) || image.width <= 0) {
				continue;
			}
			const float x0 = (float)(whole + image.x_offset);
			const float y0 = base_y + (float)((int32_t)lroundf(g.y) + image.y_offset);
			DrawGlyphQuad(x0, y0, x0 + (float)image.width, y0 + (float)image.height, image.s0, image.t0, image.s1, image.t1,
			              vertex_color, vertex_specular, NG_TTF_ATLAS_TPAGE - image.slot);
		}
		int32_t slot = 0;
		float s = 0.0F, t = 0.0F;
		if (layout.underline_height > 0 && line.width > 0.0F && NGUnicodeSolidImage(&slot, &s, &t)) {
			const float y0 = base_y + (float)layout.underline_top;
			DrawGlyphQuad(pen_x, y0, pen_x + line.width, y0 + (float)layout.underline_height, s, t, s, t, vertex_color, vertex_specular,
			              NG_TTF_ATLAS_TPAGE - slot);
		}
		pen_y += layout.line_advance;
	}
}

} // namespace

float NGWindowsFontWidthStretch(float avg_width_em, float cell_em) {
	static const bool disabled = T4P_GETENV("T4P_DEBUG_TTF_NO_WIDTH_STRETCH") != nullptr;
	if (disabled || avg_width_em <= 0.0F || cell_em <= 0.0F || phd_winheight <= 0 || phd_winwidth <= 0) {
		return 1.0F;
	}
	return GdiWidthStretch(avg_width_em, cell_em) * g_windows_font_width_scale;
}

void NGSetTrueTypeWindowsFontWidthScale(float scale) {
	g_windows_font_width_scale = (scale > 0.0F) ? scale : 1.0F;
}

void NGSetTrueTypeQuarterTurn(int32_t turn) {
	g_style_quarter_turn = turn > 0 ? 1 : turn < 0 ? -1 : 0;
}

int32_t NGWindowsFontQuarterTurn(uint16_t wff_flags) {
	if (wff_flags & NG_WFF_ROTATE_INV_90) return -1;
	if (wff_flags & NG_WFF_ROTATE_90) return 1;
	return 0;
}

void NGSetTrueTypeWidthFactor(float factor) {
	g_style_width_factor = (factor > 0.0F) ? factor : 1.0F;
}

// FT_SIZE_MICRO_CHAR ($0100): "Micro Characters, always squared of 'keypad'
// type" (the manual's own flipeffect-81 ladder). Squared means the glyph CELL
// is square - GDI is asked for lfWidth = lfHeight instead of the usual
// lfHeight * 0.375 * W/H - so the text is wider by the reciprocal of that
// factor, and its HEIGHT is untouched.
//
// Measured on Movement At The Monastery's title card, which is the ideal test
// because it puts two narration lines of the SAME length and the SAME size
// record on screen together, differing in one bit: record 7 ("Lara Croft
// starring in...") is ATOMIC, record 10 ("...and the many blessings") is MICRO.
// The reference draws the MICRO line **1.572x wider at 0.962x the height**;
// this port drew them 1.020x / 1.071x, i.e. the same. Predicted 1.500 at 16:9
// against 1.572 measured - and the height being untouched is what says
// "squared" rather than "bigger".
//
// This also RETIRES the standing "the card's gold lines are uniformly ~27%
// smaller than the reference, so it is a BASE-scale question" item: the two
// gold lines are not uniform at all. Their HEIGHTS always matched (an earlier
// session measured 46 px each and drew the wrong conclusion from it); it is the
// WIDTH of one of them that was missing.
float NGMicroCharWidthFactor() {
	if (phd_winwidth <= 0 || phd_winheight <= 0) {
		return 1.0F;
	}
	const float f = 1.0F / (0.375F * (float)phd_winwidth / (float)phd_winheight);
	return (f > 0.0F) ? f : 1.0F;
}

void NGSetTrueTypeStyle(bool bold, bool italic, bool gradient, bool outline, float z_bias) {
	g_style_bold = bold;
	g_style_italic = italic;
	g_style_gradient = gradient;
	g_style_outline = outline;
	g_style_z_bias = z_bias;
}

int32_t NGMeasureTrueTypeString(const char *string, int32_t pixel_size) {
	if (!string || !*string || !NGTrueTypeFontAvailable()) {
		return 0;
	}
	if (!g_style_windows_font && NGDefaultWindowsFontActive()) {
		return NGDefaultWindowsFontLength(string, NULL, NULL);
	}
	// Measure with the face the CURRENTLY ARMED style would draw with, and do
	// NOT consume that style: the caller arms it once, measures, then draws.
	int32_t saved_face = g_active_face;
	g_active_face = ChooseFace(g_style_gradient, g_style_outline, g_style_fixed_pitch, g_style_requested_face);

	int32_t width = 0;
	if (NGIsUnicodeText(string)) {
		const NGUnicodeLayout *layout = NGLayoutUnicodeText(string, UnicodeStyle(g_active_face, pixel_size, g_style_windows_font,
		        g_style_width_factor, g_style_bold, g_style_italic, false, g_style_charset, g_style_right_to_left));
		if (layout && !layout->lines.empty()) {
			width = (int32_t)(layout->lines[0].width + 0.5F);
		}
		g_active_face = saved_face;
		return width;
	}
	// Reads the armed one-shot WITHOUT consuming it, like the face bits above:
	// the caller's sequence is arm, measure, draw.
	const NGSizeAtlas *a = GetSizeAtlas(g_active_face, pixel_size, WidthStretch(g_style_windows_font));
	if (a) {
		width = (int32_t)(MeasureLineWidth(string, a, NULL) + 0.5F);
	}

	g_active_face = saved_face;
	return width;
}

float NGTrueTypeLineAdvance(int32_t pixel_size) {
	if (!NGTrueTypeFontAvailable()) {
		return (float)pixel_size;
	}
	const int32_t face = ChooseFace(g_style_gradient, g_style_outline, g_style_fixed_pitch, g_style_requested_face);
	// A character set the face cannot show is drawn in another one (trng_unicode_text.h),
	// whose lines may stand farther apart.
	if (NGCharsetCodePage(g_style_charset) != 1252) {
		if (const NGUnicodeLayout *layout = NGLayoutUnicodeText(NG_UTF8_MARK " ", UnicodeStyle(face, pixel_size, g_style_windows_font,
		        1.0F, false, false, false, g_style_charset, false))) {
			return layout->line_advance;
		}
	}
	int32_t ascent = 0, descent = 0, line_gap = 0;
	stbtt_GetFontVMetrics(&g_font_info[face], &ascent, &descent, &line_gap);
	return (float)(ascent - descent + line_gap) * stbtt_ScaleForPixelHeight(&g_font_info[face], (float)pixel_size);
}

std::vector<std::string> NGWrapTrueTypeUnicodeText(const char *marked, int32_t width_px, int32_t pixel_size) {
	if (!NGTrueTypeFontAvailable()) {
		return { marked };
	}
	const int32_t face = ChooseFace(g_style_gradient, g_style_outline, g_style_fixed_pitch, g_style_requested_face);
	return NGWrapUnicodeText(marked, width_px, UnicodeStyle(face, pixel_size, g_style_windows_font, g_style_width_factor, g_style_bold,
	                                                        g_style_italic, false, g_style_charset, g_style_right_to_left));
}

static void NGInitTrueTypeFace(int32_t face, const std::string &desired_name);

NGTrueTypeStyle NGSaveTrueTypeStyle() {
	NGTrueTypeStyle s;
	s.bold = g_style_bold; s.italic = g_style_italic; s.gradient = g_style_gradient; s.outline = g_style_outline;
	s.fixed_pitch = g_style_fixed_pitch; s.windows_font = g_style_windows_font; s.underline = g_style_underline;
	s.right_to_left = g_style_right_to_left; s.requested_face = g_style_requested_face; s.charset = g_style_charset;
	s.quarter_turn = g_style_quarter_turn; s.width_factor = g_style_width_factor; s.z_bias = g_style_z_bias;
	return s;
}

void NGRestoreTrueTypeStyle(const NGTrueTypeStyle &s) {
	g_style_bold = s.bold; g_style_italic = s.italic; g_style_gradient = s.gradient; g_style_outline = s.outline;
	g_style_fixed_pitch = s.fixed_pitch; g_style_windows_font = s.windows_font; g_style_underline = s.underline;
	g_style_right_to_left = s.right_to_left; g_style_requested_face = s.requested_face; g_style_charset = s.charset;
	g_style_quarter_turn = s.quarter_turn; g_style_width_factor = s.width_factor; g_style_z_bias = s.z_bias;
}

void NGSetTrueTypeWindowsFontMetrics() {
	g_style_windows_font = true;
}

const char *NGWindowsFontFaceName(const char *name, int32_t *out_charset) {
	if (out_charset) {
		*out_charset = 0;
	}
	if (!name) {
		return nullptr;
	}
	const char *colon = strchr(name, ':');
	if (!colon) {
		return name;
	}
	// sscanf("%d") over the text before the ':' - leading blanks, a sign, then
	// digits; no digits at all is 0, as PrendiNumero's failure is.
	if (out_charset) {
		std::string prefix(name, (size_t)(colon - name));
		int32_t value = 0;
		if (sscanf(prefix.c_str(), "%d", &value) == 1) {
			*out_charset = value;
		}
	}
	return colon + 1;
}

bool NGWindowsFontBold(uint16_t wff_flags) {
	return (wff_flags & (NG_WFF_BOLD | NG_WFF_ULTRA_BOLD)) != 0 && (wff_flags & NG_WFF_LIGHT) == 0;
}

void NGSetTrueTypeWindowsFontFace(const char *face_name, uint16_t wff_flags) {
	g_style_fixed_pitch = false;
	g_style_requested_face = 0;
	// Arming a face is by definition a WindowsFont record's doing.
	g_style_windows_font = true;
	// CreaWindowsFont sets lfUnderline for WFF_UNDERLINE (log 1219).
	g_style_underline = (wff_flags & NG_WFF_UNDERLINE) != 0;

	// "CharSet:FaceName" (NGWindowsFontFaceName): the character set reads the text's bytes
	// (NGWindowsFontText, before the text gets here) and may choose another face.
	int32_t charset = 0;
	face_name = NGWindowsFontFaceName(face_name, &charset);
	g_style_charset = charset;
	g_style_right_to_left = (wff_flags & NG_WFF_FROM_RIGHT_TO_LEFT) != 0;

	// A face name that resolves wins outright in GDI's mapper - the pitch
	// request only breaks ties among substitutes, so a real face keeps its own
	// proportional advances. MatM's card, read right (log 1219 - until then the
	// port read its names 3 strings early and took font 1 for "Maiandra GD"
	// and font 2 for "Load"): font 1 names Verdana + FIXED_PITCH, a Windows face
	// drawn proportional - log 558's silhouette test of the walkthrough frame
	// ranked Verdana Bold first; font 2 names Maiandra GD + FIXED_PITCH, an
	// Office face: on the walkthrough's machine it was missing and the
	// substitute is the monospaced one the frame shows, where it is installed
	// it is drawn. Getting the rule backwards would monospace "Movement".
	//
	// Beyond that tie-break, the named face is now honoured for its own sake.
	// It is a NO-OP wherever the record names the face that face 0 already
	// baked, which is every case this renderer was tuned on - face 0 IS the
	// level's first named font. It only does anything when a record names a
	// DIFFERENT installed face, which is the case that used to draw in the
	// wrong typeface (see NG_TTF_FACE_REQUESTED).
	bool named_face_resolves = face_name && *face_name && SystemFontExists(face_name);

	if (named_face_resolves && g_loaded_font_name[0] != face_name) {
		// Cached by name inside NGInitTrueTypeFace, so re-arming the same face
		// every string costs a string compare, not a bake. A screen that
		// alternates two non-face-0 typefaces would thrash; none does.
		int32_t face = -1;
		for (int32_t i = NG_TTF_FACE_REQUESTED; i < NG_TTF_FACES && face < 0; i++) {
			if (g_have_loaded_any_font[i] && g_loaded_font_name[i] == face_name) {
				face = i;
			}
		}
		if (face < 0) {
			face = NG_TTF_FACE_REQUESTED;
			for (int32_t i = NG_TTF_FACE_REQUESTED + 1; i < NG_TTF_FACES; i++) {
				if (g_requested_face_used[i - NG_TTF_FACE_REQUESTED] < g_requested_face_used[face - NG_TTF_FACE_REQUESTED]) {
					face = i;
				}
			}
		}
		g_requested_face_used[face - NG_TTF_FACE_REQUESTED] = ++g_requested_face_clock;
		NGInitTrueTypeFace(face, std::string(face_name));
		if (g_font_available[face]) {
			g_style_requested_face = face;
		}
	}

	if (!(wff_flags & NG_WFF_FORCE_FIXED_PITCH)) {
		return;
	}
	if (named_face_resolves) {
		return;
	}

	g_style_fixed_pitch = true;
}

bool NGStringFitsTrueTypeFont(const char* s, int32_t *out_offending_byte, int32_t *out_offset) {
	if (!s) {
		return true;
	}
	return StringInRange(s, out_offending_byte, out_offset);
}

// Shared tail of the per-face loaders: stand up `face`'s stbtt_fontinfo from
// already-loaded file bytes and mark it available or not. `cache_key` is what
// the caller's "already loaded" early-out compares against. Empty `data` means
// resolution failed, which is recorded (not retried) so a missing font costs
// one probe rather than one per frame.
static bool AdoptFaceFontData(int32_t face, const std::string &cache_key, std::vector<uint8_t> &&data) {
	g_have_loaded_any_font[face] = true;
	g_loaded_font_name[face] = cache_key;
	g_face_family[face].clear();

	if (data.empty()) {
		g_font_available[face] = false;
		InvalidateFaceAtlases(face);
		return false;
	}

	g_font_file_data[face] = std::move(data);

	int32_t font_offset = stbtt_GetFontOffsetForIndex(g_font_file_data[face].data(), 0);
	if (font_offset < 0) {
		font_offset = 0;
	}

	if (!stbtt_InitFont(&g_font_info[face], g_font_file_data[face].data(), font_offset)) {
		g_font_available[face] = false;
		g_font_file_data[face].clear();
		return false;
	}

	g_font_available[face] = true;
	// A different typeface has different metrics - drop the cached average
	// character width so WidthStretch() re-measures it for this one.
	g_face_avg_char_width_em[face] = -1.0F;

	// The face actually changed - every atlas baked from it is stale.
	InvalidateFaceAtlases(face);
	return true;
}

static void NGInitTrueTypeFace(int32_t face, const std::string &desired_name) {
	if (g_have_loaded_any_font[face] && desired_name == g_loaded_font_name[face]) {
		return;
	}

	std::vector<uint8_t> new_font_data;
	if (desired_name.empty() && face != 0) {
		// No narration override configured - the face stays unavailable and
		// narration falls back to face 0.
		AdoptFaceFontData(face, desired_name, std::vector<uint8_t>());
		return;
	}
	if (!FindAndLoadSystemFont(desired_name.c_str(), &new_font_data)) {
		new_font_data.clear();
	}
	AdoptFaceFontData(face, desired_name, std::move(new_font_data));
}

// The fixed-pitch fallback face. Independent of level content (it models
// GDI's mapper, not anything the level authored), so it is probed once for
// the whole process rather than re-resolved per level.
static void NGInitFixedPitchFace() {
	if (g_have_loaded_any_font[NG_TTF_FACE_FIXED_PITCH]) {
		return;
	}

	std::vector<uint8_t> data;
	std::string resolved;
	for (size_t i = 0; i < sizeof(MONOSPACE_FALLBACK_FONT_NAMES) / sizeof(MONOSPACE_FALLBACK_FONT_NAMES[0]); i++) {
		if (ResolveSystemFontByName(MONOSPACE_FALLBACK_FONT_NAMES[i], &data)) {
			resolved = MONOSPACE_FALLBACK_FONT_NAMES[i];
			break;
		}
		data.clear();
	}

	bool ok = AdoptFaceFontData(NG_TTF_FACE_FIXED_PITCH, resolved, std::move(data));
	if (T4P_GETENV("T4P_DEBUG_TTF_TRACE")) {
		if (ok) {
			fprintf(stderr, "TTF_TRACE: fixed-pitch fallback face = \"%s\"\n", resolved.c_str());
		} else {
			fprintf(stderr, "TTF_TRACE: fixed-pitch fallback face unavailable (no monospaced system font)\n");
		}
		fflush(stderr);
	}
}

void NGInitTrueTypeFont() {
	// Re-checked every call (cheap - a small table scan + a string compare)
	// rather than a load-once flag, so a differently-authored WindowsFont
	// name in a later-loaded level is actually picked up instead of being
	// stuck with whichever font the very first level happened to want.
	NGInitTrueTypeFace(0, ResolveLevelPreferredFontName());

	// Face 1: the mod config's narration override (e.g. MatM's bitmap font
	// page is drawn from ITC Kristen - naming it here renders narration in
	// the page's source typeface).
	const char *narration = get_game_mod_level_font_info(gfCurrentLevel)->narration_ttf_font;
	NGInitTrueTypeFace(1, narration ? std::string(narration) : std::string());

	// Face 2: the monospaced face GDI's mapper would substitute for an
	// unresolvable WFF_FORCE_FIXED_PITCH font. Probed once per process.
	NGInitFixedPitchFace();

	// T4P_DEBUG_WINDOWS_FONTS reports each loaded face's horizontal stretch
	// here rather than from the record dump above: the faces exist by now.
	if (T4P_GETENV("T4P_DEBUG_WINDOWS_FONTS")) {
		const int32_t saved_face = g_active_face;
		for (int32_t face = 0; face < NG_TTF_FACES; face++) {
			if (!g_font_available[face]) {
				continue;
			}
			g_active_face = face;
			WidthStretch(true);   // the GDI figure; reports once per (face, value)
		}
		g_active_face = saved_face;
	}
}

bool NGTrueTypeFontAvailable() {
	// Escape hatch (also useful for testing the classic-bitmap-font
	// fallback path deliberately): forces every caller back onto
	// PrintStringScaled regardless of whether a system font was found.
	if (T4P_GETENV("T4P_DEBUG_DISABLE_TTF_FONT")) {
		return false;
	}

	NGInitTrueTypeFont();
	return g_font_available[0] || g_font_available[1];
}

bool NGPrintTrueTypeString(int32_t x, int32_t y, uint32_t rgb_color, int32_t pixel_size, const char* string, uint16_t flags) {
	bool dbg_trace = T4P_GETENV("T4P_DEBUG_TTF_TRACE") != nullptr;

	// Snapshot and reset the one-shot style BEFORE any early return, so it can
	// never leak onto a later unrelated line - a turn, an underline or a face
	// left armed by a call that fell back to the classic font would otherwise
	// land on the next print, which need not re-arm them (narration arms only
	// its style). Until log 1219 only the turn was taken here and the rest after
	// the range test below.
	const int32_t st_quarter_turn = g_style_quarter_turn;
	g_style_quarter_turn = 0;
	bool st_bold = g_style_bold, st_italic = g_style_italic;
	bool st_gradient = g_style_gradient, st_outline = g_style_outline;
	bool st_fixed_pitch = g_style_fixed_pitch;
	const int32_t st_requested_face = g_style_requested_face;
	bool st_windows_font = g_style_windows_font;
	bool st_underline = g_style_underline;
	const int32_t st_charset = g_style_charset;
	const bool st_right_to_left = g_style_right_to_left;
	float st_width_factor = g_style_width_factor;
	float st_z_bias = g_style_z_bias;
	g_style_bold = g_style_italic = g_style_gradient = g_style_outline = false;
	g_style_fixed_pitch = false;
	g_style_requested_face = 0;
	g_style_windows_font = false;
	g_style_underline = false;
	g_style_charset = 0;
	g_style_right_to_left = false;
	g_style_width_factor = 1.0F;
	g_style_z_bias = 0.0F;

	// DefaultWindowsFont= (log 1324): a text of the game's own letters that this renderer
	// stands in for goes back to its caller, whose PrintString draws it in that font.
	if (!st_windows_font && NGDefaultWindowsFontActive()) {
		return false;
	}

	if (!NGTrueTypeFontAvailable()) {
		if (dbg_trace) {
			fprintf(stderr, "TTF_TRACE: font unavailable, falling back. string=\"%.40s\"\n", string ? string : "(null)");
			fflush(stderr);
		}
		return false;
	}

	if (!string || !*string) {
		return true;
	}

	// A text in another script (trng_unicode_text.h, log 1324): its own layout and its own
	// glyphs, the same colour, sorting and turning as every other text here.
	if (NGIsUnicodeText(string)) {
		g_active_face = ChooseFace(st_gradient, st_outline, st_fixed_pitch, st_requested_face);
		const NGUnicodeLayout *layout = NGLayoutUnicodeText(string, UnicodeStyle(g_active_face, pixel_size, st_windows_font, st_width_factor,
		        st_bold, st_italic, st_underline, st_charset, st_right_to_left));
		if (!layout) {
			return false;
		}
		const uint32_t color = (rgb_color & 0x00FFFFFF) | GlobalAlpha;
		g_pass_z_bias = st_z_bias;
		g_pass_shear = 0.0F;   // a lean is in the glyphs already
		g_pass_color_bottom = 0;
		g_pass_turn = st_quarter_turn;
		g_pass_turn_x = (float)(x + phd_winxmin);
		g_pass_turn_y = (float)(y + phd_winymin);
		DrawUnicodePass(x, y, flags, *layout, color, 0xFF000000);
		if (layout->synthetic_bold) {
			const int32_t bo = pixel_size / 24 < 1 ? 1 : pixel_size / 24;
			DrawUnicodePass(x + bo, y, flags, *layout, color, 0xFF000000);
		}
		g_pass_z_bias = 0.0F;
		g_pass_turn = 0;
		return true;
	}

	int32_t bad_byte = 0, bad_offset = 0;
	if (!StringInRange(string, &bad_byte, &bad_offset, st_windows_font)) {
		if (dbg_trace) {
			const char *kind = bad_byte == 9    ? " = TAB (layout only, colour survives)"
			                 : bad_byte < 20    ? " = CLASSIC-FONT COLOUR ESCAPE, overrides the caller's colour"
			                                    : " = out-of-atlas character";
			fprintf(stderr, "TTF_TRACE: string out of range at offset %d: byte %d (%#04x)%s - falling back. string=\"%.60s\"\n",
			        bad_offset, bad_byte, bad_byte, kind, string);
			fflush(stderr);
		}
		return false;
	}

	if (dbg_trace) {
		fprintf(stderr, "TTF_TRACE: drawing x=%d y=%d rgb=%#08x pixel_size=%d flags=%#x string=\"%.40s\"\n", x, y, rgb_color, pixel_size, flags, string);
		fflush(stderr);
	}

	// Face selection MUST come before the atlas lookup and before the
	// vertical metrics are read below: both address g_active_face, and this
	// used to sit after them, so every call baked its atlas and took its
	// ascent/scale from whatever face the PREVIOUS call happened to leave
	// active. With faces 0/1 that self-corrected a frame later and hid; face 2
	// is a monospaced face with quite different metrics, so it would not have.
	//
	// Narration styling (gradient/outline) draws with the override face when
	// one is configured and installed; everything else - the WINDOWS FONT
	// title-card lines above all - keeps the level's own authored face. A
	// WFF_FORCE_FIXED_PITCH font whose face did not resolve overrides both.
	g_active_face = ChooseFace(st_gradient, st_outline, st_fixed_pitch, st_requested_face);

	// Every horizontal term used to go through an x_scale; it is now baked
	// into the atlas (see the bake notes at the top). The MICRO-char width
	// factor rides on the same stretch.
	const float x_stretch = WidthStretch(st_windows_font) * st_width_factor;
	const NGSizeAtlas *atlas = GetSizeAtlas(g_active_face, pixel_size, x_stretch);
	if (!atlas) {
		if (dbg_trace) {
			fprintf(stderr, "TTF_TRACE: atlas bake failed, falling back.\n");
			fflush(stderr);
		}
		return false;
	}
	const int32_t slot = (int32_t)(atlas - g_size_atlases);

	if (T4P_GETENV("T4P_DEBUG_TEXTURE_POOL_TRACE")) {
		fprintf(stderr, "TEXTURE_POOL_TRACE: draw GlobalCounter=%u face=%d slot=%d nTextures=%d g_texture_pool_generation=%d\n",
		        (uint32_t)GlobalCounter, g_active_face, slot, nTextures, g_texture_pool_generation);
		fflush(stderr);
	}

	// T4P_DEBUG_TTF_METRICS - what this line is ACTUALLY laid out with: the
	// atlas it samples, the pixel_size it was asked for, the stretch, and the
	// PEN WIDTH the advances add up to.
	//
	// The pen width is the point. Measuring text off a screenshot is how every
	// question about this renderer gets answered, and a screenshot measurement
	// is only as good as its mask: on Movement At The Monastery's title card a
	// red mask over the whole frame silently swept in the scene's red foliage
	// and reported a 852 px word that is really 724 px - which then "proved"
	// that changing x_scale did nothing, because the contamination did not move
	// when the text did. One printed number would have caught it: 719.3 px of
	// advances cannot draw an 852 px word.
	if (T4P_GETENV("T4P_DEBUG_TTF_METRICS")) {
		static int32_t last_face = -1, last_size = -1;
		if (g_active_face != last_face || pixel_size != last_size) {
			last_face = g_active_face; last_size = pixel_size;
			fprintf(stderr, "TTF_METRICS: face=%d \"%.24s\" pixel_size=%d bake_px=%d slot=%d "
			        "stretch=%.4f pen_width=%.1f windows_font=%d bold=%d italic=%d text=\"%.24s\"\n",
			        g_active_face, g_loaded_font_name[g_active_face].c_str(), pixel_size,
			        (int32_t)((float)pixel_size / atlas->draw_scale + 0.5F), slot, x_stretch,
			        MeasureLineWidth(string, atlas, NULL),
			        (int32_t)st_windows_font, (int32_t)st_bold, (int32_t)st_italic, string);
			fflush(stderr);
		}
	}

	int32_t ascent, descent, line_gap;
	stbtt_GetFontVMetrics(&g_font_info[g_active_face], &ascent, &descent, &line_gap);
	float font_scale = stbtt_ScaleForPixelHeight(&g_font_info[g_active_face], (float)pixel_size);
	float line_advance = (float)(ascent - descent + line_gap) * font_scale;
	// Matches PrintStringScaled's fixed-16px blank-line special case
	// (text.cpp), scaled proportionally to this call's requested size
	// instead of assuming the classic font's own reference size.
	float blank_line_advance = (float)pixel_size * (16.0F / 24.0F);
	// GDI text (DrawText) gives an empty line its full height; only the
	// classic-font substitute keeps PrintStringScaled's shorter blank line.
	if (st_windows_font) {
		blank_line_advance = line_advance;
	}

	// Do NOT run this through CalcColorSplit. That split is built for the 3D-lit
	// geometry shader, which ADDS .specular back onto .color to recover the
	// overflow it parks there; this text shader does not - it uses .color as a
	// plain multiplicative tint and reads only .specular's ALPHA, as an unrelated
	// volumetric-fog factor. So the overflow is simply lost and every channel
	// above half brightness comes back clamped to 255: gold 0xE0B040 (224,176,64)
	// became (255,255,128), a pale desaturated yellow that reads on screen as
	// silver-grey. Measured on a captured frame before this fix, the narration's
	// brightest pixels were (155,134,131) - nearly neutral - where the requested
	// colour has red at 3.5x blue.
	//
	// This is the identical mistake the classic font made and fixed (see the long
	// comment on SetNGSubtitleFontColor in text.cpp, confirmed there by a Metal
	// GPU capture). It survived here because the two paths were fixed at
	// different times and only the classic one was under investigation. Store the
	// RGB directly and leave .specular's RGB zeroed, exactly as that path does.
	// GlobalAlpha is still applied, which is what CalcColorSplit did with it, so
	// text keeps fading with the screen.
	uint32_t vertex_color = (rgb_color & 0x00FFFFFF) | GlobalAlpha;
	uint32_t vertex_specular = 0xFF000000;

	if (dbg_trace) {
		fprintf(stderr, "TTF_TRACE: vertex_color=%#010x vertex_specular=%#010x bgfx_volumetric_fog_color=(%.3f,%.3f,%.3f,%.3f)\n",
		        vertex_color, vertex_specular, bgfx_volumetric_fog_color[0], bgfx_volumetric_fog_color[1], bgfx_volumetric_fog_color[2], bgfx_volumetric_fog_color[3]);
		fflush(stderr);
	}

	// PrintStringScaled's x/y are viewport-relative (DrawCharScaled shifts
	// by phd_winxmin/phd_winymin internally before building vertices) -
	// match that convention so this is a drop-in replacement for callers
	// already computing x/y for PrintStringScaled. y is also meant as the
	// TOP of the text (matching CHARDEF's y_offset-from-top convention),
	// not stb_truetype's native baseline-relative pen position, so shift
	// down by the scaled ascent once up front - unless the caller already
	// passed a real baseline (NG_TTF_FLAG_BASELINE_Y), e.g. a
	// PARAM_PRINT_TEXT record's own Y_Position field.
	float ascent_scaled = (float)ascent * font_scale;
	float shear_px = st_italic ? (float)pixel_size * 0.21F : 0.0F;

	// WFF_UNDERLINE: the face's own underline, as GDI takes it from the font -
	// the 'post' table's underlinePosition (the line's top, font units above the
	// baseline: negative is below) and underlineThickness, scaled like the rest
	// of the cell and rounded to whole pixels, at least one pixel thick.
	g_pass_underline_top = 0;
	g_pass_underline_h = 0;
	if (st_underline) {
		int32_t ul_pos = 0, ul_thick = 0;
		FaceUnderlineMetrics(g_active_face, &ul_pos, &ul_thick);
		g_pass_underline_top = (int32_t)lroundf(-(float)ul_pos * font_scale);
		g_pass_underline_h = (int32_t)lroundf((float)ul_thick * font_scale);
		if (g_pass_underline_h < 1) g_pass_underline_h = 1;
	}

	// A turned string turns every pass about this call's own reference point
	// (DrawStringPass's pen origin before alignment, in screen pixels).
	g_pass_turn = st_quarter_turn;
	g_pass_turn_x = (float)(x + phd_winxmin);
	g_pass_turn_y = (float)(y + phd_winymin);

	// Outline first, deepest: four dark passes offset one step in each
	// direction - the TTF equivalent of the outline MatM bakes into its
	// bitmap font page.
	if (st_outline) {
		// Reference comparison ("Croft" closeup): the original's outline is
		// thinner than glyph_size/14 - it is the bitmap font page's baked
		// 1px edge, upscaled. size/20 matches it at subtitle sizes.
		int32_t o = pixel_size / 20;
		if (o < 1) o = 1;
		uint32_t dark = ((vertex_color >> 2) & 0x003F3F3F) | (vertex_color & 0xFF000000);
		g_pass_z_bias = st_z_bias + 4.0F;
		g_pass_shear = shear_px;
		g_pass_color_bottom = 0;
		DrawStringPass(x - o, y, flags, string, atlas, slot, ascent_scaled, line_advance, blank_line_advance, dark, vertex_specular);
		DrawStringPass(x + o, y, flags, string, atlas, slot, ascent_scaled, line_advance, blank_line_advance, dark, vertex_specular);
		DrawStringPass(x, y - o, flags, string, atlas, slot, ascent_scaled, line_advance, blank_line_advance, dark, vertex_specular);
		DrawStringPass(x, y + o, flags, string, atlas, slot, ascent_scaled, line_advance, blank_line_advance, dark, vertex_specular);
	}

	// Main pass (+ a 1-step-right second pass for faux bold - GDI gets real
	// weights from the typeface, our baked atlas has only the regular one).
	g_pass_z_bias = st_z_bias;
	g_pass_shear = shear_px;
	g_pass_color_bottom = 0;
	uint32_t main_color = vertex_color;
	if (st_gradient) {
		// Reference ("Croft" closeup): the original's gradient runs from a
		// PALE version of the colour at the top down to the authored colour
		// itself - lit from above - not from the colour down into shadow.
		// Lighten the top by half the distance to white; the bottom keeps the
		// authored gold, which is already the closeup's orange.
		uint32_t r = (vertex_color >> 16) & 0xff, g = (vertex_color >> 8) & 0xff, b = vertex_color & 0xff;
		uint32_t lr = r + (255 - r) / 2, lg = g + (255 - g) / 2, lb = b + (255 - b) / 2;
		main_color = (lr << 16) | (lg << 8) | lb | (vertex_color & 0xFF000000);
		g_pass_color_bottom = vertex_color;
	}
	DrawStringPass(x, y, flags, string, atlas, slot, ascent_scaled, line_advance, blank_line_advance, main_color, vertex_specular);
	if (st_bold) {
		int32_t bo = pixel_size / 24;
		if (bo < 1) bo = 1;
		DrawStringPass(x + bo, y, flags, string, atlas, slot, ascent_scaled, line_advance, blank_line_advance, main_color, vertex_specular);
	}
	g_pass_z_bias = 0.0F;
	g_pass_shear = 0.0F;
	g_pass_color_bottom = 0;
	g_pass_turn = 0;
	g_pass_underline_h = 0;

	return true;
}

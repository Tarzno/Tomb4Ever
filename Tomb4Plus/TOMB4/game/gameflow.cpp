#include "../tomb4/pch.h"
#include "../tomb4/save_convert.h"
#include "../tomb4/level_facts.h"
#include "../tomb4/ask.h"
#include "gameflow.h"
#include "../tomb4/progress.h"
#include "trng/trng_demo.h"
#include "trng/trng_fmv.h"
#include "trng/trng_plugin_bass.h"   // Plugin_BASS (log 1121)
#include "trng/trng_deserteagle.h"   // Plugin_DesertEagle (log 1128)
#include "trng/trng_chocolatefan.h"  // Plugin_AODfanChocolateFanTR1 (log 1265)
#include "trng/trng_particlesystem.h"
#include "trng/trng_diary.h"
#include "../specific/function_stubs.h"
#include "trng/trng_arithmetic.h"
#include "../specific/fmv.h"
#include "../specific/output.h"
#include "savegame.h"
#include "objects/vehicles/boat.h"
#include "../tomb4/tomb4plus/t4plus_objects.h"
#include "../specific/specificfx.h"
#include "../specific/file.h"
#include "../specific/function_table.h"
#include "items.h"
#include "lot.h"
#include "../specific/polyinsert.h"
#include "spotcam.h"
#include "health.h"
#include "sound.h"
#include "../specific/audio.h"
#include "camera.h"
#include "control.h"
#include "tomb4fx.h"
#include "../specific/dxsound.h"
#include "text.h"
#include "../specific/trng_ttf_font.h"
#include "deltapak.h"
#include "draw.h"
#include "../specific/LoadSave.h"
#include "../specific/gamemain.h"
#include "newinv.h"
#include "../specific/dxshell.h"
#include "../specific/input.h"
#include "../specific/3dmath.h"
#include "lara.h"
#include "hair.h"
#include "../tomb4/tomb4.h"
#include "trng/trng_flep_patches.h"

#include "trng/trng.h"
#include "trng/trng_drones.h"
#include "trng/trng_progressive_action.h"
#include "trep/furr.h"
#include "collide.h"
#include "lara_states.h"
#include "trep/esse.h"
#include "trng/trng_triggergroup.h"
#include "trng/trng_action.h"
#include "trng/trng_script_parser.h"
#include "trng/trng_akyvmix.h"
#include "trng/trng_font.h"
#include "trng/trng_extra_state.h"   // NGTextPresetPlace
#include "../tomb4/mod_config.h"
#include "../tomb4/tomb4plus/t4plus_weather.h"
#include "../specific/platform.h"
#include "../specific/winmain.h"
#include "../specific/bgfx.h"
#include "../tomb4/tomb4plus/t4plus_mirror.h"
#include "../tomb4/tomb4plus/t4plus_inventory.h"
#include "trep/trep_extras.h"
#include "trng/trng_default_font.h"
#include "../specific/trng_unicode_text.h"

int16_t CreditGroups[18] = {
	0,
	TXT_PC_Programmer,
	TXT_PSX_Programmers,
	TXT_Additional_Programming,
	TXT_Additional_Programmers,
	TXT_AI_Programming,
	TXT_Animators,
	TXT_Level_Designers,
	TXT_FMV_Sequences,
	TXT_Additional_Artwork,
	TXT_Music_Sound_FX,
	TXT_Original_Story,
	TXT_Script,
	TXT_Producer,
	TXT_QA,
	TXT_Executive_Producers,
	TXT_Additional_Sound_FX,
	0
};

const char* CreditsTable[] {
	"%01",
	"Richard Flower", "0",

	"%05",
	"Tom Scutt", "0",

	"%02",
	"Chris Coupe", "Martin Gibbins", "Derek Leigh-Gilchrist", "0",

	"%03",
	"Martin Jensen", "0",

	"%06",
	"Phil Chapman", "Jerr O'Carroll", "0",

	"%07",
	"Andrea Cordella", "Pete Duncan", "Jamie Morton", "Richard Morton", "Andy Sandham", "Joby Wood", "0",

	"%08",
	"Peter Barnard", "David Reading", "Matt Furniss", "Simeon Furniss", "John Lilley", "0",

	"%09",
	"Damon Godley", "Mark Hazelton", "Steve Huckle", "Steve Hawkes", "Darren Wakeman", "0",

	"%10",
	"Peter Connelly", "0",

	"%16",
	"Martin Iveson", "0",

	"%11",
	"Pete Duncan", "Dr Kieron O'Hara", "Richard Morton", "Andy Sandham", "0",

	"%12",
	"Hope Canton", "Andy Sandham", "0",

	"%13",
	"Troy Horton", "0",

	"%14",
	"Tiziano Cirillo", "Nick Conelly", "Hayos Fatunmbi", "Paul Field", "Steve Wakeman", "Dave Ward", "Jason Churchman", "0",

	"%15",
	"Jeremy H. Smith", "Adrian Smith",

	"0",
	"Tomb Raider IV Community Edition",
	"Troye", "ChocolateFan",

	"0",
	"Tomb4Plus Engine",
	"Saracen"
};

GAMEFLOW* Gameflow;
PHD_VECTOR gfLoadCam;
PHD_VECTOR gfLoadTarget;
uint8_t gfLoadRoom = 255;
PHD_VECTOR gfLensFlare;
CVECTOR gfLensFlareColour;
CVECTOR gfDistanceFog = { 0, 0, 0, 0 };
CVECTOR gfVolumetricFog = { 0, 0, 0, 0 };
CVECTOR gfLayer1Col;
CVECTOR gfLayer2Col;
uint16_t* gfStringOffset;
uint16_t* gfFilenameOffset;
uint8_t* gfScriptFile;
uint8_t* gfLanguageFile;
char* gfStringWad;
char* gfFilenameWad;

// See gfStringWad's own loading code (DoGameflow) for the full explanation -
// flip 207/208 (PSX/PC strings) index relative to these bases within that
// same gfStringOffset[]/gfStringWad table, not ng_strings[].
int32_t gfNumStandardStrings = 0;
int32_t gfNumPSXStrings = 0;
int32_t gfNumStrings = 0;
int32_t gfMirrorZPlane;
int32_t gfStatus = 0;
uint16_t gfLevelFlags;
uint8_t gfCurrentLevel;
uint8_t gfLevelComplete;
GameFlowGameMode gfGameMode = GF_GAME_MODE_TITLE;
// -1 = "no Mirror= for this level". The two resets in the gameflow loop run
// AFTER a level returns, so without this initialiser the FIRST level loaded
// (the title) would still see the zero-initialised value and register a
// mirror for its room 0. Log 459.
int16_t gfMirrorRoom = -1;
uint8_t gfNumMips = 0;
uint8_t gfRequiredStartPos;
uint8_t gfMips[8];
uint8_t gfLevelNames[255];
int16_t gfLevelFilenames[255];
int8_t gfUVRotate;
int8_t gfLayer1Vel;
int8_t gfLayer2Vel;

uint32_t GameTimer;
static bool title_extra_entry;   // the title menu shows TREP's fifth entry this frame (log 785)
uint8_t bDoCredits = 0;
bool JustLoaded = 0;

int8_t DEL_playingamefmv = 0;
int8_t skipped_level = 0;
int8_t Chris_Menu = 0;
int8_t title_controls_locked_out;

uint8_t gfLegend;
int32_t gfLegendTime = 0;

// Which of the three writers of gfLegend put the current string there. Only
// flipeffect 65 gets the level's TextFormat= styling - the manual scopes that
// command to "text printed using the print text flip-effect", so CMD_LEGEND's
// level-name caption and the FURR plugin's legend keep the stock look.
bool ng_legend_from_print_flipeffect = false;

// See gameflow.h's comment on these two - kept fully independent from
// gfLegend/gfLegendTime above.
uint16_t ng_extra_legend_string_id = 0;
int32_t ng_extra_legend_time = 0;

// Font slot 9 is otherwise unused by the engine (see text.cpp's
// ShadeFromTo comment) - dedicated to a fixed warm yellow-orange matching
// the reference TRNG engine's narration subtitle color. The reference also
// renders this text noticeably smaller than this engine's default glyph
// scale (large enough to run off the right edge of the screen at 1.0), so
// NG-extra subtitles use their own reduced PrintStringScaled scale instead
// of plain PrintString. These are still used as the fallback whenever the
// real TrueType renderer (trng_ttf_font.h) isn't available or declines a
// particular string (e.g. non-ASCII).
static const uint8_t NG_SUBTITLE_COLOR = 9;
// MEASURED from reference frames of the original engine (2026-08-02), by
// solving the font's own metrics rather than comparing band heights by eye -
// two earlier attempts at this number (1.06, then 0.63) were both derived from
// eyeballed band heights and both wrong.
//
// Method, on three frames of MatM's intro flyby showing Yeshe narration:
//   - The render height is the whole video frame (phd_winymax+1 includes the
//     flyby letterbox, which output.cpp draws ONTO the render surface at y=0
//     and y=winheight-h). Do NOT normalise to the non-black "game area": that
//     was the error behind the 1.06 overshoot.
//   - For each subtitle line, measure the total ink width in pixels, then
//     invert stb_truetype's own sizing: pixel_size = ink_px * (ascent-descent)
//     / ink_units, with ink_units the exact pen-advanced glyph-bbox extent.
//     Total ink width is robust to the colour threshold (the few clipped edge
//     pixels are ~0.1% of a 1600px line); ink HEIGHT is not - thresholding
//     erodes ~19% off thin ascender tips and descender tails, which is what
//     made an earlier vertical fit read ~68px against this method's ~82px.
//
// Five lines of very different length and letter mix agree on one shared size
// to 1.10% RMS. That tightness is itself the evidence for the model: the same
// fit against Fira Sans/Calibri/Aptos/Maiandra/Roboto lands at 1.8-3.3%, and a
// fixed-pitch variant degenerates - so the face really is ITC Kristen at
// natural proportional advances. A per-glyph aspect check over 145 isolated
// glyphs (median measured/font aspect 0.989) rules out any horizontal stretch
// in the source video, which would otherwise have inflated every width.
//
// pixel_size / render_height came out at 0.0515, i.e. 0.0515 / (13.5/240).
// NOTE none of MatM's narration records carries an FT_SIZE_ flag (all are
// 0x800 = ATOMIC, decoded as a no-op, plus an alignment nibble), so
// NGSubtitleSizeScale is 1.0 for them and this base is measured directly.
//
// RESOLVED to the per-mille rule (2026-08-02, same day): this is now
// 50/1000 of screen height, i.e. 0.050 / (13.5/240) = 0.8889. The flyby
// measurement above landed at 0.915, 2.9% high; two later, independent
// in-frame comparisons both put the true value back on the round 50:
//   - In play the narration read slightly LARGE.
//   - "Current Objective:" measured against the same line in a reference
//     frame gives ours/original = 1.0285, and 0.915/0.889 = 1.0292.
// A same-frame ratio against the identical string beats an absolute
// derivation - it cancels the render-height estimate, which is where the
// flyby number's residual error lived. This level's WindowsFont records
// carrying size=70/50/50 is the same rule showing through, and it makes the
// constant a DERIVATION rather than a fitted value.
static const float NG_SUBTITLE_GLYPH_SCALE = 0.050F / (13.5F / 240.0F);

// Same visual color as NG_SUBTITLE_COLOR above, as a real 24-bit value for
// the TrueType renderer (which takes actual RGB, not a FontShades palette
// index). Since log 976 only what a NEUTRAL colour becomes on the smooth face
// when the level's letters are themselves coloured - NGNeutralTextRGB.
static const uint32_t NG_SUBTITLE_COLOR_RGB = 0x00E0B040; // (224,176,64)

// Pixel size for the TrueType renderer that renders at roughly the same
// on-screen height today's NG_SUBTITLE_GLYPH_SCALE-scaled classic-font
// subtitle text already renders at, scaling with screen resolution like
// every other size in this renderer.
//
// This is the base size for BOTH text paths, so a change here moves all of
// them together: the record-less gfLegend/flip64/65 path uses it as-is, and
// the PARAM_PRINT_TEXT path multiplies it by NGSubtitleSizeScale(record).
// (An earlier version of this comment claimed the record path did not come
// through here, which is wrong - see the call at "pixel_size = ..." below.)
static int32_t NGSubtitleTrueTypePixelSize() {
	return (int32_t)((phd_winymax + 1) * (13.5F / 240.0F) * NG_SUBTITLE_GLYPH_SCALE);
}

// Per-level subtitle-size factor, applied to the calibrated base above.
//
// What TRNG actually does (RE'd from Tomb_NextGeneration.dll; engineering-log
// 338+340): the print-text glyph SIZE is category-based (FONT_SIZE_TOMB/LITTLE/
// BIG, a near-FIXED size), NOT a per-level closed form. The DLL lays print-text
// POSITION out in a fixed 640x480 reference (x*screenW/640, y*screenH/480;
// transform 0x100755e5), and pRowCharHeight (StrGlobAddr+0xac, "height of the old
// standard char") is a LINE-POSITION offset added to Y (0x100bf404: Y +=
// pRowCharHeight*0.7), not a size input. (An earlier note (339) mis-read that Y
// offset as a size law "pRowCharHeight*0.7*screenH/480" - RETRACTED; the size has
// no per-level formula to derive, so there is no deterministic replacement for the
// calibration below.)
//
// So the faithful approach is our calibrated base times this small per-level
// factor. Anchors from ORIGINAL-game screenshots (never measure the reference from
// OUR renderer - that is circular): MatM's Yeshe narration is 3.71-3.79% of screen
// H and our engine already renders it at 3.78% -> factor 1.00; the original ABC
// intro letter is 3.37% -> ABC needs 0.89 (and its 6-line letter then fits).
//
// Keyed on custom_glyph_scale_height (tomb4.exe's HEIGHT global; ABC 600, default
// 240) because in the whole installed corpus that is a PERFECT correlate for the
// two rendering regimes: every level that customizes HEIGHT (ABC 600, AoD 768,
// Kitten 840, Biohazard 1124, Avalon/Himalayan 600) also ships its own classic
// custom_font_table and narrates via the classic path, while every default-240
// level uses DEFAULT_CHAR_TABLE and a narration_ttf_font (Monastery = Kristen ITC).
// The two-point calibration {240 -> 1.00, 600 -> 0.89} interpolates the rest close
// to 1 (AoD 768 -> 0.87, Biohazard 1124 -> 0.86). NB the classic GLYPH-height ratio
// runs the OTHER way (ABC glyphs ~1.1x default), which is extra proof the subtitle
// size is not a glyph-metric law - it is the classic-vs-TTF rendering regime that
// differs, and HEIGHT is the marker for it.
static float NGSubtitleFontRefFactor() {
	int32_t ref = custom_glyph_scale_height;
	if (ref <= 0) {
		return 1.0F;
	}
	float f = 0.817F + 0.183F * (float)DEFAULT_GLYPH_SCALE_HEIGHT / (float)ref;
	if (f > 1.2F) f = 1.2F;   // guard a pathologically small ref
	return f;
}

// The classic bitmap fallback needs the LEVEL'S OWN glyph normalisation, which
// the TrueType path has no equivalent of.
//
// PrintString draws every other piece of classic text at
// DEFAULT_GLYPH_SCALE_{WIDTH,HEIGHT} / custom_glyph_scale_{width,height} - that
// ratio is what cancels InitFont's /512 and /240 pre-scale and lands on the
// exe's raw_texel * screen / HEIGHT formula (see docs/text-rendering.md). The
// subtitle fallback used to hand PrintStringScaled the TrueType-calibrated
// subtitle scale ALONE, i.e. as if every level had the default 512/240
// reference. On a level that customises it that is enormous: TRBiohazard is
// 2000/1124, so its one accented subtitle line came out ~3.6x too tall, ~3.0x
// too wide, and ran off the right edge of the screen. It went unnoticed for so
// long because on a default-240 level both factors are exactly 1.
//
// NGSubtitleFontRefFactor is deliberately NOT applied here. That factor exists
// to make the TRUETYPE path imitate the size the original renders classic
// narration at; the classic path IS that path, so applying it again would
// shrink the fallback below the level's own text.
static float NGSubtitleSizeScale(const NG_PRINT_TEXT *record);   // defined below

// While a "print with the current settings" line is being sized and drawn:
// the size byte it captured when it was printed (flipeffect 81's, see above).
// It REPLACES the size bits of the FT word the record-less paths fall back
// on, which are the level's TextFormat= bits - in the DLL they are one byte.
static int32_t ng_draw_print_size_byte = -1;
struct NGPrintSizeByteScope {
	int32_t saved;
	explicit NGPrintSizeByteScope(const NG_PRINT_STYLE &style) : saved(ng_draw_print_size_byte) {
		ng_draw_print_size_byte = style.size_byte != NG_PRINT_STYLE_UNSET ? (int32_t)(style.size_byte & 0xFF) : -1;
	}
	~NGPrintSizeByteScope() { ng_draw_print_size_byte = saved; }
};

// The FT word whose SIZE bits apply to a line: the record's own, else the
// level's TextFormat= word with - for a print made with the current settings -
// the size byte that print captured in place of its size bits.
static bool NGRecordHasFontType(const NG_PRINT_TEXT *record);
static uint16_t NGPrintSizeFt(const NG_PRINT_TEXT *record) {
	if (NGRecordHasFontType(record))
		return record->font_type_ft;
	uint16_t ft = (ng_text_format_flags_ft != NG_TEXT_FORMAT_IGNORE) ? ng_text_format_flags_ft : 0;
	if (ng_draw_print_size_byte >= 0)
		ft = (uint16_t)((ft & ~0x0FF0) | ((ng_draw_print_size_byte & 0xFF) << 4));
	return ft;
}


// TRNG's own font-metrics row 2 (Tomb_NextGeneration.dll 0x100b16e6): the
// reference resolution and scale pair FT_SIZE_ATOMIC_CHAR draws with.
static const float NG_FT_ATOMIC_REF_W = 1024.0F;
static const float NG_FT_ATOMIC_REF_H = 400.0F;
static const float NG_FT_ATOMIC_SCALE_W = 0.8F;
static const float NG_FT_ATOMIC_SCALE_H = 0.3F;

static void NGSubtitleClassicFallbackScale(float base, float *out_width, float *out_height) {
	const int32_t ref_w = custom_glyph_scale_width > 0 ? custom_glyph_scale_width : DEFAULT_GLYPH_SCALE_WIDTH;
	const int32_t ref_h = custom_glyph_scale_height > 0 ? custom_glyph_scale_height : DEFAULT_GLYPH_SCALE_HEIGHT;
	*out_width = base * (float)DEFAULT_GLYPH_SCALE_WIDTH / (float)ref_w;
	*out_height = base * (float)DEFAULT_GLYPH_SCALE_HEIGHT / (float)ref_h;
}

// The classic path's own size.
//
// Base 1.0 = "however tomb4 draws text with this level's own font", times the
// level's glyph normalisation (the same DEFAULT/custom ratio PrintString applies
// to every other piece of classic text, which cancels InitFont's /512 and /240
// pre-scale), times the record's FT_ size modifiers APPLIED PER AXIS.
//
// NGSubtitleFontRefFactor is deliberately NOT applied: that factor exists to
// make the TRUETYPE path imitate the size the original renders classic narration
// at, and this IS that path.
//
// Per axis is the point, and it is measured, not assumed. The classic renderer
// has separate width and height scales - which is exactly what the FT_SIZE_
// flags describe: HALF_WIDTH narrows, HALF_HEIGHT shortens, HALF_CHAR is both.
// With both engines finally drawing Mists of Avalon's intro line from the SAME
// font page, the reference and ours differ in one dimension only:
//
//     left edge   29.3% of screen width   BOTH        (placement is right)
//     ink height   4.61% vs 4.08% of H    x0.89       (height is right)
//     ink width   40.1% vs ~75.9% of W    x1.89       (width is DOUBLE)
//
// and that record's only size flag is FT_SIZE_HALF_WIDTH. An earlier reading of
// this same line called it "not condensed" and left the flags off both axes -
// that judgement was made while OUR side was still TrueType, i.e. comparing two
// different typefaces, and it is retracted.
//
// The TrueType path keeps its single-knob mapping (HALF_WIDTH -> 1.0 there):
// it cannot narrow a glyph without shortening it, and shortening is the wrong
// half to give up.
static void NGSubtitleClassicScale(const NG_PRINT_TEXT *record, float *out_w, float *out_h) {
	NGSubtitleClassicFallbackScale(1.0F, out_w, out_h);

	const uint16_t ft = NGPrintSizeFt(record);

	// FT_SIZE_ATOMIC_CHAR ($0800) - the manual's flipeffect-81 ladder calls it
	// "Atomic Characters, the little available characters", the SMALLEST of the
	// nine sizes. It does not scale the level's own font: it substitutes a
	// different metric pair, so the level's `custom_glyph_scale_*` drops out.
	//
	// The pair is TRNG's own, not a fitted constant. `Tomb_NextGeneration.dll`
	// carries a four-row font-metrics table at 0x100b169e-0x100b172c, each row
	// a REFERENCE resolution and a SCALE pair:
	//
	//     row 0  ref 1024 x 540   scale 0.8 / 0.5
	//     row 1  ref 1024 x 750   scale 0.8 / 0.7
	//     row 2  ref 1024 x 400   scale 0.8 / 0.3     <- this one
	//     row 3  ref  750 x 750   scale 0.5 / 0.7
	//
	// Row 2 gives glyph_w = raw_w * screen_w * 0.8/1024 and
	// glyph_h = raw_h * screen_h * 0.3/400, i.e. 0.625x and 0.45x of Mists of
	// Avalon's own 800/600 law. Measured against the reference footage of its
	// library book (both sides drawing the SAME font page, differing in this
	// flag alone): 0.6125x in width - the same value from two independent
	// strings - and 0.4546x in vertical line pitch, which also pins the
	// reference frame at 16:9. Row 2 is the ONLY row consistent with both axes;
	// rows 0 and 1 need a reference frame shorter than the screenshot itself,
	// and row 3 misses the width by 13%.
	//
	// Expressed in this renderer's units: InitFont has already pre-scaled the
	// glyph by screen/512 and screen/240, so the draw-site scale we want is
	// 512*0.8/1024 and 240*0.3/400.
	//
	// This RETRACTS the 2026-08-02 "$0800 deliberately does NOTHING" reading in
	// NGSubtitleSizeScale below. That search looked for a test of bit 0x800 in
	// an FT context and found none - which is still true, and still unexplained:
	// whatever consults the flag is not a `test ..., 0x800`. The reference
	// plainly draws the flagged line smaller, and "the DLL has no instruction I
	// recognise" does not outrank a measurement of the original.
	//
	// Blast radius, swept over every installed script: SEVEN records, all in
	// Mists of Avalon (its four library books and three siblings). No other game
	// sets the bit. T4P_DEBUG_NO_FT_ATOMIC=1 is the A/B.
	// FT_SIZE_MICRO_CHAR ($0100) is bit 0x10 of TRNG's size byte, LITTLE_ALWAYS, and
	// the DLL tests it before ATOMIC and before the half / double bits (0x100cd224
	// width, 0x100cd337 height; log 730): the glyph becomes (w * Lw, h * Lh) and
	// nothing else - (1.0, 0.5) in a game whose text is tomb4's own font. Until log
	// 1016 this path WIDENED the text by 1.5 and left its height alone, the rule
	// measured for the smooth face (log 557: one ATOMIC line beside one MICRO line,
	// which the DLL draws equally high) - Peak Pyramid's narration in its own
	// lettering ran off both sides of the screen.
	if ((ft & FT_SIZE_MICRO_CHAR) && !T4P_GETENV("T4P_DEBUG_NO_FT_MICRO")) {
		*out_w *= NGFontLittleWidth();
		*out_h *= NGFontLittleHeight();
		return;
	}

	// ATOMIC REPLACES the base pair (it substitutes a whole metric pair, so the
	// level's own reference drops out); the DOUBLE/HALF modifiers below then
	// still apply on top.
	// In a level with its own game font (FONT_GRAPHICS) the DLL's arithmetic as it
	// stands: (w * Lw * 0.6, h * Lh), and the half / double bits not asked (0x100cd29f,
	// 0x100cd3af) - the absolute pair below is Mists of Avalon's, which has none. Until
	// log 1017 it was taken here too and drew such a line at 0.4 x 0.18 of its size.
	if ((ft & FT_SIZE_ATOMIC_CHAR) && ng_font_loaded && !T4P_GETENV("T4P_DEBUG_NO_FT_ATOMIC")) {
		*out_w *= NGFontLittleWidth() * 0.6F;
		*out_h *= NGFontLittleHeight();
		return;
	}
	if ((ft & FT_SIZE_ATOMIC_CHAR) && !T4P_GETENV("T4P_DEBUG_NO_FT_ATOMIC")) {
		*out_w = (float)DEFAULT_GLYPH_SCALE_WIDTH * NG_FT_ATOMIC_SCALE_W / NG_FT_ATOMIC_REF_W;
		*out_h = (float)DEFAULT_GLYPH_SCALE_HEIGHT * NG_FT_ATOMIC_SCALE_H / NG_FT_ATOMIC_REF_H;
	}

	if ((ft & FT_SIZE_DOUBLE_CHAR) == FT_SIZE_DOUBLE_CHAR) {
		*out_w *= 2.0F; *out_h *= 2.0F;
	} else if (ft & FT_SIZE_DOUBLE_HEIGHT) {
		*out_h *= 2.0F;
	} else if (ft & FT_SIZE_DOUBLE_WIDTH) {
		*out_w *= 2.0F;
	}

	if ((ft & FT_SIZE_HALF_CHAR) == FT_SIZE_HALF_CHAR) {
		*out_w *= 0.5F; *out_h *= 0.5F;
	} else if (ft & FT_SIZE_HALF_HEIGHT) {
		*out_h *= 0.5F;
	} else if (ft & FT_SIZE_HALF_WIDTH) {
		*out_w *= 0.5F;
	}
}

// TRNG's "no borders" size bit for a narration line (text.h,
// PrintNoAccentMarksScope): FT_SIZE_NO_BORDER in the record's FT word - or,
// with the precedence NGSubtitleClassicScale uses, in the level's TextFormat -
// and SC_ 7 from flipeffect 81 for a print made with the current settings
// (NGPrintSizeFt). Tomb4's font then draws an accented letter without its mark.
static bool NGSubtitleNoAccentMarks(const NG_PRINT_TEXT *record) {
	return (NGPrintSizeFt(record) & FT_SIZE_NO_BORDER) != 0;
}

// Draw one narration line with the level's own bitmap font page. `cl_color` is
// the resolved CL_ constant, which IS tomb4's PrintString colour index, so it
// goes straight through - no RGB anywhere, and a level that repainted its
// palette through FLEP gets its own colour for free. -1 means the line named no
// colour, in which case the reserved narration shade keeps its tuned tint.
static void NGDrawClassicNarration(int32_t x, int32_t y, uint16_t flags, const char *text,
                                   const NG_PRINT_TEXT *record, int32_t cl_color, uint32_t rgb_color) {
	float sw, sh;
	NGSubtitleClassicScale(record, &sw, &sh);
	if (T4P_GETENV("T4P_DEBUG_TEXT_DRAW")) {
		fprintf(stderr, "TEXT_DRAW:   -> CLASSIC font page, scale=(%.3f,%.3f) cl=%d no_accent_marks=%d text=\"%.40s\"\n",
		        (double)sw, (double)sh, cl_color,
		        (int32_t)(print_no_accent_marks || NGSubtitleNoAccentMarks(record)), text ? text : "");
		// The RECORD behind the line, next to the scale it produced. "Why is
		// this line the size it is" is a question about `font_type_ft`, and no
		// other trace named it: the FT_SIZE_ bits are what separate two
		// narration lines drawn from the same font page at different sizes, and
		// reading them off the script offline needs the parser's field order.
		fprintf(stderr, "TEXT_DRAW:   -> record color_cl=%#x font_type_ft=%#x blink=%d dur=%d x=%d y=%d | level TextFormat ft=%#x | winx=%d winy=%d glyph_w_ref=%d glyph_h_ref=%d\n",
		        record ? record->color_cl : 0xffffu, record ? record->font_type_ft : 0xffffu,
		        record ? record->blink_time : -1, record ? record->duration_seconds : -1,
		        record ? record->x_position : -1, record ? record->y_position : -1,
		        (unsigned)ng_text_format_flags_ft, phd_winxmax, phd_winymax,
		        custom_glyph_scale_width, custom_glyph_scale_height);
		fflush(stderr);
	}
	// No colour: the exe draws shade slot CL_WHITE, which lets the GLYPHS' own
	// colour through - gold on ABC's page, white on Easter Gardens'
	// FONT_GRAPHICS font (its egg counters, record colour CL_WHITE, came out
	// gold, log 676). `rgb_color` is the TrueType path's, whose glyphs are white.
	(void)rgb_color;
	PrintNoAccentMarksScope no_marks(NGSubtitleNoAccentMarks(record));
	NGTextSite site(NG_TEXT_SITE_NARRATION);
	PrintStringScaled(x, y, (uint16_t)(cl_color >= 0 ? cl_color : CL_WHITE), (char *)text, flags, sw, sh);
}

// A drop shadow/outline was tried here twice (an 8-direction ring, then a
// single bottom-right offset) to fix contrast against varied backgrounds,
// but real playtesting (frame-by-frame review of a screen recording)
// showed BOTH read as broken/doubled text rather than added contrast: the
// color-muting bug below makes the shadow's black and the main text's gold
// end up nearly the SAME washed-out gray, so any offset copy just looks
// like ghosting instead of a contrast edge. Revisit once real color is
// restored - a shadow only helps when the two colors actually differ.
static void NGDrawSubtitleOutline(int32_t x, int32_t y, int32_t pixel_size, const char *text, uint16_t flags) {
	(void)x; (void)y; (void)pixel_size; (void)text; (void)flags;
}

// Resolves a PARAM_PRINT_TEXT record's own authored color (CL_ constant). With
// no record, the level's own TextFormat= command supplies the default color for
// print-text flipeffects (the manual: "Color = CL_constant to set the default
// color for the print string flip-effect"); only if the level sets no
// TextFormat either does TRNG's own default, CL_WHITE, apply (NGSubtitleColorCl).
//
// Note NG_SUBTITLE_COLOR_RGB was hand-tuned against reference footage in an
// earlier session and turns out to be exactly NGResolveClColor(CL_GOLD) - the
// eyeballed value found the authored one. Until log 976 it was the smooth
// face's colour for EVERY neutral text; it is now that only where the level's
// letters are coloured (NGNeutralTextRGB).
// Flipeffects 363/364 style a line through a PARAM_WTEXT record, which names a
// WindowsFont= record, which carries the real size and a ColorRGB= id. That is
// how a TRNG title card gets several sizes and colours in one frame - and it is
// a different table from the PARAM_PRINT_TEXT records every other print
// flipeffect uses, so it has to be resolved separately.
//
// Movement At The Monastery's intro card: font 1 = size 70 / ColorRGB 5
// (136,0,21 dark red) for "Movement", font 2 = size 50 / same red for "At The
// Monastery", font 3 = size 50 / ColorRGB 6 (163,105,48 gold) for the two gold
// lines. Returns false when the slot is not a WINDOWS FONT line, or names a
// record or font this level does not define.
static const NG_WINDOWS_FONT *NGSubtitleWindowsFont(const NG_SUBTITLE_SLOT &slot) {
	// 0xffff = no record. Any other id is LOOKED UP: flipeffect 363 passes it in
	// (E), which reaches 127. Testing the id against the table's capacity (64,
	// until log 710) dropped the styling of 64..127.
	if (slot.wtext_id == 0xffff) {
		return NULL;
	}
	const NG_WTEXT *wtext = NGGetWText(slot.wtext_id);
	if (!wtext || wtext->windows_font_id >= MAX_NG_WINDOWS_FONTS) {
		return NULL;
	}
	const NG_WINDOWS_FONT *font = &current_windows_fonts[wtext->windows_font_id];
	// A never-populated entry has size 0; treat that as "no styling" rather
	// than rendering the line at zero height.
	return font->size_font ? font : NULL;
}

// The WindowsFont size is authored against TRNG's 1024x768 reference screen,
// the same reference the explicit X/Y placement above uses.
static int32_t NGWindowsFontPixelSizeOf(int32_t size_font) {
	int32_t size = (int32_t)((int64_t)size_font * phd_winheight / 768);
	if (size < 8) size = 8;
	return size;
}

static int32_t NGWindowsFontPixelSize(const NG_WINDOWS_FONT *font) {
	return NGWindowsFontPixelSizeOf(font->size_font);
}

// ---------------------------------------------------------------------------
// WTF_PULSING_TEXT and WTF_CHANGE_COLOR (log 962), transcribed from
// Tomb_NextGeneration.dll 1.3.0.7 (Movement At The Monastery's and Goddess of
// Time's copies are byte-identical here).
//
// Setup, 0x1009972e (flipeffect 363 calls it once the progressive-action record
// is made):
//   PULSING      size = min = the font's size, max = min * 1.3f (0x1014a0c4),
//                step = 10.0f, hold = 0.
//   CHANGE_COLOR colour = the font's colour; per channel, step = helper
//                0x1009967b(colour, shadow colour) = (shadow - colour) / 30,
//                and +-1 when that truncates to 0 (0 when they are equal);
//                min / max = the lower / higher of the two.
// The DLL keeps both in the same five fields its FLYING_TEXT uses, so a record
// with two of these flags set ends in nonsense; here each effect has its own
// fields. No installed record sets two of them.
static int8_t NGWTextColorStep(uint8_t from, uint8_t to) {
	if (from == to) {
		return 0;
	}
	int32_t d = ((int32_t)to - (int32_t)from) / 30;
	if (d == 0) {
		d = (from > to) ? -1 : 1;
	}
	return (int8_t)d;
}

static uint8_t NGWTextColorChannel(uint32_t rgb, int32_t channel) {
	return (uint8_t)(rgb >> (16 - channel * 8));
}

static void NGWTextSetupEffects(NG_SUBTITLE_SLOT &slot) {
	slot.wtext_pulse_font_size = 0;
	slot.wtext_pulse_hold = 0;
	slot.wtext_pulse_step = 0.0F;
	const NG_WTEXT *wt = (slot.wtext_id != 0xffff) ? NGGetWText(slot.wtext_id) : NULL;
	const NG_WINDOWS_FONT *font = NGSubtitleWindowsFont(slot);
	if (!wt || !font) {
		return;
	}
	if (wt->flags & NG_WTF_PULSING_TEXT) {
		slot.wtext_pulse_font_size = font->size_font;
		slot.wtext_pulse_size = (float)font->size_font;
		slot.wtext_pulse_min = slot.wtext_pulse_size;
		slot.wtext_pulse_max = slot.wtext_pulse_min * 1.3F;
		slot.wtext_pulse_step = 10.0F;
	}
	if (wt->flags & NG_WTF_CHANGE_COLOR) {
		for (int32_t i = 0; i < 3; i++) {
			uint8_t a = NGWTextColorChannel(font->text_rgb, i);
			uint8_t b = NGWTextColorChannel(font->shadow_rgb, i);
			slot.wtext_color_now[i] = a;
			slot.wtext_color_step[i] = NGWTextColorStep(a, b);
			slot.wtext_color_min[i] = (a < b) ? a : b;
			slot.wtext_color_max[i] = (a > b) ? a : b;
		}
	}
}

// One frame of the effects, as 0x100be01a steps them before it draws (only on a
// frame the line is drawn - a hidden line is not stepped, see NGWTextHidden).
static void NGWTextStepEffects(NG_SUBTITLE_SLOT &slot, uint16_t flags) {
	if ((flags & NG_WTF_PULSING_TEXT) && slot.wtext_pulse_font_size > 0) {
		if (slot.wtext_pulse_hold == 0) {
			// 0x100be2ec..0x100be3b3: size += step and the font takes it; at
			// or past an end the step turns round, the font takes the END's
			// size (not the overshoot) and the line rests 16 frames.
			slot.wtext_pulse_size += slot.wtext_pulse_step;
			slot.wtext_pulse_font_size = (int32_t)slot.wtext_pulse_size;
			bool turned = false;
			if (slot.wtext_pulse_step > 0.0F) {
				if (slot.wtext_pulse_size >= slot.wtext_pulse_max) {
					slot.wtext_pulse_step = -slot.wtext_pulse_step;
					slot.wtext_pulse_font_size = (int32_t)slot.wtext_pulse_max;
					turned = true;
				}
			} else if (slot.wtext_pulse_size <= slot.wtext_pulse_min) {
				slot.wtext_pulse_step = -slot.wtext_pulse_step;
				slot.wtext_pulse_font_size = (int32_t)slot.wtext_pulse_min;
				turned = true;
			}
			if (turned) {
				slot.wtext_pulse_hold = 16;
			}
		} else {
			slot.wtext_pulse_hold--;
		}
	}
	if (flags & NG_WTF_CHANGE_COLOR) {
		// 0x100be3c4..0x100be4a4, per channel. The value is clamped to 0..255
		// only; the turn happens at min / max, not a clamp to them.
		for (int32_t i = 0; i < 3; i++) {
			int32_t v = (int32_t)slot.wtext_color_now[i] + (int32_t)slot.wtext_color_step[i];
			if (slot.wtext_color_step[i] > 0) {
				if (v >= (int32_t)slot.wtext_color_max[i]) {
					slot.wtext_color_step[i] = (int8_t)-slot.wtext_color_step[i];
				}
				if (v > 255) v = 255;
			} else {
				if (v <= (int32_t)slot.wtext_color_min[i]) {
					slot.wtext_color_step[i] = (int8_t)-slot.wtext_color_step[i];
				}
				if (v < 0) v = 0;
			}
			slot.wtext_color_now[i] = (uint8_t)v;
		}
	}
}

// The screen states 0x100c0d03 reports, as far as the WTEXT renderer reads them.
enum {
	NG_WTEXT_STATE_FIXED_CAMERA = 0x0001, // ModeCameraNow (camera.old_type) == FIXED_CAMERA
	NG_WTEXT_STATE_FLYBY        = 0x0002, // TestFlybyInProgress = bUseSpotCam
	NG_WTEXT_STATE_GREY_SCREEN  = 0x0020, // TestGrayScreen (InventoryActive): ShowInventory, S_PauseMenu, S_LoadSave, the diary (log 1009)
	NG_WTEXT_STATE_BINOCULAR    = 0x0080, // ZoomFactor (BinocularRange) && !TestLaserSight
	NG_WTEXT_STATE_LASER_SIGHT  = 0x0100, // TestLaserSight && InputExtGameCommands & IN_LOOK
	NG_WTEXT_STATE_IMAGE        = 0x0200, // 0x103de616: the Image= routine 0x1007cfdc is showing one
};

static uint32_t NGWTextScreenState() {
	uint32_t state = 0;
	if (camera.old_type == FIXED_CAMERA) state |= NG_WTEXT_STATE_FIXED_CAMERA;
	if (bUseSpotCam) state |= NG_WTEXT_STATE_FLYBY;
	if (BinocularRange && !LaserSight) state |= NG_WTEXT_STATE_BINOCULAR;
	if (LaserSight && (input & IN_LOOK)) state |= NG_WTEXT_STATE_LASER_SIGHT;
	return state;
}

// 0x100be0e1..0x100be1b1: a line whose record lacks the matching WTF_OVER_* flag
// is neither drawn nor stepped while the state holds - its countdown and its
// effects wait, and it comes back where it was. One deviation: the DLL's caller
// 0x100c0e5d returns before ANY of its overlay while the camera is fixed, which
// makes WTF_OVER_FIXCAMERA dead although the renderer tests it; the manual says
// the flag keeps the text over a fixed camera, so here it does (no installed
// record sets it).
static bool NGWTextHidden(uint16_t flags, uint32_t state) {
	return ((state & NG_WTEXT_STATE_GREY_SCREEN) && !(flags & NG_WTF_OVER_INVENTORY)) ||
	       ((state & NG_WTEXT_STATE_FIXED_CAMERA) && !(flags & NG_WTF_OVER_FIXCAMERA)) ||
	       ((state & NG_WTEXT_STATE_FLYBY) && !(flags & NG_WTF_OVER_FLYCAMERA)) ||
	       ((state & NG_WTEXT_STATE_IMAGE) && !(flags & NG_WTF_OVER_IMAGE)) ||
	       ((state & NG_WTEXT_STATE_BINOCULAR) && !(flags & NG_WTF_OVER_BINOCULAR)) ||
	       ((state & NG_WTEXT_STATE_LASER_SIGHT) && !(flags & NG_WTF_OVER_LASER_SIGHT));
}

// Text blinking, as TRNG does it (log 1221; 1.3.0.7, read in the DLL the
// games ship, and Paolone's 1.3.1.0 source).
//
// TRNG's print block (0x1037b64e, chunk 0x8011) holds ONE blink speed, byte +8
// (0x1037b656), and the blink bit 0x2000 of its format word +6. Every level
// start puts 16 / off there (0x10069179) and the level's TextFormat= then
// fills them (the script reader's 0x100746be: a BlinkTime of IGNORE is 16, an
// FT word of IGNORE has no blink bit). Flipeffect 75 writes both (0x1009e048:
// the bit from <&>, the speed from (E), whatever the value), flipeffect 76
// puts 16 / off back (0x10069179 again), a savegame carries them in 0x8011.
// A text that asks to blink is NOT drawn while `FrameCounter & speed` is not
// 0 - sprite text 0x100d731e, Windows-font text 0x100d2e32. FrameCounter
// (exe 0x7E70CC) counts displayed frames: GnFrameCounter here. A bit test, so
// an interval only for the powers of two the manual asks for.
//
// WHICH text asks: a print with a PARAM_PRINT_TEXT record (203, 205 - 210)
// carries the record's format word, so its own FT_BLINK_CHARS; a print with
// the current settings (64, 65, 148, 149, 201, 360) copies the block's bit
// WHEN IT IS MADE (NG_PRINT_STYLE::blink), so flipeffect 75's <&> reaches only
// the prints of that kind made after it; a PARAM_WTEXT text (363) has a
// drawer of its own and never blinks.
//
// ONE DELIBERATE CORRECTION (the port's ruling, log 1221): TRNG never reads a
// record's own BlinkTime, which the manual promises ("the interval for
// blinking when the FT_BLINK_CHARS flag is set in the FontType field"). Here a
// record whose BlinkTime is above 0 blinks at that interval, as an even on /
// off split of the same counter; a record without one uses the block's speed.
// Only the Monastery's records 11, 38 and 60 (BlinkTime 5, 10, 30) have one.
//
// Until log 1221 the port had a model of its own: flipeffect 75 as a master
// switch over every blinking line, the speed from the record, else
// TextFormat=, else 75, as a division of GlobalCounter. The Monastery turns
// blinking "off" after its intro, so its two later blinking lines stood still.
static int16_t ng_print_blink_speed = -1;   // -1: what the level start gives
static int8_t ng_print_blink_on = -1;       // -1: what the level start gives

static uint8_t NGLevelStartBlinkSpeed() {
	return ng_text_format_blink_time == NG_TEXT_FORMAT_IGNORE ? (uint8_t)0x10 : (uint8_t)ng_text_format_blink_time;
}

static bool NGLevelStartBlinkOn() {
	return ng_text_format_flags_ft != NG_TEXT_FORMAT_IGNORE && (ng_text_format_flags_ft & FT_BLINK_CHARS) != 0;
}

uint8_t NGPrintBlinkSpeed() {
	return ng_print_blink_speed >= 0 ? (uint8_t)ng_print_blink_speed : NGLevelStartBlinkSpeed();
}

bool NGPrintBlinkOn() {
	return ng_print_blink_on >= 0 ? ng_print_blink_on != 0 : NGLevelStartBlinkOn();
}

// PrintString's own blink test (text.cpp; the ammo counter's FT_BLINK_CHARS):
// the exe's 0x10, which TRNG's patch at 0x100d731e replaces with the speed.
uint8_t NGPrintStringBlinkMask() {
	return ng_script_is_trng ? NGPrintBlinkSpeed() : (uint8_t)0x10;
}

// Flipeffect 75, "Text. Set blink <&>status and (E)speed".
void NGSetTextBlink(bool enabled, uint8_t speed) {
	ng_print_blink_on = enabled ? 1 : 0;
	ng_print_blink_speed = speed;

	if (T4P_GETENV("T4P_DEBUG_TEXT_BLINK")) {
		fprintf(stderr, "TEXTBLINK: flipeffect 75 - later current-settings prints %s, speed %u\n",
		        enabled ? "blink" : "do not blink", (uint32_t)speed);
		fflush(stderr);
	}
}

// Flipeffect 76: TRNG's defaults (0x10069179), not the level's TextFormat=.
void NGResetTextBlinkToDefaults() {
	ng_print_blink_on = 0;
	ng_print_blink_speed = 0x10;
}

// A level start: what the level's TextFormat= says.
void NGResetTextBlink() {
	ng_print_blink_on = -1;
	ng_print_blink_speed = -1;
}

// A savegame: TRNG's chunk 0x8011 (+6's bit, +8), then the port's 0x844B,
// which follows it in the file. A speed above 0xff is a 0x844B from before
// log 1221 whose trigger had set none - the level start's stays.
void NGRestoreTextBlink(bool on, uint16_t speed) {
	ng_print_blink_on = on ? 1 : 0;
	if (speed <= 0xff)
		ng_print_blink_speed = (int16_t)speed;
}

// True when a text that may blink is in its hidden phase this frame - skip
// its draw. `record`: the PARAM_PRINT_TEXT record of a formatted print, NULL
// for a print with the current settings, whose `captured_blink` is the
// block's bit as it was when the print was made.
bool NGTextBlinkHidden(const NG_PRINT_TEXT *record, bool captured_blink) {
	if (!ng_script_is_trng)
		return false;

	bool blinks = captured_blink;
	int32_t own_interval = 0;
	if (record) {
		if (!record->defined)
			return false;
		blinks = (record->font_type_ft & FT_BLINK_CHARS) != 0;
		own_interval = record->blink_time;   // raw: -1 is IGNORE
	}
	if (!blinks)
		return false;

	const uint32_t frame = (uint32_t)GnFrameCounter;
	const uint8_t speed = NGPrintBlinkSpeed();
	const bool hidden = own_interval > 0 ? ((frame / (uint32_t)own_interval) & 1) != 0
	                                     : (frame & speed) != 0;

	if (T4P_GETENV("T4P_DEBUG_TEXT_BLINK")) {
		static int32_t traced = 0;
		if (traced++ < 64) {
			fprintf(stderr, "TEXTBLINK: frame=%u %s %d -> %s\n", frame,
			        own_interval > 0 ? "record interval" : "speed mask",
			        own_interval > 0 ? own_interval : (int32_t)speed, hidden ? "HIDDEN" : "drawn");
			fflush(stderr);
		}
	}

	return hidden;
}

// A record the level DEFINES styles its print alone - colour, format word, size -
// with every value as the record holds it, 0 included; only a print without one
// (an id the level does not have, a record-less trigger) falls back to the
// level's TextFormat=. The parse already made an IGNORE colour CL_WHITE and an
// IGNORE FT word FT_BOTTOM_CENTER, as TRNG's does (0x1006c19b), so 0xffff -
// which would make every `flags &` test true at once, the double size of August
// (Kitten Adventure, The Cursed Conundrum) - never reaches a draw.
//
// Until log 1220 both IGNORE and 0 meant "use TextFormat=" here, which TRNG never
// does: Peak Pyramid's record 51 (FT IGNORE, under a TextFormat= of 0x101) drew
// MICRO where TRNG draws normal size - below the screen in both, as the author
// placed it.
static bool NGRecordHasFontType(const NG_PRINT_TEXT *record) {
	return record && record->defined;
}

static bool NGRecordHasColor(const NG_PRINT_TEXT *record) {
	return record && record->defined;
}

// CL_WHITE and CL_BLINKING_WHITE are NEUTRAL: their shade slots (2 and 1) are
// 128,128,128, so the original shows the LETTERS' OWN COLOUR through them - gold
// on Another Bloody Christmas' font page (measured off the original: its intro
// and Jingle-Hell-Rock dialogue render (216,188,130)), white on the stock page
// and on every installed FONT_GRAPHICS font (Ashes Beyond Time's "0/20"
// counter, CL_WHITE, measures (251,246,235) in a walkthrough of the original;
// its FONT_GRAPHICS letters (252,252,252)).
//
// But a neutral colour is still a COLOUR, chosen like any other. Until log 976
// this port treated it as "no colour" and let the level's TextFormat= colour
// win over it - built on ABC, whose gold letters made the two look alike, and
// wrong in TRNG: flipeffect 203 copies the PARAM_PRINT_TEXT record's colour
// word into its type-7 text unread (DLL 0x100a2995), the draw hands that word
// to PrintString as the colour (0x100beb0b, PrintString = exe 0x462D00), and
// flipeffect 66 writes its colour into the print-format block the record-less
// prints read, CL_WHITE included (0x1009dd5f). So Ashes' counter came out in
// the level's TextFormat GOLD where the original has it white, and Movement At
// The Monastery's dialogue, which alternates CL_WHITE and CL_GOLD lines, came
// out all gold. Only the RGB a neutral colour becomes on the smooth face is
// special - NGNeutralTextRGB.
// Colour 0 is one too: no CL_ constant, but a record or TextFormat= may hold it,
// TRNG hands it to PrintString as it is, and shade slot 0 of the exe's table is
// 128,128,128 like slots 1 and 2 (tomb4.exe file offset 0xadee8; log 1220).
static bool NGClColorIsNeutral(uint16_t cl) {
	return cl == 0 || cl == CL_WHITE || cl == CL_BLINKING_WHITE;
}

// The RGB the smooth (TrueType) face draws a neutral colour in: the colour of
// the letters the original would shade neutrally (trng_font.h). Letters that
// are themselves coloured keep NG_SUBTITLE_COLOR_RGB - tuned against ABC's
// footage, the one coloured font a frame of the original has been measured on
// (its letters measure (229,172,92), the tuned gold (224,176,64), the frame
// (216,188,130)). Grey or white letters - every other installed game but
// Kitten, Redux and The Quest of Gold - give the level's CL_WHITE, white unless
// a FLEP palette repaints it. The "Text letters" log line names both per level.
static uint32_t NGNeutralTextRGB() {
	uint32_t letters = 0;
	const char *source = "";
	if (NGTextGlyphColour(&letters, &source)) {
		const int32_t r = (letters >> 16) & 0xff, g = (letters >> 8) & 0xff, b = letters & 0xff;
		const int32_t hi = r > g ? (r > b ? r : b) : (g > b ? g : b);
		const int32_t lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
		// 24: the installed grey fonts spread 0-2 between channels, the
		// coloured ones 88-137 (sweep of log 976).
		if (hi - lo > 24) {
			return NG_SUBTITLE_COLOR_RGB;
		}
	}
	return NGResolveClColor(CL_WHITE);
}

// Is narration to be drawn with the level's own bitmap font page (the classic
// renderer) rather than this port's TrueType one? The single source of truth
// for the precedence, highest first: T4P_DEBUG_NARRATION_CLASSIC=1/0 (one run,
// a side-by-side without a rebuild), the player's choice for THIS game, the
// player's choice for every game (both from the settings window or config.ini,
// log 963), the game's manifest (`font_info.narration_classic_font`), and the
// automatic answer. `source` names the layer that decided, for the log.
static bool NGNarrationFontDecide(const char **source) {
	// Debug override, for a one-run side-by-side.
	if (const char *env = T4P_GETENV("T4P_DEBUG_NARRATION_CLASSIC")) {
		*source = "T4P_DEBUG_NARRATION_CLASSIC";
		return atoi(env) != 0;
	}
	// The player's own choice outranks the game's: the one for this game first
	// ([game:<dir>] `narration_font`), then the one for every game ([tomb4]
	// `narration_font`). An "Automatic" for this game sends it to its own answer
	// below, whatever the choice for every game says.
	const bool game_chose_auto = tomb4.narration_font_game == NARRATION_FONT_AUTO;
	if (tomb4.narration_font_game != NARRATION_FONT_NONE) {
		*source = "the player's choice for this game";
		if (tomb4.narration_font_game == NARRATION_FONT_CLASSIC) {
			return true;
		}
		if (tomb4.narration_font_game == NARRATION_FONT_TRUETYPE) {
			return false;
		}
	} else {
		*source = "the player's choice for every game";
		if (tomb4.narration_font == NARRATION_FONT_CLASSIC) {
			return true;
		}
		if (tomb4.narration_font == NARRATION_FONT_TRUETYPE) {
			return false;
		}
	}
	// A per-game override, for a game where the automatic answer below is wrong.
	const MOD_LEVEL_FONT_INFO *font_info = get_game_mod_level_font_info(gfCurrentLevel);
	if (font_info->narration_classic_font >= 0) {
		*source = game_chose_auto
			? "the game's manifest (narration_classic_font), Automatic chosen for this game"
			: "the game's manifest (narration_classic_font)";
		return font_info->narration_classic_font != 0;
	}
	*source = game_chose_auto
		? "automatic (does the game ship a font table?), chosen for this game"
		: "automatic (does the game ship a font table?)";
	// Automatic, and the faithful default: the original draws this text with the
	// level's own classic font page, so use it whenever the game BUNDLES one.
	// A game that ships no font table has no lettering of its own to be faithful
	// to - it narrates through a TrueType face in this port either way - and
	// keeps the smooth renderer. Movement At The Monastery is the worked
	// example on that side: DEFAULT_CHAR_TABLE plus a `narration_ttf_font`
	// (Kristen ITC), and in play its narration is unchanged by all of
	// this.
	//
	// Tested against the table itself rather than the old
	// `custom_glyph_scale_height != 240` proxy: mod_config seeds every level's
	// table from DEFAULT_CHAR_TABLE and the json overwrites it only when the
	// game supplies one, so this asks the question directly.
	//
	// NOT keyed on TRNG's FONT_GRAPHICS font, although the original draws this
	// text with it (patch 0xC0 replaces PrintString). Tried for all seven such
	// games on 2026-09-28 and REVERTED the same day at the port's decision: in
	// MatM's flyby intro the level font looked worse (sizing and alignment),
	// and the port's tuned smooth path is preferred (log 662). A game that
	// should use its FONT_GRAPHICS font opts in through its manifest's
	// `narration_classic_font` - TR Requiem does (log 661), and since log 1017 the
	// sixteen Beyond the Basics games do (by frames of the original). What
	// was wrong with the sizes and the alignment that day - the glyph metrics, the
	// line distance, the preset positions, ATOMIC and MICRO - is TRNG's own
	// arithmetic since logs 1016 / 1017.
	return memcmp(font_info->custom_font_table, DEFAULT_CHAR_TABLE,
	              sizeof(CHARDEF) * CHAR_TABLE_COUNT) != 0;
}

bool NGNarrationUsesClassicFont() {
	// DefaultWindowsFont= draws what PrintString is given, and the original gives it all.
	if (NGDefaultWindowsFontActive())
		return true;
	const char *source = "";
	const bool classic = NGNarrationFontDecide(&source);
	// Once per level, at its first narration: which font, and which layer chose it.
	static int32_t logged_level = -1;
	if (logged_level != gfCurrentLevel) {
		logged_level = gfCurrentLevel;
		Log(2, "Narration font, level %d: %s - %s", (int)gfCurrentLevel,
		    classic ? "the game's own (classic)" : "smooth TrueType", source);
	}
	return classic;
}

// The CL_ constant a line resolves to, or -1 when nothing names one (TRNG's
// default is then CL_WHITE: the classic path draws slot 2, the smooth face
// NGNeutralTextRGB). NGSubtitleColorRGB below is this choice turned into RGB -
// one precedence for both paths, because the classic path passes the INDEX
// where the TrueType path passes that index's RGB.
static int32_t NGSubtitleColorCl(const NG_PRINT_TEXT *record, const NG_PRINT_STYLE &style) {
	// Flipeffect 66's colour outranks both the record and the level default: it
	// is set immediately before the print it is meant to style. A print with its
	// own record never carries one (NGConsumeNextPrintStyle).
	if (style.color_cl != NG_PRINT_STYLE_UNSET) {
		return (int32_t)style.color_cl;
	}
	if (NGRecordHasColor(record)) {
		return (int32_t)record->color_cl;
	}
	if (ng_text_format_color_cl != NG_TEXT_FORMAT_IGNORE) {
		return (int32_t)ng_text_format_color_cl;
	}
	return -1;
}

// A CL_ number as the smooth face paints it.
uint32_t NGTextColourRGB(uint16_t cl) {
	return NGClColorIsNeutral(cl) ? NGNeutralTextRGB() : NGResolveClColor(cl);
}

static uint32_t NGSubtitleColorRGB(const NG_PRINT_TEXT *record, const NG_PRINT_STYLE &style = NG_PRINT_STYLE()) {
	const int32_t cl = NGSubtitleColorCl(record, style);
	return cl < 0 ? NGNeutralTextRGB() : NGTextColourRGB((uint16_t)cl);
}

// Resolves a PARAM_PRINT_TEXT record's FontType (FT_...) relative size
// modifiers into a scale factor applied on top of the base pixel size.
static float NGSubtitleSizeScale(const NG_PRINT_TEXT *record) {
	// Same precedence as the color and placement above: the record's own FT_
	// flags, else the level's TextFormat= FormatFlags (which carry the size
	// modifiers as well as the position), else unscaled.
	uint16_t ft;
	if (NGRecordHasFontType(record)) {
		ft = record->font_type_ft;
	} else if (ng_text_format_flags_ft != NG_TEXT_FORMAT_IGNORE || ng_draw_print_size_byte >= 0) {
		// TextFormat's word, with flipeffect 81's size in place of its size
		// bits for a print made with the current settings.
		ft = NGPrintSizeFt(NULL);
	} else {
		return 1.0F;
	}
	// FT_SIZE_ATOMIC_CHAR ($0800): the 2026-08-02 reading that it "deliberately
	// does NOTHING" is RETRACTED (see NGSubtitleClassicScale above for the
	// evidence). That reading rested on the DLL containing no test of bit 0x800
	// in an FT context - which is still true, and still unexplained - but Mists
	// of Avalon's library-book narration carries the flag and nothing else, and
	// the original draws it at 0.625x width / 0.45x height of the level's own
	// font law. Those are TRNG's own row-2 font metrics (ref 1024x400, scale
	// 0.8/0.3, DLL 0x100b16e6), and they match a measurement of the reference
	// footage in BOTH axes.
	//
	// **This path must NOT apply the ATOMIC factor, and the reason is not
	// squeamishness - applying it here double-counts.** The classic factor is a
	// ratio against the LEVEL'S OWN font law, which is what that renderer starts
	// from. This renderer does not: its base is `NGSubtitleTrueTypePixelSize()`,
	// an absolute 5% of screen height, and that 5% was CALIBRATED ON MOVEMENT AT
	// THE MONASTERY'S NARRATION - 50 of whose 57 print-text records carry
	// FT_SIZE_ATOMIC_CHAR. The base therefore already embodies the ATOMIC size,
	// measured off the original. Multiplying it again by 0.18 made MatM's intro
	// flyby line unreadable (`size=9` where it had always been 54), which is how
	// this was found: a first version of log 553 did exactly that.
	//
	// Corollary worth remembering rather than acting on: because the base was
	// calibrated on ATOMIC text, a NON-atomic record on this path should come out
	// about 1/0.45 too small. That is a candidate explanation for the open
	// base-scale item in docs/unimplemented-and-open.md ("the card's gold lines
	// are uniformly ~27% smaller than the reference") - but it is a hypothesis,
	// it needs its own reference frame, and re-tuning the base on the strength of
	// it would repeat the 2026-08-02 mistake.
	if (ft & FT_SIZE_ATOMIC_CHAR) return 1.0F;
	if (ft & FT_SIZE_DOUBLE_CHAR) return 2.0F;      // FT_SIZE_DOUBLE_WIDTH|HEIGHT combined
	if (ft & FT_SIZE_DOUBLE_HEIGHT) return 1.5F;
	if (ft & FT_SIZE_DOUBLE_WIDTH) return 1.25F;
	// FT_SIZE_MICRO_CHAR ($0100) does NOT shrink print text. Measured against
	// the reference intro card: "...and the many blessings" is print record 10,
	// whose ONLY size flag is MICRO, and in the original it renders the same
	// height as its sibling gold line (40 px vs 43 px in a 1634-tall frame) -
	// i.e. full size. Our 0.5 was a guess and is what made that line ~4x too
	// small. The manual's "squared and small ... the same font size is used to
	// show digits in the Keypad switch" describes TRNG's own keypad UI, not the
	// print-text flipeffects. Consistent with FT_SIZE_ATOMIC_CHAR below, which
	// the DLL never tests either: TRNG 1.2.2.7 appears not to honour the
	// FT_SIZE_ flags on print text at all.
	// FT_SIZE_MICRO_CHAR ($0100) ENLARGES print text - it does not shrink it.
	// 1.33 is derived, not eyeballed: within a single reference frame the gold
	// MICRO line measures 0.730x the height of the red "At The Monastery" line,
	// whose size is DECODED (WindowsFont 50). Our same-frame ratio at the base
	// scale was 0.551, so the factor is 0.730/0.551 = 1.325, predicting 0.725
	// against the reference's 0.730.
	//
	// Using an in-frame ratio against a decoded element is what makes this
	// safe: it cancels resolution, window chrome, and the flyby's cinematic
	// letterbox, all of which corrupted an earlier attempt that compared
	// percentages BETWEEN frames and overshot to a 1.06 base scale.
	//
	// The 0.5 this once was is retracted (it made the line 4x too small); so is
	// the "MICRO does nothing" reading - the DLL never tests $0100 in an FT
	// context, yet the reference plainly renders these lines larger, so the
	// mechanism is somewhere still undecoded. Treat 1.33 as a measurement, not
	// an explanation.
	// FT_SIZE_MICRO_CHAR is handled ELSEWHERE and is not a size factor at all -
	// see NGMicroCharWidthFactor() (log 557). It squares the glyph CELL, i.e. it
	// changes the WIDTH and leaves the height alone, which is why every attempt
	// to express it here as a scalar failed. The history below is kept because
	// its final argument is the one that misled: "both gold lines are the same
	// height, so whatever sizes them is not a per-record flag that only one of
	// them carries". Equal heights is precisely what MICRO predicts.
	//
	// FT_SIZE_MICRO_CHAR: back to NO EFFECT (1.0) as a SIZE factor. The 1.33 measured on
	// 2026-08-02 matched "...and the many blessings" to the red line, but it
	// broke the card's internal consistency: in the reference BOTH gold lines
	// ("Lara Croft starring in..." and "...and the many blessings") are the
	// same height - 46 px each - so whatever sizes them is NOT a per-record
	// flag that only one of them carries. That agrees with the DLL, which
	// never tests $0100 in an FT context. The card's gold lines are uniformly
	// ~27% smaller than the reference; that is a BASE-scale question, and
	// settling it needs a reference frame of the Yeshe narration (which the
	// same base drives, and which is currently correct) - see
	// docs/unimplemented-and-open.md.
	if ((ft & FT_SIZE_HALF_CHAR) == FT_SIZE_HALF_CHAR) return 0.5F;
	if (ft & FT_SIZE_HALF_HEIGHT) return 0.75F;
	// FT_SIZE_HALF_WIDTH ($0010) halves the character WIDTH and nothing else -
	// the manual pairs it with FT_SIZE_HALF_HEIGHT ($0020), and FT_SIZE_HALF_CHAR
	// is the two combined. This renderer has a single size knob (a TrueType em
	// size), so it cannot narrow glyphs without also shortening them; the honest
	// mapping is therefore to leave the HEIGHT alone, which is the dimension a
	// side-by-side actually compares.
	//
	// The 0.85 this was is retracted. It shrank the height for a flag that does
	// not touch the height, and it is why Mists of Avalon's intro line ("One
	// rainy afternoon at Croft Manor...") rendered visibly smaller than the
	// original - measured at roughly 1/0.85 too small, which is the factor
	// itself. Blast radius is two records in the whole installed corpus, both in
	// Mists of Avalon; every other game's print text carries $0030 or $0033
	// (HALF_CHAR, which legitimately halves both) or no size flag at all.
	if (ft & FT_SIZE_HALF_WIDTH) return 1.0F;
	return 1.0F;
}

// Resolves a PARAM_PRINT_TEXT record's placement: explicit X/Y (1024x768
// reference resolution per the TRNG manual, Y being the character
// BASELINE) when set, otherwise the FontType alignment preset (the manual:
// "To use a FT_ prefixed position type IGNORE in the X_Position and
// Y_Position fields"). Falls back to the same bottom-center default used
// when there's no record at all.
// GDI DrawText's DT_WORDBREAK, for a PARAM_WTEXT line drawn into its record's
// rect. The original hands the whole string to DrawTextA with flags 0xa50, and
// 0x10 of those is DT_WORDBREAK: lines are broken between words so each fits the
// rect's WIDTH. This renderer draws at a point and honours only the '\n's it is
// given, so the breaks have to be inserted here.
//
// Faithful in the two details that are easy to get wrong:
//  * A word that does not fit ON ITS OWN is NOT broken. DT_WORDBREAK breaks
//    between words only; a single over-long word overflows the rect in the
//    original too (DT_WORD_ELLIPSIS/DT_EDITCONTROL would change that, and the
//    flags carry neither).
//  * An explicit '\n' is a hard break and each segment wraps on its own.
//
// The caller must have ARMED the same face and style the draw will use: advances
// differ per face, so measuring under a different one silently mis-wraps (which
// is what NGMeasureTrueTypeString's own comment warns about). Measuring does not
// consume the armed style, so one arm before this call covers every measurement.
static void NGWrapTextToWidth(const char *text, int32_t width_px, int32_t pixel_size,
                              char *out, size_t out_size) {
	if (out_size < 2) {
		return;
	}
	out[0] = 0;
	if (!text || !*text || width_px <= 0) {
		snprintf(out, out_size, "%s", text ? text : "");
		return;
	}
	if (NGIsUnicodeText(text)) {
		std::string all = NG_UTF8_MARK;
		bool first_line = true;
		for (const std::string &line : NGWrapTrueTypeUnicodeText(text, width_px, pixel_size)) {
			if (!first_line) {
				all += '\n';
			}
			first_line = false;
			all += line.substr(NG_UTF8_MARK_LENGTH);
		}
		snprintf(out, out_size, "%s", all.c_str());
		return;
	}

	size_t len = 0;
	bool first_line = true;

	for (const char *p = text; *p; ) {
		// Extend the line one WORD at a time for as long as it still fits.
		const char *fit_end = NULL;
		for (const char *w = p; ; ) {
			while (*w && *w != '\n' && *w != ' ') {
				w++;
			}

			char candidate[512];
			size_t n = (size_t)(w - p);
			if (n >= sizeof(candidate)) {
				n = sizeof(candidate) - 1;
			}
			memcpy(candidate, p, n);
			candidate[n] = 0;

			if (NGMeasureTrueTypeString(candidate, pixel_size) > width_px) {
				// One word that does not fit on its own still goes out whole -
				// DT_WORDBREAK breaks BETWEEN words and never inside one.
				if (!fit_end) {
					fit_end = w;
				}
				break;
			}

			fit_end = w;
			if (*w == 0 || *w == '\n') {
				break;
			}
			w++;   // step over the space and try the next word
		}

		if (!first_line && len + 1 < out_size) {
			out[len++] = '\n';
		}
		first_line = false;

		size_t n = (size_t)(fit_end - p);
		if (len + n + 1 > out_size) {
			n = (len + 1 < out_size) ? out_size - len - 1 : 0;
		}
		memcpy(out + len, p, n);
		len += n;
		out[len] = 0;

		// The break character itself is consumed, never drawn.
		p = (*fit_end == ' ' || *fit_end == '\n') ? fit_end + 1 : fit_end;
	}
}

// The letterbox bars' height a print string fired NOW is placed inside of, for
// NG_PRINT_STYLE::letterbox_height; 0 = none.
//
// TRNG's positioner (1.3.0.7 0x1007ba75) reads the height through a DWORD pointer
// (see NGTimerLetterboxBand), so the word above it - the bars' TARGET - is the high
// half. The bars and the black screen of flipeffects 367-369 have no target, and
// neither have bars on their way out: then the text stands inside them, and that is
// what this returns. While the bars of a FLYBY are on there is a target, the result
// is millions of pixels, and TRNG's text is off the screen for as long as it is
// there - an error of the original nobody meant: here such a text stands where it
// would without bars, as it always has in this port.
int16_t NGPrintLetterboxHeight() {
	if (!ng_script_is_trng || DestFadeScreenHeight || FadeScreenHeight <= 0)
		return 0;
	return FadeScreenHeight;
}

// FT_NARROW_CHARS ($1000) of the record's FT word, or of TextFormat= for a print
// without one: tomb4's own FF_SMALL, every letter's advance a quarter narrower and
// six-pixel spaces (TRNG hands the word's top nibble to PrintString as it is). The
// smooth face ignores it.
static uint16_t NGPrintNarrowFlag(const NG_PRINT_TEXT *record) {
	if (!ng_script_is_trng)
		return 0;
	const uint16_t ft = NGRecordHasFontType(record) ? record->font_type_ft
	                    : ng_text_format_flags_ft != NG_TEXT_FORMAT_IGNORE ? ng_text_format_flags_ft : 0;
	return (ft & FT_NARROW_CHARS) ? FF_SMALL : 0;
}

static void NGSubtitlePlacement(const NG_PRINT_TEXT *record, int32_t *out_x, int32_t *out_y, uint16_t *out_flags,
                                const NG_PRINT_STYLE &style, const char *text) {
	int32_t screen_w = phd_winxmax - phd_winxmin;
	int32_t screen_h = phd_winymax - phd_winymin;

	// A string with a place of its own (log 1249): TRNG's positioner takes it and nothing else
	// (1.3.1.0 0x1008087d) - no preset, no counting of lines, no shift for the letterbox bars.
	if (style.formatter_length) {
		// ConvertiRectMicroUnits (0x10022930), which keeps each step in a float.
		const float x_unit = (float)screen_w / 1000.0F, y_unit = (float)screen_h / 1000.0F;
		*out_x = phd_winxmin + (int32_t)(x_unit * (float)style.formatter_x);
		*out_y = phd_winymin + (int32_t)(y_unit * (float)style.formatter_y);
		*out_flags = (uint16_t)(style.formatter_flags | NG_TTF_FLAG_BASELINE_Y | NGPrintNarrowFlag(record));
		return;
	}

	// As with the colour, flipeffect 66's one-shot position wins outright -
	// including over a record's explicit X/Y, since the whole point of the
	// trigger is to place the next line somewhere else.
	if (style.alignment_ft == NG_PRINT_STYLE_UNSET && record && record->x_position >= 0 && record->y_position >= 0) {
		*out_x = phd_winxmin + record->x_position * screen_w / 1024;
		*out_y = phd_winymin + record->y_position * screen_h / 768;
		*out_flags = (uint16_t)(NG_TTF_FLAG_BASELINE_Y | NGPrintNarrowFlag(record));
		return;
	}

	// With no PARAM_PRINT_TEXT record, the level's TextFormat= FormatFlags give
	// the default position ("FormatFlags = FT_ constant to set the default
	// position of text"). Only with neither do we use the manual's documented
	// default of FT_BOTTOM_CENTER. This is what moves narration to the top of
	// the screen in the levels that ask for FT_TOP_CENTER - previously every
	// record-less line was pinned to the bottom regardless of the script.
	uint16_t alignment;
	if (style.alignment_ft != NG_PRINT_STYLE_UNSET) {
		alignment = style.alignment_ft & FT_ALIGNMENT_MASK;
	} else if (NGRecordHasFontType(record)) {
		alignment = record->font_type_ft & FT_ALIGNMENT_MASK;
	} else if (ng_text_format_flags_ft != NG_TEXT_FORMAT_IGNORE) {
		alignment = ng_text_format_flags_ft & FT_ALIGNMENT_MASK;
	} else {
		alignment = FT_BOTTOM_CENTER;
	}

	// A TRNG game: TRNG's own positioner, which counts the text's lines (log 1016).
	// Until then the presets below - a guess of July - put the first line of EVERY
	// bottom text on the last row of the screen: the second and later lines of Peak
	// Pyramid's narration fell off it.
	if (ng_script_is_trng) {
		int32_t lines = 1;
		for (const char *c = text; c && *c; c++)
			lines += (*c == '\n');
		int32_t band = 0;
		if (style.letterbox_height > 0)
			band = (int32_t)(((double)phd_winheight - 1.0) * (double)style.letterbox_height / 256.0) + 1;
		// Positions 8-11 stand a little higher for a text with a size of its own.
		const uint16_t size_bits = style.size_byte != NG_PRINT_STYLE_UNSET ? style.size_byte
		                           : (uint16_t)((NGRecordHasFontType(record) ? record->font_type_ft
		                                         : ng_text_format_flags_ft != NG_TEXT_FORMAT_IGNORE ? ng_text_format_flags_ft : 0) & 0x0FF0);
		NGTextPresetPlace((int32_t)alignment, lines, band, size_bits != 0, out_x, out_y, out_flags);
		// The smooth letters that stand in for the game's font are taller than the
		// original's small ones (MICRO: half height), so a text whose blank lines
		// were counted for those can still reach below the screen: lift it until its
		// last visible line is on it - the last before three line ends in a row, what
		// follows those is spacing (a "..." on the screen's last row in Peak Pyramid).
		// The game's own font takes TRNG's place as it is.
		if ((alignment == FT_BOTTOM_CENTER || alignment == FT_BOTTOM_LEFT || alignment == FT_BOTTOM_RIGHT) &&
		    text && !NGNarrationUsesClassicFont()) {
			const int32_t size = (int32_t)(NGSubtitleTrueTypePixelSize() * NGSubtitleSizeScale(record) * NGSubtitleFontRefFactor());
			NGSetTrueTypeStyle(false, false, true, true, 0.0F);   // measure with narration's face; armed again at the draw
			const float advance = NGTrueTypeLineAdvance(size);
			const char *spacing = strstr(text + strspn(text, "\n"), "\n\n\n");
			size_t length = spacing ? (size_t)(spacing - text) : strlen(text);
			while (length > 0 && (text[length - 1] == '\n' || text[length - 1] == ' '))
				length--;
			float below = (float)size * 0.25F;   // the last line's descenders
			for (size_t i = 0; i < length; i++) {
				if (text[i] == '\n')
					below += (i + 1 < length && text[i + 1] == '\n') ? (float)size * (16.0F / 24.0F) : advance;
			}
			const int32_t lowest = phd_winymax - band - (int32_t)below;
			if (*out_y > lowest)
				*out_y = lowest;
		}
		// The y is a baseline. The smooth face has always hung a TOP text below its
		// y instead (the place compared with the original), so
		// those keep it - the open list, Part D. Position 0 (a record's FT word
		// without a preset, and no x / y) is TRNG's top left: x 4, y the row height
		// (AggiornaPosStringa matches no case) - the same place as FT_TOP_LEFT.
		if (alignment != 0 && alignment != FT_TOP_CENTER && alignment != FT_TOP_LEFT && alignment != FT_TOP_RIGHT)
			*out_flags |= NG_TTF_FLAG_BASELINE_Y;
		*out_flags |= NGPrintNarrowFlag(record);
		return;
	}

	int32_t margin_x = screen_w / 32;
	int32_t margin_y = font_height;

	switch (alignment) {
		case FT_TOP_LEFT:
			*out_x = phd_winxmin + margin_x; *out_y = phd_winymin + margin_y; *out_flags = 0;
			break;
		case FT_TOP_RIGHT:
			*out_x = phd_winxmax - margin_x; *out_y = phd_winymin + margin_y; *out_flags = FF_RJUSTIFY;
			break;
		case FT_BOTTOM_LEFT:
			*out_x = phd_winxmin + margin_x; *out_y = phd_winymax - margin_y; *out_flags = 0;
			break;
		case FT_BOTTOM_RIGHT:
			*out_x = phd_winxmax - margin_x; *out_y = phd_winymax - margin_y; *out_flags = FF_RJUSTIFY;
			break;
		case FT_TOP_CENTER:
			*out_x = phd_winwidth >> 1; *out_y = phd_winymin + margin_y; *out_flags = FF_CENTER;
			break;
		case FT_CENTER_CENTER:
			*out_x = phd_winwidth >> 1; *out_y = (phd_winymin + phd_winymax) >> 1; *out_flags = FF_CENTER;
			break;
		case FT_UNDER_LEFT_BARS:
			*out_x = phd_winxmin + margin_x; *out_y = phd_winymin + margin_y * 5; *out_flags = 0;
			break;
		case FT_UNDER_RIGHT_BARS:
			*out_x = phd_winxmax - margin_x; *out_y = phd_winymin + margin_y * 5; *out_flags = FF_RJUSTIFY;
			break;
		case FT_BOTTOM_CENTER:
		default:
			*out_x = phd_winwidth >> 1; *out_y = phd_winymax - margin_y; *out_flags = FF_CENTER;
			break;
	}
}

NG_SUBTITLE_SLOT ng_subtitle_slots[MAX_NG_SUBTITLE_SLOTS];

// Flipeffect 66's pending one-shot colour/position, same lifetime rule.
static NG_PRINT_STYLE ng_next_print_style;

NG_PRINT_STYLE ng_extra_legend_style;
// TRNG's REAL print-style state: flipeffect 66 writes the colour/position
// globals (DLL 0x1009dd5f: [0x1037b64e]/[0x1037b652]) and NO print clears them.
// Since log 811 every print of a TRNG game reads this copy (see
// NGConsumeNextPrintStyle); ng_next_print_style, consumed by the next print,
// is left for the games that are not TRNG.
NG_PRINT_STYLE ng_persistent_print_style;
NG_PRINT_STYLE ng_legend_style;

void NGSetNextPrintStyle(uint16_t color_cl, uint16_t alignment_ft) {
	// 0 (and NGLE's IGNORE) mean "leave this field as it was" - see the note on
	// NG_PRINT_STYLE. Setting only one of the two is the normal case in the
	// levels that use this trigger, so the fields are stored independently
	// rather than as one style value.
	if (color_cl != 0 && color_cl != NG_PRINT_STYLE_UNSET)
		ng_next_print_style.color_cl = color_cl;

	if (alignment_ft != 0 && alignment_ft != NG_PRINT_STYLE_UNSET)
		ng_next_print_style.alignment_ft = alignment_ft;

	if (color_cl != 0 && color_cl != NG_PRINT_STYLE_UNSET)
		ng_persistent_print_style.color_cl = color_cl;
	if (alignment_ft != 0 && alignment_ft != NG_PRINT_STYLE_UNSET)
		ng_persistent_print_style.alignment_ft = alignment_ft;
}

// Per level, like every other NG one-shot: a pending style left over from the
// previous level must not colour the next level's first line.
void NGResetPrintStyles() {
	ng_next_print_style = NG_PRINT_STYLE();
	ng_persistent_print_style = NG_PRINT_STYLE();
	ng_extra_legend_style = NG_PRINT_STYLE();
	ng_legend_style = NG_PRINT_STYLE();
	NGClearDisplacedPrintStrings();
}

// The colour and position a print starts with.
//
// TRNG (log 811): flipeffect 66 writes the print-format block (0x1037b64e) and
// nothing clears it. The "print with the current settings" effects copy colour
// and position from it into their record when they fire - 64 / 65 / 360
// (0x1009dccf..), 148 / 149 (0x100a069e..) - and 201 copies the colour only
// (0x100a25c0). A FORMATTED print (203, 363 and their kin) builds its record
// from its PARAM_PRINT_TEXT / WTEXT data and never reads the block. So: the
// current settings for the first kind, nothing for the second, and no print
// uses anything up. TR Requiem sets its style once at the start of each level
// and prints all over it; until this log only the first message got it.
//
// Not a TRNG game: the old one-shot, as it was (no reading of what those
// engines do with their own flipeffect 66 has been made).
NG_PRINT_STYLE NGConsumeNextPrintStyle(bool formatted_print) {
	if (ng_script_is_trng) {
		NG_PRINT_STYLE current;
		current.letterbox_height = NGPrintLetterboxHeight();
		if (!formatted_print) {
			current.color_cl = ng_persistent_print_style.color_cl;
			current.alignment_ft = ng_persistent_print_style.alignment_ft;
			// ... and the format word's blink bit (log 1221): the record
			// these prints build copies the block's format word (+0xc).
			current.blink = NGPrintBlinkOn();
		}
		return current;
	}
	NG_PRINT_STYLE taken = ng_next_print_style;
	ng_next_print_style = NG_PRINT_STYLE();
	return taken;
}

// 0x100754c4, the print of a string that is no script string id: the record it
// makes or refreshes copies the block's colour (+0), position (+4), format word
// (+6, the blink bit) and size (+9) every time it is called - every frame for
// action 52's countdown and for StandBy='s texts (log 1224; the countdown did
// not take the blink bit until then - no installed game blinks one).
NG_PRINT_STYLE NGCurrentPrintStyle() {
	NG_PRINT_STYLE style = ng_persistent_print_style;
	style.letterbox_height = NGPrintLetterboxHeight();
	style.blink = NGPrintBlinkOn();
	return style;
}

// Flipeffect 81, "Set size characters for next Print String command".
//
// Despite the name it is not a one-shot, and it does not belong to the
// formatted prints. In Tomb_NextGeneration.dll (1.3.0.7 handler 0x1009e33e;
// 1.2.2.7 0x10076da4) it stores `table[<&>]` (0x10168818, ten entries) in byte
// +9 of the print-format block at 0x1037b64e - the block savegame chunk 0x8011
// carries - and nothing clears that byte after a print. It is read when a
// "print with the current settings" effect makes its record: flipeffects 64,
// 65 and 360 (0x1009dccf -> record +6), 148 / 149 (0x100a065c) and 201
// (0x100a2581), and by action 52's countdown. It is replaced by the next 81,
// set from the level's TextFormat= size bits when the level's script is read
// (parser 0x1006c237: `(FT & 0xFF0) >> 4`), and reset by flipeffect 76 and at
// every level load (0x10069179: +9 <- +0xA, which is 0). A formatted print
// (flipeffect 203, a PARAM_PRINT_TEXT record) has its own FT word and never
// reads it.
//
// Until log 763 the port had this the other way round: a one-shot taken by
// the next FORMATTED print, applied on the TrueType path only, and ignored by
// 64 / 65. Coyote Creek 2's boss level sets SC_ 2 (half height) before two
// flipeffect-64 messages; Movement At The Monastery sets 9 (atomic).
//
// Not followed: 148 / 149 (wait for Escape), 201 (vertical scroll) and 360
// draw at their own fixed size here - docs/unimplemented-and-open.md.
void NGSetPrintSizeCharacters(uint16_t sc_value) {
	if (sc_value >= 10) {
		// The DLL indexes past its table here; whatever byte follows is not
		// something to mirror.
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 81: SC_ size value %u is outside the table (0-9) - ignored", sc_value);
		return;
	}
	ng_persistent_print_style.size_byte = NGSizeByteForSC(sc_value);
}

// The size bits of the level's TextFormat= word, as TRNG's byte: what the
// current print size is until a flipeffect 81 says otherwise.
static uint8_t NGTextFormatSizeByte() {
	if (ng_text_format_flags_ft == NG_TEXT_FORMAT_IGNORE)
		return 0;
	return (uint8_t)((ng_text_format_flags_ft & 0x0FF0) >> 4);
}

// TRNG's current print block (0x1037b64e) as the level start leaves it, before
// any flipeffect 66 / 81: the level's TextFormat= when it has one - the start
// runs the command's words through the PARAM_PRINT_TEXT parser straight into
// the block (0x100746be -> 0x1006c19b: colour, the FT word's position 0xf,
// format 0xf000 and size 0xff0 bits) - and otherwise the defaults (colour 2,
// position 1, format 0x8000). Windows saves show both: Mystery of the Dark
// Pyramid (TextFormat= 6, 0x21) holds colour 6, format 0, size 2 in chunk
// 0x8011; Mists of Avalon and The Cursed Conundrum (none) 2, 1, 0x8000, 0.
// An UNSET colour or position in the port means exactly this value (log 954;
// until then the port wrote the defaults for every game). The port cannot
// tell a TextFormat= whose FT word is IGNORE from none - TRNG gives format 0
// for the first; no installed game has one.
void NGPrintBlockLevelStart(uint16_t *color, uint16_t *position, uint16_t *format) {
	if (ng_text_format_flags_ft == NG_TEXT_FORMAT_IGNORE) {
		*color = CL_WHITE;
		*position = FT_BOTTOM_CENTER;
		*format = 0x8000;
		return;
	}
	*color = ng_text_format_color_cl == NG_TEXT_FORMAT_IGNORE ? (uint16_t)CL_WHITE : ng_text_format_color_cl;
	*position = (uint16_t)(ng_text_format_flags_ft & 0x000F);
	*format = (uint16_t)(ng_text_format_flags_ft & 0xF000);
}

uint8_t NGCurrentPrintSizeByte() {
	return ng_persistent_print_style.size_byte != NG_PRINT_STYLE_UNSET ? (uint8_t)ng_persistent_print_style.size_byte
	                                                                   : NGTextFormatSizeByte();
}

void NGRestorePrintSizeByte(uint8_t size_byte) {
	// A byte equal to what the level's TextFormat= gives is "never set" - kept
	// UNSET, like the colour and position beside it (log 664).
	ng_persistent_print_style.size_byte = (size_byte == NGTextFormatSizeByte()) ? NG_PRINT_STYLE_UNSET : size_byte;
}

// Flipeffect 76 (DLL 0x1009e086 -> 0x10069179): the current colour, position
// and size go back to TRNG's level-start defaults - white, bottom centre,
// normal size - not to the level's TextFormat=; so do the blink speed (16)
// and the format word's blink bit (off) since log 1221. The rest of the
// format word (narrow) is not modelled as part of this block here.
void NGResetPrintFormat() {
	ng_next_print_style = NG_PRINT_STYLE();
	ng_persistent_print_style.color_cl = CL_WHITE;
	ng_persistent_print_style.alignment_ft = FT_BOTTOM_CENTER;
	ng_persistent_print_style.size_byte = 0;
	NGResetTextBlinkToDefaults();
}

void NGSubtitlesOutliveFlyby() {
	for (int32_t i = 0; i < MAX_NG_SUBTITLE_SLOTS; i++)
		ng_subtitle_slots[i].started_during_cutscene = false;
}

// A string printed while it is on screen (the port's ruling, log 1249). "If there is a string
// with this number already, use its record" says the comment in Paolone's source, and for a
// standard, PSX or PC string that is what happens. For an Extra NG string it never does, in
// any build the games ship: the record's number is read as a signed word, the trigger's as an unsigned one,
// and bit 15 is set in both (1.3.0.7 0x1009dc3b and 0x100a2841, 1.3.1.0 0x100a42ce) - so every
// print of one adds a record, which nobody sees as long as both stand in one place. Here the
// new print takes the old one's place when it IS the same place, as was meant; in another
// place both stay, as on Windows: a level can print a string twice for a shadow. Flipeffect
// 363 (Windows fonts) makes its record without looking for one (0x100a6d2f); the same record again
// refreshes its line here.
static bool NGSameRecordPlace(uint8_t print_text_a, uint8_t print_text_b) {
	if (print_text_a == print_text_b || print_text_a >= MAX_NG_PRINT_TEXTS || print_text_b >= MAX_NG_PRINT_TEXTS)
		return print_text_a == print_text_b;
	const NG_PRINT_TEXT &a = current_print_texts[print_text_a], &b = current_print_texts[print_text_b];
	const bool a_xy = a.x_position >= 0 && a.y_position >= 0, b_xy = b.x_position >= 0 && b.y_position >= 0;
	if (a_xy || b_xy)
		return a_xy == b_xy && a.x_position == b.x_position && a.y_position == b.y_position;
	return (a.font_type_ft & FT_ALIGNMENT_MASK) == (b.font_type_ft & FT_ALIGNMENT_MASK);
}

static bool NGSamePrintPlace(const NG_PRINT_STYLE &a, const NG_PRINT_STYLE &b) {
	if (a.formatter_length || b.formatter_length)
		return a.formatter_length && b.formatter_length && a.formatter_flags == b.formatter_flags &&
		       a.formatter_x == b.formatter_x && a.formatter_y == b.formatter_y;
	uint16_t color, position, format;
	NGPrintBlockLevelStart(&color, &position, &format);
	return (a.alignment_ft == NG_PRINT_STYLE_UNSET ? position : a.alignment_ft) ==
	       (b.alignment_ft == NG_PRINT_STYLE_UNSET ? position : b.alignment_ft);
}

void NGShowSubtitle(uint16_t string_id, uint8_t print_text_id, uint8_t text_source, uint16_t wtext_id) {
	// TEMP DEBUG (subtitle-color repro): log every REAL (not synthetically
	// forced) NGShowSubtitle call as the actual script triggers it, with its
	// resolved string/color, to find which real narration lines use which
	// CL_ colors.
	if (T4P_GETENV("T4P_DEBUG_SHOW_SUBTITLE_TRACE")) {
		const NG_PRINT_TEXT *rec = (print_text_id < MAX_NG_PRINT_TEXTS) ? &current_print_texts[print_text_id] : NULL;
		fprintf(stderr, "NGShowSubtitle: GlobalCounter=%u string_id=%d print_text_id=%d wtext_id=%d text=\"%s\" color_cl=%d cutseq=%d nocontrol=%d spotcam=%d\n",
		        (uint32_t)GlobalCounter, string_id, print_text_id, (int32_t)wtext_id, NGGetString((int16_t)(string_id | 0x8000)), rec ? rec->color_cl : -1,
		        (int32_t)GLOBAL_playing_cutseq, (int32_t)bDisableLaraControl, (int32_t)bUseSpotCam);
		fflush(stderr);
	}

	int32_t slot = -1;

	// Reuse the slot already showing this line, if any, so a repeated
	// print (e.g. re-triggering the same line) just refreshes the timer.
	// The line, not the string: in another place it is a second one (NGSamePrintPlace).
	for (int32_t i = 0; i < MAX_NG_SUBTITLE_SLOTS; i++) {
		const NG_SUBTITLE_SLOT &s = ng_subtitle_slots[i];
		if (s.active && s.string_id == string_id && s.text_source == text_source && s.wtext_id == wtext_id &&
		    (wtext_id != 0xffff || text_source != NG_SUBTITLE_SOURCE_NG_EXTRA || NGSameRecordPlace(s.print_text_id, print_text_id))) {
			slot = i;
			break;
		}
	}

	if (slot == -1) {
		for (int32_t i = 0; i < MAX_NG_SUBTITLE_SLOTS; i++) {
			if (!ng_subtitle_slots[i].active) {
				slot = i;
				break;
			}
		}
	}

	if (slot == -1) {
		NGLog(NG_LOG_TYPE_ERROR, "NGShowSubtitle: no free subtitle slots!");
		return;
	}

	const NG_PRINT_TEXT *record = (print_text_id < MAX_NG_PRINT_TEXTS) ? &current_print_texts[print_text_id] : NULL;

	// "No record" and "a record whose DurateTime is -1" are DIFFERENT states and
	// used to share the 8-second fallback. The manual is explicit about the
	// second one: "The number of seconds to show the text on the screen. To set
	// a time 'forever' type -1 or IGNORE in this field", with the remark that
	// such a string is removed by the "Remove (&)Extra NG String from screen"
	// flipeffect - which is flip 204, already wired to NGHideSubtitle.
	// Collapsing the two made every permanent string a timed one, which is why
	// Kitten Adventure's HUD counters appeared for a few seconds at level start
	// and then vanished for good. Only the absence of a record - the flip-64
	// style call that carries no formatting at all - takes the default.
	int32_t frames_remaining;
	if (record) {
		frames_remaining = (record->duration_seconds >= 0)
			? record->duration_seconds * NG_TICKS_PER_SECOND
			: NG_SUBTITLE_FRAMES_FOREVER;
	} else {
		frames_remaining = NG_SUBTITLE_DEFAULT_SECONDS * NG_TICKS_PER_SECOND;
	}

	// A WINDOWS FONT line (flip 363) takes its duration from the PARAM_WTEXT
	// record itself - in FRAMES, 0xffff meaning forever (the DLL decrements the
	// raw value once per rendered frame; MatM's title card uses 0xffff and is
	// taken down explicitly by flipeffect 364). It also owns the FLYING_TEXT
	// scale-in state.
	float fly_size = 0.0F;
	bool fly_done = true;
	if (wtext_id != 0xffff) {
		if (const NG_WTEXT *wt = NGGetWText(wtext_id)) {
			frames_remaining = (wt->duration_frames == 0xffff)
				? NG_SUBTITLE_FRAMES_FOREVER
				: (int32_t)wt->duration_frames;
			if (wt->flags & NG_WTF_FLYING_TEXT) {
				fly_size = 2.0F;
				fly_done = false;
			}
		}
	}

	ng_subtitle_slots[slot].active = true;
	ng_subtitle_slots[slot].string_id = string_id;
	ng_subtitle_slots[slot].print_text_id = print_text_id;
	ng_subtitle_slots[slot].frames_remaining = frames_remaining;
	ng_subtitle_slots[slot].text_source = text_source;
	ng_subtitle_slots[slot].wtext_id = wtext_id;
	ng_subtitle_slots[slot].wtext_fly_size = fly_size;
	ng_subtitle_slots[slot].wtext_fly_done = fly_done;
	NGWTextSetupEffects(ng_subtitle_slots[slot]);
	// Flipeffect 81's size is not a formatted print's (NGSetPrintSizeCharacters);
	// the field stays for the savegame layout.
	ng_subtitle_slots[slot].size_characters_sc = 0xffff;
	// A formatted print: in TRNG its record alone, flipeffect 66 is not read.
	ng_subtitle_slots[slot].style = NGConsumeNextPrintStyle(true);
	// Captured HERE, not read at draw time: what matters is whether a flyby
	// was already on screen when the line was issued. Measured on both levels
	// this distinguishes - Kitten Adventure's HUD counters are issued at
	// GlobalCounter 2 with spotcam/nocontrol both clear, MatM's title card at
	// 573/618/678 with both set.
	ng_subtitle_slots[slot].started_during_cutscene = NGFlybyPutsUp();
}

// See the declaration in gameflow.h. Allocates into any free slot, same as
// NGShowSubtitle itself; the caller (the 0x8452 savegame reader) supplies
// fields already resolved from the saved record, so unlike NGShowSubtitle
// there is no PARAM_PRINT_TEXT lookup or one-shot-size/style consumption here
// - the one-shot values were already consumed once, at the original
// NGShowSubtitle call the save captured.
// The Windows-font lines on screen (flipeffect 363) as TRNG's records, AZ_PRINT_WINDOWS_TEXT
// 63 (log 1053): +2 the PARAM_WTEXT id, +4 frames left, +6 the ExtraNG string, +8 what the
// line's effects keep - InitWTextEffect's, trng_flipeffects.cpp: flying and pulsing the font's
// size {i32 its own, f32 now, least or last, most, step; i32 rest}, a colour change {u32
// the font's, u32 now, 3 x i8 step, 3 x u8 least at +0xC, most at +0x10}.
int32_t NGSynthesizeWTextRecords(NGProgressiveAction *out, int32_t max_out) {
	int32_t n = 0;
	for (int32_t i = 0; i < MAX_NG_SUBTITLE_SLOTS && n < max_out; i++) {
		const NG_SUBTITLE_SLOT &slot = ng_subtitle_slots[i];
		const NG_WTEXT *wt = slot.active && slot.wtext_id != 0xffff ? NGGetWText(slot.wtext_id) : NULL;
		const NG_WINDOWS_FONT *font = wt ? NGSubtitleWindowsFont(slot) : NULL;
		if (!font)
			continue;
		NGProgressiveAction *r = &out[n++];
		memset(r, 0, sizeof(*r));
		r->type = AZ_PRINT_WINDOWS_TEXT;
		r->item_index = (int16_t)slot.wtext_id;
		r->duration = slot.frames_remaining < 0 ? 0xffff : (uint16_t)slot.frames_remaining;
		r->argument1_u16 = slot.string_id;
		if (wt->flags & NG_WTF_FLYING_TEXT) {
			r->argument2_i32[0] = font->size_font;
			r->argument2_f32[1] = slot.wtext_fly_done ? (float)font->size_font : slot.wtext_fly_size;
			r->argument2_f32[2] = (float)font->size_font;
			r->argument2_f32[3] = 1.15F;
			r->argument2_i32[5] = slot.wtext_fly_done ? 1 : 0;
		}
		if (wt->flags & NG_WTF_PULSING_TEXT) {
			r->argument2_i32[0] = font->size_font;
			r->argument2_f32[1] = slot.wtext_pulse_size;
			r->argument2_f32[2] = slot.wtext_pulse_min;
			r->argument2_f32[3] = slot.wtext_pulse_max;
			r->argument2_f32[4] = slot.wtext_pulse_step;
			r->argument2_i32[5] = slot.wtext_pulse_hold;
		}
		if (wt->flags & NG_WTF_CHANGE_COLOR) {
			for (int32_t c = 0; c < 3; c++) {
				r->argument2_u8[c] = NGWTextColorChannel(font->text_rgb, c);
				r->argument2_u8[4 + c] = slot.wtext_color_now[c];
				r->argument2_s8[8 + c] = slot.wtext_color_step[c];
				r->argument2_u8[12 + c] = slot.wtext_color_min[c];
				r->argument2_u8[16 + c] = slot.wtext_color_max[c];
			}
		}
	}
	return n;
}

bool NGRestoreWTextRecord(const NGProgressiveAction *r) {
	if (r->type != AZ_PRINT_WINDOWS_TEXT)
		return false;
	if (NGGetWText((uint16_t)r->item_index))
		NGRestoreSubtitleSlot(r->argument1_u16, (uint8_t)r->item_index,
		                      r->duration == 0xffff ? NG_SUBTITLE_FRAMES_FOREVER : r->duration,
		                      NG_SUBTITLE_SOURCE_NG_EXTRA, (uint16_t)r->item_index, 0xffff,
		                      NG_PRINT_STYLE_UNSET, NG_PRINT_STYLE_UNSET);
	return true;
}

void NGRestoreSubtitleSlot(uint16_t string_id, uint8_t print_text_id, int32_t frames_remaining,
                            uint8_t text_source, uint16_t wtext_id, uint16_t size_characters_sc,
                            uint16_t color_cl, uint16_t alignment_ft) {
	// The slot already showing this line, if any: since log 954 a permanent
	// line comes back twice from one of the port's own saves - TRNG's record in
	// chunk 0x8007 first, then this port's richer one in 0x8452 - and is one line.
	int32_t slot = -1;
	for (int32_t i = 0; i < MAX_NG_SUBTITLE_SLOTS; i++) {
		if (ng_subtitle_slots[i].active && ng_subtitle_slots[i].string_id == string_id &&
		    ng_subtitle_slots[i].text_source == text_source && ng_subtitle_slots[i].wtext_id == wtext_id &&
		    (wtext_id != 0xffff || ng_subtitle_slots[i].print_text_id == print_text_id)) {
			slot = i;
			break;
		}
	}
	for (int32_t i = 0; slot == -1 && i < MAX_NG_SUBTITLE_SLOTS; i++) {
		if (!ng_subtitle_slots[i].active) {
			slot = i;
			break;
		}
	}

	if (slot == -1) {
		NGLog(NG_LOG_TYPE_ERROR, "NGRestoreSubtitleSlot: no free subtitle slots!");
		return;
	}

	ng_subtitle_slots[slot].active = true;
	ng_subtitle_slots[slot].string_id = string_id;
	ng_subtitle_slots[slot].print_text_id = print_text_id;
	ng_subtitle_slots[slot].frames_remaining = frames_remaining;
	ng_subtitle_slots[slot].text_source = text_source;
	ng_subtitle_slots[slot].wtext_id = wtext_id;
	// A WTEXT fly-in that was still mid-animation at the moment of save is a
	// vanishingly rare window (it completes in well under a second); treat
	// every restored line as already settled at full size rather than
	// persisting the animation's own progress for it.
	ng_subtitle_slots[slot].wtext_fly_size = 0.0F;
	ng_subtitle_slots[slot].wtext_fly_done = true;
	// Pulse and colour change start again from the font's own size and colour:
	// the port's chunk 0x8452 does not carry their phase (TRNG's own record in
	// chunk 0x8007 would; a WTEXT line is not written there - log 962).
	NGWTextSetupEffects(ng_subtitle_slots[slot]);
	ng_subtitle_slots[slot].size_characters_sc = size_characters_sc;
	ng_subtitle_slots[slot].style.color_cl = color_cl;
	ng_subtitle_slots[slot].style.alignment_ft = alignment_ft;
	ng_subtitle_slots[slot].style.letterbox_height = 0;   // placed anew, as TRNG does after a load
	// A FOREVER line that survived into a savegame is a HUD readout by
	// construction: the game cannot be saved while a flyby holds the screen, so
	// a restored permanent line was necessarily issued during normal play. Left
	// false deliberately, and therefore not persisted in chunk 0x8452.
	ng_subtitle_slots[slot].started_during_cutscene = false;

	if (T4P_GETENV("T4P_DEBUG_SHOW_SUBTITLE_TRACE")) {
		fprintf(stderr, "NGRestoreSubtitleSlot: slot=%d string_id=%d print_text_id=%d frames_remaining=%d\n",
		        slot, string_id, print_text_id, frames_remaining);
		fflush(stderr);
	}
}

// Flipeffect 204 (1.3.0.7 0x100a29f6): the prints of this Extra NG string. Not a WINDOWS FONT
// line, which is another record type, and not the PSX or PC string of the same number, which has
// another word - both went too until log 1249.
void NGHideSubtitle(uint16_t string_id) {
	for (int32_t i = 0; i < MAX_NG_SUBTITLE_SLOTS; i++) {
		NG_SUBTITLE_SLOT &slot = ng_subtitle_slots[i];
		if (slot.active && slot.string_id == string_id && slot.wtext_id == 0xffff && slot.text_source == NG_SUBTITLE_SOURCE_NG_EXTRA)
			slot.active = false;
	}
}

// Flipeffect 67, "Erase all strings showed with Print String effect" (1.3.0.7 0x1009dd78): every
// record of type 7 and nothing else. The WINDOWS FONT lines stay, and so does the level's name
// (CMD_LEGEND), which is the exe's own - both were wiped until log 1249: Goddess of Time fires 67
// in front of each line of its story.
void NGEraseAllPrintStrings() {
	for (int32_t i = 0; i < MAX_NG_SUBTITLE_SLOTS; i++) {
		if (ng_subtitle_slots[i].wtext_id == 0xffff)
			ng_subtitle_slots[i].active = false;
	}
	ng_extra_legend_time = 0;
	if (ng_legend_from_print_flipeffect)
		gfLegendTime = 0;
	NGClearDisplacedPrintStrings();
}

// Flipeffect 364 (TRNG 0x100a6e37, log 972): the FIRST WINDOWS FONT line
// (record type 0x3f) whose string is <&> AND whose PARAM_WTEXT is (E) gets one
// frame left (+4 = 1), which its drawer counts down to 0 before drawing - so it
// is gone at once. Nothing else is touched: until log 972 the port hid every
// slot showing the string, a formatted print (203) of it included.
void NGHideWTextLine(uint16_t string_id, uint16_t wtext_id) {
	for (int32_t i = 0; i < MAX_NG_SUBTITLE_SLOTS; i++) {
		NG_SUBTITLE_SLOT &slot = ng_subtitle_slots[i];
		if (slot.active && slot.wtext_id != 0xffff && slot.string_id == string_id && slot.wtext_id == wtext_id) {
			slot.active = false;
			return;
		}
	}
}

// ---------------------------------------------------------------------------
// More than one "print with the current settings" string at a time (log 812).
//
// TRNG keeps a type-7 record per print (flipeffects 64 / 65 / 360) and its draw
// pass (0x100bef2c -> 0x100beb0b) prints every record each frame at the position
// and in the colour that record captured. Two different strings are therefore on
// screen together. The same string again restarts its record - a standard one; an
// Extra NG string gets a second record (NGSamePrintPlace has the port's rule; until
// log 1249 the port took the first case for both, as log 812 had read the search).
//
// The port has one slot for 64 and one for 65. Rather than rebuild those, a
// string that a NEW print would push out of its slot is moved here and goes
// on being drawn until its own time is up.
struct NG_DISPLACED_PRINT {
	bool active = false;
	uint16_t string_word = 0;   // TRNG's record key: the number, | 0x8000 for an Extra NG string
	int32_t time = 0;           // -1 = infinite, > 0 = frames left
	NG_PRINT_STYLE style;
};
static NG_DISPLACED_PRINT ng_displaced_prints[MAX_NG_DISPLACED_PRINTS];

// ---------------------------------------------------------------------------
// The NAME of a damage room's or a cold water's bar (log 1233), the Damage= command's
// BarName. TRNG prints it as one more type-7 record (MostraStringaDamage, 1.3.0.7
// 0x100549e8; 1.2.2.6 0x1004254f and 1.2.2.7 0x1004bbd6 the same): no end (0xffff), the
// positions 8 / 9 under the two bars, size byte 0x10 LITTLE_ALWAYS under DMG_LITTLE_TEXT
// and 0 without it - never TextFormat='s SizeCharacterMenu -, and the DEFAULT colour and
// format words of the print block (0x1037b65a = white, 0x1037b661), which nothing
// changes: TextFormat= and flipeffects 66 / 75 write the current ones. So white and not
// blinking in every game. Who puts it up and takes it down: NGProcessRoomBar (trng.cpp).
//
// It is kept beside the other prints because its line is the classic font's in a game
// whose narration the port draws with a smooth face, as the bars' other lettering is.
// Until log 1233 the name was drawn with the bar, and not at all where there is none.
struct NG_ROOM_BAR_NAME {
	bool active = false;
	uint16_t string_word = 0;   // TRNG's record key, as in the list above
	bool little_text = false;
};
static NG_ROOM_BAR_NAME ng_room_bar_names[2];   // the damage room's, the cold water's

void NGShowRoomBarName(bool cold, uint16_t string_word, bool little_text) {
	NG_ROOM_BAR_NAME &name = ng_room_bar_names[cold ? 1 : 0];
	name.active = true;
	name.string_word = string_word;
	name.little_text = little_text;
}

void NGRemoveRoomBarName(bool cold) {
	ng_room_bar_names[cold ? 1 : 0].active = false;
}

static void NGDrawRoomBarNames() {
	if (NGGetDrawState() == NG_DRAW_STATE_BLANK)
		return;
	for (int32_t i = 0; i < 2; i++) {
		const NG_ROOM_BAR_NAME &name = ng_room_bar_names[i];
		if (!name.active)
			continue;
		const char *text = NGSubstituteVariablePlaceholders(NGGetString((int16_t)name.string_word));
		if (!text || !text[0])
			continue;
		int32_t x, y;
		uint16_t flags;
		float letter_w, letter_h;
		NGTextPresetPlace(i ? NG_TIMER_POSITION_DOWN_COLD_BAR : NG_TIMER_POSITION_DOWN_DAMAGE_BAR, 1, 0, name.little_text, &x, &y, &flags);
		NGPrintStringClassicScale(name.little_text ? 0x10 : 0, &letter_w, &letter_h);
		PrintStringScaled(x, y, CL_WHITE, text, flags, letter_w, letter_h);
	}
}

void NGRemoveDisplacedPrintString(uint16_t string_word) {
	// The bars' names are records of the same list and go by the same key.
	for (int32_t i = 0; i < 2; i++) {
		if (ng_room_bar_names[i].active && ng_room_bar_names[i].string_word == string_word)
			ng_room_bar_names[i].active = false;
	}
	for (int32_t i = 0; i < MAX_NG_DISPLACED_PRINTS; i++) {
		if (ng_displaced_prints[i].active && ng_displaced_prints[i].string_word == string_word)
			ng_displaced_prints[i].active = false;
	}
}

void NGClearDisplacedPrintStrings() {
	for (int32_t i = 0; i < MAX_NG_DISPLACED_PRINTS; i++)
		ng_displaced_prints[i] = NG_DISPLACED_PRINT();
	ng_room_bar_names[0] = ng_room_bar_names[1] = NG_ROOM_BAR_NAME();
}

// One more print in the list above; false when it is full.
static bool NGAddDisplacedPrint(uint16_t string_word, int32_t time, const NG_PRINT_STYLE &style) {
	for (int32_t i = 0; i < MAX_NG_DISPLACED_PRINTS; i++) {
		NG_DISPLACED_PRINT &print = ng_displaced_prints[i];
		if (print.active)
			continue;
		print.active = true;
		print.string_word = string_word;
		print.time = time;
		print.style = style;
		return true;
	}
	NGLog(NG_LOG_TYPE_ERROR, "Print String: more than %d strings on screen at once - string %u%s left out", MAX_NG_DISPLACED_PRINTS + 2,
	      (uint32_t)(string_word & 0x7fff), (string_word & 0x8000) ? " (Extra NG)" : "");
	return false;
}

// Flipeffect 65 while the level's name (CMD_LEGEND) is on: the exe's caption is no record, in
// TRNG both are on screen. True: the print is in the list, the slot keeps the caption. Until
// log 1249 the print took the caption down.
bool NGPrintBesideLevelName(uint16_t string_word, int32_t time, const NG_PRINT_STYLE &style) {
	if (!ng_script_is_trng || ng_legend_from_print_flipeffect || gfLegendTime == 0)
		return false;
	return NGAddDisplacedPrint(string_word, time, style);
}

// Called by flipeffects 64 / 65 before they take their slot for
// `new_string_word`, which will have `new_style`.
void NGDisplacePrintStringFor(uint16_t new_string_word, const NG_PRINT_STYLE &new_style) {
	if (!ng_script_is_trng)
		return;
	const bool extra = (new_string_word & 0x8000) != 0;
	// The print it replaces leaves this list.
	if (!extra) {
		NGRemoveDisplacedPrintString(new_string_word);
	} else {
		for (int32_t i = 0; i < MAX_NG_DISPLACED_PRINTS; i++) {
			NG_DISPLACED_PRINT &print = ng_displaced_prints[i];
			if (print.active && print.string_word == new_string_word && NGSamePrintPlace(print.style, new_style))
				print.active = false;
		}
	}

	uint16_t old_word;
	int32_t old_time;
	const NG_PRINT_STYLE *old_style;
	if (extra) {
		old_word = (uint16_t)(ng_extra_legend_string_id | 0x8000);
		old_time = ng_extra_legend_time;
		old_style = &ng_extra_legend_style;
	} else {
		// Only a flipeffect-65 print is a record; a level-name caption is not.
		if (!ng_legend_from_print_flipeffect)
			return;
		old_word = (uint16_t)gfLegend;
		old_time = gfLegendTime;
		old_style = &ng_legend_style;
	}
	if (old_time == 0 || (old_word == new_string_word && (!extra || NGSamePrintPlace(*old_style, new_style))))
		return;
	if (NGAddDisplacedPrint(old_word, old_time, *old_style) && T4P_GETENV("T4P_DEBUG_TEXT_DRAW")) {
		fprintf(stderr, "TEXT_DRAW: string %#06x stays on screen beside the new string %#06x (%d frames left)\n",
		        (uint32_t)old_word, (uint32_t)new_string_word, old_time);
		fflush(stderr);
	}
}

// A string's own place in front of its text, "#x:y:text" in thousandths of the screen, with
// a letter before x for what x is: L (or none) the text's left end, R its right end, C its
// middle (log 1249). Only TRNG 1.3.1.0 has it; its source and its DLL (EstraiFormattatore,
// 0x100a3527) agree. A head it cannot read is logged there and the string printed whole.
bool NGReadTextFormatter(uint16_t string_id, NG_PRINT_STYLE *style) {
	const char *text = NGGetString((int16_t)(string_id | 0x8000));
	if (!text || text[0] != '#')
		return false;

	uint16_t flags = 0;
	const char *c = text + 1;
	switch (*c) {
		case 'L': case 'l': c++; break;
		case 'R': case 'r': c++; flags = FF_RJUSTIFY; break;
		case 'C': case 'c': c++; flags = FF_CENTER; break;
	}
	int32_t place[2];
	for (int32_t i = 0; i < 2; i++) {
		const char *first = c;
		int32_t value = 0;
		for (; *c >= '0' && *c <= '9'; c++) {
			// TRNG copies any number of digits into 40 bytes; a million is off every screen.
			if (value < 1000000)
				value = value * 10 + (*c - '0');
		}
		if (c == first || *c != ':') {
			NGLog(NG_LOG_TYPE_ERROR, "Extra NG string %u: syntax error in its position formatter (#x:y:text) - printed as it is",
			      (uint32_t)string_id);
			return false;
		}
		c++;
		place[i] = value;
	}
	if (c - text > 0xffff)
		return false;
	style->formatter_length = (uint16_t)(c - text);
	style->formatter_flags = flags;
	style->formatter_x = place[0];
	style->formatter_y = place[1];
	return true;
}

const char *NGTextAfterFormatter(const char *text, const NG_PRINT_STYLE &style) {
	if (!text || !style.formatter_length || strnlen(text, style.formatter_length) < style.formatter_length)
		return text;
	return text + style.formatter_length;
}

void NGPrintChainText(uint16_t string_id, int32_t frames) {
	NG_PRINT_STYLE style = NGConsumeNextPrintStyle();
	style.size_byte = ng_persistent_print_style.size_byte;
	NGReadTextFormatter(string_id, &style);
	NGAddDisplacedPrint((uint16_t)(string_id | 0x8000), frames, style);
}

static void NGDrawDisplacedPrintStrings() {
	for (int32_t i = 0; i < MAX_NG_DISPLACED_PRINTS; i++) {
		NG_DISPLACED_PRINT &print = ng_displaced_prints[i];
		if (!print.active)
			continue;
		// As the two slots fetch theirs: an Extra NG string by its word, a
		// standard string through the level's own string table.
		const char *text = (print.string_word & 0x8000) ? NGGetString((int16_t)print.string_word)
		                                                : GetCustomStringForTextID(print.string_word);
		text = NGSubstituteVariablePlaceholders(NGTextAfterFormatter(text, print.style));
		if (text && !NGTextBlinkHidden(NULL, print.style.blink))
			NGDrawPrintStringText(text, print.style);
		if (print.time > 0 && --print.time == 0)
			print.active = false;
	}
}

// ---------------------------------------------------------------------------
// The texts on screen in a savegame (log 954). TRNG keeps every print as a
// type-7 record of its progressive-action list and its savegame FILE writes
// that list (chunk 0x8007, 0x10067df6; the port writes them for a file only -
// see NGSynthesizePrintRecords on the hub block) and reads it back
// (0x100b360b) - so a message, or a HUD line shown
// "forever", is still there after a reload. The port kept them in its slots
// only and a reload dropped them. Record fields, from the builders:
//   flipeffects 64 / 65 / 360 (0x1009dbcb): +2 the string (| 0x8000 for 64 and
//   360), +4 seconds x 30 or 0xffff (an (E) of 0, or 360), +6 the current size
//   byte, +0xc the current format word, +0xe 0xffff, +0x10 the current colour,
//   +0x14 the current position;
//   flipeffects 203 / 207 / 208 (0x100a2794): +2 the string (203 | 0x8000, 207
//   + 0xcc, 208 + 0x12c), +4 DurateTime x 30 or 0xffff, +6 / +0xc / +0x10 /
//   +0x14 the PARAM_PRINT_TEXT record's size, format, colour and position, +0xe
//   its id.
// Mystery of the Dark Pyramid's Windows start save holds one of the second
// kind (string 32, record 6, 48 of 120 frames left), field for field.
// The "current" values of the first kind are what the port's 0x8011 writer
// gives TRNG too: an UNSET colour / position / size is the block as the level
// start leaves it (NGPrintBlockLevelStart, the TextFormat= size bits), the
// format word that start's (the port does not follow a change of it) - and a
// value equal to it reads back as UNSET. Since log 1221 a print copies the
// block's blink bit, flipeffect 75's included (NG_PRINT_STYLE::blink), and the
// reader takes it from +0xc; the writer still puts the level start's word
// there - flipeffect 75's bit in this record is TRNG's, but a change of what
// the port writes waits for a Windows check (the open list).
static uint16_t NGPrintRecordFrames(int32_t time) {
	if (time < 0)
		return 0xffff;
	return time > 0xfffe ? (uint16_t)0xfffe : (uint16_t)time;
}

static void NGFillLegendRecord(NG_PRINT_RECORD *r, uint16_t string_word, int32_t time, const NG_PRINT_STYLE &style) {
	uint16_t start_color, start_position, start_format;
	NGPrintBlockLevelStart(&start_color, &start_position, &start_format);
	*r = NG_PRINT_RECORD();
	r->string_word = string_word;
	r->frames = NGPrintRecordFrames(time);
	r->size_byte = style.size_byte != NG_PRINT_STYLE_UNSET ? (uint16_t)(style.size_byte & 0xFF) : (uint16_t)NGTextFormatSizeByte();
	r->format = start_format;
	r->param_id = 0xffff;
	r->color = style.color_cl != NG_PRINT_STYLE_UNSET ? style.color_cl : start_color;
	r->position = style.alignment_ft != NG_PRINT_STYLE_UNSET ? style.alignment_ft : start_position;
	// A string with a place of its own (log 1249): +0xe says so (0x100a43f1, 0x1004f1b5), and the
	// side it hangs from is in the format word's two upper bits. The place itself is read from
	// the string again after a load, in both engines (AggiornaPosStringa).
	if (style.formatter_length) {
		r->param_id = 0xfffe;
		r->format = (uint16_t)((start_format & 0x3fff) | style.formatter_flags);
	}
}

// T4P_DEBUG_PRINT_STEPS=1: after the records of every frame have run, the prints with the
// current settings as TRNG's records would hold them - for tools/dll_twin/chaintexts_dll.py.
void NGDebugPrintSteps() {
	if (!T4P_GETENV("T4P_DEBUG_PRINT_STEPS"))
		return;
	char line[4096];
	int32_t used = snprintf(line, sizeof(line), "PRINTSTEP: gc=%u w=%d h=%d row=%d runs=%d", (uint32_t)GlobalCounter, (int32_t)phd_winxmax,
	                        (int32_t)phd_winymax, font_height, (int32_t)NGTextPassRuns());
	auto print = [&](uint16_t string_word, int32_t time, const NG_PRINT_STYLE &style) {
		if (!time || !(string_word & 0x8000) || used >= (int32_t)sizeof(line))
			return;
		const char *text = NGTextAfterFormatter(NGGetString((int16_t)string_word), style);
		NG_PRINT_RECORD r;
		int32_t x, y;
		uint16_t flags;
		NGFillLegendRecord(&r, string_word, time, style);
		NGSubtitlePlacement(NULL, &x, &y, &flags, style, text);
		used += snprintf(line + used, sizeof(line) - used, " | print %u,%u,%u,%u,%u,%u,%u,%d,%d,%d,%u", (uint32_t)(string_word & 0x7fff), (uint32_t)r.frames,
		                 (uint32_t)r.size_byte, (uint32_t)(flags & (FF_CENTER | FF_RJUSTIFY)) >> 14, (uint32_t)r.param_id, (uint32_t)r.color,
		                 (uint32_t)r.position, (int32_t)style.blink, x, y, (uint32_t)style.formatter_length);
	};
	print((uint16_t)(ng_extra_legend_string_id | 0x8000), ng_extra_legend_time, ng_extra_legend_style);
	for (int32_t i = 0; i < MAX_NG_DISPLACED_PRINTS; i++) {
		if (ng_displaced_prints[i].active)
			print(ng_displaced_prints[i].string_word, ng_displaced_prints[i].time, ng_displaced_prints[i].style);
	}
	for (int32_t i = 0; i < progressive_action_count && used < (int32_t)sizeof(line); i++) {
		const NGProgressiveAction &r = progressive_actions[i];
		if (r.type == AZ_CHAIN_TEXTS)
			used += snprintf(line + used, sizeof(line) - used, " | chain %u,%u,%u", (uint32_t)(uint16_t)r.item_index, (uint32_t)r.duration, (uint32_t)r.argument1_u16);
	}
	fprintf(stderr, "%s\n", line);
	fflush(stderr);
}

int32_t NGGetPrintRecords(NG_PRINT_RECORD *out, int32_t max_out) {
	if (!ng_script_is_trng)
		return 0;
	int32_t n = 0;
	// TRNG has one record per word of a standard, PSX or PC string: such a word
	// already written is not written again. An Extra NG string has one per print
	// (NGSamePrintPlace); until log 1249 its second print was left out too.
	auto add = [&](const NG_PRINT_RECORD &r) {
		for (int32_t i = 0; i < n; i++) {
			if (!(r.string_word & 0x8000) && out[i].string_word == r.string_word)
				return;
		}
		if (n < max_out)
			out[n++] = r;
	};
	NG_PRINT_RECORD r;
	if (ng_extra_legend_time != 0) {
		NGFillLegendRecord(&r, (uint16_t)(ng_extra_legend_string_id | 0x8000), ng_extra_legend_time, ng_extra_legend_style);
		add(r);
	}
	if (ng_legend_from_print_flipeffect && gfLegendTime != 0) {
		NGFillLegendRecord(&r, (uint16_t)gfLegend, gfLegendTime, ng_legend_style);
		add(r);
	}
	for (int32_t i = 0; i < MAX_NG_DISPLACED_PRINTS; i++) {
		const NG_DISPLACED_PRINT &print = ng_displaced_prints[i];
		if (print.active && print.time != 0) {
			NGFillLegendRecord(&r, print.string_word, print.time, print.style);
			add(r);
		}
	}
	// The formatted prints. A WINDOWS FONT line (363) is another record type,
	// and a string above 255 is AkyVMix02's objective panel, not a flipeffect's.
	for (int32_t i = 0; i < MAX_NG_SUBTITLE_SLOTS; i++) {
		const NG_SUBTITLE_SLOT &slot = ng_subtitle_slots[i];
		if (!slot.active || slot.frames_remaining == 0 || slot.wtext_id != 0xffff || slot.string_id > 255)
			continue;
		const NG_PRINT_TEXT &text = current_print_texts[slot.print_text_id];
		// The DLL's PARAM_PRINT_TEXT parse turns IGNORE into colour 2 and FT 1
		// (0x1006c19b) - so does the port's since log 1220, which leaves these two
		// tests a no-op; kept, so this record does not depend on the parser.
		const uint16_t color = text.color_cl == 0xffff ? (uint16_t)CL_WHITE : text.color_cl;
		const uint16_t ft = text.font_type_ft == 0xffff ? (uint16_t)FT_BOTTOM_CENTER : text.font_type_ft;
		r = NG_PRINT_RECORD();
		switch (slot.text_source) {
			case NG_SUBTITLE_SOURCE_PSX: r.string_word = (uint16_t)(slot.string_id + 0xcc); break;
			case NG_SUBTITLE_SOURCE_PC:  r.string_word = (uint16_t)(slot.string_id + 0x12c); break;
			default:                     r.string_word = (uint16_t)(slot.string_id | 0x8000); break;
		}
		r.frames = NGPrintRecordFrames(slot.frames_remaining);
		r.size_byte = (uint16_t)((ft & 0x0FF0) >> 4);
		r.format = (uint16_t)(ft & 0xF000);
		r.param_id = slot.print_text_id;
		r.color = color;
		r.position = (uint16_t)(ft & 0x000F);
		add(r);
	}
	return n;
}

void NGRestorePrintRecord(const NG_PRINT_RECORD &record) {
	if (!ng_script_is_trng || record.frames == 0)
		return;
	const int32_t time = record.frames == 0xffff ? -1 : (int32_t)record.frames;
	if (record.param_id != 0xffff && record.param_id != 0xfffe) {
		uint8_t source;
		uint16_t id;
		if (record.string_word & 0x8000) {
			source = NG_SUBTITLE_SOURCE_NG_EXTRA;
			id = (uint16_t)(record.string_word & 0x7fff);
		} else if (record.string_word >= 0x12c) {
			source = NG_SUBTITLE_SOURCE_PC;
			id = (uint16_t)(record.string_word - 0x12c);
		} else if (record.string_word >= 0xcc) {
			source = NG_SUBTITLE_SOURCE_PSX;
			id = (uint16_t)(record.string_word - 0xcc);
		} else {
			id = 0xffff;
			source = NG_SUBTITLE_SOURCE_NG_EXTRA;
		}
		if (id > 255 || record.param_id > 255) {
			NGLog(NG_LOG_TYPE_ERROR, "savegame: a print of string word %#06x with PARAM_PRINT_TEXT %u has no place here - not restored",
			      (uint32_t)record.string_word, (uint32_t)record.param_id);
			return;
		}
		NGRestoreSubtitleSlot(id, (uint8_t)record.param_id, time < 0 ? NG_SUBTITLE_FRAMES_FOREVER : time, source,
		                      0xffff, 0xffff, NG_PRINT_STYLE_UNSET, NG_PRINT_STYLE_UNSET);
		return;
	}

	// The name of a damage room's or cold water's bar, out of a Windows save made while it
	// was up (log 1233). Until then it came back as a message of its own that nothing took
	// down. The port writes no such record: TRNG puts the name up again by itself.
	if (time < 0) {
		const NG_DAMAGE_SETUP &damage = current_damage_room_setup, &cold = current_cold_water_setup;
		if (record.position == NG_TIMER_POSITION_DOWN_DAMAGE_BAR && damage.bar_name_string == record.string_word) {
			NGShowRoomBarName(false, record.string_word, record.size_byte != 0);
			return;
		}
		if (record.position == NG_TIMER_POSITION_DOWN_COLD_BAR && cold.bar_name_string == record.string_word) {
			NGShowRoomBarName(true, record.string_word, record.size_byte != 0);
			return;
		}
	}

	uint16_t start_color, start_position, start_format;
	NGPrintBlockLevelStart(&start_color, &start_position, &start_format);
	NG_PRINT_STYLE style;
	style.color_cl = record.color == start_color ? NG_PRINT_STYLE_UNSET : record.color;
	style.alignment_ft = record.position == start_position ? NG_PRINT_STYLE_UNSET : record.position;
	style.size_byte = record.size_byte == NGTextFormatSizeByte() ? NG_PRINT_STYLE_UNSET : (uint16_t)(record.size_byte & 0xFF);
	// +0xc, the format word the print copied: its blink bit (log 1221). The
	// port's own records hold the level start's word here (NGFillLegendRecord).
	style.blink = (record.format & FT_BLINK_CHARS) != 0;
	const uint16_t id = (uint16_t)(record.string_word & 0x7fff);
	if (record.param_id == 0xfffe && (record.string_word & 0x8000))
		NGReadTextFormatter(id, &style);
	if (record.string_word & 0x8000) {
		if (ng_extra_legend_time == 0 && id <= 255) {
			ng_extra_legend_string_id = (uint8_t)id;
			ng_extra_legend_time = time;
			ng_extra_legend_style = style;
			return;
		}
	} else if (gfLegendTime == 0 && id <= 255) {
		gfLegend = (uint8_t)id;
		gfLegendTime = time;
		ng_legend_style = style;
		ng_legend_from_print_flipeffect = true;
		return;
	}
	// Its slot is taken: beside it, as a displaced string.
	if (!(record.string_word & 0x8000))
		NGRemoveDisplacedPrintString(record.string_word);
	NGAddDisplacedPrint(record.string_word, time, style);
}

// The classic font's glyph scale for a "print with the current settings" line
// of this size byte (< 0: the level's TextFormat= size bits) - what flipeffect
// 64's legend is drawn with. For the vertical scroll (trng_vscroll.cpp).
void NGPrintStringClassicScale(int32_t size_byte, float *out_w, float *out_h) {
	NG_PRINT_STYLE style;
	if (size_byte >= 0)
		style.size_byte = (uint16_t)(size_byte & 0xFF);
	NGPrintSizeByteScope size_scope(style);
	NGSubtitleClassicScale(NULL, out_w, out_h);
}

// The same line's size on the TrueType stand-in: one factor, as every print
// drawn there takes it (NGSubtitleSizeScale - half height 0.75, half char
// 0.5, double 2.0; atomic, micro and half width 1.0). For the scrolls (log
// 972); every scroll an installed game draws there comes out at 1.0.
float NGPrintStringTrueTypeScale(int32_t size_byte) {
	NG_PRINT_STYLE style;
	if (size_byte >= 0)
		style.size_byte = (uint16_t)(size_byte & 0xFF);
	NGPrintSizeByteScope size_scope(style);
	return NGSubtitleSizeScale(NULL);
}

// Where a PARAM_PRINT_TEXT record puts its line (the port's placement for a
// formatted print, NGSubtitlePlacement): y is the baseline. For flipeffect
// 206, whose record keeps the y TRNG's position routine gives the record
// (0x1007ba75) and moves x alone (log 972). False for an id with no record.
bool NGPrintTextRecordPlacement(uint16_t print_text_id, const char *text, int32_t *out_x, int32_t *out_y) {
	if (print_text_id >= MAX_NG_PRINT_TEXTS)
		return false;
	uint16_t flags = 0;
	NG_PRINT_STYLE style;
	style.letterbox_height = NGPrintLetterboxHeight();
	NGSubtitlePlacement(&current_print_texts[print_text_id], out_x, out_y, &flags, style, text);
	return true;
}

void NGHideAllSubtitles() {
	for (int32_t i = 0; i < MAX_NG_SUBTITLE_SLOTS; i++) {
		ng_subtitle_slots[i].active = false;
	}
	ng_extra_legend_time = 0;
	NGClearDisplacedPrintStrings();
}

// T4P_DEBUG_STRING_FONT_AUDIT=1 - one-shot sweep of every NG-extra string the
// level defines, reporting which of them CANNOT use the level's TrueType font
// and why. Text rendering silently splits into two very different renderers -
// the level-authored TrueType font, and the classic sprite font it falls back to
// - and the split is decided per string by StringInRange(). That makes "this
// line looks different from that one" a property of the text's bytes rather than
// of the trigger that printed it, which is impossible to guess from a
// screenshot. A byte below 20 that is not tab/newline is worse than a font
// change: the classic font reads it as an inline colour escape and overrides the
// colour the caller asked for.
void NGDebugStringFontAudit() {
	if (!T4P_GETENV("T4P_DEBUG_STRING_FONT_AUDIT") || gfCurrentLevel == 0) {
		return;
	}
	static bool audited = false;
	static int32_t delay = 0;
	if (audited || ++delay < 60) {
		return;
	}
	audited = true;

	// Sweep the WHOLE extra-string table, not the first 256. The 256 was
	// arbitrary and it hid things: this level's AkyVMix02 panels reference
	// string ids 305-327, so every panel caption was invisible to the audit -
	// and to anyone using the audit to find out which line a record produces.
	// NGGetString bounds-checks the extra table itself, so this is safe.
	int32_t total = 0, fallback = 0, escapes = 0;
	for (int32_t id = 0; id < MAX_NG_STRINGS; id++) {
		char *text = NGGetString((int16_t)(id | 0x8000));
		if (!text || !*text) {
			continue;
		}
		total++;

		if (T4P_GETENV("T4P_DEBUG_STRING_FONT_AUDIT_ALL")) {
			fprintf(stderr, "NGSTRING[%3d] = \"%.70s\"\n", id, text);
		}

		int32_t bad_byte = 0, bad_offset = 0;
		if (NGStringFitsTrueTypeFont(text, &bad_byte, &bad_offset)) {
			continue;
		}
		fallback++;

		bool is_escape = bad_byte < 20 && bad_byte != 9 && bad_byte != 10;
		if (is_escape) {
			escapes++;
		}
		fprintf(stderr, "STRING_FONT_AUDIT: ng string %3d falls back to the classic font - byte %d (%#04x) at offset %d%s | \"%.50s\"\n",
		        id, bad_byte, bad_byte, bad_offset,
		        is_escape ? "  *** INLINE COLOUR ESCAPE - overrides the requested colour ***" : "",
		        text);
	}
	fprintf(stderr, "STRING_FONT_AUDIT: %d NG string(s) defined, %d fall back to the classic font, %d of those override the colour\n",
	        total, fallback, escapes);

	// The STANDARD string table too, under ..._ALL. A level's on-screen text is
	// not all NG-extra: "which record produced this line?" cannot be answered
	// from the extra table alone, and assuming it can sent one investigation
	// looking for a string that was never there.
	if (T4P_GETENV("T4P_DEBUG_STRING_FONT_AUDIT_ALL")) {
		for (int32_t id = 0; id <= TXT_NUM_STRINGS; id++) {
			char *text = NGGetString((int16_t)id);
			if (text && *text) {
				fprintf(stderr, "STDSTRING[%3d] = \"%.70s\"\n", id, text);
			}
		}
	}
	fflush(stderr);
}

// T4P_DEBUG_FORCE_EXTRA_LEGEND="<ng string id>[,<seconds>]"
// Shows a flipeffect-64 style NG-extra legend line without reaching its trigger.
// That path is the one with NO PARAM_PRINT_TEXT record (it passes NULL for
// colour and placement), so it is the only way to see what the level's own
// TextFormat= defaults actually look like - the subtitle-slot path always has a
// record and never consults them. Flipeffect 64 is this level's most-used text
// trigger (188 calls), so those defaults matter.
void NGDebugForceExtraLegend() {
	const char *spec = T4P_GETENV("T4P_DEBUG_FORCE_EXTRA_LEGEND");
	if (!spec || gfCurrentLevel == 0) {
		return;
	}
	static bool forced = false;
	static int32_t delay = 0;
	if (forced || ++delay < 60) {
		return;
	}
	forced = true;

	// "<string>[,<seconds>[,<CL_ colour>,<FT_ alignment>]]" - the last two are
	// flipeffect 66's one-shot style, applied through the same
	// NGSetNextPrintStyle/NGConsumeNextPrintStyle path a real 66 uses, since the
	// levels that call 66 all sit deep inside games we cannot reach headlessly.
	int32_t string_id = 0, seconds = 30, force_cl = 0, force_ft = 0;
	if (sscanf(spec, "%d,%d,%d,%d", &string_id, &seconds, &force_cl, &force_ft) < 1) {
		return;
	}

	if (force_cl || force_ft) {
		NGSetNextPrintStyle((uint16_t)force_cl, (uint16_t)force_ft);
	}

	ng_extra_legend_string_id = (uint8_t)string_id;
	ng_extra_legend_time = seconds * NG_TICKS_PER_SECOND;
	ng_extra_legend_style = NGConsumeNextPrintStyle();   // exactly what flip 64 does
	ng_extra_legend_style.size_byte = ng_persistent_print_style.size_byte;
	fprintf(stderr, "T4P_DEBUG_FORCE_EXTRA_LEGEND: string %d for %ds - TextFormat colour_cl=%u flags=%#06x, flip66 style cl=%u ft=%u\n",
	        string_id, seconds, ng_text_format_color_cl, ng_text_format_flags_ft,
	        ng_extra_legend_style.color_cl, ng_extra_legend_style.alignment_ft);
	fflush(stderr);
}

bool NGIsAnySubtitleActive() {
	if (ng_extra_legend_time != 0) {
		return true;
	}
	for (int32_t i = 0; i < MAX_NG_SUBTITLE_SLOTS; i++) {
		if (ng_subtitle_slots[i].active) {
			return true;
		}
	}
	return false;
}

static uint16_t* gfScriptOffset;
static uint8_t* gfScriptWad = 0;
static char* gfExtensions = 0;
static int32_t nFrames = 1;
uint8_t gfInitialiseGame = 1;
uint8_t gfResetHubDest;   // the exe's 0x7fd168; AkyVMix01's flipeffect 582 writes it (log 1307)
static uint8_t gfCutNumber = 0;
static uint8_t gfResidentCut[4];

static int8_t fmv_to_play[2] = { 0, 0 };
static int8_t num_fmvs = 0;

/*misc*/

char *GetCustomStringForTextID(int32_t id) {
	return &gfStringWad[gfStringOffset[id]];
}

char *GetLanguageStringOrEmpty(int32_t id) {
	static char empty[1] = "";

	if (id < 0 || id >= gfNumStrings)
		return empty;

	return GetCustomStringForTextID(id);
}

char *GetFixedStringForTextID(int32_t id) {
	static char none[1] = "";
	if (id < 0) {   // an item's name a trigger took from the Extra NG strings (AkyVMix01's 584, log 1304)
		char *text = ng_script_is_trng ? NGGetString((int16_t)id) : NULL;
		return text ? text : none;
	}
	int32_t off_id = id;
	if (!get_game_mod_global_info()->tr_times_exclusive && off_id > TXT_The_Gold_Mask) {
		off_id -= 3;
	}

	if (!get_game_mod_global_info()->tr_level_editor && off_id > TXT_OEM1) {
		off_id -= 1;
	}
	return GetCustomStringForTextID(off_id);
}

int32_t CalculateTextIDForPuzzleItemName(int32_t id) {
	int32_t off_id = id;
	if (!get_game_mod_global_info()->tr_times_exclusive && off_id > TXT_The_Gold_Mask) {
		off_id += 3;
	}

	if (!get_game_mod_global_info()->tr_level_editor && off_id > TXT_OEM1) {
		off_id += 1;
	}
	return off_id;
}

// Does a level jump (a FINISH trigger, TRNG's level change) go to the title rather
// than to the level it names? Stock tomb4 sends a number ABOVE the script's level
// count to the title (exe 0x451213: `cmp al,dl / sbb / not / and`), and authors
// build on it - The Quest of Gold ends its last cutscene with FINISH 37 and floors
// the pits of Esprit and Nuclear 1 with it ("fell off the path"). Two jumps it does
// not catch are errors of the original, corrected by the port's ruling
//  (log 997) so that they reach the title as well:
//  - exactly the level count, which reads gfScriptOffset[nLevels], past the table;
//  - a level whose file the game does not ship. The original frees the level,
//    clears its memory and then skips the load when the file will not open
//    (LoadTrLevel 0x47477F -> 0x4749C7) and runs on in an empty level; here it was
//    a fatal error that closed the window. Esprit has 32 such FINISH 24 sectors
//    (`SETTOMB`, never shipped) inside the same pits as its FINISH 37 ones.
// A GF_NOLEVEL entry has no file by design: the gameflow loop passes through it to
// the next level, as the original does, so it is not "missing".
static bool GFLevelJumpGoesToTitle(int32_t level, bool log = true) {
	if (level >= Gameflow->nLevels) {
		if (log)
			Log(2, "Level jump to level %d: past the script's last level (%d) - to the title", level,
		    Gameflow->nLevels - 1);
		return true;
	}

	const int16_t file_id = gfLevelFilenames[level];
	if (file_id < 0 || file_id >= Gameflow->nFileNames)
		return false;

	// The name exactly as S_LoadLevelFile builds it.
	char name[80];
	snprintf(name, sizeof(name), "%s.TR4", &gfFilenameWad[gfFilenameOffset[file_id]]);
	for (char* c = name; *c; c++)
		*c = (*c == '\\') ? '/' : (char)tolower((uint8_t)*c);

	if (T4PFileExists(name))
		return false;

	if (log)
		Log(1, "Level jump to level %d: its file %s is not in the game - to the title, as for a level past the "
		    "script's end (log 997)", level, name);
	return true;
}

// INFO=json (log 1276): for the game manager, which asks the engine what a folder holds instead of
// reading SCRIPT.DAT a second way. Runs after LoadGameflow and both manifest passes, before SDL.
// A level's file is named exactly as GFLevelJumpGoesToTitle / S_LoadLevelFile build it.
void GFPrintGameInfo() {
	std::string out = "T4P_INFO_JSON: {\"info\":1";
	const MOD_GLOBAL_INFO* global = get_game_mod_global_info();

	out += ",\"user_dir\":" + platform_json_string(global->game_user_dir_name);
	// Where this game's saves are - or would be, with the folder a setting names missing (log 1278).
	std::string saves_problem;
	const std::string game_data_root = T4PGameDataRoot(&saves_problem);
	if (game_data_root.empty())
		out += ",\"saves\":null,\"saves_problem\":" + platform_json_string(saves_problem.c_str());
	else
		out += ",\"saves\":" + platform_json_string((game_data_root + (global->game_user_dir_name ? global->game_user_dir_name : "") + PATH_SEPARATOR + "saves").c_str());
	out += std::string(",\"trng\":") + (ng_script_is_trng ? "true" : "false");
	if (NGGameTextCodePage() != 1252)   // what the names in the savegames are written in (log 1324)
		out += ",\"code_page\":" + std::to_string(NGGameTextCodePage());
	out += std::string(",\"title\":") + (Gameflow->TitleEnabled ? "true" : "false");

	out += ",\"levels\":[";
	for (int32_t i = 1; i < Gameflow->nLevels; i++) {
		char name[80] = "";
		const int16_t file_id = gfLevelFilenames[i];
		const bool has_file = file_id >= 0 && file_id < Gameflow->nFileNames;
		if (has_file) {
			snprintf(name, sizeof(name), "%s.TR4", &gfFilenameWad[gfFilenameOffset[file_id]]);
			for (char* c = name; *c; c++)
				*c = (*c == '\\') ? '/' : (char)tolower((uint8_t)*c);
		}
		if (i > 1)
			out += ',';
		out += "{\"index\":" + std::to_string(i);
		out += ",\"name\":" + NGGameTextJson(GetCustomStringForTextID(gfLevelNames[i]));
		out += ",\"file\":" + (has_file ? platform_json_string(name) : std::string("null"));
		out += std::string(",\"present\":") + (has_file && T4PFileExists(name) ? "true" : "false") + "}";
	}
	out += "]";

	out += ",\"plugins\":[";
	bool first = true;
	for (int32_t i = 0; i < MAX_NG_PLUGINS; i++) {
		if (!ng_plugins[i].is_enabled)
			continue;
		if (!first)
			out += ',';
		first = false;
		out += "{\"name\":" + platform_json_string(NGGetPluginString(i));
		out += std::string(",\"present\":") + (ng_plugins[i].dll_present ? "true" : "false");
		out += std::string(",\"disabled\":") + (ng_plugins[i].disabled_by_script ? "true" : "false") + "}";
	}
	out += "]}";

	printf("%s\n", out.c_str());
	fflush(stdout);
}

bool GFLevelExists(int32_t level) {
	return level > 0 && !GFLevelJumpGoesToTitle(level, false);
}

// The last level of the script whose file is in the game's folder (0 = none) - for the progress journal
// (log 1280): a level finish that leads to the title is the game's end there, and may be a punishment elsewhere.
int32_t GFLastLevelWithFile() {
	for (int32_t level = Gameflow->nLevels - 1; level > 0; level--) {
		if (GFLevelExists(level))
			return level;
	}
	return 0;
}

// The level DoGameflow goes to next: what its status switches below make of gfStatus
// after DoLevel / DoTitle, for the loading screen, which comes up before they run.
// -1 when the program ends. Keep in step with those switches.
static int32_t GFNextLevel(bool from_title) {
	int32_t level;

	switch (gfStatus) {
		case 1:
			level = Gameflow->TitleEnabled ? 0 : 1;
			break;

		case 2:
			level = savegame.CurrentLevel & 0x7F;
			break;

		case 3:
			level = gfLevelComplete;
			if (!from_title && (Gameflow->DemoDisc || Gameflow->nLevels == 2 || GFLevelJumpGoesToTitle(level, false)))
				level = 0;
			break;

		default:
			return -1;
	}

	// A GF_NOLEVEL entry loads nothing: the gameflow passes through it to the next.
	while (level > 0 && level < Gameflow->nLevels - 1 && gfLevelFilenames[level] == -1)
		level++;

	return level;
}

void DoGameflow() {
	uint8_t* gf;
	uint8_t n;

	if (!get_game_mod_global_info()->tr_times_exclusive) {
		PlayFmvNow(0);
	}
	// A TREP game's first video (log 1299); not in a scripted test run, which goes straight into a level.
	if (NGFlepExePatches()->trep_boot_video && !T4P_GETENV("T4P_DEBUG_NEW_GAME") && !T4P_GETENV("T4P_DEBUG_LOAD_SLOT"))
		TrepPlayVideo(0);
	do_boot_screen(Gameflow->Language);
	num_fmvs = 0;
	fmv_to_play[0] = 0;
	fmv_to_play[1] = 0;
	gfCurrentLevel = Gameflow->TitleEnabled ? 0 : 1;
	gf = &gfScriptWad[gfScriptOffset[gfCurrentLevel]];

	while (1) {
		switch (n = *gf++) {
			case CMD_FMV:
				// TRNG takes the line over (0x451434): its videos are shown by triggers (log 1268).
				if (ng_script_is_trng) {
					NGFmvScriptRecord(gf[0]);
				} else if (!get_game_mod_global_info()->tr_times_exclusive && num_fmvs < 2) {   // two fit
					fmv_to_play[num_fmvs] = gf[0];
					num_fmvs++;
				}
				gf++;
				break;

			case CMD_LEVEL:
				gfLevelFlags = gf[1] | (gf[2] << 8);
				SetLaraHairForLevel();
				// The classic per-level flags word decides, among other things,
				// whether the inventory survives the NEXT level change
				// (GF_RESETHUB with gfResetHubDest) - name it once per level.
				Log(2, "CMD_LEVEL: level %d flags=%#x (RESETHUB=%d dest=%d)", gfCurrentLevel, (uint32_t)gfLevelFlags,
				    (gfLevelFlags & GF_RESETHUB) ? 1 : 0, (int32_t)gfResetHubDest);

				// Tomb4Plus
				InitFont();

				if (!(gfLevelFlags & GF_NOLEVEL)) {
					// The progress journal (log 1280): what the game manager's info pane counts. Not the
					// demos a TRNG title screen plays - nobody played those.
					const int32_t progress_level = gfCurrentLevel;
					const bool progress = !(ng_script_is_trng && NGDemoTitleChainRuns());
					if (progress)
						T4PProgressLevel(progress_level, GetCustomStringForTextID(gfLevelNames[progress_level]),
						                 gfGameMode == GF_GAME_MODE_SAVEGAME ? "load" : gfInitialiseGame ? "new" : "next");

					DoLevel(gf[3], gf[4]);

					if (progress) {
						// A finish to level 39 rolls the credits (DoLevel makes it status 1); one to a level the
						// game does not have goes to the title, as the switch below decides - "to" 0 for both.
						const bool credits = gfStatus == 1 && gfLevelComplete == 39 && bDoCredits;
						const bool to_title = credits || (gfStatus == 3 && (Gameflow->DemoDisc || Gameflow->nLevels == 2 ||
						                                                  GFLevelJumpGoesToTitle(gfLevelComplete, false)));
						T4PProgressLeft(progress_level, credits ? 3 : gfStatus, to_title ? 0 : gfLevelComplete, credits);
					}
				} else {
					gfStatus = 999;
					gfCurrentLevel++;
				}

				// The texts on screen are cleared after the switch below: a level
				// left for another (case 3) stores them in its hub block first, as
				// TRNG's Patch_CF does at the end of the exe's level-leaving save,
				// with the texts still live (log 1010).
				LaserSight = 0;
				BinocularRange = 0;
				gfResidentCut[0] = 0;
				gfResidentCut[1] = 0;
				gfResidentCut[2] = 0;
				gfResidentCut[3] = 0;
				gfUVRotate = 0;
				gfNumMips = 0;
				gfMirrorRoom = -1;

				// TRNG (patch 0xDF at 0x4511A3, 1.3.0.7 0x100d878c, with Patch_CF 0x100d817f): a level
				// left by a finish keeps its fog colour through the save below, so its hub block holds
				// it, and loses it right after. Zeroed here, the hub stored black and a return to the
				// level drew black distance fog (log 1060).
				bool ng_fog_after_save;   // no initialiser: later case labels jump past it
				ng_fog_after_save = ng_script_is_trng && gfStatus == 3;

				if (!ng_fog_after_save)
					SetDistanceFogColor(0, 0, 0);

				SetVolumetricFogColor(0, 0, 0);

				switch (gfStatus) {
					case 1:
						gfInitialiseGame = 1;
						gfCurrentLevel = Gameflow->TitleEnabled ? 0 : 1;
						break;

					case 2:
						gfGameMode = GF_GAME_MODE_SAVEGAME;
						gfCurrentLevel = savegame.CurrentLevel & 0x7F;
						break;

					case 3:

						// T4P_DEBUG_NO_RESETHUB: keep the hub across ResetHub levels, so
						TrepHealthKeep();   // Lara's health for the next level (log 1300)
						// a T4P_DEBUG_LEVEL_JUMP chain can fill the ten-entry hub table
						// - no installed game does that on its own (log 706).
						if (T4PConvertRuns()) {
							// A conversion going on to a stored level (log 1292): the hub stays as the
							// file gave it - nothing stored, nothing reset.
						} else if ((gfLevelFlags & GF_RESETHUB && gfLevelComplete == gfResetHubDest || skipped_level) &&
						        !T4P_GETENV("T4P_DEBUG_NO_RESETHUB")) {
							sgInitialiseHub(0);
							skipped_level = 0;
						} else if (NGDemoTitleChainRuns() && sgHubHoldsLevel(gfLevelComplete)) {
							// The title's demos come back to a level shown before: it starts as built
							// (the original loads it again and again, log 1236).
							sgInitialiseHub(0);
						} else
							sgSaveLevel();

						if (Gameflow->DemoDisc || Gameflow->nLevels == 2)
							gfCurrentLevel = 0;
						else {
							// Stock: `gfLevelComplete > nLevels` only (log 997 - see the helper).
							if (GFLevelJumpGoesToTitle(gfLevelComplete))
								gfCurrentLevel = 0;
							else
								gfCurrentLevel = gfLevelComplete;
						}

						break;

					case 4:
						return;
				}

				if (ng_fog_after_save)
					SetDistanceFogColor(0, 0, 0);

				gfLegendTime = 0;
				NGHideAllSubtitles();
				gf = &gfScriptWad[gfScriptOffset[gfCurrentLevel]];
				break;

			case CMD_TITLE:
				gfLevelFlags = gf[0] | (gf[1] << 8);
				SetLaraHairForLevel();

				// Tomb4Plus
				InitFont();

				DoTitle(gf[2], gf[3]);
				gfResidentCut[0] = 0;
				gfResidentCut[1] = 0;
				gfResidentCut[2] = 0;
				gfResidentCut[3] = 0;
				gfUVRotate = 0;
				gfNumMips = 0;
				gfMirrorRoom = -1;

				switch (gfStatus) {
					case 2:
						gfGameMode = GF_GAME_MODE_SAVEGAME;
						gfCurrentLevel = savegame.CurrentLevel & 0x7F;
						break;

					case 3:
						gfGameMode = GF_GAME_MODE_LEVEL;
						gfCurrentLevel = gfLevelComplete;
						gfInitialiseGame = 1;
						break;

					case 4:
						return;
				}

				gf = &gfScriptWad[gfScriptOffset[gfCurrentLevel]];
				break;

			case CMD_ENDSEQ:
				continue;

			case CMD_PLAYCUT:
				gfCutNumber = gf[0];
				gf++;
				// TEMP DEBUG (sleigh/teleporter repro)
				if (T4P_GETENV("T4P_DEBUG_CUTNUM")) {
					fprintf(stderr, "CMD_PLAYCUT: gfCurrentLevel=%d gfCutNumber=%d CutSceneTriggered=%#x played=%d\n",
					        gfCurrentLevel, gfCutNumber, (uint32_t)CutSceneTriggered,
					        CheckCutPlayed(gfCutNumber) != 0);
					fflush(stderr);
				}
				break;

			case CMD_CUT1:
				gfResidentCut[0] = gf[0];
				gf++;
				break;

			case CMD_CUT2:
				gfResidentCut[1] = gf[0];
				gf++;
				break;

			case CMD_CUT3:
				gfResidentCut[2] = gf[0];
				gf++;
				break;

			case CMD_CUT4:
				gfResidentCut[3] = gf[0];
				gf++;
				break;

			case CMD_LAYER1:
				LightningRGB[0] = gf[0];
				LightningRGBs[0] = gf[0];
				gfLayer1Col.r = gf[0];

				LightningRGB[1] = gf[1];
				LightningRGBs[1] = gf[1];
				gfLayer1Col.g = gf[1];

				LightningRGB[2] = gf[2];
				LightningRGBs[2] = gf[2];
				gfLayer1Col.b = gf[2];

				gfLayer1Vel = gf[3];
				gf += 4;
				break;

			case CMD_LAYER2:
				LightningRGB[0] = gf[0];
				LightningRGBs[0] = gf[0];
				gfLayer2Col.r = gf[0];

				LightningRGB[1] = gf[1];
				LightningRGBs[1] = gf[1];
				gfLayer2Col.g = gf[1];

				LightningRGB[2] = gf[2];
				LightningRGBs[2] = gf[2];
				gfLayer2Col.b = gf[2];

				gfLayer2Vel = gf[3];
				gf += 4;
				break;

			case CMD_UVROT:
				gfUVRotate = gf[0];
				gf++;
				break;

			case CMD_LEGEND:
				gfLegend = gf[0];
				ng_legend_from_print_flipeffect = false;   // CMD_LEGEND: stock level-name caption
				gf++;

				if (gfGameMode != GF_GAME_MODE_SAVEGAME)
					gfLegendTime = get_game_mod_level_misc_info(gfCurrentLevel)->legend_timer;

				break;

			case CMD_LENSFLARE:
				gfLensFlare.x = ((gf[1] << 8) | gf[0]) << 8;
				gfLensFlare.y = int16_t((gf[3] << 8) | gf[2]) << 8;
				gfLensFlare.z = ((gf[5] << 8) | gf[4]) << 8;
				gfLensFlareColour.r = gf[6];
				gfLensFlareColour.g = gf[7];
				gfLensFlareColour.b = gf[8];
				gf += 9;
				break;

			case CMD_MIRROR:
				gfMirrorRoom = gf[0];
				gfMirrorZPlane = (gf[4] << 24) | (gf[3] << 16) | (gf[2] << 8) | gf[1];
				gf += 5;
				break;

			case CMD_FOG:
				SetDistanceFogColor(gf[0], gf[1], gf[2]);
				SetVolumetricFogColor(gf[0], gf[1], gf[2]);

				gf += 3;
				break;

			case CMD_ANIMATINGMIP:
				gfMips[gfNumMips] = gf[0];
				gfNumMips++;
				gf++;
				break;

			case CMD_CAMERA:
				gfLoadCam.x = (gf[3] << 24) | (gf[2] << 16) | (gf[1] << 8) | gf[0];
				gfLoadCam.y = (gf[7] << 24) | (gf[6] << 16) | (gf[5] << 8) | gf[4];
				gfLoadCam.z = (gf[11] << 24) | (gf[10] << 16) | (gf[9] << 8) | gf[8];
				gfLoadTarget.x = (gf[15] << 24) | (gf[14] << 16) | (gf[13] << 8) | gf[12];
				gfLoadTarget.y = (gf[19] << 24) | (gf[18] << 16) | (gf[17] << 8) | gf[16];
				gfLoadTarget.z = (gf[23] << 24) | (gf[22] << 16) | (gf[21] << 8) | gf[20];
				gfLoadRoom = gf[24];
				gf += 25;
				// TEMP DEBUG (sleigh/teleporter repro)
				if (T4P_GETENV("T4P_DEBUG_LOADCAM")) {
					fprintf(stderr, "CMD_CAMERA: gfCurrentLevel=%d gfLoadRoom=%d cam=(%d,%d,%d) target=(%d,%d,%d)\n",
					        gfCurrentLevel, (int32_t)gfLoadRoom, gfLoadCam.x, gfLoadCam.y, gfLoadCam.z,
					        gfLoadTarget.x, gfLoadTarget.y, gfLoadTarget.z);
					fflush(stderr);
				}
				break;

			case CMD_RESETHUB:
				gfResetHubDest = gf[0];
				gf++;
				break;

			default:
				if (n >= CMD_KEY1 && n <= CMD_KEY12)
					n -= 82;
				else if (n >= CMD_PUZZLE1 && n <= CMD_PUZZLE12)
					n -= 122;
				else if (n >= CMD_PICKUP1 && n <= CMD_PICKUP4)
					n -= 78;
				else if (n >= CMD_EXAMINE1 && n <= CMD_EXAMINE3)
					n -= 59;
				else if (n >= CMD_KEYCOMBO1_1 && n <= CMD_KEYCOMBO8_2)
					n -= 101;
				else if (n >= CMD_PUZZLECOMBO1_1 && n <= CMD_PUZZLECOMBO8_2)
					n += 111;
				else if (n >= CMD_PICKUPCOMBO1_1 && n <= CMD_PICKUPCOMBO4_2)
					n -= 113;

				inventry_objects_list[n].objname = CalculateTextIDForPuzzleItemName(gf[0] | (gf[1] << 8));
				inventry_objects_list[n].yoff = gf[2] | (gf[3] << 8);
				inventry_objects_list[n].scale1 = gf[4] | (gf[5] << 8);
				inventry_objects_list[n].yrot = gf[6] | (gf[7] << 8);
				inventry_objects_list[n].xrot = gf[8] | (gf[9] << 8);
				inventry_objects_list[n].zrot = gf[10] | (gf[11] << 8);
				inventry_objects_list[n].flags = gf[12] | (gf[13] << 8);
				NGAkyVMix01InventoryScripted(n);
				// T4P_DEBUG_INV_NAMES - which inventory slot each script
				// Key=/Puzzle=/Pickup=/...Combo= line names, with the text.
				// The bridge from "Carved Pieces of Wood" in a report to the
				// bit T4P_DEBUG_INV_DUMP prints.
				if (T4P_GETENV("T4P_DEBUG_INV_NAMES")) {
					int32_t sid = inventry_objects_list[n].objname;
					const char *txt = GetFixedStringForTextID(sid);
					fprintf(stderr, "INVNAME level=%d slot=%d objslot=%d string=%d \"%s\"\n", gfCurrentLevel, n,
					        (int32_t)inventry_objects_list[n].object_number, sid, txt ? txt : "?");
					fflush(stderr);
				}
				gf += 14;
				break;
		}
	}
}

// All TRNG legend/subtitle text for the frame. This used to live inline in
// the game loop BEFORE DrawPhaseGame, which put its quads into the sort list
// that OutputSky() flushes - so the text rendered before the sky and the
// world, got painted over, and only its depth writes survived. The world then
// failed the depth test in glyph shapes and the sky showed through: narration
// rendered as cloud-coloured 'silver' letters no matter what colour it asked
// for. Drawn from DrawPhaseGame (after DrawRooms/DrawGameInfo) the quads join
// the frame's main sorted flush and the text draws on top, in its own colour.
// (Engineering log entry 132; the Metal capture in entry 131 shows the old
// order.) Timers in here tick once per rendered frame, exactly as before.
// T4P_DEBUG_TEXT_DRAW - one line per text line actually drawn, naming its
// SOURCE (which string table and id, which record) next to the resolved colour
// and placement.
//
// This exists because no trace could answer "which code path produced THIS line
// on screen?". Text here splits across three unrelated draw sites - the NG-extra
// legend, the gfLegend/standard-string legend, and the subtitle slots - and they
// take colour and position from different places. Without this, identifying a
// line means matching it to a record by eye, which sent one investigation
// through two wrong theories ("it is an AkyVMix02 panel", "it is an NG-extra
// string") before the string was even located.
static void NGDebugTraceTextDraw(const char *source, int32_t string_id, int32_t record_id,
                                 int32_t x, int32_t y, uint16_t flags, int32_t pixel_size,
                                 uint32_t rgb, const char *text) {
	if (!T4P_GETENV("T4P_DEBUG_TEXT_DRAW")) {
		return;
	}
	fprintf(stderr, "TEXT_DRAW: src=%-18s string_id=%-5d record=%-5d x=%-5d y=%-5d flags=%#06x size=%-4d rgb=%#08x text=\"%.56s\"\n",
	        source, string_id, record_id, x, y, (unsigned)flags, pixel_size, rgb, text ? text : "(null)");
	fflush(stderr);
}

// One print-string line drawn exactly as flip 64's legend is (placement,
// colour, classic-vs-TrueType choice) - for text TRNG builds as a type-7
// record at run time, e.g. action 52's countdown.
void NGDrawPrintStringText(const char *text, const NG_PRINT_STYLE &style) {
	if (!text || !text[0] || NGGetDrawState() == NG_DRAW_STATE_BLANK)
		return;
	int32_t x, y;
	uint16_t flags;
	NGSubtitlePlacement(NULL, &x, &y, &flags, style, text);
	uint32_t rgb_color = NGSubtitleColorRGB(NULL, style);
	// Flipeffect 81's size, as this print captured it - for every size
	// function called until the line is drawn.
	NGPrintSizeByteScope size_scope(style);
	int32_t pixel_size = NGSubtitleTrueTypePixelSize();
	if (style.size_byte != NG_PRINT_STYLE_UNSET)
		pixel_size = (int32_t)(pixel_size * NGSubtitleSizeScale(NULL));
	NGDebugTraceTextDraw("print-string-rt", -1, -1, x, y, flags, pixel_size, rgb_color, text);
	if (NGNarrationUsesClassicFont()) {
		NGDrawClassicNarration(x, y, flags, text, NULL, NGSubtitleColorCl(NULL, style), rgb_color);
	} else {
		NGSetTrueTypeStyle(false, false, true, true, 0.0F);
		if (!NGPrintTrueTypeString(x, y, rgb_color, pixel_size, text, flags)) {
			float fb_w, fb_h;
			NGSubtitleClassicFallbackScale(NG_SUBTITLE_GLYPH_SCALE, &fb_w, &fb_h);
			SetNGSubtitleFontColor(rgb_color);
			PrintNoAccentMarksScope no_marks(NGSubtitleNoAccentMarks(NULL));
			PrintStringScaled(x, y, NG_SUBTITLE_COLOR, (char *)text, flags, fb_w, fb_h);
		}
	}
}

// The subtitle / print / WINDOWS FONT slots, one frame. Lifted out of
// NGDrawGameflowText in log 962 so the screens with their own frame loop can
// draw the WTEXT lines that ask to stay over them (NGDrawWTextOverModalScreen):
// with modal_pass only WTEXT slots are looked at, and NGWTextHidden decides.
// wtext_state is NGWTextScreenState() plus the modal screen's own bit.
static void NGDrawSubtitleSlots(uint32_t wtext_state, bool modal_pass) {
	for (int32_t ng_subtitle_i = 0; ng_subtitle_i < MAX_NG_SUBTITLE_SLOTS; ng_subtitle_i++) {
		NG_SUBTITLE_SLOT &ng_subtitle_slot = ng_subtitle_slots[ng_subtitle_i];
		if (!ng_subtitle_slot.active)
			continue;

		// A WINDOWS FONT line (flipeffect 363) follows the DLL's renderer
		// (0x100be01a, log 962): hidden by a screen state its record has no
		// WTF_OVER_ flag for, it is neither drawn nor counted down nor animated
		// that frame - it waits. Otherwise its pulse / colour change takes one
		// step before it is drawn.
		const NG_WTEXT *slot_wtext = (ng_subtitle_slot.wtext_id != 0xffff) ? NGGetWText(ng_subtitle_slot.wtext_id) : NULL;
		if (modal_pass && !slot_wtext)
			continue;
		if (slot_wtext) {
			const bool hidden = NGWTextHidden(slot_wtext->flags, wtext_state);
			if (T4P_GETENV("T4P_DEBUG_WTEXT_FX")) {
				fprintf(stderr, "WTEXT_FX: gc=%u %s slot=%d wtext=%u string=%u flags=%#x state=%#x %s frames=%d\n",
				        (uint32_t)GlobalCounter, modal_pass ? "modal" : "game", ng_subtitle_i, (uint32_t)ng_subtitle_slot.wtext_id,
				        (uint32_t)ng_subtitle_slot.string_id, (uint32_t)slot_wtext->flags, wtext_state,
				        hidden ? "HIDDEN (waits)" : "drawn", ng_subtitle_slot.frames_remaining);
				fflush(stderr);
			}
			if (hidden)
				continue;
			NGWTextStepEffects(ng_subtitle_slot, slot_wtext->flags);
			if (T4P_GETENV("T4P_DEBUG_WTEXT_FX") && (slot_wtext->flags & (NG_WTF_PULSING_TEXT | NG_WTF_CHANGE_COLOR))) {
				fprintf(stderr, "WTEXT_FX:   pulse size %.1f font %d step %.0f hold %d | colour %u,%u,%u step %d,%d,%d\n",
				        ng_subtitle_slot.wtext_pulse_size, ng_subtitle_slot.wtext_pulse_font_size, ng_subtitle_slot.wtext_pulse_step,
				        ng_subtitle_slot.wtext_pulse_hold, ng_subtitle_slot.wtext_color_now[0], ng_subtitle_slot.wtext_color_now[1],
				        ng_subtitle_slot.wtext_color_now[2], ng_subtitle_slot.wtext_color_step[0], ng_subtitle_slot.wtext_color_step[1],
				        ng_subtitle_slot.wtext_color_step[2]);
				fflush(stderr);
			}
		}

		// TEMP DEBUG (invisible-subtitle repro): confirm/refute whether
		// cutseq_num/NGGetDrawState() are suppressing the whole render
		// block for an active slot.
		if (T4P_GETENV("T4P_DEBUG_SUBTITLE_GATE_TRACE")) {
			static int32_t t4p_gate_trace_frame = 0;
			t4p_gate_trace_frame++;
			if (t4p_gate_trace_frame % 10 == 0) {
				fprintf(stderr, "T4P_DEBUG_SUBTITLE_GATE_TRACE: frame=%d slot=%d cutseq_num=%d draw_state=%d frames_remaining=%d\n",
				        t4p_gate_trace_frame, ng_subtitle_i, cutseq_num, (int32_t)NGGetDrawState(), ng_subtitle_slot.frames_remaining);
				fflush(stderr);
			}
		}

		// A print of a record (flipeffect 203 and its kin) rests with TRNG's other records:
		// neither drawn nor counted behind the letterbox bars, over them with
		// CUST_TEXT_ON_FLY_SCREEN (NGTextPassRuns, log 1231). Until then these lines
		// were drawn over every fly-by, but for a persistent one, which was hidden in all of them.
		//
		// A line without an end put up in play is a readout of the HUD - a counter beside its
		// icon - and is hidden in a fly-by as the icon is; one the fly-by's own triggers put
		// up is the fly-by's caption (the Monastery's title, "( press look to wake Lara )").
		// WHEN it was issued tells the two apart. A line with an end is a message.
		//
		// A WINDOWS FONT line is not judged by this: TRNG draws it in a pass of its own,
		// and its record's WTF_OVER_ flags decide, above (log 962).
		if (!slot_wtext) {
			const bool hud_counter = ng_subtitle_slot.frames_remaining == NG_SUBTITLE_FRAMES_FOREVER &&
			                         !ng_subtitle_slot.started_during_cutscene;
			if (!NGRecordRuns(!hud_counter))
				continue;
		}

		if ((!slot_wtext || !cutseq_num) && NGGetDrawState() != NG_DRAW_STATE_BLANK) {
			char *subtitle_text;
			switch (ng_subtitle_slot.text_source) {
				// The level's string number is checked against the file's
				// range (log 989: unchecked, a number past it read beyond the
				// string table).
				case NG_SUBTITLE_SOURCE_PSX:
					subtitle_text = ng_subtitle_slot.string_id < gfNumPSXStrings
						? GetLanguageStringOrEmpty(gfNumStandardStrings + ng_subtitle_slot.string_id)
						: GetLanguageStringOrEmpty(-1);
					break;
				case NG_SUBTITLE_SOURCE_PC:
					subtitle_text = GetLanguageStringOrEmpty(gfNumStandardStrings + gfNumPSXStrings + ng_subtitle_slot.string_id);
					break;
				default:
					subtitle_text = NGGetString((int16_t)(ng_subtitle_slot.string_id | 0x8000));
					break;
			}

			// TRNG variable placeholders (#XXXX). Applied HERE, at draw
			// time, rather than when the string was queued, so a counter
			// left on screen tracks its variable instead of freezing at
			// whatever it read once.
			subtitle_text = (char *)NGSubstituteVariablePlaceholders(subtitle_text);

			// TEMP DEBUG (garbled-sign-text repro): hex-dump the resolved
			// string's raw bytes AT RENDER TIME, to see if ng_strings[]'s
			// memory has been corrupted since level load (vs. a wrong
			// index/pointer being used).
			if (T4P_GETENV("T4P_DEBUG_SUBTITLE_RENDER_BYTES")) {
				fprintf(stderr, "SUBTITLE_RENDER_BYTES: slot=%d string_id=%u print_text_id=%u source=%u ptr=%p bytes:",
				        ng_subtitle_i, ng_subtitle_slot.string_id, ng_subtitle_slot.print_text_id, ng_subtitle_slot.text_source, (void*)subtitle_text);
				if (subtitle_text) {
					for (const unsigned char *p = (const unsigned char*)subtitle_text; *p && (p - (const unsigned char*)subtitle_text) < 50; p++) {
						fprintf(stderr, " %02x", *p);
					}
				}
				fprintf(stderr, "\n");
				fflush(stderr);
			}

			// A WINDOWS FONT line (flip 363) has NO PARAM_PRINT_TEXT record: its
			// (E) is a PARAM_WTEXT id, a different table with same-looking ids.
			// Treating it as a print-text id here borrowed record (E)'s
			// blink/colour/position by accident.
			const NG_PRINT_TEXT *blink_record =
			    (ng_subtitle_slot.wtext_id == 0xffff && ng_subtitle_slot.print_text_id < MAX_NG_PRINT_TEXTS)
			        ? &current_print_texts[ng_subtitle_slot.print_text_id] : NULL;

			// FT_BLINK_CHARS: skip the draw in the hidden phase (log 1221). The
			// slot stays active and its timer keeps running, so a blinking line
			// still expires on schedule. A WINDOWS FONT line (363) never blinks:
			// TRNG draws it with a routine of its own, which has no blink test.
			const bool blink_hidden = ng_subtitle_slot.wtext_id == 0xffff &&
			                          NGTextBlinkHidden(blink_record, ng_subtitle_slot.style.blink);
			if (subtitle_text && !blink_hidden) {
				const NG_PRINT_TEXT *record = blink_record;

				int32_t x, y;
				uint16_t flags;
				NGSubtitlePlacement(record, &x, &y, &flags, ng_subtitle_slot.style, subtitle_text);

				uint32_t rgb_color = NGSubtitleColorRGB(record, ng_subtitle_slot.style);
				float font_ref = NGSubtitleFontRefFactor();
				float scale = NG_SUBTITLE_GLYPH_SCALE * NGSubtitleSizeScale(record) * font_ref;
				int32_t pixel_size = (int32_t)(NGSubtitleTrueTypePixelSize() * NGSubtitleSizeScale(record) * font_ref);

				// A WINDOWS FONT line (flip 363) overrides both with the
				// level's own authored size and colour.
				if (T4P_GETENV("T4P_DEBUG_WTEXT_TRACE")) {
					static int32_t traced = 0;
					if (traced++ < 8) {
						fprintf(stderr, "WTEXT_TRACE: string=%u wtext_id=%u -> font=%s\n",
						        ng_subtitle_slot.string_id, ng_subtitle_slot.wtext_id,
						        NGSubtitleWindowsFont(ng_subtitle_slot) ? "resolved" : "NULL");
						fflush(stderr);
					}
				}
				int32_t wtext_shadow_off = 0;
				uint32_t wtext_shadow_rgb = 0;
				bool wtext_line = false;
				bool wtext_bold = false;
				bool wtext_italic = false;
				// The record's own face name and flags, for the GDI font-mapper
				// model in NGSetTrueTypeWindowsFontFace. A name need not resolve
				// (an Office face the machine lacks) - which is exactly the case
				// FORCE_FIXED_PITCH acts on. (Until log 1219 the port misread
				// MatM's font 2 as the menu word "Load"; it names Maiandra GD.)
				const char *wtext_face_name = NULL;
				uint16_t wtext_wff_flags = 0;
				// WFF_ROTATE_90 / _INV_90 (log 1218): +1 / -1, 0 upright.
				int32_t wtext_turn = 0;
				if (const NG_WINDOWS_FONT *wfont = NGSubtitleWindowsFont(ng_subtitle_slot)) {
					wtext_line = true;
					wtext_turn = NGWindowsFontQuarterTurn(wfont->windows_font_flags);
					wtext_bold = NGWindowsFontBold(wfont->windows_font_flags);
					wtext_italic = (wfont->windows_font_flags & NG_WFF_ITALIC) != 0;
					wtext_wff_flags = wfont->windows_font_flags;
					wtext_face_name = (wfont->window_font_name != 0xffff)
					                      ? NGGetString((int16_t)wfont->window_font_name) : NULL;
					const NG_WTEXT *wt = NGGetWText(ng_subtitle_slot.wtext_id);
					// WTF_PULSING_TEXT: the DLL draws with the size it wrote
					// into the font this frame (NGWTextStepEffects).
					int32_t wsize = (wt && (wt->flags & NG_WTF_PULSING_TEXT) && ng_subtitle_slot.wtext_pulse_font_size > 0)
					                    ? NGWindowsFontPixelSizeOf(ng_subtitle_slot.wtext_pulse_font_size)
					                    : NGWindowsFontPixelSize(wfont);

					// WTF_FLYING_TEXT: the DLL grows the font size from 2.0 by
					// x1.15 per frame up to the authored size (init 0x1009979e,
					// growth 0x100be4cb). Animated here as a factor on the
					// resolution-scaled pixel size.
					if (wt && !ng_subtitle_slot.wtext_fly_done && wfont->size_font > 0) {
						float target = (float)wfont->size_font;
						if (ng_subtitle_slot.wtext_fly_size < 2.0F) {
							ng_subtitle_slot.wtext_fly_size = 2.0F;
						}
						float grow = ng_subtitle_slot.wtext_fly_size / target;
						wsize = (int32_t)((float)wsize * grow);
						if (wsize < 2) wsize = 2;
						ng_subtitle_slot.wtext_fly_size *= 1.15F;
						if (ng_subtitle_slot.wtext_fly_size >= target) {
							ng_subtitle_slot.wtext_fly_done = true;
						}
					}

					// Another script (log 1324): the text as its font reads it.
					static std::string shown;
					shown = NGWindowsFontRecordText(wfont, subtitle_text);
					subtitle_text = (char *)shown.c_str();

					scale = NG_SUBTITLE_GLYPH_SCALE * ((float)wsize / (float)NGSubtitleTrueTypePixelSize());
					pixel_size = wsize;
					rgb_color = wfont->text_rgb;
					// WTF_CHANGE_COLOR: the colour it has walked to.
					if (wt && (wt->flags & NG_WTF_CHANGE_COLOR)) {
						rgb_color = ((uint32_t)ng_subtitle_slot.wtext_color_now[0] << 16) |
						            ((uint32_t)ng_subtitle_slot.wtext_color_now[1] << 8) |
						            (uint32_t)ng_subtitle_slot.wtext_color_now[2];
					}

					// The PARAM_WTEXT rect, in thousandths of the screen (DLL
					// 0x100221f1 scales each side by dimension/1000).
					// H-alignment comes from the font's WFF_ flags; vertical
					// anchoring is the rect TOP, except a FLYING/PULSING
					// single-line text which centres vertically (the DLL adds
					// DT_SINGLELINE|DT_VCENTER exactly then, 0x10023e78). That
					// split is why MatM's "Movement" rests mid-screen while "At
					// The Monastery" hangs from its rect top.
					if (wt && wt->left != 0xffff) {
						int32_t screen_w = phd_winxmax - phd_winxmin;
						int32_t screen_h = phd_winymax - phd_winymin;
						int32_t rect_l = phd_winxmin + (int32_t)wt->left * screen_w / 1000;
						int32_t rect_t = phd_winymin + (int32_t)wt->top * screen_h / 1000;
						int32_t rect_r = phd_winxmin + (int32_t)wt->right * screen_w / 1000;
						int32_t rect_b = phd_winymin + (int32_t)wt->bottom * screen_h / 1000;

						if (wtext_turn != 0) {
							// A turned font: StampaTestoWindows (0x10023d0f) takes
							// TextOut, not DrawText, at the rect's top-left corner -
							// no alignment, no vertical centring, no wrap.
							x = rect_l;
							flags = 0;
						} else if (wfont->windows_font_flags & NG_WFF_CENTER_ALIGN) {
							x = (rect_l + rect_r) / 2;
							flags = FF_CENTER;
						} else if (wfont->windows_font_flags & NG_WFF_RIGHT_ALIGN) {
							x = rect_r;
							flags = FF_RJUSTIFY;
						} else {
							x = rect_l;
							flags = 0;
						}

						bool vcenter = (wt->flags & (NG_WTF_FLYING_TEXT | NG_WTF_PULSING_TEXT))
						            && strchr(subtitle_text, '\n') == NULL && wtext_turn == 0;
						y = vcenter ? (rect_t + rect_b) / 2 - pixel_size / 2 : rect_t;

						// WORD WRAP, gated exactly as the DLL gates DT_WORDBREAK.
						// The draw is handed the record's WTF_ flags as its mode
						// argument (0x100be588 -> 0x100d2be0 -> 0x10023e78), and
						// a FLYING or PULSING text (flags & 3) has DT_WORDBREAK
						// CLEARED there - only its own '\n's break it. Anything
						// else wraps to the rect's width.
						//
						// This never mattered while our text was too narrow; the
						// GDI width stretch (log 547) makes an over-wide line
						// reachable, which is what asked for this.
						if (!(wt->flags & (NG_WTF_FLYING_TEXT | NG_WTF_PULSING_TEXT)) && wtext_turn == 0) {
							static char wrapped[8192];
							// Measure with the face and style the draw will use.
							NGSetTrueTypeStyle(wtext_bold, wtext_italic, false, false, 0.0F);
							NGSetTrueTypeWindowsFontFace(wtext_face_name, wtext_wff_flags);
							NGWrapTextToWidth(subtitle_text, rect_r - rect_l, pixel_size,
							                  wrapped, sizeof(wrapped));
							subtitle_text = wrapped;
						}
						// T4P_DEBUG_WTEXT_RECT=1 (log 972): the wrapped block's
						// height against its rect, once per line - the original
						// CLIPS at the rect (no DT_NOCLIP in its 0xa50), the port
						// does not; this says whether an installed line reaches
						// the rect's bottom at all.
						if (T4P_GETENV("T4P_DEBUG_WTEXT_RECT")) {
							static uint32_t reported[64];
							static int32_t reported_count = 0;
							const uint32_t key = ((uint32_t)ng_subtitle_slot.string_id << 16) | ng_subtitle_slot.wtext_id;
							bool seen = false;
							for (int32_t k = 0; k < reported_count; k++) {
								seen = seen || reported[k] == key;
							}
							if (!seen && reported_count < 64) {
								reported[reported_count++] = key;
								NGSetTrueTypeWindowsFontFace(wtext_face_name, wtext_wff_flags);
								const float advance = NGTrueTypeLineAdvance(pixel_size);
								int32_t lines = 1;
								for (const char *c = subtitle_text; *c; c++) {
									lines += (*c == '\n');
								}
								const int32_t height = (int32_t)(lines * advance + 0.5F);
								fprintf(stderr, "WTEXT_RECT: string %u wtext %u: %d line(s) x %.1f = %d px from y %d; rect %d..%d (%d px)%s\n",
								        (uint32_t)ng_subtitle_slot.string_id, (uint32_t)ng_subtitle_slot.wtext_id, lines, advance,
								        height, y, rect_t, rect_b, rect_b - rect_t,
								        y + height > rect_b ? " - OVER THE RECT'S BOTTOM" : "");
								fflush(stderr);
							}
						}
					}

					// WFF_SHADOW: a pre-pass offset by size/6 (min 4) px in X
					// and half that in Y, in the font's own shadow ColorRGB
					// (DLL 0x10023e00).
					if (wfont->windows_font_flags & NG_WFF_SHADOW) {
						// The DLL uses size/6 right and half that down; with
						// our faux-bold shadow that reads heavier than the
						// reference, so shave it (side by side, log
						// 136).
						wtext_shadow_off = pixel_size / 9;
						if (wtext_shadow_off < 3) wtext_shadow_off = 3;
						wtext_shadow_rgb = wfont->shadow_rgb;
					}
				}

				if (T4P_GETENV("T4P_DEBUG_SUBTITLE_GATE_TRACE")) {
					static bool fired = false;
					if (!fired) {
						fired = true;
						fprintf(stderr, "T4P_DEBUG_SUBTITLE_RENDER_TRACE: text=\"%s\" x=%d y=%d flags=%#x scale=%f pixel_size=%d color_rgb=%#x phd_winxmax=%d phd_winymax=%d | classic_font_height=%d custom_glyph_scale_h=%d\n",
						        subtitle_text, x, y, flags, scale, pixel_size, rgb_color, phd_winxmax, phd_winymax,
						        font_height, custom_glyph_scale_height);
						fflush(stderr);
					}
				}

				NGDebugTraceTextDraw(wtext_line ? "subtitle-wtext" : "subtitle-slot",
				                     (int32_t)ng_subtitle_slot.string_id,
				                     (int32_t)ng_subtitle_slot.print_text_id,
				                     x, y, flags, pixel_size, rgb_color, subtitle_text);

				// A WINDOWS FONT line (PARAM_WTEXT) is genuinely GDI text in the
				// original and keeps the TrueType renderer regardless; only
				// narration/subtitles have a classic counterpart to go back to.
				// FT_SIZE_MICRO_CHAR is a WIDTH-only change ("squared"), so it
				// cannot ride on NGSubtitleSizeScale, which is a size knob. It
				// is armed here for the TrueType path and applied per axis by
				// NGSubtitleClassicScale on the classic one.
				// Not for a WINDOWS FONT line: its size is the WindowsFont record's
				// alone (the DLL's draw 0x100d2be0 -> 0x100233ea / 0x10023d0f reads
				// no TextFormat). Armed for one, the factor - a ONE-SHOT, taken by
				// the next TrueType draw - went to the WFF_SHADOW pre-pass only:
				// Goddess of Time (TextFormat FT 0x0102) drew every shadowed line
				// over a 1.5x wide black copy of itself (log 962).
				if (!wtext_line && !T4P_GETENV("T4P_DEBUG_NO_FT_MICRO")) {
					uint16_t micro_ft = NGRecordHasFontType(record) ? record->font_type_ft
					                    : (ng_text_format_flags_ft != NG_TEXT_FORMAT_IGNORE) ? ng_text_format_flags_ft : 0;
					if (micro_ft & FT_SIZE_MICRO_CHAR) {
						NGSetTrueTypeWidthFactor(NGMicroCharWidthFactor());
					}
				}

				// Covers both classic draws below: the narration proper and
				// the fallback of a line the TrueType renderer refused.
				PrintNoAccentMarksScope no_marks(NGSubtitleNoAccentMarks(record));

				if (!wtext_line && NGNarrationUsesClassicFont()) {
					NGDrawClassicNarration(x, y, flags, subtitle_text, record,
					                       NGSubtitleColorCl(record, ng_subtitle_slot.style), rgb_color);
				} else {
				if (wtext_shadow_off) {
					// The z bias sorts the drop shadow BEHIND the main pass -
					// without it both share one depth and the painter's qsort
					// ordered them by luck (the gold shadow rendered on top of
					// the red "Movement").
					NGSetTrueTypeStyle(wtext_bold, wtext_italic, false, false, 8.0F);
					NGSetTrueTypeWindowsFontFace(wtext_face_name, wtext_wff_flags);
					// TRNG's shadow TextOut moves right and down on the SCREEN,
					// turned text or not: the pass turns about its own point.
					NGSetTrueTypeQuarterTurn(wtext_turn);
					NGPrintTrueTypeString(x + wtext_shadow_off, y + wtext_shadow_off / 2,
					                      wtext_shadow_rgb, pixel_size, subtitle_text, flags);
				}
				NGDrawSubtitleOutline(x, y, pixel_size, subtitle_text, flags);
				if (wtext_line) {
					// GDI text is flat-colour; bold/italic come from the font.
					NGSetTrueTypeStyle(wtext_bold, wtext_italic, false, false, 0.0F);
					NGSetTrueTypeWindowsFontFace(wtext_face_name, wtext_wff_flags);
					NGSetTrueTypeQuarterTurn(wtext_turn);
				} else {
					// Narration/subtitles: the original renders these with the
					// level's bitmap font page - baked outline plus the
					// FontShades vertical gradient. Reproduce both.
					NGSetTrueTypeStyle(false, false, true, true, 0.0F);
				}
				if (!NGPrintTrueTypeString(x, y, rgb_color, pixel_size, subtitle_text, flags)) {
					// `scale` carries the per-print size modifiers AND
					// NGSubtitleFontRefFactor - the classic path wants the
					// modifiers without that factor. A WINDOWS FONT line took
					// its scale from the record's own size instead and never
					// had the factor applied, so it must not be divided out.
					float fb_w, fb_h;
					NGSubtitleClassicFallbackScale(wtext_line ? scale : scale / font_ref, &fb_w, &fb_h);
					SetNGSubtitleFontColor(rgb_color);
					PrintStringScaled(x, y, NG_SUBTITLE_COLOR, subtitle_text, flags, fb_w, fb_h);
				}
				}
			}
		}

		// The DLL freezes the countdown while a FLYING text is still growing
		// (it re-increments the timer each such frame, 0x100be52d).
		if (ng_subtitle_slot.frames_remaining > 0 && ng_subtitle_slot.wtext_fly_done) {
			ng_subtitle_slot.frames_remaining--;
			if (ng_subtitle_slot.frames_remaining == 0) {
				ng_subtitle_slot.active = false;
			}
		}
	}
}

void NGDrawWTextOverModalScreen(NG_WTEXT_MODAL_SCREEN screen) {
	uint32_t state = NGWTextScreenState();
	if (screen == NG_WTEXT_SCREEN_IMAGE)
		state |= NG_WTEXT_STATE_IMAGE;
	else
		state |= NG_WTEXT_STATE_GREY_SCREEN;   // inventory, pause, Load / Save, diary (log 1009)
	NGDrawSubtitleSlots(state, true);
}

void NGDrawGameflowText() {
	// An open diary is a full-screen modal page; nothing printed by the level
	// shows over it (Easter Gardens' egg counters sat on top of its tablet).
	// TRNG's diary (0x100245d0) raises the grey-screen state and draws through
	// S_OutputPolyList, so a WINDOWS FONT line with WTF_OVER_INVENTORY stays on
	// it and every other one waits (log 1009).
	if (NGDiaryIsOpen()) {
		NGDrawWTextOverModalScreen(NG_WTEXT_SCREEN_DIARY);
		return;
	}

	if (T4P_GETENV("T4P_DEBUG_PRINT_STEPS")) {
		fprintf(stderr, "PRINTDRAW: gc=%u runs=%d\n", (uint32_t)GlobalCounter, (int32_t)NGTextPassRuns());
		fflush(stderr);
	}

	// flip 64's NG-extra narration - fully independent from the standard
	// gfLegend block below (see gameflow.h's comment on
	// ng_extra_legend_string_id/_time for why).
	if (ng_extra_legend_time != 0 && NGTextPassRuns()) {
		if (NGGetDrawState() != NG_DRAW_STATE_BLANK) {
			char *legend_text = NGGetString((int16_t)(ng_extra_legend_string_id | 0x8000));
			// Same draw-time variable substitution as the subtitle slots below - behind the
			// string's own place, whose "#0500" would read as a variable.
			legend_text = (char *)NGSubstituteVariablePlaceholders(NGTextAfterFormatter(legend_text, ng_extra_legend_style));
			if (legend_text && !NGTextBlinkHidden(NULL, ng_extra_legend_style.blink)) {
				int32_t x, y;
				uint16_t flags;
				NGSubtitlePlacement(NULL, &x, &y, &flags, ng_extra_legend_style, legend_text);

				uint32_t rgb_color = NGSubtitleColorRGB(NULL, ng_extra_legend_style);
				// Flipeffect 81's size, as this print captured it - for every size
				// function called until the line is drawn.
				NGPrintSizeByteScope size_scope(ng_extra_legend_style);
				int32_t pixel_size = NGSubtitleTrueTypePixelSize();
				if (ng_extra_legend_style.size_byte != NG_PRINT_STYLE_UNSET)
					pixel_size = (int32_t)(pixel_size * NGSubtitleSizeScale(NULL));

				NGDebugTraceTextDraw("ng-extra-legend", (int32_t)ng_extra_legend_string_id, -1,
				                     x, y, flags, pixel_size, rgb_color, legend_text);
				if (NGNarrationUsesClassicFont()) {
					NGDrawClassicNarration(x, y, flags, legend_text, NULL,
					                       NGSubtitleColorCl(NULL, ng_extra_legend_style), rgb_color);
				} else {
					NGDrawSubtitleOutline(x, y, pixel_size, legend_text, flags);
					NGSetTrueTypeStyle(false, false, true, true, 0.0F);
					if (!NGPrintTrueTypeString(x, y, rgb_color, pixel_size, legend_text, flags)) {
						float fb_w, fb_h;
						NGSubtitleClassicFallbackScale(NG_SUBTITLE_GLYPH_SCALE, &fb_w, &fb_h);
						SetNGSubtitleFontColor(rgb_color);
						PrintNoAccentMarksScope no_marks(NGSubtitleNoAccentMarks(NULL));
						PrintStringScaled(x, y, NG_SUBTITLE_COLOR, legend_text, flags, fb_w, fb_h);
					}
				}
			}
		}
		if (ng_extra_legend_time > 0) {
			ng_extra_legend_time--;
		}
	}

	// Strings a newer flipeffect 64 / 65 pushed out of the two slots: still
	// on screen in TRNG, each with what it captured (log 812).
	if (NGTextPassRuns())
		NGDrawDisplacedPrintStrings();

	// The names of the damage-room and cold-water bars: with the HUD's records, so a
	// fly-by that takes the controls hides a name as it hides its bar.
	if (NGRecordRuns(false))
		NGDrawRoomBarNames();

	// CMD_LEGEND's level-name caption / flip 65's standard-string legend /
	// this level's own FURR-plugin legend_string/legend_time commands -
	// these three legitimately share this one slot with each other.
	// CUST_TEXT_ON_FLY_SCREEN lets flipeffect 65's legend over the cinema bars; CMD_LEGEND's caption
	// keeps the exe's gate in TRNG (patch 0x13 at 0x451F0F, 1.3.0.7 0x100d3e5b) and waits for the
	// bars to go - its time does not run meanwhile (log 1060).
	const bool legend_runs = ng_legend_from_print_flipeffect ? NGTextPassRuns()
	                                                         : !cutseq_num && !DestFadeScreenHeight && !FadeScreenHeight;
	if (gfLegendTime != 0 && legend_runs) {
		if (NGGetDrawState() != NG_DRAW_STATE_BLANK) {
			char *legend_text = GetCustomStringForTextID(gfLegend);
			// A CMD_LEGEND caption is the exe's own and never blinks; flipeffect
			// 65's print blinks by the bit it copied when it was made.
			if (legend_text && !NGTextBlinkHidden(NULL, ng_legend_from_print_flipeffect && ng_legend_style.blink)) {
				if (ng_legend_from_print_flipeffect) {
					// Flipeffect 65 is a PRINT STRING flipeffect, so the
					// level's `TextFormat= Color, FormatFlags` applies:
					// the manual scopes that command to "text printed
					// using the print text flip-effect", Color being "the
					// default color for the print string flip-effect" and
					// FormatFlags "the default position of text".
					//
					// This used to be the same hard-coded bottom-centre,
					// colour-index-2, unscaled PrintString that CMD_LEGEND
					// uses, which is why Movement At The Monastery's Yeshe
					// dialogue came out grey, oversized and at the bottom
					// where the original has it gold at the top: the level
					// asks for CL_GOLD + FT_TOP_CENTER and nothing read it.
					// Rendering it exactly as flip 64's block above does
					// picks up colour, placement AND the subtitle glyph
					// scale, which is what fixes the size too.
					int32_t x, y;
					uint16_t flags;
					NGSubtitlePlacement(NULL, &x, &y, &flags, ng_legend_style, legend_text);

					uint32_t rgb_color = NGSubtitleColorRGB(NULL, ng_legend_style);
					// Flipeffect 81's size, as this print captured it - for every size
					// function called until the line is drawn.
					NGPrintSizeByteScope size_scope(ng_legend_style);
					int32_t pixel_size = NGSubtitleTrueTypePixelSize();
					if (ng_legend_style.size_byte != NG_PRINT_STYLE_UNSET)
						pixel_size = (int32_t)(pixel_size * NGSubtitleSizeScale(NULL));

					NGDebugTraceTextDraw("gflegend-print65", (int32_t)gfLegend, -1,
					                     x, y, flags, pixel_size, rgb_color, legend_text);
					if (NGNarrationUsesClassicFont()) {
						NGDrawClassicNarration(x, y, flags, legend_text, NULL,
						                       NGSubtitleColorCl(NULL, ng_legend_style), rgb_color);
					} else {
						NGDrawSubtitleOutline(x, y, pixel_size, legend_text, flags);
						NGSetTrueTypeStyle(false, false, true, true, 0.0F);
						if (!NGPrintTrueTypeString(x, y, rgb_color, pixel_size, legend_text, flags)) {
							float fb_w, fb_h;
							NGSubtitleClassicFallbackScale(NG_SUBTITLE_GLYPH_SCALE, &fb_w, &fb_h);
							SetNGSubtitleFontColor(rgb_color);
							PrintNoAccentMarksScope no_marks(NGSubtitleNoAccentMarks(NULL));
							PrintStringScaled(x, y, NG_SUBTITLE_COLOR, legend_text, flags, fb_w, fb_h);
						}
					}
				} else {
					// CMD_LEGEND's level-name caption and the FURR plugin's
					// legend: stock bottom-centre look, untouched.
					NGDebugTraceTextDraw("gflegend-stock", (int32_t)gfLegend, -1,
					                     phd_winwidth >> 1, phd_winymax - font_height, FF_CENTER, 0, 0, legend_text);
					// AoD Redux / Himalayan Mysteries (0x451F58 stub, log 785): under
					// cinema bars the caption stands above the lower bar.
					int32_t legend_y = phd_winymax - font_height;

					if (NGFlepExePatches()->legend_above_bars && DestFadeScreenHeight)
						legend_y -= phd_winymax * FadeScreenHeight / 256;

					PrintString(phd_winwidth >> 1, legend_y, 2, legend_text, FF_CENTER);
				}
			}
		}
		if (gfLegendTime > 0) {
			gfLegendTime--;
		}
	}

	// TEMP DEBUG (color-bug repro): dump EVERY slot's state once at a
	// target GlobalCounter, to rule out two slots (one correctly
	// colored, one accidentally not) rendering on top of each other at
	// the same position.
	if (const char* dbg_gc = T4P_GETENV("T4P_DEBUG_DUMP_ALL_SLOTS_AT_GC")) {
		static bool fired = false;
		if (!fired && (uint32_t)GlobalCounter >= (uint32_t)atoi(dbg_gc)) {
			fired = true;
			fprintf(stderr, "ALL_SLOTS: GlobalCounter=%u ng_extra_legend_time=%d ng_extra_legend_string_id=%u gfLegendTime=%d gfLegend=%u\n",
			        (uint32_t)GlobalCounter, ng_extra_legend_time, ng_extra_legend_string_id, gfLegendTime, gfLegend);
			for (int32_t i = 0; i < MAX_NG_SUBTITLE_SLOTS; i++) {
				NG_SUBTITLE_SLOT &s = ng_subtitle_slots[i];
				fprintf(stderr, "  slot[%d]: active=%d string_id=%u print_text_id=%u frames_remaining=%d text_source=%u\n",
				        i, s.active, s.string_id, s.print_text_id, s.frames_remaining, s.text_source);
			}
			fflush(stderr);
		}
	}

	NGDrawSubtitleSlots(NGWTextScreenState(), false);
}

void DoLevel(uint8_t Name, uint8_t Audio) {
	int32_t gamestatus;

	gamestatus = 0;
	SetFade(255, 0);

	if (gfGameMode != GF_GAME_MODE_SAVEGAME) {
		savegame.Level.Timer = 0;
		savegame.Level.Distance = 0;
		savegame.Level.AmmoUsed = 0;
		savegame.Level.AmmoHits = 0;
		// FLEP "Global [Kills] Statistics entry" (0x451D25, log 741): the kill
		// counter runs through the whole game.
		if (!NGFlepExePatches()->stats_kills_global)
			savegame.Level.Kills = 0;
		savegame.Level.Secrets = 0;
		savegame.Level.HealthUsed = 0;
	}

	S_LoadLevelFile(Name);
	NGSwampRoomsAreNotWater(); // TRNG patch 0x94
	// Plugin_ParticleSystem: a new Lua state and the level's scripts, once the
	// items exist and before a savegame restores particles (log 790).
	NGParticleSystemLevelStart();
	SetDistanceFogColor(gfDistanceFog.r, gfDistanceFog.g, gfDistanceFog.b);

	// Level fog/view defaults must be set BEFORE the savegame restore so
	// that fog changed in-game (e.g. TRNG toxic-gas floods) survives a
	// reload instead of being clobbered back to the level defaults.
	{
		MOD_LEVEL_ENVIRONMENT_INFO *default_environment_info = get_game_mod_level_environment_info(gfCurrentLevel);
		LevelFogStart = (float)default_environment_info->fog_start_range;
		LevelFogEnd = (float)default_environment_info->fog_end_range;
		ClipRange = (float)default_environment_info->far_view;
	}

	InitialiseFXArray(true);
	InitialiseLOTarray(true);
	ClearFXFogBulbs();
	InitSpotCamSequences();
	// Defensive: start each level with no active flyby. The title screen runs its
	// own flyby and sets bUseSpotCam; it normally self-cancels, but clearing it
	// here guarantees a level never inherits an active flyby. (The actual
	// end-of-level-cutscene bug was a stale LastSequence carried from the title -
	// see InitSpotCamSequences, which now resets it.)
	bUseSpotCam = 0;
	InitialisePickUpDisplay();
	//empty func call here
	SOUND_Stop();
	bDisableLaraControl = 0;

	// Asked before the restore (TRNG's TestAsSavegame): a demo at a level's start is for a new visit.
	const bool level_known = gfGameMode == GF_GAME_MODE_SAVEGAME || !gfInitialiseGame && sgHubHoldsLevel(gfCurrentLevel);

	if (gfGameMode == GF_GAME_MODE_SAVEGAME) {
		sgRestoreGame();

		// T4P_DEBUG_REMOVE_ITEM="<item>[,<item>...]" - heal a savegame: KillItem()
		// the listed items right after the restore, before their first control
		// tick, so a T4P_DEBUG_SAVE_AFTER into a spare slot writes them as
		// cleared bodies. Written for log 619: a build with the stock
		// GetCollidedObjects draw_routine test left Coyote Creek 2's TNT
		// GRENADE (item 199) lying ARMED in a savegame; once the test was
		// removed the leftover detonated on load, 736 units from Lara.
		if (const char* dbg_remove = T4P_GETENV("T4P_DEBUG_REMOVE_ITEM")) {
			for (const char* p2 = dbg_remove; p2 && *p2; p2 = strchr(p2, ',') ? strchr(p2, ',') + 1 : nullptr) {
				int32_t ri = atoi(p2);
				if (ri >= 0 && ri < level_items && !(items[ri].flags & IFL_CLEARBODY)) {
					fprintf(stderr, "T4P_DEBUG_REMOVE_ITEM: item %d (obj %d) status=%d active=%d flags=%#x -> KillItem\n",
					        ri, items[ri].object_number, items[ri].status, items[ri].active, (uint32_t)(uint16_t)items[ri].flags);
					fflush(stderr);
					KillItem((int16_t)ri);
				}
			}
		}

		gfRequiredStartPos = 0;
		gfInitialiseGame = 0;
		SetVolumetricFogColor(savegame.fog_colour.r, savegame.fog_colour.g, savegame.fog_colour.b);

		// With the new audio system the background loop normally comes back
		// via the NG savegame chunk (restored in sgRestoreGame). Savegames
		// without usable channel state — imports from the original exe, or
		// saves written while audio was broken — would stay silent forever,
		// so fall back to the classic behaviour: restart the atmosphere
		// track carried in the legacy savegame field.
		// TEMP DEBUG (savegame-load silent-audio repro)
		if (T4P_GETENV("T4P_DEBUG_AUDIO_TRACE")) {
			fprintf(stderr, "AUDIO_LOAD_FALLBACK: new_audio=%d old_cd_trigger=%d channel0_active=%d CurrentAtmosphere=%d sound_active=%d\n",
			        (int32_t)IsUsingNewAudioSystem(), (int32_t)IsUsingOldCDTriggerMode(),
			        (int32_t)S_CDGetChannelIsActive(0), CurrentAtmosphere, (int32_t)sound_active);
			fflush(stderr);
		}

		if (IsUsingNewAudioSystem() && !IsUsingOldCDTriggerMode() &&
		    !S_CDGetChannelIsActive(0) && CurrentAtmosphere != 255) {
			S_CDPlayExt(CurrentAtmosphere, 0, true, false);
		}
	} else {
		T4PlusLevelReset();

		if (gfInitialiseGame) {
			GameTimer = 0;
			gfRequiredStartPos = 0;
			gfInitialiseGame = 0;
			CutSceneTriggered = 0;
			FmvSceneTriggered = 0;

			// T4Plus
			T4PlusEnterLevel(gfCurrentLevel, true);
		} else {
			sgRestoreLevel();
			TrepHealthPutBack();
		}

		if (gfLevelFlags & GF_REMOVEAMULET) {
			lara.questitems &= ~1;
		}

		savegame.Level.Timer = 0;
		CurrentAtmosphere = Audio;
	}

	if (CurrentAtmosphere != -1 && (gfGameMode == GF_GAME_MODE_LEVEL || IsUsingOldCDTriggerMode())) {
		S_CDPlay(CurrentAtmosphere, 1);
	}
	IsAtmospherePlaying = true;
	// Plugin_BASS's CB_INIT_LEVEL (log 1121): the channels a savegame or a hub's level block left playing start
	// again where they were.
	NGPluginBassInitLevel();
	// Plugin_DesertEagle's CB_INIT_LEVEL (log 1128): at a level's start which holster it shows; a savegame keeps its own.
	NGDesertEagleInitLevel();
	// Plugin_AODfanChocolateFanTR1's CB_INIT_LEVEL (log 1265): its save crystals, and whether F5 is barred.
	NGTR1CrystalsInitLevel();
	// Plugin_AkyVMix01's (log 1305): where this level's statistics begin.
	NGAkyVMix01StatisticsInitLevel(gfGameMode == GF_GAME_MODE_SAVEGAME);
	ScreenFadedOut = 0;
	ScreenFading = 0;
	ScreenFadeBack = 0;
	dScreenFade = 255;
	ScreenFade = 255;

	// TEMP DEBUG (sleigh/teleporter repro)
	if (T4P_GETENV("T4P_DEBUG_CUTNUM")) {
		fprintf(stderr, "DoLevel cutscene check: gfCurrentLevel=%d gfCutNumber=%d CutSceneTriggered=%#x "
		        "gameMode=%d willPlayCutscene=%d gfRequiredStartPos=%d\n",
		        gfCurrentLevel, gfCutNumber, (uint32_t)CutSceneTriggered, gfGameMode,
		        !(!gfCutNumber || CheckCutPlayed(gfCutNumber)), gfRequiredStartPos);
		fflush(stderr);
	}

	if (!gfCutNumber || CheckCutPlayed(gfCutNumber)) {
		cutseq_num = 0;
		gfCutNumber = 0;
		SetScreenFadeIn(16);
	} else {
		cutseq_num = gfCutNumber;
		gfCutNumber = 0;
		ScreenFadedOut = 1;
	}

	// TEMP DEBUG (inventory scale repro): dump object mesh bounding boxes.
	if (const char* dbg_bounds = T4P_GETENV("T4P_DEBUG_OBJ_BOUNDS")) {
		char spec[256];
		strncpy(spec, dbg_bounds, sizeof(spec) - 1);
		spec[sizeof(spec) - 1] = 0;
		for (char* tok = strtok(spec, ","); tok; tok = strtok(NULL, ",")) {
			int32_t obj_num = atoi(tok);
			if (obj_num >= 0 && obj_num < NUMBER_OBJECTS) {
				int16_t* frm = anims[objects[obj_num].anim_index].frame_ptr;
				fprintf(stderr, "OBJBOUNDS %d: x=[%d,%d] y=[%d,%d] z=[%d,%d]\n",
				        obj_num, frm[0], frm[1], frm[2], frm[3], frm[4], frm[5]);
				fflush(stderr);
			}
		}
	}

	// TEMP DEBUG (waterfall/smoke repro): dump every waterfall-related item
	// (the flowing-cascade mesh WATERFALL1-3 and the separate mist-particle
	// emitter WATERFALLMIST) with its status/trigger_flags, to check whether
	// the cascade mesh is stuck ITEM_INVISIBLE while the mist still fires.
	if (T4P_GETENV("T4P_DEBUG_DUMP_WATERFALLS")) {
		for (int32_t dbg_i = 0; dbg_i < level_items; dbg_i++) {
			ITEM_INFO* dbg_it = &items[dbg_i];
			if (dbg_it->object_number == WATERFALLMIST
			|| (dbg_it->object_number >= WATERFALL1 && dbg_it->object_number <= WATERFALL3)
			|| (dbg_it->object_number >= SMOKE_EMITTER_WHITE && dbg_it->object_number <= STEAM_EMITTER)) {
				fprintf(stderr, "WATERFALL_ITEM %3d: obj=%4d room=%3d pos=(%d,%d,%d) status=%d trigger_flags=%d active=%d flags=%04x\n",
				        dbg_i, dbg_it->object_number, dbg_it->room_number,
				        dbg_it->pos.x_pos, dbg_it->pos.y_pos, dbg_it->pos.z_pos,
				        dbg_it->status, dbg_it->trigger_flags, dbg_it->active, dbg_it->flags);
			}
		}
		fflush(stderr);
	}

	// TEMP DEBUG (teleporter repro): dump the level's item table.
	if (T4P_GETENV("T4P_DEBUG_DUMP_ITEMS")) {
		for (int32_t dbg_i = 0; dbg_i < level_items; dbg_i++) {
			ITEM_INFO* dbg_it = &items[dbg_i];
			fprintf(stderr, "ITEM %3d: obj=%4d room=%3d pos=(%d,%d,%d) flags=%04x active=%d status=%d ocb=%d timer=%d hp=%d\n",
			        dbg_i, dbg_it->object_number, dbg_it->room_number,
			        dbg_it->pos.x_pos, dbg_it->pos.y_pos, dbg_it->pos.z_pos,
			        dbg_it->flags, dbg_it->active, dbg_it->status, dbg_it->trigger_flags, dbg_it->timer, dbg_it->hit_points);
		}
		fprintf(stderr, "ACTIVE LIST:");
		for (int16_t dbg_n = next_item_active; dbg_n != NO_ITEM; dbg_n = items[dbg_n].next_active) {
			fprintf(stderr, " %d", dbg_n);
		}
		fprintf(stderr, "\n");
		fflush(stderr);
	}

	// TEMP DEBUG (bench repro): repoint gallery floor texinfos at page N.
	if (const char* dbg_patch = T4P_GETENV("T4P_DEBUG_PATCH_TEXINFO")) {
		int32_t patch_page = atoi(dbg_patch);
		for (int32_t dbg_t = 11380; dbg_t <= 11396; dbg_t++) {
			textinfo[dbg_t].tpage = (int16_t)patch_page;
		}
		fprintf(stderr, "T4P_DEBUG_PATCH_TEXINFO: floor texinfos -> page %d\n", patch_page);
		fflush(stderr);
	}

	// TEMP DEBUG (bench repro): hide a room static: "room,mesh_index" (-1 = all).
	if (const char* dbg_hide = T4P_GETENV("T4P_DEBUG_HIDE_STATIC")) {
		int32_t hide_room, hide_mesh;
		if (sscanf(dbg_hide, "%d,%d", &hide_room, &hide_mesh) == 2 && hide_room < number_rooms) {
			if (hide_mesh < 0) {
				for (int32_t dbg_m = 0; dbg_m < room[hide_room].num_meshes; dbg_m++)
					room[hide_room].mesh[dbg_m].Flags &= ~1;
				fprintf(stderr, "T4P_DEBUG_HIDE_STATIC: room %d ALL %d meshes hidden\n", hide_room, room[hide_room].num_meshes);
			} else if (hide_mesh < room[hide_room].num_meshes) {
				room[hide_room].mesh[hide_mesh].Flags &= ~1;
				fprintf(stderr, "T4P_DEBUG_HIDE_STATIC: room %d mesh %d hidden\n", hide_room, hide_mesh);
			}
			fflush(stderr);
		}
	}

	InitialiseCamera();
	bUseSpotCam = 0;
	if (ng_script_is_trng) {
		NGCutsceneLevelStart(level_known, gfGameMode == GF_GAME_MODE_SAVEGAME);
		NGDemoLevelStart(level_known);
		NGDronesInitLevel();   // Plugin_Drones' cbInitLevel (log 1318)
	}
	gfGameMode = GF_GAME_MODE_LEVEL;
	gfLevelComplete = 0;
	nFrames = 2;
	framecount = 0;
	if (T4PConvertRuns()) {
		// The level stands as the savegame (or the hub) left it and nothing has run: see
		// tomb4/save_convert.cpp for what is done with it and where the run goes next.
		gfStatus = T4PFactsRuns() ? T4PFactsStep(level_known) : T4PConvertStep(level_known);
	} else
		gfStatus = ControlPhase(2, 0);
	dbinput = 0;
	JustLoaded = false;

	while (!gfStatus) {
		S_AudioUpdate();

		S_InitialisePolyList();

		// TRNG legend/subtitle text is drawn from DrawPhaseGame now (see
		// NGDrawGameflowText above) so it lands AFTER the world in the frame's
		// draw order instead of underneath the sky.


		nFrames = DrawPhaseGame();
		NGFmvOutGame();   // a video that is due (log 1268)
		T4PAskOutGame();  // the player asks Claude (log 1297)

		if (!get_game_mod_global_info()->tr_level_editor) {
			handle_cutseq_triggering(Name);

			if (DEL_playingamefmv) {
				DEL_playingamefmv = 0;
				if (!get_game_mod_global_info()->tr_times_exclusive) {
					S_CDStop();
					PlayFmvNow(7);
					DelsHandyTeleportLara(54179, -8192, 50899, -32703);
				}
			}
		}

		if (gfLevelComplete) {
			gfStatus = 3;
			break;
		}

		// TEMP DEBUG: exercise the clean shutdown path (GameClose/ACMClose)
		// without keyboard input by ending the game loop after N frames.
		if (const char* dbg_exit = T4P_GETENV("T4P_DEBUG_EXIT_AFTER")) {
			static int32_t dbg_exit_frames = 0;
			if (++dbg_exit_frames > atoi(dbg_exit) * 30) {
				// TEMP DEBUG (bench repro): dump runtime texinfo entries of the
				// corrupted gallery floor faces.
				if (T4P_GETENV("T4P_DEBUG_TEXINFO")) {
					for (int32_t dbg_t = 11380; dbg_t <= 11396; dbg_t++) {
						TEXTURESTRUCT* dbg_tex = &textinfo[dbg_t];
						fprintf(stderr, "TEXINFO %d: tpage=%d draw=%d uv1=(%.4f,%.4f) uv3=(%.4f,%.4f)\n",
						        dbg_t, dbg_tex->tpage, dbg_tex->drawtype,
						        (double)dbg_tex->u1, (double)dbg_tex->v1,
						        (double)dbg_tex->u3, (double)dbg_tex->v3);
					}
					fflush(stderr);
				}

				// TEMP DEBUG (Movement At The Monastery book-cutscene repro):
				// dump the level's own camera-fly (SpotCam) points, to check
				// whether a pre-authored flyby sequence already exists near a
				// given world position instead of needing to invent one.
				if (T4P_GETENV("T4P_DEBUG_DUMP_SPOTCAM")) {
					for (int32_t dbg_c = 0; dbg_c < number_spotcams; dbg_c++) {
						SPOTCAM* dbg_sc = &SpotCam[dbg_c];
						fprintf(stderr, "SPOTCAM %3d: seq=%u cam=%u room=%d pos=(%d,%d,%d) target=(%d,%d,%d) fov=%d roll=%d timer=%d speed=%d flags=%04x\n",
						        dbg_c, dbg_sc->sequence, dbg_sc->camera, dbg_sc->room_number,
						        dbg_sc->x, dbg_sc->y, dbg_sc->z, dbg_sc->tx, dbg_sc->ty, dbg_sc->tz,
						        dbg_sc->fov, dbg_sc->roll, dbg_sc->timer, dbg_sc->speed, (uint16_t)dbg_sc->flags);
					}
					fflush(stderr);
				}

				// TEMP DEBUG (Movement At The Monastery book-cutscene repro):
				// dump a room's static-mesh instances (position/rotation/
				// static slot) since AkyVMix02's camera flip effect reads
				// static "view box" data by (room, static-index-in-room).
				if (const char* dbg_room = T4P_GETENV("T4P_DEBUG_DUMP_ROOM_STATICS")) {
					int32_t dbg_room_num = atoi(dbg_room);
					ROOM_INFO* dbg_r = &room[dbg_room_num];
					for (int32_t dbg_m = 0; dbg_m < dbg_r->num_meshes; dbg_m++) {
						MESH_INFO* dbg_mesh = &dbg_r->mesh[dbg_m];
						STATIC_INFO* dbg_si = &static_objects[dbg_mesh->static_number];
						int32_t dbg_scale = (dbg_mesh->Flags & NG_STATIC_OCB_SCALE) ? (dbg_mesh->Flags & NG_STATIC_OCB_SCALE_MASK) : -1;
						fprintf(stderr, "ROOMSTATIC room=%d idx=%d static_number=%d pos=(%d,%d,%d) yrot=%d flags=%#x scale=%d "
						        "collbox=[%d,%d,%d,%d,%d,%d] visbox=[%d,%d,%d,%d,%d,%d]\n",
						        dbg_room_num, dbg_m, dbg_mesh->static_number,
						        dbg_mesh->x, dbg_mesh->y, dbg_mesh->z, dbg_mesh->y_rot,
						        (uint16_t)dbg_mesh->Flags, dbg_scale,
						        dbg_si->x_minc, dbg_si->x_maxc, dbg_si->y_minc, dbg_si->y_maxc, dbg_si->z_minc, dbg_si->z_maxc,
						        dbg_si->x_minp, dbg_si->x_maxp, dbg_si->y_minp, dbg_si->y_maxp, dbg_si->z_minp, dbg_si->z_maxp);
					}
					fflush(stderr);
				}

				// T4P_DEBUG_DUMP_ROOM_FLOOR="<room>[,<room>...]" - the LIVE
				// floor/ceiling grid of a room, as the engine holds it now.
				// Floor data is mutated at runtime by AlterFloorHeight (raising
				// blocks, and this port's climbable-pushable raise), and a leaked
				// or mis-targeted change is invisible in the .tr4 - so the only
				// way to see one is to diff this against tools/tr4_rooms.py for
				// the same room. `floor`/`ceiling` are the raw signed bytes;
				// -127 is NO_HEIGHT, i.e. a solid wall sector.
				if (const char* dbg_rf = T4P_GETENV("T4P_DEBUG_DUMP_ROOM_FLOOR")) {
					const char* cursor = dbg_rf;
					while (cursor && *cursor) {
						int32_t dbg_rn = atoi(cursor);
						if (dbg_rn >= 0 && dbg_rn < number_rooms) {
							ROOM_INFO* dbg_r = &room[dbg_rn];
							// GetFloor indexes `floor[zi + x_size * xi]`, so `x_size`
							// counts the Z cells and `y_size` the X ones. Walking them
							// the other way round mislabels every sector of a
							// non-square room and skips part of the grid.
							for (int32_t sx = 0; sx < dbg_r->y_size; sx++) {
								for (int32_t sz = 0; sz < dbg_r->x_size; sz++) {
									FLOOR_INFO* f = &dbg_r->floor[sz + dbg_r->x_size * sx];
									if (f->floor == -127 && f->ceiling == -127)
										continue; // solid filler, never interesting
									fprintf(stderr, "ROOMFLOOR room=%d wx=%d wz=%d floor=%d ceiling=%d "
									        "pit=%d sky=%d stopper=%d\n",
									        dbg_rn, (dbg_r->x >> WALL_SHIFT) + sx, (dbg_r->z >> WALL_SHIFT) + sz,
									        (int32_t)f->floor * 256, (int32_t)f->ceiling * 256,
									        (int32_t)f->pit_room, (int32_t)f->sky_room, (int32_t)f->stopper);
								}
							}
						}
						cursor = strchr(cursor, ',');
						if (cursor) cursor++;
					}
					fflush(stderr);
				}

				// Second item dump on exit so before/after states can be diffed.
				if (T4P_GETENV("T4P_DEBUG_DUMP_ITEMS")) {
					for (int32_t dbg_i = 0; dbg_i < level_items; dbg_i++) {
						ITEM_INFO* dbg_it = &items[dbg_i];
						fprintf(stderr, "EXITITEM %3d: obj=%4d room=%3d pos=(%d,%d,%d) flags=%04x active=%d status=%d ocb=%d hp=%d\n",
						        dbg_i, dbg_it->object_number, dbg_it->room_number,
						        dbg_it->pos.x_pos, dbg_it->pos.y_pos, dbg_it->pos.z_pos,
						        dbg_it->flags, dbg_it->active, dbg_it->status, dbg_it->trigger_flags, dbg_it->hit_points);
						fprintf(stderr, "        item_flags=[%d,%d,%d,%d] trig_active=%d\n",
						        dbg_it->item_flags[0], dbg_it->item_flags[1], dbg_it->item_flags[2], dbg_it->item_flags[3],
						        (int32_t)TriggerActive(dbg_it));
					}
				}
				fprintf(stderr, "T4P_DEBUG_EXIT_AFTER: ending game loop\n");
				fflush(stderr);
				gfStatus = 4;
				break;
			}
		}

		// TEMP DEBUG (switch repro): relocate items at given frames:
		// "item,x,y,z@frame;item,x,y,z@frame" (frames counted in-level). An
		// optional fifth number is a room override ("item,x,y,z,room@frame")
		// for moving an item into a room the portal walk cannot reach from its
		// current one (e.g. into a flipmap twin or a detached water room) -
		// without it the item keeps its old room and GetFloor resolves the new
		// position against the wrong sector grid.
		if (const char* dbg_move = T4P_GETENV("T4P_DEBUG_MOVE_ITEM")) {
			static int32_t dbg_move_frames = 0;
			static uint32_t dbg_moved_mask = 0;
			dbg_move_frames++;
			char spec[512];
			strncpy(spec, dbg_move, sizeof(spec) - 1);
			spec[sizeof(spec) - 1] = 0;
			int32_t spec_index = 0;
			for (char* part = strtok(spec, ";"); part; part = strtok(NULL, ";"), spec_index++) {
				int32_t mi, mx, my, mz, mroom = -1, mframe = 90;
				int32_t parsed = sscanf(part, "%d,%d,%d,%d,%d@%d", &mi, &mx, &my, &mz, &mroom, &mframe);
				if (parsed < 5) {
					mroom = -1;
					parsed = sscanf(part, "%d,%d,%d,%d@%d", &mi, &mx, &my, &mz, &mframe);
				}
				if (parsed >= 4 && mi < level_items && spec_index < 32 &&
				        !(dbg_moved_mask & (1u << spec_index)) && dbg_move_frames >= mframe) {
					dbg_moved_mask |= 1u << spec_index;
					items[mi].pos.x_pos = mx;
					items[mi].pos.y_pos = my;
					items[mi].pos.z_pos = mz;
					items[mi].fallspeed = 0;
					items[mi].speed = 0;
					items[mi].item_flags[0] = 0;
					items[mi].item_flags[1] = 0;
					if (mroom >= 0 && mroom < number_rooms && mroom != items[mi].room_number) {
						ItemNewRoom((int16_t)mi, (int16_t)mroom);
					}
					fprintf(stderr, "T4P_DEBUG_MOVE_ITEM: item %d to (%d,%d,%d) room %d active=%d at frame %d\n",
					        mi, mx, my, mz, items[mi].room_number, items[mi].active, dbg_move_frames);
					fflush(stderr);
				}
			}
		}

		// T4P_DEBUG_LARA_SURFACE="<gc>:<y>" (log 870): once GlobalCounter reaches <gc>, a Lara who is
		// UNDER water is put on the surface at height <y> exactly as LaraControl surfaces her
		// (laramisc.cpp, the LW_UNDERWATER case: anim 114, AS_SURFTREAD, UpdateLaraRoom by half her
		// height, then LaraSurface's UpdateLaraRoom(+100)). For a test that needs her at the surface: a warp into water dives her, and the
		// INPUT hook cannot stroke without FORWARD ("JUMP" contains "UP").
		if (const char* dbg_surf = T4P_GETENV("T4P_DEBUG_LARA_SURFACE")) {
			static bool dbg_surfaced = false;
			int32_t sgc = 0, sy = 0;
			if (!dbg_surfaced && lara_item && sscanf(dbg_surf, "%d:%d", &sgc, &sy) == 2 && (int32_t)GlobalCounter >= sgc &&
			        lara.water_status == LW_UNDERWATER) {
				dbg_surfaced = true;
				ITEM_INFO* l = lara_item;
				lara.water_status = LW_SURFACE;
				l->pos.y_pos = sy;
				l->anim_number = 114;
				l->frame_number = anims[114].frame_base;
				l->current_anim_state = AS_SURFTREAD;
				l->goal_anim_state = AS_SURFTREAD;
				l->fallspeed = 0;
				lara.dive_count = 11;
				l->pos.x_rot = 0;
				l->pos.z_rot = 0;
				lara.torso_x_rot = 0;
				lara.torso_y_rot = 0;
				lara.head_x_rot = 0;
				lara.head_y_rot = 0;
				UpdateLaraRoom(l, -(LARA_STANDARD_HEIGHT / 2));
				// ... and then, as LaraSurface does later in that same frame (larasurf.cpp), back into
				// the water room - otherwise the next LaraControl finds her in the dry room above and
				// drops her out of the surface state.
				UpdateLaraRoom(l, 100);
				fprintf(stderr, "T4P_DEBUG_LARA_SURFACE: gc=%u Lara on the surface at (%d,%d,%d) room %d\n",
				        (uint32_t)GlobalCounter, l->pos.x_pos, l->pos.y_pos, l->pos.z_pos, (int32_t)l->room_number);
				fflush(stderr);
			}
		}

		// T4P_DEBUG_GRANT_SLOT="<seconds>:<object slot>[,<object slot>...]" -
		// put inventory items into Lara's hands at a chosen moment, by ENGINE
		// object slot (QUEST_ITEM1 is 252, QUEST_ITEM2 253; `tr4_items.py`
		// prints the names). Written to repair a savegame that predates a fix
		// to the inventory-id map (logs 533/535): load the save, grant the item
		// the level's own trigger failed to give, save to a spare slot. Pair it
		// with T4P_DEBUG_LOAD_SLOT and T4P_DEBUG_SAVE_AFTER, and give the grant
		// a smaller time than the save so it lands first.
		if (const char* dbg_grant = T4P_GETENV("T4P_DEBUG_GRANT_SLOT")) {
			static int32_t dbg_grant_frames = 0;
			static bool dbg_granted = false;
			int32_t grant_secs = 0;
			const char *list = strchr(dbg_grant, ':');
			if (!dbg_granted && list && sscanf(dbg_grant, "%d:", &grant_secs) == 1 &&
			        ++dbg_grant_frames > grant_secs * 30) {
				dbg_granted = true;
				fprintf(stderr, "T4P_DEBUG_GRANT_SLOT: before: questitems=%#x keyitems=%#x pickupitems=%#x\n",
				        (uint32_t)lara.questitems, (uint32_t)lara.keyitems, (uint32_t)lara.pickupitems);
				for (const char *p2 = list + 1; p2 && *p2; ) {
					// "<slot>*<count>" sets a stackable item's COUNT (a puzzle
					// item's puzzleitems[] entry); a bare slot grants one (585).
					int32_t slot = atoi(p2);
					int32_t count = 1;
					if (const char *star = strchr(p2, '*')) {
						const char *comma_ahead = strchr(p2, ',');
						if (!comma_ahead || star < comma_ahead)
							count = atoi(star + 1);
					}
					if (slot > 0) {
						T4PlusSetInventoryCount((int16_t)slot, count, true);
						// (the skin bytes are the fill levels, 0 = no skin - log 985)
						fprintf(stderr, "T4P_DEBUG_GRANT_SLOT: granted object slot %d count=%d (skins: small=%d big=%d)\n",
						        slot, count, (int32_t)lara.small_water_skin, (int32_t)lara.big_water_skin);
					}
					const char *comma = strchr(p2, ',');
					p2 = comma ? comma + 1 : nullptr;
				}
				fprintf(stderr, "T4P_DEBUG_GRANT_SLOT: after:  questitems=%#x\n", (uint32_t)lara.questitems);
				fflush(stderr);
			}
		}

		// T4P_DEBUG_PICKUP_OBJECT="<seconds>:<object slot>[,<object slot>...]" -
		// run each slot through the engine's PICKUP rule (DEL_picked_up_object),
		// printing Lara's ammunition before and after. Unlike
		// T4P_DEBUG_GRANT_SLOT, which sets a count, this is what collecting the
		// object does - the amounts a ClassicInventory level sets with
		// CUST_CINV_ITEM_QUANTITY / CUST_CINV_AMMO (log 730).
		if (const char* dbg_pick = T4P_GETENV("T4P_DEBUG_PICKUP_OBJECT")) {
			static int32_t dbg_pick_frames = 0;
			static bool dbg_picked = false;
			int32_t pick_secs = 0;
			const char *list = strchr(dbg_pick, ':');
			if (!dbg_picked && list && sscanf(dbg_pick, "%d:", &pick_secs) == 1 &&
			        ++dbg_pick_frames > pick_secs * 30) {
				dbg_picked = true;
				for (const char *p2 = list + 1; p2 && *p2; ) {
					const int32_t slot = atoi(p2);
					if (slot > 0) {
						DEL_picked_up_object((int16_t)slot);
						fprintf(stderr, "T4P_DEBUG_PICKUP_OBJECT: slot %d -> pistols=%d uzi=%d revolver=%d shotgun=%d/%d crossbow=%d/%d/%d grenade=%d/%d/%d carried: pistols=%#x uzi=%#x shotgun=%#x revolver=%#x crossbow=%#x grenade=%#x\n",
						        slot, (int32_t)lara.num_pistols_ammo, (int32_t)lara.num_uzi_ammo, (int32_t)lara.num_revolver_ammo,
						        (int32_t)lara.num_shotgun_ammo1, (int32_t)lara.num_shotgun_ammo2,
						        (int32_t)lara.num_crossbow_ammo1, (int32_t)lara.num_crossbow_ammo2, (int32_t)lara.num_crossbow_ammo3,
						        (int32_t)lara.num_grenade_ammo1, (int32_t)lara.num_grenade_ammo2, (int32_t)lara.num_grenade_ammo3,
						        (int32_t)(uint8_t)lara.pistols_type_carried, (int32_t)(uint8_t)lara.uzis_type_carried,
						        (int32_t)(uint8_t)lara.shotgun_type_carried, (int32_t)(uint8_t)lara.sixshooter_type_carried,
						        (int32_t)(uint8_t)lara.crossbow_type_carried, (int32_t)(uint8_t)lara.grenade_type_carried);
					}
					const char *comma = strchr(p2, ',');
					p2 = comma ? comma + 1 : nullptr;
				}
				fflush(stderr);
			}
		}

		// TEMP DEBUG (switch repro): write a savegame headlessly: "seconds,slot".
		if (const char* dbg_save = T4P_GETENV("T4P_DEBUG_SAVE_AFTER")) {
			static int32_t dbg_save_frames = 0;
			static bool dbg_saved = false;
			int32_t save_secs = 0, save_slot = 0;
			if (!dbg_saved && sscanf(dbg_save, "%d,%d", &save_secs, &save_slot) == 2 &&
			        ++dbg_save_frames > save_secs * 30) {
				dbg_saved = true;
				sgSaveGame();
				S_SaveGame(save_slot);
				fprintf(stderr, "T4P_DEBUG_SAVE_AFTER: saved to slot %d (gc=%u)\n", save_slot, (uint32_t)GlobalCounter);
				fflush(stderr);
			}
		}

		// TEMP DEBUG (invisible-platform hunt): T4P_DEBUG_PROBE_ROW=
		// "<frame>:<room>,<z>,<x0>,<x1>,<probe_y>" - once, at <frame>, print
		// GetHeight at the centre of every sector from world x0..x1 on world
		// row z, probed from <probe_y>. Answers "what is solid along this
		// walkway, and at what height", without one warp per sector.
		if (const char* dbg_pr = T4P_GETENV("T4P_DEBUG_PROBE_ROW")) {
			static int32_t dbg_pr_frames = 0;
			static bool dbg_pr_done = false;
			dbg_pr_frames++;
			int32_t pf, proom, pz, px0, px1, py;
			if (!dbg_pr_done && sscanf(dbg_pr, "%d:%d,%d,%d,%d,%d", &pf, &proom, &pz, &px0, &px1, &py) == 6 &&
			        dbg_pr_frames > pf) {
				dbg_pr_done = true;
				for (int32_t wx = px0; wx <= px1; wx++) {
					int32_t x = wx * 1024 + 512;
					int32_t z = pz * 1024 + 512;
					int16_t rn = (int16_t)proom;
					FLOOR_INFO* fl = GetFloor(x, py, z, &rn);
					int32_t h = GetHeight(fl, x, py, z);
					int32_t c = GetCeiling(fl, x, py, z);
					fprintf(stderr, "PROBEROW: wx=%d wz=%d room=%d floorbyte=%d height=%d ceiling=%d\n",
					        wx, pz, (int32_t)rn, fl ? fl->floor * 256 : -1, h, c);
				}
				fflush(stderr);
			}
		}

		// TEMP DEBUG (teleporter repro): warp Lara once the level has settled.
		// Accepts either a single "x,y,z[,rot]" (fires at frame 90, original
		// behavior) or a ';'-separated schedule of "frame:x,y,z[,rot]"
		// entries so multi-step repros (cross a trigger sector, then move
		// elsewhere) work without input injection.
		if (const char* dbg_warp = T4P_GETENV("T4P_DEBUG_WARP")) {
			static int32_t dbg_warp_frames = 0;
			static int32_t dbg_warp_entry = 0;
			dbg_warp_frames++;

			const char* entry = dbg_warp;
			for (int32_t skip = 0; entry && skip < dbg_warp_entry; skip++) {
				entry = strchr(entry, ';');
				if (entry)
					entry++;
			}

			if (entry && *entry) {
				int32_t wframe, wx, wy, wz, wrot, wroom;
				int32_t parsed = sscanf(entry, "%d:%d,%d,%d,%d,%d", &wframe, &wx, &wy, &wz, &wrot, &wroom);
				if (parsed < 4) {
					wframe = 90;
					parsed = sscanf(entry, "%d,%d,%d,%d", &wx, &wy, &wz, &wrot);
				} else {
					parsed--; // count only the x,y,z[,rot[,room]] fields below
				}

				// T4P_DEBUG_WARP_GC=1: the frames are GlobalCounter ticks, so a warp lines
				// up with a mover or a T4P_DEBUG_RUN_TRIGGER_GROUP (log 1157); this
				// routine's own count drifts against the game clock over a long run.
				const int32_t warp_now = T4P_GETENV("T4P_DEBUG_WARP_GC") ? (int32_t)GlobalCounter : dbg_warp_frames;
				if (parsed >= 3 && warp_now > wframe) {
					dbg_warp_entry++;
					DelsHandyTeleportLara(wx, wy, wz, 0);
					if (parsed >= 4)
						lara_item->pos.y_rot = (int16_t)wrot;
					// Optional explicit room override - the automatic room
					// resolution (IsRoomOutside) picks the first room whose
					// bounds contain the point, which is wrong for stacked
					// no-portal room overlaps (e.g. MatM's guest-apartment
					// mat room 124 under outdoor room 11).
					if (parsed >= 5 && wroom >= 0 && wroom < number_rooms && wroom != lara_item->room_number) {
						lara_item->pos.x_pos = wx;
						lara_item->pos.y_pos = wy;
						lara_item->pos.z_pos = wz;
						ItemNewRoom(lara.item_number, (int16_t)wroom);
					}
					// A mounted Lara is repositioned by her vehicle every
					// frame, so a warp that moves only her is undone one
					// frame later (and DelsHandyTeleportLara has just reset
					// her to the on-foot idle). Carry the vehicle along and
					// re-seat her, exactly as a savegame restore does.
					if (lara.vehicle != NO_ITEM) {
						savegame.Lara.vehicle = lara.vehicle;
						RestoreLaraVehicle();
					}
					fprintf(stderr, "T4P_DEBUG_WARP: Lara at (%d,%d,%d) room %d yrot %d vehicle %d (entry %d, frame %d)\n",
					        wx, wy, wz, lara_item->room_number, lara_item->pos.y_rot, lara.vehicle, dbg_warp_entry - 1, dbg_warp_frames);
					fflush(stderr);
				}
			}
		}

		// T4P_DEBUG_SET_ITEM_POS="<frame>:<idx>,<x>,<y>,<z>[,<room>[,<yrot>]]" - teleport
		// one item once, the counterpart of T4P_DEBUG_WARP for anything that is
		// not Lara. Exists because reproducing an object-vs-object bug otherwise
		// means replaying the player's own moves: the TRBiohazard raising-block
		// defect needed a pushable parked on a specific neighbouring sector, and
		// pushing it there from a savegame is many minutes of driven input.
		// Multiple entries are ';'-separated and fire in order.
		if (const char* dbg_ip = T4P_GETENV("T4P_DEBUG_SET_ITEM_POS")) {
			static int32_t dbg_ip_frames = 0;
			static int32_t dbg_ip_entry = 0;
			dbg_ip_frames++;

			const char* entry = dbg_ip;
			for (int32_t skip = 0; entry && skip < dbg_ip_entry; skip++) {
				entry = strchr(entry, ';');
				if (entry)
					entry++;
			}

			// Optional 7th value (log 649): a facing angle, so a VEHICLE can be parked pointing
			// at the thing it must drive into (the bike keeps its authored yaw otherwise).
			int32_t ipframe = 0, ipidx = -1, ipx = 0, ipy = 0, ipz = 0, iproom = -1, iprot = 0;
			int32_t nread = entry && *entry ? sscanf(entry, "%d:%d,%d,%d,%d,%d,%d", &ipframe, &ipidx, &ipx, &ipy, &ipz, &iproom, &iprot) : 0;
			if (nread >= 5 && dbg_ip_frames > ipframe && ipidx >= 0 && ipidx < level_items) {
				dbg_ip_entry++;
				ITEM_INFO* ip_item = &items[ipidx];
				ip_item->pos.x_pos = ipx;
				ip_item->pos.y_pos = ipy;
				ip_item->pos.z_pos = ipz;
				if (nread >= 7)
					ip_item->pos.y_rot = (int16_t)iprot;

				int16_t ip_room = (int16_t)(nread >= 6 ? iproom : ip_item->room_number);
				GetFloor(ipx, ipy, ipz, &ip_room);
				if (ip_item->room_number != ip_room)
					ItemNewRoom((int16_t)ipidx, ip_room);

				// T4P_DEBUG_SET_ITEM_POS_RESET_MOVE=1 also clears the item's NG
				// movement lanes, so a scripted oscillation restarts from the
				// new spot instead of continuing a saved (possibly skewed)
				// heading - the save-heal for log 584's drifted blades.
				if (T4P_GETENV("T4P_DEBUG_SET_ITEM_POS_RESET_MOVE"))
					NGResetItemMovementLanes(ipidx);

				fprintf(stderr, "T4P_DEBUG_SET_ITEM_POS: item %d (obj %d) -> (%d,%d,%d) room=%d (frame %d)%s\n",
				        ipidx, ip_item->object_number, ipx, ipy, ipz, ip_item->room_number, dbg_ip_frames,
				        T4P_GETENV("T4P_DEBUG_SET_ITEM_POS_RESET_MOVE") ? " movement reset" : "");
				fflush(stderr);
			}
		}

		// T4P_DEBUG_SET_LARA_ANIM="<frame>:<anim>[,<state>]" - drop Lara into a
		// specific animation once. Exists because a whole class of repro needs
		// Lara in a state the warp cannot produce: T4P_DEBUG_WARP resets her to
		// the on-foot idle, so an underwater interaction (TRNG Animation=
		// records keyed on anim 108, "tread water") is unreachable from a
		// headless run without this.
		if (const char* dbg_anim = T4P_GETENV("T4P_DEBUG_SET_LARA_ANIM")) {
			static int32_t dbg_anim_frames = 0;
			static bool dbg_anim_done = false;
			dbg_anim_frames++;
			// Optional 4th and 5th numbers set lara.CornerX / CornerZ, the spot
			// a hang-corner animation drops Lara at when it ends - the fixture
			// for "saved in the middle of a corner shimmy" (log 715).
			int32_t aframe = 0, anim_no = 0, state_no = -1, corner_x = 0, corner_z = 0;
			int32_t parsed = sscanf(dbg_anim, "%d:%d,%d,%d,%d", &aframe, &anim_no, &state_no, &corner_x, &corner_z);
			if (!dbg_anim_done && parsed >= 2 && dbg_anim_frames > aframe) {
				dbg_anim_done = true;
				lara_item->anim_number = (int16_t)anim_no;
				lara_item->frame_number = anims[anim_no].frame_base;
				lara_item->current_anim_state = (parsed >= 3 && state_no >= 0)
				        ? (int16_t)state_no : anims[anim_no].current_anim_state;
				lara_item->goal_anim_state = lara_item->current_anim_state;
				lara_item->gravity_status = 0;
				lara_item->fallspeed = 0;
				if (parsed >= 5) {
					lara.CornerX = (void*)(size_t)(uint32_t)corner_x;
					lara.CornerZ = (void*)(size_t)(uint32_t)corner_z;
				}
				// T4P_DEBUG_SET_LARA_ANIM_HANDS_BUSY=1: her hands busy as a real
				// grab leaves them (LG_HANDS_BUSY) - a hang put in by this switch
				// is otherwise one TRNG's lift crush cannot see (log 1169).
				if (T4P_GETENV("T4P_DEBUG_SET_LARA_ANIM_HANDS_BUSY"))
					lara.gun_status = LG_HANDS_BUSY;
				fprintf(stderr, "T4P_DEBUG_SET_LARA_ANIM: anim=%d state=%d gun_status=%d (frame %d)\n",
				        anim_no, (int32_t)lara_item->current_anim_state, (int32_t)lara.gun_status, dbg_anim_frames);
				fflush(stderr);
			}
		}

		// T4P_DEBUG_MOUNT_VEHICLE="<frame>:<item index>" - seat Lara on a bike,
		// jeep, minecart or kayak the way a savegame restore does (the vehicle
		// is brought to her). Mounting by input is fiddly headlessly; this is
		// the fixture for "what happens when she changes level on a vehicle"
		// (log 717), together with T4P_DEBUG_LEVEL_JUMP.
		if (const char* dbg_mount = T4P_GETENV("T4P_DEBUG_MOUNT_VEHICLE")) {
			static int32_t dbg_mount_frames = 0;
			static bool dbg_mount_done = false;
			dbg_mount_frames++;
			int32_t mframe = 0, mitem = -1;
			if (!dbg_mount_done && sscanf(dbg_mount, "%d:%d", &mframe, &mitem) == 2 && dbg_mount_frames > mframe) {
				dbg_mount_done = true;
				// A boat is boarded the way BoatCollision boards it (the hull
				// stays where it is and Lara goes to it) - log 718.
				if (mitem >= 0 && mitem < level_items &&
				        (items[mitem].object_number == T4PlusGetMotorBoatSlotID() ||
				         items[mitem].object_number == T4PlusGetRubberBoatSlotID())) {
					BoatGetOn((int16_t)mitem, lara_item, 4);
				} else {
					savegame.Lara.vehicle = (int16_t)mitem;
					RestoreLaraVehicle();
				}
				fprintf(stderr, "T4P_DEBUG_MOUNT_VEHICLE: asked for item %d -> lara.vehicle=%d (frame %d)\n",
				        mitem, (int32_t)lara.vehicle, dbg_mount_frames);
				fflush(stderr);
			}
		}

		// T4P_DEBUG_ACTIVATE_ITEM="<frame>:<item index>[;<frame>:<index>…]" -
		// switch an item on exactly the way TestTriggers' TO_OBJECT case does.
		//
		// Exists because a whole class of "the NPC just stands there" bug is
		// really "the item was never activated", and until now there was no way
		// to test the difference without finding and firing the level's own
		// trigger - which for HEAVY triggers means getting a moveable onto a
		// specific sector, often impossible from a mid-level savegame.
		// T4P_DEBUG_PERFORM_TG="<frame>:<trigger group id>[;<frame>:<id>...]" - perform a
		// TriggerGroup exactly as an Organizer appointment would. Built for log 647: MatM's
		// TriggerGroup 754 (the "you ran over Bobby" punishment) could not be reached headlessly
		// because nothing the tools can see enables its Organizer 85.
		if (const char* dbg_tg = T4P_GETENV("T4P_DEBUG_PERFORM_TG")) {
			static int32_t dbg_tg_frames = 0;
			static int32_t dbg_tg_entry = 0;
			dbg_tg_frames++;
			const char* tentry = dbg_tg;
			for (int32_t skip = 0; tentry && skip < dbg_tg_entry; skip++) {
				tentry = strchr(tentry, ';');
				if (tentry)
					tentry++;
			}
			int32_t tframe, tid;
			if (tentry && *tentry && sscanf(tentry, "%d:%d", &tframe, &tid) == 2 && dbg_tg_frames > tframe) {
				dbg_tg_entry++;
				fprintf(stderr, "T4P_DEBUG_PERFORM_TG: performing TriggerGroup %d at frame %d\n", tid, dbg_tg_frames);
				NGTriggerGroupFunction((uint32_t)tid, TRIGGER_GROUP_EXECUTION_MULTIPLE);
			}
		}
		if (const char* dbg_act = T4P_GETENV("T4P_DEBUG_ACTIVATE_ITEM")) {
			static int32_t dbg_act_frames = 0;
			static int32_t dbg_act_entry = 0;
			dbg_act_frames++;

			const char* entry = dbg_act;
			for (int32_t skip = 0; entry && skip < dbg_act_entry; skip++) {
				entry = strchr(entry, ';');
				if (entry)
					entry++;
			}

			// A NEGATIVE index is an ANTITRIGGER of that item: clear the code
			// bits, as TO_OBJECT does for ANTITRIGGER/ANTIPAD. It is how a
			// reversed trapdoor (open at level start, IFL_REVERSE) is closed
			// and re-opened headlessly: "150:512;300:-512".
			int32_t aframe, aidx;
			bool anti = false;
			if (entry && *entry && sscanf(entry, "%d:%d", &aframe, &aidx) == 2 && aidx < 0) {
				anti = true;
				aidx = -aidx;
			}
			if (entry && *entry && sscanf(entry, "%d:%d", &aframe, &aidx) == 2 && anti &&
			        dbg_act_frames > aframe && -aidx >= 0 && -aidx < level_items) {
				dbg_act_entry++;
				aidx = -aidx;
				ITEM_INFO* ai = &items[aidx];
				ai->flags &= ~IFL_CODEBITS;
				fprintf(stderr, "T4P_DEBUG_ACTIVATE_ITEM: item %d (obj %d) antitriggered - code bits cleared -> status=%d active=%d\n",
				        aidx, ai->object_number, ai->status, ai->active);
				fflush(stderr);
			} else if (entry && *entry && !anti && sscanf(entry, "%d:%d", &aframe, &aidx) == 2 &&
			        dbg_act_frames > aframe && aidx >= 0 && aidx < level_items) {
				dbg_act_entry++;
				ITEM_INFO* ai = &items[aidx];
				const char* how = "already active - code bits set";

				if (ai->active) {
					// An always-active item driven by TriggerActive() (a trapdoor,
					// a door, an emitter): TO_OBJECT on it only sets the code
					// bits, so do the same - that is what opens a trapdoor.
					ai->flags |= IFL_CODEBITS;
				} else {
					if (objects[ai->object_number].intelligent) {
						// Mirrors TO_OBJECT: an intelligent item is activatable
						// from ITEM_INACTIVE or ITEM_INVISIBLE only. There is
						// deliberately no ITEM_DEACTIVATED branch here either -
						// reproducing the engine's own limit is the point.
						if (ai->status == ITEM_INACTIVE) {
							ai->touch_bits = 0;
							ai->status = ITEM_ACTIVE;
							AddActiveItem((int16_t)aidx);
							EnableBaddieAI((int16_t)aidx, 1);
							how = "activated (was INACTIVE)";
						} else if (ai->status == ITEM_INVISIBLE) {
							ai->touch_bits = 0;
							ai->status = EnableBaddieAI((int16_t)aidx, 0) ? ITEM_ACTIVE : ITEM_INVISIBLE;
							AddActiveItem((int16_t)aidx);
							how = ai->status == ITEM_ACTIVE ? "activated (was INVISIBLE)"
							                                : "AI enable failed (still INVISIBLE)";
						} else {
							how = "REFUSED: intelligent item is DEACTIVATED - no trigger can revive it";
						}
					} else {
						AddActiveItem((int16_t)aidx);
						ai->status = ITEM_ACTIVE;
						how = "activated (non-intelligent)";
					}

					// A full-mask trigger also sets the code bits; without them
					// TriggerActive() stays false and control routines gated on
					// it (emitters, traps) return before doing anything.
					ai->flags |= IFL_CODEBITS;
				}

				fprintf(stderr, "T4P_DEBUG_ACTIVATE_ITEM: item %d (obj %d) %s -> status=%d active=%d\n",
				        aidx, ai->object_number, how, ai->status, ai->active);
				fflush(stderr);
			}
		}

		// T4P_DEBUG_KILL_ITEM="<frame>:<item index>[;<frame>:<index>…]" - drop an
		// item's hit_points to 0 so its DEATH SEQUENCE can be watched headlessly.
		//
		// Exists because corpse removal in this engine is driven entirely by a
		// death animation reaching its ACMD_KILL command, and until now the only
		// way to reach that code was to shoot a creature down for real - 60 hit
		// points for a HARPY, from a savegame that has one alive and in range.
		// Pair it with T4P_DEBUG_CREATURE to watch the state chain and
		// T4P_DEBUG_WATCH_ITEM to see the fade and the KillItem land.
		//
		// hit_points is set, not the item killed outright: the point is to
		// exercise the creature's own death path, not to bypass it.
		if (const char* dbg_kill = T4P_GETENV("T4P_DEBUG_KILL_ITEM")) {
			static int32_t dbg_kill_frames = 0;
			static int32_t dbg_kill_entry = 0;
			dbg_kill_frames++;

			const char* entry = dbg_kill;
			for (int32_t skip = 0; entry && skip < dbg_kill_entry; skip++) {
				entry = strchr(entry, ';');
				if (entry)
					entry++;
			}

			int32_t kframe, kidx;
			if (entry && *entry && sscanf(entry, "%d:%d", &kframe, &kidx) == 2 &&
			        dbg_kill_frames > kframe && kidx >= 0 && kidx < level_items) {
				dbg_kill_entry++;
				ITEM_INFO* ki = &items[kidx];
				fprintf(stderr, "T4P_DEBUG_KILL_ITEM: item %d (obj %d) hp %d -> 0  status=%d active=%d anim=%d state=%d\n",
				        kidx, ki->object_number, (int32_t)ki->hit_points, ki->status, ki->active,
				        (int32_t)ki->anim_number, (int32_t)ki->current_anim_state);
				fflush(stderr);
				ki->hit_points = 0;
			}
		}

		// T4P_DEBUG_FORCE_ACTION="<frame>:<item>:<action_timer>[;<frame>:<item>:<timer>…]"
		// - fire an arbitrary NG floordata ACTION on an item, the way a trigger
		// would, without needing to reach the sector that triggers it. The
		// action_timer is the raw 16-bit word (low byte = action type, high byte
		// = extra), accepts hex (0x…). Written to reproduce the ABC bell/pool-
		// table hide (KILL_OBJECT "Hide", item 181, timer 0x060e) headlessly so
		// its save/restore could be verified; kept as the general force-action
		// counterpart to T4P_DEBUG_KILL_ITEM.
		if (const char* dbg_act = T4P_GETENV("T4P_DEBUG_FORCE_ACTION")) {
			static int32_t dbg_act_frames = 0;
			static int32_t dbg_act_entry = 0;
			dbg_act_frames++;

			const char* entry = dbg_act;
			for (int32_t skip = 0; entry && skip < dbg_act_entry; skip++) {
				entry = strchr(entry, ';');
				if (entry)
					entry++;
			}

			int32_t aframe, aitem, atimer;
			if (entry && *entry && sscanf(entry, "%d:%d:%i", &aframe, &aitem, &atimer) == 3 &&
			        dbg_act_frames > aframe && aitem >= 0 && aitem < level_items) {
				dbg_act_entry++;
				ITEM_INFO* ai = &items[aitem];
				fprintf(stderr, "T4P_DEBUG_FORCE_ACTION: item %d (obj %d) timer=%#06x type=%d extra=%d  pos before=(%d,%d,%d) status=%d active=%d\n",
				        aitem, ai->object_number, (uint32_t)atimer, atimer & 0xff, (atimer >> 8) & 0xff,
				        ai->pos.x_pos, ai->pos.y_pos, ai->pos.z_pos, ai->status, ai->active);
				NGPerformTRNGAction((uint16_t)atimer, (uint16_t)aitem, 0);
				fprintf(stderr, "T4P_DEBUG_FORCE_ACTION: item %d pos after=(%d,%d,%d)\n",
				        aitem, ai->pos.x_pos, ai->pos.y_pos, ai->pos.z_pos);
				fflush(stderr);
			}
		}

		gfStatus = ControlPhase(nFrames, 0);

		if (gfStatus && !gamestatus) {
			if (lara_item->hit_points < 0) {
				gamestatus = gfStatus;
				SetFade(0, 255);
				gfStatus = 0;
			} else {
				break;
			}
		}

		if (gamestatus) {
			gfStatus = 0;

			if (DoFade == 2) {
				gfStatus = gamestatus;
			}
		}
	}

	S_SoundStopAllSamples();
	S_CDStop();
	NGFlepVertexShaderLevelEnd();   // 0x451C92 / 0x45202C

#ifndef TIMES_LEVEL
	if (gfStatus == 3) {
		if (fmv_to_play[0] & 0x80) {
			if ((fmv_to_play[0] & 0x7F) == 9 && gfLevelComplete != 10)
				fmv_to_play[0] = 0;

			if ((fmv_to_play[0] & 0x7F) == 8 && gfLevelComplete != 22)
				fmv_to_play[0] = 0;
		}

		if (!fmv_to_play[0] || PlayFmvNow(fmv_to_play[0] & 0x7F) != 2) {
			if (fmv_to_play[1])
				PlayFmvNow(fmv_to_play[1] & 0x7F);
		}
	}

	num_fmvs = 0;
	fmv_to_play[0] = 0;
	fmv_to_play[1] = 0;
#endif
	lara.examine1 = 0;
	lara.examine2 = 0;
	lara.examine3 = 0;
	if (lara_item)
		sgNoteLaraLeavesLevel();
	RenderLoadPic(GFNextLevel(false));

	if (gfStatus == 3) {
		if (gfLevelComplete == 39) {
			input = 0;
			reset_flag = 0;
			gfStatus = 1;
			bDoCredits = 1;
			return;
		}

		if (gfLevelComplete == 25 && skipped_level)
			lara.vehicle = NO_ITEM;
	}

	input = 0;
	reset_flag = 0;
}

// Which screen of the title is on show, the exe's word at 0x4BF54C: 0 main menu,
// 1 level select, 2 the reload menu, 3 the options menu. A static of TitleOptions
// until log 1037; TRNG's GT_TITLE_SCREEN asks it.
static int32_t title_menu = 0;

int32_t TitleMenuNow() {
	return title_menu;
}

// What the title is left for while it fades out (2 a savegame, 3 a level, 4 the end; 0 not yet), and the screen that was chosen on
// (the load list is taken off the screen at once).
static int32_t title_load_or_new = 0;
static int32_t title_menu_left = 0;

int32_t TitleMenuShown(bool *leaving) {
	*leaving = title_load_or_new == 2 || title_load_or_new == 3;
	return title_load_or_new ? title_menu_left : title_menu;
}

// The entries at the head of the sort list that are the title's logo, not its menu (log 1214).
int32_t title_logo_polys = 0;

int32_t TitleOptions() {
	int32_t &menu = title_menu;
	title_logo_polys = 0;
	static int64_t selection = 1;
	static int64_t selection_bak = 0;
	int64_t flag, sel;
	int32_t nLevels, nFirst, lp;
	int32_t ret, n, load, y;
	int32_t &load_or_new = title_load_or_new;
	static int32_t goto_level;
	// TEMP DEBUG (macOS bring-up): trace title menu state changes.
	static int32_t dbg_prev_menu = -1;
	if (menu != dbg_prev_menu) {
		fprintf(stderr, "TitleOptions: menu %d -> %d\n", dbg_prev_menu, menu);
		fflush(stderr);
		dbg_prev_menu = menu;
	}

	// TEMP DEBUG (switch repro): start a fresh game at level N from the title.
	// "N;M;..." (log 1026): one entry per visit to the title, 0 = none this time
	// (so "0;1" with T4P_DEBUG_LOAD_SLOT loads the slot first and starts a new
	// game when that session comes back to the title).
	if (const char* dbg_new = T4P_GETENV("T4P_DEBUG_NEW_GAME")) {
		static const char* dbg_new_next = dbg_new;
		if (dbg_new_next) {
			const int32_t dbg_new_level = atoi(dbg_new_next);
			const char* separator = strchr(dbg_new_next, ';');
			dbg_new_next = separator ? separator + 1 : nullptr;
			if (dbg_new_level > 0) {
				gfLevelComplete = (uint8_t)dbg_new_level;
				fprintf(stderr, "T4P_DEBUG_NEW_GAME: starting level %d\n", gfLevelComplete);
				fflush(stderr);
				return 3;
			}
		}
	}

	// T4P_DEBUG_TITLE_MENU="<title frame>:<menu>[;...]" (log 1037): open a screen of
	// the title (0 main menu, 1 level select, 2 load list, 3 options) with no key
	// pressed - keys are injected in a level only; 9 presses Select (log 1308). Title frames, from 1.
	if (const char* dbg_menu = T4P_GETENV("T4P_DEBUG_TITLE_MENU")) {
		static int32_t dbg_title_frame = 0;
		dbg_title_frame++;
		for (const char* entry = dbg_menu; entry; entry = strchr(entry, ';') ? strchr(entry, ';') + 1 : nullptr) {
			int32_t frame = 0, wanted = 0;
			if (sscanf(entry, "%d:%d", &frame, &wanted) == 2 && frame == dbg_title_frame) {
				if (wanted == 2)
					GetSaveLoadFiles();
				if (wanted == 9)
					dbinput |= IN_SELECT;
				else
					menu = wanted;
				fprintf(stderr, "T4P_DEBUG_TITLE_MENU: title frame %d, menu %d\n", frame, wanted);
				fflush(stderr);
			}
		}
	}

	// LOAD=<slot> (log 1282): the player chose a savegame in the game manager. It is loaded as the
	// title's own load list loads one (S_LoadGame, then status 2) in the title's first frame, once:
	// when the session comes back to the title, the title stays. A slot that cannot be loaded
	// (missing, cut short, refused - log 953) leaves the title too, and the log says so.
	// CONVERT=<slot> (log 1292, tomb4/save_convert.cpp): read here as LOAD= reads its slot; DoLevel
	// writes it again before the level's first frame and ends the program. A slot that cannot be
	// read ends it here.
	if (platform_convert_slot >= 0)
		return T4PConvertLoad() ? 2 : 4;

	// FACTS= (log 1294, tomb4/level_facts.cpp): the level is loaded and described before its first frame.
	if (T4PFactsRuns())
		return T4PFactsStart();

	if (platform_load_slot >= 0) {
		const int32_t wanted_slot = platform_load_slot;
		platform_load_slot = -1;
		GetSaveLoadFiles();
		if (S_LoadGame(wanted_slot)) {
			Log(1, "LOAD=%d: starting from this savegame (level %d)", wanted_slot, savegame.CurrentLevel & 0x7F);
			return 2;
		}
		Log(1, "LOAD=%d: this savegame could not be loaded - the game stays at its title", wanted_slot);
	}

	// TEMP DEBUG (teleporter repro): auto-load a savegame slot from the title.
	if (const char* dbg_slot = T4P_GETENV("T4P_DEBUG_LOAD_SLOT")) {
		static bool dbg_slot_loaded = false;
		if (!dbg_slot_loaded) {
			dbg_slot_loaded = true;
			GetSaveLoadFiles();
			if (!S_LoadGame(atoi(dbg_slot))) {
				// A missing, unreadable or refused (log 953) save: stay on the
				// title rather than start whatever `savegame` held before.
				fprintf(stderr, "T4P_DEBUG_LOAD_SLOT: slot %d NOT loaded - staying on the title\n", atoi(dbg_slot));
				fflush(stderr);
			} else {
				// Only the file has been read here: the level, and with it Lara,
				// is restored later. This line used to print `lara` and
				// `lara_item` too - the TITLE level's, the same for every slot
				// (log 974: (62976,-2304,62976) room 49 in every Beyond the
				// Basics game, which share one title, and a fixture README
				// recorded it as the save's). T4P_DEBUG_LARA=1 prints the
				// restored position from the first frame.
				fprintf(stderr, "T4P_DEBUG_LOAD_SLOT: loaded slot %d (level %d) - Lara is restored with the level (T4P_DEBUG_LARA=1 prints her)\n",
				        atoi(dbg_slot), savegame.CurrentLevel & 0x7F);
				fflush(stderr);
				return 2;
			}
		}
	}

	ret = 0;

	if (load_or_new) {
		if (DoFade == 2) {
			ret = load_or_new;
			gfLevelComplete = (uint8_t)goto_level;
			goto_level = 0;
			load_or_new = 0;
			return ret;
		}

		input = 0;
		dbinput = 0;
	}

	if (bDoCredits) {
		if (DoCredits())
			return 0;

		bDoCredits = 0;
	}

	switch (menu) {
		case 1:
			{
				NGTextSite site(NG_TEXT_SITE_NEW_GAME_TITLE);
				PrintString(phd_centerx, font_height + phd_winymin, 6, GetFixedStringForTextID(TXT_Select_Level), FF_CENTER);
			}

			if (Gameflow->nLevels < 10) {
				nFirst = 1;
				nLevels = Gameflow->nLevels - 1;
			} else {
				sel = selection;
				n = 0;
				nLevels = 10;

				while (sel) {
					sel >>= 1;
					n++;
				}

				nFirst = n - 9;

				if (nFirst < 1)
					nFirst = 1;
				else if (nFirst > 1) {
					PrintString(32, 3 * font_height + phd_winymin, 6, "\x18", 0);
					PrintString(phd_winxmax - 48, 3 * font_height + phd_winymin, 6, "\x18", 0);
				}

				if (n != Gameflow->nLevels - 1) {
					PrintString(32, 12 * font_height + phd_winymin, 6, "\x1a", 0);
					PrintString(phd_winxmax - 48, 12 * font_height + phd_winymin, 6, "\x1a", 0);
				}
			}

			y = 2 * font_height;

			for (lp = nFirst; lp < nLevels + nFirst; lp++) {
				y += font_height;
				NGTextSite site(NG_TEXT_SITE_NEW_GAME_LIST);
				PrintString(phd_centerx, y, selection & ((int64_t)1 << (lp - 1)) ? 1 : 2, GetCustomStringForTextID(gfLevelNames[lp]), FF_CENTER);
			}

			flag = (int64_t)1 << (Gameflow->nLevels - 2);
			break;
		case 2:
			if (Gameflow->LoadSaveEnabled) {
				load = DoLoadSave(IN_LOAD);

				if (load >= 0) {
					S_LoadGame(load);
					ret = 2;
					// Reset to the main menu so returning to the title later
					// doesn't resume on the load-game list.
					menu = 0;
					selection = selection_bak;
				}

				break;
			}

			SoundEffect(SFX_LARA_NO, 0, SFX_ALWAYS);
			menu = 0;
			break;
		case 0:
			ShowTitle();
			title_logo_polys = SortCount;
			Chris_Menu = 0;
			{
				// FLEP "Title menu adjustment" and "Add copyright notice under main
				// menu" (log 744). Stock: the screen centre, the first of the four
				// lines at `height - 4 * font_height`.
				const NG_FLEP_EXE_PATCHES *flep = NGFlepExePatches();
				int32_t menu_x = phd_centerx;
				int32_t menu_y = phd_winymax - 4 * font_height;

				if (flep->title_menu_patched) {
					menu_x = flep->title_menu_left * phd_winwidth / 640;
					menu_y = phd_winymax - flep->title_menu_bottom * phd_winymax / 480;
				}

				if (flep->title_copyright[0])
					menu_y -= font_height;

				// 0xC4A200: in the save list's squeezed letters, whose height and place are a fraction of the full ones
				// (0x4A7294: a half in The Jerusalem Project), from ten lines below the screen's edge (log 1300).
				if (trep_extras.title_menu_small) {
					menu_y = phd_winheight + (trep_extras.small_font_factor == 0.75F ? 1 : 10) * font_height;
					small_font = 1;
					small_font_factor = trep_extras.small_font_factor;
				}

				// A fifth entry under "New Game" (AoD Redux "Lara's Home", exe
				// 0x451911 / 0x451B99, log 785): the menu starts one line higher
				// and the bits behind it move up by one.
				const char *extra = flep->title_extra_level ? TrepExtraString(flep->title_extra_string) : NULL;

				// TRNG writes Customize=CUST_SET_TEXT_COLOR's TT_MAIN_MENU_ON / _OFF into these
				// colour operands (zPatchesTomb4.cpp SetTextType). Mists of Avalon's title paints
				// the other entries in its colour 5 (log 1060).
				const int32_t menu_on = NGTextTypeColor(NG_TT_MAIN_MENU_ON, 1);
				const int32_t menu_off = NGTextTypeColor(NG_TT_MAIN_MENU_OFF, 2);
				title_extra_entry = extra != NULL;

				NGTextSite site(NG_TEXT_SITE_MAIN_MENU);
				if (extra) {
					menu_y -= font_height;
					PrintString(menu_x, menu_y, (selection & 1) ? menu_on : menu_off, GetFixedStringForTextID(TXT_New_Game), FF_CENTER);
					PrintString(menu_x, menu_y + 1 * font_height, (selection & 2) ? menu_on : menu_off, extra, FF_CENTER);
					PrintString(menu_x, menu_y + 2 * font_height, (selection & 4) ? menu_on : menu_off, GetFixedStringForTextID(TXT_Load_Game), FF_CENTER);
					PrintString(menu_x, menu_y + 3 * font_height, (selection & 8) ? menu_on : menu_off, GetFixedStringForTextID(TXT_Options), FF_CENTER);
					PrintString(menu_x, menu_y + 4 * font_height, (selection & 16) ? menu_on : menu_off, GetFixedStringForTextID(TXT_Exit), FF_CENTER);
					menu_y += font_height;   // the copyright line's reference
				} else {
				PrintString(menu_x, menu_y, (selection & 1) ? menu_on : menu_off, GetFixedStringForTextID(TXT_New_Game), FF_CENTER);
				PrintString(menu_x, menu_y + 1 * font_height, (selection & 2) ? menu_on : menu_off, GetFixedStringForTextID(TXT_Load_Game), FF_CENTER);
				PrintString(menu_x, menu_y + 2 * font_height, (selection & 4) ? menu_on : menu_off, GetFixedStringForTextID(TXT_Options), FF_CENTER);
				PrintString(menu_x, menu_y + 3 * font_height, (selection & 8) ? menu_on : menu_off, GetFixedStringForTextID(TXT_Exit), FF_CENTER);
				}
				small_font = 0;
				small_font_factor = 0.75F;

				if (flep->title_copyright[0])
					PrintString(phd_centerx, menu_y + 4 * font_height + (font_height >> 1), flep->title_copyright_colour,
					            flep->title_copyright, FF_CENTER);
			}
			flag = title_extra_entry ? 16 : 8;
			break;
		case 3:
			DoOptions();
			break;
	}

	if (menu < 2) {
		if (dbinput & IN_FORWARD) {
			if (selection > 1)
				selection >>= 1;

			SoundEffect(SFX_MENU_CHOOSE, 0, SFX_ALWAYS);
		}

		if (dbinput & IN_BACK) {
			if (selection < flag)
				selection <<= 1;

			SoundEffect(SFX_MENU_CHOOSE, 0, SFX_ALWAYS);
		}
	}

	if (dbinput & IN_DESELECT && menu > 0) {
		menu = 0;
		selection = selection_bak;
		S_SoundStopAllSamples();
		SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);
	}

	if (dbinput & IN_SELECT && !IsKeyPressed(T4P_KEY_LALT) && menu < 2) {
		SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);

		if (!menu) {
			// With the extra entry the line bits are 1 new game, 2 the extra
			// level, 4 load, 8 options, 16 exit (exe stub 0xC43770).
			int32_t action = (int32_t)selection;

			if (title_extra_entry) {
				if (selection == 2) {
					gfLevelComplete = NGFlepExePatches()->title_extra_level;
					ret = 3;
					action = 0;
				} else if (selection > 2)
					action = (int32_t)(selection >> 1);
			}

			if (action > 0 && action <= 8) {
				switch (action) {
					case 1:
						if (Gameflow->PlayAnyLevel || tomb4.cheats) {
							selection_bak = selection;
							menu = 1;
						} else {
							gfLevelComplete = 1;
							ret = 3;
						}

						break;

					case 2:
						GetSaveLoadFiles();
						selection_bak = selection;
						menu = 2;
						break;

					case 3:
					case 5:
					case 6:
					case 7:
						break;

					case 4:
						selection_bak = selection;
						menu = 3;
						break;

					case 8:
						ret = 4;
						break;
				}
			}
		} else if (menu == 1) {
			gfLevelComplete = 0;
			sel = selection;

			while (sel) {
				sel >>= 1;
				gfLevelComplete++;
			}

			ret = 3;
		}
	}

	if (MainThread.ended)
		return 4;

	if (ret) {
		load_or_new = ret;
		title_menu_left = ret == 2 ? 2 : menu;
		goto_level = gfLevelComplete;
		gfLevelComplete = 0;
		ret = 0;
		SetFade(0, 255);
	}

	return ret;
}

void DoTitle(uint8_t Name, uint8_t Audio) {
	SetFade(255, 0);
	num_fmvs = 0;
	fmv_to_play[1] = 0;
	fmv_to_play[0] = 0;
	sgInitialiseHub(1);
	savegame.Level.Timer = 0;
	savegame.Level.Distance = 0;
	savegame.Level.AmmoUsed = 0;
	savegame.Level.AmmoHits = 0;
	savegame.Level.Kills = 0;
	savegame.Level.Secrets = 0;
	savegame.Level.HealthUsed = 0;
	savegame.Game.AmmoHits = 0;
	savegame.Game.Timer = 0;
	savegame.Game.Distance = 0;
	savegame.Game.AmmoUsed = 0;
	savegame.Game.Kills = 0;
	savegame.Game.Secrets = 0;
	savegame.Game.HealthUsed = 0;
	savegame.HaveBikeBooster = 0;
	S_LoadLevelFile(Name);
	NGSwampRoomsAreNotWater(); // TRNG patch 0x94
	NGParticleSystemLevelStart(); // the title level can have level scripts too
	GLOBAL_lastinvitem = -1;
	InitSpotCamSequences();
	title_controls_locked_out = 0;
	InitialiseFXArray(true);
	InitialiseLOTarray(true);
	SetDistanceFogColor(gfDistanceFog.r, gfDistanceFog.g, gfDistanceFog.b);
	ClearFXFogBulbs();
	InitialisePickUpDisplay();
	//empty func call here
	SOUND_Stop();
	S_CDPlay(Audio, 1);
	IsAtmospherePlaying = false;
	S_SetReverbType(1);
	ResetTitleLogoFade(); // FLEP "Title logo fade in": its hook at 0x45153D
	TrepTitleReset();
	InitialiseCamera();

	// Classic tomb4 pre-menu loading screen: with the title level now loaded and
	// set up (so the present pipeline is ready, unlike at engine boot), show the
	// root load.bmp for ~1s before the main menu appears. Only on the first
	// (startup) title load - not on every return to the menu from a level.
	{
		static bool shown_boot_load_screen = false;
		if (!shown_boot_load_screen) {
			shown_boot_load_screen = true;
			NGShowLoadBmpScreen(T4P_GETENV("T4P_DEBUG_BOOT_SCREEN_MS") ? (uint32_t)atoi(T4P_GETENV("T4P_DEBUG_BOOT_SCREEN_MS")) : 1000);
		}
	}

	// T4Plus
	T4PlusTomoWeatherClear();   // effects.bin +0x4721: the title clears the weather
	TrepStateResetAtTitle();    // TREP's block: one-shots, bar, weather (exe 0x4514AB, log 785)
	T4PlusLevelReset();
	T4PlusEnterLevel(gfCurrentLevel, true);

	// T4P_DEBUG_CREDITS=<lines>: roll the credits on the title (log 785).
	if (T4P_GETENV("T4P_DEBUG_CREDITS"))
		bDoCredits = 1;

	// The credits run over three cutscenes of cutseq.pak (28..30). A game that
	// ships no cutseq.pak - nearly every custom game - would read through a
	// NULL pointer there (the exe too); it gets the title flyby under its
	// credits instead (log 785).
	const bool credit_cutscenes = bDoCredits && cutseqpakPtr;

	// A hand patch (log 784, Quest of Gold and AoD Redux 0x45154A) starts the
	// title flyby before the credits test, so it runs under the credits too.
	if (!credit_cutscenes || NGFlepExePatches()->credits_title_flyby) {
		InitialiseSpotCam(1);
		ScreenFadedOut = 0;
		ScreenFade = 0;
		dScreenFade = 0;
		ScreenFadeBack = 0;
		ScreenFadeSpeed = 8;
		ScreenFading = 0;
	}

	if (bDoCredits) {
		if (credit_cutscenes) {
			cutseq_num = 28;
			SetFadeClip(32, 1);
			ScreenFadedOut = 1;
			ScreenFade = 255;
			dScreenFade = 255;
		}

		S_CDPlay(NGFlepExePatches()->credits_track, 1);
	}

	MOD_LEVEL_ENVIRONMENT_INFO *environment_info = get_game_mod_level_environment_info(gfCurrentLevel);

	LevelFogStart = (float)environment_info->fog_start_range;
	LevelFogEnd = (float)environment_info->fog_end_range;

	ClipRange = (float)environment_info->far_view;

	MOD_GLOBAL_INFO *global_info  = get_game_mod_global_info();

	bUseSpotCam = 1;
	if (!global_info->show_lara_in_title)
		lara_item->mesh_bits = 0;
	gfGameMode = GF_GAME_MODE_TITLE;
	gfLevelComplete = 0;
	nFrames = 2;
	gfStatus = ControlPhase(2, 0);
	JustLoaded = false;

	while (!gfStatus) {
		S_AudioUpdate();

		S_InitialisePolyList();
		gfStatus = TitleOptions();	//originally inlined

		if (gfStatus)
			break;

		handle_cutseq_triggering(Name);
		nFrames = DrawPhaseGame();
		NGFmvOutGame();   // the title's video (log 1268)
		gfStatus = ControlPhase(nFrames, 0);
	}

	S_SoundStopAllSamples();
	S_CDStop();
	NGFlepVertexShaderLevelEnd();   // 0x451C92 / 0x45202C
	bUseSpotCam = 0;
	bDisableLaraControl = 0;

	if (!get_game_mod_global_info()->tr_level_editor && !get_game_mod_global_info()->tr_times_exclusive) {
		if (gfLevelComplete == 1 && gfStatus != 2)
			PlayFmvNow(12);
	}

	if (gfStatus != 4)
		RenderLoadPic(GFNextLevel(true));

	input = 0;
}

const char *GFVideoExtension() {
	// Five bytes for each extension, the zero included, if the script's author left room for it.
	static char extension[6];
	if (gfExtensions)
		memcpy(extension, gfExtensions + 0x19, 5);
	return extension;
}

void LoadGameflow() {
	STRINGHEADER sh;
	uint8_t* n;
	char* s;
	char* d;
	int32_t l;
	int32_t end;

	s = 0;
	size_t gameflow_len = T4PLoadFileAtRelativePath("SCRIPT.DAT", &s);
	if (gameflow_len == 0) {
		platform_fatal_error("Failed to load SCRIPT.DAT");
		return;
	}

	NGScriptInit(s, gameflow_len - (sizeof(uint32_t) * 2), gameflow_len);

	gfScriptFile = (uint8_t*)s;

	Gameflow = (GAMEFLOW*)s;

	// The per-level tables hold MOD_LEVEL_COUNT levels (T4PLevelTable, log 1050).
	if (Gameflow->nLevels > MOD_LEVEL_COUNT)
		Log(1, "The script has %d entries; the port keeps script and manifest settings for the first %d - the levels past them run without "
		    "(the original engine runs no script with more than 44).", (int32_t)Gameflow->nLevels, MOD_LEVEL_COUNT);

	s += sizeof(GAMEFLOW);

	gfExtensions = s;	//"[PCExtensions]"
	s += 40;

	gfFilenameOffset = (uint16_t*)s;
	s += sizeof(uint16_t) * Gameflow->nFileNames;

	gfFilenameWad = s;
	s += Gameflow->FileNameLen;

	gfScriptOffset = (uint16_t*)s;
	s += sizeof(uint16_t) * Gameflow->nLevels;

	gfScriptWad = (uint8_t*)s;
	s += Gameflow->ScriptLen;

	size_t language_len = 0;
	for (l = 0; l < LANGUAGE_COUNT; l++) {
		d = 0;
		language_len = T4PLoadFileAtRelativePath(s, &d);
		if (language_len > 0)
			break;

		s += strlen(s) + 1;
	}

	if (language_len == 0) {
		platform_fatal_error("Failed to load language file.");
		return;
	}

	// TEMP DEBUG (PSX-string-table repro): scan the WHOLE language file for
	// every NGLE_END_SIGNATURE occurrence, not just the one
	// NGReadNGExtraStrings finds by walking backward from EOF - looking for
	// a second, earlier NGLE block (e.g. a genuinely separate PSX-strings
	// table) that the single backward-walk never visits.
	if (T4P_GETENV("T4P_DEBUG_LANGUAGE_FILE_SCAN")) {
		const uint8_t* buf = (const uint8_t*)d;
		for (size_t p = 0; p + 4 <= language_len; p++) {
			uint32_t v = buf[p] | (buf[p + 1] << 8) | (buf[p + 2] << 16) | ((uint32_t)buf[p + 3] << 24);
			if (v == NGLE_END_SIGNATURE) {
				uint32_t footer_offset = 0;
				if (p + 8 <= language_len) {
					footer_offset = buf[p + 4] | (buf[p + 5] << 8) | (buf[p + 6] << 16) | ((uint32_t)buf[p + 7] << 24);
				}
				size_t header_pos = p - footer_offset;
				uint16_t header_ident = 0xffff, block_len = 0, block_type = 0, string_count = 0;
				if (header_pos + 8 <= language_len) {
					header_ident = buf[header_pos] | (buf[header_pos + 1] << 8);
					block_len = buf[header_pos + 2] | (buf[header_pos + 3] << 8);
					block_type = buf[header_pos + 4] | (buf[header_pos + 5] << 8);
					string_count = buf[header_pos + 6] | (buf[header_pos + 7] << 8);
				}
				fprintf(stderr, "LANGUAGE_FILE_SCAN: footer_at=%zu footer_offset=%u header_pos=%zu header_ident=%#06x block_len=%u block_type=%#06x string_count=%u\n",
				        p, footer_offset, header_pos, header_ident, block_len, block_type, string_count);
			}
		}
		fflush(stderr);
	}

	NGReadNGExtraStrings((char*)d, language_len - (sizeof(uint32_t) * 2), language_len);

	gfStringOffset = (uint16_t*)d;
	gfLanguageFile = (uint8_t*)d;
	Gameflow->Language = l;

	int32_t NumberOfStrings = TXT_NUM_STRINGS;
	if (!get_game_mod_global_info()->tr_level_editor) {
		NumberOfStrings -= 1;
	}
	if (!get_game_mod_global_info()->tr_times_exclusive) {
		NumberOfStrings -= 3;
	}

	memcpy(&sh, gfStringOffset, sizeof(STRINGHEADER));

	// TRNG's real GetString() (confirmed via the TRNG SDK source, trng.cpp)
	// treats "PC string" and "PSX string" (flip effects 208/207) as indexing
	// into this SAME combined gfStringOffset[]/gfStringWad table as the
	// standard strings (GetCustomStringForTextID) - NOT ng_strings[], which
	// only flip 64/203/363/etc use. NumberOfStrings above already equals
	// sh.nStrings+sh.nPSXStrings+sh.nPCStrings (confirmed: 204+96+59=359 for
	// Movement At The Monastery), i.e. gfStringOffset[] is genuinely ONE
	// array covering all three ranges back-to-back: [0, sh.nStrings) is
	// standard, [sh.nStrings, sh.nStrings+sh.nPSXStrings) is PSX,
	// [sh.nStrings+sh.nPSXStrings, NumberOfStrings) is PC. Flip 207/208's own
	// string-id parameter is relative to the start of ITS OWN range, so
	// gfNumStandardStrings/gfNumPSXStrings below let NGShowSubtitle add the
	// right base before indexing - confirmed empirically: id 31 relative to
	// the PSX range (i.e. absolute id 204+31=235) is genuinely "There is
	// still so much to uncover and learn, will you help us?", verbatim from
	// Movement At The Monastery's own letter.
	gfNumStandardStrings = sh.nStrings;
	gfNumPSXStrings = sh.nPSXStrings;
	gfNumStrings = NumberOfStrings;

	// The source and destination ranges overlap (in-place shift over the
	// header), so these must be memmove: overlapping memcpy is undefined
	// behaviour and corrupts the string table on macOS/arm64.
	memmove(gfStringOffset, gfStringOffset + (sizeof(STRINGHEADER) / sizeof(uint16_t)), NumberOfStrings * sizeof(uint16_t));

	gfStringWad = (char*)(gfStringOffset + NumberOfStrings);

	memmove(gfStringOffset + NumberOfStrings,
	        gfStringOffset + NumberOfStrings + (sizeof(STRINGHEADER) / sizeof(uint16_t)),
	        sh.StringWadLen + sh.PCStringWadLen + sh.PSXStringWadLen);

	// This de-XORs each string using the NEXT string's offset to find its
	// own length/end. The very last string has no "next" entry in
	// gfStringOffset[] to delta against - stopping the loop at
	// NumberOfStrings - 1 left it permanently un-decrypted (still raw
	// ciphertext, with no real NUL terminator to bound a read of it either,
	// since the plaintext NUL that would normally end up there via the XOR
	// never gets produced). Use the wad's own total byte length as that
	// last string's implicit "next offset" instead of skipping it.
	int32_t total_wad_len = sh.StringWadLen + sh.PCStringWadLen + sh.PSXStringWadLen;
	for (int32_t i = 0; i < NumberOfStrings; i++) {
		s = &gfStringWad[gfStringOffset[i]];
		d = (i + 1 < NumberOfStrings) ? &gfStringWad[gfStringOffset[i + 1]] : &gfStringWad[total_wad_len];
		l = int32_t(d - s - 1);

		for (int32_t j = 0; j < l; j++) {
			s[j] ^= 0xA5;
		}
	}

	uint32_t detected_level_count = 0;

	for (int32_t i = 0; i < Gameflow->nLevels; i++) {
		end = 0;
		n = &gfScriptWad[gfScriptOffset[i]];

		while (!end) {
			switch (*n++) {
				case CMD_FMV:
				case CMD_PLAYCUT:
				case CMD_CUT1:
				case CMD_CUT2:
				case CMD_CUT3:
				case CMD_CUT4:
				case CMD_UVROT:
				case CMD_LEGEND:
				case CMD_ANIMATINGMIP:
				case CMD_RESETHUB:
					n++;
					break;

				case CMD_FOG:
					n += 3;
					break;

				case CMD_TITLE:
					gfLevelFilenames[i] = *(n + 2);
					detected_level_count++;
					n += 4;
					break;
				case CMD_LAYER1:
				case CMD_LAYER2:
					n += 4;
					break;

				case CMD_MIRROR:
					n += 5;
					break;

				case CMD_LENSFLARE:
					n += 9;
					break;

				case CMD_CAMERA:
					n += 25;
					break;

				case CMD_LEVEL: {
					uint16_t level_flags = *(n + 1) | (*(n + 2) << 8);

					gfLevelNames[i] = *n;
					if (!(level_flags & GF_NOLEVEL))
						gfLevelFilenames[i] = *(n + 3);
					else
						gfLevelFilenames[i] = -1;

					detected_level_count++;
					n += 5;
					break;
				}
				case CMD_ENDSEQ:
					end = 1;
					break;

				default:
					// A CORRECTION of the original (log 1161): the exe's scan (0x450D13) steps over every other tag by
					// three bytes, the inventory items' tags (Key=, Puzzle=, Pickup=, Examine= and their combos, 0x93-0xD9)
					// included, which are fifteen - so a byte 0x80-0x92 at their 4th, 7th, 10th or 13th byte (an angle
					// of 0x8000, say) is taken for a tag, and the level's name or file can be read from the wrong place.
					// TRNG made the same correction in 2020 (`Patch_ParsingScriptTags`, Paolone's source
					// ListTr4Patch.cpp: 15 bytes from 0x93 to 0xD9), in no build an installed game ships; no installed
					// script has such a byte (2 812 item tags), so no game reads differently. docs/deliberate-deviations.md.
					if (n[-1] >= CMD_KEY1 && n[-1] <= CMD_PICKUPCOMBO4_2)
						n += 14;
					else
						n += 2;
					break;
			}
		}
		s = (char *)n;
	}

	NGPreloadAllLevelInfo(detected_level_count);
	NGReadNGGameflowInfo((char*)gfScriptFile, gameflow_len - (sizeof(uint32_t) * 2), gameflow_len);
}

// tomb4.exe's credits table has 71 rows (`mov ebp,47h` at 0x4520D8); the rows
// of CreditsTable behind them are the port's own block.
#define STOCK_CREDIT_ROWS 71

int32_t DoCredits() {
	const char* s;
	static uint32_t StartPos = 0;
	static int32_t init = 0;
	int32_t y, num_drawn;

	// The game's own text when its exe was read (log 785: AoD Redux has 35
	// rows of its own), then the port's block. The loop bound used to be
	// `sizeof(CreditsTable) / 4` - the size of a 32-bit pointer - so on this
	// build it ran over twice the table and printed whatever lies behind it
	// once the real rows had scrolled past.
	const NG_FLEP_EXE_PATCHES* flep = NGFlepExePatches();
	const int32_t table_rows = (int32_t)(sizeof(CreditsTable) / sizeof(CreditsTable[0]));
	const int32_t game_rows = flep->credits_rows > 0 ? flep->credits_rows : STOCK_CREDIT_ROWS;
	const int32_t total_rows = game_rows + (table_rows - STOCK_CREDIT_ROWS);

	num_drawn = 0;

	if (!init) {
		StartPos = font_height + phd_winheight;
		init = 1;

		// T4P_DEBUG_CREDITS=<lines> starts that many text lines further on.
		if (const char* dbg = T4P_GETENV("T4P_DEBUG_CREDITS"))
			StartPos -= atoi(dbg) * font_height;
	}

	y = StartPos;

	for (int32_t i = 0; i < total_rows; i++) {
		// `own` is the row's index in CreditsTable for the port's block, -1 for
		// a row out of the game's exe.
		int32_t own = -1;

		if (i >= game_rows)
			own = STOCK_CREDIT_ROWS + (i - game_rows);
		else if (flep->credits_rows <= 0)
			own = i;

		s = own >= 0 ? CreditsTable[own] : flep->credits_text[i];

		if (y < font_height + phd_winheight + 1 && y > -font_height) {
			if (*s == '%') {
				int32_t group = atoi(s + 1);

				if (group >= 0 && group < (int32_t)(sizeof(CreditGroups) / sizeof(CreditGroups[0])))
					PrintString(phd_winwidth >> 1, y, 6, GetFixedStringForTextID(CreditGroups[group]), trep_extras.credits_left && own < 0 ? 0 : FF_CENTER);
			} else if (*s == '0') {
				// The exe (0x452134) leaves a second empty line for a "0" row;
				// the built-in table uses "0" for its single empty lines.
				if (own < 0)
					y += font_height;
			} else if (*s)
				PrintString(phd_winwidth >> 1, y, 2 + (own == 72 || own == 76 ? 4 : 0), s, trep_extras.credits_left && own < 0 ? 0 : FF_CENTER);

			num_drawn++;
		}

		y += font_height;
	}

	StartPos--;

	if (!num_drawn)
		init = 0;

	return num_drawn;
}

#pragma once
#include "../global/types.h"
#include <string>
#include <vector>

// Real TrueType text rendering, used as the preferred renderer for TRNG's
// NG-extra narration/subtitle text (flip effects 64/67/203/204/363/364,
// see gameflow.cpp's ng_subtitle_slots/ng_extra_legend_string_id) - the original
// engine renders this specific text via genuine Windows/GDI TrueType font
// support (confirmed by this level's own WindowsFont/ColorRGB NG script
// data), not the classic fixed bitmap font every other UI element in this
// engine still uses. Deliberately scoped to ONLY that one call site - see
// trng_ttf_font.cpp's file comment for what's intentionally out of scope.

// Idempotent - locates and bakes a system-installed TrueType font on first
// call. Safe to call repeatedly / call proactively to avoid a first-use
// hitch; no other call site is required to call this before using
// NGPrintTrueTypeString (it self-initializes on first use).
void NGInitTrueTypeFont();

// True only if a system font was found and baked successfully. Callers
// don't need to check this directly - NGPrintTrueTypeString already
// returns false in that case - but it's exposed for diagnostics.
bool NGTrueTypeFontAvailable();

// Low bits (0x0001-0x0FFF) are free in the engine's FF_ namespace (classic
// bitmap-font flags only occupy 0x1000/0x2000/0x4000/0x8000) - used here for
// a flag that's meaningless to the classic font but real for this renderer.
//
// By default y is the TOP of the text, matching PrintStringScaled/CHARDEF's
// y_offset-from-top convention, so this is a drop-in replacement for callers
// already computing x/y for PrintStringScaled. Set NG_TTF_FLAG_BASELINE_Y
// when the caller's y is already a baseline (e.g. a PARAM_PRINT_TEXT
// record's own Y_Position field, which the TRNG manual confirms is the
// character baseline, not the top) to skip the top->baseline ascent shift.
#define NG_TTF_FLAG_BASELINE_Y 0x0001

// PrintString-shaped API, but rgb_color is a real 24-bit color (0x00RRGGBB)
// rather than a FontShades palette index, and pixel_size is the requested
// glyph em-height in current actual screen pixels (already
// resolution-adjusted by the caller).
//
// string may contain embedded '\n' (multi-line, same "\n\n = fixed blank
// line, else tight-fit to next line" semantics as PrintStringScaled).
// flags honors FF_CENTER/FF_RJUSTIFY (global/types.h) and
// NG_TTF_FLAG_BASELINE_Y (above) - every other bit is a
// classic-bitmap-font-specific hack and is ignored here.
//
// Returns false (draws nothing) if the font isn't available, or if the
// string contains any byte outside the baked ASCII 32-126 range (no
// accented-character support this pass) - callers should treat false as
// "fall back to the classic renderer for this string":
//     if (!NGPrintTrueTypeString(x, y, color, size, str, flags))
//         PrintStringScaled(x, y, palette_col, str, flags, sw, sh);
bool NGPrintTrueTypeString(int32_t x, int32_t y, uint32_t rgb_color, int32_t pixel_size, const char* string, uint16_t flags);

// The same test NGPrintTrueTypeString applies internally to decide the above,
// exposed so a diagnostic can ask "which of this level's strings cannot use the
// TrueType font, and because of which byte?" without printing each one first.
// The out-parameters report the first offending byte and its offset.
bool NGStringFitsTrueTypeFont(const char* s, int32_t *out_offending_byte = nullptr, int32_t *out_offset = nullptr);

// One-shot styling for the NEXT NGPrintTrueTypeString call (consumed and reset
// by it). bold/italic approximate GDI's WFF_BOLD/WFF_ITALIC (double-draw /
// quad shear); gradient+outline reproduce the classic bitmap-font narration
// look (FontShades vertical fade + the outline MatM bakes into its font page);
// z_bias > 0 sorts the whole call BEHIND other text at the same depth - used
// for the WTEXT drop shadow.
void NGSetTrueTypeStyle(bool bold, bool italic, bool gradient, bool outline, float z_bias = 0.0F);

// One-shot WIDTH-ONLY multiplier for the next string, on top of whatever
// WidthStretch() gives it. Armed for FT_SIZE_MICRO_CHAR, which the TRNG manual
// describes as "Micro Characters, always squared of 'keypad' type" - a SQUARE
// glyph cell, i.e. GDI asked for lfWidth = lfHeight rather than the usual
// lfHeight * 0.375 * W/H. See NGMicroCharWidthFactor().
void NGSetTrueTypeWidthFactor(float factor);

// A STANDING multiplier on the width of GDI (WindowsFont) text - drawing and
// measuring - until set back to 1.0: TRNG's lfWidth x 0.833 while a diary with
// PL_FIX_WIDE_SCREEN is drawn on a screen wider than 1.4 (log 972). Narration
// and the classic font are not GDI text and never take it.
void NGSetTrueTypeWindowsFontWidthScale(float scale);

// One-shot QUARTER TURN for the next NGPrintTrueTypeString call: +1 turns the
// whole string 90 degrees clockwise, -1 counter-clockwise, 0 leaves it upright.
// The turn is about the call's own (x, y) - the top-left corner of the text's
// first cell, as GDI's TA_TOP|TA_LEFT reference point turns with an escapement:
// clockwise text runs DOWN from the point and lies to its LEFT, counter-
// clockwise text runs UP and lies to its RIGHT. Every pass of the call (bold,
// outline, italic shear, the lines after a '\n') turns about that one point.
// A caller turning a WFF_SHADOW pre-pass arms it again for that call, at its
// own offset point - TRNG's TextOut shadow moves in SCREEN space.
void NGSetTrueTypeQuarterTurn(int32_t turn);

// The turn a WindowsFont record's flags ask for: WFF_ROTATE_90 +1,
// WFF_ROTATE_INV_90 -1, both bits -1 (CreaWindowsFont's second test overwrites
// the first), neither 0.
int32_t NGWindowsFontQuarterTurn(uint16_t wff_flags);

// The factor that squaring the cell implies: 1 / (0.375 * W/H). 1.5 at 16:9,
// 2.0 at 4:3. Shared by both renderers so the classic path applies the same
// rule.
float NGMicroCharWidthFactor();

// Advance width in pixels that NGPrintTrueTypeString would use for `string` at
// `pixel_size`, measuring up to the first '\n'. 0 if the font is unavailable.
//
// Measures with the face the currently-armed one-shot style would draw with,
// and does NOT consume that style - so the usage is: set the style, measure,
// then draw. Faces have different advances, so laying anything out from a width
// measured under a different face silently mis-sizes it.
int32_t NGMeasureTrueTypeString(const char *string, int32_t pixel_size);

// The distance from one line to the next that NGPrintTrueTypeString uses at
// `pixel_size` with the currently-armed face: cell height plus the face's line
// gap - GDI's tmHeight + tmExternalLeading, which is what TRNG's DrawText calls
// advance by (their format word has DT_EXTERNALLEADING). Does not consume the
// armed style. `pixel_size` itself when no font is available.
float NGTrueTypeLineAdvance(int32_t pixel_size);

// One-shot: declares that the NEXT NGPrintTrueTypeString/NGMeasureTrueTypeString
// draws text that comes from a `WindowsFont=` record. Such text is GDI text in
// the original, so it gets GDI's HORIZONTAL STRETCH - TRNG asks for
// `lfWidth = (size/2) * W/1024` beside `lfHeight = size * H/768`, which widens
// every glyph by `(W/H) * 0.375 * cell_em / xAvgCharWidth_em` (1.27x at 4:3,
// 1.69x at 16:9 for Arial).
//
// **Text with no WindowsFont record behind it must NOT set this.** Narration and
// subtitles are drawn by the original with the CLASSIC bitmap font - this
// renderer only substitutes for it, and the size it is given is derived from the
// classic font's metrics - so stretching them is wrong twice over and pushes
// long lines off the screen (Movement at the Monastery's intro, 2026-09-06).
// The same goes for the pickup caption, the credits scroll and plugin panels.
//
// NGSetTrueTypeWindowsFontFace implies this, so a caller that arms a face need
// not call it as well; the diary calls it directly because it takes its SIZE
// from a record without arming that record's face.
void NGSetTrueTypeWindowsFontMetrics();

// The face a WindowsFont record's name string asks for. TRNG 1.3.0.7's
// ScompattaNomeFont (DLL 0x1006c983, called by the WindowsFont reader at
// 0x100723a8) lets the name carry a character set, "CharSet:FaceName" (the
// manual's example is "128:Arial"): the text before the FIRST ':' is read with
// sscanf("%d") into LOGFONT.lfCharSet - 0 when it holds no number - and the
// face is everything after that ':'. A name without ':' is the face itself,
// character set 0. Returns NULL for NULL. NGSetTrueTypeWindowsFontFace applies
// it, so callers hand that the name string as it is (log 1219).
const char *NGWindowsFontFaceName(const char *name, int32_t *out_charset = nullptr);

// Whether a WindowsFont record's text is bold. CreaWindowsFont (DLL 1.3.0.7
// 0x10023441 / 0x10023458 / 0x1002346f) sets the LOGFONT weight to 700 for
// WFF_BOLD, 800 for WFF_ULTRA_BOLD and then 300 for WFF_LIGHT: LIGHT is tested last
// and wins over both. Weight 300 asks the mapper for a lighter face, and a GDI
// family (regular, bold, italic, bold italic) holds none - Windows names its
// light weights as families of their own ("Segoe UI Light") - so the regular
// face is drawn; GDI makes a face bolder, never thinner. LIGHT therefore draws
// exactly as no weight flag does. The port draws BOLD and ULTRA_BOLD with its
// one faux bold. Every WindowsFont print takes its bold from here (log 1219;
// the savegame panel used to test WFF_BOLD alone).
bool NGWindowsFontBold(uint16_t wff_flags);

// One-shot face selection for the NEXT NGPrintTrueTypeString call, modelling
// what GDI's font mapper would have picked for a WindowsFont record.
// face_name is the record's resolved face string (NULL/"" if it names nothing)
// and wff_flags its WFF_ flags.
//
// The only flag that changes anything here is WFF_FORCE_FIXED_PITCH, and it is
// NOT a metrics override - lfPitchAndFamily is an input to the MAPPER. A face
// name that is installed wins on the name match and keeps its own proportional
// advances; the pitch request only decides which substitute is chosen when the
// name resolves to nothing, where it selects a monospaced face.
//
// MatM's card is the worked example and shows the rule in both directions:
// font 1 names "Verdana" and sets FIXED_PITCH, and the walkthrough's
// "Movement" is PROPORTIONAL Verdana bold (log 558's silhouette test); font 2
// names "Maiandra GD", also with FIXED_PITCH - an Office face the walkthrough's
// machine lacked, so its "At The Monastery" got the monospaced substitute and
// the wide even spacing that goes with it. (Until log 1219 the port read these
// names 3 strings early - "Maiandra GD" and "Load" - and the old text of this
// comment was built on that.)
//
// Since log 1219 it also takes the face out of a "CharSet:FaceName" name
// (NGWindowsFontFaceName; a character set other than 0 or 1 is logged once and
// drawn as Windows-1252), and arms WFF_UNDERLINE: TRNG's CreaWindowsFont sets
// lfUnderline, and GDI then underlines every line it draws with the font - the
// shadow pass in the shadow's colour - at the face's own underline position
// and thickness.
//
// Since log 1324 a character set other than those two, WFF_UNICODE, WFF_UTF8 and
// WFF_FROM_RIGHT_TO_LEFT are drawn: hand the text through NGWindowsFontText (or
// NGWindowsFontRecordText) first - specific/trng_unicode_text.h.
void NGSetTrueTypeWindowsFontFace(const char *face_name, uint16_t wff_flags);

// The one-shot styles armed for the next print, set aside and put back: for a print that
// comes in between.
struct NGTrueTypeStyle {
	bool bold, italic, gradient, outline, fixed_pitch, windows_font, underline, right_to_left;
	int32_t requested_face, charset, quarter_turn;
	float width_factor, z_bias;
};
NGTrueTypeStyle NGSaveTrueTypeStyle();
void NGRestoreTrueTypeStyle(const NGTrueTypeStyle &s);

// GDI's horizontal stretch (WidthStretch in trng_ttf_font.cpp) for a face with this
// average character width and cell height, both in em; 1.0 for a face without one.
float NGWindowsFontWidthStretch(float avg_width_em, float cell_em);

// Display lines of a MARKED text (trng_unicode_text.h) in the armed style, no wider than
// `width_px`; each has the mark. Does not consume the style, like the measure.
std::vector<std::string> NGWrapTrueTypeUnicodeText(const char *marked, int32_t width_px, int32_t pixel_size);

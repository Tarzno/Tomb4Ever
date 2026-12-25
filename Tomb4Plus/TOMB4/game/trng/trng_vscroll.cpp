#include "../../tomb4/pch.h"
#include "trng_vscroll.h"

#include "trng.h"
#include "trng_script_parser.h"
#include "trng_extra_state.h"
#include "../text.h"
#include "../gameflow.h"
#include "../../specific/3dmath.h"
#include "../../specific/trng_ttf_font.h"
#include "../../specific/input.h"
#include "../spotcam.h"     // bUseSpotCam / bDisableLaraControl - see ScrollIsPresentation
#include "../deltapak.h"    // GLOBAL_playing_cutseq
#include "../control.h"     // GlobalCounter (the T4P_DEBUG_VSCROLL trace)

// See trng_vscroll.h for what this is and where the level uses it.

namespace {

// Speed codes 0-4 are the manual's "Abs." speeds and 5-9 its "Prop." ones; the
// SDK header names the five values SPEED_NORMAL_30_FPS, SPEED_SLOW_15_FPS,
// SPEED_VERY_SLOW_10_FPS, SPEED_FAST_60_FPS and SPEED_VERY_FAST_90_FPS (the
// "fps" are nominal). TRNG's rule, followed exactly since log 955 (the port's
// decision), read in the 1.3.0.7 DLL - flipeffect 201 at 0x100a25fa..0x100a2678,
// 205 at 0x100a2c28..0x100a2c95:
//   * the code indexes the table below, code - 5 for a code above 4;
//   * an "Abs." code is that many PIXELS PER FRAME at any window size;
//   * a "Prop." code is the value x window height / 768 (0x100757ac with
//     768.0), rounded by 0x1009b60d (RoundScrollSpeed);
//   * the record's y loses the speed in each draw (0x100bec16).
// So an absolute scroll reads slower in a bigger window, as in the original.
// Until log 955 the port scaled every code by the window height (39 / 20 / 8 /
// 78 / 117 thousandths of the height a second, and dropped the remainder of
// rate / 30, so 30 / 20 / 8 / 60 / 90 ran).
const float SCROLL_SPEED_PX_PER_FRAME[5] = {
	1.0f,   // SPEED_NORMAL_30_FPS
	0.5f,   // SPEED_SLOW_15_FPS
	0.2f,   // SPEED_VERY_SLOW_10_FPS
	2.0f,   // SPEED_FAST_60_FPS
	3.0f,   // SPEED_VERY_FAST_90_FPS
};

// TRNG's rounding of a proportional speed (DLL 0x1009b60d): the whole part
// (truncated, _ftol) plus 0, 0.1, 0.2, 0.5 or 1 by the fraction's band
// (constants 0x1014a0c8..0x1014a0d8). At 1080 pixels high the five codes come
// out 1.5 / 0.5 / 0.2 / 3.0 / 4.2 pixels a frame.
float RoundScrollSpeed(float speed) {
	const int32_t whole = (int32_t)speed;
	const float fraction = speed - (float)whole;
	if (fraction < 0.1f) {
		return (float)whole;
	}
	if (fraction < 0.2f) {
		return (float)whole + 0.1f;
	}
	if (fraction < 0.4f) {
		return (float)whole + 0.2f;
	}
	if (fraction < 0.8f) {
		return (float)whole + 0.5f;
	}
	return (float)(whole + 1);
}

// Pixels a frame for a speed code of 0..9 at the current window height.
float ScrollSpeedPx(uint8_t speed_code) {
	const bool proportional = speed_code > 4;
	float speed = SCROLL_SPEED_PX_PER_FRAME[proportional ? speed_code - 5 : speed_code];
	if (proportional) {
		// x87: height / 768.0 * speed in extended precision, stored as a float.
		speed = RoundScrollSpeed((float)((double)phd_winheight / 768.0 * (double)speed));
	}
	return speed;
}

// Text height and line spacing as thousandths of screen height.
// Measured off the reference frame: its 26-line note spans y=40..1075 of a
// 1136-tall image, i.e. 41.4 px per line = 36 permille, with a cap height of
// about 26 px (em ~ 32 permille). Both PARAM_PRINT_TEXT records this level uses
// for scrolling text carry FT_SIZE_ATOMIC_CHAR (0x0800) and no size modifier,
// so there is one natural size rather than a per-record scale to honour.
const int32_t VSCROLL_TEXT_HEIGHT_PERMILLE = 34;
const int32_t VSCROLL_LINE_SPACING_PERMILLE = 37;

const uint32_t VSCROLL_DEFAULT_RGB = 0x00E0B040; // CL_GOLD, the level's usual note colour
const int32_t VSCROLL_DEFAULT_X_PERMILLE = 20;

// Shade slot 2 is the level's own main font colour (InitFont fills it from
// game_mod_config's main_font_main_color), which is the right "no colour was
// asked for" default for the classic renderer.
const uint8_t VSCROLL_DEFAULT_COLOR_INDEX = 2;

// Is this scroll a PRESENTATION sequence (a credits roll) rather than a note
// the player reads during play?
//
// It decides which font the block gets, and that is a DECISION of the port's rather than
// an engine fact: the credits roll is drawn faithfully, with the
// level's classic sprite font, because it is being compared against the
// original side by side; in-game notes keep the smooth TrueType face, which is
// the standing readability decision for text read during play.
//
// The test is "the player had no control when the block started", captured once
// at start so it cannot flicker mid-scroll. A credits roll runs over a spotcam
// or cutscene with control taken away - TRBiohazard's credits level sets
// bUseSpotCam on its first frame and never clears it - while a note is
// triggered by a player who is walking around.
bool ScrollIsPresentation() {
	return bUseSpotCam != 0 || bDisableLaraControl != 0 || GLOBAL_playing_cutseq != 0;
}

struct VScrollState {
	bool active = false;
	uint16_t string_id = 0;
	const char* text = NULL;
	int32_t line_count = 0;
	uint32_t rgb = VSCROLL_DEFAULT_RGB;
	int32_t x_permille = VSCROLL_DEFAULT_X_PERMILLE;
	// FF_CENTER / FF_RJUSTIFY / 0 - the horizontal half of flipeffect 66's FT_
	// alignment preset. Both renderers honour these same flags.
	uint16_t print_flags = 0;
	// The CL_ constant as the level's own SHADE-PALETTE INDEX, which is what
	// the classic renderer wants - see DrawOneScroll.
	uint8_t color_index = VSCROLL_DEFAULT_COLOR_INDEX;
	// Draw this block with the classic sprite font instead of the TrueType
	// face - see ScrollIsPresentation.
	bool classic_font = false;
	// Line pitch, in thousandths of screen height. PER SCROLL because the two
	// renderers space their lines differently - see ClassicLineStepPermille.
	int32_t line_step_permille = VSCROLL_LINE_SPACING_PERMILLE;
	// Classic only: the whole block's height as PrintString lays it out (TRNG's
	// newline rule - an empty line is an 'o' tall), in thousandths of screen
	// height. 0 = use line_count * line_step_permille (the TrueType path).
	int32_t classic_block_permille = 0;
	// Flipeffect 201 in a TRNG game: the print size byte the scroll captured
	// when it started (DLL 0x100a2580 copies [0x1037b657] into the record, the
	// drawer 0x100bec86 prints with it) - the size a flipeffect-64 line has,
	// not the menu size PrintString carries. -1 = the old PrintString path
	// (formatted scrolls, games that are not TRNG). Classic font only: the
	// TrueType stand-in keeps its one calibrated size. Log 812.
	int32_t size_byte = -1;
	// Classic only, TRNG games: a scroll does not start at the bottom edge but
	// 2 x `bottom` below it (flipeffects 201 and 205 add twice the string's
	// GetStringLength `bottom` to the record's y, DLL 0x100a26f9 / 0x100a2d4a),
	// and its last row counts as visible when that row's y + `bottom` is on
	// screen (PrintString's own test, 0x100d7791..0x100d77b3). Without the
	// lead a ONE-LINE block reported "last row visible" after rising only
	// `bottom` pixels, and the next block of a credits chain was printed on
	// top of it - TRBiohazard's "Levels & Story by" under its names (log 813).
	// In thousandths of screen height; 0 = none.
	int32_t classic_lead_permille = 0;
	// From the first line's baseline to the LAST line's, in thousandths of
	// screen height - what the "complete" test needs (see NGUpdateVerticalScroll).
	int32_t last_line_permille = 0;
	// Pixels a frame (ScrollSpeedPx), fixed when the scroll starts, as TRNG
	// stores it in the record (+0x18).
	float speed_px = 1.0f;

	// The first line's baseline, in pixels from the top of the window: TRNG's
	// record y (+0x1c), a float that loses speed_px in each frame and is drawn
	// at its integer part. It starts below the bottom edge (classic_lead_permille).
	float y_px = 0.0f;
	// The window height y_px was measured in: a resize mid-scroll moves the
	// block in proportion instead of letting it jump (TRNG's window cannot be
	// resized).
	int32_t y_height = 0;

	bool last_row_visible = false;

	// Start order, so a full table can recycle the oldest scroll.
	uint32_t start_seq = 0;

	// The TrueType stand-in's size factor for the scroll's size byte (log 972):
	// one number, as for every print drawn there (NGPrintStringTrueTypeScale).
	// It scales the text and its line pitch; 1.0 for every scroll an installed
	// game draws there. Until log 972 the stand-in kept one size whatever the
	// byte said.
	float tt_scale = 1.0f;

	// The string from its first character, and how far into it `text` starts:
	// TRNG drops the lines that have left the top (its record +0x14), so a
	// scroll restored from TRNG's record starts there. The port never drops a
	// line itself; it saves 0 and lets y run on (log 972).
	const char* base_text = NULL;

	// What TRNG's type-0x28 record holds besides the position and the speed,
	// for the savegame (log 972; flipeffect 201 0x100a2580.., 205 0x100a2ba5..):
	// +6 the size byte, +0xc the format word, +0xe the PARAM_PRINT_TEXT of a
	// 205 (0xffff for 201), +0x10 the CL_ colour, +0x12 x in pixels (-1 =
	// centred, what 201 writes).
	uint16_t record_size_byte = 0;
	uint16_t record_format = 0x8000;
	uint16_t record_param = 0xffff;
	uint16_t record_color = CL_WHITE;
	int32_t record_x = -1;

	// Flipeffect 201 (record_param 0xffff): the print block's blink bit when the
	// scroll started (log 1221; TRNG's record +0xc takes the block's format word
	// & 0x3000, 0x100a2592). A 205 blinks by its PARAM_PRINT_TEXT, as every
	// print of a record does (ScrollBlinkHidden).
	bool blink = false;
};

// A horizontal scroll (flipeffect 206, log 972), TRNG's type-0x29 record: one
// line that enters at the right edge and runs to the left (DLL handler
// 0x100a2d7f, drawer 0x100bed74).
struct HScrollState {
	bool active = false;
	uint16_t string_id = 0;
	const char* base_text = NULL;
	const char* text = NULL;
	uint8_t color_index = CL_WHITE;
	uint32_t rgb = 0;
	bool classic_font = false;
	float tt_scale = 1.0f;
	int32_t size_byte = 0;
	uint16_t format = 0;
	uint16_t param = 0xffff;
	uint16_t color_cl = CL_WHITE;
	// +0x12: the baseline, in pixels - the y TRNG's position routine gives the
	// record; it does not move.
	int32_t y_px = 0;
	// +0x1c: x of the first character, a float that loses speed_px each frame
	// and starts at the window's width; +0x18 the speed.
	float x_px = 0.0f;
	float speed_px = 0.0f;
	int32_t x_width = 0;   // the window width x_px was measured in
	uint32_t start_seq = 0;
};

// TRNG keeps SEVERAL scrolls on screen at once, and a credits roll is the
// reason the feature is shaped that way. The chain is driven by
// GT_VSCROLL_LAST_VISIBLE - "start the next block once this one's last row has
// come fully into view" - which only means anything if the previous block is
// still rising while the next one begins; flipeffect 202's own name is "abort
// ALL vertical scrolling text operations"; and TRBiohazard's credits show
// roughly eight groups climbing the screen together.
//
// This was ONE slot, reset on every start, so each new block silently destroyed
// the one before it. That was invisible for a single note (Movement At The
// Monastery's use, and still the common case) and wrong for every roll.
const int32_t MAX_VSCROLLS = 16;
VScrollState vscrolls[MAX_VSCROLLS];
uint32_t vscroll_next_seq = 1;

const int32_t MAX_HSCROLLS = 8;
HScrollState hscrolls[MAX_HSCROLLS];

// The completion latch, module-level rather than per-scroll: a GlobalTrigger
// asking GT_VSCROLL_COMPLETE must still get an answer after the scroll that
// completed has gone inactive. TRNG's is ONE word (1.3.0.7 0x1023b5de): the
// drawer writes the string's number into it when the scroll completes
// (0x100bed14), the GlobalTrigger test compares it with its parameter and,
// when they are equal, sets it back to "none" (0x1005b9a7) - so a trigger
// fires ONCE for one completion - and the level start (0x10044dfd) and a
// savegame load (0x100b425e) clear it. Neither a new scroll nor flipeffect 202
// touches it. Until log 954 the port cleared it at both and kept it set for
// every later test, so a trigger without the single-shot flag fired again on
// every frame. No installed game shows it: TRBiohazard's credits trigger
// (no flag) runs a flipeffect 82 with no delay, and Another Bloody
// Christmas's is single-shot.
uint16_t vscroll_completed_string_id = 0;
bool vscroll_completed_latched = false;

VScrollState* AllocScrollSlot() {
	VScrollState* oldest = &vscrolls[0];
	for (int32_t i = 0; i < MAX_VSCROLLS; i++) {
		if (!vscrolls[i].active) {
			return &vscrolls[i];
		}
		if (vscrolls[i].start_seq < oldest->start_seq) {
			oldest = &vscrolls[i];
		}
	}
	// Full: the oldest is the one nearest the top of the screen, so it is the
	// least disruptive to drop.
	NGLog(NG_LOG_TYPE_ERROR, "Vertical scrolling text: %d scrolls already active, recycling string %u",
	      MAX_VSCROLLS, oldest->string_id);
	return oldest;
}

// The "wait Escape" prompt (flipeffects 209/210). Independent of the scroll: a
// level may show one without the other.
struct WaitEscapeState {
	bool active = false;
	const char* text = NULL;
	uint32_t rgb = VSCROLL_DEFAULT_RGB;
	uint16_t font_type_ft = 0;
	int16_t x_position = -1; // PARAM_PRINT_TEXT pixels at the 1024x768 reference
	int16_t y_position = -1;
	// Flipeffects 148/149 say "freeze game and wait Escape" and mean it; the
	// prompt the vertical-scroll family raises under a scrolling note does not
	// stop the game, so the freeze is a property of the prompt, not of waiting.
	bool freeze_game = false;
	// Raw-Escape press already seen while this prompt is up (the press half of
	// TRNG's press-then-release dismissal for freezing prompts).
	bool raw_escape_pressed = false;
	// Flipeffects 148/149: the text is NOT this prompt's own. TRNG builds the
	// very record flipeffects 64/65 build (DLL 0x100a0585 vs 0x1009dbcb: type 7,
	// colour/position/format/size from the flip-66/75/81 settings) and only
	// adds the freeze (mode 6, 0x10269b82). So the string is posted to the
	// print-string legend slot - 1 NG-extra (flip 64's), 2 standard (flip
	// 65's) - and this prompt only freezes, waits and takes it down (log 661).
	int8_t legend_slot = 0;
	uint16_t legend_string = 0;   // 149's string: under a level's name it is in the list beside the slot (log 1249)
	// Flipeffects 209 / 210: the PARAM_PRINT_TEXT record - its FT_BLINK_CHARS
	// blinks the prompt as any print of it (log 1221). 0xffff = none.
	uint16_t print_text_id = 0xffff;
};

WaitEscapeState wait_escape;

// Dismiss (or reset) the prompt, taking down the print-string legend a
// 148/149 prompt posted. TRNG's record lives 2 frames and the freeze keeps it
// alive; once the game runs on it is gone.
static void NGClearWaitEscape() {
	if (wait_escape.legend_slot == 1) {
		ng_extra_legend_time = 0;
	} else if (wait_escape.legend_slot == 2) {
		if (ng_legend_from_print_flipeffect)
			gfLegendTime = 0;
		NGRemoveDisplacedPrintString(wait_escape.legend_string);
	}
	wait_escape = WaitEscapeState();
}
static bool ng_wait_escape_debounce = false;

int32_t CountLines(const char* text) {
	int32_t lines = 1;
	for (const char* p = text; *p; p++) {
		if (*p == '\n') {
			lines++;
		}
	}
	return lines;
}

// Resolve flipeffect 66's / a PARAM_PRINT_TEXT record's FT_ alignment preset
// into an x position and a justification flag.
//
// Only the HORIZONTAL half of the preset can mean anything here: a scrolling
// block's vertical position is the scroll itself, so FT_TOP_CENTER,
// FT_CENTER_CENTER and FT_BOTTOM_CENTER all say the same thing to us - centre
// it. TRBiohazard's credits set FT_CENTER_CENTER (3) through flipeffect 66
// before every one of their thirteen blocks, which is what the reference
// footage shows: the roll runs up the middle of the screen, not down the left
// margin where an unaligned scroll lands.
void ApplyScrollAlignment(uint16_t alignment_ft, int32_t* x_permille, uint16_t* print_flags) {
	switch (alignment_ft & FT_ALIGNMENT_MASK) {
		case FT_BOTTOM_CENTER:
		case FT_TOP_CENTER:
		case FT_CENTER_CENTER:
			*x_permille = 500;
			*print_flags = FF_CENTER;
			break;
		case FT_TOP_RIGHT:
		case FT_BOTTOM_RIGHT:
		case FT_UNDER_RIGHT_BARS:
			*x_permille = 1000 - VSCROLL_DEFAULT_X_PERMILLE;
			*print_flags = FF_RJUSTIFY;
			break;
		case FT_TOP_LEFT:
		case FT_BOTTOM_LEFT:
		case FT_UNDER_LEFT_BARS:
			*x_permille = VSCROLL_DEFAULT_X_PERMILLE;
			*print_flags = 0;
			break;
		default:
			// Not an alignment preset - leave the caller's position alone.
			break;
	}
}

// Line pitch for a CLASSIC-font block, taken from the level's own font rather
// than from VSCROLL_LINE_SPACING_PERMILLE.
//
// That constant is 37, and its comment says where it came from: it was measured
// off a Movement At The Monastery note drawn with the TRUETYPE face. The classic
// renderer spaces its own lines much more tightly - PrintString's '\n' branch
// advances by `bottom - top + 2`, i.e. the glyph extent plus two pixels - so
// reusing 37 here left the credits visibly airier than the original (measured
// 2026-09-04: ~37 permille against the reference's ~27).
//
// It matters twice over. We draw line by line, so it is the pitch WITHIN a
// block; and the chain that starts the next block waits for
// `offset >= line_count * pitch`, so an inflated pitch also delays every
// following block and stretches the gaps BETWEEN them.
// GetStringLength at the scroll's own size (see VScrollState::size_byte).
int32_t ScrollStringLength(const char* text, int32_t* top, int32_t* bottom, int32_t size_byte) {
	if (size_byte < 0) {
		return GetStringLength(text, top, bottom);
	}
	float sw, sh;
	NGPrintStringClassicScale(size_byte, &sw, &sh);
	return GetStringLengthScaled(text, top, bottom, sw, sh);
}

// The half line TRNG adds at each newline (text.cpp, TrngLineExtraPx), at the scroll's
// own size.
int32_t ScrollLineExtraPx(int32_t size_byte) {
	float sw, sh;
	if (size_byte < 0) {
		sw = (float)DEFAULT_GLYPH_SCALE_WIDTH / (float)custom_glyph_scale_width * NGMenuSizeScaleW();
		sh = (float)DEFAULT_GLYPH_SCALE_HEIGHT / (float)custom_glyph_scale_height * NGMenuSizeScaleH();
	} else {
		NGPrintStringClassicScale(size_byte, &sw, &sh);
	}
	return TrngLineExtraPx(sw, sh);
}

int32_t ClassicLineStepPermille(const char* text, int32_t size_byte) {
	char first_line[256];
	const char* newline = strchr(text, '\n');
	size_t length = newline ? (size_t)(newline - text) : strlen(text);
	if (length > sizeof(first_line) - 1) {
		length = sizeof(first_line) - 1;
	}
	memcpy(first_line, text, length);
	first_line[length] = 0;

	int32_t top = 0, bottom = 0;
	ScrollStringLength(first_line, &top, &bottom, size_byte);
	int32_t step_px = bottom - top + 2 + ScrollLineExtraPx(size_byte);

	if (step_px < 1 || phd_winheight <= 0) {
		return VSCROLL_LINE_SPACING_PERMILLE;   // degenerate - keep the old behaviour
	}
	return step_px * 1000 / phd_winheight;
}

// The block height PrintString gives `text`, in pixels: its newline loop
// (text.cpp, TRNG patch 0xC0) advances `bottom - top + 2` per line with the
// NEXT line's extents, an empty line measuring as an 'o'. A fixed pitch per line
// made Easter Gardens' blank lines a full line tall each, so its note fell
// behind the narration after the first paragraph (log 676).
// `last_baseline_px`, when given, receives the distance from the first line's
// baseline to the last line's (the sum of the advances).
int32_t ClassicBlockHeightPx(const char* text, int32_t size_byte, int32_t* last_baseline_px = NULL) {
	int32_t top = 0, bottom = 0, bottom2 = 0;
	ScrollStringLength(text, 0, &bottom, size_byte);
	int32_t y = 0;
	for (const char* p = text; *p; p++) {
		if (*p != '\n') {
			continue;
		}
		const char* next_line = (ng_script_is_trng && p[1] == 0) ? p : p + 1;
		ScrollStringLength(next_line, &top, &bottom2, size_byte);
		y += bottom - top + 2 + ScrollLineExtraPx(size_byte);
		bottom = bottom2;
	}
	if (last_baseline_px) {
		*last_baseline_px = y;
	}
	return y + bottom;
}

// The first line's baseline on screen, in pixels - where the block is drawn
// (the record's y truncated, as TRNG passes it to PrintString).
int32_t ScrollTopPx(const VScrollState& vscroll) {
	return (int32_t)vscroll.y_px;
}

// The record fields a scroll keeps only for the savegame (VScrollState).
struct ScrollRecordFields {
	uint16_t size_byte = 0;
	uint16_t format = 0x8000;
	uint16_t param = 0xffff;
	uint16_t color = CL_WHITE;
	int32_t x = -1;
};

VScrollState* BeginScroll(uint16_t string_id, uint32_t rgb, uint8_t color_index, int32_t x_permille, uint16_t print_flags, uint8_t speed_code, int32_t size_byte,
                          const ScrollRecordFields& fields, int32_t text_offset = 0) {
	const char* base_text = NGGetString((int16_t)(string_id | 0x8000));
	if (!base_text || !base_text[0]) {
		NGLog(NG_LOG_TYPE_ERROR, "Vertical scrolling text: NG string %u is empty", string_id);
		return NULL;
	}
	// A restored record's offset: the lines TRNG had already dropped. Past the
	// end there is nothing left to draw (the record was about to finish).
	const int32_t length = (int32_t)strlen(base_text);
	if (text_offset < 0 || text_offset >= length) {
		if (text_offset != 0) {
			NGLog(NG_LOG_TYPE_ERROR, "Vertical scrolling text: string %u restored at offset %d of %d - not restored",
			      string_id, text_offset, length);
			return NULL;
		}
		text_offset = 0;
	}
	const char* text = base_text + text_offset;

	VScrollState* scroll = AllocScrollSlot();

	*scroll = VScrollState();
	scroll->active = true;
	scroll->string_id = string_id;
	scroll->base_text = base_text;
	scroll->text = text;
	scroll->record_size_byte = fields.size_byte;
	scroll->record_format = fields.format;
	scroll->record_param = fields.param;
	scroll->record_color = fields.color;
	scroll->record_x = fields.x;
	scroll->line_count = CountLines(text);
	scroll->rgb = rgb;
	scroll->x_permille = x_permille;
	scroll->print_flags = print_flags;
	scroll->color_index = color_index;
	// A note follows the same font rule as narration (NGNarrationUsesClassicFont):
	// a game that draws its text with its own lettering - bundled table, manifest
	// opt-in or the player's setting - gets it here too.
	scroll->classic_font = ScrollIsPresentation() || NGNarrationUsesClassicFont();
	scroll->size_byte = scroll->classic_font ? size_byte : -1;
	// The stand-in's one size factor for the same byte (an IGNORE FT word is
	// size 0 in TRNG's parse, 0x1006c19b).
	scroll->tt_scale = scroll->classic_font ? 1.0f : NGPrintStringTrueTypeScale(size_byte < 0 ? 0 : size_byte);
	scroll->line_step_permille = scroll->classic_font
	                             ? ClassicLineStepPermille(text, scroll->size_byte)
	                             : (scroll->tt_scale == 1.0f ? VSCROLL_LINE_SPACING_PERMILLE
	                                                         : (int32_t)(VSCROLL_LINE_SPACING_PERMILLE * scroll->tt_scale + 0.5f));
	scroll->last_line_permille = (scroll->line_count - 1) * scroll->line_step_permille;
	if (scroll->classic_font && phd_winheight > 0) {
		int32_t last_baseline_px = 0;
		scroll->classic_block_permille = ClassicBlockHeightPx(text, scroll->size_byte, &last_baseline_px) * 1000 / phd_winheight;
		scroll->last_line_permille = last_baseline_px * 1000 / phd_winheight;
		if (ng_script_is_trng) {
			int32_t lead_bottom = 0;
			ScrollStringLength(text, 0, &lead_bottom, scroll->size_byte);
			if (lead_bottom > 0) {
				// Rounded up, and one more pixel for the `<=` against the last row.
				scroll->classic_lead_permille = (2 * lead_bottom * 1000 + phd_winheight - 1) / phd_winheight;
			}
		}
	}
	scroll->speed_px = ScrollSpeedPx(speed_code);
	// Below the bottom edge by the lead (TRNG: the window height plus twice the
	// first line's `bottom`, 0x100a268f / 0x100a26f9).
	scroll->y_px = (float)(phd_winheight + scroll->classic_lead_permille * phd_winheight / 1000);
	scroll->y_height = phd_winheight;
	scroll->start_seq = vscroll_next_seq++;

	// (A new scroll leaves an earlier completion alone - see the latch.)

	if (T4P_GETENV("T4P_DEBUG_VSCROLL")) {
		fprintf(stderr, "VSCROLL: start string=%u lines=%d rgb=%#08x cl=%u x=%d flags=%#06x speed_code=%u speed=%.2f px a frame y=%.1f font=%s tt_scale=%.2f size_byte=%u offset=%d pitch=%d/1000 last line=%d/1000 (slot %d) gc=%u\n",
		        string_id, scroll->line_count, scroll->rgb, scroll->color_index, scroll->x_permille,
		        scroll->print_flags, speed_code, scroll->speed_px, scroll->y_px,
		        scroll->classic_font ? "classic" : "truetype", scroll->tt_scale, (uint32_t)scroll->record_size_byte, text_offset,
		        scroll->line_step_permille, scroll->last_line_permille,
		        (int32_t)(scroll - vscrolls), (uint32_t)GlobalCounter);
		fflush(stderr);
		int32_t dbg_top = 0, dbg_bottom = 0;
		ScrollStringLength(text, &dbg_top, &dbg_bottom, scroll->size_byte);
		fprintf(stderr, "VSCROLL:   first line top=%d bottom=%d px, block=%d/1000, window height %d\n",
		        dbg_top, dbg_bottom, scroll->classic_block_permille, (int32_t)phd_winheight);
		fflush(stderr);
	}
	return scroll;
}

// --- The horizontal scroll (flipeffect 206) ---------------------------------

// The TrueType stand-in's text size for a scroll (the vertical one's).
int32_t ScrollTrueTypePixelSize(float tt_scale) {
	int32_t size = phd_winheight * VSCROLL_TEXT_HEIGHT_PERMILLE / 1000;
	if (tt_scale != 1.0f) {
		size = (int32_t)(size * tt_scale);
	}
	return size < 8 ? 8 : size;
}

// The line's width up to (not including) its last character, and TRNG's left
// threshold - twice the `top` GetStringLength gives an "A" at the line's size
// (0x100d35a9, a negative number). TRNG frees the record once its x is below
// 0 and the last character it drew stands left of the threshold (0x100bee0e:
// the per-character hook 0x100cd4cb keeps that character's x).
void HScrollMeasure(const HScrollState& h, int32_t* prefix_width, int32_t* full_width, int32_t* threshold) {
	const size_t length = strlen(h.text);
	char prefix[512];
	size_t n = length > 0 ? length - 1 : 0;
	if (n > sizeof(prefix) - 1) {
		n = sizeof(prefix) - 1;
	}
	memcpy(prefix, h.text, n);
	prefix[n] = 0;
	if (h.classic_font) {
		float sw, sh;
		NGPrintStringClassicScale(h.size_byte, &sw, &sh);
		int32_t top = 0, bottom = 0;
		*prefix_width = n ? GetStringLengthScaled(prefix, &top, &bottom, sw, sh) : 0;
		*full_width = GetStringLengthScaled(h.text, &top, &bottom, sw, sh);
		GetStringLengthScaled("A", &top, &bottom, sw, sh);
		*threshold = 2 * top;
	} else {
		const int32_t size = ScrollTrueTypePixelSize(h.tt_scale);
		*prefix_width = n ? NGMeasureTrueTypeString(prefix, size) : 0;
		*full_width = NGMeasureTrueTypeString(h.text, size);
		// An "A" stands about three quarters of the size above its baseline.
		*threshold = -2 * (size * 3 / 4);
	}
}

// x of the line's first character: PrintString's own justification of `x`.
int32_t HScrollFirstCharX(const HScrollState& h, int32_t full_width) {
	const int32_t x = (int32_t)h.x_px;
	if (h.format & FF_CENTER) {
		return x - full_width / 2;
	}
	if (h.format & FF_RJUSTIFY) {
		return x - full_width;
	}
	return x;
}

void UpdateHorizontalScrolls() {
	for (int32_t i = 0; i < MAX_HSCROLLS; i++) {
		HScrollState& h = hscrolls[i];
		if (!h.active) {
			continue;
		}
		if (h.x_width != phd_winwidth && h.x_width > 0 && phd_winwidth > 0) {
			h.x_px = (float)((double)h.x_px * phd_winwidth / h.x_width);
			h.x_width = phd_winwidth;
		}
		h.x_px -= h.speed_px;
		if ((int32_t)h.x_px < 0) {
			int32_t prefix_width = 0, full_width = 0, threshold = 0;
			HScrollMeasure(h, &prefix_width, &full_width, &threshold);
			if (HScrollFirstCharX(h, full_width) + prefix_width < threshold) {
				if (T4P_GETENV("T4P_DEBUG_VSCROLL")) {
					fprintf(stderr, "HSCROLL: complete (string %u) gc=%u\n", h.string_id, (uint32_t)GlobalCounter);
					fflush(stderr);
				}
				h = HScrollState();
			}
		}
	}
}

bool ScrollBlinkHidden(uint16_t param, bool captured_blink);   // below, at DrawOneScroll

void DrawHorizontalScrolls() {
	for (int32_t i = 0; i < MAX_HSCROLLS; i++) {
		const HScrollState& h = hscrolls[i];
		if (!h.active || !h.text) {
			continue;
		}
		// The record's blink, on both renderers and at the record's own speed
		// (log 1221); PrintString's own FF_BLINK test is left out of it.
		if (ScrollBlinkHidden(h.param, false)) {
			continue;
		}
		const uint16_t format = (uint16_t)(h.format & ~FF_BLINK);
		const int32_t x = (int32_t)h.x_px;
		if (h.classic_font) {
			float sw, sh;
			NGPrintStringClassicScale(h.size_byte, &sw, &sh);
			PrintStringScaled(x, h.y_px, h.color_index, h.text, format, sw, sh);
		} else if (!NGPrintTrueTypeString(x, h.y_px, h.rgb, ScrollTrueTypePixelSize(h.tt_scale), h.text,
		                                  (uint16_t)(format & (FF_CENTER | FF_RJUSTIFY)))) {
			PrintString((int16_t)x, (int16_t)h.y_px, h.color_index, (char*)h.text, format);
		}
	}
}

// Start (or restart) one. `x_px` / `speed_px` < 0: as flipeffect 206 sets them.
HScrollState* BeginHorizontalScroll(uint16_t string_id, uint16_t print_text_id, int32_t text_offset, float x_px, float speed_px) {
	const char* base_text = NGGetString((int16_t)(string_id | 0x8000));
	if (!base_text || !base_text[0]) {
		NGLog(NG_LOG_TYPE_ERROR, "Horizontal scrolling text: NG string %u is empty", string_id);
		return NULL;
	}
	// TRNG's handler (0x100a2d7f): the record already scrolling this string is
	// re-used; a PARAM_PRINT_TEXT the level does not have leaves it there and
	// starts nothing.
	if (!NGPrintTextDefined(print_text_id)) {
		// TRNG starts nothing, without a log line (0x100a2e61; log 1220).
		NGLog(NG_LOG_TYPE_ERROR, "Horizontal scrolling text: the level has no PARAM_PRINT_TEXT %u - nothing scrolls, as in TRNG",
		      (uint32_t)print_text_id);
		return NULL;
	}
	const int32_t length = (int32_t)strlen(base_text);
	if (text_offset < 0 || text_offset >= length) {
		if (text_offset != 0) {
			NGLog(NG_LOG_TYPE_ERROR, "Horizontal scrolling text: string %u restored at offset %d of %d - not restored",
			      string_id, text_offset, length);
			return NULL;
		}
		text_offset = 0;
	}
	HScrollState* h = NULL;
	HScrollState* oldest = NULL;
	for (int32_t i = 0; i < MAX_HSCROLLS && !h; i++) {
		if (hscrolls[i].active && hscrolls[i].string_id == string_id) {
			h = &hscrolls[i];
		}
	}
	for (int32_t i = 0; i < MAX_HSCROLLS && !h; i++) {
		if (!hscrolls[i].active) {
			h = &hscrolls[i];
		} else if (!oldest || hscrolls[i].start_seq < oldest->start_seq) {
			oldest = &hscrolls[i];
		}
	}
	if (!h) {
		NGLog(NG_LOG_TYPE_ERROR, "Horizontal scrolling text: %d scrolls already active, recycling string %u",
		      MAX_HSCROLLS, oldest->string_id);
		h = oldest;
	}

	const NG_PRINT_TEXT& record = current_print_texts[print_text_id];
	// The record's fields as TRNG's parse leaves them (IGNORE: colour 2, FT 1) -
	// the port's parse since log 1220.
	const uint16_t color = record.color_cl;
	const uint16_t ft = record.font_type_ft;

	*h = HScrollState();
	h->active = true;
	h->string_id = string_id;
	h->base_text = base_text;
	h->text = base_text + text_offset;
	h->param = print_text_id;
	h->color_cl = color;
	h->color_index = (uint8_t)color;
	h->rgb = NGResolveClColor(color == 0 ? (uint16_t)CL_WHITE : color);   // colour 0: shade slot 0, neutral like 2
	h->size_byte = (ft & 0x0FF0) >> 4;   // +6 <- the record's +9
	h->format = (uint16_t)(ft & 0xF000); // +0xc <- the record's +6
	h->classic_font = ScrollIsPresentation() || NGNarrationUsesClassicFont();
	h->tt_scale = h->classic_font ? 1.0f : NGPrintStringTrueTypeScale(h->size_byte);
	int32_t px = 0, py = 0;
	NGPrintTextRecordPlacement(print_text_id, h->text, &px, &py);
	h->y_px = py;   // +0x12 <- the y the position routine gives the record
	h->start_seq = vscroll_next_seq++;
	h->x_width = phd_winwidth;
	h->x_px = x_px >= 0.0f || speed_px >= 0.0f ? x_px : (float)phd_winwidth;   // +0x1c = the window's width

	if (speed_px >= 0.0f) {
		h->speed_px = speed_px;
	} else {
		// The record's DurateTime is the speed code, IGNORE (-1) code 0; the
		// table and the proportional rule are 201's with 1024.0 in place of
		// 768.0 (0x100a2f19..0x100a2f73), and the result is DOUBLED (0x100a2fa6).
		int32_t code = record.duration_seconds == -1 ? 0 : record.duration_seconds;
		if (code < 0 || code > 9) {
			NGLog(NG_LOG_TYPE_ERROR, "Horizontal scrolling text: PARAM_PRINT_TEXT %u has speed %d (0-9 or IGNORE) - normal speed",
			      (uint32_t)print_text_id, code);
			code = 0;
		}
		float speed = SCROLL_SPEED_PX_PER_FRAME[code > 4 ? code - 5 : code];
		if (code > 4) {
			speed = RoundScrollSpeed((float)((double)phd_winheight / 1024.0 * (double)speed));
		}
		h->speed_px = speed + speed;
	}

	if (T4P_GETENV("T4P_DEBUG_VSCROLL")) {
		fprintf(stderr, "HSCROLL: start string=%u record=%u cl=%u size_byte=%d format=%#06x y=%d x=%.1f speed=%.2f px a frame font=%s offset=%d gc=%u\n",
		        string_id, (uint32_t)print_text_id, (uint32_t)color, h->size_byte, (uint32_t)h->format, h->y_px, h->x_px,
		        h->speed_px, h->classic_font ? "classic" : "truetype", text_offset, (uint32_t)GlobalCounter);
		fflush(stderr);
	}
	return h;
}

} // namespace

void NGStartHorizontalScroll(uint16_t string_id, uint16_t print_text_id) {
	BeginHorizontalScroll(string_id, print_text_id, 0, -1.0f, -1.0f);
}

int32_t NGGetScrollRecords(NG_SCROLL_RECORD* out, int32_t max_out) {
	if (!ng_script_is_trng) {
		return 0;
	}
	int32_t n = 0;
	for (int32_t i = 0; i < MAX_VSCROLLS && n < max_out; i++) {
		const VScrollState& v = vscrolls[i];
		if (!v.active || !v.text || !v.base_text) {
			continue;
		}
		NG_SCROLL_RECORD& r = out[n++];
		r = NG_SCROLL_RECORD();
		r.type = 0x28;
		r.string_word = (uint16_t)(v.string_id | 0x8000);
		r.size_byte = v.record_size_byte;
		r.format = v.record_format;
		r.param_id = v.record_param;
		r.color = v.record_color;
		r.fixed_coord = v.record_x < 0 ? (uint16_t)0xffff : (uint16_t)v.record_x;
		r.text_offset = (uint16_t)(v.text - v.base_text);
		r.flag16 = 1;
		r.speed = v.speed_px;
		r.moving_coord = v.y_px;
	}
	for (int32_t i = 0; i < MAX_HSCROLLS && n < max_out; i++) {
		const HScrollState& h = hscrolls[i];
		if (!h.active || !h.text || !h.base_text) {
			continue;
		}
		NG_SCROLL_RECORD& r = out[n++];
		r = NG_SCROLL_RECORD();
		r.type = 0x29;
		r.string_word = (uint16_t)(h.string_id | 0x8000);
		r.size_byte = (uint16_t)h.size_byte;
		r.format = h.format;
		r.param_id = h.param;
		r.color = h.color_cl;
		r.fixed_coord = (uint16_t)h.y_px;
		r.text_offset = (uint16_t)(h.text - h.base_text);
		r.speed = h.speed_px;
		r.moving_coord = h.x_px;
	}
	return n;
}

void NGRestoreScrollRecord(const NG_SCROLL_RECORD& record) {
	if (!ng_script_is_trng) {
		return;
	}
	// A record carries floats a save made elsewhere may hold anything in.
	const bool speed_ok = record.speed == record.speed && record.speed >= 0.0f && record.speed < 10000.0f;
	const bool coord_ok = record.moving_coord == record.moving_coord && record.moving_coord > -1.0e7f && record.moving_coord < 1.0e7f;
	if (!(record.string_word & 0x8000) || !speed_ok || !coord_ok) {
		NGLog(NG_LOG_TYPE_ERROR, "savegame: scroll record type %#x string word %#06x speed %f position %f - not restored",
		      (uint32_t)record.type, (uint32_t)record.string_word, (double)record.speed, (double)record.moving_coord);
		return;
	}
	const uint16_t string_id = (uint16_t)(record.string_word & 0x7fff);

	if (record.type == 0x29) {
		if (!BeginHorizontalScroll(string_id, record.param_id, record.text_offset, record.moving_coord, record.speed)) {
			return;
		}
		// +0x12 is the y the record had; the format, size and colour come from
		// its PARAM_PRINT_TEXT as at the start - the same record.
		for (int32_t i = 0; i < MAX_HSCROLLS; i++) {
			if (hscrolls[i].active && hscrolls[i].string_id == string_id) {
				hscrolls[i].y_px = (int16_t)record.fixed_coord;
			}
		}
		return;
	}

	// 0x28. Colour, size and format as the record holds them; x 0xffff =
	// centred (201), otherwise the pixel x (205).
	ScrollRecordFields fields;
	fields.size_byte = record.size_byte;
	fields.format = record.format;
	fields.param = record.param_id;
	fields.color = record.color;
	fields.x = record.fixed_coord == 0xffff ? -1 : (int32_t)record.fixed_coord;
	int32_t x_permille = 500;
	uint16_t print_flags = FF_CENTER;
	if (fields.x >= 0 && phd_winwidth > 0) {
		x_permille = fields.x * 1000 / phd_winwidth;
		print_flags = 0;
	}
	for (int32_t slot = 0; slot < MAX_VSCROLLS; slot++) {
		if (vscrolls[slot].active && vscrolls[slot].string_id == string_id) {
			vscrolls[slot] = VScrollState();
		}
	}
	VScrollState* v = BeginScroll(string_id, NGResolveClColor(record.color), (uint8_t)record.color, x_permille, print_flags, 0,
	                              (int32_t)(record.size_byte & 0xFF), fields, record.text_offset);
	if (!v) {
		return;
	}
	v->speed_px = record.speed;
	v->y_px = record.moving_coord;
	v->y_height = phd_winheight;
	// A 201's blink bit is in the format word it copied (log 1221).
	v->blink = (record.format & FT_BLINK_CHARS) != 0;
	if (T4P_GETENV("T4P_DEBUG_VSCROLL")) {
		fprintf(stderr, "VSCROLL: restored string %u y=%.1f speed=%.2f offset=%u\n", string_id, v->y_px, v->speed_px,
		        (uint32_t)record.text_offset);
		fflush(stderr);
	}
}

void NGStartVerticalScroll(uint16_t string_id, uint8_t speed_code) {
	// Flipeffect 66 sets a one-shot colour/position for "the next printed text",
	// and a scrolling line IS printed text - Movement At The Monastery's trigger
	// group 558 sets CL_METAL immediately before this very trigger, which is as
	// clear a statement of intent as the script can make.
	//
	// Consuming it here fixes two things at once. The scroll gets the colour the
	// level asked for; and, more importantly, the style stops LEAKING. Only flips
	// 64/65/203/363 used to consume it, so a style set for a scroll stayed pending
	// indefinitely and was picked up by whatever ordinary narration line printed
	// next - which is why the same line could come out gold or metal depending on
	// whether the player had passed group 558 yet.
	NG_PRINT_STYLE style = NGConsumeNextPrintStyle();
	uint32_t rgb = style.color_cl != NG_PRINT_STYLE_UNSET
	                   ? NGResolveClColor(style.color_cl)
	                   : VSCROLL_DEFAULT_RGB;

	// ...and the same trigger's OTHER field, the FT_ alignment, which was being
	// dropped here: only the colour was read, so every scroll drew at the left
	// margin no matter what the level asked for. TRBiohazard's credits ask for
	// FT_CENTER_CENTER on all thirteen blocks.
	int32_t x_permille = VSCROLL_DEFAULT_X_PERMILLE;
	uint16_t print_flags = 0;
	if (style.alignment_ft != NG_PRINT_STYLE_UNSET) {
		ApplyScrollAlignment(style.alignment_ft, &x_permille, &print_flags);
	} else {
		x_permille = 500;
	}
	// TRNG's flipeffect 201 (0x100a2592) builds its text record with flags
	// `(style & 0x3000) | 0x8000` - FF_CENTER, always. A scroll drawn at the left
	// margin was ours; Easter Gardens' note is centred in the original.
	print_flags = FF_CENTER;
	// ... and at the centre of the screen: the record's x word is 0xffff
	// (0x100a25d0) and the drawer takes half the screen width for it
	// (0x100bec2e); flipeffect 66's POSITION is not read by a scroll. The port
	// used to move x by it (log 812). Its size is the current print size.
	int32_t size_byte = -1;
	if (ng_script_is_trng) {
		x_permille = 500;
		size_byte = (int32_t)NGCurrentPrintSizeByte();
	}

	// The CL_ number IS the classic renderer's shade-palette index - TRNG does
	// not resolve it to a fixed RGB. Measured against the reference credits
	// (2026-09-04): this game overrides shade slot 6 with its blue
	// options-title colour, and its CL_GOLD blocks render BLUE in the original,
	// while its CL_DARKMETAL blocks render as slot 7's stock neutral grey.
	uint8_t color_index = style.color_cl != NG_PRINT_STYLE_UNSET
	                      ? (uint8_t)style.color_cl
	                      : VSCROLL_DEFAULT_COLOR_INDEX;

	// TRNG's record (0x100a2580..0x100a25e7): the colour is the print block's
	// (+0x10 <- [0x1037b64e]) - flipeffect 66's, else what the level start put
	// there, the level's TextFormat= colour or white. The port fell back to its
	// own gold on the TrueType stand-in (the Monastery's notes - whose
	// TextFormat= IS gold, CL_GOLD's own RGB) and to white on the classic font
	// whatever TextFormat= said. Log 972: TRNG's rule. No installed scroll
	// changes: the two games whose 201 is drawn on the stand-in (the Monastery,
	// Peak Pyramid) have a gold TextFormat=, and the classic-font ones (Easter
	// Gardens, Another Bloody Christmas, The Cursed Conundrum) none - white -
	// or a 66 before each block (TRBiohazard).
	ScrollRecordFields fields;
	if (ng_script_is_trng) {
		uint16_t start_color, start_position, start_format;
		NGPrintBlockLevelStart(&start_color, &start_position, &start_format);
		fields.color = style.color_cl != NG_PRINT_STYLE_UNSET ? style.color_cl : start_color;
		if (style.color_cl == NG_PRINT_STYLE_UNSET) {
			rgb = NGResolveClColor(fields.color);
			color_index = (uint8_t)fields.color;
		}
		// +0xc: the block's format word & 0x3000 (narrow, blink) | 0x8000.
		fields.format = (uint16_t)((start_format & 0x3000) | 0x8000);
		fields.param = 0xffff;
		fields.x = -1;   // +0x12 = 0xffff: centred
	}

	// One scroll per string: flipeffect 201 looks for a type-0x28 record with
	// this string first and does nothing when there is one (DLL 0x100a24c7..
	// 0x100a2542). The port started a second copy a few frames behind the
	// first, and the two were printed over each other - TRBiohazard's credits
	// fire their first block twice (log 813).
	if (ng_script_is_trng) {
		for (int32_t slot = 0; slot < MAX_VSCROLLS; slot++) {
			if (vscrolls[slot].active && vscrolls[slot].string_id == string_id) {
				if (T4P_GETENV("T4P_DEBUG_VSCROLL")) {
					fprintf(stderr, "VSCROLL: string %u is already scrolling - flipeffect 201 ignored\n", string_id);
					fflush(stderr);
				}
				return;
			}
		}
	}
	// The (E) list is 0-9. TRNG indexes past its five-entry table for a larger
	// code (code - 5); the port gives the normal speed and says so.
	if (speed_code > 9) {
		NGLog(NG_LOG_TYPE_ERROR, "Vertical scrolling text: string %u has speed %u (0-9) - normal speed",
		      string_id, (uint32_t)speed_code);
		speed_code = 0;
	}
	fields.size_byte = (uint16_t)(size_byte < 0 ? 0 : size_byte);
	VScrollState* started = BeginScroll(string_id, rgb, color_index, x_permille, print_flags, speed_code, size_byte, fields);
	if (started) {
		started->blink = style.blink;
	}
}

void NGStartVerticalScrollFormatted(uint16_t string_id, uint8_t print_text_id) {
	uint32_t rgb = VSCROLL_DEFAULT_RGB;
	int32_t x_permille = VSCROLL_DEFAULT_X_PERMILLE;
	uint16_t print_flags = 0;
	uint8_t color_index = VSCROLL_DEFAULT_COLOR_INDEX;
	ScrollRecordFields fields;

	// Same one-shot style as the unformatted variant above - taken here too so it
	// can never outlive this print, and applied after the record below so that
	// flipeffect 66 keeps outranking the record, as it does everywhere else.
	// (A TRNG game: a formatted print, nothing is taken - log 811.)
	NG_PRINT_STYLE style = NGConsumeNextPrintStyle(true);

	// A record the level does not have: TRNG starts nothing, without a log line
	// (0x100a2b7e; log 1220). Until then the port scrolled the note with its
	// defaults.
	if (!NGPrintTextDefined(print_text_id)) {
		NGLog(NG_LOG_TYPE_ERROR, "Vertical scrolling text: the level has no PARAM_PRINT_TEXT %u - nothing scrolls, as in TRNG",
		      (uint32_t)print_text_id);
		return;
	}
	{
		const NG_PRINT_TEXT& record = current_print_texts[print_text_id];
		// The parse made an IGNORE colour white (0x1006c19b); colour 0 is shade
		// slot 0, neutral as 2 is.
		rgb = NGResolveClColor(record.color_cl == 0 ? (uint16_t)CL_WHITE : record.color_cl);
		color_index = (uint8_t)record.color_cl;
		if (record.x_position >= 0) {
			// PARAM_PRINT_TEXT x/y are pixels at a 1024x768 reference
			// resolution (per the manual); convert to thousandths of width.
			x_permille = (int32_t)record.x_position * 1000 / 1024;
		}
		// TRNG's record (0x100a2b9b..): +0x10 the record's colour, +0xc its
		// format word, as the parse left them.
		fields.color = record.color_cl;
		const uint16_t ft = record.font_type_ft;
		fields.format = (uint16_t)(ft & 0xF000);
		fields.size_byte = (uint16_t)((ft & 0x0FF0) >> 4);
		fields.param = print_text_id;
		if (T4P_GETENV("T4P_DEBUG_VSCROLL")) {
			fprintf(stderr, "VSCROLL: PARAM_PRINT_TEXT %u -> color_cl=%u ft=%#06x x=%d y=%d\n",
			        print_text_id, record.color_cl, record.font_type_ft,
			        record.x_position, record.y_position);
			fflush(stderr);
		}
	}

	if (style.color_cl != NG_PRINT_STYLE_UNSET) {
		rgb = NGResolveClColor(style.color_cl);
		color_index = (uint8_t)style.color_cl;
	}
	// Flipeffect 66 keeps outranking the record here too, alignment included.
	if (style.alignment_ft != NG_PRINT_STYLE_UNSET) {
		ApplyScrollAlignment(style.alignment_ft, &x_permille, &print_flags);
	}

	// TRNG games (log 814, DLL 0x100a2a9a): the scroll's size byte is its
	// RECORD's (internal record +9, the FT word's size bits) - until now the
	// block went through PrintString, which carries the menu size; and a 205
	// for a string that is already scrolling RE-USES that string's record, so
	// the block starts again instead of running twice.
	// An IGNORE FT word is 1 since the parse (log 1220): size byte 0, normal
	// size, as TRNG's - until then the menu size.
	int32_t size_byte = -1;
	if (ng_script_is_trng) {
		size_byte = (current_print_texts[print_text_id].font_type_ft & 0x0FF0) >> 4;
		for (int32_t slot = 0; slot < MAX_VSCROLLS; slot++) {
			if (vscrolls[slot].active && vscrolls[slot].string_id == string_id) {
				vscrolls[slot] = VScrollState();
			}
		}
	}

	// The speed is the record's DurateTime: flipeffect 205 reads the DLL's
	// internal record +0x18 (0x100a2bf9), which the PARAM_PRINT_TEXT parse fills
	// from that field (0x1002ec96), and IGNORE (-1) is code 0 - the manual says
	// the same ("the value typed in the DurateTime field will be interpreted ...
	// as the speed value used for scrolling text"). Until log 954 the port used
	// the normal speed. A code above 9 indexes past TRNG's five-entry table; it
	// gets the normal speed here.
	uint8_t speed_code = 0;
	{
		const int16_t durate = current_print_texts[print_text_id].duration_seconds;
		if (durate >= 0 && durate <= 9) {
			speed_code = (uint8_t)durate;
		} else if (durate != -1) {
			NGLog(NG_LOG_TYPE_ERROR, "Vertical scrolling text: PARAM_PRINT_TEXT %u has speed %d (0-9 or IGNORE) - normal speed",
			      print_text_id, (int32_t)durate);
		}
	}
	// +0x12: x as TRNG's position routine gives the record (0x100a2cb6); here
	// the port's own x for it, in pixels.
	fields.x = x_permille * phd_winwidth / 1000;
	BeginScroll(string_id, rgb, color_index, x_permille, print_flags, speed_code, size_byte, fields);
}

void NGAbortVerticalScroll() {
	// Flipeffect 202 is "abort ALL vertical scrolling text operations", so it
	// takes down every block, not just the newest.
	for (int32_t i = 0; i < MAX_VSCROLLS; i++) {
		if (!vscrolls[i].active) {
			continue;
		}
		if (T4P_GETENV("T4P_DEBUG_VSCROLL")) {
			fprintf(stderr, "VSCROLL: abort (string %u at y=%.1f)\n",
			        vscrolls[i].string_id, vscrolls[i].y_px);
			fflush(stderr);
		}
		vscrolls[i] = VScrollState();
	}

	// An abort is not a completion: a GlobalTrigger waiting for
	// GT_VSCROLL_COMPLETE must not fire because the player skipped the note.
	// Nor does it clear an earlier completion no trigger has read yet (TRNG's
	// 202 does not touch the word - see the latch).
}

void NGUpdateVerticalScroll() {
	UpdateHorizontalScrolls();

	// T4P_DEBUG_FORCE_VSCROLL="<string id>[,<PARAM_PRINT_TEXT id>[,<prompt string>,<prompt record>]]"
	// Start a scroll (and optionally its "wait Escape" prompt) without walking
	// to the trigger, so speed and spacing can be tuned against the reference
	// footage headlessly.
	if (const char* dbg_force = T4P_GETENV("T4P_DEBUG_FORCE_VSCROLL")) {
		static bool forced = false;
		static int32_t force_delay = 0;
		// Only in a level, and only once its script records have been committed
		// - firing on the title level got a default-constructed
		// PARAM_PRINT_TEXT and scrolled over the title vista.
		if (!forced && gfCurrentLevel != 0 && ++force_delay > 60) {
			forced = true;
			int32_t str_id = 0, record = -1, prompt_str = -1, prompt_record = -1;
			int32_t parsed = sscanf(dbg_force, "%d,%d,%d,%d", &str_id, &record, &prompt_str, &prompt_record);
			if (parsed >= 2) {
				NGStartVerticalScrollFormatted((uint16_t)str_id, (uint8_t)record);
			} else if (parsed >= 1) {
				// T4P_DEBUG_FORCE_VSCROLL_SPEED=<0-9>: flipeffect 201's (E) speed.
				const char* dbg_speed = T4P_GETENV("T4P_DEBUG_FORCE_VSCROLL_SPEED");
				NGStartVerticalScroll((uint16_t)str_id, dbg_speed ? (uint8_t)atoi(dbg_speed) : 0);
			}
			if (parsed >= 4) {
				NGShowWaitEscapePrompt((uint16_t)prompt_str, (uint8_t)prompt_record, true);
			}
		}
	}
	// T4P_DEBUG_FORCE_HSCROLL="<string id>,<PARAM_PRINT_TEXT id>": flipeffect 206,
	// which no installed level uses (log 972).
	if (const char* dbg_force_h = T4P_GETENV("T4P_DEBUG_FORCE_HSCROLL")) {
		static bool forced_h = false;
		static int32_t force_h_delay = 0;
		if (!forced_h && gfCurrentLevel != 0 && ++force_h_delay > 60) {
			forced_h = true;
			int32_t str_id = 0, record = 0;
			if (sscanf(dbg_force_h, "%d,%d", &str_id, &record) == 2) {
				NGStartHorizontalScroll((uint16_t)str_id, (uint16_t)record);
			}
		}
	}

	for (int32_t i = 0; i < MAX_VSCROLLS; i++) {
		VScrollState& scroll = vscrolls[i];
		if (!scroll.active) {
			continue;
		}

		// A window resized mid-scroll keeps the block where it was on screen.
		if (scroll.y_height != phd_winheight && scroll.y_height > 0 && phd_winheight > 0) {
			scroll.y_px = (float)((double)scroll.y_px * phd_winheight / scroll.y_height);
			scroll.y_height = phd_winheight;
		}
		scroll.y_px -= scroll.speed_px;

		int32_t block_height_permille = scroll.classic_block_permille > 0
		                                ? scroll.classic_block_permille
		                                : scroll.line_count * scroll.line_step_permille;

		// The last row is fully visible once the whole block has risen far
		// enough for its bottom edge to clear the bottom of the screen (with
		// one more thousandth when the block started a lead below the edge -
		// the `<=` of TRNG's test, log 813).
		if (ScrollTopPx(scroll) + (block_height_permille + (scroll.classic_lead_permille ? 1 : 0)) * phd_winheight / 1000 <= phd_winheight) {
			scroll.last_row_visible = true;
		}

		// Complete once the LAST line's baseline is above the top edge - TRNG's
		// test (0x100becf4): the record's y is below 0 and PrintString found no
		// later line at y >= 0 (0x100cd43e records the line before the first
		// such one, 0x10679b88; it stays -1 when there is none), and the record
		// is freed. Until log 954 the port waited for the block's bottom edge
		// (the last line's descent) to clear the top - a screen height plus the
		// block - which is a few pixels later.
		if (ScrollTopPx(scroll) + scroll.last_line_permille * phd_winheight / 1000 < 0) {
			vscroll_completed_string_id = scroll.string_id;
			vscroll_completed_latched = true;
			scroll = VScrollState();

			if (T4P_GETENV("T4P_DEBUG_VSCROLL")) {
				fprintf(stderr, "VSCROLL: complete (string %u) gc=%u\n", vscroll_completed_string_id, (uint32_t)GlobalCounter);
				fflush(stderr);
			}
		}
	}
}

namespace {
void DrawOneScroll(const VScrollState& vscroll);
}

void NGDrawVerticalScroll() {
	if (NGGetDrawState() == NG_DRAW_STATE_BLANK) {
		return;
	}

	DrawHorizontalScrolls();

	// Oldest first, so the blocks nearest the top of the screen draw first and
	// a recycled slot cannot jump the order.
	for (int32_t slot = 0; slot < MAX_VSCROLLS; slot++) {
		if (!vscrolls[slot].active || !vscrolls[slot].text) {
			continue;
		}
		DrawOneScroll(vscrolls[slot]);
	}
}

namespace {

// TRNG prints a scroll's text with its record's format word (drawers
// 0x100bec86 / 0x100bedd5), so FT_BLINK_CHARS hides it in the blink's hidden
// phase as it does any print (log 1221): a 205 / 206 by its PARAM_PRINT_TEXT,
// a 201 by the bit it copied.
bool ScrollBlinkHidden(uint16_t param, bool captured_blink) {
	if (param != 0xffff) {
		return param < MAX_NG_PRINT_TEXTS && NGTextBlinkHidden(&current_print_texts[param], false);
	}
	return NGTextBlinkHidden(NULL, captured_blink);
}

void DrawOneScroll(const VScrollState& vscroll) {
	if (ScrollBlinkHidden(vscroll.record_param, vscroll.blink)) {
		return;
	}
	int32_t x = vscroll.x_permille * phd_winwidth / 1000;
	int32_t size = phd_winheight * VSCROLL_TEXT_HEIGHT_PERMILLE / 1000;
	if (vscroll.tt_scale != 1.0f) {
		size = (int32_t)(size * vscroll.tt_scale);
	}
	int32_t line_step = phd_winheight * vscroll.line_step_permille / 1000;
	if (size < 8) {
		size = 8;
	}

	// The block's top starts just below the bottom edge and rises.
	int32_t top = ScrollTopPx(vscroll);

	// Classic: ONE PrintString for the whole block, as TRNG draws it - its
	// newline rule spaces the lines (blank ones an 'o' tall) and centres each.
	if (vscroll.classic_font) {
		if (vscroll.size_byte >= 0) {
			float sw, sh;
			NGPrintStringClassicScale(vscroll.size_byte, &sw, &sh);
			PrintStringScaled(x, top, vscroll.color_index, vscroll.text, vscroll.print_flags, sw, sh);
		} else {
			PrintString((int16_t)x, (int16_t)top, vscroll.color_index, (char*)vscroll.text, vscroll.print_flags);
		}
		return;
	}

	// Draw line by line so lines that have left the screen cost nothing and a
	// partially-visible block clips naturally at both edges.
	const char* line = vscroll.text;
	for (int32_t i = 0; i < vscroll.line_count; i++) {
		const char* newline = strchr(line, '\n');
		int32_t length = newline ? (int32_t)(newline - line) : (int32_t)strlen(line);
		int32_t y = top + i * line_step;

		if (y > -line_step && y < phd_winheight && length > 0) {
			char buffer[256];
			if (length > (int32_t)sizeof(buffer) - 1) {
				length = (int32_t)sizeof(buffer) - 1;
			}
			memcpy(buffer, line, length);
			buffer[length] = 0;

			// Strip a trailing carriage return so a CRLF-authored string does
			// not render a stray glyph and fall back to the classic font.
			if (length > 0 && buffer[length - 1] == '\r') {
				buffer[length - 1] = 0;
			}

			// A credits roll goes through the CLASSIC sprite renderer, which is
			// what the original does with every scrolling block: the level's
			// own font page (uppercase-only, so a mixed-case string comes out
			// in caps exactly as the original shows it) shaded by the CL_
			// palette index. A note keeps the TrueType face.
			if (vscroll.classic_font) {
				PrintString((int16_t)x, (int16_t)y, vscroll.color_index, buffer, vscroll.print_flags);
			} else if (!NGPrintTrueTypeString(x, y, vscroll.rgb, size, buffer, vscroll.print_flags)) {
				PrintString((int16_t)x, (int16_t)y, vscroll.color_index, buffer, vscroll.print_flags);
			}
		}

		if (!newline) {
			break;
		}
		line = newline + 1;
	}
}

} // namespace

// The GlobalTrigger test, as TRNG's (0x1005b994): the parameter must name the
// completed string exactly, and a true answer USES the completion up. (The
// port's "0 = any string" is gone with it; no installed trigger asks for 0.)
bool NGIsVerticalScrollComplete(uint16_t string_id) {
	if (!vscroll_completed_latched || string_id != vscroll_completed_string_id) {
		return false;
	}
	vscroll_completed_latched = false;
	vscroll_completed_string_id = 0;
	return true;
}

// GT_VSCROLL_LAST_VISIBLE. TRNG's test (0x1005b9d3) compares its parameter
// with ONE word, exactly, and sets the word back to "none"; the drawer writes
// the string into that word on every frame its last row is on screen
// (0x100bece4, after PrintString's own test) and a new 201 / 205, a completion,
// the level start and a load clear it. The port answers per scroll instead -
// "is this string's last row on screen" - which is what the word says for one
// scroll at a time. With several on screen TRNG's word holds the one drawn
// LAST, in the order of its shared 100-record list (a new record takes the
// first free slot, 0x1003aa64); that order is not modelled, and read literally
// it would hold up a credits chain once a new block took an early slot, which
// the TRBiohazard footage does not show. Since log 972 the match is exact: the
// port's "0 = any string" is gone (no installed trigger asks for 0), as for
// GT_VSCROLL_COMPLETE in log 954.
bool NGIsVerticalScrollLastRowVisible(uint16_t string_id) {
	for (int32_t i = 0; i < MAX_VSCROLLS; i++) {
		if (vscrolls[i].active && vscrolls[i].last_row_visible && vscrolls[i].string_id == string_id) {
			return true;
		}
	}
	return false;
}

bool NGIsVerticalScrollActive() {
	for (int32_t i = 0; i < MAX_VSCROLLS; i++) {
		if (vscrolls[i].active) {
			return true;
		}
	}
	return wait_escape.active;
}

void NGShowWaitEscapePrompt(uint16_t string_id, uint16_t print_text_id, bool ng_extra_string, bool freeze_game) {
	const char* text = ng_extra_string
	                   ? NGGetString((int16_t)(string_id | 0x8000))
	                   : NGGetString((int16_t)string_id);
	if (!text || !text[0]) {
		NGLog(NG_LOG_TYPE_ERROR, "Wait-Escape prompt: string %u is empty", string_id);
		return;
	}

	wait_escape = WaitEscapeState();
	wait_escape.active = true;
	wait_escape.text = text;
	wait_escape.freeze_game = freeze_game;
	ng_wait_escape_debounce = true;

	// Flipeffects 209 / 210 test the record before they come here (log 1220);
	// 148 / 149 and the debug hook have none.
	if (NGPrintTextDefined(print_text_id)) {
		const NG_PRINT_TEXT& record = current_print_texts[print_text_id];
		// An IGNORE colour is CL_WHITE since the parse (log 1220) - until then it
		// came out the fallback grey here; colour 0 is shade slot 0, neutral.
		wait_escape.rgb = NGResolveClColor(record.color_cl == 0 ? (uint16_t)CL_WHITE : record.color_cl);
		wait_escape.font_type_ft = record.font_type_ft;
		wait_escape.x_position = record.x_position;
		wait_escape.y_position = record.y_position;
		wait_escape.print_text_id = print_text_id;
	}

	if (T4P_GETENV("T4P_DEBUG_VSCROLL")) {
		fprintf(stderr, "VSCROLL: wait-escape prompt string=%u record=%u ft=%#06x rgb=%#08x x=%d y=%d\n",
		        string_id, print_text_id, wait_escape.font_type_ft, wait_escape.rgb,
		        wait_escape.x_position, wait_escape.y_position);
		fflush(stderr);
	}
}

// Escape dismisses the prompt. Nothing used to clear `active` at all, so every
// wait-Escape prompt in the engine - the vertical-scroll one included - stayed
// on screen for the rest of the level once shown.
//
// Debounced the way the diary is: the frame the prompt appears still carries
// whatever key ran the trigger, and acting on it would dismiss instantly.
void NGWaitEscapeProcess() {
	if (!wait_escape.active) {
		return;
	}

	// A FREEZING prompt (flipeffects 148/149) must read the RAW Escape key,
	// not the composed command word: TRNG's own wait loop (the mode-6 branch
	// of its per-frame callback, 0x1007b85e in Tomb_NextGeneration.dll) spins
	// on GetAsyncKeyState(VK_ESCAPE) until a press and then the release, so
	// it is immune to flipeffect 51's command disable - and levels routinely
	// pair the two: Kitten3's Leon dialogue disables ALL commands (flip 51,
	// <&>=0, forever) before its first wait-Escape box, only re-enabling them
	// (flip 52) after the last one. Dismissing on dbinput alone deadlocked
	// there: NGValidateAgainstBlockedInput() wiped IN_DESELECT before this
	// ever ran, and the freeze kept the re-enabling trigger from firing.
	// Press AND release, as there: closed at the press, a key still held was the next
	// message's press (log 1256). IN_DESELECT: a gamepad has no Escape key.
	if (wait_escape.freeze_game) {
		if (IsKeyPressed(T4P_KEY_ESCAPE) || (keys_held_this_frame & IN_DESELECT)) {
			wait_escape.raw_escape_pressed = true;
		} else if (wait_escape.raw_escape_pressed) {
			NGClearWaitEscape();

			if (T4P_GETENV("T4P_DEBUG_VSCROLL")) {
				fprintf(stderr, "VSCROLL: wait-escape prompt dismissed (raw Escape)\n");
				fflush(stderr);
			}
		}
		return;
	}

	if (ng_wait_escape_debounce) {
		ng_wait_escape_debounce = (dbinput != 0);
		return;
	}

	if (dbinput & IN_DESELECT) {
		NGClearWaitEscape();

		if (T4P_GETENV("T4P_DEBUG_VSCROLL")) {
			fprintf(stderr, "VSCROLL: wait-escape prompt dismissed\n");
			fflush(stderr);
		}
	}
}

// True only while a prompt that asked to FREEZE is up - what ControlPhase uses
// to hold the game still, the same shape as Lara's Diary.
void NGShowWaitEscapePrintString(uint16_t string_id, bool ng_extra_string) {
	NGShowWaitEscapePrompt(string_id, NG_WAIT_ESCAPE_NO_RECORD, ng_extra_string, true);
	if (wait_escape.active) {
		wait_escape.legend_slot = ng_extra_string ? 1 : 2;
		wait_escape.legend_string = string_id;
	}
}

bool NGIsWaitEscapeFreezingGame() {
	return wait_escape.active && wait_escape.freeze_game;
}

void NGDrawWaitEscapePrompt() {
	if (!wait_escape.active || !wait_escape.text || wait_escape.legend_slot) {
		return;
	}
	if (NGGetDrawState() == NG_DRAW_STATE_BLANK) {
		return;
	}
	if (wait_escape.print_text_id < MAX_NG_PRINT_TEXTS &&
	    NGTextBlinkHidden(&current_print_texts[wait_escape.print_text_id], false)) {
		return;
	}

	int32_t size = phd_winheight * VSCROLL_TEXT_HEIGHT_PERMILLE / 1000;
	if (size < 8) {
		size = 8;
	}

	// The FT_ low bits are a position preset (the manual's own values:
	// 1 BOTTOM_CENTER, 2 TOP_CENTER, 3 CENTER_CENTER, 4 TOP_LEFT, 5 TOP_RIGHT,
	// 6 BOTTOM_LEFT, 7 BOTTOM_RIGHT). An x AND a y win over it, left aligned:
	// TRNG's AggiornaPosStringa takes the record's coordinates whenever both are
	// given and the preset only otherwise - the manual's "Set two valid values in
	// these two fields the further FT_ value to set the position will be
	// ignored". Until log 1220 the preset won here; Peak Pyramid's record 51
	// (FT IGNORE, x = y = 1000, below the screen in TRNG) only stayed hidden
	// because the raw IGNORE word matched no preset.
	int32_t x = 0;
	int32_t y = 0;
	uint16_t flags = 0;
	int32_t bottom = phd_winheight - size * 2;

	const int32_t preset = (wait_escape.x_position >= 0 && wait_escape.y_position >= 0)
	                       ? -1 : (int32_t)(wait_escape.font_type_ft & 0x000f);
	switch (preset) {
		case 1: x = phd_winwidth / 2; y = bottom; flags = FF_CENTER; break;
		case 2: x = phd_winwidth / 2; y = size; flags = FF_CENTER; break;
		case 3: x = phd_winwidth / 2; y = phd_winheight / 2; flags = FF_CENTER; break;
		case 0:   // no preset and no x / y: TRNG's top left, as 4
		case 4: x = size; y = size; break;
		case 5: x = phd_winwidth - size; y = size; flags = FF_RJUSTIFY; break;
		case 6: x = size; y = bottom; break;
		case 7: x = phd_winwidth - size; y = bottom; flags = FF_RJUSTIFY; break;
		default:
			// No preset: use the record's own coordinates, which are pixels at
			// the 1024x768 reference resolution.
			x = (wait_escape.x_position >= 0)
			    ? (int32_t)wait_escape.x_position * phd_winwidth / 1024
			    : phd_winwidth / 2;
			y = (wait_escape.y_position >= 0)
			    ? (int32_t)wait_escape.y_position * phd_winheight / 768
			    : bottom;
			if (wait_escape.x_position < 0) {
				flags = FF_CENTER;
			}
			break;
	}

	if (!NGPrintTrueTypeString(x, y, wait_escape.rgb, size, wait_escape.text, flags)) {
		PrintString((int16_t)x, (int16_t)y, 0, wait_escape.text, flags);
	}
}

bool NGConsumeEscapeForTextPrompt() {
	// Debounced: only a fresh press dismisses, so holding Escape cannot also
	// leak through to the inventory on the following frame.
	static bool escape_was_down = false;
	bool escape_down = IsKeyPressed(T4P_KEY_ESCAPE) != 0;
	bool fresh_press = escape_down && !escape_was_down;
	escape_was_down = escape_down;

	if (!fresh_press) {
		return false;
	}
	if (!wait_escape.active && !NGIsVerticalScrollActive()) {
		return false;
	}

	if (T4P_GETENV("T4P_DEBUG_VSCROLL")) {
		fprintf(stderr, "VSCROLL: Escape dismissed prompt=%d scroll=%d\n",
		        (int32_t)wait_escape.active, (int32_t)NGIsVerticalScrollActive());
		fflush(stderr);
	}

	NGClearWaitEscape();
	NGAbortVerticalScroll();
	return true;
}

bool NGIsWaitEscapePromptActive() {
	return wait_escape.active;
}

void NGResetVerticalScroll() {
	for (int32_t i = 0; i < MAX_VSCROLLS; i++) {
		vscrolls[i] = VScrollState();
	}
	for (int32_t i = 0; i < MAX_HSCROLLS; i++) {
		hscrolls[i] = HScrollState();
	}
	vscroll_next_seq = 1;
	vscroll_completed_latched = false;
	vscroll_completed_string_id = 0;
	NGClearWaitEscape();
}

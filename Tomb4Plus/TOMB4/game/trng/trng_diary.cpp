#include "../../tomb4/pch.h"
#include "../../tomb4/legacy_saves.h"

#include <string>
#include <vector>

#include "trng_diary.h"
#include "trng.h"
#include "trng_default_font.h"
#include "../../specific/trng_unicode_text.h"
#include "trng_script_parser.h"
#include "trng_vscroll.h"
#include "../sound.h"

#include "../control.h"
#include "../gameflow.h"
#include "../text.h"
#include "../../specific/input.h"
#include "../../specific/3dmath.h"
#include "../../specific/trng_background.h"
#include "../../specific/trng_ttf_font.h"
#include "../../specific/audio.h"
#include "../../specific/polyinsert.h"
#include "../../specific/output.h"
#include "../../specific/texture.h"

namespace {

struct NGDiaryState {
	uint16_t entries[MAX_NG_DIARY_ENTRIES];
	int32_t count;
	// The opening page (log 1011). TRNG keeps the Diary= record's FirstString as
	// the first entry of ONE list, and a savegame or the hub's Lara block replaces
	// the whole list - so a diary carried from another level opens on THAT
	// level's FirstString. Unset (zeroed at every level setup) = the record's.
	bool first_set;
	uint16_t first_word;   // an NG string word as the Diary= record holds it; 0xffff = none
};

NGDiaryState ng_diaries[MAX_NG_DIARIES];

int32_t ng_open_diary = -1;      // 1-based diary id, or -1
int32_t ng_open_page = 0;
int32_t ng_pending_open = -1;
bool ng_diary_debounce = false;  // swallow the keypress that opened it
bool ng_diary_leaving = false;   // the closing key is down: the page stays until it is let go

// LDF_ZOOM_START, the page growing as the diary opens (log 1227). ZoomImageDiario (1.3.0.7
// 0x10022571, 2015 build 0x10022bec; called at 0x10024a4f): the finished page, text and all, in 20
// steps from a tenth of the screen about its centre, one a drawn frame - its clock (8 ms a step) is
// faster than S_DumpScreen's wait of 1/30 second. The twentieth step sets no rectangle, so the
// nineteenth is drawn twice; then the page stands. No key is read meanwhile, and behind the page is
// a copy of the screen, bars and texts with it.
const int32_t DIARY_ZOOM_FRAMES = 20;
int32_t ng_diary_zoom_frame = 0;         // 1 .. 20 while the page grows, 0 = it stands
int32_t ng_diary_page_first = -1;        // the page's first entry in this frame's sort list
std::vector<char> ng_diary_screen;       // the last frame's bars, pictures and texts
int32_t ng_diary_screen_generation = -1; // the texture pool they belong to

bool DiaryIndexValid(uint16_t diary_id, const char *who) {
	if (diary_id >= 1 && diary_id <= MAX_NG_DIARIES) {
		return true;
	}
	NGLog(NG_LOG_TYPE_ERROR, "%s: diary id %u out of range (1-%d)", who, diary_id, MAX_NG_DIARIES);
	return false;
}

// The diary's own WindowsFont records, resolved the same way the subtitle
// renderer resolves its own (see gameflow.cpp) - size is authored against
// TRNG's 1024x768 reference screen.
const NG_WINDOWS_FONT *DiaryFont(uint16_t font_id) {
	if (font_id >= MAX_NG_WINDOWS_FONTS) {
		return nullptr;
	}
	const NG_WINDOWS_FONT *font = &current_windows_fonts[font_id];
	return font->size_font ? font : nullptr;
}

int32_t DiaryFontPixelSize(const NG_WINDOWS_FONT *font, int32_t fallback) {
	if (!font) {
		return fallback;
	}
	int32_t size = (int32_t)((int64_t)font->size_font * phd_winheight / 768);
	return size < 8 ? 8 : size;
}

uint32_t DiaryFontColor(const NG_WINDOWS_FONT *font, uint32_t fallback) {
	return font ? font->text_rgb : fallback;
}

// The WindowsFont record's own alignment bits, as FF_ flags for the printer.
// TRNG's diary text is GDI DrawText inside the frame rect, so the alignment
// comes from the record (Requiem: title WFF_CENTER_ALIGN, body
// WFF_LEFT_ALIGN); a record without any alignment bit falls back to
// `fallback`. Before this the body was always centred, which is what made
// the page look nothing like either reference frame.
uint16_t DiaryAlignFlags(const NG_WINDOWS_FONT *font, uint16_t fallback) {
	if (!font) {
		return fallback;
	}
	if (font->windows_font_flags & NG_WFF_CENTER_ALIGN) return FF_CENTER;
	if (font->windows_font_flags & NG_WFF_RIGHT_ALIGN) return FF_RJUSTIFY;
	if (font->windows_font_flags & NG_WFF_LEFT_ALIGN) return 0;
	return fallback;
}

int32_t DiaryAlignX(uint16_t ff, int32_t rect_x, int32_t rect_w) {
	if (ff & FF_CENTER) return rect_x + rect_w / 2;
	if (ff & FF_RJUSTIFY) return rect_x + rect_w;
	return rect_x;
}

// Print one diary text block with its WindowsFont record's face and style:
// WFF_BOLD/ULTRA_BOLD and WFF_ITALIC as the renderer's faux styles, and
// WFF_SHADOW as the pre-pass the DLL draws (0x10023e00: size/6 right, half
// that down, in the record's ShadowColorRgbId - shaved to size/9 exactly as
// gameflow.cpp's WTEXT shadow is, and for the same reason: our faux-bold
// shadow reads heavier than GDI's). Requiem's title font is
// WFF_BOLD+WFF_SHADOW+WFF_CENTER_ALIGN, and both reference frames show
// "Paris" bold with a dark drop shadow; the body font carries no style.
// Arm the TrueType renderer with a WindowsFont record's face and style - what
// the next print (or measure, or line-advance query) will use.
static void DiaryArmFont(const NG_WINDOWS_FONT *font, float z_bias) {
	const char *face = (font && font->window_font_name != 0xffff) ? NGGetString((int16_t)font->window_font_name) : NULL;
	const uint16_t wff = font ? font->windows_font_flags : 0;
	NGSetTrueTypeStyle(NGWindowsFontBold(wff), (wff & NG_WFF_ITALIC) != 0, false, false, z_bias);
	NGSetTrueTypeWindowsFontFace(face, wff);
}

// `turn` turns the text a quarter about (x, y) - the binoculars' turned readout; every diary
// print passes 0, and a turned font there is drawn upright (NGNoteUprightTurnedFont).
void DiaryPrintText(const NG_WINDOWS_FONT *font, int32_t x, int32_t y, uint32_t rgb, int32_t size,
                    const char *raw_text, uint16_t ff, int32_t turn = 0) {
	// Another script (log 1324); a text that has come through here already is left alone.
	const std::string shown = NGWindowsFontRecordText(font, raw_text);
	const char *text = shown.c_str();
	const char *face = (font && font->window_font_name != 0xffff) ? NGGetString((int16_t)font->window_font_name) : NULL;
	const uint16_t wff = font ? font->windows_font_flags : 0;
	const bool bold = NGWindowsFontBold(wff);
	const bool italic = (wff & NG_WFF_ITALIC) != 0;
	if (turn == 0)
		NGNoteUprightTurnedFont(font, "the diary");

	if (wff & NG_WFF_SHADOW) {
		const uint32_t shadow_rgb = font->shadow_rgb;
		int32_t off = size / 9;
		if (off < 3) off = 3;
		// The z bias sorts the shadow BEHIND the main pass (see gameflow.cpp).
		NGSetTrueTypeStyle(bold, italic, false, false, 8.0F);
		NGSetTrueTypeWindowsFontFace(face, wff);
		NGSetTrueTypeQuarterTurn(turn);
		NGPrintTrueTypeString(x + off, y + off / 2, shadow_rgb, size, text, ff);
	}

	NGSetTrueTypeStyle(bold, italic, false, false, 0.0F);
	NGSetTrueTypeWindowsFontFace(face, wff);
	NGSetTrueTypeQuarterTurn(turn);
	if (!NGPrintTrueTypeString(x, y, rgb, size, text, ff)) {
		// The TrueType renderer refuses any byte outside latin-1, which diary
		// prose can hit. Fall back to the classic font rather than showing a
		// blank page.
		PrintString(x, y, 6, text, ff);
	}
}

// A diary "string" is not a page of prose - it is a DOCUMENT. The manual's own
// worked example (its "text for Lara's Diary" sample) shows the format:
//
//     <FORMAT>
//     #TITLE_FONT#=1
//     #TEXT_FONT#=2
//     #PAGE_LAYOUT#=PL_WIDE_IMAGE+PL_ADD_INFO_BAR
//     #BG_IMAGE#=1
//     #POP_IMAGE#=2
//     #TITLE#=Mission Organizer
//     #FRAME_T1#=520,10,400,500
//     <END_FORMAT>
//     ...the page's body text...
//     #END_PAGE#
//     <FORMAT> ...second page... <END_FORMAT> ...
//
// so pagination and layout come from the CONTENT, not from the Diary= record -
// which is why an early attempt to treat one string as one page, styled from
// Diary= alone, put the wrong thing on screen. Diary= supplies the DEFAULTS; a
// page's own <FORMAT> block overrides them.
//
// Frame rects are per-mille of the screen - confirmed against the DLL, which
// scales every frame field by `round(screen_dim * field / 1000.0f)`
// (Tomb_NextGeneration.dll 0x100221f1; the literal 1000.0f is at 0x447a0000).
// x and w scale by the screen WIDTH, y and h by its HEIGHT.
//
// PL_ page layouts. The low three bits select one of seven preset layouts; the
// two high flags are additive. Values from the manual's PL_ mnemonics.
#define NG_PL_LAYOUT_MASK      0x0007
#define NG_PL_ADD_INFO_BAR     0x0100
#define NG_PL_CUSTOM_LAYOUT    0x0200
#define NG_PL_FIX_WIDE_SCREEN  0x0400

// The preset frames, transcribed from the three tables the DLL indexes with
// `layout & 7` (0x101543a8 image, 0x10154428 text frame 1, 0x101544a8 text
// frame 2 - the copies are at 0x10023144, 0x1002318d and 0x100231d5, each
// 16 bytes = four int32 per row). A row of -1 means "this layout has no such
// frame". Row 0 is unused: layout 0 means "the page brings its own frames".
//
// They read exactly as the manual describes each layout, which is the check
// that they are not mis-assigned: PL_LEFT_IMAGE's image is the top-LEFT 43%,
// PL_RIGHT_IMAGE's the top-RIGHT, PL_CENTRAL_IMAGE's a centred 53%, and
// PL_WIDE_IMAGE's spans 3.6%..96.5% - the manual's "fit 90% of the screen".
const int32_t NG_PL_FRAME_IMAGE[8][4] = {
	{  -1,  -1,  -1,  -1},   // 0 - custom / none
	{  73,  79, 380, 397},   // 1 PL_DOUBLE_PAGE
	{  29,  38, 434, 414},   // 2 PL_LEFT_IMAGE
	{  29,  38, 434, 414},   // 3 PL_LEFT_IMAGE_LOGO
	{ 524,  25, 448, 436},   // 4 PL_RIGHT_IMAGE
	{ 524,  25, 448, 436},   // 5 PL_RIGHT_IMAGE_LOGO
	{ 229,  16, 527, 468},   // 6 PL_CENTRAL_IMAGE
	{  36,  22, 929, 442},   // 7 PL_WIDE_IMAGE
};
const int32_t NG_PL_FRAME_TEXT1[8][4] = {
	{  -1,  -1,  -1,  -1},
	{  73, 500, 380, 436},
	{ 495,  41, 473, 414},
	{  21, 495, 954, 462},
	{  21,  32, 473, 464},
	{  24, 511, 953, 449},
	{  24, 524, 953, 442},
	{  36, 498, 927, 465},
};
const int32_t NG_PL_FRAME_TEXT2[8][4] = {
	{  -1,  -1,  -1,  -1},
	{ 555,  79, 380, 857},
	{  21, 495, 954, 462},
	{  -1,  -1,  -1,  -1},
	{  24, 511, 953, 449},
	{  -1,  -1,  -1,  -1},
	{  -1,  -1,  -1,  -1},
	{  -1,  -1,  -1,  -1},
};

// PL_ADD_INFO_BAR reserves the bottom tenth of the screen for the background
// image's own key legend, by pulling a text frame's BOTTOM up to 900 per-mille
// (DLL 0x1002324b / 0x1002326e - literally `h = 900 - y`). It applies to text
// frame 1 only for the layouts whose frame 1 is not already a top corner
// (1, 3, 5, 6, 7), and to text frame 2 always. It never touches the image.
#define NG_PL_INFO_BAR_BOTTOM 900

struct NGDiaryPage {
	const char *body = nullptr;
	int32_t body_length = 0;
	// Whatever stands BEFORE the page's <FORMAT> block. TRNG cuts the block out
	// of the page's text and prints what is left (DLL 0x100e94e6: the tail is
	// copied over the block), so this is body text ahead of the rest. In
	// practice it is the second line break of a "#END_PAGE#\n\n<FORMAT>" - one
	// blank line at the top of the page (Easter Gardens, Requiem).
	const char *prefix = nullptr;
	int32_t prefix_length = 0;
	char title[512] = {0};   // a title in another script is four hex digits per letter
	int32_t title_font = -1;
	int32_t text_font = -1;
	int32_t bg_image = -1;
	int32_t pop_image = -1;
	int32_t layout = -1;                            // PL_ word; -1 = use the Diary= default
	int32_t image_rect[4] = {-1, -1, -1, -1};       // per-mille l/t/w/h; -1 = take the layout's
	int32_t text_rect[4] = {-1, -1, -1, -1};
	int32_t text_rect2[4] = {-1, -1, -1, -1};
	int32_t bg_audio = -1;                          // #BG_AUDIO#= track; -1 = none (reset per page, as TRNG)
};

// The PL_ mnemonics, so a page's own #PAGE_LAYOUT#= can name them the way the
// script does. NG_Center resolves these before writing the record, so the
// numeric form is what a Diary= record carries; a page tag is raw script text
// and may carry either.
struct NGPageLayoutName { const char *name; int32_t value; };
const NGPageLayoutName NG_PL_NAMES[] = {
	{"PL_DOUBLE_PAGE", 1}, {"PL_LEFT_IMAGE_LOGO", 3}, {"PL_LEFT_IMAGE", 2},
	{"PL_RIGHT_IMAGE_LOGO", 5}, {"PL_RIGHT_IMAGE", 4}, {"PL_CENTRAL_IMAGE", 6},
	{"PL_WIDE_IMAGE", 7}, {"PL_ADD_INFO_BAR", NG_PL_ADD_INFO_BAR},
	{"PL_CUSTOM_LAYOUT", NG_PL_CUSTOM_LAYOUT}, {"PL_FIX_WIDE_SCREEN", NG_PL_FIX_WIDE_SCREEN},
};

// "PL_WIDE_IMAGE+PL_ADD_INFO_BAR", "7+256" or "263" all parse. Longer names are
// listed first above so PL_LEFT_IMAGE_LOGO is not eaten by PL_LEFT_IMAGE.
int32_t DiaryParseLayout(const char *val, int32_t len) {
	int32_t total = 0;
	bool any = false;
	int32_t i = 0;
	while (i < len) {
		while (i < len && (val[i] == ' ' || val[i] == '+' || val[i] == '\r')) i++;
		if (i >= len) break;
		if (val[i] >= '0' && val[i] <= '9') {
			total += atoi(val + i);
			any = true;
			while (i < len && val[i] >= '0' && val[i] <= '9') i++;
			continue;
		}
		bool matched = false;
		for (const NGPageLayoutName &n : NG_PL_NAMES) {
			int32_t nl = (int32_t)strlen(n.name);
			if (len - i >= nl && strncmp(val + i, n.name, nl) == 0) {
				total += n.value;
				any = true;
				i += nl;
				matched = true;
				break;
			}
		}
		if (!matched) {
			i++;   // an unknown token: skip a byte and keep looking
		}
	}
	return any ? total : -1;
}

bool DiaryTagValue(const char *line, int32_t line_len, const char *tag, const char **out, int32_t *out_len) {
	int32_t tag_len = (int32_t)strlen(tag);
	if (line_len <= tag_len || strncmp(line, tag, tag_len) != 0) {
		return false;
	}
	*out = line + tag_len;
	*out_len = line_len - tag_len;
	return true;
}

// Split `text` into pages on #END_PAGE#, parse page `want`'s <FORMAT> header.
// Returns false when that page does not exist.
bool DiaryParsePage(const char *text, int32_t want, NGDiaryPage *page, int32_t *out_total) {
	int32_t total = 0;
	const char *p = text;
	const char *page_start = text;
	bool found = false;

	while (true) {
		const char *brk = strstr(p, "#END_PAGE#");
		const char *page_end = brk ? brk : (text + strlen(text));

		if (total == want) {
			found = true;
			page->body = page_start;
			page->body_length = (int32_t)(page_end - page_start);
		}

		total++;
		if (!brk) {
			break;
		}
		p = brk + strlen("#END_PAGE#");
		// The next page starts ONE character after the tag - the line break
		// that follows it in every script (DLL 0x100229c5: tag position +
		// strlen + 1).
		if (*p) {
			p++;
		}
		page_start = p;
	}

	*out_total = total > 0 ? total : 1;
	if (!found) {
		return false;
	}

	// Pull the <FORMAT> header off the front of the page, line by line.
	const char *fmt = strstr(page->body, "<FORMAT>");
	const char *fmt_end = strstr(page->body, "<END_FORMAT>");
	if (!fmt || !fmt_end || fmt > page->body + page->body_length || fmt_end < fmt) {
		return true;   // no header: the whole page is body text
	}

	const char *line = fmt + strlen("<FORMAT>");
	while (line < fmt_end) {
		const char *eol = strchr(line, '\n');
		if (!eol || eol > fmt_end) {
			eol = fmt_end;
		}
		int32_t len = (int32_t)(eol - line);
		while (len > 0 && (line[0] == ' ' || line[0] == '\r')) { line++; len--; }
		while (len > 0 && (line[len - 1] == ' ' || line[len - 1] == '\r')) { len--; }

		const char *val = nullptr;
		int32_t val_len = 0;
		if (DiaryTagValue(line, len, "#TITLE_FONT#=", &val, &val_len)) {
			page->title_font = atoi(val);
		} else if (DiaryTagValue(line, len, "#TEXT_FONT#=", &val, &val_len)) {
			page->text_font = atoi(val);
		} else if (DiaryTagValue(line, len, "#BG_IMAGE#=", &val, &val_len)) {
			page->bg_image = atoi(val);
		} else if (DiaryTagValue(line, len, "#POP_IMAGE#=", &val, &val_len)) {
			page->pop_image = atoi(val);
		} else if (DiaryTagValue(line, len, "#FRAME_IMG#=", &val, &val_len)) {
			sscanf(val, "%d,%d,%d,%d", &page->image_rect[0], &page->image_rect[1],
			       &page->image_rect[2], &page->image_rect[3]);
		} else if (DiaryTagValue(line, len, "#TITLE#=", &val, &val_len)) {
			int32_t n = val_len < (int32_t)sizeof(page->title) - 1 ? val_len : (int32_t)sizeof(page->title) - 1;
			memcpy(page->title, val, n);
			page->title[n] = 0;
		} else if (DiaryTagValue(line, len, "#FRAME_T1#=", &val, &val_len)) {
			sscanf(val, "%d,%d,%d,%d", &page->text_rect[0], &page->text_rect[1],
			       &page->text_rect[2], &page->text_rect[3]);
		} else if (DiaryTagValue(line, len, "#FRAME_T2#=", &val, &val_len)) {
			sscanf(val, "%d,%d,%d,%d", &page->text_rect2[0], &page->text_rect2[1],
			       &page->text_rect2[2], &page->text_rect2[3]);
		} else if (DiaryTagValue(line, len, "#PAGE_LAYOUT#=", &val, &val_len)) {
			page->layout = DiaryParseLayout(val, val_len);
		} else if (DiaryTagValue(line, len, "#BG_AUDIO#=", &val, &val_len)) {
			// TRNG (0x10022F10) keeps the value only when it parses as a number,
			// logging "ERROR DIARY. Non valid value (%s) in tag #BG_AUDIO#=" otherwise.
			char num[16] = {0};
			memcpy(num, val, val_len < 15 ? val_len : 15);
			char *end = nullptr;
			long v = strtol(num, &end, 10);
			if (end != num && *end == 0)
				page->bg_audio = (int32_t)v;
			else
				NGLog(NG_LOG_TYPE_ERROR, "Diary: non valid value (%s) in tag #BG_AUDIO#=", num);
		}

		line = eol + 1;
	}

	// The body is whatever follows <END_FORMAT> - less ONE line break directly
	// behind the tag, which TRNG removes with the block (DLL 0x100e94c3). It
	// matters to a page that is laid out with lines of blanks: one line more
	// and The Cursed Conundrum's prose starts a line lower than on the original.
	const char *body = fmt_end + strlen("<END_FORMAT>");
	if (body < page->body + page->body_length && *body == '\n') {
		body++;
	}
	page->prefix = page->body;
	page->prefix_length = (int32_t)(fmt - page->body);
	page->body_length -= (int32_t)(body - page->body);
	page->body = body;
	if (page->body_length < 0) {
		page->body_length = 0;
	}
	return true;
}

// Fill in whatever the page did not state itself from the layout's preset
// frames, then apply PL_ADD_INFO_BAR. Mirrors the DLL's own order
// (0x10023120 onwards): defaults first, info bar second, and only then is
// anything converted to pixels.
// Whether source line `index` of `body` has no characters at all - a bare
// newline, which TRNG skips at the head of the second frame's text, where a
// line of spaces is kept.
static bool DiarySourceLineIsEmpty(const char *body, int32_t index) {
	const char *p = body;
	for (int32_t i = 0; i < index; i++) {
		const char *eol = strchr(p, '\n');
		if (!eol) {
			return false;
		}
		p = eol + 1;
	}
	return *p == '\n';
}

// One source line of a diary body as display lines of at most `width_px`.
// What DrawText (DT_WORDBREAK) does with it: the spacing inside the line is
// kept as written, and a line that is empty or holds NOTHING BUT SPACES is
// still a line with a line's height. That last case is how an author steps
// text down a page - The Cursed Conundrum's diary opens every page with
// seventeen lines of blanks, so that the prose starts at the top of the right
// hand page beside the photo on the left. Dropping them (as this did until
// log 787) put the text on the book's cover.
static void DiaryWrapSourceLine(const char *p, int32_t len, int32_t width_px, int32_t pixel_size,
                                std::vector<std::string> &out) {
	std::string line;
	int32_t i = 0;
	while (i < len) {
		int32_t ws = i;
		while (i < len && p[i] == ' ') i++;
		int32_t we = i;
		while (i < len && p[i] != ' ') i++;
		if (i == we) {
			break;   // trailing spaces
		}
		std::string word(p + we, (size_t)(i - we));
		std::string candidate = line + std::string(p + ws, (size_t)(we - ws)) + word;

		// Measure through the same stretch the draw will use, or the wrap
		// is computed for a narrower line than the one drawn.
		NGSetTrueTypeWindowsFontMetrics();
		if (!line.empty() && NGMeasureTrueTypeString(candidate.c_str(), pixel_size) > width_px) {
			out.push_back(line);
			line = word;
		} else {
			line = candidate;
		}
	}
	out.push_back(line);
}

// DrawText (DT_WORDBREAK) of any text in the armed WindowsFont, as display lines: every
// newline of the text ends one, the last one starts no further (the InputBox, log 1212).
static void WrapText(const char *text, int32_t width_px, int32_t pixel_size, std::vector<std::string> &out) {
	if (NGIsUnicodeText(text)) {
		out = NGWrapTrueTypeUnicodeText(text, width_px, pixel_size);
		return;
	}
	for (const char *p = text; *p; ) {
		const char *eol = strchr(p, '\n');
		DiaryWrapSourceLine(p, eol ? (int32_t)(eol - p) : (int32_t)strlen(p), width_px, pixel_size, out);
		if (!eol)
			break;
		p = eol + 1;
	}
}

// Word-wrap `body` to `width_px` and divide it between the page's two text
// frames the way TRNG does (Tomb_NextGeneration.dll 0x10023737, called from the
// page's text routine 0x1002411f):
//
//   * the whole body is measured (DrawText with DT_CALCRECT) against the first
//     frame's height; while it is too tall, it is cut back to the PREVIOUS
//     NEWLINE OF THE SOURCE. So the split never falls inside a line the author
//     wrote, however that line wraps;
//   * what is left starts after that newline, and newlines that follow it
//     directly are skipped - EMPTY lines only, a line of spaces stays;
//   * when not even the first source line fits, the original draws the whole
//     body in frame 1 (clipped by the rect) and once more in frame 2. Here it
//     goes to frame 2 alone when there is one.
//
// `line_advance` is the renderer's own (NGTrueTypeLineAdvance) - GDI's cell
// height plus external leading, which the DLL asks for (format 0xA50 has
// DT_EXTERNALLEADING). The older split counted lines of size * 6 / 5 and so
// gave frame 1 fewer lines than the original does.
void DiaryWrapBody(const char *body, int32_t width_px, int32_t pixel_size, int32_t frame_h_px,
                   float line_advance, bool has_second_frame,
                   char *out1, size_t out1_size, char *out2, size_t out2_size) {
	out1[0] = 0;
	out2[0] = 0;

	// A text in another script is wrapped by its own rules and keeps its mark in front of
	// each frame's part (specific/trng_unicode_text.h).
	const bool marked = NGIsUnicodeText(body);
	if (marked) {
		body += NG_UTF8_MARK_LENGTH;
	}

	// Display lines per source line.
	std::vector<std::vector<std::string>> src;
	const char *p = body;
	while (*p) {
		const char *eol = strchr(p, '\n');
		int32_t src_len = eol ? (int32_t)(eol - p) : (int32_t)strlen(p);
		src.emplace_back();
		if (marked) {
			for (const std::string &line : NGWrapTrueTypeUnicodeText((NG_UTF8_MARK + std::string(p, (size_t)src_len)).c_str(), width_px, pixel_size)) {
				src.back().push_back(line.substr(NG_UTF8_MARK_LENGTH));
			}
		} else {
			DiaryWrapSourceLine(p, src_len, width_px, pixel_size, src.back());
		}
		if (!eol) {
			break;
		}
		p = eol + 1;
	}

	const int32_t n = (int32_t)src.size();
	int32_t total = 0;
	for (const auto &lines : src) {
		total += (int32_t)lines.size();
	}

	if (line_advance < 1.0F) {
		line_advance = 1.0F;
	}

	// Cut back one source line at a time until the prefix fits frame 1.
	int32_t k = n;
	int32_t prefix = total;
	while (k > 0 && (float)prefix * line_advance > (float)frame_h_px) {
		k--;
		prefix -= (int32_t)src[k].size();
	}

	int32_t rest = k;
	if (k == 0 && n > 0 && !has_second_frame) {
		k = n;        // nowhere else to put it: frame 1, as far as it goes
		rest = n;
	} else if (k > 0 && k < n) {
		while (rest < n && src[rest].size() == 1 && src[rest][0].empty() && DiarySourceLineIsEmpty(body, rest)) {
			rest++;
		}
	}

	auto emit = [marked](char *dst, size_t cap, size_t &off, bool &first, const std::string &text) {
		if (first && marked && cap > NG_UTF8_MARK_LENGTH) {
			memcpy(dst, NG_UTF8_MARK, NG_UTF8_MARK_LENGTH);
			off = NG_UTF8_MARK_LENGTH;
		}
		if (!first && off + 1 < cap) {
			dst[off++] = '\n';
		}
		first = false;
		for (size_t i = 0; i < text.size() && off + 1 < cap; i++) {
			dst[off++] = text[i];
		}
		dst[off] = 0;
	};

	size_t o1 = 0, o2 = 0;
	bool first1 = true, first2 = true;
	for (int32_t i = 0; i < k; i++) {
		for (const auto &text : src[i]) {
			emit(out1, out1_size, o1, first1, text);
		}
	}
	for (int32_t i = rest; i < n; i++) {
		for (const auto &text : src[i]) {
			emit(out2, out2_size, o2, first2, text);
		}
	}
}

void DiaryApplyLayout(const NG_DIARY *diary, NGDiaryPage *page) {
	int32_t layout = page->layout >= 0 ? page->layout : (int32_t)diary->page_layout;
	int32_t base = layout & NG_PL_LAYOUT_MASK;

	if (page->image_rect[0] == -1) {
		memcpy(page->image_rect, NG_PL_FRAME_IMAGE[base], sizeof(page->image_rect));
	}
	if (page->text_rect[0] == -1) {
		memcpy(page->text_rect, NG_PL_FRAME_TEXT1[base], sizeof(page->text_rect));
	}
	if (page->text_rect2[0] == -1) {
		memcpy(page->text_rect2, NG_PL_FRAME_TEXT2[base], sizeof(page->text_rect2));
	}

	if (layout & NG_PL_ADD_INFO_BAR) {
		if (page->text_rect[0] != -1 &&
		    (base == 1 || base == 3 || base == 5 || base == 6 || base == 7)) {
			page->text_rect[3] = NG_PL_INFO_BAR_BOTTOM - page->text_rect[1];
		}
		if (page->text_rect2[0] != -1) {
			page->text_rect2[3] = NG_PL_INFO_BAR_BOTTOM - page->text_rect2[1];
		}
	}
}

uint16_t DiaryFirstWord(const NG_DIARY *diary, const NGDiaryState &state) {
	return state.first_set ? state.first_word : diary->first_string;
}

const char *DiaryDocument(const NG_DIARY *diary, const NGDiaryState &state, int32_t entry) {
	// Entry 0 is the diary's own FirstString - its introduction document, set in
	// the Diary= record. Entries 1..n are the documents flipeffect 219 appended.
	//
	// NGGetString takes a SIGNED id: negative selects the NG-extra table (it
	// strips 0x8000 itself). Masking that bit off before calling reads the WRONG
	// TABLE - first_string 0x8020 came back as "Menkaure's Pyramid", a level
	// name. Diary= already carries the bit; flipeffect 219 carries a bare byte
	// that its own name calls an "Extra NG String", so that one gets it added.
	const uint16_t first = DiaryFirstWord(diary, state);
	if (first != 0xffff) {
		if (entry == 0) {
			return NGGetString((int16_t)first);
		}
		entry--;
	}
	if (entry < 0 || entry >= state.count) {
		// A diary with neither a FirstString nor any flipeffect-219 entries yet
		// still has ONE page: the Diary= record's own default BackGroundImageId,
		// with no prose. Kitten Adventure's rules/manual diary is exactly this -
		// its single page is the picture itself (IMAGE1.bmp already contains the
		// "SECRETS"/"BONUS LEVEL" text), never appended to by a trigger. Without
		// this, DiaryDocumentCount()'s forced minimum of 1 document points at a
		// document that does not exist, and the diary opens to a blank screen.
		if (entry == 0 && state.count == 0 && first == 0xffff) {
			return "";
		}
		return nullptr;
	}
	return NGGetString((int16_t)(state.entries[entry] | 0x8000));
}

int32_t DiaryDocumentCount(const NG_DIARY *diary, const NGDiaryState &state) {
	int32_t docs = state.count + (DiaryFirstWord(diary, state) != 0xffff ? 1 : 0);
	return docs > 0 ? docs : 1;
}

// T4P_DEBUG_FORCE_DIARY="<gc>:<id>,<page>" - open the viewer without a trigger
// or an inventory item, at a chosen page. (A diary item opens through
// NGProcessUsedInventoryItem - TRNG's patch 0x53 - while Lara stands, log 1162;
// `T4P_DEBUG_FORCE_USE_ITEM=<slot>` drives that path.)
void NGDiaryDebugForceOpen() {
	const char *spec_env = T4P_GETENV("T4P_DEBUG_FORCE_DIARY");
	if (!spec_env || gfCurrentLevel == 0) {
		return;
	}

	static int32_t applied_upto = -1;
	int32_t gc = 0, id = 1, page = 0;
	if (sscanf(spec_env, "%d:%d,%d", &gc, &id, &page) == 3) {
		if ((int32_t)GlobalCounter >= gc && gc > applied_upto) {
			applied_upto = gc;
			// T4P_DEBUG_DIARY_FILL="<diary>:<string>,<string>,...[;<diary>:...]"
			// (log 986): add these strings first, as flipeffect 219 would - a
			// fresh level's diary holds none of the pages it collects in play.
			if (const char *fill = T4P_GETENV("T4P_DEBUG_DIARY_FILL")) {
				const char *p = fill;
				while (*p) {
					char *end = nullptr;
					const long d = strtol(p, &end, 10);
					if (end == p || *end != ':') break;
					p = end + 1;
					while (*p && *p != ';') {
						const long s = strtol(p, &end, 10);
						if (end == p) break;
						NGDiaryAddString((uint16_t)d, (uint16_t)s);
						p = (*end == ',') ? end + 1 : end;
					}
					if (*p == ';') p++;
				}
			}
			fprintf(stderr, "T4P_DEBUG_FORCE_DIARY: opening diary %d at page index %d\n", id, page);
			fflush(stderr);
			if (NGGetDiary((int16_t)id)) {
				NGDiaryOpenAtIndex((uint16_t)id, page);
			}
		}
	}
}

// A diary is ONE document, not a list of them.
//
// TRNG concatenates every string the diary holds into a single buffer and only
// then splits it on `#END_PAGE#` (Tomb_NextGeneration.dll: the append loop at
// 0x10021e86 walks the diary's string list, reallocating and strcat-ing into the
// buffer at +0x198, and the page count at 0x10021f72 is "occurrences of
// #END_PAGE# in that buffer, plus one").
//
// That is not a detail of the implementation, it is the authoring contract, and
// Mists of Avalon depends on it: EVERY string flipeffect 219 appends to its
// diary STARTS with `#END_PAGE#`, because its job is to close the page the
// previous string left open. Parsing each string as a document of its own gives
// that leading `#END_PAGE#` an empty page in front of it - and since this
// level's diary background (image1.bmp) is solid black, each of those rendered
// as an ENTIRELY BLACK PAGE. Two appended notes, two black pages.
//
// The buffer is static and generous: MoA's Notes diary is ~40 pages of tag
// blocks and the whole thing is a few KB.
static char ng_diary_document[16384];

const char *NGDiaryBuildDocument(const NG_DIARY *diary, const NGDiaryState &state) {
	ng_diary_document[0] = 0;
	size_t off = 0;

	int32_t docs = DiaryDocumentCount(diary, state);
	for (int32_t d = 0; d < docs; d++) {
		const char *text = DiaryDocument(diary, state, d);
		if (!text) {
			continue;
		}
		size_t len = strlen(text);
		if (off + len >= sizeof(ng_diary_document)) {
			len = sizeof(ng_diary_document) - 1 - off;
			NGLog(NG_LOG_TYPE_ERROR, "NGDiaryBuildDocument: diary text truncated at %zu bytes", sizeof(ng_diary_document));
		}
		if (len == 0) {
			break;
		}
		memcpy(ng_diary_document + off, text, len);
		off += len;
		ng_diary_document[off] = 0;
	}
	return ng_diary_document;
}

int32_t NGDiaryTotalPages(const NG_DIARY *diary, const NGDiaryState &state) {
	const char *text = NGDiaryBuildDocument(diary, state);
	NGDiaryPage page;
	int32_t total = 0;
	DiaryParsePage(text, 0, &page, &total);
	return total > 0 ? total : 1;
}

bool NGDiaryResolvePage(const NG_DIARY *diary, const NGDiaryState &state, int32_t want,
                        NGDiaryPage *out_page, int32_t *out_total) {
	const char *text = NGDiaryBuildDocument(diary, state);
	if (!DiaryParsePage(text, want, out_page, out_total)) {
		return false;
	}
	if (*out_total <= 0) {
		*out_total = 1;
	}
	DiaryApplyLayout(diary, out_page);
	return true;
}

} // namespace

bool NGDiaryAddString(uint16_t diary_id, uint16_t string_id) {
	if (!DiaryIndexValid(diary_id, "NGDiaryAddString")) {
		return false;
	}

	NGDiaryState &state = ng_diaries[diary_id - 1];
	if (state.count >= MAX_NG_DIARY_ENTRIES) {
		NGLog(NG_LOG_TYPE_ERROR, "NGDiaryAddString: diary %u already holds %d entries", diary_id, state.count);
		return false;
	}

#if T4P_LEGACY_SAVES
	// Flipeffect 219's string is a BYTE. Before log 672 it arrived sign-
	// extended (0x87 -> 0xff87), and saves written then carry that value in
	// their diary chunk - so heal it here, where both the trigger and the
	// savegame restore come in, or an old save keeps a page that never shows.
	if (string_id > 0xff) {
		NGLog(NG_LOG_TYPE_PRINT, "NGDiaryAddString: diary %u string %#06x healed to %u (pre-672 sign extension)",
		      diary_id, string_id, string_id & 0xff);
		string_id &= 0xff;
	}
#endif

	state.entries[state.count++] = string_id;
	return true;
}

bool NGDiaryClear(uint16_t diary_id) {
	if (!DiaryIndexValid(diary_id, "NGDiaryClear")) {
		return false;
	}

	ng_diaries[diary_id - 1].count = 0;
	return true;
}

bool NGDiaryRemoveLast(uint16_t diary_id) {
	if (!DiaryIndexValid(diary_id, "NGDiaryRemoveLast")) {
		return false;
	}

	NGDiaryState &state = ng_diaries[diary_id - 1];
	if (state.count > 0) {
		state.count--;
	}
	return true;
}

bool NGDiaryShow(uint16_t diary_id, uint16_t page) {
	if (!DiaryIndexValid(diary_id, "NGDiaryShow")) {
		return false;
	}

	const NG_DIARY *diary = NGGetDiary((int16_t)diary_id);
	if (!diary) {
		// Validate-and-skip, TRNG's house style: a level can trigger a diary it
		// never defined, and the real engine has nothing to show either.
		NGLog(NG_LOG_TYPE_PRINT,
		      "Flipeffect 222: this level defines no Diary= %u, so there is nothing to show", diary_id);
		return false;
	}

	// Flipeffect 222's (E) is TRNG's own page list - NG_Center's table for it
	// reads "0: Last Page, 1: Page 1, 2: Page 2, ...", i.e. ONE-BASED with 0
	// meaning the last page - and the DLL stores `page - 1` as the current
	// page (0x1005f6db), then resolves -1 to `count - 1` and anything past the
	// end back to 0 when it opens the book (0x10024703 / 0x10024734). This
	// used to take the value as a 0-based index, so Requiem's "show diary 1 at
	// page 1" opened on the BLANK trailing page after the only #END_PAGE#
	// (the level's diary text ends in one, so its page count is 2).
	const NGDiaryState &state = ng_diaries[diary_id - 1];
	int32_t total = NGDiaryTotalPages(diary, state);
	int32_t index = (int32_t)page - 1;
	if (index < 0) {
		index = total - 1;
	} else if (index >= total) {
		index = 0;
	}
	NGDiaryOpenAtIndex(diary_id, index);
	return true;
}

// Open `diary_id` on the 0-based page `index` (no validation of the page - the
// callers clamp). The inventory entry point and the debug hook come in here
// directly; flipeffect 222 through NGDiaryShow's (E) translation.
// TRNG's diary audio, BASS path (the new audio system here): the diary opener
// DLL 0x100245D0, its track start 0x1002442A, and the save/restore pair
// 0x1002238F / 0x10022470.
//  * LDF_SILENT: channel 0's track, position and loop are saved and every
//    channel stops; on close all stop again and the saved track resumes from
//    where it was.
//  * otherwise the second CD channel is stopped and forgotten ("in any case
//    suspend at least the second channel", says the source). Plugin_Fog redirects
//    both such calls to an empty routine, so with it the music plays on.
//  * LDF_PLAY_TRACK + n: track n starts looping, on the second channel
//    (0x100244e7; the port had it on the first, over the level's music, until
//    log 1235).
//  * a page's own #BG_AUDIO# track, there too: NGDiaryAudioPage below (log 684).
// Corrected, the port's rulings (log 1235): what the second channel
// played - a speech, a one-time track - waits with the first channel's music and goes
// on where it stopped when the diary closes, whatever the diary's flags; and the
// diary's own track ends with it (in TRNG it loops on in a diary without LDF_SILENT).
static struct {
	NGSuspendedMusic music;
	int32_t current_track;   // TRNG's +0x43C: the diary track now playing, -1 none
	int32_t last_page;       // the page the track was last chosen for
} ng_diary_audio;

static void NGDiaryAudioOpen(const NG_DIARY *diary) {
	ng_diary_audio.music = NGSuspendedMusic{};
	ng_diary_audio.current_track = -1;
	ng_diary_audio.last_page = -1;
	if (!diary || !IsUsingNewAudioSystem())
		return;

	if (diary->flags & LDF_SILENT) {
		S_NGMusicSuspend(&ng_diary_audio.music, NG_MUSIC_BOTH_CHANNELS);   // TRNG's push 0x1002238f: the long fade-out (log 940)
	} else if (!NGLevelPluginIsLoaded("Plugin_Fog")) {
		S_NGMusicSuspend(&ng_diary_audio.music, NG_MUSIC_SECOND_CHANNEL);
	}

	NGLog(NG_LOG_TYPE_PRINT, "Diary audio: flags 0x%04x - %s", diary->flags,
	      (diary->flags & LDF_SILENT) ? "game music saved and silenced" :
	      NGLevelPluginIsLoaded("Plugin_Fog") ? "music left playing (Plugin_Fog)" : "second CD channel waits");
}

// TRNG 0x1002442A, run for every page the diary shows (the first included):
// the page's own #BG_AUDIO# track plays once, else the diary's LDF_PLAY_TRACK
// track loops, else nothing - and a change to "nothing" stops the second CD
// channel (unless Plugin_Fog runs). Only a CHANGE of track does anything.
static void NGDiaryAudioPage(const NG_DIARY *diary, int32_t page_track) {
	if (!diary || !IsUsingNewAudioSystem())
		return;

	int32_t track = -1;
	int32_t mode = 0;
	if (diary->flags & LDF_PLAY_TRACK) {
		track = diary->flags & 0xFF;
		mode = 1;   // loop
	}
	if (page_track != -1) {
		track = page_track;
		mode = 0;
	}
	if (track == ng_diary_audio.current_track)
		return;

	if (track == -1) {
		if (!NGLevelPluginIsLoaded("Plugin_Fog"))
			S_CDStopExt(1);
	} else {
		// With Plugin_Fog a speech may still play there: it waits from now on.
		S_NGMusicSuspend(&ng_diary_audio.music, NG_MUSIC_SECOND_CHANNEL);
		S_CDPlayExt((uint8_t)track, 1, mode != 0, false);
	}
	NGLog(NG_LOG_TYPE_PRINT, "Diary audio: page track %d (%s)", track,
	      track == -1 ? "none" : mode ? "the diary's, looping" : "the page's, once");
	ng_diary_audio.current_track = track;
}

static void NGDiaryAudioClose() {
	const uint32_t waiting = ng_diary_audio.music.channels;
	if (!waiting)
		return;
	S_NGMusicResume(&ng_diary_audio.music, 1, ng_diary_audio.current_track);   // TRNG's pop 0x10022470 (log 940)
	NGLog(NG_LOG_TYPE_PRINT, "Diary audio: closed - game music goes on (first channel: %s%d, second: track %d)",
	      (waiting & NG_MUSIC_FIRST_CHANNEL) ? "track " : "not touched, ",
	      (waiting & NG_MUSIC_FIRST_CHANNEL) ? ng_diary_audio.music.channel[0].track : S_CDGetTrackID(0),
	      (waiting & NG_MUSIC_SECOND_CHANNEL) ? ng_diary_audio.music.channel[1].track : -1);
}

void NGDiaryOpenAtIndex(uint16_t diary_id, int32_t index) {
	if (ng_open_diary <= 0) {
		const NG_DIARY *opened = NGGetDiary((int16_t)diary_id);
		NGDiaryAudioOpen(opened);
		// The zoom's sound (TS_DIARY_ZOOM_START, DLL 0x100249d7): a diary
		// with LDF_ZOOM_START plays it when it opens, if it has
		// LDF_SOUND_EFFECTS.
		if (opened && (opened->flags & LDF_ZOOM_START) && (opened->flags & LDF_SOUND_EFFECTS))
			SoundEffect(NGCustSfx(NG_TS_DIARY_ZOOM_START), 0, SFX_ALWAYS);
		ng_diary_zoom_frame = opened && (opened->flags & LDF_ZOOM_START) ? 1 : 0;
	}
	ng_open_diary = (int32_t)diary_id;
	ng_open_page = index < 0 ? 0 : index;
	ng_diary_debounce = true;
	ng_diary_leaving = false;
}

bool NGDiaryIsOpen() {
	return ng_open_diary > 0;
}

bool NGCycleWaits() {
	return ng_pending_open > 0 || NGDiaryIsOpen() || NGIsWaitEscapeFreezingGame();
}

int32_t NGDiaryForInventorySlot(int16_t object_slot) {
	for (int32_t id = 1; id <= MAX_NG_DIARIES; id++) {
		const NG_DIARY *diary = NGGetDiary((int16_t)id);
		if (diary && diary->item_slot == (uint16_t)object_slot) {
			return id;
		}
	}
	return -1;
}

void NGDiaryRequestOpen(int32_t diary_id) {
	ng_pending_open = diary_id;
	NGLog(NG_LOG_TYPE_PRINT, "Diary %d requested from the inventory", diary_id);
}

void NGDiaryProcess() {
	if (ng_pending_open > 0) {
		int32_t id = ng_pending_open;
		ng_pending_open = -1;
		if (NGGetDiary((int16_t)id)) {
			NGDiaryOpenAtIndex((uint16_t)id, 0);
		}
	}

	if (!NGDiaryIsOpen()) {
		return;
	}

	const NG_DIARY *diary = NGGetDiary((int16_t)ng_open_diary);
	if (!diary) {
		ng_open_diary = -1;
		NGDiaryAudioClose();
		return;
	}

	// Every page the diary shows chooses its track (TRNG's page loop calls
	// 0x1002442A after parsing each page).
	if (ng_open_page != ng_diary_audio.last_page) {
		ng_diary_audio.last_page = ng_open_page;
		NGDiaryPage page;
		int32_t total = 0;
		const int32_t page_track = NGDiaryResolvePage(diary, ng_diaries[ng_open_diary - 1], ng_open_page, &page, &total)
			? page.bg_audio : -1;
		NGDiaryAudioPage(diary, page_track);
	}

	// TRNG's diary loop reads the keyboard itself (0x10024ba4 -> LeggiDirectInput 0x1003ac82), so
	// flipeffect 51's key mask never reaches it: a level that disables keys just before a diary does
	// not lock the reader in. Here `raw_input_this_frame` stood for that until log 1256, and it is
	// taken BEHIND the mask: with every key off the diary could not be closed at all.
	static int32_t prev_raw = 0;
	const int32_t diary_input = keys_held_this_frame & ~prev_raw;
	prev_raw = keys_held_this_frame;

	// TRNG leaves only when the Escape key is up again (AttendiFineEscape 0x1004aae8). Closed at
	// the press, the same key opened the inventory (until log 1256).
	if (ng_diary_leaving) {
		if (!(keys_held_this_frame & (IN_OPTION | IN_LOOK | IN_DESELECT))) {
			ng_diary_leaving = false;
			ng_open_diary = -1;
			NGDiaryAudioClose();
		}
		return;
	}

	// TRNG's zoom loop reads the keys and does nothing with them.
	if (ng_diary_zoom_frame)
		return;

	// The frame the diary opens still carries whatever key ran the trigger;
	// acting on it would page or close immediately.
	if (ng_diary_debounce) {
		ng_diary_debounce = (diary_input != 0);
		return;
	}

	// Pages run continuously across documents: the player just presses Right,
	// as the manual describes ("the TRNG engine will wait until the player hits
	// the RIGHT arrow key to go to the second page").
	int32_t total = NGDiaryTotalPages(diary, ng_diaries[ng_open_diary - 1]);

	// T4P_DEBUG_DIARY_STEP=<n> (log 986): turn to the next page every n frames,
	// so one run walks a whole diary (pair with T4P_DEBUG_DIARY_FIT).
	if (const char *step_env = T4P_GETENV("T4P_DEBUG_DIARY_STEP")) {
		static int32_t step_frames = 0;
		const int32_t every = atoi(step_env) > 0 ? atoi(step_env) : 1;
		if (++step_frames >= every && ng_open_page < total - 1) {
			step_frames = 0;
			ng_open_page++;
		}
	}

	// A diary with LDF_SOUND_EFFECTS plays TS_DIARY_CHANGE_PAGE when the page
	// changes and TS_DIARY_NO_PAGE when there is none in that direction (DLL
	// 0x10024bda .. 0x10024d34; log 789). The DLL's "next" also has a key bit
	// (0x20) that wraps from the last page to the first; which key that is was
	// not decoded, and the arrow keys do not wrap.
	const bool page_sounds = (diary->flags & LDF_SOUND_EFFECTS) != 0;
	if (diary_input & IN_LEFT) {
		if (ng_open_page > 0) {
			ng_open_page--;
			if (page_sounds) SoundEffect(NGCustSfx(NG_TS_DIARY_CHANGE_PAGE), 0, SFX_ALWAYS);
		} else if (page_sounds) {
			SoundEffect(NGCustSfx(NG_TS_DIARY_NO_PAGE), 0, SFX_ALWAYS);
		}
	} else if (diary_input & IN_RIGHT) {
		if (ng_open_page < total - 1) {
			ng_open_page++;
			if (page_sounds) SoundEffect(NGCustSfx(NG_TS_DIARY_CHANGE_PAGE), 0, SFX_ALWAYS);
		} else if (page_sounds) {
			SoundEffect(NGCustSfx(NG_TS_DIARY_NO_PAGE), 0, SFX_ALWAYS);
		}
	} else if (diary_input & (IN_OPTION | IN_LOOK | IN_DESELECT)) {
		ng_diary_leaving = true;
	}
}

std::vector<std::string> NGWrapWindowsFontText(const char *text, int32_t width_px, int32_t pixel_size) {
	std::vector<std::string> lines;
	WrapText(text, width_px, pixel_size, lines);
	return lines;
}

void NGPrintWindowsFontBlock(const NG_WINDOWS_FONT *font, int32_t x, int32_t y, uint32_t rgb, int32_t size, const char *text, uint16_t align) {
	DiaryPrintText(font, x, y, rgb, size, text, align);
}

void NGNoteUprightTurnedFont(const NG_WINDOWS_FONT *font, const char *where) {
	if (!font || NGWindowsFontQuarterTurn(font->windows_font_flags) == 0)
		return;
	static const NG_WINDOWS_FONT *noted_font[16];
	static const char *noted_where[16];
	static int32_t noted = 0;
	for (int32_t i = 0; i < noted; i++) {
		if (noted_font[i] == font && noted_where[i] == where)
			return;
	}
	if (noted < 16) {
		noted_font[noted] = font;
		noted_where[noted] = where;
		noted++;
	}
	const ptrdiff_t id = font - current_windows_fonts;
	NGLog(NG_LOG_TYPE_PRINT,
	      "WindowsFont= %d is turned (%s): %s draws it upright - TRNG's turned print there has no usable layout (log 1218)",
	      (id >= 0 && id < MAX_NG_WINDOWS_FONTS) ? (int32_t)id : -1,
	      NGWindowsFontQuarterTurn(font->windows_font_flags) > 0 ? "WFF_ROTATE_90" : "WFF_ROTATE_INV_90", where);
}

void NGPrintWindowsFontText(const NG_WINDOWS_FONT *font, int32_t x, int32_t y, int32_t w, int32_t h, int32_t size, const char *raw_text) {
	const std::string shown = NGWindowsFontRecordText(font, raw_text);
	const char *text = shown.c_str();
	// A turned font: StampaTestoWindows prints with TextOut at the rect's top-left corner, the
	// text alone (the port's ruling - TRNG hands TextOut the rect's width as the letter count),
	// a '\n' a new turned line rather than TextOut's box.
	if (const int32_t turn = font ? NGWindowsFontQuarterTurn(font->windows_font_flags) : 0) {
		(void)w;
		(void)h;
		DiaryPrintText(font, x, y, font->text_rgb, size, text, 0, turn);
		return;
	}
	const uint16_t ff = DiaryAlignFlags(font, 0);
	DiaryArmFont(font, 0.0F);
	const float advance = NGTrueTypeLineAdvance(size);
	float line_y = (float)y;
	for (const std::string &line : NGWrapWindowsFontText(text, w, size)) {
		if (line_y >= (float)(y + h))
			break;
		DiaryPrintText(font, DiaryAlignX(ff, x, w), (int32_t)line_y, font->text_rgb, size, line.c_str(), ff);
		line_y += advance;
	}
}

static void DiaryDrawPage(const NG_DIARY *diary) {
	const NGDiaryState &state = ng_diaries[ng_open_diary - 1];

	// PL_FIX_WIDE_SCREEN on a wide screen (log 972). TRNG arms ONE global when
	// the diary opens (0x10021dcf, from the page routine 0x100245d0): the
	// Diary= record's own layout (+0x2f9, the parse's DefaultPageLayout, IGNORE
	// 6) has 0x400, the screen's aspect is above 1.4 (0x1014a000) and the game
	// runs FULL SCREEN (0x10081306 = the SDK's IsFullScreenMode: Ptr_BaseGlobale
	// +0x4c bit 2 clear). While it is set every GDI font it creates has its
	// lfWidth x 0.833 (0x1002355a) and a pop image's height is / 0.833
	// (0x100243c9). Two things not copied: the port draws the same picture in
	// a window as full screen, so the full-screen test is left out (the stretch
	// it fixes is there in both); and TRNG clears the global only at the next
	// diary's opening, so after such a diary every later GDI line (a WTEXT, the
	// savegame panel) would come out narrow - here it holds while the diary is
	// drawn. No installed diary sets the flag (Diary= records and page tags).
	const bool fix_wide_screen = (diary->page_layout != 0xffff) && (diary->page_layout & NG_PL_FIX_WIDE_SCREEN) &&
	                             phd_winheight > 0 && (float)phd_winwidth / (float)phd_winheight > 1.4F;
	struct WidthScaleScope {
		explicit WidthScaleScope(bool on) { NGSetTrueTypeWindowsFontWidthScale(on ? 0.833F : 1.0F); }
		~WidthScaleScope() { NGSetTrueTypeWindowsFontWidthScale(1.0F); }
	} width_scale_scope(fix_wide_screen);

	NGDiaryPage page;
	int32_t total = 0;
	if (!NGDiaryResolvePage(diary, state, ng_open_page, &page, &total)) {
		return;
	}

	// The page's own #BG_IMAGE# wins over the Diary= default.
	NGDrawFullScreenImageFile((uint16_t)(page.bg_image >= 0 ? page.bg_image : diary->background_image), 255);

	const NG_WINDOWS_FONT *title_font = DiaryFont(page.title_font >= 0 ? (uint16_t)page.title_font : diary->title_font_id);
	const NG_WINDOWS_FONT *text_font = DiaryFont(page.text_font >= 0 ? (uint16_t)page.text_font : diary->text_font_id);

	int32_t text_size = DiaryFontPixelSize(text_font, phd_winheight / 26);
	uint32_t text_color = DiaryFontColor(text_font, 0x00201810);
	int32_t title_size = DiaryFontPixelSize(title_font, phd_winheight / 20);
	uint32_t title_color = DiaryFontColor(title_font, text_color);

	// Frame rects are per-mille of the screen (see the struct comment).
	int32_t rect_x = phd_winwidth * page.text_rect[0] / 1000;
	int32_t rect_y = phd_winheight * page.text_rect[1] / 1000;
	int32_t rect_w = phd_winwidth * page.text_rect[2] / 1000;
	int32_t rect_h = phd_winheight * page.text_rect[3] / 1000;

	// A page WITHOUT a #POP_IMAGE# gets the image zone too: TRNG's page parser
	// (DLL 0x10023328 in 1.3.0.7, 0x100239a6 in Requiem's 2015 build) replaces
	// text frame 1 with the UNION of itself and the image frame - min left/top,
	// max right/bottom - whenever the pop image id is -1. That is why the
	// manual can say the LOGO layouts leave the top half EMPTY on an imageless
	// page: the other layouts fill it. Without this, PL_DOUBLE_PAGE's frame 1
	// (the lower half of the left page, 500 per-mille down) left Requiem's
	// one-line diary entries hanging in the middle of the page while the
	// original prints them at the top. The DLL does not guard the -1 image
	// frame of a custom layout: it is unioned as the pixel rect (-1,-1)-(-2,-2),
	// which drags the text frame to the screen's top-left corner. Mirrored.
	if (page.pop_image < 0) {
		int32_t img_l = -1, img_t = -1, img_r = -2, img_b = -2;
		if (page.image_rect[0] != -1) {
			img_l = phd_winwidth * page.image_rect[0] / 1000;
			img_t = phd_winheight * page.image_rect[1] / 1000;
			img_r = img_l + phd_winwidth * page.image_rect[2] / 1000;
			img_b = img_t + phd_winheight * page.image_rect[3] / 1000;
		}
		int32_t l = rect_x, t = rect_y, r = rect_x + rect_w, b = rect_y + rect_h;
		if (l > img_l) l = img_l;
		if (r < img_r) r = img_r;
		if (t > img_t) t = img_t;
		if (b < img_b) b = img_b;
		rect_x = l; rect_y = t; rect_w = r - l; rect_h = b - t;
	}

	// #POP_IMAGE# is the page's own illustration. For Mists of Avalon it is the
	// ENTIRE content - its diary is a picture book: every page is just
	// "<FORMAT> #POP_IMAGE#=n <END_FORMAT> #END_PAGE#" with no prose at all,
	// which is why the page bodies legitimately come back empty.
	//
	// The frame's HEIGHT is not the image's height. TRNG scales the bitmap to
	// the frame's WIDTH and takes the height from the bitmap's own aspect ratio
	// (Tomb_NextGeneration.dll 0x10024373: `h = round(frame.w * img_h / img_w)`,
	// then a StretchBlt at frame.x/frame.y with that height). That is the whole
	// reason this level's PDA drew at about 60% of the window instead of filling
	// it: its pages are 1680x1050 full-screen bitmaps and its Diary= record asks
	// for PL_WIDE_IMAGE, whose frame is 92.9% of the screen WIDTH - which on a
	// 16:9 screen works out slightly TALLER than the screen, i.e. edge to edge.
	if (page.pop_image >= 0 && page.image_rect[0] != -1) {
		int32_t img_x = phd_winwidth * page.image_rect[0] / 1000;
		int32_t img_y = phd_winheight * page.image_rect[1] / 1000;
		int32_t img_w = phd_winwidth * page.image_rect[2] / 1000;
		int32_t img_h = phd_winheight * page.image_rect[3] / 1000;   // only if the size is unknown

		int32_t src_w = 0, src_h = 0;
		if (NGGetImageSize((uint16_t)page.pop_image, &src_w, &src_h) && src_w > 0) {
			img_h = (int32_t)(((int64_t)img_w * src_h + src_w / 2) / src_w);

			// PL_FIX_WIDE_SCREEN divides that height by the DLL's own 0.833
			// (0x100243c9, constant at 0x1014a00c) - under the global armed at
			// the diary's opening (fix_wide_screen above: the Diary= record's
			// layout, not a page's own, since log 972).
			if (fix_wide_screen) {
				img_h = (int32_t)((float)img_h / 0.833F);
			}
		}

		NGDrawImageFileRect((uint16_t)page.pop_image, img_x, img_y, img_w, img_h, 255, NG_DIARY_PAGE_Z, true);

		// The image pushes the first text frame down past its bottom edge, so
		// prose never lands on the picture (DLL 0x10024954): the frame's top
		// moves to image_bottom + 3px, but never past its own bottom.
		int32_t img_bottom = img_y + img_h;
		if (img_bottom > rect_y) {
			int32_t new_y = img_bottom + 3;
			int32_t frame_bottom = rect_y + rect_h;
			if (new_y > frame_bottom) {
				new_y = frame_bottom - 1;
			}
			rect_h -= (new_y - rect_y);
			rect_y = new_y;
		}
	}

	// Frame 2 (the right-hand column of PL_DOUBLE_PAGE, the band below the
	// picture in the image layouts). Text that does not fit frame 1 continues
	// here - and so does the TITLE when the picture has eaten frame 1: the
	// original puts image, title, text in that order down the left page and
	// simply carries on in the right column once the left is full. A 16:9
	// screen makes Requiem's 357x480 newspaper (scaled to the frame's width)
	// reach below frame 1's bottom, and the walkthrough frame shows exactly
	// that: "Paris" and both paragraphs at the top of the right page. A 4:3
	// window leaves room under the picture and the Windows frame shows the
	// title and the first paragraph there instead.
	const bool has_frame2 = page.text_rect2[0] != -1;
	int32_t r2_x = has_frame2 ? phd_winwidth * page.text_rect2[0] / 1000 : 0;
	int32_t r2_y = has_frame2 ? phd_winheight * page.text_rect2[1] / 1000 : 0;
	int32_t r2_w = has_frame2 ? phd_winwidth * page.text_rect2[2] / 1000 : 0;
	int32_t r2_h = has_frame2 ? phd_winheight * page.text_rect2[3] / 1000 : 0;
	bool in_frame2 = false;

	const int32_t title_line = title_size * 3 / 2;

	if (page.title[0]) {
		if (rect_h < title_line && has_frame2) {
			in_frame2 = true;
			rect_x = r2_x; rect_y = r2_y; rect_w = r2_w; rect_h = r2_h;
		}
		const uint16_t ff = DiaryAlignFlags(title_font, FF_CENTER);
		DiaryPrintText(title_font, DiaryAlignX(ff, rect_x, rect_w), rect_y, title_color, title_size, page.title, ff);
		rect_y += title_line;
		rect_h -= title_line;
	}

	if (T4P_GETENV("T4P_DEBUG_DIARY_TRACE")) {
		static int32_t last_page = -1;
		if (last_page != ng_open_page) {
			last_page = ng_open_page;
			char peek[80] = {0};
			int32_t n = page.body_length < 79 ? page.body_length : 79;
			if (n > 0) memcpy(peek, page.body, n);
			fprintf(stderr, "DIARY: page %d/%d title=\"%s\" fonts=%d/%d bg=%d rect=%d,%d,%d,%d body_len=%d body=\"%s\"\n",
			        ng_open_page, total, page.title, page.title_font, page.text_font, page.bg_image,
			        page.text_rect[0], page.text_rect[1], page.text_rect[2], page.text_rect[3],
			        page.body_length, peek);
			fprintf(stderr, "DIARY:   layout=%d (diary default %d) pop_image=%d img_frame=%d,%d,%d,%d t2=%d,%d,%d,%d title_in_frame2=%d\n",
			        page.layout, (int32_t)diary->page_layout, page.pop_image,
			        page.image_rect[0], page.image_rect[1], page.image_rect[2], page.image_rect[3],
			        page.text_rect2[0], page.text_rect2[1], page.text_rect2[2], page.text_rect2[3], (int32_t)in_frame2);
			int32_t sw = 0, sh = 0;
			if (page.pop_image >= 0) {
				NGGetImageSize((uint16_t)page.pop_image, &sw, &sh);
			}
			fprintf(stderr, "DIARY:   screen=%dx%d pop_src=%dx%d drawn_px=%d,%d,%d,%d\n",
			        phd_winwidth, phd_winheight, sw, sh,
			        phd_winwidth * page.image_rect[0] / 1000, phd_winheight * page.image_rect[1] / 1000,
			        phd_winwidth * page.image_rect[2] / 1000,
			        (sw > 0) ? (int32_t)(((int64_t)(phd_winwidth * page.image_rect[2] / 1000) * sh + sw / 2) / sw)
			                 : (phd_winheight * page.image_rect[3] / 1000));
			fflush(stderr);
		}
	}

	if (page.body_length + page.prefix_length > 0 && rect_w > 0) {
		// The body is a slice of the level's string table, not a C string of its
		// own, so it has to be copied out before printing.
		static char body[16384];
		int32_t n = 0;
		if (page.prefix_length > 0) {
			n = page.prefix_length < (int32_t)sizeof(body) - 1 ? page.prefix_length : (int32_t)sizeof(body) - 1;
			memcpy(body, page.prefix, n);
		}
		int32_t m = page.body_length < (int32_t)sizeof(body) - 1 - n ? page.body_length : (int32_t)sizeof(body) - 1 - n;
		if (m > 0) {
			memcpy(body + n, page.body, m);
			n += m;
		}
		body[n] = 0;

		// Wrap to the current frame, then spill whatever does not fit into the
		// next one (DiaryWrapBody has TRNG's rule). A layout with no second
		// frame just stops.
		static char frame1[32768];
		static char frame2[32768];
		const bool spill = has_frame2 && !in_frame2;
		// Wrap for the narrower of the two frames' widths when the text will
		// span both, so no line is measured for one column and drawn in the
		// other. PL_DOUBLE_PAGE's columns are equal; the image layouts'
		// second frame is the wider one.
		int32_t wrap_w = rect_w;
		if (spill && r2_w > 0 && r2_w < wrap_w) {
			wrap_w = r2_w;
		}
		// The face the text will be drawn with decides its line height.
		DiaryArmFont(text_font, 0.0F);
		const float advance = NGTrueTypeLineAdvance(text_size);
		const std::string shown_body = NGWindowsFontRecordText(text_font, body);
		DiaryWrapBody(shown_body.c_str(), wrap_w, text_size, rect_h, advance, spill,
		              frame1, sizeof(frame1), frame2, sizeof(frame2));

		if (T4P_GETENV("T4P_DEBUG_DIARY_TRACE")) {
			static int32_t last_split_page = -1;
			if (last_split_page != ng_open_page) {
				last_split_page = ng_open_page;
				int32_t l1 = frame1[0] ? 1 : 0, l2 = frame2[0] ? 1 : 0;
				for (const char *c = frame1; *c; c++) l1 += *c == '\n';
				for (const char *c = frame2; *c; c++) l2 += *c == '\n';
				fprintf(stderr, "DIARY:   text frame 1 %d,%d %dx%d px, line advance %.2f: %d lines there, %d in frame 2 (%d,%d)\n",
				        rect_x, rect_y, rect_w, rect_h, (double)advance, l1, l2, r2_x, r2_y);
				fflush(stderr);
			}
		}

		// T4P_DEBUG_DIARY_FIT=1 (log 987): how much of each text frame the page
		// needs. The DLL's DrawText has no DT_NOCLIP, so GDI cuts a frame's text
		// at the frame's bottom; this port draws on past it - a DELIBERATE
		// DEVIATION (the port's ruling: text is never lost; the
		// installed cases are a 4:3 game at 16:9 and a 16:9 one at 4:3).
		if (T4P_GETENV("T4P_DEBUG_DIARY_FIT")) {
			static int32_t last_fit_key = -1;
			const int32_t key = ng_open_diary * 100000 + ng_open_page;
			if (key != last_fit_key) {
				last_fit_key = key;
				auto lines_of = [](const char *s) {
					int32_t n = s[0] ? 1 : 0;
					for (; *s; s++) n += *s == '\n';
					return n;
				};
				const int32_t l1 = lines_of(frame1), l2 = lines_of(frame2);
				const int32_t need1 = (int32_t)((float)l1 * advance + 0.5F), need2 = (int32_t)((float)l2 * advance + 0.5F);
				const bool second = frame2[0] && spill;
				fprintf(stderr, "DIARY_FIT: diary %d page %d/%d screen %dx%d size %d advance %.2f: frame 1 %d lines %d of %d px%s",
				        ng_open_diary, ng_open_page, total, phd_winwidth, phd_winheight, text_size, (double)advance,
				        l1, need1, rect_h, need1 > rect_h ? " OVER" : "");
				if (second)
					fprintf(stderr, "; frame 2 %d lines %d of %d px%s", l2, need2, r2_h, need2 > r2_h ? " OVER" : "");
				if (spill && !frame1[0] && frame2[0])
					fprintf(stderr, " (no source line fits frame 1: the DLL draws the body in BOTH frames)");
				fprintf(stderr, "%s\n", in_frame2 ? " (title moved to frame 2)" : "");
				// The lines GDI would cut: from the first whose bottom passes the
				// frame's bottom on.
				auto cut_lines = [&](const char *s, int32_t avail, int32_t frame_no) {
					const int32_t fit = (int32_t)((float)avail / advance);
					int32_t line = 0;
					const char *start = s;
					for (const char *c = s;; c++) {
						if (*c == '\n' || !*c) {
							if (line >= fit)
								fprintf(stderr, "DIARY_FIT:   frame %d line %d cut: \"%.*s\"\n", frame_no, line + 1, (int)(c - start > 70 ? 70 : c - start), start);
							line++;
							start = c + 1;
							if (!*c) break;
						}
					}
				};
				if (need1 > rect_h && frame1[0]) cut_lines(frame1, rect_h, 1);
				if (second && need2 > r2_h) cut_lines(frame2, r2_h, 2);
				fflush(stderr);
			}
		}

		const uint16_t ff = DiaryAlignFlags(text_font, 0);
		DiaryPrintText(text_font, DiaryAlignX(ff, rect_x, rect_w), rect_y, text_color, text_size, frame1, ff);

		if (frame2[0] && has_frame2 && !in_frame2) {
			DiaryPrintText(text_font, DiaryAlignX(ff, r2_x, r2_w), r2_y, text_color, text_size, frame2, ff);
		}
	}

	// No page counter: TRNG draws none (a Windows frame and the walkthrough
	// video of Requiem's diary both show a bare page), and the manual's
	// PL_ADD_INFO_BAR exists precisely so an author can paint their own
	// navigation hints into the background's bottom strip. The "1 / 2" footer
	// this used to draw was a port invention.
	(void)total;
}

void NGDiaryDraw() {
	NGDiaryDebugForceOpen();
	ng_diary_page_first = -1;

	const NG_DIARY *diary = NGDiaryIsOpen() ? NGGetDiary((int16_t)ng_open_diary) : nullptr;
	if (!diary)
		return;

	const int32_t first = SortCount;
	DiaryDrawPage(diary);
	ng_diary_page_first = first;

	if (!ng_diary_zoom_frame)
		return;

	const int32_t step = ng_diary_zoom_frame < DIARY_ZOOM_FRAMES ? ng_diary_zoom_frame : DIARY_ZOOM_FRAMES - 1;
	float x = (float)phd_winxmin, y = (float)phd_winymin;
	float w = float(phd_winxmax + 1 - phd_winxmin), h = float(phd_winymax + 1 - phd_winymin);
	NGZoomInRect(step, DIARY_ZOOM_FRAMES, &x, &y, &w, &h);
	FitSortListInRect(first, (int32_t)x, (int32_t)y, (int32_t)w, (int32_t)h);

	if (T4P_GETENV("T4P_DEBUG_DIARY_TRACE")) {
		fprintf(stderr, "DIARY_ZOOM: frame %d of %d, page at %d,%d %dx%d, %d entries, %d bytes of the screen kept\n",
		        ng_diary_zoom_frame, DIARY_ZOOM_FRAMES, (int32_t)x, (int32_t)y, (int32_t)w, (int32_t)h,
		        SortCount - first, (int32_t)ng_diary_screen.size());
		fflush(stderr);
	}
}

static bool LevelHasZoomDiary() {
	for (int32_t id = 1; id <= MAX_NG_DIARIES; id++) {
		const NG_DIARY *diary = NGGetDiary((int16_t)id);
		if (diary && (diary->flags & LDF_ZOOM_START))
			return true;
	}
	return false;
}

void NGDiaryFinishFrame(int32_t screen_first) {
	if (!NGDiaryIsOpen()) {
		ng_diary_screen.clear();
		if (LevelHasZoomDiary()) {
			CopySortList(screen_first, &ng_diary_screen);
			ng_diary_screen_generation = g_texture_pool_generation;
		}
		return;
	}

	if (ng_diary_page_first < 0)
		return;

	// The page, and the texts that stay over a diary (WTF_OVER_INVENTORY), in a flush of their own over
	// the whole scene, as TRNG's blit is: in the scene's list a palm leaf nearer to the camera than the
	// page's depth lay on the page (Peak Pyramid, log 1256).
	HoldBackSortList(ng_diary_page_first);
	ng_diary_page_first = -1;
	S_NextListHasDiaryPage(ng_diary_zoom_frame != 0);

	if (!ng_diary_zoom_frame)
		return;

	// While the page grows, what else this frame drew in 2D is in the kept screen already.
	CutSortList(screen_first);
	if (++ng_diary_zoom_frame > DIARY_ZOOM_FRAMES)
		ng_diary_zoom_frame = 0;
}

void NGDiaryAddKeptScreen() {
	if (ng_diary_screen_generation == g_texture_pool_generation)
		AddSortRecords(ng_diary_screen);
}

void NGDiaryTexturePageInserted(int32_t page) {
	for (size_t at = 0; at < ng_diary_screen.size();) {
		SORTLIST *record = (SORTLIST *)&ng_diary_screen[at];
		if (record->tpage >= page && record->tpage < nTextures)
			record->tpage++;
		at += sizeof(SORTLIST) + record->nVtx * sizeof(GFXTLBUMPVERTEX);
	}
}

void NGResetDiaries() {
	ng_diary_zoom_frame = 0;
	ng_diary_screen.clear();
	memset(ng_diaries, 0, sizeof(ng_diaries));
	ng_open_diary = -1;
	ng_open_page = 0;
	ng_pending_open = -1;
	ng_diary_debounce = false;
	ng_diary_leaving = false;
	ng_diary_audio.music = NGSuspendedMusic{};   // a level change ends the diary; its music went with the level
}

int32_t NGDiaryLastString(uint16_t diary_id) {
	if (diary_id < 1 || diary_id > MAX_NG_DIARIES || ng_diaries[diary_id - 1].count <= 0) {
		return -1;
	}
	const NGDiaryState &state = ng_diaries[diary_id - 1];
	return state.entries[state.count - 1];
}

int32_t NGGetDiaryEntryCount(int32_t diary_index) {
	if (diary_index < 0 || diary_index >= MAX_NG_DIARIES) {
		return 0;
	}
	return ng_diaries[diary_index].count;
}

uint16_t NGGetDiaryEntry(int32_t diary_index, int32_t entry) {
	if (diary_index < 0 || diary_index >= MAX_NG_DIARIES ||
	        entry < 0 || entry >= ng_diaries[diary_index].count) {
		return 0xffff;
	}
	return ng_diaries[diary_index].entries[entry];
}

void NGRestoreDiaryEntry(uint16_t diary_id, uint16_t string_id) {
#if !T4P_LEGACY_SAVES
	if (string_id > 0xff)
		T4POldSaveForm("a diary page numbered as before log 672");
#endif
	NGDiaryAddString(diary_id, string_id);
}

uint16_t NGGetDiaryFirstWord(int32_t diary_index) {
	const NG_DIARY *diary = NGGetDiary((int16_t)(diary_index + 1));
	if (!diary || diary_index < 0 || diary_index >= MAX_NG_DIARIES) {
		return 0xffff;
	}
	return DiaryFirstWord(diary, ng_diaries[diary_index]);
}

void NGRestoreDiaryFirstWord(uint16_t diary_id, uint16_t word) {
	if (!DiaryIndexValid(diary_id, "NGRestoreDiaryFirstWord")) {
		return;
	}
	ng_diaries[diary_id - 1].first_set = true;
	ng_diaries[diary_id - 1].first_word = word;
}

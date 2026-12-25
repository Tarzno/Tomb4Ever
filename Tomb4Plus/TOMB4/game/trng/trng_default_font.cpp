#include "../../tomb4/pch.h"
#include "trng_default_font.h"

#include <cstring>
#include <vector>

#include "trng.h"
#include "trng_arithmetic.h"
#include "trng_diary.h"
#include "trng_script_parser.h"
#include "../gameflow.h"
#include "../text.h"
#include "../../specific/3dmath.h"
#include "../../specific/function_stubs.h"
#include "../../specific/platform.h"
#include "../../specific/specificfx.h"
#include "../../specific/trng_ttf_font.h"
#include "../../specific/trng_unicode_text.h"

// See the header.

int32_t ng_text_site = NG_TEXT_SITE_NONE;

std::string NGWindowsFontRecordText(const NG_WINDOWS_FONT *font, const char *text) {
	const char *name = font && font->window_font_name != 0xffff ? NGGetString((int16_t)font->window_font_name) : NULL;
	return NGWindowsFontText(text, name, font ? font->windows_font_flags : 0);
}

namespace {

struct DefaultFontRecord {
	int32_t level;
	NG_WINDOWS_FONT font;
	int32_t line_spacing;                    // hundredths, 0 = tomb4's own
	int32_t offset_y[NG_TEXT_SITE_COUNT];    // px on a screen 760 high
};
std::vector<DefaultFontRecord> records;
bool active = false;
DefaultFontRecord now;
// The print itself falls back to PrintString when no face can be loaded at all.
bool printing = false;

// 0xRRGGBB by PrintString's colour number (InitString.., VetTextColors at 0x1015c5c8 holds
// them as COLORREF). TRNG leaves number 0 black - its table begins at 1 - and 0 is what the
// ammunition counter and every CL_WHITE-less print use: white here.
const uint32_t TEXT_COLORS[9] = { 0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0xFF0000, 0x0000FF, 0x808080, 0xA0A000, 0x404040, 0xFFFF00 };
int32_t pulse_grey = 255, pulse_step = -15;

// SostituisciFrecceTesto: tomb4's arrow characters have no letter in a Windows font. TRNG
// replaces them in the key list and the level list only and shows a box in the save list;
// here everywhere. In a right-to-left text the pair changes places and the angles are
// mirrored, so there up would point down: it gets the opposite sign. The colour codes below
// 20 (PrintString's own) have no letter either.
std::string PlainText(const char *text) {
	const bool turned = (now.font.windows_font_flags & NG_WFF_FROM_RIGHT_TO_LEFT) != 0;
	std::string out;
	for (const char *p = text; *p; p++) {
		switch (*p) {
			case 0x18: out += turned ? "\\/" : "/\\"; break;
			case 0x1A: out += turned ? "/\\" : "\\/"; break;
			case 0x19: out += turned ? ">" : "<"; break;
			case 0x1B: out += turned ? "<" : ">"; break;
			default:
				if ((uint8_t)*p >= 0x20 || *p == '\n' || *p == '\t')
					out += *p;
		}
	}
	return out;
}

int32_t PixelSize() {
	const int32_t size = (int32_t)((int64_t)now.font.size_font * phd_winheight / 768);
	return size < 8 ? 8 : size;
}

// How far above PrintString's y the text's cell begins (0x100d3050..0x100d3094: the font's
// size and the screen's own distance, on a screen 760 high).
int32_t TopAbove() {
	const int32_t offset = ng_text_site > NG_TEXT_SITE_NONE && ng_text_site < NG_TEXT_SITE_COUNT ? now.offset_y[ng_text_site] : 0;
	return (int32_t)((float)phd_winheight / 760.0F * (float)(offset - (int32_t)now.font.size_font));
}

std::string Shown(const char *string) {
	return NGWindowsFontRecordText(&now.font, PlainText(NGSubstituteVariablePlaceholders(string)).c_str());
}

void Arm() {
	const char *name = now.font.window_font_name != 0xffff ? NGGetString((int16_t)now.font.window_font_name) : NULL;
	const uint16_t wff = now.font.windows_font_flags;
	NGSetTrueTypeStyle(NGWindowsFontBold(wff), (wff & NG_WFF_ITALIC) != 0, false, false, 0.0F);
	NGSetTrueTypeWindowsFontFace(name, wff);
}

} // namespace

void NGRegisterDefaultWindowsFont(int32_t level, const uint16_t *words, uint32_t word_count, const NG_WINDOWS_FONT *font) {
	if (level == 0)
		records.clear();   // the script is read from its first section again
	if (word_count < 1)
		return;
	if (!font) {
		NGLog(NG_LOG_TYPE_ERROR, "DefaultWindowsFont= names WindowsFont= %d, which is not defined above it (level %d) - the game keeps its own letters, as on TRNG",
		      (int32_t)(int16_t)words[0], level);
		return;
	}
	DefaultFontRecord r = {};
	r.level = level;
	r.font = *font;
	// The alignment is each print's own, and a turned menu has no layout (0x100d309c).
	r.font.windows_font_flags &= (uint16_t)~(NG_WFF_LEFT_ALIGN | NG_WFF_RIGHT_ALIGN | NG_WFF_CENTER_ALIGN | NG_WFF_ROTATE_90 | NG_WFF_ROTATE_INV_90);
	auto value = [&](uint32_t i) { return i < word_count && words[i] != 0xffff ? (int32_t)(int16_t)words[i] : 0; };
	r.line_spacing = value(2) > 0 ? value(2) : 0;
	for (int32_t i = 0; i < NG_TEXT_SITE_COUNT; i++)
		r.offset_y[i] = value(3 + (uint32_t)i);
	records.push_back(r);
}

void NGDefaultWindowsFontLevelStart(int32_t level) {
	const DefaultFontRecord *own = NULL, *title = NULL;
	for (const DefaultFontRecord &r : records) {
		if (r.level == level)
			own = &r;
		if (r.level == 0)
			title = &r;
	}
	if (active) {
		// The font and the row height are set once (TestUsaWindowsFont); a later section's
		// command still moves the texts.
		if (own)
			memcpy(now.offset_y, own->offset_y, sizeof(now.offset_y));
		return;
	}
	// A game started from a savegame never showed its title, which is where the command
	// stands: TRNG always runs the title first.
	if (const DefaultFontRecord *r = own ? own : title) {
		now = *r;
		active = true;
		NGLog(NG_LOG_TYPE_PRINT, "DefaultWindowsFont: all texts in \"%s\", size %d, flags %#x, line spacing %d (log 1324)",
		      now.font.window_font_name != 0xffff ? NGGetString((int16_t)now.font.window_font_name) : "", (int32_t)now.font.size_font,
		      (uint32_t)now.font.windows_font_flags, now.line_spacing);
	}
}

bool NGDefaultWindowsFontActive() {
	return active;
}

float NGDefaultWindowsFontRowFactor() {
	return active && now.line_spacing ? (float)now.line_spacing / 100.0F : 1.0F;
}

// AggiornaColorWhiteMod
void NGDefaultWindowsFontPulse() {
	pulse_grey += pulse_step;
	if (pulse_grey <= 0) {
		pulse_grey = 0;
		pulse_step = 15;
	} else if (pulse_grey >= 255) {
		pulse_grey = 255;
		pulse_step = -15;
	}
}

bool NGDefaultWindowsFontPrint(int32_t x, int32_t y, uint8_t col, const char *string, uint16_t flags) {
	if (!active || printing || !string)
		return false;
	const std::string text = Shown(string);
	if (text.empty() || text == NG_UTF8_MARK)
		return true;

	const int32_t size = PixelSize();
	const uint32_t rgb = col == 1 ? (uint32_t)pulse_grey * 0x010101u : col < 9 ? TEXT_COLORS[col] : NGSubtitleFontColorNow();
	// DrawText's rectangle: the whole screen for a centred text, up to `x` for one that ends
	// there, from `x` on for any other. TRNG centres on the screen whatever `x` says and ends
	// a right-aligned text at the screen's edge; every such print of tomb4's own means that.
	const uint16_t align = flags & (FF_CENTER | FF_RJUSTIFY);
	const int32_t width = (align & FF_CENTER) ? phd_winwidth : (align & FF_RJUSTIFY) ? x : phd_winwidth - x;

	const NGTrueTypeStyle before = NGSaveTrueTypeStyle();
	printing = true;
	std::string body;
	int32_t lines = 0;
	Arm();
	for (const std::string &line : NGWrapWindowsFontText(text.c_str(), width, size)) {
		lines++;
		if (!body.empty())
			body += '\n';
		body += body.empty() || !NGIsUnicodeText(line.c_str()) ? line : line.substr(NG_UTF8_MARK_LENGTH);
	}
	// tomb4 presses the rows of the save list and of the key list to three quarters
	// (TestFontMenu, applied to its own letters' places). TRNG does not press a Windows font,
	// so without a LineSpacing of 75 or less - Paolone's example has exactly that - the last
	// rows stand below the screen there. Here they are pressed by what the script leaves over.
	if (small_font) {
		const float rows = NGDefaultWindowsFontRowFactor();
		if (rows > 0.75F)
			y = (int32_t)((float)y * 0.75F / rows);
	}

	// A text of the level (no row of a list, nothing that scrolls in) that would run over the lower edge is
	// lifted until its last line stands on the screen: TRNG places it by tomb4's row height,
	// which LineSpacing has just made smaller, and cuts what stands below. Text is not lost
	// here (the diary's ruling, log 987).
	int32_t top = y + TopAbove();
	if (ng_text_site == NG_TEXT_SITE_NARRATION) {
		const int32_t height = (int32_t)((float)lines * NGTrueTypeLineAdvance(size) + 0.5F);
		if (top < phd_winheight && top + height > phd_winheight)
			top = height < phd_winheight ? phd_winheight - height : 0;
	}
	NGPrintWindowsFontBlock(&now.font, x, top, rgb, size, body.c_str(), align);
	printing = false;
	NGRestoreTrueTypeStyle(before);

	if (T4P_GETENV("T4P_DEBUG_DEFAULT_FONT")) {
		static std::vector<std::string> said;
		const std::string key = body + char('A' + ng_text_site);
		bool known = said.size() > 400;
		for (const std::string &s : said)
			known = known || s == key;
		if (!known) {
			said.push_back(key);
			fprintf(stderr, "DEFAULT_FONT: site %d col %d x %d y %d -> top %d size %d width %d align %#x \"%s\"\n", ng_text_site, (int32_t)col, x, y,
			        top, size, width, (uint32_t)align, body.c_str());
			fflush(stderr);
		}
	}
	return true;
}

int32_t NGDefaultWindowsFontLength(const char *string, int32_t *top, int32_t *bottom) {
	const std::string text = Shown(string ? string : "");
	const int32_t size = PixelSize();
	const NGTrueTypeStyle before = NGSaveTrueTypeStyle();
	Arm();
	const size_t eol = text.find('\n');
	const int32_t width = NGMeasureTrueTypeString(eol == std::string::npos ? text.c_str() : text.substr(0, eol).c_str(), size);
	NGRestoreTrueTypeStyle(before);
	if (top)
		*top = TopAbove();
	if (bottom)
		*bottom = TopAbove() + size;
	return width;
}

int32_t NGGameTextCodePage() {
	const NG_WINDOWS_FONT *font = active ? &now.font : NULL;
	for (const DefaultFontRecord &r : records) {
		if (!font)
			font = &r.font;
	}
	if (!font || font->window_font_name == 0xffff)
		return 1252;
	int32_t charset = 0;
	NGWindowsFontFaceName(NGGetString((int16_t)font->window_font_name), &charset);
	return NGCharsetCodePage(charset);
}

std::string NGGameTextUTF8(const char *text) {
	return NGCodePageToUTF8(text ? text : "", text ? strlen(text) : 0, NGGameTextCodePage());
}

std::string NGGameTextJson(const char *text) {
	if (NGGameTextCodePage() == 1252)
		return platform_json_string(text);
	const std::string utf8 = NGGameTextUTF8(text);
	std::string out = "\"";
	for (size_t i = 0; i < utf8.size();) {
		const uint8_t lead = (uint8_t)utf8[i];
		const size_t n = lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
		uint32_t c = n == 1 ? lead : lead & (0xFF >> (n + 1));
		for (size_t k = 1; k < n && i + k < utf8.size(); k++)
			c = c << 6 | ((uint8_t)utf8[i + k] & 0x3F);
		i += n;
		char esc[16];
		if (c == '"' || c == '\\') {
			out += '\\';
			out += (char)c;
		} else if (c >= 0x10000) {
			snprintf(esc, sizeof(esc), "\\u%04x\\u%04x", 0xD800 + ((c - 0x10000) >> 10), 0xDC00 + ((c - 0x10000) & 0x3FF));
			out += esc;
		} else if (c < 0x20 || c >= 0x7F) {
			snprintf(esc, sizeof(esc), "\\u%04x", c);
			out += esc;
		} else {
			out += (char)c;
		}
	}
	return out + "\"";
}

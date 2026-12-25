#pragma once
#include "../global/types.h"
#include <string>
#include <vector>

// WindowsFont= text in other scripts (log 1324): Cyrillic, Greek, Hebrew, Arabic,
// Thai, Chinese, Japanese, Korean ...
//
// TRNG prints WindowsFont text with GDI (StampaTestoWindows, 1.3.0.7 0x10023d0f).
// What letters a text's bytes are is decided by three things:
//   * the character set in the font's name, "204:Arial" (LOGFONT.lfCharSet):
//     the code page the bytes are read in;
//   * a text that starts with '&' is a "binary string": hex digits, two per byte
//     (ConvertiStringaBinaria 0x10023829);
//   * WFF_UNICODE: the bytes are UTF-16, low byte first, printed with DrawTextW.
//     WFF_UTF8 stands in the manual and is read by no TRNG build; it is honoured here.
// And WFF_FROM_RIGHT_TO_LEFT is DT_RTLREADING: the line is laid out from the right.
//
// Such a text goes through the engine as UTF-8 with a MARK in front (the byte order
// mark, NG_UTF8_MARK). The mark is what tells a text for this renderer from the
// plain Windows-1252 bytes of every other one, so it survives wrapping, dividing
// between frames and every "const char *" on the way. A text that needs none of the
// above comes back from NGWindowsFontText as it was, and nothing here touches it.
//
// Letters, joining, reading order and the fonts that stand in for a missing letter
// are CoreText's. On other systems the text is drawn as Windows-1252, said once.

#define NG_UTF8_MARK "\xEF\xBB\xBF"
#define NG_UTF8_MARK_LENGTH 3

inline bool NGIsUnicodeText(const char *text) {
	return text && (uint8_t)text[0] == 0xEF && (uint8_t)text[1] == 0xBB && (uint8_t)text[2] == 0xBF;
}

// The code page a GDI character set reads bytes in: 0 and 1 -> 1252, 204 -> 1251 ...
int32_t NGCharsetCodePage(int32_t charset);

// `text` as UTF-8, without the mark, read in `code_page`. A code page the system
// does not have is read as 1252.
std::string NGCodePageToUTF8(const char *text, size_t length, int32_t code_page);

// A text for a font named `font_name` ("204:Arial") with these WFF_ flags: marked
// UTF-8 if it needs this renderer, `text` itself if not. A '#0020' variable inside a
// hex text is filled in here - TRNG does it after the conversion too.
std::string NGWindowsFontText(const char *text, const char *font_name, uint16_t wff_flags);

// Display lines of a marked text no wider than `width_px`, each with the mark, as
// DrawText's DT_WORDBREAK breaks them: at blanks, between two characters if one of
// them is Chinese, Japanese or Korean, and inside Thai where a word ends. A word that
// is wider than the line stays whole.
struct NGUnicodeStyle {
	std::string family;        // the face's family, installed
	int32_t charset = 0;       // the font's character set
	int32_t pixel_size = 0;    // the cell height, as everywhere in this renderer
	float width_factor = 1.0F; // on top of GDI's width (the micro letters, the diary's 0.833)
	bool windows_font = true;  // GDI's width; false = the face's own
	bool bold = false;
	bool italic = false;
	bool underline = false;
	bool right_to_left = false;
};
std::vector<std::string> NGWrapUnicodeText(const char *marked, int32_t width_px, const NGUnicodeStyle &style);

struct NGUnicodeGlyph {
	int32_t font;              // index for NGUnicodeGlyphImage
	uint16_t glyph;
	float x, y;                // pen position from the line's start and baseline, y down
};
struct NGUnicodeLine {
	float width = 0.0F;
	std::vector<NGUnicodeGlyph> glyphs;
};
struct NGUnicodeLayout {
	std::vector<NGUnicodeLine> lines;
	float ascent = 0.0F;
	float line_advance = 0.0F;
	int32_t underline_top = 0, underline_height = 0;   // whole px below the baseline
	bool synthetic_bold = false;                       // the face has no bold of its own
};
// The layout of a marked text; valid until the next call. NULL = cannot be drawn.
const NGUnicodeLayout *NGLayoutUnicodeText(const char *marked, const NGUnicodeStyle &style);

// A glyph's picture in one of the atlas pages, baked on first use. `quarter` is the
// pen's place between two pixels, in quarters. `slot` is an NG_TTF_ATLAS slot.
struct NGUnicodeImage {
	int32_t slot;
	int32_t x_offset, y_offset, width, height;   // px, from the pen's whole pixel and the baseline
	float s0, t0, s1, t1;
};
bool NGUnicodeGlyphImage(int32_t font, uint16_t glyph, int32_t quarter, NGUnicodeImage *out);
// A solid spot in the atlas, for the underline.
bool NGUnicodeSolidImage(int32_t *out_slot, float *out_s, float *out_t);

#include "../tomb4/pch.h"
#include "trng_unicode_text.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <unordered_map>

#include <SDL.h>

#include "bgfx.h"
#include "function_table.h"
#include "specificfx.h"
#include "3dmath.h"
#include "trng_ttf_font.h"
#include "../game/trng/trng.h"
#include "../game/trng/trng_arithmetic.h"
#include "../game/trng/trng_script_parser.h"

#if defined(__APPLE__)
#include <CoreText/CoreText.h>
#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#endif

// See the header. The original: StampaTestoWindows and ConvertiStringaBinaria in
// Paolone's Oggetti.cpp, the same in the shipped 1.3.0.7 and 1.2.2.7.

int32_t NGCharsetCodePage(int32_t charset) {
	switch (charset) {
		case 2: return 42;       // SYMBOL: a picture font's own letters
		case 77: return 10000;   // MAC
		case 128: return 932;    // SHIFTJIS
		case 129: return 949;    // HANGUL
		case 130: return 1361;   // JOHAB
		case 134: return 936;    // GB2312
		case 136: return 950;    // CHINESEBIG5
		case 161: return 1253;   // GREEK
		case 162: return 1254;   // TURKISH
		case 163: return 1258;   // VIETNAMESE
		case 177: return 1255;   // HEBREW
		case 178: return 1256;   // ARABIC
		case 186: return 1257;   // BALTIC
		case 204: return 1251;   // RUSSIAN
		case 222: return 874;    // THAI
		case 238: return 1250;   // EASTEUROPE
		case 255: return 437;    // OEM
		default: return 1252;    // ANSI, DEFAULT and anything unknown
	}
}

namespace {

void AppendUTF8(std::string &out, uint32_t c) {
	if (c < 0x80) {
		out += (char)c;
	} else if (c < 0x800) {
		out += (char)(0xC0 | (c >> 6));
		out += (char)(0x80 | (c & 0x3F));
	} else if (c < 0x10000) {
		out += (char)(0xE0 | (c >> 12));
		out += (char)(0x80 | ((c >> 6) & 0x3F));
		out += (char)(0x80 | (c & 0x3F));
	} else {
		out += (char)(0xF0 | (c >> 18));
		out += (char)(0x80 | ((c >> 12) & 0x3F));
		out += (char)(0x80 | ((c >> 6) & 0x3F));
		out += (char)(0x80 | (c & 0x3F));
	}
}

// A line end or a tab is layout, every other control character is nothing GDI shows a
// letter for.
bool DrawableControl(uint32_t c) {
	return c == '\n' || c == '\t';
}

int32_t HexDigit(char c) {
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	return -1;
}

// "&CB30E530": the bytes of a binary string. False for a text that merely starts with
// '&' - TRNG prints nothing at all then; here it is drawn as written.
bool HexBytes(const char *text, std::string *out) {
	if (text[0] != '&' || !text[1]) {
		return false;
	}
	out->clear();
	int32_t high = -1;
	for (const char *p = text + 1; *p; p++) {
		const int32_t d = HexDigit(*p);
		if (d < 0) {
			return false;
		}
		if (high < 0) {
			high = d;
		} else {
			*out += (char)(high << 4 | d);
			high = -1;
		}
	}
	return !out->empty();
}

std::string UTF16ToUTF8(const std::string &bytes) {
	std::string out;
	const size_t units = bytes.size() / 2;
	auto unit = [&](size_t i) { return (uint32_t)(uint8_t)bytes[i * 2] | (uint32_t)(uint8_t)bytes[i * 2 + 1] << 8; };
	for (size_t i = 0; i < units; i++) {
		uint32_t c = unit(i);
		if (c == 0) {
			break;
		}
		if (c == 0xFEFF) {
			continue;   // a byte order mark the editor left in
		}
		if (c >= 0xD800 && c < 0xDC00 && i + 1 < units && unit(i + 1) >= 0xDC00 && unit(i + 1) < 0xE000) {
			c = 0x10000 + ((c - 0xD800) << 10) + (unit(++i) - 0xDC00);
		} else if (c >= 0xD800 && c < 0xE000) {
			c = 0xFFFD;
		}
		if (c >= 0x20 || DrawableControl(c)) {
			AppendUTF8(out, c);
		}
	}
	return out;
}

bool ValidUTF8(const std::string &s) {
	for (size_t i = 0; i < s.size();) {
		const uint8_t c = (uint8_t)s[i];
		const size_t n = c < 0x80 ? 1 : (c >= 0xC2 && c < 0xE0) ? 2 : (c >= 0xE0 && c < 0xF0) ? 3 : (c >= 0xF0 && c < 0xF5) ? 4 : 0;
		if (!n || i + n > s.size()) {
			return false;
		}
		for (size_t k = 1; k < n; k++) {
			if (((uint8_t)s[i + k] & 0xC0) != 0x80) {
				return false;
			}
		}
		i += n;
	}
	return true;
}

bool HasHighByte(const char *s) {
	for (; *s; s++) {
		if ((uint8_t)*s >= 0x80) {
			return true;
		}
	}
	return false;
}

// UTF-8 of the bytes a hex text or a plain one holds, read as the font's flags and code
// page say.
std::string DecodeBytes(const std::string &bytes, bool from_hex, int32_t code_page, uint16_t wff_flags) {
	if (from_hex && (wff_flags & NG_WFF_UNICODE)) {
		return UTF16ToUTF8(bytes);
	}
	if ((wff_flags & NG_WFF_UTF8) && ValidUTF8(bytes)) {
		return bytes;
	}
	return NGCodePageToUTF8(bytes.data(), bytes.size(), code_page);
}

// The '#0020' variables of a decoded hex text. The value of a text variable is bytes
// again (another hex text, even), so it is read by the same rules.
std::string FillVariables(const std::string &utf8, int32_t code_page, uint16_t wff_flags) {
	if (utf8.find('#') == std::string::npos) {
		return utf8;
	}
	std::string out;
	for (size_t i = 0; i < utf8.size();) {
		if (utf8[i] == '#' && i + 4 < utf8.size()) {
			const std::string token = utf8.substr(i, 5);
			const char *value = NGSubstituteVariablePlaceholders(token.c_str());
			if (value && token != value) {
				std::string bytes;
				const bool hex = HexBytes(value, &bytes);
				out += DecodeBytes(hex ? bytes : std::string(value), hex, code_page, wff_flags);
				i += 5;
				continue;
			}
		}
		out += utf8[i++];
	}
	return out;
}

} // namespace

#if defined(__APPLE__)

namespace {

CFStringEncoding CodePageEncoding(int32_t code_page) {
	if (code_page == 10000) {
		return kCFStringEncodingMacRoman;
	}
	const CFStringEncoding e = CFStringConvertWindowsCodepageToEncoding((UInt32)code_page);
	return e != kCFStringEncodingInvalidId && CFStringIsEncodingAvailable(e) ? e : kCFStringEncodingInvalidId;
}

// One character of 1 or 2 bytes, 0 = the code page has none there.
uint32_t DecodeOne(CFStringEncoding encoding, const uint8_t *bytes, CFIndex length) {
	CFStringRef s = CFStringCreateWithBytes(kCFAllocatorDefault, bytes, length, encoding, false);
	if (!s) {
		return 0;
	}
	uint32_t c = 0;
	const CFIndex n = CFStringGetLength(s);
	if (n >= 1) {
		c = CFStringGetCharacterAtIndex(s, 0);
		if (n >= 2 && CFStringIsSurrogateHighCharacter((UniChar)c)) {
			c = CFStringGetLongCharacterForSurrogatePair((UniChar)c, CFStringGetCharacterAtIndex(s, 1));
		}
	}
	CFRelease(s);
	return c;
}

bool LeadByte(int32_t code_page, uint8_t b) {
	switch (code_page) {
		case 932: return (b >= 0x81 && b <= 0x9F) || (b >= 0xE0 && b <= 0xFC);
		case 936: case 949: case 950: return b >= 0x81 && b <= 0xFE;
		case 1361: return (b >= 0x84 && b <= 0xD3) || (b >= 0xD8 && b <= 0xDE) || (b >= 0xE0 && b <= 0xF9);
		default: return false;
	}
}

} // namespace

std::string NGCodePageToUTF8(const char *text, size_t length, int32_t code_page) {
	std::string out;
	CFStringEncoding encoding = code_page == 42 ? kCFStringEncodingWindowsLatin1 : CodePageEncoding(code_page);
	if (encoding == kCFStringEncodingInvalidId) {
		static std::vector<int32_t> noted;
		bool said = false;
		for (int32_t n : noted) {
			said = said || n == code_page;
		}
		if (!said) {
			noted.push_back(code_page);
			NGLog(NG_LOG_TYPE_ERROR, "text in other scripts: macOS has no code page %d; its text is read as Windows-1252 (log 1324)", code_page);
		}
		code_page = 1252;
		encoding = kCFStringEncodingWindowsLatin1;
	}

	// The single bytes of a code page never change: one table each.
	static std::map<int32_t, std::vector<uint32_t>> tables;
	std::vector<uint32_t> &table = tables[code_page];
	if (table.empty()) {
		table.resize(256);
		for (int32_t b = 0; b < 256; b++) {
			const uint8_t byte = (uint8_t)b;
			table[b] = b < 0x80 ? (uint32_t)b : LeadByte(code_page, byte) ? 0 : DecodeOne(encoding, &byte, 1);
			if (code_page == 42 && b >= 0x20) {
				table[b] = 0xF000 + b;
			}
			// A byte the page leaves free is its own code, as MultiByteToWideChar has it.
			if (!table[b] && b >= 0x80 && !LeadByte(code_page, byte)) {
				table[b] = (uint32_t)b;
			}
		}
	}

	for (size_t i = 0; i < length && text[i]; i++) {
		const uint8_t b = (uint8_t)text[i];
		uint32_t c = table[b];
		if (LeadByte(code_page, b) && i + 1 < length && text[i + 1]) {
			const uint8_t pair[2] = { b, (uint8_t)text[i + 1] };
			c = DecodeOne(encoding, pair, 2);
			i++;
			if (!c) {
				c = 0xFFFD;
			}
		}
		if (c >= 0x20 && !(c >= 0x7F && c < 0xA0)) {
			AppendUTF8(out, c);
		} else if (DrawableControl(c)) {
			out += (char)c;
		}
	}
	return out;
}

std::string NGWindowsFontText(const char *text, const char *font_name, uint16_t wff_flags) {
	if (!text || !*text || NGIsUnicodeText(text)) {
		return text ? text : "";
	}
	int32_t charset = 0;
	NGWindowsFontFaceName(font_name, &charset);
	const int32_t code_page = NGCharsetCodePage(charset);

	std::string bytes;
	const bool hex = HexBytes(text, &bytes);
	const bool other = hex || code_page != 1252 || (wff_flags & NG_WFF_FROM_RIGHT_TO_LEFT) ||
	                   ((wff_flags & NG_WFF_UTF8) && HasHighByte(text));
	if (!other) {
		return text;
	}
	std::string utf8 = DecodeBytes(hex ? bytes : std::string(text), hex, code_page, wff_flags);
	if (hex) {
		utf8 = FillVariables(utf8, code_page, wff_flags);
	}
	return NG_UTF8_MARK + utf8;
}

namespace {

// ---- fonts ---------------------------------------------------------------------------

struct UnicodeFont {
	CTFontRef font;
	float stretch;   // GDI's width for this face, see NGWindowsFontWidthStretch
	bool slanted;    // leans by a matrix: its picture is wider than its box
};
std::vector<UnicodeFont> fonts;

struct GlyphKey {
	uint64_t key;
	bool operator==(const GlyphKey &o) const { return key == o.key; }
};
struct GlyphKeyHash {
	size_t operator()(const GlyphKey &k) const { return std::hash<uint64_t>()(k.key * 0x9E3779B97F4A7C15ULL); }
};
struct BakedGlyph {
	int32_t page;
	NGUnicodeImage image;
};
std::unordered_map<GlyphKey, BakedGlyph, GlyphKeyHash> glyph_cache;

const int32_t ATLAS_PAGE = 2048;
const int32_t SOLID = 4;
struct AtlasPage {
	bool open = false;
	int32_t pen_x = 1, pen_y = 1, row_height = 0;
	uint32_t last_used = 0;
};
AtlasPage pages[NG_TTF_UNICODE_SLOTS];
int32_t current_page = 0;

std::unordered_map<std::string, NGUnicodeLayout> layout_cache;

void ForgetPage(int32_t page) {
	pages[page] = AtlasPage();
	for (auto it = glyph_cache.begin(); it != glyph_cache.end();) {
		it = it->second.page == page ? glyph_cache.erase(it) : std::next(it);
	}
}

void ForgetFonts() {
	layout_cache.clear();
	glyph_cache.clear();
	for (AtlasPage &p : pages) {
		p = AtlasPage();
	}
	for (UnicodeFont &f : fonts) {
		CFRelease(f.font);
	}
	fonts.clear();
}

bool HasCharacter(CTFontRef font, uint32_t c) {
	UniChar u[2];
	CGGlyph g[2] = { 0, 0 };
	const CFIndex n = CFStringGetSurrogatePairForLongCharacter(c, u) ? 2 : 1;
	if (n == 1) {
		u[0] = (UniChar)c;
	}
	return CTFontGetGlyphsForCharacters(font, u, g, n) && g[0] != 0;
}

// A face drawn for ideographs: GDI's average width for one is HALF an ideograph - the
// width of its Latin letters - whatever its OS/2 table averages over 20,000 characters.
bool IdeographFace(CTFontRef font) {
	return HasCharacter(font, 0x3042) || HasCharacter(font, 0x4E00) || HasCharacter(font, 0xAC00);
}

// OS/2 xAvgCharWidth in em, 0 = no usable table.
float AverageWidthEm(CTFontRef font) {
	float avg = 0.0F;
	if (CFDataRef os2 = CTFontCopyTable(font, kCTFontTableOS2, kCTFontTableOptionNoOptions)) {
		if (CFDataGetLength(os2) >= 4) {
			const UInt8 *d = CFDataGetBytePtr(os2);
			const int16_t v = (int16_t)(d[2] << 8 | d[3]);
			const unsigned upem = CTFontGetUnitsPerEm(font);
			if (v > 0 && upem > 0) {
				avg = (float)v / (float)upem;
			}
		}
		CFRelease(os2);
	}
	return avg;
}

float CellEm(CTFontRef font) {
	const CGFloat size = CTFontGetSize(font);
	return size > 0 ? (float)((CTFontGetAscent(font) + CTFontGetDescent(font)) / size) : 1.0F;
}

// The character that says whether a face can show a character set at all.
uint32_t CharsetSample(int32_t charset) {
	switch (NGCharsetCodePage(charset)) {
		case 932: return 0x3042;
		case 949: case 1361: return 0xD55C;
		case 936: return 0x56FD;
		case 950: return 0x570B;
		case 1253: return 0x03A9;
		case 1254: return 0x011F;
		case 1258: return 0x01A1;
		case 1255: return 0x05D0;
		case 1256: return 0x0639;
		case 1257: return 0x0123;
		case 1251: return 0x0416;
		case 874: return 0x0E01;
		case 1250: return 0x0151;
		default: return 0;
	}
}

bool FarEast(int32_t charset) {
	switch (NGCharsetCodePage(charset)) {
		case 932: case 949: case 1361: case 936: case 950: return true;
		default: return false;
	}
}

// GDI's width for `font` in a text whose cell is `cell_em` of the font's own em high.
float StretchOf(CTFontRef font, bool half_ideograph, float cell_em, const NGUnicodeStyle &style) {
	if (!style.windows_font) {
		return style.width_factor;
	}
	return NGWindowsFontWidthStretch(half_ideograph ? 0.5F : AverageWidthEm(font), cell_em) * style.width_factor;
}

// The faces to stand in where the named one has no letters for a script, before macOS's own
// choice: those Windows itself would take, as far as macOS ships them, and for the Far East
// the Mac's faces nearest to MS Gothic, SimSun, Gulim and MingLiU.
const char *const *StandIns(int32_t charset) {
	static const char *const west[] = { "Microsoft Sans Serif", "Tahoma", "Arial", "Times New Roman", NULL };
	static const char *const japanese[] = { "MS Gothic", "Hiragino Sans", "Hiragino Kaku Gothic ProN", NULL };
	static const char *const korean[] = { "Gulim", "Apple SD Gothic Neo", "AppleGothic", NULL };
	static const char *const simplified[] = { "SimSun", "Songti SC", "PingFang SC", "Heiti SC", NULL };
	static const char *const traditional[] = { "MingLiU", "Songti TC", "PingFang TC", "Heiti TC", NULL };
	switch (NGCharsetCodePage(charset)) {
		case 932: return japanese;
		case 949: case 1361: return korean;
		case 936: return simplified;
		case 950: return traditional;
		default: return west;
	}
}

// The family, if it is installed under exactly this name.
CTFontRef CreateInstalled(const char *family, CGFloat size) {
	CFStringRef name = CFStringCreateWithCString(kCFAllocatorDefault, family, kCFStringEncodingUTF8);
	CTFontRef font = name ? CTFontCreateWithName(name, size, NULL) : NULL;
	if (font) {
		CFStringRef is = CTFontCopyFamilyName(font);
		const bool same = is && CFStringCompare(is, name, kCFCompareCaseInsensitive) == kCFCompareEqualTo;
		if (is) {
			CFRelease(is);
		}
		if (!same) {
			CFRelease(font);
			font = NULL;
		}
	}
	if (name) {
		CFRelease(name);
	}
	return font;
}

// The stand-ins as the list CoreText goes through for each letter the face lacks.
CFArrayRef CreateCascade(int32_t charset) {
	CFMutableArrayRef list = CFArrayCreateMutable(kCFAllocatorDefault, 0, &kCFTypeArrayCallBacks);
	auto add = [&](const char *const *names) {
		for (; *names; names++) {
			if (CTFontRef font = CreateInstalled(*names, 12.0)) {
				CTFontDescriptorRef d = CTFontCopyFontDescriptor(font);
				CFArrayAppendValue(list, d);
				CFRelease(d);
				CFRelease(font);
			}
		}
	};
	add(StandIns(charset));
	if (FarEast(charset)) {
		add(StandIns(0));
	}
	return list;
}

int32_t FontIndex(CTFontRef font, float stretch, bool slanted) {
	for (size_t i = 0; i < fonts.size(); i++) {
		if (fabsf(fonts[i].stretch - stretch) < 0.0005F && CFEqual(fonts[i].font, font)) {
			return (int32_t)i;
		}
	}
	UnicodeFont f = { (CTFontRef)CFRetain(font), stretch, slanted };
	fonts.push_back(f);
	return (int32_t)fonts.size() - 1;
}

// The face the style asks for at the size whose cell is the style's height. A family
// that cannot show the character set at all gives way to the system's face for it, for
// the whole text - GDI's mapper picks ONE face, and the character set outweighs the
// name.
CTFontRef CreateBaseFont(const NGUnicodeStyle &style, bool *out_replaced, bool *out_slanted, bool *out_synthetic_bold,
                         float *out_cell_em, float *out_ascent_em, float *out_leading_em) {
	*out_replaced = *out_slanted = *out_synthetic_bold = false;
	CFStringRef name = CFStringCreateWithCString(kCFAllocatorDefault, style.family.c_str(), kCFStringEncodingUTF8);
	if (!name) {
		return NULL;
	}
	CTFontRef font = CTFontCreateWithName(name, 100.0, NULL);
	CFRelease(name);
	if (!font) {
		return NULL;
	}
	const uint32_t sample = CharsetSample(style.charset);
	if (sample && !HasCharacter(font, sample)) {
		CTFontRef other = NULL;
		for (const char *const *names = StandIns(style.charset); *names && !other; names++) {
			other = CreateInstalled(*names, 100.0);
			if (other && !HasCharacter(other, sample)) {
				CFRelease(other);
				other = NULL;
			}
		}
		const UniChar u = (UniChar)sample;
		CFStringRef s = other ? NULL : CFStringCreateWithCharacters(kCFAllocatorDefault, &u, 1);
		if (s) {
			other = CTFontCreateForString(font, s, CFRangeMake(0, 1));
			CFRelease(s);
			if (other && !HasCharacter(other, sample)) {
				CFRelease(other);
				other = NULL;
			}
		}
		if (other) {
			CFRelease(font);
			font = other;
			*out_replaced = true;
		}
	}

	const CTFontSymbolicTraits wanted = (style.bold ? kCTFontTraitBold : 0) | (style.italic ? kCTFontTraitItalic : 0);
	if (wanted) {
		CTFontRef styled = CTFontCreateCopyWithSymbolicTraits(font, 0.0, NULL, wanted, wanted);
		if (!styled && style.bold) {
			styled = CTFontCreateCopyWithSymbolicTraits(font, 0.0, NULL, kCTFontTraitBold, kCTFontTraitBold);
		}
		if (!styled && style.italic) {
			styled = CTFontCreateCopyWithSymbolicTraits(font, 0.0, NULL, kCTFontTraitItalic, kCTFontTraitItalic);
		}
		if (styled) {
			CFRelease(font);
			font = styled;
		}
		const CTFontSymbolicTraits have = CTFontGetSymbolicTraits(font);
		*out_synthetic_bold = style.bold && !(have & kCTFontTraitBold);
		*out_slanted = style.italic && !(have & kCTFontTraitItalic);
	}

	// A Far Eastern face of Windows fills its cell with its em (MS Gothic, SimSun, Gulim:
	// 0.86 above the baseline, 0.14 below). The Mac's have cells of 1 to 1.4 em and wide
	// line gaps, so the one that stands in is measured as those are.
	const bool em_cell = *out_replaced && FarEast(style.charset);
	*out_cell_em = em_cell ? 1.0F : CellEm(font);
	*out_ascent_em = em_cell ? 0.86F : (float)(CTFontGetAscent(font) / CTFontGetSize(font));
	*out_leading_em = em_cell ? 0.0F : (float)(CTFontGetLeading(font) / CTFontGetSize(font));
	const CGFloat em = (CGFloat)style.pixel_size / (CGFloat)*out_cell_em;
	// The lean this renderer gives a face without italics of its own (0.21 of the height).
	const CGAffineTransform lean = CGAffineTransformMake(1.0, 0.0, 0.21, 1.0, 0.0, 0.0);
	CFArrayRef cascade = CreateCascade(style.charset);
	const void *key = kCTFontCascadeListAttribute, *value = cascade;
	CFDictionaryRef attributes = CFDictionaryCreate(kCFAllocatorDefault, &key, &value, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
	CTFontDescriptorRef descriptor = CTFontDescriptorCreateWithAttributes(attributes);
	CTFontRef sized = CTFontCreateCopyWithAttributes(font, em, *out_slanted ? &lean : NULL, descriptor);
	CFRelease(descriptor);
	CFRelease(attributes);
	CFRelease(cascade);
	CFRelease(font);
	return sized;
}

// ---- layout --------------------------------------------------------------------------

std::string StyleKey(const NGUnicodeStyle &s) {
	char buf[160];
	snprintf(buf, sizeof(buf), "|%d|%d|%.4f|%d%d%d%d%d|%dx%d|", s.charset, s.pixel_size, s.width_factor, s.windows_font, s.bold,
	         s.italic, s.underline, s.right_to_left, phd_winwidth, phd_winheight);
	return s.family + buf;
}

// The text of one line or paragraph with everything CoreText needs to lay it out. No
// pair kerning and no fancy ligatures: GDI's DrawText has neither. The ligatures a script
// cannot do without (Arabic lam-alef) stay.
CFAttributedStringRef CreateAttributed(CFStringRef text, CTFontRef font, bool right_to_left) {
	const CTWritingDirection direction = right_to_left ? kCTWritingDirectionRightToLeft : kCTWritingDirectionLeftToRight;
	const CTParagraphStyleSetting setting = { kCTParagraphStyleSpecifierBaseWritingDirection, sizeof(direction), &direction };
	CTParagraphStyleRef paragraph = CTParagraphStyleCreate(&setting, 1);
	const float zero = 0.0F;
	const int32_t none = 0;
	CFNumberRef kern = CFNumberCreate(kCFAllocatorDefault, kCFNumberFloatType, &zero);
	CFNumberRef ligature = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &none);
	const void *keys[] = { kCTFontAttributeName, kCTKernAttributeName, kCTLigatureAttributeName, kCTParagraphStyleAttributeName };
	const void *values[] = { font, kern, ligature, paragraph };
	CFDictionaryRef attributes = CFDictionaryCreate(kCFAllocatorDefault, keys, values, 4, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
	CFAttributedStringRef out = CFAttributedStringCreate(kCFAllocatorDefault, text, attributes);
	CFRelease(attributes);
	CFRelease(ligature);
	CFRelease(kern);
	CFRelease(paragraph);
	return out;
}

struct BaseFont {
	CTFontRef font = NULL;
	bool replaced = false, slanted = false, synthetic_bold = false;
	float stretch = 1.0F;
	float cell_em = 1.0F, ascent_em = 0.8F, leading_em = 0.0F;
	~BaseFont() { if (font) CFRelease(font); }
	explicit BaseFont(const NGUnicodeStyle &style) {
		font = CreateBaseFont(style, &replaced, &slanted, &synthetic_bold, &cell_em, &ascent_em, &leading_em);
		if (font) {
			stretch = StretchOf(font, FarEast(style.charset) && IdeographFace(font), cell_em, style);
		}
	}
};

// A laid-out line as glyphs with their pens. Each run is stretched about its own start, so
// a stand-in face that has another width does not move its neighbours apart.
void ReadLine(CTLineRef line, const BaseFont &base, const NGUnicodeStyle &style, NGUnicodeLine *out) {
	float pen = 0.0F, natural = 0.0F;
	CFArrayRef runs = CTLineGetGlyphRuns(line);
	for (CFIndex r = 0; r < CFArrayGetCount(runs); r++) {
		CTRunRef run = (CTRunRef)CFArrayGetValueAtIndex(runs, r);
		const CFIndex n = CTRunGetGlyphCount(run);
		if (n <= 0) {
			continue;
		}
		CFDictionaryRef attributes = CTRunGetAttributes(run);
		CTFontRef font = (CTFontRef)CFDictionaryGetValue(attributes, kCTFontAttributeName);
		float stretch = base.stretch;
		if (font && !CFEqual(font, base.font) && IdeographFace(font)) {
			stretch = StretchOf(font, true, base.cell_em, style);
		}
		const int32_t index = FontIndex(font ? font : base.font, stretch, base.slanted);

		std::vector<CGGlyph> glyphs((size_t)n);
		std::vector<CGPoint> positions((size_t)n);
		CTRunGetGlyphs(run, CFRangeMake(0, 0), glyphs.data());
		CTRunGetPositions(run, CFRangeMake(0, 0), positions.data());
		for (CFIndex i = 0; i < n; i++) {
			if (glyphs[(size_t)i] == kCGFontIndexInvalid) {
				continue;
			}
			NGUnicodeGlyph g;
			g.font = index;
			g.glyph = glyphs[(size_t)i];
			g.x = pen + ((float)positions[(size_t)i].x - natural) * stretch;
			g.y = -(float)positions[(size_t)i].y;
			out->glyphs.push_back(g);
		}
		const float advance = (float)CTRunGetTypographicBounds(run, CFRangeMake(0, 0), NULL, NULL, NULL);
		natural += advance;
		pen += advance * stretch;
	}
	out->width = pen;
}

CFStringRef CreateString(const char *utf8, size_t length) {
	return CFStringCreateWithBytes(kCFAllocatorDefault, (const UInt8 *)utf8, (CFIndex)length, kCFStringEncodingUTF8, false);
}

// The renderer's tab is four spaces wide, whatever the column (NGPrintTrueTypeString).
std::string WithoutTabs(const std::string &line) {
	std::string out;
	for (char c : line) {
		if (c == '\t') {
			out += "    ";
		} else {
			out += c;
		}
	}
	return out;
}

void TraceLine(const std::string &line, const NGUnicodeLine &l, const NGUnicodeStyle &style) {
	fprintf(stderr, "UNICODE_TEXT: \"%s\" family \"%s\" charset %d cell %d px rtl %d width %.2f\n", line.c_str(), style.family.c_str(),
	        style.charset, style.pixel_size, (int32_t)style.right_to_left, l.width);
	int32_t last = -1;
	for (const NGUnicodeGlyph &g : l.glyphs) {
		if (g.font != last) {
			last = g.font;
			CFStringRef name = CTFontCopyPostScriptName(fonts[(size_t)g.font].font);
			char buf[128] = "";
			CFStringGetCString(name, buf, sizeof(buf), kCFStringEncodingUTF8);
			CFRelease(name);
			fprintf(stderr, "%sUNICODE_RUN: %s em %.3f stretch %.4f:", last == l.glyphs[0].font && &g == &l.glyphs[0] ? "" : "\n", buf,
			        CTFontGetSize(fonts[(size_t)g.font].font), fonts[(size_t)g.font].stretch);
		}
		fprintf(stderr, " %d@%.2f,%.2f", (int32_t)g.glyph, g.x, g.y);
	}
	fprintf(stderr, "\n");
	fflush(stderr);
}

} // namespace

const NGUnicodeLayout *NGLayoutUnicodeText(const char *marked, const NGUnicodeStyle &style) {
	if (!NGIsUnicodeText(marked) || style.pixel_size <= 0) {
		return NULL;
	}
	// A pulsing or a flying text takes a new size each frame: start again before the
	// fonts pile up. Nothing of this frame is drawn from them any more once a frame has
	// gone by, which the page clock says.
	if (fonts.size() > 600) {
		ForgetFonts();
	}
	const std::string key = StyleKey(style) + marked;
	const auto found = layout_cache.find(key);
	if (found != layout_cache.end()) {
		return &found->second;
	}
	const BaseFont base(style);
	if (!base.font) {
		return NULL;
	}
	if (layout_cache.size() > 400) {
		layout_cache.clear();
	}
	NGUnicodeLayout &out = layout_cache[key];
	const float em = (float)CTFontGetSize(base.font);
	out.ascent = base.ascent_em * em;
	out.line_advance = (base.cell_em + base.leading_em) * em;
	out.synthetic_bold = base.synthetic_bold;
	if (style.underline) {
		// CoreText gives the line's middle, GDI (and the face's 'post' table) its top.
		const float thick = (float)CTFontGetUnderlineThickness(base.font);
		const float top = -(float)CTFontGetUnderlinePosition(base.font) - thick * 0.5F;
		out.underline_top = (int32_t)lroundf(top);
		out.underline_height = (int32_t)lroundf(thick) < 1 ? 1 : (int32_t)lroundf(thick);
	}

	const bool trace = T4P_GETENV("T4P_DEBUG_UNICODE_TEXT") != nullptr;
	const std::string body = marked + NG_UTF8_MARK_LENGTH;
	for (size_t at = 0;;) {
		const size_t eol = body.find('\n', at);
		const std::string line = WithoutTabs(body.substr(at, eol == std::string::npos ? std::string::npos : eol - at));
		out.lines.emplace_back();
		if (!line.empty()) {
			if (CFStringRef text = CreateString(line.data(), line.size())) {
				CFAttributedStringRef attributed = CreateAttributed(text, base.font, style.right_to_left);
				CTLineRef laid = CTLineCreateWithAttributedString(attributed);
				ReadLine(laid, base, style, &out.lines.back());
				CFRelease(laid);
				CFRelease(attributed);
				CFRelease(text);
				if (trace && !out.lines.back().glyphs.empty()) {
					TraceLine(line, out.lines.back(), style);
				}
			}
		}
		if (eol == std::string::npos) {
			break;
		}
		at = eol + 1;
	}
	return &out;
}

// ---- line breaks ----------------------------------------------------------------------

namespace {

// Written without blanks, a break may stand on either side of it.
bool Ideographic(UniChar c) {
	return (c >= 0x1100 && c <= 0x11FF) || (c >= 0x2E80 && c <= 0x9FFF) || (c >= 0xA000 && c <= 0xA4CF) ||
	       (c >= 0xAC00 && c <= 0xD7AF) || (c >= 0xF900 && c <= 0xFAFF) || (c >= 0xFE30 && c <= 0xFE4F) ||
	       (c >= 0xFF01 && c <= 0xFFEF) || (c >= 0xD800 && c <= 0xDFFF);
}

bool WordlessScript(UniChar c) {   // Thai, Lao, Burmese, Khmer
	return (c >= 0x0E00 && c <= 0x0EFF) || (c >= 0x1000 && c <= 0x109F) || (c >= 0x1780 && c <= 0x17FF);
}

bool MayNotStartALine(UniChar c) {
	static const UniChar list[] = { 0x3001, 0x3002, 0xFF0C, 0xFF0E, 0xFF01, 0xFF1F, 0xFF1A, 0xFF1B, 0x30FB, 0x300D, 0x300F, 0xFF09,
	                                0x3009, 0x300B, 0x3011, 0x3015, 0xFF3D, 0xFF5D, 0x30FC, 0x3005, 0x2019, 0x201D, 0x2026, ')', ']',
	                                '}', '.', ',', '!', '?', ':', ';', '%' };
	for (UniChar u : list) {
		if (u == c) {
			return true;
		}
	}
	return false;
}

bool MayNotEndALine(UniChar c) {
	static const UniChar list[] = { 0x300C, 0x300E, 0xFF08, 0x3008, 0x300A, 0x3010, 0x3014, 0xFF3B, 0xFF5B, 0x2018, 0x201C, '(', '[', '{' };
	for (UniChar u : list) {
		if (u == c) {
			return true;
		}
	}
	return false;
}

struct Break {
	CFIndex end;    // the line's text ends here
	CFIndex next;   // the next line starts here (behind the blanks)
};

std::vector<Break> BreaksOf(CFStringRef text) {
	std::vector<Break> out;
	const CFIndex n = CFStringGetLength(text);
	std::vector<UniChar> c((size_t)n);
	CFStringGetCharacters(text, CFRangeMake(0, n), c.data());

	std::vector<bool> thai((size_t)n + 1, false);
	bool any_thai = false;
	for (UniChar u : c) {
		any_thai = any_thai || WordlessScript(u);
	}
	if (any_thai) {
		CFStringTokenizerRef words = CFStringTokenizerCreate(kCFAllocatorDefault, text, CFRangeMake(0, n), kCFStringTokenizerUnitWordBoundary, NULL);
		while (words && CFStringTokenizerAdvanceToNextToken(words) != kCFStringTokenizerTokenNone) {
			const CFRange r = CFStringTokenizerGetCurrentTokenRange(words);
			if (r.location > 0 && r.location < n) {
				thai[(size_t)r.location] = true;
			}
		}
		if (words) {
			CFRelease(words);
		}
	}

	for (CFIndex i = 1; i < n; i++) {
		const UniChar before = c[(size_t)i - 1], here = c[(size_t)i];
		if (before == ' ' && here != ' ') {
			CFIndex end = i - 1;
			while (end > 0 && c[(size_t)end - 1] == ' ') {
				end--;
			}
			if (end > 0) {
				out.push_back({ end, i });
			}
			continue;
		}
		if (here == ' ' || before == ' ' || CFStringIsSurrogateLowCharacter(here)) {
			continue;
		}
		if ((Ideographic(before) || Ideographic(here)) && !MayNotStartALine(here) && !MayNotEndALine(before)) {
			out.push_back({ i, i });
		} else if (WordlessScript(before) && WordlessScript(here) && thai[(size_t)i]) {
			out.push_back({ i, i });
		}
	}
	return out;
}

} // namespace

std::vector<std::string> NGWrapUnicodeText(const char *marked, int32_t width_px, const NGUnicodeStyle &style) {
	// Every text on the screen asks again in every frame.
	static std::unordered_map<std::string, std::vector<std::string>> cache;
	const std::string key = std::to_string(width_px) + StyleKey(style) + marked;
	const auto found = cache.find(key);
	if (found != cache.end()) {
		return found->second;
	}
	if (cache.size() > 400) {
		cache.clear();
	}
	std::vector<std::string> &out = cache[key];
	const BaseFont base(style);
	const std::string body = marked + NG_UTF8_MARK_LENGTH;
	for (size_t at = 0; at <= body.size();) {
		const size_t eol = body.find('\n', at);
		if (eol == std::string::npos && at == body.size() && at > 0) {
			break;   // the last newline ends a line, it does not start one
		}
		const std::string line = WithoutTabs(body.substr(at, eol == std::string::npos ? std::string::npos : eol - at));
		at = eol == std::string::npos ? body.size() + 1 : eol + 1;

		CFStringRef text = line.empty() || !base.font || width_px <= 0 ? NULL : CreateString(line.data(), line.size());
		if (!text) {
			out.push_back(NG_UTF8_MARK + line);
			continue;
		}
		const std::vector<Break> breaks = BreaksOf(text);
		CFAttributedStringRef attributed = CreateAttributed(text, base.font, style.right_to_left);
		CTTypesetterRef setter = CTTypesetterCreateWithAttributedString(attributed);
		const CFIndex n = CFStringGetLength(text);
		auto fits = [&](CFIndex from, CFIndex to) {
			CTLineRef l = CTTypesetterCreateLine(setter, CFRangeMake(from, to - from));
			NGUnicodeLine measured;
			ReadLine(l, base, style, &measured);
			CFRelease(l);
			return measured.width <= (float)width_px + 0.01F;
		};
		size_t next_break = 0;
		for (CFIndex start = 0; start < n;) {
			CFIndex end = n, next = n;
			if (!fits(start, n)) {
				// The last break that still fits; one word that does not goes out whole.
				bool have = false;
				for (size_t b = next_break; b < breaks.size(); b++) {
					if (breaks[b].end <= start) {
						continue;
					}
					if (have && !fits(start, breaks[b].end)) {
						break;
					}
					end = breaks[b].end;
					next = breaks[b].next;
					next_break = b + 1;
					have = true;
					if (!fits(start, end)) {
						break;
					}
				}
				if (!have) {
					end = next = n;
				}
			}
			CFStringRef part = CFStringCreateWithSubstring(kCFAllocatorDefault, text, CFRangeMake(start, end - start));
			const CFIndex room = CFStringGetMaximumSizeForEncoding(CFStringGetLength(part), kCFStringEncodingUTF8) + 1;
			std::vector<char> utf8((size_t)room, 0);
			CFStringGetCString(part, utf8.data(), room, kCFStringEncodingUTF8);
			CFRelease(part);
			out.push_back(NG_UTF8_MARK + std::string(utf8.data()));
			start = next;
		}
		CFRelease(setter);
		CFRelease(attributed);
		CFRelease(text);
	}
	return out;
}

// ---- the atlas -------------------------------------------------------------------------

namespace {

int32_t SlotOf(int32_t page) {
	return NG_TTF_SIZE_ATLAS_SLOTS + page;
}

void Upload(int32_t page, int32_t x, int32_t y, int32_t w, int32_t h, const std::vector<uint8_t> &coverage) {
	const bgfx::Memory *mem = bgfx::alloc((uint32_t)(w * h * 4));
	for (int32_t i = 0; i < w * h; i++) {
		mem->data[i * 4 + 0] = 255;
		mem->data[i * 4 + 1] = 255;
		mem->data[i * 4 + 2] = 255;
		mem->data[i * 4 + 3] = coverage[(size_t)i];
	}
	bgfx::updateTexture2D(ng_ttf_atlas_texture[SlotOf(page)], 0, 0, (uint16_t)x, (uint16_t)y, (uint16_t)w, (uint16_t)h, mem);
}

bool OpenPage(int32_t page) {
	AtlasPage &p = pages[page];
	if (p.open) {
		return true;
	}
	bgfx::TextureHandle &texture = ng_ttf_atlas_texture[SlotOf(page)];
	if (!bgfx::isValid(texture)) {
		texture = bgfx::createTexture2D(ATLAS_PAGE, ATLAS_PAGE, false, 1, bgfx::TextureFormat::BGRA8, BGFX_TEXTURE_NONE, NULL);
		if (!bgfx::isValid(texture)) {
			return false;
		}
	}
	p.open = true;
	Upload(page, 0, 0, SOLID + 2, SOLID + 2, std::vector<uint8_t>((size_t)(SOLID + 2) * (SOLID + 2), 255));
	p.pen_x = SOLID + 3;
	p.pen_y = 0;
	p.row_height = SOLID + 2;
	return true;
}

// Room for w x h texels. A full page is followed by the next; when all are full the one
// that has not been drawn from for the longest starts again - never one of the last tenth
// of a second, whose quads may still be waiting to be drawn.
bool Reserve(int32_t w, int32_t h, int32_t *out_page, int32_t *out_x, int32_t *out_y) {
	if (w > ATLAS_PAGE || h > ATLAS_PAGE - SOLID - 3) {
		return false;
	}
	for (int32_t attempt = 0; attempt < NG_TTF_UNICODE_SLOTS + 1; attempt++) {
		if (!OpenPage(current_page)) {
			return false;
		}
		AtlasPage &p = pages[current_page];
		if (p.pen_x + w > ATLAS_PAGE) {
			p.pen_x = 0;
			p.pen_y += p.row_height;
			p.row_height = 0;
		}
		if (p.pen_y + h <= ATLAS_PAGE) {
			*out_page = current_page;
			*out_x = p.pen_x;
			*out_y = p.pen_y;
			p.pen_x += w;
			if (h > p.row_height) {
				p.row_height = h;
			}
			return true;
		}
		int32_t next = -1;
		for (int32_t i = 0; i < NG_TTF_UNICODE_SLOTS && next < 0; i++) {
			if (!pages[i].open) {
				next = i;
			}
		}
		if (next < 0) {
			next = 0;
			for (int32_t i = 1; i < NG_TTF_UNICODE_SLOTS; i++) {
				if (pages[i].last_used < pages[next].last_used) {
					next = i;
				}
			}
			if (SDL_GetTicks() - pages[next].last_used < 100) {
				return false;
			}
			ForgetPage(next);
		}
		current_page = next;
	}
	return false;
}

} // namespace

bool NGUnicodeGlyphImage(int32_t font, uint16_t glyph, int32_t quarter, NGUnicodeImage *out) {
	if (font < 0 || font >= (int32_t)fonts.size()) {
		return false;
	}
	const GlyphKey key = { (uint64_t)font << 24 | (uint64_t)glyph << 4 | (uint64_t)(quarter & 3) };
	const auto found = glyph_cache.find(key);
	if (found != glyph_cache.end()) {
		pages[found->second.page].last_used = SDL_GetTicks();
		*out = found->second.image;
		return true;
	}

	const UnicodeFont &f = fonts[(size_t)font];
	const CGGlyph g = glyph;
	CGRect box;
	CTFontGetBoundingRectsForGlyphs(f.font, kCTFontOrientationHorizontal, &g, &box, 1);
	BakedGlyph baked = {};
	if (CGRectIsEmpty(box)) {
		glyph_cache[key] = baked;   // a blank
		*out = baked.image;
		return true;
	}
	const float fraction = 0.25F * (float)(quarter & 3);
	const CGFloat lean = f.slanted ? CGRectGetHeight(box) * 0.25 : 0.0;
	const int32_t x0 = (int32_t)floor((CGRectGetMinX(box) - lean) * f.stretch + fraction) - 1;
	const int32_t x1 = (int32_t)ceil((CGRectGetMaxX(box) + lean) * f.stretch + fraction) + 1;
	const int32_t y0 = (int32_t)floor(CGRectGetMinY(box)) - 1;
	const int32_t y1 = (int32_t)ceil(CGRectGetMaxY(box)) + 1;
	const int32_t w = x1 - x0, h = y1 - y0;
	int32_t page = 0, at_x = 0, at_y = 0;
	if (w <= 0 || h <= 0 || !Reserve(w, h, &page, &at_x, &at_y)) {
		return false;
	}

	std::vector<uint8_t> coverage((size_t)w * (size_t)h, 0);
	CGContextRef context = CGBitmapContextCreate(coverage.data(), (size_t)w, (size_t)h, 8, (size_t)w, NULL, kCGImageAlphaOnly);
	if (!context) {
		return false;
	}
	CGContextSetShouldAntialias(context, true);
	CGContextSetAllowsFontSmoothing(context, false);
	CGContextSetShouldSmoothFonts(context, false);
	CGContextSetAllowsFontSubpixelPositioning(context, true);
	CGContextSetShouldSubpixelPositionFonts(context, true);
	CGContextSetAllowsFontSubpixelQuantization(context, false);
	CGContextSetShouldSubpixelQuantizeFonts(context, false);
	CGContextTranslateCTM(context, (CGFloat)(-x0) + fraction, (CGFloat)(-y0));
	CGContextScaleCTM(context, f.stretch, 1.0);
	CGContextSetTextMatrix(context, CGAffineTransformIdentity);
	const CGPoint origin = CGPointZero;
	CTFontDrawGlyphs(f.font, &g, &origin, 1, context);
	CGContextFlush(context);
	CGContextRelease(context);
	Upload(page, at_x, at_y, w, h, coverage);

	baked.page = page;
	baked.image.slot = SlotOf(page);
	baked.image.x_offset = x0;
	baked.image.y_offset = -y1;
	baked.image.width = w;
	baked.image.height = h;
	baked.image.s0 = (float)at_x / (float)ATLAS_PAGE;
	baked.image.t0 = (float)at_y / (float)ATLAS_PAGE;
	baked.image.s1 = (float)(at_x + w) / (float)ATLAS_PAGE;
	baked.image.t1 = (float)(at_y + h) / (float)ATLAS_PAGE;
	pages[page].last_used = SDL_GetTicks();
	glyph_cache[key] = baked;
	*out = baked.image;
	return true;
}

bool NGUnicodeSolidImage(int32_t *out_slot, float *out_s, float *out_t) {
	if (!OpenPage(current_page)) {
		return false;
	}
	pages[current_page].last_used = SDL_GetTicks();
	*out_slot = SlotOf(current_page);
	*out_s = *out_t = ((float)SOLID * 0.5F + 1.0F) / (float)ATLAS_PAGE;
	return true;
}

#else // not macOS

std::string NGCodePageToUTF8(const char *text, size_t length, int32_t code_page) {
	(void)code_page;
	std::string out;
	for (size_t i = 0; i < length && text[i]; i++) {
		AppendUTF8(out, (uint8_t)text[i]);
	}
	return out;
}

std::string NGWindowsFontText(const char *text, const char *font_name, uint16_t wff_flags) {
	int32_t charset = 0;
	NGWindowsFontFaceName(font_name, &charset);
	static bool noted = false;
	if (!noted && (NGCharsetCodePage(charset) != 1252 || (wff_flags & (NG_WFF_FROM_RIGHT_TO_LEFT | NG_WFF_UNICODE)))) {
		noted = true;
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "WindowsFont \"%s\" asks for another script, which is drawn on macOS only (log 1324)", font_name ? font_name : "");
	}
	return text ? text : "";
}

std::vector<std::string> NGWrapUnicodeText(const char *marked, int32_t, const NGUnicodeStyle &) { return { marked }; }
const NGUnicodeLayout *NGLayoutUnicodeText(const char *, const NGUnicodeStyle &) { return NULL; }
bool NGUnicodeGlyphImage(int32_t, uint16_t, int32_t, NGUnicodeImage *) { return false; }
bool NGUnicodeSolidImage(int32_t *, float *, float *) { return false; }

#endif

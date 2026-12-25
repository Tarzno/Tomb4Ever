#pragma once
#include "../../global/types.h"

// TRNG's "new font": a high-resolution font a level ships as FONT_GRAPHICS
// sprites, with its glyph table hidden in the texture pixels.
//
// The real engine does not draw this font with tomb4's code at all - TRNG
// deletes PrintString (0x462d00) and GetStringLength (0x462b90) outright and
// re-implements them (see docs/unimplemented-and-open.md). Its replacement
// keeps two of everything and picks between them on GlobTomb4.TestFontNew,
// which is set when a level's FONT_GRAPHICS slot carries a checksum-valid
// "Font Settings" block. This is the port's side of that switch.
//
// WHERE THE BLOCK LIVES. Take the FONT_GRAPHICS sprite sequence's FIRST
// sprite; the block is the 42x42 texel cell at that sprite's (x1, y1) in its
// own tpage, read row-major, three bytes per texel in the order R, G, B, for
// NG_FONT_BLOCK_LEN bytes. That cell is why the glyphs start at cell (42, 0):
// cell (0,0) is the block.
//
// LAYOUT (derived and then verified by cutting the glyphs out with it - the
// table yields "! \" # $ % & ' ( ) * + , - . / 0 1 ..." in exact ASCII order):
//
//   [0]      checksum: sum(block[1..]) & 0xff
//   [1..14]  header: u32 sprite count, u32 glyph count, u16 cell size,
//            u16 version, u16 reserved
//   [15 + 12*c]  a 12-byte record per character code c, 0..255
//
// TRNG reads the header differently (log 979/980): bytes 3-4 are the settings
// word (see NG_FONT_DEFAULT_REFERENCE_*), 7-8 a flags word, 10-13 the CHARDEF
// count (256); bytes 1-2 and 5-6 are not read. The fields above are only logged.
//
// Records for characters with no artwork carry only a flags byte. Note that
// the record is indexed by the RAW character code - that is why only the stock
// path in TRNG subtracts 0x21 before indexing its table.
#define NG_FONT_CHAR_COUNT 256
#define NG_FONT_BLOCK_LEN 0xc0e
#define NG_FONT_HEADER_LEN 15
#define NG_FONT_RECORD_LEN 12

// The reference resolution this font is authored against. TRNG swaps all three
// of tomb4's font constants when the new font is active: 1/512 -> 1/1024,
// 512.0 -> 1024.0 and 240.0 -> 540.0 (0x4a727c/90/8c in tomb4.exe vs
// 0x1016a2e0/e8/ec in Tomb_NextGeneration.dll).
//
// And that swap IS the size law (log 587). The classic path pre-scales every
// CHARDEF by phd_winxmax/512 and phd_winymax/240 in InitFont; the new font
// gets the same treatment with these two constants, so a glyph of h texels
// stands h * H/540 pixels tall - 2x at 1080 lines. Until 2026-09-12 this port
// drew NG glyphs at raw texel size at every window size, calibrated on a
// "match" (log 418) that turned out to be our own draw agreeing with the
// file's metrics; every ORIGINAL-engine reference ever measured - Monastery's
// ammo counter (2.12x, log 560) and Coyote Creek 2's title menu (1.95x in
// height, ~2.0x in width at 1920x1080) - says 2x. The space width is NOT
// scaled with the glyphs: it keeps tomb4's own (W/640)*8, which is why the
// old draw showed word gaps three times too wide at large windows.
//
// 1024x540 is TRNG's DEFAULT reference. The font picks its own (log 980): the
// builder (1.3.0.7 0x100b166d..0x100b17f4; 1.2.2.6 0x10084835, 1.2.2.7
// 0x1009ff7b - the same code, jump tables checked in all four builds) reads a
// SETTINGS WORD at block bytes 3-4 (TRNG's 0x1025b488 = block + 3; this
// layout's "sprite count" holds it in its high half). Its low nibble picks a
// row, which also sets the pair (Lw, Lh) that TRNG's size bits LITTLE (0x10)
// and ATOMIC (0x80) draw with (0x100cd224 / 0x100cd337; docs/text-rendering.md
// "What the DLL does with the size byte"):
//
//     0: 1024 x 540   (0.8, 0.5)        2: 1024 x 400   (0.8, 0.3)
//     1: 1024 x 750   (0.8, 0.7)        3:  750 x 750   (0.5, 0.7)
//
// and its high nibble, compared WHOLE: 0x10 multiplies the reference and both
// factors by 1.5 (smaller letters); 0x20 divides the reference by 1.3 (larger
// letters) and multiplies both factors by 0.7; any other value does nothing.
// TRNG then sets 1/refW, 1/refH, refW and refH (0x1016a2e0..ec), rescales every
// CHARDEF's width by phd_winxmax/refW and its height and y offset by
// phd_winymax/refH, and insets the glyph's texture rectangle by 1/refW on both
// axes (PrintString 0x100d7962..0x100d7a5b). Nothing else reads them.
//
// A nibble of 4..15 keeps the 1024x540 reference, but TRNG leaves (Lw, Lh) as
// the PREVIOUS font set-up left them - zero at the first, which draws LITTLE
// and ATOMIC text at no size. That is repaired here: such a font gets row 0's
// pair. Every one of the 26 installed fonts has the word 0.
#define NG_FONT_DEFAULT_REFERENCE_WIDTH 1024.0F
#define NG_FONT_DEFAULT_REFERENCE_HEIGHT 540.0F
float NGFontReferenceWidth();
float NGFontReferenceHeight();
// (Lw, Lh) above: (1.0, 0.5) for a level without an NG font (0x100b13a2).
float NGFontLittleWidth();
float NGFontLittleHeight();
float NGFontScaleWidth();
float NGFontScaleHeight();
// 1/refW: TRNG insets the texture rectangle by it on BOTH axes (see above).
float NGFontTexelInset();

struct NG_FONT_GLYPH {
	uint8_t flags;      // 0/1/2 on drawable glyphs; 4/8/16/32 on blank characters.
	                    // TRNG reads it as the HIGH byte of a word whose low byte is
	                    // the byte before the record (0x100b143c): 1 = 0x100 (see
	                    // NG_FONT_TOP_SHADE), 2 = 0x200 "draw the character in that low
	                    // byte instead" (curly quotes -> straight), 4 = 0x400 "a space"
	                    // - see NGFontCharacter
	uint8_t alias;      // that low byte: the character an alias record stands for
	uint8_t sprite;     // index within the FONT_GRAPHICS sprite sequence
	uint8_t cell_x;     // cell origin within that sprite (0, 42 or 84)
	uint8_t cell_y;
	uint8_t ink_x;      // the glyph's own origin within the cell
	uint8_t ink_y;
	int16_t y_offset;   // signed, as CHARDEF::y_offset
	uint8_t w;          // glyph size in TEXELS, and in screen units at the
	uint8_t h;          // font's reference size (NGFontReferenceWidth / Height)
	bool drawable;
};

extern bool ng_font_loaded;
extern NG_FONT_GLYPH ng_font_glyphs[NG_FONT_CHAR_COUNT];

// HOW THE ORIGINAL COLOURS THESE GLYPHS (log 978). TRNG draws them with its own
// DrawChar (numeric patch 0xC1, Tomb_NextGeneration.dll 1.3.0.7 0x100d77cc), which
// shades a glyph exactly as tomb4's does: the top two corners take the colour's
// shade `top_shade` and the bottom two its shade `bottom_shade` (0x100d7905 /
// 0x100d7916, FontShades at 0x4bf5d8). Its table builder gives every glyph of the
// new font top shade 1 and bottom shade 11 (0x100b165a), so a coloured text runs
// from near the colour's main tone at the top to well into its border tone at the
// bottom - Ashes Beyond Time's gold ring title, yellow above and orange below.
// Only a glyph whose record flag 1 is set (TRNG's 0x100) in a font whose flags
// word has bit 0 set gets 1 and 1, i.e. flat (0x100b164a); no installed font has
// that bit. The quad TRNG draws is the ink box plus 3 texels each way right and
// down (0x100b1604; flag 1: plus 1 and 2), so the ink's last row is at h/(h+3) of
// the ramp, not at its end.
#define NG_FONT_TOP_SHADE 1
#define NG_FONT_BOTTOM_SHADE 11
#define NG_FONT_QUAD_EXTRA_TEXELS 3
// Bit 0 of the font's flags word (block bytes 7-8, TRNG's 0x1025b48c).
extern bool ng_font_flag1_glyphs_flat;

// WHERE A GLYPH STANDS AND HOW MUCH ROOM IT TAKES: TRNG's own arithmetic (log 1017),
// its font set-up (NuovoInitFont in Paolone's source; 1.3.0.7 0x100b136e, the same in
// 1.2.2.6 and 1.2.2.7), which turns each record into a CHARDEF:
//
//     width  = ink width  + 3 texels   (a flag-1 glyph: + 1)
//     height = ink height + 3 texels   (a flag-1 glyph: + 2)
//     y      = ink_y - y_offset - 32 texels, from the text's y down to the ink's top
//
// each times phd_winxmax / refW resp. phd_winymax / refH, TRUNCATED to pixels. The
// pen moves by the width; a SPACE is tomb4's (W / 640) * 8 and nothing more. So row
// 32 of every 42-row cell stands on the text's y, wherever the artwork's letters end
// (28 in Coyote Creek 2, 34 in the Beyond the Basics kit, 41 in Movement At The
// Monastery), and the record's y offset RAISES a glyph (the original negates it).
// Checked on a frame of the original (Peak Pyramid's opening, 2026-12-10): place,
// width and line distance within 0.2 % of the screen. Until then the port stood the
// capitals' last row on the y, added the y offset, and advanced by the ink plus 2
// texels, spaces included - measured off frames (logs 587, 589), and close.
#define NG_FONT_BASELINE_ROW 32
int32_t NGFontGlyphAdvance(const NG_FONT_GLYPH *glyph, float glyph_scale_width);
// The measured extent, which is 3 texels taller than the ink (bottom side).
void NGFontGlyphExtent(const NG_FONT_GLYPH *glyph, float glyph_scale_height, int32_t *top, int32_t *bottom);

// Drop any font from a previous level. Call on every level load, before
// NGFontLoadFromTextures - a stale table would silently outlive its textures.
void NGFontReset();

// Parse the block out of the level's 32-bit texture pages. `pages` is the
// whole decompressed chunk (room pages then object pages, 0x40000 bytes each)
// and must still be resident - see the note in specific/file.cpp about why the
// engine holds onto it until after LoadSprites. Safe to call when the level has
// no FONT_GRAPHICS slot: it simply leaves ng_font_loaded false.
void NGFontLoadFromTextures(const uint8_t *pages, int32_t page_count);

// The glyph for a character, or NULL when the new font is inactive or the
// character has no artwork. Callers fall back to the classic CHARDEF path.
const NG_FONT_GLYPH *NGFontGlyph(int32_t character);

// WHAT THE FONT DRAWS FOR A CHARACTER (log 979). Every installed font marks 27
// characters as ALIASES - the record's flag 2 with the character it stands for in
// its low byte: 0x92 and 0xb4 -> ', 0x93 / 0x94 -> ", 0x96 / 0x97 / 0xaf -> -,
// 0x82 -> , and so on - and 9 as SPACES (flag 4: 0x20, 0xa0, 0xad ...). TRNG's
// table builder (1.3.0.7 0x100b146d / 0x100b14a9, 1.2.2.6 0x10084636, 1.2.2.7
// 0x1009fd84) puts the
// target in its character map and builds NO glyph for the alias; PrintString
// (0x100d7432) then takes the texture page from the target (0x100d7a75) but the
// size and position from the ALIAS's own entry (0x100d76bc: the raw character),
// which is all zeros - so the original draws an alias as nothing, and a space
// record as a gap of the letter spacing only. That is an error, not the design
// (the font says "draw ' for 0x92"; TRNG fetches the target's page for it), and
// it is repaired here: the port draws the target's glyph and a space record as a
// space. Same code in 1.2.2.6, 1.2.2.7 and both 1.3.0.7 builds.
//
// Returns the character to draw in place of `character`: itself, the alias's
// target, or ' ' for a space record - or NG_FONT_DRAW_NOTHING for an alias whose
// target has no glyph and which has no artwork of its own (no installed font has
// one): TRNG's result, nothing drawn and the letter spacing as the advance.
// An alias whose target has no glyph but which carries its own artwork is drawn
// as itself - Louvre Galleries' '!' is flagged as an alias of character 0 and is
// an ordinary '!' in its cell; TRNG draws it as nothing. Flag 1 wins over both,
// as in TRNG's builder (it builds such a glyph as itself).
// Without a loaded FONT_GRAPHICS font the character comes back unchanged.
#define NG_FONT_FLAG_ALIAS 2
#define NG_FONT_FLAG_SPACE 4
#define NG_FONT_DRAW_NOTHING (-1)
int32_t NGFontCharacter(int32_t character);

// Texture page (Textures[] index) holding a glyph's artwork, and the glyph's
// top-left texel within it.
bool NGFontGlyphTexture(const NG_FONT_GLYPH *glyph, int32_t *out_tpage, int32_t *out_x, int32_t *out_y);

// THE COLOUR OF THE LEVEL'S LETTERING (log 976). The original prints text in a
// CL_ colour by shading the glyph texels, and CL_WHITE / CL_BLINKING_WHITE shade
// them neutrally (slots 1 and 2: 128,128,128), so a "white" text shows the
// letters' OWN colour: white on the stock page and on every installed
// FONT_GRAPHICS font, gold on Another Bloody Christmas' page. The smooth
// (TrueType) face has white glyphs and needs that colour as a number - it is
// measured here from the letters and digits of the font the original draws
// with: the FONT_GRAPHICS font when the level has one, else the level's font
// page read through its character table. The value is the mean of the brighter
// half of their opaque texels (the body of a letter, not its shaded rim).
//
// The font page, from file.cpp as soon as it is read; `table` is the level's
// CHARDEF table (CHAR_TABLE_COUNT entries).
void NGTextMeasureFontPageGlyphColour(const uint8_t *bgra_page, const CHARDEF *table);
// The colour of the letters the level's text is drawn with, as 0x00RRGGBB, and
// which font it was measured on. false when nothing could be measured.
bool NGTextGlyphColour(uint32_t *out_rgb, const char **out_source);
// One log line per level load: which font, which colour.
void NGTextLogGlyphColour();

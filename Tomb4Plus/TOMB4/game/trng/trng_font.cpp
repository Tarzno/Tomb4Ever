#include "../../tomb4/pch.h"
#include "trng_font.h"
#include "trng.h"
#include "../objects.h"
#include "../../specific/file.h"
#include "../../specific/3dmath.h"
#include "../../specific/function_stubs.h"
#include "../text.h"

bool ng_font_loaded = false;
NG_FONT_GLYPH ng_font_glyphs[NG_FONT_CHAR_COUNT] = {};
bool ng_font_flag1_glyphs_flat = false;
// The font's settings word and what TRNG's builder makes of it (header, log 980).
static float ng_font_reference_width = NG_FONT_DEFAULT_REFERENCE_WIDTH;
static float ng_font_reference_height = NG_FONT_DEFAULT_REFERENCE_HEIGHT;
static float ng_font_little_width = 1.0F;
static float ng_font_little_height = 0.5F;

// TRNG's builder, 0x100b166d..0x100b17c4 (1.3.0.7), its results kept as floats
// as the DLL keeps them; the constants are its own (1.5 at 0x1014a0e4, 1.3 at
// 0x1014a0c4, 0.7 at 0x1014a0e0 - the same values in 1.2.2.6 and 1.2.2.7).
static void NGFontApplySettings(uint16_t settings) {
	float ref_w = 1024.0F, ref_h = 540.0F;
	float little_w = 0.8F, little_h = 0.5F;
	switch (settings & 0x0F) {
	case 0: ref_w = 1024.0F; ref_h = 540.0F; little_w = 0.8F; little_h = 0.5F; break;
	case 1: ref_w = 1024.0F; ref_h = 750.0F; little_w = 0.8F; little_h = 0.7F; break;
	case 2: ref_w = 1024.0F; ref_h = 400.0F; little_w = 0.8F; little_h = 0.3F; break;
	case 3: ref_w = 750.0F;  ref_h = 750.0F; little_w = 0.5F; little_h = 0.7F; break;
	default:
		// TRNG keeps the reference at 1024x540 and leaves (Lw, Lh) as the last
		// set-up left them - repaired to row 0's pair (see the header).
		NGLog(NG_LOG_TYPE_ERROR, "FONT_GRAPHICS settings word 0x%04x names size row %u, which TRNG does not have - 1024x540",
		      (uint32_t)settings, (uint32_t)(settings & 0x0F));
		break;
	}
	switch (settings & 0xF0) {
	case 0x10:
		ref_w *= 1.5F; ref_h *= 1.5F;
		little_w *= 1.5F; little_h *= 1.5F;
		break;
	case 0x20:
		ref_w /= 1.3F; ref_h /= 1.3F;
		little_w *= 0.7F; little_h *= 0.7F;
		break;
	default:
		break;
	}
	ng_font_reference_width = ref_w;
	ng_font_reference_height = ref_h;
	ng_font_little_width = little_w;
	ng_font_little_height = little_h;
}

float NGFontReferenceWidth() { return ng_font_loaded ? ng_font_reference_width : NG_FONT_DEFAULT_REFERENCE_WIDTH; }
float NGFontReferenceHeight() { return ng_font_loaded ? ng_font_reference_height : NG_FONT_DEFAULT_REFERENCE_HEIGHT; }
float NGFontLittleWidth() { return ng_font_loaded ? ng_font_little_width : 1.0F; }
float NGFontLittleHeight() { return ng_font_loaded ? ng_font_little_height : 0.5F; }
float NGFontTexelInset() { return 1.0F / NGFontReferenceWidth(); }

namespace {

const int32_t TEXTURE_PAGE_BYTES = 0x40000;   // 256 * 256 * 4
const int32_t TEXTURE_PAGE_STRIDE = 256 * 4;

// Pull the block out of a texture page exactly the way TRNG's reader does
// (Tomb_NextGeneration.dll, the loop at 0x100ccfd4-0x100cd079): a
// cell_size x cell_size window of texels at (x, y), row-major, taking three
// bytes per texel as R, G, B - i.e. src[+2], src[+1], src[+0] of BGRA - and
// stopping at NG_FONT_BLOCK_LEN bytes.
//
// The byte order matters and is easy to get backwards: reading BGR, or reading
// whole 256-texel rows instead of the narrow window, both produce a block whose
// checksum fails, which is indistinguishable from "this level has no font".
bool ExtractBlock(const uint8_t *page, int32_t x, int32_t y, int32_t cell_size, uint8_t *out) {
	if (x < 0 || y < 0 || x + cell_size > 256 || y + cell_size > 256) {
		return false;
	}

	int32_t written = 0;

	for (int32_t row = 0; row < cell_size && written < NG_FONT_BLOCK_LEN; row++) {
		for (int32_t col = 0; col < cell_size && written < NG_FONT_BLOCK_LEN; col++) {
			const uint8_t *texel = page + (y + row) * TEXTURE_PAGE_STRIDE + (x + col) * 4;
			out[written++] = texel[2];
			if (written < NG_FONT_BLOCK_LEN) out[written++] = texel[1];
			if (written < NG_FONT_BLOCK_LEN) out[written++] = texel[0];
		}
	}

	return written == NG_FONT_BLOCK_LEN;
}

// How many sprites the FONT_GRAPHICS sequence has. See the note at the call
// site: OBJECT_INFO::nmeshes carries the file's NEGATIVE sprite count for a
// sprite-sequence slot.
int32_t NGFontSpriteCount() {
	const int32_t n = objects[FONT_GRAPHICS].nmeshes;
	return n < 0 ? -n : n;
}

uint8_t BlockChecksum(const uint8_t *block) {
	uint32_t sum = 0;

	for (int32_t i = 1; i < NG_FONT_BLOCK_LEN; i++) {
		sum += block[i];
	}

	return uint8_t(sum & 0xff);
}

// The letters' colour (trng_font.h, log 976). One per font: the page is
// measured at every level load before the FONT_GRAPHICS font is looked for,
// and the font's value is dropped with the font in NGFontReset.
bool page_glyph_colour_valid = false;
uint32_t page_glyph_colour = 0;
bool ng_font_glyph_colour_valid = false;
uint32_t ng_font_glyph_colour = 0;

// What is measured: the letters and digits - the bulk of any printed text, and
// free of the button pictures and arrows a font page also carries.
const char GLYPH_COLOUR_CHARACTERS[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";

// A glyph's artwork: a rectangle of a 256x256 BGRA page.
struct GlyphArea {
	const uint8_t *page;
	int32_t x, y, w, h;
};

// Mean colour of the brighter half of the opaque texels in `areas`: two passes,
// the first for the mean brightness, the second averages the texels at or
// above it. The brighter half is the letter's body; the darker half is the
// shaded rim and the anti-aliased edge every font bakes in.
bool MeasureGlyphColour(const GlyphArea *areas, int32_t count, uint32_t *out_rgb) {
	uint64_t sum = 0, n = 0;

	for (int pass = 0; pass < 2; pass++) {
		uint64_t r = 0, g = 0, b = 0, m = 0;

		for (int32_t i = 0; i < count; i++) {
			const GlyphArea &a = areas[i];
			for (int32_t row = 0; row < a.h; row++) {
				const int32_t y = a.y + row;
				if (y < 0 || y >= 256) continue;
				for (int32_t col = 0; col < a.w; col++) {
					const int32_t x = a.x + col;
					if (x < 0 || x >= 256) continue;
					const uint8_t *t = a.page + y * TEXTURE_PAGE_STRIDE + x * 4;   // B, G, R, A
					if (t[3] <= 128) continue;
					const uint32_t lum = uint32_t(t[0]) + t[1] + t[2];
					if (pass == 0) {
						sum += lum;
						n++;
					} else if (uint64_t(lum) * n >= sum) {
						r += t[2];
						g += t[1];
						b += t[0];
						m++;
					}
				}
			}
		}

		if (pass == 0 && n == 0) {
			return false;
		}
		if (pass == 1) {
			if (m == 0) {
				return false;
			}
			*out_rgb = uint32_t(r / m) << 16 | uint32_t(g / m) << 8 | uint32_t(b / m);
		}
	}
	return true;
}

// The FONT_GRAPHICS font's letters, read from the retained texture chunk the
// way NGFontGlyphTexture addresses them (the RAW page is `tpage - 1`).
void MeasureNGFontGlyphColour(const uint8_t *pages, int32_t page_count) {
	GlyphArea areas[sizeof(GLYPH_COLOUR_CHARACTERS)];
	int32_t count = 0;

	for (const char *c = GLYPH_COLOUR_CHARACTERS; *c; c++) {
		const NG_FONT_GLYPH *glyph = NGFontGlyph((uint8_t)*c);
		if (!glyph) continue;
		const SPRITESTRUCT *sprite = &spriteinfo[objects[FONT_GRAPHICS].mesh_index + glyph->sprite];
		const int32_t page = int32_t(sprite->tpage) - 1;
		if (page < 0 || page >= page_count) continue;
		GlyphArea &a = areas[count++];
		a.page = pages + (size_t)page * TEXTURE_PAGE_BYTES;
		a.x = int32_t(sprite->x1 * 256.0F + 0.5F) - 1 + glyph->cell_x + glyph->ink_x;
		a.y = int32_t(sprite->y1 * 256.0F + 0.5F) - 1 + glyph->cell_y + glyph->ink_y;
		a.w = glyph->w;
		a.h = glyph->h;
	}
	ng_font_glyph_colour_valid = MeasureGlyphColour(areas, count, &ng_font_glyph_colour);
}

} // namespace

void NGTextMeasureFontPageGlyphColour(const uint8_t *bgra_page, const CHARDEF *table) {
	GlyphArea areas[sizeof(GLYPH_COLOUR_CHARACTERS)];
	int32_t count = 0;

	page_glyph_colour_valid = false;
	if (!bgra_page || !table) {
		return;
	}
	for (const char *c = GLYPH_COLOUR_CHARACTERS; *c; c++) {
		const int32_t index = *c - '!';   // text.cpp's CharDefIndex for a printable character
		if (index < 0 || index >= CHAR_TABLE_COUNT) continue;
		const CHARDEF &d = table[index];
		GlyphArea &a = areas[count++];
		a.page = bgra_page;
		a.x = int32_t(d.u * 256.0F);
		a.y = int32_t(d.v * 256.0F);
		a.w = d.w;
		a.h = d.h;
	}
	page_glyph_colour_valid = MeasureGlyphColour(areas, count, &page_glyph_colour);
}

bool NGTextGlyphColour(uint32_t *out_rgb, const char **out_source) {
	// The original draws with the FONT_GRAPHICS font whenever the level has one
	// (TRNG's PrintString picks it on TestFontNew), else with the font page.
	if (ng_font_loaded && ng_font_glyph_colour_valid) {
		*out_rgb = ng_font_glyph_colour;
		*out_source = "the FONT_GRAPHICS font";
		return true;
	}
	if (!ng_font_loaded && page_glyph_colour_valid) {
		*out_rgb = page_glyph_colour;
		*out_source = "the font page";
		return true;
	}
	*out_source = "nothing measured";
	return false;
}

void NGTextLogGlyphColour() {
	uint32_t rgb = 0;
	const char *source = "";
	if (NGTextGlyphColour(&rgb, &source)) {
		Log(2, "Text letters: %s, colour (%u,%u,%u)", source,
		    (rgb >> 16) & 0xff, (rgb >> 8) & 0xff, rgb & 0xff);
	} else {
		Log(2, "Text letters: %s", source);
	}
}

void NGFontReset() {
	ng_font_loaded = false;
	ng_font_flag1_glyphs_flat = false;
	ng_font_glyph_colour_valid = false;
	memset(ng_font_glyphs, 0x00, sizeof(ng_font_glyphs));
	NGFontApplySettings(0);
}

void NGFontLoadFromTextures(const uint8_t *pages, int32_t page_count) {
	NGFontReset();

	const bool trace = T4P_GETENV("T4P_DEBUG_NG_FONT") != NULL;

	if (!pages || page_count <= 0) {
		if (trace) fprintf(stderr, "NG_FONT: no texture pages retained; cannot look for a font\n");
		return;
	}

	OBJECT_INFO *font_object = &objects[FONT_GRAPHICS];

	if (!font_object->loaded || !spriteinfo) {
		if (trace) fprintf(stderr, "NG_FONT: level has no FONT_GRAPHICS slot - classic font\n");
		return;
	}

	// The sprite's tpage and (x1, y1) are the engine's post-load form: LoadSprites
	// increments tpage and adds a half-texel to the normalised coordinates, so
	// undo both to recover the raw values the block address is expressed in.
	const SPRITESTRUCT *first = &spriteinfo[font_object->mesh_index];
	const int32_t page = int32_t(first->tpage) - 1;
	const int32_t x = int32_t(first->x1 * 256.0F + 0.5F) - 1;
	const int32_t y = int32_t(first->y1 * 256.0F + 0.5F) - 1;

	if (page < 0 || page >= page_count) {
		if (trace) fprintf(stderr, "NG_FONT: FONT_GRAPHICS sprite names page %d, only %d retained\n", page, page_count);
		return;
	}

	// The cell size is in the block's own header, but the header is inside the
	// cell we have to read first. Use the size TRNG hard-codes for the read
	// (0x2a) and then sanity-check it against the header below.
	uint8_t block[NG_FONT_BLOCK_LEN];

	if (!ExtractBlock(pages + (size_t)page * TEXTURE_PAGE_BYTES, x, y, 42, block)) {
		if (trace) fprintf(stderr, "NG_FONT: block window (%d,%d) on page %d is out of bounds\n", x, y, page);
		return;
	}

	const uint8_t checksum = BlockChecksum(block);

	if (checksum != block[0]) {
		// Not an error: this is exactly how a level that ships FONT_GRAPHICS
		// sprites without a settings block presents itself, and it is the gate
		// that keeps every classic level on the untouched path.
		if (trace) {
			fprintf(stderr, "NG_FONT: no valid block at page %d (%d,%d) - computed %#04x, stored %#04x\n",
			        page, x, y, checksum, block[0]);
		}
		return;
	}

	uint32_t sprite_count = 0, glyph_count = 0;
	uint16_t cell_size = 0, version = 0;
	memcpy(&sprite_count, block + 1, sizeof(uint32_t));
	memcpy(&glyph_count, block + 5, sizeof(uint32_t));
	memcpy(&cell_size, block + 9, sizeof(uint16_t));
	memcpy(&version, block + 11, sizeof(uint16_t));
	// TRNG's own reading of these bytes differs (it takes the block as copied to
	// 0x1025b485): bytes 7-8 are a flags word whose bit 0 makes a flag-1 glyph flat
	// (trng_font.h, NG_FONT_TOP_SHADE). Zero in every installed font.
	ng_font_flag1_glyphs_flat = (block[7] & 1) != 0;
	// Bytes 3-4: the settings word - the font's reference size (header, log 980).
	// T4P_DEBUG_NG_FONT_SETTINGS=<hex> stands in for it, to test the rows and
	// scale bits no installed font uses.
	uint16_t settings = (uint16_t)(block[3] | (block[4] << 8));
	if (const char *forced = T4P_GETENV("T4P_DEBUG_NG_FONT_SETTINGS")) {
		settings = (uint16_t)strtoul(forced, NULL, 16);
	}

	if (cell_size != 42) {
		// Every block seen so far uses 42, which is also the size TRNG reads
		// with. A different value would mean the window above was the wrong
		// shape and everything past here is misaligned, so refuse rather than
		// render garbage.
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "FONT_GRAPHICS settings block has cell size %u, expected 42", cell_size);
		return;
	}

	int32_t drawable = 0;

	for (int32_t c = 0; c < NG_FONT_CHAR_COUNT; c++) {
		const int32_t offset = NG_FONT_HEADER_LEN + NG_FONT_RECORD_LEN * c;

		// The last record is one byte short of a full record - the block length
		// is 0xc0e where 256 whole records would need 0xc0f. Take what is there.
		if (offset + NG_FONT_RECORD_LEN - 1 > NG_FONT_BLOCK_LEN) {
			break;
		}

		NG_FONT_GLYPH *glyph = &ng_font_glyphs[c];
		// TRNG's record starts one byte earlier than this layout's (0x100b1426:
		// 0x1025b493 + 12 * c, the block being at 0x1025b485), so the byte before
		// is its flags word's low byte - an alias record's target (log 979).
		glyph->alias = block[offset - 1];
		glyph->flags = block[offset + 0];
		glyph->sprite = block[offset + 1];
		glyph->cell_x = block[offset + 3];
		glyph->cell_y = block[offset + 4];
		glyph->ink_x = block[offset + 5];
		glyph->ink_y = block[offset + 6];
		memcpy(&glyph->y_offset, block + offset + 7, sizeof(int16_t));
		glyph->w = block[offset + 9];
		glyph->h = block[offset + 10];

		// nmeshes on a SPRITE SEQUENCE slot is the file's negative sprite count
		// (LoadSprites stores it verbatim), so it is -21 here, not 21. Comparing
		// against it unconverted rejects every glyph and looks exactly like a
		// level with no font.
		glyph->drawable = glyph->w > 0 && glyph->h > 0 && glyph->sprite < NGFontSpriteCount();
		if (glyph->drawable) {
			drawable++;
		}
	}

	if (drawable == 0) {
		NGLog(NG_LOG_TYPE_ERROR, "FONT_GRAPHICS settings block parsed but contains no drawable glyphs");
		return;
	}

	NGFontApplySettings(settings);
	ng_font_loaded = true;
	MeasureNGFontGlyphColour(pages, page_count);

	NGLog(NG_LOG_TYPE_PRINT, "FONT_GRAPHICS font:%u sprites, %u glyphs, cell %u, version %u (%d drawable)",
	      sprite_count, glyph_count, cell_size, version, drawable);
	NGLog(NG_LOG_TYPE_PRINT, "FONT_GRAPHICS font: settings 0x%04x - reference %.1f x %.1f, small-text pair (%.3f, %.3f)",
	      (uint32_t)settings, ng_font_reference_width, ng_font_reference_height, ng_font_little_width, ng_font_little_height);

	if (trace) {
		fprintf(stderr, "NG_FONT: block at page %d (%d,%d); header sprites=%u glyphs=%u cell=%u version=%u; %d drawable\n",
		        page, x, y, sprite_count, glyph_count, cell_size, version, drawable);
		// T4P_DEBUG_NG_FONT=2 lists every glyph, 1 the first nine.
		const int32_t last = atoi(T4P_GETENV("T4P_DEBUG_NG_FONT")) >= 2 ? NG_FONT_CHAR_COUNT - 1 : '!' + 8;
		for (int32_t c = '!'; c <= last; c++) {
			const NG_FONT_GLYPH *g = &ng_font_glyphs[c];
			fprintf(stderr, "NG_FONT:   '%c' sprite=%u cell=(%u,%u) ink=(%u,%u) %ux%u y_off=%d flags=%#x\n",
			        c, g->sprite, g->cell_x, g->cell_y, g->ink_x, g->ink_y, g->w, g->h, g->y_offset, g->flags);
		}
		fflush(stderr);
	}
}

// See the header: the classic path's InitFont ratio with TRNG's constants.
// `T4P_DEBUG_NG_FONT_RAW=1` restores the pre-log-587 raw-texel draw for an A/B.
float NGFontScaleWidth() {
	if (T4P_GETENV("T4P_DEBUG_NG_FONT_RAW")) {
		return 1.0F;
	}
	return float(phd_winxmax) / NGFontReferenceWidth();
}

float NGFontScaleHeight() {
	if (T4P_GETENV("T4P_DEBUG_NG_FONT_RAW")) {
		return 1.0F;
	}
	return float(phd_winymax) / NGFontReferenceHeight();
}

// See the header: TRNG truncates to pixels at the window's size first, then puts the
// result through the text's size (0x100cd224 / 0x100cd337, glyph_scale_* here), which
// truncates again.
int32_t NGFontGlyphAdvance(const NG_FONT_GLYPH *glyph, float glyph_scale_width) {
	const int32_t texels = glyph->w + ((glyph->flags & 1) ? 1 : NG_FONT_QUAD_EXTRA_TEXELS);
	const int32_t pixels = int32_t(float(texels) * NGFontScaleWidth());
	return int32_t(float(pixels) * glyph_scale_width);
}

void NGFontGlyphExtent(const NG_FONT_GLYPH *glyph, float glyph_scale_height, int32_t *top, int32_t *bottom) {
	const int32_t row = glyph->ink_y - glyph->y_offset - NG_FONT_BASELINE_ROW;
	const int32_t rows = glyph->h + ((glyph->flags & 1) ? 2 : NG_FONT_QUAD_EXTRA_TEXELS);
	*top = int32_t(float(int32_t(float(row) * NGFontScaleHeight())) * glyph_scale_height);
	*bottom = *top + int32_t(float(int32_t(float(rows) * NGFontScaleHeight())) * glyph_scale_height);
}

const NG_FONT_GLYPH *NGFontGlyph(int32_t character) {
	if (!ng_font_loaded || character < 0 || character >= NG_FONT_CHAR_COUNT) {
		return NULL;
	}

	const NG_FONT_GLYPH *glyph = &ng_font_glyphs[character];
	return glyph->drawable ? glyph : NULL;
}

// See the header: TRNG's alias and space records, with its error repaired.
int32_t NGFontCharacter(int32_t character) {
	if (!ng_font_loaded || character < 0 || character >= NG_FONT_CHAR_COUNT) {
		return character;
	}

	const NG_FONT_GLYPH *glyph = &ng_font_glyphs[character];

	if (glyph->flags & 1) {
		return character;
	}

	if (glyph->flags & NG_FONT_FLAG_SPACE) {
		return ' ';
	}

	if (glyph->flags & NG_FONT_FLAG_ALIAS) {
		const int32_t target = glyph->alias;
		if (target == ' ') {
			return ' ';
		}
		if (target != character && NGFontGlyph(target)) {
			return target;
		}
		return glyph->drawable ? character : NG_FONT_DRAW_NOTHING;
	}

	return character;
}

bool NGFontGlyphTexture(const NG_FONT_GLYPH *glyph, int32_t *out_tpage, int32_t *out_x, int32_t *out_y) {
	if (!glyph || !spriteinfo || !objects[FONT_GRAPHICS].loaded) {
		return false;
	}

	const SPRITESTRUCT *sprite = &spriteinfo[objects[FONT_GRAPHICS].mesh_index + glyph->sprite];

	// Two different page numberings meet here, and mixing them draws the right
	// glyph shapes out of the wrong page. The RAW file page number is
	// `tpage - 1` (LoadSprites increments it), and that is what indexes the
	// decompressed texture chunk in NGFontLoadFromTextures. But Textures[] is
	// built starting at index 1, so the page's Textures[] slot - which is what
	// TEXTURESTRUCT::tpage wants - is `tpage` itself.
	*out_tpage = int32_t(sprite->tpage);
	*out_x = int32_t(sprite->x1 * 256.0F + 0.5F) - 1 + glyph->cell_x + glyph->ink_x;
	*out_y = int32_t(sprite->y1 * 256.0F + 0.5F) - 1 + glyph->cell_y + glyph->ink_y;
	return true;
}

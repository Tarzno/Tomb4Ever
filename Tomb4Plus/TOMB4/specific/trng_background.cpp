#include "../tomb4/pch.h"
#include "trng_background.h"
#include "polyinsert.h"

#include <vector>
#include <string>

#include "texture.h"
#include "function_table.h"
#include "3dmath.h"
#include "file.h"
#include "function_stubs.h"
#include "platform.h"
#include "gamemain.h"
#include "dxshell.h"
#include "../game/gameflow.h"
#include "../game/control.h"
#include "../tomb4/tomb4.h"
#include "../game/trng/trng.h"
#include "../game/trng/trng_script_parser.h"
#include "../game/trng/trng_flep_patches.h"
#include "../game/trng/trng_binoculars.h"
#include "../game/newinv.h"
#include "audio.h"
#include "../specific/time.h"
// NGShowBlockingImage runs its own render/input loop (see the header): the
// frozen game scene, the input edge, and the frame present all come from here.
#include "../game/camera.h"
#include "../game/spotcam.h"
#include "../game/trng/trng_diary.h"
#include "../game/trng/trng_input_box.h"
#include "../game/tomb4fx.h"
#include "../game/draw.h"
#include "../game/delstuff.h"
#include "bgfx.h"
#include "input.h"
#include "LoadSave.h"   // MonoScreenOn
#include "output.h"
#include "specificfx.h"

// Minimal uncompressed-BMP loader (24bpp or 32bpp BI_RGB only, which is all
// TRNG's Image= command ever expects in a level's Pix folder). Fields are
// read individually rather than via a packed header struct to avoid
// alignment/endianness surprises across compilers.
static bool ReadBMPPixels(FILE* fp, int32_t* out_width, int32_t* out_height, std::vector<uint8_t>* out_bgra) {
	uint8_t file_header[14];
	if (fread(file_header, 1, sizeof(file_header), fp) != sizeof(file_header)) {
		return false;
	}

	if (file_header[0] != 'B' || file_header[1] != 'M') {
		return false;
	}

	uint32_t data_offset = (uint32_t)file_header[10] | ((uint32_t)file_header[11] << 8) |
	                        ((uint32_t)file_header[12] << 16) | ((uint32_t)file_header[13] << 24);

	// The header that follows names its own size. 40 and more is the
	// BITMAPINFOHEADER family; 12 is the older BITMAPCOREHEADER (OS/2 1.x):
	// 16-bit width and height, planes, bit count, never compressed, always
	// bottom-up. Shadow of Darkness's load.bmp (1920 x 1080, 24 bit) is one -
	// until log 806 it was read as a 40-byte header and refused as
	// "bitcount=512" (the game started without its boot picture).
	uint8_t info_header[40] = {};
	if (fread(info_header, 1, 4, fp) != 4) {
		return false;
	}
	uint32_t header_size = (uint32_t)info_header[0] | ((uint32_t)info_header[1] << 8) |
	                        ((uint32_t)info_header[2] << 16) | ((uint32_t)info_header[3] << 24);
	int32_t width = 0;
	int32_t height_raw = 0;
	uint16_t bit_count = 0;
	uint32_t compression = 0;
	if (header_size == 12) {
		if (fread(info_header + 4, 1, 8, fp) != 8) {
			return false;
		}
		width = (int32_t)((uint32_t)info_header[4] | ((uint32_t)info_header[5] << 8));
		height_raw = (int32_t)((uint32_t)info_header[6] | ((uint32_t)info_header[7] << 8));
		bit_count = (uint16_t)((uint32_t)info_header[10] | ((uint32_t)info_header[11] << 8));
	} else {
		if (header_size < 40 || fread(info_header + 4, 1, 36, fp) != 36) {
			NGLog(NG_LOG_TYPE_ERROR, "ReadBMPPixels: unsupported BMP (header size %u)", header_size);
			return false;
		}
		width = (int32_t)((uint32_t)info_header[4] | ((uint32_t)info_header[5] << 8) |
		                  ((uint32_t)info_header[6] << 16) | ((uint32_t)info_header[7] << 24));
		height_raw = (int32_t)((uint32_t)info_header[8] | ((uint32_t)info_header[9] << 8) |
		                       ((uint32_t)info_header[10] << 16) | ((uint32_t)info_header[11] << 24));
		bit_count = (uint16_t)((uint32_t)info_header[14] | ((uint32_t)info_header[15] << 8));
		compression = (uint32_t)info_header[16] | ((uint32_t)info_header[17] << 8) |
		              ((uint32_t)info_header[18] << 16) | ((uint32_t)info_header[19] << 24);
	}

	if (compression != 0 || (bit_count != 24 && bit_count != 32) || width <= 0 || height_raw == 0) {
		NGLog(NG_LOG_TYPE_ERROR, "ReadBMPPixels: unsupported BMP (bitcount=%u compression=%u)", bit_count, compression);
		return false;
	}

	bool top_down = height_raw < 0;
	int32_t height = top_down ? -height_raw : height_raw;
	int32_t bytes_per_pixel = bit_count / 8;
	int32_t row_stride = ((width * bytes_per_pixel + 3) / 4) * 4;

	fseek(fp, (long)data_offset, SEEK_SET);

	std::vector<uint8_t> row_buf((size_t)row_stride);
	out_bgra->resize((size_t)width * (size_t)height * 4);

	for (int32_t file_row = 0; file_row < height; file_row++) {
		if (fread(row_buf.data(), 1, (size_t)row_stride, fp) != (size_t)row_stride) {
			return false;
		}

		// BMPs are bottom-up on disk by default (top_down=false); flip so
		// dest row 0 is always the visual top, matching the (0,0)-at-top-left
		// UV mapping used when we draw this as a quad.
		int32_t dest_row = top_down ? file_row : (height - 1 - file_row);
		uint8_t* dst = out_bgra->data() + (size_t)dest_row * width * 4;

		// A 32-bit file's fourth byte is no transparency: GDI draws these pictures by
		// their colours alone, and takes magenta out of them all the same (log 1214;
		// it was copied, so a file with that byte at 0 - most programs' - was invisible).
		{
			for (int32_t x = 0; x < width; x++) {
				uint8_t b = row_buf[x * bytes_per_pixel + 0];
				uint8_t g = row_buf[x * bytes_per_pixel + 1];
				uint8_t r = row_buf[x * bytes_per_pixel + 2];
				dst[x * 4 + 0] = b;
				dst[x * 4 + 1] = g;
				dst[x * 4 + 2] = r;
				// Classic TR sprite chroma-key: magenta (0xFF00FF) marks
				// transparent pixels (this level's own Pix/ images use it,
				// e.g. the meditation rank-up card's lotus graphic - the
				// magenta background must not paint over gameplay).
				if (r == 0xFF && g == 0x00 && b == 0xFF) {
					// Keyed pixels are zeroed in RGB as well as alpha. The
					// alpha path only needs alpha=0, but leaving the colour as
					// magenta (a) bleeds pink fringes wherever the texture is
					// filtered or mipmapped, and (b) makes an ADDITIVE pass
					// over this page impossible - additive ignores alpha, so
					// the whole background would be added as bright magenta
					// (verified: it floods the frame). Black adds nothing.
					dst[x * 4 + 0] = 0x00;
					dst[x * 4 + 1] = 0x00;
					dst[x * 4 + 2] = 0x00;
					dst[x * 4 + 3] = 0x00;
				} else {
					dst[x * 4 + 3] = 0xFF;
				}
			}
		}
	}

	*out_width = width;
	*out_height = height;
	return true;
}

// Pix/image<N>.bmp, or the same file in the game's folder.
static FILE* OpenImageFile(uint16_t image_file, std::string* out_path) {
	*out_path = "Pix/image" + std::to_string(image_file) + ".bmp";
	FILE* fp = T4PFileOpen(out_path->c_str());

	if (!fp) {
		*out_path = "image" + std::to_string(image_file) + ".bmp";
		fp = T4PFileOpen(out_path->c_str());
	}

	if (!fp) {
		NGLog(NG_LOG_TYPE_ERROR, "LoadBMPAsTexturePage: could not find image%u.bmp (Pix/ or level root)", image_file);
	}
	return fp;
}

bool NGReadImageFilePixels(uint16_t image_file, int32_t* out_width, int32_t* out_height, std::vector<uint8_t>* out_bgra) {
	std::string path;
	FILE* fp = OpenImageFile(image_file, &path);
	if (!fp) {
		return false;
	}
	const bool ok = ReadBMPPixels(fp, out_width, out_height, out_bgra);
	fclose(fp);
	return ok;
}

// A reserved "image number" that LoadBMPAsTexturePage maps to the classic
// root-level load.bmp (the pre-menu boot screen) rather than a Pix/imageN.bmp.
// 0xFFFF is safe: no real Image= command uses it.
#define NG_BOOT_LOAD_BMP_SENTINEL 0xFFFF

// How many pages THIS PORT has inserted into the current texture pool, ahead of
// the trailing font+sky pair.
//
// The engine addresses the pool's tail by counting back from `nTextures`, and
// two of those references are NOT the font and the sky: `ShowTitle()` draws the
// title logo from `nTextures - 4` and `nTextures - 3` (specificfx.cpp). An
// insert here keeps font and sky last, so those two stay correct - but it pushes
// everything the logo pair is counted back FROM, so the logo silently starts
// drawing whatever we inserted.
//
// That is not hypothetical: it is exactly what opening a `SavegamePanel=` on the
// TITLE level did (2026-09-06). The panel inserts two pages - its background
// bitmap and the selected save's picture - and after closing it the title menu
// drew those two, side by side, where the logo belongs. The same shape is on
// record twice already: the boot screen's load.bmp (see NGFreeBootBmpTexturePage)
// and the TTF atlas before it became a sentinel page (see trng_ttf_font.cpp).
//
// So the count is published, and any `nTextures - N` reference to something that
// is NOT font or sky must subtract it.
namespace {
int32_t ng_inserted_pages = 0;
int32_t ng_inserted_generation = -1;

void NGNoteInsertedPage(int32_t delta) {
	if (ng_inserted_generation != g_texture_pool_generation) {
		ng_inserted_generation = g_texture_pool_generation;
		ng_inserted_pages = 0;
	}
	ng_inserted_pages += delta;
	if (ng_inserted_pages < 0) {
		ng_inserted_pages = 0;
	}
}
} // namespace

int32_t NGInsertedTexturePageCount() {
	// A pool that has been rebuilt since the last insert carries none of them.
	if (ng_inserted_generation != g_texture_pool_generation) {
		return 0;
	}
	return ng_inserted_pages;
}

// Loads Pix/image<N>.bmp (falling back to the level root, per the TRNG
// manual's documented search order) and registers it as a new entry in the
// shared Textures[] pool, exactly like every other texture page in this
// codebase (AddStruct growable-array pattern). Returns -1 on failure.
//
// The font (DrawCharScaled, text.cpp) and sky (specificfx.cpp, DoSlider in
// drawbars.cpp) pages are referenced not by a stored index but by their
// position *relative to the end* of Textures[] — nTextures-2 and
// nTextures-1 respectively — because LoadLevel always adds them last.
// Simply appending our texture (growing nTextures by one) shifts that
// arithmetic by one slot, silently pointing every glyph draw at the sky
// texture instead of the font atlas. To preserve the invariant, insert
// ours *before* the font/sky pair instead, shifting them one slot later.
// A named picture for the same full-screen page (NGLoadBmpFileTexturePage).
static std::string ng_bmp_path_override;

// `keep_magenta`: the picture as GDI's BitBlt / AlphaBlend show it, without a hole. `out_magenta`:
// the file has a magenta pixel at all.
static int32_t LoadBMPAsTexturePage(uint16_t image_file, bool keep_magenta = false, bool *out_magenta = nullptr) {
	std::string relative_path;
	FILE* fp = NULL;

	if (image_file == NG_BOOT_LOAD_BMP_SENTINEL && !ng_bmp_path_override.empty()) {
		relative_path = ng_bmp_path_override;
		fp = T4PFileExists(relative_path.c_str()) ? T4PFileOpen(relative_path.c_str()) : NULL;
		if (!fp) {
			return -1;
		}
	} else if (image_file == NG_BOOT_LOAD_BMP_SENTINEL) {
		// The classic tomb4 root-level loading bitmap (load.bmp), shown as the
		// pre-menu boot screen. Not a Pix/imageN.bmp - a fixed root filename.
		relative_path = "load.bmp";
		fp = T4PFileOpen(relative_path.c_str());
		if (!fp) {
			relative_path = "LOAD.BMP";
			fp = T4PFileOpen(relative_path.c_str());
		}
		if (!fp) {
			return -1; // no load.bmp shipped - caller falls back silently
		}
	} else {
		fp = OpenImageFile(image_file, &relative_path);
		if (!fp) {
			return -1;
		}
	}

	int32_t width = 0, height = 0;
	std::vector<uint8_t> bgra;
	bool ok = ReadBMPPixels(fp, &width, &height, &bgra);
	fclose(fp);

	if (!ok) {
		NGLog(NG_LOG_TYPE_ERROR, "LoadBMPAsTexturePage: failed to parse %s", relative_path.c_str());
		return -1;
	}

	// The reader gives alpha 0 to magenta and to nothing else.
	bool magenta = false;
	for (size_t i = 0; i + 3 < bgra.size(); i += 4) {
		if (bgra[i + 3])
			continue;
		magenta = true;
		if (!keep_magenta)
			break;
		bgra[i + 0] = bgra[i + 2] = bgra[i + 3] = 0xFF;
	}
	if (out_magenta)
		*out_magenta = magenta;

	const bgfx::Memory* mem = bgfx::copy(bgra.data(), (uint32_t)bgra.size());
	bgfx::TextureHandle tex_handle = bgfx::createTexture2D((uint16_t)width, (uint16_t)height, false, 1, bgfx::TextureFormat::BGRA8, BGFX_TEXTURE_NONE, mem);

	int32_t old_count = nTextures;
	Textures = (TEXTURE*)AddStruct(Textures, nTextures, sizeof(TEXTURE));
	nTextures++;

	int32_t tex_index = old_count >= 2 ? old_count - 2 : old_count;
	if (old_count >= 2) {
		Textures[old_count] = Textures[old_count - 1];     // sky moves to the new last slot
		Textures[old_count - 1] = Textures[old_count - 2]; // font moves to the new second-last slot
	}

	Textures[tex_index].tex = tex_handle;
	Textures[tex_index].width = (uint32_t)width;
	Textures[tex_index].height = (uint32_t)height;
	Textures[tex_index].bump = 0;

	// Only an insert that went BEFORE the font/sky pair shifts the tail; an
	// append into an empty pool (the boot screen) shifts nothing.
	if (old_count >= 2) {
		NGNoteInsertedPage(1);
	}

	if (T4P_GETENV("T4P_DEBUG_TEXTURE_POOL_TRACE")) {
		fprintf(stderr, "TEXTURE_POOL_TRACE: LoadBMPAsTexturePage GlobalCounter=%u image_file=%u old_nTextures=%d new_nTextures=%d tex_index=%d Textures_ptr=%p g_texture_pool_generation=%d\n",
		        (uint32_t)GlobalCounter, image_file, old_count, nTextures, tex_index, (void*)Textures, g_texture_pool_generation);
		fflush(stderr);
	}

	return tex_index;
}

// Public: load the classic root load.bmp as a texture page, or return -1 when
// the level ships none. Used only by the pre-menu boot screen (do_boot_screen),
// which runs before any level - and its worker-thread texture load - is active,
// so appending to Textures[] here is race-free and needs no registry fixup.
int32_t NGLoadBootBmpTexturePage() {
	return LoadBMPAsTexturePage(NG_BOOT_LOAD_BMP_SENTINEL);
}

int32_t NGLoadBmpFileTexturePage(const char* relative_path) {
	ng_bmp_path_override = relative_path ? relative_path : "";
	int32_t page = ng_bmp_path_override.empty() ? -1 : LoadBMPAsTexturePage(NG_BOOT_LOAD_BMP_SENTINEL);
	ng_bmp_path_override.clear();
	return page;
}

// Undo NGLoadBootBmpTexturePage: destroy the load.bmp page and restore Textures[]
// to exactly the state it had before the load (pass the `nTextures` captured
// immediately before NGLoadBootBmpTexturePage). WITHOUT this, the inserted page
// permanently shifts the pool - it left the title menu drawing load.bmp as a
// stray quad and pushed the logo image sideways. Mirrors LoadBMPAsTexturePage's
// own insert-before-font/sky logic in reverse.
void NGFreeBootBmpTexturePage(int32_t old_count) {
	if (old_count < 0 || nTextures != old_count + 1)
		return; // pool changed unexpectedly since the load - do not touch it

	int32_t tex_index = old_count >= 2 ? old_count - 2 : old_count;
	if (bgfx::isValid(Textures[tex_index].tex))
		bgfx::destroy(Textures[tex_index].tex);

	// Reverse the shift: font and sky (moved up one slot on insert) go back.
	if (old_count >= 2) {
		Textures[old_count - 2] = Textures[old_count - 1];
		Textures[old_count - 1] = Textures[old_count];
		NGNoteInsertedPage(-1);
	}

	nTextures = old_count;
}

// Shared texture-page registry for IMAGEn.bmp.
//
// LoadBMPAsTexturePage inserts the new page BEFORE the trailing font+sky pair
// and shifts those two up, so **every index it returned earlier moves up by
// one**. That was harmless while each consumer loaded exactly one image and
// cached it privately - but there are now three (the inventory backdrop, the
// popup image and the diary), and a level can use all of them: Mists of Avalon
// defines 17 Image= commands and 16 Diary= records. With private caches, the
// second load silently repoints the first consumer's index at the wrong
// texture.
//
// So every load goes through here instead, and the registry fixes up its own
// entries whenever a new page shifts them. Consumers hold an image FILE number,
// never a raw index.
namespace {

struct NGImagePageEntry {
	int32_t image_file = -1;   // + NG_IMAGE_KEEPS_MAGENTA
	int32_t level = -1;
	int32_t generation = -1;
	int32_t tpage = -1;
	bool magenta = false;      // the file has a magenta pixel
};

// Added to the file's number: the page without holes of a picture that has magenta in it.
const int32_t NG_IMAGE_KEEPS_MAGENTA = 0x10000;

const int32_t NG_IMAGE_PAGE_SLOTS = 16;
NGImagePageEntry ng_image_pages[NG_IMAGE_PAGE_SLOTS];
int32_t ng_image_page_next = 0;

} // namespace

// The savegame panel's picture (TRNG Customize=CUST_INNER_SCREENSHOT) as a REAL
// texture page, rather than a sentinel tpage like the TTF atlas or the mono
// screen use.
//
// A real page, rather than a sentinel, because it then behaves exactly like the
// panel's own background bitmap - the known-good path for a drawtype-3 quad -
// instead of relying on sentinel resolution in a code path no sentinel had used
// before (the TTF atlas is drawtype 1, the mono screen drawtype 4).
//
// Honest note on what was and was not established: a sentinel tpage was tried
// first and drew nothing, but that was while the picture was also being issued
// AFTER the panel's text, which is independently enough to make ANY quad
// vanish here (see trng_savegame_panel.cpp). So the sentinel is not proven
// broken - it is simply not the path that is known to work, and this one is.
//
// The page is created once per level and its pixels are then REPLACED in place
// when the player moves to another slot. Registering a new page per selection
// would append to Textures[] on every keypress and shift every index handed out
// earlier (see the fixup in NGGetImageTexturePage).
static NGPixelPage ng_saveshot_page;

static bool PixelPageIsThere(const NGPixelPage& page) {
	return page.page >= 0 && page.page < nTextures && page.generation == g_texture_pool_generation;
}

int32_t NGSetPixelPage(NGPixelPage* page, const std::vector<uint8_t>& bgra, int32_t width, int32_t height) {
	if (PixelPageIsThere(*page) && page->w == width && page->h == height) {
		bgfx::updateTexture2D(Textures[page->page].tex, 0, 0, 0, 0,
		                      (uint16_t)width, (uint16_t)height,
		                      bgfx::copy(bgra.data(), (uint32_t)bgra.size()));
		return page->page;
	}

	// Same insert-before-the-font/sky-pair rule as LoadBMPAsTexturePage; see its
	// comment for why appending would break every glyph draw.
	//
	// **Created WITHOUT initial pixels on purpose.** A bgfx texture created with
	// a non-NULL `_mem` is IMMUTABLE, and every later updateTexture2D on it is
	// dropped with nothing but a debug-build warning - which is exactly what
	// made every savegame slot show the same picture (the first one uploaded
	// after the page was created). Create it empty, then fill it through the
	// same update path the reuse case takes.
	bgfx::TextureHandle tex_handle = bgfx::createTexture2D(
	    (uint16_t)width, (uint16_t)height, false, 1, bgfx::TextureFormat::BGRA8, BGFX_TEXTURE_NONE, nullptr);
	bgfx::updateTexture2D(tex_handle, 0, 0, 0, 0, (uint16_t)width, (uint16_t)height,
	                      bgfx::copy(bgra.data(), (uint32_t)bgra.size()));

	int32_t old_count = nTextures;
	Textures = (TEXTURE*)AddStruct(Textures, nTextures, sizeof(TEXTURE));
	nTextures++;

	int32_t tex_index = old_count >= 2 ? old_count - 2 : old_count;
	if (old_count >= 2) {
		Textures[old_count] = Textures[old_count - 1];
		Textures[old_count - 1] = Textures[old_count - 2];
	}

	Textures[tex_index].tex = tex_handle;
	Textures[tex_index].width = (uint32_t)width;
	Textures[tex_index].height = (uint32_t)height;
	Textures[tex_index].bump = 0;

	// Everything registered at or above the new slot has moved up one - the same
	// fixup NGGetImageTexturePage does for its own cache.
	NGDiaryTexturePageInserted(tex_index);
	for (int32_t i = 0; i < NG_IMAGE_PAGE_SLOTS; i++) {
		if (ng_image_pages[i].tpage >= tex_index && ng_image_pages[i].generation == g_texture_pool_generation) {
			ng_image_pages[i].tpage++;
		}
	}
	if (old_count >= 2) {
		NGNoteInsertedPage(1);
	}

	page->page = tex_index;
	page->generation = g_texture_pool_generation;
	page->w = width;
	page->h = height;
	return tex_index;
}

int32_t NGSetSaveShotPixels(const uint8_t *rgb, int32_t width, int32_t height) {
	if (!rgb || width <= 0 || height <= 0) {
		return -1;
	}

	std::vector<uint8_t> bgra((size_t)width * height * 4);
	for (int32_t i = 0; i < width * height; i++) {
		bgra[i * 4 + 0] = rgb[i * 3 + 2];
		bgra[i * 4 + 1] = rgb[i * 3 + 1];
		bgra[i * 4 + 2] = rgb[i * 3 + 0];
		bgra[i * 4 + 3] = 0xFF;
	}
	return NGSetPixelPage(&ng_saveshot_page, bgra, width, height);
}

int32_t NGGetSaveShotTexturePage() {
	return PixelPageIsThere(ng_saveshot_page) ? ng_saveshot_page.page : -1;
}

void NGForgetSaveShotPage() {
	// The page itself stays in Textures[] until the pool is rebuilt; only the
	// claim on it is dropped, so nothing that holds an index is disturbed.
	ng_saveshot_page = NGPixelPage();
}

static const NGImagePageEntry *ImagePageEntry(uint16_t image_file, bool keep_magenta) {
	const int32_t key = (int32_t)image_file + (keep_magenta ? NG_IMAGE_KEEPS_MAGENTA : 0);

	for (int32_t i = 0; i < NG_IMAGE_PAGE_SLOTS; i++) {
		if (ng_image_pages[i].image_file == key &&
		        ng_image_pages[i].level == gfCurrentLevel &&
		        ng_image_pages[i].generation == g_texture_pool_generation) {
			return &ng_image_pages[i];
		}
	}

	bool magenta = false;
	const int32_t tpage = LoadBMPAsTexturePage(image_file, keep_magenta, &magenta);

	// Everything already registered at or above the new slot has moved up one.
	if (tpage >= 0)
		NGDiaryTexturePageInserted(tpage);
	for (int32_t i = 0; tpage >= 0 && i < NG_IMAGE_PAGE_SLOTS; i++) {
		if (ng_image_pages[i].tpage >= tpage && ng_image_pages[i].generation == g_texture_pool_generation) {
			ng_image_pages[i].tpage++;
		}
	}

	// A miss is remembered too. A consumer asks again on every frame it
	// wants to draw the picture, and without an entry each of those
	// frames probed the disk for four spellings of the file name and
	// logged the same error. The entry dies with the level or the
	// texture pool like any other; -1 is below every real page, so the
	// "moved up one" fix-up above never touches it.
	NGImagePageEntry *entry = &ng_image_pages[ng_image_page_next];
	entry->image_file = key;
	entry->level = gfCurrentLevel;
	entry->generation = g_texture_pool_generation;
	entry->tpage = tpage;
	entry->magenta = magenta;
	ng_image_page_next = (ng_image_page_next + 1) % NG_IMAGE_PAGE_SLOTS;
	return entry;
}

int32_t NGGetImageTexturePage(uint16_t image_file) {
	return ImagePageEntry(image_file, false)->tpage;
}

// The page of a picture that is NOT see-through: the same one, unless magenta is in it.
static int32_t SolidImageTexturePage(uint16_t image_file) {
	const NGImagePageEntry *entry = ImagePageEntry(image_file, false);
	if (entry->tpage < 0 || !entry->magenta)
		return entry->tpage;
	return ImagePageEntry(image_file, true)->tpage;
}

bool NGGetImageSize(uint16_t image_file, int32_t *out_width, int32_t *out_height) {
	int32_t tpage = NGGetImageTexturePage(image_file);
	if (tpage < 0 || tpage >= nTextures) {
		return false;
	}
	// LoadBMPAsTexturePage stores the BMP's own dimensions on the page it adds.
	if (out_width) *out_width = (int32_t)Textures[tpage].width;
	if (out_height) *out_height = (int32_t)Textures[tpage].height;
	return Textures[tpage].width > 0 && Textures[tpage].height > 0;
}

static uint32_t NGInventoryBackgroundBrightness(const NG_BACKGROUND_INFO *bg);   // BKGDF_ADD_DARKNESS, below

// What TRNG's CreateMonoScreen composite (1.3.0.7 0x100d25d9) makes of the level's record.
namespace {
struct InventoryBackground {
	const NG_BACKGROUND_INFO *bg = nullptr;   // null: no composite, the exe's own backdrop
	const NG_IMAGE_COMMAND *img = nullptr;    // null: the kept game screen alone
	int32_t tpage = -1;                       // its page
	bool scene = true;                        // the frozen game scene is part of it
};

// A kept screen needs a picture only to blend over it; a picture without a kept screen covers
// it, but for its magenta when the Image= has IF_TRANSPARENCE (TransparentBlt with 0xff00ff,
// 0x100d2978; log 1216). Blended (AlphaBlend knows no key colour) TRNG shows the magenta as a
// pink film whatever the flag says; the port's ruling: with the flag it stays a
// hole there too. A picture that cannot be loaded stops the composite (0x100d2898, 0x100d2943).
InventoryBackground InventoryBackgroundNow() {
	InventoryBackground now;
	const NG_BACKGROUND_INFO *bg = NGGetBackgroundInfo(BKGDT_INVENTORY);
	if (!bg)
		return now;

	const bool keep = (bg->flags & BKGDF_KEEP_GAME_SCREEN) != 0;
	if (!keep || (bg->flags & BKGDF_SEMI_TRANSPARENT)) {
		const NG_IMAGE_COMMAND *img = NGGetImageCommand(bg->image_command_id);
		if (!img)
			return now;
		const bool holes = (img->flags & IF_TRANSPARENCE) != 0;
		const int32_t tpage = holes ? NGGetImageTexturePage(img->image_file) : SolidImageTexturePage(img->image_file);
		if (tpage < 0)
			return now;
		now.img = img;
		now.tpage = tpage;
		now.scene = keep || holes;
	}
	now.bg = bg;
	return now;
}
} // namespace

bool NGInventoryBackgroundShowsScene() {
	return InventoryBackgroundNow().scene;
}

// TRNG starts the track when it makes the background (0x100d260b: the game's music away
// 0x1002238f, the track on its third channel 0x100c7c10) and ends it when the screen is closed
// (patch 0xB7, 0x100d2b10). A picture that cannot be loaded leaves the level's music alone
// (the port's ruling; TRNG's level stays silent then).
void NGInventoryBackgroundMusicStart() {
	const InventoryBackground now = ng_script_is_trng ? InventoryBackgroundNow() : InventoryBackground{};
	if (!now.img || !(now.img->flags & IF_PLAY_AUDIO_TRACK) || now.img->audio_track == 0xffff)
		return;
	S_NGBackgroundMusicStart(now.img->audio_track, (now.img->flags & IF_LOOP_AUDIO_TRACK) != 0);
}

void NGInventoryBackgroundMusicEnd() {
	S_NGBackgroundMusicEnd();
}

// TRNG's colour effects on a KEPT game screen (0x100d2728 .. 0x100d2840; without
// BKGDF_KEEP_GAME_SCREEN it never looks at them), in its order, before the picture is blended
// over it and before BKGDF_ADD_DARKNESS: OR, negative, AND, XOR. The colour is ColorRGB=
// <Parameter>, black without one. The Parameter is also the blend's alpha and the darkness: an
// author who sets two of them gets one number for both.
//
// OR: TRNG gives PatBlt the code PATINVERT, the same as XOR; the port's ruling: the
// OR that its name says. Windows writes whole bytes bit by bit, so each channel of the result is
// given by what becomes of a byte 0x00 and of a byte 0xff.
static void SetSceneColourEffects(const NG_BACKGROUND_INFO *bg) {
	bgfx_monoscreen_bits = BGFXSceneBits{};
	if (!bg || !(bg->flags & BKGDF_KEEP_GAME_SCREEN) ||
	        !(bg->flags & (BKGDF_ADD_COLOR_OR | BKGDF_ADD_COLOR_AND | BKGDF_ADD_COLOR_XOR | BKGDF_ADD_NEGATIVE_EFFECT))) {
		return;
	}

	uint8_t colour[3] = { 0, 0, 0 };
	const bool needs_colour = (bg->flags & (BKGDF_ADD_COLOR_OR | BKGDF_ADD_COLOR_AND | BKGDF_ADD_COLOR_XOR)) != 0;
	const bool known = bg->parameter < MAX_NG_COLOR_RGB && current_color_rgbs[bg->parameter].defined;
	if (known) {
		colour[0] = current_color_rgbs[bg->parameter].r;
		colour[1] = current_color_rgbs[bg->parameter].g;
		colour[2] = current_color_rgbs[bg->parameter].b;
	}

	bgfx_monoscreen_bits.on = true;
	for (int32_t c = 0; c < 3; c++) {
		for (int32_t one = 0; one < 2; one++) {
			uint8_t v = one ? 0xFF : 0x00;
			if (bg->flags & BKGDF_ADD_COLOR_OR) v |= colour[c];
			if (bg->flags & BKGDF_ADD_NEGATIVE_EFFECT) v = (uint8_t)~v;
			if (bg->flags & BKGDF_ADD_COLOR_AND) v &= colour[c];
			if (bg->flags & BKGDF_ADD_COLOR_XOR) v ^= colour[c];
			(one ? bgfx_monoscreen_bits.of_one : bgfx_monoscreen_bits.of_zero)[c] = v;
		}
	}

	static int32_t told_level = -1;
	if (told_level != gfCurrentLevel) {
		told_level = gfCurrentLevel;
		if (needs_colour && !known)
			NGLog(NG_LOG_TYPE_ERROR, "Customize=CUST_BACKGROUND: the inventory's colour flags %#x need a ColorRGB= with the id of the Parameter (%d) - black is taken",
			      bg->flags & (BKGDF_ADD_COLOR_OR | BKGDF_ADD_COLOR_AND | BKGDF_ADD_COLOR_XOR), (int32_t)(int16_t)bg->parameter);
		if (T4P_GETENV("T4P_DEBUG_INV_BACKGROUND")) {
			const BGFXSceneBits &b = bgfx_monoscreen_bits;
			fprintf(stderr, "INV_BACKGROUND: level %d colour effects (flags %#06x, colour %02x%02x%02x): 00 -> %02x%02x%02x, ff -> %02x%02x%02x\n",
			        (int32_t)gfCurrentLevel, bg->flags, colour[0], colour[1], colour[2], b.of_zero[0], b.of_zero[1], b.of_zero[2],
			        b.of_one[0], b.of_one[1], b.of_one[2]);
			fflush(stderr);
		}
	}
}

void NGDrawInventoryBackground() {
	// T4P_DEBUG_INV_NO_BACKGROUND - draw no inventory backdrop at all. This
	// reproduces on demand the "black background" state in which inventory
	// items were reported as permanently visible, and so tests directly
	// whether the backdrop quad is what erases the items that do not write
	// depth.
	if (T4P_GETENV("T4P_DEBUG_INV_NO_BACKGROUND")) {
		return;
	}

	if (const char* dbg_tpage = T4P_GETENV("T4P_DEBUG_SHOW_TPAGE")) {
		TEXTURESTRUCT dtex = {};
		dtex.drawtype = 1;
		dtex.tpage = (uint16_t)atoi(dbg_tpage);
		dtex.u1 = 0.0F; dtex.v1 = 0.0F;
		dtex.u2 = 1.0F; dtex.v2 = 0.0F;
		dtex.u3 = 1.0F; dtex.v3 = 1.0F;
		dtex.u4 = 0.0F; dtex.v4 = 1.0F;
		float dz = 5000.0F;
		float drhw = f_mpersp / dz * f_moneopersp;
		GFXTLVERTEX* dv = MyVertexBuffer;
		dv[0].sx = (float)phd_winxmin; dv[0].sy = (float)phd_winymin;
		dv[1].sx = float(phd_winxmax + 1); dv[1].sy = (float)phd_winymin;
		dv[2].sx = float(phd_winxmax + 1); dv[2].sy = float(phd_winymax + 1);
		dv[3].sx = (float)phd_winxmin; dv[3].sy = float(phd_winymax + 1);
		for (int32_t i = 0; i < 4; i++) {
			dv[i].sz = dz;
			dv[i].rhw = drhw;
			dv[i].color = 0xFFFFFFFF;
			dv[i].specular = 0xFF000000;
		}
		nPolyType = 6;
		clipflags[0] = 0; clipflags[1] = 0; clipflags[2] = 0; clipflags[3] = 0;
		AddQuadSorted(dv, 0, 1, 2, 3, &dtex, 0);
		return;
	}

	// Only a picture that covers everything: TRNG takes the StretchBlt branch without
	// BKGDF_KEEP_GAME_SCREEN (0x100d290e); one that is blended over the kept screen, or
	// that has holes, is NGDrawInventoryBackgroundPicture's.
	const InventoryBackground now = InventoryBackgroundNow();
	if (!now.img || now.scene) {
		return;
	}
	const NG_BACKGROUND_INFO *bg = now.bg;
	const NG_IMAGE_COMMAND *img = now.img;

	// Opaque: TRNG's StretchBlt (SRCCOPY) of the picture over the whole screen. (Until
	// log 977 a KEEP_GAME_SCREEN record's Parameter became an alpha here - a branch
	// never reached, since such a level shows the scene, and drawtype 4 ignores it.)
	const uint32_t alpha = 255;
	// BKGDF_ADD_DARKNESS darkens the picture TRNG stretched (Legend of the Lion Prince, log 981).
	const uint32_t brightness = NGInventoryBackgroundBrightness(bg);
	if (T4P_GETENV("T4P_DEBUG_INV_BACKGROUND")) {
		static int32_t traced_level = -1;
		if (traced_level != gfCurrentLevel) {
			traced_level = gfCurrentLevel;
			fprintf(stderr, "INV_BACKGROUND: level %d picture: image file %d, opaque, brightness %#04x (flags %#06x)\n",
			        (int32_t)gfCurrentLevel, (int32_t)img->image_file, brightness, bg->flags);
			fflush(stderr);
		}
	}

	TEXTURESTRUCT tex = {};

	// drawtype 4, NOT 3 — and depth is not what decides this.
	//
	// AddBGFXSortList does not flush the sorted list in one pass. It makes TWO
	// passes keyed on DRAWTYPE: pass 1 walks forward over drawtypes {0, 1, 4}
	// (the non-blended ones), then pass 2 walks BACKWARD over {2, 3, 5, 6, 7}
	// (the blended ones). Blend mode therefore orders BEFORE depth, and depth
	// only orders within a pass.
	//
	// At drawtype 3 this backdrop landed in pass 2 — the same pass as every
	// additive/blended item in the ring, and after them. It then painted over
	// each one, surviving only where an item had already written depth. That
	// is why an object's *strings* (opaque, drawtype 0, pass 1, depth-writing)
	// stayed visible while its additive body vanished: MatM's "Balloons"
	// contributed exactly zero to the frame, measured pixel for pixel.
	//
	// **No value of z can fix that**, because the pass split happens before
	// depth is consulted — which is what the comment previously here got
	// wrong. It claimed the ordering was purely by depth and cited an
	// empirical check; that check used an OPAQUE diagnostic quad against
	// OPAQUE meshes, i.e. exactly the depth-writing case that always worked.
	//
	// drawtype 4 is `WRITE_RGB | BLEND_ALPHA` — alpha-blended, no depth write,
	// no depth test — which is what a backdrop actually is, and it puts the
	// quad in pass 1, ahead of every item.
	//
	// KNOWN LIMIT: drawtype 4 takes the non-blended shader, which forces
	// vertex alpha to 1. A partially transparent backdrop (BKGDF_KEEP_GAME_SCREEN
	// with a `parameter` alpha) therefore draws opaque. Fixing that properly
	// means giving full-screen backgrounds their own pre-sort draw path rather
	// than smuggling them through the depth-sorted list — see
	// docs/unimplemented-and-open.md. The other two full-screen draws in this
	// file still use drawtype 3 and still have the original defect.
	tex.drawtype = 4;
	tex.tpage = (uint16_t)now.tpage;
	tex.u1 = 0.0F; tex.v1 = 0.0F;
	tex.u2 = 1.0F; tex.v2 = 0.0F;
	tex.u3 = 1.0F; tex.v3 = 1.0F;
	tex.u4 = 0.0F; tex.v4 = 1.0F;

	// With no depth test, z no longer gates anything; it only orders this quad
	// against the other pass-1 primitives, and it must stay farther than any of
	// them so it is drawn first. Inventory items measure ~600-800 units from
	// the item camera (phd_LookAt at BLOCK_SIZE), so 5000 has ample margin.
	// Keep it well short of f_mzfar (20480): too near the far plane yields a
	// degenerate rhw that the fog shader collapses to transparent black.
	float z = 5000.0F;
	float rhw = f_mpersp / z * f_moneopersp;
	uint32_t color = GFX_RGBA_SETALPHA((brightness << 16) | (brightness << 8) | brightness, alpha);

	GFXTLVERTEX* v = MyVertexBuffer;

	v[0].sx = (float)phd_winxmin;
	v[0].sy = (float)phd_winymin;

	v[1].sx = float(phd_winxmax + 1);
	v[1].sy = (float)phd_winymin;

	v[2].sx = float(phd_winxmax + 1);
	v[2].sy = float(phd_winymax + 1);

	v[3].sx = (float)phd_winxmin;
	v[3].sy = float(phd_winymax + 1);

	for (int32_t i = 0; i < 4; i++) {
		v[i].sz = z;
		v[i].rhw = rhw;
		v[i].color = color;
		v[i].specular = 0xFF000000;
	}

	nPolyType = 6;
	clipflags[0] = 0;
	clipflags[1] = 0;
	clipflags[2] = 0;
	clipflags[3] = 0;

	AddQuadSorted(v, 0, 1, 2, 3, &tex, 0);
}

// The tint of a TREP "live scene" backdrop, B / G / R, as it ramps (log 785).
static uint8_t mono_live_tint[3];

void NGResetMonoSceneTint() {
	mono_live_tint[0] = mono_live_tint[1] = mono_live_tint[2] = 0;
}

void NGDrawMonoSceneBackdrop() {
	// Same debug escape hatch as the flat backdrop: draw nothing, exposing the
	// black clear behind the ring so item-vs-backdrop compositing can be tested.
	if (T4P_GETENV("T4P_DEBUG_INV_NO_BACKGROUND")) {
		return;
	}

	if (!BGFXHasMonoSceneCapture()) {
		return;
	}

	// How the frozen scene is drawn. A TRNG level whose CUST_BACKGROUND inventory record
	// keeps the game screen gets TRNG's own composite, below. Every other level - a game
	// without TRNG, or a TRNG level without such a record - gets the stock exe's backdrop:
	// the capture converted to grey by RGBM_Mono (0x477DA0) and blitted at full brightness
	// (S_DisplayMonoScreen draws its tiles with colour 0xFFFFFFFF). In a TRNG game both of
	// TRNG's hooks, patch 0xB6 on CreateMonoScreen and 0x130 on S_DisplayMonoScreen, fall
	// through to the exe when there is no record (log 1039; the port's decision).
	// Coyote Creek 2 is the one playable game it reaches; until then it had a dimmed
	// colour, 0x9A, set by eye in log 277. The player's "clear" background: in colour.
	uint32_t dim = 0xFF;
	const char *dim_rule = "no background record, \"clear\": in colour";
	// TRNG's composite (1.3.0.7 0x100d25d9, the same code in both builds the installed games
	// ship) copies a kept screen as it is (0x1003914b: GetDC + BitBlt SRCCOPY), and its
	// S_DisplayMonoScreen (numeric patch 0x130 -> 0x1007ce69) BitBlts the finished composite
	// onto the screen every frame, SRCCOPY again: the scene at full brightness, in colour. That
	// is all Movement at the Monastery, Easter Gardens and Shadow of Darkness ask for (flags
	// 0x10; log 982 - until then they had the 0x9A stand-in). BKGDF_SEMI_TRANSPARENT lays the
	// picture over the copy at the record's Parameter (NGDrawInventoryBackgroundPicture, log 977)
	// and BKGDF_ADD_DARKNESS darkens the whole composite (NGInventoryBackgroundBrightness, log
	// 981: Goddess of Time 170, Mists of Avalon 150, Lair of the Monkey King 100). The player's
	// "clear" choice changes none of it. A SEMI record without a picture: TRNG's parser stores
	// nothing for an image id the script does not have (TRBiohazard level 1, its image 6; "ERROR
	// cann't locate image", log 1039), and a picture that fails to load stops the composite
	// (0x100d2898) - the exe's own backdrop either way.
	// A picture with IF_TRANSPARENCE leaves the screen as it is in its holes (log 1216).
	const InventoryBackground now = InventoryBackgroundNow();
	const bool composited = now.bg && now.scene;
	SetSceneColourEffects(composited ? now.bg : nullptr);
	if (composited) {
		dim = NGInventoryBackgroundBrightness(now.bg);   // 255 unless BKGDF_ADD_DARKNESS
		dim_rule = (now.bg->flags & BKGDF_ADD_DARKNESS) ? "BKGDF_ADD_DARKNESS"
		         : now.img ? ((now.bg->flags & BKGDF_KEEP_GAME_SCREEN) ? "kept as it is, picture blended over it" : "in the holes of the picture")
		         : "kept as it is";
	}
	// The stock exe's backdrop (above). Sanctuary of Water Ice and Fire in the Windows
	// original, log 696: grey.
	bgfx_monoscreen_greyscale = !composited && tomb4.inv_bg_mode != INV_BG_MODE_CLEAR;
	if (bgfx_monoscreen_greyscale)
		dim_rule = "no background record: grey, as the exe's";
	// AoD Redux and Himalayan Mysteries (TREP, log 785): their exe draws the
	// scene itself behind the inventory - in colour, at full brightness, under
	// an additive tint that climbs a step a frame to its target. The still
	// captured here stands for the re-drawn scene (the game is paused); the
	// tint goes into the specular colour, which the pipeline adds.
	uint32_t tint = 0;
	if (NGFlepExePatches()->mono_live_scene || T4P_GETENV("T4P_DEBUG_MONO_TINT")) {
		const NG_FLEP_EXE_PATCHES *flep = NGFlepExePatches();
		bgfx_monoscreen_greyscale = false;
		bgfx_monoscreen_bits.on = false;
		dim = 0xFF;
		dim_rule = "TREP live scene";
		for (int32_t c = 0; c < 3; c++) {
			// The exe's ramp: below the target add the step, else take the target.
			if (mono_live_tint[c] < flep->mono_tint_target[c])
				mono_live_tint[c] = (uint8_t)(mono_live_tint[c] + flep->mono_tint_step[c]);
			else
				mono_live_tint[c] = flep->mono_tint_target[c];
		}
		tint = mono_live_tint[0] | (mono_live_tint[1] << 8) | (mono_live_tint[2] << 16);
		// T4P_DEBUG_MONO_TINT=RRGGBB shows a tint of choice (is it added at all?).
		if (const char* dbg = T4P_GETENV("T4P_DEBUG_MONO_TINT"))
			tint = (uint32_t)strtoul(dbg, NULL, 16) & 0xFFFFFF;
	}
	if (const char* dbg = T4P_GETENV("T4P_DEBUG_MONO_DIM")) {
		int32_t d = atoi(dbg);
		dim = (uint32_t)(d < 0 ? 0 : d > 255 ? 255 : d);
		dim_rule = "T4P_DEBUG_MONO_DIM";
	}
	// After every rule above (until log 982 it came before the grey and TREP ones, and
	// named 0x9a for a game drawn at 0xff).
	if (T4P_GETENV("T4P_DEBUG_INV_BACKGROUND")) {
		static int32_t traced_level = -1;
		if (traced_level != gfCurrentLevel) {
			traced_level = gfCurrentLevel;
			fprintf(stderr, "INV_BACKGROUND: level %d game screen, brightness %#04x (%s)\n", (int32_t)gfCurrentLevel, dim, dim_rule);
			fflush(stderr);
		}
	}
	uint32_t color = GFX_RGBA_SETALPHA((dim << 16) | (dim << 8) | dim, 255);

	TEXTURESTRUCT tex = {};
	// drawtype 4: WRITE_RGB | BLEND_ALPHA, no depth test/write, and it lands in
	// pass 1 (ahead of every ring item) - exactly like NGDrawInventoryBackground,
	// which documents why 4 and not 3.
	tex.drawtype = 4;
	tex.tpage = (uint16_t)NG_MONOSCREEN_TPAGE;
	// DIAGNOSTIC: point the blit quad at an ordinary level texture page instead,
	// to tell "the blit quad is not drawing" from "the captured FB is black".
	if (const char* dbg_tp = T4P_GETENV("T4P_DEBUG_MONO_TPAGE")) {
		tex.tpage = (uint16_t)atoi(dbg_tp);
	}

	// Framebuffer textures are sampled with the renderer's own origin. On Metal
	// (Apple Silicon) origin is top-left, so V runs 0->1 as usual; on an
	// origin-bottom-left renderer (OpenGL) the captured image is stored flipped
	// and V must be inverted, or the scene would appear upside-down.
	const bool flip_v = bgfx::getCaps()->originBottomLeft;
	const float v_top = flip_v ? 1.0F : 0.0F;
	const float v_bot = flip_v ? 0.0F : 1.0F;
	tex.u1 = 0.0F; tex.v1 = v_top;
	tex.u2 = 1.0F; tex.v2 = v_top;
	tex.u3 = 1.0F; tex.v3 = v_bot;
	tex.u4 = 0.0F; tex.v4 = v_bot;

	// Far z so it orders first among pass-1 primitives (see the long note in
	// NGDrawInventoryBackground); depth is not tested for drawtype 4.
	float z = 5000.0F;
	float rhw = f_mpersp / z * f_moneopersp;

	GFXTLVERTEX* v = MyVertexBuffer;
	v[0].sx = (float)phd_winxmin;      v[0].sy = (float)phd_winymin;
	v[1].sx = float(phd_winxmax + 1);  v[1].sy = (float)phd_winymin;
	v[2].sx = float(phd_winxmax + 1);  v[2].sy = float(phd_winymax + 1);
	v[3].sx = (float)phd_winxmin;      v[3].sy = float(phd_winymax + 1);
	for (int32_t i = 0; i < 4; i++) {
		v[i].sz = z;
		v[i].rhw = rhw;
		v[i].color = color;
		v[i].specular = 0xFF000000 | tint;
	}

	nPolyType = 6;
	clipflags[0] = 0;
	clipflags[1] = 0;
	clipflags[2] = 0;
	clipflags[3] = 0;

	AddQuadSorted(v, 0, 1, 2, 3, &tex, 0);
}

// BKGDF_ADD_DARKNESS (0x200, log 981): how much of its brightness TRNG leaves the
// inventory background, 0-255 (255: the flag is not set).
//
// TRNG's CreateMonoScreen composite (1.3.0.7 0x100d25d9; the same code in both builds the
// installed games ship, da4285a5 and 89e32926) ends, once the screen, the picture or the
// blend of the two is made, with a pass of its own when the flag is set (0x100d2557): the
// composite is copied to the screen (0x1007ce69), the exe's screen fade is set to
// ScreenFade = Parameter - 2 with a step of 1, and ONE step of the exe's Fade() (0x4397D0,
// the port's Fade()) puts its full-screen quad - DrawPsxTile colour 0x62xxxxxx, i.e. black
// at alpha ScreenFade, drawtype 3 - through the exe's draw list (0x47E950). The darkened
// screen is read back as the background (0x1003914b, BitBlt SRCCOPY) and 0x100d25ae resets
// the fade. The ring, the stock inventory, the pause screen and the load / save panels all
// show that background.
//
// The step takes ScreenFade one DOWN, towards dScreenFade, which TRNG meant to set to the
// Parameter and does not: after `mov ecx, &dScreenFade` (0x4bf24e) and `mov ax, Parameter`
// it stores through EAX, which now holds 0x004B0000 + Parameter. dScreenFade keeps what the
// game left, 0 when no fade runs, so the quad's alpha is Parameter - 3: Goddess of Time's 170
// leaves 88/255 of the background (0.35), Mists of Avalon's 150 0.42, Lair of the Monkey
// King's 100 0.62 and Legend of the Lion Prince's 25 (over its picture) 0.91.
//
// Not copied, errors of the original: the stray store (it lands in the exe's music-name
// table, VetMexNomiWav, in entries 106-108 for the installed values); the reset's (the same
// slip zeroes ScreenFade twice and leaves dScreenFade, and it zeroes the step and
// ScreenFadeBack, so a fade running when the inventory opens is left with a step of 0); and a
// Parameter below 2 or above 258: a negative ScreenFade no longer reads as 0x62xxxxxx, and
// DrawPsxTile draws a near-white quad of drawtype 2, which the exe blends ONE / ONE (a white
// background), and one above 255 an additive grey. Here the alpha is clamped to 0-255: such a
// value darkens nothing, or everything. An inventory opened while the screen is faded to black
// (dScreenFade 255) gets Parameter - 1 in TRNG; not copied (2/255).
static uint32_t NGInventoryBackgroundBrightness(const NG_BACKGROUND_INFO *bg) {
	if (!bg || !(bg->flags & BKGDF_ADD_DARKNESS)) {
		return 255;
	}
	int32_t alpha = (int32_t)(int16_t)bg->parameter - 3;   // TRNG reads the word with movsx
	if (alpha < 0) alpha = 0;
	if (alpha > 255) alpha = 255;
	return (uint32_t)(255 - alpha);
}

// BKGDF_SEMI_TRANSPARENT over a kept game screen: TRNG's CreateMonoScreen loads the
// record's picture and AlphaBlends it over the captured screen with BLENDFUNCTION
// {AC_SRC_OVER, 0, Parameter & 0xff, 0} (0x100d28ae..0x100d2903) - a constant alpha
// over the WHOLE picture, black included, so a dark picture darkens the scene:
// Kitten's and the Louvre's plain black image at 200 leave 0.22 of it, Cleopatra's
// vignette and TRBiohazard's star field likewise. The result is the background the
// ring, the inventory, the pause screen and the save panels are drawn over.
//
// Until log 977 the port drew no such picture: a game with AkyVMix02 had its
// preloaded Image= added ON TOP of the ring instead (the "border overlay"), which is
// what made Ashes Beyond Time's ring items see-through.
//
// Log 1216: and, without a kept screen, a picture with IF_TRANSPARENCE: opaque, with the scene
// in its holes.
//
// Drawn as drawtype 3 (alpha blend); S_DisplayMonoScreen flushes it with the backdrop
// under it as a layer of its own, because a drawtype-3 quad left in the shared sort
// list lands in the blended pass with the items' additive faces and can be painted
// over them (see NGDrawInventoryBackground).
void NGDrawInventoryBackgroundPicture() {
	const InventoryBackground now = InventoryBackgroundNow();
	if (!now.img || !now.scene || T4P_GETENV("T4P_DEBUG_INV_NO_BACKGROUND")) {
		return;
	}
	const NG_BACKGROUND_INFO *bg = now.bg;
	const NG_IMAGE_COMMAND *img = now.img;
	const bool blended = (bg->flags & BKGDF_KEEP_GAME_SCREEN) != 0;
	const uint32_t alpha = blended ? (uint32_t)bg->parameter & 0xff : 255;   // the byte AlphaBlend takes

	TEXTURESTRUCT tex = {};
	tex.drawtype = 3;
	tex.tpage = (uint16_t)now.tpage;
	tex.u1 = 0.0F; tex.v1 = 0.0F;
	tex.u2 = 1.0F; tex.v2 = 0.0F;
	tex.u3 = 1.0F; tex.v3 = 1.0F;
	tex.u4 = 0.0F; tex.v4 = 1.0F;

	// Nearer than the backdrop's 5000, so it sorts after it.
	const float z = 4990.0F;
	const float rhw = f_mpersp / z * f_moneopersp;
	// BKGDF_ADD_DARKNESS darkens the blend as a whole; the scene under it is darkened by the
	// same factor in NGDrawMonoSceneBackdrop, so scaling the picture's colour gives exactly
	// (scene blended with picture) x brightness (log 981; no installed game sets SEMI and it
	// together - the one Parameter would then be both the alpha and the darkness).
	const uint32_t brightness = NGInventoryBackgroundBrightness(bg);
	const uint32_t color = GFX_RGBA_SETALPHA((brightness << 16) | (brightness << 8) | brightness, alpha);

	GFXTLVERTEX *v = MyVertexBuffer;
	v[0].sx = (float)phd_winxmin;      v[0].sy = (float)phd_winymin;
	v[1].sx = float(phd_winxmax + 1);  v[1].sy = (float)phd_winymin;
	v[2].sx = float(phd_winxmax + 1);  v[2].sy = float(phd_winymax + 1);
	v[3].sx = (float)phd_winxmin;      v[3].sy = float(phd_winymax + 1);
	for (int32_t i = 0; i < 4; i++) {
		v[i].sz = z;
		v[i].rhw = rhw;
		v[i].color = color;
		v[i].specular = 0xFF000000;
	}

	nPolyType = 6;
	clipflags[0] = clipflags[1] = clipflags[2] = clipflags[3] = 0;

	// A screen-space quad must not be fogged by depth (see NGDrawFlatRect).
	T4POverrideFogMode saved_fog_mode = t4_override_fog_mode;
	t4_override_fog_mode = T4P_FOG_FORCE_DISTANT;
	AddQuadSorted(v, 0, 1, 2, 3, &tex, 0);
	t4_override_fog_mode = saved_fog_mode;

	if (T4P_GETENV("T4P_DEBUG_INV_BACKGROUND")) {
		static int32_t traced_level = -1;
		if (traced_level != gfCurrentLevel) {
			traced_level = gfCurrentLevel;
			fprintf(stderr, "INV_BACKGROUND: level %d game screen + image file %d %s %u/255 (flags %#06x)%s\n",
			        (int32_t)gfCurrentLevel, (int32_t)img->image_file, blended ? "blended at" : "over it at", alpha, bg->flags,
			        (img->flags & IF_TRANSPARENCE) ? ", see-through in its magenta" : "");
			fflush(stderr);
		}
	}
}

namespace {
// The meditation card's picture (trng_meditation.cpp) - the port's own stand-in
// for an AkyVMix01 effect of Movement At The Monastery, NOT a TRNG pop-up. It
// shared the pop-up's slot until log 1014; it keeps its own slot and the rules it
// was tuned with (HUD gate, GlobalCounter time) so TRNG's pop-up rules below
// cannot hide or refuse it, and a pop-up and the card can be up together, as the
// plugin's card and TRNG's pop-up can in the original.
int16_t card_image_command_id = -1;
int32_t card_end_frame = -1;
int32_t card_start_frame = -1;   // for the IF_EFFECT_* entry (log 588)
int32_t card_cached_tpage = -1;
// A screen-centered rect (fractions of the screen). Image 48's own declared
// rect describes a small corner placement, not the large centered card the
// reference footage shows (confirmed via a real screenshot).
float card_cx = 0.5F, card_cy = 0.5F, card_w = 0, card_h = 0;

// TRNG's pop-up image (flipeffect 217 on an Image= with IF_POP_IMAGE), log 1014.
// The fields are TRNG's own: GlobTomb4.BaseImages - TestPopUp (1.3.0.7
// 0x10237994), PopUp.Contatore (0x102379a7) and the IF_EFFECT_* entry block
// Effetto (0x102379c3, TestAttivo at +0x34); started by AvviaPopUpImage
// (0x1005d339, through the thunk 0x10001ff5), drawn and counted by MostraMieiOggetti (0x100c0e5d) from
// S_OutputPolyList. Read in both 1.3.0.7 builds our games ship (da4285a5,
// 89e32926 - the routine is byte-identical) and in Paolone's 1.3.1.0 source.
struct NGPopupImage {
	int16_t image_command_id = -1;      // -1 = none up (TestPopUp false)
	uint16_t counter = 0;               // Contatore: shown frames left; 0xFFFF = until flipeffect 218
	bool effect_active = false;         // Effetto.TestAttivo: the entry effect still moving
	int32_t effect_frames = 0;          // Effetto.TotFrames as set: EffectTime, 0 read as 1
	int32_t effect_step = 0;            // entry frames shown so far
	bool removing = false;              // flipeffect 218 set the counter to 1
	uint32_t last_counted_tick = UINT32_MAX;   // GlobalCounter of the last shown frame that counted
};
NGPopupImage ng_popup;
} // namespace

// Draw IMAGEn.bmp into a screen rect. Callers that hold a raw image FILE number
// rather than an Image= command id (the diary: its Diary= record and its pages'
// #POP_IMAGE# tags) use this.
//
// Depth: z = 200, the same value the popup image above uses. This cost a
// debugging round - the two other conventions in this file are both WRONG here.
// The inventory backdrop's z = 5000 is deliberately far so it paints BEHIND the
// ring and examine meshes, and DoScreenFade's sz = 0 / f_moneoznear produced
// nothing on screen at all. Copy the popup, which is the proven 2D overlay.
//
// The texture cache holds several entries because a diary page draws a
// background AND a pop image in the same frame; a single-slot cache thrashes,
// reloading both textures every frame.
void NGDrawImageFileRect(uint16_t image_file, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t alpha, float z, bool under_text) {
	int32_t tpage = NGGetImageTexturePage(image_file);

	if (T4P_GETENV("T4P_DEBUG_DIARY_TRACE")) {
		static int32_t last_reported = -2;
		if (last_reported != tpage) {
			last_reported = tpage;
			fprintf(stderr, "DIARYBG: image%u.bmp -> tpage=%d\n", image_file, tpage);
			fflush(stderr);
		}
	}

	if (tpage < 0) {
		return;
	}

	if (alpha > 255) {
		alpha = 255;
	}

	TEXTURESTRUCT tex = {};
	tex.drawtype = under_text ? 1 : 3;
	tex.tpage = (uint16_t)tpage;
	tex.u1 = 0.0F; tex.v1 = 0.0F;
	tex.u2 = 1.0F; tex.v2 = 0.0F;
	tex.u3 = 1.0F; tex.v3 = 1.0F;
	tex.u4 = 0.0F; tex.v4 = 1.0F;

	// T4P_DEBUG_IMAGE_QUAD_TEST=add forces additive blending, =flat an untextured
	// quad. Kept, not temporary: this is the fastest way to split "the quad never
	// reached the rasteriser" from "it drew but blended to nothing", because
	// additive bypasses BOTH the drawtype-3 depth test and OmniFog. It is what
	// finally located the diary's invisible page after five wrong hypotheses.
	if (const char *quad_test = T4P_GETENV("T4P_DEBUG_IMAGE_QUAD_TEST")) {
		if (!strcmp(quad_test, "add")) {
			tex.drawtype = 2;
		} else if (!strcmp(quad_test, "flat")) {
			tex.drawtype = 0;
			tex.tpage = 0;
		}
	}

	// Callers pass distinct depths so a page's images stack correctly - see the
	// header for the two rules. Equal depths sort arbitrarily, and this level's
	// diary background (image1.bmp) is SOLID BLACK, so whenever it happened to
	// paint last it hid the page entirely.
	float rhw = f_mpersp / z * f_moneopersp;
	uint32_t color = GFX_RGBA_SETALPHA(0x00FFFFFF, alpha);

	GFXTLVERTEX* v = MyVertexBuffer;
	v[0].sx = (float)x;         v[0].sy = (float)y;
	v[1].sx = (float)(x + w);   v[1].sy = (float)y;
	v[2].sx = (float)(x + w);   v[2].sy = (float)(y + h);
	v[3].sx = (float)x;         v[3].sy = (float)(y + h);

	for (int32_t i = 0; i < 4; i++) {
		v[i].sz = z;
		v[i].rhw = rhw;
		v[i].color = color;
		v[i].specular = 0xFF000000;
	}

	nPolyType = 6;
	clipflags[0] = 0;
	clipflags[1] = 0;
	clipflags[2] = 0;
	clipflags[3] = 0;

	// Volumetric fog must not touch a 2D screen-space overlay. AddQuadClippedSorted
	// runs OmniFog() over the vertices whenever IsVolumetric() is true, which fogs
	// them by DEPTH - and these vertices carry a screen-space z, not a world one,
	// so the result is a fully fogged, i.e. BLACK, quad. That is why this drew
	// nothing in Mists of Avalon (volumetric=1) while the identical popup-image
	// quad works in levels that use distance fog.
	//
	// Suppressed around the submission only, and restored immediately, so nothing
	// else in the frame sees the override.
	T4POverrideFogMode saved_fog_mode = t4_override_fog_mode;
	t4_override_fog_mode = T4P_FOG_FORCE_DISTANT;

	AddQuadSorted(v, 0, 1, 2, 3, &tex, 0);

	t4_override_fog_mode = saved_fog_mode;
}

// Draw an arbitrary texture page across a screen rect, with the same pass, fog
// suppression and z rules NGDrawImageFileRect uses (it is that function's tail,
// shared). For a tpage that is not an IMAGEn.bmp - the picture stored inside a
// savegame (NG_SAVESHOT_TPAGE), for one.
void NGDrawTexturedRect(int32_t tpage, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t alpha, float z, bool under_text) {
	if (tpage < 0 || w <= 0 || h <= 0) {
		return;
	}
	if (alpha > 255) {
		alpha = 255;
	}

	TEXTURESTRUCT tex = {};
	tex.drawtype = under_text ? 1 : 3;
	tex.tpage = (uint16_t)tpage;
	tex.u1 = 0.0F; tex.v1 = 0.0F;
	tex.u2 = 1.0F; tex.v2 = 0.0F;
	tex.u3 = 1.0F; tex.v3 = 1.0F;
	tex.u4 = 0.0F; tex.v4 = 1.0F;

	float rhw = f_mpersp / z * f_moneopersp;
	uint32_t color = GFX_RGBA_SETALPHA(0x00FFFFFF, alpha);

	GFXTLVERTEX* v = MyVertexBuffer;
	v[0].sx = (float)x;         v[0].sy = (float)y;
	v[1].sx = (float)(x + w);   v[1].sy = (float)y;
	v[2].sx = (float)(x + w);   v[2].sy = (float)(y + h);
	v[3].sx = (float)x;         v[3].sy = (float)(y + h);

	for (int32_t i = 0; i < 4; i++) {
		v[i].sz = z;
		v[i].rhw = rhw;
		v[i].color = color;
		v[i].specular = 0xFF000000;
	}

	nPolyType = 6;
	clipflags[0] = 0;
	clipflags[1] = 0;
	clipflags[2] = 0;
	clipflags[3] = 0;

	// Same reason as NGDrawImageFileRect: a screen-space z fed to OmniFog makes
	// the quad solid black in a volumetric level.
	T4POverrideFogMode saved_fog_mode = t4_override_fog_mode;
	t4_override_fog_mode = T4P_FOG_FORCE_DISTANT;

	AddQuadSorted(v, 0, 1, 2, 3, &tex, 0);

	t4_override_fog_mode = saved_fog_mode;
}

// A flat, untextured screen rect - the TRNG SavegamePanel= selected-row
// highlight (game/trng/trng_savegame_panel.cpp).
//
// It lives HERE, next to NGDrawImageFileRect, because it needs the same two
// non-obvious things that function documents, and getting either wrong makes
// the quad invisible rather than wrong-looking:
//
//  1. nPolyType 6, the bucket the panel's background image is drawn in - a
//     quad in a different bucket is painted under it whatever its z.
//  2. The volumetric-fog suppression. These vertices carry a SCREEN-space z,
//     so OmniFog fogs them by "depth" and the quad comes out solid BLACK. That
//     is exactly what the highlight bar did in Mists of Avalon (volumetric=1)
//     on the first attempt: it drew, invisibly, in black.
//
// Over a picture drawn `under_text` it needs the smaller z, as the picture over its
// background does (log 1049): NG_DIARY_HUD_FILL_Z.
void NGDrawFlatRect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t rgb, uint32_t alpha, float z) {
	if (w <= 0 || h <= 0) {
		return;
	}

	TEXTURESTRUCT tex;
	tex.drawtype = 0;
	tex.tpage = 0;
	tex.flag = 0;
	tex.u1 = 0; tex.v1 = 0;
	tex.u2 = 1; tex.v2 = 0;
	tex.u3 = 1; tex.v3 = 1;
	tex.u4 = 0; tex.v4 = 1;

	float rhw = f_mpersp / z * f_moneopersp;
	uint32_t color = GFX_RGBA_SETALPHA(rgb & 0x00FFFFFF, alpha);

	GFXTLVERTEX* v = MyVertexBuffer;
	v[0].sx = (float)x;         v[0].sy = (float)y;
	v[1].sx = (float)(x + w);   v[1].sy = (float)y;
	v[2].sx = (float)(x + w);   v[2].sy = (float)(y + h);
	v[3].sx = (float)x;         v[3].sy = (float)(y + h);

	for (int32_t i = 0; i < 4; i++) {
		v[i].sz = z;
		v[i].rhw = rhw;
		v[i].color = color;
		v[i].specular = 0xFF000000;
	}

	nPolyType = 6;
	clipflags[0] = 0;
	clipflags[1] = 0;
	clipflags[2] = 0;
	clipflags[3] = 0;

	T4POverrideFogMode saved_fog_mode = t4_override_fog_mode;
	t4_override_fog_mode = T4P_FOG_FORCE_DISTANT;

	AddQuadSorted(v, 0, 1, 2, 3, &tex, 0);

	t4_override_fog_mode = saved_fog_mode;
}

void NGDrawFullScreenImageFile(uint16_t image_file, uint32_t alpha) {
	// Farther than NG_DIARY_PAGE_Z so page images paint on top of it.
	NGDrawImageFileRect(image_file, phd_winxmin, phd_winymin,
	                    phd_winxmax + 1 - phd_winxmin, phd_winymax + 1 - phd_winymin, alpha, NG_DIARY_BACKGROUND_Z, true);
}

// CUST_BACKGROUND's loading picture (log 1217; see the header).
static bool ImageFileExists(uint16_t image_file) {
	const std::string name = "image" + std::to_string(image_file) + ".bmp";
	return T4PFileExists(("Pix/" + name).c_str()) || T4PFileExists(name.c_str());
}

NGLoadingPicture NGLoadingPictureOf(int32_t level) {
	NGLoadingPicture now;
	const NG_BACKGROUND_INFO *bg = ng_script_is_trng && level >= 0 ? NGGetBackgroundInfo(BKGDT_LOADING_LEVEL, level) : nullptr;
	if (!bg)
		return now;

	const bool keep = (bg->flags & BKGDF_KEEP_GAME_SCREEN) != 0;
	if (!keep || (bg->flags & BKGDF_SEMI_TRANSPARENT)) {
		const NG_IMAGE_COMMAND *img = NGGetImageCommand(bg->image_command_id, level);
		const bool there = img && ImageFileExists(img->image_file);
		static int32_t told_level = -1;
		if (img && !there && told_level != level) {
			told_level = level;
			NGLog(NG_LOG_TYPE_ERROR, "Customize=CUST_BACKGROUND: the loading picture of level %d, image%u.bmp, is not there", level, img->image_file);
		}
		if (!there && !keep)
			return now;
		if (there) {
			now.image_file = img->image_file;
			now.holes = (img->flags & IF_TRANSPARENCE) != 0;
			if (keep)
				now.alpha = (uint32_t)bg->parameter & 0xff;   // the byte AlphaBlend takes, 0x100d22ec
		}
	}

	// One Parameter for the blend and for the seconds: an author who sets both flags gets one number for both.
	if (bg->flags & BKGDF_MINIMAL_LOADING_TIME) {
		const int32_t seconds = (int16_t)bg->parameter;
		now.least_ms = seconds > 0 ? (uint32_t)seconds * 1000 : 0;
		now.skip = (bg->flags & BKGDF_SKIP_LOADING_TIME) != 0;   // asked in that wait only, 0x100d24d7
	}
	now.last_screen = keep || now.holes;
	now.hide_bar = (bg->flags & BKGDF_HIDE_LOADING_BAR) != 0;
	now.on = true;
	return now;
}

void NGDrawLoadingPicture(const NGLoadingPicture& picture, int32_t last_screen_page) {
	const int32_t w = phd_winxmax + 1 - phd_winxmin, h = phd_winymax + 1 - phd_winymin;
	NGDrawTexturedRect(last_screen_page, phd_winxmin, phd_winymin, w, h, 255, 5000.0F, true);
	if (picture.image_file < 0)
		return;
	const uint16_t file = (uint16_t)picture.image_file;
	NGDrawTexturedRect(picture.holes ? NGGetImageTexturePage(file) : SolidImageTexturePage(file),
	                   phd_winxmin, phd_winymin, w, h, picture.alpha, 4990.0F);
}

// CUST_BACKGROUND's title, binocular and laser-sight pictures (log 1214; see the header).
namespace {
// TRNG's GlobTomb4.BaseImgTitle: no level start clears it and its picture is loaded once,
// so the first record met - the [Title]'s, or a level's when the [Title] has none - holds
// until the game is left.
struct NGTitlePicture {
	bool is_set = false;
	uint16_t image_file = 0;
	uint16_t image_flags = 0;   // IF_
	uint16_t flags = 0;         // BKGDF_
	uint16_t parameter = 0;
};
NGTitlePicture ng_title_picture;

// TestOldBinoculars / TestOldLaserSight: the picture was up in the last drawn frame.
bool ng_binocular_picture_was_up = false;
bool ng_sight_picture_was_up = false;

bool BackgroundPictureTrace() {
	static const bool on = T4P_GETENV("T4P_DEBUG_BACKGROUND_PICTURES") != nullptr;
	return on;
}

// The level's picture of type 4 or 5; null without a record, without its Image= or when
// the file cannot be read - TRNG then switches the record off and the exe's mask is back.
const NG_IMAGE_COMMAND *ViewPictureOf(uint16_t type, const NG_BACKGROUND_INFO **out_bg) {
	if (!ng_script_is_trng || !gfCurrentLevel)
		return nullptr;

	const NG_BACKGROUND_INFO *bg = NGGetBackgroundInfo(type);
	const NG_IMAGE_COMMAND *img = bg ? NGGetImageCommand(bg->image_command_id) : nullptr;
	if (!img || NGGetImageTexturePage(img->image_file) < 0)
		return nullptr;
	if (type == BKGDT_BINOCULAR && !NGBinocularInstrumentsReady(img->image_file))
		return nullptr;

	if (out_bg)
		*out_bg = bg;
	return img;
}

// FindSkipPhase's SKIP_BINOCULARS / SKIP_LASER_SIGHT (0x100c0d03): the view Lara looks
// through now, as the background type that can replace its mask; 0 = none.
uint16_t ViewTypeNow() {
	if (MonoScreenOn)   // the exe draws no mask over a menu either (0x47DB5E)
		return 0;
	if (LaserSight)
		return (input & IN_LOOK) ? BKGDT_LASER_SIGHT : 0;
	return BinocularRange ? BKGDT_BINOCULAR : 0;
}
} // namespace

void NGPrepareBackgroundPictures() {
	if (!ng_script_is_trng)
		return;

	if (!ng_title_picture.is_set) {
		const NG_BACKGROUND_INFO *bg = NGGetBackgroundInfo(BKGDT_TITLE);
		const NG_IMAGE_COMMAND *img = bg ? NGGetImageCommand(bg->image_command_id) : nullptr;
		// A kept screen without BKGDF_SEMI_TRANSPARENT has no picture: the scene stays.
		const bool kept_only = bg && (bg->flags & (BKGDF_KEEP_GAME_SCREEN | BKGDF_SEMI_TRANSPARENT)) == BKGDF_KEEP_GAME_SCREEN;
		if (img && !kept_only) {
			ng_title_picture.is_set = true;
			ng_title_picture.image_file = img->image_file;
			ng_title_picture.image_flags = img->flags;
			ng_title_picture.flags = bg->flags;
			ng_title_picture.parameter = bg->parameter;
			if (BackgroundPictureTrace()) {
				fprintf(stderr, "BACKGROUND_PICTURE: title picture from level %d: image%d.bmp, flags %#x, parameter %d, image flags %#x\n",
				        (int32_t)gfCurrentLevel, (int32_t)img->image_file, bg->flags, (int32_t)bg->parameter, img->flags);
				fflush(stderr);
			}
		}
	}

	if (!gfCurrentLevel) {
		if (ng_title_picture.is_set)
			NGGetImageTexturePage(ng_title_picture.image_file);
	} else {
		ViewPictureOf(BKGDT_BINOCULAR, nullptr);
		ViewPictureOf(BKGDT_LASER_SIGHT, nullptr);
	}
}

bool NGTitlePictureShown() {
	return ng_script_is_trng && !gfCurrentLevel && ng_title_picture.is_set &&
	       NGGetImageTexturePage(ng_title_picture.image_file) >= 0;
}

void NGDrawTitlePicture() {
	if (!NGTitlePictureShown())
		return;

	// With a kept screen the picture is laid over it at the Parameter's low byte (GDI
	// AlphaBlend with a constant alpha, 0x100ca312); without one it is drawn as it is.
	const bool blended = (ng_title_picture.flags & BKGDF_KEEP_GAME_SCREEN) != 0;
	const uint32_t alpha = blended ? (uint32_t)(ng_title_picture.parameter & 0xff) : 255;
	const int32_t w = phd_winxmax + 1 - phd_winxmin, h = phd_winymax + 1 - phd_winymin;

	// The loader takes magenta out of every picture; without IF_TRANSPARENCE the title's
	// shows it (BitBlt, 0x100ca4b0).
	if (!blended && !(ng_title_picture.image_flags & IF_TRANSPARENCE))
		NGDrawFlatRect(phd_winxmin, phd_winymin, w, h, 0x00FF00FF, 255, NG_DIARY_BACKGROUND_Z + 1.0F);

	NGDrawImageFileRect(ng_title_picture.image_file, phd_winxmin, phd_winymin, w, h, alpha, NG_DIARY_BACKGROUND_Z, !blended);
}

bool NGViewPictureShown() {
	const uint16_t type = ViewTypeNow();
	return type && ViewPictureOf(type, nullptr);
}

void NGDrawViewPicture() {
	const uint16_t type = ViewTypeNow();
	const NG_BACKGROUND_INFO *bg = nullptr;
	const NG_IMAGE_COMMAND *img = type ? ViewPictureOf(type, &bg) : nullptr;
	if (!img)
		return;

	bool &was_up = type == BKGDT_BINOCULAR ? ng_binocular_picture_was_up : ng_sight_picture_was_up;
	if (BackgroundPictureTrace() && !was_up) {
		fprintf(stderr, "BACKGROUND_PICTURE: gc=%u %s: image%d.bmp, flags %#x, parameter %d\n", (uint32_t)GlobalCounter,
		        type == BKGDT_BINOCULAR ? "binoculars" : "laser sight", (int32_t)img->image_file, bg->flags, (int32_t)bg->parameter);
		fflush(stderr);
	}
	was_up = true;

	// The flash of the next frame, at 20 every time: a steady tint under the picture.
	// An id without its ColorRGB= is 0x00ff00 (TrovaColoreRGB 0x1007cda2).
	if (bg->flags & BKGDF_COLORIZE) {
		const bool known = bg->parameter < MAX_NG_COLOR_RGB && current_color_rgbs[bg->parameter].defined;
		FlashFadeR = known ? current_color_rgbs[bg->parameter].r : 0x00;
		FlashFadeG = known ? current_color_rgbs[bg->parameter].g : 0xFF;
		FlashFadeB = known ? current_color_rgbs[bg->parameter].b : 0x00;
		FlashFader = 20;
	}

	if (type != BKGDT_BINOCULAR || !NGDrawBinocularInstruments())
		NGDrawFullScreenImageFile(img->image_file, 255);
}

void NGEndViewPictureTint() {
	const uint16_t type = ViewTypeNow();
	bool ended = false;

	if (!BinocularRange || LaserSight)
		NGResetBinocularView();

	if (ng_binocular_picture_was_up && type != BKGDT_BINOCULAR) {
		ng_binocular_picture_was_up = false;
		ended = true;
	}

	if (ng_sight_picture_was_up && type != BKGDT_LASER_SIGHT) {
		ng_sight_picture_was_up = false;
		ended = true;
	}

	if (ended) {
		if (BackgroundPictureTrace()) {
			fprintf(stderr, "BACKGROUND_PICTURE: gc=%u the view is over (flash %d -> 0)\n", (uint32_t)GlobalCounter, (int32_t)FlashFader);
			fflush(stderr);
		}
		FlashFader = 0;
	}
}

bool NGLaserSightDotHidden() {
	const NG_BACKGROUND_INFO *bg = nullptr;
	return ViewPictureOf(BKGDT_LASER_SIGHT, &bg) && (bg->flags & BKGDF_HIDE_SPRITE_LASER_SIGHT);
}

static void NGGetImageCommandRect(const NG_IMAGE_COMMAND *img, int32_t *out_x, int32_t *out_y, int32_t *out_w, int32_t *out_h);

static bool PopupTraceEnabled() {
	return T4P_GETENV("T4P_DEBUG_POPUP_IMAGE_TRACE") != NULL;
}

// AvviaPopUpImage (1.3.0.7 0x1005d339; 1.3.1.0 Tomb_NextGeneration.cpp).
void NGShowPopupImage(int16_t image_command_id, uint16_t frames) {
	// "se e' gia' attiva un'immagine pop up: ignorare tutto" - its first test
	// (0x1005d34d). A pop-up stays up until its last shown frame, so after a
	// flipeffect 218 it still refuses a new one until a frame has drawn it out:
	// the reason Movement At The Monastery's organizers wait two or ten frames
	// between their "clear the screen" group and the next picture.
	if (ng_popup.image_command_id >= 0) {
		if (PopupTraceEnabled()) {
			fprintf(stderr, "POPUP: image %d refused - image %d is still up (counter %u%s), as TRNG (frame %u)\n",
			        (int32_t)image_command_id, (int32_t)ng_popup.image_command_id, (uint32_t)ng_popup.counter,
			        ng_popup.removing ? ", removed by 218" : "", (uint32_t)GlobalCounter);
			fflush(stderr);
		}
		return;
	}

	const NG_IMAGE_COMMAND *img = NGGetImageCommand(image_command_id);
	if (!img) {
		return;
	}

	ng_popup = NGPopupImage();
	ng_popup.image_command_id = image_command_id;
	ng_popup.counter = frames;
	// PreparaEffetti (0x1005d00b): a cross fade allows no other effect and is
	// itself nothing for a pop-up (it is the blocking image's screen fade); an
	// EffectTime of 0 is one frame.
	if (!(img->flags & IF_EFFECT_CROSS_FADE) &&
	        (img->flags & (IF_EFFECT_ZOOM | IF_EFFECT_FROM_TOP | IF_EFFECT_FROM_BOTTOM | IF_EFFECT_FROM_LEFT | IF_EFFECT_FROM_RIGHT))) {
		ng_popup.effect_active = true;
		ng_popup.effect_frames = img->effect_time > 0 ? img->effect_time : 1;
	}

	// The track plays only with IF_PLAY_AUDIO_TRACK, on the second channel, looped
	// with IF_LOOP_AUDIO_TRACK (0x1005d587: `and 0x400`). The port played any
	// track the record named until log 1014; no pop-up that fires names one.
	if ((img->flags & IF_PLAY_AUDIO_TRACK) && img->audio_track != 0xffff) {
		S_CDPlayExt((uint8_t)img->audio_track, 1, (img->flags & IF_LOOP_AUDIO_TRACK) != 0, false);
	}

	if (PopupTraceEnabled()) {
		fprintf(stderr, "POPUP: image %d up for %u frames (flags %#06x, entry effect %d frames) (frame %u)\n",
		        (int32_t)image_command_id, (uint32_t)frames, img->flags,
		        ng_popup.effect_active ? ng_popup.effect_frames : 0, (uint32_t)GlobalCounter);
		fflush(stderr);
	}
}

// Flipeffect 218 (1.3.0.7 0x100a3322): `Contatore = 1; Effetto.TestAttivo = false`.
// The pop-up goes at its next SHOWN frame - which TRNG still draws; the port does
// not draw that one frame (see NGDrawPopupImage).
void NGRemovePopupImage() {
	if (ng_popup.image_command_id < 0) {
		return;
	}
	ng_popup.counter = 1;
	ng_popup.effect_active = false;
	ng_popup.removing = true;
	if (PopupTraceEnabled()) {
		fprintf(stderr, "POPUP: image %d removed by flipeffect 218 - goes at its next shown frame (frame %u)\n",
		        (int32_t)ng_popup.image_command_id, (uint32_t)GlobalCounter);
		fflush(stderr);
	}
}

// A level start (TRNG 0x1006cc1c: `TestPopUp = false`) and the death screen.
void NGResetPopupImage() {
	ng_popup = NGPopupImage();
}

namespace {
// What the file's chunk 0x800F asked to reopen, until every chunk is read.
int32_t popup_restore_id = -1;
uint16_t popup_restore_counter = 0;
}

// Chunk 0x800F +0x48 / +0x4a / +0x4c (log 1015). RiempiDatiVariabili (1.3.0.7
// 0x10066a3b) writes TestPopUp = 1, Contatore and IdImageCmd of the pop-up that is
// up, else TestPopUp = 0; the hub's level block copies the three
// (EstraiDatiVariabili, 0x10066641). One difference, which goes with the closing
// frame NGDrawPopupImage does not draw: a pop-up a flipeffect 218 has removed is
// written as none. TRNG writes it with counter 1 and its load opens it again,
// entry effect and all - a picture the level had already taken away.
bool NGPopupImageForSave(uint16_t *counter, uint16_t *image_command_id) {
	if (ng_popup.image_command_id < 0 || ng_popup.removing) {
		return false;
	}
	*counter = ng_popup.counter;
	*image_command_id = (uint16_t)ng_popup.image_command_id;
	return true;
}

void NGQueuePopupImageRestore(uint16_t test_pop_up, uint16_t counter, uint16_t image_command_id) {
	// TRNG tests `TestPopUp == 1` (0x100cbd56).
	popup_restore_id = test_pop_up == 1 ? (int32_t)image_command_id : -1;
	popup_restore_counter = counter;
}

// InitDopoLoadGame (1.3.0.7 0x100cbd4b; zPatchesTomb4.cpp in the 1.3.1.0 source):
// after a savegame load or a return to a hub level (TestHubLevel), when +0x48 is 1,
// AvviaPopUpImage(+0x4c, its Image=, +0x4a) - the pop-up opens again with the time
// it had left, its entry effect from the start and its track if it has one. Run
// in both restore paths once every chunk is read, after the CD tracks, as there.
void NGPopupImageAfterLoad() {
	const int32_t id = popup_restore_id;
	const uint16_t counter = popup_restore_counter;
	popup_restore_id = -1;
	if (id < 0) {
		return;
	}
	// TRNG takes VetID[id] unchecked; an id this level has no Image= for (another
	// level's file, a damaged save) is left closed here.
	if (!NGGetImageCommand((int16_t)id)) {
		NGLog(NG_LOG_TYPE_ERROR, "savegame chunk 0x800F: pop-up image %d is not an Image= of this level - not reopened", id);
		return;
	}
	// The frame that brings the counter to 0 ends the pop-up, so TRNG never writes
	// 0 for one that is up; 0 here would read as "until flipeffect 218".
	if (counter == 0) {
		NGLog(NG_LOG_TYPE_ERROR, "savegame chunk 0x800F: pop-up image %d with no time left - not reopened", id);
		return;
	}
	if (PopupTraceEnabled()) {
		fprintf(stderr, "POPUP: image %d reopened from chunk 0x800F (a savegame or the hub), counter %u (frame %u)\n", id, (uint32_t)counter,
		        (uint32_t)GlobalCounter);
		fflush(stderr);
	}
	NGShowPopupImage((int16_t)id, counter);
}

void NGShowCardImageCentered(int16_t image_command_id, int32_t duration_frames, float center_x_frac, float center_y_frac, float width_frac, float height_frac) {
	card_image_command_id = image_command_id;
	card_end_frame = duration_frames < 0 ? -1 : (int32_t)GlobalCounter + duration_frames;
	card_start_frame = (int32_t)GlobalCounter;
	card_cx = center_x_frac;
	card_cy = center_y_frac;
	card_w = width_frac;
	card_h = height_frac;

	const NG_IMAGE_COMMAND *img = NGGetImageCommand(image_command_id);
	if (img && img->audio_track != 0xffff) {
		S_CDPlayExt((uint8_t)img->audio_track, 1, false, false);
	}
}

void NGHideCardImage() {
	card_image_command_id = -1;
	card_end_frame = -1;
}

// The IF_EFFECT_* entry of an Image= command (log 588, Coyote Creek 2's note
// on the table: Image 2, IF_FULL_SCREEN|IF_QUIT_ESCAPE|IF_EFFECT_FROM_TOP,
// EffectTime IGNORE = 30). Given the FINAL rect and the frames elapsed since
// the image opened, moves the rect along the manual's description:
//   FROM_TOP/BOTTOM/LEFT/RIGHT - "moves the image from the <edge> of the screen
//     to reach the final position", starting fully outside the screen;
//   ZOOM - "at the start the image will be drawn at 1/10 of its size, then in
//     the EffectTime frames it will be magnified to reach the size and position",
//     about the rect's centre (NGZoomInRect);
//   CROSS_FADE - alpha 0 -> 255 over EffectTime.
// After EffectTime frames every effect is at rest at the authored rect.
//
// Since log 1014 as TRNG's PreparaEffetti (1.3.0.7 0x1005d00b) sets them up: an
// EffectTime of 0 is ONE frame (not the default second); a cross fade excludes
// every other effect; and of several movement flags the LAST it tests wins (it
// sets ZOOM, then TOP, BOTTOM, LEFT, RIGHT, each rewriting the start rect). TRNG
// interpolates start -> final linearly, which is what this does. No installed
// image carries more than one movement flag but Cleopatra's (flags IGNORE),
// which nothing shows.
void NGZoomInRect(int32_t step, int32_t frames, float *x, float *y, float *w, float *h) {
	// PreparaEffetti (1.3.0.7 0x1005d0a5, 2015 build 0x10053ece, 1.2.2.6 0x10049bb0): start size =
	// size / 10, start corner = centre - start size / 2, then equal steps of all four.
	if (frames <= 0 || step >= frames)
		return;
	const float scale = 0.1F + 0.9F * (float)(step < 0 ? 0 : step) / (float)frames;
	*x += *w * (1.0F - scale) / 2.0F;
	*y += *h * (1.0F - scale) / 2.0F;
	*w *= scale;
	*h *= scale;
}

static void NGApplyImageEntryEffect(const NG_IMAGE_COMMAND *img, int32_t elapsed,
                                    float *x, float *y, float *w, float *h, uint32_t *alpha) {
	if (!(img->flags & IF_EFFECT_ANY)) {
		return;
	}
	const int32_t frames = img->effect_time > 0 ? img->effect_time : 1;
	if (elapsed >= frames) {
		return;
	}
	const float t = elapsed <= 0 ? 0.0F : (float)elapsed / (float)frames;   // 0 -> 1
	const float remaining = 1.0F - t;

	if (img->flags & IF_EFFECT_CROSS_FADE) {
		*alpha = (uint32_t)(255.0F * t);
	} else if (img->flags & IF_EFFECT_FROM_RIGHT) {
		*x += (((float)phd_winxmax + 1.0F) - *x) * remaining;
	} else if (img->flags & IF_EFFECT_FROM_LEFT) {
		*x -= (*x - ((float)phd_winxmin - *w)) * remaining;
	} else if (img->flags & IF_EFFECT_FROM_BOTTOM) {
		*y += (((float)phd_winymax + 1.0F) - *y) * remaining;
	} else if (img->flags & IF_EFFECT_FROM_TOP) {
		*y -= (*y - ((float)phd_winymin - *h)) * remaining;
	} else if (img->flags & IF_EFFECT_ZOOM) {
		NGZoomInRect(elapsed, frames, x, y, w, h);
	}
}

// Is TRNG's pop-up shown this frame? MostraMieiOggetti's test, by the flags of
// FindSkipPhase (1.3.0.7 0x100c0d03):
//   SKIP_GRAY_SCREEN - TestGrayScreen 0x4BF2A0 = InventoryActive (inventory, pause,
//     Load / Save list), which TRNG's diary raises as well (log 1009);
//   SKIP_FIXED_CAMERA - ModeCameraNow 0x7FE724 == 1 = camera.old_type == FIXED_CAMERA,
//     unless the Image= has IF_OVER_FIXED_CAMERA;
//   SKIP_FLY_CAMERA - TestFlybyInProgress 0x4BF5BC = bUseSpotCam, unless IF_OVER_FLYBY.
// The death screen is the port's own (S_Death clears the pop-up anyway).
// SKIP_NO_VIEW_OGGETTI is raised by the level-loading screen (1.3.1.0 Patch_58),
// where the port draws no game frame at all.
//
// IF_OVER_FIXED_CAMERA is a DELIBERATE DEVIATION from the build our games ship:
// 1.3.0.7's MostraMieiOggetti returns at its head under a fixed camera
// (0x100c0e77: `and eax, 1` -> the end), so every pop-up is hidden there and the
// flag is dead - Movement At The Monastery's image 54, opened together with a
// five-second fixed camera and cleared a second after it, is never seen in it.
// The manual ("By default the images will be hidden when there is a fixed
// camera", the flag to show them), 1.2.2.6 and 1.3.1.0 all honour the flag, and
// every pop-up that fires in an installed game carries it. The same choice as
// WTF_OVER_FIXCAMERA (log 1008).
static const char *NGPopupHiddenBy(const NG_IMAGE_COMMAND *img) {
	if (InventoryActive || DeathMenuActive || NGDiaryIsOpen()) {
		return "a grey screen (inventory / pause / Load-Save / diary / death)";
	}
	if (camera.old_type == FIXED_CAMERA && !(img->flags & IF_OVER_FIXED_CAMERA)) {
		return "a fixed camera (no IF_OVER_FIXED_CAMERA)";
	}
	if (bUseSpotCam && !(img->flags & IF_OVER_FLYBY)) {
		return "a flyby (no IF_OVER_FLYBY)";
	}
	return NULL;
}

static bool NGPopupShownNow(const NG_IMAGE_COMMAND *img) {
	const char *hidden_by = NGPopupHiddenBy(img);
	// T4P_DEBUG_POPUP_IMAGE_TRACE: one line each time the pop-up starts or stops
	// being shown, with the camera state that decided it.
	if (PopupTraceEnabled()) {
		static const char *last = "";
		static int16_t last_image = -1;
		if (hidden_by != last || last_image != ng_popup.image_command_id) {
			fprintf(stderr, "POPUP: image %d %s%s - counter %u, entry step %d/%d, fixed camera %d, flyby %d (frame %u)\n",
			        (int32_t)ng_popup.image_command_id, hidden_by ? "hidden by " : "shown",
			        hidden_by ? hidden_by : "", (uint32_t)ng_popup.counter, ng_popup.effect_step,
			        ng_popup.effect_active ? ng_popup.effect_frames : 0,
			        camera.old_type == FIXED_CAMERA ? 1 : 0, bUseSpotCam ? 1 : 0, (uint32_t)GlobalCounter);
			fflush(stderr);
			last = hidden_by;
			last_image = ng_popup.image_command_id;
		}
	}
	return hidden_by == NULL;
}

// MostraMieiOggetti's pop-up block (1.3.0.7 0x100c15b8), once per frame from
// DrawGameInfo - OUTSIDE the HUD gate, which hid every pop-up in a flyby and
// whenever Lara's control was taken (log 1014). While the pop-up is not shown
// NEITHER its time NOR its entry effect runs: TRNG counts SHOWN frames. A shown
// frame first spends one frame of the time (only once the entry effect is over;
// 0xFFFF is "until flipeffect 218"), or one step of the effect, then draws; the
// frame the time reaches 0 is the last drawn. So an image of E seconds with an
// entry effect of T frames is on screen T + 30E frames. The port renders once
// per game frame like the original; the step is taken once per GlobalCounter
// value, so a second render of the same game frame cannot spend it twice.
void NGDrawPopupImage() {
	if (ng_popup.image_command_id < 0) {
		return;
	}
	const NG_IMAGE_COMMAND *img = NGGetImageCommand(ng_popup.image_command_id);
	if (!img) {
		NGResetPopupImage();
		return;
	}
	if (!NGPopupShownNow(img)) {
		return;
	}

	if (ng_popup.last_counted_tick != (uint32_t)GlobalCounter) {
		ng_popup.last_counted_tick = (uint32_t)GlobalCounter;
		if (!ng_popup.effect_active && ng_popup.counter != 0xFFFF) {
			ng_popup.counter--;
		}
		if (ng_popup.effect_active) {
			ng_popup.effect_step++;
			if (ng_popup.effect_step >= ng_popup.effect_frames) {
				ng_popup.effect_active = false;
			}
		}
	}

	const bool last_frame = ng_popup.counter == 0;
	const bool removed = ng_popup.removing;
	if (last_frame) {
		if (PopupTraceEnabled()) {
			fprintf(stderr, "POPUP: image %d %s (frame %u)\n", (int32_t)ng_popup.image_command_id,
			        removed ? "gone (flipeffect 218)" : "time over - last frame", (uint32_t)GlobalCounter);
			fflush(stderr);
		}
		NGResetPopupImage();
	}
	// TRNG draws the frame a flipeffect 218 runs out on, too. Shown one frame
	// late, after a fixed camera or a flyby that hid the pop-up when the 218 ran,
	// that is a flash of a picture the level had already taken away - an error
	// nobody would want, so the port draws nothing on it (log 1014). The frame
	// still ends the pop-up, so a picture opened meanwhile is still refused.
	if (last_frame && removed) {
		return;
	}

	// IF_FULL_SCREEN overrides the rect, as AvviaPopUpImage does.
	int32_t x, y, w, h;
	NGGetImageCommandRect(img, &x, &y, &w, &h);
	float fx = (float)x, fy = (float)y, fw = (float)w, fh = (float)h;
	uint32_t alpha = 255;
	// The step just taken is drawn (TRNG adds the increment before it draws); once
	// the effect is over this leaves the authored rect. A cross fade is nothing for
	// a pop-up (NGShowPopupImage).
	if (!(img->flags & IF_EFFECT_CROSS_FADE)) {
		NGApplyImageEntryEffect(img, ng_popup.effect_step, &fx, &fy, &fw, &fh, &alpha);
	}
	// Through the shared rect drawer, which keeps volumetric fog off the quad; the
	// pop-up's own quad did not. Mists of Avalon (volumetric) drew its crest the
	// same either way (log 1014), so this is no fix of anything seen.
	NGDrawImageFileRect(img->image_file, (int32_t)fx, (int32_t)fy, (int32_t)fw, (int32_t)fh, alpha, NG_IMAGE_OVER_SCENE_Z);
}

void NGDrawCardImage() {
	// TEMP DEBUG (subtitle-color repro): draw an arbitrary texture page
	// full-screen with a pure-white vertex tint, to inspect its RAW baked
	// colors with no vertex-color multiplication in the way. Runs every
	// frame during normal gameplay (unlike NGDrawInventoryBackground's copy
	// of this same hook, which needs the pause menu open).
	if (const char* dbg_tpage = T4P_GETENV("T4P_DEBUG_SHOW_TPAGE_ALWAYS")) {
		TEXTURESTRUCT dtex = {};
		dtex.drawtype = 1;
		dtex.tpage = (uint16_t)atoi(dbg_tpage);
		dtex.u1 = 0.0F; dtex.v1 = 0.0F;
		dtex.u2 = 1.0F; dtex.v2 = 0.0F;
		dtex.u3 = 1.0F; dtex.v3 = 1.0F;
		dtex.u4 = 0.0F; dtex.v4 = 1.0F;
		float dz = 5000.0F;
		float drhw = f_mpersp / dz * f_moneopersp;
		GFXTLVERTEX* dv = MyVertexBuffer;
		dv[0].sx = (float)phd_winxmin; dv[0].sy = (float)phd_winymin;
		dv[1].sx = float(phd_winxmax + 1); dv[1].sy = (float)phd_winymin;
		dv[2].sx = float(phd_winxmax + 1); dv[2].sy = float(phd_winymax + 1);
		dv[3].sx = (float)phd_winxmin; dv[3].sy = float(phd_winymax + 1);
		for (int32_t i = 0; i < 4; i++) {
			dv[i].sz = dz;
			dv[i].rhw = drhw;
			dv[i].color = 0xFFFFFFFF;
			dv[i].specular = 0xFF000000;
		}
		nPolyType = 6;
		clipflags[0] = 0; clipflags[1] = 0; clipflags[2] = 0; clipflags[3] = 0;
		AddQuadSorted(dv, 0, 1, 2, 3, &dtex, 0);
		return;
	}

	if (card_image_command_id < 0) {
		return;
	}

	// Never draw over the pause/inventory/load-save menu (it renders as an
	// overlay on top of the still-running game view) - confirmed via a
	// real screenshot of this bleeding through. Skip silently rather than
	// hiding/expiring so the card just resumes once the menu closes.
	if (InventoryActive) {
		return;
	}

	// Same bleed-through onto S_Death()'s Load Game/Exit to Title screen,
	// which isn't gated by InventoryActive either (see NGDrawMeditationLevelCard).
	if (DeathMenuActive) {
		return;
	}

	if (card_end_frame >= 0 && (int32_t)GlobalCounter >= card_end_frame) {
		NGHideCardImage();
		return;
	}

	const NG_IMAGE_COMMAND* img = NGGetImageCommand(card_image_command_id);
	if (!img) {
		return;
	}

	card_cached_tpage = NGGetImageTexturePage(img->image_file);

	if (card_cached_tpage < 0) {
		return;
	}

	int32_t screen_w = phd_winxmax - phd_winxmin + 1;
	int32_t screen_h = phd_winymax - phd_winymin + 1;

	const float w = card_w * screen_w;
	const float h = card_h * screen_h;
	float x0 = (float)phd_winxmin + card_cx * screen_w - w / 2.0F;
	float y0 = (float)phd_winymin + card_cy * screen_h - h / 2.0F;
	float ew = w, eh = h;

	uint32_t popup_alpha = 255;
	NGApplyImageEntryEffect(img, (int32_t)GlobalCounter - card_start_frame, &x0, &y0, &ew, &eh, &popup_alpha);

	TEXTURESTRUCT tex = {};
	// The reference footage shows this image rendered with a saturating,
	// blown-out glow (its gold lotus outline reads WHITE against the sky, ours
	// reads gold) - the signature of ADDITIVE blending rather than the alpha
	// blending we use. drawtype 2 is BGFX_STATE_BLEND_ADD, 3 is BLEND_ALPHA.
	// Behind a flag until it has been compared against the reference: additive
	// only looks right if the keyed-out background is black, and it would be
	// wrong for a full-screen photographic image.
	// RULED OUT: the reference's "sun-like halo" around the meditation card's
	// Buddha is NOT a blend mode. Additive blending (drawtype 2/6; 3 is
	// BLEND_ALPHA) was tried three ways - additive-only and alpha-then-additive
	// bloom, both with the magenta key zeroed to black so additive could work
	// at all - and none of them produce a halo, because additive can only
	// brighten pixels the texture already has. Pix/Image48.bmp was then read
	// directly: it is the bare gold lotus + Buddha on flat $FF00FF with no glow
	// painted in at all. Whatever draws that halo is a separate effect, not a
	// different way of drawing this quad. Leading candidate: the cluster of
	// ADD_LIGHT_GLOVE AddEffect records (ids 0x46-0x4c, all colour 2, large
	// world displacements forming a ring) - see docs/unimplemented-and-open.md.
	tex.drawtype = 3;
	tex.tpage = (uint16_t)card_cached_tpage;
	tex.u1 = 0.0F; tex.v1 = 0.0F;
	tex.u2 = 1.0F; tex.v2 = 0.0F;
	tex.u3 = 1.0F; tex.v3 = 1.0F;
	tex.u4 = 0.0F; tex.v4 = 1.0F;

	// Near the top of the sorted draw list (see NGDrawInventoryBackground's
	// depth comment for why the actual value, not insertion order, decides
	// this) - unlike that full-screen backdrop this popup must paint ON TOP
	// of the normal 3D gameplay view, so it needs a depth comfortably
	// closer than ordinary world geometry.
	float z = NG_IMAGE_OVER_SCENE_Z;
	float rhw = f_mpersp / z * f_moneopersp;

	GFXTLVERTEX* v = MyVertexBuffer;
	v[0].sx = x0;      v[0].sy = y0;
	v[1].sx = x0 + ew; v[1].sy = y0;
	v[2].sx = x0 + ew; v[2].sy = y0 + eh;
	v[3].sx = x0;      v[3].sy = y0 + eh;

	for (int32_t i = 0; i < 4; i++) {
		v[i].sz = z;
		v[i].rhw = rhw;
		v[i].color = (popup_alpha << 24) | 0x00FFFFFF;
		v[i].specular = 0xFF000000;
	}

	nPolyType = 6;
	clipflags[0] = 0;
	clipflags[1] = 0;
	clipflags[2] = 0;
	clipflags[3] = 0;

	AddQuadSorted(v, 0, 1, 2, 3, &tex, 0);
}

// The image's authored rect, in pixels. IF_FULL_SCREEN overrides all four - the
// manual says so explicitly ("XPosition, YPosition, SizeX, SizeX will be
// ignored, so fill them with four IGNORE values"), and a level that does exactly
// that would otherwise be drawn at 65535/1000 of the screen.
static void NGGetImageCommandRect(const NG_IMAGE_COMMAND *img, int32_t *out_x, int32_t *out_y, int32_t *out_w, int32_t *out_h) {
	const int32_t screen_w = phd_winxmax - phd_winxmin + 1;
	const int32_t screen_h = phd_winymax - phd_winymin + 1;

	if (img->flags & IF_FULL_SCREEN) {
		*out_x = phd_winxmin;
		*out_y = phd_winymin;
		*out_w = screen_w;
		*out_h = screen_h;
		return;
	}

	*out_x = phd_winxmin + (int32_t)img->x_position * screen_w / 1000;
	*out_y = phd_winymin + (int32_t)img->y_position * screen_h / 1000;
	*out_w = (int32_t)img->size_x * screen_w / 1000;
	*out_h = (int32_t)img->size_y * screen_h / 1000;
}

// The frozen colour game view a modal image sits on. Movement At The Monastery's
// intro screens only cover the lower two thirds (y=350, h=650 of 1000), so what
// is behind them is not cosmetic - it is a third of the picture.
//
// newinv.cpp's inventory loop builds its background with this same sequence; the
// comments there explain why BOTH flushes are required and why the depth-only
// clear belongs on a marker AFTER the world rather than on the world's own
// flush. Kept as a separate copy rather than shared with that function because
// the ring inventory is settled and is not to be disturbed.
static void NGDrawFrozenGameScene() {
	CalcLaraMatrices(0);
	phd_PushUnitMatrix();
	CalcLaraMatrices(1);
	phd_PopMatrix();
	DrawRooms(camera.pos.room_number);

	AddBGFXDrawCommand(false, false);
	SortPolyList(SortCount, SortList);
	AddBGFXSortList(false);
	AddBGFXDrawCommand(false, true);
	InitialiseSortList();
}

// GestioneOverlapImage (1.3.0.7 0x1007cfdc; 1.3.1.0 Tomb_NextGeneration.cpp 43173), brought into
// line with it in log 1212, when the InputBox - which is this routine with a box on top - was
// built:
//  * IF_EFFECT_CROSS_FADE is the SCREEN's fade, not the picture's: NGCrossFadeImageStart has
//    darkened the screen before the picture opens, the screen lightens on it, and at its end it
//    darkens again (a step of 22 a frame) and lightens on the game. Nothing counts and no key is
//    taken while a fade runs. Movement At The Monastery's images 1-8 are such pictures; the
//    port faded the picture in over EffectTime, 0 there, so it simply appeared.
//  * the track needs IF_PLAY_AUDIO_TRACK; while the picture is up the game's music and sounds
//    are off, and with the picture the track ends and the music goes on (Easter Gardens' image
//    3: the port played the track over the music and left it playing).
//  * the display time starts when a movement effect has brought the picture to its place.
//  * the InputBox's picture always covers the screen; its rectangle is the typed text's.
static void NGRunModalImage(int16_t image_command_id, int32_t seconds, bool input_box) {
	const NG_IMAGE_COMMAND *img = NGGetImageCommand(image_command_id);
	if (!img) {
		NGLog(NG_LOG_TYPE_ERROR, "NGShowBlockingImage: no Image= command %d", (int32_t)image_command_id);
		return;
	}

	// Resolved before the loop: a failed load must not spin a modal loop over a
	// blank screen.
	if (NGGetImageTexturePage(img->image_file) < 0) {
		NGLog(NG_LOG_TYPE_ERROR, "NGShowBlockingImage: image%u.bmp for command %d could not be loaded",
		      img->image_file, (int32_t)image_command_id);
		return;
	}

	if (input_box && !NGInputBoxOpen())
		return;

	const bool cross_fade = (img->flags & IF_EFFECT_CROSS_FADE) != 0;
	const bool own_track = (img->flags & IF_PLAY_AUDIO_TRACK) != 0;
	NGSuspendedMusic game_music{};
	if (own_track) {
		S_NGMusicSuspend(&game_music, NG_MUSIC_BOTH_CHANNELS);
		if (img->audio_track != 0xffff && IsUsingNewAudioSystem())   // 0x100c7c10: no bass.dll, no track
			S_CDPlayExt((uint8_t)img->audio_track, 1, (img->flags & IF_LOOP_AUDIO_TRACK) != 0, false);
	}

	const int32_t duration_frames = seconds > 0 ? seconds * NG_TICKS_PER_SECOND : -1;
	bool allow_dismiss = (img->flags & IF_QUIT_ESCAPE) != 0;

	if (duration_frames < 0 && !allow_dismiss && !input_box) {
		// Neither exit exists, so the author has written a screen the player can
		// never leave. Take the key anyway rather than hang the game, and say so.
		NGLog(NG_LOG_TYPE_ERROR, "NGShowBlockingImage: Image= command %d has no display time and no IF_QUIT_ESCAPE - accepting Escape anyway to avoid a hang",
		      (int32_t)image_command_id);
		allow_dismiss = true;
	}

	// Headless testing needs a way out: T4P_DEBUG_EXIT_AFTER lives in the
	// gameflow loop, which this blocks, so a run that opens a modal image would
	// otherwise never terminate on its own.
	int32_t auto_dismiss_frames = 0;
	if (const char *dbg = T4P_GETENV("T4P_DEBUG_IMAGE_MODAL_AUTO_DISMISS")) {
		auto_dismiss_frames = atoi(dbg);
	}

	// dbinput is a rising edge, but this level shows two of these screens back to
	// back from one TriggerGroup. Without waiting for a frame with the key
	// released, the press that dismissed the first page is still down when the
	// second opens and skips it instantly - the player sees one screen, not two.
	bool armed = false;
	bool fading_out = false;
	int32_t elapsed = 0;
	int32_t shown = 0;   // frames of the display time
	const bool moves_in = !cross_fade && (img->flags & (IF_EFFECT_ANY & ~IF_EFFECT_CROSS_FADE)) != 0;
	const int32_t effect_frames = !moves_in ? 0 : img->effect_time > 0 ? img->effect_time : 1;

	const bool debug_trace = T4P_GETENV("T4P_DEBUG_POPUP_IMAGE_TRACE") != NULL;
	if (debug_trace) {
		fprintf(stderr, "BLOCKING_IMAGE: enter command=%d file=%u flags=%#06x seconds=%d%s\n",
		        (int32_t)image_command_id, img->image_file, img->flags, seconds, input_box ? " (InputBox)" : "");
		fflush(stderr);
	}

	while (!MainThread.ended) {
		S_InitialisePolyList();
		SetDebounce = true;
		S_UpdateInput();

		NGDrawFrozenGameScene();

		int32_t x, y, w, h;
		NGGetImageCommandRect(img, &x, &y, &w, &h);
		const int32_t screen_w = phd_winxmax - phd_winxmin + 1;
		const int32_t screen_h = phd_winymax - phd_winymin + 1;
		// The InputBox's text goes into the record's rectangle, IF_FULL_SCREEN or not.
		const int32_t text_x = phd_winxmin + (int32_t)(int16_t)img->x_position * screen_w / 1000;
		const int32_t text_y = phd_winymin + (int32_t)(int16_t)img->y_position * screen_h / 1000;
		const int32_t text_w = (int32_t)(int16_t)img->size_x * screen_w / 1000;
		const int32_t text_h = (int32_t)(int16_t)img->size_y * screen_h / 1000;
		if (input_box) {
			x = phd_winxmin;
			y = phd_winymin;
			w = screen_w;
			h = screen_h;
		}
		// The IF_EFFECT_* entry: slide/zoom in over EffectTime frames (log 588),
		// then rest at the authored rect.
		float fx = (float)x, fy = (float)y, fw = (float)w, fh = (float)h;
		uint32_t alpha = 255;
		if (!cross_fade)
			NGApplyImageEntryEffect(img, elapsed, &fx, &fy, &fw, &fh, &alpha);
		if (debug_trace && elapsed <= img->effect_time && (elapsed % 5) == 0) {
			fprintf(stderr, "BLOCKING_IMAGE: frame %d rect (%d,%d %dx%d) alpha %u\n", elapsed, (int32_t)fx, (int32_t)fy, (int32_t)fw, (int32_t)fh, alpha);
			fflush(stderr);
		}
		// A cross-faded picture that leaves some of the screen free stands on black: TRNG
		// keeps the screen as it was when the picture opened, and it was dark then.
		if (cross_fade)
			NGDrawFlatRect(phd_winxmin, phd_winymin, screen_w, screen_h, 0, 255, NG_DIARY_BACKGROUND_Z);
		// The popup path's depth, for the same reason: nearer than any world
		// geometry, so it paints over the scene just drawn. The InputBox's text is
		// drawn on the picture, which then belongs in the text's own pass.
		NGDrawImageFileRect(img->image_file, (int32_t)fx, (int32_t)fy, (int32_t)fw, (int32_t)fh, alpha, NG_IMAGE_OVER_SCENE_Z, input_box);

		int32_t box_result = 0;
		if (input_box && !fading_out)
			box_result = NGInputBoxFrame(text_x, text_y, text_w, text_h);

		// A WINDOWS FONT line with WTF_OVER_IMAGE stays over the picture (log 962).
		NGDrawWTextOverModalScreen(NG_WTEXT_SCREEN_IMAGE);

		S_OutputPolyList();
		camera.number_frames = S_DumpScreen();

		elapsed++;
		const bool fade_runs = cross_fade && ScreenFading;
		if (!fade_runs && elapsed > effect_frames)
			shown++;

		if (!(input & (IN_OPTION | IN_DESELECT))) {
			armed = true;
		}

		bool done = auto_dismiss_frames > 0 && elapsed >= auto_dismiss_frames;
		if (input_box)
			done = done || box_result != 0;
		else if (!fade_runs)
			done = done || (allow_dismiss && armed && (dbinput & (IN_OPTION | IN_DESELECT))) ||
			       (duration_frames >= 0 && shown >= duration_frames);

		if (!cross_fade) {
			if (done)
				break;
			continue;
		}
		// The way out: the screen darkens with the picture (without the box's texts), and the
		// game's own frames lighten it again.
		if (done && !fading_out) {
			SetScreenFadeOut(22, 1);
			fading_out = true;
			if (debug_trace) {
				fprintf(stderr, "BLOCKING_IMAGE: frame %d the screen darkens\n", elapsed);
				fflush(stderr);
			}
		}
		if (fading_out) {
			if (ScreenFadedOut)
				break;
			if (!ScreenFading)
				SetScreenFadeOut(22, 1);   // a fade of the game's that ran until now had refused it
		}
	}

	if (debug_trace) {
		fprintf(stderr, "BLOCKING_IMAGE: exit command=%d after %d frames (%d of its display time)\n", (int32_t)image_command_id, elapsed, shown);
		fflush(stderr);
	}

	if (input_box) {
		NGInputBoxClose();
		TIME_Reset();   // the wait for the keys is no game time (TRNG: TIME_Init)
	}
	if (own_track)
		S_NGMusicResume(&game_music, 1, img->audio_track);   // the speech too (log 1235)

	// Swallow the dismissing press so it cannot also act on the game, or skip the
	// next modal image, the moment this one closes.
	input = IN_NONE;
	dbinput = 0;
}

void NGShowBlockingImage(int16_t image_command_id, int32_t seconds) {
	NGRunModalImage(image_command_id, seconds, false);
}

void NGShowInputBoxImage(int16_t image_command_id) {
	NGRunModalImage(image_command_id, 0, true);
}

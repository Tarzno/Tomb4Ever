#include "../../tomb4/pch.h"

#include "trng_savegame_shot.h"
#include "trng.h"
#include "trng_savegame.h"   // NGChunkWords (log 1098)
#include "trng_script_parser.h"

#include "../../specific/bgfx.h"
#include "../../specific/platform.h"
#include "../../specific/3dmath.h"
#include "../../specific/trng_background.h"

#include <vector>

// TRNG's `Customize=CUST_INNER_SCREENSHOT`: the picture stored inside each
// savegame, shown by a `SavegamePanel=` for the selected slot.
//
// WHERE IT IS STORED, and why. The image rides in the savegame's NG block as
// T4Plus private chunk 0x8460, which is the same place this port's other six
// private chunks live. It is NOT the layout the real Windows engine uses -
// TRNG captures through GDI (`GetDIBits`, imported by Tomb_NextGeneration.dll)
// and we did not find its chunk - so a save carrying a picture is not
// interchangeable with the original engine. That was already true of this
// port's saves, and nothing but this engine ever reads them.
//
// Three properties are preserved deliberately:
//  * A save written WITHOUT a picture is byte-identical to what this port wrote
//    before, because the chunk is only emitted when the level asks for one.
//  * Older saves still load: the chunk simply is not there, and the panel shows
//    an empty frame for them.
//  * A build without this code still loads a save that HAS one - the NG chunk
//    walk is self-describing, so an unknown chunk is skipped by its own size.
//
// SIZE. The level chooses it. Mists of Avalon asks for QSF_SIZE_640x480 +
// QSF_TRUE_COLOR, i.e. 640*480*3 = 900 KB per slot, which is the figure the
// TRNG manual itself warns about. We store 24-bit RGB whatever the QSF flags
// say: the 256-colour "compressed" alternative exists purely to save disk on
// 2000s hardware, it is invisible on screen, and honouring it would mean
// inventing a palettiser whose output nothing can check. That is the one
// deliberate deviation here, and it only ever makes the file LARGER than the
// level asked for, never smaller.

namespace {

// QSF_SIZE_ constants, in order (manual, "QSF_ constants"): the flags word's
// low bits index this table.
struct QsfSize { int32_t w, h; };
const QsfSize QSF_SIZES[] = {
	{260, 200},   // 0 QSF_SIZE_260x200
	{320, 240},   // 1 QSF_SIZE_320x240
	{390, 300},   // 2 QSF_SIZE_390x300
	{468, 360},   // 3 QSF_SIZE_468x360
	{520, 400},   // 4 QSF_SIZE_520x400
	{640, 480},   // 5 QSF_SIZE_640x480
};

std::vector<uint8_t> ng_pending_shot;   // RGB24, for the next savegame write
int32_t ng_pending_w = 0;
int32_t ng_pending_h = 0;

int32_t ng_shown_slot = -1;             // slot whose picture is uploaded, or -1
int32_t ng_shown_page = -1;             // its texture page, or -1

// Box-filter the read-back (BGRA8 at render resolution) down to the stored
// size. A plain nearest-neighbour drop aliases badly on a detailed 3D scene at
// a 3:1 reduction, and this is cheap enough - it runs once per save.
void DownscaleToRGB(const uint8_t *src, int32_t src_w, int32_t src_h,
                    uint8_t *dst, int32_t dst_w, int32_t dst_h) {
	for (int32_t y = 0; y < dst_h; y++) {
		const int32_t y0 = (int32_t)((int64_t)y * src_h / dst_h);
		int32_t y1 = (int32_t)((int64_t)(y + 1) * src_h / dst_h);
		if (y1 <= y0) y1 = y0 + 1;

		for (int32_t x = 0; x < dst_w; x++) {
			const int32_t x0 = (int32_t)((int64_t)x * src_w / dst_w);
			int32_t x1 = (int32_t)((int64_t)(x + 1) * src_w / dst_w);
			if (x1 <= x0) x1 = x0 + 1;

			uint32_t r = 0, g = 0, b = 0, n = 0;
			for (int32_t sy = y0; sy < y1 && sy < src_h; sy++) {
				const uint8_t *row = src + ((size_t)sy * src_w) * 4;
				for (int32_t sx = x0; sx < x1 && sx < src_w; sx++) {
					b += row[sx * 4 + 0];
					g += row[sx * 4 + 1];
					r += row[sx * 4 + 2];
					n++;
				}
			}
			if (!n) n = 1;

			uint8_t *out = dst + ((size_t)y * dst_w + x) * 3;
			out[0] = (uint8_t)(r / n);
			out[1] = (uint8_t)(g / n);
			out[2] = (uint8_t)(b / n);
		}
	}
}

// Walk one savegame FILE's NG block looking for chunk 0x8460. Self-contained on
// purpose: the panel reads a slot it is not loading, so none of the engine's
// savegame state may be touched. The framing is the one documented in
// docs/trng_savegame_format.md - the block is found from the END of the file.
bool ReadShotFromFile(const char *path, int32_t *out_w, int32_t *out_h, std::vector<uint8_t> *out_rgb) {
	FILE *file = platform_fopen(path, "rb");
	if (!file) {
		return false;
	}

	bool found = false;

	if (fseek(file, -(int32_t)(sizeof(uint32_t) * 2), SEEK_END) == 0) {
		uint32_t ngle_ident = 0, footer = 0;
		if (fread(&ngle_ident, sizeof(uint32_t), 1, file) == 1 &&
		    fread(&footer, sizeof(uint32_t), 1, file) == 1 &&
		    ngle_ident == 0x454C474E /* "NGLE" */ && footer >= 8) {

			fseek(file, 0, SEEK_END);
			const long file_size = ftell(file);
			const long block_start = file_size - (long)footer;

			if (block_start > 0 && fseek(file, block_start, SEEK_SET) == 0) {
				uint16_t start_sig = 0;
				if (fread(&start_sig, sizeof(uint16_t), 1, file) == 1 && start_sig == 0x474E /* "NG" */) {
					// Chunk sizes are in 16-bit WORDS and count the chunk's own
					// header. Bit 15 of the first word means the real size is
					// ((word & 0x7fff) << 16) | the next word.
					while (!found) {
						const long chunk_start = ftell(file);
						uint16_t size_info = 0;
						if (fread(&size_info, sizeof(uint16_t), 1, file) != 1) break;

						uint32_t size_words = size_info;
						if (size_info & 0x8000) {
							uint16_t low = 0;
							if (fread(&low, sizeof(uint16_t), 1, file) != 1) break;
							size_words = ((uint32_t)(size_info & 0x7fff) << 16) | low;
						}

						uint16_t ident = 0;
						if (fread(&ident, sizeof(uint16_t), 1, file) != 1) break;
						if (ident == 0) break;
						if (size_words < 3) break;

						if (ident == 0x8460) {
							uint16_t w = 0, h = 0;
							if (fread(&w, sizeof(uint16_t), 1, file) == 1 &&
							    fread(&h, sizeof(uint16_t), 1, file) == 1 &&
							    w > 0 && h > 0 && w <= 4096 && h <= 4096) {
								const size_t bytes = (size_t)w * h * 3;
								out_rgb->resize(bytes);
								if (fread(out_rgb->data(), 1, bytes, file) == bytes) {
									*out_w = w;
									*out_h = h;
									found = true;
								}
							}
							break;
						}

						if (fseek(file, chunk_start + (long)NGChunkWords(ident, size_words) * 2, SEEK_SET) != 0) break;
					}
				}
			}
		}
	}

	fclose(file);
	return found;
}

} // namespace

bool NGInnerScreenshotSize(int32_t *out_width, int32_t *out_height) {
	const NG_INNER_SCREENSHOT *shot = NGGetInnerScreenshot();
	if (!shot) {
		return false;
	}

	uint16_t index = shot->flags & QSF_SIZE_MASK;
	if (index >= sizeof(QSF_SIZES) / sizeof(QSF_SIZES[0])) {
		// An out-of-range size index is the level's data, not a parse error;
		// the manual documents six. Take the largest rather than refusing to
		// store anything, and say so once.
		NGLog(NG_LOG_TYPE_ERROR,
		      "CUST_INNER_SCREENSHOT: unknown QSF size index %u - storing 640x480", index);
		index = 5;
	}

	if (out_width) *out_width = QSF_SIZES[index].w;
	if (out_height) *out_height = QSF_SIZES[index].h;
	return true;
}

void NGCaptureInnerScreenshot() {
	NGClearPendingInnerScreenshot();

	int32_t dst_w = 0, dst_h = 0;
	if (!NGInnerScreenshotSize(&dst_w, &dst_h)) {
		return;
	}

	int32_t src_w = 0, src_h = 0;
	const uint8_t *src = BGFXBackbufferGrabPixels(&src_w, &src_h);
	if (!src || src_w <= 0 || src_h <= 0) {
		// Nothing grabbed yet - a save inside the first second of a level. The
		// save is written without a picture rather than stalling on the GPU:
		// an empty frame, not a lost save.
		NGLog(NG_LOG_TYPE_PRINT,
		      "CUST_INNER_SCREENSHOT: no gameplay frame grabbed yet, saving without a picture");
		return;
	}

	ng_pending_shot.resize((size_t)dst_w * dst_h * 3);
	DownscaleToRGB(src, src_w, src_h, ng_pending_shot.data(), dst_w, dst_h);
	ng_pending_w = dst_w;
	ng_pending_h = dst_h;
}

const uint8_t *NGPendingInnerScreenshot(int32_t *out_width, int32_t *out_height) {
	if (ng_pending_shot.empty()) {
		return nullptr;
	}
	if (out_width) *out_width = ng_pending_w;
	if (out_height) *out_height = ng_pending_h;
	return ng_pending_shot.data();
}

void NGClearPendingInnerScreenshot() {
	ng_pending_shot.clear();
	ng_pending_w = 0;
	ng_pending_h = 0;
}

// CONVERT= (log 1292): the picture a savegame FILE holds becomes the one the next write stores. A conversion
// draws no frame, and the picture is the player's moment of saving - without this the converted file had none
// (Mists of Avalon: 820 KB a save down to 52 KB, the load panel's frame empty).
bool NGCarryInnerScreenshotOfFile(const char *path) {
	NGClearPendingInnerScreenshot();
	std::vector<uint8_t> rgb;
	int32_t w = 0, h = 0;
	if (!ReadShotFromFile(path, &w, &h, &rgb) || w <= 0 || h <= 0 || rgb.size() < (size_t)w * h * 3)
		return false;
	ng_pending_shot.swap(rgb);
	ng_pending_w = w;
	ng_pending_h = h;
	return true;
}

bool NGSelectInnerScreenshot(int32_t slot) {
	if (slot == ng_shown_slot) {
		return ng_shown_page >= 0 && NGGetSaveShotTexturePage() >= 0;
	}

	ng_shown_slot = slot;
	ng_shown_page = -1;

	if (slot < 0) {
		return false;
	}

	char name[64];
	snprintf(name, sizeof(name), "savegame.%d", slot);
	const std::string full_path = savegame_dir_path + name;

	int32_t w = 0, h = 0;
	std::vector<uint8_t> rgb;
	const bool read_ok = ReadShotFromFile(full_path.c_str(), &w, &h, &rgb);

	if (T4P_GETENV("T4P_DEBUG_SAVESHOT")) {
		fprintf(stderr, "SAVESHOT: slot %d path=%s read=%d %dx%d bytes=%zu\n",
		        slot, full_path.c_str(), read_ok ? 1 : 0, w, h, rgb.size());
		fflush(stderr);
	}

	if (!read_ok) {
		return false;
	}

	ng_shown_page = NGSetSaveShotPixels(rgb.data(), w, h);

	if (T4P_GETENV("T4P_DEBUG_SAVESHOT")) {
		fprintf(stderr, "SAVESHOT: registered as texture page %d\n", ng_shown_page);
		fflush(stderr);
	}

	return ng_shown_page >= 0;
}

void NGDrawInnerScreenshot(int32_t x, int32_t y, int32_t w, int32_t h, float z) {
	const int32_t tpage = NGGetSaveShotTexturePage();
	if (tpage < 0 || ng_shown_page < 0 || w <= 0 || h <= 0) {
		return;
	}
	NGDrawTexturedRect(tpage, x, y, w, h, 255, z, true);
}

void NGResetInnerScreenshotCache() {
	NGForgetInnerScreenshotSlot();
	NGForgetSaveShotPage();
}

void NGForgetInnerScreenshotSlot() {
	ng_shown_slot = -1;
	ng_shown_page = -1;
}

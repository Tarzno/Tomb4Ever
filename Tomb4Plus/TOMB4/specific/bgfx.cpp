#include "../tomb4/pch.h"
#include <bx/readerwriter.h>
#include "platform.h"
#include "winmain.h"
#include "drawroom.h"
#include "trng_metal_capture.h"
#include "bgfx.h"
#include "function_stubs.h"
#include "texture.h"
#include "polyinsert.h"
#include "../game/gameflow.h"
#include "../game/control.h"
#include "../tomb4/tomb4.h"
#include "../tomb4/mod_config.h"
#include "3dmath.h"
#include "file.h"
#include "../game/trng/trng_extra_state.h"
#include "../game/trng/trng_flep_patches.h"
#include "../game/trng/trng_script_parser.h"
#include "LoadSave.h"
#include "output.h"
#include "png_writer.h"
#include "../game/trng/trng_default_font.h"

// A D3DBLEND value (what FLEP's blending-modes patch pokes into tomb4's
// additive case, log 735) as a bgfx blend factor. The three that read the
// DESTINATION ALPHA are resolved for tomb4's back buffer, which has no alpha
// channel and so reads as 1: SRCALPHASAT's colour factor min(As, 1 - Ad) is 0.
// Ours has one, with other contents, so the factor itself must not be used.
static uint64_t D3DBlendToBgfx(uint8_t d3dblend) {
	switch (d3dblend) {
		case 1: return BGFX_STATE_BLEND_ZERO;
		case 2: return BGFX_STATE_BLEND_ONE;
		case 3: return BGFX_STATE_BLEND_SRC_COLOR;
		case 4: return BGFX_STATE_BLEND_INV_SRC_COLOR;
		case 5: return BGFX_STATE_BLEND_SRC_ALPHA;
		case 6: return BGFX_STATE_BLEND_INV_SRC_ALPHA;
		case 7: return BGFX_STATE_BLEND_ONE;    // DESTALPHA
		case 8: return BGFX_STATE_BLEND_ZERO;   // INVDESTALPHA
		case 9: return BGFX_STATE_BLEND_DST_COLOR;
		case 10: return BGFX_STATE_BLEND_INV_DST_COLOR;
		case 11: return BGFX_STATE_BLEND_ZERO;  // SRCALPHASAT
	}
	return BGFX_STATE_BLEND_ONE;
}

// DrawSortList's second pass (0x47EF8C): the blended types. Stock 2, 3, 6, 7
// (5 was already here in this codebase); FLEP's patch adds its own, of which
// only those with usable blend factors are drawn.
static bool IsBlendedPassDrawtype(int32_t drawtype) {
	if (drawtype == 2 || drawtype == 3 || drawtype == 5 || drawtype == 6 || drawtype == 7)
		return true;
	if (drawtype < 0 || drawtype > 15 || !((NGFlepExePatches()->blend_pass2_mask >> drawtype) & 1))
		return false;
	uint8_t src, dst;
	if (NGFlepBlendFactors(drawtype, &src, &dst))
		return true;
	NGFlepReportUndrawnType(drawtype);
	return false;
}
#include <unistd.h>
#include <algorithm>
#include <atomic>
#include <vector>

uint32_t bgfx_clear_col = 0x00000000;
bool bgfx_sort_unfogged = false;
// AddBGFXSortList's current batch is of SORT_POLYTYPE_FOGGED faces.
static bool sort_batch_fogged = false;

enum BGFXFogParameters {
	BGFX_FOG_START_PARAMETER = 0,
	BGFX_FOG_END_PARAMETER,
	BGFX_FOG_PLACEHOLDER_1_PARAMETER,
	BGFX_FOG_PLACEHOLDER_2_PARAMETER,
	BGFX_FOG_PARAMETER_COUNT
};

float bgfx_fog_color[4];
float bgfx_volumetric_fog_color[4];
float bgfx_fog_parameters[BGFX_FOG_PARAMETER_COUNT];

bgfx::ProgramHandle m_outputVTLTexProgram = BGFX_INVALID_HANDLE;
// tomb4's bump mapping: the bucket program with the bump page multiplied in
// (shaders/fs_vtl_tex_bump.sc has the exe's two passes).
bgfx::ProgramHandle m_outputVTLTexBumpProgram = BGFX_INVALID_HANDLE;   // the exe's two passes, or FLEP's DOT3 form of them (log 1322)
bgfx::UniformHandle s_texBump = BGFX_INVALID_HANDLE;
bgfx::ProgramHandle m_outputVTLTexAlphaClippedProgram = BGFX_INVALID_HANDLE;
bgfx::ProgramHandle m_outputVTLTexAlphaBlendedProgram = BGFX_INVALID_HANDLE;
bgfx::ProgramHandle m_outputVTLAlphaProgram = BGFX_INVALID_HANDLE;
// The MonoScreen backdrop in greyscale (see NGDrawMonoSceneBackdrop).
bgfx::ProgramHandle m_outputVTLTexMonoProgram = BGFX_INVALID_HANDLE;
bool bgfx_monoscreen_greyscale = false;
// The same with TRNG's colour effects (shaders/fs_vtl_tex_scene_bits.sc, log 1216).
static bgfx::ProgramHandle m_outputVTLTexSceneBitsProgram = BGFX_INVALID_HANDLE;
static bgfx::UniformHandle u_sceneBitsOfZero = BGFX_INVALID_HANDLE;
static bgfx::UniformHandle u_sceneBitsOfOne = BGFX_INVALID_HANDLE;
BGFXSceneBits bgfx_monoscreen_bits;

bgfx::UniformHandle s_texColor;
bgfx::VertexLayout ms_outputBucketVertexLayout;

bgfx::UniformHandle u_fogColor;
bgfx::UniformHandle u_volumetricFogColor;
bgfx::UniformHandle u_fogParameters;

uint32_t total_sort_verts_in_current_buffer = 0;
uint32_t first_bucket_command_idx = 0;
uint32_t last_bucket_command_idx = 0;
uint32_t NGDebugBucketCount() { return last_bucket_command_idx; }
uint32_t last_sort_command_idx = 0;
uint32_t last_sort_vertex_buffer_idx = 0;
uint32_t last_sort_vertex_buffer_offset = 0;

GFXTLBUMPVERTEX *sort_buffer_vertex_buffer = nullptr;

// Vertices written into each sort buffer this frame (high-water mark), so the
// upload sends what was used and not the whole 64 x 12288-vertex pool.
static uint32_t sort_buffer_used_verts[MAX_SORT_BUFFERS];
bgfx::DynamicVertexBufferHandle sort_buffer_vertex_handle[MAX_SORT_BUFFERS];

bgfx::TextureHandle ng_ttf_atlas_texture[NG_TTF_ATLAS_SLOTS] = {
	BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE,
	BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE,
	BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE,
	BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE,
	BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE,
	BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE,
	BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE,
};
static_assert(NG_TTF_ATLAS_SLOTS == 28, "ng_ttf_atlas_texture: one BGFX_INVALID_HANDLE per slot, or a slot starts as texture 0");
static_assert(NG_TTF_ATLAS_TPAGE - (NG_TTF_ATLAS_SLOTS - 1) > NG_MONOSCREEN_TPAGE, "TTF atlas slot range collides with the MonoScreen sentinel");

// MonoScreen offscreen scene capture - the frozen game frame blitted behind the
// ring inventory / pause / load-save menus. Colour attachment is sampleable via
// NG_MONOSCREEN_TPAGE. Created lazily and rebuilt if the render resolution
// changes. `mono_scene_captured` gates the blit so nothing samples an uncleared
// texture before the first capture.
bgfx::TextureHandle ng_monoscreen_texture = BGFX_INVALID_HANDLE;
static bgfx::TextureHandle mono_scene_depth = BGFX_INVALID_HANDLE;
static bgfx::FrameBufferHandle mono_scene_fb = BGFX_INVALID_HANDLE;
static uint32_t mono_scene_width = 0;
static uint32_t mono_scene_height = 0;
static bool mono_scene_captured = false;

static uint32_t bgfx_frame_number = 0;

// The framebuffer that newly-created draw commands render into. Backbuffer
// (BGFX_INVALID_HANDLE) for every normal frame; set to the scene FB only while
// the world is being captured. See BGFXSetCommandTargetFramebuffer.
static bgfx::FrameBufferHandle bgfx_cmd_target_fb = BGFX_INVALID_HANDLE;

BGFXSortDrawCommand *sort_draw_commands = nullptr;
BGFXDrawCommand draw_commands[MAX_DRAW_COMMANDS];

size_t current_draw_commands = 0;

// draw.cpp/output.cpp: the item index currently inside DrawAnimatingItem/
// DrawItem, -1 otherwise. Reused here (not re-derived) to gate the BUCKET/
// BUCKETSUBMIT traces below onto the same watched item as the existing
// PRETRANS/LOCALBOUNDS/CLIPWIN/PUTPOLY family (T4P_DEBUG_OBJBOUNDS_ITEM /
// T4P_DEBUG_WATCH_ITEM).
extern int32_t g_t4p_debug_watch_item;

// TEMP DEBUG (TRBiohazard cage repro, log 431): bucket indices FindBGFXBucket
// handed out while g_t4p_debug_watch_item was active this frame, so the
// consuming loop in RenderBGFXDrawLists can report whether each one was ever
// actually reached by a draw command's [current_bucket_idx, last_idx) range.
static int32_t g_t4p_dbg_watched_bucket_indices[32];
static int32_t g_t4p_dbg_watched_bucket_count = 0;

void SetupOutputBucketVertexLayout() {
	ms_outputBucketVertexLayout
	.begin()
	.add(bgfx::Attrib::Position, 4, bgfx::AttribType::Float)
	.add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
	.add(bgfx::Attrib::Color1, 4, bgfx::AttribType::Uint8, true)
	.add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
	.add(bgfx::Attrib::TexCoord1, 2, bgfx::AttribType::Float)
	.end();
}

static const bgfx::Memory* loadMem(const char* _filePath) {
	FILE* fin = platform_fopen(_filePath, "rb");

	if (fin == nullptr) {
		printf("%s not found\n", _filePath);
		fflush(stdout);
		return NULL;
	}

	if (fseek(fin, 0, SEEK_END) != 0) {
	}

	int32_t file_size = ftell(fin);
	if (file_size == -1) {
	}

	uint32_t size = file_size;
	const bgfx::Memory* mem = bgfx::alloc(size + 1);

	rewind(fin);

	size_t read_amount = fread(mem->data, 1, size, fin);
	if (read_amount != size) {
		Log(0, "Failed to read BGFX data.");
	}

	fclose(fin);

	mem->data[mem->size - 1] = '\0';

	return mem;
}

bgfx::ShaderHandle loadShader(const char* _name) {
	char filePath[512];

	const char* shaderPath = "???";

	switch (bgfx::getRendererType()) {
		case bgfx::RendererType::Noop:
		case bgfx::RendererType::Direct3D11:
		case bgfx::RendererType::Direct3D12:
			shaderPath = "shaders/dx11/";
			break;
		case bgfx::RendererType::Agc:
		case bgfx::RendererType::Gnm:
			shaderPath = "shaders/pssl/";
			break;
		case bgfx::RendererType::Metal:
			shaderPath = "shaders/metal/";
			break;
		case bgfx::RendererType::Nvn:
			shaderPath = "shaders/nvn/";
			break;
		case bgfx::RendererType::OpenGL:
			shaderPath = "shaders/glsl/";
			break;
		case bgfx::RendererType::OpenGLES:
			shaderPath = "shaders/essl/";
			break;
		case bgfx::RendererType::Vulkan:
			shaderPath = "shaders/spirv/";
			break;

		case bgfx::RendererType::Count:
			BX_ASSERT(false, "You should not be here!");
			break;
	}

	bx::strCopy(filePath, BX_COUNTOF(filePath), shaderPath);
	bx::strCat(filePath, BX_COUNTOF(filePath), _name);
	bx::strCat(filePath, BX_COUNTOF(filePath), ".bin");

	const bgfx::Memory *shader_memory = loadMem(filePath);
	if (shader_memory) {
		bgfx::ShaderHandle handle = bgfx::createShader(shader_memory);
		bgfx::setName(handle, _name);

		return handle;
	} else {
		platform_fatal_error("Failed to load shader at path: '%s'", filePath);
	}

	return BGFX_INVALID_HANDLE;
}

bgfx::ProgramHandle loadProgram(const char* _vsName, const char* _fsName) {
	bgfx::ShaderHandle vsh = loadShader(_vsName);
	bgfx::ShaderHandle fsh = BGFX_INVALID_HANDLE;
	if (NULL != _fsName) {
		fsh = loadShader(_fsName);
	}

	return bgfx::createProgram(vsh, fsh, true);
}


// bgfx callback. Installed for ONE reason: `bgfx::requestScreenShot` is the only
// way to get the real back buffer - the frame the player is actually looking at
// - onto the CPU, and by default bgfx's own callback writes it to a FILE. TRNG's
// Customize=CUST_INNER_SCREENSHOT needs those pixels in memory.
//
// Everything else here reproduces what the default callback did, so installing
// it changes nothing else: a fatal error still aborts, traces still go to
// stderr, and a screenshot requested with a real path is still written as a TGA
// (that is what T4P_DEBUG_SCREENSHOT* rely on, and they are how several of this
// port's visual bugs were found).
namespace {

// bgfx takes ONE request for the window in a frame and drops a second without a word (log 1215),
// so a frame's wishes are collected and sent together, as the "path" '@', 'G' for the grab into
// memory, 'L' for the light meter ('-' for neither), then the file's name if there is one.
struct {
	bool grab = false;
	bool light = false;
	std::string file;
} shot_wanted;

void SendShotRequest() {
	if (!shot_wanted.grab && !shot_wanted.light && shot_wanted.file.empty())
		return;
	const std::string path = std::string("@") + (shot_wanted.grab ? 'G' : '-') + (shot_wanted.light ? 'L' : '-') + shot_wanted.file;
	bgfx::requestScreenShot(BGFX_INVALID_HANDLE, path.c_str());
	shot_wanted = {};
}

std::vector<uint8_t> backbuffer_shot_pixels;   // BGRA8, tightly packed
uint32_t backbuffer_shot_width = 0;
uint32_t backbuffer_shot_height = 0;
bool backbuffer_shot_valid = false;
bool backbuffer_shot_pending = false;

// Set by the game's thread, read by the one that renders, and back.
std::atomic<uint64_t> light_meter_covered(0);
std::atomic<int32_t> light_meter_value(-1);
std::atomic<bool> light_meter_pending(false);

// CalcolaLuminosita, TRNG 1.3.0.7 0x100c8290.
int32_t MeasureLight(uint32_t width, uint32_t height, uint32_t pitch, const uint8_t *data, bool yflip, uint64_t covered) {
	const uint32_t zone_w = width >> 2, zone_h = height >> 2;
	uint32_t total = 0, count = 0;
	for (uint32_t x = 0; x < 8; x++) {
		for (uint32_t y = 0; y < 8; y++) {
			if (covered >> (x * 8 + y) & 1)
				continue;
			const uint32_t px = ((width - zone_w) >> 1) + x * (zone_w >> 3), py = ((height - zone_h) >> 1) + y * (zone_h >> 3);
			const uint8_t *p = data + (size_t)(yflip ? height - 1 - py : py) * pitch + (size_t)px * 4;
			total += std::max(p[0], std::max(p[1], p[2]));
			count++;
		}
	}
	return count ? (int32_t)(total / count) : 0;
}

void WriteTga(const char *path, uint32_t width, uint32_t height, uint32_t pitch,
              const void *data, bool yflip) {
	FILE *file = fopen(path, "wb");
	if (!file) {
		return;
	}

	uint8_t header[18] = {};
	header[2]  = 2;                                  // uncompressed true-colour
	header[12] = (uint8_t)(width & 0xff);
	header[13] = (uint8_t)((width >> 8) & 0xff);
	header[14] = (uint8_t)(height & 0xff);
	header[15] = (uint8_t)((height >> 8) & 0xff);
	header[16] = 32;                                 // bits per pixel
	header[17] = 0x20;                               // origin top-left
	fwrite(header, 1, sizeof(header), file);

	// The backbuffer's alpha is not what the player sees - the window ignores
	// it - and some levels leave it near 0 almost everywhere (Easter Gardens:
	// 85% of pixels, log 675), so a viewer compositing the TGA over white showed
	// a bleached scene. Write every pixel opaque.
	const uint8_t *src = (const uint8_t *)data;
	std::vector<uint8_t> line((size_t)width * 4);
	for (uint32_t y = 0; y < height; y++) {
		const uint32_t row = yflip ? (height - 1 - y) : y;
		memcpy(line.data(), src + (size_t)row * pitch, line.size());
		for (size_t i = 3; i < line.size(); i += 4)
			line[i] = 0xff;
		fwrite(line.data(), 1, line.size(), file);
	}

	fclose(file);
}

struct T4PBgfxCallback : public bgfx::CallbackI {
	virtual ~T4PBgfxCallback() {}

	void fatal(const char *_filePath, uint16_t _line, bgfx::Fatal::Enum _code, const char *_str) override {
		if (bgfx::Fatal::DebugCheck == _code) {
			bx::debugBreak();
			return;
		}
		fprintf(stderr, "BGFX FATAL %s(%d): 0x%08x: %s\n", _filePath, _line, (uint32_t)_code, _str);
		fflush(stderr);
		abort();
	}

	void traceVargs(const char *_filePath, uint16_t _line, const char *_format, va_list _argList) override {
		char tmp[2048];
		vsnprintf(tmp, sizeof(tmp), _format, _argList);
		fprintf(stderr, "BGFX %s(%d): %s", _filePath, _line, tmp);
	}

	void profilerBegin(const char *, uint32_t, const char *, uint16_t) override {}
	void profilerBeginLiteral(const char *, uint32_t, const char *, uint16_t) override {}
	void profilerEnd() override {}

	uint32_t cacheReadSize(uint64_t) override { return 0; }
	bool cacheRead(uint64_t, void *, uint32_t) override { return false; }
	void cacheWrite(uint64_t, const void *, uint32_t) override {}

	void screenShot(const char *_filePath, uint32_t _width, uint32_t _height, uint32_t _pitch,
	                bgfx::TextureFormat::Enum /*_format*/, const void *_data, uint32_t /*_size*/,
	                bool _yflip) override {
		if (!_filePath || strlen(_filePath) < 3)
			return;

		if (_filePath[1] == 'G') {
			backbuffer_shot_width = _width;
			backbuffer_shot_height = _height;
			backbuffer_shot_pixels.resize((size_t)_width * _height * 4);
			const uint8_t *src = (const uint8_t *)_data;
			for (uint32_t y = 0; y < _height; y++) {
				const uint32_t row = _yflip ? (_height - 1 - y) : y;
				memcpy(&backbuffer_shot_pixels[(size_t)y * _width * 4],
				       src + (size_t)row * _pitch, (size_t)_width * 4);
			}
			backbuffer_shot_valid = true;
			backbuffer_shot_pending = false;
			if (T4P_GETENV("T4P_DEBUG_SAVESHOT")) {
				fprintf(stderr, "SAVESHOT: frame grabbed, %ux%u, light %d%s\n", _width, _height,
				        MeasureLight(_width, _height, _pitch, src, _yflip, 0), _filePath[2] == 'L' ? ", with the light meter's request" : "");
				fflush(stderr);
			}
		}

		if (_filePath[2] == 'L') {
			light_meter_value = MeasureLight(_width, _height, _pitch, (const uint8_t *)_data, _yflip, light_meter_covered);
			light_meter_pending = false;
		}

		if (!_filePath[3])
			return;
		// The player's screenshot (log 1286) names a .png; the debug hooks name a file without an ending and get a TGA.
		const size_t length = strlen(_filePath + 3);
		if (length > 4 && !strcmp(_filePath + 3 + length - 4, ".png")) {
#ifdef __APPLE__
			const bool written = T4PWritePng(_filePath + 3, _width, _height, _pitch, _data, _yflip);
			Log(1, written ? "Screenshot: %s" : "Screenshot: could not write %s", _filePath + 3);
			return;
#endif
		}
		char path[512];
		snprintf(path, sizeof(path), "%s.tga", _filePath + 3);
		WriteTga(path, _width, _height, _pitch, _data, _yflip);
	}

	void captureBegin(uint32_t, uint32_t, uint32_t, bgfx::TextureFormat::Enum, bool) override {}
	void captureEnd() override {}
	void captureFrame(const void *, uint32_t) override {}
};

T4PBgfxCallback t4p_bgfx_callback;

} // namespace

// The player's screenshot (log 1286): the next frame that is presented, as the player sees it with its bars
// and texts, written as "<level> - <date> <time>.png" into the game's screenshots folder
// (game_data/<game>/screenshots/, beside saves/). One at a time; a second request in the same frame is the same picture.
static std::string player_shot_path;

static std::string ScreenshotFileName() {
	// The level's name as a file name: its own letters, with what a path cannot hold replaced. The script's text is
	// in the Windows code page; its upper half is written as the same letters in UTF-8 (Latin-1), the few that
	// differ (0x80-0x9f) as an apostrophe or an underscore.
	std::string name;
	const char* level = gfGameMode == GF_GAME_MODE_TITLE || gfCurrentLevel == 0 ? "Title" : GetCustomStringForTextID(gfLevelNames[gfCurrentLevel]);
	// A game in another script (DefaultWindowsFont=, log 1324): its letters as they are.
	if (NGGameTextCodePage() != 1252 && level) {
		for (char c : NGGameTextUTF8(level)) {
			if (name.size() >= 160 && ((uint8_t)c & 0xC0) != 0x80)
				break;
			name += (uint8_t)c < 0x20 || strchr("/:\\*?\"<>|", c) ? '_' : c;
		}
		level = "";
	}
	for (const unsigned char* c = (const unsigned char*)(level ? level : ""); *c && name.size() < 80; c++) {
		if (*c < 0x20 || *c == '/' || *c == ':' || *c == '\\' || *c == '*' || *c == '?' || *c == '"' || *c == '<' || *c == '>' || *c == '|')
			name += '_';
		else if (*c < 0x80)
			name += (char)*c;
		else if (*c == 0x91 || *c == 0x92)
			name += '\'';
		else if (*c < 0xa0)
			name += '_';
		else {
			name += (char)(0xc0 | (*c >> 6));
			name += (char)(0x80 | (*c & 0x3f));
		}
	}
	while (!name.empty() && (name.back() == ' ' || name.back() == '.'))
		name.pop_back();
	if (name.empty())
		name = "Level";
	const time_t now = time(nullptr);
	struct tm local;
	localtime_r(&now, &local);
	char stamp[40];
	strftime(stamp, sizeof(stamp), "%Y-%m-%d %H.%M.%S", &local);
	return name + " - " + stamp;
}

void BGFXRequestPlayerScreenshot() {
	if (screenshots_dir_path.empty()) {
		Log(1, "Screenshot: this game has no screenshots folder");
		return;
	}
	// Two pictures in one second get a number, so the second does not take the first one's name.
	std::string base = screenshots_dir_path + ScreenshotFileName();
	std::string path = base + ".png";
	for (int n = 2; n < 100 && access(path.c_str(), F_OK) == 0; n++)
		path = base + " (" + std::to_string(n) + ").png";
	player_shot_path = path;
}

void BGFXRequestBackbufferGrab() {
	if (backbuffer_shot_pending) {
		return;
	}
	backbuffer_shot_pending = true;
	shot_wanted.grab = true;
}

bool BGFXBackbufferGrabPending() {
	return backbuffer_shot_pending;
}

void BGFXRequestLightMeter(uint64_t covered_points) {
	if (light_meter_pending)
		return;
	light_meter_covered = covered_points;
	light_meter_pending = true;
	shot_wanted.light = true;
}

int32_t BGFXLightMeterValue() {
	return light_meter_value;
}

void BGFXResetLightMeter() {
	light_meter_value = -1;
}

const uint8_t *BGFXBackbufferGrabPixels(int32_t *out_width, int32_t *out_height) {
	if (!backbuffer_shot_valid) {
		return nullptr;
	}
	if (out_width) *out_width = (int32_t)backbuffer_shot_width;
	if (out_height) *out_height = (int32_t)backbuffer_shot_height;
	return backbuffer_shot_pixels.data();
}

// The thread this gets called from becomes the API thread.
void InitializeBGFX() {
#ifndef __APPLE__
	// On macOS the main thread claims the render-thread role instead
	// (see winmain.cpp): Metal must render/present on the main thread.
	bgfx::renderFrame();
#endif

	bgfx::Init init;
#ifdef __APPLE__
	init.type = bgfx::RendererType::Metal;
#else
	init.type = bgfx::RendererType::OpenGL;
#endif
	init.vendorId = BGFX_PCI_ID_NONE;
	init.callback = &t4p_bgfx_callback;
	init.platformData.nwh = SDLGetNativeWindowHandle(sdl_window);
	init.platformData.ndt = SDLGetNativeDisplayHandle(sdl_window);
	init.resolution.width = App.dx.dwRenderWidth;
	init.resolution.height = App.dx.dwRenderHeight;
	init.resolution.reset = BGFX_RESET_VSYNC | BGFX_RESET_MSAA_X16;
	fprintf(stderr, "InitializeBGFX: nwh=%p ndt=%p resolution=%ux%u\n",
	        init.platformData.nwh, init.platformData.ndt,
	        init.resolution.width, init.resolution.height);
	fflush(stderr);
	if (!bgfx::init(init)) {
		platform_fatal_error("Could not create BGFX API context!");
	}
	fprintf(stderr, "InitializeBGFX: renderer=%s\n", bgfx::getRendererName(bgfx::getRendererType()));
	fflush(stderr);

	//bgfx::setDebug(BGFX_DEBUG_TEXT | BGFX_DEBUG_STATS);
	bgfx::setViewClear(0, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, bgfx_clear_col, 1.0f, 0);
	bgfx::setViewMode(0, bgfx::ViewMode::Sequential);

	SetupOutputBucketVertexLayout();
	for (int32_t i = 0; i < MAX_BUCKETS; i++) {
		TEXTUREBUCKET *bucket = &Bucket[i];
		bucket->handle = bgfx::createDynamicVertexBuffer(BUCKET_VERT_COUNT, ms_outputBucketVertexLayout);
	}

	sort_draw_commands = (BGFXSortDrawCommand *)SYSTEM_MALLOC(MAX_SORT_DRAW_COMMANDS * sizeof(BGFXSortDrawCommand));
	sort_buffer_vertex_buffer = (GFXTLBUMPVERTEX*) SYSTEM_MALLOC(SORT_BUFFER_VERT_COUNT * MAX_SORT_BUFFERS * sizeof(GFXTLBUMPVERTEX));

	for (int32_t i = 0; i < MAX_SORT_BUFFERS; i++) {
		sort_buffer_vertex_handle[i] = bgfx::createDynamicVertexBuffer(SORT_BUFFER_VERT_COUNT, ms_outputBucketVertexLayout);
	}

	u_fogColor = bgfx::createUniform("u_fogColor", bgfx::UniformType::Vec4);
	u_volumetricFogColor = bgfx::createUniform("u_volumetricFogColor", bgfx::UniformType::Vec4);
	u_fogParameters = bgfx::createUniform("u_fogParameters", bgfx::UniformType::Vec4);

	m_outputVTLTexProgram = loadProgram("vs_vtl_tex", "fs_vtl_tex");
	m_outputVTLTexBumpProgram = loadProgram("vs_vtl_tex", NGFlepExePatches()->bump_dot3 ? "fs_vtl_tex_bump_dot3" : "fs_vtl_tex_bump");
	s_texBump = bgfx::createUniform("s_texBump", bgfx::UniformType::Sampler);
	// FLEP "Force bilinear filtering" (log 742): a game can fix the choice.
	if (NGFlepExePatches()->force_filtering < 0 ? App.Filtering : NGFlepExePatches()->force_filtering != 0) {
		m_outputVTLTexAlphaClippedProgram = loadProgram("vs_vtl_tex_alpha_clipped_filter", "fs_vtl_tex_alpha_clipped_filter");
	} else {
		m_outputVTLTexAlphaClippedProgram = loadProgram("vs_vtl_tex_alpha_clipped_point", "fs_vtl_tex_alpha_clipped_point");
	}
	m_outputVTLTexAlphaBlendedProgram = loadProgram("vs_vtl_tex_alpha_blended", "fs_vtl_tex_alpha_blended");
	m_outputVTLAlphaProgram = loadProgram("vs_vtl_alpha", "fs_vtl_alpha");
	m_outputVTLTexMonoProgram = loadProgram("vs_vtl_tex_alpha_clipped_filter", "fs_vtl_tex_mono");
	m_outputVTLTexSceneBitsProgram = loadProgram("vs_vtl_tex_alpha_clipped_filter", "fs_vtl_tex_scene_bits");
	u_sceneBitsOfZero = bgfx::createUniform("u_sceneBitsOfZero", bgfx::UniformType::Vec4);
	u_sceneBitsOfOne = bgfx::createUniform("u_sceneBitsOfOne", bgfx::UniformType::Vec4);
}

void ShutdownBGFX() {
	bgfx::destroy(m_outputVTLTexProgram);
	bgfx::destroy(m_outputVTLTexBumpProgram);
	bgfx::destroy(s_texBump);
	bgfx::destroy(m_outputVTLTexAlphaClippedProgram);
	bgfx::destroy(m_outputVTLTexAlphaBlendedProgram);
	bgfx::destroy(m_outputVTLAlphaProgram);
	bgfx::destroy(m_outputVTLTexMonoProgram);
	bgfx::destroy(m_outputVTLTexSceneBitsProgram);
	bgfx::destroy(u_sceneBitsOfZero);
	bgfx::destroy(u_sceneBitsOfOne);

	bgfx::destroy(u_fogColor);
	bgfx::destroy(u_volumetricFogColor);
	bgfx::destroy(u_fogParameters);

	if (bgfx::isValid(mono_scene_fb)) {
		bgfx::destroy(mono_scene_fb);   // also destroys its attachments
		mono_scene_fb = BGFX_INVALID_HANDLE;
		ng_monoscreen_texture = BGFX_INVALID_HANDLE;
		mono_scene_depth = BGFX_INVALID_HANDLE;
	}

	bgfx::shutdown();

	SYSTEM_FREE(sort_draw_commands);
	SYSTEM_FREE(sort_buffer_vertex_buffer);
}

// Kept for the overlay views RenderBGFXDrawLists creates mid-frame - they must
// match view 0's transform exactly.
static float bgfx_frame_view_mtx[16];
static float bgfx_frame_ortho_mtx[16];

void SetupBGFXOutputPolyList() {
	const bx::Vec3 at = { 0.0f, 0.0f, 0.0f };
	const bx::Vec3 eye = { 0.0f, 0.0f, -1.0f };

	bx::mtxLookAt(bgfx_frame_view_mtx, eye, at);

	bx::mtxOrtho(bgfx_frame_ortho_mtx, 0.0f, (float)App.dx.dwRenderWidth, (float)App.dx.dwRenderHeight, 0.0f, 0.0f, 2.0f, 0.0f, bgfx::getCaps()->homogeneousDepth);

	bgfx::setViewTransform(0, bgfx_frame_view_mtx, bgfx_frame_ortho_mtx);

	bgfx::setViewRect(0, 0, 0, uint16_t(App.dx.dwRenderWidth), uint16_t(App.dx.dwRenderHeight));

}

// Overlay passes that need a fresh depth buffer (the on-screen pickup object,
// drawn on top of the whole scene) get their own bgfx VIEW with a depth-only
// clear. The previous scheme called bgfx::frame() - a PRESENT - in the middle
// of the walk instead, which showed the player an incomplete frame and pushed
// every draw after the split (the subtitle/legend text among them) into the
// NEXT present, in front of the next frame's sky and world. The text then got
// painted over, but its depth writes survived, so the world failed the depth
// test in glyph shapes and the sky showed through: TRNG narration rendered as
// cloud-coloured "silver" letters whatever colour it asked for, and looked
// like it reflected the environment during flybys. (Engineering log entry 132;
// the Metal capture that proved the ordering is the one from entry 131.)
#define MAX_OVERLAY_VIEWS 16   // see MAX_DRAW_COMMANDS in bgfx.h - these two must stay in step

void RenderBGFXDrawLists() {
	uint16_t current_view = 0;

	// --- MonoScreen capture support ---------------------------------------
	// Every normal frame leaves each draw command's target_fb at the backbuffer,
	// so `any_capture` is false and everything below the reset behaves exactly as
	// it always has. Only a capture frame (the frozen world being rendered into
	// the offscreen scene FB, to be blitted behind the ring) sets a target_fb.
	bool any_capture = false;
	for (size_t i = 0; i < current_draw_commands; i++) {
		if (bgfx::isValid(draw_commands[i].target_fb)) { any_capture = true; break; }
	}

	// bgfx view state is sticky across frames: a capture frame binds views to the
	// scene FB, so the next frame must rebind them to the backbuffer or it would
	// render the game into the offscreen texture and show a black window. Guarded
	// by a static so a normal-after-normal frame pays nothing.
	static bool s_prev_frame_retargeted = false;
	if (s_prev_frame_retargeted) {
		for (uint16_t v = 0; v <= MAX_OVERLAY_VIEWS; v++) {
			bgfx::setViewFrameBuffer(v, BGFX_INVALID_HANDLE);
		}
		s_prev_frame_retargeted = false;
	}

	// Whichever framebuffer view 0 renders into. On a capture frame the first
	// draw commands are the world and target the scene FB; S_InitialisePolyList
	// already set view 0's clear to COLOR|DEPTH, which clears whatever view 0
	// points at. Track per-buffer clears so the first use of each buffer this
	// frame clears colour+depth and later views of it clear depth only.
	const bgfx::FrameBufferHandle backbuffer_fb = BGFX_INVALID_HANDLE;
	bgfx::FrameBufferHandle current_fb = (current_draw_commands > 0) ? draw_commands[0].target_fb : backbuffer_fb;
	bool scene_fb_cleared = false;
	bool backbuffer_cleared = false;
	// The scene FB is sampled later by an alpha-CLIPPED shader (drawtype 4), which
	// discards texels whose alpha is below threshold. World bucket geometry writes
	// RGB only (not alpha), so the FB keeps whatever alpha its clear set - and
	// S_InitialisePolyList's clear is alpha 0, which would make the whole backdrop
	// clip to black. Clear the scene FB opaque (alpha 0xFF) so the blit survives.
	const uint32_t scene_clear_col = (bgfx_clear_col & 0xFFFFFF00u) | 0xFFu;
	if (any_capture) {
		bgfx::setViewFrameBuffer(0, current_fb);
		s_prev_frame_retargeted = true;
		if (bgfx::isValid(current_fb)) {
			bgfx::setViewClear(0, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, scene_clear_col, 1.0f, 0);
			scene_fb_cleared = true;
		} else {
			backbuffer_cleared = true;
		}
	}

	bgfx::touch(0);

	if (NGGetDrawState() != NG_DRAW_STATE_FROZEN) {
		size_t current_bucket_idx = 0;
		size_t current_sort_idx = 0;

		MOD_LEVEL_ENVIRONMENT_INFO* environment_info = get_game_mod_level_environment_info(gfCurrentLevel);
		// CalculateFogFactor (fog.sh) reconstructs `depth` as raw world-space
		// distance (gl_FragCoord.z / gl_FragCoord.w), the same unit LevelFogStart/
		// LevelFogEnd are stored and consumed in everywhere else (e.g.
		// ProcessRoomVertices/ProcessObjectMeshVertices compare them directly
		// against raw vertex Z, with no BLOCK_SIZE scaling). Dividing by
		// BLOCK_SIZE here shrank the GPU-side fog range by ~1024x relative to
		// that, so any level/room fog range collapsed to a sliver right in
		// front of the camera — the whole visible scene then sat past
		// fog_end and rendered as a flat, fully-saturated fog-color wash
		// instead of a distant haze. Feed the shader raw world units, matching
		// every other consumer of these values.
		if (T4PTrainFog()) {   // the retail game's train fog (log 1079; output.cpp)
			bgfx_fog_parameters[BGFX_FOG_START_PARAMETER] = float(DEFAULT_FOG_START_BLOCKS) * float(BLOCK_SIZE);
			bgfx_fog_parameters[BGFX_FOG_END_PARAMETER] = float(DEFAULT_FOG_END_BLOCKS) * float(BLOCK_SIZE);
		} else {
			// A NEGATIVE fog start is a feature, not a fault: the D3D linear fog
			// the original uses evaluates (end - d) / (end - start) and clamps,
			// so a start behind the camera fogs a surface AT the camera by
			// -start / (end - start). The TRNG manual documents it as the way
			// to get a dense haze ("to increase the effect of the Fog type a
			// negative number in this field"), and Coyote Creek 2's Master
			// Control Facility is built on it: FogRange=-16,30 gives a uniform
			// 35% teal wash over everything. This used to clamp the start to 0
			// to protect the E_SECONDS fog-fade flipeffects, which can also run
			// below zero - but the original runs them below zero too, and the
			// clamp removed a whole level's atmosphere (log 623). Pass it raw;
			// CalculateFogFactor is the same linear-and-clamp form.
			bgfx_fog_parameters[BGFX_FOG_START_PARAMETER] = LevelFogStart;
			bgfx_fog_parameters[BGFX_FOG_END_PARAMETER] = LevelFogEnd;
		};

		// Distance fog (Volumetric FX off): have the shader rebuild true view
		// depth (fog.sh CalculateFogDepth), so LevelFogStart..End fog where the
		// original's D3D linear fog does and geometry is the fog colour by the
		// time the far clip drops it - Plain of Jars' towers popped in and out
		// at the 20-block cut with no haze at all (log 666).
		//
		// Volumetric FX on: no distance fog at all (.w = 1, fog.sh). The exe's
		// OmniFog makes every vertex it fades to black opaque to D3D's fog, so
		// the fog colour never shows; the fade itself is the vertex colour
		// (CalculateVertexSpecular, log 903). Until then volumetric mode kept the
		// old quotient here - no fog for a start at or past the camera, a flat
		// wash of the fog colour for one behind it; T4P_DEBUG_VOLUMETRIC_FOG_LEGACY
		// brings that back.
		const bool volumetric_legacy = T4P_GETENV("T4P_DEBUG_VOLUMETRIC_FOG_LEGACY") != NULL;
		bgfx_fog_parameters[BGFX_FOG_PLACEHOLDER_1_PARAMETER] = IsVolumetric() ? (volumetric_legacy ? 0.0F : mone) : mone;
		bgfx_fog_parameters[BGFX_FOG_PLACEHOLDER_2_PARAMETER] = IsVolumetric() && !volumetric_legacy ? 1.0F : 0.0F;
		if (T4P_GETENV("T4P_DEBUG_FOG_DEPTH_LEGACY"))   // A/B against the pre-666 depth
			bgfx_fog_parameters[BGFX_FOG_PLACEHOLDER_1_PARAMETER] = 0.0F;

		if (const char* dbg_fog = T4P_GETENV("T4P_DEBUG_FOG_PARAMS")) {
			float dbg_start = 0.0F, dbg_end = 0.0F;
			if (sscanf(dbg_fog, "%f,%f", &dbg_start, &dbg_end) == 2) {
				bgfx_fog_parameters[BGFX_FOG_START_PARAMETER] = dbg_start;
				bgfx_fog_parameters[BGFX_FOG_END_PARAMETER] = dbg_end;
			}
		}

		// A start AT or PAST the end means no fog before the start (log 1029).
		// It is how TRNG takes the fog away: flipeffect 197 "disable all fog"
		// and the first entry of the editor's list for 194 / 195 / 198 set the
		// start to 120 blocks and leave the end alone, so Direct3D tests the
		// start first. The bare quotient of fog.sh turns inside out there - full
		// fog on everything (Legend of the Lion Prince's Aaru: 120 over 80).
		// A one-unit range from the start is that step.
		if (bgfx_fog_parameters[BGFX_FOG_START_PARAMETER] >= bgfx_fog_parameters[BGFX_FOG_END_PARAMETER])
			bgfx_fog_parameters[BGFX_FOG_END_PARAMETER] = bgfx_fog_parameters[BGFX_FOG_START_PARAMETER] + 1.0F;

		// TRNG's fog switch (log 943, TransparentFacesUnfogged): a sorted face
		// drawn through the exe's additive case gets no fog at all, so in
		// distance-fog mode its draw goes to the shader with .w = 1 (fog.sh: no
		// distance fog). Volumetric mode has .w = 1 for every draw already; the
		// fade there is the vertex colour (VolumetricFadeOnly).
		const bool transparent_unfogged = TransparentFacesUnfogged();
		float unfogged_fog_parameters[4];
		memcpy(unfogged_fog_parameters, bgfx_fog_parameters, sizeof(unfogged_fog_parameters));
		unfogged_fog_parameters[BGFX_FOG_PLACEHOLDER_2_PARAMETER] = 1.0F;

		for (size_t i = 0; i < MAX_SORT_BUFFERS; i++) {
			// bgfx::copy, NOT the frame-persistent makeRef this used to pass:
			// makeRef'd memory must stay valid AND unchanged until the renderer
			// consumes it (bgfx documents two frames), and this array is
			// rewritten every frame by the sort flush. Not the cause of the
			// sorted-quad colour bug (measured), but a real contract violation.
			//
			// Only the vertices this frame actually wrote are sent. This used to
			// copy every buffer whole - 64 x 12288 vertices, ~31 MB a frame on
			// this thread and again on the render thread - for a frame that
			// typically uses a few thousand (code review 2026-11-13). No draw
			// command can reference a vertex past its buffer's high-water mark:
			// AddBGFXDrawSortCommand is the only place a command is created.
			const uint32_t used = sort_buffer_used_verts[i];
			if (!used)
				continue;
			bgfx::update(sort_buffer_vertex_handle[i], 0,
			             bgfx::copy((i * SORT_BUFFER_VERT_COUNT) + sort_buffer_vertex_buffer,
			                        used * sizeof(GFXTLBUMPVERTEX)));
		}

		for (size_t i = 0; i < current_draw_commands; i++) {
			// A new bgfx view is needed for a depth-clear overlay OR (capture
			// frames only) when the target framebuffer changes - a view can only
			// render into one framebuffer, so world->scene-FB then blit->backbuffer
			// must be different views, and the lower id (scene FB) executes first
			// so the blit can sample what it wrote.
			bool fb_changed = any_capture && (draw_commands[i].target_fb.idx != current_fb.idx);
			if ((draw_commands[i].clear_depth_buffer || fb_changed) && current_view < MAX_OVERLAY_VIEWS) {
				current_view++;
				bgfx::setViewMode(current_view, bgfx::ViewMode::Sequential);
				bgfx::setViewTransform(current_view, bgfx_frame_view_mtx, bgfx_frame_ortho_mtx);
				bgfx::setViewRect(current_view, 0, 0, uint16_t(App.dx.dwRenderWidth), uint16_t(App.dx.dwRenderHeight));
				if (any_capture) {
					current_fb = draw_commands[i].target_fb;
					bgfx::setViewFrameBuffer(current_view, current_fb);
					bool need_full_clear = bgfx::isValid(current_fb) ? !scene_fb_cleared : !backbuffer_cleared;
					if (need_full_clear) {
						// First use of this buffer this frame: clear colour+depth.
						// A scene FB is cleared opaque (see scene_clear_col above).
						uint32_t clear_col = bgfx::isValid(current_fb) ? scene_clear_col : bgfx_clear_col;
						bgfx::setViewClear(current_view, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, clear_col, 1.0f, 0);
						if (bgfx::isValid(current_fb)) scene_fb_cleared = true; else backbuffer_cleared = true;
					} else {
						// Depth ONLY: the scene behind the overlay must stay visible.
						bgfx::setViewClear(current_view, BGFX_CLEAR_DEPTH, 0, 1.0f, 0);
					}
				} else {
					// Depth ONLY: the scene behind the overlay must stay visible.
					bgfx::setViewClear(current_view, BGFX_CLEAR_DEPTH, 0, 1.0f, 0);
				}
				bgfx::touch(current_view);
			}

			if (draw_commands[i].is_sorted_command) {
				for (; current_sort_idx < draw_commands[i].last_idx; current_sort_idx++) {
					uint64_t state = UINT64_C(0);
					bool is_blended = false;

					uint8_t d3d_src, d3d_dst;
					if (NGFlepBlendFactors((int32_t)sort_draw_commands[current_sort_idx].draw_type, &d3d_src, &d3d_dst)) {
						// A FLEP blending mode: the additive case with the patch's
						// own two factors (for type 2 they are ONE/ONE again).
						is_blended = true;
						state = 0
						        | BGFX_STATE_WRITE_RGB
						        | BGFX_STATE_DEPTH_TEST_LEQUAL
						        | BGFX_STATE_BLEND_FUNC(D3DBlendToBgfx(d3d_src), D3DBlendToBgfx(d3d_dst))
						        | UINT64_C(0);
					} else
					switch (sort_draw_commands[current_sort_idx].draw_type) {
						case 0: {
							is_blended = false;
							state = 0
							        | BGFX_STATE_WRITE_MASK
							        | BGFX_STATE_DEPTH_TEST_LESS
							        | UINT64_C(0);
							break;
						}
						case 1: {
							is_blended = false;
							state = 0
							        | BGFX_STATE_WRITE_MASK
							        | BGFX_STATE_DEPTH_TEST_LESS
							        | BGFX_STATE_BLEND_ALPHA
							        | UINT64_C(0);
							break;
						}
						case 2: {
							is_blended = true;
							state = 0
							        | BGFX_STATE_WRITE_RGB
							        | BGFX_STATE_DEPTH_TEST_LEQUAL
							        | BGFX_STATE_BLEND_ADD
							        | UINT64_C(0);
							break;
						}
						case 3: {
							is_blended = true;
							state = 0
							        | BGFX_STATE_WRITE_RGB
							        | BGFX_STATE_DEPTH_TEST_LESS
							        | BGFX_STATE_BLEND_ALPHA
							        | UINT64_C(0);
							break;
						}
						case 4: {
							is_blended = false;
							state = 0
							        | BGFX_STATE_WRITE_RGB
							        | BGFX_STATE_BLEND_ALPHA
							        | UINT64_C(0);
							break;
						}
						case 5: {
							is_blended = true;
							state = 0
							        | BGFX_STATE_WRITE_RGB
							        | BGFX_STATE_DEPTH_TEST_LESS
							        | BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_ZERO, BGFX_STATE_BLEND_INV_SRC_COLOR)
							        | UINT64_C(0);
							break;
						}
						case 6: {
							is_blended = true;
							state = 0
							        | BGFX_STATE_WRITE_RGB
							        | BGFX_STATE_WRITE_A
							        | BGFX_STATE_DEPTH_TEST_LESS
							        | BGFX_STATE_BLEND_ADD
							        | BGFX_STATE_PT_LINES
							        | UINT64_C(0);
							break;
						}
						case 7: {
							is_blended = true;
							state = 0
							        | BGFX_STATE_WRITE_MASK
							        | BGFX_STATE_DEPTH_TEST_LESS
							        | BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_SRC_ALPHA, BGFX_STATE_BLEND_INV_SRC_ALPHA)
							        | UINT64_C(0);
							break;
						}
						default: {
							state = 0
							        | BGFX_STATE_WRITE_RGB
							        | BGFX_STATE_DEPTH_TEST_LESS
							        | BGFX_STATE_BLEND_ALPHA
							        | UINT64_C(0);
							break;
						}
					}

					bgfx::setState(state);
					bgfx::setVertexBuffer(
					    0,
					    sort_buffer_vertex_handle[sort_draw_commands[current_sort_idx].buffer_id],
					    sort_draw_commands[current_sort_idx].buffer_offset,
					    sort_draw_commands[current_sort_idx].count);

					if (sort_draw_commands[current_sort_idx].texture.idx != 0xffff) {
						bgfx::setTexture(0, s_texColor, sort_draw_commands[current_sort_idx].texture);
						bgfx::setUniform(u_fogColor, bgfx_fog_color);
						// TEMP DEBUG (subtitle-color repro): force the volumetric fog
						// uniform to an easily-recognizable value to test whether it's
						// actually contributing to the sorted/HUD-text draw path at all.
						if (const char* dbg_vf = T4P_GETENV("T4P_DEBUG_FORCE_VOLUMETRIC_FOG_COLOR")) {
							float forced[4];
							if (sscanf(dbg_vf, "%f,%f,%f,%f", &forced[0], &forced[1], &forced[2], &forced[3]) == 4) {
								bgfx::setUniform(u_volumetricFogColor, forced);
							} else {
								bgfx::setUniform(u_volumetricFogColor, bgfx_volumetric_fog_color);
							}
						} else {
							bgfx::setUniform(u_volumetricFogColor, bgfx_volumetric_fog_color);
						}
						bgfx::setUniform(u_fogParameters,
						                 sort_draw_commands[current_sort_idx].unfogged ||
						                 (transparent_unfogged && DrawtypeUsesAdditiveCase((int32_t)sort_draw_commands[current_sort_idx].draw_type))
						                     ? unfogged_fog_parameters : bgfx_fog_parameters);
						if (bgfx_monoscreen_greyscale &&
						        sort_draw_commands[current_sort_idx].texture.idx == ng_monoscreen_texture.idx) {
							bgfx::submit(current_view, m_outputVTLTexMonoProgram);
						} else if (bgfx_monoscreen_bits.on &&
						           sort_draw_commands[current_sort_idx].texture.idx == ng_monoscreen_texture.idx) {
							float of_zero[4] = {}, of_one[4] = {};
							for (int32_t c = 0; c < 3; c++) {
								of_zero[c] = (float)bgfx_monoscreen_bits.of_zero[c];
								of_one[c] = (float)bgfx_monoscreen_bits.of_one[c];
							}
							bgfx::setUniform(u_sceneBitsOfZero, of_zero);
							bgfx::setUniform(u_sceneBitsOfOne, of_one);
							bgfx::submit(current_view, m_outputVTLTexSceneBitsProgram);
						} else if (is_blended) {
							bgfx::submit(current_view, m_outputVTLTexAlphaBlendedProgram);
						} else {
							bgfx::submit(current_view, m_outputVTLTexAlphaClippedProgram);
						}
					} else {
						bgfx::submit(current_view, m_outputVTLAlphaProgram);
					}
				}
			} else {
				for (; current_bucket_idx < draw_commands[i].last_idx; current_bucket_idx++) {
					TEXTUREBUCKET* bucket = &Bucket[current_bucket_idx];

					if (bucket->tpage == 1)
						bucket->tpage = 1;

					bool dbg_is_watched = false;
					for (int32_t w = 0; w < g_t4p_dbg_watched_bucket_count; w++) {
						if (g_t4p_dbg_watched_bucket_indices[w] == (int32_t)current_bucket_idx) {
							dbg_is_watched = true;
							g_t4p_dbg_watched_bucket_indices[w] = g_t4p_dbg_watched_bucket_indices[--g_t4p_dbg_watched_bucket_count];
							break;
						}
					}
					if (dbg_is_watched) {
						fprintf(stderr, "BUCKETSUBMIT: bucket_idx=%zu tpage=%d nVtx=%d cmd_i=%zu view=%u target_fb_valid=%d tex_valid=%d handle_valid=%d "
						        "v0=(sx=%.1f,sy=%.1f,sz=%.4f,rhw=%.5f,color=%#010x,specular=%#010x,tu=%.3f,tv=%.3f)\n",
						        current_bucket_idx, bucket->tpage, bucket->nVtx, i, current_view,
						        (int32_t)bgfx::isValid(draw_commands[i].target_fb),
						        (int32_t)(bucket->tpage >= 0 && bucket->tpage < nTextures && bgfx::isValid(Textures[bucket->tpage].tex)),
						        (int32_t)bgfx::isValid(bucket->handle),
						        (double)bucket->vtx[0].sx, (double)bucket->vtx[0].sy, (double)bucket->vtx[0].sz, (double)bucket->vtx[0].rhw,
						        bucket->vtx[0].color, bucket->vtx[0].specular, (double)bucket->vtx[0].tu, (double)bucket->vtx[0].tv);
						fflush(stderr);
					}

					if (!bucket->nVtx)
						continue;

					uint64_t state = 0
					                 | BGFX_STATE_WRITE_RGB
					                 | BGFX_STATE_WRITE_Z
					                 | BGFX_STATE_DEPTH_TEST_LESS
					                 | UINT64_C(0);

					// bgfx::copy of the vertices in use, not makeRef of the whole
					// bucket: makeRef'd memory must stay unchanged until the render
					// thread consumes it and the game thread refills this bucket
					// next frame (the contract violation fixed for the sort buffers
					// above), and the whole bucket is 329 KB however few vertices
					// it holds (code review 2026-11-13).
					bgfx::update(bucket->handle, 0, bgfx::copy(bucket->vtx, bucket->nVtx * sizeof(GFXTLBUMPVERTEX)));

					bgfx::setVertexBuffer(0, bucket->handle, 0, bucket->nVtx);
					bgfx::setTexture(0, s_texColor, Textures[bucket->tpage].tex);
					bgfx::setState(state);
					bgfx::setUniform(u_fogColor, bgfx_fog_color);
					bgfx::setUniform(u_volumetricFogColor, bgfx_volumetric_fog_color);
					bgfx::setUniform(u_fogParameters, draw_commands[i].unfogged ? unfogged_fog_parameters : bgfx_fog_parameters);

					// tomb4's bump mapping (DrawBucket 0x470E00): a page with a
					// bump page is drawn through it. The pages are loaded only
					// while the setting is on (LoadTextures), so test the handle.
					const TEXTURE* page = &Textures[bucket->tpage];
					if (page->bump && BumpMappingOn() && page->bumptpage > 0 && page->bumptpage < nTextures &&
					        bgfx::isValid(Textures[page->bumptpage].tex)) {
						bgfx::setTexture(1, s_texBump, Textures[page->bumptpage].tex);
						bgfx::submit(current_view, m_outputVTLTexBumpProgram);
					} else {
						bgfx::submit(current_view, m_outputVTLTexProgram);
					}

					bucket->nVtx = 0;
					bucket->tpage = -1;
					DrawPrimitiveCnt++;
				}
			}
		}
		if (g_t4p_dbg_watched_bucket_count > 0) {
			for (int32_t w = 0; w < g_t4p_dbg_watched_bucket_count; w++) {
				fprintf(stderr, "BUCKET: watched bucket_idx=%d was NEVER reached by any draw command this frame "
				        "(current_bucket_idx ended at %zu, current_draw_commands=%zu, last_bucket_command_idx=%u)\n",
				        g_t4p_dbg_watched_bucket_indices[w], current_bucket_idx, current_draw_commands, last_bucket_command_idx);
				fflush(stderr);
			}
			g_t4p_dbg_watched_bucket_count = 0;
		}
		if (any_capture && T4P_GETENV("T4P_DEBUG_MONO")) {
			fprintf(stderr, "MONO: capture frame - bgfx views used=%d (0=scene FB, 1=backbuffer)\n", (int32_t)current_view);
			fflush(stderr);
		}
		// The player's screenshot waits for a frame that is drawn, as the debug hooks' do.
		if (shot_wanted.file.empty() && !player_shot_path.empty()) {
			shot_wanted.file = player_shot_path;
			player_shot_path.clear();
		}
		SendShotRequest();
		bgfx_frame_number = bgfx::frame();
	} else {
		// TRNG's hidden screen with the frame kept (flipeffect 54 (E) 1, and flipeffect 98's
		// (E) 1 through it): nothing is drawn, and the last presented image must stay up.
		// Present with a depth-only clear so the colour buffer is left alone - the same trick
		// the old multipass tail used. S_InitialisePolyList re-sets view 0's clear flags to
		// COLOR|DEPTH at the start of every game frame. Measured in log 884 with an OS capture
		// of the window: the frame stays. bgfx's OWN screenshot of such a frame can be black, so a
		// screenshot request waits for a frame that is drawn (the debug hook below, and the
		// savegame picture in DrawPhaseGame).
		bgfx::setViewClear(0, BGFX_CLEAR_DEPTH, bgfx_clear_col, 1.0f, 0);
		bgfx_frame_number = bgfx::frame();
	}

	// TEMP DEBUG (subtitle-color repro): artificially stall the CPU right
	// after presenting, to test whether a CPU/GPU race - the per-frame
	// dynamic vertex buffer update (bgfx::update on sort_buffer_vertex_handle)
	// overwriting data the GPU hasn't finished reading yet from a PRIOR
	// frame's draws - explains the muted narration color. GPU capture
	// (MTLCaptureManager) forces full synchronization and always shows
	// correct color; if slowing the CPU down here (giving the GPU time to
	// catch up) ALSO restores correct color in normal, non-captured
	// execution, that confirms a real race rather than a color/shader bug.
	if (const char* dbg_stall = T4P_GETENV("T4P_DEBUG_FRAME_STALL_MS")) {
		usleep((useconds_t)atoi(dbg_stall) * 1000);
	}

	// TEMP DEBUG (macOS bring-up): dump backbuffer screenshots to verify
	// rendering without relying on OS screen-capture permissions.
	// TEMP DEBUG ("Meet with Yeshe the monk." repro): one-shot capture keyed
	// to GlobalCounter (the 30fps game tick) instead of the rendered bgfx
	// frame count - lets a screenshot be requested at an exact moment
	// already known from a T4P_DEBUG_AKYVMIX/other GlobalCounter-based trace,
	// without needing to guess the bgfx_frame<->GlobalCounter ratio.
	// T4P_DEBUG_PLAYER_SCREENSHOT=<GlobalCounter>: the player's screenshot key, pressed once at that moment.
	if (const char* dbg_player = T4P_GETENV("T4P_DEBUG_PLAYER_SCREENSHOT")) {
		static bool taken = false;
		if (!taken && GlobalCounter >= (uint32_t)atoi(dbg_player)) {
			taken = true;
			BGFXRequestPlayerScreenshot();
		}
	}
	if (const char* dbg_gc = T4P_GETENV("T4P_DEBUG_SCREENSHOT_ONCE_AT_GLOBALCOUNTER")) {
		// Comma-separated list of GlobalCounter checkpoints, each captured to
		// its own numbered file in one run - much cheaper than one headless
		// run per checkpoint when scanning a whole sequence (e.g. an intro
		// flyby) for an intermittent visual bug.
		static int32_t next_checkpoint_idx = 0;
		static int32_t checkpoints[32];
		static int32_t checkpoint_count = -1;
		if (checkpoint_count < 0) {
			checkpoint_count = 0;
			const char* p = dbg_gc;
			while (*p && checkpoint_count < 32) {
				checkpoints[checkpoint_count++] = atoi(p);
				p = strchr(p, ',');
				if (!p) break;
				p++;
			}
		}
		if (next_checkpoint_idx < checkpoint_count && (uint32_t)GlobalCounter >= (uint32_t)checkpoints[next_checkpoint_idx] &&
		    NGGetDrawState() != NG_DRAW_STATE_FROZEN) {   // bgfx's shot of a frozen frame can be black (log 884): wait for a drawn one
			char path[256];
			// T4P_DEBUG_SCREENSHOT_PREFIX=<path>: another start of the files' names, for runs side by side (log 1322).
			const char *prefix = T4P_GETENV("T4P_DEBUG_SCREENSHOT_PREFIX");
			snprintf(path, sizeof(path), "%s_gc%d", prefix ? prefix : "/tmp/t4p_shot", checkpoints[next_checkpoint_idx]);
			shot_wanted.file = path;
			fprintf(stderr, "T4P_DEBUG_SCREENSHOT_ONCE_AT_GLOBALCOUNTER: GlobalCounter=%u checkpoint=%d path=%s\n", (uint32_t)GlobalCounter, checkpoints[next_checkpoint_idx], path);
			fflush(stderr);
			next_checkpoint_idx++;
		}
	}

	if (T4P_GETENV("T4P_DEBUG_SCREENSHOT")) {
		static uint32_t t4p_dbg_frame = 0;
		t4p_dbg_frame++;
		if (const char* dbg_once = T4P_GETENV("T4P_DEBUG_SCREENSHOT_ONCE_AT")) {
			// One-shot capture at an exact call count, then never again, so
			// the async write has the rest of the run to flush undisturbed
			// (repeated requests each frame just cancel/replace each other
			// and the file ends up reflecting whatever was on screen at
			// process shutdown instead of the intended moment).
			// Accepts a COMMA-SEPARATED list of bgfx frames, each captured to
			// its own numbered file. A single capture cannot characterise an
			// intermittent visual bug: "it flickers" needs consecutive frames
			// from ONE run, because a per-run capture re-randomises everything
			// that led up to the moment.
			static int32_t frames[32];
			static int32_t frame_count = -1;
			static int32_t next_idx = 0;

			if (frame_count < 0) {
				frame_count = 0;
				const char* p = dbg_once;
				while (*p && frame_count < 32) {
					frames[frame_count++] = atoi(p);
					p = strchr(p, ',');
					if (!p) break;
					p++;
				}
			}

			if (next_idx < frame_count && t4p_dbg_frame == (uint32_t)frames[next_idx]) {
				char path[256];
				if (const char *prefix = T4P_GETENV("T4P_DEBUG_SCREENSHOT_PREFIX")) {   // runs side by side (log 1324)
					snprintf(path, sizeof(path), "%s_f%d", prefix, frames[next_idx]);
				} else if (frame_count == 1) {
					snprintf(path, sizeof(path), "/tmp/t4p_shot_latest");
				} else {
					snprintf(path, sizeof(path), "/tmp/t4p_shot_f%d", frames[next_idx]);
				}
				shot_wanted.file = path;
				fprintf(stderr, "T4P_DEBUG_SCREENSHOT_ONCE_AT: bgfx_frame=%u GlobalCounter=%u path=%s\n",
				        t4p_dbg_frame, (uint32_t)GlobalCounter, path);
				fflush(stderr);
				next_idx++;
			}
		} else if (t4p_dbg_frame % 300 == 0) {
			shot_wanted.file = "/tmp/t4p_shot_latest";
			fprintf(stderr, "T4P_DEBUG_SCREENSHOT: bgfx_frame=%u GlobalCounter=%u\n", t4p_dbg_frame, (uint32_t)GlobalCounter);
			fflush(stderr);
		}
	}

	// TEMP DEBUG (color-bug GPU capture research): programmatic Metal frame
	// capture straight to a .gputrace file, since Xcode's own "Capture GPU
	// Frame" UI proved unreliable to locate/trigger for an externally-built,
	// attached-to process. Format: T4P_DEBUG_GPU_CAPTURE_AT="<bgfx_frame>:<num_frames>".
	// Requires MTL_CAPTURE_ENABLED=1 also set in the environment (a Metal
	// requirement, can't be set from inside the process).
	if (const char* dbg_capture = T4P_GETENV("T4P_DEBUG_GPU_CAPTURE_AT")) {
		static uint32_t t4p_gpu_capture_frame = 0;
		t4p_gpu_capture_frame++;
		int32_t at_frame = 0, num_frames = 1;
		if (sscanf(dbg_capture, "%d:%d", &at_frame, &num_frames) >= 1 && t4p_gpu_capture_frame >= (uint32_t)at_frame) {
			T4PTryCaptureGPUFrames("/tmp/t4p_capture.gputrace", num_frames);
		}
	}

	// TEMP DEBUG (color-bug GPU capture research): GlobalCounter-keyed
	// variant of the above - lets a capture be aimed at an exact known
	// moment (e.g. a specific subtitle line already known from a
	// GlobalCounter-based trace) instead of guessing the bgfx_frame count.
	// Format: T4P_DEBUG_GPU_CAPTURE_AT_GLOBALCOUNTER="<GlobalCounter>:<num_frames>".
	if (const char* dbg_capture_gc = T4P_GETENV("T4P_DEBUG_GPU_CAPTURE_AT_GLOBALCOUNTER")) {
		int32_t at_gc = 0, num_frames = 1;
		if (sscanf(dbg_capture_gc, "%d:%d", &at_gc, &num_frames) >= 1 && (uint32_t)GlobalCounter >= (uint32_t)at_gc) {
			T4PTryCaptureGPUFrames("/tmp/t4p_capture.gputrace", num_frames);
		}
	}
}

void StartBGFXFrame() {
	total_sort_verts_in_current_buffer = 0;
	last_sort_command_idx = 0;
	last_sort_vertex_buffer_idx = 0;
	last_sort_vertex_buffer_offset = 0;
	memset(sort_buffer_used_verts, 0, sizeof(sort_buffer_used_verts));

	last_bucket_command_idx = 0;
	first_bucket_command_idx = 0;

	g_t4p_dbg_watched_bucket_count = 0;

	ClearBGFXDrawCommand();

	// A loop here used to bgfx::makeRef all 64 sort buffers into an array nothing
	// read. Each makeRef heap-allocates a Memory header that is only released
	// when the renderer consumes it, so that was 64 leaked allocations a frame
	// (code review 2026-11-13).
}

void EndBGFXFrame() {
}

void BGFXPresentPicture(bgfx::TextureHandle texture, float x, float y, float w, float h, const char *shot) {
	SetupBGFXOutputPolyList();
	// A frame that filled the MonoScreen leaves view 0 bound to it (RenderBGFXDrawLists rebinds it only
	// in the next game frame).
	bgfx::setViewFrameBuffer(0, BGFX_INVALID_HANDLE);
	bgfx::setViewClear(0, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x000000FF, 1.0f, 0);
	bgfx::touch(0);

	bgfx::TransientVertexBuffer tvb;
	if (bgfx::getAvailTransientVertexBuffer(6, ms_outputBucketVertexLayout) == 6) {
		bgfx::allocTransientVertexBuffer(&tvb, 6, ms_outputBucketVertexLayout);
		static const float corner[6][2] = { {0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1} };
		GFXTLBUMPVERTEX *v = (GFXTLBUMPVERTEX *)tvb.data;
		for (int32_t i = 0; i < 6; i++) {
			v[i] = {};
			v[i].sx = x + corner[i][0] * w;
			v[i].sy = y + corner[i][1] * h;
			v[i].sz = 0.0f;
			v[i].rhw = 1.0f;
			v[i].color = 0xFFFFFFFF;
			v[i].specular = 0xFF000000;
			v[i].tu = corner[i][0];
			v[i].tv = corner[i][1];
		}
		const float no_fog[4] = { 0.0f, 1.0f, 0.0f, 1.0f };   // .w = 1: no distance fog (fog.sh)
		bgfx::setUniform(u_fogColor, bgfx_fog_color);
		bgfx::setUniform(u_volumetricFogColor, bgfx_volumetric_fog_color);
		bgfx::setUniform(u_fogParameters, no_fog);
		bgfx::setTexture(0, s_texColor, texture);
		bgfx::setVertexBuffer(0, &tvb);
		bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
		bgfx::submit(0, m_outputVTLTexProgram);
	}

	if (shot)
		shot_wanted.file = shot;
	else if (!player_shot_path.empty()) {
		shot_wanted.file = player_shot_path;
		player_shot_path.clear();
	}
	SendShotRequest();
	bgfx_frame_number = bgfx::frame();
}

// Create (or recreate on a resolution change) the offscreen framebuffer the
// MonoScreen capture renders the frozen game world into. Colour attachment is a
// sampleable BGRA8 texture (published as ng_monoscreen_texture / NG_MONOSCREEN_
// TPAGE); the depth attachment is write-only. No MSAA - it is a dimmed backdrop,
// so the small loss of edge crispness against the MSAA backbuffer is invisible.
static void EnsureMonoSceneFramebuffer() {
	uint32_t w = (uint32_t)App.dx.dwRenderWidth;
	uint32_t h = (uint32_t)App.dx.dwRenderHeight;
	if (w == 0 || h == 0) {
		return;
	}

	if (bgfx::isValid(mono_scene_fb) && w == mono_scene_width && h == mono_scene_height) {
		return;
	}

	if (bgfx::isValid(mono_scene_fb)) {
		// Destroying the framebuffer also destroys the attachments created with
		// it (createFrameBuffer(num, handles, destroyTextures=true)).
		bgfx::destroy(mono_scene_fb);
		mono_scene_fb = BGFX_INVALID_HANDLE;
		ng_monoscreen_texture = BGFX_INVALID_HANDLE;
		mono_scene_depth = BGFX_INVALID_HANDLE;
		mono_scene_captured = false;
	}

	const uint64_t colour_flags = BGFX_TEXTURE_RT | BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP;
	ng_monoscreen_texture = bgfx::createTexture2D((uint16_t)w, (uint16_t)h, false, 1, bgfx::TextureFormat::BGRA8, colour_flags);

	// Pick a depth format the backend actually supports as a render target. D24S8
	// is not guaranteed on Metal; fall back to D32F / D16, which are.
	const bgfx::TextureFormat::Enum depth_candidates[] = {
		bgfx::TextureFormat::D24S8, bgfx::TextureFormat::D32F, bgfx::TextureFormat::D16
	};
	bgfx::TextureFormat::Enum depth_fmt = bgfx::TextureFormat::D16;
	for (bgfx::TextureFormat::Enum cand : depth_candidates) {
		if (bgfx::getCaps()->formats[cand] & (BGFX_CAPS_FORMAT_TEXTURE_2D | BGFX_CAPS_FORMAT_TEXTURE_FRAMEBUFFER)) {
			depth_fmt = cand;
			break;
		}
	}
	mono_scene_depth = bgfx::createTexture2D((uint16_t)w, (uint16_t)h, false, 1, depth_fmt, BGFX_TEXTURE_RT_WRITE_ONLY);

	bgfx::TextureHandle attachments[2] = { ng_monoscreen_texture, mono_scene_depth };
	mono_scene_fb = bgfx::createFrameBuffer(2, attachments, true);
	mono_scene_width = w;
	mono_scene_height = h;
	mono_scene_captured = false;

	if (T4P_GETENV("T4P_DEBUG_MONO")) {
		fprintf(stderr, "MONO: created FB %ux%u colour=%d depth(fmt=%d)=%d fb=%d\n",
		        w, h, (int32_t)ng_monoscreen_texture.idx, (int32_t)depth_fmt,
		        (int32_t)mono_scene_depth.idx, (int32_t)mono_scene_fb.idx);
		fflush(stderr);
	}
}

bgfx::FrameBufferHandle BGFXGetMonoSceneFramebuffer() {
	EnsureMonoSceneFramebuffer();
	return mono_scene_fb;
}

bgfx::TextureHandle BGFXGetMonoSceneTexture() {
	EnsureMonoSceneFramebuffer();
	return ng_monoscreen_texture;
}

void BGFXSetCommandTargetFramebuffer(bgfx::FrameBufferHandle fb) {
	bgfx_cmd_target_fb = fb;
}

void BGFXMarkMonoSceneCaptured() {
	mono_scene_captured = true;
}

void BGFXInvalidateMonoSceneCapture() {
	mono_scene_captured = false;
}

bool BGFXHasMonoSceneCapture() {
	return mono_scene_captured && bgfx::isValid(ng_monoscreen_texture);
}


bool BGFXMenuUnfogged() {
	return MonoScreenOn && ng_script_is_trng && !bgfx::isValid(bgfx_cmd_target_fb);
}

void AddBGFXDrawCommand(bool is_sorted_command, bool clear_depth_buffer) {
	if (current_draw_commands >= MAX_DRAW_COMMANDS) {
		platform_fatal_error("Exceeded maximum draw commands.");
		return;
	}

	draw_commands[current_draw_commands].is_sorted_command = is_sorted_command;
	draw_commands[current_draw_commands].clear_depth_buffer = clear_depth_buffer;
	draw_commands[current_draw_commands].target_fb = bgfx_cmd_target_fb;
	draw_commands[current_draw_commands].unfogged = BGFXMenuUnfogged();

	if (is_sorted_command) {
		draw_commands[current_draw_commands].last_idx = last_sort_command_idx;
	} else {
		draw_commands[current_draw_commands].last_idx = last_bucket_command_idx;
		first_bucket_command_idx = last_bucket_command_idx;
	}

	current_draw_commands++;
}

void AddBGFXDrawSortCommand(GFXTLBUMPVERTEX* info, int16_t num_verts, int16_t texture, int16_t type) {
	if (last_sort_command_idx >= MAX_SORT_DRAW_COMMANDS) {
		// Dropping the primitive is far better than killing the game. A view
		// dense enough to overrun this is one where a few of the furthest
		// alpha polygons going missing for a frame is barely noticeable, while
		// a fatal error ends the player's session outright. Warn once so the
		// condition is still visible in the log rather than silent.
		static bool warned = false;
		if (!warned) {
			warned = true;
			Log(0, "Sort command list full (%d) - dropping excess sorted primitives this frame.",
			    MAX_SORT_DRAW_COMMANDS);
			fprintf(stderr, "T4P_SORT_OVERFLOW: sort command list full (%d) - dropping excess sorted primitives\n",
			        MAX_SORT_DRAW_COMMANDS);
			fflush(stderr);
		}
		return;
	}

	sort_draw_commands[last_sort_command_idx].count = num_verts;
	sort_draw_commands[last_sort_command_idx].buffer_offset = last_sort_vertex_buffer_offset;
	sort_draw_commands[last_sort_command_idx].buffer_id = last_sort_vertex_buffer_idx;
	sort_draw_commands[last_sort_command_idx].texture =
	    (texture <= NG_TTF_ATLAS_TPAGE && texture > NG_TTF_ATLAS_TPAGE - NG_TTF_ATLAS_SLOTS)
	                                        ? ng_ttf_atlas_texture[NG_TTF_ATLAS_TPAGE - texture]
	  : (texture == NG_MONOSCREEN_TPAGE)    ? ng_monoscreen_texture
	                                        : Textures[texture].tex;
	sort_draw_commands[last_sort_command_idx].draw_type = type;
	sort_draw_commands[last_sort_command_idx].unfogged = bgfx_sort_unfogged || !sort_batch_fogged || BGFXMenuUnfogged();



	last_sort_vertex_buffer_offset += num_verts;
	if (last_sort_vertex_buffer_idx < MAX_SORT_BUFFERS &&
	        last_sort_vertex_buffer_offset > sort_buffer_used_verts[last_sort_vertex_buffer_idx]) {
		sort_buffer_used_verts[last_sort_vertex_buffer_idx] =
		    last_sort_vertex_buffer_offset > SORT_BUFFER_VERT_COUNT ? SORT_BUFFER_VERT_COUNT : last_sort_vertex_buffer_offset;
	}
	last_sort_command_idx++;

	DrawPrimitiveCnt++;
}

void ClearBGFXDrawCommand() {
	current_draw_commands = 0;
}

void FindBGFXBucket(int32_t tpage, GFXTLBUMPVERTEX** Vpp, int32_t** nVtxpp) {
	TEXTUREBUCKET* bucket;

	// Polygons arrive in runs of one texture page, and each bucket header is
	// its own cache miss (a TEXTUREBUCKET is ~329 KB), so remember where the
	// last search ended. The remembered bucket is used only while it would
	// still be the search's own answer: inside the current range, same page,
	// room left. Nothing below it in the range can have become a match since -
	// a bucket takes a page only when it is allocated at or above
	// last_bucket_command_idx, and loses vertices only when it is flushed,
	// which also clears its page. Skipped while a watch is on, whose trace
	// wants the search itself.
	static size_t cached_bucket_idx = (size_t)-1;
	if (g_t4p_debug_watch_item < 0 && cached_bucket_idx >= first_bucket_command_idx &&
	        cached_bucket_idx < last_bucket_command_idx) {
		bucket = &Bucket[cached_bucket_idx];
		if (bucket->tpage == tpage && bucket->nVtx < BUCKET_VERT_COUNT - 32) {
			*Vpp = &bucket->vtx[bucket->nVtx];
			*nVtxpp = &bucket->nVtx;
			return;
		}
	}

	for (size_t i = first_bucket_command_idx; i < last_bucket_command_idx; i++) {
		bucket = &Bucket[i];

		if (bucket->tpage == tpage && bucket->nVtx < BUCKET_VERT_COUNT - 32) {
			*Vpp = &bucket->vtx[bucket->nVtx];
			*nVtxpp = &bucket->nVtx;

			if (g_t4p_debug_watch_item >= 0) {
				bool already_tracked = false;
				for (int32_t w = 0; w < g_t4p_dbg_watched_bucket_count; w++)
					if (g_t4p_dbg_watched_bucket_indices[w] == (int32_t)i) { already_tracked = true; break; }
				if (!already_tracked && g_t4p_dbg_watched_bucket_count < 32)
					g_t4p_dbg_watched_bucket_indices[g_t4p_dbg_watched_bucket_count++] = (int32_t)i;
				fprintf(stderr, "BUCKET: item=%d tpage=%d bucket_idx=%zu mode=REUSE nVtx_before=%d range=[%u,%u)\n",
				        g_t4p_debug_watch_item, tpage, i, bucket->nVtx, first_bucket_command_idx, last_bucket_command_idx);
				fflush(stderr);
			}

			cached_bucket_idx = i;
			return;
		}
	}

	for (uint32_t i = last_bucket_command_idx; i < MAX_BUCKETS; i++) {
		bucket = &Bucket[i];

		if (bucket->tpage == -1) {
			bucket->tpage = tpage;
			*Vpp = bucket->vtx;
			*nVtxpp = &bucket->nVtx;

			if (g_t4p_debug_watch_item >= 0) {
				bool already_tracked = false;
				for (int32_t w = 0; w < g_t4p_dbg_watched_bucket_count; w++)
					if (g_t4p_dbg_watched_bucket_indices[w] == (int32_t)i) { already_tracked = true; break; }
				if (!already_tracked && g_t4p_dbg_watched_bucket_count < 32)
					g_t4p_dbg_watched_bucket_indices[g_t4p_dbg_watched_bucket_count++] = (int32_t)i;
				fprintf(stderr, "BUCKET: item=%d tpage=%d bucket_idx=%u mode=NEW nVtx_before=0 range=[%u,%u)\n",
				        g_t4p_debug_watch_item, tpage, i, first_bucket_command_idx, last_bucket_command_idx);
				fflush(stderr);
			}

			cached_bucket_idx = i;
			if (i >= last_bucket_command_idx) {
				last_bucket_command_idx = ++i;
			}

			return;
		}
	}

	if (g_t4p_debug_watch_item >= 0) {
		fprintf(stderr, "BUCKET: item=%d tpage=%d mode=OVERFLOW (pool exhausted, scratch bucket never submitted)\n",
		        g_t4p_debug_watch_item, tpage);
		fflush(stderr);
	}

	// T4Plus: overflowing the bucket pool drops the primitive instead of
	// aborting — texture-heavy scenes lose a face for a frame, which beats a
	// fatal error. The scratch bucket is never submitted for rendering.
	static TEXTUREBUCKET overflow_bucket;
	static bool overflow_warned = false;

	if (!overflow_warned) {
		overflow_warned = true;
		Log(1, "FindBGFXBucket: bucket pool exhausted (%d); dropping primitives", MAX_BUCKETS);
		fprintf(stderr, "FindBGFXBucket: bucket pool exhausted (%d); dropping primitives\n", MAX_BUCKETS);
	}

	overflow_bucket.tpage = tpage;
	overflow_bucket.nVtx = 0;
	*Vpp = overflow_bucket.vtx;
	*nVtxpp = &overflow_bucket.nVtx;
}

void AddBGFXSortList(bool clear_depth_buffer) {
	SORTLIST* pSort;
	GFXTLBUMPVERTEX* vtx;
	GFXTLBUMPVERTEX* bVtx;
	int32_t num;
	int16_t nVtx = 0, tpage, drawtype;

	if (!SortCount)
		return;

	bgfx::setState(BGFX_STATE_BLEND_ALPHA);
	bgfx::setState(BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_SRC_ALPHA, BGFX_STATE_BLEND_INV_SRC_ALPHA));
	{
		pSort = SortList[0];

		for (num = 0; num < SortCount; num++) {
			pSort = SortList[num];

			if (pSort->drawtype == 0 || pSort->drawtype == 1 || pSort->drawtype == 4)
				break;
		}

		bVtx = &sort_buffer_vertex_buffer[(SORT_BUFFER_VERT_COUNT * last_sort_vertex_buffer_idx) + last_sort_vertex_buffer_offset];

		tpage = pSort->tpage;
		drawtype = pSort->drawtype;
		sort_batch_fogged = (pSort->polytype & SORT_POLYTYPE_FOGGED) != 0;

		for (; num < SortCount; num++) {
			pSort = SortList[num];

			if (pSort->drawtype == 0 || pSort->drawtype == 1 || pSort->drawtype == 4) {
				if (pSort->drawtype == drawtype && pSort->tpage == tpage &&
				        ((pSort->polytype & SORT_POLYTYPE_FOGGED) != 0) == sort_batch_fogged) {
					vtx = (GFXTLBUMPVERTEX*)(pSort + 1);
					total_sort_verts_in_current_buffer += pSort->nVtx;

					if (total_sort_verts_in_current_buffer >= SORT_BUFFER_VERT_COUNT) {
						AddBGFXDrawSortCommand(&sort_buffer_vertex_buffer[(SORT_BUFFER_VERT_COUNT * last_sort_vertex_buffer_idx) + last_sort_vertex_buffer_offset], nVtx, tpage, drawtype);
						nVtx = 0;

						last_sort_vertex_buffer_offset = 0;
						last_sort_vertex_buffer_idx++;

						bVtx = &sort_buffer_vertex_buffer[(SORT_BUFFER_VERT_COUNT * last_sort_vertex_buffer_idx) + last_sort_vertex_buffer_offset];
						total_sort_verts_in_current_buffer = 0;
					}

					// Diagnostic: tap the final vertex bytes headed to the GPU for
					// drawtype-1 sorted quads (the text path). This is the last
					// CPU-side point in the pipeline, so it splits "wrong data
					// written" from "right data ignored by the GPU" in one run -
					// which is exactly the split the sorted-quad colour bug needed.
					if (T4P_GETENV("T4P_DEBUG_SORT_COLOR_TAP") && pSort->drawtype == 1) {
						static uint32_t tap_frame = 0;
						if (GlobalCounter != tap_frame && (GlobalCounter % 30) == 0) {
							tap_frame = GlobalCounter;
							fprintf(stderr, "SORTTAP: gc=%u tpage=%d nVtx=%d color=%#010x specular=%#010x sx=%.1f sy=%.1f sz=%.1f rhw=%f tu=%.3f tv=%.3f\n",
							        (uint32_t)GlobalCounter, (int32_t)pSort->tpage, (int32_t)pSort->nVtx,
							        vtx->color, vtx->specular, vtx->sx, vtx->sy, vtx->sz, vtx->rhw, vtx->tu, vtx->tv);
							fflush(stderr);
						}
					}

					for (int32_t i = 0; i < pSort->nVtx; i++, vtx++, bVtx++) {
						bVtx->sx = vtx->sx;
						bVtx->sy = vtx->sy;
						bVtx->sz = vtx->sz;
						bVtx->rhw = vtx->rhw;
						bVtx->color = vtx->color;
						bVtx->specular = vtx->specular;
						bVtx->tu = vtx->tu;
						bVtx->tv = vtx->tv;
						bVtx->tx = vtx->tx;
						bVtx->ty = vtx->ty;
						nVtx++;
					}
				} else {
					AddBGFXDrawSortCommand(&sort_buffer_vertex_buffer[(SORT_BUFFER_VERT_COUNT * last_sort_vertex_buffer_idx) + last_sort_vertex_buffer_offset], nVtx, tpage, drawtype);	//inlined
					drawtype = pSort->drawtype;
					tpage = pSort->tpage;
					sort_batch_fogged = (pSort->polytype & SORT_POLYTYPE_FOGGED) != 0;

					while (last_sort_vertex_buffer_offset + pSort->nVtx >= SORT_BUFFER_VERT_COUNT - 4) {
						last_sort_vertex_buffer_offset = 0;
						last_sort_vertex_buffer_idx++;

						if (last_sort_vertex_buffer_idx >= MAX_SORT_BUFFERS) {
							// Same reasoning as the sort-command overrun above:
							// drop the rest of this frame's sorted geometry
							// rather than ending the session.
							static bool vb_warned = false;
							if (!vb_warned) {
								vb_warned = true;
								Log(0, "Sort vertex buffers full (%d) - dropping the rest of this frame's sorted geometry.",
								    MAX_SORT_BUFFERS);
								fprintf(stderr, "T4P_SORT_OVERFLOW: sort vertex buffers full (%d) - dropping remaining sorted geometry\n",
								        MAX_SORT_BUFFERS);
								fflush(stderr);
							}
							last_sort_vertex_buffer_idx = MAX_SORT_BUFFERS - 1;
							sort_batch_fogged = false;
							return;
						}
					}

					bVtx = &sort_buffer_vertex_buffer[(SORT_BUFFER_VERT_COUNT * last_sort_vertex_buffer_idx) + last_sort_vertex_buffer_offset];
					nVtx = 0;
					num--;
				}
			}
		}


		if (nVtx)
			AddBGFXDrawSortCommand(&sort_buffer_vertex_buffer[(SORT_BUFFER_VERT_COUNT * last_sort_vertex_buffer_idx) + last_sort_vertex_buffer_offset], nVtx, tpage, drawtype);	//inlined

		for (num = SortCount - 1; num >= 0; num--) {
			pSort = SortList[num];

			if (IsBlendedPassDrawtype(pSort->drawtype))
				break;
		}

		tpage = pSort->tpage;
		drawtype = pSort->drawtype;
		sort_batch_fogged = (pSort->polytype & SORT_POLYTYPE_FOGGED) != 0;
		bVtx = &sort_buffer_vertex_buffer[(SORT_BUFFER_VERT_COUNT * last_sort_vertex_buffer_idx) + last_sort_vertex_buffer_offset];
		nVtx = 0;

		for (; num >= 0; num--) {
			pSort = SortList[num];

			if (IsBlendedPassDrawtype(pSort->drawtype)) {
				if (pSort->tpage == tpage && pSort->drawtype == drawtype &&
				        ((pSort->polytype & SORT_POLYTYPE_FOGGED) != 0) == sort_batch_fogged) {
					vtx = (GFXTLBUMPVERTEX*)(pSort + 1);
					total_sort_verts_in_current_buffer += pSort->nVtx;

					if (total_sort_verts_in_current_buffer >= SORT_BUFFER_VERT_COUNT) {
						AddBGFXDrawSortCommand(&sort_buffer_vertex_buffer[(SORT_BUFFER_VERT_COUNT * last_sort_vertex_buffer_idx) + last_sort_vertex_buffer_offset], nVtx, tpage, drawtype);
						nVtx = 0;

						last_sort_vertex_buffer_offset = 0;
						last_sort_vertex_buffer_idx++;

						bVtx = &sort_buffer_vertex_buffer[(SORT_BUFFER_VERT_COUNT * last_sort_vertex_buffer_idx) + last_sort_vertex_buffer_offset];
						total_sort_verts_in_current_buffer = 0;
					}

					for (int32_t i = 0; i < pSort->nVtx; i++, vtx++, bVtx++) {
						bVtx->sx = vtx->sx;
						bVtx->sy = vtx->sy;
						bVtx->sz = vtx->sz;
						bVtx->rhw = vtx->rhw;
						bVtx->color = vtx->color;
						bVtx->specular = vtx->specular;
						bVtx->tu = vtx->tu;
						bVtx->tv = vtx->tv;
						bVtx->tx = vtx->tx;
						bVtx->ty = vtx->ty;
						nVtx++;
					}
				} else {
					AddBGFXDrawSortCommand(&sort_buffer_vertex_buffer[(SORT_BUFFER_VERT_COUNT * last_sort_vertex_buffer_idx) + last_sort_vertex_buffer_offset], nVtx, tpage, drawtype);	//inlined
					tpage = pSort->tpage;
					nVtx = 0;
					drawtype = pSort->drawtype;
					sort_batch_fogged = (pSort->polytype & SORT_POLYTYPE_FOGGED) != 0;

					bVtx = &sort_buffer_vertex_buffer[(SORT_BUFFER_VERT_COUNT * last_sort_vertex_buffer_idx) + last_sort_vertex_buffer_offset];
					num++;
				}
			}
		}

		if (nVtx)
			AddBGFXDrawSortCommand(&sort_buffer_vertex_buffer[(SORT_BUFFER_VERT_COUNT * last_sort_vertex_buffer_idx) + last_sort_vertex_buffer_offset], nVtx, tpage, drawtype);	//inlined
	}

	sort_batch_fogged = false;
	AddBGFXDrawCommand(true, clear_depth_buffer);
}
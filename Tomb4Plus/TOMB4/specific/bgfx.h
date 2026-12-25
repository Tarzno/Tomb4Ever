#pragma once

#include <bgfx/bgfx.h>

#define MAX_SORT_BUFFERS 64
#define SORT_BUFFER_VERT_COUNT 4096 * 3
// One entry per SORTED (alpha/additive) primitive in a frame. 32768 was enough
// for interior play but not for a wide-open aerial view: Movement At The
// Monastery's flying finale looks down on the whole town at once, and its
// foliage alone overran this and killed the game with "Overrun max sort
// commands". Raised 4x (~3 MB); the overrun is also survivable now - see
// AddBGFXDrawSortCommand.
#define MAX_SORT_DRAW_COMMANDS 131072

// Raised from 8 for the ring-inventory backdrop, which adds two commands to the
// frame (flush the world, then a depth-clear marker) on top of what
// S_OutputPolyList already emits - and that alone was close to the old ceiling,
// so opening the inventory hit "Exceeded maximum draw commands" immediately.
//
// This is a genuine CAPACITY, not an id space: the array is indexed by
// current_draw_commands, which is reset every frame by ClearBGFXDrawCommand.
// The struct is a few bytes, so the headroom is free.
//
// Keep in step with MAX_OVERLAY_VIEWS in bgfx.cpp: each clear_depth_buffer
// command consumes one bgfx view, and a command that wants a clear it cannot
// get is silently drawn WITHOUT it - which looks like a depth bug, not a limit.
#define MAX_DRAW_COMMANDS 16

extern uint32_t bgfx_clear_col;

// One picture on a black window, drawn and presented at once - no game frame around it, no fog, no fade,
// and whatever flipeffect 54 hides (the video player, log 1268). `shot`: a file for the screenshot, or null.
// The player's screenshot (F12, log 1286): the next drawn frame as "<level> - <date> <time>.png" in the game's
// screenshots folder.
void BGFXRequestPlayerScreenshot();

void BGFXPresentPicture(bgfx::TextureHandle texture, float x, float y, float w, float h, const char *shot);

extern float bgfx_fog_color[4];
extern float bgfx_volumetric_fog_color[4];
extern float bgfx_fog_parameters[4];

extern uint32_t total_sort_verts_in_current_buffer;
extern uint32_t last_sort_command_idx;
extern uint32_t last_sort_vertex_buffer_idx;
extern uint32_t last_sort_vertex_buffer_offset;

extern bgfx::ProgramHandle m_outputVTLTexProgram;
extern bgfx::ProgramHandle m_outputVTLTexAlphaClippedProgram;
extern bgfx::ProgramHandle m_outputVTLTexAlphaBlendedProgram;
extern bgfx::ProgramHandle m_outputVTLAlphaProgram;

extern bgfx::UniformHandle s_texColor;
extern bgfx::VertexLayout ms_outputBucketVertexLayout;

extern GFXTLBUMPVERTEX* sort_buffer_vertex_buffer;
extern bgfx::DynamicVertexBufferHandle sort_buffer_vertex_handle[MAX_SORT_BUFFERS];

// The TrueType glyph atlas lives OUTSIDE Textures[]: inserting it there (the
// old scheme) shifted every `nTextures - N` texture reference the moment the
// first TTF text drew - e.g. specificfx.cpp's nTextures-3 quad then rendered
// the raw glyph atlas on screen (a garbled block of white letters). Sorted
// quads reference it via this sentinel tpage instead, which
// AddBGFXDrawSortCommand resolves to the handle below.
// Three faces: [0] = the level's WindowsFont face (title cards), [1] = the
// optional narration override face (mod config narration_ttf_font), [2] = the
// fixed-pitch fallback face used when a WindowsFont names a face that does not
// resolve AND sets WFF_FORCE_FIXED_PITCH (see NGSetTrueTypeWindowsFontFace).
// [3] = the face a WindowsFont record explicitly NAMES, when that is a real
// installed face and not the one [0] already baked - a level defines several
// WindowsFont records and they need not share a typeface (Mists of Avalon:
// font 1 is Viner Hand ITC, fonts 2-4 are Arial).
// Since 2026-09-19 the TrueType renderer bakes one atlas PER (face, pixel
// size, horizontal stretch) instead of one per face at three fixed sizes, so
// the sentinel addresses an atlas SLOT, not a face: slot N is
// NG_TTF_ATLAS_TPAGE - N, N < NG_TTF_ATLAS_SLOTS. The slot count is bounded
// above by NG_MONOSCREEN_TPAGE (0x7fc0), which must stay outside the range.
#define NG_TTF_ATLAS_TPAGE 0x7ffe
// Behind the size atlases stand the pages of the renderer for other scripts, which
// bakes single glyphs as they are asked for (specific/trng_unicode_text.cpp, log 1324).
#define NG_TTF_SIZE_ATLAS_SLOTS 24
#define NG_TTF_UNICODE_SLOTS 4
#define NG_TTF_ATLAS_SLOTS (NG_TTF_SIZE_ATLAS_SLOTS + NG_TTF_UNICODE_SLOTS)
extern bgfx::TextureHandle ng_ttf_atlas_texture[NG_TTF_ATLAS_SLOTS];

// Sentinel tpage for the captured "MonoScreen" still - the frozen game scene
// blitted behind the ring inventory / pause / load-save menus. Like the TTF
// atlas above it lives OUTSIDE Textures[]: it is the colour attachment of an
// offscreen framebuffer (BGFXGetMonoSceneTexture), so a sorted quad drawn with
// this tpage samples the last captured frame. AddBGFXDrawSortCommand resolves
// it to that handle. Kept well clear of the TTF sentinels (0x7ffe..0x7ffc).
#define NG_MONOSCREEN_TPAGE 0x7fc0


extern bgfx::TextureHandle ng_monoscreen_texture;

struct BGFXSortDrawCommand {
	uint32_t draw_type = 0;
	uint32_t buffer_offset = 0;
	uint32_t buffer_id = 0;
	uint32_t count = 0;
	bgfx::TextureHandle texture;
	bool unfogged = false;   // drawn with no distance fog (bgfx_sort_unfogged when queued)
};

// While true, sort commands are made UNFOGGED: the shader applies no distance fog
// to them. Set around the flush of the inventory backdrop layer (S_DisplayMonoScreen,
// log 977): TRNG's background is a GDI blit and the exe's backdrop tiles carry a
// fog alpha of 0xFF - and the captured scene already holds its own fog.
extern bool bgfx_sort_unfogged;

// TRNG takes the fog away while the inventory, the pause or the load / save screen is
// up: its CreateMonoScreen hook (patch 0xB6) puts the fog's range at 13 to 40 blocks
// before anything else, FreeMonoScreen's (0xB7) puts the level's back (0x1005cb67 in
// 1.3.0.7; the same two numbers in 1.2.2.6 and 1.2.2.7; log 1039). The ring's items
// stand far nearer than that. True while such a screen is up in a TRNG game - and not while the
// frozen game scene behind it is being rendered, which has the level's fog.
extern bool BGFXMenuUnfogged();

struct BGFXDrawCommand {
	bool is_sorted_command = false;
	bool clear_depth_buffer = false;
	size_t last_idx = 0;
	bool unfogged = false;   // BGFXMenuUnfogged() when it was made: no distance fog on its buckets
	// Which framebuffer this command's view renders into. BGFX_INVALID_HANDLE
	// (the default) means the backbuffer, so every normal frame leaves this
	// untouched and RenderBGFXDrawLists behaves exactly as before. It is set
	// away from the backbuffer only during a MonoScreen capture (the world is
	// rendered into the offscreen scene FB), see BGFXSetCommandTargetFramebuffer.
	bgfx::FrameBufferHandle target_fb = BGFX_INVALID_HANDLE;
};

extern BGFXSortDrawCommand *sort_draw_commands;

extern void SetupOutputBucketVertexLayout();

extern void InitializeBGFX();
extern void ShutdownBGFX();

extern void SetupBGFXOutputPolyList();
extern void RenderBGFXDrawLists();

extern void StartBGFXFrame();
extern void EndBGFXFrame();

extern void AddBGFXDrawCommand(bool is_sorted_command, bool clear_depth_buffer);
extern void AddBGFXDrawSortCommand(GFXTLBUMPVERTEX* info, int16_t num_verts, int16_t texture, int16_t type);
extern void ClearBGFXDrawCommand();

extern void FindBGFXBucket(int32_t tpage, GFXTLBUMPVERTEX** Vpp, int32_t** nVtxpp);
extern void AddBGFXSortList(bool clear_depth_buffer);
uint32_t NGDebugBucketCount();

// MonoScreen capture (frozen game scene behind the inventory / pause / load-save
// menus). The offscreen scene framebuffer is created lazily at render resolution
// and recreated if the resolution changes.
//
//  - BGFXSetCommandTargetFramebuffer: tag subsequently-created draw commands so
//    their views render into the given framebuffer. Pass the scene FB before
//    building the world, then BGFX_INVALID_HANDLE (backbuffer) again afterwards.
//  - BGFXGetMonoSceneFramebuffer / BGFXGetMonoSceneTexture: the scene FB and its
//    sampleable colour attachment (also reachable via NG_MONOSCREEN_TPAGE).
//  - BGFXHasMonoSceneCapture: true once a frame has been captured into it.
extern bgfx::FrameBufferHandle BGFXGetMonoSceneFramebuffer();
extern bgfx::TextureHandle BGFXGetMonoSceneTexture();
extern void BGFXSetCommandTargetFramebuffer(bgfx::FrameBufferHandle fb);
extern void BGFXMarkMonoSceneCaptured();
extern void BGFXInvalidateMonoSceneCapture();
extern bool BGFXHasMonoSceneCapture();
// Draw the MonoScreen backdrop through the greyscale program (tomb4's
// "original" inventory background). Set by NGDrawMonoSceneBackdrop.
extern bool bgfx_monoscreen_greyscale;
// Draw it through TRNG's colour effects (log 1216): the bits that a 0 bit and a 1 bit of the
// scene become, red / green / blue. Set by NGDrawMonoSceneBackdrop; grey comes first.
struct BGFXSceneBits {
	bool on = false;
	uint8_t of_zero[3] = { 0, 0, 0 };
	uint8_t of_one[3] = { 255, 255, 255 };
};
extern BGFXSceneBits bgfx_monoscreen_bits;

// CPU read-back of that frozen scene, for the picture TRNG stores inside each
// savegame (Customize=CUST_INNER_SCREENSHOT). Kicked off automatically when the
// scene is captured - i.e. when the inventory / pause / load-save screen opens -
// so the pixels are already down by the time a slot is chosen and saving never
// waits on the GPU. Pixels are BGRA8, top row first, at render resolution.
// Returns nullptr until the read-back's frame has passed.
// Ask for the next presented frame's BACK BUFFER on the CPU - the picture the
// player is actually looking at. Used for TRNG's Customize=CUST_INNER_SCREENSHOT,
// which stores a picture of the GAME inside each savegame, so it must be grabbed
// during gameplay rather than from the menu that writes the save. Pixels are
// BGRA8, top row first; the grab lands a frame or two later and the previous one
// stays readable until it does.
extern void BGFXRequestBackbufferGrab();
extern bool BGFXBackbufferGrabPending();

// The binoculars' light meter (log 1215). TRNG reads 8 x 8 points in the middle quarter of the
// screen before it draws the binoculars' picture: the mean of each point's brightest colour,
// 0..255. Read here from the finished frame, two or three frames later, without the points the
// picture covers (bit x * 8 + y). -1 until the first reading is there.
extern void BGFXRequestLightMeter(uint64_t covered_points);
extern int32_t BGFXLightMeterValue();
extern void BGFXResetLightMeter();
extern const uint8_t* BGFXBackbufferGrabPixels(int32_t* out_width, int32_t* out_height);

extern void BGFXRequestSceneReadback();
extern bool BGFXSceneReadbackReady();
extern const uint8_t* BGFXSceneReadbackPixels(int32_t* out_width, int32_t* out_height);
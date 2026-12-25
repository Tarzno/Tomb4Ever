#pragma once
#include "../global/types.h"

typedef void(TR_CDECL* rgbfunc)(uint8_t*, uint8_t*, uint8_t*);

bgfx::TextureHandle CreateTexturePage(int32_t w, int32_t h, int32_t MipMapCount, int32_t* pSrc, rgbfunc RGBM, int32_t format, bool force_bilinear = false);
void FreeTextures();

extern TEXTURE* Textures;
extern int32_t nTextures;

// Bumped once every time FreeTextures() tears the whole Textures[] pool
// down (level load/reload/retry - FreeLevel -> FreeTextures, then rebuilt
// from scratch with a new index layout). Anything that caches a texture
// page INDEX across frames (e.g. a dynamically-loaded BMP popup) must
// invalidate that cache when this changes, or it'll silently keep pointing
// at whatever texture happens to occupy that same numeric slot after the
// rebuild - confirmed via a real screenshot where a stale cached popup
// index ended up sampling the (also-reshuffled) font atlas instead of the
// intended image, rendering as font-glyph "soup" mid-session.
extern int32_t g_texture_pool_generation;

#pragma once
#include "../global/types.h"

extern bool using_multi_color_fog_bulbs;

TR_FORCE_INLINE void CalculateVertexSpecular(
    FVECTOR vPos,
    float DistanceFogStart,
    float DistanceFogEnd,
    int32_t* cR,
    int32_t* cG,
    int32_t* cB,
    int32_t* sR,
    int32_t* sG,
    int32_t* sB,
    int32_t* sA,
    // CUST_FIX_WATER_FOG_BUG: skip the distance-fog term for this vertex, but
    // keep the overbright/specular split it also computes. An explicit flag
    // rather than a pushed-out-of-range DistanceFogStart, so nobody has to
    // re-derive that the rest of the formula tolerates the sentinel.
    bool ignore_distance_fog = false,
    // A water-surface vertex: the exe stores its colour unsplit - no doubling, no overbright
    // (0x470892..0x4708CF; FLEP's rule path 0x816A40 too). Only the fog alpha is computed.
    bool unsplit = false);

// The retail game's train fog and horizon (log 1079): not in a level editor game.
bool T4PTrainFog();
void ProcessObjectMeshVertices(MESH_DATA* mesh);
void ProcessStaticMeshVertices(MESH_DATA* mesh, int32_t painted_ambient = 0);
void ProcessTrainMeshVertices(MESH_DATA* mesh);
void ProcessPickupMeshVertices(MESH_DATA* mesh);
void phd_PutPolygons(int16_t* objptr, int32_t clip);
extern float T4PReflectionScale;   // 1 outside DrawAnimatingItem's scaled slots (log 1251)
void phd_PutPolygons_train(int16_t* objptr, int32_t x);
void _InsertRoom(ROOM_INFO* r);
// `next_level`: the level that will be loaded, -1 for none - its loading bar shows.
void RenderLoadPic(int32_t next_level);
// The author's loading picture of `level` (Customize=CUST_BACKGROUND, BKGDT_LOADING_LEVEL; log 1217),
// for its time. Right before the loading thread starts, where TRNG's patch 0xDC is.
void NGShowLoadingPicture(int32_t level);
void S_InitialisePolyList();
void phd_PutPolygonsPickup(int16_t* objptr, float x, float y, int32_t color);
void phd_PutPolygonSkyMesh(int16_t* objptr, int32_t clipstatus);
void S_DrawPickup(int16_t object_number);
int32_t S_GetObjectBounds(int16_t* bounds);
void do_boot_screen(int32_t language);
void NGShowLoadBmpScreen(uint32_t hold_ms);
bool TrepShowPictureUntilKey(const char* relative_path);   // FURR DRAW_BMP (log 889)
void S_AnimateTextures(int32_t n);
int32_t S_DumpScreen();
void S_OutputPolyList();
// The next S_OutputPolyList draws the author's title picture and the held-back list (log 1214).
void S_NextListHasTitlePicture();
// The next S_OutputPolyList draws the held-back list, a diary's page, over its whole scene (log 1256);
// while the page still grows, the copied screen texts and bars come between the two (log 1227).
void S_NextListHasDiaryPage(bool grows);
void StashSkinVertices(int32_t node);
void SkinVerticesToScratch(int32_t node);
int32_t GetRenderScale(int32_t unit);
int32_t GetRenderScaleWidth(int32_t unit);
int32_t GetRenderScaleHeight(int32_t unit);
int32_t GetFixedScale(int32_t unit);

extern int32_t GlobalAlpha;
extern int32_t g_t4p_debug_watch_item;
extern int32_t g_t4p_debug_objbounds_verbose;
extern int32_t GlobalAmbient;

extern float AnimatingTexturesV[16][8][3];
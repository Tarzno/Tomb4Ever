#pragma once
#include "../global/types.h"
#include <vector>

#define MAXIMUM_CLIPPER_BUFFER_SIZE 20
#define MAXIMUM_LEVEL_FOGBULBS 64 // Original was 20

#define MAXIMUM_ACTIVE_FOGBULBS 32 // Original was 5
#define MAXIMUM_ACTIVE_FXBULBS 32 // Original was 5

void HWR_DrawSortList(GFXTLBUMPVERTEX *info, int16_t num_verts, int16_t texture, int16_t type);
void DrawSortList();
void CreateFogPos(FOGBULB_STRUCT* FogBulb);
void ControlFXBulb(FOGBULB_STRUCT* FogBulb);
void CreateFXBulbs();
void ClearFXFogBulbs();
void TriggerFXFogBulb(int32_t x, int32_t y, int32_t z, int32_t FXRad, int32_t density, int32_t r, int32_t g, int32_t b, int32_t room_number);
bool IsVolumetric();
int32_t ExeVolumetricSetting();   // -1 = the player's setting decides (log 905)
bool TransparentFacesUnfogged();  // TRNG's fog switch for the additive draw case is on in this level (log 943)
bool DrawtypeUsesAdditiveCase(int32_t drawtype);   // type 2, or a FLEP type drawn through it

// SORTLIST::polytype, high bit: the distance fog lies on this face (logs 1039, 1040).
// The exe's fog is Direct3D's vertex fog: what ProcessVertices transforms gets it -
// rooms, objects and statics, the horizon's mesh. A face the game makes itself - fire,
// smoke, sparks, splashes, blood, shadows, debris, the sky's layers, text, a bar, a sight -
// has the fog alpha 0xFF written into its vertices by the routine that makes it, and
// shines through the fog undimmed (a rope and the train level's ground strip write an
// alpha of their own); TRNG's pictures and WindowsFont text are GDI. This port's
// shader fogs by depth, so it has to be told: a sorted face gets the fog only inside a
// T4PFoggedFaces scope, and those stand round the routines that draw rooms and meshes.
// A face of a texture bucket always gets it; nothing else may be put there.
#define SORT_POLYTYPE_FOGGED 0x100
extern bool t4p_fogged_faces;
struct T4PFoggedFaces {
	bool saved;
	T4PFoggedFaces() : saved(t4p_fogged_faces) { t4p_fogged_faces = true; }
	~T4PFoggedFaces() { t4p_fogged_faces = saved; }
};
int32_t DistCompare(const void* a, const void* b);
void InitialiseFogBulbs();
void OmniEffect(GFXTLVERTEX* v);
void OmniFog(GFXTLVERTEX* v, bool multi_colour_fog);
void AddTriClippedSorted(GFXTLVERTEX* v, int16_t v0, int16_t v1, int16_t v2, TEXTURESTRUCT* tex, int32_t double_sided);
void AddQuadClippedSorted(GFXTLVERTEX* v, int16_t v0, int16_t v1, int16_t v2, int16_t v3, TEXTURESTRUCT* tex, int32_t double_sided);
void AddLineClippedSorted(GFXTLVERTEX* v0, GFXTLVERTEX* v1, int16_t drawtype);
void InitialiseSortList();
// Takes the entries from `first` on out of the sort list and keeps them; AddHeldSortList puts all
// that were kept back into the (new) list, in their order (log 1214).
void HoldBackSortList(int32_t first);
void AddHeldSortList();
// The same in parts, for a caller that keeps the copy itself: the entries from `first` on
// appended to `records`, copied ones put into the list, the list cut short (log 1227).
void CopySortList(int32_t first, std::vector<char>* records);
void AddSortRecords(const std::vector<char>& records);
void CutSortList(int32_t first);
// The entries from `first` on, laid out for the whole screen, shrunk into a rectangle (pixels);
// what reaches past the screen's edge is cut there first, as in a page drawn on a bitmap.
void FitSortListInRect(int32_t first, int32_t x, int32_t y, int32_t w, int32_t h);
void DoSort(int32_t left, int32_t right, SORTLIST** list);
void SortPolyList(int32_t count, SORTLIST** list);
void mD3DTransform(FVECTOR* vec, GFXMATRIX* mx);
void AddClippedPoly(GFXTLBUMPVERTEX* dest, int32_t nPoints, GFXTLBUMPVERTEX* v, TEXTURESTRUCT* pTex);
void AddTriClippedZBuffer(GFXTLVERTEX* v, int16_t v0, int16_t v1, int16_t v2, TEXTURESTRUCT* tex, int32_t double_sided);
void AddQuadClippedZBuffer(GFXTLVERTEX* v, int16_t v0, int16_t v1, int16_t v2, int16_t v3, TEXTURESTRUCT* tex, int32_t double_sided);
void SubdivideEdge(GFXTLVERTEX* v0, GFXTLVERTEX* v1, GFXTLVERTEX* v, int16_t* c, float tu1, float tv1, float tu2, float tv2, float* tu, float* tv);
void SubdivideQuad(GFXTLVERTEX* v0, GFXTLVERTEX* v1, GFXTLVERTEX* v2, GFXTLVERTEX* v3, TEXTURESTRUCT* tex, int32_t double_sided, int32_t steps, int16_t* c);
void SubdivideTri(GFXTLVERTEX* v0, GFXTLVERTEX* v1, GFXTLVERTEX* v2, TEXTURESTRUCT* tex, int32_t double_sided, int32_t steps, int16_t* c);
void AddTriSubdivide(GFXTLVERTEX* v, int16_t v0, int16_t v1, int16_t v2, TEXTURESTRUCT* tex, int32_t double_sided);
void AddQuadSubdivide(GFXTLVERTEX* v, int16_t v0, int16_t v1, int16_t v2, int16_t v3, TEXTURESTRUCT* tex, int32_t double_sided);
void CalcColorSplit(GFXCOLOR s, GFXCOLOR* r);

extern GFXTLBUMPVERTEX XYUVClipperBuffer[MAXIMUM_CLIPPER_BUFFER_SIZE];
extern int32_t g_t4p_dbg_dump_static_faces;
extern GFXTLBUMPVERTEX zClipperBuffer[MAXIMUM_CLIPPER_BUFFER_SIZE];

extern FOGBULB_STRUCT FogBulbs[MAXIMUM_LEVEL_FOGBULBS];
extern int32_t NumLevelFogBulbs;

extern int32_t nPolys;
extern int32_t nClippedPolys;
extern int32_t DrawPrimitiveCnt;

// TRLE: increased size (x16)
#define MAXIMUM_SORT_LIST_SIZE 16384 * 16
#define MAXIMUM_SORT_BUFFER_SIZE 655360 * 16

extern SORTLIST* SortList[MAXIMUM_SORT_LIST_SIZE];
extern int32_t SortCount;

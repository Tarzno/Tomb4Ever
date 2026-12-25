#pragma once
#include "../global/types.h"

void S_CalculateStaticMeshLight(int32_t x, int32_t y, int32_t z, int32_t shade, ROOM_INFO* r, int32_t slot_number);
void InitItemDynamicLighting(ITEM_INFO* item);
void mApplyMatrix(float* matrix, FVECTOR* start, FVECTOR* dest);
void mApplyTransposeMatrix(float* matrix, FVECTOR* start, FVECTOR* dest);
void CreateLightList(ITEM_INFO* item);
void FadeLightList(PCLIGHT* lights, int32_t nLights);
void InitObjectLighting(ITEM_INFO* item);
void CalcAmbientLight(ITEM_INFO* item);
void ResetLighting();

// The lamp of the binoculars and the vehicles' headlights (LaraTorch, camera.cpp),
// as the exe's Direct3D spot light: yellow, cone 0.25 / 1.25 radians, its light
// falling in a straight line to nothing at `range` (exe 0x47740E rooms, 0x477719
// objects; log 1043).
struct TORCH_BEAM {
	bool on;
	FVECTOR pos;     // rooms: world; objects: placed for the mesh (MeshPoint, log 1088), then camera space (MeshLightsToView)
	FVECTOR dir;     // length 1
	float range;
	float level;     // the light at the lamp, 0..255 (more for the boats')
	float tint[3];   // of it in red, green and blue: 1, 1, 0 - or FlexiblePatcher's headlight record (log 1311)
};

bool TorchBeamForRooms(TORCH_BEAM* beam);
// What a vertex gets of it before its colour. No normal: lit from any side.
float TorchBeamLight(const TORCH_BEAM* beam, const FVECTOR* vertex, const FVECTOR* normal);
// Of that in one channel (0 red, 1 green, 2 blue), 0..255.
int32_t TorchBeamChannel(const TORCH_BEAM* beam, float light, int32_t channel);
// Added as Direct3D adds its lights: no further than 255.
int32_t TorchBeamAdd(int32_t colour, int32_t light);

// A light that shines from a point, as the exe's Direct3D point light: its colour
// where it burns, a straight line down to nothing at `range`, times how squarely
// the surface faces it. No shadows. The dynamic lights - a flare, a fire, a gun
// flash, an explosion (0x4772D3 rooms, 0x477560 objects; log 1044) - and, on
// objects, the level's own bulbs (0x476E30; log 1046).
struct LIGHT_BULB {
	FVECTOR pos;     // rooms: world; objects: placed for the mesh (MeshPoint, log 1088), then camera space (MeshLightsToView)
	float range;
	float sqr_range;
	float r, g, b;   // 0..255; the level's bulbs twice that
};

// One of the level's spot lights, on objects (0x476EFE): a bulb that shines only
// inside its cone - whole up to the inner edge, nothing past the outer one.
struct LIGHT_SPOT_BULB {
	LIGHT_BULB bulb;
	FVECTOR dir;       // the way it shines, placed for the mesh, then camera space; length 1
	float cos_inner;   // the cosines of the half angles
	float cos_outer;
};

int32_t DynamicBulbsForRooms(LIGHT_BULB* list);
// Adds what a vertex gets of the lights; 0..255 and more - the caller caps the sum.
void BulbLight(const LIGHT_BULB* list, int32_t count, const FVECTOR* vertex, const FVECTOR* normal,
               float* r, float* g, float* b);

// Does any light but the ambient one fall on the mesh being drawn, and what a vertex
// gets of them all (the lamp apart: TorchBeamLight); adds, and the caller caps the sum.
bool MeshIsLit();
void MeshLight(const FVECTOR* vertex, const FVECTOR* normal, float* r, float* g, float* b);

// Direct3D lights a mesh in CAMERA space (log 1084): the mesh's lights and its lamp
// are placed for it, then carried into camera space once before its vertices are lit;
// a vertex is lit where D3DMView puts it, with its normal carried by MeshNormalToView.
// Placed (log 1088) in the level as the camera the mesh is built on sees it, and carried
// by that camera's matrix: for a mesh that only turns and moves, exactly where the exe
// and Direct3D put a light (Lara's poison included); on a SCALED mesh (the spikes and
// raising blocks, ClassicInventory's ring, TRNG's scaled statics) where the light is,
// not at the scale squared as the original's placement by the mesh's transpose.
void MeshLightsToView();
void MeshNormalToView(const FVECTOR* normal, FVECTOR* out);

// Where a light is placed for the mesh being drawn (ResetLighting, log 1088), [row][column]:
// a point of the level less the mesh's place times MeshLightPlace; a vertex of the mesh
// times D3DMView's 3 x 3, then MeshLightBaseInverse, is in the same frame (FLEP's static
// light, ProcessStaticMeshVertices).
extern float MeshLightPlace[3][3];
extern float MeshLightBaseInverse[3][3];
// T4P_DEBUG_LIGHT_SCALE_SQUARED=1: the original's placement, the scale squared on a scaled mesh.
bool T4PLightScaleSquared();

extern ITEM_INFO* current_item;
extern int32_t StaticMeshShade;
extern int32_t StaticMeshNumber;
extern int32_t ambientR, ambientG, ambientB;

extern FVECTOR lGlobalMeshPos;
extern TORCH_BEAM MeshTorchBeam;   // the lamp for the mesh being drawn (ResetLighting / InitItemDynamicLighting)
extern SUNLIGHT_STRUCT SunLights[64];   // the mesh's suns, and the sun of a pickup on the screen (phd_PutPolygonsPickup)
extern int32_t nSunLights;

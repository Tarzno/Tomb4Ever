#include "../tomb4/pch.h"
#include "lighting.h"
#include "dxshell.h"
#include "3dmath.h"
#include "function_stubs.h"
#include "d3dmatrix.h"
#include "../game/objects.h"
#include "../game/control.h"
#include "../game/delstuff.h"
#include "../game/effect2.h"
#include "../game/camera.h"
#include "function_table.h"
#include "../game/draw.h"
#include "winmain.h"
#include "../game/lara.h"
#include "../game/newinv.h"
#include "../game/trng/trng_flep_patches.h"
#include "../game/trng/trng_flep_triggers.h"
#include <algorithm>
#include <cmath>

ITEM_INFO* current_item;
int32_t StaticMeshShade;
// The slot of the static (or of the item drawn like one) being lit - what a
// FLEP type-5 vertex shader rule names (the patch's 0x816F60, log 736).
int32_t StaticMeshNumber = -1;
int32_t ambientR, ambientG, ambientB;

FVECTOR lGlobalMeshPos;
SUNLIGHT_STRUCT SunLights[64];
int32_t nSunLights;

// Where a light is placed for the mesh being drawn (ResetLighting, log 1088): the level as the camera the mesh is built on
// sees it. MeshLightBase is that camera's 3 x 3 (the matrix stack's first - a unit matrix for the inventory's ring), its
// inverse with it; MeshLightPlace is the base transposed times mW2V's 3 x 3. [row][column].
float MeshLightPlace[3][3];
float MeshLightBaseInverse[3][3];
static float MeshLightBase[3][3];

// T4P_DEBUG_LIGHT_SCALE_SQUARED=1: lights placed as the original places them - in the mesh's own frame by its matrix
// TRANSPOSED (the exe's 0x476650, FLEP's calculate_static_vertex_light), which on a scaled mesh puts a light at the scale
// squared (log 1088; until build 1088a in every game).
bool T4PLightScaleSquared() {
	static const bool on = T4P_GETENV("T4P_DEBUG_LIGHT_SCALE_SQUARED") != NULL;
	return on;
}

// The other lights on the mesh being drawn, placed for it (MeshPoint; ResetLighting empties them).
#define MAX_ITEM_LIGHTS	(sizeof(ITEM_LIGHT::CurrentLights) / sizeof(PCLIGHT) + sizeof(ITEM_LIGHT::PrevLights) / sizeof(PCLIGHT))
static LIGHT_BULB MeshBulbs[MAX_DYNAMICS + MAX_ITEM_LIGHTS];
static LIGHT_SPOT_BULB MeshSpots[MAX_ITEM_LIGHTS];
static int32_t nMeshBulbs, nMeshSpots;

static ITEM_INFO StaticMeshLightItem;

TORCH_BEAM MeshTorchBeam;

// The exe's D3DLIGHT2 (0x47740E): type SPOT, falloff 1, attenuation 0 / 1 / 0 -
// which in Direct3D 6 is (range - distance) / range - theta 0.25, phi 1.25; the
// colour is the brightness over 255 in red and green (0x4A72F8 - The Quest of
// Gold's 1.51 is in it), blue 0. The range is an operand of its own for rooms
// and for objects (20480; The Quest of Gold's rooms 50176, and the TREP / FLEP
// option "Binoculars Light Range" - 0 switches it off).
static bool TorchBeam(TORCH_BEAM* beam, float range) {
	beam->on = false;
	beam->tint[0] = beam->tint[1] = 1.0F;
	beam->tint[2] = 0.0F;
	// FlexiblePatcher's flipeffect 14: another colour and range; its colour is the lamp's strength over 255 without the
	// exe's own factor, which it replaces (log 1311).
	const bool record = NGFlepHeadlight(beam->tint, &range);

	if (!bLaraTorch || LaraTorchIntensity <= 0 || range <= 0 || InventoryActive)
		return false;

	beam->pos.x = (float)LaraTorchStart.x;
	beam->pos.y = (float)LaraTorchStart.y;
	beam->pos.z = (float)LaraTorchStart.z;
	beam->dir.x = (float)(LaraTorchEnd.x - LaraTorchStart.x);
	beam->dir.y = (float)(LaraTorchEnd.y - LaraTorchStart.y);
	beam->dir.z = (float)(LaraTorchEnd.z - LaraTorchStart.z);

	const float length = sqrtf(SQUARE(beam->dir.x) + SQUARE(beam->dir.y) + SQUARE(beam->dir.z));

	if (length <= 0)
		return false;

	beam->dir.x /= length;
	beam->dir.y /= length;
	beam->dir.z /= length;
	beam->range = range;
	beam->level = (float)LaraTorchIntensity * (record ? 1.0F : NGFlepExePatches()->object_light_scale);
	beam->on = true;
	return true;
}

bool TorchBeamForRooms(TORCH_BEAM* beam) {
	return TorchBeam(beam, NGFlepExePatches()->torch_range_rooms);
}

float TorchBeamLight(const TORCH_BEAM* beam, const FVECTOR* vertex, const FVECTOR* normal) {
	constexpr float cos_half_theta = 0.99219767F;   // cos(0.25 / 2)
	constexpr float cos_half_phi = 0.81096312F;     // cos(1.25 / 2)
	FVECTOR l;

	l.x = beam->pos.x - vertex->x;
	l.y = beam->pos.y - vertex->y;
	l.z = beam->pos.z - vertex->z;

	const float sqr_distance = SQUARE(l.x) + SQUARE(l.y) + SQUARE(l.z);

	if (sqr_distance >= SQUARE(beam->range) || sqr_distance <= 0)
		return 0;

	const float distance = sqrtf(sqr_distance);
	const float rho = -(l.x * beam->dir.x + l.y * beam->dir.y + l.z * beam->dir.z) / distance;

	if (rho <= cos_half_phi)
		return 0;

	float val = beam->level * (beam->range - distance) / beam->range;

	if (normal) {
		const float facing = (l.x * normal->x + l.y * normal->y + l.z * normal->z) / distance;

		if (facing <= 0)
			return 0;

		val *= facing;
	}

	if (rho < cos_half_theta)
		val *= (rho - cos_half_phi) / (cos_half_theta - cos_half_phi);

	return val;
}

int32_t TorchBeamChannel(const TORCH_BEAM* beam, float light, int32_t channel) {
	light *= beam->tint[channel];
	return light >= 255.0F ? 255 : (int32_t)light;
}

int32_t TorchBeamAdd(int32_t colour, int32_t light) {
	if (colour >= 255)
		return colour;

	colour += light;
	return colour > 255 ? 255 : colour;
}

// The exe's D3DLIGHT2 for a dynamic light: type POINT, the colour over 255
// (0x4A72F8, which The Quest of Gold raises to 1.51 / 255 - log 784), range
// falloff / 2 + falloff / 8, attenuation 0 / 1 / 0 - in Direct3D 6 that is
// (range - distance) / range. Until log 1044 a room's walls had TR5's formula
// here, with the normal in view space and the direction in world space, and an
// object's mesh one distance and one direction for all its vertices.
static void DynamicBulb(LIGHT_BULB* bulb, const DYNAMIC* light) {
	const float colour_scale = NGFlepExePatches()->object_light_scale;

	bulb->pos.x = (float)light->x;
	bulb->pos.y = (float)light->y;
	bulb->pos.z = (float)light->z;
	bulb->range = float((light->falloff >> 1) + (light->falloff >> 3));
	bulb->sqr_range = SQUARE(bulb->range);
	bulb->r = light->r * colour_scale;
	bulb->g = light->g * colour_scale;
	bulb->b = light->b * colour_scale;
}

int32_t DynamicBulbsForRooms(LIGHT_BULB* list) {
	int32_t count = 0;

	for (int32_t i = 0; i < MAX_DYNAMICS; i++) {
		if (dynamics[i].on)
			DynamicBulb(&list[count++], &dynamics[i]);
	}

	return count;
}

// What a surface gets of one bulb, as a part of the bulb's colour; 0 = nothing.
// `toward` = which way the bulb lies, length 1.
static inline float BulbStrength(const LIGHT_BULB* bulb, const FVECTOR* vertex, const FVECTOR* normal, FVECTOR* toward) {
	const float x = bulb->pos.x - vertex->x;
	const float y = bulb->pos.y - vertex->y;
	const float z = bulb->pos.z - vertex->z;
	const float sqr_distance = SQUARE(x) + SQUARE(y) + SQUARE(z);

	if (sqr_distance >= bulb->sqr_range)
		return 0;

	const float facing = x * normal->x + y * normal->y + z * normal->z;

	if (!(facing > 0))
		return 0;

	const float distance = sqrtf(sqr_distance);

	toward->x = x / distance;
	toward->y = y / distance;
	toward->z = z / distance;
	return facing / distance * (bulb->range - distance) / bulb->range;
}

void BulbLight(const LIGHT_BULB* list, int32_t count, const FVECTOR* vertex, const FVECTOR* normal,
               float* r, float* g, float* b) {
	FVECTOR toward;

	for (int32_t i = 0; i < count; i++) {
		const LIGHT_BULB* bulb = &list[i];
		const float val = BulbStrength(bulb, vertex, normal, &toward);

		if (val > 0) {
			*r += val * bulb->r;
			*g += val * bulb->g;
			*b += val * bulb->b;
		}
	}
}

// Direct3D's spot light: the cosine of the angle off the beam's middle against those
// of the two edges, in a straight line between them (the falloff is 1).
static void SpotLight(const LIGHT_SPOT_BULB* spot, const FVECTOR* vertex, const FVECTOR* normal, float* r, float* g, float* b) {
	FVECTOR toward;
	float val = BulbStrength(&spot->bulb, vertex, normal, &toward);

	if (!(val > 0))
		return;

	const float rho = -(toward.x * spot->dir.x + toward.y * spot->dir.y + toward.z * spot->dir.z);

	if (rho <= spot->cos_outer)
		return;

	if (rho < spot->cos_inner)
		val *= (rho - spot->cos_outer) / (spot->cos_inner - spot->cos_outer);

	*r += val * spot->bulb.r;
	*g += val * spot->bulb.g;
	*b += val * spot->bulb.b;
}

bool MeshIsLit() {
	return nSunLights || nMeshBulbs || nMeshSpots;
}

void MeshLight(const FVECTOR* vertex, const FVECTOR* normal, float* r, float* g, float* b) {
	for (int32_t i = 0; i < nSunLights; i++) {
		const SUNLIGHT_STRUCT* sun = &SunLights[i];
		const float val = sun->vec.x * normal->x + sun->vec.y * normal->y + sun->vec.z * normal->z;

		if (val > 0) {
			*r += val * sun->r;
			*g += val * sun->g;
			*b += val * sun->b;
		}
	}

	BulbLight(MeshBulbs, nMeshBulbs, vertex, normal, r, g, b);

	for (int32_t i = 0; i < nMeshSpots; i++)
		SpotLight(&MeshSpots[i], vertex, normal, r, g, b);
}

// Direct3D lights in camera space (log 1084). The exe makes Direct3D's VIEW the
// mesh's matrix (SetD3DViewMatrix 0x48E7B0, WORLD the identity) and hands it each
// light placed in the mesh's frame (0x476D10); Direct3D carries the vertex and each
// light's place through the VIEW, each light's direction too and normalises it, and
// the normal through the INVERSE of the VIEW, transposed, and normalises that - a
// device before Direct3D 7 always does (Wine: ddraw's d3d_device_init sets
// NORMALIZENORMALS; wined3d's process_vertices_strided, compute_normal_matrix,
// init_transformed_lights). While the matrix only turns and moves that is the same
// as lighting in the mesh's frame, which this port did until build 1084a. With a
// SCALED matrix it is not: a sun's or a spot's direction had the scale's length (a
// mesh at three times its size got three times the sun, a spot's cone opened or
// shut), and a bulb's fall-off was measured in the mesh's own units, not the
// camera's. Scaled meshes: everything while Lara is poisoned (the camera's matrix,
// phd_GenerateW2V), the spikes, raising blocks and expanding platform while they move
// (DrawScaledSpike), ClassicInventory's ring items, TRNG's scaled statics.
static float MeshNormalInverse[3][3];   // the inverse of D3DMView's 3 x 3, [row][column]
static bool MeshLightsInView;

static void Normalise(FVECTOR* v) {
	const float rnorm = 1.0F / sqrtf(SQUARE(v->x) + SQUARE(v->y) + SQUARE(v->z));

	if (std::isfinite(rnorm)) {   // (Wine's wined3d_vec3_normalise: a vector of length 0 stays one)
		v->x *= rnorm;
		v->y *= rnorm;
		v->z *= rnorm;
	}
}

// A light placed for the mesh (MeshPoint / MeshDirection) carried into camera space: by the base the mesh is built on, the
// mesh's place added (log 1088). The original carries it by the mesh's own matrix, D3DMView (Direct3D's VIEW), from the
// mesh's frame - T4P_DEBUG_LIGHT_SCALE_SQUARED=1.
static FVECTOR ViewPoint(const FVECTOR* p) {
	FVECTOR v;

	if (T4PLightScaleSquared()) {
		v.x = p->x * D3DMView._11 + p->y * D3DMView._21 + p->z * D3DMView._31 + D3DMView._41;
		v.y = p->x * D3DMView._12 + p->y * D3DMView._22 + p->z * D3DMView._32 + D3DMView._42;
		v.z = p->x * D3DMView._13 + p->y * D3DMView._23 + p->z * D3DMView._33 + D3DMView._43;
		return v;
	}

	const float (*m)[3] = MeshLightBase;

	v.x = m[0][0] * p->x + m[0][1] * p->y + m[0][2] * p->z + D3DMView._41;
	v.y = m[1][0] * p->x + m[1][1] * p->y + m[1][2] * p->z + D3DMView._42;
	v.z = m[2][0] * p->x + m[2][1] * p->y + m[2][2] * p->z + D3DMView._43;
	return v;
}

static FVECTOR ViewDirection(const FVECTOR* d) {
	FVECTOR v;

	if (T4PLightScaleSquared()) {
		v.x = d->x * D3DMView._11 + d->y * D3DMView._21 + d->z * D3DMView._31;
		v.y = d->x * D3DMView._12 + d->y * D3DMView._22 + d->z * D3DMView._32;
		v.z = d->x * D3DMView._13 + d->y * D3DMView._23 + d->z * D3DMView._33;
	} else {
		const float (*m)[3] = MeshLightBase;

		v.x = m[0][0] * d->x + m[0][1] * d->y + m[0][2] * d->z;
		v.y = m[1][0] * d->x + m[1][1] * d->y + m[1][2] * d->z;
		v.z = m[2][0] * d->x + m[2][1] * d->y + m[2][2] * d->z;
	}

	Normalise(&v);
	return v;
}

void MeshLightsToView() {
	if (MeshLightsInView)
		return;

	MeshLightsInView = true;

	// Wine's invert_matrix_3d (Mesa's): the determinant from its six terms, the
	// positive ones summed apart; under 1e-25 the matrix is used as it stands - "singular
	// modelview matrices are used unchanged as normal matrices on D3D3 and older"
	// (a raising block or the expanding platform at height 0).
	const GFXMATRIX& m = D3DMView;
	const float t[6] = { m._11 * m._22 * m._33, m._21 * m._32 * m._13, m._31 * m._12 * m._23,
	                     -m._31 * m._22 * m._13, -m._21 * m._12 * m._33, -m._11 * m._32 * m._23 };
	float pos = 0, neg = 0;

	for (int32_t i = 0; i < 6; i++) {
		if (t[i] >= 0)
			pos += t[i];
		else
			neg += t[i];
	}

	const float det = pos + neg;
	float (*inv)[3] = MeshNormalInverse;

	if (fabsf(det) < 1e-25F) {
		inv[0][0] = m._11; inv[0][1] = m._12; inv[0][2] = m._13;
		inv[1][0] = m._21; inv[1][1] = m._22; inv[1][2] = m._23;
		inv[2][0] = m._31; inv[2][1] = m._32; inv[2][2] = m._33;
	} else {
		const float d = 1.0F / det;

		inv[0][0] = (m._22 * m._33 - m._32 * m._23) * d;
		inv[0][1] = -(m._12 * m._33 - m._32 * m._13) * d;
		inv[0][2] = (m._12 * m._23 - m._22 * m._13) * d;
		inv[1][0] = -(m._21 * m._33 - m._31 * m._23) * d;
		inv[1][1] = (m._11 * m._33 - m._31 * m._13) * d;
		inv[1][2] = -(m._11 * m._23 - m._21 * m._13) * d;
		inv[2][0] = (m._21 * m._32 - m._31 * m._22) * d;
		inv[2][1] = -(m._11 * m._32 - m._31 * m._12) * d;
		inv[2][2] = (m._11 * m._22 - m._21 * m._12) * d;
	}

	for (int32_t i = 0; i < nSunLights; i++)
		SunLights[i].vec = ViewDirection(&SunLights[i].vec);

	for (int32_t i = 0; i < nMeshBulbs; i++)
		MeshBulbs[i].pos = ViewPoint(&MeshBulbs[i].pos);

	for (int32_t i = 0; i < nMeshSpots; i++) {
		MeshSpots[i].bulb.pos = ViewPoint(&MeshSpots[i].bulb.pos);
		MeshSpots[i].dir = ViewDirection(&MeshSpots[i].dir);
	}

	if (MeshTorchBeam.on) {
		MeshTorchBeam.pos = ViewPoint(&MeshTorchBeam.pos);
		MeshTorchBeam.dir = ViewDirection(&MeshTorchBeam.dir);
	}
}

// The normal as a row vector times the inverse transposed (wined3d_vec3_transform
// with compute_normal_matrix's matrix), normalised.
void MeshNormalToView(const FVECTOR* normal, FVECTOR* out) {
	const float (*inv)[3] = MeshNormalInverse;

	out->x = normal->x * inv[0][0] + normal->y * inv[0][1] + normal->z * inv[0][2];
	out->y = normal->x * inv[1][0] + normal->y * inv[1][1] + normal->z * inv[1][2];
	out->z = normal->x * inv[2][0] + normal->y * inv[2][1] + normal->z * inv[2][2];
	Normalise(out);
}

void S_CalculateStaticMeshLight(int32_t x, int32_t y, int32_t z, int32_t shade, ROOM_INFO* r, int32_t slot_number) {
	StaticMeshNumber = slot_number;
	StaticMeshLightItem.il.ambient = r->ambient;
	StaticMeshLightItem.il.item_pos.x = x;
	StaticMeshLightItem.il.item_pos.y = y;
	StaticMeshLightItem.il.item_pos.z = z;
	StaticMeshLightItem.room_number = (int16_t)current_room;
	StaticMeshShade = shade;
	current_item = &StaticMeshLightItem;
}

// A direction, and a point of the level (less the mesh's place), placed for the mesh being drawn: times MeshLightPlace
// (log 1088). Carried on by the base (ViewPoint) that is the exe's placement - 0x4765E0 with w2v_matrix, 0x476650 with the
// mesh's matrix TRANSPOSED, then Direct3D's VIEW, the mesh's matrix - for a mesh that only turns and moves, Lara's poison
// included (its matrix times its transpose is the base times the base's). On a SCALED mesh (TRNG's scaled statics, the
// raising blocks, spikes and platform while they move, the inventory ring's items) the transpose leaves the scale in: the
// exe's light stands at the scale squared - an error of the original, not followed (the port's ruling).
// T4P_DEBUG_LIGHT_SCALE_SQUARED=1: the original's, in the mesh's own frame (D3DLightMatrix applied as its transpose).
static FVECTOR MeshDirection(float x, float y, float z) {
	FVECTOR v;

	if (T4PLightScaleSquared()) {
		v.x = x * D3DLightMatrix._11 + y * D3DLightMatrix._12 + z * D3DLightMatrix._13;
		v.y = x * D3DLightMatrix._21 + y * D3DLightMatrix._22 + z * D3DLightMatrix._23;
		v.z = x * D3DLightMatrix._31 + y * D3DLightMatrix._32 + z * D3DLightMatrix._33;
		return v;
	}

	const float (*g)[3] = MeshLightPlace;

	v.x = g[0][0] * x + g[0][1] * y + g[0][2] * z;
	v.y = g[1][0] * x + g[1][1] * y + g[1][2] * z;
	v.z = g[2][0] * x + g[2][1] * y + g[2][2] * z;
	return v;
}

// The exe lights every mesh as if it stood in its item's middle (il.item_pos,
// 0x476D28 / 0x477586); here a mesh is lit where it stands (logs 1043..1046). But
// an item in the inventory's ring stands nowhere in the level: its light is that of
// the point NGCinvSetupItemLighting chose, which is its item_pos. Until log 1046 the
// ring's items stood at the level's origin, where hardly a bulb reaches.
static FVECTOR MeshPoint(const ITEM_INFO* item, const FVECTOR* p) {
	if (InventoryActive)
		return MeshDirection(p->x - item->il.item_pos.x, p->y - item->il.item_pos.y, p->z - item->il.item_pos.z);

	return MeshDirection(p->x - lGlobalMeshPos.x, p->y - lGlobalMeshPos.y, p->z - lGlobalMeshPos.z);
}

void InitItemDynamicLighting(ITEM_INFO* item) {
	if (!item)
		return;

	// The dynamic lights, moved into the mesh's frame (0x477586).
	for (int32_t i = 0; i < MAX_DYNAMICS; i++) {
		if (!dynamics[i].on || nMeshBulbs >= (int32_t)(sizeof(MeshBulbs) / sizeof(MeshBulbs[0])))
			continue;

		LIGHT_BULB* bulb = &MeshBulbs[nMeshBulbs++];

		DynamicBulb(bulb, &dynamics[i]);
		bulb->pos = MeshPoint(item, &bulb->pos);
	}

	// The lamp, moved into the mesh's frame as a dynamic light is (0x477719).
	TORCH_BEAM beam;

	if (TorchBeam(&beam, NGFlepExePatches()->torch_range_objects)) {
		MeshTorchBeam = beam;
		MeshTorchBeam.pos = MeshPoint(item, &beam.pos);
		MeshTorchBeam.dir = MeshDirection(beam.dir.x, beam.dir.y, beam.dir.z);
	}

	ambientR = CLRR(item->il.ambient);
	ambientG = CLRG(item->il.ambient);
	ambientB = CLRB(item->il.ambient);
}

// A bulb of the level on the mesh being drawn: Direct3D's attenuation 0 / `level` / 0,
// which is `level` times (range - distance) / range (see DynamicBulb).
static void SetupBulb(LIGHT_BULB* bulb, const PCLIGHT* light, const ITEM_INFO* item, float range, float level) {
	const FVECTOR pos = { light->x, light->y, light->z };

	bulb->pos = MeshPoint(item, &pos);
	bulb->range = range;
	bulb->sqr_range = range > 0 ? SQUARE(range) : 0;
	bulb->r = light->r * 255.0F * level;
	bulb->g = light->g * 255.0F * level;
	bulb->b = light->b * 255.0F * level;
}

// The exe's 0x476D10 hands each light to Direct3D, which reckons it at every vertex.
// Until log 1046 this was upstream's "new object lighting", after TR5's: a sun at
// three quarters, one distance and one direction for all of a mesh's vertices, a
// spot without its cone.
static void SetupLight(PCLIGHT* light, ITEM_INFO* item, bool point_lights_affect_ambience, bool strong_spots, int32_t* ambient) {
	SUNLIGHT_STRUCT* sun;
	LIGHT_SPOT_BULB* spot;
	float x, y, z, num;
	int32_t r, g, b, val, val2;

	switch (light->Type) {
		case LIGHT_SUN:
			x = light->nx;
			y = light->ny;
			z = light->nz;
			num = SQUARE(x) + SQUARE(y) + SQUARE(z);

			if (num <= 0 || nSunLights >= (int32_t)(sizeof(SunLights) / sizeof(SunLights[0])))
				break;

			num = -1.0F / sqrtf(num);
			sun = &SunLights[nSunLights++];
			sun->vec = MeshDirection(x * num, y * num, z * num);
			sun->r = light->r * 255.0F;
			sun->g = light->g * 255.0F;
			sun->b = light->b * 255.0F;
			break;

		case LIGHT_POINT:
			if (nMeshBulbs < (int32_t)(sizeof(MeshBulbs) / sizeof(MeshBulbs[0])))
				SetupBulb(&MeshBulbs[nMeshBulbs++], light, item, light->Outer, 2.0F);

			if (point_lights_affect_ambience && light->Outer > 0) {
				// 0x476E51: the nearer the bulb, the more of its colour joins the
				// ambient. An item past its range - the light still fading out -
				// is darkened so, in the exe down to a wrapped-round byte.
				const float ambience = (light->Outer - (float)phd_sqrt(light->Range)) / light->Outer;

				if (ambience < 1) {
					r = CLRR(*ambient) + int32_t(ambience * light->r * 255.0F);
					g = CLRG(*ambient) + int32_t(ambience * light->g * 255.0F);
					b = CLRB(*ambient) + int32_t(ambience * light->b * 255.0F);
					*ambient = RGBONLY(std::clamp(r, 0, 255), std::clamp(g, 0, 255), std::clamp(b, 0, 255));
				}
			}

			break;

		case LIGHT_SPOT:
			x = light->nx;
			y = light->ny;
			z = light->nz;
			num = SQUARE(x) + SQUARE(y) + SQUARE(z);

			if (num <= 0 || nMeshSpots >= (int32_t)MAX_ITEM_LIGHTS)
				break;

			// Both edges of the cone are the OUTER angle (0x476F3E / 0x476F44), so
			// it ends sharply; Secrets of Cleopatra's Tomb patches the inner one in.
			num = 1.0F / sqrtf(num);
			spot = &MeshSpots[nMeshSpots++];
			SetupBulb(&spot->bulb, light, item, light->Cutoff, strong_spots ? 2.0F : 1.0F);
			spot->dir = MeshDirection(x * num, y * num, z * num);
			spot->cos_outer = cosf(light->OuterAngle * 0.5F);
			spot->cos_inner = NGFlepExePatches()->spot_inner_angle ? cosf(light->InnerAngle * 0.5F) : spot->cos_outer;
			break;

		case LIGHT_SHADOW:
			r = CLRR(*ambient);
			g = CLRG(*ambient);
			b = CLRB(*ambient);
			val = phd_sqrt(light->Range);
			val2 = light->shadow >> 3;

			// 0x476F8F: the distance beyond the outer radius is cut to a whole
			// number before the division (`fsub Outer / call _ftol / fild`).
			if (val >= light->Inner)
				val2 = int32_t((float)(int32_t)(val - light->Outer) / ((light->Outer - light->Inner) / -val2));

			// The exe has no such clamp (0x476FBC): past the bulb's outer
			// radius the value turns negative and BRIGHTENS, unbounded - the
			// "flashes" FLEP's "Fix flashes" removes (log 739).
			if (val2 < 0 && NGFlepExePatches()->shadow_bulb_clamp)
				val2 = 0;

			// The exe subtracts the value WHOLE (0x476FC4 `sub ebp,ebx`, and the
			// global material's ambient is 1). Upstream's rewrite of the object
			// lighting ("new object drawing") halved it here, so a shadow bulb
			// darkened Lara and every other object half as much as in the
			// original - until log 777. T4P_DEBUG_HALF_SHADOW_BULBS=1 is the A/B.
			if (T4P_GETENV("T4P_DEBUG_HALF_SHADOW_BULBS"))
				val2 >>= 1;
			if (T4P_GETENV("T4P_DEBUG_SHADOW_BULB")) {
				fprintf(stderr, "T4P_DEBUG_SHADOW_BULB: gc=%u bulb (%d,%d,%d) shadow %d distance %d inner %d outer %d - "
				        "ambient %d,%d,%d darkened by %d\n", (uint32_t)GlobalCounter, (int32_t)light->x, (int32_t)light->y,
				        (int32_t)light->z, (int32_t)light->shadow, (int32_t)val, (int32_t)light->Inner, (int32_t)light->Outer,
				        r, g, b, val2);
			}
			r -= val2;
			g -= val2;
			b -= val2;

			if (r < 0)
				r = 0;

			if (g < 0)
				g = 0;

			if (b < 0)
				b = 0;

			*ambient = RGBONLY(r, g, b);
			break;
	}
}

void mApplyMatrix(float* matrix, FVECTOR* start, FVECTOR* dest) {
	dest->x = start->x * matrix[M00] + start->y * matrix[M01] + start->z * matrix[M02];
	dest->y = start->x * matrix[M10] + start->y * matrix[M11] + start->z * matrix[M12];
	dest->z = start->x * matrix[M20] + start->y * matrix[M21] + start->z * matrix[M22];
}

void mApplyTransposeMatrix(float* matrix, FVECTOR* start, FVECTOR* dest) {
	dest->x = start->x * matrix[M00] + start->y * matrix[M10] + start->z * matrix[M20];
	dest->y = start->x * matrix[M01] + start->y * matrix[M11] + start->z * matrix[M21];
	dest->z = start->x * matrix[M02] + start->y * matrix[M12] + start->z * matrix[M22];
}

void CreateLightList(ITEM_INFO* item) {
	ROOM_INFO* r;
	PCLIGHT* current_lights;
	PCLIGHT* prev_lights;
	PCLIGHT_INFO* room_light;
	GFXVECTOR vec;
	void* bakPtr;
	int32_t bakNum, dx, dy, dz, range;
	bool in_range;

	r = &room[item->room_number];

	if (item->il.room_number != item->room_number) {
		bakPtr = item->il.pCurrentLights;
		bakNum = item->il.nCurrentLights;
		item->il.pCurrentLights = item->il.pPrevLights;
		item->il.nCurrentLights = item->il.nPrevLights;
		item->il.pPrevLights = bakPtr;
		item->il.nPrevLights = bakNum;
		item->il.room_number = item->room_number;
		prev_lights = (PCLIGHT*)item->il.pPrevLights;

		for (int32_t i = 0; i < item->il.nPrevLights; i++) {
			if (prev_lights[i].Active) {
				if (prev_lights[i].Type == LIGHT_SHADOW)
					prev_lights[i].iny = -prev_lights[i].shadow >> 3;
				else {
					prev_lights[i].rs = prev_lights[i].r * -0.125F;
					prev_lights[i].gs = prev_lights[i].g * -0.125F;
					prev_lights[i].bs = prev_lights[i].b * -0.125F;
					prev_lights[i].tr = 0;
					prev_lights[i].tg = 0;
					prev_lights[i].tb = 0;
				}

				prev_lights[i].fcnt = 8;
			}
		}

		item->il.nCurrentLights = r->num_lights;
		current_lights = (PCLIGHT*)item->il.pCurrentLights;
		room_light = r->pclight;

		for (int32_t i = 0; i < r->num_lights; i++) {
			current_lights->r = room_light->r;
			current_lights->g = room_light->g;
			current_lights->b = room_light->b;
			current_lights->tr = room_light->r;
			current_lights->tg = room_light->g;
			current_lights->tb = room_light->b;
			current_lights->x = room_light->x;
			current_lights->y = room_light->y;
			current_lights->z = room_light->z;
			current_lights->shadow = room_light->shadow << 3;
			current_lights->Inner = room_light->Inner;
			current_lights->Outer = room_light->Outer;
			current_lights->InnerAngle = room_light->InnerAngle;
			current_lights->OuterAngle = room_light->OuterAngle;
			current_lights->Cutoff = room_light->Cutoff;
			current_lights->inx = room_light->inx;
			current_lights->iny = room_light->iny;
			current_lights->inz = room_light->inz;
			current_lights->ix = room_light->ix;
			current_lights->iy = room_light->iy;
			current_lights->iz = room_light->iz;
			current_lights->nx = room_light->nx;
			current_lights->ny = room_light->ny;
			current_lights->nz = room_light->nz;
			current_lights->Type = room_light->Type;
			current_lights->Active = 0;

			if (room_light->Type == LIGHT_SHADOW)
				current_lights->inx = room_light->shadow;

			current_lights++;
			room_light++;
		}
	}

	current_lights = (PCLIGHT*)item->il.pCurrentLights;
	prev_lights = (PCLIGHT*)item->il.pPrevLights;

	for (int32_t i = 0; i < item->il.nCurrentLights; i++) {
		in_range = 1;
		dx = current_lights[i].ix - item->il.item_pos.x;
		dy = current_lights[i].iy - item->il.item_pos.y;
		dz = current_lights[i].iz - item->il.item_pos.z;
		range = SQUARE(dx) + SQUARE(dy) + SQUARE(dz);

		if (current_lights[i].Type == LIGHT_POINT || current_lights[i].Type == LIGHT_SHADOW) {
			range = SQUARE(dx) + SQUARE(dy) + SQUARE(dz);

			if (range > SQUARE(current_lights[i].Outer))
				in_range = 0;
		} else if (current_lights[i].Type == LIGHT_SPOT) {
			range = SQUARE(dx) + SQUARE(dy) + SQUARE(dz);

			if (range > SQUARE(current_lights[i].Cutoff))
				in_range = 0;
			else {
				vec.x = (float)-dx;
				vec.y = (float)-dy;
				vec.z = (float)-dz;
				D3DNormalise(&vec);

				if (current_lights[i].nx * vec.x + current_lights[i].ny * vec.y + current_lights[i].nz * vec.z <= current_lights[i].Outer)
					in_range = 0;
			}
		}

		current_lights[i].rlp.x = dx;
		current_lights[i].rlp.y = dy;
		current_lights[i].rlp.z = dz;
		current_lights[i].Range = range;

		if (in_range) {
			if (!current_lights[i].Active) {
				if (current_lights[i].Type == LIGHT_SHADOW) {
					current_lights[i].Active = 1;
					current_lights[i].iny = current_lights[i].inx;
					current_lights[i].shadow = 0;
				} else {
					current_lights[i].rs = current_lights[i].tr * 0.125F;
					current_lights[i].gs = current_lights[i].tg * 0.125F;
					current_lights[i].bs = current_lights[i].tb * 0.125F;
					current_lights[i].r = 0;
					current_lights[i].g = 0;
					current_lights[i].b = 0;
					current_lights[i].Active = 1;
				}

				current_lights[i].fcnt = 8;
			}
		} else {
			if (current_lights[i].Active && !current_lights[i].fcnt) {
				if (current_lights[i].Type == LIGHT_SHADOW)
					current_lights[i].iny = -current_lights[i].shadow >> 3;
				else {
					current_lights[i].rs = current_lights[i].r * -0.125F;
					current_lights[i].gs = current_lights[i].g * -0.125F;
					current_lights[i].bs = current_lights[i].b * -0.125F;
				}

				current_lights[i].fcnt = 8;
			}
		}
	}

	FadeLightList(current_lights, item->il.nCurrentLights);
	FadeLightList(prev_lights, item->il.nPrevLights);
}

void FadeLightList(PCLIGHT* lights, int32_t nLights) {
	for (int32_t i = 0; i < nLights; i++) {
		if (lights[i].Active && lights[i].fcnt) {
			if (lights[i].Type == LIGHT_SHADOW)
				lights[i].shadow += lights[i].iny;
			else {
				lights[i].r += lights[i].rs;
				lights[i].g += lights[i].gs;
				lights[i].b += lights[i].bs;
			}

			lights[i].fcnt--;

			if (lights[i].Type == LIGHT_SHADOW) {
				if (lights[i].shadow <= 0)
					lights[i].Active = 0;
			} else {
				if (lights[i].r <= 0 && lights[i].g <= 0 && lights[i].b <= 0)
					lights[i].Active = 0;
			}
		}
	}
}

// T4P_DEBUG_LARA_LIGHT=1: every thirtieth frame, what lights the first mesh of Lara drawn
// (positions in the mesh's frame; what each light gives a surface that faces it squarely).
static void TraceLaraLight() {
	static uint32_t last = UINT32_MAX;

	if (GlobalCounter == last || GlobalCounter % 30)
		return;

	last = GlobalCounter;
	fprintf(stderr, "LARA_LIGHT: gc=%u room %d ambient %d,%d,%d, %d suns, %d bulbs, %d spots\n", (uint32_t)GlobalCounter,
	        (int32_t)lara_item->room_number, ambientR, ambientG, ambientB, nSunLights, nMeshBulbs, nMeshSpots);

	for (int32_t i = 0; i < nSunLights; i++)
		fprintf(stderr, "   sun from (%.2f,%.2f,%.2f): %.0f,%.0f,%.0f\n", SunLights[i].vec.x, SunLights[i].vec.y, SunLights[i].vec.z,
		        SunLights[i].r, SunLights[i].g, SunLights[i].b);

	for (int32_t i = 0; i < nMeshBulbs + nMeshSpots; i++) {
		const LIGHT_SPOT_BULB* spot = i < nMeshBulbs ? NULL : &MeshSpots[i - nMeshBulbs];
		const LIGHT_BULB* bulb = spot ? &spot->bulb : &MeshBulbs[i];
		const float distance = sqrtf(SQUARE(bulb->pos.x) + SQUARE(bulb->pos.y) + SQUARE(bulb->pos.z));
		const float val = distance < bulb->range ? (bulb->range - distance) / bulb->range : 0;

		fprintf(stderr, "   %s at (%.0f,%.0f,%.0f), distance %.0f of %.0f: %.0f,%.0f,%.0f", spot ? "spot" : "bulb", bulb->pos.x, bulb->pos.y, bulb->pos.z,
		        distance, bulb->range, val * bulb->r, val * bulb->g, val * bulb->b);

		if (spot)
			fprintf(stderr, " - cosine %.3f, the cone's edges %.3f / %.3f", distance > 0 ? -(bulb->pos.x * spot->dir.x + bulb->pos.y * spot->dir.y + bulb->pos.z * spot->dir.z) / distance : 1.0F,
			        spot->cos_inner, spot->cos_outer);

		fprintf(stderr, "\n");
	}
}

void InitObjectLighting(ITEM_INFO* item) {
	PCLIGHT* light;
	int32_t node_ambient, r, g, b;

	if (!item)
		return;

	bool point_lights_affect_ambience = false;
	bool strong_spots = false;

	if (item->object_number >= GAME_PIECE1) {
		// FLEP "Fix hardcoded lighting" removes either (0x476E4B, 0x476F2A; log 742).
		point_lights_affect_ambience = !NGFlepExePatches()->no_slot_point_ambient;
		strong_spots = !NGFlepExePatches()->no_slot_spot_attenuation;
	}

	node_ambient = item->il.ambient;
	light = (PCLIGHT*)item->il.pCurrentLights;

	for (int32_t i = 0; i < item->il.nCurrentLights; i++) {
		if (light[i].Active)
			SetupLight(&light[i], item, point_lights_affect_ambience, strong_spots, &node_ambient);
	}

	light = (PCLIGHT*)item->il.pPrevLights;

	for (int32_t i = 0; i < item->il.nPrevLights; i++) {
		if (light[i].Active)
			SetupLight(&light[i], item, point_lights_affect_ambience, strong_spots, &node_ambient);
	}

	InitItemDynamicLighting(item);

	if (item == lara_item && bLaraInWater) {
		if (bLaraUnderWater < 0) {
			node_ambient = LaraNodeAmbient[0];
			item->il.fcnt = 0;
			item->il.ambient = node_ambient;
		} else
			node_ambient = LaraNodeAmbient[1];
	}

	if (item->object_number == BURNING_FLOOR && item->required_anim_state) {
		const int32_t glow = (item->required_anim_state + 1) << 1;   // 0x4771D3 (the + 1 was missing until log 1046)

		r = (CLRR(node_ambient) * glow) >> 8;
		g = (CLRG(node_ambient) * glow) >> 8;
		b = (CLRB(node_ambient) * glow) >> 8;
		node_ambient = RGBA(r, g, b, 0xFF);
	}

	ambientR = CLRR(node_ambient);
	ambientG = CLRG(node_ambient);
	ambientB = CLRB(node_ambient);

	if (item == lara_item && T4P_GETENV("T4P_DEBUG_LARA_LIGHT"))
		TraceLaraLight();
}

void CalcAmbientLight(ITEM_INFO* item) {
	ROOM_INFO* r;
	int16_t room_number;

	if (!item)
		return;

	room_number = item->room_number;
	GetFloor(item->il.item_pos.x, item->il.item_pos.y, item->il.item_pos.z, &room_number);
	r = &room[room_number];

	if (item->il.ambient != r->ambient) {
		if (item->il.fcnt == -1) {
			item->il.ambient = r->ambient;
			item->il.fcnt = 0;
		} else {
			if (!item->il.fcnt) {
				item->il.r = CLRR(item->il.ambient);
				item->il.g = CLRG(item->il.ambient);
				item->il.b = CLRB(item->il.ambient);
				item->il.rs = CLRR(r->ambient) - item->il.r;
				item->il.gs = CLRG(r->ambient) - item->il.g;
				item->il.bs = CLRB(r->ambient) - item->il.b;
				item->il.r <<= 3;
				item->il.g <<= 3;
				item->il.b <<= 3;
				item->il.fcnt = 8;
			}

			if (item->il.fcnt) {
				item->il.r += item->il.rs;
				item->il.g += item->il.gs;
				item->il.b += item->il.bs;
				item->il.ambient = RGBONLY(item->il.r >> 3, item->il.g >> 3, item->il.b >> 3);
				item->il.fcnt--;
			}
		}
	}
}

void ResetLighting() {
	GFXMATRIX view;
	GFXMATRIX cam;

	ambientR = 0;
	ambientG = 0;
	ambientB = 0;

	nSunLights = 0;
	nMeshBulbs = 0;
	nMeshSpots = 0;
	MeshTorchBeam.on = false;
	MeshLightsInView = false;

	view = D3DMView;
	cam = D3DInvCameraMatrix;
	D3DMultMatrix(&D3DLightMatrix, &view, &cam);   // (the original's placement: T4P_DEBUG_LIGHT_SCALE_SQUARED=1)

	// The frame a light is placed in for this mesh (log 1088): the level as the camera the mesh is built on sees it - the
	// matrix stack's first (mGenerateW2V), or a unit matrix for an item of the inventory's ring (phd_PushUnitMatrix after
	// phd_LookAt, newinv.cpp; MeshPoint takes the item's own place there too).
	if (InventoryActive) {
		for (int32_t i = 0; i < 3; i++) {
			for (int32_t j = 0; j < 3; j++)
				MeshLightBase[i][j] = MeshLightBaseInverse[i][j] = i == j ? 1.0F : 0.0F;
		}
	} else {
		memcpy(MeshLightBase, mW2VStack, sizeof(MeshLightBase));
		memcpy(MeshLightBaseInverse, mW2VStackInverse, sizeof(MeshLightBaseInverse));
	}

	for (int32_t i = 0; i < 3; i++) {
		for (int32_t j = 0; j < 3; j++)
			MeshLightPlace[i][j] = MeshLightBase[0][i] * mW2VRot[0][j] + MeshLightBase[1][i] * mW2VRot[1][j] + MeshLightBase[2][i] * mW2VRot[2][j];
	}

	// Where the mesh stands in the level (a light's place is taken from it, MeshPoint):
	// the camera's place plus the mesh's place in camera space carried back by the
	// INVERSE of the matrix it was built on (mW2VStackInverse, mGenerateW2V). Until build
	// 1084a it was carried back by D3DInvCameraMatrix (D3DLightMatrix._41.._43), the
	// transpose of mW2V - the inverse only while nothing scales the camera: Lara's
	// poison scales the matrix the meshes are built on (phd_GenerateW2V, all three rows;
	// mW2V keeps rows 0 and 2 unscaled), and every object was lit as if it stood
	// elsewhere along each axis - by the poison's scale, blocks away at a strong poison
	// (log 1084).
	const float (*inv)[3] = mW2VStackInverse;

	lGlobalMeshPos.x = CamPos.x + inv[0][0] * view._41 + inv[0][1] * view._42 + inv[0][2] * view._43;
	lGlobalMeshPos.y = CamPos.y + inv[1][0] * view._41 + inv[1][1] * view._42 + inv[1][2] * view._43;
	lGlobalMeshPos.z = CamPos.z + inv[2][0] * view._41 + inv[2][1] * view._42 + inv[2][2] * view._43;
}

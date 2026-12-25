// Portions of this file (FLEP's "Wibble rooms" vertex test) are transcribed from FLEP's C patches - the source a game's patches.dll
// carries, published as Plugin_FlexiblePatcher/source/plugin_patcher/patches.cpp
// in https://github.com/FlexiblePatcher/FlexiblePatcher under the GNU General
// Public License version 3 (Plugin_FlexiblePatcher/source/LICENSE.txt).
// Adapted for Tomb4Plus in 2026 (logs 991 / 992).

#include "../tomb4/pch.h"
#include "drawroom.h"
#include "function_stubs.h"
#include "dxshell.h"
#include "polyinsert.h"
#include "../game/trng/trng_flep_patches.h"
#include "function_table.h"
#include "d3dmatrix.h"
#include "lighting.h"
#include "../game/camera.h"
#include "../game/draw.h"
#include "../game/effect2.h"
#include "../game/savegame.h"
#include "gamemain.h"
#include "texture.h"
#include "3dmath.h"
#include "winmain.h"
#include "file.h"
#include "../game/control.h"
#include "../game/gameflow.h"
#include "../game/laraskin.h"
#include "../tomb4/tomb4.h"
#include "../tomb4/mod_config.h"
#include "bgfx.h"
#include "platform.h"
#include "output.h"

// test_vertex_wibble of FLEP's "Wibble rooms" (the C routine its stub calls, exe
// 0x910050; source embedded in the game's patches.dll), inverted: true when the
// room vertex lies on a horizontal portal between a water room and a dry one.
static bool VertexOnWaterPortal(ROOM_INFO *r, const GFXVECTOR *v) {
	int16_t *door = r->door;

	if (!door)
		return false;

	const int32_t count = *door++;

	for (int32_t i = 0; i < count; i++, door += 16) {
		if (door[2] && fabsf(v->y - door[5]) <= 1 &&
		        (r->flags & ROOM_UNDERWATER) != (room[door[0]].flags & ROOM_UNDERWATER)) {
			if (door[4] < door[10]) {
				if (v->x >= door[4] && v->x <= door[10] && v->z >= door[6] && v->z <= door[12])
					return true;
			} else if (door[2] > 0) {
				if (v->x >= door[7] && v->x <= door[13] && v->z >= door[9] && v->z <= door[15])
					return true;
			} else {
				if (v->x >= door[10] && v->x <= door[4] && v->z >= door[12] && v->z <= door[6])
					return true;
			}
		}
	}

	return false;
}


static LIGHT_BULB RoomDynamics[MAX_DYNAMICS];
static int32_t nRoomDynamics;

MESH_DATA** mesh_vtxbuf;
TEXTUREBUCKET Bucket[MAX_BUCKETS]; // TRLE: Increased bucket count (x8)
float clip_left;
float clip_top;
float clip_right;
float clip_bottom;
int32_t bWaterEffect;
int32_t num_level_meshes;

int32_t water_color_R = 128;
int32_t water_color_G = 224;
int32_t water_color_B = 255;

void ProcessRoomDynamics(ROOM_INFO* r) {
	//Collect dynamic lights for room lighting

	nRoomDynamics = DynamicBulbsForRooms(RoomDynamics);

	// T4P_DEBUG_DYNLIGHT - which dynamic lights actually reached this room's
	// vertex lighting, and how many. Paired with DYNFULL from TriggerDynamic
	// (the pool overflowing), this answers "my light source is burning but
	// nothing is lit": either it never got a slot, or it got one and is too far
	// away to matter. One line per room per game frame.
	if (T4P_GETENV("T4P_DEBUG_DYNLIGHT")) {
		static uint32_t last_gc = 0xffffffff;
		if ((uint32_t)GlobalCounter != last_gc) {
			last_gc = (uint32_t)GlobalCounter;
			fprintf(stderr, "DYNLIGHT: gc=%u room=%d nRoomDynamics=%d", (uint32_t)GlobalCounter,
			        (int32_t)(r - room), nRoomDynamics);
			for (int32_t i = 0; i < nRoomDynamics; i++) {
				fprintf(stderr, " | [%d] pos=(%.0f,%.0f,%.0f) rgb=(%.0f,%.0f,%.0f) range=%.0f",
				        i, RoomDynamics[i].pos.x, RoomDynamics[i].pos.y, RoomDynamics[i].pos.z,
				        RoomDynamics[i].r, RoomDynamics[i].g, RoomDynamics[i].b, RoomDynamics[i].range);
			}
			fprintf(stderr, "\n");
			fflush(stderr);
		}
	}
}

void ProcessRoomVertices(ROOM_INFO* r) {
	//Transform, project, and light vertices, and store them in MyVertexBuffer.

	FVECTOR vPos;
	FVECTOR vtx;
	FVECTOR n;
	int16_t* clip;
	static float DistanceFogStart;
	static float DistanceFogEnd;
	static float DistanceClipRange;
	float zv, fR, fG, fB;
	int32_t cR, cG, cB, sA, sR, sG, sB, rndoff, col;
	int16_t clipFlag;
	uint8_t rnd, abs;
	int8_t shimmer;

	clip = clipflags;

	MOD_LEVEL_ENVIRONMENT_INFO *environment_info = get_game_mod_level_environment_info(gfCurrentLevel);

	// The port's old reading of CUST_FIX_WATER_FOG_BUG (water-surface vertices
	// skip the fog alpha), kept only for an A/B: TRNG's switch is on the additive
	// draw case instead (TransparentFacesUnfogged, log 943).
	bool water_fog_fix = false;
	if (T4P_GETENV("T4P_DEBUG_WATER_FOG_FIX_LEGACY")) {
		water_fog_fix = environment_info->fix_water_fog_bug;
		if (T4P_GETENV("T4P_DEBUG_FORCE_WATER_FOG_FIX")) water_fog_fix = true;
		if (T4P_GETENV("T4P_DEBUG_DISABLE_WATER_FOG_FIX")) water_fog_fix = false;
	}

	if (T4PTrainFog()) {   // the retail game's train fog (log 1079)
		DistanceFogStart = float(DEFAULT_FOG_START_BLOCKS) * float(BLOCK_SIZE);
		DistanceFogEnd = float(DEFAULT_FOG_END_BLOCKS) * float(BLOCK_SIZE);
		DistanceClipRange = float(DEFAULT_CLIP_RANGE_BLOCKS) * float(BLOCK_SIZE);
	} else {
		float minimum_clip_range = tomb4.minimum_clip_range * float(BLOCK_SIZE);
		DistanceFogStart = LevelFogStart;
		DistanceFogEnd = LevelFogEnd;
		if (environment_info->disable_distance_limit) {
			DistanceClipRange = -1.0F;
		} else {
			DistanceClipRange = ClipRange;
			if (DistanceClipRange < minimum_clip_range) {
				DistanceClipRange = minimum_clip_range;
			}
		}

		if (T4P_GETENV("T4P_DEBUG_FOG_TRACE")) {
			static int32_t fog_trace_counter = 0;
			if ((fog_trace_counter++ % 300) == 0) {
				// App.Volumetric and the override are reported separately:
				// "IsVolumetric=0" alone cannot tell a level whose script or
				// trigger switched it off (override 2) from one where the
				// player's own setting has it off, and those need different fixes.
				fprintf(stderr, "FOG_TRACE: LevelFogStart=%.1f LevelFogEnd=%.1f IsVolumetric=%d "
				        "(App.Volumetric=%d exe=%d override=%d) "
				        "gfDistanceFog=(%d,%d,%d) gfVolumetricFog=(%d,%d,%d)\n",
				        LevelFogStart, LevelFogEnd, IsVolumetric() ? 1 : 0,
				        App.Volumetric ? 1 : 0, ExeVolumetricSetting(), (int32_t)t4_override_fog_mode,
				        gfDistanceFog.r, gfDistanceFog.g, gfDistanceFog.b,
				        gfVolumetricFog.r, gfVolumetricFog.g, gfVolumetricFog.b);
				fflush(stderr);
			}
		}
	};

	// FLEP's vertex shader rules for this room (log 736, trng_flep_patches.h):
	// type 1 recolours its static light, type 2 its water effect. Both name the
	// room by a mask of its flags and/or its number; NULL in every game that
	// has no such rule.
	// The room's draw leaves its flags and number as the subject words
	// (0x44E997 / 0x44E980), which the next mesh no hook names inherits.
	NGFlepVSSubject(r->flags, int32_t(r - room));
	const NG_FLEP_VS_RULE *prelight_rule = NGFlepVertexShaderRule(1, r->flags, int32_t(r - room));
	const NG_FLEP_VS_RULE *water_rule = NGFlepVertexShaderRule(2, r->flags, int32_t(r - room));
	bool vs_trace = water_rule && T4P_GETENV("T4P_DEBUG_FLEP_VS") != NULL && (GlobalCounter % 30) == 0;

	// The ripple: every vertex while the camera is under water. FLEP's "Wibble
	// rooms" / TREP's "underwater waves" (log 747) add a water room seen from
	// above, the former without the vertices on the surface portal.
	const bool room_wibble = camera.underwater || (NGFlepExePatches()->wibble_water_rooms && (r->flags & ROOM_UNDERWATER));
	const bool wibble_portal_test = NGFlepExePatches()->wibble_room_portal_test;

	// T4P_DEBUG_FLEP_WIBBLE=1: once a second, the rooms that ripple although the
	// camera is above water, and how many of their vertices the portal test spares.
	const bool wibble_trace = room_wibble && !camera.underwater && T4P_GETENV("T4P_DEBUG_FLEP_WIBBLE") && (GlobalCounter % 30) == 0;
	int32_t wibble_spared = 0;

	// The lamp of the binoculars / headlights (log 1043).
	TORCH_BEAM torch_beam;
	const bool torch_on = TorchBeamForRooms(&torch_beam);

	// 0x470868: seen from under water a DRY room is tinted, all of it but its water
	// surface; a water room keeps its own colours.
	const bool underwater_tint = NGFlepUnderwaterTint() && !(r->flags & ROOM_UNDERWATER);

	for (int32_t i = 0; i < r->nVerts; i++) {
		vtx.x = r->x + r->verts[i].x;
		vtx.y = r->y + r->verts[i].y;
		vtx.z = r->z + r->verts[i].z;
		n.x = r->vnormals[i].x;
		n.y = r->vnormals[i].y;
		n.z = r->vnormals[i].z;

		// Before the water moves the vertex: Direct3D lit it where the level has it.
		const float torch_light = torch_on ? TorchBeamLight(&torch_beam, &vtx, &n) : 0;

		fR = 0;
		fG = 0;
		fB = 0;

		if (nRoomDynamics)
			BulbLight(RoomDynamics, nRoomDynamics, &vtx, &n, &fR, &fG, &fB);

		// What the vertex buffer holds in the exe after Direct3D's lighting: the sum, a
		// byte per channel.
		int32_t lR = fR >= 255.0F ? 255 : (int32_t)fR;
		int32_t lG = fG >= 255.0F ? 255 : (int32_t)fG;
		int32_t lB = fB >= 255.0F ? 255 : (int32_t)fB;

		if (torch_light > 0) {
			lR = TorchBeamAdd(lR, TorchBeamChannel(&torch_beam, torch_light, 0));
			lG = TorchBeamAdd(lG, TorchBeamChannel(&torch_beam, torch_light, 1));
			lB = TorchBeamAdd(lB, TorchBeamChannel(&torch_beam, torch_light, 2));
		}

		rndoff = int32_t((vtx.x / 64.0F) + (vtx.y / 64.0F) + (vtx.z / 128.0F)) & 0xFC;

		int32_t choppy = 0;
		if (i < r->nWaterVerts) {
			rnd = WaterTable[r->MeshEffect][rndoff & 0x3F].random;
			choppy = WaterTable[r->MeshEffect][((wibble >> 2) + rnd) & 0x3F].choppy;
		}

		vPos.x = vtx.x * D3DMView._11 + vtx.y * D3DMView._21 + vtx.z * D3DMView._31 + D3DMView._41;
		vPos.y = vtx.x * D3DMView._12 + vtx.y * D3DMView._22 + vtx.z * D3DMView._32 + D3DMView._42;
		vPos.z = vtx.x * D3DMView._13 + vtx.y * D3DMView._23 + vtx.z * D3DMView._33 + D3DMView._43;

		// The surface's wave moves the vertex along the VIEW's y, after Direct3D's transform
		// (0x47044E..0x47045A: `fild choppy; fadd [esi+4]; fstp [esi+4]`) - on the screen's vertical,
		// whatever the camera's pitch. Upstream moved it along the world's y before the transform,
		// which from above hardly shows (log 1073, the port's decision: follow the original).
		if (i < r->nWaterVerts)
			vPos.y += choppy;

		MyVertexBuffer[i].tu = vPos.x;
		MyVertexBuffer[i].tv = vPos.y;

		clipFlag = 0;

		if (vPos.z < f_mznear) {
			clipFlag = -128;
			if (vPos.z >= 20.0F && T4P_GETENV("T4P_DEBUG_FAR_PLANE"))   // cut only by a near plane over tomb4's 20 (log 967)
				T4PFarPlaneTrace(3, vPos.z, T4PNearOnScreen(vPos.x, vPos.y, vPos.z));
		} else {
			zv = f_mpersp / vPos.z;

			if (DistanceClipRange >= 0.0f) {
				if (vPos.z > DistanceClipRange) {
					// Beyond the far clip: 16 for a dry vertex (0x4702AE), 256 for a water-surface or shore
					// one (0x470499, 0x4706AF) - so a face of both kinds is not rejected whole (log 1072).
					clipFlag = i < r->nWaterVerts + r->nShoreVerts ? 256 : 16;
					vPos.z = f_zfar;
				}
			}

			vPos.x = vPos.x * zv + f_centerx;
			vPos.y = vPos.y * zv + f_centery;

			if (wibble_trace && i >= r->nWaterVerts && wibble_portal_test && VertexOnWaterPortal(r, &r->verts[i]))
				wibble_spared++;

			if (i >= r->nWaterVerts && room_wibble && (!wibble_portal_test || !VertexOnWaterPortal(r, &r->verts[i]))) {
				// 0x4702E6..0x470322 (and the shore's 0x4706E7): x moves by the table at y, then y by the
				// table at x as it was BEFORE that move - the exe keeps the old x on the FPU stack for its
				// second _ftol. Upstream's decompilation took the moved x (twin test, log 1072).
				const int32_t old_x = (int32_t)vPos.x;
				vPos.x += vert_wibble_table[((wibble + (int32_t)vPos.y) >> 3) & 0x1F];
				vPos.y += vert_wibble_table[((wibble + old_x) >> 3) & 0x1F];
			}

			MyVertexBuffer[i].rhw = zv * f_moneopersp;

			if (vPos.x < clip_left)
				clipFlag++;
			else if (vPos.x > clip_right)
				clipFlag += 2;

			if (vPos.y < clip_top)
				clipFlag += 4;
			else if (vPos.y > clip_bottom)
				clipFlag += 8;
		}

		*clip++ = clipFlag;
		MyVertexBuffer[i].sx = vPos.x;
		MyVertexBuffer[i].sy = vPos.y;
		MyVertexBuffer[i].sz = vPos.z;

		// (Upstream's test was `i >= r->nShoreVerts && camera.underwater` in any room:
		// right where every vertex of a water room carries the shore flag, and a dry
		// room's shore was left out - log 1044.)
		if (i >= r->nWaterVerts && underwater_tint) {
			cR = CLRR(r->prelightwater[i]);
			cG = CLRG(r->prelightwater[i]);
			cB = CLRB(r->prelightwater[i]);
		} else {
			cR = CLRR(r->prelight[i]);
			cG = CLRG(r->prelight[i]);
			cB = CLRB(r->prelight[i]);
		}

		if (prelight_rule) {
			// 0x816A87: the room's static light through the rule's two blends.
			int32_t bgr[3] = { cB, cG, cR };
			NGFlepVertexShaderBlend(prelight_rule, bgr);
			cB = bgr[0];
			cG = bgr[1];
			cR = bgr[2];
		}

		sA = 0xFF;
		sR = 0;
		sG = 0;
		sB = 0;
		if (water_rule && i < r->nWaterVerts + r->nShoreVerts) {
			// The patched exe, both water routines. The effect is a grey level:
			// the surface's -choppy (0x4703A0, hook 0x470542) or the shore's
			// (abs + shimmer) << 3 (0x4705F0, hook 0x4707BD), negative values
			// dropped, capped at 255. It goes through the rule's two blends;
			// the rule's operation joins it to the vertex's DYNAMIC light at
			// half scale, saturated as a signed byte (packsswb); and the room's
			// static light is added to twice that (0x816A5B / 0x816AC0).
			int32_t grey;
			if (i < r->nWaterVerts)
				grey = -choppy;
			else {
				rnd = WaterTable[r->MeshEffect][rndoff & 0x3C].random;
				shimmer = WaterTable[r->MeshEffect][((wibble >> 2) + rnd) & 0x3F].shimmer;
				abs = WaterTable[r->MeshEffect][((wibble >> 2) + rnd) & 0x3F].abs;
				grey = (shimmer + abs) << 3;
			}
			if (grey < 0) grey = 0; else if (grey > 255) grey = 255;

			int32_t effect[3] = { grey, grey, grey };
			NGFlepVertexShaderBlend(water_rule, effect);

			const int32_t dyn[3] = { lB, lG, lR };
			int32_t *out[3] = { &cB, &cG, &cR };
			for (int32_t c = 0; c < 3; c++) {
				int32_t half = NGFlepVertexShaderOp(water_rule, dyn[c], effect[c]);
				if (half < -128) half = -128; else if (half > 127) half = 127;
				*out[c] += half * 2;
				if (*out[c] < 0) *out[c] = 0; else if (*out[c] > 255) *out[c] = 255;   // packuswb
			}
			// T4P_DEBUG_FLEP_VS=1: one vertex per room, once a second.
			if (vs_trace && grey) {
				vs_trace = false;
				fprintf(stderr, "T4P_DEBUG_FLEP_VS: gc=%d room %d (flags %#x) %s vertex %d: effect grey %d -> (%d,%d,%d), dynamic (%d,%d,%d), op %d -> colour (%d,%d,%d)\n",
				        GlobalCounter, int32_t(r - room), r->flags, i < r->nWaterVerts ? "surface" : "shore", i, grey,
				        effect[2], effect[1], effect[0], dyn[2], dyn[1], dyn[0], water_rule->op, cR, cG, cB);
			}
		} else {
		// The exe has one routine per vertex run (room draw 0x470B2F..0x470B80;
		// log 737). Water SURFACE vertices (0x4703A0) take the same choppy value
		// that moved them, negated, as their light: 0x470542..0x470561. SHORE
		// vertices (0x4705F0) take (abs + shimmer) << 3: 0x4707A6..0x4707C2. This
		// used to give both runs the shore formula, and to drop the shift for
		// water scheme 1 - an upstream guess ("may improve visual accuracy to some
		// TRLE levels") the exe does not share: it shifts always. (Scheme 1's abs
		// is -3 read as the byte 253 in both engines, so its shore is always white.)
		if (i < r->nWaterVerts) {
			col = -choppy;
		} else if (i < r->nWaterVerts + r->nShoreVerts) {
			rnd = WaterTable[r->MeshEffect][rndoff & 0x3C].random;
			shimmer = WaterTable[r->MeshEffect][((wibble >> 2) + rnd) & 0x3F].shimmer;
			abs = WaterTable[r->MeshEffect][((wibble >> 2) + rnd) & 0x3F].abs;
			col = (shimmer + abs) << 3;
		} else
			col = 0;

		// In front of the near plane the exe's water routines skip the water's light: their colour
		// code lies past the near-plane branch (0x47046C -> 0x4705B9, 0x470672 -> 0x470827). Such a
		// vertex keeps only what the lights gave it (log 1072).
		if (clipFlag == -128)
			col = 0;

		// The exe adds it to what the lights gave the vertex, keeps that a byte
		// (0x470563..0x470599, 0x4707D1..0x470807) and adds the painted colour,
		// capped as well (0x4708AD, 0x4827CF `paddusb`). So without a light the
		// water's dark phases do nothing, and nothing gets brighter than 255 -
		// both went unnoticed until log 1044.
		lR += col;
		lG += col;
		lB += col;
		if (lR < 0) lR = 0; else if (lR > 255) lR = 255;
		if (lG < 0) lG = 0; else if (lG > 255) lG = 255;
		if (lB < 0) lB = 0; else if (lB > 255) lB = 255;
		cR += lR;
		cG += lG;
		cB += lB;
		if (cR > 255) cR = 255;
		if (cG > 255) cG = 255;
		if (cB > 255) cB = 255;
		}

		// T4P_DEBUG_WATER_FOG_FIX_LEGACY only (log 943 retired it): the port's old
		// reading of CUST_FIX_WATER_FOG_BUG from the manual's words ("the water
		// textures will ignore the Fog density") - the water-surface vertex run
		// [0, nWaterVerts) skips the fog alpha, shore vertices (0x4000) do not.
		CalculateVertexSpecular(vPos, DistanceFogStart, DistanceFogEnd, &cR, &cG, &cB, &sR, &sG, &sB, &sA,
		                        water_fog_fix && i < r->nWaterVerts, i < r->nWaterVerts);

		if (sR > 255) sR = 255;
		else if (sR < 0) sR = 0;
		if (sG > 255) sG = 255;
		else if (sG < 0) sG = 0;
		if (sB > 255) sB = 255;
		else if (sB < 0) sB = 0;
		if (cR > 255) cR = 255;
		else if (cR < 0) cR = 0;
		if (cG > 255) cG = 255;
		else if (cG < 0) cG = 0;
		if (cB > 255) cB = 255;
		else if (cB < 0) cB = 0;

		MyVertexBuffer[i].color = RGBA(cR, cG, cB, 0xFF);
		MyVertexBuffer[i].specular = RGBA(sR, sG, sB, sA);
	}

	if (wibble_trace)
		fprintf(stderr, "FLEP_WIBBLE: gc=%d room %d ripples from above: %d vertices, %d on the surface portal spared\n",
		        (int32_t)GlobalCounter, int32_t(r - room), r->nVerts - r->nWaterVerts, wibble_spared);
}

void ProcessRoomData(ROOM_INFO* r, bool multi_colour_fog) {
	GFXVERTEX* vptr;
	LIGHTINFO* light;
	PCLIGHT_INFO* pclight;
	FOGBULB_STRUCT* bulb;
	int16_t* data_ptr;
	int16_t* faces;
	int16_t* prelight;
	int16_t* prelight_low;   // FLEP "Fix rainbow bug": the vertex word at +6, the colour's three low bits a channel
	float intensity;
	int32_t nWaterVerts, nShoreVerts, nRestOfVerts, nLights, nBulbs;
	uint16_t cR, cG, cB;

	data_ptr = r->data;
	r->nVerts = *data_ptr++;

	if (!r->nVerts) {
		r->num_lights = 0;
		r->Buffer = nullptr;
		return;
	}

	data_ptr += r->nVerts * 6;
	r->FaceData = data_ptr;
	r->gt4cnt = *data_ptr++;
	data_ptr += r->gt4cnt * 5;
	r->gt3cnt = *data_ptr;
	r->verts = (GFXVECTOR*)game_malloc(sizeof(GFXVECTOR) * r->nVerts);
	faces = (int16_t*)SYSTEM_MALLOC(2 * r->nVerts);
	prelight = (int16_t*)SYSTEM_MALLOC(2 * r->nVerts);
	prelight_low = (int16_t*)SYSTEM_MALLOC(2 * r->nVerts);
	data_ptr = r->data + 1;	//go to vert data
	nWaterVerts = 0;

	// TEMP DEBUG (bench repro): disable water/shore vertex classification.
	bool dbg_no_waterverts = T4P_GETENV("T4P_DEBUG_NO_WATERVERTS") != NULL;

	for (int32_t i = 0; i < r->nVerts; i++) {	//get water verts
		if (!dbg_no_waterverts && data_ptr[4] & 0x2000) {
			r->verts[nWaterVerts].x = (float)data_ptr[0];
			r->verts[nWaterVerts].y = (float)data_ptr[1];
			r->verts[nWaterVerts].z = (float)data_ptr[2];
			prelight[nWaterVerts] = data_ptr[5];
			prelight_low[nWaterVerts] = data_ptr[3];
			faces[i] = int16_t(nWaterVerts | 0x8000);
			nWaterVerts++;
		}

		data_ptr += 6;
	}

	data_ptr = r->data + 1;
	nShoreVerts = 0;

	for (int32_t i = 0; i < r->nVerts; i++) {	//again for shore verts
		if (!dbg_no_waterverts && data_ptr[4] & 0x4000 && !(data_ptr[4] & 0x2000)) {
			r->verts[nShoreVerts + nWaterVerts].x = (float)data_ptr[0];
			r->verts[nShoreVerts + nWaterVerts].y = (float)data_ptr[1];
			r->verts[nShoreVerts + nWaterVerts].z = (float)data_ptr[2];
			prelight[nShoreVerts + nWaterVerts] = data_ptr[5];
			prelight_low[nShoreVerts + nWaterVerts] = data_ptr[3];

			faces[i] = int16_t(nShoreVerts + nWaterVerts);
			nShoreVerts++;
		}

		data_ptr += 6;
	}

	data_ptr = r->data + 1;
	nRestOfVerts = 0;

	for (int32_t i = 0; i < r->nVerts; i++) {	//one more for everything else
		if (!(data_ptr[4] & 0x4000) && !(data_ptr[4] & 0x2000)) {
			r->verts[nRestOfVerts + nShoreVerts + nWaterVerts].x = (float)data_ptr[0];
			r->verts[nRestOfVerts + nShoreVerts + nWaterVerts].y = (float)data_ptr[1];
			r->verts[nRestOfVerts + nShoreVerts + nWaterVerts].z = (float)data_ptr[2];
			prelight[nRestOfVerts + nShoreVerts + nWaterVerts] = data_ptr[5];
			prelight_low[nRestOfVerts + nShoreVerts + nWaterVerts] = data_ptr[3];
			faces[i] = int16_t(nRestOfVerts + nShoreVerts + nWaterVerts);
			nRestOfVerts++;
		}

		data_ptr += 6;
	}

	data_ptr = r->FaceData + 1;
	r->nWaterVerts = nWaterVerts;
	r->nShoreVerts = nShoreVerts;

	// The face's texture word is left UNTOUCHED here. Stock tomb4 ORed 0x4000
	// into a quad's word when any of its vertices was a water vertex, and its
	// renderer masked the index with 0x3FFF, so bit 14 was a free flag. TRNG
	// levels index up to 32767 textinfos (Mists of Avalon's X Marks the Spot
	// has 30506) and this port reads the index with 0x7FFF, so bit 14 IS the
	// index now. Upstream Tomb4Plus (1c3aad07, "Fix texturing on some TRNG
	// levels") kept the OR and then cleared bit 14 again on every face
	// touching a water or shore vertex - which repaired the faces the OR had
	// corrupted and, in the same stroke, subtracted 16384 from the texture
	// index of every water-adjacent face whose real index was >= 16384: 1173
	// faces in that level, 176 of them in the waterfall cave of room 42, drawn
	// with someone else's texture (log 579). Nothing in this port reads the
	// water bit from the face word, so neither write is needed.
	for (int32_t i = 0; i < r->gt4cnt; i++) {	//get quad data
		data_ptr[0] = faces[data_ptr[0]] & 0x7FFF;
		data_ptr[1] = faces[data_ptr[1]] & 0x7FFF;
		data_ptr[2] = faces[data_ptr[2]] & 0x7FFF;
		data_ptr[3] = faces[data_ptr[3]] & 0x7FFF;
		data_ptr += 5;	//onto the next quad
	}

	data_ptr++;//skip over tri count

	for (int32_t i = 0; i < r->gt3cnt; i++) {	//tris
		data_ptr[0] = faces[data_ptr[0]] & 0x7FFF;
		data_ptr[1] = faces[data_ptr[1]] & 0x7FFF;
		data_ptr[2] = faces[data_ptr[2]] & 0x7FFF;
		data_ptr += 4;
	}

	// TEMP DEBUG (bench repro): per-room geometry stats.
	if (T4P_GETENV("T4P_DEBUG_ROOMSTATS")) {
		fprintf(stderr, "ROOMSTATS origin=(%d,%d) nVerts=%d gt4=%d gt3=%d waterverts=%d shoreverts=%d\n",
		        r->x, r->z, r->nVerts, r->gt4cnt, r->gt3cnt, nWaterVerts, nShoreVerts);
		fflush(stderr);
	}

	// TEMP DEBUG (bench repro): report face texture words with suspicious bits.
	if (T4P_GETENV("T4P_DEBUG_ROOMTEX")) {
		int16_t* dbg_ptr = r->FaceData + 1;
		for (int32_t i = 0; i < r->gt4cnt; i++, dbg_ptr += 5) {
			int32_t idx = dbg_ptr[4] & 0x7FFF;
			if (idx >= 11710 || (dbg_ptr[4] & 0x4000)) {
				fprintf(stderr, "ROOMTEX room@(%d,%d) quad %d: texword=%04x idx=%d\n",
				        r->x, r->z, i, (uint16_t)dbg_ptr[4], idx);
			}
		}
		fflush(stderr);
	}

	SYSTEM_FREE(faces);
	CreateVertexNormals(r);
	r->prelight = (int32_t*)game_malloc(sizeof(int32_t *) * r->nVerts);
	r->prelightwater = (int32_t*)game_malloc(sizeof(int32_t *) * r->nVerts);
	r->watercalc = 0;
	uint32_t numVertices = r->nVerts;
	int32_t rainbow_vertices = 0;
	r->Buffer = (GFXVERTEX *)SYSTEM_MALLOC(sizeof(GFXVERTEX) * numVertices);
	vptr = r->Buffer;
	r->posx = (float)r->x;
	r->posy = (float)r->y;
	r->posz = (float)r->z;
	data_ptr = r->data + 1;

	for (int32_t i = 0; i < r->nVerts; i++) {
		vptr->x = r->verts[i].x + (float)r->x;
		vptr->y = r->verts[i].y + (float)r->y;
		vptr->z = r->verts[i].z + (float)r->z;
		vptr->nx = r->vnormals[i].x;
		vptr->ny = r->vnormals[i].y;
		vptr->nz = r->vnormals[i].z;

		cR = ((prelight[i] & 0x7C00) >> 10) << 3;
		cG = ((prelight[i] & 0x3E0) >> 5) << 3;
		cB = (prelight[i] & 0x1F) << 3;

		// FLEP "Fix rainbow bug" (log 755, stub at 0x46FDB1): the three bits
		// each channel lost, from the vertex's word at +6.
		if (NGFlepExePatches()->rainbow_fix) {
			const uint16_t low = (uint16_t)prelight_low[i];
			cR |= (low >> 6) & 7;
			cG |= (low >> 3) & 7;
			cB |= low & 7;

			if (low & 0x1FF)
				rainbow_vertices++;
		}

		r->prelight[i] = RGBA(cR, cG, cB, 0xFF);
		cR = uint16_t((cR * water_color_R) >> 8);
		cG = uint16_t((cG * water_color_G) >> 8);
		cB = uint16_t((cB * water_color_B) >> 8);
		r->prelightwater[i] = RGBA(cR, cG, cB, 0xFF);
		vptr++;
		data_ptr += 6;
	}

	SYSTEM_FREE(prelight);
	SYSTEM_FREE(prelight_low);

	if (NGFlepExePatches()->rainbow_fix && T4P_GETENV("T4P_DEBUG_FLEP_RAINBOW")) {
		fprintf(stderr, "FLEP_RAINBOW: room %d: %d of %d vertices carry low colour bits\n", int32_t(r - room), rainbow_vertices, (int32_t)r->nVerts);
	}

	r->pclight = 0;

	if (r->num_lights) {
		r->pclight = (PCLIGHT_INFO*)game_malloc(sizeof(PCLIGHT_INFO) * r->num_lights);
		nLights = 0;
		nBulbs = NumLevelFogBulbs;

		for (int32_t i = 0; i < r->num_lights; i++) {
			light = &r->light[i];

			if (light->Type == LIGHT_FOG) {
				if (NumLevelFogBulbs >= MAXIMUM_LEVEL_FOGBULBS) {
					Log(1, "Fog Bulb Discarded - More Than %d", MAXIMUM_LEVEL_FOGBULBS);
					continue;
				}

				bulb = &FogBulbs[nBulbs];
				bulb->inRange = 0;
				if (multi_colour_fog)
					bulb->density = light->Intensity;
				else
					bulb->density = (int32_t)light->r;

				bulb->WorldPos.x = (float)light->x;
				bulb->WorldPos.y = (float)light->y;
				bulb->WorldPos.z = (float)light->z;
				if (multi_colour_fog) {
					bulb->r = (int32_t)light->r;
					bulb->g = (int32_t)light->g;
					bulb->b = (int32_t)light->b;
					bulb->rad = light->Outer * 1.25f;
				} else {
					bulb->rad = light->Outer;
				}
				bulb->sqrad = SQUARE(bulb->rad);
				bulb->inv_sqrad = 1 / bulb->sqrad;
				nBulbs++;
				NumLevelFogBulbs = nBulbs;
			} else {
				if (!light->r && !light->g && !light->b && light->Type == LIGHT_SPOT)
					continue;

				pclight = &r->pclight[nLights];
				// The exe's 1/255 is one constant (0x4A72F8) that a hand patch can
				// raise - Quest of Gold's lights are 1.51 times as bright on objects
				// (log 784).
				const float colour_scale = NGFlepExePatches()->object_light_scale * (1.0F / 255.0F);
				pclight->r = light->r * colour_scale;
				pclight->g = light->g * colour_scale;
				pclight->b = light->b * colour_scale;
				intensity = r->light[nLights].Intensity;

				if (intensity < 0)
					intensity = -intensity;

				intensity *= 1.0F / 8191.0F;
				pclight->r *= intensity;
				pclight->g *= intensity;
				pclight->b *= intensity;

				if (r->light[nLights].Type)
					pclight->shadow = int32_t(intensity * 255);

				pclight->x = (float)light->x;
				pclight->y = (float)light->y;
				pclight->z = (float)light->z;
				pclight->ix = light->x;
				pclight->iy = light->y;
				pclight->iz = light->z;
				pclight->nx = -light->nx;
				pclight->ny = -light->ny;
				pclight->nz = -light->nz;
				pclight->inx = int32_t(light->nx * -16384.0F);
				pclight->iny = int32_t(light->ny * -16384.0F);
				pclight->inz = int32_t(light->nz * -16384.0F);
				pclight->Inner = light->Inner;
				pclight->Outer = light->Outer;
				pclight->InnerAngle = 2 * acos(light->Inner);
				pclight->OuterAngle = 2 * acos(light->Outer);

				if (r->light[nLights].Type == LIGHT_SPOT && pclight->OuterAngle > 3.1415927F) {
					Log(1, "SpotLight Corrected");
					pclight->OuterAngle = 3.1415927F;
				}

				pclight->Cutoff = light->Cutoff;
				pclight->Type = light->Type;
				nLights++;
			}
		}
	}
}

void InsertRoom(ROOM_INFO* r) {
	T4PFoggedFaces fogged;   // Direct3D transforms, lights and fogs a room in the exe (polyinsert.h)
	TEXTURESTRUCT* pTex;
	int16_t* data;
	int16_t numQuads, numTris;
	bool doublesided;

	clip_left = r->left;
	clip_right = r->right;
	clip_bottom = r->bottom;
	clip_top = r->top;

	// TEMP DEBUG (dangling-crate cut repro): label this room's face inserts so
	// the polyinsert dumps say which room's mesh owns each face near the cut.
	static const bool dbg_room_faces = T4P_GETENV("T4P_DEBUG_ROOM_FACES") != NULL;
	if (dbg_room_faces && GlobalCounter >= 10 && GlobalCounter < 12) {
		fprintf(stderr, "ROOMFACES: begin room=%d win=(l=%d,r=%d,t=%d,b=%d)\n",
		        (int32_t)(r - room), r->left, r->right, r->top, r->bottom);
		fflush(stderr);
		g_t4p_dbg_dump_static_faces = 1000 + (int32_t)(r - room);
	}

	if (r->nVerts) {
		ProcessRoomDynamics(r);
		ProcessRoomVertices(r);

		// Attribute 1 or 2 -> sort list, anything higher is not drawn (0x470BE3
		// / 0x470C6B); FLEP's blending-modes patch makes that limit 13 (log 735).
		const int32_t max_sorted_type = NGFlepExePatches()->blend_room_max_type;

		data = r->FaceData;
		numQuads = *data++;

		for (int32_t i = 0; i < numQuads; i++, data += 5) {
			// TRNG: use full textinfo mask range.
			pTex = &textinfo[data[4] & 0x7FFF];
			doublesided = (data[4] >> 15) & 1;

			if (!pTex->drawtype)
				AddQuadZBuffer(MyVertexBuffer, data[0], data[1], data[2], data[3], pTex, doublesided);
			else if (pTex->drawtype <= max_sorted_type)
				AddQuadSorted(MyVertexBuffer, data[0], data[1], data[2], data[3], pTex, doublesided);
		}

		numTris = *data++;

		for (int32_t i = 0; i < numTris; i++, data += 4) {
			// TRNG: use full textinfo mask range.
			pTex = &textinfo[data[3] & 0x7FFF];
			doublesided = (data[3] >> 15) & 1;

			if (!pTex->drawtype)
				AddTriZBuffer(MyVertexBuffer, data[0], data[1], data[2], pTex, doublesided);
			else if (pTex->drawtype <= max_sorted_type)
				AddTriSorted(MyVertexBuffer, data[0], data[1], data[2], pTex, doublesided);
		}
	}

	if (g_t4p_dbg_dump_static_faces >= 1000)
		g_t4p_dbg_dump_static_faces = 0; // TEMP DEBUG (dangling-crate cut repro)
}

void CalcTriFaceNormal(GFXVECTOR* p1, GFXVECTOR* p2, GFXVECTOR* p3, GFXVECTOR* N) {
	FVECTOR u, v;

	u.x = p1->x - p2->x;
	u.y = p1->y - p2->y;
	u.z = p1->z - p2->z;
	v.x = p3->x - p2->x;
	v.y = p3->y - p2->y;
	v.z = p3->z - p2->z;
	N->x = v.z * u.y - v.y * u.z;
	N->y = v.x * u.z - v.z * u.x;
	N->z = v.y * u.x - v.x * u.y;
}

#define ACCUMULATE_ORIGINAL_MESH_TABLE_PTR(ptr, size) ptr += ((size + 3) & -4);

void ProcessMeshData(int32_t num_meshes) {
	MESH_DATA* mesh;
	GFXVERTEX* vtx;
	int16_t* mesh_ptr;
	int16_t* last_mesh_ptr;
	int32_t lp;
	int16_t c;

	Log(2, "ProcessMeshData %d", num_meshes);
	num_level_meshes = num_meshes;
	mesh_vtxbuf = (MESH_DATA**)game_malloc(sizeof(MESH_DATA *) * num_meshes);
	mesh_base = (int16_t*)malloc_ptr;
	last_mesh_ptr = 0;
	mesh = (MESH_DATA*)(size_t)num_meshes;

	// Config key kept as-is for mod compatibility; its meaning is now "this game's meshes may
	// carry a full 16-bit vertex count", not "exactly 256" (see the decode below).
	bool hack_allow_meshes_with_exactly_256_vertices = get_game_mod_global_info()->trng_hack_allow_meshes_with_exactly_256_vertices;

	uint32_t original_mesh_table_ptr_32x = 0;
	uint32_t original_mesh_table_ptr_native = 0;

	mesh_mapping_table_count = num_meshes;
	mesh_mapping_table = (MESH_MAP_TABLE_ENTRY *)SYSTEM_REALLOC(mesh_mapping_table, num_meshes * sizeof(MESH_MAP_TABLE_ENTRY));

	for (int32_t i = 0; i < num_meshes; i++) {
		mesh_ptr = meshes[i];

		mesh_mapping_table[i].mesh_x32_ptr = original_mesh_table_ptr_32x;
		mesh_mapping_table[i].mesh_native_ptr = original_mesh_table_ptr_native;

		if (mesh_ptr == last_mesh_ptr) {
			meshes[i] = (int16_t*)mesh;
			mesh_vtxbuf[i] = mesh;
		} else {
			last_mesh_ptr = mesh_ptr;
			mesh = (MESH_DATA*)game_malloc(sizeof(MESH_DATA));

			ACCUMULATE_ORIGINAL_MESH_TABLE_PTR(original_mesh_table_ptr_32x, X32_SAVEGAME_MESH_SIZE);
			ACCUMULATE_ORIGINAL_MESH_TABLE_PTR(original_mesh_table_ptr_native, INTERNAL_SAVEGAME_MESH_SIZE);

			memset(mesh, 0, sizeof(MESH_DATA));
			meshes[i] = (int16_t*)mesh;
			mesh_vtxbuf[i] = mesh;
			mesh->x = mesh_ptr[0];
			mesh->y = mesh_ptr[1];
			mesh->z = mesh_ptr[2];
			mesh->r = mesh_ptr[3];
			mesh->flags = mesh_ptr[4];
			mesh->nVerts = mesh_ptr[5] & 0xFF;
			lp = 0;

			// A mesh header word whose LOW byte is zero is ambiguous, and getting it
			// wrong is fatal rather than cosmetic (see the crash note below).
			//
			// There are exactly two ways such a word arises:
			//
			//  1. CreateSkinningData - which runs immediately before this function -
			//     marks Lara's fully-skinned joint meshes and her three hair meshes by
			//     shifting their vertex count into the HIGH byte, precisely so that this
			//     loop reads "no vertices of its own" and skips their vertex block. Their
			//     vertices come from the skinning code instead.
			//
			//  2. The mesh genuinely has a multiple of 256 vertices. Upstream hardcoded a
			//     check for exactly 256 and left a note to revisit "if other numbers are
			//     encountered"; 512 and 768 have since been encountered.
			//
			// The word alone cannot tell them apart, so ask the only party that knows:
			// CreateSkinningData now records which meshes it shifted (IsSkinShiftedMesh).
			// Everything else with a zero low byte is a real high-vertex mesh and is read
			// as a full 16-bit count. That is also what the TRNG-patched exe does - it
			// replaces vanilla's "nVerts = low byte / lp = high byte" pair at tomb4.exe
			// 0x46F5C2 with a call into the DLL that writes nVerts itself and skips the
			// lp read.
			//
			// MEASURED over the 55577 meshes of every installed game: the only file-borne
			// header words with a zero low byte are 256 (3 levels), 512 (Mists of Avalon
			// MoA04-mainhall) and 768 (TRBiohazard level8/end, AnotherBloodyChristmas
			// intro/level7-end); read as full counts, every one of those meshes parses to
			// exactly its next mesh boundary with every polygon index inside its own
			// vertex count.
			//
			// This crashed the game (2026-09-04): TRBiohazard "The Invasion" places static
			// slot 125, whose mesh has 768 vertices, and drawing it walked a garbage gt4
			// list whose "indices" were around 65000. phd_PutPolygons writes a specular
			// alpha byte at MyVertexBuffer[quad[j]] - and MyVertexBuffer[-2] IS the
			// AddQuadZBuffer function pointer, which sits directly below it in
			// function_table.cpp. The write put 0xFF into that pointer's top byte and the
			// next call through it jumped to 0xFF000001006E9444.
			if (!mesh->nVerts && (mesh_ptr[5] == 0 || IsSkinShiftedMesh(mesh_ptr) ||
			                      !hack_allow_meshes_with_exactly_256_vertices)) {
				lp = (mesh_ptr[5] >> 8);
			} else {
				// TRLE: Add support for high vertex meshes. May allow some TREP and NGLE levels to load.
				mesh->nVerts = mesh_ptr[5];
			}

			mesh_ptr += 6;

			if (mesh->nVerts) {
				uint32_t numVertices = mesh->nVerts;
				mesh->Buffer = (GFXVERTEX*)SYSTEM_MALLOC(sizeof(GFXVERTEX) * numVertices);
				vtx = mesh->Buffer;
				for (int32_t j = 0; j < mesh->nVerts; j++) {
					vtx[j].x = mesh_ptr[0];
					vtx[j].y = mesh_ptr[1];
					vtx[j].z = mesh_ptr[2];
					mesh_ptr += 3;
				}

				mesh->nNorms = mesh_ptr[0];
				mesh_ptr++;

				if (!mesh->nNorms)
					mesh->nNorms = mesh->nVerts;

				if (mesh->nNorms > 0) {
					mesh->Normals = (GFXVECTOR*)game_malloc(mesh->nNorms * sizeof(GFXVECTOR));
					ACCUMULATE_ORIGINAL_MESH_TABLE_PTR(original_mesh_table_ptr_32x, mesh->nNorms * sizeof(GFXVECTOR));
					ACCUMULATE_ORIGINAL_MESH_TABLE_PTR(original_mesh_table_ptr_native, mesh->nNorms * sizeof(GFXVECTOR));

					for (int32_t j = 0; j < mesh->nVerts; j++) {
						vtx[j].nx = mesh_ptr[0];
						vtx[j].ny = mesh_ptr[1];
						vtx[j].nz = mesh_ptr[2];
						mesh_ptr += 3;
						D3DNormalise((GFXVECTOR*)&vtx[j].nx);
						mesh->Normals[j].x = vtx[j].nx;
						mesh->Normals[j].y = vtx[j].ny;
						mesh->Normals[j].z = vtx[j].nz;
					}

					mesh->prelight = 0;
				} else {
					mesh->Normals = 0;
					mesh->prelight = (int32_t*)game_malloc(sizeof(int32_t *) * mesh->nVerts);

					ACCUMULATE_ORIGINAL_MESH_TABLE_PTR(original_mesh_table_ptr_32x, mesh->nVerts * sizeof(X32_POINTER));
					ACCUMULATE_ORIGINAL_MESH_TABLE_PTR(original_mesh_table_ptr_native, mesh->nVerts * sizeof(int32_t*));

					for (int32_t j = 0; j < mesh->nVerts; j++) {
						c = 255 - (mesh_ptr[0] >> 5);
						mesh->prelight[j] = RGBONLY(c, c, c);
						mesh_ptr++;
					}
				}
			} else {
				mesh_ptr += 6 * lp + 1;
			}

			mesh->ngt4 = mesh_ptr[0];
			mesh_ptr++;

			if (mesh->ngt4) {
				mesh->gt4 = (int16_t*)game_malloc(12 * mesh->ngt4);

				ACCUMULATE_ORIGINAL_MESH_TABLE_PTR(original_mesh_table_ptr_32x, 12 * mesh->ngt4);
				ACCUMULATE_ORIGINAL_MESH_TABLE_PTR(original_mesh_table_ptr_native, 12 * mesh->ngt4);

				lp = 6 * mesh->ngt4;

				for (int32_t j = 0; j < lp; j++)
					mesh->gt4[j] = mesh_ptr[j];

				mesh_ptr += lp;
			}

			mesh->ngt3 = mesh_ptr[0];
			mesh_ptr++;

			if (mesh->ngt3) {
				mesh->gt3 = (int16_t*)game_malloc(10 * mesh->ngt3);
				ACCUMULATE_ORIGINAL_MESH_TABLE_PTR(original_mesh_table_ptr_32x, 10 * mesh->ngt3);
				ACCUMULATE_ORIGINAL_MESH_TABLE_PTR(original_mesh_table_ptr_native, 10 * mesh->ngt3);

				lp = 5 * mesh->ngt3;

				for (int32_t j = 0; j < lp; j++)
					mesh->gt3[j] = mesh_ptr[j];
			}

			// A polygon index that leaves MyVertexBuffer is not a cosmetic defect: it is
			// a WILD WRITE. phd_PutPolygons's drawtype-2 pass writes a specular alpha
			// byte at MyVertexBuffer[index], and MyVertexBuffer's low neighbours in
			// function_table.cpp are the engine's own function pointers - index -2 is
			// AddQuadZBuffer, which is how the 2026-09-04 misparse turned into a jump to
			// 0xFF000001006E9444 a mile from its cause. Refuse to draw such a mesh, and
			// say which one it was.
			//
			// A skin-shifted mesh legitimately reports nVerts 0 (its vertices come from
			// the skinning code), so its indices can only be bounds-checked against the
			// buffer, not against its own count.
			{
				const int32_t vertex_buffer_size = (int32_t)(sizeof(MyVertexBuffer) / sizeof(MyVertexBuffer[0]));
				// A mesh the skinning code completes cannot be checked against its
				// own count: Lara's four BENDING joints (knees, elbows) keep only
				// their middle vertex ring - nVerts 5 - while their polygons still
				// index the 10 welded vertices that SkinVerticesToScratch writes
				// into MyVertexBuffer just before the mesh is drawn. Checking those
				// against nVerts declared all four "unusable" and dropped them,
				// which is a see-through band across every knee and elbow in any
				// level whose joints are the stock 15-vertex sleeves.
				const bool skin_supplied = IsSkinSuppliedMesh(last_mesh_ptr);
				const int32_t index_limit = (!skin_supplied && mesh->nVerts > 0 && mesh->nVerts < vertex_buffer_size)
				                            ? mesh->nVerts : vertex_buffer_size;
				int32_t bad_index = -1;
				for (int32_t j = 0; bad_index < 0 && j < 6 * (int32_t)mesh->ngt4; j++) {
					if (j % 6 < 4 && (mesh->gt4[j] < 0 || mesh->gt4[j] >= index_limit))
						bad_index = mesh->gt4[j];
				}
				for (int32_t j = 0; bad_index < 0 && j < 5 * (int32_t)mesh->ngt3; j++) {
					if (j % 5 < 3 && (mesh->gt3[j] < 0 || mesh->gt3[j] >= index_limit))
						bad_index = mesh->gt3[j];
				}
				if (bad_index >= 0 || mesh->nVerts > vertex_buffer_size) {
					Log(0, "ProcessMeshData: mesh %d is unusable (nVerts %d, ngt4 %u, ngt3 %u, "
					    "vertex index %d outside 0..%d) - dropping its polygons rather than drawing it",
					    i, mesh->nVerts, mesh->ngt4, mesh->ngt3, bad_index, index_limit - 1);
					mesh->ngt4 = 0;
					mesh->ngt3 = 0;
				}
			}

			// TEMP DEBUG (bench repro): dump parsed mesh stats for diffing.
			if (T4P_GETENV("T4P_DEBUG_MESH")) {
				fprintf(stderr, "MESH %d: nVerts=%d nNorms=%d ngt4=%d ngt3=%d\n",
				        i, mesh->nVerts, mesh->nNorms, mesh->ngt4, mesh->ngt3);
			}
		}
	}

	// What tomb4.exe's ProcessMeshData (0x46F4F0) took from game_malloc, for the
	// simulated offset of the item array (log 1134): its table of 4-byte mesh
	// pointers (0x46F517), then per new mesh the 38-byte MESH_DATA and its normals,
	// shades and faces - exactly what original_mesh_table_ptr_32x has added up.
	increment_virtual_game_malloc_offset((size_t)num_meshes * 4);
	increment_virtual_game_malloc_offset(original_mesh_table_ptr_32x);

	Log(2, "End ProcessMeshData");
}

void InitBuckets() {
	TEXTUREBUCKET *bucket;

	for (int32_t i = 0; i < MAX_BUCKETS; i++) {
		bucket = &Bucket[i];
		bucket->tpage = -1;
		bucket->nVtx = 0;
	}
}

void DrawBucket(TEXTUREBUCKET* bucket) {
	if (bucket->tpage == 1)
		bucket->tpage = 1;

	if (!bucket->nVtx)
		return;

	if (Textures[bucket->tpage].bump && App.BumpMapping) {
		DrawPrimitiveCnt++;
	}

	uint64_t state = 0
	                 | BGFX_STATE_WRITE_RGB
	                 | BGFX_STATE_WRITE_Z
	                 | BGFX_STATE_DEPTH_TEST_LESS
	                 | UINT64_C(0);

	bgfx::update(bucket->handle, 0, bgfx::copy(bucket->vtx, bucket->nVtx * sizeof(GFXTLBUMPVERTEX)));

	bgfx::setVertexBuffer(0, bucket->handle, 0, bucket->nVtx);
	bgfx::setTexture(0, s_texColor, Textures[bucket->tpage].tex);
	bgfx::setState(state);

	bgfx::submit(0, m_outputVTLTexProgram);

	bucket->nVtx = 0;
	bucket->tpage = -1;
	DrawPrimitiveCnt++;
}

void FindBucket(int32_t tpage, GFXTLBUMPVERTEX** Vpp, int32_t** nVtxpp) {
}

void DrawBuckets() {
}

void CreateVertexNormals(ROOM_INFO* r) {
	GFXVECTOR p1;
	GFXVECTOR p2;
	GFXVECTOR p3;
	GFXVECTOR n1;
	GFXVECTOR n2;
	int16_t* data;
	int16_t nQuads;
	int16_t nTris;

	data = r->FaceData;
	r->fnormals = (GFXVECTOR*)game_malloc(sizeof(GFXVECTOR) * (r->gt3cnt + r->gt4cnt));
	nQuads = *data++;

	for (int32_t i = 0; i < nQuads; i++) {
		p1 = r->verts[data[0]];
		p2 = r->verts[data[1]];
		p3 = r->verts[data[2]];
		CalcTriFaceNormal(&p1, &p2, &p3, &n1);

		p1 = r->verts[data[0]];
		p2 = r->verts[data[2]];
		p3 = r->verts[data[3]];
		CalcTriFaceNormal(&p1, &p2, &p3, &n2);

		n1.x += n2.x;
		n1.y += n2.y;
		n1.z += n2.z;
		D3DNormalise(&n1);
		r->fnormals[i] = n1;
		data += 5;
	}

	nTris = *data++;

	for (int32_t i = 0; i < nTris; i++) {
		p1 = r->verts[data[0]];
		p2 = r->verts[data[1]];
		p3 = r->verts[data[2]];
		CalcTriFaceNormal(&p1, &p2, &p3, &n1);
		D3DNormalise(&n1);
		r->fnormals[nQuads + i] = n1;
		data += 4;
	}

	r->vnormals = (GFXVECTOR*)game_malloc(sizeof(GFXVECTOR) * r->nVerts);

	data = r->FaceData;
	nQuads = *data++;

	data += nQuads * 5;
	nTris = *data;

	for (int32_t i = 0; i < r->nVerts; i++) {
		n1.x = 0;
		n1.y = 0;
		n1.z = 0;

		data = r->FaceData + 1;

		for (int32_t j = 0; j < nQuads; j++) {
			if (data[0] == i || data[1] == i || data[2] == i || data[3] == i) {
				n1.x += r->fnormals[j].x;
				n1.y += r->fnormals[j].y;
				n1.z += r->fnormals[j].z;
			}

			data += 5;
		}

		data++;

		for (int32_t j = 0; j < nTris; j++) {
			if (data[0] == i || data[1] == i || data[2] == i) {
				n1.x += r->fnormals[nQuads + j].x;
				n1.y += r->fnormals[nQuads + j].y;
				n1.z += r->fnormals[nQuads + j].z;
			}

			data += 4;
		}

		D3DNormalise(&n1);
		r->vnormals[i] = n1;
	}
}

#include "../tomb4/pch.h"
#include "audio.h"
#include "output.h"
#include "d3dmatrix.h"
#include "../game/objects.h"
#include "function_table.h"
#include "lighting.h"
#include "dxshell.h"
#include "drawroom.h"
#include "3dmath.h"
#include "polyinsert.h"
#include "../game/effects.h"
#include "../game/draw.h"
#include "../game/trng/trng_anim_texture.h"
#include "specificfx.h"
#include "../tomb4/level_facts.h"
#include "function_stubs.h"
#include "../game/newinv.h"
#include "../game/trep/trep_extras.h"
#include "../game/trep/esse.h"
#include "../game/trng/trng_classic_inventory.h"
#include "../game/trng/trng_keypad.h"
#include "time.h"
#include "winmain.h"
#include "../game/tomb4fx.h"
#include "../game/delstuff.h"
#include "../game/camera.h"
#include "gamemain.h"
#include "LoadSave.h"
#include "input.h"
#include "file.h"
#include "texture.h"
#include "../game/lara.h"
#include "../game/deltapak.h"
#include "../game/health.h"
#include "../game/control.h"
#include "../game/text.h"
#include "../game/gameflow.h"
#include "../game/spotcam.h"
#include "../game/effect2.h"
#include "../tomb4/tomb4.h"
#include "../tomb4/mod_config.h"
#include "bgfx.h"
#include "../tomb4/tomb4plus/t4plus_objects.h"
#include "../game/trng/trng.h"
#include "../game/trng/trng_akyvmix02_tools.h"
#include "../game/trng/trng_script_parser.h"
#include "../game/trng/trng_extra_state.h"
#include "../game/trng/trng_diary.h"
#include "../game/trng/trng_flep_patches.h"
#include "drawbars.h"
#include "trng_background.h"
#include "../game/trep/esse.h"
#include "../game/savegame.h"
#include <string>

bool using_multi_color_fog_bulbs = false;

GFXTLVERTEX SkinVerts[40][12];
int16_t SkinClip[40][12];
int32_t GlobalAlpha = 0xFF000000;
int32_t g_t4p_debug_watch_item = -1;
int32_t g_t4p_debug_objbounds_verbose = 0;
int32_t GlobalAmbient;

float AnimatingTexturesV[16][8][3];
static int16_t AnimatingTexturesVOffset;

// The train's own look - fog at fixed distances (12 to 20 blocks) with a fade of its own, unlit meshes tinted
// with the desert's colour, the horizon's quads white with a fog band - is the RETAIL tomb4.exe's (Troye's
// decompilation of it, 2022: `GF_TRAIN || gfCurrentLevel == 5 || gfCurrentLevel == 6` in its sky routine).
// The level editor's tomb4.exe, which the custom levels run, has none of it (log 1079): it tests GF_TRAIN (the
// level flags' sign bit) only for the train's floor and window (0x44E832, 0x44EA3E, 0x450B28), the boxes
// (0x473EAF), Lara (0x40CA54), the camera (0x420A11), the enemy jeep (0x45CA41) and OmniFog (0x47FF6F); 0x47D6A0 has no
// such branch. So a level editor game's train level (TRBiohazard's "The Locomotion") is fogged and coloured as
// any other. The retail game keeps it (tr_level_editor false, as S_InitialisePolyList's train fog colour), and
// a manifest's force_train_fog asks for it anywhere. T4P_DEBUG_TRAIN_FOG_ALL_GAMES=1: the look before 1079a.
bool T4PTrainFog() {
	static const bool all_games = T4P_GETENV("T4P_DEBUG_TRAIN_FOG_ALL_GAMES") != nullptr;

	return (gfLevelFlags & GF_TRAIN && (all_games || !get_game_mod_global_info()->tr_level_editor)) ||
	       get_game_mod_level_environment_info(gfCurrentLevel)->force_train_fog;
}

TR_FORCE_INLINE void CalculateVertexSpecular(
    FVECTOR vPos,
    float DistanceFogStart,
    float DistanceFogEnd,
    int32_t *cR,
    int32_t *cG,
    int32_t *cB,
    int32_t *sR,
    int32_t *sG,
    int32_t *sB,
    int32_t *sA,
    bool ignore_distance_fog,
    bool unsplit) {
	float distance_fog_value = 0.0;
	float overbright_value = 1.0F;

	if (!ignore_distance_fog && vPos.z > DistanceFogStart) {

		if (T4PTrainFog()) {
			distance_fog_value = (vPos.z - DistanceFogStart) / float(HALF_BLOCK_SIZE);
			overbright_value = 1.0F - (vPos.z - DistanceFogStart) / float(HALF_BLOCK_SIZE);
			*sA -= int32_t(distance_fog_value * (255.0F / 8.0F));

			if (*sA < 0)
				*sA = 0;
			else if (*sA > 255)
				*sA = 255;
		} else {
			float CustomDistanceFogStart = DistanceFogStart;
			float CustomDistanceFogEnd = DistanceFogEnd;

			// T4Plus: Hack to allow volumetric and distance fog to co-exist when using BGFX renderer.
			// (Used only by T4P_DEBUG_VOLUMETRIC_FOG_LEGACY since log 903 - see below.)
			CustomDistanceFogStart = DistanceFogEnd - (DistanceFogStart * 0.1F);
			CustomDistanceFogEnd = DistanceFogEnd;
			if (CustomDistanceFogStart > CustomDistanceFogEnd) {
				CustomDistanceFogStart = DistanceFogStart;
			}

			if (DistanceFogEnd < 0.0F) {
				distance_fog_value = (vPos.z - DistanceFogStart) * (255.0F / DistanceFogStart);
				overbright_value = 1.0F - ((vPos.z - DistanceFogStart) * (255.0F / DistanceFogStart));
			} else {
				distance_fog_value = ((vPos.z - CustomDistanceFogStart) / (CustomDistanceFogEnd - CustomDistanceFogStart)) * 255.0F;
				// Calculate the inverse of the fog value so that the overbrightening fades out with fog.
				overbright_value = 1.0F - ((vPos.z - DistanceFogStart) / (DistanceFogEnd - DistanceFogStart));
			}

			// Volumetric FX (entry 17, log 903). The exe lights and fogs rooms and
			// objects through Direct3D - ProcessVertices with D3DVOP_TRANSFORM |
			// D3DVOP_LIGHT (0x470AEA rooms, 0x47BC09 objects) - so a vertex's
			// specular alpha is D3D's LINEAR vertex fog between the light states
			// FOGSTART and FOGEND (set at 0x475030 from 0x4B2498 / 0x4B249C, the
			// level's fog start and end; TRNG re-sets the start from the same float,
			// stub 0x100d3e76): 255 * (end - z) / (end - start), clamped. With
			// Volumetric FX on, the four polygon inserts run OmniFog (0x47FF50),
			// which multiplies the vertex colour by that alpha and makes it 255: the
			// scene fades to BLACK from the fog start to the fog end, and no fog
			// colour shows ("The Distance Fog is ONLY VISIBLE when Volumetric FX is
			// DISABLED", the manual's FogRange=). A start behind the camera darkens
			// even the nearest vertex, by -start / (end - start). This used to fade
			// over the last tenth of the start before the end only - an upstream
			// stand-in "to allow volumetric and distance fog to co-exist";
			// T4P_DEBUG_VOLUMETRIC_FOG_LEGACY=1 brings it back for an A/B.
			if (IsVolumetric()) {
				if (T4P_GETENV("T4P_DEBUG_VOLUMETRIC_FOG_LEGACY")) {
					if (CustomDistanceFogEnd < 0.0F) {
						distance_fog_value = (vPos.z - CustomDistanceFogStart) / float(HALF_BLOCK_SIZE);
						*sA -= int32_t(distance_fog_value * (255.0F / 8.0F));

						if (*sA < 0)
							*sA = 0;
					} else {
						*sA = 255 - int32_t(distance_fog_value);
						if (*sA < 0)
							*sA = 0;
						else if (*sA > 255)
							*sA = 255;
					}
				} else {
					float fog;

					// A start at or past the end: nothing before the start (the test
					// above), everything behind it (bgfx.cpp has the same, log 1029).
					if (DistanceFogEnd > DistanceFogStart)
						fog = (DistanceFogEnd - vPos.z) / (DistanceFogEnd - DistanceFogStart);
					else
						fog = 0.0F;

					if (fog < 0.0F)
						fog = 0.0F;
					else if (fog > 1.0F)
						fog = 1.0F;

					*sA = int32_t(fog * 255.0F);
				}
			}
		}
	}

	// A water-surface vertex: the exe's colour loop for the run [0, nWaterVerts) adds the painted
	// light to the lit one (paddusb, 0x4708AD; FLEP's rule path 0x816A40 the same) and stores it -
	// it never calls the split 0x4827B0 / 0x482830 the rest of the room goes through, so the
	// surface keeps half the light of the same paint elsewhere and has no overbright (log 1073,
	// the port's decision: follow the original).
	if (unsplit)
		return;

	if (overbright_value < 0.0F) {
		overbright_value = 0.0F;
	}

	if (*cR - 128 <= 0)
		*cR <<= 1;
	else {
		*sR = (int32_t)((float)((*cR - 128) >> 1) * overbright_value);
		*cR = 255;
	}

	if (*cG - 128 <= 0)
		*cG <<= 1;
	else {
		*sG = (int32_t)((float)((*cG - 128) >> 1) * overbright_value);
		*cG = 255;
	}

	if (*cB - 128 <= 0)
		*cB <<= 1;
	else {
		*sB = (int32_t)((float)((*cB - 128) >> 1) * overbright_value);
		*cB = 255;
	}
}

void ProcessObjectMeshVertices(MESH_DATA* mesh) {
	FVECTOR vPos;
	FVECTOR vtx;
	FVECTOR n;
	float* v;
	int16_t* clip;
	static float DistanceFogStart;
	static float DistanceFogEnd;
	static float DistanceClipRange;
	float zv, fR, fG, fB;
	int32_t cR, cG, cB, cA, sA, sR, sG, sB;
	int16_t clipFlag;

	clip = clipflags;
	// An inventory item in a TRNG game: no fog (log 1039).
	const bool menu_unfogged = BGFXMenuUnfogged();

	MOD_LEVEL_ENVIRONMENT_INFO *environment_info = get_game_mod_level_environment_info(gfCurrentLevel);

	if (T4PTrainFog()) {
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
	}

	v = (float *)mesh->Buffer;
	const bool lit = MeshIsLit();

	// Lit in camera space, as Direct3D lights it (log 1084): the lights carried into
	// camera space once (by the camera's matrix since log 1088 - MeshLightsToView), each
	// vertex lit where D3DMView puts it (vPos), its normal through the matrix's inverse
	// transposed, normalised.
	MeshLightsToView();
	FVECTOR nView;

	// FLEP's vertex shader, type 3 (log 898): a rule for the slot and mesh the
	// draw site set recolours the lit vertices (0x47B90F -> 0x816B60; the
	// blends at 0x816BC0). NULL in every game without such a rule.
	const NG_FLEP_VS_RULE *mesh_rule = NGFlepVertexShaderMeshRule(3);
	bool vs_trace = mesh_rule && T4P_GETENV("T4P_DEBUG_FLEP_VS") != NULL && (GlobalCounter % 30) == 0;

	for (int32_t i = 0; i < mesh->nVerts; i++) {
		vtx.x = *v++;
		vtx.y = *v++;
		vtx.z = *v++;
		if (mesh->Normals) {
			n.x = mesh->Normals[i].x;
			n.y = mesh->Normals[i].y;
			n.z = mesh->Normals[i].z;
		} else {
			n.x = 0;
			n.y = 0;
			n.z = 0;
		}
		v += 5;

		vPos.x = vtx.x * D3DMView._11 + vtx.y * D3DMView._21 + vtx.z * D3DMView._31 + D3DMView._41;
		vPos.y = vtx.x * D3DMView._12 + vtx.y * D3DMView._22 + vtx.z * D3DMView._32 + D3DMView._42;
		vPos.z = vtx.x * D3DMView._13 + vtx.y * D3DMView._23 + vtx.z * D3DMView._33 + D3DMView._43;

		MyVertexBuffer[i].tu = vPos.x;
		MyVertexBuffer[i].tv = vPos.y;

		sA = 0xFF;
		sR = 0;
		sG = 0;
		sB = 0;

		if (lit || MeshTorchBeam.on)
			MeshNormalToView(&n, &nView);

		// The level's lights (log 1046), and flares, fires, gun flashes, explosions (log 1044).
		if (lit) {
			fR = (float)ambientR;
			fG = (float)ambientG;
			fB = (float)ambientB;
			MeshLight(&vPos, &nView, &fR, &fG, &fB);
			cR = (int32_t)fR;
			cG = (int32_t)fG;
			cB = (int32_t)fB;
		} else {
			cR = ambientR;
			cG = ambientG;
			cB = ambientB;
		}

		// The lamp of the binoculars / headlights (log 1043).
		if (MeshTorchBeam.on) {
			const float torch_light = TorchBeamLight(&MeshTorchBeam, &vPos, &nView);

			if (torch_light > 0) {
				cR = TorchBeamAdd(cR, TorchBeamChannel(&MeshTorchBeam, torch_light, 0));
				cG = TorchBeamAdd(cG, TorchBeamChannel(&MeshTorchBeam, torch_light, 1));
				cB = TorchBeamAdd(cB, TorchBeamChannel(&MeshTorchBeam, torch_light, 2));
			}
		}

		// Direct3D's lighting ends in a byte per channel, so no light makes an object
		// whiter than 255 does (log 1044).
		if (cR > 255) cR = 255;
		if (cG > 255) cG = 255;
		if (cB > 255) cB = 255;

		cA = (GlobalAlpha >> 24) & 0xff;

		if (mesh_rule) {
			// The exe blends the lit colour as it is in the vertex - a byte
			// per channel, before the split into colour and overbright
			// (CalcColorSplit; CalculateVertexSpecular here).
			int32_t bgr[3] = { cB < 0 ? 0 : cB > 255 ? 255 : cB, cG < 0 ? 0 : cG > 255 ? 255 : cG, cR < 0 ? 0 : cR > 255 ? 255 : cR };
			if (vs_trace) {
				fprintf(stderr, "T4P_DEBUG_FLEP_VS: gc=%d mesh rule %d (type 3): slot %d mesh %d, vertex %d lit (%d,%d,%d)",
				        GlobalCounter, int32_t(mesh_rule - NGFlepExePatches()->vertex_shader_rules) + 1,
				        ng_flep_vs.desc1, ng_flep_vs.desc2, i, bgr[2], bgr[1], bgr[0]);
			}
			NGFlepVertexShaderBlend(mesh_rule, bgr);
			cB = bgr[0];
			cG = bgr[1];
			cR = bgr[2];
			if (vs_trace) {
				vs_trace = false;
				fprintf(stderr, " -> (%d,%d,%d)\n", cR, cG, cB);
			}
		}

		// Seen from under water, an object in a dry room is tinted - the lit colour, BEFORE the split into
		// colour and overbright (the exe's 0x47B93C, then 0x482830; log 1080: until build 1080a the split
		// colour was tinted and the overbright not). With a type-3 rule the rule's blends take the place of
		// this tint (the patch's loop at 0x816BC0 is the exe's tint loop). The exe multiplies in 16 bits
		// (`imul bx, w[0x4B04A4]`): a green from 147 or a blue from 129 overflows and turns the vertex red
		// and white - an error of the original, not followed.
		if (current_item && !mesh_rule) {
			if (!(room[current_item->room_number].flags & ROOM_UNDERWATER) && NGFlepUnderwaterTint()) {
				cR = (cR * water_color_R) >> 8;
				cG = (cG * water_color_G) >> 8;
				cB = (cB * water_color_B) >> 8;
			}
		}

		CalculateVertexSpecular(vPos, DistanceFogStart, DistanceFogEnd, &cR, &cG, &cB, &sR, &sG, &sB, &sA, menu_unfogged);

		clipFlag = 0;

		if (vPos.z < f_mznear) {
			clipFlag = -128;
			if (vPos.z >= 20.0F && T4P_GETENV("T4P_DEBUG_FAR_PLANE"))   // cut only by a near plane over tomb4's 20 (log 967)
				T4PFarPlaneTrace(current_item ? 4 : 5, vPos.z, T4PNearOnScreen(vPos.x, vPos.y, vPos.z));   // 5: the sky (phd_PutPolygonSkyMesh)
		} else {
			zv = f_mpersp / vPos.z;

			if (DistanceClipRange >= 0) {
				if (vPos.z > DistanceClipRange) {
					clipFlag = 16;
					vPos.z = f_zfar;
				}
			}

			vPos.x = vPos.x * zv + f_centerx;
			vPos.y = vPos.y * zv + f_centery;

			if (NGFlepObjectWibble()) {   // camera.underwater, or the game's ripple patch (log 747)
				// The exe projects a mesh with the rooms' routine 0x470250 (calls 0x47BC7E, 0x47CA5D,
				// 0x47D72B): y moves by the table at the x of before x's own move (log 1072).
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

		MyVertexBuffer[i].color = RGBA(cR, cG, cB, cA);
		MyVertexBuffer[i].specular = RGBA(sR, sG, sB, sA);
	}

}

// painted_ambient: what Direct3D's ambient light state gives a mesh without normals - the colour of a gun
// flash or the motorbike's beam (GlobalAmbient), 0 otherwise (log 1080; see phd_PutPolygons).
void ProcessStaticMeshVertices(MESH_DATA* mesh, int32_t painted_ambient) {
	DYNAMIC* l;
	FVECTOR d;
	FVECTOR lPos;
	FVECTOR vPos;
	FVECTOR vtx;
	float* v;
	int16_t* clip;
	static float DistanceFogStart;
	static float DistanceFogEnd;
	static float DistanceClipRange;
	float zv, val, val2, num;
	int32_t sA, sR, sG, sB, cR, cG, cB, cA, pR, pG, pB;
	int16_t clipFlag;

	clip = clipflags;
	// An inventory item in a TRNG game: no fog (log 1039).
	const bool menu_unfogged = BGFXMenuUnfogged();

	MOD_LEVEL_ENVIRONMENT_INFO *environment_info = get_game_mod_level_environment_info(gfCurrentLevel);

	if (T4PTrainFog()) {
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
	}

	num = 255.0F / DistanceFogStart;
	pR = (StaticMeshShade & 0x1F) << 3;
	pG = ((StaticMeshShade >> 5) & 0x1F) << 3;
	pB = ((StaticMeshShade >> 10) & 0x1F) << 3;
	v = (float*)mesh->Buffer;

	// The dynamic lights that are on, each already moved into the mesh's own
	// frame. This used to be done inside the vertex loop: all MAX_DYNAMICS (127)
	// slots tested, and every lit one re-transformed, for EVERY vertex of every
	// static - none of which depends on the vertex. It was the largest single
	// cost in a frame (Movement At The Monastery, log 714: 4 ms of the ~7 ms a
	// frame needs). Same arithmetic in the same order, done once per mesh.
	struct ActiveStaticLight { DYNAMIC* l; FVECTOR pos; };
	static ActiveStaticLight active_lights[MAX_DYNAMICS];
	int32_t active_light_count = 0;

	// Dynamic light on statics is not stock tomb4: the exe's routine (0x47B9F0)
	// only shades the prelit colour. It is FLEP's "Add dynamic lighting to
	// statics" patch (18 installed games carry it: Kitten, The Cursed Conundrum,
	// the 16 Beyond the Basics games - logs 736, 1087) - whose C routine
	// calculate_static_vertex_light is the loop below, 1.7 included - and,
	// independently, this port's own "Light Static Objects" option, which
	// switches the same thing on in any game. A game with the patch can also
	// say HOW the light joins a static's colour, per static slot: a type-5
	// vertex shader rule.
	//
	// Where the light and the vertex are measured (log 1088): FLEP turns each
	// light into the static's own frame by its matrix TRANSPOSED (0x476650) and
	// measures from the vertex as stored. On a static TRNG scaled s times
	// (Kitten 190, Beyond the Basics 3 710) that puts the light at s squared
	// times its place: a static at half size was lit by a flare from twice as
	// far as its neighbours, one at 2.24 times only within about a block. An
	// error of FLEP's arithmetic, not followed (the port's ruling):
	// the light is placed as for every mesh (MeshLightPlace) and the vertex
	// carried into the same frame by the static's matrix and the camera's
	// inverse (MeshLightBaseInverse) - the same distances as FLEP's for a static
	// that is not scaled, Lara's poison included. The run against FLEP's own
	// hooks and C source: tools/exe_twin objmesh.py OBJ_FLEP=1 (log 1087).
	// T4P_DEBUG_LIGHT_SCALE_SQUARED=1: FLEP's placement.
	const NG_FLEP_EXE_PATCHES *flep = NGFlepExePatches();
	const NG_FLEP_VS_RULE *light_rule = flep->static_dynamic_lighting
		? NGFlepVertexShaderRule(5, StaticMeshNumber, 0) : NULL;
	bool vs_trace = T4P_GETENV("T4P_DEBUG_FLEP_VS") != NULL && (GlobalCounter % 15) == 0;
	// Type 4 (log 898): a rule for the slot the draw site set - a static's, or
	// the moveable's whose prelit mesh this is - recolours the shaded colour
	// before the dynamic light joins it (0x47BA35 -> 0x816C10, 0x47BAAB ->
	// 0x816C70, then 0x47BB0C).
	const NG_FLEP_VS_RULE *colour_rule = NGFlepVertexShaderMeshRule(4);
	bool colour_trace = colour_rule && vs_trace;

	const bool light_squared = T4PLightScaleSquared();

	if (tomb4.static_lighting || flep->static_dynamic_lighting) {
		const float (*g)[3] = MeshLightPlace;

		for (int32_t j = 0; j < MAX_DYNAMICS; j++) {
			l = &dynamics[j];

			if (!l->on)
				continue;

			d.x = l->x - lGlobalMeshPos.x;
			d.y = l->y - lGlobalMeshPos.y;
			d.z = l->z - lGlobalMeshPos.z;

			if (light_squared) {
				lPos.x = D3DLightMatrix._11 * d.x + D3DLightMatrix._12 * d.y + D3DLightMatrix._13 * d.z;
				lPos.y = D3DLightMatrix._21 * d.x + D3DLightMatrix._22 * d.y + D3DLightMatrix._23 * d.z;
				lPos.z = D3DLightMatrix._31 * d.x + D3DLightMatrix._32 * d.y + D3DLightMatrix._33 * d.z;
			} else {
				lPos.x = g[0][0] * d.x + g[0][1] * d.y + g[0][2] * d.z;
				lPos.y = g[1][0] * d.x + g[1][1] * d.y + g[1][2] * d.z;
				lPos.z = g[2][0] * d.x + g[2][1] * d.y + g[2][2] * d.z;
			}

			active_lights[active_light_count].l = l;
			active_lights[active_light_count].pos = lPos;
			active_light_count++;
		}
	}

	// The lamp of the binoculars and the headlights, with "Light Static Objects" (ours
	// alone: neither the exe nor FLEP lights a static with it). Placed as the lights
	// above, its direction made a unit again (log 1088: until build 1088a it kept a
	// scaled static's scale, so a static under 0.81 times its size never fell in the
	// cone and a larger one was lit past its edge).
	const bool static_lamp = tomb4.static_lighting && MeshTorchBeam.on;
	TORCH_BEAM static_beam = MeshTorchBeam;

	if (static_lamp && !light_squared) {
		const float len = sqrtf(SQUARE(static_beam.dir.x) + SQUARE(static_beam.dir.y) + SQUARE(static_beam.dir.z));

		if (len > 0) {
			static_beam.dir.x /= len;
			static_beam.dir.y /= len;
			static_beam.dir.z /= len;
		}
	}

	// A vertex where the lights are placed: the static's matrix (D3DMView), then the
	// camera's inverse - its scale included (log 1088).
	const bool place_vertex = !light_squared && (active_light_count || static_lamp);
	float vb[3][3];

	if (place_vertex) {
		const float* m = &D3DMView._11;

		for (int32_t r = 0; r < 3; r++) {
			for (int32_t c = 0; c < 3; c++)
				vb[r][c] = MeshLightBaseInverse[r][0] * m[4 * c] + MeshLightBaseInverse[r][1] * m[4 * c + 1] + MeshLightBaseInverse[r][2] * m[4 * c + 2];
		}
	}

	for (int32_t i = 0; i < mesh->nVerts; i++) {
		vtx.x = *v++;
		vtx.y = *v++;
		vtx.z = *v++;
		v += 5;

		vPos.x = vtx.x * D3DMView._11 + vtx.y * D3DMView._21 + vtx.z * D3DMView._31 + D3DMView._41;
		vPos.y = vtx.x * D3DMView._12 + vtx.y * D3DMView._22 + vtx.z * D3DMView._32 + D3DMView._42;
		vPos.z = vtx.x * D3DMView._13 + vtx.y * D3DMView._23 + vtx.z * D3DMView._33 + D3DMView._43;
		MyVertexBuffer[i].tu = vPos.x;
		MyVertexBuffer[i].tv = vPos.y;

		cR = CLRR(mesh->prelight[i]);
		cG = CLRG(mesh->prelight[i]);
		cB = CLRB(mesh->prelight[i]);
		cR = (cR * pR) >> 8;
		cG = (cG * pG) >> 8;
		cB = (cB * pB) >> 8;

		// 0x47BA42..0x47BAA6: the exe adds what Direct3D lit the vertex with - for a mesh without normals
		// only the ambient light state - to the shaded colour, each channel capped at 255.
		if (painted_ambient) {
			cR += CLRR(painted_ambient);
			cG += CLRG(painted_ambient);
			cB += CLRB(painted_ambient);
			if (cR > 255) cR = 255;
			if (cG > 255) cG = 255;
			if (cB > 255) cB = 255;
		}

		if (colour_rule) {
			int32_t bgr[3] = { cB, cG, cR };
			NGFlepVertexShaderBlend(colour_rule, bgr);
			if (colour_trace) {
				colour_trace = false;
				fprintf(stderr, "T4P_DEBUG_FLEP_VS: gc=%d mesh rule %d (type 4): slot %d (static %d), vertex %d colour (%d,%d,%d) -> (%d,%d,%d)\n",
				        GlobalCounter, int32_t(colour_rule - flep->vertex_shader_rules) + 1, ng_flep_vs.desc1,
				        StaticMeshNumber, i, cR, cG, cB, bgr[2], bgr[1], bgr[0]);
			}
			cB = bgr[0];
			cG = bgr[1];
			cR = bgr[2];
		}

		cA = (GlobalAlpha >> 24) & 0xff;
		sA = 0xFF;
		sR = 0;
		sG = 0;
		sB = 0;
		int32_t dR = 0, dG = 0, dB = 0;

		FVECTOR lv = vtx;   // the vertex where the lights are placed

		if (place_vertex) {
			lv.x = vb[0][0] * vtx.x + vb[0][1] * vtx.y + vb[0][2] * vtx.z;
			lv.y = vb[1][0] * vtx.x + vb[1][1] * vtx.y + vb[1][2] * vtx.z;
			lv.z = vb[2][0] * vtx.x + vb[2][1] * vtx.y + vb[2][2] * vtx.z;
		}

		for (int32_t j = 0; j < active_light_count; j++) {
			l = active_lights[j].l;
			lPos = active_lights[j].pos;
			val = sqrt(SQUARE(lPos.x - lv.x) + SQUARE(lPos.y - lv.y) + SQUARE(lPos.z - lv.z)) * 1.7F;

			if (val <= l->falloff) {
				val2 = (l->falloff - val) / l->falloff;
				dR += int32_t(val2 * l->r);
				dG += int32_t(val2 * l->g);
				dB += int32_t(val2 * l->b);
			}
		}

		// Nor does the lamp of the binoculars / headlights light a prelit mesh in the
		// exe - it has no normals. With this port's own option it does.
		if (static_lamp) {
			const float torch_light = TorchBeamLight(&static_beam, &lv, nullptr);

			dR += TorchBeamChannel(&static_beam, torch_light, 0);
			dG += TorchBeamChannel(&static_beam, torch_light, 1);
			dB += TorchBeamChannel(&static_beam, torch_light, 2);
		}

		if (!light_rule) {
			// 0x84C89A: paddusb - the light is simply added, saturating.
			cR += dR;
			cG += dG;
			cB += dB;
			if (cR > 255) cR = 255;
			if (cG > 255) cG = 255;
			if (cB > 255) cB = 255;
		} else {
			// 0x84C850: the summed light (each channel capped at 255 by the C
			// routine) goes through the rule's two blends, then the rule's
			// operation joins it to the static's colour at half scale and the
			// result is doubled again - so "none" leaves the static unlit, with
			// its lowest colour bit gone, exactly as the patch does.
			int32_t bgr[3] = { dB > 255 ? 255 : dB, dG > 255 ? 255 : dG, dR > 255 ? 255 : dR };
			NGFlepVertexShaderBlend(light_rule, bgr);
			cB = NGFlepVertexShaderOp(light_rule, cB, bgr[0]) * 2;
			cG = NGFlepVertexShaderOp(light_rule, cG, bgr[1]) * 2;
			cR = NGFlepVertexShaderOp(light_rule, cR, bgr[2]) * 2;
			if (cR > 255) cR = 255; else if (cR < 0) cR = 0;
			if (cG > 255) cG = 255; else if (cG < 0) cG = 0;
			if (cB > 255) cB = 255; else if (cB < 0) cB = 0;
		}

		// T4P_DEBUG_FLEP_VS=1: the first lit vertex of each static draw, twice a
		// second - slot, the light that reached it, the rule and the result.
		if (vs_trace && (dR | dG | dB)) {
			vs_trace = false;
			fprintf(stderr, "T4P_DEBUG_FLEP_VS: gc=%d static slot %d vertex %d: light (%d,%d,%d) %s -> colour (%d,%d,%d)\n",
			        GlobalCounter, StaticMeshNumber, i, dR, dG, dB,
			        light_rule ? (light_rule->op == 1 ? "rule: add" : light_rule->op == 2 ? "rule: subtract" : "rule: NONE") : "added",
			        cR, cG, cB);
		}

		// The tint seen from under water, before the split (the exe's 0x47BAAB..0x47BAFA, then 0x482830 -
		// in 32 bits here; log 1080: until build 1080a after it). With a type-4 rule the rule's blends take
		// the place of this tint (0x816C70 jumps past it, 0x47BAFC / 0x47BB0C).
		if (!colour_rule && !(room[current_item->room_number].flags & ROOM_UNDERWATER) && NGFlepUnderwaterTint()) {
			cR = (cR * water_color_R) >> 8;
			cG = (cG * water_color_G) >> 8;
			cB = (cB * water_color_B) >> 8;
		}

		CalculateVertexSpecular(vPos, DistanceFogStart, DistanceFogEnd, &cR, &cG, &cB, &sR, &sG, &sB, &sA, menu_unfogged);

		clipFlag = 0;

		if (vPos.z < f_mznear) {
			clipFlag = -128;
			if (vPos.z >= 20.0F && T4P_GETENV("T4P_DEBUG_FAR_PLANE"))   // cut only by a near plane over tomb4's 20 (log 967)
				T4PFarPlaneTrace(4, vPos.z, T4PNearOnScreen(vPos.x, vPos.y, vPos.z));
		} else {
			zv = f_mpersp / vPos.z;

			if (DistanceClipRange >= 0) {
				if (vPos.z > DistanceClipRange) {
					clipFlag = 16;
					vPos.z = f_zfar;
				}
			}

			vPos.x = vPos.x * zv + f_centerx;
			vPos.y = vPos.y * zv + f_centery;

			if (NGFlepObjectWibble()) {
				// As the meshes above: the exe's 0x470250, y by the table at the old x (log 1072).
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

		MyVertexBuffer[i].color = RGBA(cR, cG, cB, cA);
		MyVertexBuffer[i].specular = RGBA(sR, sG, sB, sA);
	}

}

// The distances an object's vertices are fogged and cut at, as ProcessObjectMeshVertices and
// ProcessStaticMeshVertices choose them: the retail train's fixed ones, else the level's fog and the far
// clip (FarWorld, 0x4B249C), raised to the player's minimum clip range, none where the manifest takes the
// limit away.
static void ObjectFogDistances(float* fog_start, float* fog_end, float* clip_range) {
	if (T4PTrainFog()) {
		*fog_start = float(DEFAULT_FOG_START_BLOCKS) * float(BLOCK_SIZE);
		*fog_end = float(DEFAULT_FOG_END_BLOCKS) * float(BLOCK_SIZE);
		*clip_range = float(DEFAULT_CLIP_RANGE_BLOCKS) * float(BLOCK_SIZE);
	} else {
		const float minimum_clip_range = tomb4.minimum_clip_range * float(BLOCK_SIZE);

		*fog_start = LevelFogStart;
		*fog_end = LevelFogEnd;

		if (get_game_mod_level_environment_info(gfCurrentLevel)->disable_distance_limit)
			*clip_range = -1.0F;
		else
			*clip_range = ClipRange < minimum_clip_range ? minimum_clip_range : ClipRange;
	}
}

// The meshes phd_PutPolygons_train draws: flares, grenades and crossbow bolts in flight, scarabs, locusts,
// TRNG's fish, the train level's scenery. The level editor's exe (0x47E340) has Direct3D light them with
// every light off and the ambient white (0x47E37B..0x47E394): each vertex is white, its specular black, and
// Direct3D's linear vertex fog between the level's fog start and end goes into the specular's alpha - with
// Volumetric FX the polygon inserts fade the colour to black by it (OmniFog), as for any object; without,
// the shader fogs by depth. Its projection (0x47E240) cuts at the far clip, FarWorld, and flags such a vertex
// 0x100 (the objects' 0x470250: 16). The decompilation's fog - none, the colour darkened from 17 blocks to
// black at 34, a cut at 20 blocks - is the RETAIL game's, kept for it (tr_level_editor false) and with its
// train look (T4PTrainFog, log 1079). Log 1081: until build 1081a every game had it, so a flare, a bolt or a
// scarab out in the fog stayed bright with Volumetric FX, and darkened past 17 blocks without.
void ProcessTrainMeshVertices(MESH_DATA* mesh) {
	FVECTOR vPos;
	FVECTOR vtx;
	float* v;
	int16_t* clip;
	static float DistanceFogStart;
	static float DistanceFogEnd;
	static float DistanceClipRange;
	float zv, val, zbak, num, fR, fG, fB;
	int32_t sA, sR, sG, sB, cR, cG, cB, dR, dG, dB;
	int16_t clipFlag;

	clip = clipflags;
	const bool retail = T4PTrainFog() || !get_game_mod_global_info()->tr_level_editor;
	const bool volumetric = IsVolumetric();

	if (retail) {
		DistanceFogStart = 17.0F * float(BLOCK_SIZE);	//does not listen to custom distance fog
		DistanceFogEnd = 25.0F * float(BLOCK_SIZE);
		DistanceClipRange = 20.0F * float(BLOCK_SIZE);
	} else
		ObjectFogDistances(&DistanceFogStart, &DistanceFogEnd, &DistanceClipRange);

	num = 255.0F / DistanceFogStart;
	v = (float*)mesh->Buffer;

	for (int32_t i = 0; i < mesh->nVerts; i++) {
		vtx.x = *v++;
		vtx.y = *v++;
		vtx.z = *v++;
		v += 5;

		vPos.x = vtx.x * D3DMView._11 + vtx.y * D3DMView._21 + vtx.z * D3DMView._31 + D3DMView._41;
		vPos.y = vtx.x * D3DMView._12 + vtx.y * D3DMView._22 + vtx.z * D3DMView._32 + D3DMView._42;
		vPos.z = vtx.x * D3DMView._13 + vtx.y * D3DMView._23 + vtx.z * D3DMView._33 + D3DMView._43;
		MyVertexBuffer[i].tu = vPos.x;
		MyVertexBuffer[i].tv = vPos.y;
		zbak = vPos.z;

		cR = ambientR;
		cG = ambientG;
		cB = ambientB;
		sA = 0xFF;
		sR = 0;
		sG = 0;
		sB = 0;

		if (!retail) {
			// The same fog alpha CalculateVertexSpecular gives an object (a start at or past the end:
			// everything behind it fogged).
			if (volumetric && zbak > DistanceFogStart) {
				float fog = DistanceFogEnd > DistanceFogStart ? (DistanceFogEnd - zbak) / (DistanceFogEnd - DistanceFogStart) : 0.0F;

				if (fog < 0.0F)
					fog = 0.0F;
				else if (fog > 1.0F)
					fog = 1.0F;

				sA = int32_t(fog * 255.0F);
			}
		} else if (zbak > DistanceFogStart) {
			if (T4PTrainFog()) {
				val = (zbak - DistanceFogStart) / float(HALF_BLOCK_SIZE);
				int32_t fade = int32_t(val * (255.0F / 8.0F));

				sA -= fade;

				if (sA < 0)
					sA = 0;

				dR = gfLevelFlags & GF_TRAIN ? 0xD2 : 0xE2;
				dG = gfLevelFlags & GF_TRAIN ? 0xB1 : 0x97;
				dB = gfLevelFlags & GF_TRAIN ? 0x63 : 0x76;
				val = (DistanceFogEnd - zbak) / (DistanceFogEnd - DistanceFogStart);

				fR = (float)dR / 255.0F;
				fG = (float)dG / 255.0F;
				fB = (float)dB / 255.0F;
				fR *= 1.0F - val;
				fG *= 1.0F - val;
				fB *= 1.0F - val;
				fR *= 255;
				fG *= 255;
				fB *= 255;
				sR = (int32_t)fR - fade;
				sG = (int32_t)fG - fade;
				sB = (int32_t)fB - fade;

				if (sR > dR) sR = dR;
				if (sG > dG) sG = dG;
				if (sB > dB) sB = dB;
			} else {
				val = (zbak - DistanceFogStart) * num;
				cR -= (int32_t)val;
				cG -= (int32_t)val;
				cB -= (int32_t)val;
			}
		}

		clipFlag = 0;

		if (vPos.z < f_mznear) {
			clipFlag = -128;
			if (vPos.z >= 20.0F && T4P_GETENV("T4P_DEBUG_FAR_PLANE"))   // cut only by a near plane over tomb4's 20 (log 967)
				T4PFarPlaneTrace(4, vPos.z, T4PNearOnScreen(vPos.x, vPos.y, vPos.z));
		} else {
			zv = f_mpersp / vPos.z;

			if (retail) {
				if (vPos.z > DistanceClipRange) {
					clipFlag = 16;
					vPos.z = f_zfar;
				}
			} else if (DistanceClipRange >= 0 && vPos.z > DistanceClipRange) {
				clipFlag = 0x100;   // 0x47E29F
				vPos.z = f_zfar;
			}

			vPos.x = vPos.x * zv + f_centerx;
			vPos.y = vPos.y * zv + f_centery;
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
}

// An item in the inventory or the corner picture (phd_PutPolygonsPickup). The exe (0x47C950) turns every
// light off and sets Direct3D's ambient to the item's brightness, so a mesh with normals is that colour,
// flat; then the objects' own passes: the projection 0x470250 (a cut at the far clip, flag 16) and the colour
// pass - for painted light 0x47B9F0: the painted colour times the static shade (StaticMeshShade: whichever
// static was lit last, as for any object with painted light) plus the ambient, each channel capped - and the
// split into colour and overbright. No tint from under water (bWaterEffect 0, 0x47C95C). Direct3D's linear
// fog is in the specular's alpha, as an object's; TRNG takes it out of the inventory (BGFXMenuUnfogged, log
// 1039). The colour's alpha is GlobalAlpha's for every vertex (the split clears the byte, 0x4828F7, and ORs
// GlobalAlpha in, 0x482906). Log 1081: ours had no painted light (19 levels of 7 games show such an item),
// no fog alpha and no far cut.
void ProcessPickupMeshVertices(MESH_DATA* mesh) {
	FVECTOR vPos;
	FVECTOR vtx;
	SUNLIGHT_STRUCT* sun;
	FVECTOR n;
	float* v;
	int16_t* clip;
	float zv;
	float fR, fG, fB, val;
	float DistanceFogStart, DistanceFogEnd, DistanceClipRange;
	int32_t lp, cR, cG, cB, sR, sG, sB, sA, pR, pG, pB;
	int16_t clipFlag;

	clip = clipflags;
	v = (float*)mesh->Buffer;
	const bool menu_unfogged = BGFXMenuUnfogged();
	ObjectFogDistances(&DistanceFogStart, &DistanceFogEnd, &DistanceClipRange);
	pR = (StaticMeshShade & 0x1F) << 3;
	pG = ((StaticMeshShade >> 5) & 0x1F) << 3;
	pB = ((StaticMeshShade >> 10) & 0x1F) << 3;

	for (int32_t i = 0; i < mesh->nVerts; i++) {
		vtx.x = *v++;
		vtx.y = *v++;
		vtx.z = *v++;
		if (mesh->Normals) {
			n.x = mesh->Normals[i].x;
			n.y = mesh->Normals[i].y;
			n.z = mesh->Normals[i].z;
		} else {
			n.x = 0;
			n.y = 0;
			n.z = 0;
		}
		v += 5;

		vPos.x = vtx.x * D3DMView._11 + vtx.y * D3DMView._21 + vtx.z * D3DMView._31 + D3DMView._41;
		vPos.y = vtx.x * D3DMView._12 + vtx.y * D3DMView._22 + vtx.z * D3DMView._32 + D3DMView._42;
		vPos.z = vtx.x * D3DMView._13 + vtx.y * D3DMView._23 + vtx.z * D3DMView._33 + D3DMView._43;
		MyVertexBuffer[i].tu = vPos.x;
		MyVertexBuffer[i].tv = vPos.y;

		sR = 0;
		sG = 0;
		sB = 0;
		cR = ambientR;
		cG = ambientG;
		cB = ambientB;

		if (tomb4.pickup_lighting == PICKUP_LIGHTING_ON) {
			if (nSunLights) {
				fR = (float)ambientR;
				fG = (float)ambientG;
				fB = (float)ambientB;

				for (lp = 0; lp < nSunLights; lp++) {
					sun = &SunLights[lp];
					val = sun->vec.x * n.x + sun->vec.y * n.y + sun->vec.z * n.z;

					if (val > 0) {
						if (!InventoryActive)
							val *= 0.75F;
						else
							val += val;

						fR += val * sun->r;
						fG += val * sun->g;
						fB += val * sun->b;
					}
				}
				cR = (int32_t)fR;
				cG = (int32_t)fG;
				cB = (int32_t)fB;
			}
		}

		if (mesh->prelight) {	// 0x47BA42..0x47BAA6
			cR += (CLRR(mesh->prelight[i]) * pR) >> 8;
			cG += (CLRG(mesh->prelight[i]) * pG) >> 8;
			cB += (CLRB(mesh->prelight[i]) * pB) >> 8;
			if (cR > 255) cR = 255;
			if (cG > 255) cG = 255;
			if (cB > 255) cB = 255;
		}

		sA = 0xFF;
		CalculateVertexSpecular(vPos, DistanceFogStart, DistanceFogEnd, &cR, &cG, &cB, &sR, &sG, &sB, &sA, menu_unfogged);
		clipFlag = 0;

		if (vPos.z < f_mznear)
			clipFlag = -128;
		else {
			zv = f_mpersp / vPos.z;

			if (DistanceClipRange >= 0 && vPos.z > DistanceClipRange) {	// 0x470299
				clipFlag = 16;
				vPos.z = f_zfar;
			}

			vPos.x = vPos.x * zv + f_centerx;
			vPos.y = vPos.y * zv + f_centery;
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

		MyVertexBuffer[i].color = RGBA(cR, cG, cB, CLRA(GlobalAlpha));
		MyVertexBuffer[i].specular = RGBA(sR, sG, sB, sA);
	}
}

static void RGB_M(uint32_t& c, int32_t m) {	//Original was a macro.
	int32_t r, g, b, a;

	a = CLRA(c);
	r = (CLRR(c) * m) >> 8;
	g = (CLRG(c) * m) >> 8;
	b = (CLRB(c) * m) >> 8;
	c = RGBA(r, g, b, a);
}

// The size DrawAnimatingItem draws at (log 1251). A shiny face's reflection is a place on the reflection's sprite taken from
// the normal, which the mesh's matrix turns - and stretches when it is scaled: at three times its size a thing would show the
// texture page beside the sprite. The stretch is taken out again.
float T4PReflectionScale = 1.0F;

void phd_PutPolygons(int16_t* objptr, int32_t clip) {
	T4PFoggedFaces fogged;
	MESH_DATA* mesh;
	SPRITESTRUCT* envmap_sprite;
	TEXTURESTRUCT* pTex;
	GFXVECTOR normals[4];
	TEXTURESTRUCT envmap_texture;
	int16_t* quad;
	int16_t* tri;
	int32_t clrbak[4];
	int32_t spcbak[4];
	int32_t num;
	uint16_t drawbak;
	bool envmap;
	const float reach = 0.125F / T4PReflectionScale;

	SetD3DViewMatrix();
	mesh = (MESH_DATA*)objptr;

	if (!objptr)
		return;

	int32_t lara_double_object_id = T4PlusGetLaraDoubleSlotID();
	// Only where the level HAS the object: an absent one's mesh index is 0, which made
	// Lara's own hips and first thigh reflect the sky (the exe's error for the hips,
	// upstream's for the thigh; log 1041).
	if (lara_double_object_id >= 0 && lara_double_object_id < NUMBER_OBJECTS && objects[lara_double_object_id].loaded &&
	        (objptr == meshes[objects[lara_double_object_id].mesh_index] || objptr == meshes[objects[lara_double_object_id].mesh_index + 2]))
		envmap_sprite = &spriteinfo[objects[T4PlusGetSkyGraphicsSlotID()].mesh_index];
	else
		envmap_sprite = &spriteinfo[objects[T4PlusGetDefaultSpritesSlotID()].mesh_index+ get_game_mod_level_gfx_info(gfCurrentLevel)->pickup_envmap_sprite_index];

	ResetLighting();

	// A gun flash's or the motorbike beam's colour (0x47BB8C): every light off and Direct3D's ambient light
	// state that colour - which lights a mesh with painted light too (the exe adds it to the painted colour,
	// 0x47B9F0; log 1080: until build 1080a ours left it out, so Lara's own muzzle flash (DrawGunflashes) lacked
	// its yellow in the 60 levels whose GUN_FLASH mesh has painted light).
	int32_t painted_ambient = 0;

	if (GlobalAmbient) {
		ambientR = CLRR(GlobalAmbient);
		ambientG = CLRG(GlobalAmbient);
		ambientB = CLRB(GlobalAmbient);
		painted_ambient = RGBONLY(ambientR, ambientG, ambientB);
		GlobalAmbient = 0;
	} else if (mesh->prelight)
		InitItemDynamicLighting(current_item);
	else
		InitObjectLighting(current_item);

	// The FULL window, as the original engine: tomb4.exe's object-polygon
	// paths (phd_PutPolygons and its siblings, 0x47BC28/0x47C9EB/0x47D6EE/
	// 0x47E3E3) clip against the float bounds at 0x753C20.. - f_left/f_top/
	// f_right/f_bottom, written ONCE by phd_InitWindow from the whole screen.
	// The room's portal window (phd_left/top/right/bottom) is read only by
	// S_GetObjectBounds (the whole-object accept/reject), DrawLara (which
	// saves and restores it) and the room-geometry path - never by a vertex
	// clipper. So a static or item that passes the bounds test draws WHOLE,
	// even the part that reaches outside its room's portal rectangle.
	//
	// From 2026-08-05 to 2026-09-12 (log 589) this fed the room window here,
	// on the reasoning that PrintObjects sets phd_left et al. "for exactly that
	// purpose" - an inference, never checked against the original. Coyote
	// Creek 2 on Windows showed the truth: a bed canopy and a door lintel
	// that straddle a 512-tall room boundary are drawn whole by the original
	// and were cut here. Movement At The Monastery's "foliage hanging in the
	// sky" (the report that motivated the deviation) is therefore what the
	// original shows too, unless it has another cause - see
	// docs/unimplemented-and-open.md.
	clip_left = f_left;
	clip_top = f_top;
	clip_right = f_right;
	clip_bottom = f_bottom;

	// A/B: feed the ROOM window instead (the 2026-08-05 behaviour), to show
	// what the deviation cut.
	static const bool dbg_room_clip = T4P_GETENV("T4P_DEBUG_OBJECT_ROOM_CLIP") != NULL;
	if (dbg_room_clip) {
		clip_left = (float)phd_left;
		clip_top = (float)phd_top;
		clip_right = (float)phd_right;
		clip_bottom = (float)phd_bottom;
	}

	if (mesh->nVerts) {
		// FLEP's vertex shader (0x816CE0 at this routine's entry): types 3 and
		// 4 only for a draw the exe makes, not for one a plugin's DLL makes.
		// Cleared again below, so the sky (which shares the lit-vertex routine
		// here, not in the exe) and every other path take no such rule.
		ng_flep_vs.from_exe = !ng_flep_vs.plugin_draw;

		if (mesh->prelight)
			ProcessStaticMeshVertices(mesh, painted_ambient);
		else
			ProcessObjectMeshVertices(mesh);

		ng_flep_vs.from_exe = false;
	}

	// TEMP DEBUG (dangling-crate cut repro): catch WHOEVER pushes vertices into
	// a screen region through this function, regardless of caller. Value is
	// "x0,x1,y0,y1" (or "1" for a default box). This is the hook that finally
	// identified the crane: statics and room meshes had been ruled out one by
	// one, and the region scan named an ANIMATING6 ITEM drawn with its room's
	// portal window (calc_animating_item_clip_window's ANIMATING/DOOR branch).
	static const char* dbg_putpoly_region = T4P_GETENV("T4P_DEBUG_PUTPOLY_REGION");
	if (dbg_putpoly_region && GlobalCounter >= 10 && GlobalCounter < 12 && mesh->nVerts) {
		static float bx0 = 940.0F, bx1 = 1200.0F, by0 = 100.0F, by1 = 560.0F;
		static bool box_parsed = false;
		if (!box_parsed) {
			box_parsed = true;
			float v0, v1, v2, v3;
			if (sscanf(dbg_putpoly_region, "%f,%f,%f,%f", &v0, &v1, &v2, &v3) == 4) {
				bx0 = v0; bx1 = v1; by0 = v2; by1 = v3;
			}
		}
		int32_t hits = 0;
		float hx0 = 1e9F, hx1 = -1e9F, hy0 = 1e9F, hy1 = -1e9F;
		for (int32_t i = 0; i < mesh->nVerts; i++) {
			float sx = MyVertexBuffer[i].sx, sy = MyVertexBuffer[i].sy;
			if (clipflags[i] == -128)
				continue;
			if (sx >= bx0 && sx <= bx1 && sy >= by0 && sy <= by1) {
				hits++;
				if (sx < hx0) hx0 = sx;
				if (sx > hx1) hx1 = sx;
				if (sy < hy0) hy0 = sy;
				if (sy > hy1) hy1 = sy;
			}
		}
		if (hits) {
			fprintf(stderr, "PUTPOLYHIT: gc=%d nPolyType=%d obj=%d nVerts=%d hits=%d ext=[%.0f,%.0f]x[%.0f,%.0f] win=(l=%d,r=%d,t=%d,b=%d)\n",
			        GlobalCounter, nPolyType,
			        current_item ? (int32_t)current_item->object_number : -1,
			        mesh->nVerts, hits, (double)hx0, (double)hx1, (double)hy0, (double)hy1,
			        phd_left, phd_right, phd_top, phd_bottom);
			fflush(stderr);
		}
	}

	// TEMP DEBUG (bench repro): dump runtime state of the suspect mesh draw once.
	if (T4P_GETENV("T4P_DEBUG_BENCH") && mesh->nVerts == 1434 && mesh->ngt4 == 1020) {
		static bool dbg_dumped = false;
		if (!dbg_dumped) {
			dbg_dumped = true;
			GFXVERTEX* dbg_v = mesh->Buffer;
			for (int32_t k = 0; k < 6; k++) {
				fprintf(stderr, "BENCH vert %d: in=(%.0f,%.0f,%.0f) out=(%.1f,%.1f,%.1f)\n",
				        k, (double)dbg_v[k].x, (double)dbg_v[k].y, (double)dbg_v[k].z,
				        (double)MyVertexBuffer[k].sx, (double)MyVertexBuffer[k].sy, (double)MyVertexBuffer[k].sz);
			}
			int16_t* dbg_q = mesh->gt4;
			for (int32_t k = 0; k < 6; k++, dbg_q += 6) {
				TEXTURESTRUCT* dbg_t = &textinfo[dbg_q[4] & 0x7FFF];
				fprintf(stderr, "BENCH quad %d: idx=(%d,%d,%d,%d) texinfo=%d tpage=%d uv1=(%.3f,%.3f) uv2=(%.3f,%.3f) drawtype=%d\n",
				        k, dbg_q[0], dbg_q[1], dbg_q[2], dbg_q[3], dbg_q[4] & 0x7FFF,
				        dbg_t->tpage, (double)dbg_t->u1, (double)dbg_t->v1, (double)dbg_t->u2, (double)dbg_t->v2, dbg_t->drawtype);
			}
			fflush(stderr);
		}
	}

	if (g_t4p_debug_watch_item >= 0) {
		fprintf(stderr, "PUTPOLY: item=%d nVerts=%d ngt4=%u ngt3=%u vertbuf=%p\n",
		        g_t4p_debug_watch_item, mesh->nVerts, (unsigned)mesh->ngt4, (unsigned)mesh->ngt3, (void*)MyVertexBuffer);
		int32_t dbg_n = mesh->ngt4 < 4 ? mesh->ngt4 : 4;
		int16_t* dbg_q = mesh->gt4;
		for (int32_t k = 0; k < dbg_n; k++, dbg_q += 6) {
			int32_t tex_idx = dbg_q[4] & 0x7FFF;
			TEXTURESTRUCT* dbg_t = &textinfo[tex_idx];
			GFXVERTEX* v0 = &mesh->Buffer[dbg_q[0]];
			fprintf(stderr, "  quad[%d]: vtx_idx=(%d,%d,%d,%d) tex_idx=%d tpage=%d drawtype=%d flag=%d v0_in=(%.0f,%.0f,%.0f) v0_out=(sx=%.1f,sy=%.1f,sz=%.1f,rhw=%.4f)\n",
			        k, dbg_q[0], dbg_q[1], dbg_q[2], dbg_q[3], tex_idx, dbg_t->tpage, dbg_t->drawtype, dbg_t->flag,
			        (double)v0->x, (double)v0->y, (double)v0->z,
			        (double)MyVertexBuffer[dbg_q[0]].sx, (double)MyVertexBuffer[dbg_q[0]].sy, (double)MyVertexBuffer[dbg_q[0]].sz, (double)MyVertexBuffer[dbg_q[0]].rhw);
		}
		fflush(stderr);
	}

	// tomb4 draws a face whose texture attribute is 1 or 2 through the sort list
	// and DROPS a higher one (0x47BF7B quads, 0x47C5EB triangles: `cmp eax,2 /
	// jg skip`). FLEP's blending-modes patch raises that 2 to 13 here and in the
	// room loop, nowhere else - not in the _train / pickup variants below
	// (log 735, trng_flep_patches.h).
	const int32_t max_sorted_type = NGFlepExePatches()->blend_mesh_max_type;

	quad = mesh->gt4;

	for (int32_t i = 0; i < mesh->ngt4; i++, quad += 6) {
		pTex = &textinfo[quad[4] & 0x7FFF];
		envmap = 0;
		drawbak = pTex->drawtype;

		if (quad[5] & 1)
			pTex->drawtype = 2;

		// A shiny face of a mesh without normals has no reflection to show: TRNG's patches
		// 0x114 / 0x115 (0x47BCFE / 0x47C3FE) send it down the plain path, and the exe drew
		// it from normals it never read. In every game (log 1060).
		if ((quad[5] & 2) && mesh->Normals) {
			envmap = 1;
			num = (quad[5] >> 2) & 0x1F;
			num <<= 3;
			if (mesh->Normals) {
				normals[0] = mesh->Normals[quad[0]];
				normals[1] = mesh->Normals[quad[1]];
				normals[2] = mesh->Normals[quad[2]];
				normals[3] = mesh->Normals[quad[3]];
				D3DTransform(&normals[0], &D3DMView);
				D3DTransform(&normals[1], &D3DMView);
				D3DTransform(&normals[2], &D3DMView);
				D3DTransform(&normals[3], &D3DMView);

				for (int32_t i = 0; i < 4; i++) {
					normals[i].x *= reach;
					normals[i].y *= reach;
					normals[i].z *= reach;
				}
			}

			envmap_texture.drawtype = 2;
			envmap_texture.flag = pTex->flag;
			envmap_texture.tpage = envmap_sprite->tpage;
			envmap_texture.u1 = normals[0].x + envmap_sprite->x1 + 0.125F;
			envmap_texture.v1 = normals[0].y + envmap_sprite->y1 + 0.125F;
			envmap_texture.u2 = normals[1].x + envmap_sprite->x1 + 0.125F;
			envmap_texture.v2 = normals[1].y + envmap_sprite->y1 + 0.125F;
			envmap_texture.u3 = normals[2].x + envmap_sprite->x1 + 0.125F;
			envmap_texture.v3 = normals[2].y + envmap_sprite->y1 + 0.125F;
			envmap_texture.u4 = normals[3].x + envmap_sprite->x1 + 0.125F;
			envmap_texture.v4 = normals[3].y + envmap_sprite->y1 + 0.125F;
		}

		if (GlobalAlpha == 0xFF000000) {
			if (!pTex->drawtype)
				AddQuadZBuffer(MyVertexBuffer, quad[0], quad[1], quad[2], quad[3], pTex, 0);
			else if (pTex->drawtype <= max_sorted_type) {
				if (NGFlepDrawtypeIsAdditiveClass(pTex->drawtype)) {
					for (int32_t j = 0; j < 4; j++) {
						int32_t clr_a = (MyVertexBuffer[quad[j]].color & 0xFF000000) >> 24;
						int32_t spc_a = (MyVertexBuffer[quad[j]].specular & 0xFF000000) >> 24;

						spc_a += (0xFF - clr_a);
						if (spc_a > 0xFF)
							spc_a = 0xFF;

						MyVertexBuffer[quad[j]].specular = (MyVertexBuffer[quad[j]].specular & ~0xFF000000) | ((spc_a << 24) & 0xFF000000);
					}
				}
				AddQuadSorted(MyVertexBuffer, quad[0], quad[1], quad[2], quad[3], pTex, 0);
			}

			// The quad env-map pass, as the triangle loop below. tomb4.exe has it
			// (the second AddQuadClippedSorted at 0x47C2BD, gated on the same
			// envmap byte as the triangle pass at 0x47C864); the decomp had
			// computed envmap_texture and never drawn it. Plain of Jars' zip-line
			// cable is quads with a fully transparent texture and effects 0x66 -
			// it is visible ONLY through this pass (log 669).
			// As the exe (0x47BFD3..0x47C2A0, log 1080): all four corners saved FIRST, then each one's colour and
			// overbright scaled by the shine, their alphas kept - so the shine fades with its face's fog. Until
			// build 1080a each corner was saved after the one before it was scaled (a corner named twice in one
			// face was put back dimmed) and the fog byte set to 255 (upstream's "fade the environment map out
			// into the coloured fog": a shine that never fogged).
			if (envmap) {
				for (int32_t j = 0; j < 4; j++) {
					clrbak[j] = MyVertexBuffer[quad[j]].color;
					spcbak[j] = MyVertexBuffer[quad[j]].specular;
				}

				for (int32_t j = 0; j < 4; j++) {
					RGB_M(MyVertexBuffer[quad[j]].color, num);
					RGB_M(MyVertexBuffer[quad[j]].specular, num);
				}
				AddQuadSorted(MyVertexBuffer, quad[0], quad[1], quad[2], quad[3], &envmap_texture, 0);
				for (int32_t j = 0; j < 4; j++) {
					MyVertexBuffer[quad[j]].color = clrbak[j];
					MyVertexBuffer[quad[j]].specular = spcbak[j];
				}
			}
		} else {
			pTex->drawtype = 7;
			AddQuadSorted(MyVertexBuffer, quad[0], quad[1], quad[2], quad[3], pTex, 0);
		}

		pTex->drawtype = drawbak;
	}

	tri = mesh->gt3;

	for (int32_t i = 0; i < mesh->ngt3; i++, tri += 5) {
		pTex = &textinfo[tri[3] & 0x7FFF];
		envmap = 0;
		drawbak = pTex->drawtype;

		if (tri[4] & 1)
			pTex->drawtype = 2;

		if ((tri[4] & 2) && mesh->Normals) {   // as the quads above (log 1060)
			envmap = 1;
			num = (tri[4] >> 2) & 0x1F;
			num <<= 3;
			if (mesh->Normals) {
				normals[0] = mesh->Normals[tri[0]];
				normals[1] = mesh->Normals[tri[1]];
				normals[2] = mesh->Normals[tri[2]];
				D3DTransform(&normals[0], &D3DMView);
				D3DTransform(&normals[1], &D3DMView);
				D3DTransform(&normals[2], &D3DMView);

				for (int32_t i = 0; i < 3; i++) {
					normals[i].x *= reach;
					normals[i].y *= reach;
					normals[i].z *= reach;
				}
			}

			envmap_texture.drawtype = 2;
			envmap_texture.flag = pTex->flag;
			envmap_texture.tpage = envmap_sprite->tpage;
			envmap_texture.u1 = normals[0].x + envmap_sprite->x1 + 0.125F;
			envmap_texture.v1 = normals[0].y + envmap_sprite->y1 + 0.125F;
			envmap_texture.u2 = normals[1].x + envmap_sprite->x1 + 0.125F;
			envmap_texture.v2 = normals[1].y + envmap_sprite->y1 + 0.125F;
			envmap_texture.u3 = normals[2].x + envmap_sprite->x1 + 0.125F;
			envmap_texture.v3 = normals[2].y + envmap_sprite->y1 + 0.125F;
		}

		if (GlobalAlpha == 0xFF000000) {
			if (!pTex->drawtype)
				AddTriZBuffer(MyVertexBuffer, tri[0], tri[1], tri[2], pTex, 0);
			else if (pTex->drawtype <= max_sorted_type) {
				if (NGFlepDrawtypeIsAdditiveClass(pTex->drawtype)) {
					for (int32_t j = 0; j < 3; j++) {
						int32_t clr_a = (MyVertexBuffer[tri[j]].color & 0xFF000000) >> 24;
						int32_t spc_a = (MyVertexBuffer[tri[j]].specular & 0xFF000000) >> 24;

						spc_a += (0xFF - clr_a);
						if (spc_a > 0xFF)
							spc_a = 0xFF;

						MyVertexBuffer[tri[j]].specular = (MyVertexBuffer[tri[j]].specular & ~0xFF000000) | ((spc_a << 24) & 0xFF000000);
					}
				}

				AddTriSorted(MyVertexBuffer, tri[0], tri[1], tri[2], pTex, 0);
			}

			if (envmap) {
				// As the quads above (the exe's 0x47C639..0x47C8E4; log 1080).
				for (int32_t i = 0; i < 3; i++) {
					clrbak[i] = MyVertexBuffer[tri[i]].color;
					spcbak[i] = MyVertexBuffer[tri[i]].specular;
				}

				for (int32_t i = 0; i < 3; i++) {
					RGB_M(MyVertexBuffer[tri[i]].color, num);
					RGB_M(MyVertexBuffer[tri[i]].specular, num);
				}
				AddTriSorted(MyVertexBuffer, tri[0], tri[1], tri[2], &envmap_texture, 0);
				for (int32_t i = 0; i < 3; i++) {
					MyVertexBuffer[tri[i]].color = clrbak[i];
					MyVertexBuffer[tri[i]].specular = spcbak[i];
				}
			}
		} else {
			pTex->drawtype = 7;
			AddTriSorted(MyVertexBuffer, tri[0], tri[1], tri[2], pTex, 0);
		}

		pTex->drawtype = drawbak;
	}
}

void phd_PutPolygons_train(int16_t* objptr, int32_t x) {
	T4PFoggedFaces fogged;
	MESH_DATA* mesh;
	GFXTLVERTEX* v;
	TEXTURESTRUCT* pTex;
	int16_t* quad;
	int16_t* tri;
	uint16_t drawbak;

	if (!objptr)
		return;

	phd_PushMatrix();
	phd_TranslateRel(x, 0, 0);
	SetD3DViewMatrix();
	mesh = (MESH_DATA*)objptr;
	phd_PopMatrix();

	v = MyVertexBuffer;
	clip_left = f_left;
	clip_top = f_top;
	clip_right = f_right;
	clip_bottom = f_bottom;
	ResetLighting();
	ambientR = 0xFF;
	ambientG = 0xFF;
	ambientB = 0xFF;
	ProcessTrainMeshVertices(mesh);
	quad = mesh->gt4;

	for (int32_t i = 0; i < mesh->ngt4; i++, quad += 6) {
		pTex = &textinfo[quad[4] & 0x7FFF];
		drawbak = pTex->drawtype;

		if (quad[5] & 1)
			pTex->drawtype = 2;

		if (!pTex->drawtype)
			AddQuadZBuffer(v, quad[0], quad[1], quad[2], quad[3], pTex, 0);
		else if (pTex->drawtype <= 2)
			AddQuadSorted(v, quad[0], quad[1], quad[2], quad[3], pTex, 0);

		pTex->drawtype = drawbak;
	}

	tri = mesh->gt3;

	for (int32_t i = 0; i < mesh->ngt3; i++, tri += 5) {
		pTex = &textinfo[tri[3] & 0x7FFF];

		drawbak = pTex->drawtype;

		if (tri[4] & 1)
			pTex->drawtype = 2;

		if (!pTex->drawtype)
			AddTriZBuffer(v, tri[0], tri[1], tri[2], pTex, 0);
		else if (pTex->drawtype <= 2)
			AddTriSorted(v, tri[0], tri[1], tri[2], pTex, 0);

		// 0x47E56C. Log 1081: ours left a triangle's additive blend in its texture record, so every
		// face drawn with that texture afterwards - in any mesh or room - was additive too.
		pTex->drawtype = drawbak;
	}
}

void _InsertRoom(ROOM_INFO* r) {
	SetD3DViewMatrix();
	InsertRoom(r);
}

// The loading bar of the frame being built: S_OutputPolyList draws it in a flush of its
// own after the scene. The exe's S_LoadBar sorts and draws its own list once (0x47B6AA,
// 0x47B6BC), while the title's scene goes out twice (0x47DACE..0x47DAFB), so a bar left in
// the scene's list came out too bright on the title and over the start picture - its
// fill is blended, the script's 0x69 red as 0xA6 (log 1034).
static int32_t load_bar_pos = -1;
static int32_t load_bar_level = -1;

static void QueueLoadBar(int32_t pos, int32_t level) {
	load_bar_pos = pos < 0 ? 0 : pos;
	load_bar_level = level;
}

static void DrawLoadBarLayer(int32_t pos, int32_t level) {
	InitialiseSortList();
	S_DrawLoadBar(pos, level);
	SortPolyList(SortCount, SortList);
	AddBGFXSortList(false);
}

// TREP's per-level loading picture (AoD Redux; exe 0x47E5AB -> 0xC45B80, log
// 793): the whole of RenderLoadPic is replaced by "load the BMP named at
// record +904 of the NEW level onto the screen" - no load camera, no load-room
// test. The level number is the new level's, or the savegame's when a save is
// being loaded. The game ships the pictures in screens/<resolution>/ and asks
// the player to copy one set into screens/; when that was not done the set
// nearest the window's shape is taken.
static bool TrepShowLoadingPicture(int32_t next_level) {
	int32_t level = gfStatus == 2 ? savegame.CurrentLevel : gfLevelComplete;
	const char* name = EsseLoadingPictureForLevel(level);
	if (!name)
		return false;

	std::string rel = name;
	for (char& c : rel)
		if (c == '\\')
			c = '/';
	size_t slash = rel.find_last_of('/');
	std::string dir = slash == std::string::npos ? "" : rel.substr(0, slash + 1);
	std::string file = slash == std::string::npos ? rel : rel.substr(slash + 1);
	float aspect = (float)(phd_winxmax - phd_winxmin + 1) / (float)(phd_winymax - phd_winymin + 1);
	const char* sets_wide[] = { "", "1920x1080/", "1366x768/", "640x480/" };
	const char* sets_narrow[] = { "", "640x480/", "1920x1080/", "1366x768/" };
	const char** sets = aspect > 1.5F ? sets_wide : sets_narrow;

	int32_t old_nTextures = nTextures;
	int32_t tpage = -1;
	std::string used;
	for (int32_t i = 0; i < 4 && tpage < 0; i++) {
		used = dir + sets[i] + file;
		tpage = NGLoadBmpFileTexturePage(used.c_str());
	}
	if (T4P_GETENV("T4P_DEBUG_LOAD_BMP")) {
		fprintf(stderr, "LOAD_BMP: level %d picture '%s' -> %s\n", level, name, tpage < 0 ? "not found" : used.c_str());
		fflush(stderr);
	}
	if (tpage < 0)
		return false;

	if (App.dx.InScene)
		_EndScene();

	const uint32_t hold_ms = 1000;
	uint32_t start = SDL_GetTicks();
	do {
		phd_LookAt(0, 0, 0, 0, 0, 1024, 0);
		S_InitialisePolyList();

		TEXTURESTRUCT tex = {};
		tex.drawtype = 1;
		tex.tpage = (uint16_t)tpage;
		tex.u1 = 0.0F; tex.v1 = 0.0F;
		tex.u2 = 1.0F; tex.v2 = 0.0F;
		tex.u3 = 1.0F; tex.v3 = 1.0F;
		tex.u4 = 0.0F; tex.v4 = 1.0F;
		float z = 5000.0F;
		float rhw = f_mpersp / z * f_moneopersp;
		GFXTLVERTEX* v = MyVertexBuffer;
		v[0].sx = (float)phd_winxmin;       v[0].sy = (float)phd_winymin;
		v[1].sx = (float)(phd_winxmax + 1); v[1].sy = (float)phd_winymin;
		v[2].sx = (float)(phd_winxmax + 1); v[2].sy = (float)(phd_winymax + 1);
		v[3].sx = (float)phd_winxmin;       v[3].sy = (float)(phd_winymax + 1);
		for (int32_t i = 0; i < 4; i++) {
			v[i].sz = z;
			v[i].rhw = rhw;
			v[i].color = 0xFFFFFFFF;
			v[i].specular = 0xFF000000;
		}
		nPolyType = 6;
		clipflags[0] = clipflags[1] = clipflags[2] = clipflags[3] = 0;
		AddQuadSorted(v, 0, 1, 2, 3, &tex, 0);

		QueueLoadBar((int32_t)((SDL_GetTicks() - start) * 100 / hold_ms), next_level);
		S_OutputPolyList();
		S_DumpScreen();
	} while (SDL_GetTicks() - start < hold_ms && !MainThread.ended);

	NGFreeBootBmpTexturePage(old_nTextures);
	return true;
}

// TREP's FURR DRAW_BMP (log 889): a picture over the whole screen until Select
// or Deselect is pressed anew - the template's loop: S_InitialisePolyList,
// S_UpdateInput, the picture, S_DumpScreen, out on dbinput & (IN_SELECT |
// IN_DESELECT) or the end of the program, then TIME_Init. False when the file
// is missing.
bool TrepShowPictureUntilKey(const char* relative_path) {
	int32_t old_nTextures = nTextures;
	int32_t tpage = NGLoadBmpFileTexturePage(relative_path);
	if (T4P_GETENV("T4P_DEBUG_LOAD_BMP")) {
		fprintf(stderr, "LOAD_BMP: DRAW_BMP '%s' -> %s\n", relative_path, tpage < 0 ? "not found" : "shown");
		fflush(stderr);
	}
	if (tpage < 0)
		return false;

	if (App.dx.InScene)
		_EndScene();

	// T4P_DEBUG_FURR_DRAW_BMP_FRAMES=<n>: leave after n frames, for a run that
	// cannot press a key.
	const char *dbg_frames = T4P_GETENV("T4P_DEBUG_FURR_DRAW_BMP_FRAMES");
	int32_t frames = 0;
	while (!MainThread.ended) {
		phd_LookAt(0, 0, 0, 0, 0, 1024, 0);
		S_InitialisePolyList();
		S_UpdateInput();
		SetDebounce = true;

		TEXTURESTRUCT tex = {};
		tex.drawtype = 1;
		tex.tpage = (uint16_t)tpage;
		tex.u1 = 0.0F; tex.v1 = 0.0F;
		tex.u2 = 1.0F; tex.v2 = 0.0F;
		tex.u3 = 1.0F; tex.v3 = 1.0F;
		tex.u4 = 0.0F; tex.v4 = 1.0F;
		float z = 5000.0F;
		float rhw = f_mpersp / z * f_moneopersp;
		GFXTLVERTEX* v = MyVertexBuffer;
		v[0].sx = (float)phd_winxmin;       v[0].sy = (float)phd_winymin;
		v[1].sx = (float)(phd_winxmax + 1); v[1].sy = (float)phd_winymin;
		v[2].sx = (float)(phd_winxmax + 1); v[2].sy = (float)(phd_winymax + 1);
		v[3].sx = (float)phd_winxmin;       v[3].sy = (float)(phd_winymax + 1);
		for (int32_t i = 0; i < 4; i++) {
			v[i].sz = z;
			v[i].rhw = rhw;
			v[i].color = 0xFFFFFFFF;
			v[i].specular = 0xFF000000;
		}
		nPolyType = 6;
		clipflags[0] = clipflags[1] = clipflags[2] = clipflags[3] = 0;
		AddQuadSorted(v, 0, 1, 2, 3, &tex, 0);

		S_OutputPolyList();
		S_DumpScreen();

		if (dbinput & (IN_SELECT | IN_DESELECT))
			break;
		if (dbg_frames && ++frames >= atoi(dbg_frames))
			break;
	}
	if (T4P_GETENV("T4P_DEBUG_LOAD_BMP")) {
		fprintf(stderr, "LOAD_BMP: DRAW_BMP '%s' left after %d frames\n", relative_path, frames);
		fflush(stderr);
	}

	NGFreeBootBmpTexturePage(old_nTextures);
	TIME_Init();
	return true;
}

// On a modern machine the level is there at once: the loading screen stays up this long, and the
// bar fills in it.
static const uint32_t LOAD_SCREEN_MS = 1000;

static bool LoadingPictureTrace() {
	static const bool on = T4P_GETENV("T4P_DEBUG_LOADING_PICTURE") != nullptr;
	return on;
}

// The last screen of the game, for a loading picture that shows it (log 1217): TRNG copies what the
// window shows (0x100d2160, GetDC + BitBlt). Here the game's frame is drawn once more and read back.
// Nothing is kept of a screen that has faded out - after the title and after Lara's death: black. A
// load from the game's own list keeps the game, where TRNG's window still shows that list.
static std::vector<uint8_t> last_screen;
static int32_t last_screen_w = 0, last_screen_h = 0;

static void KeepLastScreen() {
	last_screen.clear();
	if (ScreenIsFadedOut())
		return;

	BGFXRequestBackbufferGrab();
	for (int32_t i = 0; i < 8 && BGFXBackbufferGrabPending() && !MainThread.ended; i++) {
		S_InitialisePolyList();
		DrawPhaseGame();
	}

	const uint8_t* pixels = BGFXBackbufferGrabPending() ? nullptr : BGFXBackbufferGrabPixels(&last_screen_w, &last_screen_h);
	if (!pixels)
		return;
	last_screen.assign(pixels, pixels + (size_t)last_screen_w * last_screen_h * 4);
	for (size_t i = 3; i < last_screen.size(); i += 4)
		last_screen[i] = 0xFF;
}

// GetAsyncKeyState of VK_SPACE, VK_CONTROL and VK_ESCAPE (0x100d24ea..0x100d2523).
static bool LoadingPictureKeyIsDown(uint32_t elapsed) {
	// T4P_DEBUG_LOADING_PICTURE_KEY="<from ms>-<to ms>": one of them is held then.
	if (const char* dbg = T4P_GETENV("T4P_DEBUG_LOADING_PICTURE_KEY")) {
		uint32_t from = 0, to = 0;
		if (sscanf(dbg, "%u-%u", &from, &to) == 2 && elapsed >= from && elapsed <= to)
			return true;
	}
	keymap = SDLReadKeyboard(keymap);
	return keymap && (keymap[SDL_SCANCODE_SPACE] || keymap[SDL_SCANCODE_LCTRL] || keymap[SDL_SCANCODE_RCTRL] || keymap[SDL_SCANCODE_ESCAPE]);
}

void NGShowLoadingPicture(int32_t level) {
	// TestFirstLoadTitle (0x103daa0c): the title before any level comes up under load.bmp.
	static bool only_title_yet = true;
	only_title_yet = only_title_yet && level == 0;

	std::vector<uint8_t> screen;
	screen.swap(last_screen);

	const NGLoadingPicture picture = only_title_yet ? NGLoadingPicture{} : NGLoadingPictureOf(level);
	// TRNG's hidden screen (flipeffect 54) hides this one too; TRNG waits its time in the dark.
	if (!picture.on || NGScreenHidden())
		return;

	if (App.dx.InScene)
		_EndScene();

	NGPublishLoadingBar(level);
	// A script without a title comes here before any level has been loaded. The pages a level always
	// has: 0 for the untextured faces, the bar's, and the last two, the font and the sky, which every
	// picture goes in before.
	while (nTextures < 3) {
		Textures = (TEXTURE*)AddStruct(Textures, nTextures, sizeof(TEXTURE));
		Textures[nTextures] = TEXTURE{};
		Textures[nTextures].tex = BGFX_INVALID_HANDLE;
		nTextures++;
	}
	NGPixelPage page;
	const int32_t screen_page = picture.last_screen && !screen.empty() ? NGSetPixelPage(&page, screen, last_screen_w, last_screen_h) : -1;
	if (LoadingPictureTrace()) {
		fprintf(stderr, "LOADING_PICTURE: level %d image file %d alpha %u%s, last screen %s, %u ms%s, bar %s\n", level, picture.image_file, picture.alpha,
		        picture.holes ? " with holes" : "", !picture.last_screen ? "not asked for" : screen_page >= 0 ? "kept" : "black", picture.least_ms,
		        picture.skip ? " or a key" : "", picture.hide_bar ? "hidden" : "shown");
		fflush(stderr);
	}

	// Drawn as TRNG draws it: the picture and the bar, none of the game's fades, flashes or bars.
	const auto draw = [&](int32_t bar_pos) {
		phd_LookAt(0, 0, 0, 0, 0, 1024, 0);
		S_InitialisePolyList();
		NGDrawLoadingPicture(picture, screen_page);
		S_FlushBackdropLayer();
		SetupBGFXOutputPolyList();
		SDLFrameRate();
		if (!picture.hide_bar)
			DrawLoadBarLayer(bar_pos, level);
		RenderBGFXDrawLists();
		S_DumpScreen();
	};

	// TRNG asks for the key once the level is loaded, so not before the bar is full. It takes a key
	// that is down; here the picture goes when that key is let go, or the new level would see it as
	// pressed anew: Escape opened the inventory, Space drew the weapons (the port's
	// ruling). Two seconds at most, for a key that never comes up.
	const uint32_t least_ms = picture.least_ms > LOAD_SCREEN_MS ? picture.least_ms : LOAD_SCREEN_MS;
	const uint32_t start = SDL_GetTicks();
	bool key_taken = false;
	uint32_t elapsed = 0;
	while (!MainThread.ended) {
		elapsed = SDL_GetTicks() - start;
		const bool key_down = picture.skip && elapsed >= LOAD_SCREEN_MS && LoadingPictureKeyIsDown(elapsed);
		if (key_down ? elapsed >= least_ms + 2000 : key_taken || elapsed >= least_ms)
			break;
		key_taken = key_down;
		draw((int32_t)(elapsed < LOAD_SCREEN_MS ? elapsed * 100 / LOAD_SCREEN_MS : 100));
	}
	draw(100);   // stays in the window while the level loads
	if (LoadingPictureTrace()) {
		fprintf(stderr, "LOADING_PICTURE: level %d up for %u ms%s\n", level, elapsed, key_taken ? ", ended by a key" : "");
		fflush(stderr);
	}
}

void RenderLoadPic(int32_t next_level) {
	int16_t poisoned;

	// FACTS= (log 1294): nobody sees the loading screens, and a hidden window's frames come slowly - they were
	// 3 of the run's 4 seconds.
	if (T4PFactsRuns())
		return;

	// TEMP DEBUG (macOS bring-up): trace load-camera usage.
	fprintf(stderr, "RenderLoadPic: gfLoadRoom=%d next level %d\n", (int32_t)gfLoadRoom, next_level);
	fflush(stderr);

	// TREP's music fades out as the load screen comes up (exe 0x47E5A6).
	S_TrepMusicLoadFade();

	// So does TRNG's, over the long fade-out length (patch 0x58 at 0x47E5A0,
	// DLL 0x100d593d; log 940). tomb4's own stop before it does nothing there.
	if (S_NGMusicFades())
		S_NGMusicStop(-1);

	if (TrepShowLoadingPicture(next_level))
		return;

	// A level with a loading picture of its own has no load-camera view (TRNG's patch 0x58, as it is
	// meant: 0x100d205b asks Find_NG_Tag for the record's type where a script of 1.3.0.0 or later has
	// the plugin's number; the port's ruling, log 1217). The picture comes up when the
	// level starts to load (NGShowLoadingPicture).
	const NGLoadingPicture picture = NGLoadingPictureOf(next_level);
	if (picture.on) {
		if (picture.last_screen && !NGScreenHidden())
			KeepLastScreen();
		return;
	}

	camera.pos.y = gfLoadCam.y;
	camera.pos.x = gfLoadCam.x;
	camera.pos.z = gfLoadCam.z;
	lara_item->pos.x_pos = camera.pos.x;
	lara_item->pos.y_pos = camera.pos.y;
	lara_item->pos.z_pos = camera.pos.z;
	camera.target.x = gfLoadTarget.x;
	camera.target.y = gfLoadTarget.y;
	camera.target.z = gfLoadTarget.z;
	camera.pos.room_number = gfLoadRoom;
	if (gfLoadRoom < number_rooms)   // 255 = no load camera, in most levels past the end of room[]
		camera.underwater = room[gfLoadRoom].flags & ROOM_UNDERWATER;

	if (gfLoadRoom == 255)
		return;

	KillActiveBaddies((ITEM_INFO*)0xABCDEF);
	SetFade(255, 0);
	poisoned = lara.poisoned;
	FadeScreenHeight = 0;
	lara.poisoned = 0;
	GlobalFogOff = 1;
	BinocularRange = 0;

	if (App.dx.InScene)
		_EndScene();

	// TRNG's hidden screen (flipeffect 54, and flipeffect 98's (E) 1 / 2 through it): the exe
	// draws this screen and its DXShowFrame never shows it (NGScreenHidden). So nothing is
	// drawn and nothing held here - the frame last shown, the game's or black, stays up while
	// the level loads (log 884).
	if (NGScreenHidden()) {
		if (T4P_GETENV("T4P_DEBUG_BACKUP")) {
			fprintf(stderr, "BACKUP: gc=%u loading screen not shown: the screen is hidden (state %d)\n", (uint32_t)GlobalCounter,
			        (int32_t)NGGetDrawState());
			fflush(stderr);
		}
		lara.poisoned = poisoned;
		GlobalFogOff = 0;
		return;
	}

	// The loading bar. On this port it cannot be shown while the level actually
	// loads - that happens on a worker thread (the main thread busy-waits) and
	// S_LoadBar's cross-thread draw never reaches the screen - so it is drawn
	// here, on the load-camera screen that IS presented, and animated to fill
	// over the hold below - not during the fade before it, where the original has
	// no bar yet: the exe fades the picture in here (0x47E672..0x47E6C5) and only
	// the loading after it draws the bar. Honours the same TR4/TR5 style, bar mode
	// and per-level custom colours as every other bar (via QueueLoadBar).
	// See docs/port-changes.md.
	//
	// The bar is that of the level being LOADED: TRNG has read that level's script
	// by then (NGPublishLoadingBar, log 1034). Until then the port drew the bar of
	// the level being left.
	const int32_t bar_level = next_level < 0 ? gfCurrentLevel : next_level;
	NGPublishLoadingBar(bar_level);
	// The bar shows for TRLE/NGLE levels too (unlike the "LOADING" text above,
	// which the level-editor build suppresses) - a custom level's loading screen
	// is exactly where players expect it. BKGDF_HIDE_LOADING_BAR belongs to a
	// loading picture, and a level with one is not shown here.
	const bool show_loadbar = next_level >= 0;

	do {
		phd_LookAt(camera.pos.x, camera.pos.y, camera.pos.z, camera.target.x, camera.target.y, camera.target.z, 0);
		S_InitialisePolyList();
		// TRLE: extra check to prevent crashing
		if (gfLoadRoom < number_rooms) {
			RenderIt(camera.pos.room_number);
		}
		if (tomb4.loadingtxt && !tomb4.tr5_loadbar && !get_game_mod_global_info()->tr_level_editor) {
			if (tomb4.bar_mode == BAR_MODE_IMPROVED || tomb4.bar_mode == BAR_MODE_PSX)
				PrintString(phd_centerx, int32_t(float((480 - (font_height >> 1)) * float(phd_winymax / 480.0F))) - (font_height >> 1),
				            5, GetFixedStringForTextID(TXT_LOADING2), FF_CENTER);
			else
				PrintString(phd_centerx, int32_t(float(phd_winymax / 480.0F) + (phd_winymax - font_height)) - (font_height >> 1),
				            5, GetFixedStringForTextID(TXT_LOADING2), FF_CENTER);
		}

		// The plugin AkyVMix02's triggers for a level that is being left (its "loadscreens"): the exe fades this picture in
		// before TRNG reads the next level's script (logs 1034, 1308).
		NGAkyVMix02LoadingFrame();

		S_OutputPolyList();

		S_DumpScreen();
	} while (DoFade != 2);

	// Keep the load-camera screen visible for a moment: on modern hardware
	// the level loads near-instantly and the screen would otherwise only
	// flash by, unlike on the era-appropriate hardware this was made for.
	const uint32_t load_pic_start = SDL_GetTicks();
	const uint32_t load_pic_hold_until = load_pic_start + LOAD_SCREEN_MS;
	while (SDL_GetTicks() < load_pic_hold_until && !MainThread.ended) {
		phd_LookAt(camera.pos.x, camera.pos.y, camera.pos.z, camera.target.x, camera.target.y, camera.target.z, 0);
		S_InitialisePolyList();
		if (gfLoadRoom < number_rooms) {
			RenderIt(camera.pos.room_number);
		}

		if (tomb4.loadingtxt && !tomb4.tr5_loadbar && !get_game_mod_global_info()->tr_level_editor) {
			if (tomb4.bar_mode == BAR_MODE_IMPROVED || tomb4.bar_mode == BAR_MODE_PSX)
				PrintString(phd_centerx, int32_t(float((480 - (font_height >> 1)) * float(phd_winymax / 480.0F))) - (font_height >> 1),
				            5, GetFixedStringForTextID(TXT_LOADING2), FF_CENTER);
			else
				PrintString(phd_centerx, int32_t(float(phd_winymax / 480.0F) + (phd_winymax - font_height)) - (font_height >> 1),
				            5, GetFixedStringForTextID(TXT_LOADING2), FF_CENTER);
		}

		if (show_loadbar)
			QueueLoadBar((int32_t)((SDL_GetTicks() - load_pic_start) * 100 / LOAD_SCREEN_MS), bar_level);

		S_OutputPolyList();
		S_DumpScreen();
	}

	phd_LookAt(camera.pos.x, camera.pos.y, camera.pos.z, camera.target.x, camera.target.y, camera.target.z, 0);
	S_InitialisePolyList();
	// TRLE: extra check to prevent crashing
	if (gfLoadRoom < number_rooms) {
		RenderIt(camera.pos.room_number);
	}

	if (tomb4.loadingtxt && !tomb4.tr5_loadbar && !get_game_mod_global_info()->tr_level_editor) {
		if (tomb4.bar_mode == 2 || tomb4.bar_mode == 3)
			PrintString(phd_centerx, int32_t(float((480 - (font_height >> 1)) * float(phd_winymax / 480.0F))) - (font_height >> 1),
			            5, GetFixedStringForTextID(TXT_LOADING2), FF_CENTER);
		else
			PrintString(phd_centerx, int32_t(float(phd_winymax / 480.0F) + (phd_winymax - font_height)) - (font_height >> 1),
			            5, GetFixedStringForTextID(TXT_LOADING2), FF_CENTER);
	}

	if (show_loadbar)
		QueueLoadBar(100, bar_level);

	S_OutputPolyList();
	S_DumpScreen();
	lara.poisoned = poisoned;
	GlobalFogOff = 0;
}

void S_InitialisePolyList() {
	int32_t col;

	if (!get_game_mod_global_info()->tr_level_editor) {
		if (gfLevelFlags & GF_TRAIN) {
			col = 0xD2B163;
			SetDistanceFogColor(CLRR(col), CLRG(col), CLRB(col));
			SetVolumetricFogColor(CLRR(col), CLRG(col), CLRB(col));
		} else if (gfCurrentLevel == 5 || gfCurrentLevel == 6) {
			col = FogTableColor[19];
			SetDistanceFogColor(CLRR(col), CLRG(col), CLRB(col));
			SetVolumetricFogColor(CLRR(col), CLRG(col), CLRB(col));
		} else {
			col = 0;
		}
	} else {
		col = 0;
	}

	bgfx_clear_col = ((((CLRB(col) | (CLRG(col) << 8)) << 8)) | (CLRR(col)) << 24);
	bgfx::setViewClear(0, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, bgfx_clear_col, 1.0f, 0);

	_BeginScene();
	InitBuckets();
	InitialiseSortList();
}

// T4P_DEBUG_INV_PICKUP_DRAWTYPE - inspect and optionally override the blend
// state every inventory-item polygon resolves to, right at the point where
// phd_PutPolygonsPickup hands it to the sort list.
//
//   T4P_DEBUG_INV_PICKUP_DRAWTYPE=count   tally faces per drawtype, per call
//   T4P_DEBUG_INV_PICKUP_DRAWTYPE=<n>     force every face to drawtype n
//
// Forcing is the bisection that separates "these polygons never reach the
// screen" from "they reach it and blend to nothing" - a distinction no amount
// of reading the blend-state table can settle.
static void NGPickupDrawtypeDebug(uint16_t *drawtype) {
	static const char *mode = NULL;
	static bool mode_read = false;

	if (!mode_read) {
		mode = T4P_GETENV("T4P_DEBUG_INV_PICKUP_DRAWTYPE");
		mode_read = true;
	}

	if (!mode) {
		return;
	}

	if (!strcmp(mode, "count")) {
		// Tallied by the caller's epilogue; see NGPickupDrawtypeReport.
		extern int32_t ng_pickup_drawtype_tally[8];
		if (*drawtype < 8) {
			ng_pickup_drawtype_tally[*drawtype]++;
		}
		return;
	}

	*drawtype = (uint16_t)atoi(mode);
}

int32_t ng_pickup_drawtype_tally[8] = {};

// T4P_DEBUG_INV_NO_ENVMAP - suppress the environment-map overlay on inventory
// items. Every face with bit 1 of its `effects` word set is drawn TWICE: once
// normally, then again as an ADDITIVE (drawtype 2) quad carrying the envmap
// sprite. Those overlay quads used to be erased by the inventory backdrop and
// became visible when the backdrop moved to drawtype 4, so any artefact that
// appeared with that change is most cheaply attributed - or cleared - here.
static bool NGPickupEnvmapSuppressed() {
	static bool checked = false, suppressed = false;
	if (!checked) {
		suppressed = T4P_GETENV("T4P_DEBUG_INV_NO_ENVMAP") != NULL;
		checked = true;
	}
	return suppressed;
}

void phd_PutPolygonsPickup(int16_t* objptr, float x, float y, int32_t color) {
	T4PFoggedFaces fogged;
	MESH_DATA* mesh;
	SPRITESTRUCT* envmap_sprite;
	TEXTURESTRUCT* pTex;
	GFXVECTOR normals[4];
	TEXTURESTRUCT envmap_texture;
	int16_t* quad;
	int16_t* tri;
	float fcx, fcy;
	float val;
	int32_t clrbak[4];
	int32_t spcbak[4];
	int32_t num;
	uint16_t drawbak;
	bool envmap;

	bWaterEffect = 0;
	SetD3DViewMatrix();
	mesh = (MESH_DATA*)objptr;
	envmap_sprite = &spriteinfo[objects[T4PlusGetDefaultSpritesSlotID()].mesh_index + get_game_mod_level_gfx_info(gfCurrentLevel)->pickup_envmap_sprite_index];

	ResetLighting();
	if (tomb4.pickup_lighting == PICKUP_LIGHTING_ON) {
		SunLights[0].r = (float)CLRR(color);
		SunLights[0].g = (float)CLRG(color);
		SunLights[0].b = (float)CLRB(color);
		val = 1.0F / sqrt(12500.0F);
		SunLights[0].vec.x = (D3DMView._12 * -50.0F + D3DMView._13 * -100.0F) * val;
		SunLights[0].vec.y = (D3DMView._22 * -50.0F + D3DMView._23 * -100.0F) * val;
		SunLights[0].vec.z = (D3DMView._32 * -50.0F + D3DMView._33 * -100.0F) * val;
		nSunLights = 1;
		ambientR = 8;
		ambientG = 8;
		ambientB = 8;
	} else {
		ambientR = CLRR(color);
		ambientG = CLRG(color);
		ambientB = CLRB(color);
	}
	clip_left = f_left;
	clip_top = f_top;
	clip_right = f_right;
	clip_bottom = f_bottom;
	fcx = f_centerx;
	fcy = f_centery;
	f_centerx = x;
	f_centery = y;

	if (mesh->nVerts)
		ProcessPickupMeshVertices(mesh);

	f_centerx = fcx;
	f_centery = fcy;
	quad = mesh->gt4;

	// TEMP DEBUG (note-texture repro): dump this mesh's face texinfo/tpage
	// once, to check whether the note's blank appearance is a mesh-texture
	// reference issue rather than a missing 2D overlay.
	if (T4P_GETENV("T4P_DEBUG_NOTE_TEX")) {
		static int32_t dbg_call_count = 0;
		if (dbg_call_count < 8) {
			dbg_call_count++;
			fprintf(stderr, "NOTETEX: call=%d objptr=%p nVerts=%d ngt4=%d ngt3=%d\n", dbg_call_count, (void*)objptr, mesh->nVerts, mesh->ngt4, mesh->ngt3);
			int16_t* dbg_q = mesh->gt4;
			for (int32_t k = 0; k < mesh->ngt4; k++, dbg_q += 6) {
				TEXTURESTRUCT* dbg_t = &textinfo[dbg_q[4] & 0x7FFF];
				fprintf(stderr, "NOTETEX quad %d: texinfo=%d tpage=%d flag=%u u=(%.3f,%.3f,%.3f,%.3f) v=(%.3f,%.3f,%.3f,%.3f) width=%u height=%u\n",
				        k, dbg_q[4] & 0x7FFF, dbg_t->tpage, dbg_t->flag,
				        (double)dbg_t->u1, (double)dbg_t->u2, (double)dbg_t->u3, (double)dbg_t->u4,
				        (double)dbg_t->v1, (double)dbg_t->v2, (double)dbg_t->v3, (double)dbg_t->v4,
				        Textures[dbg_t->tpage].width, Textures[dbg_t->tpage].height);
			}
			int16_t* dbg_tr = mesh->gt3;
			for (int32_t k = 0; k < mesh->ngt3; k++, dbg_tr += 5) {
				TEXTURESTRUCT* dbg_t = &textinfo[dbg_tr[3] & 0x7FFF];
				fprintf(stderr, "NOTETEX tri %d: texinfo=%d tpage=%d flag=%u u=(%.3f,%.3f,%.3f) v=(%.3f,%.3f,%.3f) width=%u height=%u\n",
				        k, dbg_tr[3] & 0x7FFF, dbg_t->tpage, dbg_t->flag,
				        (double)dbg_t->u1, (double)dbg_t->u2, (double)dbg_t->u3,
				        (double)dbg_t->v1, (double)dbg_t->v2, (double)dbg_t->v3,
				        Textures[dbg_t->tpage].width, Textures[dbg_t->tpage].height);
			}
			fflush(stderr);
		}
	}

	for (int32_t i = 0; i < mesh->ngt4; i++, quad += 6) {
		pTex = &textinfo[quad[4] & 0x7FFF];
		envmap = 0;
		drawbak = pTex->drawtype;

		if (quad[5] & 1)
			pTex->drawtype = 2;

		if ((quad[5] & 2) && !NGPickupEnvmapSuppressed()) {
			envmap = 1;
			num = (quad[5] >> 2) & 0x1F;
			num <<= 3;
			normals[0] = mesh->Normals[quad[0]];
			normals[1] = mesh->Normals[quad[1]];
			normals[2] = mesh->Normals[quad[2]];
			normals[3] = mesh->Normals[quad[3]];
			D3DTransform(&normals[0], &D3DMView);
			D3DTransform(&normals[1], &D3DMView);
			D3DTransform(&normals[2], &D3DMView);
			D3DTransform(&normals[3], &D3DMView);

			for (int32_t i = 0; i < 4; i++) {
				normals[i].x *= 0.125F;
				normals[i].y *= 0.125F;
				normals[i].z *= 0.125F;
			}

			envmap_texture.drawtype = 2;
			envmap_texture.flag = pTex->flag;
			envmap_texture.tpage = envmap_sprite->tpage;
			envmap_texture.u1 = normals[0].x + envmap_sprite->x1 + 0.125F;
			envmap_texture.v1 = normals[0].y + envmap_sprite->y1 + 0.125F;
			envmap_texture.u2 = normals[1].x + envmap_sprite->x1 + 0.125F;
			envmap_texture.v2 = normals[1].y + envmap_sprite->y1 + 0.125F;
			envmap_texture.u3 = normals[2].x + envmap_sprite->x1 + 0.125F;
			envmap_texture.v3 = normals[2].y + envmap_sprite->y1 + 0.125F;
			envmap_texture.u4 = normals[3].x + envmap_sprite->x1 + 0.125F;
			envmap_texture.v4 = normals[3].y + envmap_sprite->y1 + 0.125F;
		}

		if (GlobalAlpha != 0xFF000000)
			pTex->drawtype = 3;

		NGPickupDrawtypeDebug(&pTex->drawtype);

		AddQuadSorted(MyVertexBuffer, quad[0], quad[1], quad[2], quad[3], pTex, 0);

		if (envmap) {
			clrbak[0] = MyVertexBuffer[quad[0]].color;
			clrbak[1] = MyVertexBuffer[quad[1]].color;
			clrbak[2] = MyVertexBuffer[quad[2]].color;
			clrbak[3] = MyVertexBuffer[quad[3]].color;
			spcbak[0] = MyVertexBuffer[quad[0]].specular;
			spcbak[1] = MyVertexBuffer[quad[1]].specular;
			spcbak[2] = MyVertexBuffer[quad[2]].specular;
			spcbak[3] = MyVertexBuffer[quad[3]].specular;
			RGB_M(MyVertexBuffer[quad[0]].color, num);
			RGB_M(MyVertexBuffer[quad[1]].color, num);
			RGB_M(MyVertexBuffer[quad[2]].color, num);
			RGB_M(MyVertexBuffer[quad[3]].color, num);
			RGB_M(MyVertexBuffer[quad[0]].specular, num);
			RGB_M(MyVertexBuffer[quad[1]].specular, num);
			RGB_M(MyVertexBuffer[quad[2]].specular, num);
			RGB_M(MyVertexBuffer[quad[3]].specular, num);
			AddQuadSorted(MyVertexBuffer, quad[0], quad[1], quad[2], quad[3], &envmap_texture, 0);
			MyVertexBuffer[quad[0]].color = clrbak[0];
			MyVertexBuffer[quad[1]].color = clrbak[1];
			MyVertexBuffer[quad[2]].color = clrbak[2];
			MyVertexBuffer[quad[3]].color = clrbak[3];
			MyVertexBuffer[quad[0]].specular = spcbak[0];
			MyVertexBuffer[quad[1]].specular = spcbak[1];
			MyVertexBuffer[quad[2]].specular = spcbak[2];
			MyVertexBuffer[quad[3]].specular = spcbak[3];
		}

		pTex->drawtype = drawbak;
	}

	tri = mesh->gt3;

	for (int32_t i = 0; i < mesh->ngt3; i++, tri += 5) {
		pTex = &textinfo[tri[3] & 0x7FFF];
		envmap = 0;
		drawbak = pTex->drawtype;

		if (tri[4] & 1)
			pTex->drawtype = 2;

		if ((tri[4] & 2) && !NGPickupEnvmapSuppressed()) {
			envmap = 1;
			num = (tri[4] >> 2) & 0x1F;
			num <<= 3;
			normals[0] = mesh->Normals[tri[0]];
			normals[1] = mesh->Normals[tri[1]];
			normals[2] = mesh->Normals[tri[2]];
			D3DTransform(&normals[0], &D3DMView);
			D3DTransform(&normals[1], &D3DMView);
			D3DTransform(&normals[2], &D3DMView);

			for (int32_t i = 0; i < 3; i++) {
				normals[i].x *= 0.125F;
				normals[i].y *= 0.125F;
				normals[i].z *= 0.125F;
			}

			envmap_texture.drawtype = 2;
			envmap_texture.flag = pTex->flag;
			envmap_texture.tpage = envmap_sprite->tpage;
			envmap_texture.u1 = normals[0].x + envmap_sprite->x1 + 0.125F;
			envmap_texture.v1 = normals[0].y + envmap_sprite->y1 + 0.125F;
			envmap_texture.u2 = normals[1].x + envmap_sprite->x1 + 0.125F;
			envmap_texture.v2 = normals[1].y + envmap_sprite->y1 + 0.125F;
			envmap_texture.u3 = normals[2].x + envmap_sprite->x1 + 0.125F;
			envmap_texture.v3 = normals[2].y + envmap_sprite->y1 + 0.125F;
		}

		if (GlobalAlpha != 0xFF000000)
			pTex->drawtype = 3;

		NGPickupDrawtypeDebug(&pTex->drawtype);

		AddTriSorted(MyVertexBuffer, tri[0], tri[1], tri[2], pTex, 0);

		if (envmap) {
			clrbak[0] = MyVertexBuffer[tri[0]].color;
			clrbak[1] = MyVertexBuffer[tri[1]].color;
			clrbak[2] = MyVertexBuffer[tri[2]].color;
			spcbak[0] = MyVertexBuffer[tri[0]].specular;
			spcbak[1] = MyVertexBuffer[tri[1]].specular;
			spcbak[2] = MyVertexBuffer[tri[2]].specular;
			RGB_M(MyVertexBuffer[tri[0]].color, num);
			RGB_M(MyVertexBuffer[tri[1]].color, num);
			RGB_M(MyVertexBuffer[tri[2]].color, num);
			RGB_M(MyVertexBuffer[tri[0]].specular, num);
			RGB_M(MyVertexBuffer[tri[1]].specular, num);
			RGB_M(MyVertexBuffer[tri[2]].specular, num);
			AddTriSorted(MyVertexBuffer, tri[0], tri[1], tri[2], &envmap_texture, 0);
			MyVertexBuffer[tri[0]].color = clrbak[0];
			MyVertexBuffer[tri[1]].color = clrbak[1];
			MyVertexBuffer[tri[2]].color = clrbak[2];
			MyVertexBuffer[tri[0]].specular = spcbak[0];
			MyVertexBuffer[tri[1]].specular = spcbak[1];
			MyVertexBuffer[tri[2]].specular = spcbak[2];
		}

		pTex->drawtype = drawbak;
	}

	// One line per mesh: how many faces went to the sort list under each blend
	// state, and how big the sort list is now. If a face count is steady across
	// frames but the object flickers, the loss is downstream of here.
	if (const char *mode = T4P_GETENV("T4P_DEBUG_INV_PICKUP_DRAWTYPE")) {
		if (!strcmp(mode, "count")) {
			int32_t total = 0;
			for (int32_t i = 0; i < 8; i++) total += ng_pickup_drawtype_tally[i];
			if (total) {
				fprintf(stderr, "INV_PICKUP_DRAWTYPE: mesh=%p faces=%d [", (void*)objptr, total);
				for (int32_t i = 0; i < 8; i++) {
					if (ng_pickup_drawtype_tally[i]) fprintf(stderr, " %d:%d", i, ng_pickup_drawtype_tally[i]);
				}
				// vertex sz is the sort key's input: the backdrop quad sits at a
				// hard-coded z and the two are only correctly ordered if the
				// items are nearer than it.
				fprintf(stderr, " ] SortCount=%d GlobalAlpha=%#x gc=%u item_sz=%.1f..%.1f\n",
				        SortCount, GlobalAlpha, (uint32_t)GlobalCounter,
				        (double)MyVertexBuffer[0].sz, (double)MyVertexBuffer[mesh->nVerts - 1].sz);
				fflush(stderr);
			}
			memset(ng_pickup_drawtype_tally, 0, sizeof(ng_pickup_drawtype_tally));
		}
	}
}

void phd_PutPolygonSkyMesh(int16_t* objptr, int32_t clipstatus) {
	T4PFoggedFaces fogged;
	TEXTURESTRUCT* pTex;
	MESH_DATA* mesh;
	int16_t* quad;
	int16_t* tri;
	uint16_t drawbak;

	mesh = (MESH_DATA*)objptr;
	SetD3DViewMatrix();
	// The exe (0x47D6A0) has Direct3D TRANSFORM the vertices without lighting them (ProcessVertices op 1): its
	// mesh buffer has no colours, so each vertex comes out white with the vertex fog in the specular alpha (as
	// Wine's wined3d does it). No light and an ambient of 128 (doubled by the split) is the same white. The rest
	// of this routine runs as the exe's in the twin test (tools/exe_twin skymesh.py, log 1079).
	ResetLighting();
	ambientR = 128;
	ambientG = 128;
	ambientB = 128;
	clip_top = f_top;
	clip_bottom = f_bottom;
	clip_left = f_left;
	clip_right = f_right;
	current_item = 0;
	ProcessObjectMeshVertices(mesh);
	quad = mesh->gt4;

	for (int32_t i = 0; i < mesh->ngt4; i++, quad += 6) {
		pTex = &textinfo[quad[4] & 0x7FFF];
		drawbak = pTex->drawtype;

		if (quad[5] & 1) {
			// TEMP DEBUG (sky seam investigation): T4P_DEBUG_SKY=grad forces
			// the non-COLADD gradient branch even where the level asks for
			// additive, so the two can be compared side by side.
			static const char *dbg_sky_mode = T4P_GETENV("T4P_DEBUG_SKY");
			const bool dbg_force_grad = dbg_sky_mode && strstr(dbg_sky_mode, "grad");

			if (!dbg_force_grad && gfLevelFlags & GF_HORIZONCOLADD)
				pTex->drawtype = 2;
			else {
				if (1) {   // the exe: a Z buffer (App.dx's surface, 0x7538C9) - every card has one
					MyVertexBuffer[quad[0]].color = 0;
					MyVertexBuffer[quad[1]].color = 0;
					MyVertexBuffer[quad[2]].color = 0xFF000000;
					MyVertexBuffer[quad[3]].color = 0xFF000000;
					pTex->drawtype = 3;
				} else {
					MyVertexBuffer[quad[0]].color = 0;
					MyVertexBuffer[quad[1]].color = 0;
					MyVertexBuffer[quad[2]].color = 0;
					MyVertexBuffer[quad[3]].color = 0;
					pTex->drawtype = 0;
				}
			}
		} else
			pTex->drawtype = 4;

		if (T4PTrainFog()) {
			MyVertexBuffer[quad[0]].color = 0xFFFFFFFF;
			MyVertexBuffer[quad[1]].color = 0xFFFFFFFF;
			MyVertexBuffer[quad[2]].color = 0xFFFFFFFF;
			MyVertexBuffer[quad[3]].color = 0xFFFFFFFF;

			if (i < 16) {
				MyVertexBuffer[quad[0]].specular = 0x7F000000;
				MyVertexBuffer[quad[1]].specular = 0x7F000000;
				MyVertexBuffer[quad[2]].specular = 0;
				MyVertexBuffer[quad[3]].specular = 0;
			}
		}

		AddQuadSorted(MyVertexBuffer, quad[0], quad[1], quad[2], quad[3], pTex, 0);
		pTex->drawtype = drawbak;
	}

	tri = mesh->gt3;

	for (int32_t i = 0; i < mesh->ngt3; i++, tri += 5) {
		pTex = &textinfo[tri[3] & 0x7FFF];
		drawbak = pTex->drawtype;
		pTex->drawtype = 4;
		AddTriSorted(MyVertexBuffer, tri[0], tri[1], tri[2], pTex, 0);
		pTex->drawtype = drawbak;
	}
}

void S_DrawPickup(int16_t object_number) {
	int32_t x, y;

	phd_LookAt(0, BLOCK_SIZE, 0, 0, 0, 0, 0);
	SetD3DViewMatrix();

	x = phd_winwidth - GetFixedScale(80) + PickupX;
	y = phd_winheight - GetFixedScale(75);
	DrawThreeDeeObject2D(x, y, convert_obj_to_invobj(object_number), 128, 0, (GnFrameCounter & 0x7F) << 9, 0, 0, 1);

	// 0xC41D30: "Update" under the notebook, when the diary has a new entry (log 1300).
	if (trep_extras.pickup_text && object_number == MEMCARD_SAVE_INV_ITEM) {
		if (const char *text = TrepExtraString(0))
			PrintString(x, phd_winheight - (phd_winheight >> 4), 8, text, FF_CENTER);
	}
}

int32_t S_GetObjectBounds(int16_t* bounds) {
	FVECTOR vtx[8];
	float xMin, xMax, yMin, yMax, zMin, zMax, numZ, xv, yv, zv;

	if (!outside && T4P_GETENV("T4P_DEBUG_FAR_PLANE"))
		T4PFarPlaneTrace(0, mMXPtr[M23], mMXPtr[M23] >= f_mzfar);

	if (mMXPtr[M23] >= f_mzfar && (!outside || trep_extras.far_objects_hidden))
		return 0;

	xMin = bounds[0];
	xMax = bounds[1];
	yMin = bounds[2];
	yMax = bounds[3];
	zMin = bounds[4];
	zMax = bounds[5];

	vtx[0].x = xMin;
	vtx[0].y = yMin;
	vtx[0].z = zMin;

	vtx[1].x = xMax;
	vtx[1].y = yMin;
	vtx[1].z = zMin;

	vtx[2].x = xMax;
	vtx[2].y = yMax;
	vtx[2].z = zMin;

	vtx[3].x = xMin;
	vtx[3].y = yMax;
	vtx[3].z = zMin;

	vtx[4].x = xMin;
	vtx[4].y = yMin;
	vtx[4].z = zMax;

	vtx[5].x = xMax;
	vtx[5].y = yMin;
	vtx[5].z = zMax;

	vtx[6].x = xMax;
	vtx[6].y = yMax;
	vtx[6].z = zMax;

	vtx[7].x = xMin;
	vtx[7].y = yMax;
	vtx[7].z = zMax;

	xMin = (float)0x3FFFFFFF;
	xMax = (float)-0x3FFFFFFF;
	yMin = (float)0x3FFFFFFF;
	yMax = (float)-0x3FFFFFFF;
	numZ = 0;

	for (int32_t i = 0; i < 8; i++) {
		zv = vtx[i].x * mMXPtr[M20] + vtx[i].y * mMXPtr[M21] + vtx[i].z * mMXPtr[M22] + mMXPtr[M23];

		if (zv > f_mznear && zv < f_mzfar) {
			numZ++;
			zv /= f_mpersp;

			if (!zv)
				zv = 1;

			zv = 1 / zv;
			xv = zv * (vtx[i].x * mMXPtr[M00] + vtx[i].y * mMXPtr[M01] + vtx[i].z * mMXPtr[M02] + mMXPtr[M03]);

			if (xv < xMin)
				xMin = xv;

			if (xv > xMax)
				xMax = xv;

			yv = zv * (vtx[i].x * mMXPtr[M10] + vtx[i].y * mMXPtr[M11] + vtx[i].z * mMXPtr[M12] + mMXPtr[M13]);

			if (yv < yMin)
				yMin = yv;

			if (yv > yMax)
				yMax = yv;
		}
	}

	xMin += f_centerx;
	xMax += f_centerx;
	yMin += f_centery;
	yMax += f_centery;

	if (g_t4p_debug_watch_item >= 0 || g_t4p_debug_objbounds_verbose) {
		fprintf(stderr, "OBJBOUNDS: item=%d numZ=%.1f screen=(xMin=%.1f,xMax=%.1f,yMin=%.1f,yMax=%.1f) clipwin=(left=%d,right=%d,top=%d,bottom=%d) winmax=(%d,%d) M23=%.1f mznear=%.1f mzfar=%.1f outside=%d centerxy=(%.1f,%.1f)\n",
		        g_t4p_debug_watch_item, (double)numZ, (double)xMin, (double)xMax, (double)yMin, (double)yMax,
		        phd_left, phd_right, phd_top, phd_bottom, phd_winxmax, phd_winymax,
		        (double)mMXPtr[M23], (double)f_mznear, (double)f_mzfar, outside, (double)f_centerx, (double)f_centery);
		fflush(stderr);
	}

	const bool far_trace = !outside && mMXPtr[M23] >= 20480.0F && T4P_GETENV("T4P_DEBUG_FAR_PLANE");

	if (numZ < 8 || xMin < 0 || yMin < 0 || phd_winxmax < xMax || phd_winymax < yMax) {
		if (far_trace)
			T4PFarPlaneTrace(2, mMXPtr[M23], false);
		return -1;
	}

	if (phd_right >= xMin && phd_bottom >= yMin && phd_left <= xMax && phd_top <= yMax) {
		if (far_trace)
			T4PFarPlaneTrace(2, mMXPtr[M23], false);
		return 1;
	} else
		return 0;
}

void do_boot_screen(int32_t language) {
	Log(2, "do_boot_screen");

	// The classic tomb4 pre-menu load.bmp screen is NOT drawn here: at this point
	// in DoGameflow the per-frame present pipeline is not set up (S_DumpScreen
	// blocks). It is drawn by NGShowLoadBmpScreen, called from DoLevel once the
	// title level's data (and so the render/present state) has loaded.
}

// Show the classic root load.bmp full-screen with a filling load bar for
// ~`hold_ms` milliseconds. Used as the pre-title-menu "boot" screen (the TRLE
// load.bmp - e.g. AnotherBloodyChristmas's Santa-Lara card). No-op if the game
// ships no load.bmp. Must be called at a point where the present pipeline is set
// up (i.e. after a level's data has loaded), NOT at engine boot.
void NGShowLoadBmpScreen(uint32_t hold_ms) {
	if (T4PFactsRuns())   // see RenderLoadPic
		return;

	// Capture the pool size so the load.bmp page can be removed again afterwards -
	// leaving it in Textures[] shifts the pool and corrupts the title menu.
	int32_t old_nTextures = nTextures;
	int32_t tpage = NGLoadBootBmpTexturePage();
	if (tpage < 0)
		return;

	if (App.dx.InScene)
		_EndScene();

	const NG_BACKGROUND_INFO* load_bg = NGGetBackgroundInfo(BKGDT_LOADING_LEVEL);
	const bool show_loadbar = !(load_bg && (load_bg->flags & BKGDF_HIDE_LOADING_BAR));
	uint32_t start = SDL_GetTicks();
	int32_t frames = 0;

	do {
		uint32_t elapsed = SDL_GetTicks() - start;
		float progress = elapsed >= hold_ms ? 1.0F : (float)elapsed / (float)hold_ms;

		// 2D screen-space quads: the rhw-based verts bypass the world transform,
		// but the pipeline still wants a frame set up like RenderLoadPic's.
		phd_LookAt(0, 0, 0, 0, 0, 1024, 0);
		S_InitialisePolyList();

		// load.bmp, stretched to fill the screen.
		{
			TEXTURESTRUCT tex = {};
			tex.drawtype = 1;
			tex.tpage = (uint16_t)tpage;
			tex.u1 = 0.0F; tex.v1 = 0.0F;
			tex.u2 = 1.0F; tex.v2 = 0.0F;
			tex.u3 = 1.0F; tex.v3 = 1.0F;
			tex.u4 = 0.0F; tex.v4 = 1.0F;
			float z = 5000.0F;
			float rhw = f_mpersp / z * f_moneopersp;
			GFXTLVERTEX* v = MyVertexBuffer;
			v[0].sx = (float)phd_winxmin;       v[0].sy = (float)phd_winymin;
			v[1].sx = (float)(phd_winxmax + 1); v[1].sy = (float)phd_winymin;
			v[2].sx = (float)(phd_winxmax + 1); v[2].sy = (float)(phd_winymax + 1);
			v[3].sx = (float)phd_winxmin;       v[3].sy = (float)(phd_winymax + 1);
			for (int32_t i = 0; i < 4; i++) {
				v[i].sz = z;
				v[i].rhw = rhw;
				v[i].color = 0xFFFFFFFF;
				v[i].specular = 0xFF000000;
			}
			nPolyType = 6;
			clipflags[0] = clipflags[1] = clipflags[2] = clipflags[3] = 0;
			AddQuadSorted(v, 0, 1, 2, 3, &tex, 0);
		}

		// The game's own loading bar, the title's, as the original draws it over
		// this picture while the title loads: do_boot_screen leaves load.bmp in both
		// buffers (0x47E910) and S_LoadBar runs for level 0 too with a hardware
		// device (0x47B609). Until log 1034 this was the port's own narrow amber bar.
		if (show_loadbar)
			QueueLoadBar((int32_t)(progress * 100.0F), gfCurrentLevel);

		S_OutputPolyList();
		S_DumpScreen();
		frames++;
	} while (SDL_GetTicks() - start < hold_ms && !MainThread.ended);

	// Remove the load.bmp page again, restoring Textures[] for the menu.
	NGFreeBootBmpTexturePage(old_nTextures);

	// T4P_DEBUG_LOAD_BMP - confirm the boot screen ran (tpage + frames presented).
	if (T4P_GETENV("T4P_DEBUG_LOAD_BMP"))
		fprintf(stderr, "NGShowLoadBmpScreen: tpage=%d presented %d frames over %ums\n", tpage, frames, SDL_GetTicks() - start);
}

void S_AnimateTextures(int32_t n) {
	// A TRNG game runs TRNG's routine in place of the exe's.
	if (NGAnimateTextures(n))
		return;

	TEXTURESTRUCT* tex;
	int16_t* range;
	float voff;
	static int32_t comp;
	int16_t nRanges, nRangeFrames;

	// `sub eax,5` at 0x47E16C; a hand patch lowers it and the textures step
	// faster (log 784: Quest of Gold 4, AoD Redux 2). The `> 5` stays.
	const int32_t step = NGFlepExePatches()->anim_texture_step;

	for (comp += n; comp > 5; comp -= step) {
		nRanges = *aranges;
		range = aranges + 1;

		for (int32_t i = 0; i < nRanges; i++) {
			nRangeFrames = *range++;

			// A UV-scroll range is moved by its V offset further down, never by
			// rotation.
			if (i < nAnimUVRanges && gfUVRotate) {
				range += nRangeFrames;
			} else {
				const TEXTURESTRUCT first = textinfo[range[0]];

				while (nRangeFrames > 0) {
					textinfo[range[0]] = textinfo[range[1]];
					range++;
					nRangeFrames--;
				}
				textinfo[range[0]] = first;
			}

			range++;
		}
	}

	if (gfUVRotate) {
		range = aranges + 1;
		AnimatingTexturesVOffset = (AnimatingTexturesVOffset - gfUVRotate * (n >> 1)) & 0x1F;
		voff = AnimatingTexturesVOffset * (1.0F / 256.0F);

		for (int32_t i = 0; i < nAnimUVRanges; i++) {
			nRangeFrames = *range++;

			while (nRangeFrames >= 0) {
				if (i < 16 && nRangeFrames < 8) {   // the table's size
					tex = &textinfo[range[0]];
					tex->v1 = voff + AnimatingTexturesV[i][nRangeFrames][0];
					tex->v2 = voff + AnimatingTexturesV[i][nRangeFrames][0];
					tex->v3 = voff + AnimatingTexturesV[i][nRangeFrames][0] + 0.125F;
					tex->v4 = voff + AnimatingTexturesV[i][nRangeFrames][0] + 0.125F;
				}
				range++;
				nRangeFrames--;
			}
		}
	}
}

int32_t S_DumpScreen() {
	int32_t n;

	const uint64_t t_entry = TIME_Now();
	n = Sync();
	const int32_t ticks_at_entry = n;

	// FACTS= (log 1294) shows no frame, so none waits for its time.
	if (n < 2 && T4PFactsRuns())
		n = 2;

	while (n < 2) {
		// Sleep through most of the wait; the tick itself is still taken by
		// the original loop, at the original instant (see time.cpp).
		SyncSleepUntilNextTick();
		while (!Sync());	//wait for sync
		n++;
	}

	const uint64_t t_waited = TIME_Now();
	GnFrameCounter++;
	_EndScene();
	TIME_FrameStats(ticks_at_entry, t_entry, t_waited, TIME_Now());

	App.dx.DoneBlit = 1;
	return n;
}

static bool title_picture_frame = false;

void S_NextListHasTitlePicture() {
	title_picture_frame = true;
}

static bool diary_page_frame = false;
static bool diary_page_grows = false;

void S_NextListHasDiaryPage(bool grows) {
	diary_page_frame = true;
	diary_page_grows = grows;
}

void S_OutputPolyList() {
	int32_t h;

	SetupBGFXOutputPolyList();

	SDLFrameRate();

	nPolys = 0;
	nClippedPolys = 0;
	DrawPrimitiveCnt = 0;

	if (resChangeCounter) {
		SDLDisplayString(8, App.dx.dwRenderHeight - 8, (char*)"%dx%d", App.dx.dwRenderWidth, App.dx.dwRenderHeight);
		resChangeCounter -= int32_t(30 / App.fps);

		if (resChangeCounter < 0)
			resChangeCounter = 0;
	}

	AddBGFXDrawCommand(false, false);


	if (!gfCurrentLevel) {
		Fade();

		AddBGFXSortList(false);
	}

	SortPolyList(SortCount, SortList);
	AddBGFXSortList(false);

	// T4P_DEBUG_TITLE_LOGO_OVER_SCENE only: the fading title logo in a flush
	// of its own, after the whole scene. (Not in the scene's list: the title
	// draws that list twice, first unsorted and last-added first, and the
	// logo's depth would keep the scene's other blended faces out.)
	if (TitleLogoIsDeferred()) {
		InitialiseSortList();
		DrawDeferredTitleLogo();
		AddBGFXSortList(false);
	}

	// The author's title picture over the scene, and over it the menu and the texts that
	// DrawPhaseGame held back (log 1214).
	if (title_picture_frame) {
		title_picture_frame = false;
		InitialiseSortList();
		NGDrawTitlePicture();
		SortPolyList(SortCount, SortList);
		AddBGFXSortList(true);
		InitialiseSortList();
		AddHeldSortList();
		SortPolyList(SortCount, SortList);
		AddBGFXSortList(true);
	}

	// A diary's page over the scene (log 1256); as it grows, over what the screen showed when the diary
	// opened (log 1227).
	if (diary_page_frame) {
		diary_page_frame = false;
		if (diary_page_grows) {
			InitialiseSortList();
			NGDiaryAddKeptScreen();
			SortPolyList(SortCount, SortList);
			AddBGFXSortList(false);
		}
		InitialiseSortList();
		AddHeldSortList();
		SortPolyList(SortCount, SortList);
		AddBGFXSortList(true);
	}

	if (load_bar_pos >= 0) {
		DrawLoadBarLayer(load_bar_pos, load_bar_level);
		load_bar_pos = -1;
	}

	const bool view_picture = NGViewPictureShown();   // TRNG's patch 0x134: no mask of the exe's then

	if (BinocularRange && !MonoScreenOn && !view_picture) {
		InitialiseSortList();
		DrawBinoculars();
		AddBGFXSortList(false);
	}

	// ClassicInventory replaces the stock corner pickup display with its own
	// large spinning presenter (NGCinvDrawPickups; plugin render.cpp
	// draw_pickups). Binoculars and the lasersight end it (render.cpp
	// GameRenderSystem::cleanup, log 1260); a fly-by only holds it up.
	if (NGCinvActive()) {
		if (BinocularRange && !MonoScreenOn)
			NGCinvPickupDropAll();
		if (NGCinvPickupPending() && !MonoScreenOn && !GLOBAL_playing_cutseq && !bDisableLaraControl && !BinocularRange) {
			bWaterEffect = 0;
			InitialiseSortList();
			NGCinvDrawPickups();
			SortPolyList(SortCount, SortList);
			AddBGFXSortList(true);
		}
	} else if (pickups[CurrentPickup].life != -1 && !MonoScreenOn && !GLOBAL_playing_cutseq) {
		// The exe's three tests (0x47DB75); upstream also hid it while a fly-by
		// holds Lara, which put the picture off until the fly-by was over (log 1041).
		bWaterEffect = 0;
		InitialiseSortList();
		S_DrawPickup(pickups[CurrentPickup].object_number);
		SortPolyList(SortCount, SortList);
		AddBGFXSortList(true);

		// The same flip-48 (E)=1 caption the ClassicInventory notifier gets, for
		// levels that do not use the plugin. S_DrawPickup's own position is
		// `phd_winwidth - GetFixedScale(80) + PickupX` by `phd_winheight -
		// GetFixedScale(75)`, so the equivalent micro-unit spot is derived from
		// that rather than reusing the plugin's 850/850.
		int32_t stock_px_micro = (phd_winwidth - GetFixedScale(80) + PickupX) * 1000 / (phd_winwidth ? phd_winwidth : 1);
		int32_t stock_py_micro = (phd_winheight - GetFixedScale(75)) * 1000 / (phd_winheight ? phd_winheight : 1);
		NGDrawPickupName(convert_obj_to_invobj(pickups[CurrentPickup].object_number),
		                 pickups[CurrentPickup].show_name, stock_px_micro, stock_py_micro);
	}

	// TRNG keypad: the zoomed 2D copy of the panel, through the same
	// pipeline as the pickup display - which is exactly how the real DLL
	// draws it (it borrows the exe's pickup drawer, 0x100c0871).
	if (NGIsKeypadActive() && !MonoScreenOn && !GLOBAL_playing_cutseq) {
		bWaterEffect = 0;
		InitialiseSortList();
		NGKeypadDrawOverlay();
		SortPolyList(SortCount, SortList);
		AddBGFXSortList(true);
	}

	InitialiseSortList();

	if (FadeScreenHeight) {
		// exe 0x47DBDF: the product is rounded down, not the factor - `FILD
		// phd_winymax / FMUL 1/256 / FIMUL height / ftol`. Rounding the factor
		// first (log 927) made every bar too thin, and at a window 768 high the
		// black screen of flipeffect 367 (height 150) left a strip of the game
		// showing. A bar taller than the window is the window: TRNG's black
		// screen asks for up to (255 + 5) * 30, and the height shares a word
		// with the width below.
		h = int32_t((float)phd_winymax * (1.0F / 256.0F) * (float)FadeScreenHeight);
		if (h > phd_winheight)
			h = phd_winheight;
		DrawPsxTile(0, phd_winwidth | (h << 16), 0x62FFFFFF, 0, 0);
		DrawPsxTile(phd_winheight - h, phd_winwidth | (h << 16), 0x62FFFFFF, 0, 0);
	}

	if (gfCurrentLevel) {
		Fade();
		NGEndViewPictureTint();

		if (FlashFader) {
			// T4P_DEBUG_FLASH - the full-screen flash overlay. DrawFlash's second
			// pass is a MULTIPLY, so a dark FlashFade colour darkens the screen
			// instead of brightening it; this names the colour and intensity so
			// "the screen keeps going black" can be traced to whoever set them.
			if (T4P_GETENV("T4P_DEBUG_FLASH")) {
				fprintf(stderr, "FLASH: gc=%u fader=%d rgb=(%d,%d,%d)\n",
				        (uint32_t)GlobalCounter, (int32_t)FlashFader,
				        (int32_t)FlashFadeR, (int32_t)FlashFadeG, (int32_t)FlashFadeB);
				fflush(stderr);
			}
			DrawFlash();

			// DELIBERATELY UNCLAMPED. `FlashFader -= 2` guarded by
			// `if (FlashFader)` only terminates from an EVEN start; from an odd
			// one it runs 5, 3, 1, -1, -3, ... forever and the drawn intensity
			// `((rgb * FlashFader) >> 5) & 0xFF` wraps through 0-255 every 32
			// steps, i.e. the screen PULSES every 16 frames.
			//
			// That is not a bug to fix - it is how TRNG's "Infinite" flash
			// works. Its flipeffect 355 assigns (E) straight to this counter
			// (DLL 0x100a64e2), and its (E) list is 5:Infinite, 10:Fast,
			// 20:Normal, 30:Slow, 40:Very Slow: the four named speeds are EVEN
			// and stop after (E)/2 frames, while 5 is ODD and never stops.
			// Flipeffect 356 is the off switch, and clamping here would take
			// the level's rhythmic flash away instead of ending it.
			if (FlashFader)
				FlashFader -= 2;
		}
		AddBGFXSortList(false);

		// TRNG's patch 0x136: after the flash, so its tint does not reach the picture.
		if (view_picture) {
			InitialiseSortList();
			NGDrawViewPicture();
			SortPolyList(SortCount, SortList);
			AddBGFXSortList(true);
		}
	}

	if (DoFade == 1) {
		InitialiseSortList();
		DoScreenFade();
		AddBGFXSortList(false);
	}

	RenderBGFXDrawLists();
}

void StashSkinVertices(int32_t node) {
	GFXTLVERTEX* d;
	int16_t* cf;
	char* vns;

	vns = (char*)&SkinVertNums[node];
	cf = (int16_t*)&SkinClip[node];
	d = (GFXTLVERTEX*)&SkinVerts[node];

	while (1) {
		if (*vns < 0)
			break;

		d->sx = MyVertexBuffer[*vns].sx;
		d->sy = MyVertexBuffer[*vns].sy;
		d->sz = MyVertexBuffer[*vns].sz;
		d->rhw = MyVertexBuffer[*vns].rhw;
		d->color = MyVertexBuffer[*vns].color;
		d->specular = MyVertexBuffer[*vns].specular;
		d->tu = MyVertexBuffer[*vns].tu;
		d->tv = MyVertexBuffer[*vns].tv;
		*cf++ = clipflags[*vns];
		d++;
		vns++;
	}
}

void SkinVerticesToScratch(int32_t node) {
	GFXTLVERTEX* d;
	int16_t* cf;
	char* vns;

	vns = (char*)&ScratchVertNums[node];
	cf = (int16_t*)&SkinClip[node];
	d = (GFXTLVERTEX*)&SkinVerts[node];

	while (1) {
		if (*vns < 0)
			break;

		MyVertexBuffer[*vns].sx = d->sx;
		MyVertexBuffer[*vns].sy = d->sy;
		MyVertexBuffer[*vns].sz = d->sz;
		MyVertexBuffer[*vns].rhw = d->rhw;
		MyVertexBuffer[*vns].color = d->color;
		MyVertexBuffer[*vns].specular = d->specular;
		MyVertexBuffer[*vns].tu = d->tu;
		MyVertexBuffer[*vns].tv = d->tv;
		clipflags[*vns] = *cf++;
		d++;
		vns++;
	}
}

int32_t TRMulDiv(int32_t a, int32_t b, int32_t c) {
	if (c == 0) {
		throw std::invalid_argument("Division by zero in TRMulDiv");
	}

	// Perform multiplication using 64-bit to avoid overflow
	int64_t result = static_cast<int64_t>(a) * static_cast<int64_t>(b);

	// Add half of the divisor for rounding
	if (result >= 0) {
		result += c / 2;
	} else {
		result -= c / 2;
	}

	// Perform division
	result /= c;

	// Check for overflow
	if (result > std::numeric_limits<int32_t>::max() || result < std::numeric_limits<int32_t>::min()) {
		throw std::overflow_error("Overflow in TRMulDiv");
	}

	return static_cast<int32_t>(result);
}

int32_t GetRenderScale(int32_t unit) {	//User selected scale
	int32_t w, h, x, y;

	w = int32_t(640.0F /  tomb4.GUI_Scale);
	h = int32_t(480.0F / tomb4.GUI_Scale);
	x = (phd_winwidth > w) ? TRMulDiv(phd_winwidth, unit, w) : unit;
	y = (phd_winheight > h) ? TRMulDiv(phd_winheight, unit, h) : unit;
	return x < y ? x : y;
}

// Width-only variant of GetRenderScale, for HUD elements that must keep the
// real engine's proportions on a widescreen window. See the note in
// drawbars.cpp: GetRenderScale takes min(width-term, height-term), so at 16:9
// the height term wins and the element ends up a smaller fraction of the screen
// than the original draws it.
int32_t GetRenderScaleWidth(int32_t unit) {
	int32_t w = int32_t(640.0F / tomb4.GUI_Scale);
	return (phd_winwidth > w) ? TRMulDiv(phd_winwidth, unit, w) : unit;
}

// Height counterpart of GetRenderScaleWidth, for HUD elements whose Y
// position/size is authored against the 640x480 reference and must stay
// proportionate to the window's actual HEIGHT, not its width. Using
// GetRenderScaleWidth for a Y quantity overshoots on any non-4:3 window: at
// 1920x1080 its factor is 3x (1920/640), so a script-authored org_y of 420
// (close to the 480 reference height, i.e. near the bottom of the screen)
// scales to 1260px - below a 1080px-tall window, off-screen entirely. This
// was ABC's level-6 boss health bar (Customize=CUST_BAR org=(150,420)):
// NGCustomBarDraw computed a correct 0..100 value and called
// S_DrawNGCustomBar with sane geometry every frame, but the bar's Y and
// height were pushed past the bottom edge before a single pixel could show.
int32_t GetRenderScaleHeight(int32_t unit) {
	int32_t h = int32_t(480.0F / tomb4.GUI_Scale);
	return (phd_winheight > h) ? TRMulDiv(phd_winheight, unit, h) : unit;
}

int32_t GetFixedScale(int32_t unit) {	//Fixed scale
	int32_t w, h, x, y;

	w = 640;
	h = 480;
	x = (phd_winwidth > w) ? TRMulDiv(phd_winwidth, unit, w) : unit;
	y = (phd_winheight > h) ? TRMulDiv(phd_winheight, unit, h) : unit;
	return x < y ? x : y;
}
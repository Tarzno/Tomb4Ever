#include "../tomb4/pch.h"
#include "polyinsert.h"
#include "dxshell.h"
#include "drawroom.h"
#include "output.h"
#include "d3dmatrix.h"
#include "function_stubs.h"
#include "../game/tomb4fx.h"
#include "function_table.h"
#include "clipping.h"
#include "../game/newinv.h"
#include "../game/camera.h"
#include "../game/trng/trng_weather.h"   // NGGetFogBulbRange (flipeffect 226)
#include "../game/effects.h"
#include "../game/control.h"   // GlobalCounter
#include "texture.h"
#include "3dmath.h"
#include "winmain.h"
#include "gamemain.h"
#include "../game/gameflow.h"
#include "../tomb4/mod_config.h"
#include "bgfx.h"
#include "platform.h"
#include "../game/trng/trng_extra_state.h"
#include "../game/trng/trng_flep_image.h"
#include "../game/trng/trng_flep_patches.h"
#include "../game/trng/trng_script_parser.h"
#include "../game/trng/trng.h"
#include "../game/trep/esse.h"   // EsseVolumetric (log 905)
#include <vector>

GFXTLBUMPVERTEX XYUVClipperBuffer[MAXIMUM_CLIPPER_BUFFER_SIZE];
// TEMP DEBUG (dangling-crate cut repro): 0 = off; 1 = armed for a static's
// mesh; 1000+N = armed for room N's mesh. When armed, the poly insert
// functions log each face whose screen bbox touches the region of interest.
int32_t g_t4p_dbg_dump_static_faces = 0;

static bool t4p_dbg_face_in_box(float sxmin, float sxmax, float symin, float symax) {
	return sxmax >= 650.0F && sxmin <= 1450.0F && symax >= 230.0F && symin <= 560.0F;
}
GFXTLBUMPVERTEX zClipperBuffer[MAXIMUM_CLIPPER_BUFFER_SIZE];

FOGBULB_STRUCT FogBulbs[MAXIMUM_LEVEL_FOGBULBS];
int32_t NumLevelFogBulbs;

static FOGBULB_STRUCT* ActiveFogBulbs[MAXIMUM_ACTIVE_FOGBULBS];
static FOGBULB_STRUCT FXFogBulbs[MAXIMUM_ACTIVE_FXBULBS];
static int32_t NumFXFogBulbs;
static int32_t NumActiveFogBulbs;
static int32_t NumFogBulbsInRange;

int32_t nPolys;
int32_t nClippedPolys;
int32_t DrawPrimitiveCnt;

// TRLE: increased size (x16)
SORTLIST* SortList[MAXIMUM_SORT_LIST_SIZE];
int32_t SortCount;

static char SortBuffer[MAXIMUM_SORT_BUFFER_SIZE]; // TRLE: Increased soft buffer size (x16)
static SORTLIST** pSortList;
static char* pSortBuffer;

static int32_t rgb80h = 0x808080;
static int32_t rgbmask = 0xFFFFFFFF;
static int32_t zero = 0;

// AddTriClippedSorted 0x481D16 / AddQuadClippedSorted 0x4823D1: a type-2 face
// skips OmniFog. FLEP's blending-modes patch replaces that one compare with a
// chain over its own types (read from the image, log 735). Type 5 was already
// exempt in this codebase and stays so.
static bool DrawtypeSkipsVolumetricFog(int32_t drawtype) {
	if (drawtype == 2 || drawtype == 5)
		return true;
	return drawtype > 0 && drawtype < 16 && ((NGFlepExePatches()->blend_nofog_mask >> drawtype) & 1);
}

void HWR_DrawSortList(GFXTLBUMPVERTEX* info, int16_t num_verts, int16_t texture, int16_t type) {
}

void DrawSortList() {
}

// tomb4's Val_FloatMaxDistanceFogBulb (0x4A7374): a fog bulb farther than this
// (squared) from the camera is skipped. Stock 20480^2. Plugin_Fog stores its own
// value there at start-up (16384^2 in Easter Gardens) - read out of the plugin's
// DLL, and only where the plugin actually runs (its CB_INIT_LEVEL comes after the
// following). TRNG stores its own at every level start (ModificaFogBulbDistance,
// log 1030): the level's LevelFarView=, else the script's WorldFarView=, so in a
// TRNG game a bulb shows as far as the scenery does - until flipeffect 226.
static float FogBulbMaxDistanceSq() {
	int32_t blocks;
	if (NGGetFogBulbRange(&blocks))
		return SQUARE(float(blocks) * float(BLOCK_SIZE));

	static int32_t cached_level = -1;
	static float max_sq = 419430400.0f;

	if (cached_level != gfCurrentLevel) {
		cached_level = gfCurrentLevel;
		max_sq = NGFlepExePatches()->fog_bulb_max_distance_sq;   // the exe's own constant, hand patches included (log 784)
		blocks = get_game_mod_level_environment_info(gfCurrentLevel)->fog_bulb_range;
		if (blocks > 0)
			max_sq = SQUARE(float(blocks) * float(BLOCK_SIZE));
		float v;
		if (NGLevelPluginIsLoaded("Plugin_Fog") && NGReadPluginFloatStore("Plugin_Fog.dll", 0x4A7374, &v) && v > 0.0f) {
			max_sq = v;
			NGLog(NG_LOG_TYPE_PRINT, "Plugin_Fog: fog bulbs drawn up to %.0f units from the camera (stock 20480)", sqrtf(v));
		}
	}

	return max_sq;
}

void CreateFogPos(FOGBULB_STRUCT* FogBulb) {
	FVECTOR d;
	float dist;
	int16_t bounds[6];
	int16_t rad;

	if (GlobalFogOff)
		FogBulb->inRange = 0;
	else {
		d.x = FogBulb->WorldPos.x - camera.pos.x;
		d.y = FogBulb->WorldPos.y - camera.pos.y;
		d.z = FogBulb->WorldPos.z - camera.pos.z;
		dist = SQUARE(d.x) + SQUARE(d.y) + SQUARE(d.z);

		if (dist > FogBulbMaxDistanceSq())
			FogBulb->inRange = 0;
		else {
			FogBulb->inRange = 1;

			rad = int16_t(FogBulb->rad / 2);
			phd_PushMatrix();
			phd_TranslateAbs((int32_t)FogBulb->WorldPos.x, (int32_t)FogBulb->WorldPos.y, (int32_t)FogBulb->WorldPos.z);
			bounds[0] = rad;
			bounds[1] = -rad;
			bounds[2] = rad;
			bounds[3] = -rad;
			bounds[4] = rad;
			bounds[5] = -rad;

			if (S_GetObjectBounds(bounds))
				NumFogBulbsInRange++;
			else
				FogBulb->inRange = 0;

			phd_PopMatrix();

			if (FogBulb->inRange) {
				FogBulb->vec.x = FogBulb->WorldPos.x - camera.pos.x;
				FogBulb->vec.y = FogBulb->WorldPos.y - camera.pos.y;
				FogBulb->vec.z = FogBulb->WorldPos.z - camera.pos.z;
				SetD3DMatrix(&D3DMView, mW2V);
				mD3DTransform(&FogBulb->vec, &D3DMView);
				FogBulb->pos.x = FogBulb->vec.x;
				FogBulb->pos.y = FogBulb->vec.y;
				FogBulb->pos.z = FogBulb->vec.z;
				D3DNormalise((GFXVECTOR*)&FogBulb->vec);
				FogBulb->vec.x = FogBulb->rad * FogBulb->vec.x + FogBulb->pos.x;
				FogBulb->vec.y = FogBulb->rad * FogBulb->vec.y + FogBulb->pos.y;
				FogBulb->vec.z = FogBulb->rad * FogBulb->vec.z + FogBulb->pos.z;
				FogBulb->dist = sqrt(SQUARE(FogBulb->pos.x) + SQUARE(FogBulb->pos.y) + SQUARE(FogBulb->pos.z));
			}
		}
	}
}

void ControlFXBulb(FOGBULB_STRUCT* FogBulb) {
	if (FogBulb->timer > 0) {
		FogBulb->timer--;

		FogBulb->rad += (GetRandomDraw() - 0x100) & 0x1FF;

		if (FogBulb->rad > FogBulb->FXRad)
			FogBulb->rad = float(FogBulb->FXRad + (GetRandomDraw() & 0xFF));
	} else {
		FogBulb->timer--;

		if (FogBulb->timer < -30)
			FogBulb->timer = 0;

		FogBulb->rad -= 255;

		if (FogBulb->rad < 0) {
			FogBulb->rad = 0;
			FogBulb->active = 0;
		}
	}

	TriggerFlashSmoke((int32_t)FogBulb->WorldPos.x, (int32_t)FogBulb->WorldPos.y, (int32_t)FogBulb->WorldPos.z, (int16_t)FogBulb->room_number);
	TriggerFlashSmoke((int32_t)FogBulb->WorldPos.x, (int32_t)FogBulb->WorldPos.y, (int32_t)FogBulb->WorldPos.z, (int16_t)FogBulb->room_number);
	FogBulb->sqrad = SQUARE(FogBulb->rad);
	FogBulb->inv_sqrad = 1.0F / FogBulb->sqrad;
}

void CreateFXBulbs() {
	FOGBULB_STRUCT* FogBulb;

	NumFXFogBulbs = 0;

	for (int32_t i = 0; i < MAXIMUM_ACTIVE_FXBULBS; i++) {
		FogBulb = &FXFogBulbs[i];

		if (FogBulb->active) {
			CreateFogPos(FogBulb);
			ControlFXBulb(FogBulb);
			NumFXFogBulbs++;
		}
	}
}

void ClearFXFogBulbs() {
	for (int32_t i = 0; i < MAXIMUM_ACTIVE_FXBULBS; i++)
		FXFogBulbs[i].active = 0;

	NumFXFogBulbs = 0;
}

void TriggerFXFogBulb(int32_t x, int32_t y, int32_t z, int32_t FXRad, int32_t density, int32_t r, int32_t g, int32_t b, int32_t room_number) {
	FOGBULB_STRUCT* FogBulb;
	int32_t num;

	num = 0;

	while (FXFogBulbs[num].active) {
		num++;

		if (num > 4)
			return;
	}

	FogBulb = &FXFogBulbs[num];
	FogBulb->inRange = 1;
	FogBulb->density = density;
	FogBulb->WorldPos.x = (float)x;
	FogBulb->WorldPos.y = (float)y;
	FogBulb->WorldPos.z = (float)z;
	FogBulb->rad = 0;
	FogBulb->sqrad = 0;
	FogBulb->inv_sqrad = NAN;
	FogBulb->timer = 50;
	FogBulb->active = 1;
	FogBulb->FXRad = FXRad;
	FogBulb->r = r;
	FogBulb->g = g;
	FogBulb->b = b;
	FogBulb->room_number = room_number;
	CreateFogPos(FogBulb);
	NumFXFogBulbs++;
}

// What the game's own exe makes of the player's Volumetric FX setting (log
// 905): -1 = it reads the setting (App.Volumetric decides), 0 = distance fog,
// 1 = volumetric. The Quest of Gold never reads it (0x482BC9 is five NOPs:
// always 0); the TREP loader of AoD Redux and Himalayan Mysteries writes each
// level's own value over it (SCRIPT2.DAT record +8). Every other installed
// exe reads it as stock tomb4 does.
int32_t ExeVolumetricSetting() {
	if (NGFlepExePatches()->volumetric_setting_not_read)
		return 0;
	return EsseVolumetric();
}

bool IsVolumetric() {
	// T4P_DEBUG_VOLUMETRIC=0 / 1: the player's setting for one run, to lay a picture beside one
	// of the original (log 1046: a frame of it was taken with it off - the fog has its colour).
	if (const char* e = T4P_GETENV("T4P_DEBUG_VOLUMETRIC"))
		return atoi(e) != 0;

	if (t4_override_fog_mode == T4P_FOG_FORCE_VOLUMETRIC) {
		return true;
	} else if (t4_override_fog_mode == T4P_FOG_FORCE_DISTANT) {
		return false;
	} else {
		// The player's setting - unless the game's exe overrides it.
		const int32_t exe = ExeVolumetricSetting();
		return exe >= 0 ? exe != 0 : App.Volumetric;
	}
}

// TRNG's fog switch around the additive draw case (log 943). HWR_DrawSortList
// 0x47F170 draws a sorted face by its type; case 2 (0x47F2EA) is the additive
// one - ONE / ONE, no Z write, no alpha test, no specular - and FLEP's
// blending-modes patch sends its own types (5, 8..13) there too, after poking
// their two factors into it (log 735). TRNG patches that case at both ends:
// patch 0xDA at 0x47F302 ("patch per disattivare fog prima di disegnare
// texture trasparenti", Tomb4PatchedCode.txt) and 0xDB at 0x47F3B8 ("patch per
// ripristinare valori fog"). Their bodies (DLL 1.3.0.7 0x100d86e1 / 0x100d870e;
// the same in 1.2.2.7, and in 1.2.2.6 with the second key alone) test the
// level's CUST_FIX_BUGS bit 1 (BUGF_TRANSPARENT_WHITE_ON_FOG) or its
// CUST_FIX_WATER_FOG_BUG byte; with either set, Direct3D's FOGENABLE goes off
// before the draw (0x1005cb3f) and back on after it when TRNG's own fog byte
// 0x101c9b6a is 1 (0x1005cb53). So such a face is drawn with no fog at all:
// not towards the fog colour (Volumetric FX off, or a type that skips OmniFog
// with it on), and never faded.
//
// The port used to read CUST_FIX_WATER_FOG_BUG from the manual's words ("the
// water textures will ignore the Fog density") as "water-surface vertices skip
// the fog alpha", opaque water included and other transparent faces not;
// T4P_DEBUG_WATER_FOG_FIX_LEGACY=1 brings that back (and this switch off) for
// an A/B. T4P_DEBUG_FORCE_WATER_FOG_FIX / T4P_DEBUG_DISABLE_WATER_FOG_FIX force
// the switch on / off.
bool TransparentFacesUnfogged() {
	if (T4P_GETENV("T4P_DEBUG_WATER_FOG_FIX_LEGACY"))
		return false;
	if (T4P_GETENV("T4P_DEBUG_DISABLE_WATER_FOG_FIX"))
		return false;
	if (T4P_GETENV("T4P_DEBUG_FORCE_WATER_FOG_FIX"))
		return true;
	if (!ng_script_is_trng)
		return false;
	const MOD_LEVEL_ENVIRONMENT_INFO* env = get_game_mod_level_environment_info(gfCurrentLevel);
	return env->fix_water_fog_bug || env->fix_transparent_white_on_fog;
}

// A sorted face of this type is drawn through the exe's additive case: type 2,
// or a type FLEP's blending patch sends there.
bool DrawtypeUsesAdditiveCase(int32_t drawtype) {
	return NGFlepDrawtypeIsAdditiveClass(drawtype);
}

int32_t DistCompare(const void* a, const void* b) {
	FOGBULB_STRUCT* bulbA;
	FOGBULB_STRUCT* bulbB;
	FVECTOR dA;
	FVECTOR dB;

	bulbA = (FOGBULB_STRUCT*)a;
	bulbB = (FOGBULB_STRUCT*)b;
	dA.x = bulbA->WorldPos.x - camera.pos.x;
	dA.y = bulbA->WorldPos.y - camera.pos.y;
	dA.z = bulbA->WorldPos.z - camera.pos.z;
	dB.x = bulbB->WorldPos.x - camera.pos.x;
	dB.y = bulbB->WorldPos.y - camera.pos.y;
	dB.z = bulbB->WorldPos.z - camera.pos.z;
	bulbA->dist = SQUARE(dA.x) + SQUARE(dA.y) + SQUARE(dA.z);
	bulbB->dist = SQUARE(dB.x) + SQUARE(dB.y) + SQUARE(dB.z);

	if (bulbA->dist > bulbB->dist)
		return 1;

	if (bulbA->dist < bulbB->dist)
		return -1;

	return 0;
}

void InitialiseFogBulbs() {
	FOGBULB_STRUCT* FogBulb;

	NumActiveFogBulbs = 0;
	NumFogBulbsInRange = 0;
	qsort(&FogBulbs, NumLevelFogBulbs, sizeof(FOGBULB_STRUCT), DistCompare);

	for (int32_t i = 0; i < NumLevelFogBulbs; i++) {
		FogBulb = &FogBulbs[i];
		CreateFogPos(FogBulb);

		if (FogBulb->inRange) {
			ActiveFogBulbs[NumActiveFogBulbs] = FogBulb;
			NumActiveFogBulbs++;

			if (NumActiveFogBulbs >= MAXIMUM_ACTIVE_FOGBULBS)
				return;
		}
	}
}

void OmniEffect(GFXTLVERTEX* v) {
	FOGBULB_STRUCT* FogBulb;
	FVECTOR pos;
	FVECTOR dP;
	FVECTOR dV;
	float val, val2;
	int32_t r, g, b, lVal;

	for (int32_t i = 0; i < MAXIMUM_ACTIVE_FXBULBS; i++) {
		FogBulb = &FXFogBulbs[i];

		if (FogBulb->active && FogBulb->inRange) {
			pos.x = v->tu;
			pos.y = v->tv;
			pos.z = v->sz;

			if (FogBulb->pos.z < pos.z) {
				pos.x *= FogBulb->dist * (1 / v->sz);
				pos.y *= FogBulb->dist * (1 / v->sz);
				pos.z *= FogBulb->dist * (1 / v->sz);
			}

			dP.x = pos.x - FogBulb->pos.x;
			dP.y = pos.y - FogBulb->pos.y;
			dP.z = pos.z - FogBulb->pos.z;
			dV.x = FogBulb->vec.x - FogBulb->pos.x;
			dV.y = FogBulb->vec.y - FogBulb->pos.y;
			dV.z = FogBulb->vec.z - FogBulb->pos.z;
			val = SQUARE(dV.x) + SQUARE(dV.y) + SQUARE(dV.z);

			if (val) {
				val2 = (dP.x * dV.x + dP.y * dV.y + dP.z * dV.z) / val;

				if (val2 >= -1) {
					if (val2 > 0) {
						dP.x -= val2 * dV.x;
						dP.y -= val2 * dV.y;
						dP.z -= val2 * dV.z;
					}

					val = SQUARE(dP.x) + SQUARE(dP.y) + SQUARE(dP.z);

					if (val && val < FogBulb->sqrad) {
						val *= FogBulb->inv_sqrad * FogBulb->density;
						lVal = (int32_t)val;
						r = CLRR(v->specular) + (((FogBulb->density - lVal) * FogBulb->r) >> 8);
						g = CLRG(v->specular) + (((FogBulb->density - lVal) * FogBulb->g) >> 8);
						b = CLRB(v->specular) + (((FogBulb->density - lVal) * FogBulb->b) >> 8);

						if (r > 255)
							r = 255;

						if (g > 255)
							g = 255;

						if (b > 255)
							b = 255;

						v->specular = b | v->specular & 0xFF000000 | ((g | ((r | (r << 8)) << 8)) << 8);
					}
				}
			}
		}
	}
}

// A face that skips OmniFog (DrawtypeSkipsVolumetricFog: type 2, type 5, FLEP's
// no-fog blend types) in volumetric mode. The exe leaves Direct3D's vertex fog
// on such a face, towards the fog colour: a black fog colour fades it like the
// scene around it, a coloured one makes an additive face ADD the colour - the
// error Troye's GENERAL_FIXES "fix fog on semitransparents" removed by forcing
// the fog alpha to 255. Since log 903 faded the scene to black at distance,
// that left such a face (distant water, a glow) bright where everything around
// it had faded. The port's ruling (log 905): fade it to black like
// the rest - OmniFog's fade alone, without the fog bulbs or OmniEffect, and
// with the face's own colour alpha kept. T4P_DEBUG_VOLUMETRIC_FOG_LEGACY=1
// keeps the old "no fog at all" for an A/B. `unfogged`: TRNG's fog switch is on
// and the face is drawn through the additive case (TransparentFacesUnfogged,
// log 943) - the original draws it with no fog, so it is not faded either.
static void VolumetricFadeOnly(GFXTLVERTEX* v, bool unfogged) {
	int32_t s, r, g, b;

	if (!unfogged && !InventoryActive && nPolyType != 6 && !(gfLevelFlags & GF_TRAIN) &&
	    !get_game_mod_level_environment_info(gfCurrentLevel)->force_train_fog && !T4P_GETENV("T4P_DEBUG_VOLUMETRIC_FOG_LEGACY")) {
		s = (v->specular & 0xFF000000) >> 24;

		if (s != 255) {
			r = (CLRR(v->color) * s) >> 8;
			g = (CLRG(v->color) * s) >> 8;
			b = (CLRB(v->color) * s) >> 8;
			v->color = (v->color & 0xFF000000) | RGBONLY(r, g, b);
		}
	}

	v->specular |= 0xFF000000;
}

void OmniFog(GFXTLVERTEX* v, bool multi_colour_fog) {
	FOGBULB_STRUCT* FogBulb;
	FVECTOR pos;
	FVECTOR dP;
	FVECTOR dV;
	float val, val2;
	int32_t s, r, g, b, lVal;

	if (InventoryActive || nPolyType == 6 || gfLevelFlags & GF_TRAIN)
		return;

	s = (v->specular & 0xFF000000) >> 24;

	if (!get_game_mod_level_environment_info(gfCurrentLevel)->force_train_fog && s != 255) {
		v->specular |= 0xFF000000;
		r = (CLRR(v->color) * s) >> 8;
		g = (CLRG(v->color) * s) >> 8;
		b = (CLRB(v->color) * s) >> 8;
		// The colour's own alpha is kept (exe 0x47FFA5: `and edx, 0FF0000FFh` carries it through); only the fog byte
		// becomes 255. Upstream's decomp wrote 255 here, which drew every translucent object opaque wherever the
		// volumetric fog reached it - Lara's look fade and TRNG's transparency of her, a body fading away (log 1132).
		v->color = (v->color & 0xFF000000) | RGBONLY(r, g, b);

		if (!(v->color & 0xFFFFFF))
			return;
	}

	OmniEffect(v);

	if (NumFogBulbsInRange && NumActiveFogBulbs) {
		for (int32_t i = 0; i < NumActiveFogBulbs; i++) {
			FogBulb = ActiveFogBulbs[i];

			if (FogBulb->inRange) {
				pos.x = v->tu;
				pos.y = v->tv;
				pos.z = v->sz;

				if (FogBulb->pos.z < pos.z) {
					pos.x *= FogBulb->dist * (1 / v->sz);
					pos.y *= FogBulb->dist * (1 / v->sz);
					pos.z *= FogBulb->dist * (1 / v->sz);
				}

				dP.x = pos.x - FogBulb->pos.x;
				dP.y = pos.y - FogBulb->pos.y;
				dP.z = pos.z - FogBulb->pos.z;
				dV.x = FogBulb->vec.x - FogBulb->pos.x;
				dV.y = FogBulb->vec.y - FogBulb->pos.y;
				dV.z = FogBulb->vec.z - FogBulb->pos.z;
				val = SQUARE(dV.x) + SQUARE(dV.y) + SQUARE(dV.z);

				if (val) {
					val2 = (dP.x * dV.x + dP.y * dV.y + dP.z * dV.z) / val;

					if (val2 >= -1) {
						if (val2 > 0) {
							dP.x -= val2 * dV.x;
							dP.y -= val2 * dV.y;
							dP.z -= val2 * dV.z;
						}

						val = SQUARE(dP.x) + SQUARE(dP.y) + SQUARE(dP.z);

						if (val && val < FogBulb->sqrad) {
							if (multi_colour_fog) {
								int32_t density = (int32_t)((FogBulb->density >> 4) * (FogBulb->rad / (8192.0f)));

								val *= FogBulb->inv_sqrad * density;
								lVal = (int32_t)val;

								float fade = (v->sz / FogBulb->rad);
								if (fade > 1.0f)
									fade = 1.0f;

								r = int32_t(CLRR(v->specular) + (((density - lVal) * FogBulb->r) >> 8) * fade);
								g = int32_t(CLRG(v->specular) + (((density - lVal) * FogBulb->g) >> 8) * fade);
								b = int32_t(CLRB(v->specular) + (((density - lVal) * FogBulb->b) >> 8) * fade);

								if (r > 255)
									r = 255;

								if (g > 255)
									g = 255;

								if (b > 255)
									b = 255;

								v->specular = b | v->specular & 0xFF000000 | ((g | ((r | (r << 8)) << 8)) << 8);
							} else {
								val *= FogBulb->inv_sqrad * FogBulb->density;
								lVal = (int32_t)val + (v->specular >> 24) - FogBulb->density;

								if (lVal < 0)
									lVal = 0;

								v->specular = (lVal << 24) | v->specular & 0xFFFFFF;
							}
						}
					}
				}
			}
		}
	}
}

bool t4p_fogged_faces = false;

// T4P_DEBUG_SPRITE_FOG=1: once a second, the faces of that frame that shine through the
// distance fog although it reaches them - count per drawtype, and the largest share of
// fog colour one of them would have (what builds before log 1040 drew).
static void SpriteFogTrace(const GFXTLVERTEX* v, int32_t drawtype) {
	static int32_t count[16];
	static float worst[16];
	static uint32_t frame;

	if (GlobalCounter != frame) {
		if (GlobalCounter % 30 == 0) {
			fprintf(stderr, "SPRITE_FOG: gc=%u level=%d volumetric=%d fog %.1f..%.1f blocks |", frame, gfCurrentLevel, (int32_t)IsVolumetric(),
			        double(LevelFogStart / 1024.0F), double(LevelFogEnd / 1024.0F));
			for (int32_t i = 0; i < 16; i++) {
				if (count[i])
					fprintf(stderr, " type %d: %d (%.0f %%)", i, count[i], double(worst[i] * 100.0F));
			}
			fprintf(stderr, "\n");
			fflush(stderr);
		}
		frame = GlobalCounter;
		memset(count, 0, sizeof(count));
		memset(worst, 0, sizeof(worst));
	}

	const float z = f_mpersp / (v->rhw / f_moneopersp);
	const float share = LevelFogEnd > LevelFogStart ? (z - LevelFogStart) / (LevelFogEnd - LevelFogStart) : 0.0F;
	if (share <= 0.01F || z < f_mznear + 64.0F || drawtype < 0 || drawtype > 15)
		return;
	count[drawtype]++;
	worst[drawtype] = (std::max)(worst[drawtype], (std::min)(share, 1.0F));
}

// The polytype word of a sorted face (polyinsert.h).
static int16_t SortPolytype(const GFXTLVERTEX* v, int32_t drawtype) {
	static const bool trace = T4P_GETENV("T4P_DEBUG_SPRITE_FOG") != NULL;
	if (trace && !t4p_fogged_faces)
		SpriteFogTrace(v, drawtype);

	return int16_t(nPolyType | (t4p_fogged_faces ? SORT_POLYTYPE_FOGGED : 0));
}

void AddTriClippedSorted(GFXTLVERTEX* v, int16_t v0, int16_t v1, int16_t v2, TEXTURESTRUCT* tex, int32_t double_sided) {
	GFXTLBUMPVERTEX* p;
	GFXTLVERTEX* pV;
	SORTLIST* sl;
	TEXTURESTRUCT tex2;
	int16_t* c;
	float z;
	int32_t colBak[3];
	int32_t specBak[3];
	int32_t num;
	int16_t swap;
	bool clip, clipZ;

	c = clipflags;
	clipZ = 0;
	clip = 1;
	sl = 0;

	// TEMP DEBUG (dangling-crate cut repro): per-tri verdict for one armed
	// static mesh (also fires for the tri halves of partially-clipped quads).
	if (g_t4p_dbg_dump_static_faces) {
		float dsxmin = v[v0].sx, dsxmax = v[v0].sx, dsymin = v[v0].sy, dsymax = v[v0].sy;
		const int16_t idx[2] = { v1, v2 };
		for (int32_t k = 0; k < 2; k++) {
			if (v[idx[k]].sx < dsxmin) dsxmin = v[idx[k]].sx;
			if (v[idx[k]].sx > dsxmax) dsxmax = v[idx[k]].sx;
			if (v[idx[k]].sy < dsymin) dsymin = v[idx[k]].sy;
			if (v[idx[k]].sy > dsymax) dsymax = v[idx[k]].sy;
		}
		const char* branch;
		if (c[v0] & c[v1] & c[v2])
			branch = "REJECT";
		else if ((c[v0] | c[v1] | c[v2]) & 0x8000)
			branch = "NEARCLIP";
		else if (c[v0] | c[v1] | c[v2])
			branch = "CLIP";
		else
			branch = "PLAIN";
		if (t4p_dbg_face_in_box(dsxmin, dsxmax, dsymin, dsymax)) {
			fprintf(stderr, "FACET[%d]: %s c=(%d,%d,%d) sx=[%.0f,%.0f] sy=[%.0f,%.0f] backface=%d\n",
			        g_t4p_dbg_dump_static_faces, branch, c[v0], c[v1], c[v2],
			        (double)dsxmin, (double)dsxmax, (double)dsymin, (double)dsymax,
			        (int32_t)(IsVisible(&v[v0], &v[v1], &v[v2]) ? 1 : 0));
			fflush(stderr);
		}
	}

	if (c[v0] & c[v1] & c[v2])
		return;

	if ((c[v0] | c[v1] | c[v2]) & 0x8000) {
		if (!visible_zclip(&v[v0], &v[v1], &v[v2])) {
			if (!double_sided)
				return;

			swap = v1;
			v1 = v2;
			v2 = swap;

			if (!visible_zclip(&v[v0], &v[v1], &v[v2]))
				return;

			tex2.drawtype = tex->drawtype;
			tex2.flag = tex->flag;
			tex2.tpage = tex->tpage;
			tex2.u1 = tex->u1;
			tex2.v1 = tex->v1;
			tex2.u2 = tex->u3;
			tex2.v2 = tex->v3;
			tex2.u3 = tex->u2;
			tex2.v3 = tex->v2;
			tex = &tex2;
		}

		clipZ = 1;
		p = zClipperBuffer;
	} else {
		if (IsVisible(&v[v0], &v[v1], &v[v2])) {
			if (!double_sided)
				return;

			swap = v1;
			v1 = v2;
			v2 = swap;

			tex2.drawtype = tex->drawtype;
			tex2.flag = tex->flag;
			tex2.tpage = tex->tpage;
			tex2.u1 = tex->u1;
			tex2.v1 = tex->v1;
			tex2.u2 = tex->u3;
			tex2.v2 = tex->v3;
			tex2.u3 = tex->u2;
			tex2.v3 = tex->v2;
			tex = &tex2;
		}

		if (c[v0] | c[v1] | c[v2])
			p = XYUVClipperBuffer;
		else {
			clip = 0;
			p = (GFXTLBUMPVERTEX*)(sizeof(SORTLIST) + pSortBuffer);
			sl = (SORTLIST*)pSortBuffer;
			sl->tpage = tex->tpage;
			sl->drawtype = tex->drawtype;
			sl->nVtx = 3;
			sl->polytype = SortPolytype(&v[v0], tex->drawtype);
			pSortBuffer += sl->nVtx * sizeof(GFXTLBUMPVERTEX) + sizeof(SORTLIST);
			*pSortList = sl;
			pSortList++;
		}
	}

	z = 0;
	colBak[0] = v[v0].color;
	colBak[1] = v[v1].color;
	colBak[2] = v[v2].color;
	specBak[0] = v[v0].specular;
	specBak[1] = v[v1].specular;
	specBak[2] = v[v2].specular;

	if (IsVolumetric()) {
		if (!DrawtypeSkipsVolumetricFog(tex->drawtype)) {
			OmniFog(&v[v0], using_multi_color_fog_bulbs);
			OmniFog(&v[v1], using_multi_color_fog_bulbs);
			OmniFog(&v[v2], using_multi_color_fog_bulbs);
		} else {
			const bool unfogged = TransparentFacesUnfogged() && DrawtypeUsesAdditiveCase(tex->drawtype);
			VolumetricFadeOnly(&v[v0], unfogged);
			VolumetricFadeOnly(&v[v1], unfogged);
			VolumetricFadeOnly(&v[v2], unfogged);
		}
	}

	pV = &v[v0];
	p->sx = pV->sx;
	p->sy = pV->sy;
	p->sz = pV->sz;
	p->rhw = pV->rhw;
	p->color = pV->color;
	p->specular = pV->specular;
	p->tu = tex->u1;
	p->tv = tex->v1;
	p->tx = pV->tu;
	p->ty = pV->tv;

	if (nPolyType)
		z += pV->sz;
	else if (pV->sz > z)
		z = pV->sz;

	pV = &v[v1];
	p[1].sx = pV->sx;
	p[1].sy = pV->sy;
	p[1].sz = pV->sz;
	p[1].rhw = pV->rhw;
	p[1].color = pV->color;
	p[1].specular = pV->specular;
	p[1].tu = tex->u2;
	p[1].tv = tex->v2;
	p[1].tx = pV->tu;
	p[1].ty = pV->tv;

	if (nPolyType)
		z += pV->sz;
	else if (pV->sz > z)
		z = pV->sz;

	pV = &v[v2];
	p[2].sx = pV->sx;
	p[2].sy = pV->sy;
	p[2].sz = pV->sz;
	p[2].rhw = pV->rhw;
	p[2].color = pV->color;
	p[2].specular = pV->specular;
	p[2].tu = tex->u3;
	p[2].tv = tex->v3;
	p[2].tx = pV->tu;
	p[2].ty = pV->tv;

	if (nPolyType)
		z += pV->sz;
	else if (pV->sz > z)
		z = pV->sz;

	if (clip) {
		num = 3;

		if (clipZ) {
			num = ZClipper(3, zClipperBuffer, XYUVClipperBuffer);

			if (!num) {
				v[v0].color = colBak[0];
				v[v1].color = colBak[1];
				v[v2].color = colBak[2];
				v[v0].specular = specBak[0];
				v[v1].specular = specBak[1];
				v[v2].specular = specBak[2];
				return;
			}
		} else {
			p = XYUVClipperBuffer;

			for (int32_t i = 0; i < 3; i++, p++) {
				p->tu *= p->rhw;
				p->tv *= p->rhw;
			}
		}

		num = XYUVGClipper(num, XYUVClipperBuffer);

		if (num) {
			p = (GFXTLBUMPVERTEX*)(sizeof(SORTLIST) + pSortBuffer);
			sl = (SORTLIST*)pSortBuffer;
			sl->drawtype = tex->drawtype;
			sl->nVtx = int16_t(3 * num - 6);

			if (nPolyType)
				sl->zVal = z * 0.333333F;
			else
				sl->zVal = z;

			sl->tpage = tex->tpage;
			sl->polytype = SortPolytype(&v[v0], tex->drawtype);
			pSortBuffer += sl->nVtx * sizeof(GFXTLBUMPVERTEX) + sizeof(SORTLIST);
			*pSortList = sl;
			pSortList++;
			SortCount++;
			AddClippedPoly(p, num, XYUVClipperBuffer, tex);
		}
	} else {
		p->sz = f_a - f_boo * p->rhw;
		p[1].sz = f_a - f_boo * p[1].rhw;
		p[2].sz = f_a - f_boo * p[2].rhw;

		if (nPolyType)
			sl->zVal = z * 0.333333F;
		else
			sl->zVal = z;

		SortCount++;
		nPolys++;
	}

	v[v0].color = colBak[0];
	v[v1].color = colBak[1];
	v[v2].color = colBak[2];
	v[v0].specular = specBak[0];
	v[v1].specular = specBak[1];
	v[v2].specular = specBak[2];
}

void AddQuadClippedSorted(GFXTLVERTEX* v, int16_t v0, int16_t v1, int16_t v2, int16_t v3, TEXTURESTRUCT* tex, int32_t double_sided) {
	GFXTLBUMPVERTEX* p;
	GFXTLVERTEX* pV;
	SORTLIST* sl;
	TEXTURESTRUCT tex2;
	int16_t* c;
	float z;
	int32_t colBak[4];
	int32_t specBak[4];
	int16_t swap;

	c = clipflags;

	// TEMP DEBUG (dangling-crate cut repro): per-quad verdict for one armed
	// static mesh - outcodes, screen extent, and which branch takes the face.
	if (g_t4p_dbg_dump_static_faces) {
		float dsxmin = v[v0].sx, dsxmax = v[v0].sx, dsymin = v[v0].sy, dsymax = v[v0].sy;
		const int16_t idx[3] = { v1, v2, v3 };
		for (int32_t k = 0; k < 3; k++) {
			if (v[idx[k]].sx < dsxmin) dsxmin = v[idx[k]].sx;
			if (v[idx[k]].sx > dsxmax) dsxmax = v[idx[k]].sx;
			if (v[idx[k]].sy < dsymin) dsymin = v[idx[k]].sy;
			if (v[idx[k]].sy > dsymax) dsymax = v[idx[k]].sy;
		}
		const char* branch;
		if (c[v0] & c[v1] & c[v2] & c[v3])
			branch = "REJECT";
		else if ((c[v0] | c[v1] | c[v2] | c[v3]) & 0x8000)
			branch = "NEARCLIP";
		else if (c[v0] | c[v1] | c[v2] | c[v3])
			branch = "CLIP";
		else
			branch = "PLAIN";
		if (t4p_dbg_face_in_box(dsxmin, dsxmax, dsymin, dsymax)) {
			fprintf(stderr, "FACEQS[%d]: %s c=(%d,%d,%d,%d) sx=[%.0f,%.0f] sy=[%.0f,%.0f] backface=%d\n",
			        g_t4p_dbg_dump_static_faces, branch, c[v0], c[v1], c[v2], c[v3],
			        (double)dsxmin, (double)dsxmax, (double)dsymin, (double)dsymax,
			        (int32_t)(IsVisible(&v[v0], &v[v1], &v[v2]) ? 1 : 0));
			fflush(stderr);
		}
	}

	if (c[v0] & c[v1] & c[v2] & c[v3])
		return;

	if ((c[v0] | c[v1] | c[v2] | c[v3]) & 0x8000) {
		AddTriClippedSorted(v, v0, v1, v2, tex, double_sided);
		tex2.drawtype = tex->drawtype;
		tex2.flag = tex->flag;
		tex2.tpage = tex->tpage;
		tex2.u1 = tex->u1;
		tex2.v1 = tex->v1;
		tex2.u2 = tex->u3;
		tex2.v2 = tex->v3;
		tex2.u3 = tex->u4;
		tex2.v3 = tex->v4;
		AddTriClippedSorted(v, v0, v2, v3, &tex2, double_sided);
		return;
	}

	if (IsVisible(&v[v0], &v[v1], &v[v2])) {
		if (!double_sided)
			return;

		swap = v0;
		v0 = v2;
		v2 = swap;
		tex2.drawtype = tex->drawtype;
		tex2.flag = tex->flag;
		tex2.tpage = tex->tpage;
		tex2.u1 = tex->u3;
		tex2.v1 = tex->v3;
		tex2.u2 = tex->u2;
		tex2.v2 = tex->v2;
		tex2.u3 = tex->u1;
		tex2.v3 = tex->v1;
		tex2.u4 = tex->u4;
		tex2.v4 = tex->v4;
		tex = &tex2;
	}

	if (c[v0] | c[v1] | c[v2] | c[v3]) {
		AddTriClippedSorted(v, v0, v1, v2, tex, double_sided);
		tex2.drawtype = tex->drawtype;
		tex2.flag = tex->flag;
		tex2.tpage = tex->tpage;
		tex2.u1 = tex->u1;
		tex2.v1 = tex->v1;
		tex2.u2 = tex->u3;
		tex2.v2 = tex->v3;
		tex2.u3 = tex->u4;
		tex2.v3 = tex->v4;
		AddTriClippedSorted(v, v0, v2, v3, &tex2, double_sided);
		return;
	}

	p = (GFXTLBUMPVERTEX*)(sizeof(SORTLIST) + pSortBuffer);
	sl = (SORTLIST*)pSortBuffer;
	sl->drawtype = tex->drawtype;
	sl->tpage = tex->tpage;
	sl->nVtx = 6;
	sl->polytype = SortPolytype(&v[v0], tex->drawtype);
	pSortBuffer += sl->nVtx * sizeof(GFXTLBUMPVERTEX) + sizeof(SORTLIST);
	*pSortList = sl;
	pSortList++;
	SortCount++;
	z = 0;
	colBak[0] = v[v0].color;
	colBak[1] = v[v1].color;
	colBak[2] = v[v2].color;
	colBak[3] = v[v3].color;
	specBak[0] = v[v0].specular;
	specBak[1] = v[v1].specular;
	specBak[2] = v[v2].specular;
	specBak[3] = v[v3].specular;

	if (IsVolumetric()) {
		if (!DrawtypeSkipsVolumetricFog(tex->drawtype)) {
			OmniFog(&v[v0], using_multi_color_fog_bulbs);
			OmniFog(&v[v1], using_multi_color_fog_bulbs);
			OmniFog(&v[v2], using_multi_color_fog_bulbs);
			OmniFog(&v[v3], using_multi_color_fog_bulbs);
		} else {
			const bool unfogged = TransparentFacesUnfogged() && DrawtypeUsesAdditiveCase(tex->drawtype);
			VolumetricFadeOnly(&v[v0], unfogged);
			VolumetricFadeOnly(&v[v1], unfogged);
			VolumetricFadeOnly(&v[v2], unfogged);
			VolumetricFadeOnly(&v[v3], unfogged);
		}
	}

	pV = &v[v0];
	p->sx = pV->sx;
	p->sy = pV->sy;
	p->sz = f_a - f_boo * pV->rhw;
	p->rhw = pV->rhw;
	p->color = pV->color;
	p->specular = pV->specular;
	p->tu = tex->u1;
	p->tv = tex->v1;

	if (nPolyType)
		z += pV->sz;
	else if (pV->sz > z)
		z = pV->sz;

	p[3].sx = p->sx;
	p[3].sy = p->sy;
	p[3].sz = p->sz;
	p[3].rhw = p->rhw;
	p[3].color = p->color;
	p[3].specular = p->specular;
	p[3].tu = p->tu;
	p[3].tv = p->tv;

	pV = &v[v1];
	p[1].sx = pV->sx;
	p[1].sy = pV->sy;
	p[1].sz = f_a - f_boo * pV->rhw;
	p[1].rhw = pV->rhw;
	p[1].color = pV->color;
	p[1].specular = pV->specular;
	p[1].tu = tex->u2;
	p[1].tv = tex->v2;

	if (nPolyType)
		z += pV->sz;
	else if (pV->sz > z)
		z = pV->sz;

	pV = &v[v2];
	p[2].sx = pV->sx;
	p[2].sy = pV->sy;
	p[2].sz = f_a - f_boo * pV->rhw;
	p[2].rhw = pV->rhw;
	p[2].color = pV->color;
	p[2].specular = pV->specular;
	p[2].tu = tex->u3;
	p[2].tv = tex->v3;

	if (nPolyType)
		z += pV->sz;
	else if (pV->sz > z)
		z = pV->sz;

	p[4].sx = p[2].sx;
	p[4].sy = p[2].sy;
	p[4].sz = p[2].sz;
	p[4].rhw = p[2].rhw;
	p[4].color = p[2].color;
	p[4].specular = p[2].specular;
	p[4].tu = p[2].tu;
	p[4].tv = p[2].tv;

	pV = &v[v3];
	p[5].sx = pV->sx;
	p[5].sy = pV->sy;
	p[5].sz = f_a - f_boo * pV->rhw;
	p[5].rhw = pV->rhw;
	p[5].color = pV->color;
	p[5].specular = pV->specular;
	p[5].tu = tex->u4;
	p[5].tv = tex->v4;

	if (nPolyType)
		z += pV->sz;
	else if (pV->sz > z)
		z = pV->sz;

	if (nPolyType)
		z *= 0.25F;

	sl->zVal = z;
	nPolys += 2;
	v[v0].color = colBak[0];
	v[v1].color = colBak[1];
	v[v2].color = colBak[2];
	v[v3].color = colBak[3];
	v[v0].specular = specBak[0];
	v[v1].specular = specBak[1];
	v[v2].specular = specBak[2];
	v[v3].specular = specBak[3];
}

void AddLineClippedSorted(GFXTLVERTEX* v0, GFXTLVERTEX* v1, int16_t drawtype) {
	GFXTLBUMPVERTEX* v;
	SORTLIST* sl;

	v = (GFXTLBUMPVERTEX*)(sizeof(SORTLIST) + pSortBuffer);
	sl = (SORTLIST*)pSortBuffer;
	sl->tpage = 0;
	sl->drawtype = drawtype;
	sl->nVtx = 2;
	sl->polytype = SortPolytype(v0, drawtype);
	pSortBuffer += sl->nVtx * sizeof(GFXTLBUMPVERTEX) + sizeof(SORTLIST);
	*pSortList = sl;
	pSortList++;
	sl->zVal = v0->sz;
	SortCount++;
	v->sx = v0->sx;
	v->sy = v0->sy;
	v->sz = f_a - f_boo * v0->rhw;
	v->rhw = v0->rhw;
	v->color = v0->color;
	v->specular = v0->specular;
	v[1].sx = v1->sx;
	v[1].sy = v1->sy;
	v[1].sz = f_a - f_boo * v1->rhw;
	v[1].rhw = v1->rhw;
	v[1].color = v1->color;
	v[1].specular = v1->specular;
}

void InitialiseSortList() {
	pSortBuffer = SortBuffer;
	pSortList = SortList;
	SortCount = 0;
}

// Entries taken out of the list for a later flush of their own: the title's menu and texts,
// which lie over the author's title picture (log 1214). A record is its header and its vertices.
static std::vector<char> held_sort_records;

void CopySortList(int32_t first, std::vector<char>* records) {
	for (int32_t i = first < 0 ? 0 : first; i < SortCount; i++) {
		const char* record = (const char*)SortList[i];
		records->insert(records->end(), record, record + sizeof(SORTLIST) + SortList[i]->nVtx * sizeof(GFXTLBUMPVERTEX));
	}
}

void CutSortList(int32_t first) {
	if (first < 0)
		first = 0;

	if (first < SortCount) {
		SortCount = first;
		pSortList = &SortList[first];
	}
}

void AddSortRecords(const std::vector<char>& records) {
	for (size_t at = 0; at < records.size();) {
		const SORTLIST* record = (const SORTLIST*)&records[at];
		const size_t size = sizeof(SORTLIST) + record->nVtx * sizeof(GFXTLBUMPVERTEX);
		if (SortCount >= MAXIMUM_SORT_LIST_SIZE || pSortBuffer + size > SortBuffer + sizeof(SortBuffer))
			break;

		memcpy(pSortBuffer, record, size);
		*pSortList++ = (SORTLIST*)pSortBuffer;
		pSortBuffer += size;
		SortCount++;
		at += size;
	}
}

void HoldBackSortList(int32_t first) {
	CopySortList(first, &held_sort_records);
	CutSortList(first);
}

void AddHeldSortList() {
	AddSortRecords(held_sort_records);
	held_sort_records.clear();
}

// An upright quad (a picture, a letter) cut at `low` / `high` along one axis, its texture with it.
static void CutQuadAtEdges(GFXTLBUMPVERTEX* v, int32_t count, GFXVALUE GFXTLBUMPVERTEX::*pos, GFXVALUE GFXTLBUMPVERTEX::*tex, float low, float high) {
	int32_t a = 0, b = 0;
	for (int32_t i = 1; i < count; i++) {
		if (v[i].*pos < v[a].*pos) a = i;
		if (v[i].*pos > v[b].*pos) b = i;
	}

	const float p0 = v[a].*pos, p1 = v[b].*pos, t0 = v[a].*tex, t1 = v[b].*tex;
	if (p1 <= p0 || (p0 >= low && p1 <= high))
		return;

	for (int32_t i = 0; i < count; i++) {
		if (v[i].*pos != p0 && v[i].*pos != p1)
			return;
	}

	for (int32_t i = 0; i < count; i++) {
		const float p = v[i].*pos < low ? low : v[i].*pos > high ? high : v[i].*pos;
		v[i].*pos = p;
		v[i].*tex = t0 + (p - p0) * (t1 - t0) / (p1 - p0);
	}
}

void FitSortListInRect(int32_t first, int32_t x, int32_t y, int32_t w, int32_t h) {
	const float left = (float)phd_winxmin, top = (float)phd_winymin;
	const float right = float(phd_winxmax + 1), bottom = float(phd_winymax + 1);
	const float sx = (float)w / (right - left), sy = (float)h / (bottom - top);

	for (int32_t i = first < 0 ? 0 : first; i < SortCount; i++) {
		GFXTLBUMPVERTEX* v = (GFXTLBUMPVERTEX*)(SortList[i] + 1);
		if (SortList[i]->nVtx == 6) {
			CutQuadAtEdges(v, 6, &GFXTLBUMPVERTEX::sx, &GFXTLBUMPVERTEX::tu, left, right);
			CutQuadAtEdges(v, 6, &GFXTLBUMPVERTEX::sy, &GFXTLBUMPVERTEX::tv, top, bottom);
		}
		for (int32_t k = 0; k < SortList[i]->nVtx; k++) {
			v[k].sx = (float)x + (v[k].sx - left) * sx;
			v[k].sy = (float)y + (v[k].sy - top) * sy;
		}
	}
}

void DoSort(int32_t left, int32_t right, SORTLIST** list) {
	SORTLIST* swap;
	float z;
	int32_t l, r;

	l = left;
	r = right;
	z = list[(left + right) / 2]->zVal;

	do {
		while (l < right && list[l]->zVal > z)
			l++;

		while (r > left && list[r]->zVal < z)
			r--;

		if (l <= r) {
			swap = list[l];
			list[l] = list[r];
			list[r] = swap;
			l++;
			r--;
		}

	} while (l <= r);

	if (r > left)
		DoSort(left, r, list);

	if (l < right)
		DoSort(l, right, list);
}

void SortPolyList(int32_t count, SORTLIST** list) {
	if (!count)
		return;

	for (int32_t i = 0; i < count; i++)
		list[i]->zVal -= (float)i * 0.1F;

	DoSort(0, count - 1, list);
}

void mD3DTransform(FVECTOR* vec, GFXMATRIX* mx) {
	float x, y, z;

	x = vec->x * mx->_11 + mx->_21 * vec->y + mx->_31 * vec->z;
	y = vec->x * mx->_12 + mx->_22 * vec->y + mx->_32 * vec->z;
	z = vec->x * mx->_13 + mx->_23 * vec->y + mx->_33 * vec->z;
	vec->x = x;
	vec->y = y;
	vec->z = z;
}

void AddClippedPoly(GFXTLBUMPVERTEX* dest, int32_t nPoints, GFXTLBUMPVERTEX* v, TEXTURESTRUCT* pTex) {
	GFXTLBUMPVERTEX* p;
	float z;

	p = dest;

	for (int32_t i = 0; i < 3; i++, v++, p++) {
		p->sx = v->sx;
		p->sy = v->sy;
		p->sz = f_a - f_boo * v->rhw;
		p->rhw = v->rhw;
		p->color = v->color;
		p->specular = v->specular;
		z = 1.0F / v->rhw;
		p->tu = z * v->tu;
		p->tv = z * v->tv;
	}

	nPoints -= 3;
	nClippedPolys++;
	v--;

	for (int32_t i = nPoints; i > 0; i--) {
		v++;
		p->sx = dest->sx;
		p->sy = dest->sy;
		p->sz = dest->sz;
		p->rhw = dest->rhw;
		p->color = dest->color;
		p->specular = dest->specular;
		p->tu = dest->tu;
		p->tv = dest->tv;
		p++;

		p->sx = p[-2].sx;
		p->sy = p[-2].sy;
		p->sz = p[-2].sz;
		p->rhw = p[-2].rhw;
		p->color = p[-2].color;
		p->specular = p[-2].specular;
		p->tu = p[-2].tu;
		p->tv = p[-2].tv;
		p++;

		p->sx = v->sx;
		p->sy = v->sy;
		p->sz = f_a - f_boo * v->rhw;
		p->rhw = v->rhw;
		p->color = v->color;
		p->specular = v->specular;
		z = 1.0F / v->rhw;
		p->tu = z * v->tu;
		p->tv = z * v->tv;
		p++;

		nClippedPolys++;
	}
}

void AddTriClippedZBuffer(GFXTLVERTEX* v, int16_t v0, int16_t v1, int16_t v2, TEXTURESTRUCT* tex, int32_t double_sided) {
	GFXTLVERTEX* vtx;
	GFXTLBUMPVERTEX* p;
	GFXTLBUMPVERTEX* bp;
	TEXTURESTRUCT tex2;
	int32_t* nVtx;
	int16_t* c;
	int32_t colBak[3];
	int32_t specBak[3];
	int32_t nPoints;
	int16_t swap;
	bool clip, clipZ;

	c = clipflags;
	clipZ = 0;

	// TEMP DEBUG (dangling-crate cut repro): per-tri verdict, see FACET above.
	if (g_t4p_dbg_dump_static_faces) {
		float dsxmin = v[v0].sx, dsxmax = v[v0].sx, dsymin = v[v0].sy, dsymax = v[v0].sy;
		const int16_t idx[2] = { v1, v2 };
		for (int32_t k = 0; k < 2; k++) {
			if (v[idx[k]].sx < dsxmin) dsxmin = v[idx[k]].sx;
			if (v[idx[k]].sx > dsxmax) dsxmax = v[idx[k]].sx;
			if (v[idx[k]].sy < dsymin) dsymin = v[idx[k]].sy;
			if (v[idx[k]].sy > dsymax) dsymax = v[idx[k]].sy;
		}
		const char* branch;
		if (c[v0] & c[v1] & c[v2])
			branch = "REJECT";
		else if ((c[v0] | c[v1] | c[v2]) < 0)
			branch = "NEARCLIP";
		else if (c[v0] | c[v1] | c[v2])
			branch = "CLIP";
		else
			branch = "PLAIN";
		if (t4p_dbg_face_in_box(dsxmin, dsxmax, dsymin, dsymax)) {
			fprintf(stderr, "FACETZ[%d]: %s c=(%d,%d,%d) sx=[%.0f,%.0f] sy=[%.0f,%.0f] backface=%d\n",
			        g_t4p_dbg_dump_static_faces, branch, c[v0], c[v1], c[v2],
			        (double)dsxmin, (double)dsxmax, (double)dsymin, (double)dsymax,
			        (int32_t)(IsVisible(&v[v0], &v[v1], &v[v2]) ? 1 : 0));
			fflush(stderr);
		}
	}

	if (c[v0] & c[v1] & c[v2])
		return;

	if ((c[v0] | c[v1] | c[v2]) < 0) {
		if (!visible_zclip(&v[v0], &v[v1], &v[v2])) {
			if (!double_sided)
				return;

			swap = v1;
			v1 = v2;
			v2 = swap;

			if (!visible_zclip(&v[v0], &v[v1], &v[v2]))
				return;

			tex2.drawtype = tex->drawtype;
			tex2.flag = tex->flag;
			tex2.tpage = tex->tpage;
			tex2.u1 = tex->u1;
			tex2.v1 = tex->v1;
			tex2.u2 = tex->u3;
			tex2.v2 = tex->v3;
			tex2.u3 = tex->u2;
			tex2.v3 = tex->v2;
			tex = &tex2;
		}

		clip = 1;
		clipZ = 1;
		p = zClipperBuffer;
	} else {
		if (IsVisible(&v[v0], &v[v1], &v[v2])) {
			if (!double_sided)
				return;

			swap = v1;
			v1 = v2;
			v2 = swap;
			tex2.drawtype = tex->drawtype;
			tex2.flag = tex->flag;
			tex2.tpage = tex->tpage;
			tex2.u1 = tex->u1;
			tex2.v1 = tex->v1;
			tex2.u2 = tex->u3;
			tex2.v2 = tex->v3;
			tex2.u3 = tex->u2;
			tex2.v3 = tex->v2;
			tex = &tex2;
		}

		if (c[v0] | c[v1] | c[v2]) {
			p = XYUVClipperBuffer;
			clip = 1;
		} else {
			clip = 0;
			FindBGFXBucket(tex->tpage, &p, &nVtx);
			*nVtx += 3;
		}
	}

	colBak[0] = v[v0].color;
	colBak[1] = v[v1].color;
	colBak[2] = v[v2].color;
	specBak[0] = v[v0].specular;
	specBak[1] = v[v1].specular;
	specBak[2] = v[v2].specular;

	if (IsVolumetric()) {
		OmniFog(&v[v0], using_multi_color_fog_bulbs);
		OmniFog(&v[v1], using_multi_color_fog_bulbs);
		OmniFog(&v[v2], using_multi_color_fog_bulbs);
	}

	bp = p;

	vtx = &v[v0];
	p->sx = vtx->sx;
	p->sy = vtx->sy;
	p->sz = vtx->sz;
	p->rhw = vtx->rhw;
	p->color = vtx->color;
	p->specular = vtx->specular;
	p->tx = vtx->tu;
	p->ty = vtx->tv;
	p->tu = tex->u1;
	p->tv = tex->v1;

	p++;
	vtx = &v[v1];
	p->sx = vtx->sx;
	p->sy = vtx->sy;
	p->sz = vtx->sz;
	p->rhw = vtx->rhw;
	p->color = vtx->color;
	p->specular = vtx->specular;
	p->tx = vtx->tu;
	p->ty = vtx->tv;
	p->tu = tex->u2;
	p->tv = tex->v2;

	p++;
	vtx = &v[v2];
	p->sx = vtx->sx;
	p->sy = vtx->sy;
	p->sz = vtx->sz;
	p->rhw = vtx->rhw;
	p->color = vtx->color;
	p->specular = vtx->specular;
	p->tx = vtx->tu;
	p->ty = vtx->tv;
	p->tu = tex->u3;
	p->tv = tex->v3;

	if (clip) {
		nPoints = 3;

		if (clipZ) {
			nPoints = ZClipper(3, zClipperBuffer, XYUVClipperBuffer);

			if (!nPoints) {
				v[v0].color = colBak[0];
				v[v1].color = colBak[1];
				v[v2].color = colBak[2];
				v[v0].specular = specBak[0];
				v[v1].specular = specBak[1];
				v[v2].specular = specBak[2];
				return;
			}
		} else {
			p = XYUVClipperBuffer;

			for (int32_t i = 0; i < 3; i++, p++) {
				p->tu *= p->rhw;
				p->tv *= p->rhw;
			}
		}

		nPoints = XYUVGClipper(nPoints, XYUVClipperBuffer);

		if (nPoints) {
			FindBGFXBucket(tex->tpage, &p, &nVtx);

			*nVtx += 3 * nPoints - 6;
			AddClippedPoly(p, nPoints, XYUVClipperBuffer, tex);
		}
	} else {
		p = bp;
		p->sz = f_a - f_boo * p->rhw;
		p++;
		p->sz = f_a - f_boo * p->rhw;
		p++;
		p->sz = f_a - f_boo * p->rhw;
		nPolys++;
	}

	v[v0].color = colBak[0];
	v[v1].color = colBak[1];
	v[v2].color = colBak[2];
	v[v0].specular = specBak[0];
	v[v1].specular = specBak[1];
	v[v2].specular = specBak[2];
}

void AddQuadClippedZBuffer(GFXTLVERTEX* v, int16_t v0, int16_t v1, int16_t v2, int16_t v3, TEXTURESTRUCT* tex, int32_t double_sided) {
	GFXTLBUMPVERTEX* p;
	GFXTLBUMPVERTEX* bp;
	GFXTLVERTEX* vtx;
	TEXTURESTRUCT tex2;
	int32_t* nVtx;
	int16_t* c;
	int32_t colBak[4];
	int32_t specBak[4];
	int16_t swap;

	c = clipflags;

	// TEMP DEBUG (dangling-crate cut repro): per-quad verdict for one armed
	// static mesh - outcodes, screen extent, and which branch takes the face.
	if (g_t4p_dbg_dump_static_faces) {
		float dsxmin = v[v0].sx, dsxmax = v[v0].sx, dsymin = v[v0].sy, dsymax = v[v0].sy;
		const int16_t idx[3] = { v1, v2, v3 };
		for (int32_t k = 0; k < 3; k++) {
			if (v[idx[k]].sx < dsxmin) dsxmin = v[idx[k]].sx;
			if (v[idx[k]].sx > dsxmax) dsxmax = v[idx[k]].sx;
			if (v[idx[k]].sy < dsymin) dsymin = v[idx[k]].sy;
			if (v[idx[k]].sy > dsymax) dsymax = v[idx[k]].sy;
		}
		const char* branch;
		if (c[v0] & c[v1] & c[v2] & c[v3])
			branch = "REJECT";
		else if ((c[v0] | c[v1] | c[v2] | c[v3]) < 0)
			branch = "NEARCLIP";
		else if (c[v0] | c[v1] | c[v2] | c[v3])
			branch = "CLIP";
		else
			branch = "PLAIN";
		if (t4p_dbg_face_in_box(dsxmin, dsxmax, dsymin, dsymax)) {
			fprintf(stderr, "FACEQ[%d]: %s c=(%d,%d,%d,%d) sx=[%.0f,%.0f] sy=[%.0f,%.0f] backface=%d\n",
			        g_t4p_dbg_dump_static_faces, branch, c[v0], c[v1], c[v2], c[v3],
			        (double)dsxmin, (double)dsxmax, (double)dsymin, (double)dsymax,
			        (int32_t)(IsVisible(&v[v0], &v[v1], &v[v2]) ? 1 : 0));
			fflush(stderr);
		}
	}

	if (c[v0] & c[v1] & c[v2] & c[v3])
		return;

	if ((c[v0] | c[v1] | c[v2] | c[v3]) < 0) {
		AddTriClippedZBuffer(v, v0, v1, v2, tex, double_sided);
		tex2.drawtype = tex->drawtype;
		tex2.flag = tex->flag;
		tex2.tpage = tex->tpage;
		tex2.u1 = tex->u1;
		tex2.v1 = tex->v1;
		tex2.u2 = tex->u3;
		tex2.v2 = tex->v3;
		tex2.u3 = tex->u4;
		tex2.v3 = tex->v4;
		AddTriClippedZBuffer(v, v0, v2, v3, &tex2, double_sided);
		return;
	}

	if (IsVisible(&v[v0], &v[v1], &v[v2])) {
		if (!double_sided)
			return;

		swap = v0;
		v0 = v2;
		v2 = swap;
		tex2.drawtype = tex->drawtype;
		tex2.flag = tex->flag;
		tex2.tpage = tex->tpage;
		tex2.u1 = tex->u3;
		tex2.v1 = tex->v3;
		tex2.u2 = tex->u2;
		tex2.v2 = tex->v2;
		tex2.u3 = tex->u1;
		tex2.v3 = tex->v1;
		tex2.u4 = tex->u4;
		tex2.v4 = tex->v4;
		tex = &tex2;
	}

	if (c[v0] | c[v1] | c[v2] | c[v3]) {
		AddTriClippedZBuffer(v, v0, v1, v2, tex, double_sided);
		tex2.drawtype = tex->drawtype;
		tex2.flag = tex->flag;
		tex2.tpage = tex->tpage;
		tex2.u1 = tex->u1;
		tex2.v1 = tex->v1;
		tex2.u2 = tex->u3;
		tex2.v2 = tex->v3;
		tex2.u3 = tex->u4;
		tex2.v3 = tex->v4;
		AddTriClippedZBuffer(v, v0, v2, v3, &tex2, double_sided);
		return;
	}

	FindBGFXBucket(tex->tpage, &p, &nVtx);

	*nVtx += 6;
	bp = p;

	colBak[0] = v[v0].color;
	colBak[1] = v[v1].color;
	colBak[2] = v[v2].color;
	colBak[3] = v[v3].color;
	specBak[0] = v[v0].specular;
	specBak[1] = v[v1].specular;
	specBak[2] = v[v2].specular;
	specBak[3] = v[v3].specular;

	if (IsVolumetric()) {
		OmniFog(&v[v0], using_multi_color_fog_bulbs);
		OmniFog(&v[v1], using_multi_color_fog_bulbs);
		OmniFog(&v[v2], using_multi_color_fog_bulbs);
		OmniFog(&v[v3], using_multi_color_fog_bulbs);
	}

	vtx = &v[v0];
	p->sx = vtx->sx;
	p->sy = vtx->sy;
	p->sz = f_a - f_boo * vtx->rhw;
	p->rhw = vtx->rhw;
	p->color = vtx->color;
	p->specular = vtx->specular;
	p->tu = tex->u1;
	p->tv = tex->v1;

	p[3].sx = p->sx;
	p[3].sy = p->sy;
	p[3].sz = p->sz;
	p[3].rhw = p->rhw;
	p[3].color = p->color;
	p[3].specular = p->specular;
	p[3].tu = p->tu;
	p[3].tv = p->tv;
	p++;

	vtx = &v[v1];
	p->sx = vtx->sx;
	p->sy = vtx->sy;
	p->sz = f_a - f_boo * vtx->rhw;
	p->rhw = vtx->rhw;
	p->color = vtx->color;
	p->specular = vtx->specular;
	p->tu = tex->u2;
	p->tv = tex->v2;
	p++;

	vtx = &v[v2];
	p->sx = vtx->sx;
	p->sy = vtx->sy;
	p->sz = f_a - f_boo * vtx->rhw;
	p->rhw = vtx->rhw;
	p->color = vtx->color;
	p->specular = vtx->specular;
	p->tu = tex->u3;
	p->tv = tex->v3;

	p[2].sx = p->sx;
	p[2].sy = p->sy;
	p[2].sz = p->sz;
	p[2].rhw = p->rhw;
	p[2].color = p->color;
	p[2].specular = p->specular;
	p[2].tu = p->tu;
	p[2].tv = p->tv;

	p += 3;
	vtx = &v[v3];
	p->sx = vtx->sx;
	p->sy = vtx->sy;
	p->sz = f_a - f_boo * vtx->rhw;
	p->rhw = vtx->rhw;
	p->color = vtx->color;
	p->specular = vtx->specular;
	p->tu = tex->u4;
	p->tv = tex->v4;

	nPolys += 2;
	v[v0].color = colBak[0];
	v[v1].color = colBak[1];
	v[v2].color = colBak[2];
	v[v3].color = colBak[3];
	v[v0].specular = specBak[0];
	v[v1].specular = specBak[1];
	v[v2].specular = specBak[2];
	v[v3].specular = specBak[3];
}

void SubdivideEdge(GFXTLVERTEX* v0, GFXTLVERTEX* v1, GFXTLVERTEX* v, int16_t* c, float tu1, float tv1, float tu2, float tv2, float* tu, float* tv) {
	float zv;
	int16_t cf, r0, g0, b0, a0, r1, g1, b1, a1;

	cf = 0;
	*tu = (tu1 + tu2) * 0.5F;
	*tv = (tv1 + tv2) * 0.5F;
	v->sx = (v0->tu + v1->tu) * 0.5F;
	v->sy = (v0->tv + v1->tv) * 0.5F;
	v->sz = (v0->sz + v1->sz) * 0.5F;
	v->tu = v->sx;
	v->tv = v->sy;

	if (v->sz < f_mznear)
		cf = -128;
	else {
		zv = f_mpersp / v->sz;
		v->sx = zv * v->sx + f_centerx;
		v->sy = zv * v->sy + f_centery;
		v->rhw = f_moneopersp * zv;

		if (v->sx < f_left)
			cf++;
		else if (v->sx > f_right)
			cf += 2;

		if (v->sy < f_top)
			cf += 4;
		else if (v->sy > f_bottom)
			cf += 8;
	}

	*c = cf;

	a0 = CLRA(v0->color);
	r0 = CLRR(v0->color);
	g0 = CLRG(v0->color);
	b0 = CLRB(v0->color);

	a1 = CLRA(v1->color);
	r1 = CLRR(v1->color);
	g1 = CLRG(v1->color);
	b1 = CLRB(v1->color);

	a1 = (a0 + a1) >> 1;
	r1 = (r0 + r1) >> 1;
	g1 = (g0 + g1) >> 1;
	b1 = (b0 + b1) >> 1;
	v->color = RGBA(r1, g1, b1, a1);

	a0 = CLRA(v0->specular);
	r0 = CLRR(v0->specular);
	g0 = CLRG(v0->specular);
	b0 = CLRB(v0->specular);

	a1 = CLRA(v1->specular);
	r1 = CLRR(v1->specular);
	g1 = CLRG(v1->specular);
	b1 = CLRB(v1->specular);

	a1 = (a0 + a1) >> 1;
	r1 = (r0 + r1) >> 1;
	g1 = (g0 + g1) >> 1;
	b1 = (b0 + b1) >> 1;
	v->specular = RGBA(r1, g1, b1, a1);
}

void SubdivideQuad(GFXTLVERTEX* v0, GFXTLVERTEX* v1, GFXTLVERTEX* v2, GFXTLVERTEX* v3, TEXTURESTRUCT* tex, int32_t double_sided, int32_t steps, int16_t* c) {
	GFXTLVERTEX v[5];
	TEXTURESTRUCT tex2;
	float uv[10];
	int16_t aclip[5];
	int16_t bclip[4];

	if (!steps) {
		bclip[0] = clipflags[0];
		bclip[1] = clipflags[1];
		bclip[2] = clipflags[2];
		bclip[3] = clipflags[3];
		clipflags[0] = c[0];
		clipflags[1] = c[1];
		clipflags[2] = c[2];
		clipflags[3] = c[3];
		v[0] = *v0;
		v[1] = *v1;
		v[2] = *v2;
		v[3] = *v3;
		AddQuadClippedSorted(v, 0, 1, 2, 3, tex, double_sided);
		clipflags[0] = bclip[0];
		clipflags[1] = bclip[1];
		clipflags[2] = bclip[2];
		clipflags[3] = bclip[3];
		return;
	}

	tex2.drawtype = tex->drawtype;
	tex2.tpage = tex->tpage;
	tex2.flag = tex->flag;

	SubdivideEdge(v0, v1, &v[0], &aclip[0], tex->u1, tex->v1, tex->u2, tex->v2, &uv[0], &uv[1]);
	SubdivideEdge(v2, v3, &v[1], &aclip[1], tex->u3, tex->v3, tex->u4, tex->v4, &uv[2], &uv[3]);
	SubdivideEdge(v0, v3, &v[2], &aclip[2], tex->u1, tex->v1, tex->u4, tex->v4, &uv[4], &uv[5]);
	SubdivideEdge(v1, v2, &v[3], &aclip[3], tex->u2, tex->v2, tex->u3, tex->v3, &uv[6], &uv[7]);
	SubdivideEdge(v0, v2, &v[4], &aclip[4], tex->u1, tex->v1, tex->u3, tex->v3, &uv[8], &uv[9]);

	tex2.v1 = tex->v1;
	tex2.u1 = tex->u1;
	tex2.u2 = uv[0];
	tex2.v2 = uv[1];
	tex2.u3 = uv[8];
	tex2.v3 = uv[9];
	tex2.v4 = uv[5];
	tex2.u4 = uv[4];

	bclip[0] = *c;
	bclip[1] = aclip[0];
	bclip[2] = aclip[4];
	bclip[3] = aclip[2];
	SubdivideQuad(v0, &v[0], &v[4], &v[2], &tex2, double_sided, steps - 1, bclip);

	tex2.u1 = uv[0];
	tex2.v1 = uv[1];
	tex2.u2 = tex->u2;
	tex2.v2 = tex->v2;
	tex2.u3 = uv[6];
	tex2.v3 = uv[7];
	tex2.u4 = uv[8];
	tex2.v4 = uv[9];

	bclip[0] = aclip[0];
	bclip[1] = c[1];
	bclip[2] = aclip[3];
	bclip[3] = aclip[4];
	SubdivideQuad(&v[0], v1, &v[3], &v[4], &tex2, double_sided, steps - 1, bclip);

	tex2.u1 = uv[8];
	tex2.v1 = uv[9];
	tex2.u2 = uv[6];
	tex2.v2 = uv[7];
	tex2.u3 = tex->u3;
	tex2.v3 = tex->v3;
	tex2.u4 = uv[2];
	tex2.v4 = uv[3];

	bclip[0] = aclip[4];
	bclip[1] = aclip[3];
	bclip[2] = c[2];
	bclip[3] = aclip[1];
	SubdivideQuad(&v[4], &v[3], v2, &v[1], &tex2, double_sided, steps - 1, bclip);

	tex2.u1 = uv[4];
	tex2.v1 = uv[5];
	tex2.u2 = uv[8];
	tex2.v2 = uv[9];
	tex2.u3 = uv[2];
	tex2.v3 = uv[3];
	tex2.u4 = tex->u4;
	tex2.v4 = tex->v4;

	bclip[0] = aclip[2];
	bclip[1] = aclip[4];
	bclip[2] = aclip[1];
	bclip[3] = c[3];
	SubdivideQuad(&v[2], &v[4], &v[1], v3, &tex2, double_sided, steps - 1, bclip);
}

void SubdivideTri(GFXTLVERTEX* v0, GFXTLVERTEX* v1, GFXTLVERTEX* v2, TEXTURESTRUCT* tex, int32_t double_sided, int32_t steps, int16_t* c) {
	GFXTLVERTEX v[3];
	TEXTURESTRUCT tex2;
	float uv[6];
	int16_t bclip[4];
	int16_t aclip[3];

	if (!steps) {
		bclip[0] = clipflags[0];
		bclip[1] = clipflags[1];
		bclip[2] = clipflags[2];
		clipflags[0] = c[0];
		clipflags[1] = c[1];
		clipflags[2] = c[2];
		v[0] = *v0;
		v[1] = *v1;
		v[2] = *v2;
		AddTriClippedSorted(v, 0, 1, 2, tex, double_sided);
		clipflags[0] = bclip[0];
		clipflags[1] = bclip[1];
		clipflags[2] = bclip[2];
		return;
	}

	tex2.drawtype = tex->drawtype;
	tex2.tpage = tex->tpage;
	tex2.flag = tex->flag;
	SubdivideEdge(v0, v1, &v[0], &aclip[0], tex->u1, tex->v1, tex->u2, tex->v2, &uv[0], &uv[1]);
	SubdivideEdge(v1, v2, &v[1], &aclip[1], tex->u2, tex->v2, tex->u3, tex->v3, &uv[2], &uv[3]);
	SubdivideEdge(v2, v0, &v[2], &aclip[2], tex->u3, tex->v3, tex->u1, tex->v1, &uv[4], &uv[5]);

	tex2.u1 = tex->u1;
	tex2.v1 = tex->v1;
	tex2.u2 = uv[0];
	tex2.v2 = uv[1];
	tex2.u3 = uv[4];
	tex2.v3 = uv[5];

	bclip[0] = c[0];
	bclip[1] = aclip[0];
	bclip[2] = aclip[2];
	SubdivideTri(v0, &v[0], &v[2], &tex2, double_sided, steps - 1, bclip);

	tex2.u1 = uv[0];
	tex2.v1 = uv[1];
	tex2.u2 = tex->u2;
	tex2.v2 = tex->v2;
	tex2.u3 = uv[2];
	tex2.v3 = uv[3];

	bclip[0] = aclip[0];
	bclip[1] = c[1];
	bclip[2] = aclip[1];
	SubdivideTri(&v[0], v1, &v[1], &tex2, double_sided, steps - 1, bclip);

	tex2.u2 = uv[0];
	tex2.u1 = uv[4];
	tex2.v1 = uv[5];
	tex2.v3 = uv[3];
	tex2.v2 = uv[1];
	tex2.u3 = uv[2];
	tex2.u4 = tex->u3;
	tex2.v4 = tex->v3;

	bclip[0] = aclip[2];
	bclip[1] = aclip[0];
	bclip[2] = aclip[1];
	bclip[3] = c[2];
	SubdivideQuad(&v[2], v, &v[1], v2, &tex2, double_sided, steps - 1, bclip);
}

void AddTriSubdivide(GFXTLVERTEX* v, int16_t v0, int16_t v1, int16_t v2, TEXTURESTRUCT* tex, int32_t double_sided) {
	int32_t steps;
	int16_t c[4];

	if (nPolyType || v[v2].sz >= 3500)
		AddTriClippedSorted(v, v0, v1, v2, tex, double_sided);
	else {
		steps = 1;

		if (v[v2].sz < 2000)
			steps = 2;

		c[0] = clipflags[v0];
		c[1] = clipflags[v1];
		c[2] = clipflags[v2];
		SubdivideTri(&v[v0], &v[v1], &v[v2], tex, double_sided, steps, c);
	}
}

void AddQuadSubdivide(GFXTLVERTEX* v, int16_t v0, int16_t v1, int16_t v2, int16_t v3, TEXTURESTRUCT* tex, int32_t double_sided) {
	int32_t steps;
	int16_t c[4];

	if (nPolyType || v[v3].sz >= 3500)
		AddQuadClippedSorted(v, v0, v1, v2, v3, tex, double_sided);
	else {
		steps = 1;

		if (v[v3].sz < 2000)
			steps = 2;

		c[0] = clipflags[v0];
		c[1] = clipflags[v1];
		c[2] = clipflags[v2];
		c[3] = clipflags[v3];
		SubdivideQuad(&v[v0], &v[v1], &v[v2], &v[v3], tex, double_sided, steps, c);
	}
}

void CalcColorSplit(GFXCOLOR s, GFXCOLOR* d) {
	int32_t r, g, b, sr, sg, sb;

	sr = 0;
	sg = 0;
	sb = 0;
	r = CLRR(s);
	g = CLRG(s);
	b = CLRB(s);
	r -= 128;
	g -= 128;
	b -= 128;

	if (r <= 0)
		r = CLRR(s) << 1;
	else {
		sr = r;
		r = 255;
	}

	if (g <= 0)
		g = CLRG(s) << 1;
	else {
		sg = g;
		g = 255;
	}

	if (b <= 0)
		b = CLRB(s) << 1;
	else {
		sb = b;
		b = 255;
	}

	if (r > 255)
		r = 255;

	if (g > 255)
		g = 255;

	if (b > 255)
		b = 255;

	d[0] = (d[0] & 0xFF000000) | RGBONLY(r, g, b);		//color
	d[0] &= 0xFFFFFF;
	d[0] |= GlobalAlpha;

	sr >>= 1;
	sg >>= 1;
	sb >>= 1;
	d[1] = (d[1] & 0xFF000000) | RGBONLY(sr, sg, sb);	//specular
}

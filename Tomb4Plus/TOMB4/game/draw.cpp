#include "../tomb4/pch.h"
#include "draw.h"
#include "trng/trng_particlesystem.h"
#include "../specific/3dmath.h"
#include "../specific/output.h"
#include "../specific/lighting.h"

#include "objects/effects/locusts.h"
#include "objects/effects/scarabs.h"

#include "deltapak.h"
#include "lara_states.h"
#include "control.h"
#include "delstuff.h"
#include "../specific/specificfx.h"
#include "objects.h"
#include "../specific/function_stubs.h"
#include "train.h"
#include "tomb4fx.h"
#include "rope.h"
#include "sound.h"
#include "../specific/polyinsert.h"
#include "../specific/trng_background.h"
#include "mirror.h"
#include "health.h"
#include "items.h"
#include "effect2.h"
#include "camera.h"
#include "effects.h"
#include "footprnt.h"
#include "lara.h"
#include "gameflow.h"

#include "trng/trng_extra_state.h"
#include "trng/trng_animation.h"
#include "trng/trng_savegame_shot.h"
#include "../specific/bgfx.h"
#include "trng/trng_diary.h"
#include "trng/trng.h"
#include "trng/trng_akyvmix02_tools.h"
#include "trng/trng_script_parser.h"
#include "trng/trng_flep_horizon.h"
#include "trng/trng_tokyosu.h"
#include "../tomb4/tomb4plus/t4plus_mirror.h"
#include "../tomb4/tomb4plus/t4plus_objects.h"
#include "../tomb4/tomb4plus/t4plus_weather.h"
#include "../tomb4/tomb4.h"
#include "../tomb4/mod_config.h"
#include "../specific/file.h"
#include "../specific/platform.h"
#include "trng/trng_flep_patches.h"
#include "trng/trng_scale_item.h"   // NGGetSlotScale
#include "trng/trng_transform.h"    // NGTransformLook
#include "trep/trep_extras.h"
#include "trep/furr.h"

bool T4PDebugShouldSkipRoom(int32_t rn);

// tomb4's table has two entries (stock setup.cpp writes bite_offset 0 and 1
// and nothing else). It briefly carried nine more here - the bytes that
// follow it in tomb4.exe - on the theory that Plugin_TokyoSU's bite_offset 6 /
// 7 / 10 / 0x8010 index past its end. They never reach this table: the plugin
// has Plugin_ObjectHelper replace the lookup for its slots and answers from a
// table of its own (NGTokyoSUGunFlashBite, log 734).
static BITE_INFO EnemyBites[2] = {
	{0, -40, 272, 7},
	{0, -20, 180, 11},
};

STATIC_INFO static_objects[NUMBER_STATIC_OBJECTS];
bool static_object_loaded[NUMBER_STATIC_OBJECTS];   // the level file has this static (log 1048)

int32_t IM_rate;
int32_t IM_frac;

float* mIMptr;
float mIMstack[indices_count * 64];

// The exe's own interpolation stack (IMptr 0x7FE004 over 0x7FD200; InitInterpolate2's at 0x7FD800 = [384]), kept beside the float
// one as phd_mxptr is kept beside mMXPtr. Until log 1096 ours had only the float one: each _I helper below called the routine that
// turns BOTH stacks twice, so the integer top took the second frame's turn on top of the first's - wrong in every matrix of an
// interpolated chain (tools/exe_twin/floatcam.py part 6: 28 000 of 28 000). Nothing read the integer top there (the meshes are drawn,
// and GetJointAbsPosition and the braid read their places, from the float one), so nothing on screen changed - it keeps the integer
// stack the exe's for whatever reads it.
int32_t* iIMptr;
int32_t iIMstack[indices_count * 64];

int32_t current_room;
int16_t no_rotation[12] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };

int32_t outside;

// TEMP DEBUG (sky seam investigation): T4P_DEBUG_SKY=flat0 drops the flat sky
// layers, =horiz0 drops the horizon mesh, so one screenshot says which of the
// two owns a given band of pixels.
static bool DbgSkyDrop(const char *what) {
	static const char *mode = T4P_GETENV("T4P_DEBUG_SKY");
	return mode != NULL && strstr(mode, what) != NULL;
}

int16_t SkyPos;
int16_t SkyPos2;

uint16_t LightningRGB[3];
uint16_t LightningRGBs[3];
int16_t LightningCount;
int16_t dLightningRand;

static int16_t LightningRand;
static int16_t LightningSFXDelay = 0;

static int32_t outside_top;
static int32_t outside_left;
static int32_t outside_right;
static int32_t outside_bottom;

// The rooms in view, each once, and the queue they come from, in which a room stands at most once at a time (bound_active & 2):
// both need a place for every room of a level. They had 200 and 128; the opening of Wessely's Last Will has more than 200 of its
// 230 rooms in view, and the list wrote on into its neighbours - a crash at some window sizes, silent at others (log 1326).
#define DRAW_ROOMS_MAX 1024
static int32_t draw_room_list[DRAW_ROOMS_MAX];
static int32_t room_list_start = 0;
static int32_t room_list_end = 0;
static int32_t number_draw_rooms;
static int16_t draw_rooms[DRAW_ROOMS_MAX];
static int16_t ClipRoomNum;

static int32_t camera_underwater;

void InitInterpolate(int32_t frac, int32_t rate) {
	IM_rate = rate;
	IM_frac = frac;
	mIMptr = mIMstack;
	memcpy(mIMstack, mMXPtr, 48);
	iIMptr = iIMstack;
	memcpy(iIMstack, phd_mxptr, 48);
}

void phd_PopMatrix_I() {
	phd_PopMatrix();
	mIMptr -= indices_count;
	iIMptr -= indices_count;
}

void phd_PushMatrix_I() {
	phd_PushMatrix();
	memcpy(mIMptr + indices_count, mIMptr, 48);
	mIMptr += indices_count;
	memcpy(iIMptr + indices_count, iIMptr, 48);
	iIMptr += indices_count;
}

// The second frame's turn or step goes onto the interpolation stacks, the integer one too - as the exe's helpers (0x44FC60 ..
// 0x44FDC0) point phd_mxptr at IMptr for their second call (log 1096).
struct IMSwap {
	int32_t* i;
	float* m;
	IMSwap() : i(phd_mxptr), m(mMXPtr) { phd_mxptr = iIMptr; mMXPtr = mIMptr; }
	~IMSwap() { phd_mxptr = i; mMXPtr = m; }
};

void phd_RotY_I(int16_t ang) {
	phd_RotY(ang);
	IMSwap second;
	phd_RotY(ang);
}

void phd_RotX_I(int16_t ang) {
	phd_RotX(ang);
	IMSwap second;
	phd_RotX(ang);
}

void phd_RotZ_I(int16_t ang) {
	phd_RotZ(ang);
	IMSwap second;
	phd_RotZ(ang);
}

void phd_TranslateRel_I(int32_t x, int32_t y, int32_t z) {
	phd_TranslateRel(x, y, z);
	IMSwap second;
	phd_TranslateRel(x, y, z);
}

void phd_TranslateRel_ID(int32_t x, int32_t y, int32_t z, int32_t x2, int32_t y2, int32_t z2) {
	phd_TranslateRel(x, y, z);
	IMSwap second;
	phd_TranslateRel(x2, y2, z2);
}

void phd_RotYXZ_I(int16_t y, int16_t x, int16_t z) {
	phd_RotYXZ(y, x, z);
	IMSwap second;
	phd_RotYXZ(y, x, z);
}

void gar_RotYXZsuperpack_I(int16_t** pprot1, int16_t** pprot2, int32_t skip) {
	gar_RotYXZsuperpack(pprot1, skip);
	IMSwap second;
	gar_RotYXZsuperpack(pprot2, skip);
}

void gar_RotYXZsuperpack(int16_t** pprot, int32_t skip) {
	uint16_t* prot;

	while (skip) {
		prot = (uint16_t*)*pprot;

		if (prot[0] & 0xC000)
			*pprot += 1;
		else
			*pprot += 2;

		skip--;
	}

	prot = (uint16_t*)*pprot;

	switch (prot[0] >> W2V_SHIFT) {
		case 0:
			phd_RotYXZpack((prot[0] << 16) + prot[1]);
			++*pprot;
			break;

		case 1:
			phd_RotX(int16_t((prot[0] & 0xFFF) << 4));
			break;

		case 2:
			phd_RotY(int16_t((prot[0] & 0xFFF) << 4));
			break;

		default:
			phd_RotZ(int16_t((prot[0] & 0xFFF) << 4));
	}

	++*pprot;
}

void phd_PutPolygons_I(int16_t* ptr, int32_t clip) {
	phd_PushMatrix();
	mInterpolateMatrix();
	phd_PutPolygons(ptr, clip);
	phd_PopMatrix();
}

// The exe's InterpolateMatrix (0x44FED0) on the integer top: half way (a + b) >> 1 - a 32-bit sum, which wraps for a place past 64
// blocks from the camera (an error of the original the float matrix, which draws, does not have) - a quarter a + ((b - a) >> 2), or
// three quarters b - ((b - a) >> 2); in unsigned arithmetic here, as the exe's registers wrap (log 1096).
static void iInterpolate(int32_t* a, const int32_t* b, int32_t first, int32_t step) {
	for (int32_t k = first; k < indices_count; k += step) {
		if (IM_rate == 2 || (IM_frac == 2 && IM_rate == 4))
			a[k] = (int32_t)((uint32_t)a[k] + (uint32_t)b[k]) >> 1;
		else if (IM_frac == 1)
			a[k] = (int32_t)((uint32_t)a[k] + (uint32_t)((int32_t)((uint32_t)b[k] - (uint32_t)a[k]) >> 2));
		else
			a[k] = (int32_t)((uint32_t)b[k] - (uint32_t)((int32_t)((uint32_t)b[k] - (uint32_t)a[k]) >> 2));
	}
}

void mInterpolateMatrix() {
	iInterpolate(phd_mxptr, iIMptr, 0, 1);

	if (IM_rate == 2 || (IM_frac == 2 && IM_rate == 4)) {
		mMXPtr[M00] = (mMXPtr[M00] + mIMptr[M00]) * 0.5F;
		mMXPtr[M01] = (mMXPtr[M01] + mIMptr[M01]) * 0.5F;
		mMXPtr[M02] = (mMXPtr[M02] + mIMptr[M02]) * 0.5F;
		mMXPtr[M03] = (mMXPtr[M03] + mIMptr[M03]) * 0.5F;
		mMXPtr[M10] = (mMXPtr[M10] + mIMptr[M10]) * 0.5F;
		mMXPtr[M11] = (mMXPtr[M11] + mIMptr[M11]) * 0.5F;
		mMXPtr[M12] = (mMXPtr[M12] + mIMptr[M12]) * 0.5F;
		mMXPtr[M13] = (mMXPtr[M13] + mIMptr[M13]) * 0.5F;
		mMXPtr[M20] = (mMXPtr[M20] + mIMptr[M20]) * 0.5F;
		mMXPtr[M21] = (mMXPtr[M21] + mIMptr[M21]) * 0.5F;
		mMXPtr[M22] = (mMXPtr[M22] + mIMptr[M22]) * 0.5F;
		mMXPtr[M23] = (mMXPtr[M23] + mIMptr[M23]) * 0.5F;
	} else if (IM_frac == 1) {
		mMXPtr[M00] += (mIMptr[M00] - mMXPtr[M00]) * 0.25F;
		mMXPtr[M01] += (mIMptr[M01] - mMXPtr[M01]) * 0.25F;
		mMXPtr[M02] += (mIMptr[M02] - mMXPtr[M02]) * 0.25F;
		mMXPtr[M03] += (mIMptr[M03] - mMXPtr[M03]) * 0.25F;
		mMXPtr[M10] += (mIMptr[M10] - mMXPtr[M10]) * 0.25F;
		mMXPtr[M11] += (mIMptr[M11] - mMXPtr[M11]) * 0.25F;
		mMXPtr[M12] += (mIMptr[M12] - mMXPtr[M12]) * 0.25F;
		mMXPtr[M13] += (mIMptr[M13] - mMXPtr[M13]) * 0.25F;
		mMXPtr[M20] += (mIMptr[M20] - mMXPtr[M20]) * 0.25F;
		mMXPtr[M21] += (mIMptr[M21] - mMXPtr[M21]) * 0.25F;
		mMXPtr[M22] += (mIMptr[M22] - mMXPtr[M22]) * 0.25F;
		mMXPtr[M23] += (mIMptr[M23] - mMXPtr[M23]) * 0.25F;
	} else {
		mMXPtr[M00] = mIMptr[M00] - ((mIMptr[M00] - mMXPtr[M00]) * 0.25F);
		mMXPtr[M01] = mIMptr[M01] - ((mIMptr[M01] - mMXPtr[M01]) * 0.25F);
		mMXPtr[M02] = mIMptr[M02] - ((mIMptr[M02] - mMXPtr[M02]) * 0.25F);
		mMXPtr[M03] = mIMptr[M03] - ((mIMptr[M03] - mMXPtr[M03]) * 0.25F);
		mMXPtr[M10] = mIMptr[M10] - ((mIMptr[M10] - mMXPtr[M10]) * 0.25F);
		mMXPtr[M11] = mIMptr[M11] - ((mIMptr[M11] - mMXPtr[M11]) * 0.25F);
		mMXPtr[M12] = mIMptr[M12] - ((mIMptr[M12] - mMXPtr[M12]) * 0.25F);
		mMXPtr[M13] = mIMptr[M13] - ((mIMptr[M13] - mMXPtr[M13]) * 0.25F);
		mMXPtr[M20] = mIMptr[M20] - ((mIMptr[M20] - mMXPtr[M20]) * 0.25F);
		mMXPtr[M21] = mIMptr[M21] - ((mIMptr[M21] - mMXPtr[M21]) * 0.25F);
		mMXPtr[M22] = mIMptr[M22] - ((mIMptr[M22] - mMXPtr[M22]) * 0.25F);
		mMXPtr[M23] = mIMptr[M23] - ((mIMptr[M23] - mMXPtr[M23]) * 0.25F);
	}
}

// The exe's InterpolateArmMatrix (0x450140): the turn copied from the matrix the arms hang on, the place blended - on both stacks.
void mInterpolateArmMatrix(float* mx, const int32_t* imx) {
	for (int32_t k = 0; k < indices_count; k++) {
		if (k != M03 && k != M13 && k != M23)
			phd_mxptr[k] = imx[k];
	}

	iInterpolate(phd_mxptr, iIMptr, M03, 4);
	mMXPtr[M00] = mx[M00];
	mMXPtr[M01] = mx[M01];
	mMXPtr[M02] = mx[M02];
	mMXPtr[M10] = mx[M10];
	mMXPtr[M11] = mx[M11];
	mMXPtr[M12] = mx[M12];
	mMXPtr[M20] = mx[M20];
	mMXPtr[M21] = mx[M21];
	mMXPtr[M22] = mx[M22];

	if (IM_rate == 2 || (IM_frac == 2 && IM_rate == 4)) {
		mMXPtr[M03] = (mMXPtr[M03] + mIMptr[M03]) * 0.5F;
		mMXPtr[M13] = (mMXPtr[M13] + mIMptr[M13]) * 0.5F;
		mMXPtr[M23] = (mMXPtr[M23] + mIMptr[M23]) * 0.5F;
	} else if (IM_frac == 1) {
		mMXPtr[M03] += (mIMptr[M03] - mMXPtr[M03]) * 0.25F;
		mMXPtr[M13] += (mIMptr[M13] - mMXPtr[M13]) * 0.25F;
		mMXPtr[M23] += (mIMptr[M23] - mMXPtr[M23]) * 0.25F;
	} else {
		mMXPtr[M03] = mIMptr[M03] - ((mIMptr[M03] - mMXPtr[M03]) * 0.25F);
		mMXPtr[M13] = mIMptr[M13] - ((mIMptr[M13] - mMXPtr[M13]) * 0.25F);
		mMXPtr[M23] = mIMptr[M23] - ((mIMptr[M23] - mMXPtr[M23]) * 0.25F);
	}
}

void S_InsertRoom(int16_t room_number) {
	ROOM_INFO* r;

	current_room = room_number;
	r = &room[room_number];
	phd_TranslateAbs(0, 0, 0);
	phd_left = r->left;
	phd_right = r->right;
	phd_top = r->top;
	phd_bottom = r->bottom;
	_InsertRoom(r);
}

void CalculateObjectLighting(ITEM_INFO* item, int16_t* frame) {
	int32_t x, y, z;

	if (item->shade >= 0)
		S_CalculateStaticMeshLight(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->shade & 0x7FFF, &room[item->room_number], item->object_number);
	else {
		phd_PushUnitMatrix();
		phd_SetTrans(0, 0, 0);
		phd_RotYXZ(item->pos.y_rot, item->pos.x_rot, item->pos.z_rot);
		phd_TranslateRel((frame[0] + frame[1]) >> 1, (frame[2] + frame[3]) >> 1, (frame[4] + frame[5]) >> 1);
		x = item->pos.x_pos + (int32_t)mMXPtr[M03];
		y = item->pos.y_pos + (int32_t)mMXPtr[M13];
		z = item->pos.z_pos + (int32_t)mMXPtr[M23];
		phd_PopMatrix();
		current_item = item;
		item->il.item_pos.x = x;
		item->il.item_pos.y = y;
		item->il.item_pos.z = z;
		CalcAmbientLight(item);
		CreateLightList(item);
	}
}

void CalculateObjectLightingLara() {
	PHD_VECTOR pos;
	int16_t room_no;

	if (GLOBAL_playing_cutseq)
		CalculateObjectLightingLaraCutSeq();
	else {
		pos.x = 0;
		pos.y = 0;
		pos.z = 0;

		if (lara_item->anim_number == LARA_ANIM_DUCKBREATHE || lara_item->anim_number == LARA_ANIM_ALL4S || lara_item->anim_number == LARA_ANIM_BREATH) {
			pos.x = lara_item->pos.x_pos;

			if (lara_item->anim_number == LARA_ANIM_BREATH)
				pos.y = lara_item->pos.y_pos - HALF_BLOCK_SIZE;
			else
				pos.y = lara_item->pos.y_pos - HALF_CLICK_SIZE + QUARTER_CLICK_SIZE;

			pos.z = lara_item->pos.z_pos;
			room_no = lara_item->room_number;
			GetFloor(pos.x, pos.y, pos.z, &room_no);
		} else {
			GetLaraJointPos(&pos, LMX_TORSO);
			room_no = lara_item->room_number;
			GetFloor(pos.x, pos.y, pos.z, &room_no);
		}

		current_item = lara_item;
		lara_item->il.item_pos.x = pos.x;
		lara_item->il.item_pos.y = pos.y;
		lara_item->il.item_pos.z = pos.z;
		CalcAmbientLight(lara_item);
		CreateLightList(lara_item);
	}
}

void DrawAnimatingItem(ITEM_INFO* item) {
	OBJECT_INFO* obj;
	BITE_INFO* bite;
	int16_t** meshpp;
	int32_t* bone;
	int16_t* frm[2];
	int16_t* data;
	int16_t* rot;
	int16_t* rot2;
	int32_t frac, rate, clip, bit, rnd;

	// T4Plus: Animation safety check
	if (item->anim_number < 0 || item->anim_number >= num_anims) {
		return;
	}

	frac = GetFrames(item, frm, &rate);
	obj = &objects[item->object_number];
	// The exe indexes the table unchecked; a bite_offset outside it belongs to
	// a plugin's slot, whose flash is looked up below (NGTokyoSUGunFlashBite),
	// and must not become an out-of-bounds read here.
	// EnemyBites[0] is a Customizer table ("Customize sas gun", 0x4ACCE8; log 745).
	{
		const int32_t *b0 = NGFlepExePatches()->enemy_bite0;
		EnemyBites[0].x = b0[0];
		EnemyBites[0].y = b0[1];
		EnemyBites[0].z = b0[2];
		EnemyBites[0].mesh_num = b0[3];
	}
	bite = &EnemyBites[obj->bite_offset >= 0 && obj->bite_offset < (int32_t)(sizeof(EnemyBites) / sizeof(EnemyBites[0]))
	                   ? obj->bite_offset : 0];

	if (T4P_GETENV("T4P_DEBUG_FENCE_BBOX")) {
		int32_t item_number = item - items;
		if (item_number == 682 || item_number == 683 || item_number == 684 || item_number == 685 || item_number == 686 || item_number == 696 || item_number == 697) {
			static bool printed[698] = {};
			if (!printed[item_number]) {
				printed[item_number] = true;
				fprintf(stderr, "FENCEBBOX: item=%d object_number=%d pos=(%d,%d,%d) yrot=%d bbox_local=(minx=%d,maxx=%d,miny=%d,maxy=%d,minz=%d,maxz=%d)\n",
				        item_number, item->object_number, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->pos.y_rot,
				        frm[0][0], frm[0][1], frm[0][2], frm[0][3], frm[0][4], frm[0][5]);
				fflush(stderr);
			}
		}
	}

	// TRNG 1.3.1.0's scaled slots (log 1251, trng_scale_item.h), its patches 0x16E, 0x16F and 0x16D: the shadow, the
	// height and - below, before the bounds test - the matrix. TRNG scales the shadow's size AND the box it is
	// computed from, and the box of the bounds test on top of the matrix; here each once, by the port's ruling.
	int32_t scale_y;
	int32_t scale_percent = NGGetSlotScale(item->object_number, &scale_y);
	// Action 102 (log 1252): the object on its way into another has a size of its own.
	int16_t transform_fade;
	int32_t transform_percent;
	if (NGTransformLook(item, &transform_fade, &transform_percent) && transform_percent)
		scale_percent = transform_percent;
	int16_t shadow_size = obj->shadow_size;
	if (scale_percent && shadow_size > 0) {
		const int32_t scaled = shadow_size * scale_percent / 100;
		shadow_size = (int16_t)(scaled < 32767 ? scaled : 32767);
	}

	if (obj->shadow_size) {
		// Plugin_ObjectHelper wraps this call (0x44F647) for the slots
		// Plugin_TokyoSU registers: a dead creature's shadow is drawn under
		// the centre of its body.
		const bool moved = NGTokyoSUShadowBegin(item);
		S_PrintShadow(shadow_size, frm[0], item);
		if (moved) {
			NGTokyoSUShadowEnd(item);
		}
	}

	if (const char* dbg_pre = T4P_GETENV("T4P_DEBUG_OBJBOUNDS_ITEM")) {
		int32_t item_number_dbgpre = item - items;
		char spec2[256];
		strncpy(spec2, dbg_pre, sizeof(spec2) - 1);
		spec2[sizeof(spec2) - 1] = 0;
		for (char* tok = strtok(spec2, ","); tok; tok = strtok(NULL, ",")) {
			if (atoi(tok) == item_number_dbgpre) {
				fprintf(stderr, "PRETRANS: item=%d pos=(%d,%d,%d) yrot=%d room=%d mMXPtr_addr=%p mW2V=(M03=%.1f,M13=%.1f,M23=%.1f) mMXPtr_in=(M00=%.4f,M02=%.4f,M20=%.4f,M22=%.4f,M23=%.1f)\n",
				        item_number_dbgpre, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->pos.y_rot, item->room_number,
				        (void*)mMXPtr, (double)mW2V[M03], (double)mW2V[M13], (double)mW2V[M23],
				        (double)mMXPtr[M00], (double)mMXPtr[M02], (double)mMXPtr[M20], (double)mMXPtr[M22], (double)mMXPtr[M23]);
				fflush(stderr);
			}
		}
	}

	// A skeleton whose PUSH and POP bones do not balance would leave the matrix
	// stack a level off for everything drawn after this item in the same frame
	// (log 1048); both pointers are put back below.
	int32_t* const saved_mxptr = phd_mxptr;
	float* const saved_mMXPtr = mMXPtr;

	phd_PushMatrix();
	phd_TranslateAbs(item->pos.x_pos, item->pos.y_pos + scale_y, item->pos.z_pos);
	phd_RotYXZ(item->pos.y_rot, item->pos.x_rot, item->pos.z_rot);

	int32_t t4p_debug_item_number = item - items;
	// TEMP DEBUG (TRBiohazard invisible-elevator repro): generic version of
	// the fence watch below, for an arbitrary item - reuses S_GetObjectBounds'
	// own OBJBOUNDS trace (specific/output.cpp) via g_t4p_debug_watch_item.
	if (const char* dbg_ob = T4P_GETENV("T4P_DEBUG_OBJBOUNDS_ITEM")) {
		char spec[256];
		strncpy(spec, dbg_ob, sizeof(spec) - 1);
		spec[sizeof(spec) - 1] = 0;
		for (char* tok = strtok(spec, ","); tok; tok = strtok(NULL, ",")) {
			if (strcmp(tok, "lara") == 0 ? item == lara_item : atoi(tok) == t4p_debug_item_number) {
				g_t4p_debug_watch_item = t4p_debug_item_number;
			}
		}
	}
	bool t4p_debug_fence_watch = T4P_GETENV("T4P_DEBUG_FENCE_BBOX") &&
	        (t4p_debug_item_number == 682 || t4p_debug_item_number == 683 || t4p_debug_item_number == 684 ||
	         t4p_debug_item_number == 685 || t4p_debug_item_number == 686 ||
	         t4p_debug_item_number == 696 || t4p_debug_item_number == 697);
	if (t4p_debug_fence_watch) {
		fprintf(stderr, "MXPTR_PRE: item=%d M00=%.4f M02=%.4f M03=%.1f M13=%.1f M20=%.4f M22=%.4f M23=%.1f\n",
		        (int32_t)(item - items), mMXPtr[M00], mMXPtr[M02], mMXPtr[M03], mMXPtr[M13], mMXPtr[M20], mMXPtr[M22], mMXPtr[M23]);
		fflush(stderr);
	}

	// The exe compares the depth's upper word - z / 4 rounded down (0x44F68B `cmp w[ecx+0x2E],ax`); upstream's float z / 4 switched to the
	// object_mip slot up to 4 units nearer (log 1078). (The exe's word would wrap past 128 blocks: not followed.)
	// The gun flash below keeps the SUBJECT's bite entry, which the exe re-reads from the object it draws (0x44F890 / 0x44FADA): a BADDY_2
	// drawn as BADDY_2_MIP (bite_offset 0, the SAS's gun) flashes on another bone in the original - not followed (log 1078).
	if (obj->object_mip && (obj + 1)->loaded && (int32_t)floorf(mMXPtr[M23] * 0.25F) > obj->object_mip)
		obj++;

	// TRNG numeric patch, DrawAnimatingItem @0x44F6AC: the DLL NOPs the
	// "object_number > SETHA_MIP -> compute a clip window" branch, so on the
	// real (TRNG-patched) engine EVERY item in a slot above SETHA_MIP draws
	// with the FULL window - ANIMATINGs, doors and creatures are never clipped
	// to their room's portal rectangle. Vanilla tomb4.exe DID clip them (the
	// classic "animating overhanging its room vanishes by angle" artifact);
	// TRNG removed it, and the patcher bodies (write 90 90 to 0x44F6AC, and
	// the companion door-range flip 7F->7C at 0x44F2DE mirrored in
	// calc_animating_item_clip_window) ship in every installed game's
	// Tomb_NextGeneration.dll across at least three TRNG builds. Found via
	// ABC's crane-crate (an ANIMATING6 whose arm overhangs its room by ~6
	// squares) losing parts by camera position when the walkthrough engine
	// shows it whole. Engineering log 360.
	if (item->object_number < ENEMY_JEEP)
		calc_animating_item_clip_window(item, frm[0]);
	else {
		phd_left = 0;
		phd_right = phd_winwidth;
		phd_top = 0;
		phd_bottom = phd_winheight;
	}

	if (t4p_debug_fence_watch) {
		fprintf(stderr, "MXPTR_POST: item=%d M00=%.4f M02=%.4f M03=%.1f M13=%.1f M20=%.4f M22=%.4f M23=%.1f\n",
		        (int32_t)(item - items), mMXPtr[M00], mMXPtr[M02], mMXPtr[M03], mMXPtr[M13], mMXPtr[M20], mMXPtr[M22], mMXPtr[M23]);
		fflush(stderr);
	}

	if (T4P_GETENV("T4P_DEBUG_FENCE_BBOX")) {
		int32_t item_number_pre = item - items;
		if (item_number_pre == 682 || item_number_pre == 683 || item_number_pre == 684 || item_number_pre == 685 || item_number_pre == 686 || item_number_pre == 696 || item_number_pre == 697) {
			g_t4p_debug_watch_item = item_number_pre;
		}
	}

	if (g_t4p_debug_watch_item == t4p_debug_item_number) {
		fprintf(stderr, "LOCALBOUNDS: item=%d anim=%d frame=%d frm0=(minx=%d,maxx=%d,miny=%d,maxy=%d,minz=%d,maxz=%d) mxptr_pre=(M00=%.4f,M02=%.4f,M03=%.1f,M20=%.4f,M22=%.4f,M23=%.1f)\n",
		        t4p_debug_item_number, (int32_t)item->anim_number, (int32_t)item->frame_number,
		        frm[0][0], frm[0][1], frm[0][2], frm[0][3], frm[0][4], frm[0][5],
		        (double)mMXPtr[M00], (double)mMXPtr[M02], (double)mMXPtr[M03],
		        (double)mMXPtr[M20], (double)mMXPtr[M22], (double)mMXPtr[M23]);
		fflush(stderr);
	}

	if (scale_percent) {
		const int32_t factor = (int32_t)(((int64_t)scale_percent << W2V_SHIFT) / 100);
		PHD_VECTOR scale_vec = { factor, factor, factor };
		ScaleCurrentMatrix(&scale_vec);
		T4PReflectionScale = (float)scale_percent / 100.0F;
	}

	clip = S_GetObjectBounds(frm[0]);

	if (const char* dbg_spec = T4P_GETENV("T4P_DEBUG_ITEM_ALPHA")) {
		int32_t dbg_item_number = item - items;
		if (atoi(dbg_spec) == dbg_item_number) {
			int16_t dbg_room = item->room_number;
			FLOOR_INFO* dbg_floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &dbg_room);
			int32_t dbg_floor_h = GetHeight(dbg_floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
			fprintf(stderr, "ITEMFLOOR: item=%d item_y=%d floor_height=%d buried_by=%d\n",
			        dbg_item_number, item->pos.y_pos, dbg_floor_h, dbg_floor_h - item->pos.y_pos);
			fprintf(stderr, "ITEMCLIP: item=%d clip=%d frac=%d nmeshes=%d mesh_index=%d object_mip=%d "
			        "mesh_bits=%#x meshswap_meshbits=%#x "
			        "mxptr=(M03=%.1f,M13=%.1f,M23=%.1f) window=(l=%d,r=%d,t=%d,b=%d) frm0_bbox=(%d,%d,%d,%d,%d,%d) "
			        "mesh0=%p mesh1=%p\n",
			        dbg_item_number, clip, frac, obj->nmeshes, obj->mesh_index, obj->object_mip,
			        (uint32_t)item->mesh_bits, (uint32_t)item->meshswap_meshbits,
			        (double)mMXPtr[M03], (double)mMXPtr[M13], (double)mMXPtr[M23],
			        phd_left, phd_right, phd_top, phd_bottom,
			        frm[0][0], frm[0][1], frm[0][2], frm[0][3], frm[0][4], frm[0][5],
			        (void*)meshes[obj->mesh_index], (void*)meshes[obj->mesh_index + 1]);
			fflush(stderr);
		}
	}

	if (T4P_GETENV("T4P_DEBUG_FENCE_BBOX")) {
		int32_t item_number = item - items;
		if (item_number == 682 || item_number == 683 || item_number == 684 || item_number == 685 || item_number == 686 || item_number == 696 || item_number == 697) {
			static bool printed2[698] = {};
			if (!printed2[item_number]) {
				printed2[item_number] = true;
				MESH_DATA* meshptr = (MESH_DATA*)meshes[obj->mesh_index];
				fprintf(stderr, "FENCEBBOX2: item=%d clip=%d depth_M23=%f nmeshes=%d mesh_index=%d bone_index=%d mesh_ptr=%p mesh_hdr(x=%d,y=%d,z=%d,r=%d,flags=%d,nVerts=%d,nNorms=%d,ngt4=%u,ngt3=%u,Buffer=%p,Normals=%p) frac=%d\n",
				        item_number, clip, mMXPtr[M23], obj->nmeshes, obj->mesh_index, obj->bone_index, (void*)meshptr,
				        meshptr ? meshptr->x : 0, meshptr ? meshptr->y : 0, meshptr ? meshptr->z : 0, meshptr ? meshptr->r : 0,
				        meshptr ? meshptr->flags : 0, meshptr ? meshptr->nVerts : 0, meshptr ? meshptr->nNorms : 0,
				        meshptr ? (unsigned)meshptr->ngt4 : 0, meshptr ? (unsigned)meshptr->ngt3 : 0,
				        meshptr ? (void*)meshptr->Buffer : nullptr, meshptr ? (void*)meshptr->Normals : nullptr, frac);
				fflush(stderr);
			}
		}
	}

	if (clip) {
		CalculateObjectLighting(item, frm[0]);

		if (!item->data)
			data = no_rotation;
		else
			data = (int16_t*)item->data;

		// TEMP DEBUG (Kitten3 sentry "frozen" repro): confirm the draw side
		// consumes the creature joint values the control writes - splits "the
		// sweep is not rendered" from "the sweep rotates an axis this custom
		// model cannot show".
		if (T4P_GETENV("T4P_DEBUG_SENTRY") && item->object_number == SENTRY_GUN && !(GlobalCounter % 30)) {
			fprintf(stderr, "SENTRYDRAW: gc=%u item=%d data=[%d,%d,%d,%d] bones_flags=[%#x,%#x,%#x,%#x]\n",
			        (uint32_t)GlobalCounter, (int32_t)(item - items),
			        data[0], data[1], data[2], data[3],
			        bones[obj->bone_index], bones[obj->bone_index + 4],
			        bones[obj->bone_index + 8], bones[obj->bone_index + 12]);
			fflush(stderr);
		}

		bit = 1;
		meshpp = &meshes[obj->mesh_index];
		bone = &bones[obj->bone_index];

		if (frac) {
			InitInterpolate(frac, rate);
			phd_TranslateRel_ID(frm[0][6], frm[0][7], frm[0][8], frm[1][6], frm[1][7], frm[1][8]);
			rot = frm[0] + 9;
			rot2 = frm[1] + 9;
			gar_RotYXZsuperpack_I(&rot, &rot2, 0);

			// FLEP's vertex shader subject (log 898; the exe's two branches,
			// first mesh 0x44F775 / 0x44F993, each bone 0x44F7BE / 0x44F9DA):
			// the slot, and the mesh - 0 here, the bone's number + 1 in the
			// loop; a gun flash is GUN_FLASH's mesh 0 (0x44F8E0 / 0x44FB33).
			NGFlepVSSubject(item->object_number, 0);

			if (item->mesh_bits & 1) {
				if (item->meshswap_meshbits & 1)
					phd_PutPolygons_I(meshpp[1], clip);
				else
					phd_PutPolygons_I(meshpp[0], clip);
			}

			meshpp += 2;

			for (int32_t i = 0; i < obj->nmeshes - 1; i++, bone += 4, meshpp += 2) {
				if (bone[0] & POP_BONE_FLAG)
					phd_PopMatrix_I();

				if (bone[0] & PUSH_BONE_FLAG)
					phd_PushMatrix_I();

				NGFlepVSSubject(item->object_number, i + 1);
				phd_TranslateRel_I(bone[1], bone[2], bone[3]);
				gar_RotYXZsuperpack_I(&rot, &rot2, 0);

				if (bone[0] & (X_ROTATION_FLAG | Y_ROTATION_FLAG | Z_ROTATION_FLAG)) {
					if (bone[0] & Y_ROTATION_FLAG)
						phd_RotY_I(*data++);

					if (bone[0] & X_ROTATION_FLAG)
						phd_RotX_I(*data++);

					if (bone[0] & Z_ROTATION_FLAG)
						phd_RotZ_I(*data++);
				}

				bit <<= 1;


				if (bit & item->mesh_bits) {
					if (bit & item->meshswap_meshbits)
						phd_PutPolygons_I(meshpp[1], clip);
					else
						phd_PutPolygons_I(meshpp[0], clip);
				}

				// Plugin_ObjectHelper's hook at 0x44FAB5: for a slot a plugin
				// registered, the plugin says which bite (if any) flashes here.
				const BITE_INFO* flash = bite;
				bool flash_here = item->fired_weapon && i == bite->mesh_num - 1;
				if (item->fired_weapon && NGTokyoSUGunFlashBite(item, i + 1, &flash)) {
					flash_here = flash != NULL;
				}

				if (flash_here) {
					rnd = GetRandomDraw();
					phd_PushMatrix_I();
					phd_TranslateRel_I(flash->x, flash->y, flash->z);
					phd_RotYXZ_I(0, -0x3FFC, int16_t((rnd << W2V_SHIFT) + (rnd >> 2) - 4096));
					mInterpolateMatrix();
					//empty func call here
					NGFlepVSSubject(GUN_FLASH, 0);
					phd_PutPolygons(meshes[objects[GUN_FLASH].mesh_index], clip);
					phd_PopMatrix_I();
					item->fired_weapon--;
				}
			}
		} else {
			phd_TranslateRel(frm[0][6], frm[0][7], frm[0][8]);
			rot = frm[0] + 9;
			gar_RotYXZsuperpack(&rot, 0);

			if (g_t4p_debug_watch_item == t4p_debug_item_number) {
				MESH_DATA* dbg_mesh0 = (MESH_DATA*)meshpp[0];
				fprintf(stderr, "PUTPOLY: item=%d clip=%d meshbits1=%d meshpp0=%p nVerts=%d nNorms=%d ngt4=%u ngt3=%u obj_nmeshes=%d mesh_index=%d\n",
				        t4p_debug_item_number, clip, (int32_t)(item->mesh_bits & 1), (void*)dbg_mesh0,
				        dbg_mesh0 ? dbg_mesh0->nVerts : -1, dbg_mesh0 ? dbg_mesh0->nNorms : -1,
				        dbg_mesh0 ? (unsigned)dbg_mesh0->ngt4 : 0, dbg_mesh0 ? (unsigned)dbg_mesh0->ngt3 : 0,
				        obj->nmeshes, obj->mesh_index);
				fflush(stderr);
			}

			NGFlepVSSubject(item->object_number, 0);   // FLEP's subject, as above

			if (item->mesh_bits & 1) {
				if (item->meshswap_meshbits & 1)
					phd_PutPolygons(meshpp[1], clip);
				else
					phd_PutPolygons(meshpp[0], clip);
			}

			meshpp += 2;

			for (int32_t i = 0; i < obj->nmeshes - 1; i++, bone += 4, meshpp += 2) {
				if (bone[0] & POP_BONE_FLAG)
					phd_PopMatrix();

				if (bone[0] & PUSH_BONE_FLAG)
					phd_PushMatrix();

				NGFlepVSSubject(item->object_number, i + 1);
				phd_TranslateRel(bone[1], bone[2], bone[3]);
				gar_RotYXZsuperpack(&rot, 0);

				if (bone[0] & (X_ROTATION_FLAG | Y_ROTATION_FLAG | Z_ROTATION_FLAG)) {
					if (bone[0] & Y_ROTATION_FLAG)
						phd_RotY(*data++);

					if (bone[0] & X_ROTATION_FLAG)
						phd_RotX(*data++);

					if (bone[0] & Z_ROTATION_FLAG)
						phd_RotZ(*data++);
				}

				bit <<= 1;

				if (bit & item->mesh_bits) {
					if (bit & item->meshswap_meshbits)
						phd_PutPolygons(meshpp[1], clip);
					else
						phd_PutPolygons(meshpp[0], clip);
				}

				// Plugin_ObjectHelper's hook at 0x44F88A, as above. Its stub
				// (0x100023c0) translates BEFORE it rotates, where the stock
				// code it replaces rotates first - kept.
				const BITE_INFO* flash = bite;
				bool flash_here = item->fired_weapon && i == bite->mesh_num - 1;
				const bool plugin_flash = item->fired_weapon && NGTokyoSUGunFlashBite(item, i + 1, &flash);
				if (plugin_flash) {
					flash_here = flash != NULL;
				}

				if (flash_here) {
					phd_PushMatrix();
					if (plugin_flash) {
						phd_TranslateRel(flash->x, flash->y, flash->z);
						phd_RotX(-16380);
					} else {
						phd_RotX(-16380);
						phd_TranslateRel(flash->x, flash->y, flash->z);
					}
					//empty func call here
					NGFlepVSSubject(GUN_FLASH, 0);
					phd_PutPolygons(meshes[objects[GUN_FLASH].mesh_index], clip);
					phd_PopMatrix();
					item->fired_weapon--;
				}
			}
		}
	}

	phd_left = 0;
	phd_top = 0;
	phd_right = phd_winwidth;
	phd_bottom = phd_winheight;
	g_t4p_debug_watch_item = -1;
	T4PReflectionScale = 1.0F;
	phd_mxptr = saved_mxptr;
	mMXPtr = saved_mMXPtr;
}

static void DoMirrorStuff(int32_t mirror_id) {
	LARA_ARM larm;
	LARA_ARM rarm;
	int16_t old_anim, old_frame;
	int16_t* old_rhand = lara.mesh_ptrs[LM_RHAND];   // whatever is in it - a mesh-swap trigger may have changed it (log 1041)

	larm = lara.left_arm;
	rarm = lara.right_arm;
	old_anim = lara_item->anim_number;
	old_frame = lara_item->frame_number;

	if (BinocularRange) {
		if (LaserSight) {
			if (lara.gun_type == WEAPON_REVOLVER) {
				lara.left_arm.anim_number = objects[SIXSHOOTER_ANIM].anim_index + 3;
				lara.right_arm.anim_number = objects[SIXSHOOTER_ANIM].anim_index + 3;
				lara.left_arm.frame_number = anims[lara.left_arm.anim_number].frame_base;
				lara.right_arm.frame_number = anims[lara.right_arm.anim_number].frame_base;
			}

			if (lara.gun_type == WEAPON_CROSSBOW) {
				lara.left_arm.anim_number = objects[CROSSBOW_ANIM].anim_index + 2;
				lara.right_arm.anim_number = objects[CROSSBOW_ANIM].anim_index + 2;
				lara.left_arm.frame_number = 0;
				lara.right_arm.frame_number = 0;
			}

			lara.left_arm.frame_base = anims[lara.left_arm.anim_number].frame_ptr;
			lara.right_arm.frame_base = anims[lara.right_arm.anim_number].frame_ptr;
		} else {
			lara_item->anim_number = LARA_ANIM_BINOCS;
			lara_item->frame_number = anims[LARA_ANIM_BINOCS].frame_base;
			lara.mesh_ptrs[LM_RHAND] = meshes[objects[T4PlusGetMeshSwap2SlotID()].mesh_index + 2 * LM_RHAND];
		}
	}

	Draw_Mirror_Lara(mirror_id);

	if (BinocularRange) {
		lara.left_arm = larm;
		lara.right_arm = rarm;

		if (!LaserSight) {
			lara_item->anim_number = old_anim;
			lara_item->frame_number = old_frame;
			lara.mesh_ptrs[LM_RHAND] = old_rhand;
		}
	}
}

void DrawRooms(int16_t CurrentRoom) {
	ROOM_INFO* r;
	int32_t lx, ly, lz;
	int16_t lr;

	current_room = CurrentRoom;
	r = &room[CurrentRoom];
	r->test_left = 0;
	r->test_top = 0;
	phd_left = 0;
	phd_top = 0;
	phd_right = phd_winxmax;
	phd_bottom = phd_winymax;
	r->test_right = phd_winxmax;
	r->test_bottom = phd_winymax;
	outside = r->flags & ROOM_OUTSIDE;
	rain_outside = ((t4p_rain_type == T4P_WEATHER_ENABLED_IN_SPECIFIC_ROOMS && (r->flags & ROOM_RAIN) || t4p_rain_type == T4P_WEATHER_ENABLED_ALL_OUTSIDE) && outside > 0); // T4Plus
	snow_outside = ((t4p_snow_type == T4P_WEATHER_ENABLED_IN_SPECIFIC_ROOMS && (r->flags & ROOM_SNOW) || t4p_snow_type == T4P_WEATHER_ENABLED_ALL_OUTSIDE) && outside > 0); // T4Plus
	ng_snow_horizon_seen = 0;   // TRNG's numeric patch 0x0A (exe 0x44E33F), see t4plus_weather.cpp
	camera_underwater = r->flags & ROOM_UNDERWATER;
	r->bound_active = 2;
	draw_room_list[0] = CurrentRoom;
	room_list_start = 0;
	room_list_end = 1;
	number_draw_rooms = 0;

	if (outside) {
		outside_top = 0;
		outside_left = 0;
		outside_right = phd_winxmax;
		outside_bottom = phd_winymax;
	} else {
		outside_left = phd_winxmax;
		outside_top = phd_winymax;
		outside_bottom = 0;
		outside_right = 0;
	}

	GetRoomBounds();
	InitialiseFogBulbs();
	CreateFXBulbs();

	if (outside) {	//inlined SkyDrawPhase? did it exist?
		int16_t horizon_slot = T4PlusGetHorizonSlotID();

		if (horizon_slot < 0 || !objects[horizon_slot].loaded)
			outside = -1;
		else {
			if (BinocularRange) {
				AlterFOV(DEGREES_TO_ROTATION(DEFAULT_FOV) - (int16_t)BinocularRange);
			}

			phd_PushMatrix();
			phd_TranslateAbs(camera.pos.x, camera.pos.y, camera.pos.z);

			if (gfLevelFlags & GF_LIGHTNING) {
				if (!LightningCount && !LightningRand) {
					if (!(GetRandomDraw() & 127)) {
						LightningCount = (GetRandomDraw() & 0x1F) + 16;
						dLightningRand = (GetRandomDraw() & 0xFF) + 256;
						LightningSFXDelay = (GetRandomDraw() & 3) + 12;
					}
				} else {
					UpdateSkyLightning();

					if (LightningSFXDelay > -1) {
						LightningSFXDelay--;
					}

					if (!LightningSFXDelay) {
						SoundEffect(SFX_THUNDER_RUMBLE, 0, SFX_DEFAULT);
					}
				}
			}

			nPolyType = 6;
			phd_PushMatrix();

			if (!DbgSkyDrop("flat0") && gfLevelFlags & GF_LAYER1) {
				phd_RotY(32760);

				if (gfLevelFlags & GF_LIGHTNING) {
					DrawFlatSky(RGBA(LightningRGB[0], LightningRGB[1], LightningRGB[2], 44), SkyPos, -1536, 4);
				} else {
					DrawFlatSky(*(uint32_t*)&gfLayer1Col, SkyPos, -1536, 4);
				}
			}

			if (gfLevelFlags & GF_LAYER2) {
				DrawFlatSky(0xFF000000 | *(uint32_t*)&gfLayer2Col, SkyPos2, -1536, 2);
			}

			if (gfLevelFlags & GF_LAYER1 || gfLevelFlags & GF_LAYER2) {
				OutputSky();
			}

			phd_PopMatrix();

			if (!DbgSkyDrop("horiz0") && gfLevelFlags & GF_HORIZON &&
			        !(trep_extras.title_logo_on_call && !gfCurrentLevel && trep_title_logo)) {   // 0xC4A28D: no horizon behind the logo
				// FLEP horizon_rotation_speed (Customize category 6): slowly
				// spins the horizon mesh, matching rotate_horizon in the
				// level's own patches.dll. No-op wherever unauthored.
				if (NGFlepHorizonRotationActive())
					NGFlepRotateHorizon();

				phd_PutPolygonSkyMesh(meshes[objects[horizon_slot].mesh_index], -1);
				OutputSky();
			}

			phd_PopMatrix();

			if (BinocularRange) {
				AlterFOV(7 * (2080 - (int16_t)BinocularRange));
			}
		}
	}

	if (objects[T4PlusGetLaraSlotID()].loaded) {
		if (!(lara_item->flags & IFL_INVISIBLE)) {
			nPolyType = 4;

			// TRNG 1.3's patch 0x113 (0x44E5FA): at a transparency of 0 she is not drawn at all, as with no meshes -
			// no shadow, no gun flash; the mirrors below still run (log 1132).
			if (lara_item->mesh_bits && !NGLaraTransparencyHidesLara()) {
				DrawLara(lara_item, false);
				phd_PushMatrix();

				if (lara.right_arm.flash_gun) {
					mMXPtr[M00] = lara_matrices[132 + M00];
					mMXPtr[M01] = lara_matrices[132 + M01];
					mMXPtr[M02] = lara_matrices[132 + M02];
					mMXPtr[M03] = lara_matrices[132 + M03];
					mMXPtr[M10] = lara_matrices[132 + M10];
					mMXPtr[M11] = lara_matrices[132 + M11];
					mMXPtr[M12] = lara_matrices[132 + M12];
					mMXPtr[M13] = lara_matrices[132 + M13];
					mMXPtr[M20] = lara_matrices[132 + M20];
					mMXPtr[M21] = lara_matrices[132 + M21];
					mMXPtr[M22] = lara_matrices[132 + M22];
					mMXPtr[M23] = lara_matrices[132 + M23];
					SetGunFlash(lara.gun_type);
				}

				if (lara.left_arm.flash_gun) {
					mMXPtr[M00] = lara_matrices[168 + M00];
					mMXPtr[M01] = lara_matrices[168 + M01];
					mMXPtr[M02] = lara_matrices[168 + M02];
					mMXPtr[M03] = lara_matrices[168 + M03];
					mMXPtr[M10] = lara_matrices[168 + M10];
					mMXPtr[M11] = lara_matrices[168 + M11];
					mMXPtr[M12] = lara_matrices[168 + M12];
					mMXPtr[M13] = lara_matrices[168 + M13];
					mMXPtr[M20] = lara_matrices[168 + M20];
					mMXPtr[M21] = lara_matrices[168 + M21];
					mMXPtr[M22] = lara_matrices[168 + M22];
					mMXPtr[M23] = lara_matrices[168 + M23];
					SetGunFlash(lara.gun_type);
				}

				phd_PopMatrix();
				DrawGunflashes();
			}

			// (the exe: 0x44E7BE, after Lara's own draw, also when her meshes are off - the
			// binoculars; 0x41D0C0, read in log 784 as a mirror switch, is the LOOK fade - log 1086)
			for (int32_t i = 0; i < t4p_mirror_count; i++) {
				if (lara_item->room_number == t4p_mirror_info[i].mirror_room) {
					DoMirrorStuff(i);
				}
			}
		}
	}

	nPolyType = 0;

	for (int32_t i = 0; i < MAX_DYNAMICS; i++) {
		if (dynamics[i].on) {
			if (dynamics[i].x < 0) {
				dynamics[i].x = 0;
			}

			if (dynamics[i].z < 0) {
				dynamics[i].z = 0;
			}
		}
	}

	// TEMP DEBUG (bench repro): list drawn rooms / skip rooms' geometry.
	// T4P_DEBUG_SKIP_ROOM accepts a comma-separated list, so "is the artifact in
	// any of these rooms?" is one run instead of one per candidate. The skip
	// covers BOTH S_InsertRoom (room mesh) and PrintObjects (statics + items) -
	// gating only the room mesh once made a "not these rooms" verdict that was
	// really "not these rooms' floors and walls".
	if (const char *dbg_roomlist = T4P_GETENV("T4P_DEBUG_ROOMLIST")) {
		// "every" prints each frame, tagged with GlobalCounter, so two frames
		// either side of a visibility change can be diffed (log 666).
		static int32_t dbg_cnt = 0;
		const bool every = strcmp(dbg_roomlist, "every") == 0;
		if (every || ++dbg_cnt % 90 == 0) {
			if (every)
				fprintf(stderr, "gc=%d ", (int32_t)GlobalCounter);
			fprintf(stderr, "ROOMLIST:");
			for (int32_t i = 0; i < number_draw_rooms; i++)
				fprintf(stderr, " %d", draw_rooms[i]);
			fprintf(stderr, "\n");
			// The portal-derived clip window each room will draw with - the
			// left/right/top/bottom consumed by S_InsertRoom and PrintObjects.
			for (int32_t i = 0; i < number_draw_rooms; i++) {
				ROOM_INFO* dbg_r = &room[draw_rooms[i]];
				fprintf(stderr, "ROOMWIN: room=%d win=(l=%d,r=%d,t=%d,b=%d)\n",
				        draw_rooms[i], dbg_r->left, dbg_r->right, dbg_r->top, dbg_r->bottom);
			}
			fflush(stderr);
		}
	}

	for (int32_t i = 0; i < number_draw_rooms; i++) {
		if (T4PDebugShouldSkipRoom(draw_rooms[i]))
			continue;
		S_InsertRoom(draw_rooms[i]);
	}

	if (gfLevelFlags & GF_TRAIN) {
		DrawTrainFloor();
	}

	DrawGunshells();
	nPolyType = 3;

	if (GLOBAL_playing_cutseq) {
		DrawCutSeqActors();
	}

	nPolyType = 6;
	DrawRopeList();
	nPolyType = 3;
	S_DrawSparks();
	// Plugin_ParticleSystem patches this call (0x44E863): S_DrawSparks, then
	// its own DrawParticles (log 790).
	NGParticleSystemDraw();
	lx = lara_item->pos.x_pos;
	ly = lara_item->pos.y_pos;
	lz = lara_item->pos.z_pos;
	lr = lara_item->room_number;
	lara_item->pos.x_pos = camera.pos.x;
	lara_item->pos.y_pos = camera.pos.y;
	lara_item->pos.z_pos = camera.pos.z;
	lara_item->room_number = camera.pos.room_number;
	DoWeather(); // T4Plus
	DoUwEffect();
	S_DrawFires();
	S_DrawSmokeSparks();
	S_DrawSplashes();
	DrawBubbles();
	DrawDebris();
	DrawBlood();
	DrawDrips();
	DrawShockwaves();
	DrawScarabs();
	DrawLocusts();
	DrawLightning();
	S_DrawFootPrints();
	lara_item->pos.x_pos = lx;
	lara_item->pos.y_pos = ly;
	lara_item->pos.z_pos = lz;
	lara_item->room_number = lr;

	if (gfLevelFlags & GF_LENSFLARE) {
		SetUpLensFlare(gfLensFlare.x, gfLensFlare.y - 4096, gfLensFlare.z, 0);
	}

	if (LaserSightActive) {
		DrawLaserSightSprite();
	}

	// TRNG's AnimationSlot= records, at the head of the objects' drawing (its patch 0x12F, 0x44F609).
	NGProcessAnimationSlots(draw_rooms, number_draw_rooms);

	for (int32_t i = 0; i < number_draw_rooms; i++) {
		if (T4PDebugShouldSkipRoom(draw_rooms[i]))
			continue;
		PrintObjects(draw_rooms[i]);
	}
}

void RenderIt(int16_t CurrentRoom) {
	ROOM_INFO* r;

	current_room = CurrentRoom;
	r = &room[CurrentRoom];
	r->test_left = 0;
	r->test_top = 0;
	phd_left = 0;
	phd_top = 0;
	phd_right = phd_winxmax;
	phd_bottom = phd_winymax;
	r->test_right = phd_winxmax;
	r->test_bottom = phd_winymax;
	outside = r->flags & ROOM_OUTSIDE;
	rain_outside = ((t4p_rain_type == T4P_WEATHER_ENABLED_IN_SPECIFIC_ROOMS && (r->flags & ROOM_RAIN) || t4p_rain_type == T4P_WEATHER_ENABLED_ALL_OUTSIDE) & outside); // T4Plus
	camera_underwater = r->flags & ROOM_UNDERWATER;
	r->bound_active = 2;
	draw_room_list[0] = CurrentRoom;
	room_list_start = 0;
	room_list_end = 1;
	number_draw_rooms = 0;

	if (outside) {
		outside_top = 0;
		outside_left = 0;
		outside_right = phd_winxmax;
		outside_bottom = phd_winymax;
	} else {
		outside_left = phd_winxmax;
		outside_top = phd_winymax;
		outside_bottom = 0;
		outside_right = 0;
	}

	GetRoomBounds();
	InitialiseFogBulbs();
	CreateFXBulbs();

	if (outside) {
		int16_t horizon_slot = T4PlusGetHorizonSlotID();

		if (horizon_slot < 0 || !objects[horizon_slot].loaded)
			outside = -1;
		else {
			if (BinocularRange)
				AlterFOV(DEGREES_TO_ROTATION(DEFAULT_FOV) - (int16_t)BinocularRange);

			phd_PushMatrix();
			phd_TranslateAbs(camera.pos.x, camera.pos.y, camera.pos.z);
			nPolyType = 6;
			phd_PushMatrix();

			if (!DbgSkyDrop("flat0") && gfLevelFlags & GF_LAYER1) {
				phd_RotY(32760);

				if (gfLevelFlags & GF_LIGHTNING)
					DrawFlatSky(RGBA(LightningRGB[0], LightningRGB[1], LightningRGB[2], 44), SkyPos, -1536, 4);
				else
					DrawFlatSky(*(uint32_t*)&gfLayer1Col, SkyPos, -1536, 4);
			}

			if (gfLevelFlags & GF_LAYER2)
				DrawFlatSky(0xFF000000 | *(uint32_t*)&gfLayer2Col, SkyPos2, -1536, 2);

			if (gfLevelFlags & GF_LAYER1 || gfLevelFlags & GF_LAYER2)
				OutputSky();

			phd_PopMatrix();

			if (!DbgSkyDrop("horiz0") && gfLevelFlags & GF_HORIZON &&
			        !(trep_extras.title_logo_on_call && !gfCurrentLevel && trep_title_logo)) {   // 0xC4A28D: no horizon behind the logo
				// FLEP horizon_rotation_speed (Customize category 6): slowly
				// spins the horizon mesh, matching rotate_horizon in the
				// level's own patches.dll. No-op wherever unauthored.
				if (NGFlepHorizonRotationActive())
					NGFlepRotateHorizon();

				phd_PutPolygonSkyMesh(meshes[objects[horizon_slot].mesh_index], -1);
				OutputSky();
			}

			phd_PopMatrix();
		}
	}

	nPolyType = 0;

	for (int32_t i = 0; i < number_draw_rooms; i++)
		S_InsertRoom(draw_rooms[i]);

	if (gfLevelFlags & GF_TRAIN)
		DrawTrainFloor();

	for (int32_t i = 0; i < number_draw_rooms; i++) {
		if (T4PDebugShouldSkipRoom(draw_rooms[i]))
			continue;
		PrintObjects(draw_rooms[i]);
	}
}

// TEMP DEBUG: comma-separated room list from T4P_DEBUG_SKIP_ROOM. Consulted by
// both the room-mesh insert and PrintObjects, so a skipped room disappears
// entirely (geometry, statics and items).
bool T4PDebugShouldSkipRoom(int32_t rn) {
	static int32_t dbg_skip_rooms[32];
	static int32_t dbg_skip_room_count = -1;
	if (dbg_skip_room_count == -1) {
		dbg_skip_room_count = 0;
		if (const char* dbg_env = T4P_GETENV("T4P_DEBUG_SKIP_ROOM")) {
			char buf[256];
			strncpy(buf, dbg_env, sizeof(buf) - 1);
			buf[sizeof(buf) - 1] = 0;
			for (char* tok = strtok(buf, ","); tok && dbg_skip_room_count < 32; tok = strtok(NULL, ","))
				dbg_skip_rooms[dbg_skip_room_count++] = atoi(tok);
		}
	}
	for (int32_t k = 0; k < dbg_skip_room_count; k++) {
		if (dbg_skip_rooms[k] == rn)
			return true;
	}
	return false;
}

int32_t DrawPhaseGame() {
	// TEMP DEBUG (title-screen "sinking camera" repro): the camera actually
	// handed to the renderer, which is the ground truth regardless of which
	// subsystem last wrote it.
	static const char* dbg_render_cam = T4P_GETENV("T4P_DEBUG_RENDER_CAMERA");
	if (dbg_render_cam) {
		static int32_t dbg_n = 0;
		if ((dbg_n++ % 150) == 0) {
			fprintf(stderr, "RENDERCAM[%d]: pos=(%d,%d,%d) room=%d target=(%d,%d,%d) type=%d gfLoadRoom=%d\n",
			        dbg_n - 1, camera.pos.x, camera.pos.y, camera.pos.z, (int32_t)camera.pos.room_number,
			        camera.target.x, camera.target.y, camera.target.z, (int32_t)camera.type,
			        (int32_t)gfLoadRoom);
			fflush(stderr);
		}
	}

	// TRNG's Customize=CUST_INNER_SCREENSHOT: the picture stored inside a
	// savegame is a picture of the GAME, so it has to be grabbed here, from a
	// real gameplay frame - not from the menu that writes the save, whose back
	// buffer shows the menu, and not by re-rendering the world inside that
	// menu's loop, which yields nothing in-level (that was two wrong attempts).
	// One grab a second is enough: the picture is a memento of where the player
	// was, and a second of staleness is invisible. Only a level that asks for a
	// screenshot pays for it, which is one installed game.
	{
		static int32_t inner_shot_countdown = 0;
		if (--inner_shot_countdown <= 0) {
			inner_shot_countdown = 30;
			// T4P_DEBUG_NO_INNER_SHOT=1 skips the grab - the A/B switch for
			// "what does the once-a-second read-back cost" (log 714: nothing
			// measurable on the game thread).
			// Not in a frame TRNG's flipeffect 54 keeps frozen: nothing is drawn then, and bgfx's
			// grab of such a frame can come back black (log 884) - the save would keep that picture.
			if (NGInnerScreenshotSize(NULL, NULL) && !T4P_GETENV("T4P_DEBUG_NO_INNER_SHOT") &&
			    NGGetDrawState() != NG_DRAW_STATE_FROZEN) {
				BGFXRequestBackbufferGrab();
			}
		}
	}

	CalcLaraMatrices(0);
	phd_PushUnitMatrix();
	CalcLaraMatrices(1);
	phd_PopMatrix();

	if (GLOBAL_playing_cutseq)
		fix_lara_for_cutseq();

	// A picture over the title's scene (Customize=CUST_BACKGROUND, BKGDT_TITLE, log 1214): the menu,
	// already in the list, is kept for after it, and so is what follows the scene - TRNG draws its
	// texts after the picture. The logo stays with the scene, and is covered with it.
	const bool title_picture = NGTitlePictureShown();
	if (title_picture)
		HoldBackSortList(title_logo_polys);
	int32_t scene_polys = SortCount;

	SetLaraUnderwaterNodes();
	if (NGGetDrawState() != NG_DRAW_STATE_BLANK) {
		DrawRooms(camera.pos.room_number);
		scene_polys = SortCount;
		DrawGameInfo(1);
	} else {
		DrawPsxTile(0, phd_winwidth | (phd_winheight << 16), RGBA(0x00, 0x00, 0x00, 0xff), 2, 0);
	}

	// TRNG legend/subtitle text - after the world so it draws on top (it used
	// to run before DrawPhaseGame and got flushed with the sky; see
	// NGDrawGameflowText's comment). Runs in BLANK frames too: it hides its
	// own drawing then but must keep ticking its display timers.
	NGDrawGameflowText();

	NGDrawPhase(); // TRNG
	NGAkyVMix02LevelFrame();   // its triggers in the title's menus, its screen of numbers (log 1308)
	NGDiaryFinishFrame(scene_polys);

	if (title_picture) {
		HoldBackSortList(scene_polys);
		S_NextListHasTitlePicture();
	}

	S_OutputPolyList();
	camera.number_frames = S_DumpScreen();
	S_AnimateTextures(camera.number_frames);
	return camera.number_frames;
}

void GetRoomBounds() {
	ROOM_INFO* r;
	int16_t* door;
	int32_t rn, drn;

	while (room_list_start != room_list_end) {
		rn = draw_room_list[room_list_start % DRAW_ROOMS_MAX];
		room_list_start++;
		r = &room[rn];
		r->bound_active -= 2;

		if (r->test_left < r->left)
			r->left = r->test_left;

		if (r->test_top < r->top)
			r->top = r->test_top;

		if (r->test_right > r->right)
			r->right = r->test_right;

		if (r->test_bottom > r->bottom)
			r->bottom = r->test_bottom;

		if (!(r->bound_active & 1)) {
			if (number_draw_rooms < DRAW_ROOMS_MAX) {
				draw_rooms[number_draw_rooms] = (int16_t)rn;
				number_draw_rooms++;
			}
			r->bound_active |= 1;

			if (r->flags & ROOM_OUTSIDE)
				outside = ROOM_OUTSIDE;
			// T4Plus
			if ((t4p_rain_type == T4P_WEATHER_ENABLED_IN_SPECIFIC_ROOMS && (r->flags & ROOM_RAIN) || t4p_rain_type == T4P_WEATHER_ENABLED_ALL_OUTSIDE) && outside) // T4Plus
				rain_outside = 1;
		}

		if (r->flags & ROOM_OUTSIDE) {
			if (r->left < outside_left)
				outside_left = r->left;

			if (r->right > outside_right)
				outside_right = r->right;

			if (r->top < outside_top)
				outside_top = r->top;

			if (r->bottom > outside_bottom)
				outside_bottom = r->bottom;
		}

		phd_PushMatrix();
		phd_TranslateAbs(r->x, r->y, r->z);
		door = r->door;

		if (door) {
			for (drn = *door++; drn > 0; drn--) {
				rn = *door++;

				// T4Plus
				if ((t4p_snow_type == T4P_WEATHER_ENABLED_IN_SPECIFIC_ROOMS && (r->flags & ROOM_SNOW) || t4p_snow_type == T4P_WEATHER_ENABLED_ALL_OUTSIDE) && room[rn].flags & ROOM_OUTSIDE) // T4Plus
					snow_outside = 1; // T4Plus

				// TRNG's numeric patch 0x0B (exe 0x44EDB0): any door, into a room with the horizon.
				if (room[rn].flags & ROOM_OUTSIDE)
					ng_snow_horizon_seen = 1;

				if (door[0] * int32_t(r->x + door[3] - mW2V[M03]) +
				        door[1] * int32_t(r->y + door[4] - mW2V[M13]) +
				        door[2] * int32_t(r->z + door[5] - mW2V[M23]) < 0)
					SetRoomBounds(door, rn, r);

				door += 15;
			}
		}

		phd_PopMatrix();
	}
}

// T4P_DEBUG_FAR_PLANE=1 (log 966): what the far plane decides, a line every
// 150 frames - objects tested with no sky in view, how many of them lie beyond
// tomb4's 20480 and pass the far test, how many are culled, how many beyond
// 20480 end up on screen; doorways cut, and how many lie wholly beyond 20480.
//
// Kinds 3 / 4 / 5 (log 967): a room / object / sky vertex in front of the
// camera that the near plane clips although it lies beyond tomb4's 20 - what a
// TRNG game's near plane (its WorldFarView in units) cuts - with `culled` set
// when the vertex would project inside the window (T4PNearOnScreen). Most such
// vertices lie far off to a side, where cutting them changes nothing seen; the
// nearest and the frame count are for those on screen.
bool T4PNearOnScreen(float x, float y, float z) {
	const float zv = f_mpersp / z;
	x = x * zv + f_centerx;
	y = y * zv + f_centery;
	return x >= f_left && x <= f_right && y >= f_top && y <= f_bottom;
}

void T4PFarPlaneTrace(int32_t kind, float z, bool culled) {
	static int32_t tested, beyond_drawn, culled_n, doors_cut, doors_beyond, on_screen;
	static int32_t near_room, near_obj, near_sky, near_seen, near_frames;
	static uint32_t near_gc = 0xffffffff, near_first, near_last;
	static float on_screen_far, near_min;
	static uint32_t slot;
	if (kind == 5) {
		near_sky++;
	} else if (kind == 3 || kind == 4) {
		if (kind == 3)
			near_room++;
		else
			near_obj++;
		if (culled) {
			near_seen++;
			if (near_gc != (uint32_t)GlobalCounter) {
				near_gc = (uint32_t)GlobalCounter;
				if (!near_frames)
					near_first = near_gc;
				near_last = near_gc;
				near_frames++;
			}
			if (near_min == 0.0F || z < near_min)
				near_min = z;
		}
	} else if (kind == 2) {
		on_screen++;
		if (z > on_screen_far)
			on_screen_far = z;
	} else if (kind == 0) {
		tested++;
		if (culled)
			culled_n++;
		else if (z >= 20480.0F)
			beyond_drawn++;
	} else {
		if (culled)
			doors_cut++;
		if (z > 20480.0F)
			doors_beyond++;
	}
	if (GlobalCounter / 150 != slot) {
		slot = GlobalCounter / 150;
		fprintf(stderr, "FAR_PLANE: gc=%u level=%d plane %.0f | objects without sky: %d tested, %d beyond 20480 passed, %d culled, %d beyond 20480 ON SCREEN (farthest %.0f) | doorways: %d cut, %d with all corners beyond 20480 | near plane %.0f cuts beyond 20: %d room + %d object vertices, %d sky; ON SCREEN %d in %d frames, gc %u-%u (nearest %.0f)\n",
		        (uint32_t)GlobalCounter, (int32_t)gfCurrentLevel, (double)f_mzfar, tested, beyond_drawn, culled_n, on_screen, (double)on_screen_far,
		        doors_cut, doors_beyond, (double)f_mznear, near_room, near_obj, near_sky, near_seen, near_frames, near_frames ? near_first : 0, near_frames ? near_last : 0, (double)near_min);
		fflush(stderr);
		tested = beyond_drawn = culled_n = doors_cut = doors_beyond = on_screen = 0;
		near_room = near_obj = near_sky = near_seen = near_frames = 0;
		on_screen_far = near_min = 0.0F;
	}
}

void SetRoomBounds(int16_t* door, int32_t rn, ROOM_INFO* actualRoom) {
	ROOM_INFO* r;
	FVECTOR* v;
	FVECTOR* lastV;
	static FVECTOR vbuf[4];
	float x, y, z, tooNear, tooFar, tL, tR, tT, tB;

	r = &room[rn];

	if (r->left <= actualRoom->test_left && r->right >= actualRoom->test_right && r->top <= actualRoom->test_top && r->bottom >= actualRoom->test_bottom)
		return;

	tL = (float)actualRoom->test_right;
	tR = (float)actualRoom->test_left;
	tB = (float)actualRoom->test_top;
	tT = (float)actualRoom->test_bottom;
	door += 3;
	v = vbuf;
	tooNear = 0;
	tooFar = 0;

	// A door corner beyond the far plane (exe 0x44EF45: the fixed-point depth
	// against phd_zfar; all four, with no sky in view, and the room is not
	// entered). This port compared its float depth - world units - with f_zfar,
	// the FIXED-POINT plane (20480 << 14), so the test never fired, in any game.
	// Since log 966 the depth is compared with f_mzfar, as the exe does
	// (T4PlusApplyFarPlane sets the plane; TRNG games' own since log 967); never
	// short of the player's minimum clip range, and not at all where the level's
	// manifest switches the distance limit off.
	float door_far = f_zfar;
	if (!get_game_mod_level_environment_info(gfCurrentLevel)->disable_distance_limit) {
		door_far = f_mzfar;
		if (door_far < tomb4.minimum_clip_range * float(BLOCK_SIZE))
			door_far = tomb4.minimum_clip_range * float(BLOCK_SIZE);
	}

	for (int32_t i = 0; i < 4; i++, v++, door += 3) {
		v->x = mMXPtr[M00] * door[0] + mMXPtr[M01] * door[1] + mMXPtr[M02] * door[2] + mMXPtr[M03];
		v->y = mMXPtr[M10] * door[0] + mMXPtr[M11] * door[1] + mMXPtr[M12] * door[2] + mMXPtr[M13];
		v->z = mMXPtr[M20] * door[0] + mMXPtr[M21] * door[1] + mMXPtr[M22] * door[2] + mMXPtr[M23];
		x = v->x;
		y = v->y;
		z = v->z;

		if (z <= 0)
			tooNear++;
		else {
			if (z > door_far)
				tooFar++;

			z /= f_mpersp;

			if (z) {
				x = x / z + f_centerx;
				y = y / z + f_centery;
			} else {
				if (x < 0)
					x = (float)phd_left;
				else
					x = (float)phd_right;

				if (y < 0)
					y = (float)phd_top;
				else
					y = (float)phd_bottom;
			}

			if (x - 1 < tL)
				tL = x - 1;

			if (x + 1 > tR)
				tR = x + 1;

			if (y - 1 < tT)
				tT = y - 1;

			if (y + 1 > tB)
				tB = y + 1;
		}
	}

	if (tooNear != 4 && !outside && T4P_GETENV("T4P_DEBUG_FAR_PLANE")) {
		float nearest = vbuf[0].z;
		for (int32_t i = 1; i < 4; i++)
			if (vbuf[i].z < nearest)
				nearest = vbuf[i].z;
		T4PFarPlaneTrace(1, nearest, tooFar == 4);
	}

	if (tooNear == 4 || (tooFar == 4 && !outside && !trep_extras.far_rooms_drawn))
		return;

	if (tooNear > 0) {
		v = vbuf;
		lastV = &vbuf[3];

		for (int32_t i = 0; i < 4; i++, lastV = v, v++) {
			if (lastV->z <= 0 == v->z <= 0)
				continue;

			if (v->x < 0 && lastV->x < 0)
				tL = 0;
			else if (v->x > 0 && lastV->x > 0)
				tR = phd_winxmax;
			else {
				tL = 0;
				tR = phd_winxmax;
			}

			if (v->y < 0 && lastV->y < 0)
				tT = 0;
			else if (v->y > 0 && lastV->y > 0)
				tB = phd_winymax;
			else {
				tT = 0;
				tB = phd_winymax;
			}
		}
	}

	if (tL < actualRoom->test_left)
		tL = actualRoom->test_left;

	if (tR > actualRoom->test_right)
		tR = actualRoom->test_right;

	if (tT < actualRoom->test_top)
		tT = actualRoom->test_top;

	if (tB > actualRoom->test_bottom)
		tB = actualRoom->test_bottom;

	if (tL >= tR || tT >= tB)
		return;

	if (r->bound_active & 2) {
		if (tL < r->test_left)
			r->test_left = (int16_t)tL;

		if (tT < r->test_top)
			r->test_top = (int16_t)tT;

		if (tR > r->test_right)
			r->test_right = (int16_t)tR;

		if (tB > r->test_bottom)
			r->test_bottom = (int16_t)tB;
	} else {
		if (T4PHiddenRoomIsOff(rn))   // flipeffect 88 (TRNG's patch at 0x44F175; log 1242)
			return;

		draw_room_list[room_list_end % DRAW_ROOMS_MAX] = rn;
		room_list_end++;
		r->bound_active |= 2;
		r->test_left = (int16_t)tL;
		r->test_right = (int16_t)tR;
		r->test_top = (int16_t)tT;
		r->test_bottom = (int16_t)tB;
	}
}

void DrawEffect(int16_t fx_num) {
	FX_INFO* fx;
	OBJECT_INFO* obj;
	int16_t* meshp;

	fx = &effects[fx_num];
	obj = &objects[fx->object_number];

	// FLEP's vertex shader subject (0x44F1C0, log 898): the effect's slot, mesh
	// 0 - and for an effect drawn by its frame number (a body part), the stamp
	// it carries in `counter` (0x44F27B).
	NGFlepVSSubject(fx->object_number, 0);

	if (obj->draw_routine && obj->loaded) {
		phd_PushMatrix();
		phd_TranslateAbs(fx->pos.x_pos, fx->pos.y_pos, fx->pos.z_pos);

		if (mMXPtr[M23] > f_mznear && mMXPtr[M23] < f_mzfar) {
			if (NGTokyoSUDrawEffectFacesCamera(fx_num)) {
				// Plugin_ObjectHelper's patch at 0x44F219 (log 866): TokyoSU's
				// Dragon Fire faces the camera and shows the mesh its spawner
				// picked.
				phd_RotYXZ(fx->flag2, fx->flag1, fx->pos.z_rot);
				meshp = meshes[fx->frame_number];
			} else {
				phd_RotYXZ(fx->pos.y_rot, fx->pos.x_rot, fx->pos.z_rot);

				if (obj->nmeshes)
					meshp = meshes[obj->mesh_index];
				else {
					NGFlepVSSubjectFromStamp(fx->counter);
					meshp = meshes[fx->frame_number];
				}
			}

			//empty func call here
			phd_PutPolygons(meshp, -1);
		}

		phd_PopMatrix();
	}
}

void PrintObjects(int16_t room_number) {
	ROOM_INFO* r;
	MESH_INFO* mesh;
	STATIC_INFO* sinfo;
	ITEM_INFO* item;
	OBJECT_INFO* obj;
	FX_INFO* fx;
	int32_t clip;
	int16_t item_number, fx_number;

	// FLEP's "Wibble objects" keys on "PrintObjects is drawing" (log 747).
	struct PrintingObjects {
		PrintingObjects() { NGFlepSetPrintingObjects(true); }
		~PrintingObjects() { NGFlepSetPrintingObjects(false); }
	} printing_objects;

	current_room = room_number;
	nPolyType = 1;
	r = &room[room_number];
	r->bound_active = 0;
	phd_PushMatrix();
	phd_TranslateAbs(r->x, r->y, r->z);

	if (gfLevelFlags & GF_TRAIN) {
		phd_left = 0;
		phd_top = 0;
		phd_right = phd_winxmax + 1;
		phd_bottom = phd_winymax + 1;
	} else {
		phd_left = r->left;
		phd_right = r->right;
		phd_top = r->top;
		phd_bottom = r->bottom;
	}

	mesh = r->mesh;

	for (int32_t i = r->num_meshes; i > 0; i--, mesh++) {
		if (mesh->Flags & 1) {
			// TRNG StaticMIP=: swap this instance's slot for its distance-LOD
			// twin, or drop it entirely beyond its cut-off. Draw-only — the
			// instance keeps its collision, flags and shade either way.
			int32_t eff_static = NGStaticMipEffectiveSlot(mesh->static_number, mesh->x, mesh->y, mesh->z);
			// TEMP DEBUG (dangling-crate cut repro): report MIP drops/swaps too -
			// an instance dropped here never reaches the clip trace below, and
			// "no output" would otherwise read as "not drawn for window reasons".
			{
				static const bool dbg_mip_env = T4P_GETENV("T4P_DEBUG_STATIC_CLIP") != NULL;
				if (dbg_mip_env && (eff_static < 0 || eff_static != mesh->static_number) &&
				        GlobalCounter >= 10 && GlobalCounter < 12) {
					fprintf(stderr, "STATICMIP: room=%d slot=%d eff=%d pos=(%d,%d,%d)\n",
					        room_number, mesh->static_number, eff_static, mesh->x, mesh->y, mesh->z);
					fflush(stderr);
				}
			}
			if (eff_static < 0) {
				continue;
			}
			// A placed static whose slot is not in the level file has mesh 0, which
			// is LARA's hips: the exe draws those in its place (four installed
			// levels, 277 statics; log 1048). An error of the original - nothing is
			// drawn here.
			if (eff_static >= NUMBER_STATIC_OBJECTS || !static_object_loaded[eff_static]) {
				continue;
			}
			phd_PushMatrix();
			phd_TranslateAbs(mesh->x, mesh->y, mesh->z);
			phd_RotY(mesh->y_rot);
			sinfo = &static_objects[eff_static];

			// TRNG per-static SCALE (OCB bit 0x1000 = NG_STATIC_OCB_SCALE): when
			// set, bits 3..11 (mask 0x0FF8) are a scale where 400 = 100%
			// (identity). Applied here - after the Y rotation and BEFORE
			// S_GetObjectBounds - because ScaleCurrentMatrix scales BOTH the draw
			// matrix (phd_mxptr, used by phd_PutPolygons) and the projection
			// matrix (mMXPtr, used by the bounds/clip test); scaling the geometry
			// without scaling the bounds would clip a grown static against its
			// original box.
			//
			// HISTORY: an earlier attempt read the low bits as a PERCENT (div 100),
			// so a stored 1200 became 12x and "blew small props up ... huge flat
			// blocks" in Movement At The Monastery, and was shelved. The correct
			// unit is div 400 (400 == 1.0x): across ABC coldinside (117 scaled
			// statics) and MatM (61) every value is 40..1200 = 0.10x..3.00x. The
			// mask is 0x0FF8 (drops low 3 bits, incl the engine visible bit 0),
			// verified against Tomb_NextGeneration.dll @0x100ced2f. The canes ABC
				// coldinside stores at 560..1200 (1.4x..3.0x) were "canes too small".
			// T4P_DEBUG_STATIC_SCALE_DIV overrides the divisor for A/B tuning;
			// T4P_DEBUG_DISABLE_STATIC_SCALE turns it off.
			static const bool static_scale_disabled = T4P_GETENV("T4P_DEBUG_DISABLE_STATIC_SCALE") != NULL;
			static const int32_t static_scale_div_env = T4P_GETENV("T4P_DEBUG_STATIC_SCALE_DIV") ? atoi(T4P_GETENV("T4P_DEBUG_STATIC_SCALE_DIV")) : 0;
			if (!static_scale_disabled &&
			        get_game_mod_global_info()->trng_statics_extended_ocb &&
			        (mesh->Flags & NG_STATIC_OCB_SCALE)) {
				int32_t divisor = static_scale_div_env > 0 ? static_scale_div_env : NG_STATIC_OCB_SCALE_IDENTITY;
				int32_t scale_units = mesh->Flags & NG_STATIC_OCB_SCALE_MASK;
				// 0 would collapse the static to a point; identity (== divisor) needs
				// no matrix work.
				if (scale_units > 0 && scale_units != divisor) {
					int32_t sfix = (int32_t)(((int64_t)scale_units << W2V_SHIFT) / divisor);
					PHD_VECTOR scale_vec = { sfix, sfix, sfix };
					ScaleCurrentMatrix(&scale_vec);
					if (T4P_GETENV("T4P_DEBUG_STATIC_SCALE")) {
						static int32_t ss_log = 0;
						if (ss_log < 40) {
							ss_log++;
							fprintf(stderr, "STATICSCALE: room=%d slot=%d scale=%d/400=%.2fx pos=(%d,%d,%d)\n",
							        room_number, mesh->static_number, scale_units, scale_units / 400.0,
							        mesh->x, mesh->y, mesh->z);
							fflush(stderr);
						}
					}
				}
			}
			// TEMP DEBUG (dangling-crate cut repro): for one chosen static slot,
			// print which room it draws with, that room's portal clip window and
			// the bounds verdict, plus an OBJBOUNDS line (projected screen bbox)
			// from inside S_GetObjectBounds. "Object cut mid-mesh" should line up
			// with a window edge landing inside the projected bbox.
			static const char* dbg_static_clip_env = T4P_GETENV("T4P_DEBUG_STATIC_CLIP");
			static const int32_t dbg_static_clip_slot =
			    dbg_static_clip_env ? (strcmp(dbg_static_clip_env, "all") ? atoi(dbg_static_clip_env) : -2) : -1;
			const bool dbg_static_clip_hit = dbg_static_clip_slot == -2 ||
			    (dbg_static_clip_slot >= 0 && mesh->static_number == dbg_static_clip_slot);
			if (dbg_static_clip_hit)
				g_t4p_debug_objbounds_verbose = 1;
			clip = S_GetObjectBounds(&sinfo->x_minp);
			if (dbg_static_clip_hit) {
				g_t4p_debug_objbounds_verbose = 0;
				fprintf(stderr, "STATICCLIP: gc=%d room=%d slot=%d pos=(%d,%d,%d) clip=%d win=(l=%d,r=%d,t=%d,b=%d) cam=(%d,%d,%d) camroom=%d\n",
				        GlobalCounter, room_number, mesh->static_number, mesh->x, mesh->y, mesh->z, clip,
				        phd_left, phd_right, phd_top, phd_bottom,
				        camera.pos.x, camera.pos.y, camera.pos.z, camera.pos.room_number);
				fflush(stderr);
			}

			if (clip) {
				// TEMP DEBUG (bench repro): log every drawn static once per second.
				if (T4P_GETENV("T4P_DEBUG_DRAWN_STATICS")) {
					static int32_t dbg_frame_cnt = 0;
					if (GlobalCounter != dbg_frame_cnt) {
						dbg_frame_cnt = GlobalCounter;
					}
					if ((GlobalCounter % 30) == 0) {
						fprintf(stderr, "DRAWSTATIC room=%d static=%d mesh_number=%d pos=(%d,%d,%d) yrot=%d\n",
						        room_number, mesh->static_number, sinfo->mesh_number,
						        mesh->x, mesh->y, mesh->z, mesh->y_rot);
					}
				}
				S_CalculateStaticMeshLight(mesh->x, mesh->y, mesh->z, mesh->shade, r, mesh->static_number);

				// Static transparency (OCB bit 8 = glass, 16 = ice; also set at
				// runtime by flipeffects 164/163 and cleared by 165). TRNG's hook in
				// the static loop (1.3.0.7 0x100d69db) takes the glass alpha when
				// the OCB has 8, else the ice alpha for 16, else 0xff - and 0xff
				// for a SCALE static, whose low bits are a number rather than
				// flags - and writes it shifted into GlobalAlpha. The alphas come
				// from Customize=CUST_STATIC_TRANSPARENCY, factory 0x80 / 0xd0
				// (log 901; an alpha of 0 is an invisible static, as there).
				//
				// The hook also writes the alpha into the exe's IntensitaTrasparenza
				// (0x4AB7BC), which only Lara's fade-in after looking reads (0x41D13A),
				// but TRNG's Patch_A1 (0x100d6a97) puts 0xff back after every room's
				// statics - so she is not left see-through (log 901 thought she was;
				// log 1060). GlobalAlpha is put back below, as there. A1 also cuts
				// tomb4's fade-in after LOOK short in a TRNG game; the port keeps the
				// fade (the port's ruling, log 1060).
				int32_t saved_global_alpha = GlobalAlpha;
				// T4P_DEBUG_DISABLE_STATIC_OCB turns the transparency off so the
				// same viewpoint can be captured with and without it.
				static const bool static_ocb_disabled = T4P_GETENV("T4P_DEBUG_DISABLE_STATIC_OCB") != NULL;
				if (!static_ocb_disabled && get_game_mod_global_info()->trng_statics_extended_ocb && !(mesh->Flags & NG_STATIC_OCB_SCALE) &&
				    (mesh->Flags & (NG_STATIC_OCB_GLASS | NG_STATIC_OCB_ICE))) {
					uint32_t alpha = (mesh->Flags & NG_STATIC_OCB_GLASS) ? NGStaticGlassAlpha() : NGStaticIceAlpha();
					// T4P_DEBUG_STATIC_OPACITY=<percent> overrides both, for tuning
					// and for making the effect unmistakable when verifying.
					if (const char *dbg_op = T4P_GETENV("T4P_DEBUG_STATIC_OPACITY")) {
						const int32_t pct = atoi(dbg_op);
						alpha = (pct >= 0 && pct <= 100) ? (uint32_t)(pct * 255 / 100) : alpha;
					}
					if (alpha < 0xff) {
						GlobalAlpha = (int32_t)(alpha << 24);
						if (T4P_GETENV("T4P_DEBUG_STATIC_TRANSPARENCY")) {
							static int32_t drawn_log = 0;
							if (drawn_log < 6) {
								drawn_log++;
								fprintf(stderr, "STATICTRANS/DRAW: room %d static slot %d flags %#06x -> alpha %u\n",
								        room_number, mesh->static_number, (uint16_t)mesh->Flags, alpha);
								fflush(stderr);
							}
						}
					}
				}

				// TEMP DEBUG (dangling-crate cut repro): dump this static's
				// per-face verdicts for a couple of frames.
				if (dbg_static_clip_hit && GlobalCounter >= 10 && GlobalCounter < 12) {
					fprintf(stderr, "FACEDUMP: begin pos=(%d,%d,%d) win=(l=%d,r=%d,t=%d,b=%d)\n",
					        mesh->x, mesh->y, mesh->z, phd_left, phd_right, phd_top, phd_bottom);
					fflush(stderr);
					g_t4p_dbg_dump_static_faces = 1;
				}
				// FLEP's vertex shader subject (0x44EAF8, log 898): the static
				// slot drawn (what TRNG's patch 0x15E just returned), mesh -1.
				NGFlepVSSubject(eff_static, -1);
				phd_PutPolygons(meshes[sinfo->mesh_number], clip);
				g_t4p_dbg_dump_static_faces = 0;
				GlobalAlpha = saved_global_alpha;
			}

			phd_PopMatrix();
		}
	}

	nPolyType = 2;
	phd_left = 0;
	phd_top = 0;
	phd_right = phd_winxmax + 1;
	phd_bottom = phd_winymax + 1;

	for (item_number = r->item_number; item_number != NO_ITEM; item_number = item->next_item) {
		ClipRoomNum = room_number;
		item = &items[item_number];
		obj = &objects[item->object_number];

		// NGLE
		int16_t fade_override = NGGetFadeOverride(item_number);
		// Action 102's cross fade (log 1252). A body that turns into something fades no further by itself.
		int16_t transform_fade = 0;
		int32_t transform_percent = 0;
		const bool transforming = NGTransformLook(item, &transform_fade, &transform_percent);
		if (transform_fade != 0)
			fade_override = transform_fade;
		if (fade_override != 0)
			item->after_death = fade_override;

		if (const char* dbg_spec = T4P_GETENV("T4P_DEBUG_ITEM_ALPHA")) {
			if (atoi(dbg_spec) == item_number) {
				fprintf(stderr, "ITEMALPHA: item=%d status=%d fade_override=%d after_death=%d fade_dead_enemies=%d "
				        "GlobalAlpha_before=%#x mesh_bits=%#x obj_loaded=%d draw_routine=%p draw_routine_extra=%p\n",
				        item_number, (int32_t)item->status, (int32_t)fade_override, (int32_t)item->after_death,
				        (int32_t)get_game_mod_level_creature_info(gfCurrentLevel)->fade_dead_enemies,
				        (uint32_t)GlobalAlpha, (uint32_t)item->mesh_bits, (int32_t)obj->loaded,
				        (void*)obj->draw_routine, (void*)obj->draw_routine_extra);
				fflush(stderr);
			}
		}

		// T4P_DEBUG_HIDE_ITEMS="<csv of item indices>" - leave these items out
		// of the draw, so "which item is that thing on screen?" is one
		// screenshot per candidate (log 594: the water tank).
		if (const char* dbg_hide = T4P_GETENV("T4P_DEBUG_HIDE_ITEMS")) {
			char a[16], csv[512];
			snprintf(a, sizeof(a), ",%d,", (int32_t)item_number);
			snprintf(csv, sizeof(csv), ",%s,", dbg_hide);
			if (strstr(csv, a))
				continue;
		}

		if (item->status != ITEM_INVISIBLE) {
			if (get_game_mod_level_creature_info(gfCurrentLevel)->fade_dead_enemies || fade_override != 0) {
				// FLEP "Keep dead enemies" (0x44EB98 / 0x44EBE7, log 743): a count of 1
				// neither fades nor runs on.
				if (item->after_death > (NGFlepExePatches()->keep_dead_enemies ? 1 : 0)) {
					GlobalAlpha = 0xFE000000 * item->after_death;
				}
			}

			// TEMP DEBUG (bench repro): log every drawn item once per second.
			if (T4P_GETENV("T4P_DEBUG_DRAWN_ITEMS") && (GlobalCounter % 30) == 0) {
				fprintf(stderr, "DRAWITEM room=%d item=%d obj=%d status=%d pos=(%d,%d,%d) anim=%d frame=%d obj_anim_index=%d obj_frame_base=%p nmeshes=%d\n",
				        room_number, item_number, item->object_number, item->status,
				        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
				        item->anim_number, item->frame_number,
				        obj->anim_index, (void*)obj->frame_base, obj->nmeshes);
				if (item->object_number == BRIDGE_FLAT) {
					int16_t* dbg_fp = anims[item->anim_number].frame_ptr;
					fprintf(stderr, "BRIDGEFRAME ptr=%p words=[%d %d %d %d %d %d | %d %d %d | %04x]\n",
					        (void*)dbg_fp, dbg_fp[0], dbg_fp[1], dbg_fp[2], dbg_fp[3], dbg_fp[4], dbg_fp[5],
					        dbg_fp[6], dbg_fp[7], dbg_fp[8], (uint16_t)dbg_fp[9]);
				}
			}

			if (const char* dbg_spec = T4P_GETENV("T4P_DEBUG_ITEM_ALPHA")) {
				if (atoi(dbg_spec) == item_number) {
					fprintf(stderr, "ITEMALPHA:   at-draw GlobalAlpha=%#x\n", (uint32_t)GlobalAlpha);
					fflush(stderr);
				}
			}

			if (obj->draw_routine)
				obj->draw_routine(item);

			if (obj->draw_routine_extra)
				obj->draw_routine_extra(item);

			GlobalAlpha = 0xFF000000;
		}

		if (!transforming && item->after_death < 128 && item->after_death > (NGFlepExePatches()->keep_dead_enemies ? 1 : 0))
			item->after_death++;

		if (item->after_death == 128) {
			if (get_game_mod_level_creature_info(gfCurrentLevel)->fade_dead_enemies) {
				KillItem(item_number);
			}
		}
	}

	nPolyType = 3;

	for (fx_number = r->fx_number; fx_number != NO_ITEM; fx_number = fx->next_fx) {
		fx = &effects[fx_number];
		DrawEffect(fx_number);
	}

	phd_PopMatrix();
	r->left = phd_winxmax;
	r->top = phd_winymax;
	r->right = 0;
	r->bottom = 0;
}

int32_t GetFrames(ITEM_INFO* item, int16_t* frm[], int32_t* rate) {
	ANIM_STRUCT* anim;
	int32_t frame, size, frac, num;

	// T4Plus: Animation safety check
	if (item->anim_number < 0 || item->anim_number >= num_anims) {
		platform_fatal_error("GetBoundsAccurate: item animation data is invalid.");
		return 0;
	}

	anim = &anims[item->anim_number];
	frm[0] = anim->frame_ptr;
	frm[1] = anim->frame_ptr;
	*rate = anim->interpolation & 0xFF;
	frame = item->frame_number - anim->frame_base;
	size = anim->interpolation >> 8;
	frm[0] += size * (frame / *rate);
	frm[1] = frm[0] + size;
	frac = frame % *rate;


	// A link or a state change to a frame the animation does not have (Coyote
	// Creek 2's PUZZLE_HOLE8, The Quest of Gold's SWITCH_TYPE8: frame 21072 of
	// 43) can lead outside the level's frame table, where the exe reads whatever
	// is there. Frames outside the table are the animation's first (log 1048).
	const int32_t frame_words = size > 9 ? size : 9;
	if (frm[0] < frames || frm[0] + frame_words > frames + num_frame_words) {
		frm[0] = anim->frame_ptr;
		frm[1] = anim->frame_ptr;
		return 0;
	}

	if (!frac)
		return 0;

	if (frm[1] < frames || frm[1] + frame_words > frames + num_frame_words)
		frm[1] = frm[0];

	num = *rate * (frame / *rate + 1);

	if (num > anim->frame_end)
		*rate = *rate + anim->frame_end - num;

	return frac;
}

int16_t* GetBoundsAccurate(ITEM_INFO* item) {
	int16_t* bptr;
	int16_t* frmptr[2];
	int32_t rate, frac;
	static int16_t interpolated_bounds[6];

	// T4Plus: Animation safety check
	if (item->anim_number < 0 || item->anim_number >= num_anims) {
		platform_fatal_error("GetBoundsAccurate: item animation data is invalid.");
		return nullptr;
	}

	frac = GetFrames(item, frmptr, &rate);

	if (!frac)
		return frmptr[0];

	bptr = interpolated_bounds;

	for (int32_t i = 0; i < 6; i++) {
		bptr[i] = int16_t(*frmptr[0] + (*frmptr[1] - *frmptr[0]) * frac / rate);
		frmptr[0]++;
		frmptr[1]++;
	}

	return interpolated_bounds;
}

int16_t* GetBestFrame(ITEM_INFO* item) {
	int16_t* frm[2];
	int32_t rate, frac;

	frac = GetFrames(item, frm, &rate);

	if (frac > rate >> 1)
		return frm[1];
	else
		return frm[0];
}

void UpdateSkyLightning() {
	if (LightningCount <= 0) {
		if (LightningRand < 4)
			LightningRand = 0;
		else
			LightningRand -= LightningRand >> 2;
	} else {
		LightningCount--;

		if (LightningCount) {
			dLightningRand = GetRandomDraw() & 0x1FF;
			LightningRand += (dLightningRand - LightningRand) >> 1;
		} else {
			dLightningRand = 0;
			LightningRand = (GetRandomDraw() & 0x7F) + 400;
		}
	}

	for (int32_t i = 0; i < 3; i++) {
		LightningRGB[i] = LightningRGBs[i] + ((LightningRGBs[i] * LightningRand) >> 8);

		if (LightningRGB[i] > 255)
			LightningRGB[i] = 255;
	}
}

TR_FORCE_INLINE void mRotBoundingBoxNoPerspExt(int16_t* bounds, int16_t* rotatedBounds, bool legacy) {
	PHD_VECTOR pos[8];
	int32_t x, y, z;
	int16_t xMin, xMax, yMin, yMax, zMin, zMax;

	xMin = bounds[0];
	xMax = bounds[1];
	yMin = bounds[2];
	yMax = bounds[3];
	zMin = bounds[4];
	zMax = bounds[5];

	pos[0].x = xMin;
	pos[0].y = yMin;
	pos[0].z = zMin;

	pos[1].x = xMax;
	pos[1].y = yMin;
	pos[1].z = zMin;

	pos[2].x = xMin;
	pos[2].y = yMax;
	pos[2].z = zMin;

	pos[3].x = xMax;
	pos[3].y = yMax;
	pos[3].z = zMin;

	pos[4].x = xMin;
	pos[4].y = yMin;
	pos[4].z = zMax;

	pos[5].x = xMax;
	pos[5].y = yMin;
	pos[5].z = zMax;

	pos[6].x = xMin;
	pos[6].y = yMax;
	pos[6].z = zMax;

	pos[7].x = xMax;
	pos[7].y = yMax;
	pos[7].z = zMax;

	xMin = 0x7FFF;
	yMin = 0x7FFF;
	zMin = 0x7FFF;
	xMax = -0x7FFF;
	yMax = -0x7FFF;
	zMax = -0x7FFF;

	for (int32_t i = 0; i < 8; i++) {
		if (!legacy) {
			x = (pos[i].x * phd_mxptr[M00] + pos[i].y * phd_mxptr[M01] + pos[i].z * phd_mxptr[M02]) >> W2V_SHIFT;
			y = (pos[i].x * phd_mxptr[M10] + pos[i].y * phd_mxptr[M11] + pos[i].z * phd_mxptr[M12]) >> W2V_SHIFT;
			z = (pos[i].x * phd_mxptr[M20] + pos[i].y * phd_mxptr[M21] + pos[i].z * phd_mxptr[M22]) >> W2V_SHIFT;
		} else {
			x = (pos[i].x * phd_mxptr[M00] + pos[i].y * phd_mxptr[M01] + pos[i].z * phd_mxptr[M02] + phd_mxptr[M03]) >> W2V_SHIFT;
			y = (pos[i].x * phd_mxptr[M10] + pos[i].y * phd_mxptr[M11] + pos[i].z * phd_mxptr[M12] + phd_mxptr[M13]) >> W2V_SHIFT;
			z = (pos[i].x * phd_mxptr[M20] + pos[i].y * phd_mxptr[M21] + pos[i].z * phd_mxptr[M22] + phd_mxptr[M23]) >> W2V_SHIFT;
		}

		if (x < xMin)
			xMin = (int16_t)x;

		if (x > xMax)
			xMax = (int16_t)x;

		if (y < yMin)
			yMin = (int16_t)y;

		if (y > yMax)
			yMax = (int16_t)y;

		if (z < zMin)
			zMin = (int16_t)z;

		if (z > zMax)
			zMax = (int16_t)z;
	}

	rotatedBounds[0] = xMin;
	rotatedBounds[1] = xMax;
	rotatedBounds[2] = yMin;
	rotatedBounds[3] = yMax;
	rotatedBounds[4] = zMin;
	rotatedBounds[5] = zMax;
}

void mRotBoundingBoxNoPerspLegacy(int16_t* bounds, int16_t* rotatedBounds) {
	mRotBoundingBoxNoPerspExt(bounds, rotatedBounds, true);
}

void mRotBoundingBoxNoPersp(int16_t* bounds, int16_t* rotatedBounds) {
	mRotBoundingBoxNoPerspExt(bounds, rotatedBounds, false);
}

void calc_animating_item_clip_window(ITEM_INFO* item, int16_t* bounds) {
	ROOM_INFO* r;
	int16_t* door;
	int32_t xMin, xMax, yMin, yMax, zMin, zMax;		//object bounds
	int32_t xMinR, xMaxR, yMinR, yMaxR, zMinR, zMaxR;	//room bounds
	int32_t xMinD, xMaxD, yMinD, yMaxD, zMinD, zMaxD;	//door bounds
	int16_t rotatedBounds[6];
	int16_t nDoors;

	r = &room[ClipRoomNum];

	bool t4p_debug_fence_clip = T4P_GETENV("T4P_DEBUG_FENCE_CLIP") && item->object_number == PANEL_DIAGONAL;
	if (t4p_debug_fence_clip) {
		int32_t item_number = item - items;
		fprintf(stderr, "FENCECLIP: item=%d entry phd_before=(%d,%d,%d,%d) ClipRoomNum=%d item_room=%d camera_room=%d\n",
		        item_number, phd_left, phd_right, phd_top, phd_bottom, ClipRoomNum, item->room_number, camera.pos.room_number);
		fflush(stderr);
	}

	// TRNG numeric patch @0x44F2DE: the door-range check's JG becomes JL, so
	// the "take the room window" early-out matches ANIMATING1-16 or
	// object_number >= DOOR_TYPE8 (instead of DOOR_TYPE1..DOOR_TYPE8). Dead in
	// practice - with the companion 0x44F6AC patch (DrawAnimatingItem) only
	// slots below ENEMY_JEEP ever reach this function, and none of those can
	// match - but mirrored literally so the code IS the patched engine.
	if (g_t4p_debug_watch_item == (int32_t)(item - items)) {
		fprintf(stderr, "CLIPWIN: item=%d obj=%d ClipRoomNum=%d r_bounds=(left=%d,right=%d,top=%d,bottom=%d) r_pos=(x=%d,z=%d,ysize=%d,xsize=%d) ANIMATING1=%d ANIMATING16=%d\n",
		        (int32_t)(item - items), item->object_number, ClipRoomNum,
		        r->left, r->right, r->top, r->bottom, r->x, r->z, r->y_size, r->x_size,
		        (int32_t)ANIMATING1, (int32_t)ANIMATING16);
		fflush(stderr);
	}

	if (item->object_number >= ANIMATING1 && item->object_number <= ANIMATING16 ||
	        item->object_number >= DOOR_TYPE8) {
		phd_left = r->left;
		phd_right = r->right;
		phd_top = r->top;
		phd_bottom = r->bottom;
		return;
	}

	phd_PushUnitMatrix();
	phd_RotYXZ(item->pos.y_rot, item->pos.x_rot, item->pos.z_rot);
	phd_SetTrans(0, 0, 0);
	mRotBoundingBoxNoPerspLegacy(bounds, rotatedBounds);
	phd_PopMatrix();

	xMin = item->pos.x_pos + rotatedBounds[0];
	xMax = item->pos.x_pos + rotatedBounds[1];
	yMin = item->pos.y_pos + rotatedBounds[2];
	yMax = item->pos.y_pos + rotatedBounds[3];
	zMin = item->pos.z_pos + rotatedBounds[4];
	zMax = item->pos.z_pos + rotatedBounds[5];

	xMinR = r->x + BLOCK_SIZE;
	xMaxR = xMinR + ((r->y_size - 2) << 10);
	yMinR = r->maxceiling;
	yMaxR = r->minfloor;
	zMinR = r->z + BLOCK_SIZE;
	zMaxR = zMinR + ((r->x_size - 2) << 10);

	if (t4p_debug_fence_clip) {
		int32_t item_number = item - items;
		fprintf(stderr, "FENCECLIP: item=%d bbox_world=(%d,%d,%d,%d,%d,%d) room_bounds=(%d,%d,%d,%d,%d,%d)\n",
		        item_number, xMin, xMax, yMin, yMax, zMin, zMax, xMinR, xMaxR, yMinR, yMaxR, zMinR, zMaxR);
		fflush(stderr);
	}

	if (xMin >= xMinR && xMax <= xMaxR && yMin >= yMinR && yMax <= yMaxR && zMin >= zMinR && zMax <= zMaxR) {
		phd_left = r->left;
		phd_right = r->right;
		phd_top = r->top;
		phd_bottom = r->bottom;
		if (t4p_debug_fence_clip) {
			fprintf(stderr, "FENCECLIP: item=%d branch=FULLY_INSIDE_ROOM phd=(%d,%d,%d,%d)\n", (int32_t)(item - items), phd_left, phd_right, phd_top, phd_bottom);
			fflush(stderr);
		}
		return;
	}

	if (camera.pos.room_number != item->room_number && camera.pos.room_number != ClipRoomNum) {
		door = r->door;
		nDoors = *door++;

		for (; nDoors > 0; nDoors--, door += 16) {
			if (door[0] != camera.pos.room_number)
				continue;

			xMinD = door[4];	//skip door normal
			xMaxD = door[4];
			yMinD = door[5];
			yMaxD = door[5];
			zMinD = door[6];
			zMaxD = door[6];

			if (door[7] < xMinD)
				xMinD = door[7];
			else if (door[7] > xMaxD)
				xMaxD = door[7];

			if (door[8] < yMinD)
				yMinD = door[8];
			else if (door[8] > yMaxD)
				yMaxD = door[8];

			if (door[9] < zMinD)
				zMinD = door[9];
			else if (door[9] > zMaxD)
				zMaxD = door[9];

			if (door[10] < xMinD)
				xMinD = door[10];
			else if (door[10] > xMaxD)
				xMaxD = door[10];

			if (door[11] < yMinD)
				yMinD = door[11];
			else if (door[11] > yMaxD)
				yMaxD = door[11];

			if (door[12] < zMinD)
				zMinD = door[12];
			else if (door[12] > zMaxD)
				zMaxD = door[12];

			if (door[13] < xMinD)
				xMinD = door[13];
			else if (door[13] > xMaxD)
				xMaxD = door[13];

			if (door[14] < yMinD)
				yMinD = door[14];
			else if (door[14] > yMaxD)
				yMaxD = door[14];

			if (door[15] < zMinD)
				zMinD = door[15];
			else if (door[15] > zMaxD)
				zMaxD = door[15];

			xMinD += xMinR - BLOCK_SIZE;
			xMaxD += xMinR - BLOCK_SIZE;
			yMinD += yMinR;
			yMaxD += yMinR;
			zMinD += zMinR - BLOCK_SIZE;
			zMaxD += zMinR - BLOCK_SIZE;

			if (xMinD <= xMax && xMaxD >= xMin && yMinD <= yMax && yMaxD >= yMin && zMinD <= zMax && zMaxD >= zMin)
				break;
		}

		if (!nDoors) {
			phd_left = r->left;
			phd_right = r->right;
			phd_top = r->top;
			phd_bottom = r->bottom;
		}

		if (t4p_debug_fence_clip) {
			fprintf(stderr, "FENCECLIP: item=%d branch=DOOR_LOOP nDoors_remaining=%d phd_after=(%d,%d,%d,%d)\n",
			        (int32_t)(item - items), nDoors, phd_left, phd_right, phd_top, phd_bottom);
			fflush(stderr);
		}
	} else if (t4p_debug_fence_clip) {
		fprintf(stderr, "FENCECLIP: item=%d branch=FALLTHROUGH_NO_DOOR_CHECK phd_unchanged=(%d,%d,%d,%d)\n",
		        (int32_t)(item - items), phd_left, phd_right, phd_top, phd_bottom);
		fflush(stderr);
	}
}

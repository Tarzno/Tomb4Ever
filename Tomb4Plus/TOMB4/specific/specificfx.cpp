// Portions of this file (the centre of FLEP's circle shadow) are transcribed from FLEP's C patches - the source a game's patches.dll
// carries, published as Plugin_FlexiblePatcher/source/plugin_patcher/patches.cpp
// in https://github.com/FlexiblePatcher/FlexiblePatcher under the GNU General
// Public License version 3 (Plugin_FlexiblePatcher/source/LICENSE.txt).
// Adapted for Tomb4Plus in 2026 (logs 991 / 992).

#include "../tomb4/pch.h"
#include <chrono>
#include "../game/trng/trng_flep_patches.h"
#include "../game/trng/trng_script_parser.h"
#include "../game/trng/trng_darts.h"
#include "specificfx.h"
#include "trng_background.h"
#include "3dmath.h"
#include "../game/delstuff.h"
#include "../game/control.h"
#include "function_table.h"
#include "../game/objects.h"
#include "polyinsert.h"
#include "function_stubs.h"
#include "drawroom.h"
#include "winmain.h"
#include "../game/debris.h"
#include "../game/rope.h"
#include "../game/tomb4fx.h"
#include "../game/camera.h"
#include "../game/effect2.h"
#include "gamemain.h"
#include "texture.h"
#include "file.h"
#include "../game/lara.h"
#include "../game/gameflow.h"
#include "../tomb4/tomb4.h"
#include "output.h"
#include "../game/lara_states.h"
#include "../game/deltapak.h"

#include "../game/draw.h"
#include "../tomb4/mod_config.h"

#include "bgfx.h"
#include "../tomb4/tomb4plus/t4plus_objects.h"
#include "../game/trep/trep_extras.h"

#define CIRCUMFERENCE_POINTS 32 // Number of points in the circumference
#define LINE_POINTS	4	//number of points in each grid line
#define POINT_HEIGHT_CORRECTION	196	//if the difference between the floor below Lara and the floor height below the point is greater than this value, point height is corrected to lara's floor level.
#define NUM_TRIS	14	//number of triangles needed to create the shadow (this depends on what shape you're doing)
#define GRID_POINTS	(LINE_POINTS * LINE_POINTS)	//number of points in the whole grid
#define SHADOW_SPRITE_THIRD 0.333333343F	// the exe's 1 / 3 (a float at 0x4BAB7C): FLEP's and TREP's sprite shadow step through the sprite by it (log 1090)

static int32_t ShadowTable[NUM_TRIS * 3] = { //num of triangles * 3 points
	4, 1, 5,
	5, 1, 6,	//top part
	6, 1, 2,
	6, 2, 7,
	//
	8, 4, 9,
	9, 4, 5,
	9, 5, 10,	//middle part
	10, 5, 6,
	10, 6, 11,
	11, 6, 7,
	//
	13, 8, 9,
	13, 9, 14,	//bottom part
	14, 9, 10,
	14, 10, 11
};

static int8_t flare_table[121] = {
//	r, g, b, size, XY?, sprite
	96, 80, 0, 6, 0, 31,
	48, 32, 32, 10, -6, 31,
	32, 24, 24, 18, -1, 31,
	80, 104, 64, 5, -3, 30,
	64, 64, 64, 20, 0, 32,
	96, 56, 56, 14, 0, 11,
	80, 40, 32, 9, 0, 29,
	16, 24, 40, 2, 5, 31,
	8, 8, 24, 7, 8, 31,
	8, 16, 32, 4, 10, 31,
	48, 24, 0, 2, 13, 31,
	40, 96, 72, 1, 16, 11,
	40, 96, 72, 3, 20, 11,
	32, 16, 0, 6, 22, 31,
	32, 16, 0, 9, 23, 30,
	32, 16, 0, 3, 24, 31,
	32, 48, 24, 4, 26, 31,
	8, 40, 112, 3, 27, 11,
	8, 16, 0, 10, 29, 30,
	16, 16, 24, 17, 31, 29,
	-1
};

static uint8_t TargetGraphColTab[48] = {
	0, 0, 255,
	0, 0, 255,
	255, 255, 0,
	255, 255, 0,
	0, 0, 255,
	0, 0, 255,
	255, 255, 0,
	255, 255, 0,
	0, 0, 255,
	0, 0, 255,
	0, 0, 255,
	0, 0, 255,
	255, 255, 0,
	255, 255, 0,
	255, 255, 0,
	255, 255, 0
};

static uint8_t SplashLinks[347] {
	16, 18, 0, 2,
	18, 20, 2, 4,
	20, 22, 4, 6,
	22, 24, 6, 8,
	24, 26, 8, 10,
	26, 28, 10, 12,
	28, 30, 12, 14,
	30, 16, 14, 0,
	//actual links end here
	//the rest is the secret message from Richard Flower, newlines added for readability

	//Tomb Raider IV - The Last Revelation  -- Dedicated to my fiance Jay for putting up with this game taking over our lifes,
	//my step sons Craig,Jamie & Aiden (Show this to your mates at school, they'll believe you now!!),
	//also for my daughters Sophie and Jody - See you in another hex dump - Richard Flower 11/11/1999

	84, 111, 109, 98, 32, 82, 97, 105, 100, 101, 114, 32, 73, 86, 32, 45, 32, 84, 104, 101, 32, 76, 97, 115,
	116, 32, 82, 101, 118, 101, 108, 97, 116, 105, 111, 110, 32, 32, 45, 45, 32, 68, 101, 100, 105, 99, 97, 116,
	101, 100, 32, 116, 111, 32, 109, 121, 32, 102, 105, 97, 110, 99, 101, 32, 74, 97, 121, 32, 102, 111, 114, 32,
	112, 117, 116, 116, 105, 110, 103, 32, 117, 112, 32, 119, 105, 116, 104, 32, 116, 104, 105, 115, 32, 103, 97, 109,
	101, 32, 116, 97, 107, 105, 110, 103, 32, 111, 118, 101, 114, 32, 111, 117, 114, 32, 108, 105, 102, 101, 115, 44,
	109, 121, 32, 115, 116, 101, 112, 32, 115, 111, 110, 115, 32, 67, 114, 97, 105, 103, 44, 74, 97, 109, 105, 101,
	32, 38, 32, 65, 105, 100, 101, 110, 32, 40, 83, 104, 111, 119, 32, 116, 104, 105, 115, 32, 116, 111, 32, 121,
	111, 117, 114, 32, 109, 97, 116, 101, 115, 32, 97, 116, 32, 115, 99, 104, 111, 111, 108, 44, 32, 116, 104, 101,
	121, 39, 108, 108, 32, 98, 101, 108, 105, 101, 118, 101, 32, 121, 111, 117, 32, 110, 111, 119, 33, 33, 41, 44,
	97, 108, 115, 111, 32, 102, 111, 114, 32, 109, 121, 32, 100, 97, 117, 103, 104, 116, 101, 114, 115, 32, 83, 111,
	112, 104, 105, 101, 32, 97, 110, 100, 32, 74, 111, 100, 121, 32, 45, 32, 83, 101, 101, 32, 121, 111, 117, 32, 105,
	110, 32, 97, 110, 111, 116, 104, 101, 114, 32, 104, 101, 120, 32, 100, 117, 109, 112, 32, 45, 32, 82, 105, 99,
	104, 97, 114, 100, 32, 70, 108, 111, 119, 101, 114, 32, 49, 49, 47, 49, 49, 47, 49, 57, 57, 57, 0, 0, 0, 0
};

MESH_DATA* targetMeshP;
int32_t DoFade;

static MESH_DATA* binocsMeshP;
static WATER_DUST uwdust[256];
static int32_t FadeVal;
static int32_t FadeStep;
static int32_t FadeCnt;
static int32_t FadeEnd;

// What S_PrintShadow draws. The player's option names a style or, by default
// since log 739, SHADOW_MODE_GAME = whatever the game's own engine does: the
// TRLE exe's octagon; FLEP's "Smooth shadows" (S_PrintShadow replaced by the
// sprite shadow - the same routine as SHADOW_MODE_PSX_SPRITE, at the patch's
// default parameters); or FLEP's "tomb4 circle shadow" with the patch's own
// divisor and colours. The smooth patch replaces the routine from its first
// instruction, so it wins where a game has both (ABC).
static shadow_mode_enum EffectiveShadowMode() {
	if (tomb4.shadow_mode != SHADOW_MODE_GAME)
		return tomb4.shadow_mode;

	const NG_FLEP_EXE_PATCHES* flep = NGFlepExePatches();

	if (flep->shadow_smooth)
		return SHADOW_MODE_PSX_SPRITE;

	return flep->shadow_circle ? SHADOW_MODE_CIRCLE : SHADOW_MODE_ORIGINAL;
}

// Where a shadow is centred (pos x / z), and the floor height it starts from
// (the return value). The original's routines centre Lara's on her TORSO,
// joint 7, in every state, on the floor under it: the exe's octagon (`push 7`
// at 0x485565 - in every installed exe, the hand-patched ones too), FLEP's
// sprite shadow (stub+0xE8), FLEP's circle (LMX_TORSO in the source its
// patches.dll carries) and TREP's copy (log 964). Upstream moved it to the
// hips, with the item's own position while crawling ("fix shadow positions",
// 2023-02-28); that stays for the player's own styles - circle, faded circle,
// PSX - which are upstream's. `original` false selects it.
static int32_t ShadowCentre(ITEM_INFO* item, bool original, int32_t joint, PHD_VECTOR* pos) {
	const int16_t s = item->current_anim_state;
	int32_t y;

	if (item == lara_item && (original || (s != AS_ALL4S && s != AS_ALL4TURNL && s != AS_ALL4TURNR && s != AS_CRAWL && s != AS_CRAWLBACK))) {
		int16_t room_number;

		pos->x = 0;
		pos->y = 0;
		pos->z = 0;
		GetLaraJointPos(pos, original ? joint : LMX_HIPS);
		room_number = lara_item->room_number;
		y = GetHeight(GetFloor(pos->x, pos->y, pos->z, &room_number), pos->x, pos->y, pos->z);

		if (y == NO_HEIGHT)
			y = item->floor;

		// T4P_DEBUG_LARA_LAMPS=1 also prints where Lara's shadow lies - her own and her double's (log 1243).
		if (T4P_GETENV("T4P_DEBUG_LARA_LAMPS"))
			fprintf(stderr, "LARA_SHADOW: gc=%u Lara at %d,%d room %d, shadow %+d,%+d from her, floor %d\n", (uint32_t)GlobalCounter, item->pos.x_pos,
			        item->pos.z_pos, (int32_t)item->room_number, pos->x - item->pos.x_pos, pos->z - item->pos.z_pos, y);
	} else {
		pos->x = item->pos.x_pos;
		y = item->floor;
		pos->z = item->pos.z_pos;
	}

	return y;
}

// A signed division by a constant as MSVC compiles it, which is how the exe
// sizes a shadow: the high half of n * magic, `sar` by shift, plus one when
// negative. FLEP's smooth shadow keeps the stock `sar edx, 6` with its own
// magic (0x76666667, about / 138.4), TREP's copy 0x66666667 (/ 160).
static int32_t ExeMagicDivide(int32_t n, uint32_t magic, int32_t shift) {
	const int32_t q = (int32_t)(((int64_t)n * (int64_t)(int32_t)magic) >> 32) >> shift;
	return q + (int32_t)((uint32_t)q >> 31);
}

// A shadow grid's point on the floor (its x with row M00, its z with M20) as the exe's octagon, FLEP's two routines and TREP's copy
// compute it: through the INTEGER matrix - which ours keeps beside the float one with the exe's own arithmetic - the fixed sum >> 14,
// floored. A float sum floored as well missed by one unit wherever it lay within a rounding of a whole unit (30 000 - 60 000 out a single
// float holds 1/256), and ours's float turns take another sine table (log 1085); the floor heights asked for are then the exe's (log
// 1090). The grid's places in VIEW space stay on the float matrix: ours's camera is the float one, and the floor is drawn with it.
static int32_t ShadowFloorPoint(int32_t x, int32_t z, int32_t row) {
	return (int32_t)(((int64_t)x * phd_mxptr[row] + (int64_t)z * phd_mxptr[row + 2] + phd_mxptr[row + 3]) >> W2V_SHIFT);
}

static void S_PrintCircleShadow(int16_t size, int16_t* box, ITEM_INFO* item) {
	GFXTLVERTEX* v;
	TEXTURESTRUCT Tex = {};
	PHD_VECTOR pos = {};
	FVECTOR cv[CIRCUMFERENCE_POINTS] = {};
	FVECTOR cp[CIRCUMFERENCE_POINTS] = {};
	FVECTOR ccv = {};
	FVECTOR ccp = {};
	float fx, fy, fz;
	int32_t x, y, z, x1, y1, z1, x2, y2, z2, x3, y3, z3, xSize, zSize, xDist, zDist;
	int16_t s;

	v = MyVertexBuffer;

	// The player's own "circle" / "faded circle" styles keep upstream's
	// constants; the game's own circle (SHADOW_MODE_GAME with FLEP's "tomb4
	// circle shadow") takes the patch's divisor and its two colours.
	const NG_FLEP_EXE_PATCHES* flep = NGFlepExePatches();
	const bool game_circle = tomb4.shadow_mode == SHADOW_MODE_GAME && flep->shadow_circle;
	const int32_t divisor = game_circle ? flep->shadow_circle_divisor : 192;

	xSize = size * (box[1] - box[0]) / divisor;	//x size of grid
	zSize = size * (box[5] - box[4]) / divisor;	//z size of grid
	xDist = xSize / LINE_POINTS;			//distance between each point of the grid on X
	zDist = zSize / LINE_POINTS;			//distance between each point of the grid on Z
	x = xDist + (xDist >> 1);
	z = zDist + (zDist >> 1);

	for (int32_t i = 0; i < CIRCUMFERENCE_POINTS; i++) {
		cp[i].x = float(x * phd_sin(65536 * i / CIRCUMFERENCE_POINTS) >> W2V_SHIFT);
		cp[i].z = float(z * phd_cos(65536 * i / CIRCUMFERENCE_POINTS) >> W2V_SHIFT);
		cv[i].x = cp[i].x;
		cv[i].z = cp[i].z;
	}

	phd_PushUnitMatrix();
	y = ShadowCentre(item, game_circle, LMX_TORSO, &pos);	//position the grid (the game's own circle: FLEP's source)
	y -= 16;
	phd_TranslateRel(pos.x, y, pos.z);
	phd_RotY(item->pos.y_rot);	//rot the grid to correct Y

	// FLEP's source keeps the circle's points on the floor and in view as the fixed sums >> 14 (patches.dll's S_PrintCircleShadow):
	// floored - ours truncated, one unit off for a negative sum; on the floor through the integer matrix as there (log 1090). The
	// circle's own points are whole numbers, which a float holds exactly.
	for (int32_t i = 0; i < CIRCUMFERENCE_POINTS; i++) {
		x = (int32_t)cp[i].x;
		z = (int32_t)cp[i].z;
		cp[i].x = (float)ShadowFloorPoint(x, z, M00);
		cp[i].z = (float)ShadowFloorPoint(x, z, M20);
	}

	ccp.x = (float)(phd_mxptr[M03] >> W2V_SHIFT);
	ccp.z = (float)(phd_mxptr[M23] >> W2V_SHIFT);
	phd_PopMatrix();

	for (int32_t i = 0; i < CIRCUMFERENCE_POINTS; i++) {
		s = item->room_number;
		cp[i].y = (float)GetHeight(GetFloor((int32_t)cp[i].x, item->floor, (int32_t)cp[i].z, &s), (int32_t)cp[i].x, item->floor, (int32_t)cp[i].z);

		if (abs(cp[i].y - item->floor) > POINT_HEIGHT_CORRECTION)
			cp[i].y = (float)item->floor;
	}

	s = item->room_number;
	ccp.y = (float)GetHeight(GetFloor((int32_t)ccp.x, item->floor, (int32_t)ccp.z, &s), (int32_t)ccp.x, item->floor, (int32_t)ccp.z);

	if (abs(ccp.y - item->floor) > POINT_HEIGHT_CORRECTION)
		ccp.y = (float)item->floor;

	phd_PushMatrix();
	phd_TranslateAbs(pos.x, y, pos.z);
	phd_RotY(item->pos.y_rot);

	for (int32_t i = 0; i < CIRCUMFERENCE_POINTS; i++) {
		fx = cv[i].x;
		fy = (cp[i].y - item->floor);
		fz = cv[i].z;
		cv[i].x = mMXPtr[M00] * fx + mMXPtr[M01] * fy + mMXPtr[M02] * fz + mMXPtr[M03];
		cv[i].y = mMXPtr[M10] * fx + mMXPtr[M11] * fy + mMXPtr[M12] * fz + mMXPtr[M13];
		cv[i].z = mMXPtr[M20] * fx + mMXPtr[M21] * fy + mMXPtr[M22] * fz + mMXPtr[M23];
	}

	fy = float(ccp.y - item->floor);
	ccv.x = mMXPtr[M01] * fy + mMXPtr[M03];
	ccv.y = mMXPtr[M11] * fy + mMXPtr[M13];
	ccv.z = mMXPtr[M21] * fy + mMXPtr[M23];
	phd_PopMatrix();

	for (int32_t i = 0; i < CIRCUMFERENCE_POINTS; i++) { // Draw the pizza
		x1 = (int32_t)floorf(cv[i].x);
		y1 = (int32_t)floorf(cv[i].y);
		z1 = (int32_t)floorf(cv[i].z);
		x2 = (int32_t)floorf(cv[(i + 1) % CIRCUMFERENCE_POINTS].x);
		y2 = (int32_t)floorf(cv[(i + 1) % CIRCUMFERENCE_POINTS].y);
		z2 = (int32_t)floorf(cv[(i + 1) % CIRCUMFERENCE_POINTS].z);
		x3 = (int32_t)floorf(ccv.x);
		y3 = (int32_t)floorf(ccv.y);
		z3 = (int32_t)floorf(ccv.z);
		setXYZ3(v, x1, y1, z1, x2, y2, z2, x3, y3, z3, clipflags);

		if (game_circle) {
			// patches.dll's S_PrintCircleShadow: rim = outer, centre = inner;
			// a dying item fades by after_death << 25, floored at 0.
			const uint32_t fade = item->after_death ? (uint32_t)item->after_death << 25 : 0;

			v[0].color = flep->shadow_circle_outer > fade ? flep->shadow_circle_outer - fade : 0;
			v[1].color = v[0].color;
			v[2].color = flep->shadow_circle_inner > fade ? flep->shadow_circle_inner - fade : 0;
		} else if (tomb4.shadow_mode == SHADOW_MODE_PSX_CIRCLE) { //psx like?
			v[0].color = 0x00000000;
			v[1].color = 0x00000000;
			v[2].color = 0xFF000000;
		} else {
			v[0].color = 0x4F000000;
			v[1].color = 0x4F000000;
			v[2].color = 0x4F000000;
		}

		if (item->after_death && !game_circle) {
			if (tomb4.shadow_mode == SHADOW_MODE_PSX_CIRCLE)
				v[2].color = 0xFF000000 - (item->after_death << 24);
			else {
				v[0].color = 0x80000000 - (item->after_death << 24);
				v[1].color = v[0].color;
				v[2].color = v[0].color;
			}
		}

		v[0].specular = 0xFF000000;
		v[1].specular = 0xFF000000;
		v[2].specular = 0xFF000000;
		Tex.flag = 0;
		Tex.tpage = 0;
		Tex.drawtype = 3;
		Tex.u1 = 0;
		Tex.v1 = 0;
		Tex.u2 = 0;
		Tex.v2 = 0;
		Tex.u3 = 0;
		Tex.v3 = 0;
		Tex.u4 = 0;
		Tex.v4 = 0;
		AddTriSorted(v, 0, 1, 2, &Tex, 1);
	}
}

static void S_PrintSpriteShadow(int16_t size, int16_t* box, ITEM_INFO* item) {
	SPRITESTRUCT* sprite;
	GFXTLVERTEX* v;
	TEXTURESTRUCT tex = {};
	PHD_VECTOR pos = {};
	int32_t* sXYZ;
	int32_t* hXZ;
	int32_t* hY;
	float uStep, vStep;
	int32_t sxyz[GRID_POINTS * 3] = {};
	int32_t hxz[GRID_POINTS * 2] = {};
	int32_t hy[GRID_POINTS] = {};
	int32_t p, x, y, z, x1, y1, z1, x2, y2, z2, x3, y3, z3, x4, y4, z4, xSize, zSize, xDist, zDist;
	int16_t s;

	// The game's own "Smooth shadows" (FLEP's routine or TREP's copy), when the
	// shadow option is "as the game": every operand as its image has it - the
	// sprite, the size, the centre, the elevation, the darkness rule, the draw
	// type (logs 815, 964). The player's explicit "PSX sprite" choice keeps
	// this routine's own look.
	const NG_FLEP_EXE_PATCHES* flep = NGFlepExePatches();
	const bool game_rule = tomb4.shadow_mode == SHADOW_MODE_GAME && flep->shadow_smooth_read;
	const int32_t sprite_id = game_rule ? flep->shadow_smooth_sprite : 14;
	const int32_t elevation = game_rule ? flep->shadow_smooth_elevation : -16;
	const int32_t sprite_index = objects[T4PlusGetDefaultSpritesSlotID()].mesh_index + sprite_id;
	uint32_t quad_color = 0xFF2D2D2D;

	if (sprite_index < 0 || sprite_index >= spriteinfo_count)
		return;

	v = MyVertexBuffer;
	sprite = &spriteinfo[sprite_index];
	uStep = (sprite->x2 - sprite->x1) * SHADOW_SPRITE_THIRD;	// (log 1090: the exe's product - a division by 3 rounds otherwise)
	vStep = (sprite->y2 - sprite->y1) * SHADOW_SPRITE_THIRD;

	if (game_rule) {
		xSize = ExeMagicDivide(size * (box[1] - box[0]), flep->shadow_smooth_size_magic, flep->shadow_smooth_size_shift);
		zSize = ExeMagicDivide(size * (box[5] - box[4]), flep->shadow_smooth_size_magic, flep->shadow_smooth_size_shift);
	} else {
		xSize = size * (box[1] - box[0]) / 128;
		zSize = size * (box[5] - box[4]) / 128;
	}

	xDist = xSize / LINE_POINTS;
	zDist = zSize / LINE_POINTS;
	x = -xDist - (xDist >> 1);
	z = zDist + (zDist >> 1);
	sXYZ = sxyz;
	hXZ = hxz;

	for (int32_t i = 0; i < LINE_POINTS; i++, z -= zDist) {
		for (int32_t j = 0; j < LINE_POINTS; j++, sXYZ += 3, hXZ += 2, x += xDist) {
			sXYZ[0] = x;
			sXYZ[2] = z;
			hXZ[0] = x;
			hXZ[1] = z;
		}

		x = -xDist - (xDist >> 1);
	}

	phd_PushUnitMatrix();
	pos.y = ShadowCentre(item, game_rule, game_rule ? flep->shadow_smooth_joint : LMX_HIPS, &pos);

	if (game_rule) {
		// The routine's tail: darkness less an eighth of the item's height over
		// the floor under it, kept within 0..darkness, is the colour dword's
		// ALPHA. FLEP's routine puts it in the three channels as well, and a
		// dying item's channels are darkness - after_death; TREP's corners stay
		// black (the dword's RGB) and a dying item's alpha is 0x80 -
		// after_death. (Both originals keep the low byte of that difference,
		// which wraps to a dark shadow again once after_death passes it -
		// Louvre's darkness 100; floored at 0 here.) FLEP's draw type 5 reads
		// only the channels, TREP's type 3 only the alpha.
		const int32_t darkness = flep->shadow_smooth_darkness;
		int32_t value = darkness - ((pos.y - item->pos.y_pos) >> 3);

		if (value < 0)
			value = 0;

		if (value > darkness)
			value = darkness;

		quad_color = ((uint32_t)value << 24) | flep->shadow_smooth_rgb;

		if (flep->shadow_smooth_value_in_rgb) {
			int32_t c = item->after_death ? flep->shadow_smooth_dying_base - item->after_death : value;

			if (c < 0)
				c = 0;

			quad_color |= (uint32_t)c * 0x010101;
		} else if (item->after_death) {
			int32_t a = flep->shadow_smooth_dying_base - item->after_death;

			if (a < 0)
				a = 0;

			quad_color = (quad_color & 0xFFFFFF) | ((uint32_t)a << 24);
		}
	}

	pos.y += elevation;
	phd_TranslateRel(pos.x, pos.y, pos.z);
	phd_RotY(item->pos.y_rot);
	hXZ = hxz;

	// FLEP's routine and TREP's copy keep the grid's points on the floor and in view as the fixed sums >> 14 (FLEP 0x8144BC / 0x8144BF,
	// 0x8145D3 / 0x814610 / 0x814613 `sar reg,0xe`), like the stock octagon: floored - ours truncated, one unit off for a negative sum
	// (log 1090).
	for (int32_t i = 0; i < GRID_POINTS; i++, hXZ += 2) {
		x = hXZ[0];
		z = hXZ[1];
		hXZ[0] = ShadowFloorPoint(x, z, M00);
		hXZ[1] = ShadowFloorPoint(x, z, M20);
	}

	phd_PopMatrix();

	hXZ = hxz;
	hY = hy;

	for (int32_t i = 0; i < GRID_POINTS; i++, hXZ += 2, hY++) {
		s = item->room_number;
		*hY = GetHeight(GetFloor(hXZ[0], item->floor, hXZ[1], &s), hXZ[0], item->floor, hXZ[1]);

		if (abs(*hY - item->floor) > POINT_HEIGHT_CORRECTION)
			*hY = item->floor;
	}

	phd_PushMatrix();
	phd_TranslateAbs(pos.x, pos.y, pos.z);
	phd_RotY(item->pos.y_rot);
	sXYZ = sxyz;
	hY = hy;

	for (int32_t i = 0; i < GRID_POINTS; i++, sXYZ += 3, hY++) {
		x = sXYZ[0];
		y = *hY - item->floor;
		z = sXYZ[2];
		sXYZ[0] = (int32_t)floorf(mMXPtr[M00] * x + mMXPtr[M01] * y + mMXPtr[M02] * z + mMXPtr[M03]);
		sXYZ[1] = (int32_t)floorf(mMXPtr[M10] * x + mMXPtr[M11] * y + mMXPtr[M12] * z + mMXPtr[M13]);
		sXYZ[2] = (int32_t)floorf(mMXPtr[M20] * x + mMXPtr[M21] * y + mMXPtr[M22] * z + mMXPtr[M23]);
	}

	phd_PopMatrix();

	// Type 5 is FLEP's SRCALPHASAT / INVSRCCOLOR (destination x (1 - colour));
	// TREP's copy draws type 3, alpha blended. Both routines pass 0 (one-sided)
	// to AddQuadSorted.
	tex.drawtype = game_rule ? (uint16_t)flep->shadow_smooth_drawtype : 5;
	tex.tpage = sprite->tpage;
	tex.flag = 0;

	sXYZ = sxyz;

	for (int32_t i = 0; i < LINE_POINTS - 1; i++) {
		for (int32_t j = 0; j < LINE_POINTS - 1; j++) {
			p = (j * 3) + (i * 12);
			x1 = sXYZ[p + 0];
			y1 = sXYZ[p + 1];
			z1 = sXYZ[p + 2];
			x2 = sXYZ[p + 3];
			y2 = sXYZ[p + 4];
			z2 = sXYZ[p + 5];

			p = (j * 3) + ((i + 1) * 12);
			x3 = sXYZ[p + 0];
			y3 = sXYZ[p + 1];
			z3 = sXYZ[p + 2];
			x4 = sXYZ[p + 3];
			y4 = sXYZ[p + 4];
			z4 = sXYZ[p + 5];

			setXYZ4(v, x1, y1, z1, x2, y2, z2, x4, y4, z4, x3, y3, z3, clipflags);

			// FLEP's routine writes a white specular; the exe never adds it
			// there - it draws FLEP's blend types in its additive case, which
			// turns SPECULARENABLE off (0x47F336). TREP's is 0xFF000000.
			for (int32_t k = 0; k < 4; k++) {
				v[k].color = quad_color;
				v[k].specular = 0xFF000000;
			}

			tex.u1 = sprite->x1 + (uStep * j);
			tex.v1 = sprite->y1 + (vStep * i);

			tex.u2 = tex.u1 + uStep;
			tex.v2 = tex.v1;

			tex.u3 = tex.u1 + uStep;
			tex.v3 = tex.v1 + vStep;

			tex.u4 = tex.u1;
			tex.v4 = tex.v1 + vStep;

			AddQuadSorted(v, 0, 1, 2, 3, &tex, game_rule ? flep->shadow_smooth_double_sided : 1);
		}
	}
}

void S_PrintShadow(int16_t size, int16_t* box, ITEM_INFO* item) {
	GFXTLVERTEX* v;
	TEXTURESTRUCT Tex = {};
	PHD_VECTOR pos = {};
	int32_t* sXYZ;
	int32_t* hXZ;
	int32_t* hY;
	int32_t sxyz[GRID_POINTS * 3] = {};
	int32_t hxz[GRID_POINTS * 2] = {};
	int32_t hy[GRID_POINTS] = {};
	int32_t triA, triB, triC;
	int32_t x, y, z, x1, y1, z1, x2, y2, z2, x3, y3, z3, xSize, zSize, xDist, zDist;
	int16_t s;

	const shadow_mode_enum shadow_mode = EffectiveShadowMode();

	if (shadow_mode != SHADOW_MODE_ORIGINAL) {
		if (shadow_mode == SHADOW_MODE_PSX_SPRITE)
			S_PrintSpriteShadow(size, box, item);
		else
			S_PrintCircleShadow(size, box, item);

		return;
	}

	v = MyVertexBuffer;

	xSize = size * (box[1] - box[0]) / 192;	//x size of grid
	zSize = size * (box[5] - box[4]) / 192;	//z size of grid
	xDist = xSize / LINE_POINTS;			//distance between each point of the grid on X
	zDist = zSize / LINE_POINTS;			//distance between each point of the grid on Z
	x = -xDist - (xDist >> 1);
	z = zDist + (zDist >> 1);
	sXYZ = sxyz;
	hXZ = hxz;

	for (int32_t i = 0; i < LINE_POINTS; i++, z -= zDist) {
		for (int32_t j = 0; j < LINE_POINTS; j++, sXYZ += 3, hXZ += 2, x += xDist) {
			sXYZ[0] = x;		//fill shadow XYZ array with the points of the grid
			sXYZ[2] = z;
			hXZ[0] = x;			//fill height XZ array with the points of the grid
			hXZ[1] = z;
		}

		x = -xDist - (xDist >> 1);
	}

	phd_PushUnitMatrix();
	y = ShadowCentre(item, true, LMX_TORSO, &pos);	//position the grid: the exe's own octagon (0x485565)
	y -= 16;
	phd_TranslateRel(pos.x, y, pos.z);
	phd_RotY(item->pos.y_rot);	//rot the grid to correct Y
	hXZ = hxz;

	// The exe's octagon keeps the grid's points and their view coordinates as the fixed sums >> 14 (0x485634 / 0x485637, 0x48573E /
	// 0x485783 / 0x485786 `sar reg,0xe`): down, not towards zero - floorf; upstream's decompilation truncated (log 1076). The points on
	// the floor through the integer matrix, as the exe (log 1090).
	for (int32_t i = 0; i < GRID_POINTS; i++, hXZ += 2) {
		x = hXZ[0];
		z = hXZ[1];
		hXZ[0] = ShadowFloorPoint(x, z, M00);
		hXZ[1] = ShadowFloorPoint(x, z, M20);
	}

	phd_PopMatrix();

	hXZ = hxz;
	hY = hy;

	for (int32_t i = 0; i < GRID_POINTS; i++, hXZ += 2, hY++) {	//Get height on each grid point and store it in hy array
		s = item->room_number;
		*hY = GetHeight(GetFloor(hXZ[0], item->floor, hXZ[1], &s), hXZ[0], item->floor, hXZ[1]);

		if (abs(*hY - item->floor) > POINT_HEIGHT_CORRECTION)
			*hY = item->floor;
	}

	phd_PushMatrix();
	phd_TranslateAbs(pos.x, y, pos.z);
	phd_RotY(item->pos.y_rot);
	sXYZ = sxyz;
	hY = hy;

	for (int32_t i = 0; i < GRID_POINTS; i++, sXYZ += 3, hY++) {
		x = sXYZ[0];
		y = *hY - item->floor;
		z = sXYZ[2];
		sXYZ[0] = (int32_t)floorf(mMXPtr[M00] * x + mMXPtr[M01] * y + mMXPtr[M02] * z + mMXPtr[M03]);
		sXYZ[1] = (int32_t)floorf(mMXPtr[M10] * x + mMXPtr[M11] * y + mMXPtr[M12] * z + mMXPtr[M13]);
		sXYZ[2] = (int32_t)floorf(mMXPtr[M20] * x + mMXPtr[M21] * y + mMXPtr[M22] * z + mMXPtr[M23]);
	}

	phd_PopMatrix();
	sXYZ = sxyz;

	for (int32_t i = 0; i < NUM_TRIS; i++) { //draw triangles
		triA = 3 * ShadowTable[(i * 3) + 0];	//get tri points
		triB = 3 * ShadowTable[(i * 3) + 1];
		triC = 3 * ShadowTable[(i * 3) + 2];
		x1 = sXYZ[triA + 0];
		y1 = sXYZ[triA + 1];
		z1 = sXYZ[triA + 2];
		x2 = sXYZ[triB + 0];
		y2 = sXYZ[triB + 1];
		z2 = sXYZ[triB + 2];
		x3 = sXYZ[triC + 0];
		y3 = sXYZ[triC + 1];
		z3 = sXYZ[triC + 2];
		setXYZ3(v, x1, y1, z1, x2, y2, z2, x3, y3, z3, clipflags);
		v[0].color = 0x4F000000;
		v[1].color = 0x4F000000;
		v[2].color = 0x4F000000;

		if (item->after_death) {
			v[0].color = 0x80000000 - (item->after_death << 24);
			v[1].color = v[0].color;
			v[2].color = v[0].color;
		}

		v[0].specular = 0xFF000000;
		v[1].specular = 0xFF000000;
		v[2].specular = 0xFF000000;
		Tex.flag = 0;
		Tex.tpage = 0;
		Tex.u1 = 0;
		Tex.v1 = 0;
		Tex.u2 = 0;
		Tex.v2 = 0;
		Tex.u3 = 0;
		Tex.v3 = 0;
		Tex.u4 = 0;
		Tex.v4 = 0;
		Tex.drawtype = 3;
		AddTriSorted(v, 0, 1, 2, &Tex, 1);
	}
}

void DrawTrainStrips() {
	DrawTrainFloorStrip(-(BLOCK_SIZE * 20), -(BLOCK_SIZE * 5), &textinfo[aranges[7]], 0x1101010);
	DrawTrainFloorStrip(-(BLOCK_SIZE * 20), (BLOCK_SIZE * 3), &textinfo[aranges[7]], 0x1101010);
	DrawTrainFloorStrip(-(BLOCK_SIZE * 20), -(BLOCK_SIZE * 2), &textinfo[aranges[5]], 0x100800);
	DrawTrainFloorStrip(-(BLOCK_SIZE * 20), (BLOCK_SIZE * 2), &textinfo[aranges[6]], 0x810);
	DrawTrainFloorStrip(-(BLOCK_SIZE * 20), -(BLOCK_SIZE), &textinfo[aranges[3]], 0);
	DrawTrainFloorStrip(-(BLOCK_SIZE * 20), (BLOCK_SIZE), &textinfo[aranges[4]], 0);
	DrawTrainFloorStrip(-(BLOCK_SIZE * 20), 0, &textinfo[aranges[2]], 0);
}

void S_DrawDrawSparks(SPARKS* sptr, int32_t smallest_size, int32_t* xyptr, int32_t* zptr) {
	SPRITESTRUCT* sprite;
	GFXTLVERTEX* v;
	TEXTURESTRUCT tex = {};
	int32_t x1, y1, z1, x2, y2, z2, x3, y3, x4, y4;
	int32_t cR, cG, cB, c1, c2, s1, s2, s1h, s2h, scale;
	int32_t sin, cos, sx1, sx2, sy1, sy2, cx1, cx2, cy1, cy2;

	v = MyVertexBuffer;

	if (sptr->Flags & SF_DEF) {
		z1 = zptr[0];

		// tomb4 0x485EF6 `cmp esi,0x64; jle`: a spark nearer than 100 units to the camera is not
		// drawn (upstream's decompilation had <= 0 - the twin test, log 1075). The same in the
		// fire's sparks, the smoke and the blood.
		if (z1 <= 100)
			return;

		if (z1 >= 0x5000) {
			sptr->On = 0;
			return;
		}

		if (sptr->Flags & SF_SCALE) {
			scale = sptr->Size << sptr->Scalar;
			s1 = ((phd_persp * sptr->Size) << sptr->Scalar) / z1;
			s2 = ((phd_persp * sptr->Size) << sptr->Scalar) / z1;

			if (s1 > scale)
				s1 = scale;
			else if (s1 < smallest_size)
				s1 = smallest_size;

			if (s2 > scale)
				s2 = scale;
			else if (s2 < smallest_size)
				s2 = smallest_size;
		} else {
			s1 = sptr->Size;
			s2 = sptr->Size;
		}

		x1 = xyptr[0];
		y1 = xyptr[1];
		s1h = s1 >> 1;
		s2h = s2 >> 1;

		if (x1 + s1h >= phd_winxmin && x1 - s1h < phd_winxmax && y1 + s2h >= phd_winymin && y1 - s2h < phd_winymax) {
			if (sptr->Flags & SF_ROTATE) {
				sin = rcossin_tbl[sptr->RotAng << 1];
				cos = rcossin_tbl[(sptr->RotAng << 1) + 1];
				// The negative half is the whole size negated and then halved, (-s1) >> 1, as
				// tomb4 does (0x485FEC / 0x486006 `neg; sar 1`): for an odd size one unit more
				// than -(s1 >> 1), which upstream's decompilation took (twin test, log 1075).
				// The smoke and the fire's sparks the same.
				sx1 = (((-s1) >> 1) * sin) >> (W2V_SHIFT - 2);
				sx2 = (s1h * sin) >> (W2V_SHIFT - 2);
				sy1 = (((-s2) >> 1) * sin) >> (W2V_SHIFT - 2);
				sy2 = (s2h * sin) >> (W2V_SHIFT - 2);
				cx1 = (((-s1) >> 1) * cos) >> (W2V_SHIFT - 2);
				cx2 = (s1h * cos) >> (W2V_SHIFT - 2);
				cy1 = (((-s2) >> 1) * cos) >> (W2V_SHIFT - 2);
				cy2 = (s2h * cos) >> (W2V_SHIFT - 2);
				x1 = sx1 - cy1 + xyptr[0];
				x2 = sx2 - cy1 + xyptr[0];
				x3 = sx2 - cy2 + xyptr[0];
				x4 = sx1 - cy2 + xyptr[0];
				y1 = cx1 + sy1 + xyptr[1];
				y2 = cx2 + sy1 + xyptr[1];
				y3 = cx2 + sy2 + xyptr[1];
				y4 = cx1 + sy2 + xyptr[1];
				setXY4(v, x1, y1, x2, y2, x3, y3, x4, y4, z1, clipflags);
			} else {
				x1 = xyptr[0] - s1h;
				x2 = xyptr[0] + s1h;
				y1 = xyptr[1] - s2h;
				y2 = xyptr[1] + s2h;
				setXY4(v, x1, y1, x2, y1, x2, y2, x1, y2, z1, clipflags);
			}

			sprite = &spriteinfo[sptr->Def];

			if (z1 <= 0x3000) {
				cR = sptr->R;
				cG = sptr->G;
				cB = sptr->B;
			} else {
				cR = ((0x5000 - z1) * sptr->R) >> 13;
				cG = ((0x5000 - z1) * sptr->G) >> 13;
				cB = ((0x5000 - z1) * sptr->B) >> 13;
			}

			// T4P_DEBUG_SPARK_DRAW: measure the actual drawn radius + colour of
			// large sparks, to tell apart "clamped huge geometry" from
			// "over-bright additive" (how the ABC coldinside waterfall-mist
			// over-spawn was pinned to Scalar=6 TriggerWaterfallMist particles).
			// getenv is cached - this is the per-spark hot path.
			static const bool spark_draw_trace = T4P_GETENV("T4P_DEBUG_SPARK_DRAW") != NULL;
			if (spark_draw_trace && s1h > 60) {
				fprintf(stderr, "SPARKDRAW s1=%d s1h=%d z1=%d Size=%d Scalar=%d col=(%d,%d,%d) sptrRGB=(%d,%d,%d) Trans=%d Def=%d\n",
				        s1, s1h, z1, (int)sptr->Size, (int)sptr->Scalar, cR, cG, cB,
				        (int)sptr->R, (int)sptr->G, (int)sptr->B, (int)sptr->TransType, (int)sptr->Def);
				fflush(stderr);
			}

			c1 = RGBA(cR, cG, cB, 0xFF);
			v[0].color = c1;
			v[1].color = c1;
			v[2].color = c1;
			v[3].color = c1;
			v[0].specular = 0xFF000000;
			v[1].specular = 0xFF000000;
			v[2].specular = 0xFF000000;
			v[3].specular = 0xFF000000;

			// tomb4 (0x4861E0): any spark with a TransType is additive, one
			// without is alpha-tested. This used to draw TransType 3 - the black
			// smokes - subtractively in every game, which is what FLEP's "Enable
			// new blending modes for particles" does and stock does not: with
			// that patch the drawer takes TransType AS the draw type and the
			// smokes are created with 5 (log 737, trng_flep_patches.h).
			if (NGFlepExePatches()->spark_transtype_is_drawtype)
				tex.drawtype = (int8_t)sptr->TransType;
			else if (sptr->TransType)
				tex.drawtype = 2;
			else
				tex.drawtype = 1;

			tex.tpage = sprite->tpage;
			tex.u1 = sprite->x1;
			tex.v1 = sprite->y1;
			tex.u2 = sprite->x2;
			tex.v2 = sprite->y1;
			tex.u3 = sprite->x2;
			tex.v3 = sprite->y2;
			tex.u4 = sprite->x1;
			tex.v4 = sprite->y2;
			AddQuadSorted(v, 0, 1, 2, 3, &tex, 0);
		}
	} else {
		x1 = xyptr[0];
		y1 = xyptr[1];
		x2 = xyptr[2];
		y2 = xyptr[3];
		z1 = zptr[0];
		z2 = zptr[1];

		if (z1 <= 0x3000) {
			cR = sptr->R;
			cG = sptr->G;
			cB = sptr->B;
		} else {
			cR = ((0x5000 - z1) * sptr->R) >> 13;
			cG = ((0x5000 - z1) * sptr->G) >> 13;
			cB = ((0x5000 - z1) * sptr->B) >> 13;
		}

		c1 = RGBA(cR, cG, cB, 0xFF);
		c2 = RGBA(cR >> 1, cG >> 1, cB >> 1, 0xFF);

		if (ClipLine(x1, y1, z1, x2, y2, z2, phd_winxmin, phd_winymin, phd_winxmax, phd_winymax)) {
			v[0].sx = (float)x1;
			v[0].sy = (float)y1;
			v[0].rhw = f_mpersp / z1 * f_moneopersp;
			v[0].sz = f_a - v[0].rhw * f_boo;
			v[0].color = c1;
			v[0].specular = NGFlepExePatches()->spark_line_specular;   // 0xFF000000 (0x48BC55, log 784)
			v[1].sx = (float)x2;
			v[1].sy = (float)y2;
			v[1].rhw = f_mpersp / z1 * f_moneopersp;
			v[1].sz = f_a - v[1].rhw * f_boo;
			v[1].color = c2;
			v[1].specular = NGFlepExePatches()->spark_line_specular;
			AddLineSorted(v, &v[1], 6);
		}
	}
}

void DrawBikeSpeedo(int32_t ux, int32_t uy, int32_t vel, int32_t maxVel, int32_t turboVel, int32_t size, int32_t unk) { //ux and uy are not used
	GFXTLVERTEX* v;
	float p, x, y, x0, y0, x1, y1;
	int32_t rSize, rVel, rMVel, rTVel, angle;

	v = MyVertexBuffer;

	p = (float)GetFixedScale(1);
	x = float(phd_winwidth - GetFixedScale(80));
	y = float(phd_winheight - GetFixedScale(32));
	rSize = (7 * size) >> 3;
	rVel = abs(vel >> 1);

	if (rVel) {
		rVel += (((rVel - 4096) >> 5) * phd_sin((GlobalCounter & 7) << (W2V_SHIFT - 1))) >> W2V_SHIFT;

		if (rVel < 0)
			rVel = 0;
	}

	rMVel = maxVel >> 1;
	rTVel = turboVel >> 1;
	angle = -0x4000;

	for (int32_t i = 0; i <= rTVel; i += (BLOCK_SIZE * 2)) {
		x0 = ((rSize * (phd_sin(angle + i)) >> (W2V_SHIFT - 1)) - ((rSize * phd_sin(angle + i)) >> (W2V_SHIFT + 1))) * (p + (p / 4.0F));
		y0 = (-(rSize * phd_cos(angle + i)) >> W2V_SHIFT) * (p * 2);
		x1 = ((size * (phd_sin(angle + i)) >> (W2V_SHIFT - 1)) - ((size * phd_sin(angle + i)) >> (W2V_SHIFT + 1))) * (p + (p / 4.0F));
		y1 = (-(size * phd_cos(angle + i)) >> W2V_SHIFT) * (p * 2);

		v[0].sx = x + x0;
		v[0].sy = y + y0;
		v[0].sz = f_mznear;
		v[0].rhw = f_moneoznear;

		v[1].sx = x + x1;
		v[1].sy = y + y1;
		v[1].sz = f_mznear;
		v[1].rhw = f_moneoznear;

		if (i > rMVel) {
			v[0].color = 0xFFFF0000;
			v[1].color = 0xFFFF0000;
		} else {
			v[0].color = 0xFFFFFFFF;
			v[1].color = 0xFFFFFFFF;
		}

		v[0].specular = 0xFF000000;
		v[1].specular = v[0].specular;
		AddLineSorted(v, &v[1], 6);
	}

	size -= size >> 4;
	x0 = ((-4 * (phd_sin(angle + rVel)) >> (W2V_SHIFT - 1)) - ((-4 * phd_sin(angle + rVel)) >> (W2V_SHIFT + 1))) * (p + (p / 4.0F));
	y0 = (-(-4 * phd_cos(angle + rVel)) >> W2V_SHIFT) * (p * 2);
	x1 = ((size * (phd_sin(angle + rVel)) >> (W2V_SHIFT - 1)) - ((size * phd_sin(angle + rVel)) >> (W2V_SHIFT + 1))) * (p + (p / 4.0F));
	y1 = (-(size * phd_cos(angle + rVel)) >> W2V_SHIFT) * (p * 2);

	v[0].sx = x + x0;
	v[0].sy = y + y0;
	v[0].sz = f_mznear;
	v[0].rhw = f_moneoznear;
	v[0].color = 0xFFFF0000;   // the last mark's colour, left standing (exe 0x48A824, 0x48B725)
	v[0].specular = 0xFF000000;

	v[1].sx = x + x1;
	v[1].sy = y + y1;
	v[1].sz = f_mznear;
	v[1].rhw = f_moneoznear;
	v[1].color = 0xFFFF0000;
	v[1].specular = 0xFF000000;
	AddLineSorted(v, &v[1], 6);
}

void Draw2DSprite(int32_t x, int32_t y, int32_t slot, int32_t unused, int32_t unused2) {
	SPRITESTRUCT* sprite;
	GFXTLVERTEX* v;
	TEXTURESTRUCT tex = {};
	int32_t p, x0, y0;

	v = MyVertexBuffer;

	p = GetFixedScale(1);
	sprite = &spriteinfo[objects[T4PlusGetDefaultSpritesSlotID()].mesh_index + slot];
	x0 = int32_t(x + (sprite->width >> 8) * p);
	y0 = int32_t(y + 1 + (sprite->height >> 8) * p);
	setXY4(v, x, y, x0, y, x0, y0, x, y0, (int32_t)f_mznear, clipflags);
	v[0].specular = 0xFF000000;
	v[1].specular = 0xFF000000;
	v[2].specular = 0xFF000000;
	v[3].specular = 0xFF000000;

	v[0].color = 0xFFFFFFFF;   // white, as the exe (0x48B29E)
	v[1].color = 0xFFFFFFFF;
	v[2].color = 0xFFFFFFFF;
	v[3].color = 0xFFFFFFFF;

	tex.drawtype = 1;
	tex.flag = 0;
	tex.tpage = sprite->tpage;
	tex.u1 = sprite->x1;
	tex.v1 = sprite->y1;
	tex.u2 = sprite->x2;
	tex.v2 = sprite->y1;
	tex.u3 = sprite->x2;
	tex.v3 = sprite->y2;
	tex.u4 = sprite->x1;
	tex.v4 = sprite->y2;
	AddQuadClippedSorted(v, 0, 1, 2, 3, &tex, 0);
}

void DrawJeepSpeedo(int32_t ux, int32_t uy, int32_t vel, int32_t maxVel, int32_t turboVel, int32_t size, int32_t spriteSlot) { //ux and uy are not used
	GFXTLVERTEX* v;
	float p, x, y, x0, y0, x1, y1;
	int32_t rSize, rVel, rMVel, rTVel, angle;

	v = MyVertexBuffer;

	p = (float)GetFixedScale(1);
	x = float(phd_winwidth - GetFixedScale(80));
	y = float(phd_winheight - GetFixedScale(32));

	// The exe's jeep dial (0x48B330, log 1041): one sprite - the gear she is in - a mark
	// every 2048 up to the turbo speed, so a quarter circle, and the needle in the colour
	// of the last mark, red, as the motorbike's. Upstream drew the PlayStation's: both
	// gears with the other one dimmed, 17 marks over three eighths of a circle, a blue needle.
	Draw2DSprite(int32_t(x + 24 * p), int32_t(y - 16 * p), spriteSlot + 17, 0, 0);
	rSize = (7 * size) >> 3;
	rVel = abs(vel >> 1);

	if (rVel) {
		rVel += (((rVel - 4096) >> 5) * phd_sin((GlobalCounter & 7) << (W2V_SHIFT - 1))) >> W2V_SHIFT;

		if (rVel < 0)
			rVel = 0;
	}

	rMVel = maxVel >> 1;
	rTVel = turboVel >> 1;
	angle = -0x4000;

	for (int32_t i = 0; i <= rTVel; i += (BLOCK_SIZE * 2)) {
		x0 = ((rSize * (phd_sin(angle + i)) >> (W2V_SHIFT - 1)) - ((rSize * phd_sin(angle + i)) >> (W2V_SHIFT + 1))) * (p + (p / 4.0F));
		y0 = (-(rSize * phd_cos(angle + i)) >> W2V_SHIFT) * (p * 2);
		x1 = ((size * (phd_sin(angle + i)) >> (W2V_SHIFT - 1)) - ((size * phd_sin(angle + i)) >> (W2V_SHIFT + 1))) * (p + (p / 4.0F));
		y1 = (-(size * phd_cos(angle + i)) >> W2V_SHIFT) * (p * 2);

		v[0].sx = x + x0;
		v[0].sy = y + y0;
		v[0].sz = f_mznear;
		v[0].rhw = f_moneoznear;

		v[1].sx = x + x1;
		v[1].sy = y + y1;
		v[1].sz = f_mznear;
		v[1].rhw = f_moneoznear;

		if (i > rMVel) {
			v[0].color = 0xFFFF0000;
			v[1].color = 0xFFFF0000;
		} else {
			v[0].color = 0xFFFFFFFF;
			v[1].color = 0xFFFFFFFF;
		}

		v[0].specular = 0xFF000000;
		v[1].specular = v[0].specular;
		AddLineSorted(v, &v[1], 6);
	}

	size -= size >> 4;
	x0 = ((-4 * (phd_sin(angle + rVel)) >> (W2V_SHIFT - 1)) - ((-4 * phd_sin(angle + rVel)) >> (W2V_SHIFT + 1))) * (p + (p / 4.0F));
	y0 = (-(-4 * phd_cos(angle + rVel)) >> W2V_SHIFT) * (p * 2);
	x1 = ((size * (phd_sin(angle + rVel)) >> (W2V_SHIFT - 1)) - ((size * phd_sin(angle + rVel)) >> (W2V_SHIFT + 1))) * (p + (p / 4.0F));
	y1 = (-(size * phd_cos(angle + rVel)) >> W2V_SHIFT) * (p * 2);

	v[0].sx = x + x0;
	v[0].sy = y + y0;
	v[0].sz = f_mznear;
	v[0].rhw = f_moneoznear;
	v[0].color = 0xFFFF0000;   // the last mark's colour, left standing (exe 0x48A824, 0x48B725)
	v[0].specular = 0xFF000000;

	v[1].sx = x + x1;
	v[1].sy = y + y1;
	v[1].sz = f_mznear;
	v[1].rhw = f_moneoznear;
	v[1].color = 0xFFFF0000;
	v[1].specular = 0xFF000000;
	AddLineSorted(v, &v[1], 6);
}

// A debris vertex colour (RGBONLY: blue in the low byte) through a FLEP vertex
// shader rule's two blends; T4P_DEBUG_FLEP_VS=1 traces the first vertex of a
// recoloured piece twice a second.
static int32_t DebrisVertexShaderColour(const NG_FLEP_VS_RULE *rule, int32_t c, int16_t stamp, int32_t vertex) {
	int32_t bgr[3] = { c & 0xFF, (c >> 8) & 0xFF, (c >> 16) & 0xFF };
	NGFlepVertexShaderBlend(rule, bgr);
	const int32_t out = RGBONLY(bgr[2], bgr[1], bgr[0]);
	static int32_t traced_gc = -1;
	if (vertex == 0 && traced_gc != GlobalCounter && (GlobalCounter % 15) == 0 && T4P_GETENV("T4P_DEBUG_FLEP_VS")) {
		traced_gc = GlobalCounter;
		fprintf(stderr, "T4P_DEBUG_FLEP_VS: gc=%d debris stamp %#06x (slot %d mesh %d) rule %d (type %d): (%d,%d,%d) -> (%d,%d,%d)\n",
		        GlobalCounter, (uint16_t)stamp, (int16_t)(uint16_t)((uint16_t)stamp << 6) >> 6, stamp >> 10,
		        int32_t(rule - NGFlepExePatches()->vertex_shader_rules) + 1, rule->type,
		        (c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF, bgr[2], bgr[1], bgr[0]);
	}
	return out;
}

void DrawDebris() {
	// The view coordinates below are the fixed sum >> 14 in tomb4 (0x487A01 ... `sar reg,0xe`): down, not towards
	// zero - floorf; upstream's decompilation truncated, one unit off left of or above the view's axis (log 1075).
	DEBRIS_STRUCT* dptr;
	TEXTURESTRUCT* tex;
	GFXTLVERTEX* v;
	int32_t* XY;
	int32_t* Z;
	int32_t* offsets;
	int32_t r, g, b, c;
	uint16_t drawbak;

	v = MyVertexBuffer;
	XY = (int32_t*)&tsv_buffer[0];
	Z = (int32_t*)&tsv_buffer[512];
	offsets = (int32_t*)&tsv_buffer[1024];

	for (int32_t i = 0; i < 256; i++) {
		dptr = &debris[i];

		if (!dptr->On)
			continue;

		phd_PushMatrix();
		phd_TranslateAbs(dptr->x, dptr->y, dptr->z);

		// The exe only translates (0x48796F); the two turns are FLEP's "Rotate
		// debris", which upstream had for every game (log 739).
		if (NGFlepExePatches()->debris_rotates) {
			phd_RotY(dptr->YRot << 8);
			phd_RotX(dptr->XRot << 8);
		}

		offsets[0] = dptr->XYZOffsets1[0];
		offsets[1] = dptr->XYZOffsets1[1];
		offsets[2] = dptr->XYZOffsets1[2];
		XY[0] = (int32_t)floorf(mMXPtr[M03] + mMXPtr[M00] * offsets[0] + mMXPtr[M01] * offsets[1] + mMXPtr[M02] * offsets[2]);
		XY[1] = (int32_t)floorf(mMXPtr[M13] + mMXPtr[M10] * offsets[0] + mMXPtr[M11] * offsets[1] + mMXPtr[M12] * offsets[2]);
		Z[0] = (int32_t)floorf(mMXPtr[M23] + mMXPtr[M20] * offsets[0] + mMXPtr[M21] * offsets[1] + mMXPtr[M22] * offsets[2]);

		offsets[0] = dptr->XYZOffsets2[0];
		offsets[1] = dptr->XYZOffsets2[1];
		offsets[2] = dptr->XYZOffsets2[2];
		XY[2] = (int32_t)floorf(mMXPtr[M03] + mMXPtr[M00] * offsets[0] + mMXPtr[M01] * offsets[1] + mMXPtr[M02] * offsets[2]);
		XY[3] = (int32_t)floorf(mMXPtr[M13] + mMXPtr[M10] * offsets[0] + mMXPtr[M11] * offsets[1] + mMXPtr[M12] * offsets[2]);
		Z[1] = (int32_t)floorf(mMXPtr[M23] + mMXPtr[M20] * offsets[0] + mMXPtr[M21] * offsets[1] + mMXPtr[M22] * offsets[2]);

		offsets[0] = dptr->XYZOffsets3[0];
		offsets[1] = dptr->XYZOffsets3[1];
		offsets[2] = dptr->XYZOffsets3[2];
		XY[4] = (int32_t)floorf(mMXPtr[M03] + mMXPtr[M00] * offsets[0] + mMXPtr[M01] * offsets[1] + mMXPtr[M02] * offsets[2]);
		XY[5] = (int32_t)floorf(mMXPtr[M13] + mMXPtr[M10] * offsets[0] + mMXPtr[M11] * offsets[1] + mMXPtr[M12] * offsets[2]);
		Z[2] = (int32_t)floorf(mMXPtr[M23] + mMXPtr[M20] * offsets[0] + mMXPtr[M21] * offsets[1] + mMXPtr[M22] * offsets[2]);

		setXYZ3(v, XY[0], XY[1], Z[0], XY[2], XY[3], Z[1], XY[4], XY[5], Z[2], clipflags);
		phd_PopMatrix();

		// FLEP's vertex shader (0x487964 -> 0x816DD0, log 898): the rule for the
		// slot and mesh the piece was stamped with recolours its three vertex
		// colours before the split (0x816E60 / 0x816EB0 / 0x816F00).
		const NG_FLEP_VS_RULE *piece_rule = NGFlepExePatches()->vertex_shader_base ? NGFlepVertexShaderStampRule(dptr->vs_stamp) : NULL;

		c = dptr->color1 & 0xFF;
		r = ((c * dptr->r) >> 8) + CLRR(dptr->ambient);
		g = ((c * dptr->g) >> 8) + CLRG(dptr->ambient);
		b = ((c * dptr->b) >> 8) + CLRB(dptr->ambient);

		if (r > 255)
			r = 255;

		if (g > 255)
			g = 255;

		if (b > 255)
			b = 255;

		c = RGBONLY(r, g, b);
		if (piece_rule)
			c = DebrisVertexShaderColour(piece_rule, c, dptr->vs_stamp, 0);
		CalcColorSplit(c, &v[0].color);

		c = dptr->color2 & 0xFF;
		r = ((c * dptr->r) >> 8) + CLRR(dptr->ambient);
		g = ((c * dptr->g) >> 8) + CLRG(dptr->ambient);
		b = ((c * dptr->b) >> 8) + CLRB(dptr->ambient);

		if (r > 255)
			r = 255;

		if (g > 255)
			g = 255;

		if (b > 255)
			b = 255;

		c = RGBONLY(r, g, b);
		if (piece_rule)
			c = DebrisVertexShaderColour(piece_rule, c, dptr->vs_stamp, 1);
		CalcColorSplit(c, &v[1].color);

		c = dptr->color3 & 0xFF;
		r = ((c * dptr->r) >> 8) + CLRR(dptr->ambient);
		g = ((c * dptr->g) >> 8) + CLRG(dptr->ambient);
		b = ((c * dptr->b) >> 8) + CLRB(dptr->ambient);

		if (r > 255)
			r = 255;

		if (g > 255)
			g = 255;

		if (b > 255)
			b = 255;

		c = RGBONLY(r, g, b);
		if (piece_rule)
			c = DebrisVertexShaderColour(piece_rule, c, dptr->vs_stamp, 2);
		CalcColorSplit(c, &v[2].color);

		v[0].color |= 0xFF000000;
		v[1].color |= 0xFF000000;
		v[2].color |= 0xFF000000;
		v[0].specular |= 0xFF000000;
		v[1].specular |= 0xFF000000;
		v[2].specular |= 0xFF000000;

		tex = &textinfo[size_t(dptr->TextInfo) & 0x7FFF];
		drawbak = tex->drawtype;

		if (dptr->flags & 1)
			tex->drawtype = 2;

		// A piece carries the fog alpha 0xFF (exe 0x487DB2) and shines through the distance
		// fog; a texture bucket's faces cannot be told apart in this port's shader, so under
		// distance fog an opaque piece goes to the sort list, which can (polyinsert.h).
		if (!tex->drawtype && IsVolumetric())
			AddTriZBuffer(v, 0, 1, 2, tex, 1);
		else if (tex->drawtype <= 2)
			AddTriSorted(v, 0, 1, 2, tex, 1);

		tex->drawtype = drawbak;
	}
}

void DoScreenFade() {
	GFXTLVERTEX* v = nullptr;
	TEXTURESTRUCT tex = {};
	int32_t a = 0;

	v = MyVertexBuffer;
	a = FadeVal << 24;
	FadeVal += FadeStep;
	FadeCnt++;

	if (FadeCnt > 8) {
		DoFade = 2;
		a = FadeEnd << 24;
	}

	v[0].sx = 0;
	v[0].sy = 0;
	v[0].sz = 0;
	v[0].rhw = f_moneoznear;
	v[0].color = a;
	v[0].specular = 0xFF000000;

	v[1].sx = float(phd_winxmax + 1);
	v[1].sy = (float)phd_winymin;
	v[1].sz = 0;
	v[1].rhw = f_moneoznear;
	v[1].color = a;
	v[1].specular = 0xFF000000;

	v[2].sx = float(phd_winxmax + 1);
	v[2].sy = float(phd_winymax + 1);
	v[2].sz = 0;
	v[2].rhw = f_moneoznear;
	v[2].color = a;
	v[2].specular = 0xFF000000;

	v[3].sx = (float)phd_winxmin;
	v[3].sy = float(phd_winymax + 1);
	v[3].sz = 0;
	v[3].rhw = f_moneoznear;
	v[3].color = a;
	v[3].specular = 0xFF000000;

	tex.drawtype = 3;
	tex.flag = 0;
	tex.tpage = 0;
	clipflags[0] = 0;
	clipflags[1] = 0;
	clipflags[2] = 0;
	clipflags[3] = 0;
	AddQuadSorted(v, 0, 1, 2, 3, &tex, 0);
}

void DrawPsxTile(int32_t x_y, int32_t height_width, int32_t color, int32_t u0, int32_t u1) {
	GFXTLVERTEX* v;
	TEXTURESTRUCT tex = {};
	float x, y, z, rhw, w, h;
	int32_t col;
	uint16_t drawtype;

	v = MyVertexBuffer;
	nPolyType = 6;

	if ((color & 0xFF000000) == 0x62000000) {
		drawtype = 3;
		col = color << 24;
	} else {
		drawtype = 2;
		col = color | 0xFF000000;
	}

	if (!gfCurrentLevel) {
		z = f_znear + 10;
		rhw = f_moneoznear + 50;
	} else {
		z = f_znear;
		rhw = f_moneoznear;
	}

	x = float(x_y >> 16);
	y = float(x_y & 0xFFFF);
	w = float(height_width & 0xFFFF);
	h = float(height_width >> 16);

	v[0].sx = x;
	v[0].sy = y;
	v[0].sz = z;
	v[0].rhw = rhw;
	v[0].color = col;
	v[0].specular = 0xFF000000;

	v[1].sx = x + w + 1;
	v[1].sy = y;
	v[1].sz = z;
	v[1].rhw = rhw;
	v[1].color = col;
	v[1].specular = 0xFF000000;

	v[2].sx = x + w + 1;
	v[2].sy = y + h + 1;
	v[2].sz = z;
	v[2].rhw = rhw;
	v[2].color = col;
	v[2].specular = 0xFF000000;

	v[3].sx = x;
	v[3].sy = y + h + 1;
	v[3].sz = z;
	v[3].rhw = rhw;
	v[3].color = col;
	v[3].specular = 0xFF000000;

	tex.drawtype = drawtype;
	tex.flag = 0;
	tex.tpage = 0;
	clipflags[0] = 0;
	clipflags[1] = 0;
	clipflags[2] = 0;
	clipflags[3] = 0;
	AddQuadSorted(v, 0, 1, 2, 3, &tex, 0);
}

void DrawFlash() {
	int32_t r, g, b;

	r = ((FlashFadeR * FlashFader) >> 5) & 0xFF;
	g = ((FlashFadeG * FlashFader) >> 5) & 0xFF;
	b = ((FlashFadeB * FlashFader) >> 5) & 0xFF;
	DrawPsxTile(0, phd_winwidth | (phd_winheight << 16), RGBA(r, g, b, 0x62), 1, 0);
	DrawPsxTile(0, phd_winwidth | (phd_winheight << 16), RGBA(r, g, b, 0xFF), 2, 0);
}

void S_DrawDarts(ITEM_INFO* item) {
	GFXTLVERTEX* v;
	float fx, fy, fz;
	int32_t x1, y1, z1, x2, y2, z2, num, mxx, mxy, mxz;
	float zv;

	// TRNG's patch 0xF5 (log 882): a CUST_DARTS record hides the dart or gives its two colours
	// (the exe's two immediates: the head's colour, and the tail's with both specular words).
	uint32_t head_colour = 0xFF783C14, tail_colour = 0xFF000000;
	if (ng_script_is_trng) {
		const NG_CUST_DARTS *rec = NGCustDartsForDart(item);
		if (NGCustDartsTrace()) {
			static int32_t draw_lines = 0;
			if (draw_lines < 40) {
				draw_lines++;
				fprintf(stderr, "DARTS: gc=%u draw dart %d: record %d%s head %#x tail %#x\n", (uint32_t)GlobalCounter, (int32_t)(item - items),
				        rec ? rec->id : -1, rec && (rec->flags & NG_DRT_HIDE_DART) ? " HIDDEN" : "", rec ? rec->primary : head_colour,
				        rec ? rec->secondary : tail_colour);
			}
		}
		if (rec) {
			if (rec->flags & NG_DRT_HIDE_DART)
				return;
			head_colour = rec->primary;
			tail_colour = rec->secondary;
		}
	}

	v = MyVertexBuffer;

	phd_PushMatrix();
	phd_TranslateAbs(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
	zv = f_persp / mMXPtr[M23];
	x1 = int16_t(mMXPtr[M03] * zv + f_centerx);
	y1 = int16_t(mMXPtr[M13] * zv + f_centery);
	z1 = (int32_t)mMXPtr[M23];
	num = (-96 * phd_cos(item->pos.x_rot)) >> W2V_SHIFT;
	mxx = (num * phd_sin(item->pos.y_rot)) >> W2V_SHIFT;
	mxy = (96 * phd_sin(item->pos.x_rot)) >> W2V_SHIFT;
	mxz = (num * phd_cos(item->pos.y_rot)) >> W2V_SHIFT;
	fx = mMXPtr[M00] * mxx + mMXPtr[M01] * mxy + mMXPtr[M02] * mxz + mMXPtr[M03];
	fy = mMXPtr[M10] * mxx + mMXPtr[M11] * mxy + mMXPtr[M12] * mxz + mMXPtr[M13];
	fz = mMXPtr[M20] * mxx + mMXPtr[M21] * mxy + mMXPtr[M22] * mxz + mMXPtr[M23];
	zv = f_persp / fz;
	x2 = int16_t(fx * zv + f_centerx);
	y2 = int16_t(fy * zv + f_centery);
	z2 = (int32_t)fz;

	if (ClipLine(x1, y1, z1, x2, y2, z2, phd_winxmin, phd_winymin, phd_winxmax, phd_winymax)) {
		zv = f_mpersp / (float)z1 * f_moneopersp;
		v[0].sx = (float)x1;
		v[0].sy = (float)y1;
		v[0].sz = f_a - zv * f_boo;
		v[0].rhw = zv;
		v[0].color = tail_colour;
		v[0].specular = tail_colour;
		v[1].sx = (float)x2;
		v[1].sy = (float)y2;
		v[1].sz = f_a - zv * f_boo;
		v[1].rhw = zv;
		v[1].color = head_colour;
		v[1].specular = tail_colour;
		AddLineSorted(v, &v[1], 6);
	}

	phd_PopMatrix();
}

// The far limit of the sky and of the effects' own vertices: the exe's FarWorld
// float (0x4B249C; the compares at 0x47E287, 0x4837C1.., 0x486857..), which TRNG
// sets from the far view - not the fog's end, which TRNG's FogRange= moves in
// Direct3D alone. The two are 20 blocks each in stock; the port compared with the
// fog's end until log 1029.
static float FarWorldLimit() {
	if (get_game_mod_level_environment_info(gfCurrentLevel)->disable_distance_limit)
		return f_zfar;

	return (std::max)(ClipRange, tomb4.minimum_clip_range * float(BLOCK_SIZE));
}

void ClipCheckPoint(GFXTLVERTEX* v, float x, float y, float z, int16_t* clip) {
	float perspz;
	int16_t clipdistance;

	v->tu = x;
	v->tv = y;
	v->sz = z;
	clipdistance = 0;

	if (v->sz < f_mznear)
		clipdistance = -128;
	else {
		perspz = f_mpersp / v->sz;

		if (v->sz > FarWorldLimit()) {
			v->sz = f_zfar;
			clipdistance = 256;
		}

		v->sx = perspz * v->tu + f_centerx;
		v->sy = perspz * v->tv + f_centery;
		v->rhw = perspz * f_moneopersp;

		if (v->sx < phd_winxmin)
			clipdistance++;
		else if (phd_winxmax < v->sx)
			clipdistance += 2;

		if (v->sy < phd_winymin)
			clipdistance += 4;
		else if (v->sy > phd_winymax)
			clipdistance += 8;
	}

	clip[0] = clipdistance;
}

void DrawFlatSky(uint32_t color, int32_t zpos, int32_t ypos, int32_t drawtype) {
	GFXTLVERTEX* v;
	FVECTOR vec[4] = {};
	TEXTURESTRUCT Tex = {};
	int16_t* clip;
	float x, y, z;

	v = MyVertexBuffer;

	phd_PushMatrix();
	phd_TranslateRel(zpos, ypos, 0);

	vec[0].x = -5632;
	vec[0].y = 0;
	vec[0].z = 4864;
	vec[1].x = 5632;
	vec[1].y = 0;
	vec[1].z = 4864;
	vec[2].x = 5632;
	vec[2].y = 0;
	vec[2].z = -4864;
	vec[3].x = -5632;
	vec[3].y = 0;
	vec[3].z = -4864;

	for (int32_t i = 0; i < 4; i++) {
		x = vec[i].x;
		y = vec[i].y;
		z = vec[i].z;
		vec[i].x = mMXPtr[M00] * x + mMXPtr[M01] * y + mMXPtr[M02] * z + mMXPtr[M03];
		vec[i].y = mMXPtr[M10] * x + mMXPtr[M11] * y + mMXPtr[M12] * z + mMXPtr[M13];
		vec[i].z = mMXPtr[M20] * x + mMXPtr[M21] * y + mMXPtr[M22] * z + mMXPtr[M23];
		v[i].color = color | 0xFF000000;
		v[i].specular = 0xFF000000;
		CalcColorSplit(color, &v[i].color);
	}

	clip = clipflags;
	ClipCheckPoint(&v[0], vec[0].x, vec[0].y, vec[0].z, clip);	//originally inlined
	clip++;
	ClipCheckPoint(&v[1], vec[1].x, vec[1].y, vec[1].z, clip);	//originally inlined
	clip++;
	ClipCheckPoint(&v[2], vec[2].x, vec[2].y, vec[2].z, clip);	//originally inlined
	clip++;
	ClipCheckPoint(&v[3], vec[3].x, vec[3].y, vec[3].z, clip);	//the only one that survived
	Tex.drawtype = (uint16_t)drawtype;
	Tex.flag = 0;
	Tex.tpage = uint16_t(nTextures - 1);
	Tex.u1 = 0;
	Tex.v1 = 0;
	Tex.u2 = 1;
	Tex.v2 = 0;
	Tex.u3 = 1;
	Tex.v3 = 1;
	Tex.u4 = 0;
	Tex.v4 = 1;
	AddQuadSorted(v, 3, 2, 1, 0, &Tex, 1);

	phd_TranslateRel(-11264, 0, 0);
	vec[0].x = -5632;
	vec[0].y = 0;
	vec[0].z = 4864;
	vec[1].x = 5632;
	vec[1].y = 0;
	vec[1].z = 4864;
	vec[2].x = 5632;
	vec[2].y = 0;
	vec[2].z = -4864;
	vec[3].x = -5632;
	vec[3].y = 0;
	vec[3].z = -4864;

	for (int32_t i = 0; i < 4; i++) {
		x = vec[i].x;
		y = vec[i].y;
		z = vec[i].z;
		vec[i].x = mMXPtr[M00] * x + mMXPtr[M01] * y + mMXPtr[M02] * z + mMXPtr[M03];
		vec[i].y = mMXPtr[M10] * x + mMXPtr[M11] * y + mMXPtr[M12] * z + mMXPtr[M13];
		vec[i].z = mMXPtr[M20] * x + mMXPtr[M21] * y + mMXPtr[M22] * z + mMXPtr[M23];
		v[i].color |= 0xFF000000;
		v[i].specular = 0xFF000000;
		CalcColorSplit(color, &v[i].color);
	}

	clip = clipflags;
	ClipCheckPoint(&v[0], vec[0].x, vec[0].y, vec[0].z, clip);	//originally inlined
	clip++;
	ClipCheckPoint(&v[1], vec[1].x, vec[1].y, vec[1].z, clip);	//originally inlined
	clip++;
	ClipCheckPoint(&v[2], vec[2].x, vec[2].y, vec[2].z, clip);	//originally inlined
	clip++;
	ClipCheckPoint(&v[3], vec[3].x, vec[3].y, vec[3].z, clip);	//the only one that survived
	AddQuadSorted(v, 3, 2, 1, 0, &Tex, 1);
	phd_PopMatrix();
}

void OutputSky() {
	AddBGFXDrawCommand(false, false);
	SortPolyList(SortCount, SortList);
	AddBGFXSortList(false);
	InitBuckets();
	InitialiseSortList();
}

void ProjectTriPoints(PHD_VECTOR* pos, int32_t& x, int32_t& y, int32_t& z) {
	x = int32_t(mMXPtr[M00] * pos->x + mMXPtr[M01] * pos->y + mMXPtr[M02] * pos->z + mMXPtr[M03]);
	y = int32_t(mMXPtr[M10] * pos->x + mMXPtr[M11] * pos->y + mMXPtr[M12] * pos->z + mMXPtr[M13]);
	z = int32_t(mMXPtr[M20] * pos->x + mMXPtr[M21] * pos->y + mMXPtr[M22] * pos->z + mMXPtr[M23]);
}

void setXY4(GFXTLVERTEX* v, int32_t x1, int32_t y1, int32_t x2, int32_t y2, int32_t x3, int32_t y3, int32_t x4, int32_t y4, int32_t z, int16_t* clip) {
	float zv;
	int16_t clip_distance;

	clip_distance = 0;
	zv = f_mpersp / (float)z;
	v->sx = (float)x1;
	v->sy = (float)y1;
	v->sz = (float)z;
	v->rhw = f_moneopersp * zv;

	if (phd_winxmin > v->sx)
		clip_distance = 1;
	else if (phd_winxmax < v->sx)
		clip_distance = 2;

	if (phd_winymin > v->sy)
		clip_distance += 4;
	else if (phd_winymax < v->sy)
		clip_distance += 8;

	clip[0] = clip_distance;
	v++;
	clip_distance = 0;
	v->sx = (float)x2;
	v->sy = (float)y2;
	v->sz = (float)z;
	v->rhw = f_moneopersp * zv;

	if (phd_winxmin > v->sx)
		clip_distance = 1;
	else if (phd_winxmax < v->sx)
		clip_distance = 2;

	if (phd_winymin > v->sy)
		clip_distance += 4;
	else if (phd_winymax < v->sy)
		clip_distance += 8;

	clip[1] = clip_distance;
	v++;
	clip_distance = 0;
	v->sx = (float)x3;
	v->sy = (float)y3;
	v->sz = (float)z;
	v->rhw = f_moneopersp * zv;

	if (phd_winxmin > v->sx)
		clip_distance = 1;
	else if (phd_winxmax < v->sx)
		clip_distance = 2;

	if (phd_winymin > v->sy)
		clip_distance += 4;
	else if (phd_winymax < v->sy)
		clip_distance += 8;

	clip[2] = clip_distance;
	v++;
	clip_distance = 0;
	v->sx = (float)x4;
	v->sy = (float)y4;
	v->sz = (float)z;
	v->rhw = f_moneopersp * zv;

	if (phd_winxmin > v->sx)
		clip_distance = 1;
	else if (phd_winxmax < v->sx)
		clip_distance = 2;

	if (phd_winymin > v->sy)
		clip_distance += 4;
	else if (phd_winymax < v->sy)
		clip_distance += 8;

	clip[3] = clip_distance;
}

void setXY3(GFXTLVERTEX* v, int32_t x1, int32_t y1, int32_t x2, int32_t y2, int32_t x3, int32_t y3, int32_t z, int16_t* clip) {
	float zv;
	int16_t clip_distance;

	clip_distance = 0;
	zv = f_mpersp / (float)z;
	v->sx = (float)x1;
	v->sy = (float)y1;
	v->sz = (float)z;
	v->rhw = f_moneopersp * zv;

	if (phd_winxmin > v->sx)
		clip_distance = 1;
	else if (phd_winxmax < v->sx)
		clip_distance = 2;

	if (phd_winymin > v->sy)
		clip_distance += 4;
	else if (phd_winymax < v->sy)
		clip_distance += 8;

	clip[0] = clip_distance;
	v++;
	clip_distance = 0;
	v->sx = (float)x2;
	v->sy = (float)y2;
	v->sz = (float)z;
	v->rhw = f_moneopersp * zv;

	if (phd_winxmin > v->sx)
		clip_distance = 1;
	else if (phd_winxmax < v->sx)
		clip_distance = 2;

	if (phd_winymin > v->sy)
		clip_distance += 4;
	else if (phd_winymax < v->sy)
		clip_distance += 8;

	clip[1] = clip_distance;
	v++;
	clip_distance = 0;
	v->sx = (float)x3;
	v->sy = (float)y3;
	v->sz = (float)z;
	v->rhw = f_moneopersp * zv;

	if (phd_winxmin > v->sx)
		clip_distance = 1;
	else if (phd_winxmax < v->sx)
		clip_distance = 2;

	if (phd_winymin > v->sy)
		clip_distance += 4;
	else if (phd_winymax < v->sy)
		clip_distance += 8;

	clip[2] = clip_distance;
}

void setXYZ4(GFXTLVERTEX* v, int32_t x1, int32_t y1, int32_t z1, int32_t x2, int32_t y2, int32_t z2, int32_t x3, int32_t y3, int32_t z3, int32_t x4, int32_t y4, int32_t z4, int16_t* clip) {
	float zv;
	int16_t clip_distance;

	clip_distance = 0;
	v->tu = (float)x1;
	v->tv = (float)y1;
	v->sz = (float)z1;

	if (v->sz < f_mznear)
		clip_distance = -128;
	else {
		zv = f_mpersp / v->sz;

		if (v->sz > FarWorldLimit()) {
			clip_distance = 256;
			v->sz = f_zfar;
		}

		v->sx = zv * v->tu + f_centerx;
		v->sy = zv * v->tv + f_centery;
		v->rhw = f_moneopersp * zv;

		if (phd_winxmin > v->sx)
			clip_distance++;
		else if (phd_winxmax < v->sx)
			clip_distance += 2;

		if (phd_winymin > v->sy)
			clip_distance += 4;
		else if (phd_winymax < v->sy)
			clip_distance += 8;
	}

	v++;
	clip[0] = clip_distance;
	clip_distance = 0;
	v->tu = (float)x2;
	v->tv = (float)y2;
	v->sz = (float)z2;

	if (v->sz < f_mznear)
		clip_distance = -128;
	else {
		zv = f_mpersp / v->sz;

		if (v->sz > FarWorldLimit()) {
			clip_distance = 256;
			v->sz = f_zfar;
		}

		v->sx = zv * v->tu + f_centerx;
		v->sy = zv * v->tv + f_centery;
		v->rhw = f_moneopersp * zv;

		if (phd_winxmin > v->sx)
			clip_distance++;
		else if (phd_winxmax < v->sx)
			clip_distance += 2;

		if (phd_winymin > v->sy)
			clip_distance += 4;
		else if (phd_winymax < v->sy)
			clip_distance += 8;
	}

	v++;
	clip[1] = clip_distance;
	clip_distance = 0;
	v->tu = (float)x3;
	v->tv = (float)y3;
	v->sz = (float)z3;

	if (v->sz < f_mznear)
		clip_distance = -128;
	else {
		zv = f_mpersp / v->sz;

		if (v->sz > FarWorldLimit()) {
			clip_distance = 256;
			v->sz = f_zfar;
		}

		v->sx = zv * v->tu + f_centerx;
		v->sy = zv * v->tv + f_centery;
		v->rhw = f_moneopersp * zv;

		if (phd_winxmin > v->sx)
			clip_distance++;
		else if (phd_winxmax < v->sx)
			clip_distance += 2;

		if (phd_winymin > v->sy)
			clip_distance += 4;
		else if (phd_winymax < v->sy)
			clip_distance += 8;
	}

	v++;
	clip[2] = clip_distance;
	clip_distance = 0;
	v->tu = (float)x4;
	v->tv = (float)y4;
	v->sz = (float)z4;

	if (v->sz < f_mznear)
		clip_distance = -128;
	else {
		zv = f_mpersp / v->sz;

		if (v->sz > FarWorldLimit()) {
			clip_distance = 256;
			v->sz = f_zfar;
		}

		v->sx = zv * v->tu + f_centerx;
		v->sy = zv * v->tv + f_centery;
		v->rhw = f_moneopersp * zv;

		if (phd_winxmin > v->sx)
			clip_distance++;
		else if (phd_winxmax < v->sx)
			clip_distance += 2;

		if (phd_winymin > v->sy)
			clip_distance += 4;
		else if (phd_winymax < v->sy)
			clip_distance += 8;
	}

	clip[3] = clip_distance;
}

void setXYZ3(GFXTLVERTEX* v, int32_t x1, int32_t y1, int32_t z1, int32_t x2, int32_t y2, int32_t z2, int32_t x3, int32_t y3, int32_t z3, int16_t* clip) {
	float zv;
	int16_t clip_distance;

	clip_distance = 0;
	v->tu = (float)x1;
	v->tv = (float)y1;
	v->sz = (float)z1;

	if (v->sz < f_mznear)
		clip_distance = -128;
	else {
		zv = f_mpersp / v->sz;

		if (v->sz > FarWorldLimit()) {
			clip_distance = 256;
			v->sz = f_zfar;
		}

		v->sx = zv * v->tu + f_centerx;
		v->sy = zv * v->tv + f_centery;
		v->rhw = f_moneopersp * zv;

		if (phd_winxmin > v->sx)
			clip_distance++;
		else if (phd_winxmax < v->sx)
			clip_distance += 2;

		if (phd_winymin > v->sy)
			clip_distance += 4;
		else if (phd_winymax < v->sy)
			clip_distance += 8;
	}

	v++;
	clip[0] = clip_distance;
	clip_distance = 0;
	v->tu = (float)x2;
	v->tv = (float)y2;
	v->sz = (float)z2;

	if (v->sz < f_mznear) {
		clip_distance = -128;
	} else {
		zv = f_mpersp / v->sz;

		if (v->sz > FarWorldLimit()) {
			clip_distance = 256;
			v->sz = f_zfar;
		}

		v->sx = zv * v->tu + f_centerx;
		v->sy = zv * v->tv + f_centery;
		v->rhw = f_moneopersp * zv;

		if (phd_winxmin > v->sx)
			clip_distance++;
		else if (phd_winxmax < v->sx)
			clip_distance += 2;

		if (phd_winymin > v->sy)
			clip_distance += 4;
		else if (phd_winymax < v->sy)
			clip_distance += 8;
	}

	v++;
	clip[1] = clip_distance;
	clip_distance = 0;
	v->tu = (float)x3;
	v->tv = (float)y3;
	v->sz = (float)z3;

	if (v->sz < f_mznear) {
		clip_distance = -128;
	} else {
		zv = f_mpersp / v->sz;

		if (v->sz > FarWorldLimit()) {
			clip_distance = 256;
			v->sz = f_zfar;
		}

		v->sx = zv * v->tu + f_centerx;
		v->sy = zv * v->tv + f_centery;
		v->rhw = f_moneopersp * zv;

		if (phd_winxmin > v->sx)
			clip_distance++;
		else if (phd_winxmax < v->sx)
			clip_distance += 2;

		if (phd_winymin > v->sy)
			clip_distance += 4;
		else if (phd_winymax < v->sy)
			clip_distance += 8;
	}

	clip[2] = clip_distance;
}

bool ScreenIsFadedOut() {
	return DoFade == 2 && FadeEnd == 255;
}

void SetFade(int32_t start, int32_t end) {
	DoFade = 1;
	FadeVal = start;
	FadeStep = (end - start) >> 3;
	FadeCnt = 0;
	FadeEnd = end;
}

void DrawLaserSightSprite() {
	SPRITESTRUCT* sprite = nullptr;
	GFXTLVERTEX* v = nullptr;
	TEXTURESTRUCT tex = {};
	FVECTOR vec = {};
	int32_t* XY = nullptr;
	int32_t* Z = nullptr;
	int32_t* pos = nullptr;
	float perspz = 0.0;
	int32_t s = 0;

	// TRNG's patch 0x135 (0x100da1bd): BKGDF_HIDE_SPRITE_LASER_SIGHT (log 1214).
	if (NGLaserSightDotHidden()) {
		LaserSightActive = 0;
		return;
	}

	v = MyVertexBuffer;
	XY = (int32_t*)&tsv_buffer[0];
	Z = (int32_t*)&tsv_buffer[512];
	pos = (int32_t*)&tsv_buffer[1024];
	phd_PushMatrix();
	phd_TranslateAbs(lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos);
	pos[0] = LaserSightX - lara_item->pos.x_pos;
	pos[1] = LaserSightY - lara_item->pos.y_pos;
	pos[2] = LaserSightZ - lara_item->pos.z_pos;
	vec.x = mMXPtr[M00] * pos[0] + mMXPtr[M01] * pos[1] + mMXPtr[M02] * pos[2] + mMXPtr[M03];
	vec.y = mMXPtr[M10] * pos[0] + mMXPtr[M11] * pos[1] + mMXPtr[M12] * pos[2] + mMXPtr[M13];
	vec.z = mMXPtr[M20] * pos[0] + mMXPtr[M21] * pos[1] + mMXPtr[M22] * pos[2] + mMXPtr[M23];
	perspz = f_persp / vec.z;
	XY[0] = int32_t(vec.x * perspz + f_centerx);
	XY[1] = int32_t(vec.y * perspz + f_centery);
	Z[0] = (int32_t)vec.z;
	phd_PopMatrix();

	sprite = &spriteinfo[objects[T4PlusGetDefaultSpritesSlotID()].mesh_index + 14];
	s = GetFixedScale(3);
	setXY4(v, XY[0] - s, XY[1] - s, XY[0] + s, XY[1] - s, XY[0] + s, XY[1] + s, XY[0] - s, XY[1] + s, (int32_t)f_mznear, clipflags);
	v[0].color = 0xFFFF0000;
	v[1].color = 0xFFFF0000;
	v[2].color = 0xFFFF0000;
	v[3].color = 0xFFFF0000;
	v[0].specular = 0xFF000000;
	v[1].specular = 0xFF000000;
	v[2].specular = 0xFF000000;
	v[3].specular = 0xFF000000;
	tex.drawtype = 2;
	tex.flag = 0;
	tex.tpage = sprite->tpage;
	tex.u1 = sprite->x1;
	tex.v1 = sprite->y1;
	tex.u2 = sprite->x2;
	tex.v2 = sprite->y1;
	tex.u3 = sprite->x2;
	tex.v3 = sprite->y2;
	tex.u4 = sprite->x1;
	tex.v4 = sprite->y2;
	AddQuadSorted(v, 0, 1, 2, 3, &tex, 0);
	LaserSightActive = 0;
}

void DrawSprite(int32_t x, int32_t y, int32_t slot, int32_t col, int32_t size, int32_t z) {
	SPRITESTRUCT* sprite = nullptr;
	GFXTLVERTEX* v = nullptr;
	TEXTURESTRUCT tex = {};
	int32_t s;

	v = MyVertexBuffer;

	s = int32_t(float(phd_winwidth / 640.0F) * (size << 1));

	if (z)
		setXY4(v, x - s, y - s, x + s, y - s, x - s, y + s, x + s, y + s, int32_t(z + f_mznear), clipflags);
	else {
		// The script lens flare's sun: at the far plane, behind the scene (exe DrawSprite
		// 0x4898BF). Held at tomb4's 20480 from log 966 to 1039, while this port's shader
		// fogged sprites by depth.
		setXY4(v, x - s, y - s, x + s, y - s, x - s, y + s, x + s, y + s, (int32_t)f_mzfar, clipflags);
	}

	sprite = &spriteinfo[slot + objects[T4PlusGetDefaultSpritesSlotID()].mesh_index];
	v[0].specular = 0xFF000000;
	v[1].specular = 0xFF000000;
	v[2].specular = 0xFF000000;
	v[3].specular = 0xFF000000;
	CalcColorSplit(col, &v[0].color);
	v[1].color = v[0].color | 0xFF000000;
	v[2].color = v[0].color | 0xFF000000;
	v[3].color = v[0].color | 0xFF000000;
	tex.drawtype = 2;
	tex.flag = 0;
	tex.tpage = sprite->tpage;
	tex.u1 = sprite->x1;
	tex.v1 = sprite->y1;
	tex.u2 = sprite->x2;
	tex.v2 = sprite->y1;
	tex.u3 = sprite->x2;
	tex.v3 = sprite->y2;
	tex.u4 = sprite->x1;
	tex.v4 = sprite->y2;
	AddQuadSorted(v, 0, 1, 3, 2, &tex, 0);
}

// FLEP "Title logo fade in" (log 921): the patch's two counters and its alpha
// byte (exe 0x84D714, 0x84D716, 0x84D71C). DoTitle zeroes the counters each
// time the title is loaded (the patch's hook at 0x45153D).
static uint16_t title_logo_wait_count;
static uint16_t title_logo_fade_count;
static uint8_t title_logo_alpha = 0xFF;
static bool title_logo_deferred;
static uint32_t title_logo_deferred_colour;

void ResetTitleLogoFade() {
	title_logo_wait_count = 0;
	title_logo_fade_count = 0;
	if (T4P_GETENV("T4P_DEBUG_TITLE_LOGO_FADE")) {
		fprintf(stderr, "TITLE_LOGO_FADE: counters reset (title loaded)\n");
		fflush(stderr);
	}
}

// The two logo quads (the body of the exe's routine at 0x488ED0).
static void DrawTitleLogoQuads(uint32_t logo_colour, int16_t logo_drawtype) {
	GFXTLVERTEX* v;
	TEXTURESTRUCT tex = {};
	float x, y, w;

	v = MyVertexBuffer;

	clipflags[0] = 0;
	clipflags[1] = 0;
	clipflags[2] = 0;
	clipflags[3] = 0;
	nPolyType = 4;
	w = (float)GetFixedScale(256);
	x = phd_centerx - w;
	y = phd_winymin + w;

	if (get_game_mod_global_info()->show_logo_in_title) {
		// T4P_DEBUG_TEXTURE_POOL_TRACE: which pages the logo resolves to, once
		// per change. This is the reference that broke when the savegame panel
		// inserted pages, and it is silent until the numbers move.
		if (T4P_GETENV("T4P_DEBUG_TEXTURE_POOL_TRACE")) {
			static int32_t reported_n = -1, reported_inserted = -1;
			if (reported_n != nTextures || reported_inserted != NGInsertedTexturePageCount()) {
				reported_n = nTextures;
				reported_inserted = NGInsertedTexturePageCount();
				fprintf(stderr, "TEXTURE_POOL_TRACE: ShowTitle nTextures=%d inserted=%d -> logo pages %d,%d (font=%d sky=%d)\n",
				        nTextures, reported_inserted, nTextures - 4 - reported_inserted,
				        nTextures - 3 - reported_inserted, nTextures - 2, nTextures - 1);
				fflush(stderr);
			}
		}

		v[0].sx = x;
		v[0].sy = (float)phd_winymin;
		v[0].sz = 0;
		v[0].rhw = f_moneoznear;
		v[0].color = logo_colour;
		v[0].specular = 0xFF000000;

		v[1].sx = w + x;
		v[1].sy = (float)phd_winymin;
		v[1].sz = 0;
		v[1].rhw = f_moneoznear;
		v[1].color = logo_colour;
		v[1].specular = 0xFF000000;

		v[2].sx = w + x;
		v[2].sy = y;
		v[2].sz = 0;
		v[2].rhw = f_moneoznear;
		v[2].color = logo_colour;
		v[2].specular = 0xFF000000;

		v[3].sx = x;
		v[3].sy = y;
		v[3].sz = 0;
		v[3].rhw = f_moneoznear;
		v[3].color = logo_colour;
		v[3].specular = 0xFF000000;

		tex.drawtype = logo_drawtype;
		tex.flag = 0;
		// The logo pair is counted back from the END of the pool, so it has to
		// skip any page this port inserted ahead of the font/sky pair - opening
		// a level's own SavegamePanel= inserts two, and without this the title
		// menu drew the panel's background and a save's picture where the logo
		// belongs (2026-09-06). See NGInsertedTexturePageCount().
		tex.tpage = uint16_t(nTextures - 4 - NGInsertedTexturePageCount());
		tex.u1 = float(1.0F / 256.0F);
		tex.v1 = float(1.0F / 256.0F);
		tex.u2 = 1.0F - float(1.0F / 256.0F);
		tex.v2 = float(1.0F / 256.0F);
		tex.u3 = 1.0F - float(1.0F / 256.0F);
		tex.v3 = 1.0F - float(1.0F / 256.0F);
		tex.u4 = float(1.0F / 256.0F);
		tex.v4 = 1.0F - float(1.0F / 256.0F);
		AddQuadSorted(v, 0, 1, 2, 3, &tex, 0);

		v[0].sx = w + x;
		v[0].sy = phd_winymin;
		v[0].sz = 0;
		v[0].rhw = f_moneoznear;
		v[0].color = logo_colour;
		v[0].specular = 0xFF000000;

		v[1].sx = x + 2 * w;
		v[1].sy = (float)phd_winymin;
		v[1].sz = 0;
		v[1].rhw = f_moneoznear;
		v[1].color = logo_colour;
		v[1].specular = 0xFF000000;

		v[2].sx = x + 2 * w;
		v[2].sy = y;
		v[2].sz = 0;
		v[2].rhw = f_moneoznear;
		v[2].color = logo_colour;
		v[2].specular = 0xFF000000;

		v[3].sx = w + x;
		v[3].sy = y;
		v[3].sz = 0;
		v[3].rhw = f_moneoznear;
		v[3].color = logo_colour;
		v[3].specular = 0xFF000000;

		tex.drawtype = logo_drawtype;
		tex.flag = 0;
		tex.tpage = uint16_t(nTextures - 3 - NGInsertedTexturePageCount());
		tex.u1 = float(1.0F / 256.0F);
		tex.v1 = float(1.0F / 256.0F);
		tex.u2 = 1.0F - float(1.0F / 256.0F);
		tex.v2 = float(1.0F / 256.0F);
		tex.u3 = 1.0F - float(1.0F / 256.0F);
		tex.v3 = 1.0F - float(1.0F / 256.0F);
		tex.u4 = float(1.0F / 256.0F);
		tex.v4 = 1.0F - float(1.0F / 256.0F);
		AddQuadSorted(v, 0, 1, 2, 3, &tex, 1);
	}
}

void ShowTitle() {
	uint32_t logo_colour = 0xFFFFFFFF;
	int16_t logo_drawtype = 1;

	// The patch's routine at 0x84D69F, entered before anything else here.
	const NG_FLEP_EXE_PATCHES *flep = NGFlepExePatches();
	if (flep->title_logo_fade_patched) {
		const bool trace = T4P_GETENV("T4P_DEBUG_TITLE_LOGO_FADE") != nullptr;
		if (title_logo_wait_count != flep->title_logo_wait_frames) {
			title_logo_wait_count++;
			if (trace) {
				fprintf(stderr, "TITLE_LOGO_FADE: waiting %u of %u, logo not drawn\n",
				        (uint32_t)title_logo_wait_count, (uint32_t)flep->title_logo_wait_frames);
				fflush(stderr);
			}
			return;
		}
		const int32_t count = title_logo_fade_count;
		const int32_t fade = flep->title_logo_fade_frames;
		if (fade >= count) {
			title_logo_alpha = fade == count ? 0xFF : (uint8_t)(count * 255 / fade);
			title_logo_fade_count++;
			if (trace) {
				static auto start = std::chrono::steady_clock::now();
				if (count == 0)
					start = std::chrono::steady_clock::now();
				fprintf(stderr, "TITLE_LOGO_FADE: call %d of %d alpha=%u at %lld ms\n", count, fade,
				        (uint32_t)title_logo_alpha,
				        (long long)std::chrono::duration_cast<std::chrono::milliseconds>(
				            std::chrono::steady_clock::now() - start).count());
				fflush(stderr);
			}
		}
		// Alpha 0 (the first call): the exe's alpha test (reference 0, "not
		// equal", 0x474F88) rejects every pixel, so nothing is drawn and no
		// depth is written. The port's blended shader discards a pixel only
		// when its colour is 0 as well, and would write the letters' depth.
		if (!title_logo_alpha)
			return;
		logo_colour = ((uint32_t)title_logo_alpha << 24) | 0x00FFFFFF;
		logo_drawtype = 7;
		// T4P_DEBUG_TITLE_LOGO_OVER_SCENE=1: draw the fading logo at the END
		// of the frame, over the finished scene (see DrawDeferredTitleLogo).
		if (T4P_GETENV("T4P_DEBUG_TITLE_LOGO_OVER_SCENE")) {
			title_logo_deferred = true;
			title_logo_deferred_colour = logo_colour;
			return;
		}
	}

	// 0xC4A238 / 0xC4A25E: not before the title's script calls for it, then with a growing alpha (log 1300).
	if (trep_extras.title_logo_on_call) {
		const int32_t alpha = TrepTitleLogoAlpha();
		if (!alpha)
			return;
		logo_colour = ((uint32_t)alpha << 24) | 0x00FFFFFF;
		logo_drawtype = 7;
	}

	DrawTitleLogoQuads(logo_colour, logo_drawtype);
}

// The original adds the logo to the sort list BEFORE the scene is drawn, so in
// a title whose camera sees the sky it is flushed with the sky (OutputSky,
// exe 0x487240..), over the cleared screen, and its depth keeps the rooms out
// of the letters: a fading logo there is "logo times alpha over black", dark
// solid letters that light up - not a see-through logo. That is what the
// port draws. With T4P_DEBUG_TITLE_LOGO_OVER_SCENE=1 the fading logo is drawn
// from S_OutputPolyList instead, after the scene, and blends over it.
bool TitleLogoIsDeferred() {
	return title_logo_deferred;
}

void DrawDeferredTitleLogo() {
	if (!title_logo_deferred)
		return;
	title_logo_deferred = false;
	const int32_t poly_type = nPolyType;
	DrawTitleLogoQuads(title_logo_deferred_colour, 7);
	nPolyType = poly_type;
}

void SetUpLensFlare(int32_t x, int32_t y, int32_t z, GAME_VECTOR* lfobj) {
	PHD_VECTOR pos = {};
	FVECTOR fPos = {};
	GAME_VECTOR start = {};
	GAME_VECTOR target = {};
	int32_t* XY;
	int32_t* Z;
	int32_t* vec;
	float perspz;
	int32_t dx, dy, dz, r, g, b, r2, g2, b2, los, num, flash;
	int16_t rn;

	los = 0;

	if (lfobj) {
		pos.x = lfobj->x;
		pos.y = lfobj->y;
		pos.z = lfobj->z;
		dx = abs(pos.x - lara_item->pos.x_pos);
		dy = abs(pos.y - lara_item->pos.y_pos);
		dz = abs(pos.z - lara_item->pos.z_pos);

		if (dx > 0x8000 || dy > 0x8000 || dz > 0x8000)
			return;

		r = 255;
		g = 255;
		b = 255;
		rn = lfobj->room_number;
	} else {
		if (room[camera.pos.room_number].flags & ROOM_NO_LENSFLARE)
			return;

		r = (uint8_t)gfLensFlareColour.r;
		g = (uint8_t)gfLensFlareColour.g;
		b = (uint8_t)gfLensFlareColour.b;
		pos.x = x;
		pos.y = y;
		pos.z = z;

		while (abs(pos.x) > 0x36000 || abs(pos.y) > 0x36000 || abs(pos.z) > 0x36000) {
			pos.x -= (x - camera.pos.x) >> 4;
			pos.y -= (y - camera.pos.y) >> 4;
			pos.z -= (z - camera.pos.z) >> 4;
		}

		dx = (pos.x - camera.pos.x) >> 4;
		dy = (pos.y - camera.pos.y) >> 4;
		dz = (pos.z - camera.pos.z) >> 4;

		while (abs(pos.x - camera.pos.x) > 0x8000 || abs(pos.y - camera.pos.y) > 0x8000 || abs(pos.z - camera.pos.z) > 0x8000) {
			pos.x -= dx;
			pos.y -= dy;
			pos.z -= dz;
		}

		dx = (pos.x - camera.pos.x) >> 4;
		dy = (pos.y - camera.pos.y) >> 4;
		dz = (pos.z - camera.pos.z) >> 4;

		for (int32_t i = 0; i < 16; i++) {
			IsRoomOutsideNo = 255;
			IsRoomOutside(pos.x, pos.y, pos.z);
			rn = IsRoomOutsideNo;

			if (rn != 255)
				break;

			pos.x -= dx;
			pos.y -= dy;
			pos.z -= dz;
		}
	}

	if (rn != 255) {
		if (room[rn].flags & ROOM_NOT_INSIDE || lfobj) {
			start.y = camera.pos.y;
			start.z = camera.pos.z;
			start.x = camera.pos.x;
			start.room_number = camera.pos.room_number;
			target.x = pos.x;
			target.y = pos.y;
			target.z = pos.z;
			los = LOS(&start, &target);
		}
	}

	if (!los && lfobj)	//can't see object, don't bother
		return;

	vec = (int32_t*)&tsv_buffer[0];
	XY = (int32_t*)&tsv_buffer[32];
	Z = (int32_t*)&tsv_buffer[64];

	phd_PushMatrix();
	phd_TranslateAbs(lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos);

	if (lfobj) {
		vec[0] = int32_t(pos.x - lara_item->pos.x_pos);
		vec[1] = int32_t(pos.y - lara_item->pos.y_pos);
		vec[2] = int32_t(pos.z - lara_item->pos.z_pos);
	} else {
		pos.x = x - lara_item->pos.x_pos;
		pos.y = y - lara_item->pos.y_pos;
		pos.z = z - lara_item->pos.z_pos;

		while (pos.x > 0x7F00 || pos.x < -0x7F00 || pos.y > 0x7F00 || pos.y < -0x7F00 || pos.z > 0x7F00 || pos.z < -0x7F00) {
			pos.x >>= 1;
			pos.y >>= 1;
			pos.z >>= 1;
		}

		vec[0] = pos.x;
		vec[1] = pos.y;
		vec[2] = pos.z;
	}

	fPos.x = mMXPtr[M00] * vec[0] + mMXPtr[M01] * vec[1] + mMXPtr[M02] * vec[2] + mMXPtr[M03];
	fPos.y = mMXPtr[M10] * vec[0] + mMXPtr[M11] * vec[1] + mMXPtr[M12] * vec[2] + mMXPtr[M13];
	fPos.z = mMXPtr[M20] * vec[0] + mMXPtr[M21] * vec[1] + mMXPtr[M22] * vec[2] + mMXPtr[M23];
	perspz = f_persp / fPos.z;
	XY[0] = int32_t(fPos.x * perspz + f_centerx);
	XY[1] = int32_t(fPos.y * perspz + f_centery);
	Z[0] = (int32_t)fPos.z;
	phd_PopMatrix();
	num = 0;

	if (lfobj)
		num += 6;

	if (Z[0] > 0) {
		dx = XY[0] - phd_centerx;
		dy = XY[1] - phd_centery;
		dz = phd_sqrt(SQUARE(dx) + SQUARE(dy));

		if (dz < 640) {
			dz = 640 - dz;

			if (los) {
				flash = dz - 544;

				if (flash > 0) {
					FlashFader = 32;
					FlashFadeR = int16_t((r * flash) / 640);
					FlashFadeG = int16_t((g * flash) / 640);
					FlashFadeB = int16_t((b * flash) / 640);
				}
			}

			while (flare_table[num] != -1) {
				if (num) {
					r2 = dz * flare_table[num] / 640;
					g2 = dz * flare_table[num + 1] / 640;
					b2 = dz * flare_table[num + 2] / 640;
				} else {
					if (lfobj)
						continue;

					r2 = flare_table[0] + (GetRandomDraw() & 8);
					g2 = flare_table[1];
					b2 = flare_table[2] + (GetRandomDraw() & 8);
				}

				r2 = (r * r2) >> 8;
				g2 = (g * g2) >> 8;
				b2 = (b * b2) >> 8;

				if (r2 | g2 | b2) {
					pos.x = XY[0] - ((dx * flare_table[num + 4]) >> 4);
					pos.y = XY[1] - ((dy * flare_table[num + 4]) >> 4);
					DrawSprite(pos.x, pos.y, flare_table[num + 5], RGBONLY(r2, g2, b2), flare_table[num + 3] << 1, num);
				}

				if (!los)
					return;

				num += 6;
			}
		}
	}
}

void InitTarget_2() {
	OBJECT_INFO* obj = nullptr;
	GFXTLVERTEX* v = nullptr;

	obj = &objects[T4PlusGetTargetGraphicsSlotID()];

	if (!obj->loaded)
		return;

	targetMeshP = (MESH_DATA*)meshes[obj->mesh_index];
	v = (GFXTLVERTEX*)targetMeshP->Buffer;

	for (int32_t i = 0; i < targetMeshP->nVerts; i++) {
		v[i].sx = (v[i].sx * 80) / 96;
		v[i].sy = (v[i].sy * 60) / 224;
		v[i].sz = 0;
		v[i].rhw = f_mpersp / f_mznear * f_moneopersp;
		v[i].color = 0xFF000000;
		v[i].specular = 0xFF000000;
	}
}

void InitBinoculars() {
	OBJECT_INFO* obj = nullptr;
	GFXTLVERTEX* v = nullptr;

	obj = &objects[T4PlusGetBinocularGraphicsSlotID()];

	if (!obj->loaded)
		return;

	binocsMeshP = (MESH_DATA*)meshes[obj->mesh_index];
	v = (GFXTLVERTEX*)binocsMeshP->Buffer;

	for (int32_t i = 0; i < binocsMeshP->nVerts; i++) {
		v[i].sx = (v[i].sx * 32) / 96;
		v[i].sy = (v[i].sy * 30) / 224;
		v[i].sz = 0;
		v[i].rhw = f_mpersp / f_mznear * f_moneopersp;
		v[i].color = 0xFF000000;
		v[i].specular = 0xFF000000;
	}

}

void DrawBinoculars() {
	MESH_DATA* mesh = nullptr;
	GFXTLVERTEX* v = nullptr;
	TEXTURESTRUCT* tex = nullptr;
	GFXTLVERTEX* vtx = nullptr;
	int16_t* clip = nullptr;
	int16_t* quad = nullptr;
	int16_t* tri = nullptr;
	uint16_t drawbak = 0;
	int16_t clipdistance = 0;

	vtx = MyVertexBuffer;

	if (LaserSight)
		mesh = targetMeshP;
	else
		mesh = binocsMeshP;

	v = (GFXTLVERTEX*)mesh->Buffer;
	clip = clipflags;

	for (int32_t i = 0; i < mesh->nVerts; i++) {
		clipdistance = 0;
		vtx[i] = v[i];
		vtx[i].sx = (vtx[i].sx * float(phd_winxmax / 512.0F)) + f_centerx;
		vtx[i].sy = (vtx[i].sy * float(phd_winymax / 240.0F)) + f_centery;

		if (vtx[i].sx < f_left)
			clipdistance = 1;
		else if (vtx[i].sx > f_right)
			clipdistance = 2;

		if (vtx[i].sy < f_top)
			clipdistance += 4;
		else if (vtx[i].sy > f_bottom)
			clipdistance += 8;

		*clip++ = clipdistance;
	}

	quad = mesh->gt4;
	tri = mesh->gt3;

	if (LaserSight) {
		for (int32_t i = 0; i < mesh->ngt4; i++, quad += 6) {
			tex = &textinfo[quad[4] & 0x7FFF];
			drawbak = tex->drawtype;
			tex->drawtype = 0;

			if (quad[5] & 1) {
				vtx[quad[0]].color = 0xFF000000;
				vtx[quad[1]].color = 0xFF000000;
				vtx[quad[2]].color = 0;
				vtx[quad[3]].color = 0;
				tex->drawtype = 3;
			}

			AddQuadSorted(vtx, quad[0], quad[1], quad[2], quad[3], tex, 1);
			tex->drawtype = drawbak;
		}

		for (int32_t i = 0, j = 0; i < mesh->ngt3; i++, tri += 5) {
			tex = &textinfo[tri[3] & 0x7FFF];
			drawbak = tex->drawtype;
			tex->drawtype = 0;

			if (tri[4] & 1) {
				vtx[tri[0]].color = TargetGraphColTab[j] << 24;
				vtx[tri[1]].color = TargetGraphColTab[j + 1] << 24;
				vtx[tri[2]].color = TargetGraphColTab[j + 2] << 24;
				tex->drawtype = 3;
				j += 3;
			}

			AddTriSorted(vtx, tri[0], tri[1], tri[2], tex, 1);
			tex->drawtype = drawbak;
		}
	} else {
		for (int32_t i = 0; i < mesh->ngt4; i++, quad += 6) {
			tex = &textinfo[quad[4] & 0x7FFF];
			drawbak = tex->drawtype;
			tex->drawtype = 0;

			if (quad[5] & 1) {
				vtx[quad[0]].color = 0xFF000000;
				vtx[quad[1]].color = 0xFF000000;
				vtx[quad[2]].color = 0;
				vtx[quad[3]].color = 0;
				tex->drawtype = 3;
			}

			AddQuadSorted(vtx, quad[0], quad[1], quad[2], quad[3], tex, 1);
			tex->drawtype = drawbak;
		}

		for (int32_t i = 0; i < mesh->ngt3; i++, tri += 5) {
			tex = &textinfo[tri[3] & 0x7FFF];
			drawbak = tex->drawtype;
			tex->drawtype = 0;

			if (tri[4] & 1) {
				vtx[tri[0]].color = 0;
				vtx[tri[1]].color = 0xFF000000;
				vtx[tri[2]].color = 0;
				tex->drawtype = 3;
			}

			AddTriSorted(vtx, tri[0], tri[1], tri[2], tex, 1);
			tex->drawtype = drawbak;
		}
	}
}

void DrawWraithTrail(ITEM_INFO* item) {
	GFXTLVERTEX* v;
	WRAITH_STRUCT* wraith;
	FVECTOR pos = {};
	int32_t* XY;
	int32_t* Z;
	int32_t* offsets;
	float perspz;
	uint32_t r, g, b;
	int32_t c0, c1, x0, y0, z0, x1, y1, z1;

	v = MyVertexBuffer;

	phd_PushMatrix();
	phd_TranslateAbs(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

	for (int32_t i = 0; i < 5; i++) {
		if (!i)
			phd_RotY(-DEGREES_TO_ROTATION(6));
		else if (i == 2)
			phd_RotY(DEGREES_TO_ROTATION(6));
		else if (i == 3)
			phd_RotZ(-DEGREES_TO_ROTATION(6));
		else if (i == 4)
			phd_RotZ(DEGREES_TO_ROTATION(6));

		XY = (int32_t*)&tsv_buffer[0];
		Z = (int32_t*)&tsv_buffer[512];
		offsets = (int32_t*)&tsv_buffer[1024];
		wraith = (WRAITH_STRUCT*)item->data;

		for (int32_t j = 0; j < 8; j++, XY += 2, Z += 2, wraith++) {
			offsets[0] = wraith->pos.x - item->pos.x_pos;
			offsets[1] = wraith->pos.y - item->pos.y_pos;
			offsets[2] = wraith->pos.z - item->pos.z_pos;
			pos.x = offsets[0] * mMXPtr[M00] + offsets[1] * mMXPtr[M01] + offsets[2] * mMXPtr[M02] + mMXPtr[M03];
			pos.y = offsets[0] * mMXPtr[M10] + offsets[1] * mMXPtr[M11] + offsets[2] * mMXPtr[M12] + mMXPtr[M13];
			pos.z = offsets[0] * mMXPtr[M20] + offsets[1] * mMXPtr[M21] + offsets[2] * mMXPtr[M22] + mMXPtr[M23];
			perspz = f_persp / pos.z;
			XY[0] = int32_t(pos.x * perspz + f_centerx);
			XY[1] = int32_t(pos.y * perspz + f_centery);
			Z[0] = (int32_t)pos.z;

			if (!j || j == 7)
				Z[1] = 0;
			else
				Z[1] = RGBONLY(wraith->r, wraith->g, wraith->b);
		}

		XY = (int32_t*)&tsv_buffer[0];
		Z = (int32_t*)&tsv_buffer[512];

		for (int32_t j = 0; j < 7; j++, XY += 2, Z += 2) {
			if (Z[0] <= f_mznear || Z[0] >= 20480)
				continue;

			// Faded from 12288 to 20480: (0x5000 - z) / 0x2000, as the exe's (0x488CFD `mov esi,0x5000; sub esi,ecx`) - upstream's
			// decompilation took (12288 - z), negative there: the far trail came out in garbage colours (log 1076). The exe also puts the
			// colour's low byte (the wraith's blue) in the red place and its red in the blue, so a fire wraith's orange trail turned bluish
			// where it fades - an error of the original, corrected by the port's ruling (log 1077): each channel stays its own.
			if (Z[0] > 12288) {
				r = (((Z[1] >> 16) & 0xFF) * (20480 - Z[0])) >> 13;
				g = (((Z[1] >> 8) & 0xFF) * (20480 - Z[0])) >> 13;
				b = ((Z[1] & 0xFF) * (20480 - Z[0])) >> 13;
				c0 = RGBA(r, g, b, 0xFF);

				r = (((Z[3] >> 16) & 0xFF) * (20480 - Z[0])) >> 13;
				g = (((Z[3] >> 8) & 0xFF) * (20480 - Z[0])) >> 13;
				b = ((Z[3] & 0xFF) * (20480 - Z[0])) >> 13;
				c1 = RGBA(r, g, b, 0xFF);
			} else {
				c0 = Z[1];
				c1 = Z[3];
			}

			x0 = XY[0];
			y0 = XY[1];
			z0 = Z[0];
			x1 = XY[2];
			y1 = XY[3];
			z1 = Z[2];

			if (ClipLine(x0, y0, z0, x1, y1, z1, phd_winxmin, phd_winymin, phd_winxmax, phd_winymax)) {
				v[0].sx = (float)x0;
				v[0].sy = (float)y0;
				v[0].sz = (float)z0;
				v[0].rhw = f_mpersp / v[0].sz * f_moneopersp;
				v[0].color = c0;
				v[0].specular = 0xFF000000;

				v[1].sx = (float)x1;
				v[1].sy = (float)y1;
				v[1].sz = (float)z1;
				v[1].rhw = f_mpersp / v[1].sz * f_moneopersp;
				v[1].color = c1;
				v[1].specular = 0xFF000000;

				AddLineSorted(v, &v[1], 6);
			}
		}
	}

	phd_PopMatrix();
}

void DrawDrips() {
	GFXTLVERTEX* v;
	DRIP_STRUCT* drip;
	FVECTOR vec = {};
	int32_t* XY;
	int32_t* Z;
	int32_t* pos;
	float perspz;
	int32_t x0, y0, z0, x1, y1, z1, r, g, b;

	v = MyVertexBuffer;

	phd_PushMatrix();
	phd_TranslateAbs(lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos);

	for (int32_t i = 0; i < 32; i++) {
		drip = &Drips[i];

		if (!drip->On)
			continue;

		XY = (int32_t*)&tsv_buffer[0];
		Z = (int32_t*)&tsv_buffer[512];
		pos = (int32_t*)&tsv_buffer[1024];
		pos[0] = drip->x - lara_item->pos.x_pos;
		pos[1] = drip->y - lara_item->pos.y_pos;
		pos[2] = drip->z - lara_item->pos.z_pos;

		// Further than 0x5000 from Lara a drip is switched off, as in tomb4 (0x48859D
		// `mov b[ebp+0xc],0`); upstream's decompilation only skipped it (twin test, log 1075).
		if (pos[0] < -20480 || pos[0] > 20480 || pos[1] < -20480 || pos[1] > 20480 || pos[2] < -20480 || pos[2] > 20480) {
			drip->On = 0;
			continue;
		}

		vec.x = pos[0] * mMXPtr[M00] + pos[1] * mMXPtr[M01] + pos[2] * mMXPtr[M02] + mMXPtr[M03];
		vec.y = pos[0] * mMXPtr[M10] + pos[1] * mMXPtr[M11] + pos[2] * mMXPtr[M12] + mMXPtr[M13];
		vec.z = pos[0] * mMXPtr[M20] + pos[1] * mMXPtr[M21] + pos[2] * mMXPtr[M22] + mMXPtr[M23];

		perspz = f_persp / vec.z;
		XY[0] = int32_t(vec.x * perspz + f_centerx);
		XY[1] = int32_t(vec.y * perspz + f_centery);
		Z[0] = (int32_t)vec.z;

		pos[1] -= drip->Yvel >> 6;

		if (room[drip->RoomNumber].flags & ROOM_NOT_INSIDE) {
			pos[0] -= SmokeWindX >> 1;
			pos[2] -= SmokeWindZ >> 1;	// z, as tomb4 (0x48837D); upstream's decompilation moved y (log 1075)
		}

		vec.x = pos[0] * mMXPtr[M00] + pos[1] * mMXPtr[M01] + pos[2] * mMXPtr[M02] + mMXPtr[M03];
		vec.y = pos[0] * mMXPtr[M10] + pos[1] * mMXPtr[M11] + pos[2] * mMXPtr[M12] + mMXPtr[M13];
		vec.z = pos[0] * mMXPtr[M20] + pos[1] * mMXPtr[M21] + pos[2] * mMXPtr[M22] + mMXPtr[M23];

		perspz = f_persp / vec.z;
		XY[2] = int32_t(vec.x * perspz + f_centerx);
		XY[3] = int32_t(vec.y * perspz + f_centery);
		Z[1] = (int32_t)vec.z;

		if (!Z[0])
			continue;

		if (Z[0] > 20480) {
			drip->On = 0;
			continue;
		}

		x0 = XY[0];
		y0 = XY[1];
		z0 = Z[0];
		x1 = XY[2];
		y1 = XY[3];
		z1 = Z[1];

		if (ClipLine(x0, y0, z0, x1, y1, z1, phd_winxmin, phd_winymin, phd_winxmax, phd_winymax)) {
			r = drip->R << 2;
			g = drip->G << 2;
			b = drip->B << 2;

			v[0].sx = (float)x0;
			v[0].sy = (float)y0;
			v[0].sz = (float)z0;
			v[0].rhw = f_mpersp / v[0].sz * f_moneopersp;
			v[0].color = RGBA(r, g, b, 0xFF);
			v[0].specular = NGFlepExePatches()->drip_specular;   // 0xFF000000 (0x488563, log 784)

			r >>= 1;
			g >>= 1;
			b >>= 1;

			v[1].sx = (float)x1;
			v[1].sy = (float)y1;
			v[1].sz = (float)z1;
			v[1].rhw = f_mpersp / v[1].sz * f_moneopersp;
			v[1].color = RGBA(r, g, b, 0xFF);
			v[1].specular = NGFlepExePatches()->drip_specular;

			AddLineSorted(v, &v[1], 6);
		}
	}

	phd_PopMatrix();
}

void DrawBubbles() {
	BUBBLE_STRUCT* bubble;
	SPRITESTRUCT* sprite;
	GFXTLVERTEX* v;
	TEXTURESTRUCT tex = {};
	FVECTOR pos = {};
	int32_t* XY;
	int32_t* Z;
	int32_t* offsets;
	float perspz;
	int32_t dx, dy, dz, size, x1, y1, x2, y2;

	v = MyVertexBuffer;

	phd_PushMatrix();
	phd_TranslateAbs(lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos);
	bubble = Bubbles;

	XY = (int32_t*)&tsv_buffer[0];
	Z = (int32_t*)&tsv_buffer[512];
	offsets = (int32_t*)&tsv_buffer[1024];

	for (int32_t i = 0; i < NGFlepExePatches()->max_bubbles; i++) {
		if (!bubble->size) {
			bubble++;
			continue;
		}

		dx = bubble->pos.x - lara_item->pos.x_pos;
		dy = bubble->pos.y - lara_item->pos.y_pos;
		dz = bubble->pos.z - lara_item->pos.z_pos;

		if (dx < -0x5000 || dx > 0x5000 || dy < -0x5000 || dy > 0x5000 || dz < -0x5000 || dz > 0x5000) {
			bubble->size = 0;
			bubble++;
			continue;
		}

		offsets[0] = dx;
		offsets[1] = dy;
		offsets[2] = dz;
		pos.x = offsets[0] * mMXPtr[M00] + offsets[1] * mMXPtr[M01] + offsets[2] * mMXPtr[M02] + mMXPtr[M03];
		pos.y = offsets[0] * mMXPtr[M10] + offsets[1] * mMXPtr[M11] + offsets[2] * mMXPtr[M12] + mMXPtr[M13];
		pos.z = offsets[0] * mMXPtr[M20] + offsets[1] * mMXPtr[M21] + offsets[2] * mMXPtr[M22] + mMXPtr[M23];
		perspz = f_persp / pos.z;
		XY[0] = int32_t(pos.x * perspz + f_centerx);
		XY[1] = int32_t(pos.y * perspz + f_centery);
		Z[0] = (int32_t)pos.z;

		if (Z[0] < 32) {
			bubble++;
			continue;
		}

		if (Z[0] > 0x5000) {
			bubble->size = 0;
			bubble++;
			continue;
		}

		size = phd_persp * (bubble->size >> 1) / Z[0];

		if (size > 128) {
			bubble->size = 0;
			// The exe jumps PAST its `add edi,18h` here (0x4840C1 -> 0x48424E), so
			// the same bubble is looked at again and the last one of the table not
			// at all that frame. An error of the original, corrected (log 819).
			bubble++;
			continue;
		}

		if (size < 4)
			size = 4;

		size >>= 1;

		x1 = XY[0] - size;
		y1 = XY[1] - size;
		x2 = XY[0] + size;
		y2 = XY[1] + size;

		if (x2 < phd_winxmin || x1 >= phd_winxmax || y2 < phd_winymin || y1 >= phd_winymax) {
			bubble++;
			continue;
		}

		sprite = &spriteinfo[objects[T4PlusGetDefaultSpritesSlotID()].mesh_index + 13];
		setXY4(v, x1, y1, x2, y1, x2, y2, x1, y2, Z[0], clipflags);
		v[0].color = RGBA(bubble->shade, bubble->shade, bubble->shade, 0xFF);
		v[1].color = RGBA(bubble->shade, bubble->shade, bubble->shade, 0xFF);
		v[2].color = RGBA(bubble->shade, bubble->shade, bubble->shade, 0xFF);
		v[3].color = RGBA(bubble->shade, bubble->shade, bubble->shade, 0xFF);
		v[0].specular = 0xFF000000;
		v[1].specular = 0xFF000000;
		v[2].specular = 0xFF000000;
		v[3].specular = 0xFF000000;
		tex.drawtype = 2;
		tex.flag = 0;
		tex.tpage = sprite->tpage;
		tex.u1 = sprite->x1;
		tex.v1 = sprite->y1;
		tex.u2 = sprite->x2;
		tex.v3 = sprite->y2;
		tex.v2 = sprite->y1;
		tex.u3 = sprite->x2;
		tex.u4 = sprite->x1;
		tex.v4 = sprite->y2;
		AddQuadSorted(v, 0, 1, 2, 3, &tex, 0);
		bubble++;
	}

	phd_PopMatrix();
}

void DrawShockwaves() {
	// The view coordinates below are the fixed sum >> 14 in tomb4 (0x48A977 ... `sar reg,0xe`): down, not towards
	// zero - floorf; upstream's decompilation truncated, one unit off left of or above the view's axis (log 1075).
	SHOCKWAVE_STRUCT* wave;
	SPRITESTRUCT* sprite;
	GFXTLVERTEX* vtx;
	TEXTURESTRUCT tex = {};
	FVECTOR p1 = {}, p2 = {}, p3 = {};
	int32_t* XY;
	int32_t* Z;
	int32_t* offsets;
	int32_t v, x1, y1, x2, y2, x3, y3, x4, y4, r, g, b, c;
	int16_t rad;

	vtx = MyVertexBuffer;

	sprite = &spriteinfo[objects[T4PlusGetDefaultSpritesSlotID()].mesh_index + 8];
	offsets = (int32_t*)&tsv_buffer[1024];

	for (int32_t i = 0; i < 16; i++) {
		wave = &ShockWaves[i];

		if (!wave->life)
			continue;

		XY = (int32_t*)&tsv_buffer[0];
		Z = (int32_t*)&tsv_buffer[512];
		phd_PushMatrix();
		phd_TranslateAbs(wave->x, wave->y, wave->z);
		phd_RotX(wave->XRot);
		offsets[1] = 0;
		offsets[5] = 0;
		offsets[9] = 0;
		rad = wave->OuterRad;

		for (int32_t j = 0; j < 2; j++) {
			offsets[0] = (rad * phd_sin(0)) >> W2V_SHIFT;
			offsets[2] = (rad * phd_cos(0)) >> W2V_SHIFT;
			offsets[4] = (rad * phd_sin(0x1000)) >> W2V_SHIFT;
			offsets[6] = (rad * phd_cos(0x1000)) >> W2V_SHIFT;
			offsets[8] = (rad * phd_sin(0x2000)) >> W2V_SHIFT;
			offsets[10] = (rad * phd_cos(0x2000)) >> W2V_SHIFT;

			for (int32_t k = 1; k < 7; k++) {
				v = k * 0x3000;

				p1.x = offsets[0] * mMXPtr[M00] + offsets[1] * mMXPtr[M01] + offsets[2] * mMXPtr[M02] + mMXPtr[M03];
				p1.y = offsets[0] * mMXPtr[M10] + offsets[1] * mMXPtr[M11] + offsets[2] * mMXPtr[M12] + mMXPtr[M13];
				p1.z = offsets[0] * mMXPtr[M20] + offsets[1] * mMXPtr[M21] + offsets[2] * mMXPtr[M22] + mMXPtr[M23];

				p2.x = offsets[4] * mMXPtr[M00] + offsets[5] * mMXPtr[M01] + offsets[6] * mMXPtr[M02] + mMXPtr[M03];
				p2.y = offsets[4] * mMXPtr[M10] + offsets[5] * mMXPtr[M11] + offsets[6] * mMXPtr[M12] + mMXPtr[M13];
				p2.z = offsets[4] * mMXPtr[M20] + offsets[5] * mMXPtr[M21] + offsets[6] * mMXPtr[M22] + mMXPtr[M23];

				p3.x = offsets[8] * mMXPtr[M00] + offsets[9] * mMXPtr[M01] + offsets[10] * mMXPtr[M02] + mMXPtr[M03];
				p3.y = offsets[8] * mMXPtr[M10] + offsets[9] * mMXPtr[M11] + offsets[10] * mMXPtr[M12] + mMXPtr[M13];
				p3.z = offsets[8] * mMXPtr[M20] + offsets[9] * mMXPtr[M21] + offsets[10] * mMXPtr[M22] + mMXPtr[M23];

				offsets[0] = (rad * phd_sin(v)) >> W2V_SHIFT;
				offsets[2] = (rad * phd_cos(v)) >> W2V_SHIFT;
				offsets[4] = (rad * phd_sin(v + 0x1000)) >> W2V_SHIFT;
				offsets[6] = (rad * phd_cos(v + 0x1000)) >> W2V_SHIFT;
				offsets[8] = (rad * phd_sin(v + 0x2000)) >> W2V_SHIFT;
				offsets[10] = (rad * phd_cos(v + 0x2000)) >> W2V_SHIFT;

				XY[0] = (int32_t)floorf(p1.x);
				XY[1] = (int32_t)floorf(p1.y);
				Z[0] = (int32_t)floorf(p1.z);

				XY[2] = (int32_t)floorf(p2.x);
				XY[3] = (int32_t)floorf(p2.y);
				Z[1] = (int32_t)floorf(p2.z);

				XY[4] = (int32_t)floorf(p3.x);
				XY[5] = (int32_t)floorf(p3.y);
				Z[2] = (int32_t)floorf(p3.z);

				XY += 6;
				Z += 3;
			}

			rad = wave->InnerRad;
		}

		phd_PopMatrix();
		XY = (int32_t*)&tsv_buffer[0];
		Z = (int32_t*)&tsv_buffer[512];

		for (int32_t j = 0; j < 16; j++) {
			x1 = XY[0];
			y1 = XY[1];
			x2 = XY[2];
			y2 = XY[3];
			x3 = XY[36];
			y3 = XY[37];
			x4 = XY[38];
			y4 = XY[39];
			setXYZ4(vtx, x1, y1, Z[0], x2, y2, Z[1], x4, y4, Z[19], x3, y3, Z[18], clipflags);

			r = wave->r;
			g = wave->g;
			b = wave->b;

			if (wave->life < 8) {
				r = (r * wave->life) >> 3;
				g = (g * wave->life) >> 3;
				b = (b * wave->life) >> 3;
			}

			c = RGBA(b, g, r, 0xFF);
			vtx[0].color = c;
			vtx[1].color = c;
			vtx[2].color = c;
			vtx[3].color = c;
			vtx[0].specular = 0xFF000000;
			vtx[1].specular = 0xFF000000;
			vtx[2].specular = 0xFF000000;
			vtx[3].specular = 0xFF000000;

			tex.drawtype = 2;
			tex.flag = 0;
			tex.tpage = sprite->tpage;
			tex.u1 = sprite->x1;
			tex.v1 = sprite->y2;
			tex.u2 = sprite->x2;
			tex.v2 = sprite->y2;
			tex.u3 = sprite->x2;
			tex.v3 = sprite->y1;
			tex.u4 = sprite->x1;
			tex.v4 = sprite->y1;
			AddQuadSorted(vtx, 0, 1, 2, 3, &tex, 1);

			XY += 2;
			Z++;
		}
	}
}

void DrawTrainFloorStrip(int32_t x, int32_t z, TEXTURESTRUCT* tex, int32_t y_and_flags) {
	PHD_VECTOR* offsets;
	GFXTLVERTEX* v;
	FVECTOR p1 = {}, p2 = {}, p3 = {};
	int32_t* Z;
	int32_t* XY;
	int32_t num, spec;
	int32_t x1, y1, z1, x2, y2, z2, x3, y3, z3, x4, y4, z4;

	v = MyVertexBuffer;

	num = 0;
	offsets = (PHD_VECTOR*)&tsv_buffer[1968];
	offsets[0].z = z;
	offsets[1].z = z + HALF_BLOCK_SIZE;
	offsets[2].z = z + BLOCK_SIZE;

	if (y_and_flags & 0x1000000) {
		offsets[1].z += BLOCK_SIZE;
		offsets[2].z += (BLOCK_SIZE * 2);
	}

	offsets[0].y = ((y_and_flags >> 16) & 0xFF) << 4;
	offsets[1].y = ((y_and_flags >> 8) & 0xFF) << 4;
	offsets[2].y = (y_and_flags & 0xFF) << 4;

	offsets[0].x = x;
	offsets[1].x = x;
	offsets[2].x = x;

	for (int32_t i = 0; i < 2; i++) {
		XY = (int32_t*)&tsv_buffer[0];
		Z = (int32_t*)&tsv_buffer[984];
		XY -= 6;
		Z -= 3;

		for (int32_t j = 0; j < 41; j++) {
			p1.x = offsets[0].x * mMXPtr[M00] + offsets[0].y * mMXPtr[M01] + offsets[0].z * mMXPtr[M02] + mMXPtr[M03];
			p1.y = offsets[0].x * mMXPtr[M10] + offsets[0].y * mMXPtr[M11] + offsets[0].z * mMXPtr[M12] + mMXPtr[M13];
			p1.z = offsets[0].x * mMXPtr[M20] + offsets[0].y * mMXPtr[M21] + offsets[0].z * mMXPtr[M22] + mMXPtr[M23];

			p2.x = offsets[1].x * mMXPtr[M00] + offsets[1].y * mMXPtr[M01] + offsets[1].z * mMXPtr[M02] + mMXPtr[M03];
			p2.y = offsets[1].x * mMXPtr[M10] + offsets[1].y * mMXPtr[M11] + offsets[1].z * mMXPtr[M12] + mMXPtr[M13];
			p2.z = offsets[1].x * mMXPtr[M20] + offsets[1].y * mMXPtr[M21] + offsets[1].z * mMXPtr[M22] + mMXPtr[M23];

			p3.x = offsets[2].x * mMXPtr[M00] + offsets[2].y * mMXPtr[M01] + offsets[2].z * mMXPtr[M02] + mMXPtr[M03];
			p3.y = offsets[2].x * mMXPtr[M10] + offsets[2].y * mMXPtr[M11] + offsets[2].z * mMXPtr[M12] + mMXPtr[M13];
			p3.z = offsets[2].x * mMXPtr[M20] + offsets[2].y * mMXPtr[M21] + offsets[2].z * mMXPtr[M22] + mMXPtr[M23];

			offsets[0].x += HALF_BLOCK_SIZE;
			offsets[1].x += HALF_BLOCK_SIZE;
			offsets[2].x += HALF_BLOCK_SIZE;
			XY += 6;
			Z += 3;

			// the fixed sums >> 14 in the exe (0x48933A ... 0x489507 `sar reg,0xe`): down, not towards zero (log 1076)
			XY[0] = (int32_t)floorf(p1.x);
			XY[1] = (int32_t)floorf(p1.y);
			Z[0] = (int32_t)floorf(p1.z);

			XY[2] = (int32_t)floorf(p2.x);
			XY[3] = (int32_t)floorf(p2.y);
			Z[1] = (int32_t)floorf(p2.z);

			XY[4] = (int32_t)floorf(p3.x);
			XY[5] = (int32_t)floorf(p3.y);
			Z[2] = (int32_t)floorf(p3.z);
		}

		offsets[0].x -= HALF_BLOCK_SIZE;
		offsets[1].x -= HALF_BLOCK_SIZE;
		offsets[2].x -= HALF_BLOCK_SIZE;
		XY = (int32_t*)&tsv_buffer[0];
		Z = (int32_t*)&tsv_buffer[984];

		for (int32_t j = num; j < num + 20; j++, XY += 12, Z += 6) {
			z1 = Z[0];
			z2 = Z[2];
			z3 = Z[6];
			z4 = Z[8];

			if (!(z1 | z2 | z3 | z4))
				continue;

			x1 = XY[0];
			y1 = XY[1];
			x2 = XY[4];
			y2 = XY[5];
			x3 = XY[12];
			y3 = XY[13];
			x4 = XY[16];
			y4 = XY[17];

			if (j < 7)
				spec = (j + 1) * 0x101010;
			else if (j >= 33)
				spec = (40 - j) * 0x101010;
			else
				spec = 0x808080;

			setXYZ4(v, x1, y1, z1, x2, y2, z2, x4, y4, z4, x3, y3, z3, clipflags);
			spec = ((spec & 0xFF) - 1) << 25;
			v[0].color = 0xFFFFFFFF;
			v[1].color = 0xFFFFFFFF;
			v[2].color = 0xFFFFFFFF;
			v[3].color = 0xFFFFFFFF;
			v[0].specular = spec;
			v[1].specular = spec;
			v[2].specular = spec;
			v[3].specular = spec;
			AddQuadSorted(v, 0, 1, 2, 3, tex, 0);
		}

		num += 20;
	}
}

void S_DrawSplashes() {	//	(also draws ripples and underwater blood (which is a ripple in disguise))
	// The view coordinates below are the fixed sum >> 14 in tomb4 (0x4843xx ... `sar reg,0xe`): down, not towards
	// zero - floorf; upstream's decompilation truncated, one unit off left of or above the view's axis (log 1075).
	SPLASH_STRUCT* splash;
	RIPPLE_STRUCT* ripple;
	SPRITESTRUCT* sprite;
	GFXTLVERTEX* v;
	TEXTURESTRUCT tex = {};
	int32_t* XY;
	int32_t* Z;
	int32_t* offsets;
	uint8_t* links;
	uint32_t c0, c1;
	int32_t x1, y1, z1, x2, y2, z2, x3, y3, z3, x4, y4, z4, linkNum, r, g, b;
	int16_t rads[6] = {};
	int16_t yVals[6] = {};

	v = MyVertexBuffer;
	offsets = (int32_t*)&tsv_buffer[1024];

	for (int32_t i = 0; i < 4; i++) {
		splash = &splashes[i];

		if (!(splash->flags & 1))
			continue;

		phd_PushMatrix();
		phd_TranslateAbs(splash->x, splash->y, splash->z);
		XY = (int32_t*)&tsv_buffer[0];
		Z = (int32_t*)&tsv_buffer[512];

		rads[0] = splash->InnerRad;
		rads[1] = splash->InnerRad + splash->InnerSize;
		rads[2] = splash->MiddleRad;
		rads[3] = splash->MiddleRad + splash->MiddleSize;
		rads[4] = splash->OuterRad;
		rads[5] = splash->OuterRad + splash->OuterSize;

		yVals[0] = 0;
		yVals[1] = splash->InnerY;
		yVals[2] = 0;
		yVals[3] = splash->MiddleY;
		yVals[4] = 0;
		yVals[5] = 0;

		for (int32_t j = 0; j < 6; j++) {
			for (int32_t k = 0; k < 0x10000; k += 0x2000) {
				offsets[0] = (rads[j] * phd_sin(k)) >> (W2V_SHIFT - 1);
				offsets[1] = yVals[j] >> 3;
				offsets[2] = (rads[j] * phd_cos(k)) >> (W2V_SHIFT - 1);
				*XY++ = (int32_t)floorf(mMXPtr[M00] * offsets[0] + mMXPtr[M01] * offsets[1] + mMXPtr[M02] * offsets[2] + mMXPtr[M03]);
				*XY++ = (int32_t)floorf(mMXPtr[M10] * offsets[0] + mMXPtr[M11] * offsets[1] + mMXPtr[M12] * offsets[2] + mMXPtr[M13]);
				*Z++ = (int32_t)floorf(mMXPtr[M20] * offsets[0] + mMXPtr[M21] * offsets[1] + mMXPtr[M22] * offsets[2] + mMXPtr[M23]);
				Z++;	//?
			}
		}

		phd_PopMatrix();
		XY = (int32_t*)&tsv_buffer[0];
		Z = (int32_t*)&tsv_buffer[512];

		for (int32_t j = 0; j < 3; j++) {
			if (j == 2 || (!j && splash->flags & 4) || (j == 1 && splash->flags & 8))
				sprite = &spriteinfo[objects[T4PlusGetDefaultSpritesSlotID()].mesh_index + 4 + ((wibble >> 4) & 3)];
			else
				sprite = &spriteinfo[objects[T4PlusGetDefaultSpritesSlotID()].mesh_index + 8];

			links = SplashLinks;
			linkNum = j << 5;

			for (int32_t k = 0; k < 8; k++) {
				x1 = XY[links[0] + linkNum];
				y1 = XY[links[0] + linkNum + 1];
				z1 = Z[links[0] + linkNum];
				links++;

				x2 = XY[links[0] + linkNum];
				y2 = XY[links[0] + linkNum + 1];
				z2 = Z[links[0] + linkNum];
				links++;

				x3 = XY[links[0] + linkNum];
				y3 = XY[links[0] + linkNum + 1];
				z3 = Z[links[0] + linkNum];
				links++;

				x4 = XY[links[0] + linkNum];
				y4 = XY[links[0] + linkNum + 1];
				z4 = Z[links[0] + linkNum];
				links++;

				setXYZ4(v, x1, y1, z1, x2, y2, z2, x4, y4, z4, x3, y3, z3, clipflags);

				r = splash->life << 1;
				g = splash->life << 1;
				b = splash->life << 1;

				if (r > 255)
					r = 255;

				if (g > 255)
					g = 255;

				if (b > 255)
					b = 255;

				c0 = RGBA(r, g, b, 0xFF);

				r = (splash->life - (splash->life >> 2)) << 1;
				g = (splash->life - (splash->life >> 2)) << 1;
				b = (splash->life - (splash->life >> 2)) << 1;

				if (r > 255)
					r = 255;

				if (g > 255)
					g = 255;

				if (b > 255)
					b = 255;

				c1 = RGBA(r, g, b, 0xFF);

				v[0].color = c0;
				v[1].color = c0;
				v[2].color = c1;
				v[3].color = c1;
				v[0].specular = 0xFF000000;
				v[1].specular = 0xFF000000;
				v[2].specular = 0xFF000000;
				v[3].specular = 0xFF000000;
				tex.drawtype = 2;
				tex.flag = 0;
				tex.tpage = sprite->tpage;
				tex.u1 = sprite->x1;
				tex.v1 = sprite->y1;
				tex.u2 = sprite->x2;
				tex.v2 = sprite->y1;
				tex.v3 = sprite->y2;
				tex.u3 = sprite->x2;
				tex.u4 = sprite->x1;
				tex.v4 = sprite->y2;
				AddQuadSorted(v, 0, 1, 2, 3, &tex, 1);
			}
		}
	}

	for (int32_t i = 0; i < 16; i++) {
		ripple = &ripples[i];

		if (!(ripple->flags & 1))
			continue;

		phd_PushMatrix();
		phd_TranslateAbs(ripple->x, ripple->y, ripple->z);

		XY = (int32_t*)&tsv_buffer[0];
		Z = (int32_t*)&tsv_buffer[512];

		offsets[0] = -ripple->size;
		offsets[1] = 0;
		offsets[2] = -ripple->size;
		*XY++ = (int32_t)floorf(mMXPtr[M00] * offsets[0] + mMXPtr[M01] * offsets[1] + mMXPtr[M02] * offsets[2] + mMXPtr[M03]);
		*XY++ = (int32_t)floorf(mMXPtr[M10] * offsets[0] + mMXPtr[M11] * offsets[1] + mMXPtr[M12] * offsets[2] + mMXPtr[M13]);
		*Z++ = (int32_t)floorf(mMXPtr[M20] * offsets[0] + mMXPtr[M21] * offsets[1] + mMXPtr[M22] * offsets[2] + mMXPtr[M23]);
		Z++;

		offsets[0] = -ripple->size;
		offsets[1] = 0;
		offsets[2] = ripple->size;
		*XY++ = (int32_t)floorf(mMXPtr[M00] * offsets[0] + mMXPtr[M01] * offsets[1] + mMXPtr[M02] * offsets[2] + mMXPtr[M03]);
		*XY++ = (int32_t)floorf(mMXPtr[M10] * offsets[0] + mMXPtr[M11] * offsets[1] + mMXPtr[M12] * offsets[2] + mMXPtr[M13]);
		*Z++ = (int32_t)floorf(mMXPtr[M20] * offsets[0] + mMXPtr[M21] * offsets[1] + mMXPtr[M22] * offsets[2] + mMXPtr[M23]);
		Z++;

		offsets[0] = ripple->size;
		offsets[1] = 0;
		offsets[2] = ripple->size;
		*XY++ = (int32_t)floorf(mMXPtr[M00] * offsets[0] + mMXPtr[M01] * offsets[1] + mMXPtr[M02] * offsets[2] + mMXPtr[M03]);
		*XY++ = (int32_t)floorf(mMXPtr[M10] * offsets[0] + mMXPtr[M11] * offsets[1] + mMXPtr[M12] * offsets[2] + mMXPtr[M13]);
		*Z++ = (int32_t)floorf(mMXPtr[M20] * offsets[0] + mMXPtr[M21] * offsets[1] + mMXPtr[M22] * offsets[2] + mMXPtr[M23]);
		Z++;

		offsets[0] = ripple->size;
		offsets[1] = 0;
		offsets[2] = -ripple->size;
		*XY++ = (int32_t)floorf(mMXPtr[M00] * offsets[0] + mMXPtr[M01] * offsets[1] + mMXPtr[M02] * offsets[2] + mMXPtr[M03]);
		*XY++ = (int32_t)floorf(mMXPtr[M10] * offsets[0] + mMXPtr[M11] * offsets[1] + mMXPtr[M12] * offsets[2] + mMXPtr[M13]);
		*Z++ = (int32_t)floorf(mMXPtr[M20] * offsets[0] + mMXPtr[M21] * offsets[1] + mMXPtr[M22] * offsets[2] + mMXPtr[M23]);
		Z++;

		phd_PopMatrix();

		XY = (int32_t*)&tsv_buffer[0];
		Z = (int32_t*)&tsv_buffer[512];

		if (ripple->flags & 0x20)
			sprite = &spriteinfo[objects[T4PlusGetDefaultSpritesSlotID()].mesh_index];
		else
			sprite = &spriteinfo[objects[T4PlusGetDefaultSpritesSlotID()].mesh_index + 9];

		x1 = *XY++;
		y1 = *XY++;
		z1 = *Z++;
		Z++;

		x2 = *XY++;
		y2 = *XY++;
		z2 = *Z++;
		Z++;

		x3 = *XY++;
		y3 = *XY++;
		z3 = *Z++;
		Z++;

		x4 = *XY++;
		y4 = *XY++;
		z4 = *Z++;
		Z++;

		setXYZ4(v, x1, y1, z1, x2, y2, z2, x3, y3, z3, x4, y4, z4, clipflags);

		if (ripple->flags & 0x10) {
			if (ripple->flags & 0x20) {
				if (ripple->init) {
					r = (ripple->init >> 1) << 1;
					g = 0;
					b = (ripple->init >> 4) << 1;
				} else {
					r = (ripple->life >> 1) << 1;
					g = 0;
					b = (ripple->life >> 4) << 1;
				}
			} else {
				if (ripple->init) {
					r = ripple->init << 1;
					g = ripple->init << 1;
					b = ripple->init << 1;
				} else {
					r = ripple->life << 1;
					g = ripple->life << 1;
					b = ripple->life << 1;
				}
			}
		} else {
			if (ripple->init) {
				r = ripple->init << 2;
				g = ripple->init << 2;
				b = ripple->init << 2;
			} else {
				r = ripple->life << 2;
				g = ripple->life << 2;
				b = ripple->life << 2;
			}
		}

		if (r > 255)
			r = 255;

		if (g > 255)
			g = 255;

		if (b > 255)
			b = 255;

		c0 = RGBA(r, g, b, 0xFF);

		v[0].color = c0;
		v[1].color = c0;
		v[2].color = c0;
		v[3].color = c0;
		v[0].specular = 0xFF000000;
		v[1].specular = 0xFF000000;
		v[2].specular = 0xFF000000;
		v[3].specular = 0xFF000000;
		tex.drawtype = 2;
		tex.flag = 0;
		tex.tpage = sprite->tpage;
		tex.u1 = sprite->x1;
		tex.v1 = sprite->y1;
		tex.u2 = sprite->x2;
		tex.v2 = sprite->y1;
		tex.v3 = sprite->y2;
		tex.u3 = sprite->x2;
		tex.u4 = sprite->x1;
		tex.v4 = sprite->y2;
		AddQuadSorted(v, 0, 1, 2, 3, &tex, 1);
	}
}

bool ClipLine(int32_t& x1, int32_t& y1, int32_t z1, int32_t& x2, int32_t& y2, int32_t z2, int32_t xMin, int32_t yMin, int32_t w, int32_t h) {
	float clip;

	if (z1 < 20 || z2 < 20)
		return 0;

	if (x1 < xMin && x2 < xMin || y1 < yMin && y2 < yMin)
		return 0;

	if (x1 > w && x2 > w || y1 > h && y2 > h)
		return 0;

	if (x1 > w) {
		clip = ((float)w - x2) / float(x1 - x2);
		x1 = w;
		y1 = int32_t((y1 - y2) * clip + y2);
	}

	if (x2 > w) {
		clip = ((float)w - x1) / float(x2 - x1);
		x2 = w;
		y2 = int32_t((y2 - y1) * clip + y1);
	}

	if (x1 < xMin) {
		clip = ((float)xMin - x1) / float(x2 - x1);
		x1 = xMin;
		y1 = int32_t((y2 - y1) * clip + y1);
	}

	if (x2 < xMin) {
		clip = ((float)xMin - x2) / float(x1 - x2);
		x2 = xMin;
		y2 = int32_t((y1 - y2) * clip + y2);
	}

	if (y1 > h) {
		clip = ((float)h - y2) / float(y1 - y2);
		y1 = h;
		x1 = int32_t((x1 - x2) * clip + x2);
	}

	if (y2 > h) {
		clip = ((float)h - y1) / float(y2 - y1);
		y2 = h;
		x2 = int32_t((x2 - x1) * clip + x1);
	}

	if (y1 < yMin) {
		clip = ((float)yMin - y1) / float(y2 - y1);
		y1 = yMin;
		x1 = int32_t((x2 - x1) * clip + x1);
	}

	if (y2 < yMin) {
		clip = ((float)yMin - y2) / float(y1 - y2);
		y2 = yMin;
		x2 = int32_t((x1 - x2) * clip + x2);
	}

	return 1;
}

void S_DrawFireSparks(int32_t size, int32_t life) {
	FIRE_SPARKS* sptr;
	SPRITESTRUCT* sprite;
	GFXTLVERTEX* v;
	TEXTURESTRUCT tex = {};
	FVECTOR pos = {};
	int32_t* XY;
	int32_t* Z;
	int32_t* offsets;
	float perspz;
	uint32_t r, g, b, col;
	int32_t newSize, negSize, s, c, sx1, cx1, sx2, cx2;
	int32_t dx, dy, dz, x1, y1, x2, y2, x3, y3, x4, y4;
	int16_t ang;

	v = MyVertexBuffer;
	XY = (int32_t*)&tsv_buffer[0];
	Z = (int32_t*)&tsv_buffer[512];
	offsets = (int32_t*)&tsv_buffer[1024];

	for (int32_t i = 0; i < MAX_FIRE_SPARKS; i++) {
		sptr = &fire_spark[i];

		if (!sptr->On)
			continue;

		dx = sptr->x >> (2 - size);
		dy = sptr->y >> (2 - size);
		dz = sptr->z >> (2 - size);

		if (dx < -0x5000 || dx > 0x5000 || dy < -0x5000 || dy > 0x5000 || dz < -0x5000 || dz > 0x5000)
			continue;

		offsets[0] = dx;
		offsets[1] = dy;
		offsets[2] = dz;
		pos.x = offsets[0] * mMXPtr[M00] + offsets[1] * mMXPtr[M01] + offsets[2] * mMXPtr[M02] + mMXPtr[M03];
		pos.y = offsets[0] * mMXPtr[M10] + offsets[1] * mMXPtr[M11] + offsets[2] * mMXPtr[M12] + mMXPtr[M13];
		pos.z = offsets[0] * mMXPtr[M20] + offsets[1] * mMXPtr[M21] + offsets[2] * mMXPtr[M22] + mMXPtr[M23];
		perspz = f_persp / pos.z;
		XY[0] = int32_t(pos.x * perspz + f_centerx);
		XY[1] = int32_t(pos.y * perspz + f_centery);
		Z[0] = (int32_t)pos.z;


		if (Z[0] <= 100 || Z[0] >= 0x5000)	// nearer than 100: not drawn (tomb4 `cmp reg,0x64`, log 1075)
			continue;

		newSize = (((phd_persp * sptr->Size) << 2) / Z[0]) >> (2 - size);

		if (newSize > (sptr->Size << 2))
			newSize = (sptr->Size << 2);
		else if (newSize < 4)
			newSize = 4;

		negSize = (-newSize) >> 1;	// the negative half as tomb4 (0x484DF5 `neg; sar 1` of the whole size), log 1075
		newSize >>= 1;

		if (XY[0] + newSize < phd_winxmin || XY[0] - newSize >= phd_winxmax || XY[1] + newSize < phd_winymin || XY[1] - newSize >= phd_winymax)
			continue;

		if (sptr->Flags & SF_ROTATE) {
			ang = sptr->RotAng << 1;
			s = rcossin_tbl[ang];
			c = rcossin_tbl[ang + 1];
			sx1 = (negSize * s) >> (W2V_SHIFT - 2);
			cx1 = (negSize * c) >> (W2V_SHIFT - 2);
			sx2 = (newSize * s) >> (W2V_SHIFT - 2);
			cx2 = (newSize * c) >> (W2V_SHIFT - 2);
			x1 = XY[0] + (sx1 - cx1);
			y1 = XY[1] + sx1 + cx1;
			x2 = XY[0] + (sx2 - cx1);
			y2 = XY[1] + sx1 + cx2;
			x3 = XY[0] + (sx2 - cx2);
			y3 = XY[1] + sx2 + cx2;
			x4 = XY[0] + (sx1 - cx2);
			y4 = XY[1] + sx2 + cx1;
			setXY4(v, x1, y1, x2, y2, x3, y3, x4, y4, Z[0], clipflags);
		} else {
			x1 = XY[0] - newSize;
			x2 = XY[0] + newSize;
			y1 = XY[1] - newSize;
			y2 = XY[1] + newSize;
			setXY4(v, x1, y1, x2, y1, x2, y2, x1, y2, Z[0], clipflags);
		}

		sprite = &spriteinfo[sptr->Def];

		if (Z[0] <= 0x3000) {
			r = sptr->R;
			g = sptr->G;
			b = sptr->B;
		} else {
			r = ((0x5000 - Z[0]) * sptr->R) >> 13;
			g = ((0x5000 - Z[0]) * sptr->G) >> 13;
			b = ((0x5000 - Z[0]) * sptr->B) >> 13;
		}

		r = (r * life) >> 8;
		g = (g * life) >> 8;
		b = (b * life) >> 8;
		col = RGBA(r, g, b, 0xFF);
		tex.drawtype = 2;

		if (sptr->Flags & 1 && NGFlepExePatches()->fire_smoke_dark) {   // 0x484F92 -> 0x84D9AE (log 1323)
			tex.drawtype = 5;
			col = ((col << 2) | 0xFF000000) & 0xFFFCFCFC;
		}

		v[0].color = col;
		v[1].color = col;
		v[2].color = col;
		v[3].color = col;
		v[0].specular = 0xFF000000;
		v[1].specular = 0xFF000000;
		v[2].specular = 0xFF000000;
		v[3].specular = 0xFF000000;
		tex.flag = 0;
		tex.tpage = sprite->tpage;
		tex.u1 = sprite->x1;
		tex.v1 = sprite->y1;
		tex.u2 = sprite->x2;
		tex.v2 = sprite->y1;
		tex.u3 = sprite->x2;
		tex.v3 = sprite->y2;
		tex.u4 = sprite->x1;
		tex.v4 = sprite->y2;
		AddQuadSorted(v, 0, 1, 2, 3, &tex, 0);
		AddQuadSorted(v, 0, 1, 2, 3, &tex, 0);
	}
}

void DrawRope(ROPE_STRUCT* rope) {
	SPRITESTRUCT* sprite;
	GFXTLVERTEX* v;
	TEXTURESTRUCT tex = {};
	int32_t dx, dy, d, b, w, spec;
	int32_t x1, y1, z1, x2, y2, z2, x3, y3, x4, y4;

	v = MyVertexBuffer;

	ProjectRopePoints(rope);
	dx = rope->Coords[1][0] - rope->Coords[0][0];
	dy = rope->Coords[1][1] - rope->Coords[0][1];
	d = SQUARE(dx) + SQUARE(dy);
	d = phd_sqrt(abs(d));

	dx <<= W2V_SHIFT + 2;
	dy <<= W2V_SHIFT + 2;
	d <<= W2V_SHIFT + 2;

	if (d) {
		d = ((0x1000000 / (d >> 8)) << 8) >> 8;
		b = dx;
		dx = ((int64_t)-dy * (int64_t)d) >> (W2V_SHIFT + 2);
		dy = ((int64_t)b * (int64_t)d) >> (W2V_SHIFT + 2);
	}

	w = 0x60000;

	if (rope->Coords[0][2]) {
		w = 0x60000 * phd_persp / rope->Coords[0][2];

		if (w < 1)
			w = 1;
	}

	w <<= (W2V_SHIFT + 2);
	dx = (((int64_t)dx * (int64_t)w) >> (W2V_SHIFT + 2)) >> (W2V_SHIFT + 2);
	dy = (((int64_t)dy * (int64_t)w) >> (W2V_SHIFT + 2)) >> (W2V_SHIFT + 2);
	x1 = rope->Coords[0][0] - dx;
	y1 = rope->Coords[0][1] - dy;
	z1 = rope->Coords[0][2] >> W2V_SHIFT;
	x4 = rope->Coords[0][0] + dx;
	y4 = rope->Coords[0][1] + dy;

	for (int32_t i = 0; i < 23; i++) {
		dx = rope->Coords[i + 1][0] - rope->Coords[i][0];
		dy = rope->Coords[i + 1][1] - rope->Coords[i][1];
		d = SQUARE(dx) + SQUARE(dy);
		d = phd_sqrt(abs(d));

		dx <<= W2V_SHIFT + 2;
		dy <<= W2V_SHIFT + 2;
		d <<= W2V_SHIFT + 2;

		if (d) {
			d = ((0x1000000 / (d >> 8)) << 8) >> 8;
			b = dx;
			dx = ((int64_t)-dy * (int64_t)d) >> (W2V_SHIFT + 2);
			dy = ((int64_t)b * (int64_t)d) >> (W2V_SHIFT + 2);
		}

		w = 0x60000;

		if (rope->Coords[i][2]) {
			w = 0x60000 * phd_persp / rope->Coords[i][2];

			if (w < 3)
				w = 3;
		}

		w <<= (W2V_SHIFT + 2);
		dx = (((int64_t)dx * (int64_t)w) >> (W2V_SHIFT + 2)) >> (W2V_SHIFT + 2);
		dy = (((int64_t)dy * (int64_t)w) >> (W2V_SHIFT + 2)) >> (W2V_SHIFT + 2);
		x2 = rope->Coords[i + 1][0] - dx;
		y2 = rope->Coords[i + 1][1] - dy;
		z2 = rope->Coords[i + 1][2] >> W2V_SHIFT;
		x3 = rope->Coords[i + 1][0] + dx;
		y3 = rope->Coords[i + 1][1] + dy;

		if ((double)z1 > f_mznear && (double)z2 > f_mznear) {
			setXY4(v, x1, y1, x2, y2, x3, y3, x4, y4, z1, clipflags);
			v[0].color = 0xFF7F7F7F;
			v[1].color = 0xFF7F7F7F;
			v[2].color = 0xFF7F7F7F;
			v[3].color = 0xFF7F7F7F;

			spec = 255;

			if (z1 > 0x3000)
				spec = (255 * (0x5000 - z1)) >> 13;

			v[0].specular = spec << 24;
			v[1].specular = spec << 24;
			v[2].specular = spec << 24;
			v[3].specular = spec << 24;
			sprite = &spriteinfo[objects[T4PlusGetDefaultSpritesSlotID()].mesh_index + (rope >= RopeList && rope < RopeList + 16 ? trep_extras.rope_sprite[rope - RopeList] : 16)];   // eSSe's (log 1300)
			tex.drawtype = 1;
			tex.flag = 0;
			tex.tpage = sprite->tpage;
			tex.u1 = sprite->x1;
			tex.v1 = sprite->y1;
			tex.u2 = sprite->x1;
			tex.v2 = sprite->y2;
			tex.u3 = sprite->x2;
			tex.v3 = sprite->y2;
			tex.u4 = sprite->x2;
			tex.v4 = sprite->y1;
			AddQuadSorted(v, 0, 1, 2, 3, &tex, 0);
		}

		x1 = x2;
		y1 = y2;
		z1 = z2;
		x4 = x3;
		y4 = y3;
	}
}

void DrawBlood() {
	BLOOD_STRUCT* bptr;
	SPRITESTRUCT* sprite;
	GFXTLVERTEX* v;
	TEXTURESTRUCT tex = {};
	FVECTOR pos = {};
	int32_t* XY;
	int32_t* Z;
	int32_t* offsets;
	float perspz;
	uint32_t r, col;
	int32_t size, s, c;
	int32_t dx, dy, dz, x1, y1, x2, y2, x3, y3, x4, y4;
	int16_t ang;

	v = MyVertexBuffer;

	phd_PushMatrix();
	phd_TranslateAbs(lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos);
	sprite = &spriteinfo[objects[T4PlusGetDefaultSpritesSlotID()].mesh_index + 15];
	XY = (int32_t*)&tsv_buffer[0];
	Z = (int32_t*)&tsv_buffer[512];
	offsets = (int32_t*)&tsv_buffer[1024];

	for (int32_t i = 0; i < 32; i++) {
		bptr = &blood[i];

		if (!bptr->On)
			continue;

		dx = bptr->x - lara_item->pos.x_pos;
		dy = bptr->y - lara_item->pos.y_pos;
		dz = bptr->z - lara_item->pos.z_pos;

		if (dx < -0x5000 || dx > 0x5000 || dy < -0x5000 || dy > 0x5000 || dz < -0x5000 || dz > 0x5000)
			continue;

		offsets[0] = dx;
		offsets[1] = dy;
		offsets[2] = dz;
		pos.x = offsets[0] * mMXPtr[M00] + offsets[1] * mMXPtr[M01] + offsets[2] * mMXPtr[M02] + mMXPtr[M03];
		pos.y = offsets[0] * mMXPtr[M10] + offsets[1] * mMXPtr[M11] + offsets[2] * mMXPtr[M12] + mMXPtr[M13];
		pos.z = offsets[0] * mMXPtr[M20] + offsets[1] * mMXPtr[M21] + offsets[2] * mMXPtr[M22] + mMXPtr[M23];
		perspz = f_persp / pos.z;
		XY[0] = int32_t(pos.x * perspz + f_centerx);
		XY[1] = int32_t(pos.y * perspz + f_centery);
		Z[0] = (int32_t)pos.z;

		if (Z[0] <= 100 || Z[0] >= 0x5000)	// nearer than 100: not drawn (tomb4 `cmp reg,0x64`, log 1075)
			continue;

		size = ((phd_persp * bptr->Size) << 1) / Z[0];

		if (size > (bptr->Size << 1))
			size = (bptr->Size << 1);
		else if (size < 4)
			size = 4;

		size <<= 1;
		ang = bptr->RotAng << 1;
		s = (size * rcossin_tbl[ang]) >> (W2V_SHIFT - 2);
		c = (size * rcossin_tbl[ang + 1]) >> (W2V_SHIFT - 2);
		x1 = c + XY[0] - s;
		y1 = XY[1] - c - s;
		x2 = s + c + XY[0];
		y2 = c + XY[1] - s;
		x3 = s + XY[0] - c;
		y3 = s + XY[1] + c;
		x4 = XY[0] - c - s;
		y4 = XY[1] - c + s;
		setXY4(v, x1, y1, x2, y2, x3, y3, x4, y4, Z[0], clipflags);

		if (Z[0] <= 0x3000)
			col = RGBA(bptr->Shade, 0, 0, 0xFF);
		else {
			r = ((0x5000 - Z[0]) * bptr->Shade) >> 13;
			col = RGBA(r, 0, 0, 0xFF);
		}

		v[0].color = col;
		v[1].color = col;
		v[2].color = col;
		v[3].color = col;
		v[0].specular = 0xFF000000;
		v[1].specular = 0xFF000000;
		v[2].specular = 0xFF000000;
		v[3].specular = 0xFF000000;
		tex.drawtype = 2;
		tex.flag = 0;
		tex.tpage = sprite->tpage;
		tex.u1 = sprite->x1;
		tex.v1 = sprite->y1;
		tex.u2 = sprite->x2;
		tex.v2 = sprite->y1;
		tex.u3 = sprite->x2;
		tex.v3 = sprite->y2;
		tex.u4 = sprite->x1;
		tex.v4 = sprite->y2;
		AddQuadSorted(v, 0, 1, 2, 3, &tex, 0);
	}

	phd_PopMatrix();
}

void S_DrawSmokeSparks() {
	SMOKE_SPARKS* sptr;
	SPRITESTRUCT* sprite;
	GFXTLVERTEX* v;
	TEXTURESTRUCT tex = {};
	FVECTOR pos = {};
	int32_t* XY;
	int32_t* Z;
	int32_t* offsets;
	float perspz;
	int32_t is_mirror, size, negsize, col, s, c, ss, cs, sm, cm;
	int32_t dx, dy, dz, x1, y1, x2, y2, x3, y3, x4, y4;
	int16_t ang;

	v = MyVertexBuffer;

	phd_PushMatrix();
	phd_TranslateAbs(lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos);
	XY = (int32_t*)&tsv_buffer[0];
	Z = (int32_t*)&tsv_buffer[512];
	offsets = (int32_t*)&tsv_buffer[1024];
	is_mirror = 0;
	sptr = &smoke_spark[0];

	for (int32_t i = 0; i < 32; i++) {
		if (!sptr->On) {
			sptr++;
			continue;
		}

		if (sptr->mirror && !is_mirror)
			is_mirror = 1;
		else
			is_mirror = 0;

		dx = sptr->x - lara_item->pos.x_pos;
		dy = sptr->y - lara_item->pos.y_pos;
		dz = sptr->z - lara_item->pos.z_pos;

		if (is_mirror)
			dz = 2 * gfMirrorZPlane - lara_item->pos.z_pos - sptr->z;

		if (dx < -0x5000 || dx > 0x5000 || dy < -0x5000 || dy > 0x5000 || dz < -0x5000 || dz > 0x5000) {
			if (!is_mirror)
				sptr++;

			continue;
		}

		offsets[0] = dx;
		offsets[1] = dy;
		offsets[2] = dz;
		pos.x = offsets[0] * mMXPtr[M00] + offsets[1] * mMXPtr[M01] + offsets[2] * mMXPtr[M02] + mMXPtr[M03];
		pos.y = offsets[0] * mMXPtr[M10] + offsets[1] * mMXPtr[M11] + offsets[2] * mMXPtr[M12] + mMXPtr[M13];
		pos.z = offsets[0] * mMXPtr[M20] + offsets[1] * mMXPtr[M21] + offsets[2] * mMXPtr[M22] + mMXPtr[M23];
		perspz = f_persp / pos.z;
		XY[0] = int32_t(pos.x * perspz + f_centerx);
		XY[1] = int32_t(pos.y * perspz + f_centery);
		Z[0] = (int32_t)pos.z;

		if (Z[0] <= 100 || Z[0] >= 0x5000) {	// nearer than 100: not drawn (tomb4 0x4851CF `cmp esi,0x64`, log 1075)
			if (!is_mirror)
				sptr++;

			continue;
		}

		size = ((phd_persp * sptr->Size) << 2) / Z[0];

		if (size > (sptr->Size << 2))
			size = (sptr->Size << 2);
		else if (size < 4)
			size = 4;

		negsize = (-size) >> 1;	// the negative half as tomb4 (0x48529E `neg; sar 1` of the whole size), log 1075
		size >>= 1;

		if (XY[0] + size < phd_winxmin || XY[0] - size >= phd_winxmax || XY[1] + size < phd_winymin || XY[1] - size >= phd_winymax) {
			if (!is_mirror)
				sptr++;

			continue;
		}

		if (sptr->Flags & SF_ROTATE) {
			ang = sptr->RotAng << 1;
			s = rcossin_tbl[ang];
			c = rcossin_tbl[ang + 1];
			ss = (s * size) >> (W2V_SHIFT - 2);
			cs = (c * size) >> (W2V_SHIFT - 2);
			sm = (s * negsize) >> (W2V_SHIFT - 2);
			cm = (c * negsize) >> (W2V_SHIFT - 2);

			x1 = sm + XY[0] - cm;
			y1 = sm + XY[1] + cm;
			x2 = XY[0] - cm + ss;
			y2 = sm + XY[1] + cs;
			x3 = ss + XY[0] - cs;
			y3 = cs + XY[1] + ss;
			x4 = sm + XY[0] - cs;
			y4 = ss + XY[1] + cm;

			setXY4(v, x1, y1, x2, y2, x3, y3, x4, y4, Z[0], clipflags);
		} else {
			x1 = XY[0] - size;
			y1 = XY[1] - size;
			x2 = XY[0] + size;
			y2 = XY[1] + size;
			setXY4(v, x1, y1, x2, y1, x2, y2, x1, y2, Z[0], clipflags);
		}

		sprite = &spriteinfo[sptr->Def];

		if (Z[0] <= 0x3000)
			col = sptr->Shade;
		else
			col = ((0x5000 - Z[0]) * sptr->Shade) >> 13;

		v[0].color = RGBA(col, col, col, 0xFF);
		v[1].color = RGBA(col, col, col, 0xFF);
		v[2].color = RGBA(col, col, col, 0xFF);
		v[3].color = RGBA(col, col, col, 0xFF);
		v[0].specular = 0xFF000000;
		v[1].specular = 0xFF000000;
		v[2].specular = 0xFF000000;
		v[3].specular = 0xFF000000;
		tex.drawtype = 2;
		tex.flag = 0;
		tex.tpage = sprite->tpage;
		tex.u1 = sprite->x1;
		tex.v1 = sprite->y1;
		tex.u2 = sprite->x2;
		tex.v3 = sprite->y2;
		tex.v2 = sprite->y1;
		tex.u3 = sprite->x2;
		tex.u4 = sprite->x1;
		tex.v4 = sprite->y2;
		AddQuadSorted(v, 0, 1, 2, 3, &tex, 0);

		if (!is_mirror)
			sptr++;
	}

	phd_PopMatrix();
}

void DoUwEffect() {
	WATER_DUST* p;
	SPRITESTRUCT* sprite = {};
	GFXTLVERTEX* v;
	TEXTURESTRUCT tex = {};
	FVECTOR pos = {};
	int32_t* XY;
	int32_t* Z;
	int32_t* offsets;
	float perspz;
	int32_t num_alive, rad, ang, x, y, z, size, col, yv;

	v = MyVertexBuffer;
	num_alive = 0;

	for (int32_t i = 0; i < 256; i++) {
		p = &uwdust[i];

		if (!p->pos.x && num_alive < NGFlepExePatches()->uw_dust_amount) {   // 16; Customizer constants (log 745)
			num_alive++;
			rad = GetRandomDraw() & 0xFFF;
			ang = GetRandomDraw() & 0x1FFE;
			x = (rad * rcossin_tbl[ang]) >> (W2V_SHIFT - 2);
			y = (GetRandomDraw() & 0x7FF) - 1024;
			z = (rad * rcossin_tbl[ang + 1]) >> (W2V_SHIFT - 2);
			p->pos.x = lara_item->pos.x_pos + x;
			p->pos.y = lara_item->pos.y_pos + y;
			p->pos.z = lara_item->pos.z_pos + z;

			if (IsRoomOutside(p->pos.x, p->pos.y, p->pos.z) < 0 || !(room[IsRoomOutsideNo].flags & ROOM_UNDERWATER)) {
				p->pos.x = 0;
				continue;
			}

			p->life = (GetRandomDraw() & 7) + NGFlepExePatches()->uw_dust_life;
			p->xvel = GetRandomDraw() & 3;

			if (p->xvel == 2)
				p->xvel = -1;

			p->yvel = ((GetRandomDraw() & 7) + 8) << 3;
			p->zvel = GetRandomDraw() & 3;

			if (p->zvel == 2)
				p->zvel = -1;
		}

		p->pos.x += p->xvel;
		p->pos.y += (p->yvel & ~7) >> 6;
		p->pos.z += p->zvel;

		if (!p->life) {
			p->pos.x = 0;
			continue;
		}

		p->life--;

		if ((p->yvel & 7) < 7)
			p->yvel++;
	}

	sprite = &spriteinfo[objects[T4PlusGetDefaultSpritesSlotID()].mesh_index + 10];
	XY = (int32_t*)&tsv_buffer[0];
	Z = (int32_t*)&tsv_buffer[512];
	offsets = (int32_t*)&tsv_buffer[1024];
	phd_PushMatrix();
	phd_TranslateAbs(lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos);

	for (int32_t i = 0; i < 256; i++) {
		p = &uwdust[i];

		if (!p->pos.x)
			continue;

		x = p->pos.x - lara_item->pos.x_pos;
		y = p->pos.y - lara_item->pos.y_pos;
		z = p->pos.z - lara_item->pos.z_pos;
		offsets[0] = x;
		offsets[1] = y;
		offsets[2] = z;
		pos.x = offsets[0] * mMXPtr[M00] + offsets[1] * mMXPtr[M01] + offsets[2] * mMXPtr[M02] + mMXPtr[M03];
		pos.y = offsets[0] * mMXPtr[M10] + offsets[1] * mMXPtr[M11] + offsets[2] * mMXPtr[M12] + mMXPtr[M13];
		pos.z = offsets[0] * mMXPtr[M20] + offsets[1] * mMXPtr[M21] + offsets[2] * mMXPtr[M22] + mMXPtr[M23];
		perspz = f_persp / pos.z;
		XY[0] = int32_t(pos.x * perspz + f_centerx);
		XY[1] = int32_t(pos.y * perspz + f_centery);
		Z[0] = (int32_t)pos.z;

		if (Z[0] < 32) {
			if (p->life > 16)
				p->life = 16;

			continue;
		}

		if (XY[0] < phd_winxmin || XY[0] > phd_winxmax || XY[1] < phd_winymin || XY[1] > phd_winymax)
			continue;

		size = (phd_persp * (p->yvel >> 3)) / (Z[0] >> 4);

		if (size < 1)
			size = 6;
		else if (size > NGFlepExePatches()->uw_dust_max_size)
			size = NGFlepExePatches()->uw_dust_max_size;

		size = (0x5556 * size) >> 16;

		// The window's width / 512 in integers, as tomb4 (0x48893E..0x488960: cdq, sar 9, fild, fimul): 1 at
		// 800 wide, 3 at 1920; upstream's decompilation divided by 512.0F (log 1075).
		if (phd_winwidth > 512)
			size = int32_t(float(phd_winwidth / 512) * (float)size);

		if ((p->yvel & 7) == 7) {
			if (p->life > 18)
				col = 0xFF404040;
			else
				col = (p->life | ((p->life | ((p->life | 0xFFFFFFC0) << 8)) << 8)) << 2;	//decipher me
		} else {
			yv = (p->yvel & 7) << 2;
			col = (yv | ((yv | ((yv | 0xFFFFFF80) << 8)) << 8)) << 1;	//decipher me
		}

		setXY3(v, XY[0] + size, XY[1] - (size << 1), XY[0] + size, XY[1] + size, XY[0] - (size << 1), XY[1] + size, Z[0], clipflags);
		v[0].color = col;
		v[1].color = col;
		v[2].color = col;
		v[0].specular = 0xFF000000;
		v[1].specular = 0xFF000000;
		v[2].specular = 0xFF000000;
		tex.drawtype = 2;
		tex.flag = 0;
		tex.tpage = sprite->tpage;
		tex.u1 = sprite->x2;
		tex.v1 = sprite->y1;
		tex.u2 = sprite->x2;
		tex.v2 = sprite->y2;
		tex.u3 = sprite->x1;
		tex.v3 = sprite->y2;
		AddTriSorted(v, 0, 1, 2, &tex, 0);
	}

	phd_PopMatrix();
}

void DrawLightning() {
	// The view coordinates below are the fixed sum >> 14 in tomb4 (0x48B8F0 ... `sar reg,0xe`): down, not towards
	// zero - floorf; upstream's decompilation truncated, one unit off left of or above the view's axis (log 1075).
	LIGHTNING_STRUCT* pL;
	SPRITESTRUCT* sprite;
	PHD_VECTOR* vec;
	SVECTOR* offsets;
	GFXTLVERTEX* v;
	TEXTURESTRUCT tex = {};
	FVECTOR p1 = {}, p2 = {}, p3 = {};
	int32_t* XY;
	int32_t* Z;
	float perspz;
	int32_t c, xsize, ysize, r, g, b;
	int32_t x1, y1, z1, x2, y2, z2, z;

	v = MyVertexBuffer;

	phd_PushMatrix();
	phd_TranslateAbs(lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos);
	sprite = &spriteinfo[objects[T4PlusGetDefaultSpritesSlotID()].mesh_index + 28];

	for (int32_t i = 0; i < MAX_LIGHTNING; i++) {
		pL = &Lightning[i];

		if (!pL->Life)
			continue;

		vec = (PHD_VECTOR*)&tsv_buffer[512];
		memcpy(&vec[0], &pL->Point[0], sizeof(PHD_VECTOR));
		memcpy(&vec[1], &pL->Point[0], 4 * sizeof(PHD_VECTOR));
		memcpy(&vec[5], &pL->Point[3], sizeof(PHD_VECTOR));

		for (int32_t j = 0; j < 6; j++) {
			vec[j].x -= lara_item->pos.x_pos;
			vec[j].y -= lara_item->pos.y_pos;
			vec[j].z -= lara_item->pos.z_pos;
		}

		offsets = (SVECTOR*)&tsv_buffer[0];
		XY = (int32_t*)&tsv_buffer[1024];
		Z = (int32_t*)&tsv_buffer[2048];
		CalcLightningSpline(vec, offsets, pL);

		if (abs(vec[0].x) > 0x6000 || abs(vec[0].y) > 0x6000 || abs(vec[0].z) > 0x6000)
			continue;

		for (int32_t j = 0; j < pL->Segments; j++) {
			p1.x = offsets[0].x * mMXPtr[M00] + offsets[0].y * mMXPtr[M01] + offsets[0].z * mMXPtr[M02] + mMXPtr[M03];
			p1.y = offsets[0].x * mMXPtr[M10] + offsets[0].y * mMXPtr[M11] + offsets[0].z * mMXPtr[M12] + mMXPtr[M13];
			p1.z = offsets[0].x * mMXPtr[M20] + offsets[0].y * mMXPtr[M21] + offsets[0].z * mMXPtr[M22] + mMXPtr[M23];

			p2.x = offsets[1].x * mMXPtr[M00] + offsets[1].y * mMXPtr[M01] + offsets[1].z * mMXPtr[M02] + mMXPtr[M03];
			p2.y = offsets[1].x * mMXPtr[M10] + offsets[1].y * mMXPtr[M11] + offsets[1].z * mMXPtr[M12] + mMXPtr[M13];
			p2.z = offsets[1].x * mMXPtr[M20] + offsets[1].y * mMXPtr[M21] + offsets[1].z * mMXPtr[M22] + mMXPtr[M23];

			p3.x = offsets[2].x * mMXPtr[M00] + offsets[2].y * mMXPtr[M01] + offsets[2].z * mMXPtr[M02] + mMXPtr[M03];
			p3.y = offsets[2].x * mMXPtr[M10] + offsets[2].y * mMXPtr[M11] + offsets[2].z * mMXPtr[M12] + mMXPtr[M13];
			p3.z = offsets[2].x * mMXPtr[M20] + offsets[2].y * mMXPtr[M21] + offsets[2].z * mMXPtr[M22] + mMXPtr[M23];

			XY[0] = (int32_t)floorf(p1.x);
			XY[1] = (int32_t)floorf(p1.y);
			Z[0] = (int32_t)floorf(p1.z);

			XY[2] = (int32_t)floorf(p2.x);
			XY[3] = (int32_t)floorf(p2.y);
			Z[1] = (int32_t)floorf(p2.z);

			XY[4] = (int32_t)floorf(p3.x);
			XY[5] = (int32_t)floorf(p3.y);
			Z[2] = (int32_t)floorf(p3.z);

			offsets += 3;
			XY += 6;
			Z += 3;
		}

		XY = (int32_t*)&tsv_buffer[1024];
		Z = (int32_t*)&tsv_buffer[2048];

		for (int32_t j = 0; j < 3 * pL->Segments - 1; j++) {
			if (pL->Life < 16)
				c = pL->Life << 2;
			else
				c = 64;

			if (Z[0] > 0x3000)
				c = (c * (0x5000 - *Z)) >> 13;

			c = RGBA(c, c, c, 66);

			x1 = XY[0];
			y1 = XY[1];
			z1 = Z[0];
			x2 = XY[2];
			y2 = XY[3];
			z2 = Z[1];
			setXYZ4(v, x1, y1, z1, x2, y2, z2, x1, y1, z1, x2, y2, z2, clipflags);
			x1 = (int32_t)v[0].sx;
			y1 = (int32_t)v[0].sy;
			z1 = (int32_t)v[0].sz;
			x2 = (int32_t)v[1].sx;
			y2 = (int32_t)v[1].sy;
			z2 = (int32_t)v[1].sz;

			if (ClipLine(x1, y1, z1, x2, y2, z2, phd_winxmin, phd_winymin, phd_winxmax, phd_winymax)) {
				perspz = f_mpersp / Z[0] * f_moneopersp;

				v[0].sx = (float)x1;
				v[0].sy = (float)y1;
				v[0].sz = f_a - perspz * f_boo;
				v[0].rhw = perspz;
				v[0].color = c;
				v[0].specular = 0xFF000000;

				v[1].sx = (float)x2;
				v[1].sy = (float)y2;
				v[1].sz = f_a - perspz * f_boo;
				v[1].rhw = perspz;
				v[1].color = c;
				v[1].specular = 0xFF000000;

				AddLineSorted(&v[0], &v[1], 6);

				if (Z[0] > 0x4000)
					xsize = 1;
				else
					xsize = ((0x4000 - Z[0]) * pL->Size) >> 16;

				if (xsize < 4)
					xsize = 4;

				if (pL->Life < 16) {
					r = (pL->Life * pL->r) >> 4;
					g = (pL->Life * pL->g) >> 4;
					b = (pL->Life * pL->b) >> 4;
				} else {
					r = pL->r;
					g = pL->g;
					b = pL->b;
				}

				if (Z[0] > 0x3000) {
					r = (r * (0x5000 - Z[0])) >> 13;
					g = (g * (0x5000 - Z[0])) >> 13;
					b = (b * (0x5000 - Z[0])) >> 13;
				}

				x1 = XY[0];
				y1 = XY[1];
				z1 = Z[0];
				x2 = XY[2];
				y2 = XY[3];
				z2 = Z[1];
				setXYZ4(v, x1, y1, z1, x2, y2, z2, x1, y1, z1, x2, y2, z2, clipflags);
				x1 = (int32_t)v[0].sx;
				y1 = (int32_t)v[0].sy;
				z1 = (int32_t)v[0].sz;
				x2 = (int32_t)v[1].sx;
				y2 = (int32_t)v[1].sy;
				z2 = (int32_t)v[1].sz;

				vec[0].x = (x1 - x2) << 8;
				vec[0].y = (y1 - y2) << 8;
				vec[0].z = 0;
				Normalise(vec);
				vec[0].z = vec[0].x;
				vec[0].x = -vec[0].y;
				vec[0].y = vec[0].z;

				ysize = (vec[0].y * xsize) >> 12;
				xsize = (vec[0].x * xsize) >> 12;
				z = (z1 + z2) >> 1;

				if (z > 64) {
					setXY4(v, x1 + xsize, y1 + ysize, x2 + xsize, y2 + ysize, x1 - xsize, y1 - ysize, x2 - xsize, y2 - ysize, z, clipflags);

					c = RGBA(b, g, r, 0xFF);

					v[0].color = c;
					v[1].color = c;
					v[2].color = c;
					v[3].color = c;
					v[0].specular = 0xFF000000;
					v[1].specular = 0xFF000000;
					v[2].specular = 0xFF000000;
					v[3].specular = 0xFF000000;
					tex.drawtype = 2;
					tex.flag = 0;
					tex.tpage = sprite->tpage;
					tex.u1 = sprite->x1;
					tex.v1 = sprite->y2;
					tex.u2 = sprite->x2;
					tex.v2 = sprite->y2;
					tex.u3 = sprite->x2;
					tex.v3 = sprite->y1;
					tex.u4 = sprite->x1;
					tex.v4 = sprite->y1;
					AddQuadClippedSorted(v, 0, 1, 3, 2, &tex, 0);
				}
			}

			XY += 2;
			Z++;
		}
	}

	phd_PopMatrix();
}
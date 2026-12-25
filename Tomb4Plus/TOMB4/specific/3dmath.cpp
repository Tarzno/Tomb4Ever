#include "../tomb4/pch.h"
#include "3dmath.h"
#include "d3dmatrix.h"
#include "../game/spotcam.h"
#include "../game/control.h"
#include "function_stubs.h"
#include "../game/lara.h"
#include "../game/trng/trng_flep_patches.h"
#include "../game/trng/trng_automaticfov.h"

float one = 33554432.0F;
float mone = 2048.0F;
float LevelFogStart = float(BLOCK_SIZE * 12);
float LevelFogEnd = float(BLOCK_SIZE * 20);
float ClipRange = float(BLOCK_SIZE * 20);

float* mMXPtr;
float mW2V[indices_count];
float mMXStack[20 * indices_count];
float fcossin_tbl[65536];

int32_t* phd_mxptr;
int32_t w2v_matrix[indices_count];
int32_t matrix_stack[20 * indices_count];

float f_centerx;
float f_centery;
float f_top;
float f_left;
float f_bottom;
float f_right;
float f_znear;
float f_zfar;
float f_mznear;
float f_mzfar;
float f_persp;
float f_mpersp;
float f_oneopersp;
float f_moneopersp;
float f_perspoznear;
float f_mperspoznear;
float f_moneoznear;
float f_a;
float f_b;
float f_boo;

int32_t phd_winheight;
int32_t phd_winwidth;
int32_t phd_centerx;
int32_t phd_centery;
int32_t phd_top;
int32_t phd_left;
int32_t phd_bottom;
int32_t phd_right;
int32_t phd_znear;
int32_t phd_zfar;
int32_t phd_persp;
int16_t phd_winxmax;
int16_t phd_winxmin;
int16_t phd_winymax;
int16_t phd_winymin;

static GFXMATRIX D3DMW2VMatrix;
static float LfAspectCorrection;

static void mInit() {
	float* ptr;
	float ang;

	for (int32_t i = 0; i < 65536; i++) {
		ptr = &fcossin_tbl[i];
		ang = i * float(M_PI * 2.0F / 65536.0F);
		*ptr = sin(ang);
	}

	mMXPtr = mMXStack;
}

static void mPushMatrix() {
	mMXPtr[indices_count + M00] = mMXPtr[M00];
	mMXPtr[indices_count + M01] = mMXPtr[M01];
	mMXPtr[indices_count + M02] = mMXPtr[M02];
	mMXPtr[indices_count + M03] = mMXPtr[M03];
	mMXPtr[indices_count + M10] = mMXPtr[M10];
	mMXPtr[indices_count + M11] = mMXPtr[M11];
	mMXPtr[indices_count + M12] = mMXPtr[M12];
	mMXPtr[indices_count + M13] = mMXPtr[M13];
	mMXPtr[indices_count + M20] = mMXPtr[M20];
	mMXPtr[indices_count + M21] = mMXPtr[M21];
	mMXPtr[indices_count + M22] = mMXPtr[M22];
	mMXPtr[indices_count + M23] = mMXPtr[M23];
	mMXPtr += indices_count;
}

static void mPushUnitMatrix() {
	mMXPtr += indices_count;
	mMXPtr[M00] = 1;
	mMXPtr[M01] = 0;
	mMXPtr[M02] = 0;
	mMXPtr[M03] = 0;
	mMXPtr[M10] = 0;
	mMXPtr[M11] = 1;
	mMXPtr[M12] = 0;
	mMXPtr[M13] = 0;
	mMXPtr[M20] = 0;
	mMXPtr[M21] = 0;
	mMXPtr[M22] = 1;
	mMXPtr[M23] = 0;
}

static void mSetTrans(int32_t x, int32_t y, int32_t z) {
	mMXPtr[M03] = (float)x;
	mMXPtr[M13] = (float)y;
	mMXPtr[M23] = (float)z;
}

static void mTranslateRel(int32_t x, int32_t y, int32_t z) {
	mMXPtr[M03] += x * mMXPtr[M00] + y * mMXPtr[M01] + z * mMXPtr[M02];
	mMXPtr[M13] += x * mMXPtr[M10] + y * mMXPtr[M11] + z * mMXPtr[M12];
	mMXPtr[M23] += x * mMXPtr[M20] + y * mMXPtr[M21] + z * mMXPtr[M22];
}

static void mRotX(int16_t angle) {
	float sin, cos, mx1, mx2;

	if (angle) {
		sin = fSin(angle);
		cos = fCos(angle);

		mx1 = cos * mMXPtr[M01] + sin * mMXPtr[M02];
		mx2 = cos * mMXPtr[M02] - sin * mMXPtr[M01];
		mMXPtr[M01] = mx1;
		mMXPtr[M02] = mx2;

		mx1 = cos * mMXPtr[M11] + sin * mMXPtr[M12];
		mx2 = cos * mMXPtr[M12] - sin * mMXPtr[M11];
		mMXPtr[M11] = mx1;
		mMXPtr[M12] = mx2;

		mx1 = cos * mMXPtr[M21] + sin * mMXPtr[M22];
		mx2 = cos * mMXPtr[M22] - sin * mMXPtr[M21];
		mMXPtr[M21] = mx1;
		mMXPtr[M22] = mx2;
	}
}

static void mRotY(int16_t angle) {
	float sin, cos, mx1, mx2;

	if (angle) {
		sin = fSin(angle);
		cos = fCos(angle);

		mx1 = cos * mMXPtr[M00] - sin * mMXPtr[M02];
		mx2 = cos * mMXPtr[M02] + sin * mMXPtr[M00];
		mMXPtr[M00] = mx1;
		mMXPtr[M02] = mx2;

		mx1 = cos * mMXPtr[M10] - sin * mMXPtr[M12];
		mx2 = cos * mMXPtr[M12] + sin * mMXPtr[M10];
		mMXPtr[M10] = mx1;
		mMXPtr[M12] = mx2;

		mx1 = cos * mMXPtr[M20] - sin * mMXPtr[M22];
		mx2 = cos * mMXPtr[M22] + sin * mMXPtr[M20];
		mMXPtr[M20] = mx1;
		mMXPtr[M22] = mx2;
	}
}

static void mRotZ(int16_t angle) {
	float sin, cos, mx1, mx2;

	if (angle) {
		sin = fSin(angle);
		cos = fCos(angle);

		mx1 = cos * mMXPtr[M00] + sin * mMXPtr[M01];
		mx2 = cos * mMXPtr[M01] - sin * mMXPtr[M00];
		mMXPtr[M00] = mx1;
		mMXPtr[M01] = mx2;

		mx1 = cos * mMXPtr[M10] + sin * mMXPtr[M11];
		mx2 = cos * mMXPtr[M11] - sin * mMXPtr[M10];
		mMXPtr[M10] = mx1;
		mMXPtr[M11] = mx2;

		mx1 = cos * mMXPtr[M20] + sin * mMXPtr[M21];
		mx2 = cos * mMXPtr[M21] - sin * mMXPtr[M20];;
		mMXPtr[M20] = mx1;
		mMXPtr[M21] = mx2;
	}
}

static void mRotYXZpack(int32_t angles) {
	int16_t angle;

	angle = (angles >> 10) & 0x3FF;
	angle <<= 6;

	if (angle) {
		mRotY(angle);
	}

	angle = (angles >> 20) & 0x3FF;
	angle <<= 6;

	if (angle) {
		mRotX(angle);
	}

	angle = angles & 0x3FF;
	angle <<= 6;

	if (angle) {
		mRotZ(angle);
	}
}

static void mRotYXZ(int16_t y, int16_t x, int16_t z) {
	if (y) {
		mRotY(y);
	}

	if (x) {
		mRotX(x);
	}

	if (z) {
		mRotZ(z);
	}
}

static void mTranslateAbs(int32_t x, int32_t y, int32_t z) {
	float fx, fy, fz;

	fx = x - mW2V[M03];
	fy = y - mW2V[M13];
	fz = z - mW2V[M23];
	mMXPtr[M03] = fx * mMXPtr[M00] + fy * mMXPtr[M01] + fz * mMXPtr[M02];
	mMXPtr[M13] = fx * mMXPtr[M10] + fy * mMXPtr[M11] + fz * mMXPtr[M12];
	mMXPtr[M23] = fx * mMXPtr[M20] + fy * mMXPtr[M21] + fz * mMXPtr[M22];
}

static void mScaleCurrentMatrix(PHD_VECTOR* vec);

static void mGenerateW2V(PHD_3DPOS* viewPos) {
	PHD_VECTOR scalar;
	float sx, cx, sy, cy, sz, cz;

	sx = fSin(viewPos->x_rot);
	cx = fCos(viewPos->x_rot);
	sy = fSin(viewPos->y_rot);
	cy = fCos(viewPos->y_rot);
	sz = fSin(viewPos->z_rot);
	cz = fCos(viewPos->z_rot);
	mMXPtr = mMXStack;

	mW2V[M00] = FTRIGMULT3(sx, sy, sz) + FTRIGMULT2(cy, cz);
	mW2V[M01] = FTRIGMULT2(cx, sz);
	mW2V[M02] = FTRIGMULT3(sx, cy, sz) - FTRIGMULT2(sy, cz);
	mMXPtr[M00] = mW2V[M00];
	mMXPtr[M01] = mW2V[M01];
	mMXPtr[M02] = mW2V[M02];

	mW2V[M10] = FTRIGMULT3(sx, sy, cz) - FTRIGMULT2(cy, sz);
	mW2V[M11] = FTRIGMULT2(cx, cz);
	mW2V[M12] = FTRIGMULT3(sx, cy, cz) + FTRIGMULT2(sy, sz);
	mMXPtr[M10] = mW2V[M10];
	mMXPtr[M11] = mW2V[M11];
	mMXPtr[M12] = mW2V[M12];

	mW2V[M20] = FTRIGMULT2(cx, sy);
	mW2V[M21] = -sx;
	mW2V[M22] = FTRIGMULT2(cx, cy);
	mMXPtr[M20] = mW2V[M20];
	mMXPtr[M21] = mW2V[M21];
	mMXPtr[M22] = mW2V[M22];

	// Lara's poison is stepped towards its target ONCE a frame, in phd_GenerateW2V
	// below, which builds this float matrix after its own step - as the exe's
	// 0x48DA40 does (the one access, 0x48DBC1..0x48DBEC; its float routine
	// never reads the poison). This routine stepped it a second time, so every
	// poison built up and died down twice as fast (log 882, fixed in 906).
	// T4P_DEBUG_POISON_DOUBLE_STEP=1 brings the second step back for an A/B.
	if (T4P_GETENV("T4P_DEBUG_POISON_DOUBLE_STEP")) {
		if (lara.dpoisoned != lara.poisoned) {
			lara.poisoned += (lara.dpoisoned - lara.poisoned) >> 4;

			if (abs(lara.dpoisoned - lara.poisoned) < 16) {
				lara.poisoned = lara.dpoisoned;
			}
		}
	}

	if (lara.poisoned >= 256) {
		scalar.x = (lara.poisoned - 256) * ((phd_sin(XSoff1) + phd_sin(XSoff2)) >> 2);
		scalar.y = (lara.poisoned - 256) * ((phd_sin(YSoff1) + phd_sin(YSoff2)) >> 2);
		scalar.z = (lara.poisoned - 256) * ((phd_sin(ZSoff1) + phd_sin(ZSoff2)) >> 2);

		if (scalar.x || scalar.y || scalar.z) {
			scalar.x = (scalar.x >> 12) + 0x4000;
			scalar.y = (scalar.y >> 12) + 0x4000;
			scalar.z = (scalar.z >> 12) + 0x4000;
			// The FLOAT matrix only: phd_GenerateW2V, which calls this, has already scaled
			// the integer stack once, as the exe's 0x48DA40 does (0x48DCE7, its one call).
			// ScaleCurrentMatrix here scaled it a second time, so the rope's points
			// (ProjectRopePoints) and the particle plugin's depth test, which read the
			// integer camera, wobbled with the square of the poison's scale (log 1085).
			if (!NGFlepExePatches()->no_poison_wobble)   // FLEP "Remove poison screen effect" (log 742)
				mScaleCurrentMatrix(&scalar);
		}
	}

	mW2V[M03] = (float)viewPos->x_pos;
	mW2V[M13] = (float)viewPos->y_pos;
	mW2V[M23] = (float)viewPos->z_pos;
	mMXPtr[M03] = mW2V[M03];
	mMXPtr[M13] = mW2V[M13];
	mMXPtr[M23] = mW2V[M23];

	mW2V[M10] = LfAspectCorrection * mMXPtr[M10];
	mW2V[M11] = LfAspectCorrection * mMXPtr[M11];
	mW2V[M12] = LfAspectCorrection * mMXPtr[M12];
	mMXPtr[M10] = mW2V[M10];
	mMXPtr[M11] = mW2V[M11];
	mMXPtr[M12] = mW2V[M12];

	SetD3DMatrix(&D3DMW2VMatrix, mW2V);
	D3DInvCameraMatrix._11 = D3DMW2VMatrix._11;
	D3DInvCameraMatrix._12 = D3DMW2VMatrix._21;
	D3DInvCameraMatrix._13 = D3DMW2VMatrix._31;
	D3DInvCameraMatrix._14 = D3DMW2VMatrix._41;
	D3DInvCameraMatrix._21 = D3DMW2VMatrix._12;
	D3DInvCameraMatrix._22 = D3DMW2VMatrix._22;
	D3DInvCameraMatrix._23 = D3DMW2VMatrix._32;
	D3DInvCameraMatrix._24 = D3DMW2VMatrix._42;
	D3DInvCameraMatrix._31 = D3DMW2VMatrix._13;
	D3DInvCameraMatrix._32 = D3DMW2VMatrix._23;
	D3DInvCameraMatrix._33 = D3DMW2VMatrix._33;
	D3DInvCameraMatrix._34 = D3DMW2VMatrix._43;
	D3DInvCameraMatrix._41 = D3DMW2VMatrix._14;
	D3DInvCameraMatrix._42 = D3DMW2VMatrix._24;
	D3DInvCameraMatrix._43 = D3DMW2VMatrix._34;
	D3DInvCameraMatrix._44 = D3DMW2VMatrix._44;

	// The meshes are built on the stack's first matrix, mMXPtr here - with Lara's poison
	// a scaled one (all three rows), where mW2V and so D3DInvCameraMatrix keep rows 0
	// and 2 unscaled (as the exe's w2v_matrix, 0x753C30, which its lights are placed
	// with). Its inverse carries a mesh's place in camera space back into the level
	// (ResetLighting, log 1084); a transpose would not.
	const float* w = mMXPtr;
	const float c00 = w[M11] * w[M22] - w[M12] * w[M21], c01 = w[M12] * w[M20] - w[M10] * w[M22], c02 = w[M10] * w[M21] - w[M11] * w[M20];
	const float det = w[M00] * c00 + w[M01] * c01 + w[M02] * c02;

	if (fabsf(det) > 1e-12F) {
		const float d = 1.0F / det;

		mW2VStackInverse[0][0] = c00 * d;
		mW2VStackInverse[0][1] = (w[M02] * w[M21] - w[M01] * w[M22]) * d;
		mW2VStackInverse[0][2] = (w[M01] * w[M12] - w[M02] * w[M11]) * d;
		mW2VStackInverse[1][0] = c01 * d;
		mW2VStackInverse[1][1] = (w[M00] * w[M22] - w[M02] * w[M20]) * d;
		mW2VStackInverse[1][2] = (w[M02] * w[M10] - w[M00] * w[M12]) * d;
		mW2VStackInverse[2][0] = c02 * d;
		mW2VStackInverse[2][1] = (w[M01] * w[M20] - w[M00] * w[M21]) * d;
		mW2VStackInverse[2][2] = (w[M00] * w[M11] - w[M01] * w[M10]) * d;
	} else {
		for (int32_t i = 0; i < 3; i++)
			for (int32_t j = 0; j < 3; j++)
				mW2VStackInverse[i][j] = w[4 * j + i];   // (the transpose: no camera is singular)
	}

	// (log 1088) The same 3 x 3 forward, and mW2V's: a light is placed for a mesh's lighting with them (ResetLighting).
	for (int32_t i = 0; i < 3; i++) {
		for (int32_t j = 0; j < 3; j++) {
			mW2VStack[i][j] = w[4 * i + j];
			mW2VRot[i][j] = mW2V[4 * i + j];
		}
	}
}

static void mScaleCurrentMatrix(PHD_VECTOR* vec) {
	float x, y, z;

	x = vec->x * (1.0F / float(1 << W2V_SHIFT));
	y = vec->y * (1.0F / float(1 << W2V_SHIFT));
	z = vec->z * (1.0F / float(1 << W2V_SHIFT));

	mMXPtr[M00] = mMXPtr[M00] * x;
	mMXPtr[M10] = mMXPtr[M10] * x;
	mMXPtr[M20] = mMXPtr[M20] * x;

	mMXPtr[M01] = mMXPtr[M01] * y;
	mMXPtr[M11] = mMXPtr[M11] * y;
	mMXPtr[M21] = mMXPtr[M21] * y;

	mMXPtr[M02] = mMXPtr[M02] * z;
	mMXPtr[M12] = mMXPtr[M12] * z;
	mMXPtr[M22] = mMXPtr[M22] * z;
}

void phd_PushMatrix() {
	phd_mxptr[indices_count + M00] = phd_mxptr[M00];
	phd_mxptr[indices_count + M01] = phd_mxptr[M01];
	phd_mxptr[indices_count + M02] = phd_mxptr[M02];
	phd_mxptr[indices_count + M03] = phd_mxptr[M03];
	phd_mxptr[indices_count + M10] = phd_mxptr[M10];
	phd_mxptr[indices_count + M11] = phd_mxptr[M11];
	phd_mxptr[indices_count + M12] = phd_mxptr[M12];
	phd_mxptr[indices_count + M13] = phd_mxptr[M13];
	phd_mxptr[indices_count + M20] = phd_mxptr[M20];
	phd_mxptr[indices_count + M21] = phd_mxptr[M21];
	phd_mxptr[indices_count + M22] = phd_mxptr[M22];
	phd_mxptr[indices_count + M23] = phd_mxptr[M23];
	phd_mxptr += indices_count;

	mPushMatrix();
}

void phd_PushUnitMatrix() {
	phd_mxptr += indices_count;
	phd_mxptr[M00] = 1 << W2V_SHIFT;
	phd_mxptr[M01] = 0;
	phd_mxptr[M02] = 0;
	phd_mxptr[M03] = 0;
	phd_mxptr[M10] = 0;
	phd_mxptr[M11] = 1 << W2V_SHIFT;
	phd_mxptr[M12] = 0;
	phd_mxptr[M13] = 0;
	phd_mxptr[M20] = 0;
	phd_mxptr[M21] = 0;
	phd_mxptr[M22] = 1 << W2V_SHIFT;
	phd_mxptr[M23] = 0;

	mPushUnitMatrix();
}

void phd_SetTrans(int32_t x, int32_t y, int32_t z) {
	phd_mxptr[M03] = x << W2V_SHIFT;
	phd_mxptr[M13] = y << W2V_SHIFT;
	phd_mxptr[M23] = z << W2V_SHIFT;
	mSetTrans(x, y, z);
}

int32_t phd_TranslateRel(int32_t x, int32_t y, int32_t z) {
	phd_mxptr[M03] += x * phd_mxptr[M00] + y * phd_mxptr[M01] + z * phd_mxptr[M02];
	phd_mxptr[M13] += x * phd_mxptr[M10] + y * phd_mxptr[M11] + z * phd_mxptr[M12];
	phd_mxptr[M23] += x * phd_mxptr[M20] + y * phd_mxptr[M21] + z * phd_mxptr[M22];

	mTranslateRel(x, y, z);
	return 1;
}

void phd_RotX(int16_t angle) {
	int32_t sin, cos, mx1, mx2;

	if (angle) {
		sin = phd_sin(angle);
		cos = phd_cos(angle);

		mx1 = cos * phd_mxptr[M01] + sin * phd_mxptr[M02];
		mx2 = cos * phd_mxptr[M02] - sin * phd_mxptr[M01];
		phd_mxptr[M01] = mx1 >> W2V_SHIFT;
		phd_mxptr[M02] = mx2 >> W2V_SHIFT;

		mx1 = cos * phd_mxptr[M11] + sin * phd_mxptr[M12];
		mx2 = cos * phd_mxptr[M12] - sin * phd_mxptr[M11];
		phd_mxptr[M11] = mx1 >> W2V_SHIFT;
		phd_mxptr[M12] = mx2 >> W2V_SHIFT;

		mx1 = cos * phd_mxptr[M21] + sin * phd_mxptr[M22];
		mx2 = cos * phd_mxptr[M22] - sin * phd_mxptr[M21];
		phd_mxptr[M21] = mx1 >> W2V_SHIFT;
		phd_mxptr[M22] = mx2 >> W2V_SHIFT;
	}

	mRotX(angle);
}

void phd_RotY(int16_t angle) {
	int32_t sin, cos, mx1, mx2;

	if (angle) {
		sin = phd_sin(angle);
		cos = phd_cos(angle);

		mx1 = cos * phd_mxptr[M00] - sin * phd_mxptr[M02];
		mx2 = cos * phd_mxptr[M02] + sin * phd_mxptr[M00];
		phd_mxptr[M00] = mx1 >> W2V_SHIFT;
		phd_mxptr[M02] = mx2 >> W2V_SHIFT;

		mx1 = cos * phd_mxptr[M10] - sin * phd_mxptr[M12];
		mx2 = cos * phd_mxptr[M12] + sin * phd_mxptr[M10];
		phd_mxptr[M10] = mx1 >> W2V_SHIFT;
		phd_mxptr[M12] = mx2 >> W2V_SHIFT;

		mx1 = cos * phd_mxptr[M20] - sin * phd_mxptr[M22];
		mx2 = cos * phd_mxptr[M22] + sin * phd_mxptr[M20];
		phd_mxptr[M20] = mx1 >> W2V_SHIFT;
		phd_mxptr[M22] = mx2 >> W2V_SHIFT;
	}

	mRotY(angle);
}

void phd_RotZ(int16_t angle) {
	int32_t sin, cos, mx1, mx2;

	if (angle) {
		sin = phd_sin(angle);
		cos = phd_cos(angle);

		mx1 = cos * phd_mxptr[M00] + sin * phd_mxptr[M01];
		mx2 = cos * phd_mxptr[M01] - sin * phd_mxptr[M00];
		phd_mxptr[M00] = mx1 >> W2V_SHIFT;
		phd_mxptr[M01] = mx2 >> W2V_SHIFT;

		mx1 = cos * phd_mxptr[M10] + sin * phd_mxptr[M11];
		mx2 = cos * phd_mxptr[M11] - sin * phd_mxptr[M10];
		phd_mxptr[M10] = mx1 >> W2V_SHIFT;
		phd_mxptr[M11] = mx2 >> W2V_SHIFT;

		mx1 = cos * phd_mxptr[M20] + sin * phd_mxptr[M21];
		mx2 = cos * phd_mxptr[M21] - sin * phd_mxptr[M20];
		phd_mxptr[M20] = mx1 >> W2V_SHIFT;
		phd_mxptr[M21] = mx2 >> W2V_SHIFT;
	}

	mRotZ(angle);
}

void phd_RotYXZpack(int32_t angles) {
	int32_t sin, cos, mx1, mx2;
	int16_t angle;

	angle = (angles >> 10) & 0x3FF;
	angle <<= 6;

	if (angle) {
		sin = phd_sin(angle);
		cos = phd_cos(angle);

		mx1 = cos * phd_mxptr[M00] - sin * phd_mxptr[M02];
		mx2 = cos * phd_mxptr[M02] + sin * phd_mxptr[M00];
		phd_mxptr[M00] = mx1 >> W2V_SHIFT;
		phd_mxptr[M02] = mx2 >> W2V_SHIFT;

		mx1 = cos * phd_mxptr[M10] - sin * phd_mxptr[M12];
		mx2 = cos * phd_mxptr[M12] + sin * phd_mxptr[M10];
		phd_mxptr[M10] = mx1 >> W2V_SHIFT;
		phd_mxptr[M12] = mx2 >> W2V_SHIFT;

		mx1 = cos * phd_mxptr[M20] - sin * phd_mxptr[M22];
		mx2 = cos * phd_mxptr[M22] + sin * phd_mxptr[M20];
		phd_mxptr[M20] = mx1 >> W2V_SHIFT;
		phd_mxptr[M22] = mx2 >> W2V_SHIFT;
	}

	angle = (angles >> 20) & 0x3FF;
	angle <<= 6;

	if (angle) {
		sin = phd_sin(angle);
		cos = phd_cos(angle);

		mx1 = cos * phd_mxptr[M01] + sin * phd_mxptr[M02];
		mx2 = cos * phd_mxptr[M02] - sin * phd_mxptr[M01];
		phd_mxptr[M01] = mx1 >> W2V_SHIFT;
		phd_mxptr[M02] = mx2 >> W2V_SHIFT;

		mx1 = cos * phd_mxptr[M11] + sin * phd_mxptr[M12];
		mx2 = cos * phd_mxptr[M12] - sin * phd_mxptr[M11];
		phd_mxptr[M11] = mx1 >> W2V_SHIFT;
		phd_mxptr[M12] = mx2 >> W2V_SHIFT;

		mx1 = cos * phd_mxptr[M21] + sin * phd_mxptr[M22];
		mx2 = cos * phd_mxptr[M22] - sin * phd_mxptr[M21];
		phd_mxptr[M21] = mx1 >> W2V_SHIFT;
		phd_mxptr[M22] = mx2 >> W2V_SHIFT;
	}

	angle = angles & 0x3FF;
	angle <<= 6;

	if (angle) {
		sin = phd_sin(angle);
		cos = phd_cos(angle);

		mx1 = cos * phd_mxptr[M00] + sin * phd_mxptr[M01];
		mx2 = cos * phd_mxptr[M01] - sin * phd_mxptr[M00];
		phd_mxptr[M00] = mx1 >> W2V_SHIFT;
		phd_mxptr[M01] = mx2 >> W2V_SHIFT;

		mx1 = cos * phd_mxptr[M10] + sin * phd_mxptr[M11];
		mx2 = cos * phd_mxptr[M11] - sin * phd_mxptr[M10];
		phd_mxptr[M10] = mx1 >> W2V_SHIFT;
		phd_mxptr[M11] = mx2 >> W2V_SHIFT;

		mx1 = cos * phd_mxptr[M20] + sin * phd_mxptr[M21];
		mx2 = cos * phd_mxptr[M21] - sin * phd_mxptr[M20];
		phd_mxptr[M20] = mx1 >> W2V_SHIFT;
		phd_mxptr[M21] = mx2 >> W2V_SHIFT;
	}

	mRotYXZpack(angles);
}

void phd_RotYXZ(int16_t y, int16_t x, int16_t z) {
	int32_t sin, cos, mx1, mx2;

	if (y) {
		sin = phd_sin(y);
		cos = phd_cos(y);

		mx1 = cos * phd_mxptr[M00] - sin * phd_mxptr[M02];
		mx2 = cos * phd_mxptr[M02] + sin * phd_mxptr[M00];
		phd_mxptr[M00] = mx1 >> W2V_SHIFT;
		phd_mxptr[M02] = mx2 >> W2V_SHIFT;

		mx1 = cos * phd_mxptr[M10] - sin * phd_mxptr[M12];
		mx2 = cos * phd_mxptr[M12] + sin * phd_mxptr[M10];
		phd_mxptr[M10] = mx1 >> W2V_SHIFT;
		phd_mxptr[M12] = mx2 >> W2V_SHIFT;

		mx1 = cos * phd_mxptr[M20] - sin * phd_mxptr[M22];
		mx2 = cos * phd_mxptr[M22] + sin * phd_mxptr[M20];
		phd_mxptr[M20] = mx1 >> W2V_SHIFT;
		phd_mxptr[M22] = mx2 >> W2V_SHIFT;
	}

	if (x) {
		sin = phd_sin(x);
		cos = phd_cos(x);

		mx1 = cos * phd_mxptr[M01] + sin * phd_mxptr[M02];
		mx2 = cos * phd_mxptr[M02] - sin * phd_mxptr[M01];
		phd_mxptr[M01] = mx1 >> W2V_SHIFT;
		phd_mxptr[M02] = mx2 >> W2V_SHIFT;

		mx1 = cos * phd_mxptr[M11] + sin * phd_mxptr[M12];
		mx2 = cos * phd_mxptr[M12] - sin * phd_mxptr[M11];
		phd_mxptr[M11] = mx1 >> W2V_SHIFT;
		phd_mxptr[M12] = mx2 >> W2V_SHIFT;

		mx1 = cos * phd_mxptr[M21] + sin * phd_mxptr[M22];
		mx2 = cos * phd_mxptr[M22] - sin * phd_mxptr[M21];
		phd_mxptr[M21] = mx1 >> W2V_SHIFT;
		phd_mxptr[M22] = mx2 >> W2V_SHIFT;
	}

	if (z) {
		sin = phd_sin(z);
		cos = phd_cos(z);

		mx1 = cos * phd_mxptr[M00] + sin * phd_mxptr[M01];
		mx2 = cos * phd_mxptr[M01] - sin * phd_mxptr[M00];
		phd_mxptr[M00] = mx1 >> W2V_SHIFT;
		phd_mxptr[M01] = mx2 >> W2V_SHIFT;

		mx1 = cos * phd_mxptr[M10] + sin * phd_mxptr[M11];
		mx2 = cos * phd_mxptr[M11] - sin * phd_mxptr[M10];
		phd_mxptr[M10] = mx1 >> W2V_SHIFT;
		phd_mxptr[M11] = mx2 >> W2V_SHIFT;

		mx1 = cos * phd_mxptr[M20] + sin * phd_mxptr[M21];
		mx2 = cos * phd_mxptr[M21] - sin * phd_mxptr[M20];
		phd_mxptr[M20] = mx1 >> W2V_SHIFT;
		phd_mxptr[M21] = mx2 >> W2V_SHIFT;
	}

	mRotYXZ(y, x, z);
}

void phd_TranslateAbs(int32_t x, int32_t y, int32_t z) {
	int32_t fx, fy, fz;

	fx = x - w2v_matrix[M03];
	fy = y - w2v_matrix[M13];
	fz = z - w2v_matrix[M23];
	phd_mxptr[M03] = fx * phd_mxptr[M00] + fy * phd_mxptr[M01] + fz * phd_mxptr[M02];
	phd_mxptr[M13] = fx * phd_mxptr[M10] + fy * phd_mxptr[M11] + fz * phd_mxptr[M12];
	phd_mxptr[M23] = fx * phd_mxptr[M20] + fy * phd_mxptr[M21] + fz * phd_mxptr[M22];

	mTranslateAbs(x, y, z);
}

void phd_GetVectorAngles(int32_t x, int32_t y, int32_t z, int16_t* angles) {
	int16_t atan;

	angles[0] = (int16_t)phd_atan(z, x);

	while ((int16_t)x != x || (int16_t)y != y || (int16_t)z != z) {
		x >>= 2;
		y >>= 2;
		z >>= 2;
	}

	atan = (int16_t)phd_atan(phd_sqrt(SQUARE(z) + SQUARE(x)), y);

	if ((y > 0 && atan > 0) || (y < 0 && atan < 0))
		atan = -atan;

	angles[1] = atan;
}

uint32_t mGetAngle(int32_t x, int32_t z, int32_t x1, int32_t z1) {
	int32_t dx, dz, octant, swap, angle;

	dx = x1 - x;
	dz = z1 - z;

	if (!dx && !dz) {
		return 0;
	}

	octant = 0;

	if (dx < 0) {
		octant = 4;
		dx = -dx;
	}

	if (dz < 0) {
		octant += 2;
		dz = -dz;
	}

	if (dz > dx) {
		octant++;
		swap = dx;
		dx = dz;
		dz = swap;
	}

	while (int16_t(dz) != dz) {
		dx >>= 1;
		dz >>= 1;
	}

	angle = phdtan2[octant] + phdtantab[(dz << 11) / dx];

	if (angle < 0) {
		angle = -angle;
	}

	return -angle & 0xFFFF;
}

// The fov_width AlterFOV divides by - the width of the window the FOV angle is
// measured across.
//
// Tomb4Plus deviation from the shipped tomb4.exe, kept because it is what makes
// widescreen "hor+" instead of cropping the vertical view: the real AlterFOV
// (0x48D660) divides by the global at 0x753C60, and the only writer of that
// global (0x48D8A0, the window setup) stores the WINDOW WIDTH - so the original
// treats its FOV as the horizontal angle across the ACTUAL window, and at 16:9
// renders 4/3 more zoomed-in than we do. T4P_DEBUG_VANILLA_FOV_WIDTH=1 restores
// the shipped behaviour for A/B.
//
// A level can ask for the width-based rule itself: Plugin_AutomaticFov's flipeffect 4, in a game whose exe has FLEP's
// "TR2Main widescreen" (NGAutomaticFovAlterByWidth, log 1264).
static bool AlterFOVVanillaWidth(void) {
	static const int32_t vanilla = T4P_GETENV("T4P_DEBUG_VANILLA_FOV_WIDTH") ? 1 : 0;
	return vanilla != 0;
}

static int32_t AlterFOVWidth(void) {
	if (AlterFOVVanillaWidth() || NGAutomaticFovAlterByWidth()) {
		return phd_winwidth;
	}
	return phd_winheight * 320 / 240;
}

static void AlterFOVSetPerspective(int16_t half_fov, int32_t fov_width) {
	LfAspectCorrection = 1.0F; // must always be 1.0 for unstretched view
	phd_persp = (fov_width / 2) * phd_cos(half_fov) / phd_sin(half_fov);

	// "The camera looks closer than the reference" is a projection question,
	// and until 2026-08-30 nothing in the log answered it: the FOV convention
	// above is switchable at runtime, and a screenshot cannot tell you which
	// one produced it (the two differ by exactly 4/3 - the whole view scales,
	// and nothing else moves). Report the projection whenever it changes, and
	// say loudly when the non-default convention is in force.
	{
		static int32_t last_reported = -1;
		if (phd_persp != last_reported) {
			last_reported = phd_persp;
			const double deg = (half_fov * 2) * 360.0 / 65536.0;   // the angle actually applied, not CurrentFov (which AlterFOVVanillaHorizontal rewrites afterwards)
			const double hfov = 2.0 * atan((phd_winwidth / 2.0) / (double)phd_persp) * 180.0 / M_PI;
			const double vfov = 2.0 * atan((phd_winheight / 2.0) / (double)phd_persp) * 180.0 / M_PI;
			Log(2, "AlterFOV: %.1f deg, window %dx%d, fov_width %d (%s), persp %d -> %.1f x %.1f deg on screen",
			    deg, phd_winwidth, phd_winheight, fov_width,
			    (fov_width == phd_winwidth) ? "VANILLA width-based" : "height-based hor+ (default)",
			    phd_persp, hfov, vfov);
			if (AlterFOVVanillaWidth() && phd_winwidth * 240 != phd_winheight * 320) {
				Log(0, "AlterFOV: T4P_DEBUG_VANILLA_FOV_WIDTH is set - the view is %.2fx more zoomed than the default convention. This is a DIAGNOSTIC, not the shipped behaviour.",
				    (phd_winwidth * 240.0) / (phd_winheight * 320.0));
			}
		}
	}

	f_persp = (float)phd_persp;
	f_oneopersp = one / f_persp;
	f_perspoznear = f_persp / f_znear;
	f_mpersp = f_persp;
	f_moneopersp = mone / f_persp;
	f_mperspoznear = f_persp / f_mznear;
}

void AlterFOV(int16_t fov) {
	if (fov == 0) {
		return;
	}

	CurrentFov = fov;
	AlterFOVSetPerspective(int16_t(fov / 2), AlterFOVWidth());
}

// Set the projection from a FOV expressed the way the SHIPPED tomb4.exe reads
// it - the horizontal angle across the actual window - regardless of which
// convention AlterFOV is using. TRNG plugins that compute their own widescreen
// FOV (Plugin_AutomaticFov, Plugin_ClassicInventory) are written against the
// real exe's width-based AlterFOV, so their angle already contains the
// widescreen correction. Feeding it to our height-based AlterFOV would apply
// that correction twice: Plugin_AutomaticFov's 16:9 value renders 114 x 82
// degrees that way, against the 98 x 66 it produces in the original.
//
// CurrentFov is then stored as the equivalent angle IN THE ACTIVE CONVENTION,
// so the save/restore round trips that other code does through AlterFOV
// (the binoculars, Von Croy's scripted FOV, the inventory ring) reproduce this
// same projection rather than a re-corrected one.
void AlterFOVVanillaHorizontal(int16_t fov) {
	if (fov == 0 || phd_winwidth <= 0 || phd_winheight <= 0) {
		return;
	}

	AlterFOVSetPerspective(int16_t(fov / 2), phd_winwidth);
	CurrentFov = (int16_t)(2 * phd_atan(phd_persp, AlterFOVWidth() / 2));
}

int32_t phd_atan(int32_t x, int32_t y) {
	int32_t octant, n, result;

	result = 0;
	octant = 0;

	if (x || y) {
		if (x < 0) {
			octant += 4;
			x = -x;
		}

		if (y < 0) {
			octant += 2;
			y = -y;
		}

		if (y > x) {
			octant++;
			n = x;
			x = y;
			y = n;
		}

		while ((int16_t)y != y) {
			x >>= 1;
			y >>= 1;
		}

		result = phdtan2[octant] + phdtantab[(y << 11) / x];

		if (result < 0) {
			result = -result;
		}
	}

	return result;
}

uint32_t phd_sqrt(uint32_t num) {
	uint32_t base, result, tmp;

	base = 0x40000000;
	result = 0;

	do {
		tmp = result;
		result += base;
		tmp >>= 1;

		if (result > num) {
			result = tmp;
		} else {
			num -= result;
			result = base | tmp;
		}

		base >>= 2;

	} while (base);

	return result;
}

void ScaleCurrentMatrix(PHD_VECTOR* vec) {
	phd_mxptr[M00] = (phd_mxptr[M00] * vec->x) >> W2V_SHIFT;
	phd_mxptr[M10] = (phd_mxptr[M10] * vec->x) >> W2V_SHIFT;
	phd_mxptr[M20] = (phd_mxptr[M20] * vec->x) >> W2V_SHIFT;

	phd_mxptr[M01] = (phd_mxptr[M01] * vec->y) >> W2V_SHIFT;
	phd_mxptr[M11] = (phd_mxptr[M11] * vec->y) >> W2V_SHIFT;
	phd_mxptr[M21] = (phd_mxptr[M21] * vec->y) >> W2V_SHIFT;

	phd_mxptr[M02] = (phd_mxptr[M02] * vec->z) >> W2V_SHIFT;
	phd_mxptr[M12] = (phd_mxptr[M12] * vec->z) >> W2V_SHIFT;
	phd_mxptr[M22] = (phd_mxptr[M22] * vec->z) >> W2V_SHIFT;

	mScaleCurrentMatrix(vec);
}

void SetupZRange(int32_t znear, int32_t zfar) {
	phd_znear = znear;
	phd_zfar = zfar;
	f_zfar = (float)zfar;
	f_znear = (float)znear;
	f_perspoznear = f_persp / f_znear;
	f_mznear = float(znear >> W2V_SHIFT);
	f_mzfar = float(zfar >> W2V_SHIFT);
	f_mperspoznear = f_mpersp / f_mznear;
	f_moneoznear = mone / f_mznear;
	f_b = f_mzfar * f_mznear * 0.99F / (f_mznear - f_mzfar);
	f_a = 0.005F - f_b / f_mznear;
	f_b = -f_b;
	f_boo = f_b / mone;
}

void InitWindow(int32_t x, int32_t y, int32_t w, int32_t h, int32_t znear, int32_t zfar, int32_t fov, int32_t a, int32_t b) {
	phd_winwidth = w;
	phd_winxmax = int16_t(w - 1);
	phd_winxmin = (int16_t)x;
	phd_winheight = h;
	phd_winymax = int16_t(h - 1);
	phd_winymin = (int16_t)y;
	phd_centerx = w / 2;
	phd_centery = h / 2;
	phd_znear = znear << W2V_SHIFT;
	f_centerx = float(w / 2);
	phd_zfar = zfar << W2V_SHIFT;
	f_centery = float(h / 2);
	AlterFOV(int16_t(DEGREES_TO_ROTATION(fov)));
	SetupZRange(phd_znear, phd_zfar);
	phd_right = phd_winxmax;
	phd_bottom = phd_winymax;
	phd_left = x;
	phd_top = y;
	f_right = float(phd_winxmax + 1);
	f_bottom = float(phd_winymax + 1);
	f_top = (float)phd_winymin;
	f_left = (float)phd_winxmin;
	phd_mxptr = matrix_stack;
	mInit();
}

void phd_GenerateW2V(PHD_3DPOS* viewPos) {
	PHD_VECTOR scalar;
	int32_t sx, cx, sy, cy, sz, cz;

	sx = phd_sin(viewPos->x_rot);
	cx = phd_cos(viewPos->x_rot);
	sy = phd_sin(viewPos->y_rot);
	cy = phd_cos(viewPos->y_rot);
	sz = phd_sin(viewPos->z_rot);
	cz = phd_cos(viewPos->z_rot);
	phd_mxptr = matrix_stack;

	w2v_matrix[M00] = TRIGMULT3(sx, sy, sz) + TRIGMULT2(cy, cz);
	w2v_matrix[M01] = TRIGMULT2(cx, sz);
	w2v_matrix[M02] = TRIGMULT3(sx, cy, sz) - TRIGMULT2(sy, cz);
	phd_mxptr[M00] = w2v_matrix[M00];
	phd_mxptr[M01] = w2v_matrix[M01];
	phd_mxptr[M02] = w2v_matrix[M02];

	w2v_matrix[M10] = TRIGMULT3(sx, sy, cz) - TRIGMULT2(cy, sz);
	w2v_matrix[M11] = TRIGMULT2(cx, cz);
	w2v_matrix[M12] = TRIGMULT3(sx, cy, cz) + TRIGMULT2(sy, sz);
	phd_mxptr[M10] = w2v_matrix[M10];
	phd_mxptr[M11] = w2v_matrix[M11];
	phd_mxptr[M12] = w2v_matrix[M12];

	w2v_matrix[M20] = TRIGMULT2(cx, sy);
	w2v_matrix[M21] = -sx;
	w2v_matrix[M22] = TRIGMULT2(cx, cy);
	phd_mxptr[M20] = w2v_matrix[M20];
	phd_mxptr[M21] = w2v_matrix[M21];
	phd_mxptr[M22] = w2v_matrix[M22];

	if (lara.dpoisoned != lara.poisoned) {
		lara.poisoned += (lara.dpoisoned - lara.poisoned) >> 4;

		if (abs(lara.dpoisoned - lara.poisoned) < 16) {
			lara.poisoned = lara.dpoisoned;
		}
	}

	if (T4P_GETENV("T4P_DEBUG_POISON_TRACE") && (lara.poisoned || lara.dpoisoned))
		fprintf(stderr, "POISON: gc=%u poisoned=%d dpoisoned=%d\n", (uint32_t)GlobalCounter, lara.poisoned, lara.dpoisoned);

	if (lara.poisoned >= 256) {
		scalar.x = (lara.poisoned - 256) * ((phd_sin(XSoff1) + phd_sin(XSoff2)) >> 2);
		scalar.y = (lara.poisoned - 256) * ((phd_sin(YSoff1) + phd_sin(YSoff2)) >> 2);
		scalar.z = (lara.poisoned - 256) * ((phd_sin(ZSoff1) + phd_sin(ZSoff2)) >> 2);

		if (scalar.x || scalar.y || scalar.z) {
			scalar.x = (scalar.x >> 12) + 0x4000;
			scalar.y = (scalar.y >> 12) + 0x4000;
			scalar.z = (scalar.z >> 12) + 0x4000;
			if (!NGFlepExePatches()->no_poison_wobble)   // FLEP "Remove poison screen effect" (log 742)
				ScaleCurrentMatrix(&scalar);
		}
	}

	w2v_matrix[M03] = phd_mxptr[M03] = viewPos->x_pos;;
	w2v_matrix[M13] = phd_mxptr[M13] = viewPos->y_pos;
	w2v_matrix[M23] = phd_mxptr[M23] = viewPos->z_pos;
	phd_mxptr[M03] = w2v_matrix[M03];
	phd_mxptr[M13] = w2v_matrix[M13];
	phd_mxptr[M23] = w2v_matrix[M23];

	w2v_matrix[M10] = int32_t(LfAspectCorrection * float(phd_mxptr[M10]));
	w2v_matrix[M11] = int32_t(LfAspectCorrection * float(phd_mxptr[M11]));
	w2v_matrix[M12] = int32_t(LfAspectCorrection * float(phd_mxptr[M12]));
	phd_mxptr[M10] = w2v_matrix[M10];
	phd_mxptr[M11] = w2v_matrix[M11];
	phd_mxptr[M12] = w2v_matrix[M12];
	mGenerateW2V(viewPos);
}

void phd_LookAt(int32_t sx, int32_t sy, int32_t sz, int32_t tx, int32_t ty, int32_t tz, int16_t roll) {
	PHD_3DPOS viewPos;
	int32_t dx, dy, dz, val;
	int16_t angles[2];

	phd_GetVectorAngles(tx - sx, ty - sy, tz - sz, angles);
	viewPos.x_pos = sx;
	viewPos.y_pos = sy;
	viewPos.z_pos = sz;
	viewPos.x_rot = angles[1];
	viewPos.y_rot = angles[0];
	viewPos.z_rot = roll;
	dx = sx - tx;
	dy = sy - ty;
	dz = sz - tz;
	val = phd_sqrt(SQUARE(dx) + SQUARE(dz));
	CamRot.x = (mGetAngle(0, 0, val, dy) >> 4) & 0xFFF;
	CamRot.y = (mGetAngle(sz, sx, tz, tx) >> 4) & 0xFFF;
	CamRot.z = 0;
	CamPos.x = sx;
	CamPos.y = sy;
	CamPos.z = sz;
	phd_GenerateW2V(&viewPos);
}

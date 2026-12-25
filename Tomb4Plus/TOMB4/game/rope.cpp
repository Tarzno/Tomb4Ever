#include "../tomb4/pch.h"
#include "rope.h"
#include "../specific/specificfx.h"
#include "../specific/3dmath.h"
#include "draw.h"
#include "control.h"
#include "lara_states.h"
#include "lara.h"
#include "../specific/input.h"
#include "trng/trng.h"                  // NGStoreItemIndexUsedByLara (log 1206)
#include "trng/trng_script_parser.h"    // ng_script_is_trng

static PENDULUM NullPendulum = { {0, 0, 0}, {0, 0, 0}, 0, 0 };

ROPE_STRUCT RopeList[MAXIMUM_ROPES]; // TRLE: increased rope buffer
PENDULUM CurrentPendulum;
int32_t nRope = 0;

void DrawRopeList() {
	for (int32_t i = 0; i < nRope; i++) {
		if (RopeList[i].Active)
			DrawRope(&RopeList[i]);
	}
}

// The rope is projected through ours's FLOAT camera (mMXPtr), as everything it
// hangs from and Lara's hands on it are drawn - the port's ruling
// (log 1095; the float picture itself was ruled in log 1092). The exe projects
// it through its integer camera (phd_mxptr; exe 0x459370), which in ours put
// the rope up to 4.25 px (median 1.0, a window 1080 high) off the float picture;
// now up to 1.41 px (median 0.8) - the truncation to whole pixels, which the
// exe's rope has against its own picture too (tools/exe_twin/floatcam.py, 3).
// The rest is as before: the segments in whole units (>> 16), the screen point
// truncated to whole pixels, and the depth kept in the integer camera's 1/16384
// units, which DrawRope's width and near-plane tests read.
// T4P_DEBUG_ROPE_INTEGER_CAMERA=1 projects through the integer camera again;
// T4P_DEBUG_ROPE_CAMERA_CMP=1 projects through both and prints, once a second,
// how far apart the two put the rope: in view space (units, every point) and
// on screen (pixels, the points in front of the camera and inside the window).
static void RopeCameraCompare(ROPE_STRUCT* Rope) {
	float worst = 0.0F, worst_units = 0.0F, worst_ratio = 0.0F;
	int32_t n = 0;

	for (int32_t i = 0; i < MAX_ROPE_SEGMENTS; i++) {
		const float tx = float(Rope->MeshSegment[i].x >> (W2V_SHIFT + 2));
		const float ty = float(Rope->MeshSegment[i].y >> (W2V_SHIFT + 2));
		const float tz = float(Rope->MeshSegment[i].z >> (W2V_SHIFT + 2));
		const float iz = tx * phd_mxptr[M20] + ty * phd_mxptr[M21] + tz * phd_mxptr[M22] + phd_mxptr[M23];
		const float fz = mMXPtr[M20] * tx + mMXPtr[M21] * ty + mMXPtr[M22] * tz + mMXPtr[M23];
		const float one = 1.0F / (1 << W2V_SHIFT);
		const float vx = (tx * phd_mxptr[M00] + ty * phd_mxptr[M01] + tz * phd_mxptr[M02] + phd_mxptr[M03]) * one -
		                 (mMXPtr[M00] * tx + mMXPtr[M01] * ty + mMXPtr[M02] * tz + mMXPtr[M03]);
		const float vy = (tx * phd_mxptr[M10] + ty * phd_mxptr[M11] + tz * phd_mxptr[M12] + phd_mxptr[M13]) * one -
		                 (mMXPtr[M10] * tx + mMXPtr[M11] * ty + mMXPtr[M12] * tz + mMXPtr[M13]);
		const float apart = sqrtf(vx * vx + vy * vy + (iz * one - fz) * (iz * one - fz));
		const float fxv = mMXPtr[M00] * tx + mMXPtr[M01] * ty + mMXPtr[M02] * tz + mMXPtr[M03];
		const float fyv = mMXPtr[M10] * tx + mMXPtr[M11] * ty + mMXPtr[M12] * tz + mMXPtr[M13];
		worst_units = fmaxf(worst_units, apart);
		worst_ratio = fmaxf(worst_ratio, 1000.0F * apart / fmaxf(1.0F, sqrtf(fxv * fxv + fyv * fyv + fz * fz)));

		if (iz < 64.0F * (1 << W2V_SHIFT) || fz < 64.0F)
			continue;

		const float ix = (tx * phd_mxptr[M00] + ty * phd_mxptr[M01] + tz * phd_mxptr[M02] + phd_mxptr[M03]) * phd_persp / iz;
		const float iy = (tx * phd_mxptr[M10] + ty * phd_mxptr[M11] + tz * phd_mxptr[M12] + phd_mxptr[M13]) * phd_persp / iz;
		const float fx = (mMXPtr[M00] * tx + mMXPtr[M01] * ty + mMXPtr[M02] * tz + mMXPtr[M03]) * f_persp / fz;
		const float fy = (mMXPtr[M10] * tx + mMXPtr[M11] * ty + mMXPtr[M12] * tz + mMXPtr[M13]) * f_persp / fz;

		if (fabsf(fx) > f_centerx || fabsf(fy) > f_centery)
			continue;

		worst = fmaxf(worst, hypotf(fx - ix, fy - iy));
		n++;
	}

	if ((GlobalCounter % 30) == 0) {
		fprintf(stderr, "ROPE_CAMERA_CMP: gc=%u rope at (%d,%d,%d): float and integer camera up to %.2f units apart (%.2f per 1000 of distance); %d points on screen, up to %.2f px\n",
		        (uint32_t)GlobalCounter, Rope->Position.x, Rope->Position.y, Rope->Position.z, worst_units, worst_ratio, n, worst);
		fflush(stderr);
	}
}

void ProjectRopePoints(ROPE_STRUCT* Rope) {
	GFXVECTOR Output;
	PHD_VECTOR t;
	float zv;
	static const bool integer_camera = T4P_GETENV("T4P_DEBUG_ROPE_INTEGER_CAMERA") != NULL;

	static const bool camera_compare = T4P_GETENV("T4P_DEBUG_ROPE_CAMERA_CMP") != NULL;

	phd_PushMatrix();
	phd_TranslateAbs(Rope->Position.x, Rope->Position.y, Rope->Position.z);

	if (camera_compare)
		RopeCameraCompare(Rope);

	for (int32_t i = 0; i < MAX_ROPE_SEGMENTS; i++) {
		t.x = Rope->MeshSegment[i].x >> (W2V_SHIFT + 2);
		t.y = Rope->MeshSegment[i].y >> (W2V_SHIFT + 2);
		t.z = Rope->MeshSegment[i].z >> (W2V_SHIFT + 2);

		if (integer_camera) {
			Output.x = GFXVALUE(t.x * phd_mxptr[M00] + t.y * phd_mxptr[M01] + t.z * phd_mxptr[M02] + phd_mxptr[M03]);
			Output.y = GFXVALUE(t.x * phd_mxptr[M10] + t.y * phd_mxptr[M11] + t.z * phd_mxptr[M12] + phd_mxptr[M13]);
			Output.z = GFXVALUE(t.x * phd_mxptr[M20] + t.y * phd_mxptr[M21] + t.z * phd_mxptr[M22] + phd_mxptr[M23]);
			zv = phd_persp / Output.z;
			Rope->Coords[i][0] = int32_t(Output.x * zv + f_centerx);
			Rope->Coords[i][1] = int32_t(Output.y * zv + f_centery);
			Rope->Coords[i][2] = (int32_t)Output.z;
			continue;
		}

		Output.x = mMXPtr[M00] * t.x + mMXPtr[M01] * t.y + mMXPtr[M02] * t.z + mMXPtr[M03];
		Output.y = mMXPtr[M10] * t.x + mMXPtr[M11] * t.y + mMXPtr[M12] * t.z + mMXPtr[M13];
		Output.z = mMXPtr[M20] * t.x + mMXPtr[M21] * t.y + mMXPtr[M22] * t.z + mMXPtr[M23];
		zv = f_persp / Output.z;
		Rope->Coords[i][0] = int32_t(Output.x * zv + f_centerx);
		Rope->Coords[i][1] = int32_t(Output.y * zv + f_centery);
		Rope->Coords[i][2] = int32_t(Output.z * (float)(1 << W2V_SHIFT));
	}

	phd_PopMatrix();
}

PHD_VECTOR* Normalise(PHD_VECTOR* v) {
	int32_t mod, a, b, c, d, e;

	a = v->x >> 16;
	b = v->y >> 16;
	c = v->z >> 16;

	if (!a && !b && !c)
		return v;

	d = abs(SQUARE(a) + SQUARE(b) + SQUARE(c));
	e = phd_sqrt(d);
	mod = 65536 / e;
	v->x = (int64_t)mod * v->x >> 16;
	v->y = (int64_t)mod * v->y >> 16;
	v->z = (int64_t)mod * v->z >> 16;
	return v;
}

void vMul(PHD_VECTOR* v, int32_t scale, PHD_VECTOR* d) {
	d->x = scale * v->x >> W2V_SHIFT;
	d->y = scale * v->y >> W2V_SHIFT;
	d->z = scale * v->z >> W2V_SHIFT;
}

int32_t mDotProduct(PHD_VECTOR* a, PHD_VECTOR* b) {
	return (a->x * b->x + a->y * b->y + a->z * b->z) >> W2V_SHIFT;
}

void mCrossProduct(PHD_VECTOR* a, PHD_VECTOR* b, PHD_VECTOR* n) {
	PHD_VECTOR t;

	t.x = a->y * b->z - a->z * b->y;
	t.y = a->z * b->x - a->x * b->z;
	t.z = a->x * b->y - a->y * b->x;
	n->x = t.x >> W2V_SHIFT;
	n->y = t.y >> W2V_SHIFT;
	n->z = t.z >> W2V_SHIFT;
}

void phd_GetMatrixAngles(int32_t* m, int16_t* dest) {
	int32_t sy, cy;
	int16_t roll, pitch, yaw;

	pitch = (int16_t)phd_atan(phd_sqrt(SQUARE(m[M22]) + SQUARE(m[M02])), m[M12]);

	if (m[M12] >= 0 && pitch > 0 || m[M12] < 0 && pitch < 0)
		pitch = -pitch;

	yaw = (int16_t)phd_atan(m[M22], m[M02]);
	sy = phd_sin(yaw);
	cy = phd_cos(yaw);
	roll = (int16_t)phd_atan(m[M00] * cy - m[M20] * sy, m[M21] * sy - m[M01] * cy);
	dest[0] = pitch;
	dest[1] = yaw;
	dest[2] = roll;
}

void GetRopePos(ROPE_STRUCT* rope, int32_t pos, int32_t* x, int32_t* y, int32_t* z) {
	int32_t segment;

	segment = pos >> 7;
	pos &= 0x7F;
	*x = (rope->NormalisedSegment[segment].x * pos >> (W2V_SHIFT + 2)) + (rope->MeshSegment[segment].x >> (W2V_SHIFT + 2)) + rope->Position.x;
	*y = (rope->NormalisedSegment[segment].y * pos >> (W2V_SHIFT + 2)) + (rope->MeshSegment[segment].y >> (W2V_SHIFT + 2)) + rope->Position.y;
	*z = (rope->NormalisedSegment[segment].z * pos >> (W2V_SHIFT + 2)) + (rope->MeshSegment[segment].z >> (W2V_SHIFT + 2)) + rope->Position.z;
}

void AlignLaraToRope(ITEM_INFO* l) {
	ROPE_STRUCT* rope;
	PHD_VECTOR n, v, u, n2, up;
	PHD_VECTOR v1, v2;
	int16_t* frame;
	int32_t temp[indices_count];
	static int32_t ropematrix[indices_count];
	int32_t i, x, y, z, x1, y1, z1;
	int16_t xyz[3];
	static int16_t ropeangle;

	up.x = (BLOCK_SIZE * 4);
	up.y = 0;
	up.z = 0;
	frame = GetBestFrame(l);
	ropeangle = lara.RopeY - DEGREES_TO_ROTATION(90);
	rope = &RopeList[lara.RopePtr];
	i = lara.RopeSegment;
	GetRopePos(rope, (i - 1) * HALF_CLICK_SIZE + frame[7], &x, &y, &z);
	GetRopePos(rope, (i - 1) * HALF_CLICK_SIZE + frame[7] - (CLICK_SIZE - QUARTER_CLICK_SIZE), &x1, &y1, &z1);
	u.x = (x - x1) << (W2V_SHIFT + 2);
	u.y = (y - y1) << (W2V_SHIFT + 2);
	u.z = (z - z1) << (W2V_SHIFT + 2);
	Normalise(&u);
	u.x >>= 2;
	u.y >>= 2;
	u.z >>= 2;
	vMul(&u, mDotProduct(&up, &u), &v);
	v.x = up.x - v.x;
	v.y = up.y - v.y;
	v.z = up.z - v.z;
	v1 = v;
	v2 = v;
	n2 = u;
	vMul(&v1, phd_cos(ropeangle), &v1);
	vMul(&n2, mDotProduct(&n2, &v), &n2);
	vMul(&n2, 4096 - phd_cos(ropeangle), &n2);
	mCrossProduct(&u, &v, &v2);
	vMul(&v2, phd_sin(ropeangle), &v2);
	n2.x += v1.x;
	n2.y += v1.y;
	n2.z += v1.z;
	v.x = (n2.x + v2.x) << (W2V_SHIFT + 2);
	v.y = (n2.y + v2.y) << (W2V_SHIFT + 2);
	v.z = (n2.z + v2.z) << (W2V_SHIFT + 2);
	Normalise(&v);
	v.x >>= 2;
	v.y >>= 2;
	v.z >>= 2;
	mCrossProduct(&u, &v, &n);
	n.x <<= (W2V_SHIFT + 2);
	n.y <<= (W2V_SHIFT + 2);
	n.z <<= (W2V_SHIFT + 2);
	Normalise(&n);
	n.x >>= 2;
	n.y >>= 2;
	n.z >>= 2;
	temp[M00] = n.x;
	temp[M01] = u.x;
	temp[M02] = v.x;
	temp[M10] = n.y;
	temp[M11] = u.y;
	temp[M12] = v.y;
	temp[M20] = n.z;
	temp[M21] = u.z;
	temp[M22] = v.z;
	phd_GetMatrixAngles(temp, xyz);
	memcpy(ropematrix, temp, sizeof(ropematrix));
	l->pos.x_pos = rope->Position.x + (rope->MeshSegment[i].x >> (W2V_SHIFT + 2));
	l->pos.y_pos = rope->Position.y + (rope->MeshSegment[i].y >> (W2V_SHIFT + 2)) + lara.RopeOffset;
	l->pos.z_pos = rope->Position.z + (rope->MeshSegment[i].z >> (W2V_SHIFT + 2));
	phd_PushUnitMatrix();
	phd_RotYXZ(xyz[1], xyz[0], xyz[2]);
	l->pos.x_pos += int32_t(-112 * mMXPtr[M02]);
	l->pos.y_pos += int32_t(-112 * mMXPtr[M12]);
	l->pos.z_pos += int32_t(-112 * mMXPtr[M22]);
	phd_PopMatrix();
	l->pos.x_rot = xyz[0];
	l->pos.y_rot = xyz[1];
	l->pos.z_rot = xyz[2];
}

void ModelRigid(PHD_VECTOR* pa, PHD_VECTOR* pb, PHD_VECTOR* va, PHD_VECTOR* vb, int32_t rlength) {
	PHD_VECTOR delta, d, a, b;
	int32_t length, scale;

	a.x = pb->x - pa->x;
	a.y = pb->y - pa->y;
	a.z = pb->z - pa->z;
	b.x = vb->x - va->x;
	b.y = vb->y - va->y;
	b.z = vb->z - va->z;
	d.x = a.x + b.x;
	d.y = a.y + b.y;
	d.z = a.z + b.z;
	length = phd_sqrt(abs(SQUARE(d.x >> (W2V_SHIFT + 2)) + SQUARE(d.y >> 16) + SQUARE(d.z >> 16)));
	scale = ((length << (W2V_SHIFT + 2)) - rlength) >> 1;
	Normalise(&d);
	delta.x = (int64_t)scale * d.x >> (W2V_SHIFT + 2);
	delta.y = (int64_t)scale * d.y >> (W2V_SHIFT + 2);
	delta.z = (int64_t)scale * d.z >> (W2V_SHIFT + 2);
	va->x += delta.x;
	va->y += delta.y;
	va->z += delta.z;
	vb->x -= delta.x;
	vb->y -= delta.y;
	vb->z -= delta.z;
}

void ModelRigidRope(PHD_VECTOR* pa, PHD_VECTOR* pb, PHD_VECTOR* va, PHD_VECTOR* vb, int32_t rlength) {
	PHD_VECTOR delta, d, a, b;
	int32_t length, scale;

	a.x = pb->x - pa->x;
	a.y = pb->y - pa->y;
	a.z = pb->z - pa->z;
	b.x = vb->x;
	b.y = vb->y;
	b.z = vb->z;
	d.x = a.x + b.x;
	d.y = a.y + b.y;
	d.z = a.z + b.z;
	length = phd_sqrt(abs(SQUARE(d.x >> (W2V_SHIFT + 2)) + SQUARE(d.y >> (W2V_SHIFT + 2)) + SQUARE(d.z >> (W2V_SHIFT + 2))));
	scale = (length << (W2V_SHIFT + 2)) - rlength;
	Normalise(&d);
	delta.x = (int64_t)scale * d.x >> (W2V_SHIFT + 2);
	delta.y = (int64_t)scale * d.y >> (W2V_SHIFT + 2);
	delta.z = (int64_t)scale * d.z >> (W2V_SHIFT + 2);
	vb->x -= delta.x;
	vb->y -= delta.y;
	vb->z -= delta.z;
}

void SetPendulumPoint(ROPE_STRUCT* Rope, int32_t node) {
	CurrentPendulum.Position.x = Rope->Segment[node].x;
	CurrentPendulum.Position.y = Rope->Segment[node].y;
	CurrentPendulum.Position.z = Rope->Segment[node].z;

	if (CurrentPendulum.node == -1) {
		CurrentPendulum.Velocity.x += Rope->Velocity[node].x;
		CurrentPendulum.Velocity.y += Rope->Velocity[node].y;
		CurrentPendulum.Velocity.z += Rope->Velocity[node].z;
	}

	CurrentPendulum.Rope = Rope;
	CurrentPendulum.node = node;
}

void SetPendulumVelocity(int32_t x, int32_t y, int32_t z) {
	int32_t scale;

	if (2 * (CurrentPendulum.node >> 1) < MAX_ROPE_SEGMENTS) {
		scale = (BLOCK_SIZE * 4) / (MAX_ROPE_SEGMENTS - 2 * (CurrentPendulum.node >> 1)) * CLICK_SIZE;
		x = (int64_t)scale * x >> (W2V_SHIFT + 2);
		y = (int64_t)scale * y >> (W2V_SHIFT + 2);
		z = (int64_t)scale * z >> (W2V_SHIFT + 2);
	}

	CurrentPendulum.Velocity.x += x;
	CurrentPendulum.Velocity.y += y;
	CurrentPendulum.Velocity.z += z;
}

void CalculateRope(ROPE_STRUCT* Rope) {
	PENDULUM* Pendulum;
	PHD_VECTOR dir;
	int32_t n, bSetFlag;

	bSetFlag = 0;

	// FLEP's "Rope drop" (stub at the routine's entry, 0x458C82): the 30
	// frames a dropping rope falls; at the end its vertical speeds are cleared
	// and it is a rope like any other.
	if (Rope->DropTimer) {
		Rope->DropTimer--;

		if (!Rope->DropTimer) {
			for (n = 0; n < MAX_ROPE_SEGMENTS; n++)
				Rope->Velocity[n].y = 0;

			if (T4P_GETENV("T4P_DEBUG_FLEP_ROPE_DROP")) {
				fprintf(stderr, "FLEP_ROPE_DROP: gc=%u rope %d is down: last segment at y %d (of %d)\n", (uint32_t)GlobalCounter,
				        (int32_t)(Rope - RopeList), (int32_t)(Rope->Segment[MAX_ROPE_SEGMENTS - 1].y >> 16),
				        (int32_t)((Rope->SegmentLength >> 16) * (MAX_ROPE_SEGMENTS - 1)));
			}
		}
	}

	// T4P_DEBUG_FLEP_ROPE_DROP: where each active rope's last segment hangs, once a second.
	if (T4P_GETENV("T4P_DEBUG_FLEP_ROPE_DROP") && (GlobalCounter % 30) == 0) {
		fprintf(stderr, "FLEP_ROPE_DROP: gc=%u rope %d: drop timer %d, last segment at y %d (of %d)\n", (uint32_t)GlobalCounter,
		        (int32_t)(Rope - RopeList), (int32_t)Rope->DropTimer, (int32_t)(Rope->Segment[MAX_ROPE_SEGMENTS - 1].y >> 16),
		        (int32_t)((Rope->SegmentLength >> 16) * (MAX_ROPE_SEGMENTS - 1)));
	}

	if (Rope == &RopeList[lara.RopePtr]) {
		Pendulum = &CurrentPendulum;

		if (CurrentPendulum.node != lara.RopeSegment + 1) {
			SetPendulumPoint(Rope, lara.RopeSegment + 1);
			bSetFlag = 1;
		}
	} else {
		Pendulum = &NullPendulum;

		if (lara.RopePtr == -1 && CurrentPendulum.Rope) {
			for (n = 0; n < CurrentPendulum.node; n++) {
				CurrentPendulum.Rope->Velocity[n].x = CurrentPendulum.Rope->Velocity[CurrentPendulum.node].x;
				CurrentPendulum.Rope->Velocity[n].y = CurrentPendulum.Rope->Velocity[CurrentPendulum.node].y;
				CurrentPendulum.Rope->Velocity[n].z = CurrentPendulum.Rope->Velocity[CurrentPendulum.node].z;
			}

			CurrentPendulum.Rope = 0;
			CurrentPendulum.node = -1;
			CurrentPendulum.Position.x = 0;
			CurrentPendulum.Position.y = 0;
			CurrentPendulum.Position.z = 0;
			CurrentPendulum.Velocity.x = 0;
			CurrentPendulum.Velocity.y = 0;
			CurrentPendulum.Velocity.z = 0;
		}
	}

	if (lara.RopePtr != -1) {
		dir.x = Pendulum->Position.x - Rope->Segment[0].x;
		dir.y = Pendulum->Position.y - Rope->Segment[0].y;
		dir.z = Pendulum->Position.z - Rope->Segment[0].z;
		Normalise(&dir);

		for (n = Pendulum->node; n >= 0; n--) {
			Rope->Segment[n].x = Rope->MeshSegment[n - 1].x + ((int64_t)Rope->SegmentLength * dir.x >> (W2V_SHIFT + 2));
			Rope->Segment[n].y = Rope->MeshSegment[n - 1].y + ((int64_t)Rope->SegmentLength * dir.y >> (W2V_SHIFT + 2));
			Rope->Segment[n].z = Rope->MeshSegment[n - 1].z + ((int64_t)Rope->SegmentLength * dir.z >> (W2V_SHIFT + 2));
			Rope->Velocity[n].x = 0;
			Rope->Velocity[n].y = 0;
			Rope->Velocity[n].z = 0;
		}

		if (bSetFlag) {
			dir.x = Pendulum->Position.x - Rope->Segment[Pendulum->node].x;
			dir.y = Pendulum->Position.y - Rope->Segment[Pendulum->node].y;
			dir.z = Pendulum->Position.z - Rope->Segment[Pendulum->node].z;
			Rope->Segment[Pendulum->node].x = Pendulum->Position.x;
			Rope->Segment[Pendulum->node].y = Pendulum->Position.y;
			Rope->Segment[Pendulum->node].z = Pendulum->Position.z;

			for (n = Pendulum->node; n < MAX_ROPE_SEGMENTS; n++) {
				Rope->Segment[n].x -= dir.x;
				Rope->Segment[n].y -= dir.y;
				Rope->Segment[n].z -= dir.z;
				Rope->Velocity[n].x = 0;
				Rope->Velocity[n].y = 0;
				Rope->Velocity[n].z = 0;
			}
		}

		ModelRigidRope(&Rope->Segment[0], &Pendulum->Position, &Rope->Velocity[0], &Pendulum->Velocity, Rope->SegmentLength * Pendulum->node);
		Pendulum->Velocity.y += 0x60000;
		Pendulum->Position.x += Pendulum->Velocity.x;
		Pendulum->Position.y += Pendulum->Velocity.y;
		Pendulum->Position.z += Pendulum->Velocity.z;
		Pendulum->Velocity.x -= Pendulum->Velocity.x >> 8;
		Pendulum->Velocity.z -= Pendulum->Velocity.z >> 8;
	}

	for (n = Pendulum->node; n < (MAX_ROPE_SEGMENTS - 1); n++)
		ModelRigid(&Rope->Segment[n], &Rope->Segment[n + 1], &Rope->Velocity[n], &Rope->Velocity[n + 1], Rope->SegmentLength);

	for (n = 0; n < MAX_ROPE_SEGMENTS; n++) {
		Rope->Segment[n].x += Rope->Velocity[n].x;
		Rope->Segment[n].y += Rope->Velocity[n].y;
		Rope->Segment[n].z += Rope->Velocity[n].z;
	}

	for (n = Pendulum->node; n < MAX_ROPE_SEGMENTS; n++) {
		Rope->Velocity[n].y += 0x30000;

		if (Pendulum->Rope) {
			Rope->Velocity[n].x -= Rope->Velocity[n].x >> 4;
			Rope->Velocity[n].z -= Rope->Velocity[n].z >> 4;
		} else {
			Rope->Velocity[n].x -= Rope->Velocity[n].x >> 7;
			Rope->Velocity[n].z -= Rope->Velocity[n].z >> 7;
		}
	}

	Rope->Segment[0].x = 0;
	Rope->Segment[0].y = 0;
	Rope->Segment[0].z = 0;
	Rope->Velocity[0].x = 0;
	Rope->Velocity[0].y = 0;
	Rope->Velocity[0].z = 0;

	for (n = 0; n < (MAX_ROPE_SEGMENTS - 1); n++) {
		Rope->NormalisedSegment[n].x = Rope->Segment[n + 1].x - Rope->Segment[n].x;
		Rope->NormalisedSegment[n].y = Rope->Segment[n + 1].y - Rope->Segment[n].y;
		Rope->NormalisedSegment[n].z = Rope->Segment[n + 1].z - Rope->Segment[n].z;
		Normalise(&Rope->NormalisedSegment[n]);
	}

	if (Rope != &RopeList[lara.RopePtr]) {
		Rope->MeshSegment[0].x = Rope->Segment[0].x;
		Rope->MeshSegment[0].y = Rope->Segment[0].y;
		Rope->MeshSegment[0].z = Rope->Segment[0].z;
		Rope->MeshSegment[1].x = Rope->Segment[0].x + ((int64_t)Rope->SegmentLength * Rope->NormalisedSegment[0].x >> 16);
		Rope->MeshSegment[1].y = Rope->Segment[0].y + ((int64_t)Rope->SegmentLength * Rope->NormalisedSegment[0].y >> 16);
		Rope->MeshSegment[1].z = Rope->Segment[0].z + ((int64_t)Rope->SegmentLength * Rope->NormalisedSegment[0].z >> 16);

		for (n = 2; n < MAX_ROPE_SEGMENTS; n++) {
			Rope->MeshSegment[n].x = Rope->MeshSegment[n - 1].x + ((int64_t)Rope->SegmentLength * Rope->NormalisedSegment[n - 1].x >> (W2V_SHIFT + 2));
			Rope->MeshSegment[n].y = Rope->MeshSegment[n - 1].y + ((int64_t)Rope->SegmentLength * Rope->NormalisedSegment[n - 1].y >> (W2V_SHIFT + 2));
			Rope->MeshSegment[n].z = Rope->MeshSegment[n - 1].z + ((int64_t)Rope->SegmentLength * Rope->NormalisedSegment[n - 1].z >> (W2V_SHIFT + 2));
		}
	} else {
		Rope->MeshSegment[Pendulum->node].x = Rope->Segment[Pendulum->node].x;
		Rope->MeshSegment[Pendulum->node].y = Rope->Segment[Pendulum->node].y;
		Rope->MeshSegment[Pendulum->node].z = Rope->Segment[Pendulum->node].z;
		Rope->MeshSegment[Pendulum->node + 1].x = Rope->Segment[Pendulum->node].x + ((int64_t)Rope->SegmentLength * Rope->NormalisedSegment[Pendulum->node].x >> (W2V_SHIFT + 2));
		Rope->MeshSegment[Pendulum->node + 1].y = Rope->Segment[Pendulum->node].y + ((int64_t)Rope->SegmentLength * Rope->NormalisedSegment[Pendulum->node].y >> (W2V_SHIFT + 2));
		Rope->MeshSegment[Pendulum->node + 1].z = Rope->Segment[Pendulum->node].z + ((int64_t)Rope->SegmentLength * Rope->NormalisedSegment[Pendulum->node].z >> (W2V_SHIFT + 2));

		for (n = Pendulum->node + 1; n < (MAX_ROPE_SEGMENTS - 1); n++) {
			Rope->MeshSegment[n + 1].x = Rope->MeshSegment[n].x + ((int64_t)Rope->SegmentLength * Rope->NormalisedSegment[n].x >> (W2V_SHIFT + 2));
			Rope->MeshSegment[n + 1].y = Rope->MeshSegment[n].y + ((int64_t)Rope->SegmentLength * Rope->NormalisedSegment[n].y >> (W2V_SHIFT + 2));
			Rope->MeshSegment[n + 1].z = Rope->MeshSegment[n].z + ((int64_t)Rope->SegmentLength * Rope->NormalisedSegment[n].z >> (W2V_SHIFT + 2));
		}

		for (n = 0; n < Pendulum->node; n++) {
			Rope->MeshSegment[n].x = Rope->Segment[n].x;
			Rope->MeshSegment[n].y = Rope->Segment[n].y;
			Rope->MeshSegment[n].z = Rope->Segment[n].z;
		}
	}
}

int32_t RopeNodeCollision(ROPE_STRUCT* rope, int32_t x, int32_t y, int32_t z, int32_t rad) {
	int32_t rx, ry, rz;

	for (int32_t i = 0; i < (MAX_ROPE_SEGMENTS - 2); ++i) {
		if (y > rope->Position.y + (rope->MeshSegment[i].y >> (W2V_SHIFT + 2)) && y < rope->Position.y + (rope->MeshSegment[i + 1].y >> (W2V_SHIFT + 2))) {
			rx = x - ((rope->MeshSegment[i + 1].x + rope->MeshSegment[i].x) >> 17) - rope->Position.x;
			ry = y - ((rope->MeshSegment[i + 1].y + rope->MeshSegment[i].y) >> 17) - rope->Position.y;
			rz = z - ((rope->MeshSegment[i + 1].z + rope->MeshSegment[i].z) >> 17) - rope->Position.z;

			if (SQUARE(rx) + SQUARE(ry) + SQUARE(rz) < SQUARE(rad + QUARTER_CLICK_SIZE))
				return i;
		}
	}

	return -1;
}

void RopeControl(int16_t item_num) {
	ROPE_STRUCT* currope;

	currope = &RopeList[items[item_num].trigger_flags];

	if (TriggerActive(&items[item_num])) {
		currope->Active = 1;
		CalculateRope(currope);
	} else
		currope->Active = 0;
}

void RopeCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	ROPE_STRUCT* rope;
	int32_t i;
	int16_t* bounds;
	int32_t x, y, z, rad;

	rope = &RopeList[items[item_number].trigger_flags];

	if (input & IN_ACTION && lara.gun_status == LG_NO_ARMS && (l->current_anim_state == AS_REACH || l->current_anim_state == AS_UPJUMP) && l->gravity_status && l->fallspeed > 0 && rope->Active) {
		bounds = GetBoundsAccurate(l);
		x = l->pos.x_pos;
		y = l->pos.y_pos + bounds[2] + HALF_BLOCK_SIZE;
		z = l->pos.z_pos + (bounds[5] * phd_cos(l->pos.y_rot) >> W2V_SHIFT);
		// 128 when she reaches for it, 64 when she jumps straight up (0x458571: 0xC0 is -64
		// there; the decomp had 320, and she caught ropes she jumped beside - log 1057).
		rad = l->current_anim_state == AS_REACH ? 128 : 64;
		i = RopeNodeCollision(rope, x, y, z, rad);

		if (i >= 0) {
			if (l->current_anim_state == AS_REACH) {
				l->anim_number = 379;
				l->current_anim_state = AS_ROPEFWD;
				lara.RopeFrame = (anims[LARA_ANIM_SWINGFWD].frame_base + 32) << 8;
				lara.RopeDFrame = (anims[LARA_ANIM_SWINGFWD].frame_base + 60) << 8;
			} else {
				l->anim_number = LARA_ANIM_UPJUMP2ROPE;
				l->current_anim_state = AS_ROPE;
			}

			l->frame_number = anims[l->anim_number].frame_base;
			l->gravity_status = 0;
			l->fallspeed = 0;
			lara.gun_status = LG_HANDS_BUSY;
			// TRNG's numeric patches 0x116 / 0x117 (the exe's 0x4584E5 / 0x45865A): the rope
			// she takes hold of is the item Lara uses (log 1206).
			if (ng_script_is_trng)
				NGStoreItemIndexUsedByLara(item_number);
			lara.RopePtr = items[item_number].trigger_flags;
			lara.RopeSegment = i;
			lara.RopeY = l->pos.y_rot;
			AlignLaraToRope(l);
			CurrentPendulum.Velocity.x = 0;
			CurrentPendulum.Velocity.y = 0;
			CurrentPendulum.Velocity.z = 0;
			ApplyVelocityToRope(i, l->pos.y_rot, lara_item->speed << 4);
		}
	}
}

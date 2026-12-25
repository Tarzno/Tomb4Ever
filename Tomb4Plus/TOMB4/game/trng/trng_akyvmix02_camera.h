#pragma once
#include <cmath>
#include <cstdint>

// Plugin_AkyVMix02's condition 112, the record types 3 .. 13 (0x1000b6d5 ..): what the camera sees from where (log 1309). Types 1 and 2, the
// camera's room and its target's, are AkyVMix02RoomCondition's. tools/by_log/s1309/camera.py runs this beside the plugin's own code.
//
//   3        the distance from the camera to what it looks at        4 / 5 / 6   the same along X / Y / Z
//   7 / 8    how high it is above the floor / how deep below the ceiling
//   9 / 10   how high above / how deep below the surface of water
//   11       the direction it looks in, seen along X: 0 up, 90 along Z, 180 down, 270 against Z
//   12       the same seen along Z: 90 along X, 270 against it
//   13       seen from above: 0 against X, 90 along Z, 180 along X, 270 against Z
//            (1000 in all three: no direction, target and camera are in one place)
//
// The record's words 3 and 4 are V1 and V2. A length is exactly V1 when V2 is V1 too, at most V1 when V2 is one less, at least V1 when V2 is
// one more, else between the two. A direction is from V1 to V2, over 360 when V1 is the larger one; both 1000: it has none.
//
// While Lara looks round (the look key's camera) "what it looks at" is Lara. CORRECTED: where the camera stands in a wall there is no
// floor, ceiling or water, and the plugin took 0 for the last two.

struct AkyVMix02CameraView {
	int32_t source[3], target[3], lara[3];
	bool looks;               // the look key's camera
	bool in_wall;
	int32_t floor, ceiling;
	bool has_water;
	int32_t water;
};

static inline bool AkyVMix02LengthIs(int32_t length, int32_t v1, int32_t v2) {
	if (v2 == v1)
		return length == v1;
	if (v2 == v1 - 1)
		return length <= v1;
	if (v2 == v1 + 1)
		return length >= v1;
	return v1 > v2 ? length >= v2 && length <= v1 : length >= v1 && length <= v2;
}

// down: from the camera to the target towards 180, side: towards 90
static inline double AkyVMix02Direction(int32_t down, int32_t side) {
	const double pi = 3.14159265;   // the plugin's
	const double d = down < 0 ? -(double)down : down, s = side < 0 ? -(double)side : side;
	if (down > 0)
		return side > 0 ? atan(d / s) * 180.0 / pi + 90.0 : side < 0 ? atan(s / d) * 180.0 / pi + 180.0 : 180.0;
	if (down < 0)
		return side > 0 ? atan(s / d) * 180.0 / pi : side < 0 ? atan(d / s) * 180.0 / pi + 270.0 : 0.0;
	return side > 0 ? 90.0 : side < 0 ? 270.0 : 1000.0;
}

static inline bool AkyVMix02CameraTest(int32_t type, int32_t v1, int32_t v2, const AkyVMix02CameraView &c) {
	if (type >= 3 && type <= 6) {
		const int32_t *t = c.looks ? c.lara : c.target;
		if (type > 3) {
			const int32_t d = c.source[type - 4] - t[type - 4];
			return AkyVMix02LengthIs(d < 0 ? -d : d, v1, v2);
		}
		const double dx = (double)((float)c.source[0] - (float)t[0]), dy = (double)((float)c.source[1] - (float)t[1]),
		             dz = (double)((float)c.source[2] - (float)t[2]);
		return AkyVMix02LengthIs((int32_t)((float)sqrt(dx * dx + dz * dz + dy * dy) + 0.5f), v1, v2);
	}
	if (type >= 7 && type <= 10) {
		if (c.in_wall)
			return false;
		const int32_t y = c.source[1];
		switch (type) {
			case 7: return AkyVMix02LengthIs(c.floor - y, v1, v2);
			case 8: return AkyVMix02LengthIs(y - c.ceiling, v1, v2);
			case 9: return c.has_water && y <= c.water && AkyVMix02LengthIs(c.water - y, v1, v2);
			default: return c.has_water && y >= c.water && AkyVMix02LengthIs(y - c.water, v1, v2);
		}
	}
	if (type < 11 || type > 13)
		return false;
	const int32_t dx = c.target[0] - c.source[0], dy = c.target[1] - c.source[1], dz = c.target[2] - c.source[2];
	const double at = type == 11 ? AkyVMix02Direction(dy, dz) : type == 12 ? AkyVMix02Direction(dy, dx) : AkyVMix02Direction(dx, dz);
	if (v1 == 1000 && v2 == 1000)
		return at == 1000.0;
	if (v1 > v2)
		return (at >= 0.0 && at <= v2) || (at >= v1 && at < 360.0);
	return at >= v1 && at <= v2;
}

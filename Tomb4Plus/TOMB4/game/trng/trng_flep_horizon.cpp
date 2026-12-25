// The horizon rotation in this file is transcribed from FLEP's C patches - the source a game's patches.dll
// carries, published as Plugin_FlexiblePatcher/source/plugin_patcher/patches.cpp
// in https://github.com/FlexiblePatcher/FlexiblePatcher under the GNU General
// Public License version 3 (Plugin_FlexiblePatcher/source/LICENSE.txt).
// Adapted for Tomb4Plus in 2026 (logs 991 / 992).

#include "../../tomb4/pch.h"
#include "trng_flep_horizon.h"
#include "trng_script_parser.h"
#include "../gameflow.h"
#include "../../specific/3dmath.h"

// See trng_flep_horizon.h. Parse/publish split mirrors NGFlepCrossbowGrenade
// (trng_flep_weapons.cpp): a per-level table filled at script-parse time, and
// a "published for the current level" copy refreshed from InitialiseObjects
// (fresh level start AND savegame restore alike - matching the original,
// where the same per-level init zeroes both `horizon_rotation_speed` and the
// `horizon_rotation` accumulator unconditionally).

static int16_t flep_horizon_speed_per_level[MAX_NG_LEVELS];
static bool flep_horizon_authored_per_level[MAX_NG_LEVELS];

static int16_t flep_horizon_speed = 0;    // published horizon_rotation_speed
static int16_t flep_horizon_rotation = 0; // published horizon_rotation

void NGFlepRegisterHorizonRotationSpeed(int32_t level, int16_t speed) {
	if (level < 0 || level >= MAX_NG_LEVELS)
		return;

	flep_horizon_speed_per_level[level] = speed;
	flep_horizon_authored_per_level[level] = true;

	if (T4P_GETENV("T4P_DEBUG_FLEP_HORIZON")) {
		fprintf(stderr, "FLEP_HORIZON_CONFIG: level=%d speed=%d\n", level, speed);
		fflush(stderr);
	}
}

void NGFlepHorizonRotationSetup() {
	flep_horizon_speed = (gfCurrentLevel < MAX_NG_LEVELS && flep_horizon_authored_per_level[gfCurrentLevel])
	                          ? flep_horizon_speed_per_level[gfCurrentLevel]
	                          : 0;
	flep_horizon_rotation = 0;
}

bool NGFlepHorizonRotationActive() {
	return flep_horizon_speed != 0;
}

void NGFlepRotateHorizon() {
	phd_RotY(flep_horizon_rotation);
	flep_horizon_rotation += flep_horizon_speed;

	if (T4P_GETENV("T4P_DEBUG_FLEP_HORIZON")) {
		static int32_t call_count = 0;
		if ((call_count++ % 30) == 0) {
			fprintf(stderr, "FLEP_HORIZON_ROTATE: rotation=%d speed=%d\n",
			        flep_horizon_rotation, flep_horizon_speed);
			fflush(stderr);
		}
	}
}

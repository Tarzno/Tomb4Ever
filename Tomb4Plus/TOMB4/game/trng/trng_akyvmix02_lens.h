#pragma once
#include <cstdint>

// Plugin_AkyVMix02's flipeffect 596, "drops on the camera lens": the part of its frame code that draws nothing (0x1001667d..0x10016e71, run
// by cbCycleBegin), as rules that know nothing of the engine (log 1310). trng_akyvmix.cpp fills in the view once a frame;
// tools/by_log/s1310/lens.py runs the same file beside the plugin's own code.
//
//   * whether the player sees through Lara's eyes (binoculars, laser sight): a change of that starts the drops anew;
//   * whether a static of the record's slot stands near the camera, and near Lara;
//   * the record's flags 0x10 "Lara drips meanwhile" and 0x20 "Lara drips afterwards". Both perform the plugin's flipeffect 597: 0 = wet, 1 = dry.
//
// AKY02_FAULT(n) is an error of the plugin that is corrected here (docs/deliberate-deviations.md, log 1310): `false` in the engine, a switch
// in the test.
#ifdef AKY02_LENS_TEST
extern uint32_t aky02_faults;
#define AKY02_FAULT(n) ((aky02_faults >> (n) & 1) != 0)
#else
#define AKY02_FAULT(n) false
#endif

namespace aky02 {

enum Fault {
	NEAR_STAYS,      // "near" is taken back only when no static at all is in reach, not when the record's is not
	AFTER_GOES_ON,   // the stop ways 1 ("when the condition ends") and 0xff ("at once") leave flag 0x20's half running for good
	ALWAYS_WET,      // with "always" (flag 4) flag 0x20's half takes the condition for over in every frame
	DRIES_ALL,       // a stop "at once" dries Lara for a record that never asked for dripping
};

enum LensFlags { WEATHER = 1, NEAR_STATIC = 2, ALWAYS = 4, DROPS = 8, WET_MEANWHILE = 0x10, WET_AFTERWARDS = 0x20 };

struct LensView {
	uint8_t special, special2;   // the exe's bytes 0x80DF04 / 0x80DF05
	bool arm_released;           // flipeffect 598's latch
	int32_t weapon_item;
	bool holds_revolver, holds_crossbow, binoculars;
	bool lara_rain;              // Lara's room is an outside one with rain or snow
	int32_t camera_statics, lara_statics;   // in reach: 0 none, 1 others only, 2 one of the record's slot
};

struct LensState {
	uint32_t own_eyes, not_own_eyes;   // 0x1003e9f8 / 0x1003e9fc, frames
	uint8_t near_camera, near_lara;    // 0x1003ea00 / 0x1003ea01
	uint8_t meanwhile;                 // 0x1003ea02: 1 on, 2 runs out, 0 off
	uint8_t afterwards;                // 0x1003ea03: 1 waits for the condition, 2 it holds, 0 off
	uint8_t dry_now;                   // 0x1003ed7c
};

inline bool LensOwnEyes(const LensView &v) {
	// "Special Status" 1 is `look` switched off with the left arm under flare control; the second byte has Busy (0x10), with or without
	// the beetle's (1) and the climbing (0x40) bit, for a crossbow also has_fired (8): the laser sight. (0x100166b9: the weapon's
	// item compared with 1 - no level's.)
	const uint8_t busy = v.special2 & (uint8_t)~0x41;
	return v.special == 1 || v.arm_released || v.weapon_item == 1 || ((v.holds_crossbow || v.holds_revolver) && busy == 0x10) ||
	       (v.holds_crossbow && busy == 0x18) || v.binoculars;
}

inline void LensNear(uint8_t *near_by, int32_t statics) {
	if (statics == 2)
		*near_by = 1;
	else if (statics == 0 || !AKY02_FAULT(NEAR_STAYS))
		*near_by = 0;
}

// Flipeffect 596's stop with the record's way 0xff.
inline void LensStopAtOnce(LensState &s, uint8_t flags) {
	s.meanwhile = 0;
	if (!AKY02_FAULT(AFTER_GOES_ON))
		s.afterwards = 0;
	if ((flags & (WET_MEANWHILE | WET_AFTERWARDS)) || AKY02_FAULT(DRIES_ALL))
		s.dry_now = 1;
}

// One frame. `active` and `mode`: the drops' state (0x1003e857) and the way they were asked to stop (0x1003e858), 0 none. `wet(true)` is 597
// with 0, `wet(false)` with 1.
template <typename Wet> inline void LensCycle(LensState &s, uint8_t flags, uint8_t active, uint8_t mode, const LensView &v, Wet &&wet) {
	if (!(flags & ALWAYS) && (flags & DROPS)) {
		if (LensOwnEyes(v)) {
			s.own_eyes++;
			s.not_own_eyes = 0;
		} else {
			s.not_own_eyes++;
			s.own_eyes = 0;
		}
	}
	if (active && (flags & DROPS))
		LensNear(&s.near_camera, v.camera_statics);
	if ((s.meanwhile == 1 && (flags & WET_MEANWHILE)) || ((s.afterwards == 1 || s.afterwards == 2) && (flags & WET_AFTERWARDS)))
		LensNear(&s.near_lara, v.lara_statics);

	const bool by_static = (flags & NEAR_STATIC) && s.near_lara;
	const bool holds = ((flags & WEATHER) && v.lara_rain) || by_static || (flags & ALWAYS);
	const bool over = v.lara_rain ? !(flags & WEATHER) && (flags & NEAR_STATIC) && !s.near_lara : !by_static;

	// 0x100169a2: the ways to stop, for the dripping meanwhile.
	if (flags & WET_MEANWHILE) {
		if (mode == 1 && over) {
			s.meanwhile = 0;
			s.dry_now = 1;
		} else if (mode == 2 || ((mode == 3 || mode == 4) && over)) {
			s.meanwhile = 2;
		}
	}
	if (s.meanwhile == 0 && s.dry_now == 1) {   // 0x10016af2
		wet(false);
		s.dry_now = 0;
	}
	if (s.meanwhile == 1 && (flags & WET_MEANWHILE) && holds)   // 0x10016b6b: every frame
		wet(true);

	// 0x10016c35: dry while the condition holds, wet once when it is over.
	if (!(flags & WET_AFTERWARDS))
		return;
	const bool ending = mode >= 2 && mode <= 4;
	if (s.afterwards == 1) {
		if (ending || (mode == 1 && !AKY02_FAULT(AFTER_GOES_ON) && !holds))
			s.afterwards = 0;
		if (holds) {
			wet(false);
			s.afterwards = 2;
		}
	}
	if (s.afterwards != 2)
		return;
	if (mode == 2) {
		wet(true);
		s.afterwards = 0;
	}
	if (over && !(((flags & ALWAYS) && mode == 0) && !AKY02_FAULT(ALWAYS_WET))) {
		wet(true);
		s.afterwards = (mode == 3 || mode == 4 || (mode == 1 && !AKY02_FAULT(AFTER_GOES_ON))) ? 0 : 1;
	}
}

}

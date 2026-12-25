#pragma once

#include <cstdint>

// Customize=CUST_HARPOON (log 781): the crossbow becomes Tomb Raider 3's
// harpoon gun - it can be drawn and fired under water, it has its own weapon
// routine and its own fire routine, and its bolt flies by its own rules.
//
//   Customize=CUST_HARPOON, HarpoonFlags (HRP_...), TopBorder, DistanceFromCam,
//             Orient_X, Orient_Y, Orient_Z, HarpoonSpeed, HarpoonGravity
//
// Decoded from Tomb_NextGeneration.dll 1.3.0.7 (the build Shadow of Darkness,
// the one installed game that sets it, ships); the map of what is where is at
// the top of trng_harpoon.cpp.
enum {
	NG_HRP_NO_SWIM_UNDERWATER = 0x0001,  // no JUMP in or on water with the harpoon ready (log 887)
	NG_HRP_SINGLE_AMMO = 0x0002,         // the stock inventory's ammunition list: not ported
	NG_HRP_DOUBLE_AMMO = 0x0004,         // the same
	NG_HRP_DISABLE_LASER_SIGHT = 0x0008,
};

struct NG_HARPOON {
	bool enabled;        // +0   "TestArpione"
	uint16_t flags;      // +1   "ArpioneFlags"
	int16_t orient_x;    // +3
	int16_t orient_y;    // +5
	int16_t orient_z;    // +7
	int16_t distance;    // +9   DistanceFromCam
	int16_t top_border;  // +0xb
	int16_t speed;       // +0xd -1 = 256 * cos(pitch)
	int16_t gravity;     // +0xf
};

// The script reader: raw words, 0xffff = IGNORE.
void NGSetHarpoon(int32_t level, uint16_t flags, uint16_t top_border, uint16_t distance, uint16_t orient_x, uint16_t orient_y,
                  uint16_t orient_z, uint16_t speed, uint16_t gravity);

// The current level's record; `enabled` is false in a game that is not TRNG's.
const NG_HARPOON *NGHarpoon();
inline bool NGHarpoonEnabled() { return NGHarpoon()->enabled; }
// DLL 0x100dc403: the command is on AND Lara holds the crossbow, ready
// (0x1005aeba(6): gun_status 4 and REQUEST_gun_type 6).
bool NGHarpoonInHand();
// DLL 0x1008100e: HRP_NO_SWIM_UNDERWATER is in force this moment - the
// command on with the flag, Lara under water or on the surface, the harpoon
// ready. NGFilterReadInput (trng.cpp) then takes JUMP away.
bool NGHarpoonNoSwim();
// Level load (DLL 0x100ba093): the crossbow's WEAPON_INFO and its two
// inventory entries. The DLL runs it BEHIND the CUST_WEAPON overrides, which it
// so undoes; the port runs it first and applies them on top (log 948).
void NGApplyHarpoonLevel();

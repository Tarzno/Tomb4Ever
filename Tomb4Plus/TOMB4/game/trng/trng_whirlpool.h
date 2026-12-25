#pragma once

#include <cstdint>

// TRNG's whirlpool: flipeffects 349 (clockwise) and 350 (anticlockwise),
// "Lara. (Physics) Trigger [un]clockwise whirl at <&>centre and (E)Diameter".
// See trng_whirlpool.cpp.

// DLL bytes 0x101a3e6c / 0x101a3e6b / dword 0x101a3e6d (1.2.2.6; 0x101c9bac /
// ab / ad in 1.3.0.7): the boats and the kayak read them.
extern uint8_t ng_whirl_caught;    // inside a whirl this frame: no dismount
extern uint8_t ng_whirl_sinking;   // being pulled under; never cleared before the next level load
extern int32_t ng_whirl_hold_y;    // the height a sinking boat or kayak is held at

void NGWhirlpoolLevelReset();
// False when no LARA_START_POS has that OCB.
bool NGWhirlpoolFlipEffect(int32_t centre_ocb, int32_t diameter_clicks, bool clockwise);
void NGWhirlpoolDebugFrame();      // T4P_DEBUG_WHIRL
void NGWhirlpoolDebugTrigger();    // T4P_DEBUG_WHIRL with at = 1: from a boat's trigger test

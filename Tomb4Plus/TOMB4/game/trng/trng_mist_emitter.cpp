#include "../../tomb4/pch.h"

#include "trng.h"
#include "trng_mist_emitter.h"
#include "trng_script_parser.h"

#include "../../specific/function_stubs.h"
#include "../objects.h"
#include "../control.h"
#include "../sound.h"
#include "../effect2.h"

// ---------------------------------------------------------------------------
// TRNG's mist emitter by OCB: WATERFALLMIST with an OCB other than 0 (log 1062).
//
// The stock WaterFall (0x436F80) tests the item against Lara (16 blocks on each
// axis), then emits the stock mist on one frame in four and plays SFX 79. TRNG's
// numeric patch 0x10D sits right after the distance test (0x43700E): with an OCB
// of 0 it returns to the stock code; otherwise it runs MioMistEmitter and leaves
// the routine, skipping the stock mist and its sound. Read in the two DLL builds
// the four games ship - 1.3.0.7 (Mists of Avalon 6, TRBiohazard 1 / 6, Shadow of
// Darkness 2; md5 89e32926) at 0x100ce834 and 1.2.2.6 (Coyote Creek 2; md5
// 7f25e665) at 0x1009f8e6, the same code - and beside Paolone's source of 1.3.1.0
// (zPatchesTomb4.cpp `MioMistEmitter`, `Patch_10D`).
//
// The OCB (the manual: "(NumberOfBalls-1) + EmitMode * 4 + (SizeBall-1) * 16 +
// (EmitDurate-1) * 256 + ColorIndex * 4096 + CenterSquare"):
//   bits 0-1    balls - 1                  (1..4 sparks a burst)
//   bits 2-3    emit mode                  0 normal, 1 slow, 2 fast, 3 random
//   bits 4-7    size - 1                   (dSize = (rand & 7) + size)
//   bits 8-11   life - 1                   (Life = (rand & 3) + life)
//   bits 12-14  colour                     TRNG's own eight, below
//   bit 15      centre of the square       without it, an emitter facing exactly
//                                          north / east / south / west is moved
//                                          512 forward, to the sector's edge
//
// The emit mode is a mask on the frame counter the stock mist also reads (TRNG's
// ContaQuindicesimiSecondo, 0x4BF238 = our `wibble`): a burst when (wibble & mask)
// is 0. Normal 0x0C, slow 0x0E, fast 0x08; random keeps its mask in item_flags[2]
// (8..14, 15 becoming 1) and switches between on and off phases of 10..73 frames
// (item_flags[0] counts down, item_flags[1] is the phase). The counter steps by 4
// (TRNG's own patch 0x0C keeps `add eax, 4 / and eax, 0fch`), so its two low bits
// are always 0: the slow mode emits exactly as often as the normal one (one frame
// in four) and fast on one in two. The masks were written for a counter that steps
// by 1, where a mask of n bits gives a burst on one frame in 2^n: normal 1 in 4,
// slow 1 in 8, fast 1 in 2. **The port gives every mask that rate**
// (so that the 'slow' mode of the emitters is slower than 'normal',
// and the random mode for completeness): a mask with no bit below
// bit 2 already has it on our counter and is used as it is (normal 0x0C, fast
// 0x08, random 8 and 12); any other becomes n bits from bit 2 up, which spreads
// its bursts evenly (slow 0x0E -> 0x1C; random 9, 10 -> 0x0C, 11, 13, 14 -> 0x1C,
// and 1 -> 0x04, every 2nd frame where the original puffs on every frame).
// item_flags[2] keeps the DLL's value, so a save holds what the original's does.
// Customers: slow - Coyote Creek 2's Apache Rapids (12 emitters) and Mists of
// Avalon 6 (3); random - none. T4P_DEBUG_MIST_ORIGINAL_RATES=1 = the masks as the
// original applies them.
//
// The sound: Customize=CUST_SFX's TS_MIST_EMITTER_WITH_OCB (16), default 79 - at
// the item, every frame of an on phase. An off phase is silent.
//
// The modes other than random write item_flags[0] = -1 and item_flags[1] = 1 every
// frame, as TRNG does - a save of a game whose mist saves its flags (FLEP 0x45DCEC)
// holds those values in the original too. No layout changes.
//
// T4P_DEBUG_MIST_OCB=1: one line per emitter every 30th frame (with =2: every frame);
// T4P_DEBUG_MIST_OCB_FORCE=<ocb> gives every emitter of the level that OCB;
// T4P_DEBUG_MIST_ORIGINAL_RATES=1 the original's rates (slow as normal, random busier).
// ---------------------------------------------------------------------------

// MioMistEmitter's VetMio8Colori, 0x00RRGGBB (1.3.0.7 0x100ce83d ...).
static const uint32_t ng_mist_ocb_colours[8] = {
	0x808080,   // 0 grey (the stock mist's start colour)
	0x80FFFF,   // 1 pale cyan
	0xECFC13,   // 2 yellow
	0xFFFFFF,   // 3 white
	0x0F5D4C,   // 4 dark teal
	0xFF0000,   // 5 red
	0x0000FF,   // 6 blue
	0x00FF00,   // 7 green
};

// A mask written for a counter stepping by 1, made to give its rate on `wibble`
// (steps by 4) - see above.
static int32_t NGMistMaskOnWibble(int32_t mask) {
	if (!(mask & 3) || T4P_GETENV("T4P_DEBUG_MIST_ORIGINAL_RATES"))
		return mask;
	int32_t bits = 0;
	for (int32_t m = mask & 0xFF; m; m >>= 1)
		bits += m & 1;
	return ((1 << bits) - 1) << 2;
}

bool NGMistEmitterByOcb(ITEM_INFO *item) {
	uint16_t ocb = (uint16_t)item->trigger_flags;
	// T4P_DEBUG_MIST_OCB_FORCE=<ocb>: every mist emitter of the level takes this OCB
	// (the item keeps its own) - the random mode and the colours no game uses.
	if (const char *force = T4P_GETENV("T4P_DEBUG_MIST_OCB_FORCE"))
		ocb = (uint16_t)strtol(force, nullptr, 0);
	if (!ng_script_is_trng || !ocb)
		return false;

	const uint16_t orient = (uint16_t)item->pos.y_rot;
	int32_t x = item->pos.x_pos;
	const int32_t y = item->pos.y_pos;
	int32_t z = item->pos.z_pos;

	if (!(ocb & 0x8000)) {
		switch (orient) {
		case 0x0000: z += 512; break;
		case 0x4000: x += 512; break;
		case 0x8000: z -= 512; break;
		case 0xC000: x -= 512; break;
		default: break;   // any other facing stays where it is
		}
	}

	const int32_t mode = (ocb & 0x000C) >> 2;
	if (mode != 3) {
		item->item_flags[0] = -1;
		item->item_flags[1] = 1;
	}
	if (item->item_flags[0] == 0 && mode == 3) {
		item->item_flags[1] ^= 1;
		item->item_flags[0] = (int16_t)((GetRandomControl() & 0x3F) + 10);
		item->item_flags[2] = (int16_t)((GetRandomControl() & 7) + 8);
		if (item->item_flags[2] == 0x0F)
			item->item_flags[2] = 1;
	}
	if (item->item_flags[0] != -1)
		item->item_flags[0]--;

	int32_t mask = 0, eff = 0;
	bool emitted = false;
	if (item->item_flags[1]) {
		switch (mode) {
		case 0: mask = 0x0C; break;
		case 1: mask = 0x0E; break;
		case 2: mask = 0x08; break;
		default: mask = item->item_flags[2]; break;
		}
		eff = NGMistMaskOnWibble(mask);
		if (!(wibble & eff)) {
			const uint32_t c = ng_mist_ocb_colours[(ocb & 0x7000) >> 12];
			TriggerMistRGB(x, y, z, orient >> 4, (ocb & 3) + 1, ((ocb & 0x00F0) >> 4) + 1,
			               (uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c, ((ocb & 0x0F00) >> 8) + 1);
			emitted = true;
		}
		SoundEffect(NGCustSfx(NG_TS_MIST_EMITTER_WITH_OCB), &item->pos, 0);
	}

	const char *trace = T4P_GETENV("T4P_DEBUG_MIST_OCB");
	if (trace) {
		static bool table_shown = false;
		if (!table_shown) {
			table_shown = true;
			fprintf(stderr, "MIST_OCB: masks on wibble:");
			for (int32_t m : { 0x0C, 0x0E, 0x08, 1, 8, 9, 10, 11, 12, 13, 14 })
				fprintf(stderr, " 0x%02x->0x%02x", m, NGMistMaskOnWibble(m));
			fprintf(stderr, "\n");
		}
	}
	if (trace && (!(GlobalCounter % 30) || atoi(trace) == 2)) {
		fprintf(stderr, "MIST_OCB: gc=%u item=%d room=%d ocb=0x%04x balls=%d mode=%d size=%d life=%d colour=%d centre=%d "
		        "at (%d,%d,%d) facing=0x%04x phase=%d left=%d mask=0x%02x eff=0x%02x wibble=0x%02x emitted=%d sfx=%d\n",
		        (uint32_t)GlobalCounter, (int32_t)(item - items), (int32_t)item->room_number, ocb, (ocb & 3) + 1, mode,
		        ((ocb & 0x00F0) >> 4) + 1, ((ocb & 0x0F00) >> 8) + 1, (ocb & 0x7000) >> 12, (ocb & 0x8000) ? 1 : 0,
		        x, y, z, orient, (int32_t)item->item_flags[1], (int32_t)item->item_flags[0], mask, eff, wibble & 0xFF,
		        emitted ? 1 : 0, NGCustSfx(NG_TS_MIST_EMITTER_WITH_OCB));
		fflush(stderr);
	}
	return true;
}

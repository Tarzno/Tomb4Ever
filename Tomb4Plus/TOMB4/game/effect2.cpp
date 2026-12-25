#include "../tomb4/pch.h"
#ifdef __APPLE__
#include <execinfo.h>
#endif

#include "objects/creatures/crocgod.h"
#include "objects/creatures/demigod.h"
#include "objects/creatures/seth.h"
#include "objects/creatures/harpy.h"

#include "effect2.h"
#include "trng/trng_flep_patches.h"
#include "trng/trng_frogman.h"
#include "trng/trng_script_parser.h"   // ng_script_is_trng
#include "control.h"
#include "objects.h"
#include "../specific/function_stubs.h"
#include "tomb4fx.h"
#include "../specific/3dmath.h"
#include "missile.h"
#include "items.h"
#include "effects.h"
#include "traps.h"
#include "draw.h"
#include "sound.h"
#include "lara.h"
#include "gameflow.h"

#include "../tomb4/mod_config.h"
#include "../tomb4/tomb4plus/t4plus_objects.h"
#include "trng/trng_drones.h"

DYNAMIC dynamics[MAX_DYNAMICS * 2];
SPLASH_STRUCT splashes[MAX_SPLASHES];
RIPPLE_STRUCT ripples[MAX_RIPPLES];
SPLASH_SETUP splash_setup;
SPARKS spark[MAX_SPARKS];
int32_t wibble = 0;
int32_t SplashCount = 0;
int32_t KillEverythingFlag = 0;
int32_t SmokeCountL;
int32_t SmokeCountR;
int32_t SmokeWeapon;
int32_t SmokeWindX;
int32_t SmokeWindZ;

static SP_DYNAMIC spark_dynamics[8];
static int32_t DeadlyBounds[6];
static int32_t number_dynamics;
static int32_t next_spark = 0;

// T4Plus: FLEP "extended smoke emitter" presets (the community "vapor machine" patch).
// Decoded 2026-08-23 from Kitten Adventure's patches.bin (code cave at RVA 0xC53E0..0xC5C83,
// executing at VA 0x8153E0): the patch does NOT replace ControlSmokeEmitter - per control
// tick it dispatches on the emitter's OCB low byte and REWRITES THE IMMEDIATES of tomb4's
// own generic-smoke block (0x4361a6..0x43633e), then lets the stock code run.  The manifest's
// gfx_info.vapor_info tables are that patch's per-OCB parameter blocks, read out of the
// level's patches.bin by the extractor.  So the faithful implementation is the stock spawn
// in ControlSmokeEmitter with preset values substituted exactly where the patcher pokes
// immediates (site addresses in comments at each use).  Returns NULL when the level ships
// no preset for this emitter/OCB (an entry the manifest does not carry), which
// keeps classic/TREP levels bit-identical.
//
// OCB 15..127 (log 1025): the stub's last block, FLEP's "OCB 15 settings". The
// manifest does not carry it; it is read from the game's image.
static MOD_LEVEL_VAPOR_CUSTOMIZATION* T4PVaporPresetOcb15(bool black) {
	static MOD_LEVEL_VAPOR_CUSTOMIZATION preset[2];
	const NG_FLEP_EMITTER_BLOCK* b = &NGFlepExePatches()->emitter_ocb15[black];
	MOD_LEVEL_VAPOR_CUSTOMIZATION* v = &preset[black];

	v->present = b->present;
	// the manifest's naming: byte order B, G, R under the names r, g, b
	v->start_color_r = b->start[0];
	v->start_color_g = b->start[1];
	v->start_color_b = b->start[2];
	v->start_time = b->start[3];
	v->end_color_r = b->end[0];
	v->end_color_g = b->end[1];
	v->end_color_b = b->end[2];
	v->end_time = b->end[3];
	v->blending_mode = b->blend;
	v->lifetime = b->life;
	v->size_variation_lower_byte = b->size_low;
	v->size_variation_higher_byte = b->size_high;
	v->size_multiplier = b->scalar;
	v->rotation = b->rotation;
	v->flags = int16_t(b->flags);
	v->sprite_id = b->sprite;
	v->horizontal_speed = b->horizontal_speed;
	v->horizontal_curve = b->friction;
	v->vertical_speed_1 = int16_t(b->gravity);
	v->vertical_speed_2 = b->max_yvel;
	v->spawn_interval = b->mask;

	return v;
}

static MOD_LEVEL_VAPOR_CUSTOMIZATION* T4PVaporPreset(ITEM_INFO* item) {
	if (T4P_GETENV("T4P_DEBUG_NO_VAPOR"))
		return NULL;

	// The patch reads the OCB with `mov al, [item+0x2c]` and dispatches with signed
	// `cmp al, N`: low-byte values 0..14 select a preset of their own, 15..127 the last
	// block, "OCB 15". (A negative low byte indexes the stub's jump table backwards,
	// which is a crash in the original: no preset here.)
	int32_t ocb = (int8_t)item->trigger_flags;
	MOD_LEVEL_GFX_INFO* gfx_info = get_game_mod_level_gfx_info(gfCurrentLevel);
	MOD_LEVEL_VAPOR_CUSTOMIZATION* vapor = NULL;

	if (item->object_number == SMOKE_EMITTER_WHITE && ocb >= 0 && ocb <= 14) {
		vapor = &gfx_info->white_smoke_emitter_customization_for_OCB[ocb];
	} else if (item->object_number == SMOKE_EMITTER_BLACK && ocb >= 0 && ocb <= 14) {
		vapor = &gfx_info->black_smoke_emitter_customization_for_OCB[ocb];
	} else if (item->object_number != STEAM_EMITTER && ocb > 14) {
		vapor = T4PVaporPresetOcb15(item->object_number == SMOKE_EMITTER_BLACK);
	} else if (item->object_number == STEAM_EMITTER) {
		// The patch has ONE steam parameter block, taken regardless of OCB
		// (0x4c54d5 -> 0x4c5b20); the extractor replicates it across all entries.
		vapor = &gfx_info->steam_emitter_customization_for_OCB[0];
	}

	if (vapor && !vapor->present)
		vapor = NULL;

	// the presets are the parameters of FLEP's emitter hook: a game whose image
	// lacks it runs the stock emitter (Mists of Avalon, log 914)
	if (vapor && NGFlepExePatches()->image_loaded && !NGFlepExePatches()->extended_emitters)
		vapor = NULL;

	return vapor;
}

// FLEP "Enable extra smoke emitter flags" (stub 0x815D00, log 914), from the
// bytes. The stub runs in UpdateSparks right after the size is stored and
// before the fire / damage test, on EVERY particle: bit 11 and bit 12 are the
// stock SF_UNWATER and SF_ATTACHEDNODE, so an underwater explosion's particles
// take the horizontal half too (an attached particle's position is relative to
// its item, so it cannot meet Lara's bounds). Each half fires once: it clears
// its bit. `sar` on a 16-bit / 8-bit register: the count is taken mod 32 and
// anything past the width leaves the sign.
static bool T4PSparkTouchesLara(const SPARKS* sptr) {
	int32_t rad = sptr->Size << sptr->Scalar >> 1;

	return sptr->x + rad > DeadlyBounds[0] && sptr->x - rad < DeadlyBounds[1] &&
	       sptr->y + rad > DeadlyBounds[2] && sptr->y - rad < DeadlyBounds[3] &&
	       sptr->z + rad > DeadlyBounds[4] && sptr->z - rad < DeadlyBounds[5];
}

static int16_t T4PSparkBounce16(int16_t v, uint8_t shift) {
	shift &= 31;
	int16_t a = int16_t(v - int16_t(v >> (shift > 15 ? 15 : shift)));

	if (!a) {
		a = 1;
	}

	return int16_t(-a);
}

static int8_t T4PSparkBounce8(int8_t v, uint8_t shift) {
	shift &= 31;
	int8_t a = int8_t(v - int8_t(v >> (shift > 7 ? 7 : shift)));

	if (!a) {
		a = 1;
	}

	return int8_t(-a);
}

static void T4PSparkLaraBounce(SPARKS* sptr, int32_t index) {
	const NG_FLEP_EXE_PATCHES* flep = NGFlepExePatches();
	bool trace = T4P_GETENV("T4P_DEBUG_SPARK_BOUNCE") != NULL;

	if (sptr->Flags & SF_UNWATER && T4PSparkTouchesLara(sptr)) {
		int16_t xvel = sptr->Xvel, zvel = sptr->Zvel;

		sptr->Xvel = T4PSparkBounce16(sptr->Xvel, flep->spark_bounce_shift[0]);
		sptr->Xvel = int16_t(sptr->Xvel + (GetRandomControl() & 0x2FF));
		sptr->Zvel = T4PSparkBounce16(sptr->Zvel, flep->spark_bounce_shift[1]);
		sptr->Zvel = int16_t(sptr->Zvel + (GetRandomControl() & 0x2FF));
		sptr->Flags &= ~SF_UNWATER;

		if (trace) {
			fprintf(stderr, "SPARK_BOUNCE: gc=%d spark=%d horizontal xvel %d -> %d zvel %d -> %d flags=0x%04x\n", GlobalCounter, index, xvel,
			        sptr->Xvel, zvel, sptr->Zvel, (uint16_t)sptr->Flags);
		}
	}

	if (sptr->Flags & SF_ATTACHEDNODE && T4PSparkTouchesLara(sptr)) {
		int8_t maxyvel = sptr->MaxYvel;
		int16_t gravity = sptr->Gravity;

		sptr->MaxYvel = T4PSparkBounce8(sptr->MaxYvel, flep->spark_bounce_shift[2]);
		sptr->MaxYvel = int8_t(sptr->MaxYvel + (GetRandomControl() & 0x10));
		// the stub works on the low BYTE of the 16-bit Gravity and leaves the high one
		int8_t low = T4PSparkBounce8(int8_t(sptr->Gravity & 0xFF), flep->spark_bounce_shift[3]);
		low = int8_t(low + (GetRandomControl() & 0x10));
		sptr->Gravity = int16_t((sptr->Gravity & 0xFF00) | uint8_t(low));
		sptr->Flags &= ~SF_ATTACHEDNODE;

		if (trace) {
			fprintf(stderr, "SPARK_BOUNCE: gc=%d spark=%d vertical maxyvel %d -> %d gravity %d -> %d flags=0x%04x\n", GlobalCounter, index, maxyvel,
			        sptr->MaxYvel, gravity, sptr->Gravity, (uint16_t)sptr->Flags);
		}
	}
}

void ControlSmokeEmitter(int16_t item_number) {
	ITEM_INFO* item;
	SPARKS* sptr;
	PHD_3DPOS pos;
	int32_t size, dx, dz, normal;

	item = &items[item_number];
	normal = 0;

	// TEMP DEBUG (smoke repro): trace emitter control ticks (env value = sample rate).
	if (const char* dbg_smoke = T4P_GETENV("T4P_DEBUG_SMOKE")) {
		static int32_t dbg_cnt = 0;
		int32_t dbg_rate = atoi(dbg_smoke);
		if (dbg_rate < 1)
			dbg_rate = 60;
		if (++dbg_cnt % dbg_rate == 0) {
			fprintf(stderr, "SMOKE %d: obj=%d ocb=%d flags=%04x active=%d trigger_active=%d wibble=%d\n",
			        item_number, item->object_number, item->trigger_flags,
			        item->flags, item->active, TriggerActive(item), wibble & 0x1F);
			fflush(stderr);
		}
	}

	if (!TriggerActive(item))
		return;

	// T4Plus: FLEP vapor-machine preset for this emitter/OCB, or NULL for the stock
	// behaviour.  The preset does not replace this function - it substitutes the
	// immediates of the generic-smoke block below, exactly as the binary patch does
	// (see T4PVaporPreset).  The steam underwater-bubble and OCB&8 jet paths run
	// first and unpatched, in stock order.
	MOD_LEVEL_VAPOR_CUSTOMIZATION* vapor = T4PVaporPreset(item);

	if (item->object_number == STEAM_EMITTER && room[item->room_number].flags & ROOM_UNDERWATER) {
		if (item->item_flags[0] || !(GetRandomControl() & 0x1F) || item->trigger_flags == 1) {
			if (!(GetRandomControl() & 3) || item->item_flags[1]) {
				pos.x_pos = (GetRandomControl() & 0x3F) + item->pos.x_pos - 32;
				pos.y_pos = item->pos.y_pos - (GetRandomControl() & 0x1F) - 16;
				pos.z_pos = (GetRandomControl() & 0x3F) + item->pos.z_pos - 32;

				if (item->trigger_flags == 1) {
					CreateBubble(&pos, item->room_number, 15, 15);
				} else {
					CreateBubble(&pos, item->room_number, 8, 7);
				}

				if (item->item_flags[0]) {
					item->item_flags[0]--;

					if (!item->item_flags[0]) {
						item->item_flags[1] = 0;
					}
				}
			}
		} else if (!(GetRandomControl() & 0x1F)) {
			item->item_flags[0] = (GetRandomControl() & 3) + 4;
		}

		return;
	}

	if (item->object_number == STEAM_EMITTER && item->trigger_flags & 0x08) {
		if (item->item_flags[0]) {
			item->item_flags[0]--;

			if (!item->item_flags[0]) {
				item->item_flags[1] = (GetRandomControl() & 0x3F) + 30;
			}

			normal = 1;

			if (item->item_flags[2]) {
				item->item_flags[2] -= 256;
			}
		} else if (item->item_flags[2] < 4096) {
			item->item_flags[2] += 256;
		}

		if (item->item_flags[2]) {
			dx = lara_item->pos.x_pos - item->pos.x_pos;
			dz = lara_item->pos.z_pos - item->pos.z_pos;

			if (dx < -0x4000 || dx > 0x4000 || dz < -0x4000 || dz > 0x4000) {
				return;
			}

			sptr = &spark[GetFreeSpark()];
			sptr->On = 1;
			sptr->sR = 96;
			sptr->sG = 96;
			sptr->sB = 96;
			sptr->dR = 48;
			sptr->dG = 48;
			sptr->dB = 48;
			sptr->FadeToBlack = 6;
			sptr->ColFadeSpeed = (GetRandomControl() & 3) + 6;
			sptr->TransType = 2;
			sptr->Life = (GetRandomControl() & 7) + 16;
			sptr->sLife = sptr->Life;
			sptr->x = (GetRandomControl() & 0x3F) + item->pos.x_pos - 32;
			sptr->y = (GetRandomControl() & 0x3F) + item->pos.y_pos - 32;
			sptr->z = (GetRandomControl() & 0x3F) + item->pos.z_pos - 32;
			size = item->item_flags[2];

			if (item->item_flags[2] == 0x1000) {
				size = (GetRandomControl() & 0x7FF) + (BLOCK_SIZE * 2);
			}

			sptr->Xvel = (int16_t)((size * phd_sin(item->pos.y_rot - 0x8000)) >> W2V_SHIFT);
			sptr->Yvel = -16 - (GetRandomControl() & 0xF);
			sptr->Zvel = (int16_t)((size * phd_cos(item->pos.y_rot - 0x8000)) >> W2V_SHIFT);
			sptr->Friction = 4;
			sptr->Flags = SF_SCALE | SF_DEF | SF_ROTATE | SF_UNUSED2;

			if (!(GlobalCounter & 3)) {
				sptr->Flags = SF_SCALE | SF_DEF | SF_ROTATE | SF_UNUSED2 | SF_DAMAGE;
			}

			sptr->RotAng = GetRandomControl() & 0xFFF;

			if (GetRandomControl() & 1) {
				sptr->RotAdd = -8 - (GetRandomControl() & 7);
			} else {
				sptr->RotAdd = (GetRandomControl() & 7) + 8;
			}

			sptr->Scalar = 2;
			sptr->Gravity = -8 - (GetRandomControl() & 0xF);
			sptr->MaxYvel = -8 - (GetRandomControl() & 7);
			size = (GetRandomControl() & 0x1F) + 128;
			sptr->dSize = (uint8_t)size;
			sptr->sSize = sptr->dSize >> 1;
			sptr->Size = sptr->sSize;

			if (item->item_flags[1]) {
				item->item_flags[1]--;
			} else {
				item->item_flags[0] = item->trigger_flags >> 4;
			}
		}

		if (!normal) {
			return;
		}
	}

	// FLEP block 1 (0x8153e0) swaps the wibble-gate mask immediate at 0x436148 per OCB
	// for the white/black tables (the manifest's spawn_interval); its steam entry pushes
	// the stock 0xF, and the extra steam-only 0x1F gate is unpatched.
	int32_t spawn_mask = 0xF;
	if (vapor && item->object_number != STEAM_EMITTER)
		spawn_mask = (uint8_t)vapor->spawn_interval;

	if (!(wibble & spawn_mask) && (item->object_number != STEAM_EMITTER || !(wibble & 0x1F))) {
		dx = lara_item->pos.x_pos - item->pos.x_pos;
		dz = lara_item->pos.z_pos - item->pos.z_pos;

		if (dx < -0x4000 || dx > 0x4000 || dz < -0x4000 || dz > 0x4000) {
			return;
		}

		// TEMP DEBUG (smoke repro): confirm spark spawn.
		if (T4P_GETENV("T4P_DEBUG_SMOKE")) {
			fprintf(stderr, "SMOKE-SPAWN item=%d obj=%d ocb=%d vapor=%d at (%d,%d,%d)\n",
			        item_number, item->object_number, item->trigger_flags, vapor != NULL,
			        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
			fflush(stderr);
		}

		sptr = &spark[GetFreeSpark()];
		sptr->On = 1;

		if (vapor) {
			// FLEP block 2 (0x8154c0) writes the preset colors straight into the spark
			// (0x815b60..0x815b91).  The preset dwords are stored low-byte-first as
			// B,G,R,time, and the manifest loader keeps the extractor's byte-order
			// naming, so "start_color_r" is BLUE (channel order proven against
			// TriggerExplosionSparks' sR=255 write landing at spark+0x21).
			sptr->sR = vapor->start_color_b;
			sptr->sG = vapor->start_color_g;
			sptr->sB = vapor->start_color_r;
			sptr->dR = vapor->end_color_b;
			sptr->dG = vapor->end_color_g;
			sptr->dB = vapor->end_color_r;
		} else {
			sptr->sR = 0;
			sptr->sG = 0;
			sptr->sB = 0;

			// One end colour for all three emitters: the exe writes 0x40 to the
			// three bytes at 0x4361ca..0x4361d0 before it looks at the slot (the
			// black emitter differs only in its blend type, 0x4361f2). The 96
			// this had for SMOKE_EMITTER_BLACK was the decompilation's (log 809).
			sptr->dR = 64;
			sptr->dG = 64;
			sptr->dB = 64;
		}

		// end_time -> the FadeToBlack immediate (0x4361dd); start_time -> the
		// ColFadeSpeed base immediate (0x4361df).
		sptr->FadeToBlack = vapor ? (uint8_t)vapor->end_time : 16;
		sptr->ColFadeSpeed = (GetRandomControl() & 3) + (vapor ? (uint8_t)vapor->start_time : 8);

		// lifetime -> the Life base immediate (0x4361eb).  The patcher clamps it with a
		// SIGNED compare (`cmp ax, 0x75; jle`), so raw negative bytes - long lifetimes
		// 128..255 after the loader's +256 unwrap - pass through unclamped.
		int32_t life_base = 28;
		if (vapor) {
			life_base = (uint8_t)vapor->lifetime;
			if ((int8_t)life_base > 117)
				life_base = 117;
		}
		sptr->Life = (uint8_t)((GetRandomControl() & 7) + life_base);
		sptr->sLife = sptr->Life;

		if (vapor && !(item->object_number == SMOKE_EMITTER_BLACK && NGFlepExePatches()->emitter_black_blend_dead)) {
			// blending_mode -> the TransType immediate (black 0x4361fd, white 0x436203).
			// Every FLEP image compares the OCB with the black emitter's slot number
			// where it means the slot, so the black store never runs: black smoke keeps
			// the game's own 0x4361FA immediate (5, subtract) whatever its preset says.
			// The FlexiblePatcher plugin's copy of the patch is right (log 1025).
			sptr->TransType = (uint8_t)vapor->blending_mode;
		} else if (item->object_number == SMOKE_EMITTER_BLACK) {
			sptr->TransType = NGFlepExePatches()->smoke_black_transtype;   // 0x4361FA: 3, FLEP 5
		} else {
			sptr->TransType = 2;
		}

		sptr->x = (GetRandomControl() & 0x3F) + item->pos.x_pos - 32;
		sptr->y = (GetRandomControl() & 0x3F) + item->pos.y_pos - 32;
		sptr->z = (GetRandomControl() & 0x3F) + item->pos.z_pos - 32;

		if (vapor) {
			// horizontal_speed -> the two `sub eax, imm32` subtrahends at 0x436244 (X)
			// and 0x43626e (Z): the patcher bakes the jet vector (hspeed<<6, resolved
			// along the item's facing through rcossin_tbl exactly like phd_sin/phd_cos,
			// 0x815c0b..0x815c6d) into the immediates, keeping the stock &0xFF jitter
			// as cross-spread.  The y_rot - 0x8000 flip matches the classic steam jet.
			int32_t jet_x = ((vapor->horizontal_speed << 6) * phd_sin(item->pos.y_rot - 0x8000)) >> W2V_SHIFT;
			int32_t jet_z = ((vapor->horizontal_speed << 6) * phd_cos(item->pos.y_rot - 0x8000)) >> W2V_SHIFT;
			sptr->Xvel = (int16_t)((GetRandomControl() & 0xFF) - jet_x);
			sptr->Yvel = -16 - (GetRandomControl() & 0xF);
			sptr->Zvel = (int16_t)((GetRandomControl() & 0xFF) - jet_z);
			// horizontal_curve -> the Friction immediate at 0x43626c (the extractor's
			// field name is wrong - the patched site is `mov byte [spark+0x1b], imm8`).
			sptr->Friction = (uint8_t)vapor->horizontal_curve;
			// flags -> the two Flags immediates VERBATIM: the normal site 0x436276 gets
			// flags & 0xFEFF, the ROOM_OUTSIDE site 0x436297 gets flags unmasked.  This
			// includes SF_DAMAGE (0x400) - the damaging FLEP gas curtains hurt through
			// UpdateSparks' DeadlyBounds test, -2 HP per touching spark per frame.
			sptr->Flags = (uint16_t)vapor->flags & 0xFEFF;
			if (room[item->room_number].flags & ROOM_OUTSIDE) {
				sptr->Flags = (uint16_t)vapor->flags;
			}

			// test hook: OR bits into a preset's flags (no installed preset sets 0x800 / 0x1000, log 914)
			if (const char* extra = T4P_GETENV("T4P_DEBUG_VAPOR_FLAGS_OR")) {
				sptr->Flags |= (int16_t)strtol(extra, NULL, 0);
			}
		} else {
			sptr->Xvel = (GetRandomControl() & 0xFF) - 128;
			sptr->Yvel = -16 - (GetRandomControl() & 0xF);
			sptr->Zvel = (GetRandomControl() & 0xFF) - 128;
			sptr->Friction = 3;
			sptr->Flags = SF_SCALE | SF_DEF | SF_ROTATE | SF_UNUSED2;

			if (room[item->room_number].flags & ROOM_OUTSIDE) {
				sptr->Flags = SF_SCALE | SF_DEF | SF_ROTATE | SF_UNUSED2 | SF_OUTSIDE;
			}
		}

		sptr->RotAng = GetRandomControl() & 0xFFF;

		if (GetRandomControl() & 1) {
			// The negative branch's base (0x4362b7) is NOT patched - presets only
			// replace the positive branch's immediate at 0x4362c8 ("rotation").
			sptr->RotAdd = -8 - (GetRandomControl() & 7);
		} else {
			sptr->RotAdd = (int8_t)((GetRandomControl() & 7) + (vapor ? (uint8_t)vapor->rotation : 8));
		}

		// size_multiplier -> the Scalar immediate at 0x4362cf (it is the draw scalar,
		// not a size multiply).
		sptr->Scalar = vapor ? (uint8_t)vapor->size_multiplier : 2;
		// vertical_speed_1 -> the Gravity base, a full dword immediate at 0x4362d9;
		// vertical_speed_2 -> the MaxYvel base, a byte immediate at 0x4362eb.
		sptr->Gravity = (int16_t)((vapor ? vapor->vertical_speed_1 : -8) - (GetRandomControl() & 0xF));
		sptr->MaxYvel = (int8_t)((vapor ? (int8_t)(uint8_t)vapor->vertical_speed_2 : -8) - (GetRandomControl() & 7));
		// size lo/hi -> bytes 0/1 of the size-base imm32 at 0x4362fa; dSize keeps the
		// stock byte truncation of the full sum.
		size = (GetRandomControl() & 0x1F) +
		       (vapor ? (((uint8_t)vapor->size_variation_lower_byte) |
		                 ((uint8_t)vapor->size_variation_higher_byte << 8)) : 128);
		sptr->dSize = (uint8_t)size;
		sptr->sSize = (uint8_t)(size >> 2);
		sptr->Size = (uint8_t)(size >> 2);

		if (item->object_number == STEAM_EMITTER) {
			sptr->Gravity >>= 1;
			sptr->Yvel >>= 1;
			sptr->MaxYvel >>= 1;
			sptr->Life += 16;
			sptr->sLife += 16;
			sptr->dR = 32;
			sptr->dG = 32;
			sptr->dB = 32;
		}

		if (vapor) {
			// sprite_id -> Def = DEFAULT_SPRITES mesh base + id (patcher tail 0x815c76).
			// The stock path leaves Def untouched, faithfully - only presets set it.
			sptr->Def = (uint8_t)(objects[T4PlusGetDefaultSpritesSlotID()].mesh_index + (uint8_t)vapor->sprite_id);
		}
	}
}

void TriggerExplosionSmokeEnd(int32_t x, int32_t y, int32_t z, int32_t uw) {
	SPARKS* sptr;
	int32_t dx, dz;

	dx = lara_item->pos.x_pos - x;
	dz = lara_item->pos.z_pos - z;

	if (dx < -0x4000 || dx > 0x4000 || dz < -0x4000 || dz > 0x4000) {
		return;
	}

	sptr = &spark[GetFreeSpark()];
	sptr->On = 1;

	if (uw) {
		sptr->sR = 0;
		sptr->sG = 0;
		sptr->sB = 0;
		sptr->dR = 192;
		sptr->dG = 192;
		sptr->dB = 208;
	} else {
		sptr->sR = 144;   // the exe's colours (0x4348C4); upstream had 196 / 96 (log 1041)
		sptr->sG = 144;
		sptr->sB = 144;
		sptr->dR = 64;
		sptr->dG = 64;
		sptr->dB = 64;
	}

	sptr->ColFadeSpeed = 8;
	sptr->FadeToBlack = 64;
	sptr->Life = (GetRandomControl() & 0x1F) + 96;
	sptr->sLife = sptr->Life;

	if (uw) {
		sptr->TransType = 2;
	} else {
		sptr->TransType = NGFlepExePatches()->explosion_smoke_end_transtype;   // 0x4348F8: 3, FLEP 5
	}

	sptr->x = (GetRandomControl() & 0x1F) + x - (QUARTER_CLICK_SIZE / 4);
	sptr->y = (GetRandomControl() & 0x1F) + y - (QUARTER_CLICK_SIZE / 4);
	sptr->z = (GetRandomControl() & 0x1F) + z - (QUARTER_CLICK_SIZE / 4);
	sptr->Xvel = ((GetRandomControl() & 0xFFF) - (BLOCK_SIZE * 2)) >> 2;
	sptr->Yvel = (GetRandomControl() & 0xFF) - HALF_CLICK_SIZE;
	sptr->Zvel = ((GetRandomControl() & 0xFFF) - (BLOCK_SIZE * 2)) >> 2;

	if (uw) {
		sptr->Friction = 20;
		sptr->Yvel >>= 4;
		sptr->y += (QUARTER_CLICK_SIZE / 2);
	} else {
		sptr->Friction = 6;
	}

	sptr->Flags = SF_SCALE | SF_DEF | SF_ROTATE | SF_UNUSED2;
	sptr->RotAng = GetRandomControl() & 0xFFF;

	if (GetRandomControl() & 1) {
		sptr->RotAdd = -16 - (GetRandomControl() & 0xF);
	} else {
		sptr->RotAdd = (GetRandomControl() & 0xF) + 16;
	}

	sptr->Scalar = 3;

	if (uw) {
		sptr->MaxYvel = 0;
		sptr->Gravity = 0;
	} else {
		sptr->Gravity = -3 - (GetRandomControl() & 3);
		sptr->MaxYvel = -4 - (GetRandomControl() & 3);
	}

	sptr->dSize = (GetRandomControl() & 0x1F) + 128;
	sptr->sSize = sptr->dSize >> 2;
	sptr->Size = sptr->sSize;
}

void TriggerExplosionSmoke(int32_t x, int32_t y, int32_t z, int32_t uw) {
	SPARKS* sptr;
	int32_t dx, dz;

	dx = lara_item->pos.x_pos - x;
	dz = lara_item->pos.z_pos - z;

	if (dx < -0x4000 || dx > 0x4000 || dz < -0x4000 || dz > 0x4000) {
		return;
	}

	sptr = &spark[GetFreeSpark()];
	sptr->On = 1;

	// The exe (0x434A74): one pair of colours, in water and out of it. Upstream made
	// the smoke out of water brighter (196 / 128; log 1041).
	sptr->sR = 144;
	sptr->sG = 144;
	sptr->sB = 144;
	sptr->dR = 64;
	sptr->dG = 64;
	sptr->dB = 64;

	sptr->ColFadeSpeed = 2;
	sptr->FadeToBlack = 8;
	sptr->TransType = NGFlepExePatches()->explosion_smoke_transtype;   // 0x434AA4: 3, FLEP 5
	sptr->Life = (GetRandomControl() & 3) + 10;
	sptr->sLife = sptr->Life;
	sptr->x = (GetRandomControl() & 0x1FF) + x - CLICK_SIZE;
	sptr->y = (GetRandomControl() & 0x1FF) + y - CLICK_SIZE;
	sptr->z = (GetRandomControl() & 0x1FF) + z - CLICK_SIZE;
	sptr->Xvel = ((GetRandomControl() & 0xFFF) - (BLOCK_SIZE * 2)) >> 2;
	sptr->Yvel = (GetRandomControl() & 0xFF) - HALF_CLICK_SIZE;
	sptr->Zvel = ((GetRandomControl() & 0xFFF) - (BLOCK_SIZE * 2)) >> 2;

	if (uw) {
		sptr->Friction = 2;
	} else {
		sptr->Friction = 6;
	}

	sptr->Flags = SF_SCALE | SF_DEF | SF_ROTATE | SF_UNUSED2;
	sptr->RotAng = GetRandomControl() & 0xFFF;
	sptr->Scalar = 1;
	sptr->RotAdd = (GetRandomControl() & 0xF) + 16;
	sptr->Gravity = -3 - (GetRandomControl() & 3);
	sptr->MaxYvel = -4 - (GetRandomControl() & 3);
	sptr->dSize = (GetRandomControl() & 0x1F) + 128;
	sptr->sSize = sptr->dSize >> 2;
	sptr->Size = sptr->sSize;
	GetRandomControl();	//cool
}

void TriggerFlareSparks(int32_t x, int32_t y, int32_t z, int32_t xvel, int32_t yvel, int32_t zvel, int32_t smoke) {
	SPARKS* sptr;
	SPARKS* smokeSpark;
	int32_t dx, dz, rnd;

	dx = lara_item->pos.x_pos - x;
	dz = lara_item->pos.z_pos - z;

	if (dx < -0x4000 || dx > 0x4000 || dz < -0x4000 || dz > 0x4000) {
		return;
	}

	rnd = GetRandomDraw();
	sptr = &spark[GetFreeSpark()];
	sptr->On = 1;
	sptr->dR = -1;
	sptr->dG = (rnd & 0x7F) + 64;
	sptr->dB = -64 - sptr->dG;
	sptr->sR = -1;
	sptr->sG = -1;
	sptr->sB = -1;
	sptr->Life = 10;
	sptr->sLife = 10;
	sptr->ColFadeSpeed = 3;
	sptr->FadeToBlack = 5;
	sptr->x = (rnd & 7) + x - 3;
	sptr->y = ((rnd >> 3) & 7) + y - 3;
	sptr->z = ((rnd >> 6) & 7) + z - 3;
	sptr->Xvel = int16_t(((rnd >> 2) & 0xFF) + xvel - 128);
	sptr->Yvel = int16_t(((rnd >> 4) & 0xFF) + yvel - 128);
	sptr->Zvel = int16_t(((rnd >> 6) & 0xFF) + zvel - 128);
	sptr->TransType = 2;
	sptr->Friction = 34;
	sptr->Scalar = 1;
	sptr->Flags = SF_SCALE;
	sptr->sSize = ((rnd >> 9) & 3) + 4;
	sptr->Size = sptr->sSize;
	sptr->dSize = ((rnd >> 12) & 1) + 1;
	sptr->MaxYvel = 0;
	sptr->Gravity = 0;

	if (smoke) {
		rnd = GetRandomDraw();
		smokeSpark = &spark[GetFreeSpark()];
		smokeSpark->On = 1;
		smokeSpark->sR = sptr->dR >> 1;
		smokeSpark->sG = sptr->dG >> 1;
		smokeSpark->sB = sptr->dB >> 1;
		smokeSpark->dR = 32;
		smokeSpark->dG = 32;
		smokeSpark->dB = 32;
		smokeSpark->FadeToBlack = 4;
		smokeSpark->TransType = 2;
		smokeSpark->ColFadeSpeed = (rnd & 3) + 8;
		smokeSpark->Life = ((rnd >> 3) & 7) + 13;
		smokeSpark->sLife = smokeSpark->Life;
		smokeSpark->Friction = 4;
		smokeSpark->x = x + (xvel >> 5);
		smokeSpark->y = y + (yvel >> 5);
		smokeSpark->z = z + (zvel >> 5);
		smokeSpark->Xvel = int16_t((rnd & 0x3F) + xvel - 32);
		smokeSpark->Yvel = (int16_t)yvel;
		smokeSpark->Zvel = int16_t(((rnd >> 6) & 0x3F) + zvel - 32);

		if (rnd & 1) {
			smokeSpark->Flags = SF_SCALE | SF_DEF | SF_ROTATE | SF_UNUSED2;
			smokeSpark->RotAng = int16_t(rnd >> 3);

			if (rnd & 2) {
				smokeSpark->RotAdd = -16 - (rnd & 0xF);
			} else {
				smokeSpark->RotAdd = (rnd & 0xF) + 16;
			}
		} else {
			smokeSpark->Flags = SF_SCALE | SF_DEF | SF_UNUSED2;
		}

		smokeSpark->Gravity = -8 - ((rnd >> 3) & 3);
		smokeSpark->Scalar = 2;
		smokeSpark->MaxYvel = -4 - ((rnd >> 6) & 3);
		smokeSpark->dSize = ((rnd >> 8) & 0xF) + 24;
		smokeSpark->sSize = smokeSpark->dSize >> 3;
		smokeSpark->Size = smokeSpark->dSize >> 3;
	}
}

void TriggerDynamic(int32_t x, int32_t y, int32_t z, int32_t falloff, int32_t r, int32_t g, int32_t b) {
	DYNAMIC* dl;

	if (number_dynamics == MAX_DYNAMICS || !falloff) {
		// T4P_DEBUG_DYNLIGHT - the pool filling up is silent and its only
		// symptom is "a light that should be there is not", so say so once per
		// frame with the count. The flare is triggered late in the frame, so it
		// is always the first thing to lose.
		if (number_dynamics == MAX_DYNAMICS && T4P_GETENV("T4P_DEBUG_DYNLIGHT")) {
			static uint32_t last_gc = 0xffffffff;
			static int32_t dropped = 0;
			if ((uint32_t)GlobalCounter != last_gc) {
				if (dropped) {
					fprintf(stderr, "DYNFULL: gc=%u pool full (%d), dropped %d light(s)\n",
					        last_gc, MAX_DYNAMICS, dropped);
					fflush(stderr);
				}
				last_gc = (uint32_t)GlobalCounter;
				dropped = 0;
			}
			dropped++;
		}
		return;
	}

	dl = &dynamics[number_dynamics];
	dl->on = 1;
	dl->x = x;
	dl->y = y;
	dl->z = z;
	dl->falloff = uint16_t(falloff << 8);

	if (falloff < 8) {
		dl->r = uint8_t((r * falloff) >> 3);
		dl->g = uint8_t((g * falloff) >> 3);
		dl->b = uint8_t((b * falloff) >> 3);
	} else {
		dl->r = (uint8_t)r;
		dl->g = (uint8_t)g;
		dl->b = (uint8_t)b;
	}

	dl->FalloffScale = 0x200000 / (falloff << 8);
	number_dynamics++;
}

void ClearDynamics() {
	number_dynamics = 0;

	for (int32_t i = 0; i < MAX_DYNAMICS; i++) {
		dynamics[i].on = 0;
	}
}

void ControlEnemyMissile(int16_t fx_number) {
	FX_INFO* fx;
	FLOOR_INFO* floor;
	int32_t speed, ox, oy, oz, h, c;
	int16_t room_number, max_speed, max_turn;
	int16_t angles[2];

	fx = &effects[fx_number];
	phd_GetVectorAngles(lara_item->pos.x_pos - fx->pos.x_pos, lara_item->pos.y_pos - fx->pos.y_pos - 256, lara_item->pos.z_pos - fx->pos.z_pos, angles);

	// TRNG's frogman harpoon, case 7 of TRNG's copy of this routine (Shadow of
	// Darkness DLL 1.3.0.7 0x10014be3, log 1061): it steers at 0x50, flies at half
	// speed through a water room, and costs Lara the Enemy= damage of slot 490
	// (120 without one) unless her burn bit is set - TRNG's protection (flipeffect
	// 91) works through that bit. It shatters like the others and makes no flame
	// and no shockwave.
	const bool harpoon = fx->flag1 == NG_MISSILE_FROGMAN_HARPOON;
	const bool harpoon_in_water = harpoon && (room[fx->room_number].flags & ROOM_UNDERWATER);

	if (fx->flag1 == 1) {
		max_turn = HALF_BLOCK_SIZE;
		max_speed = CLICK_SIZE;
	} else if (fx->flag1 == 6) {
		if (fx->counter) {
			fx->counter--;
		}

		// The MUTANT's missile steers at a THIRD of the others' rate: tomb4.exe
		// 0x436477 `mov [esp+10h],100h` (default 0x436481: 300h), kept by TRNG's
		// replacement of this routine (Requiem DLL 0x10013c1c). The decomp had
		// 0x300 here, which turned every volley into a heat-seeker that
		// followed Lara round corners (log 660).
		max_turn = CLICK_SIZE;
		max_speed = HALF_CLICK_SIZE + QUARTER_CLICK_SIZE;
	} else if (harpoon) {
		max_turn = 0x50;
		max_speed = HALF_CLICK_SIZE + QUARTER_CLICK_SIZE;
	} else {
		max_turn = HALF_BLOCK_SIZE + CLICK_SIZE;
		max_speed = HALF_CLICK_SIZE + QUARTER_CLICK_SIZE;
	}

	if (fx->speed < max_speed) {
		if (fx->flag1 == 6) {
			fx->speed++;
		} else {
			fx->speed += 3;
		}

		oy = (uint16_t)angles[0] - (uint16_t)fx->pos.y_rot;

		if (abs(oy) > 0x8000) {
			oy = (uint16_t)fx->pos.y_rot - (uint16_t)angles[0];
		}

		ox = (uint16_t)angles[1] - (uint16_t)fx->pos.x_rot;

		// Transcribed quirk: the wrap branch subtracts the YAW target, not the
		// pitch one (tomb4.exe 0x4364F9 `sub ebx,ebp`, EBP = angles[0]; the same
		// in TRNG's replacement, Requiem DLL 0x10013cae). It fires whenever the
		// missile's pitch and the pitch to Lara straddle level, and the result
		// is then clamped to max_turn.
		if (abs(ox) > 0x8000) {
			ox = (uint16_t)fx->pos.x_rot - (uint16_t)angles[0];
		}

		oy >>= 3;
		ox >>= 3;

		if (oy > max_turn) {
			oy = max_turn;
		} else if (oy < -max_turn) {
			oy = -max_turn;
		}

		if (ox > max_turn) {
			ox = max_turn;
		} else if (ox < -max_turn) {
			ox = -max_turn;
		}

		fx->pos.x_rot += (int16_t)ox;

		if (fx->flag1 != 4 && (fx->flag1 != 6 || !fx->counter)) {
			fx->pos.y_rot += (int16_t)oy;
		}
	}

	const int32_t move_speed = harpoon_in_water ? (uint16_t)fx->speed >> 1 : fx->speed;
	fx->pos.z_rot += move_speed << 4;

	if (fx->flag1 == 6) {
		fx->pos.z_rot += move_speed << 4;
	}

	ox = fx->pos.x_pos;
	oy = fx->pos.y_pos;
	oz = fx->pos.z_pos;
	speed = move_speed * phd_cos(fx->pos.x_rot) >> W2V_SHIFT;
	fx->pos.x_pos += speed * phd_sin(fx->pos.y_rot) >> W2V_SHIFT;
	fx->pos.y_pos += move_speed * phd_sin(-fx->pos.x_rot) >> W2V_SHIFT;
	fx->pos.z_pos += speed * phd_cos(fx->pos.y_rot) >> W2V_SHIFT;
	room_number = fx->room_number;
	floor = GetFloor(fx->pos.x_pos, fx->pos.y_pos, fx->pos.z_pos, &room_number);
	h = GetHeight(floor, fx->pos.x_pos, fx->pos.y_pos, fx->pos.z_pos);
	c = GetCeiling(floor, fx->pos.x_pos, fx->pos.y_pos, fx->pos.z_pos);

	if (fx->pos.y_pos >= h || fx->pos.y_pos <= c) {
		fx->pos.x_pos = ox;
		fx->pos.y_pos = oy;
		fx->pos.z_pos = oz;

		if (fx->flag1 != 6) {
			ExplodeFX(fx, 0, -32);
		}

		if (fx->flag1 == 1) {
			TriggerShockwave((PHD_VECTOR*)&fx->pos, 0xA00020, 64, 0x18008040, (((~room[fx->room_number].flags & 0xFF) >> 4) & 2) << 16);	//decipher me
			TriggerExplosionSparks(ox, oy, oz, 3, -2, 2, fx->room_number);
		} else if (fx->flag1 == 0) {
			TriggerShockwave((PHD_VECTOR*)&fx->pos, 0xA00020, 64, 0x10008040, 0);
		} else if (fx->flag1 == 3 || fx->flag1 == 4) {
			TriggerShockwave((PHD_VECTOR*)&fx->pos, 0xA00020, 64, 0x10004080, 0);
		} else if (fx->flag1 == 5) {
			TriggerShockwave((PHD_VECTOR*)&fx->pos, 0xA00020, 64, 0x10806000, 0);
		} else if (fx->flag1 == 2) {
			TriggerShockwave((PHD_VECTOR*)&fx->pos, 0xA00020, 64, 0x10808000, 0);
		} else if (fx->flag1 == 6) {
			TriggerExplosionSparks(ox, oy, oz, 3, -2, 0, fx->room_number);
			TriggerShockwave((PHD_VECTOR*)&fx->pos, 0xF00030, 64, 0x18806000, 0x20000);
			fx->pos.y_pos -= HALF_CLICK_SIZE;
			TriggerShockwave((PHD_VECTOR*)&fx->pos, 0xF00030, 48, 0x10807000, 0x20000);
			fx->pos.y_pos += CLICK_SIZE;
			TriggerShockwave((PHD_VECTOR*)&fx->pos, 0xF00030, 48, 0x10807000, 0x20000);
		}

		KillEffect(fx_number);
		return;
	}

	if (ItemNearLara(&fx->pos, 200)) {
		lara_item->hit_status = 1;

		if (fx->flag1 != 6) {
			ExplodeFX(fx, 0, -32);
		}

		if (harpoon && !lara.burn) {
			lara_item->hit_points -= get_game_mod_level_object_customization_for_slot(gfCurrentLevel, FROG_MAN_HARPOON)->damage_1;
		}

		if (harpoon && T4P_GETENV("T4P_DEBUG_FROGMAN")) {
			fprintf(stderr, "FROGMAN: gc=%u harpoon fx=%d hit Lara, burn=%d, her hp now %d\n", (uint32_t)GlobalCounter,
			        (int32_t)fx_number, (int32_t)lara.burn, (int32_t)lara_item->hit_points);
			fflush(stderr);
		}

		KillEffect(fx_number);

		if (fx->flag1 == 1) {
			TriggerShockwave((PHD_VECTOR*)&fx->pos, 0xF00030, 64, 0x18008040, 0);
			TriggerExplosionSparks(ox, oy, oz, 3, -2, 2, fx->room_number);
			LaraBurn();
			lara.BurnGreen = 1;
		} else if (fx->flag1 == 0) {
			TriggerShockwave((PHD_VECTOR*)&fx->pos, 0x580018, 48, 0x10008040, (((~room[fx->room_number].flags & 0xFF) >> 4) & 2) << 16);
		} else if (fx->flag1 == 3 || fx->flag1 == 4) {
			TriggerShockwave((PHD_VECTOR*)&fx->pos, 0xA00020, 64, 0x10004080, 0x10000);
		} else if (fx->flag1 == 5) {
			TriggerShockwave((PHD_VECTOR*)&fx->pos, 0xA00020, 64, 0x10806000, 0x20000);
		} else if (fx->flag1 == 2) {
			TriggerShockwave((PHD_VECTOR*)&fx->pos, 0xA00020, 64, 0x10808000, 0x20000);
		} else if (fx->flag1 == 6) {
			TriggerExplosionSparks(ox, oy, oz, 3, -2, 0, fx->room_number);
			TriggerShockwave((PHD_VECTOR*)&fx->pos, 0xF00030, 64, 0x18806000, 0);
			fx->pos.y_pos -= HALF_CLICK_SIZE;
			TriggerShockwave((PHD_VECTOR*)&fx->pos, 0xF00030, 48, 0x10807000, 0);
			fx->pos.y_pos += CLICK_SIZE;
			TriggerShockwave((PHD_VECTOR*)&fx->pos, 0xF00030, 48, 0x10807000, 0);
			LaraBurn();
		}
	} else {
		if (room_number != fx->room_number) {
			EffectNewRoom(fx_number, room_number);
		}

		ox -= fx->pos.x_pos;
		oy -= fx->pos.y_pos;
		oz -= fx->pos.z_pos;

		if (wibble & 4 || fx->flag1 == 1 || fx->flag1 == 5 || fx->flag1 == 2) {
			if (fx->flag1 == 0) {
				TriggerSethMissileFlame(fx_number, ox << 4, oy << 4, oz << 4);
			} else if (fx->flag1 == 1) {
				TriggerSethMissileFlame(fx_number, ox << 5, oy << 5, oz << 5);
			} else if (fx->flag1 == 3 || fx->flag1 == 4 || fx->flag1 == 5) {
				TriggerDemigodMissileFlame(fx_number, ox << 4, oy << 4, oz << 4);
			} else if (fx->flag1 == 2) {
				TriggerHarpyMissileFlame(fx_number, ox << 4, oy << 4, oz << 4);
			} else if (fx->flag1 == 6) {
				TriggerCrocgodMissileFlame(fx_number, ox << 4, oy << 4, oz << 4);
			}
		}
	}
}

// Returns the ripple it set up, as the exe's does (0x4355D0) - TRNG's kayak clears
// `init` on the one it gets. With the table full the exe returns a pointer one
// past the end; here that is NULL.
RIPPLE_STRUCT* SetupRipple(int32_t x, int32_t y, int32_t z, int32_t size, int32_t flags) {
	RIPPLE_STRUCT* ripple;
	int32_t num;

	num = 0;

	while (ripples[num].flags & 1) {
		num++;

		if (num >= MAX_RIPPLES) {
			return nullptr;
		}
	}

	ripple = &ripples[num];
	ripple->flags = (int8_t)flags | 1;
	ripple->size = (uint8_t)size;
	ripple->life = (GetRandomControl() & 0xF) + 48;
	ripple->init = 1;
	ripple->x = x;
	ripple->y = y;
	ripple->z = z;

	if (flags & 0x40) {
		ripple->x += (GetRandomControl() & 0x7F) - 64;
		ripple->z += (GetRandomControl() & 0x7F) - 64;
	}

	return ripple;
}

void TriggerUnderwaterBlood(int32_t x, int32_t y, int32_t z, int32_t size) {
	RIPPLE_STRUCT* ripple;
	int32_t n;

	ripple = ripples;
	n = 0;

	while (ripple->flags & 1) {
		ripple++;
		n++;

		if (n >= MAX_RIPPLES) {
			return;
		}
	}

	ripple->flags = 49;
	ripple->init = 1;
	ripple->life = (GetRandomControl() & 7) - 16;
	ripple->size = (uint8_t)size;
	ripple->x = x + (GetRandomControl() & 0x3F) - 32;
	ripple->y = y;
	ripple->z = z + (GetRandomControl() & 0x3F) - 32;
}

void TriggerWaterfallMist(int32_t x, int32_t y, int32_t z, int32_t ang) {
	SPARKS* sptr;
	int32_t offsets[4];
	int32_t ang2, ps, pc, rad;
	int16_t vs, vc;

	offsets[0] = 576;
	offsets[1] = 203;
	offsets[2] = -203;
	offsets[3] = -576;
	ang2 = (ang + BLOCK_SIZE) & 0xFFF;
	// The table holds 4096 sine / cosine PAIRS, and `lea edx, [eax*4 + 4B34D0h]` counts bytes: a step
	// of the angle is two shorts. The decomp stepped four, so the mist lay along twice the angle - and
	// for half the circle past the end of the table (log 1054).
	ang &= 0xFFF;
	ps = rcossin_tbl[ang2 << 1];
	pc = rcossin_tbl[(ang2 << 1) + 1];
	vs = rcossin_tbl[ang << 1];
	vc = rcossin_tbl[(ang << 1) + 1];

	for (int32_t i = 0; i < NGFlepExePatches()->mist_amount; i++) {
		sptr = &spark[GetFreeSpark()];
		sptr->On = 1;
		// The waterfall mist's Customizer constants (log 745): 128 / 192, 12, 4.
		sptr->sR = NGFlepExePatches()->mist_colour_core[0];
		sptr->sG = NGFlepExePatches()->mist_colour_core[1];
		sptr->sB = NGFlepExePatches()->mist_colour_core[2];
		sptr->dR = NGFlepExePatches()->mist_colour_main[0];
		sptr->dG = NGFlepExePatches()->mist_colour_main[1];
		sptr->dB = NGFlepExePatches()->mist_colour_main[2];
		sptr->ColFadeSpeed = 2;
		sptr->FadeToBlack = 4;
		sptr->TransType = 2;
		sptr->Life = (GetRandomControl() & 3) + NGFlepExePatches()->mist_life;   // 6 (0x435765, log 784)
		sptr->sLife = sptr->Life;
		rad = (GetRandomControl() & 0x1F) + offsets[i] - 16;
		sptr->x = ((rad * ps) >> 12) + x + (GetRandomControl() & 0xF) - 8;
		sptr->y = (GetRandomControl() & 0xF) + y - 8;
		sptr->z = ((rad * pc) >> 12) + z + (GetRandomControl() & 0xF) - 8;
		sptr->Xvel = vs >> 12;
		sptr->Yvel = 0;
		sptr->Zvel = vc >> 12;
		sptr->Friction = 3;
		if (GetRandomControl() & 1) {
			sptr->Flags = SF_SCALE | SF_DEF | SF_ROTATE | SF_UNUSED2;
			sptr->RotAng = GetRandomControl() & 0xFFF;

			if (GetRandomControl() & 1) {
				sptr->RotAdd = -16 - (GetRandomControl() & 0xF);
			} else {
				sptr->RotAdd = (GetRandomControl() & 0xF) + 16;
			}
		} else {
			sptr->Flags = SF_SCALE | SF_DEF | SF_UNUSED2;
		}

		sptr->Scalar = 6;
		sptr->Gravity = 0;
		sptr->MaxYvel = 0;
		sptr->dSize = (GetRandomControl() & 7) + NGFlepExePatches()->mist_size;
		sptr->sSize = sptr->dSize >> 1;
		sptr->Size = sptr->dSize >> 1;
	}
}

// TRNG AddEffect=ADD_MIST. Faithful to Tomb_NextGeneration.dll (executor
// @0x1004B4B3, worker @0x10060771): spawns `count` sparks total - ONE per "mist
// ball", NOT `count` calls to a 4-spark ring - along a line oriented by the
// object facing, coloured from the MIST_COL table (spark start = table value,
// end = start+0x40 saturated), sized from `size` (dSize = (rand&7)+size, fixed
// Scalar 6) and lived from `persistence` (Life = (rand&3)+persistence). This is
// the same spark template as TriggerWaterfallMist, which is exactly
// ADD_MIST(count=4, size=12, colour WHITE, persistence=6). Blend/velocity/decay
// fields are identical. The per-count offset table and the half-brightness
// colour table are both transcribed from the DLL.
//
// TriggerMistRGB is the DLL's worker itself (0x10060771 in 1.3.0.7, 0x1004cd0e in
// CC2's 1.2.2.6, the same code): `count` 1..4, the start colour as given, the end
// colour each channel + 0x40 saturated. TRNG's mist emitter by OCB (log 1062) hands
// it a colour of its own table; TriggerAddMist resolves its MIST_COL index first.
void TriggerMistRGB(int32_t x, int32_t y, int32_t z, int32_t ang, int32_t count, int32_t size, uint8_t r, uint8_t g, uint8_t b, int32_t persistence) {
	static const int16_t offset_table[4][4] = {
		{ 0, 0, 0, 0 },            // count 1: single ball at the attach point
		{ 186, -186, 0, 0 },      // count 2: +-0xBA
		{ 372, 0, -372, 0 },      // count 3: +-0x174, 0
		// count 4: the DLL's order, 0x240, 0xCB, -0xCB, -0x240 (== TriggerWaterfallMist).
		// Until log 1062 the port had 203, -203, 576, -576: the same four places, each
		// spark drawing another ball's random numbers.
		{ 576, 203, -203, -576 },
	};
	if (count < 1) count = 1;
	if (count > 4) count = 4;
	const uint8_t dr = (r + 0x40 > 255) ? 255 : (uint8_t)(r + 0x40);
	const uint8_t dg = (g + 0x40 > 255) ? 255 : (uint8_t)(g + 0x40);
	const uint8_t db = (b + 0x40 > 255) ? 255 : (uint8_t)(b + 0x40);
	int32_t ang2 = (ang + BLOCK_SIZE) & 0xFFF;
	ang &= 0xFFF;
	int16_t ps = rcossin_tbl[ang2 << 1];   // pairs: see TriggerWaterfallMist (the DLL's 0x100607FA reads the same bytes)
	int16_t pc = rcossin_tbl[(ang2 << 1) + 1];
	int16_t vs = rcossin_tbl[ang << 1];
	int16_t vc = rcossin_tbl[(ang << 1) + 1];
	const int16_t *offsets = offset_table[count - 1];

	for (int32_t i = 0; i < count; i++) {
		SPARKS *sptr = &spark[GetFreeSpark()];
		sptr->On = 1;
		sptr->sR = r;
		sptr->sG = g;
		sptr->sB = b;
		sptr->dR = dr;
		sptr->dG = dg;
		sptr->dB = db;
		sptr->ColFadeSpeed = 2;
		sptr->FadeToBlack = 4;
		sptr->TransType = 2;
		sptr->Life = (GetRandomControl() & 3) + persistence;
		sptr->sLife = sptr->Life;
		int32_t rad = (GetRandomControl() & 0x1F) + offsets[i] - 16;
		// SPARKS x/y/z are int32 WORLD coords - no int16 cast (that truncated a
		// pickup at x=69120 down to 3584, spawning every spark in another room).
		sptr->x = ((rad * ps) >> 12) + x + (GetRandomControl() & 0xF) - 8;
		sptr->y = (GetRandomControl() & 0xF) + y - 8;
		sptr->z = ((rad * pc) >> 12) + z + (GetRandomControl() & 0xF) - 8;
		sptr->Xvel = vs >> 12;
		sptr->Yvel = 0;
		sptr->Zvel = vc >> 12;
		sptr->Friction = 3;
		if (GetRandomControl() & 1) {
			sptr->Flags = SF_SCALE | SF_DEF | SF_ROTATE | SF_UNUSED2;
			sptr->RotAng = GetRandomControl() & 0xFFF;
			if (GetRandomControl() & 1) {
				sptr->RotAdd = -16 - (GetRandomControl() & 0xF);
			} else {
				sptr->RotAdd = (GetRandomControl() & 0xF) + 16;
			}
		} else {
			sptr->Flags = SF_SCALE | SF_DEF | SF_UNUSED2;
		}
		sptr->Scalar = 6;
		sptr->Gravity = 0;
		sptr->MaxYvel = 0;
		sptr->dSize = (uint8_t)((GetRandomControl() & 7) + size);
		sptr->sSize = sptr->dSize >> 1;
		sptr->Size = sptr->dSize >> 1;
	}
}

void TriggerAddMist(int32_t x, int32_t y, int32_t z, int32_t ang, int32_t count, int32_t size, int32_t color_idx, int32_t persistence) {
	// MIST_COL table B (half brightness), DLL VA 0x1015CE28. Spark START colour;
	// END colour is each channel + 0x40, saturating at 0xFF.
	static const uint8_t mist_start[8][3] = {
		{ 128, 128, 128 }, // 0 WHITE
		{ 128, 0,   0   }, // 1 RED
		{ 0,   128, 0   }, // 2 GREEN
		{ 0,   0,   128 }, // 3 BLUE
		{ 128, 128, 0   }, // 4 YELLOW
		{ 0,   128, 128 }, // 5 AZURE (blue-green)
		{ 128, 0,   128 }, // 6 PURPLE
		{ 128, 128, 128 }, // 7 undefined in the DLL - default to white rather than its garbage read
	};
	if (count < 1) count = 1;
	if (count > 4) count = 4;
	if (size < 1) size = 1;          // a 0 size collapses the sprite; the DLL's IGNORE default is 5, and 1 is the floor
	if (persistence < 1) persistence = 6;
	const uint8_t *c = mist_start[color_idx & 7];
	TriggerMistRGB(x, y, z, ang, count, size, c[0], c[1], c[2], persistence);
}

void TriggerDartSmoke(int32_t x, int32_t y, int32_t z, int32_t xv, int32_t zv, int32_t hit) {
	SPARKS* sptr;
	int32_t dx, dz, rand;

	dx = lara_item->pos.x_pos - x;
	dz = lara_item->pos.z_pos - z;

	if (dx < -0x4000 || dx > 0x4000 || dz < -0x4000 || dz > 0x4000) {
		return;
	}

	sptr = &spark[GetFreeSpark()];
	sptr->On = 1;
	sptr->sR = 16;
	sptr->sG = 8;
	sptr->sB = 4;
	sptr->dR = 64;
	sptr->dG = 48;
	sptr->dB = 32;
	sptr->ColFadeSpeed = 8;
	sptr->FadeToBlack = 4;
	sptr->Life = (GetRandomControl() & 3) + 32;
	sptr->sLife = sptr->Life;
	sptr->TransType = 2;
	sptr->x = (GetRandomControl() & 0x1F) + x - 16;
	sptr->y = (GetRandomControl() & 0x1F) + y - 16;
	sptr->z = (GetRandomControl() & 0x1F) + z - 16;

	if (hit) {
		sptr->Xvel = int16_t((GetRandomControl() & 0xFF) - xv - 128);
		sptr->Yvel = -4 - (GetRandomControl() & 3);
		sptr->Zvel = int16_t((GetRandomControl() & 0xFF) - zv - 128);
	} else {
		if (xv) {
			sptr->Xvel = (int16_t)-xv;
		} else {
			sptr->Xvel = (GetRandomControl() & 0xFF) - 128;
		}

		sptr->Yvel = -4 - (GetRandomControl() & 3);

		if (zv) {
			sptr->Zvel = (int16_t)-zv;
		} else {
			sptr->Zvel = (GetRandomControl() & 0xFF) - 128;
		}
	}

	sptr->Friction = 3;

	if (GetRandomControl() & 1) {
		sptr->Flags = SF_ROTATE | SF_DEF | SF_SCALE | SF_UNUSED2;
		sptr->RotAng = GetRandomControl() & 0xFFF;

		if (GetRandomControl() & 1) {
			sptr->RotAdd = -16 - (GetRandomControl() & 0xF);
		} else {
			sptr->RotAdd = (GetRandomControl() & 0xF) + 16;
		}
	} else {
		sptr->Flags = SF_DEF | SF_SCALE | SF_UNUSED2;
	}

	sptr->Scalar = 1;
	rand = (GetRandomControl() & 0x3F) + 72;

	if (hit) {
		sptr->MaxYvel = 0;
		sptr->Gravity = 0;
		sptr->Size = uint8_t(rand >> 3);
		sptr->sSize = sptr->Size;
		sptr->dSize = uint8_t(rand >> 1);
	} else {
		sptr->MaxYvel = -4 - (GetRandomControl() & 3);
		sptr->Gravity = -4 - (GetRandomControl() & 3);
		sptr->Size = uint8_t(rand >> 4);
		sptr->sSize = sptr->Size;
		sptr->dSize = (uint8_t)rand;
	}
}

void KillAllCurrentItems(int16_t item_number) {
	KillEverythingFlag = 1;
}

void KillEverything() {
	KillEverythingFlag = 0;
}

void TriggerExplosionBubble(int32_t x, int32_t y, int32_t z, int16_t room_number) {
	SPARKS* sptr;
	PHD_3DPOS pos;
	int32_t dx, dz;
	uint8_t size;

	dx = lara_item->pos.x_pos - x;
	dz = lara_item->pos.z_pos - z;

	if (dx < -0x4000 || dx > 0x4000 || dz < -0x4000 || dz > 0x4000) {
		return;
	}

	sptr = &spark[GetFreeSpark()];
	sptr->On = 1;
	sptr->sR = 128;
	sptr->sG = 64;
	sptr->sB = 0;
	sptr->dR = 128;
	sptr->dG = 128;
	sptr->dB = 128;
	sptr->ColFadeSpeed = 8;
	sptr->FadeToBlack = 12;
	sptr->Life = 24;
	sptr->sLife = 24;
	sptr->TransType = 2;
	sptr->x = x;
	sptr->y = y;
	sptr->z = z;
	sptr->Xvel = 0;
	sptr->Yvel = 0;
	sptr->Zvel = 0;
	sptr->Friction = 0;
	sptr->Flags = SF_UNWATER | SF_DEF | SF_SCALE;
	sptr->Scalar = 3;
	sptr->Def = objects[T4PlusGetDefaultSpritesSlotID()].mesh_index + 13;
	sptr->Gravity = 0;
	sptr->MaxYvel = 0;
	size = (GetRandomControl() & 7) + 63;
	sptr->Size = size >> 1;
	sptr->sSize = size >> 1;
	sptr->dSize = size << 1;

	for (int32_t i = 0; i < 7; i++) {
		pos.x_pos = (GetRandomControl() & 0x1FF) + x - CLICK_SIZE;
		pos.y_pos = (GetRandomControl() & 0x7F) + y - QUARTER_CLICK_SIZE;
		pos.z_pos = (GetRandomControl() & 0x1FF) + z - CLICK_SIZE;
		CreateBubble(&pos, room_number, 6, 15);
	}
}

void ControlColouredLights(int16_t item_number) {
	ITEM_INFO* item;
	int32_t objnum;
	uint8_t colours[5][3] = {
		{ 255, 0, 0 },		//RED_LIGHT
		{ 0, 255, 0 },		//GREEN_LIGHT
		{ 0, 0, 255 },		//BLUE_LIGHT
		{ 255, 192, 0 },	//unused
		{ 224, 224, 255 }	//unused
	};

	item = &items[item_number];

	if (TriggerActive(item)) {
		objnum = item->object_number - RED_LIGHT;
		TriggerDynamic(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, 24, colours[objnum][0], colours[objnum][1], colours[objnum][2]);
	}
}

void DetatchSpark(int32_t num, int32_t type) {
	SPARKS* sptr;
	FX_INFO* fx;
	ITEM_INFO* item;

	for (int32_t i = 0; i < get_game_mod_global_info()->max_particles; i++) {
		sptr = &spark[i];

		if (sptr->On && (sptr->Flags & type) && sptr->FxObj == num) {
			if (type == SF_FX) {
				fx = &effects[num];
				sptr->x += fx->pos.x_pos;
				sptr->y += fx->pos.y_pos;
				sptr->z += fx->pos.z_pos;
				sptr->Flags &= ~SF_FX;
			} else if (type == SF_ITEM) {
				item = &items[num];
				sptr->x += item->pos.x_pos;
				sptr->y += item->pos.y_pos;
				sptr->z += item->pos.z_pos;
				sptr->Flags &= ~SF_ITEM;
			}
		}
	}
}

int32_t GetFreeSpark() {
	SPARKS* sptr;
	int32_t free, min_life;

	free = next_spark;
	sptr = &spark[next_spark];

	int32_t max_sparks = get_game_mod_global_info()->max_particles;

	for (int32_t i = 0; i < max_sparks; i++) {
		if (sptr->On) {
			if (free == max_sparks - 1) {
				sptr = &spark[0];
				free = 0;
			} else {
				free++;
				sptr++;
			}
		} else {
			next_spark = (free + 1) & (max_sparks - 1);
			spark[free].extras = 0;
			spark[free].Dynamic = -1;
			spark[free].Def = (uint8_t)objects[T4PlusGetDefaultSpritesSlotID()].mesh_index;
			return free;
		}
	}

	// TEMP DEBUG (waterfall/vapor density repro): the shared spark pool is
	// exhausted at this point (every slot is On), meaning we're about to
	// steal whichever particle has the least life left, regardless of which
	// effect it belongs to - this can visibly thin out a continuous stream
	// like the vapor emitter if other effects are competing for the same
	// pool.
	if (T4P_GETENV("T4P_DEBUG_SPARK_POOL_TRACE")) {
		static int32_t fired = 0;
		if (++fired % 30 == 0) {
			fprintf(stderr, "SPARK_POOL_EXHAUSTED: GlobalCounter=%u max_sparks=%d\n", (uint32_t)GlobalCounter, max_sparks);
			fflush(stderr);
		}
	}

	free = 0;
	min_life = 4095;

	for (int32_t i = 0; i < max_sparks; i++) {
		sptr = &spark[i];

		if (sptr->Life < min_life && sptr->Dynamic == -1 && !(sptr->Flags & SF_NOKILL)) {
			free = i;
			min_life = sptr->Life;
		}
	}

	// Was hardcoded to & 0xFF (matching the old fixed 256-slot pool) -
	// with a larger/configurable pool this must match the same
	// (max_sparks - 1) bitmask the rest of this function uses, or slots
	// beyond 256 would never become this fallback's next search start.
	next_spark = (free + 1) & (max_sparks - 1);
	spark[free].extras = 0;
	spark[free].Dynamic = -1;
	spark[free].Def = (uint8_t)objects[T4PlusGetDefaultSpritesSlotID()].mesh_index;
	return free;
}

void UpdateSparks() {
	SPARKS* sptr;
	SP_DYNAMIC* dynamic;
	int16_t* bounds;
	int32_t fade, uw, rad, rnd, x, y, z, r, g, b, falloff;

	bounds = GetBoundsAccurate(lara_item);
	DeadlyBounds[0] = lara_item->pos.x_pos + bounds[0];
	DeadlyBounds[1] = lara_item->pos.x_pos + bounds[1];
	DeadlyBounds[2] = lara_item->pos.y_pos + bounds[2];
	DeadlyBounds[3] = lara_item->pos.y_pos + bounds[3];
	DeadlyBounds[4] = lara_item->pos.z_pos + bounds[4];
	DeadlyBounds[5] = lara_item->pos.z_pos + bounds[5];

	int32_t max_sparks = get_game_mod_global_info()->max_particles;

	for (int32_t i = 0; i < max_sparks; i++) {
		sptr = &spark[i];

		if (!sptr->On) {
			continue;
		}

		sptr->Life--;

		if (!sptr->Life) {
			if (sptr->Dynamic != -1) {
				spark_dynamics[sptr->Dynamic].On = 0;
			}

			sptr->On = 0;
			continue;
		}

		if (sptr->sLife - sptr->Life < sptr->ColFadeSpeed) {
			fade = ((sptr->sLife - sptr->Life) << 16) / sptr->ColFadeSpeed;
			sptr->R = uint8_t(sptr->sR + ((fade * (sptr->dR - sptr->sR)) >> 16));
			sptr->G = uint8_t(sptr->sG + ((fade * (sptr->dG - sptr->sG)) >> 16));
			sptr->B = uint8_t(sptr->sB + ((fade * (sptr->dB - sptr->sB)) >> 16));
		} else if (sptr->Life < sptr->FadeToBlack) {
			fade = ((sptr->Life - sptr->FadeToBlack) << 16) / sptr->FadeToBlack + 0x10000;
			sptr->R = uint8_t((sptr->dR * fade) >> 16);
			sptr->G = uint8_t((sptr->dG * fade) >> 16);
			sptr->B = uint8_t((sptr->dB * fade) >> 16);

			if (sptr->R < 8 && sptr->G < 8 && sptr->B < 8) {
				sptr->On = 0;
				continue;
			}
		} else {
			sptr->R = sptr->dR;
			sptr->G = sptr->dG;
			sptr->B = sptr->dB;
		}

		if (sptr->Life == sptr->FadeToBlack && sptr->Flags & SF_UNWATER) {
			sptr->dSize >>= 2;
		}

		if (sptr->Flags & SF_ROTATE) {
			sptr->RotAng = (sptr->RotAng + sptr->RotAdd) & 0xFFF;
		}

		if (sptr->sLife - sptr->Life == sptr->extras >> 3 && sptr->extras & 7) {
			if (sptr->Flags & SF_UNWATER) {
				uw = 1;
			} else if (sptr->Flags & SF_GREEN) {
				uw = 2;
			} else {
				uw = 0;
			}

			for (int32_t j = 0; j < (sptr->extras & 7); j++) {
				TriggerExplosionSparks(sptr->x, sptr->y, sptr->z, (sptr->extras & 7) - 1, sptr->Dynamic, uw, sptr->RoomNumber);
				sptr->Dynamic = -1;
			}

			// TODO: TR5 behaviour on triggers bubble if uw == 1
			if (sptr->Flags & SF_UNWATER) {
				TriggerExplosionBubble(sptr->x, sptr->y, sptr->z, sptr->RoomNumber);
			}

			sptr->extras = 0;
		}

		fade = ((sptr->sLife - sptr->Life) << 16) / sptr->sLife;
		sptr->Yvel += sptr->Gravity;

		if (sptr->MaxYvel) {
			if (sptr->Yvel < 0 && sptr->Yvel < sptr->MaxYvel << 5 || sptr->Yvel > 0 && sptr->Yvel > sptr->MaxYvel << 5)
				sptr->Yvel = sptr->MaxYvel << 5;
		}

		if (sptr->Friction & 0xF) {
			sptr->Xvel -= sptr->Xvel >> (sptr->Friction & 0xF);
			sptr->Zvel -= sptr->Zvel >> (sptr->Friction & 0xF);
		}

		if (sptr->Friction & 0xF0)
			sptr->Yvel -= sptr->Yvel >> (sptr->Friction >> 4);

		sptr->x += sptr->Xvel >> 5;
		sptr->y += sptr->Yvel >> 5;
		sptr->z += sptr->Zvel >> 5;

		if (sptr->Flags & SF_OUTSIDE) {
			sptr->x += SmokeWindX >> 1;
			sptr->z += SmokeWindZ >> 1;
		}

		sptr->Size = uint8_t(sptr->sSize + ((fade * (sptr->dSize - sptr->sSize)) >> 16));

		if (sptr->Flags & (SF_UNWATER | SF_ATTACHEDNODE) && NGFlepExePatches()->spark_lara_bounce) {
			T4PSparkLaraBounce(sptr, i);
		}

		if (sptr->Flags & SF_FIRE && !lara.burn || sptr->Flags & SF_DAMAGE) {
			rad = sptr->Size << sptr->Scalar >> 1;

			if (sptr->x + rad > DeadlyBounds[0] && sptr->x - rad < DeadlyBounds[1] &&
			        sptr->y + rad > DeadlyBounds[2] && sptr->y - rad < DeadlyBounds[3] &&
			        sptr->z + rad > DeadlyBounds[4] && sptr->z - rad < DeadlyBounds[5]) {
				if (sptr->Flags & SF_FIRE) {
					LaraBurn();
				} else {
					lara_item->hit_points -= get_game_mod_enemy_damage(STEAM_EMITTER, 1, NGFlepExePatches()->damage_spark_damage);   // 2; AoD Redux 4 (0x433CF3, log 785)
				}
			}
		}
	}

	for (int32_t i = 0; i < max_sparks; i++) {
		sptr = &spark[i];

		if (!sptr->On || sptr->Dynamic == -1) {
			continue;
		}

		dynamic = &spark_dynamics[sptr->Dynamic];

		if (dynamic->Flags & 3) {
			rnd = GetRandomControl();
			x = sptr->x + 16 * (rnd & 0xF);
			y = sptr->y + (rnd & 0xF0);
			z = sptr->z + ((rnd >> 4) & 0xF0);
			falloff = sptr->sLife - sptr->Life - 1;

			if (falloff < 2) {
				if (dynamic->Falloff < 28) {
					dynamic->Falloff += 6;
				}

				r = 255 - (falloff << 3) - (rnd & 0x1F);
				g = 255 - (falloff << 4) - (rnd & 0x1F);
				b = 255 - (falloff << 6) - (rnd & 0x1F);
			} else if (falloff < 4) {
				if (dynamic->Falloff < 28) {
					dynamic->Falloff += 6;
				}

				r = 255 - (falloff << 3) - (rnd & 0x1F);
				g = 128 - (falloff << 3);
				b = 128 - (falloff << 5);

				if (b < 0) {
					b = 0;
				}
			} else {
				if (dynamic->Falloff > 0) {
					dynamic->Falloff--;
				}

				r = 224 + (rnd & 0x1F);
				g = 128 + ((rnd >> 4) & 0x1F);
				b = (rnd >> 8) & 0x3F;
			}

			if (sptr->Flags & SF_GREEN) {
				TriggerDynamic(x, y, z, dynamic->Falloff > 31 ? 31 : dynamic->Falloff, b, r, g);
			} else {
				TriggerDynamic(x, y, z, dynamic->Falloff > 31 ? 31 : dynamic->Falloff, r, g, b);
			}
		}
	}
}

void TriggerRicochetSpark(GAME_VECTOR* pos, int32_t ang, int32_t num, int32_t smoke_only) {
	SPARKS* sptr;
	int32_t rnd;

	if (!smoke_only) {
		for (int32_t i = 0; i < num; i++) {
			sptr = &spark[GetFreeSpark()];
			rnd = GetRandomControl();
			sptr->On = 1;
			sptr->sR = 128;
			sptr->sG = (rnd & 0xF) + 16;
			sptr->sB = 0;
			sptr->dR = 96;
			sptr->dG = ((rnd >> 4) & 0x1F) + 48;
			sptr->dB = 0;
			sptr->ColFadeSpeed = 2;
			sptr->FadeToBlack = 4;
			sptr->Life = 9;
			sptr->sLife = 9;
			sptr->TransType = 2;
			sptr->x = pos->x;
			sptr->y = pos->y;
			sptr->z = pos->z;
			sptr->Yvel = (rnd & 0xFFF) - (BLOCK_SIZE * 2);
			sptr->Gravity = (rnd >> 7) & 0x1F;
			rnd = (((rnd >> 3) & 0x7FF) + ang - BLOCK_SIZE) & 0xFFF;
			sptr->Zvel = rcossin_tbl[(rnd << 1) + 1] >> 2;
			sptr->Xvel = -rcossin_tbl[rnd << 1] >> 2;
			sptr->Friction = 34;
			sptr->Flags = SF_NONE;
			sptr->MaxYvel = 0;
		}

		// An exe-carried patch (Quest of Gold, log 702) sounds the ricochet at the
		// last spark of the burst - skipped, like the exe's, when num is 0.
		if (num > 0 && NGFlepExePatches()->ricochet_spark_sfx >= 0) {
			PHD_3DPOS sfx_pos = {};
			sfx_pos.x_pos = sptr->x;
			sfx_pos.y_pos = sptr->y;
			sfx_pos.z_pos = sptr->z;
			SoundEffect(NGFlepExePatches()->ricochet_spark_sfx, &sfx_pos, SFX_DEFAULT);
		}

		rnd = GetRandomControl();
		sptr = &spark[GetFreeSpark()];
		sptr->On = 1;
		sptr->sR = 48;
		sptr->sG = (rnd & 0xF) + 32;
		sptr->sB = 0;
		sptr->dR = 0;
		sptr->dG = 0;
		sptr->dB = 0;
		sptr->ColFadeSpeed = 4;
		sptr->FadeToBlack = 0;
		sptr->Life = 4;
		sptr->sLife = 4;
		sptr->TransType = 2;
		sptr->x = pos->x;
		sptr->y = pos->y;
		sptr->z = pos->z;
		sptr->Xvel = 0;
		sptr->Yvel = 0;
		sptr->Zvel = 0;
		sptr->Flags = SF_ROTATE | SF_DEF | SF_SCALE;
		sptr->RotAng = (rnd >> 2) & 0xFFF;

		if (rnd & 1) {
			sptr->RotAdd = -64 - ((rnd >> 1) & 0x3F);
		} else {
			sptr->RotAdd = ((rnd >> 1) & 0x3F) + 64;
		}

		sptr->Scalar = 3;
		sptr->Def = objects[T4PlusGetDefaultSpritesSlotID()].mesh_index + 12;
		sptr->Size = ((rnd >> 10) & 7) + NGFlepExePatches()->ricochet_sprite_size;   // 8 (0x434077)
		sptr->sSize = sptr->Size;
		sptr->dSize = 1;
		sptr->MaxYvel = 0;
		sptr->Gravity = 0;
	}

	for (int32_t i = 0; i < 1 - smoke_only; i++) {
		rnd = GetRandomControl();
		sptr = &spark[GetFreeSpark()];
		sptr->On = 1;
		sptr->sR = 0;
		sptr->sG = 0;
		sptr->sB = 0;
		sptr->dR = 40;
		sptr->dG = 40;
		sptr->dB = 48;
		sptr->ColFadeSpeed = (rnd & 3) + 4;
		sptr->FadeToBlack = 8;
		sptr->Life = ((rnd >> 2) & 7) + 16;
		sptr->sLife = sptr->Life;
		sptr->x = pos->x;
		sptr->y = pos->y;
		sptr->z = pos->z;

		if (smoke_only) {
			sptr->ColFadeSpeed >>= 1;
			sptr->FadeToBlack = 4;
			sptr->Life >>= 1;
			sptr->sLife >>= 1;
			sptr->Xvel = (rnd & 0x1FF) - CLICK_SIZE;
			sptr->Yvel = ((rnd >> 2) & 0x1FF) - CLICK_SIZE;
			sptr->Zvel = ((rnd >> 4) & 0x1FF) - CLICK_SIZE;
		} else {
			sptr->Yvel = 0;
			sptr->Xvel = 0;
			sptr->Zvel = 0;
		}

		sptr->TransType = 2;
		sptr->Friction = 0;
		sptr->Flags = SF_ROTATE | SF_DEF | SF_SCALE;
		sptr->RotAng = int16_t(rnd >> 3);

		if (rnd & 1) {
			sptr->RotAdd = -16 - (rnd & 0xF);
		} else {
			sptr->RotAdd = (rnd & 0xF) + 16;
		}

		sptr->Scalar = 2;
		sptr->Gravity = -4 - ((rnd >> 9) & 3);
		sptr->MaxYvel = -4 - ((rnd >> 6) & 3);
		sptr->Size = ((rnd >> 5) & 7) + 4;
		sptr->sSize = sptr->Size;
		sptr->dSize = sptr->Size << 2;
	}
}

void TriggerExplosionSparks(int32_t x, int32_t y, int32_t z, int32_t extras, int32_t dynamic, int32_t uw, int16_t room_number) {
	SPARKS* sptr;
	SP_DYNAMIC* pDL;
	int32_t dx, dz, scalar, mirror, i;
	uint8_t extras_table[4];
	uint8_t r, g, b;

	extras_table[0] = 0;
	extras_table[1] = 4;
	extras_table[2] = 7;
	extras_table[3] = 10;
	dx = lara_item->pos.x_pos - x;
	dz = lara_item->pos.z_pos - z;
	scalar = 0;
	mirror = 0;

	if (dx < -0x4000 || dx > 0x4000 || dz < -0x4000 || dz > 0x4000) {
		return;
	}

	if (room_number < 0) {
		room_number = -room_number;
		scalar = 1;
	}

	// In a TRNG game - patches 0x4B / 0x32 (exe 0x434505 / 0x434813; 1.3.0.7
	// 0x100d551c): the sparks, the light and the smoke once more for EVERY mirror
	// of the room, each at the image of the explosion's own point. The exe does it
	// for the script's Mirror= room only, across its z plane (log 1063).
	const PHD_VECTOR origin = {x, y, z};
	int32_t ng_mirror = -1;

	if (ng_script_is_trng) {
		ng_mirror = T4PNextMirrorOfRoom(room_number, 0);
	} else if (room_number == gfMirrorRoom && gfLevelFlags & GF_MIRROR) {
		mirror = 1;
	}

	do {
		sptr = &spark[GetFreeSpark()];
		sptr->On = 1;
		sptr->sR = 255;

		if (uw == 1) {
			sptr->sG = (GetRandomControl() & 0x3F) + 128;
			sptr->sB = 32;
			sptr->dR = 192;
			sptr->dG = (GetRandomControl() & 0x1F) + 64;
			sptr->dB = 0;
			sptr->ColFadeSpeed = 7;
			sptr->FadeToBlack = 8;
			sptr->TransType = 2;
			sptr->Life = (GetRandomControl() & 7) + 16;
			sptr->sLife = sptr->Life;
			sptr->RoomNumber = (uint8_t)room_number;
		} else {
			sptr->sG = (GetRandomControl() & 0xF) + 32;
			sptr->sB = 0;
			sptr->dR = (GetRandomControl() & 0x3F) + 192;
			sptr->dG = (GetRandomControl() & 0x3F) + 128;
			sptr->dB = 32;
			sptr->ColFadeSpeed = 8;
			sptr->FadeToBlack = 16;
			sptr->TransType = 2;
			sptr->Life = (GetRandomControl() & 7) + 24;
			sptr->sLife = sptr->Life;
		}

		sptr->extras = uint8_t(extras | ((extras_table[extras] + (GetRandomControl() & 7) + 28) << 3));
		sptr->Dynamic = (int8_t)dynamic;

		if (dynamic == -2) {
			for (i = 0; i < 8; i++) {
				pDL = &spark_dynamics[i];

				if (!pDL->On) {
					pDL->On = 1;
					pDL->Falloff = 4;

					if (uw == 1) {
						pDL->Flags = 2;
					} else {
						pDL->Flags = 1;
					}

					sptr->Dynamic = (int8_t)i;
					break;
				}
			}

			if (i == 8)
				sptr->Dynamic = -1;
		}

		sptr->x = (GetRandomControl() & 0x1F) + x - (QUARTER_CLICK_SIZE / 4);
		sptr->y = (GetRandomControl() & 0x1F) + y - (QUARTER_CLICK_SIZE / 4);
		sptr->z = (GetRandomControl() & 0x1F) + z - (QUARTER_CLICK_SIZE / 4);
		sptr->Xvel = (GetRandomControl() & 0xFFF) - (BLOCK_SIZE * 2);
		sptr->Yvel = (GetRandomControl() & 0xFFF) - (BLOCK_SIZE * 2);
		sptr->Zvel = (GetRandomControl() & 0xFFF) - (BLOCK_SIZE * 2);

		if (dynamic != -2 || uw == 1) {
			sptr->x = (GetRandomControl() & 0x1F) + x - (QUARTER_CLICK_SIZE / 4);
			sptr->y = (GetRandomControl() & 0x1F) + y - (QUARTER_CLICK_SIZE / 4);
			sptr->z = (GetRandomControl() & 0x1F) + z - (QUARTER_CLICK_SIZE / 4);
		} else {
			sptr->x = (GetRandomControl() & 0x1FF) + x - CLICK_SIZE;
			sptr->y = (GetRandomControl() & 0x1FF) + y - CLICK_SIZE;
			sptr->z = (GetRandomControl() & 0x1FF) + z - CLICK_SIZE;
		}

		if (uw == 1) {
			sptr->Friction = 17;
		} else {
			sptr->Friction = 51;
		}

		if (GetRandomControl() & 1) {
			if (uw == 1)
				sptr->Flags = SF_UNWATER | SF_UNUSED2 | SF_ROTATE | SF_DEF | SF_SCALE;
			else
				sptr->Flags = SF_UNUSED2 | SF_SCALE | SF_DEF | SF_ROTATE;

			sptr->RotAng = GetRandomControl() & 0xFFF;
			sptr->RotAdd = (GetRandomControl() & 0xFF) + HALF_CLICK_SIZE;
		}

		else if (uw == 1) {
			sptr->Flags = SF_UNWATER | SF_UNUSED2 | SF_DEF | SF_SCALE;
		} else {
			sptr->Flags = SF_SCALE | SF_DEF | SF_UNUSED2;
		}

		sptr->Scalar = 3;
		sptr->Gravity = 0;
		sptr->Size = (GetRandomControl() & 0xF) + NGFlepExePatches()->explosion_spark_size;   // 40 (0x434795, log 784)
		sptr->sSize = sptr->Size << scalar;
		sptr->dSize = sptr->Size << (scalar + 1);
		sptr->Size <<= scalar;
		GetRandomControl();
		sptr->MaxYvel = 0;

		if (uw == 2) {
			r = sptr->sR;
			g = sptr->sG;
			b = sptr->sB;
			sptr->sR = b;
			sptr->sG = r;
			sptr->sB = g;

			r = sptr->dR;
			g = sptr->dG;
			b = sptr->dB;
			sptr->dR = b;
			sptr->dG = r;
			sptr->dB = g;

			sptr->Flags |= SF_GREEN;
		} else if (extras) {
			TriggerExplosionSmoke(x, y, z, uw);
		} else {
			TriggerExplosionSmokeEnd(x, y, z, uw);
		}

		if (ng_script_is_trng) {
			if (ng_mirror < 0)
				break;

			const PHD_VECTOR image = T4PMirrorVectorOnPlane(&t4p_mirror_info[ng_mirror], origin);

			// T4P_DEBUG_MIRROR_IMAGES=1: each image of an explosion.
			if (T4P_GETENV("T4P_DEBUG_MIRROR_IMAGES")) {
				fprintf(stderr, "MIRROR_IMAGES: gc=%u explosion room %d at %d,%d,%d -> mirror %d (dir %d, plane %d) image %d,%d,%d\n",
				        (uint32_t)GlobalCounter, (int32_t)room_number, origin.x, origin.y, origin.z, ng_mirror,
				        (int32_t)t4p_mirror_info[ng_mirror].direction, t4p_mirror_info[ng_mirror].pivot_point,
				        image.x, image.y, image.z);
				fflush(stderr);
			}

			x = image.x;
			y = image.y;
			z = image.z;
			ng_mirror = T4PNextMirrorOfRoom(room_number, ng_mirror + 1);
		} else {
			z = 2 * gfMirrorZPlane - z;
			mirror--;
		}
	} while (ng_script_is_trng || mirror >= 0);
}

void TriggerFireFlame(int32_t x, int32_t y, int32_t z, int32_t body_part, int32_t type) {
	SPARKS* sptr;
	int32_t dx, dz, size;

	// TEMP DEBUG (Van Croy head-flame repro): who emits flames, and where.
	// Throttled to one sample every 15 frames so a 30s run stays readable.
	if (T4P_GETENV("T4P_DEBUG_FLAME_TRACE") && !(GlobalCounter % 15)) {
		fprintf(stderr, "FLAMETRACE: gc=%u pos=(%d,%d,%d) body_part=%d type=%d\n",
		        (uint32_t)GlobalCounter, x, y, z, body_part, type);
#ifdef __APPLE__
		void* frames[6];
		int32_t frame_count = backtrace(frames, 6);
		backtrace_symbols_fd(frames, frame_count, fileno(stderr));
#endif
		fflush(stderr);
	}

	dx = lara_item->pos.x_pos - x;
	dz = lara_item->pos.z_pos - z;

	if (dx < -0x4000 || dx > 0x4000 || dz < -0x4000 || dz > 0x4000) {
		return;
	}

	sptr = &spark[GetFreeSpark()];
	sptr->On = 1;

	if (type == 2) {
		sptr->sR = (GetRandomControl() & 0x1F) + 48;
		sptr->sG = sptr->sR;
		sptr->sB = (GetRandomControl() & 0x3F) + 192;
	} else if (type == 254) {
		sptr->sR = 48;
		sptr->sG = 255;
		sptr->sB = (GetRandomControl() & 0x1F) + 48;
		sptr->dR = 32;
		sptr->dG = (GetRandomControl() & 0x3F) + 192;
		sptr->dB = (GetRandomControl() & 0x3F) + 128;
	} else {
		sptr->sR = 255;
		sptr->sG = (GetRandomControl() & 0x1F) + 48;
		sptr->sB = 48;
	}

	if (type != 254) {
		sptr->dR = (GetRandomControl() & 0x3F) + 192;
		sptr->dG = (GetRandomControl() & 0x3F) + 128;
		sptr->dB = 32;
	}

	// `cmp ebx, -1 / je` (0x434CA4): the short-lived flame is the one on a body part. The decomp had
	// it the other way round: a torch burned 28 frames instead of 40 (log 1054).
	if (body_part != -1) {
		sptr->FadeToBlack = 16;
		sptr->ColFadeSpeed = (GetRandomControl() & 3) + 8;
		sptr->Life = (GetRandomControl() & 3) + 28;
	} else if (type == 2 || type == 255 || type == 254) {
		sptr->FadeToBlack = 6;
		sptr->ColFadeSpeed = (GetRandomControl() & 3) + 5;
		sptr->Life = (type < 254 ? 0 : 8) + (GetRandomControl() & 3) + 16;
	} else {
		sptr->FadeToBlack = 8;
		sptr->ColFadeSpeed = (GetRandomControl() & 3) + 20;
		sptr->Life = (GetRandomControl() & 7) + 40;
	}

	sptr->sLife = sptr->Life;
	sptr->TransType = 2;

	if (body_part != -1) {
		sptr->x = (GetRandomControl() & 0x1F) - 16;
		sptr->y = 0;
		sptr->z = (GetRandomControl() & 0x1F) - 16;
	} else if (!type || type == 1) {
		sptr->x = (GetRandomControl() & 0x1F) + x - 16;
		sptr->y = y;
		sptr->z = (GetRandomControl() & 0x1F) + z - 16;
	} else if (type < 254) {
		sptr->x = (GetRandomControl() & 0xF) + x - 8;
		sptr->y = y;
		sptr->z = (GetRandomControl() & 0xF) + z - 8;
	} else {
		sptr->x = (GetRandomControl() & 0x3F) + x - (QUARTER_CLICK_SIZE / 2);
		sptr->y = y;
		sptr->z = (GetRandomControl() & 0x3F) + z - (QUARTER_CLICK_SIZE / 2);
	}

	if (type == 2) {
		sptr->Xvel = (GetRandomControl() & 0x1F) - (QUARTER_CLICK_SIZE / 4);
		sptr->Yvel = -BLOCK_SIZE - (GetRandomControl() & 0x1FF);
		sptr->Zvel = (GetRandomControl() & 0x1F) - (QUARTER_CLICK_SIZE / 4);
		sptr->Friction = 68;
	} else {
		sptr->Xvel = (GetRandomControl() & 0xFF) - HALF_CLICK_SIZE;
		sptr->Yvel = -(QUARTER_CLICK_SIZE / 4) - (GetRandomControl() & 0xF);
		sptr->Zvel = (GetRandomControl() & 0xFF) - HALF_CLICK_SIZE;

		if (type == 1) {
			sptr->Friction = 51;
		} else {
			sptr->Friction = 5;
		}
	}

	if (GetRandomControl() & 1) {
		if (body_part == -1) {
			sptr->Gravity = -(QUARTER_CLICK_SIZE / 4) - (GetRandomControl() & 0x1F);
			sptr->Flags = SF_UNUSED2 | SF_ROTATE | SF_DEF | SF_SCALE;
			sptr->MaxYvel = -(QUARTER_CLICK_SIZE / 4) - (GetRandomControl() & 7);
		} else {
			sptr->Flags = SF_UNUSED2 | SF_FX | SF_ROTATE | SF_DEF | SF_SCALE;
			sptr->FxObj = (uint8_t)body_part;
			sptr->Gravity = -(QUARTER_CLICK_SIZE / 2) - (GetRandomControl() & 0x3F);
			sptr->MaxYvel = -24 - (GetRandomControl() & 7);
		}

		sptr->RotAng = GetRandomControl() & 0xFFF;

		if (GetRandomControl() & 1) {
			sptr->RotAdd = -16 - (GetRandomControl() & 0xF);
		} else {
			sptr->RotAdd = (GetRandomControl() & 0xF) + 16;
		}
	} else {
		if (body_part == -1) {
			sptr->Flags = SF_SCALE | SF_DEF | SF_UNUSED2;
			sptr->Gravity = -(QUARTER_CLICK_SIZE / 4) - (GetRandomControl() & 0x1F);
			sptr->MaxYvel = -(QUARTER_CLICK_SIZE / 4) - (GetRandomControl() & 7);
		} else {
			sptr->Flags = SF_SCALE | SF_DEF | SF_FX | SF_UNUSED2;
			sptr->FxObj = (uint8_t)body_part;
			sptr->Gravity = -(QUARTER_CLICK_SIZE / 2) - (GetRandomControl() & 0x3F);
			sptr->MaxYvel = -24 - (GetRandomControl() & 7);
		}
	}

	sptr->Scalar = 2;

	if (!type) {
		size = (GetRandomControl() & 0x1F) + HALF_CLICK_SIZE;
	} else if (type == 1) {
		size = (GetRandomControl() & 0x1F) + QUARTER_CLICK_SIZE;
	} else if (type < 254) {
		sptr->MaxYvel = 0;
		sptr->Gravity = 0;
		size = (GetRandomControl() & 0x1F) + (QUARTER_CLICK_SIZE / 2);
	} else {
		size = (GetRandomControl() & 0xF) + 48;
	}

	sptr->Size = (uint8_t)size;
	sptr->sSize = sptr->Size;

	if (type == 2) {
		sptr->dSize = sptr->Size >> 2;
	} else {
		sptr->dSize = sptr->Size >> 4;

		if (type == 7) {
			sptr->ColFadeSpeed >>= 2;
			sptr->FadeToBlack >>= 2;
			sptr->Life >>= 2;
			sptr->sLife >>= 2;
		}
	}
}

void TriggerSuperJetFlame(ITEM_INFO* item, int32_t yvel, int32_t deadly) {
	SPARKS* sptr;
	int32_t dx, dy, dz;

	dx = lara_item->pos.x_pos - item->pos.x_pos;
	dz = lara_item->pos.z_pos - item->pos.z_pos;

	if (dx < -0x4000 || dx > 0x4000 || dz < -0x4000 || dz > 0x4000) {
		return;
	}

	dy = (GetRandomControl() & 0x1FF) - yvel;

	if (dy < HALF_BLOCK_SIZE) {
		dy = HALF_BLOCK_SIZE;
	}

	sptr = &spark[GetFreeSpark()];
	sptr->On = 1;
	sptr->sR = (GetRandomControl() & 0x1F) + 48;
	sptr->sG = sptr->sR;
	sptr->sB = (GetRandomControl() & 0x3F) + 192;
	sptr->dR = (GetRandomControl() & 0x3F) + 192;
	sptr->dG = (GetRandomControl() & 0x3F) + 128;
	sptr->dB = 32;
	sptr->ColFadeSpeed = 8;
	sptr->FadeToBlack = 8;
	sptr->TransType = 2;
	sptr->Life = uint8_t((dy >> 9) + (GetRandomControl() & 7) + 16);
	sptr->sLife = sptr->Life;
	sptr->x = (GetRandomControl() & 0x1F) + item->pos.x_pos - 16;
	sptr->y = (GetRandomControl() & 0x1F) + item->pos.y_pos - 16;
	sptr->z = (GetRandomControl() & 0x1F) + item->pos.z_pos - 16;
	sptr->Friction = 51;
	sptr->MaxYvel = 0;

	if (deadly) {
		sptr->Flags = SF_FIRE | SF_SCALE | SF_DEF | SF_ROTATE | SF_UNUSED2;
	} else {
		sptr->Flags = SF_SCALE | SF_DEF | SF_ROTATE | SF_UNUSED2;
	}

	sptr->Scalar = 2;
	sptr->dSize = uint8_t((GetRandomControl() & 0xF) + (dy >> 6) + 16);
	sptr->sSize = sptr->dSize >> 1;
	sptr->Size = sptr->dSize >> 1;

	if ((-item->trigger_flags & 7) == 1) {
		sptr->Gravity = -16 - (GetRandomControl() & 0x1F);
		sptr->Xvel = (GetRandomControl() & 0xFF) - 128;
		sptr->Yvel = (int16_t)-dy;
		sptr->Zvel = (GetRandomControl() & 0xFF) - 128;
		sptr->dSize += sptr->dSize >> 2;
		return;
	}

	sptr->y -= 64;
	sptr->Gravity = int16_t(-((dy >> 9) + GetRandomControl() % (dy >> 8)));
	sptr->Xvel = (GetRandomControl() & 0xFF) - 128;
	sptr->Yvel = (GetRandomControl() & 0xFF) - 128;
	sptr->Zvel = (GetRandomControl() & 0xFF) - 128;
	dy -= dy >> 2;

	// TRNG patch 109 ("patch per consentire a super jet di gestire qualunque
	// orientamento"): tomb4.exe quantises the jet to the four cardinal
	// directions with exact-equality tests on y_rot, so an emitter that is
	// being turned by NG action 5 (TURN_..._ENDLESSLY_IN_WAY) never matches
	// any of them - its rotation step is 160 or 352, neither of which divides
	// 0x4000 - and the flame stays pinned to the final `else` branch. TRNG
	// replaces the whole tail at 0x4351EA with a call that projects dy onto
	// the emitter's actual facing (handler 0x100ce7ee: angle = y_rot + 0x8000,
	// then Xvel/Zvel = dy * sin/cos of it), which is what makes TRBiohazard's
	// rotating braziers sweep. Both components are written, as TRNG's does -
	// at a cardinal angle the perpendicular one becomes 0 instead of keeping
	// the random +/-128 above.
	//
	// A TRNG rule: the five non-TRNG games run their exe's own tail (0x4351EA,
	// the stock bytes in every one of them) - one component by four exact
	// tests, the other keeps its random +/-128, and any other angle blows
	// along +X (Quest of Gold, Mine1 item 56 at 225 degrees). The port's
	// ruling, log 1094.
	if (!ng_script_is_trng) {
		if (item->pos.y_rot == 0)
			sptr->Zvel = (int16_t)-dy;
		else if (item->pos.y_rot == 0x4000)
			sptr->Xvel = (int16_t)-dy;
		else if (item->pos.y_rot == -0x8000)
			sptr->Zvel = (int16_t)dy;
		else
			sptr->Xvel = (int16_t)dy;

		return;
	}

	int32_t jet_angle = (int16_t)(item->pos.y_rot + 0x8000);
	sptr->Xvel = (int16_t)((phd_sin(jet_angle) * dy) >> W2V_SHIFT);
	sptr->Zvel = (int16_t)((phd_cos(jet_angle) * dy) >> W2V_SHIFT);
}

void TriggerRocketSmoke(int32_t x, int32_t y, int32_t z, int32_t col) {
	SPARKS* sptr;

	sptr = &spark[GetFreeSpark()];
	sptr->On = 1;
	sptr->sR = 0;
	sptr->sG = 0;
	sptr->sB = 0;
	sptr->dR = uint8_t(col + 64);
	sptr->dG = uint8_t(col + 64);
	sptr->dB = uint8_t(col + 64);
	sptr->FadeToBlack = 12;
	sptr->ColFadeSpeed = (GetRandomControl() & 3) + 4;
	sptr->TransType = 2;
	sptr->Life = (GetRandomControl() & 3) + 20;
	sptr->sLife = sptr->Life;
	sptr->x = (GetRandomControl() & 0xF) + x - 8;
	sptr->y = (GetRandomControl() & 0xF) + y - 8;
	sptr->z = (GetRandomControl() & 0xF) + z - 8;
	sptr->Xvel = (GetRandomControl() & 0xFF) - 128;
	sptr->Yvel = -4 - (GetRandomControl() & 3);
	sptr->Zvel = (GetRandomControl() & 0xFF) - 128;
	sptr->Friction = 4;

	if (GetRandomControl() & 1) {
		sptr->Flags = SF_SCALE | SF_DEF | SF_ROTATE | SF_UNUSED2;
		sptr->RotAng = GetRandomControl() & 0xFFF;

		if (GetRandomControl() & 1) {
			sptr->RotAdd = -16 - (GetRandomControl() & 0xF);
		} else {
			sptr->RotAdd = (GetRandomControl() & 0xF) + 16;
		}
	} else {
		sptr->Flags = SF_SCALE | SF_DEF | SF_UNUSED2;
	}

	sptr->Scalar = 3;
	sptr->Gravity = -4 - (GetRandomControl() & 3);
	sptr->MaxYvel = -4 - (GetRandomControl() & 3);
	sptr->dSize = (GetRandomControl() & 7) + (QUARTER_CLICK_SIZE / 2);
	sptr->sSize = sptr->dSize >> 2;
	sptr->Size = sptr->dSize >> 2;
}

void SetupSplash(SPLASH_SETUP* setup) {
	SPLASH_STRUCT* splash;
	int32_t n;

	splash = splashes;
	n = 0;

	while (splash->flags & 1) {
		splash++;
		n++;

		if (n >= MAX_SPLASHES) {
			SoundEffect(SFX_LARA_SPLASH, (PHD_3DPOS*)setup, SFX_DEFAULT);
			return;
		}
	}

	splash->flags = 1;
	splash->x = setup->x;
	splash->y = setup->y;
	splash->z = setup->z;
	splash->life = 62;
	splash->InnerRad = setup->InnerRad;
	splash->InnerSize = setup->InnerSize;
	splash->InnerRadVel = setup->InnerRadVel;
	splash->InnerYVel = setup->InnerYVel;
	splash->InnerY = setup->InnerYVel >> 2;
	splash->MiddleRad = setup->pad1;
	splash->MiddleSize = setup->MiddleRad;
	splash->MiddleRadVel = setup->MiddleSize;
	splash->MiddleYVel = setup->MiddleRadVel;
	splash->MiddleY = setup->MiddleRadVel >> 2;
	splash->OuterRad = setup->MiddleYVel;
	splash->OuterSize = setup->pad2;
	splash->OuterRadVel = setup->OuterRad;
	if (!ng_drone_quiet_splash)   // Plugin_Drones' waves under its drone (log 1318)
		SoundEffect(SFX_LARA_SPLASH, (PHD_3DPOS*)setup, SFX_DEFAULT);
}

void UpdateSplashes() {	//(and ripples)
	SPLASH_STRUCT* splash;
	RIPPLE_STRUCT* ripple;

	for (int32_t i = 0; i < MAX_SPLASHES; i++) {
		splash = &splashes[i];

		if (!(splash->flags & 1))
			continue;

		splash->InnerRad += splash->InnerRadVel >> 5;
		splash->InnerSize += splash->InnerRadVel >> 6;
		splash->InnerRadVel -= splash->InnerRadVel >> 6;
		splash->MiddleRad += splash->MiddleRadVel >> 5;
		splash->MiddleSize += splash->MiddleRadVel >> 6;
		splash->MiddleRadVel -= splash->MiddleRadVel >> 6;
		splash->OuterRad += splash->OuterRadVel >> 5;
		splash->OuterSize += splash->OuterRadVel >> 6;
		splash->OuterRadVel -= splash->OuterRadVel >> 6;
		splash->InnerY += splash->InnerYVel >> 4;
		splash->InnerYVel += 0x400;

		if (splash->InnerYVel > 0x4000) {
			splash->InnerYVel = 0x4000;
		}

		if (splash->InnerY < 0) {
			if (splash->InnerY < -0x7000) {
				splash->InnerY = -0x7000;
			}
		} else {
			splash->InnerY = 0;
			splash->flags |= 4;
			splash->life -= 2;

			if (!splash->life) {
				splash->flags = 0;
			}
		}

		splash->MiddleY += splash->MiddleYVel >> 4;
		splash->MiddleYVel += 0x380;

		if (splash->MiddleYVel > 0x4000)
			splash->MiddleYVel = 0x4000;

		if (splash->MiddleY < 0) {
			if (splash->MiddleY < -0x7000) {
				splash->MiddleY = -0x7000;
			}
		} else {
			splash->MiddleY = 0;
			splash->flags |= 8;
		}
	}

	for (int32_t i = 0; i < MAX_RIPPLES; i++) {
		ripple = &ripples[i];

		if (!(ripple->flags & 1))
			continue;

		if (ripple->size < 252) {
			if (ripple->flags & 2) {
				ripple->size += 2;
			} else {
				ripple->size += 4;
			}
		}

		if (ripple->init) {
			if (ripple->init < ripple->life) {
				if (ripple->flags & 2) {
					ripple->init += 8;
				} else {
					ripple->init += 4;
				}

				if (ripple->init >= ripple->life) {
					ripple->init = 0;
				}
			}
		} else {
			ripple->life -= 3;

			if (ripple->life > 250) {
				ripple->flags = 0;
			}
		}
	}
}

// TRLE

void TriggerBreath(int32_t x, int32_t y, int32_t z, int32_t xv, int32_t yv, int32_t zv) {
	SPARKS* sptr;

	sptr = &spark[GetFreeSpark()];
	sptr->On = 1;
	sptr->sR = 0;
	sptr->sG = 0;
	sptr->sB = 0;
	sptr->dR = 32;
	sptr->dG = 32;
	sptr->dB = 32;
	sptr->ColFadeSpeed = 4;
	sptr->FadeToBlack = 32;
	sptr->TransType = 2;
	sptr->extras = 0;
	sptr->Life = (GetRandomControl() & 3) + 37;
	sptr->sLife = sptr->Life;
	sptr->Dynamic = -1;
	sptr->x = (GetRandomControl() & 0xF) + x - 8;
	sptr->y = (GetRandomControl() & 0xF) + y - 8;
	sptr->z = (GetRandomControl() & 0xF) + z - 8;
	sptr->Friction = 0;
	sptr->Xvel = (int16_t)xv;
	sptr->Yvel = (int16_t)yv;
	sptr->Zvel = (int16_t)zv;

	if (room[lara_item->room_number].flags & ROOM_NOT_INSIDE) {
		sptr->Flags = SF_SCALE | SF_DEF | SF_OUTSIDE | SF_UNUSED2;
	} else {
		sptr->Flags = SF_SCALE | SF_DEF | SF_UNUSED2;
	}

	sptr->Scalar = 3;
	sptr->Def = (uint8_t)objects[T4PlusGetDefaultSpritesSlotID()].mesh_index;
	sptr->Gravity = 0;
	sptr->MaxYvel = 0;
	sptr->dSize = (GetRandomControl() & 7) << 1;
	sptr->sSize = sptr->dSize;
	sptr->dSize = sptr->dSize;

	//sptr->dWidth = (GetRandomControl() & 7) + 32;
	//sptr->sWidth = sptr->dWidth >> 3;
	//sptr->Width = sptr->sWidth;
	//sptr->sHeight = sptr->sWidth;
	//sptr->Height = sptr->sWidth;
	//sptr->dHeight = sptr->dWidth;
}

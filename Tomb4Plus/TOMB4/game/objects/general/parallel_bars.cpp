#include "../../../tomb4/pch.h"
#include "../../../global/types.h"
#include "../../control.h"
#include "../../lara.h"
#include "../../lara_states.h"
#include "../../../specific/input.h"
#include "../../collide.h"
#include "../../delstuff.h"
#include "../../../specific/3dmath.h"
#include "../../gameflow.h"
#include "../../trng/trng_script_parser.h"
#include "../../trng/trng_env_condition.h"
#include "../../trng/trng.h"   // NGStoreItemIndexUsedByLara (log 1206)
#include "../../trng/trng_extra_state.h"   // NGTextPassRuns (log 1231)
#include "../../text.h"
#include "../../spotcam.h"
#include "../../objects.h"
#include "../../../specific/drawbars.h"
#include "parallel_bars.h"

// Imported from Troye's Tomb5 project

// ---------------------------------------------------------------------------
// CUST_PARALLEL_BARS flag PB_LARA_CAN_SLIDE (0x0002)
//
// Lets Lara shuffle sideways along a bar while she hangs on it, and step from
// one bar to the next when the two are laid end to end. Transcribed from
// Tomb_NextGeneration.dll's own hook at 0x1001c37d (the parallel-bars per-frame
// handler); the two gates it uses are TRNG ENV conditions, decoded from the
// same DLL rather than guessed:
//
//   ENV_IN_LEFT/RIGHT_SIDE_SECTOR (52/53), handler 0x10058b76
//       Step DistanceForEnv units to Lara's left/right from her ALIGNED orient
//       and ask whether that point is in a different sector. In other words:
//       "is Lara within DistanceForEnv of that border of her sector?"
//       DistanceForEnv is IGNORE here, so the default 128 applies.
//
//   ENV_ITEM_EXTRA_AT_LEFT/RIGHT (54/55), handler 0x100594c8
//       Probe a point DistanceForEnv units to Lara's left/right and walk the
//       CURRENT ROOM's item chain for an item of the given slot whose origin is
//       within 128 units of that point on every axis. The caller passes
//       (512, PARALLEL_BARS) and temporarily moves Lara's y to the bar's y so
//       the vertical term is zero.
//
// The two together are what stops Lara sliding off the end of a bar: she may
// shuffle freely until she is 128 units from the sector border, and may cross
// only if a same-axis bar is waiting on the other side - at which point she is
// re-attached to it (lara.GeneralPtr), exactly as the DLL rewrites its own
// current-bar pointer at 0x80dfc0.
// ---------------------------------------------------------------------------

// The swing loop that follows LARA_ANIM_PB_GRAB. The DLL gates on the ANIMATION
// rather than the state (AS_PBSPIN also covers the 1-frame links 461 and 473).
#define LARA_ANIM_PB_SWING          462
// Sliding is blocked through the forward half of the swing.
#define PB_SLIDE_FRAME_EARLY        10
#define PB_SLIDE_FRAME_LATE         26
// Manual, CUST_PARALLEL_BARS SpeedForSlide: "The default value is 6."
#define PB_SLIDE_DEFAULT_SPEED      6
// ENV_IN_..._SIDE_SECTOR's default DistanceForEnv (manual: "The default value
// for DistanceForEnv is 128").
#define PB_SLIDE_SECTOR_MARGIN      128
// The two literals the DLL passes to ENV_ITEM_EXTRA_AT_...: reach, and the
// per-axis tolerance the ENV probe itself applies (0x10059846).
#define PB_SLIDE_PROBE_REACH        512
#define PB_SLIDE_PROBE_TOLERANCE    128

// True if stepping `distance` units along `angle` leaves Lara's sector.
static bool PBSlideLeavesSector(ITEM_INFO* l, uint16_t angle, int32_t distance) {
	int32_t px = l->pos.x_pos + ((distance * phd_sin(angle)) >> W2V_SHIFT);
	int32_t pz = l->pos.z_pos + ((distance * phd_cos(angle)) >> W2V_SHIFT);

	return (px & ~(BLOCK_SIZE - 1)) != (l->pos.x_pos & ~(BLOCK_SIZE - 1)) ||
	       (pz & ~(BLOCK_SIZE - 1)) != (l->pos.z_pos & ~(BLOCK_SIZE - 1));
}

// ENV_ITEM_EXTRA_AT_LEFT/RIGHT, narrowed to the PARALLEL_BARS slot. Returns the
// item index, or NO_ITEM. Note the DLL walks only the CURRENT room's chain - a
// bar in the neighbouring room is deliberately not found.
static int16_t PBSlideFindBarBeside(ITEM_INFO* l, uint16_t angle, int32_t reach) {
	int32_t px = l->pos.x_pos + ((reach * phd_sin(angle)) >> W2V_SHIFT);
	int32_t pz = l->pos.z_pos + ((reach * phd_cos(angle)) >> W2V_SHIFT);

	for (int16_t item_num = room[l->room_number].item_number; item_num != NO_ITEM;) {
		ITEM_INFO* candidate = &items[item_num];

		if (candidate->object_number == PARALLEL_BARS &&
		    abs(px - candidate->pos.x_pos) <= PB_SLIDE_PROBE_TOLERANCE &&
		    abs(l->pos.y_pos - candidate->pos.y_pos) <= PB_SLIDE_PROBE_TOLERANCE &&
		    abs(pz - candidate->pos.z_pos) <= PB_SLIDE_PROBE_TOLERANCE) {
			return item_num;
		}

		item_num = candidate->next_item;
	}

	return NO_ITEM;
}

// ---------------------------------------------------------------------------
// The bar's own state, as TRNG keeps it at 0x10242aa0 (log 825, read in the
// 1.3.0.7 DLL): the jump power, the number of full turns ("charge"), the level's
// PB_ flags and slide speed as they were when Lara took hold (0x1001c112), the
// frames she has swung, and whether the charge bar is on screen.
//
// Turns and frames are saved in chunk 0x800F (+0x42 word, +0x44 dword; TRNG's
// writer 0x10066a22, reader 0x100b1c30) - here since log 1051. TRNG does not
// save the flags and the slide speed, which are those of the LAST bar of the
// session there: a game loaded in mid-swing right after the start has lost its
// progressive charge. The load below takes them from the level again instead.
// ---------------------------------------------------------------------------
static struct {
	int32_t power;
	int32_t charge;
	uint16_t flags;
	int32_t counter;
	int16_t speed;
	bool bar_visible;
} pb_state;

static int32_t PBMaxTurns() {
	return (gfCurrentLevel < MAX_NG_LEVELS) ? ng_cust_parallel_bars_per_level[gfCurrentLevel].max_turns : 10;
}

// Flipeffect 216 (0x100a31e2).
void NGParallelBarsResetCharge() {
	pb_state.charge = 0;
	pb_state.counter = 0;
}

void NGParallelBarsGetCharge(int32_t *turns, int32_t *frames) {
	*turns = pb_state.charge;
	*frames = pb_state.counter;
}

static void PBStateFromLevel();

void NGParallelBarsRestoreCharge(int32_t turns, int32_t frames) {
	pb_state.charge = turns;
	pb_state.counter = frames;
	pb_state.bar_visible = false;
	PBStateFromLevel();
}

// 0x1001c112: taking hold of a bar.
static void PBStateOnGrab() {
	pb_state.charge = 0;
	pb_state.counter = 0;
	pb_state.bar_visible = false;
	PBStateFromLevel();
}

static void PBStateFromLevel() {
	const bool have = gfCurrentLevel < MAX_NG_LEVELS;

	pb_state.flags = have ? ng_cust_parallel_bars_per_level[gfCurrentLevel].flags : 0;
	pb_state.speed = have ? ng_cust_parallel_bars_per_level[gfCurrentLevel].speed_for_slide : -1;

	// T4P_DEBUG_PB_FLAGS=<n>: the PB_ flags for this hold, whatever the script says.
	if (const char* f = T4P_GETENV("T4P_DEBUG_PB_FLAGS"))
		pb_state.flags = (uint16_t)atoi(f);
}

// 0x1001c18e: the bar's OCB is the jump power - times the turns made, with
// PB_PROGRESSIVE_CHARGE (no turn completed: no power).
static int32_t PBJumpPower(int16_t ocb) {
	pb_state.power = ocb;

	if (pb_state.flags & PB_PROGRESSIVE_CHARGE)
		pb_state.power = ocb * pb_state.charge;

	return pb_state.power;
}

// TRNG's "force Lara's animation" (0x100552ec with slot 0 and its third
// argument 1): nothing when she is on it already, else its first frame, its
// own state as current and goal, and the low word of its velocity as speed.
static void PBForceLaraAnim(ITEM_INFO* l, int16_t anim) {
	if (l->anim_number == anim)
		return;

	l->frame_number = anims[anim].frame_base;
	l->current_anim_state = anims[anim].current_anim_state;
	l->goal_anim_state = l->current_anim_state;
	l->speed = (int16_t)anims[anim].velocity;
	l->anim_number = anim;
}

// The charge and the endings, the head of the DLL's per-frame bar routine
// (0x1001c1cc). Returns true when Lara was thrown off (the DLL returns there).
static bool PBChargeAndEndings(ITEM_INFO* l) {
	const int32_t frame = l->frame_number - anims[l->anim_number].frame_base;
	const bool swinging = l->anim_number == 462;

	if (T4P_GETENV("T4P_DEBUG_PB_SLIDE")) {
		fprintf(stderr, "PB_CHARGE: gc=%u anim=%d frame=%d flags=%#x charge=%d counter=%d bar=%d input=%#x\n",
		        (uint32_t)GlobalCounter, (int32_t)l->anim_number, frame, (uint32_t)pb_state.flags, pb_state.charge,
		        pb_state.counter, (int32_t)pb_state.bar_visible, (uint32_t)input);
		fflush(stderr);
	}

	if (swinging) {
		pb_state.counter++;

		if (frame == 31 && pb_state.charge < PBMaxTurns())
			pb_state.charge++;
	}

	pb_state.bar_visible = swinging && (pb_state.flags & PB_SHOW_CHARGE_BAR) &&
	                       (pb_state.flags & PB_PROGRESSIVE_CHARGE) && (input & IN_ACTION);

	// PB_MULTIPLE_ENDINGS: letting go at the wrong moment. Frame 22 of the
	// turn: headlong (animation 158, 35 frames in, falling at 40, speed 4);
	// frames 31 and up or 4 and below: straight down (animation 23, falling at
	// 10). Anywhere else the ordinary state change of the animation decides.
	if (!(input & IN_ACTION) && (pb_state.flags & PB_MULTIPLE_ENDINGS)) {
		if (frame == 22) {
			PBForceLaraAnim(l, 158);
			l->frame_number += 35;
			l->fallspeed = 40;
			l->speed = 4;
			l->gravity_status = 1;
			return true;
		}

		if (frame >= 31 || frame <= 4) {
			PBForceLaraAnim(l, 23);
			l->fallspeed = 10;
			l->speed = 0;
			l->gravity_status = 1;
			return true;
		}
	}

	return false;
}

// The HUD part (0x100bf4a9 the bar, 0x100bf543 the counter): the bar fills
// over MaxTurns turns of 32 frames; the counter is PSX string 220 with the
// number of turns.
void NGParallelBarsDrawHud() {
	// The bar rests while Lara burns or is invulnerable, as TRNG's other bars (0x100bf604).
	if (pb_state.bar_visible && lara_item->current_anim_state == AS_PBSPIN && !lara.burn) {
		int32_t pos = PBMaxTurns() > 0 ? pb_state.counter * 100 / (PBMaxTurns() << 5) : 100;

		S_DrawNGParallelBarCharge(pos > 100 ? 100 : pos);
	}

	// The counter (caller 0x100befbc, 1.3.0.7): on animation 462, not while a
	// flyby runs (`[pTestFlybyInProgress] == 0` - field 0x114 of the SDK's
	// StrGlobAddress, the exe's TestFlybyInProgress 0x4BF5BC = bUseSpotCam;
	// log 989), with PB_SHOW_CHARGE_COUNTER. The DLL prints it through
	// SRV_F_PrintText (service 50): x = the screen width / 2, y = (int)(height
	// * 465.0 / 480.0), colour 2, centred (0x8000), size byte 0x10
	// FT_LITTLE_ALWAYS. That size is drawn as the port's other two routes for
	// it draw it (NGCinvPrintMicro, the AkyVMix03 bar texts): 0.73, measured
	// on the original ABC inventory - the DLL's own arithmetic for tomb4's
	// font gives full width and half height; a capture of the original settles
	// which (open list, ClassicInventory). Until log 989 the stock FF_SMALL
	// (0.75), a pixel higher (phd_winymax), also during a flyby, and nothing
	// for a string 220 without a number in it (the DLL prints it as it is).
	// It is part of TRNG's pass over its records, so it rests with that (log 1231).
	if (lara_item->anim_number == 462 && NGTextPassRuns() && !bUseSpotCam && (pb_state.flags & PB_SHOW_CHARGE_COUNTER)) {
		// "The source of the charge counter text is always the PSX string with
		// index = 220" (the manual, CUST_PARALLEL_BARS), in NG_Center's
		// numbering, where the PSX strings start after the 204 standard ones:
		// the whole table's string 220, as the DLL reads it (0x1007c002:
		// gfStringOffset[220]) - "LOADING" unless the author rewrote it with a
		// "%02d". Until log 989 the port added the standard strings' count
		// once more, past the end of every installed language file (359).
		const char* format = GetLanguageStringOrEmpty(220);
		char buf[128];

		if (format[0]) {
			if (strchr(format, '%'))
				snprintf(buf, sizeof(buf), format, pb_state.charge);
			else
				snprintf(buf, sizeof(buf), "%s", format);
			const float little = 0.73F;
			PrintStringScaled(phd_winwidth / 2, (int32_t)((float)phd_winheight * 465.0F / 480.0F), 2, buf, FF_CENTER,
			                  (float)DEFAULT_GLYPH_SCALE_WIDTH / (float)custom_glyph_scale_width * little,
			                  (float)DEFAULT_GLYPH_SCALE_HEIGHT / (float)custom_glyph_scale_height * little);
		}
	}
}

static void PBSlideAlongBar(ITEM_INFO* l) {
	uint16_t pb_flags = (gfCurrentLevel < MAX_NG_LEVELS)
		? ng_cust_parallel_bars_per_level[gfCurrentLevel].flags : 0;

	if (!(pb_flags & PB_LARA_CAN_SLIDE))
		return;

	if (!(input & (IN_LEFT | IN_RIGHT)))
		return;

	if (l->anim_number != LARA_ANIM_PB_SWING)
		return;

	int32_t frame = l->frame_number - anims[l->anim_number].frame_base;
	if (frame > PB_SLIDE_FRAME_EARLY && frame < PB_SLIDE_FRAME_LATE)
		return;

	int16_t bar_num = (int16_t)lara.GeneralPtr;
	if (bar_num == NO_ITEM)
		return;
	ITEM_INFO* bar = &items[bar_num];

	// The speed is the copy taken when she took hold (0x10242aae).
	int32_t speed = pb_state.speed;
	if (speed < 0)
		speed = PB_SLIDE_DEFAULT_SPEED;
	if (const char* speed_override = T4P_GETENV("T4P_DEBUG_PB_SLIDE_SPEED"))
		speed = atoi(speed_override);

	// One side at a time, right first - the DLL evaluates them in that order and
	// falls through, so holding both is not a special case.
	for (int32_t pass = 0; pass < 2; pass++) {
		bool going_right = (pass == 0);
		if (!(input & (going_right ? IN_RIGHT : IN_LEFT)))
			continue;

		int32_t difference;
		uint16_t aligned = NGGetAlignedOrient(l->pos.y_rot, true, &difference);
		uint16_t side = (uint16_t)(aligned + (going_right ? 0x4000 : -0x4000));

		bool allowed = true;

		if (PBSlideLeavesSector(l, side, PB_SLIDE_SECTOR_MARGIN)) {
			allowed = false;

			// The DLL parks Lara at the bar's height for the probe so the
			// vertical term of the ENV test cannot reject a legitimate bar.
			int32_t saved_y = l->pos.y_pos;
			l->pos.y_pos = bar->pos.y_pos;
			int16_t next_bar = PBSlideFindBarBeside(l, side, PB_SLIDE_PROBE_REACH);
			l->pos.y_pos = saved_y;

			if (next_bar != NO_ITEM) {
				// Same axis only - either facing of it will do.
				uint16_t delta = (uint16_t)(items[next_bar].pos.y_rot - bar->pos.y_rot);
				if (delta == 0 || delta == 0x8000) {
					lara.GeneralPtr = next_bar;
					allowed = true;
				}
			}
		}

		if (T4P_GETENV("T4P_DEBUG_PB_SLIDE")) {
			fprintf(stderr, "PB_SLIDE: GlobalCounter=%u %s frame=%d speed=%d allowed=%d "
			        "y_rot=%#06x aligned=%#06x bar=%d pos=(%d,%d,%d)\n",
			        (uint32_t)GlobalCounter, going_right ? "right" : "left", frame, speed,
			        allowed ? 1 : 0, (uint16_t)l->pos.y_rot, NGGetAlignedOrient(l->pos.y_rot, true, &difference),
			        (int32_t)lara.GeneralPtr, l->pos.x_pos, l->pos.y_pos, l->pos.z_pos);
			fflush(stderr);
		}

		if (!allowed)
			continue;

		// Every step along the bar empties the charge (0x1001c4ca / 0x1001c642).
		pb_state.charge = 0;
		pb_state.counter = 0;

		// The DLL moves on the four cardinal facings only, by name rather than
		// by trigonometry; anything else simply does not move.
		int32_t sign = going_right ? 1 : -1;
		switch ((uint16_t)l->pos.y_rot) {
		case 0x0000: l->pos.x_pos += sign * speed; break;
		case 0x8000: l->pos.x_pos -= sign * speed; break;
		case 0x4000: l->pos.z_pos -= sign * speed; break;
		case 0xc000: l->pos.z_pos += sign * speed; break;
		default: break;
		}
	}
}

// T4P_DEBUG_PB_ACTION=<n> (log 1180): the headless way through a REAL grab and
// a leap caught by the next bar. LaraAboveWater adds ACTION for her own state
// and collision routines only - and takes it away again before LaraGun - in
// the forward jump and the reach (so the reach and a bar's grab test see it)
// and for the first n frames of each hold on a bar; never while she is dead.
// No panel, menu or other object's test ever sees it.
// "gc<a>-<b>" instead of <n> (log 1181): ACTION in every state while
// GlobalCounter is in [a, b] - the hold a player keeps through the bar moves
// of the games whose own Animation= records drive the bars (the Beyond the
// Basics games: the swing-up is a state-28 animation). The same frame's
// decision also reaches those records (ng_debug_pb_action_for_records).
bool ng_debug_pb_action_for_records = false;

bool NGDebugParallelBarsAction(ITEM_INFO* l) {
	static int32_t hold = 0;
	const char* spec = T4P_GETENV("T4P_DEBUG_PB_ACTION");

	if (!spec || l->hit_points <= 0)
		return false;

	int32_t gc_from = 0, gc_to = 0;
	if (sscanf(spec, "gc%d-%d", &gc_from, &gc_to) == 2)
		return (int32_t)GlobalCounter >= gc_from && (int32_t)GlobalCounter <= gc_to;

	if (l->current_anim_state == AS_PBSPIN)
		return hold++ < atoi(spec);

	hold = 0;
	return l->current_anim_state == AS_FORWARDJUMP || l->current_anim_state == AS_REACH;
}

void lara_as_parallelbars(ITEM_INFO* item, COLL_INFO* coll) {
	// Added to better match TRNG
	coll->enable_baddie_push = false;
	coll->enable_spaz = false;

	// Hands are busy for as long as she hangs on the bar. Transcribed from
	// Tomb_NextGeneration.dll's own AS_PBSPIN handler at 0x1001c6d5, whose
	// first two instructions are `mov eax, 0x80dec2 / mov word ptr [eax], 1`
	// (0x80dec2 is tomb4.exe's FlagsLaraHands, i.e. lara.gun_status) - the
	// unconditional partner of the clear in lara_as_pbleapoff below. The rest
	// of that handler is the AS_PBLEAP goal on ACTION release (it reads
	// input at 0x5355d8, IN_ACTION 0x40) and the per-frame bar call.
	lara.gun_status = LG_HANDS_BUSY;

	// T4P_DEBUG_PB_HOLD=<frames>: ACTION held for that many frames of this
	// state only - she keeps swinging, then lets go. The headless way to the
	// charge and its HUD without a key in the run (log 989): ACTION never
	// exists outside the bar, where she can neither die nor reach a panel.
	if (const char* dbg_hold = T4P_GETENV("T4P_DEBUG_PB_HOLD")) {
		static int32_t dbg_hold_frames = 0;

		if (dbg_hold_frames++ < atoi(dbg_hold))
			input |= IN_ACTION;
	}

	if (!(input & IN_ACTION))
		item->goal_anim_state = AS_PBLEAP;

	// The per-frame bar routine (0x1001c1cc): charge and endings, then the slide.
	if (!PBChargeAndEndings(item))
		PBSlideAlongBar(item);
}

void lara_as_pbleapoff(ITEM_INFO* item, COLL_INFO* coll) {
	ITEM_INFO* pitem;
	int32_t Dist;

	int32_t item_num = lara.GeneralPtr;
	pitem = &items[item_num];

	// Letting go of the bar frees Lara's hands, EVERY frame of the leap and
	// before any animation/frame gate - Tomb_NextGeneration.dll's AS_PBLEAP
	// handler at 0x1001c708 does `mov eax, 0x80dec2 / mov word ptr [eax], 0`
	// at 0x1001c71f, ahead of its `cmp ax, 0x1cf` (anim 463) test and the
	// OCB speed maths below. Without it Lara stays LG_HANDS_BUSY after the
	// leap, and gun_status != LG_NO_ARMS silently kills every ACTION-driven
	// grab that follows - lara_as_forwardjump never reaches AS_REACH, so she
	// cannot catch the NEXT bar, a ledge, or a pole. Mists of Avalon's
	// courtyard is exactly that: its bar is driven by TRNG Animation=
	// records, and the long jump-off (anim 468, reached from the 456 loop)
	// carries no FAN_SET_FREE_HANDS because TRNG frees the hands here.
	lara.gun_status = LG_NO_ARMS;

	item->gravity_status = 1;

	// Everything below is for animation 463 only (`cmp ax, 0x1cf` at 0x1001c736);
	// a level's own leap animation in this state gets the two lines above.
	if (item->anim_number != 463)
		return;

	if (item->frame_number == anims[item->anim_number].frame_base) {
		// TRNG gate (DLL handler 0x1001c754): with CUST_PARALLEL_BARS flag
		// PB_DOUBLE_FACE the facing comparison is skipped, so the strong
		// OCB/100 jump applies from both sides of the bar. Without it the
		// OCB encodes both directions: hundreds one way, units the other.
		uint16_t pb_flags = pb_state.flags;      // the grab-time copy (0x10242aa8)

		// The power goes through the charge (0x1001c18e): with
		// PB_PROGRESSIVE_CHARGE it is the OCB times the turns made.
		const int32_t power = PBJumpPower(pitem->trigger_flags);

		if ((pb_flags & PB_DOUBLE_FACE) || item->pos.y_rot == pitem->pos.y_rot)
			Dist = power / 100 - 2;
		else
			Dist = power % 100 - 2;

		item->fallspeed = -(int16_t(20 * Dist + 64));
		item->speed = int16_t(20 * Dist + 58);

		if (T4P_GETENV("T4P_DEBUG_PBLEAPOFF") || T4P_GETENV("T4P_DEBUG_LARA_REACH")) {
			fprintf(stderr, "PBLEAPOFF_START: GlobalCounter=%u anim=%d frame_base=%d frame_end=%d trigger_flags=%d pb_flags=%#x Dist=%d fallspeed=%d speed=%d pos=(%d,%d,%d)\n",
			        (uint32_t)GlobalCounter, item->anim_number, anims[item->anim_number].frame_base, anims[item->anim_number].frame_end,
			        pitem->trigger_flags, pb_flags, Dist, item->fallspeed, item->speed, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
			fflush(stderr);
		}
	}

	if (item->frame_number == anims[item->anim_number].frame_end) {
		if (T4P_GETENV("T4P_DEBUG_PBLEAPOFF") || T4P_GETENV("T4P_DEBUG_LARA_REACH")) {
			fprintf(stderr, "PBLEAPOFF_END: GlobalCounter=%u fallspeed=%d speed=%d pos_before=(%d,%d,%d)\n",
			        (uint32_t)GlobalCounter, item->fallspeed, item->speed, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
			fflush(stderr);
		}

		item->pos.x_pos += 700 * phd_sin(item->pos.y_rot) >> W2V_SHIFT;
		item->pos.y_pos -= 361;
		item->pos.z_pos += 700 * phd_cos(item->pos.y_rot) >> W2V_SHIFT;
		item->anim_number = LARA_ANIM_GRABLOOP;
		item->frame_number = anims[LARA_ANIM_GRABLOOP].frame_base;
		item->goal_anim_state = AS_REACH;
		item->current_anim_state = AS_REACH;

		if (T4P_GETENV("T4P_DEBUG_PBLEAPOFF") || T4P_GETENV("T4P_DEBUG_LARA_REACH")) {
			fprintf(stderr, "PBLEAPOFF_SNAP: GlobalCounter=%u fallspeed=%d pos_after=(%d,%d,%d)\n",
			        (uint32_t)GlobalCounter, item->fallspeed, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
			fflush(stderr);
		}
	}
}

static int16_t ParallelBarsBounds[12] = { -640, 640, 704, 832, -96, 96, -1820, 1820, -5460, 5460, -1820, 1820 };
static int16_t PoleBounds[12] = { -256, 256, 0, 0, -512, 512, -1820, 1820, -5460, 5460, -1820, 1820 };
static PHD_VECTOR PolePos = { 0, 0, -208 };
static PHD_VECTOR PolePosR = { 0, 0, 0 };

void ParallelBarsCollision(int16_t item_num, ITEM_INFO* l, COLL_INFO* coll) {
	ITEM_INFO* item;
	PHD_VECTOR pos;
	PHD_VECTOR pos2;
	int16_t pass, pass1;

	item = &items[item_num];

	// TRNG's routine (0x1001bf31) leaves Lara alone - no push - while she is on
	// animations 446..459 as well: the new-move animations of the bars.
	const bool trng_bar_anim = l->anim_number >= 446 && l->anim_number <= 459;

	// T4P_DEBUG_PB_FORCE_GRAB=<item>: Lara takes hold of that bar the first time
	// its collision runs, without the jump - the headless way onto a bar.
	static int32_t dbg_forced = -2;
	const char* dbg_grab = T4P_GETENV("T4P_DEBUG_PB_FORCE_GRAB");
	const bool force_grab = dbg_grab && atoi(dbg_grab) == item_num && dbg_forced != item_num;

	if (force_grab) {
		dbg_forced = item_num;
		l->current_anim_state = AS_REACH;
		l->anim_number = LARA_ANIM_GRABLOOP;
		l->frame_number = anims[LARA_ANIM_GRABLOOP].frame_base;
		input |= IN_ACTION;
	}

	if (!(input & IN_ACTION) || l->current_anim_state != AS_REACH || l->anim_number != LARA_ANIM_GRABLOOP) {
		if (l->current_anim_state != AS_PBSPIN && !trng_bar_anim)
			ObjectCollision(item_num, l, coll);

		return;
	}

	pass = (int16_t)TestLaraPosition(ParallelBarsBounds, item, l);

	// (reached only with ACTION in the reach; see the hook above for a forced hold)

	if (!pass) {
		item->pos.y_rot += 0x8000;
		pass1 = (int16_t)TestLaraPosition(ParallelBarsBounds, item, l);
		item->pos.y_rot += 0x8000;

		if (!pass1 && force_grab)
			pass = 1;

		if (!pass && !pass1) {
			if (!trng_bar_anim)
				ObjectCollision(item_num, l, coll);
			return;
		}
	}

	l->current_anim_state = AS_CONTROLLED;
	l->anim_number = LARA_ANIM_PB_GRAB;
	l->frame_number = anims[LARA_ANIM_PB_GRAB].frame_base;
	l->fallspeed = 0;
	l->gravity_status = 0;
	lara.head_x_rot = 0;
	lara.head_y_rot = 0;
	lara.torso_x_rot = 0;
	lara.torso_y_rot = 0;

	if (pass)
		l->pos.y_rot = item->pos.y_rot;
	else
		l->pos.y_rot = item->pos.y_rot + 0x8000;

	pos.x = 0;
	pos.y = -HALF_CLICK_SIZE;
	pos.z = HALF_BLOCK_SIZE;
	GetLaraJointPos(&pos, LMX_HAND_L);

	pos2.x = 0;
	pos2.y = -HALF_CLICK_SIZE;
	pos2.z = HALF_BLOCK_SIZE;
	GetLaraJointPos(&pos2, LMX_HAND_R);

	if (l->pos.y_rot & 0x4000)
		l->pos.x_pos += item->pos.x_pos - ((pos.x + pos2.x) >> 1);
	else
		l->pos.z_pos += item->pos.z_pos - ((pos.z + pos2.z) >> 1);

	l->pos.y_pos += item->pos.y_pos - ((pos.y + pos2.y) >> 1);

	lara.GeneralPtr = item_num;
	PBStateOnGrab();
	// 0x1001c122: the bar is the item Lara uses (log 1206).
	if (ng_script_is_trng)
		NGStoreItemIndexUsedByLara(item_num);

	if (T4P_GETENV("T4P_DEBUG_PB_ACTION") || T4P_GETENV("T4P_DEBUG_PB_SLIDE")) {
		fprintf(stderr, "PB_GRAB: gc=%u bar=%d side=%s forced=%d lara=(%d,%d,%d) yrot=%d bar_pos=(%d,%d,%d) bar_yrot=%d hands=(%d,%d,%d)\n",
		        (uint32_t)GlobalCounter, (int32_t)item_num, pass ? "same" : "other", (int32_t)force_grab,
		        l->pos.x_pos, l->pos.y_pos, l->pos.z_pos, (int32_t)l->pos.y_rot,
		        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, (int32_t)item->pos.y_rot,
		        (pos.x + pos2.x) >> 1, (pos.y + pos2.y) >> 1, (pos.z + pos2.z) >> 1);
		fflush(stderr);
	}

	// The forced hold of the debug hook goes straight to the turning loop.
	if (force_grab) {
		l->anim_number = 462;
		l->frame_number = anims[462].frame_base;
		l->current_anim_state = AS_PBSPIN;
		l->goal_anim_state = AS_PBSPIN;
	}
}
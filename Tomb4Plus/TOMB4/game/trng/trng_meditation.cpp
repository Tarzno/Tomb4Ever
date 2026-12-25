#include "../../tomb4/pch.h"
#include "../../tomb4/legacy_saves.h"
#include "trng_meditation.h"
#include "trng_akyvmix.h"

// AkyVMix02 flipeffect-595 overlay record whose rect the card matches (see
// MeditationCardRect).
#define MEDITATION_HALO_OVERLAY_RECORD 2

#include <cstring>

#include "trng.h"
#include "trng_extra_state.h"
#include "trng_script_parser.h"
#include "../control.h"
#include "../lara.h"
#include "../../tomb4/tomb4plus/t4plus_items.h"
#include "../text.h"
#include "../../specific/output.h"
#include "../../specific/3dmath.h"
#include "../../specific/trng_background.h"
#include "../../specific/trng_ttf_font.h"
#include "../../tomb4/mod_config.h"
#include "../newinv.h"
#include "../../specific/texture.h"

// See trng_meditation.h for the overall approach.
//
// What was tried and ruled out: reverse-engineering AkyVMix01.dll's own
// cbConditionMine/cbFlipEffectMine dispatch for the condition/flip numbers
// this level's meditation-mat trigger groups reference (216, 227 / 507,
// 519, confirmed via NGLog's "Plugin triggers are not yet supported" output
// during real play) - unlike AkyVMix02's flip 596 (a clean bounds-check +
// jump table straight to GET_STATIC_VIEW_BOX), AkyVMix01's cbConditionMine
// is a long linear if/else chain with no jump table found in a reasonable
// amount of disassembly, and the specific case bodies for 216/227 weren't
// isolated. Rather than sink more time into that, this watches the RESULT
// (ng_global_delta, the same "Global Delta" numeric variable this level
// already correctly increments via ordinary NG numeric-variable actions -
// confirmed via T4P_DEBUG_NG_VARIABLES tracing to reach 1 ("Novice") at the
// first checkpoint) instead of the specific mechanism that increments it.
// This also means it doesn't matter whether a future meditation mat uses a
// different trigger-group shape - any increase is caught the same way.
//
// The visual asset (Engine/pix/Image48.bmp - a golden lotus + meditating
// Buddha on a magenta chroma-key background) is this level's own Image=
// id 48 (confirmed: Script.dat's Image= command 0x30/0x30 - id and file
// both 48 - matches), which requires the previously-entirely-unimplemented
// IMAGES_SHOW_IMAGE_WITH_DATA_IN_X_IMAGE_SCRIPT_COMMAND_FOR_SECONDS flip
// effect (a real, generic engine gap, not specific to this level - see
// trng_flipeffect.cpp/trng_background.cpp) to actually appear on screen.
//
// The rank names (English.dat NG extra-strings 55-63: Beginner, Novice,
// Journeywoman, Apprentice, Master, Grand Master, Monk, Sage, Arahat) map
// directly onto the meditation rank 0-8 - confirmed against trle.net's own
// walkthrough for this level, which lists exactly these 6 (+3 further,
// higher ranks the walkthrough doesn't cover) tied to a "meditation level"
// that sets the time budget for the level's own end-game timed run.
//
// The rank lives in the LOW BYTE of Global Delta, not the whole 32-bit
// variable. The level's own script proves it: the end-game timed run's
// budget comes from TriggerGroup 161, a cascade of condition 43
// ("the <&>numeric variable is = of (E)value") on variable **8**, which is
// TRNG's "Global Delta Byte 1" = ng_global_delta & 0xff. Reading the full
// long instead made anything written to a higher byte look like a rank-up:
// a real savegame had ng_global_delta == 262 (0x106 - rank 6 in byte 0, an
// unrelated 1 in byte 1), which this watcher reported as rank 8 ("Arahat")
// while the level's own table saw rank 6 ("Monk"). Always go through
// GetMeditationRank() below.

namespace {

const int32_t MEDITATION_IMAGE_COMMAND_ID = 48;
const int32_t MEDITATION_MAX_LEVEL = 8;
const int32_t CARD_DURATION_SECONDS = 5;
const int32_t CARD_DURATION_FRAMES = CARD_DURATION_SECONDS * 30;

const char* MEDITATION_RANK_NAMES[] = {
	"Beginner", "Novice", "Journeywoman", "Apprentice", "Master",
	"Grand Master", "Monk", "Sage", "Arahat"
};
const int32_t MEDITATION_RANK_COUNT = sizeof(MEDITATION_RANK_NAMES) / sizeof(MEDITATION_RANK_NAMES[0]);

// The level's own rank strings, NG-extra ids 55..63, authored pre-decorated as
// "-=-=| Novice |=-=-". Preferred over the hardcoded names above so the card
// says whatever the level says; the names above stay as the fallback.
const int32_t MEDITATION_RANK_STRING_BASE = 55;

const char* CARD_TITLE_TEXT = "Meditation level increased!";

// Layout measured off a reference frame of the original (2026-08-02), as
// fractions of the render height/width. These are BASELINES, not text tops:
// the measured quantity is an ink row band, and it was converted to a baseline
// through the face's own glyph extents rather than by assuming the ink top is
// the em top. NGPrintTrueTypeString is given NG_TTF_FLAG_BASELINE_Y to match.
const float CARD_TITLE_BASELINE_FRAC   = 0.1435F;
const float CARD_BOX_TOP_BASELINE_FRAC = 0.7948F;
const float CARD_BOX_MID_BASELINE_FRAC = 0.8326F;
const float CARD_BOX_BOT_BASELINE_FRAC = 0.8729F;
const float CARD_BOX_WIDTH_FRAC        = 0.2775F;

// Text size in thousandths of screen height. The reference's title measures
// 48.1 and its rank name 46.3 by the ink-width inversion used for every other
// text size in this port (see NG_SUBTITLE_GLYPH_SCALE); 48 splits them and is
// within the ~1.4% the method is good for.
const int32_t CARD_TEXT_PERMILLE = 48;

int32_t last_seen_level = -1;
int32_t card_frames_remaining = 0;
int32_t card_rank_level = -1;
int32_t last_seen_texture_generation = -1;
int32_t reload_grace_frames = 0;

// The meditation rank as the level's own scripts read it - see the header
// comment: TRNG numeric variable 8, "Global Delta Byte 1".
int32_t GetMeditationRank() {
	return ng_global_delta & 0xff;
}

} // namespace

bool NGIsMovementAtTheMonastery() {
	MOD_GLOBAL_INFO *info = get_game_mod_global_info();
	return info && info->game_user_dir_name && strstr(info->game_user_dir_name, "Movement_At_The_Monastery") != nullptr;
}

void NGApplyYesheSaveStateHeal() {
	if (!NGIsMovementAtTheMonastery()) {
		return;
	}

	// The stranded pattern (see trng_meditation.h): monastery completed...
	if (ng_current_value != 2) {
		return;
	}

	// ...but the reward rope (NGLE script id 0x490) never activated (it
	// sits untriggered in the item table - not on the active list - until
	// the conversation's TRIGGER_MOVEABLE_ACTIVATE action wakes it)...
	int16_t rope_item_index = ng_script_id_table[0x490].script_index;
	if (rope_item_index < 0) {
		return;
	}
	ITEM_INFO *rope_item = T4PlusGetItemInfoForID(rope_item_index);
	if (!rope_item || rope_item->active) {
		return;
	}

	// ...and the conversation GlobalTrigger (100, single-shot-resumed
	// distance trigger on Yeshe) is dead. In a healthy playthrough the
	// same one-shot floordata trigger that set CurrentValue to 2 also
	// re-enabled this trigger, and the (now fixed) re-arm semantics would
	// have cleared the latch - recreate that state.
	NG_GLOBAL_TRIGGER_STATE *yeshe_trigger_state = &ng_global_trigger_states[100];
	if (!yeshe_trigger_state->is_disabled && !yeshe_trigger_state->is_halted) {
		return;
	}

#if T4P_LEGACY_SAVES
	yeshe_trigger_state->is_disabled = false;
	yeshe_trigger_state->is_halted = false;

	fprintf(stderr, "YESHE_STATE_HEAL: revived GlobalTrigger 100 (CurrentValue=2, rope item %d still inactive)\n",
	        rope_item_index);
	fflush(stderr);
#else
	T4POldSaveForm("Yeshe's conversation dead for good (the re-arm fault of August 2026; not healed)");
#endif
}

// The card's screen rect. The level's own declared Image=48 rect is full-screen
// (x/y 0, size 1000x1000), which is not what the reference shows, so this
// feature has always overridden it.
//
// The authoritative numbers turned out to be somewhere else entirely: the halo
// that frames this card is AkyVMix02 overlay record 2 (flipeffect 595, started
// by the same rank-up group 574), and it is the SAME artwork at rect (330,200)
// 350x550 thousandths. In the reference the two are perfectly congruent - you
// see one lotus, not a small one inside a big one. So the card takes its rect
// from that record rather than from a second hand-tuned guess, which is also
// what stops the two drifting apart again.
//
// The fallback is the old hand-tuned placement, for a level that shows this card
// without defining the overlay.
static void MeditationCardRect(float* cx, float* cy, float* w, float* h) {
	if (NGAkyVMix02GetOverlayRect(MEDITATION_HALO_OVERLAY_RECORD, cx, cy, w, h)) {
		return;
	}
	*cx = 0.5F; *cy = 0.45F; *w = 0.20F; *h = 0.355F;
}

void NGProcessMeditationLevelUpdate() {
	// Gated again now that the rank reading is settled (the gate was removed
	// once to rule out "the env var isn't reaching the process", which it had).
	if (T4P_GETENV("T4P_DEBUG_MEDITATION") && (GlobalCounter % 60) == 0) {
		fprintf(stderr, "MEDITATION_POLL: GlobalCounter=%u is_this_level=%d rank=%d (ng_global_delta=%#x) last_seen_level=%d\n",
		        (uint32_t)GlobalCounter, NGIsMovementAtTheMonastery(), GetMeditationRank(),
		        ng_global_delta, last_seen_level);
		fflush(stderr);
	}

	if (!NGIsMovementAtTheMonastery()) {
		return;
	}

	// TEMP DEBUG (death-screen HUD-leak repro): force-queue the card at an
	// exact frame without needing to navigate to a real mat.
	if (const char* dbg_frame = T4P_GETENV("T4P_DEBUG_FORCE_CARD_AT")) {
		static bool fired = false;
		if (!fired && (int32_t)GlobalCounter >= atoi(dbg_frame)) {
			fired = true;
			card_rank_level = 1;
			card_frames_remaining = CARD_DURATION_FRAMES;
			// The popup image must be queued here too. This hook predates the
			// image half of the card, and without this it forced only the TEXT
			// - so an A/B capture of the image's appearance showed two frames
			// with no image in them at all and "no difference" read as "no
			// effect". Keep this in step with the real level-up path below.
			float dbg_cx, dbg_cy, dbg_cw, dbg_ch;
			MeditationCardRect(&dbg_cx, &dbg_cy, &dbg_cw, &dbg_ch);
			NGShowCardImageCentered((int16_t)MEDITATION_IMAGE_COMMAND_ID, CARD_DURATION_FRAMES, dbg_cx, dbg_cy, dbg_cw, dbg_ch);
			fprintf(stderr, "T4P_DEBUG_FORCE_CARD_AT: queued card + popup image at frame=%u\n", (uint32_t)GlobalCounter);
			fflush(stderr);
		}
	}

	// A level (re)load - including an explicit savegame restore, which
	// runs its own zero-then-restore sequence well after this point in
	// the boot sequence - can make ng_global_delta jump from whatever this
	// watcher last observed straight to its correct restored value. Without
	// this, that jump reads exactly like a genuine level-up and shows the
	// card for a value the player didn't just earn (confirmed via a real
	// test: loading a save already at Novice popped the card despite Lara
	// not being anywhere near a mat). g_texture_pool_generation (bumped on
	// every FreeTextures() - i.e. every level load) marks these moments;
	// hold off comparing for a short grace window afterward so any
	// pending restore has time to land, then resync silently instead of
	// celebrating.
	if (last_seen_texture_generation != g_texture_pool_generation) {
		last_seen_texture_generation = g_texture_pool_generation;
		reload_grace_frames = 30;
	}

	const int32_t meditation_rank = GetMeditationRank();

	if (reload_grace_frames > 0) {
		reload_grace_frames--;
		last_seen_level = meditation_rank;
		return;
	}

	if (last_seen_level < 0) {
		// First frame we ever see this level: just capture the baseline
		// (e.g. a savegame already at Novice) without celebrating it.
		last_seen_level = meditation_rank;
	} else if (meditation_rank > last_seen_level) {
		int32_t new_level = meditation_rank;
		if (new_level > MEDITATION_MAX_LEVEL) {
			new_level = MEDITATION_MAX_LEVEL;
		}

		card_rank_level = new_level;
		card_frames_remaining = CARD_DURATION_FRAMES;
		float cx, cy, cw, ch;
		MeditationCardRect(&cx, &cy, &cw, &ch);
		NGShowCardImageCentered((int16_t)MEDITATION_IMAGE_COMMAND_ID, CARD_DURATION_FRAMES, cx, cy, cw, ch);

		fprintf(stderr, "MEDITATION_LEVEL_UP: %d -> %d (rank %s)\n", last_seen_level, meditation_rank, MEDITATION_RANK_NAMES[card_rank_level]);
		fflush(stderr);

		// Each meditation mat may grant a rank only ONCE (the walkthrough
		// counts the level as "N of 8 mats meditated on"). The script data
		// itself only encodes that rule for one of the seven mats (its event
		// branch explicitly disables the mat's GlobalTrigger pair, ids
		// 0x2c8/0x2c9); the other six pairs are re-armable and would let the
		// player farm a single mat to max rank. Mirror the author's own
		// pattern for all of them: on a genuine rank-up, disable the pair of
		// the mat that granted it. That mat is identifiable without any
		// geometry: the pair's START trigger (even id) is single-shot-latched
		// (is_halted) only while Lara is still inside its radius - which she
		// must be, since leaving a mat stops its meditation timer - and any
		// previously-visited mat's latch was already cleared on walking away.
		// The disabled state persists through savegames like any other
		// GlobalTrigger state.
		for (int32_t mat_gt = 0x2bc; mat_gt <= 0x2c8; mat_gt += 2) {
			if (!ng_global_trigger_states[mat_gt].is_disabled && ng_global_trigger_states[mat_gt].is_halted) {
				ng_global_trigger_states[mat_gt].is_disabled = true;
				ng_global_trigger_states[mat_gt + 1].is_disabled = true;
				fprintf(stderr, "MEDITATION_MAT_RETIRED: GlobalTrigger pair %#x/%#x\n", mat_gt, mat_gt + 1);
				fflush(stderr);
			}
		}

		last_seen_level = meditation_rank;
	} else if (meditation_rank != last_seen_level) {
		// Decreased (e.g. a new game/level reset) - resync silently, no card.
		last_seen_level = meditation_rank;
	}

	if (card_frames_remaining > 0) {
		card_frames_remaining--;
	}
}

void NGHideMeditationLevelCard() {
	card_frames_remaining = 0;
	card_rank_level = -1;
}

namespace {

// One line of the card. `y` is a BASELINE (see the layout constants); `align`
// is FF_CENTER, FF_RJUSTIFY or 0. Falls back to the classic sprite font on the
// same contract every other TrueType call site here uses - if that path
// declines the string, draw it rather than nothing.
void CardDrawLine(int32_t x, int32_t y, uint32_t rgb, int32_t size, const char* text, uint16_t align) {
	NGSetTrueTypeStyle(false, false, true, true, 0.0F);
	if (NGPrintTrueTypeString(x, y, rgb, size, text, (uint16_t)(align | NG_TTF_FLAG_BASELINE_Y))) {
		return;
	}
	// The classic font takes y as the text TOP, not a baseline, so shift back
	// up by about the ascent to land in roughly the same place.
	PrintString(x, y - size, 0, text, align);
}

// The rank name, preferring the level's own pre-decorated string
// ("-=-=| Novice |=-=-") over the hardcoded table, so the card says whatever
// the level says. Returns a pointer into `buf`, or a static fallback name.
const char* MeditationRankName(int32_t level, char* buf, size_t buf_size) {
	const char* s = NGGetString((int16_t)((MEDITATION_RANK_STRING_BASE + level) | 0x8000));
	if (s && *s) {
		const char* a = strchr(s, '|');
		const char* b = a ? strrchr(s, '|') : NULL;
		if (a && b && b > a) {
			a++;
			while (a < b && *a == ' ') a++;
			while (b > a && b[-1] == ' ') b--;
			size_t n = (size_t)(b - a);
			if (n > 0 && n < buf_size) {
				memcpy(buf, a, n);
				buf[n] = '\0';
				return buf;
			}
		}
	}
	return (level >= 0 && level < MEDITATION_RANK_COUNT) ? MEDITATION_RANK_NAMES[level] : "";
}

} // namespace

void NGDrawMeditationLevelCard() {
	if (card_frames_remaining <= 0 || card_rank_level < 0) {
		return;
	}

	// Never draw over the pause/inventory/load-save menu - DrawGameInfo's
	// own top-level guard doesn't cover this (that menu renders as an
	// overlay on top of the still-running game view), confirmed via a real
	// screenshot showing this card's text bleeding through the scroll/
	// load-game screen.
	if (InventoryActive) {
		return;
	}

	// Same bleed-through, different overlay: S_Death()'s Load Game/Exit to
	// Title screen is its own modal loop over the last rendered game frame,
	// not gated by InventoryActive, so a card queued right before death
	// (e.g. a meditation rank-up on the fatal mat) kept counting down and
	// rendering on top of it for its full remaining duration.
	if (DeathMenuActive) {
		return;
	}

	// Drawn through the TrueType renderer in CL_GOLD with the same
	// gradient+outline styling as the narration and the AkyVMix panels, which
	// is what the reference shows. It used to go through PrintString with
	// palette colour 0, i.e. the classic sprite font in white - that was a
	// stand-in from before this port could render the level's real typeface,
	// and it is what made this card the one piece of text that still looked
	// wrong once everything else was fixed.
	//
	// Two things the old note here gave as reasons to hand-build the box were
	// classic-font problems that do not exist on this path: '|' rendering as
	// '1' (a glyph in that level's font page, not in the TrueType face), and
	// an already-decorated string getting re-wrapped into a garbled mess.
	const int32_t cx = phd_winwidth >> 1;
	int32_t size = phd_winheight * CARD_TEXT_PERMILLE / 1000;
	if (size < 8) {
		size = 8;
	}
	const uint32_t rgb = NGResolveClColor(CL_GOLD);

	CardDrawLine(cx, (int32_t)(phd_winheight * CARD_TITLE_BASELINE_FRAC),
	             rgb, size, CARD_TITLE_TEXT, FF_CENTER);

	if (card_rank_level >= 0 && card_rank_level <= MEDITATION_MAX_LEVEL) {
		const int32_t top_y = (int32_t)(phd_winheight * CARD_BOX_TOP_BASELINE_FRAC);
		const int32_t mid_y = (int32_t)(phd_winheight * CARD_BOX_MID_BASELINE_FRAC);
		const int32_t bot_y = (int32_t)(phd_winheight * CARD_BOX_BOT_BASELINE_FRAC);

		const int32_t box_w = (int32_t)(phd_winwidth * CARD_BOX_WIDTH_FRAC);
		const int32_t box_left = cx - box_w / 2;
		const int32_t box_right = cx + box_w / 2;

		// Repeat "-=" to fill the reference's box width rather than hardcoding
		// a character count: the count that fills it depends on the face's
		// advances, so a fixed count would drift the moment the face changes.
		char border[128];
		int32_t o = 0;
		NGSetTrueTypeStyle(false, false, true, true, 0.0F);
		const int32_t pair_w = NGMeasureTrueTypeString("-=", size);
		if (pair_w > 0) {
			int32_t pairs = box_w / pair_w;
			const int32_t max_pairs = (int32_t)(sizeof(border) - 2) / 2;
			if (pairs < 1) pairs = 1;
			if (pairs > max_pairs) pairs = max_pairs;
			for (int32_t i = 0; i < pairs; i++) {
				border[o++] = '-';
				border[o++] = '=';
			}
		}
		border[o++] = '-';
		border[o] = '\0';

		char name_buf[64];
		const char* name = MeditationRankName(card_rank_level, name_buf, sizeof(name_buf));

		CardDrawLine(cx, top_y, rgb, size, border, FF_CENTER);
		CardDrawLine(cx, bot_y, rgb, size, border, FF_CENTER);

		// The middle row is drawn as three pieces - left rule, centred name,
		// right rule - instead of one space-padded string. Padding with spaces
		// only lines up in a monospaced face; this one is proportional, so the
		// rules would sit at a different width than the borders above/below.
		NGSetTrueTypeStyle(false, false, true, true, 0.0F);
		const int32_t pipe_w = NGMeasureTrueTypeString("|", size);
		CardDrawLine(box_left, mid_y, rgb, size, "|", 0);
		CardDrawLine(box_right - pipe_w, mid_y, rgb, size, "|", 0);
		CardDrawLine(cx, mid_y, rgb, size, name, FF_CENTER);
	}
}

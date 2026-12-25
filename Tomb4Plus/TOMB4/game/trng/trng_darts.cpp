#include "../../tomb4/pch.h"
#include "trng_darts.h"
#include "trng_script_parser.h"
#include "trng.h"
#include "trng_triggergroup.h"
#include "../gameflow.h"
#include "../control.h"
#include "../lara.h"
#include "../objects.h"
#include "../../specific/3dmath.h"
#include "../../tomb4/mod_config.h"

// The dart emitters under TRNG (log 882). Tomb_NextGeneration.dll 1.3.0.7 (both installed
// builds of it) and Requiem's 1.2.2.7 have the same code; Coyote Creek 2's 1.2.2.6 differs
// where noted. TRNG installs five patches into the exe's dart code at start-up - the exe on
// disk is stock at all five sites in every installed game:
//
//   0x413E30 DartEmitterControl   patch 0xF2 = the whole routine, 0x100d90e0 (CC2 0x100a67db):
//            the stock routine with the record of the emitter's OCB (lookup 0x100ce11c, CC2
//            0x1009f223, record pointer left in 0x10679e20): the timer from the record (else
//            24), the dart's speed from it (else 256), the dart's OCB = the emitter's index
//            (else -1), DRT_NO_SMOKE drops the five puffs (the five GetRandomControl calls
//            stay) and the spit sound 325.
//   0x41403C DartsControl, Lara hit, after the exe's 25 hit points: patch 0xF3 -> 0x100d9325
//            (CC2 0x100a6a20) - NGCustDartsHitLara.
//   0x414082 DartsControl, the step: patch 0x143 -> 0x100da54c -> 0x100d0e08 - NGCustDartsStep.
//            CC2's build writes no patch at 0x414082 (its 0x143 is another routine): the
//            exe's own step.
//   0x41414C DartsControl, after GetHeight: patch 0xF4 -> 0x100d93d5 (CC2 0x100a6a96): at the
//            floor DRT_NO_SMOKE drops the four puffs (KillItem stays); in the air
//            DRT_ADD_EFFECT runs the AddEffect once on the dart (0x100ce1b7: the record
//            builder 0x1007c869 with no duration, then the executor 0x1004b3b9 - no emit /
//            pause cycle, no status gate).
//   0x48AF00 the dart's draw: patch 0xF5 -> 0x100d9466 (CC2 0x100a6b1b): DRT_HIDE_DART
//            draws nothing; else the two colour immediates of the exe's draw (0x48B0EB:
//            the tail's colour and both specular words; 0x48B121: the head's colour) are
//            the record's secondary / primary, reset to 0xff000000 / 0xff783c14 first.

const NG_CUST_DARTS *NGCustDartsForEmitter(int32_t item_number) {
	const int32_t level = gfCurrentLevel;
	if (!ng_script_is_trng || item_number < 0 || item_number >= ITEM_COUNT || level >= MAX_NG_LEVELS)
		return NULL;
	// 0x100ce11c: the OCB as an unsigned word against the record id as a signed one.
	const uint16_t ocb = (uint16_t)items[item_number].trigger_flags;
	if (!ocb)
		return NULL;
	for (uint32_t d = 0; d < ng_cust_darts_count[level]; d++) {
		if ((int32_t)ng_cust_darts[level][d].id == (int32_t)ocb)
			return &ng_cust_darts[level][d];
	}
	return NULL;
}

const NG_CUST_DARTS *NGCustDartsForDart(const ITEM_INFO *dart) {
	return dart->trigger_flags >= 0 ? NGCustDartsForEmitter(dart->trigger_flags) : NULL;
}

bool NGCustDartsTrace() {
	return T4P_GETENV("T4P_DEBUG_DARTS") != NULL;
}

// 0x100d9325 (1.3.0.7 / 1.2.2.7) and 0x100a6a20 (CC2's 1.2.2.6). The 1.2.2.7 build added the
// test of CUST_FIX_BUGS's BUGF_DART_NO_POISON_LARA (customize +0x68e bit 2, the port's
// darts_poison_fix) and, for the corrected poison, the write of 0x101 to Lara's poison - just
// over the 256 at which the wobble and the damage begin. After a first dart the draw pulls it
// back under 256 before it is shown (the target is only 160); it tells from the second dart in
// a row. Here it is never written over a larger value (log 883, the port's ruling).
void NGCustDartsHitLara(ITEM_INFO *dart) {
	const bool late = is_mod_trng_version_equal_or_greater_than_target(1, 2, 2, 7);
	const bool bug_fix = late && get_game_mod_level_misc_info(gfCurrentLevel)->darts_poison_fix;
	const NG_CUST_DARTS *rec = NGCustDartsForDart(dart);
	const int16_t poisoned = lara.poisoned, dpoisoned = lara.dpoisoned;
	const char *how;

	if (rec && (rec->flags & NG_DRT_PERFORM_TRIGGERGROUP)) {
		// The emitter's index is the TriggerGroup's conditional item, as for the ammo's
		// TriggerGroup (0x1036c19a; log 781).
		if (NGCustDartsTrace())
			fprintf(stderr, "DARTS: gc=%u dart %d hit Lara: TriggerGroup %d (emitter %d)\n", (uint32_t)GlobalCounter,
			        (int32_t)(dart - items), rec->trigger_group, dart->trigger_flags);
		NGStoreItemIndexConditional(dart->trigger_flags);
		NGTriggerGroupFunction((uint16_t)rec->trigger_group, TRIGGER_GROUP_EXECUTION_MULTIPLE);
	}

	if (rec && (rec->flags & NG_DRT_NO_POISON)) {
		how = "no poison";
	} else if (bug_fix || (rec && (rec->flags & NG_DRT_FIX_POISON_BUG))) {
		// DEVIATION, the port's ruling (log 883): the DLL writes 0x101 at every hit, so a
		// further dart lowered a poison already above it (measured 529 -> 257) for about a second. Here a
		// hit only raises it. Literal behaviour: T4P_DEBUG_DART_DLL_POISON=1.
		if (late && (lara.poisoned < 0x101 || T4P_GETENV("T4P_DEBUG_DART_DLL_POISON")))
			lara.poisoned = 0x101;
		lara.dpoisoned += 160;
		how = "corrected poison";
	} else {
		lara.poisoned += 160;
		how = "stock poison";
	}

	if (NGCustDartsTrace())
		fprintf(stderr, "DARTS: gc=%u dart %d hit Lara: record %d, %s (build %s, bug fix %d): poisoned %d -> %d, dpoisoned %d -> %d, hp %d\n",
		        (uint32_t)GlobalCounter, (int32_t)(dart - items), rec ? rec->id : -1, how, late ? "1.2.2.7+" : "1.2.2.6", bug_fix,
		        poisoned, lara.poisoned, dpoisoned, lara.dpoisoned, lara_item->hit_points);
}

// 0x100d0e08 with 0x1005731f: along the dart's facing only (its x rotation and its y are
// left alone), by the exe's sine table taken down to a scale of 1024 (an arithmetic
// shift) and times speed / 1024.0, cut towards zero (_ftol). The exe's own step is
// (speed * phd_sin) >> 14, rounded down: the two agree for the four right angles, at
// which every installed emitter stands.
bool NGCustDartsStep(ITEM_INFO *dart) {
	if (!ng_script_is_trng || !is_mod_trng_version_equal_or_greater_than_target(1, 2, 2, 7))
		return false;
	const int32_t speed = dart->speed;
	const int32_t s = phd_sin(dart->pos.y_rot) >> 4;
	const int32_t c = phd_cos(dart->pos.y_rot) >> 4;
	dart->pos.x_pos += (s * speed) / 1024;
	dart->pos.z_pos += (c * speed) / 1024;
	return true;
}

// T4P_DEBUG_DART_RECORD="id,flags,effect,speed,timer,primary,secondary,tg[;...]" appends
// records to the level's list the first time a level index starts (colours as 0xRRGGBB,
// -1 = the default; IGNORE in speed / timer is taken as typed - give the real values).
// T4P_DEBUG_DART_OCB="item:ocb[;...]" sets those items' OCB. Together they put a record
// on an installed emitter: no installed emitter asks for one.
void NGCustDartsLevelStart(int32_t level) {
	if (!ng_script_is_trng || level < 0 || level >= MAX_NG_LEVELS)
		return;

	static bool injected[MAX_NG_LEVELS];
	if (const char *spec = T4P_GETENV("T4P_DEBUG_DART_RECORD")) {
		if (!injected[level]) {
			injected[level] = true;
			for (const char *p = spec; p && *p && ng_cust_darts_count[level] < NG_CUST_DARTS_MAX; ) {
				long v[8] = { 0, 0, -1, 0x100, 0x18, -1, -1, -1 };
				char *end = (char *)p;
				for (int32_t i = 0; i < 8; i++) {
					v[i] = strtol(end, &end, 0);
					if (*end != ',')
						break;
					end++;
				}
				NG_CUST_DARTS r;
				r.id = (int16_t)v[0];
				r.flags = (uint16_t)v[1];
				r.add_effect = (int16_t)v[2];
				r.speed = (int16_t)v[3];
				r.timer = (int16_t)v[4];
				r.primary = v[5] == -1 ? 0xff783c14 : 0xff000000 | (uint32_t)v[5];
				r.secondary = v[6] == -1 ? 0xff000000 : 0xff000000 | (uint32_t)v[6];
				r.trigger_group = (int16_t)v[7];
				ng_cust_darts[level][ng_cust_darts_count[level]++] = r;
				const char *next = strchr(p, ';');
				p = next ? next + 1 : NULL;
			}
		}
	}

	if (const char *spec = T4P_GETENV("T4P_DEBUG_DART_OCB")) {
		for (const char *p = spec; p && *p; ) {
			int32_t item = -1, ocb = 0;
			if (sscanf(p, "%d:%d", &item, &ocb) == 2 && item >= 0 && item < level_items)
				items[item].trigger_flags = (int16_t)ocb;
			const char *next = strchr(p, ';');
			p = next ? next + 1 : NULL;
		}
	}

	if (!NGCustDartsTrace())
		return;
	for (uint32_t d = 0; d < ng_cust_darts_count[level]; d++) {
		const NG_CUST_DARTS &r = ng_cust_darts[level][d];
		fprintf(stderr, "DARTS: level %d record %d: flags %#x effect %d speed %d timer %d colours %#x / %#x TriggerGroup %d\n", level,
		        r.id, r.flags, r.add_effect, r.speed, r.timer, r.primary, r.secondary, r.trigger_group);
	}
	for (int32_t i = 0; i < level_items; i++) {
		if (items[i].object_number != DART_EMITTER && items[i].object_number != HOMING_DART_EMITTER)
			continue;
		const NG_CUST_DARTS *rec = NGCustDartsForEmitter(i);
		fprintf(stderr, "DARTS: level %d emitter item %d (slot %d) ocb %d -> record %d\n", level, i, items[i].object_number,
		        items[i].trigger_flags, rec ? rec->id : -1);
	}
}

#include "../../tomb4/pch.h"
#include "../../tomb4/legacy_saves.h"

#include "../control.h"
#include "../lara.h"
#include "../gameflow.h"

#include "trng.h"
#include "trng_condition.h"
#include "trng_flipeffect.h"
#include "trng_extra_state.h"
#include "trng_script_parser.h"
#include "trng_triggergroup.h"

// Returns appointment `index`'s OWN wait, in ticks. Our parser accumulates the
// script's relative waits into absolute times (and applies the seconds->ticks
// conversion for organizers without FO_TICK_TIME), so the wait TRNG compares
// against is the difference between consecutive entries.
static int32_t NGOrganizerAppointmentWait(const NG_ORGANIZER* organizer, int32_t index) {
	int32_t here = organizer->appointments[index].time;
	int32_t prev = (index > 0) ? organizer->appointments[index - 1].time : 0;
	int32_t wait = here - prev;
	return wait > 0 ? wait : 0;
}

int32_t NGOrganizerWaitForNextAppointment(int32_t record_id, const NG_ORGANIZER* organizer) {
	int32_t next = ng_organizer_states[record_id].next_appointment;
	if (!organizer || organizer->appointment_count == 0)
		return 0;
	if (next < 0 || next >= (int32_t)organizer->appointment_count)
		next = 0;
	return NGOrganizerAppointmentWait(organizer, next);
}

#if T4P_LEGACY_SAVES
// Savegame compatibility: convert a chunk-0x844D tick written by a build that had
// no next_appointment index. There, `current_tick` counted from the organizer's
// START and was compared for equality against the ABSOLUTE appointment times our
// parser accumulates; here it counts from the last appointment that FIRED. Because
// the absolute times are a prefix sum, the old value maps exactly: the pending
// appointment is the first one still ahead of the old clock, and the new clock is
// whatever is left over past the appointment before it.
void NGRestoreLegacyOrganizerTick(int32_t record_id, int32_t legacy_tick) {
	NG_LEVEL_RECORD_DATA* records = ng_levels[gfCurrentLevel].records;
	NG_ORGANIZER* organizer = NULL;
	if (records) {
		for (int32_t i = 0; i < records->organizer_count; i++) {
			if (records->organizer_table[i].record_id == record_id) {
				organizer = &records->organizer_table[i].record;
				break;
			}
		}
	}

	if (!organizer || organizer->appointment_count == 0) {
		ng_organizer_states[record_id].current_tick = legacy_tick;
		ng_organizer_states[record_id].next_appointment = 0;
		return;
	}

	int32_t next = (int32_t)organizer->appointment_count;
	for (uint32_t i = 0; i < organizer->appointment_count; i++) {
		if (organizer->appointments[i].time > legacy_tick) {
			next = (int32_t)i;
			break;
		}
	}

	if (next >= (int32_t)organizer->appointment_count) {
		// The old clock was already past the whole schedule. A looping organizer
		// wraps to the start; a one-shot one has nothing left to run.
		ng_organizer_states[record_id].next_appointment = 0;
		ng_organizer_states[record_id].current_tick = 0;
		if (!(organizer->flags & 0x02))
			ng_organizer_states[record_id].is_enabled = false;
		return;
	}

	int32_t prev_time = (next > 0) ? organizer->appointments[next - 1].time : 0;
	ng_organizer_states[record_id].next_appointment = next;
	ng_organizer_states[record_id].current_tick = legacy_tick - prev_time;
	if (ng_organizer_states[record_id].current_tick < 0)
		ng_organizer_states[record_id].current_tick = 0;
}
#endif

// Transcribed from Tomb_NextGeneration.dll's organizer processor at 0x1005c244.
// TRNG tests ONLY the appointment `next_appointment` points at, fires it when
// `elapsed >= its own wait`, then advances the index and restarts the clock - so
// at most ONE appointment runs per organizer per pass, and a late tick still
// fires (`>=`, not `==`) instead of being lost.
int32_t NGOrganizerElapsed(const NG_ORGANIZER_STATE *state) {
	const int64_t ticks = (int64_t)state->current_tick + state->clock_shift;
	return ticks > 0x3fffffff ? 0x3fffffff : (int32_t)ticks;
}

// Savegame memory 0x56, TRNG's CounterGame, set by a script (log 1253). The organizers tell the time by it, so a clock set
// FORWARD brings each running one nearer to its next step. Set BACK, TRNG's unsigned `now - start` (0x1005c2c4: jb) is
// huge and every running organizer performs its next step at once, whatever was left of its wait; corrected by the
// port's ruling: they keep the time they have waited. Each organizer takes the change in with its next step - one whose
// own group sets the clock too, after its wait has started afresh, as TRNG's.
void NGSetGameClock(uint32_t value) {
	const int64_t by = (int32_t)(value - ng_game_counter);
	ng_game_counter = value;
	const NG_LEVEL_RECORD_DATA *records = ng_levels[gfCurrentLevel].records;
	for (int32_t i = 0; records && i < (int32_t)records->organizer_count; i++) {
		const int32_t record_id = records->organizer_table[i].record_id;
		if (record_id < 0 || record_id >= MAX_NG_ORGANIZERS || (records->organizer_table[i].record.flags & NG_FO_DEMO_ORGANIZER))
			continue;
		NG_ORGANIZER_STATE *state = &ng_organizer_states[record_id];
		if (!state->is_enabled)
			continue;
		const int64_t shift = state->clock_shift + by;
		state->clock_shift = shift < 0 ? 0 : shift > 0x3fffffff ? 0x3fffffff : (int32_t)shift;
	}
}

void NGExecuteOrganizer(int32_t organizer_id) {
	NG_ORGANIZER* organizer = &ng_levels[gfCurrentLevel].records->organizer_table[organizer_id].record;
	int32_t record_id = ng_levels[gfCurrentLevel].records->organizer_table[organizer_id].record_id;
	NG_ORGANIZER_STATE* state = &ng_organizer_states[record_id];

	if (organizer->appointment_count == 0)
		return;

	state->current_tick = NGOrganizerElapsed(state);
	state->clock_shift = 0;

	int32_t next = state->next_appointment;
	if (next < 0 || next >= (int32_t)organizer->appointment_count)
		next = 0;

	int32_t wait = NGOrganizerAppointmentWait(organizer, next);

	if (T4P_GETENV("T4P_DEBUG_ORGANIZER_TICK_TRACE")) {
		if ((int32_t)atoi(T4P_GETENV("T4P_DEBUG_ORGANIZER_TICK_TRACE")) == record_id) {
			fprintf(stderr, "ORGANIZER_TICK_TRACE: record_id=%d tick=%d next=%d wait=%d appointment_count=%u\n",
			        record_id, state->current_tick, next, wait, organizer->appointment_count);
			fflush(stderr);
		}
	}

	if (state->current_tick >= wait) {
		if (T4P_GETENV("T4P_DEBUG_ORGANIZER_TICK_TRACE") &&
		    (int32_t)atoi(T4P_GETENV("T4P_DEBUG_ORGANIZER_TICK_TRACE")) == record_id) {
			fprintf(stderr, "ORGANIZER_TICK_TRACE: FIRING appointment i=%d wait=%d trigger_group=%d at tick=%d\n",
			        next, wait, organizer->appointments[next].trigger_group, state->current_tick);
			fflush(stderr);
		}

		NGTriggerGroupFunction(organizer->appointments[next].trigger_group, TRIGGER_GROUP_EXECUTION_MULTIPLE);

		int32_t new_next = next + 1;
		if (new_next >= (int32_t)organizer->appointment_count) {
			// FO_LOOP
			if (organizer->flags & 0x02) {
				new_next = 0;
			} else {
				state->is_enabled = false;
			}
		}

		// TRNG writes the schedule position back AFTER the group has run, and only
		// while the organizer is still enabled (0x1005c3c9 tests the enabled word
		// first). That asymmetry is load-bearing: a group that RESTARTS this same
		// organizer - Movement At The Monastery's chant organizer 67 fires flip 376
		// on itself mid-schedule (TG 707, +240) to resync the audio - has its
		// restart overwritten here, which is what keeps the rest of the schedule
		// (the chain-pull window at TG 728, +455) alive. A group that DISABLES this
		// organizer is a different field and survives, because of the guard.
		if (state->is_enabled) {
			state->next_appointment = new_next;
			state->current_tick = 0;
		}
	}

	// TRNG has no per-organizer counter - `elapsed` is derived from a global clock
	// that advances every pass. Incrementing unconditionally here reproduces that:
	// after a firing pass the clock reads 1 on the next pass, exactly as
	// `now+1 - reference_time(now)` does.
	state->current_tick += 1;
}

void NGProcessOrganizers() {
	if (ng_levels[gfCurrentLevel].records) {
		int32_t organizer_count = ng_levels[gfCurrentLevel].records->organizer_count;
		for (int32_t i = 0; i < organizer_count; i++) {
			int32_t record_id = ng_levels[gfCurrentLevel].records->organizer_table[i].record_id;

			// One that belongs to a demo is the demo player's (0x1005c244's test; log 1236).
			if (ng_levels[gfCurrentLevel].records->organizer_table[i].record.flags & NG_FO_DEMO_ORGANIZER)
				continue;

			if (ng_organizer_states[record_id].is_enabled) {
				NGExecuteOrganizer(i);
			}
		}
	}
}
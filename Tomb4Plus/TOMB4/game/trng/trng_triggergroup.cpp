#include "../../tomb4/pch.h"

#include "trng.h"
#include "trng_action.h"
#include "trng_condition.h"
#include "trng_env_condition.h"
#include "trng_flipeffect.h"
#include "trng_chocolatefan.h"
#include "trng_extra_state.h"
#include "trng_script_parser.h"
#include "../footprnt.h"
#include "trng_plugin_camera.h"   // Plugin_Camera's flipeffects (log 1112)
#include "trng_plugin_bass.h"     // Plugin_BASS's flipeffects (log 1121)
#include "trng_triggergroup.h"
#include "trng_akyvmix.h"
#include "trng_automaticfov.h"
#include "trng_classic_inventory.h"
#include "trng_chocolatefanflaresfx.h"
#include "trng_particlesystem.h"

#include "../gameflow.h"   // gfCurrentLevel, for the force-flipeffect hook
#include "../../tomb4/mod_config.h"
#include "../../specific/file.h"
#include "../control.h"
#include "../camera.h"
#include "../../tomb4/tomb4plus/t4plus_items.h"
#include "../../tomb4/tomb4plus/t4plus_inventory.h"
#include "../lara.h"
#include "../savegame.h"
#include "../flmtorch.h"
#include "trng_arithmetic.h"
#include "../objects.h"
#include "trng_flep_patches.h"
#include "trng_flep_triggers.h"
#include "trng_drones.h"
#include "trng_progressive_action.h"   // the camera record of a group (log 923)
#include "../../specific/function_stubs.h"   // GetRandomControl, Switch= (log 1189)
#include <vector>

// There is some ambiguity if the implementation of SINGLE_SHOT_RESUMED is implemented correctly for secondary data blocks
bool NGIsTriggerGroupDataResumed(NG_TRIGGER_GROUP_DATA* data) {
	return ((data->flags & TGROUP_SINGLE_SHOT_RESUMED) &&
	        is_mod_trng_version_equal_or_greater_than_target(1, 2, 2, 7));
}

int32_t ng_debug_executing_trigger_group = -1;

static bool NGTriggerGroupFunctionInner(uint32_t trigger_group_id, uint8_t execution_type);

bool NGTriggerGroupFunction(uint32_t trigger_group_id, uint8_t execution_type) {
	// See trng_triggergroup.h - keeps the executing-group id correct across
	// nested executions (flip 118 performing another group from inside one).
	int32_t previous_executing_trigger_group = ng_debug_executing_trigger_group;
	ng_debug_executing_trigger_group = (int32_t)trigger_group_id;

	// The "last trigger timer" is SCOPED to a TriggerGroup execution, exactly
	// as TRNG scopes it (group performer at 0x10076345: save the global into a
	// local, `mov dword ptr [0x1037169f], 0`, run the entries - only a
	// timer-field entry inside the group may set it again, at 0x100764c9 -
	// then restore the saved value at 0x10076a7b).
	//
	// Without this, an action performed from a TriggerGroup reads whatever
	// timer the last FLOORDATA trigger happened to carry. Coyote Creek 2's
	// Aquatlantis is the case that found it: the heavy trigger a rolling ball
	// lands on carries timer=4 and only enables an Organizer; twenty seconds
	// later that Organizer's last-but-one step opens a gate with action 26,
	// which then inherited the stale 4 and shut the gate again four seconds
	// after the cutscene ended.
	int32_t previous_last_trigger_timer = NGGetLastTriggerTimer();
	NGStoreLastTriggerTimer(0);

	bool result = NGTriggerGroupFunctionInner(trigger_group_id, execution_type);

	NGStoreLastTriggerTimer(previous_last_trigger_timer);
	ng_debug_executing_trigger_group = previous_executing_trigger_group;
	return result;
}

// One report per (level, TriggerGroup, entry) for a condition whose NGLE
// moveable id resolves to nothing.
//
// The condition itself is already handled correctly - `current_result` starts
// false and stays false, which is what TRNG does with an id its level does not
// define - so this is purely diagnostic. It used to fire from inside the log
// call every time the group ran: TRBiohazard's level3 polls one such group from
// a GT_CONDITION_GROUP GlobalTrigger, which is once a frame, and it wrote 9,543
// identical lines in a single play session. Same shape as the AkyVMix01
// condition-2 spam handled further down, and the same answer: keep the
// behaviour, report it once.
static bool NGShouldReportBadTargetIndex(uint32_t trigger_group_id, int32_t entry) {
	struct Reported {
		int32_t level;
		uint32_t group;
		int32_t entry;
	};
	static Reported seen[64];
	static int32_t seen_count = 0;
	static int32_t seen_level = -1;

	if (seen_level != gfCurrentLevel) {
		seen_level = gfCurrentLevel;
		seen_count = 0;
	}

	for (int32_t i = 0; i < seen_count; i++) {
		if (seen[i].group == trigger_group_id && seen[i].entry == entry)
			return false;
	}

	if (seen_count >= (int32_t)(sizeof(seen) / sizeof(seen[0])))
		return false;   // the list is full; stay quiet rather than start repeating

	seen[seen_count].level = gfCurrentLevel;
	seen[seen_count].group = trigger_group_id;
	seen[seen_count].entry = entry;
	seen_count++;
	return true;
}

// TRNG's first pass over a group it is about to perform (0x10075fa3, log 923).
// It looks at EVERY action entry of the group - whatever conditions stand before
// it, whichever side of an ELSE it is on - and from each action 41 ("activate
// <#> camera with (E) timer") and 42 ("set <#> moveable as target") it writes
// the floordata trigger that would do the same: `camera | 0x0400` and its timer
// word, `item | 0x1800`. The last one written gets the end bit. The list goes to
// the exe's RefreshCamera once (0x10076158; of use when the group is performed
// again while its camera is on) and then into an AZ_CAMERA_TARGET record
// (trng_progressive_action.cpp), which hands it to RefreshCamera every frame.
//
// TRNG copies the list into the record behind +8 without counting; from the
// ninth word on it runs over the record's target field and the next record.
// The port keeps the triggers that fit in the eight words there are.
static void NGTriggerGroupCameraRecord(const NG_TRIGGER_GROUP &group) {
	int16_t words[NG_CAMERA_TARGET_RECORD_WORDS] = {};
	int32_t count = 0, last = 0;
	int16_t camera_number = -1;
	int32_t target_item = -1;
	for (int32_t i = 0; i < group.data_size; i++) {
		const NG_TRIGGER_GROUP_DATA &entry = group.data[i];
		if (!(entry.flags & TGROUP_ACTION))
			continue;
		const uint8_t action = (uint8_t)(entry.timer & 0xff);
		if (action != ACTIVATE_CAMERA_WITH_TIMER && action != SET_MOVEABLE_AS_TARGET_FOR_CAMERA)
			continue;
		// the table of 0x1036c1ec; an id the level does not have reads -1
		const int32_t index = entry.object < NG_SCRIPT_ID_TABLE_SIZE ? ng_script_id_table[entry.object].script_index : -1;
		if (index < 0 || index > 0x3ff)
			continue;
		if (action == ACTIVATE_CAMERA_WITH_TIMER) {
			if (index >= number_cameras)
				continue;
			if (count + 2 > NG_CAMERA_TARGET_RECORD_WORDS)
				break;
			camera_number = (int16_t)index;
			last = count;
			words[count++] = (int16_t)(index | (TO_CAMERA << 10));
			words[count++] = (int16_t)((entry.timer >> 8) & 0x7f);
		} else {
			if (index >= level_items)
				continue;
			if (count + 1 > NG_CAMERA_TARGET_RECORD_WORDS)
				break;
			target_item = index;
			last = count;
			words[count++] = (int16_t)(index | (TO_TARGET << 10));
		}
	}
	if (!count)
		return;
	words[last] = (int16_t)(words[last] | 0x8000);
	RefreshCamera(0x3e00, words);
	NGCameraTargetRecordMake(words, count, camera_number, target_item);
}

// TRNG's item flags of a TriggerGroup entry - EseguiScriptTrigger, 1.3.0.7 0x1007599d (log 1206).
//
// One moveable index, ItemIndexTgroup (0x1036c196, `ng_item_index_tgroup`), is chosen by the
// flags of each entry TRNG performs, in this order (0x10075aa1 .. 0x10075d38):
//   0x0002 TGROUP_USE_TRIGGER_ITEM_INDEX       -> -1: the entry's own moveable
//   0x0004 TGROUP_USE_OWNER_ANIM_ITEM_INDEX    -> the moveable whose animation command ran last
//   0x0100 TGROUP_USE_EXECUTOR_ITEM_INDEX      -> the item that set off the last trigger
//   0x0001 TGROUP_USE_FOUND_ITEM_INDEX         -> the item the last condition found
//   0x0800 TGROUP_USE_ITEM_USED_BY_LARA_INDEX  -> the item Lara uses (NGFindItemUsedByLara)
// A source that is -1 leaves the index as it was (with an error line for 0x04, 0x01 and 0x800,
// none for 0x100). An action or condition with TGROUP_MOVEABLE then works on that index, if it
// is not -1, instead of its own moveable; a flipeffect hands it on as ItemIndexCurrent (what
// flipeffects 87 and 370 act on). The camera pass above ignores the flags, as TRNG's does.
//
// The index is cleared once a FRAME (NGFrameStart), not per group: TRNG's script reader gives
// every entry that is not a flipeffect and names none of the four sources the 0x0002 flag
// (0x10072c80; the source's comment: "if a trigger has no flag for which index to use, set the
// one for the trigger's index - a flipeffect should be spared"). So an action or condition uses
// a chosen moveable only when it carries the flag itself; a flipeffect after such an entry - in
// the same group or a later one in the same frame - inherits it. The manual's "the found index
// is used in all following triggers" describes the flag without that reader step.
// TRNG's three error lines (0x10164204 / 0x10164334 / 0x10164404), which it writes on every
// performance; here once per group entry and level, in the list the target reports use, keyed apart.
static void NGItemFlagError(const char *text, uint32_t group, int32_t entry) {
	if (NGShouldReportBadTargetIndex(group, 0x10000 | entry))
		NGLog(NG_LOG_TYPE_ERROR, "%s (TriggerGroup %u entry %d; reported once per group entry)", text, group, entry);
}

static void NGTriggerGroupItemFlags(uint16_t flags, uint32_t group, int32_t entry) {
	if (!(flags & TGROUP_FLIPEFFECT) &&
	        !(flags & (TGROUP_USE_FOUND_ITEM_INDEX | TGROUP_USE_OWNER_ANIM_ITEM_INDEX | TGROUP_USE_EXECUTOR_ITEM_INDEX |
	                   TGROUP_USE_ITEM_USED_BY_LARA_INDEX)))
		flags |= TGROUP_USE_TRIGGER_ITEM_INDEX;

	const int16_t before = ng_item_index_tgroup;
	if (flags & TGROUP_USE_TRIGGER_ITEM_INDEX)
		ng_item_index_tgroup = -1;
	if (flags & TGROUP_USE_OWNER_ANIM_ITEM_INDEX) {
		if (NGGetItemIndexAnimCommand() != -1)
			ng_item_index_tgroup = NGGetItemIndexAnimCommand();
		else
			NGItemFlagError("ERROR: cann't locate index of animcommand owner", group, entry);
	}
	if (flags & TGROUP_USE_EXECUTOR_ITEM_INDEX) {
		if (NGGetItemIndexEnabledTrigger() != -1)
			ng_item_index_tgroup = NGGetItemIndexEnabledTrigger();
	}
	if (flags & TGROUP_USE_FOUND_ITEM_INDEX) {
		// 1.3.1.0 gives every flipeffect the last STATIC found instead; see NGTriggerGroupFlipTimer.
		if (NGGetItemIndexConditional() != -1)
			ng_item_index_tgroup = NGGetItemIndexConditional();
		else
			NGItemFlagError("ERROR: cann't locate found movebale index from condition", group, entry);
	}
	if (flags & TGROUP_USE_ITEM_USED_BY_LARA_INDEX) {
		if (NGGetItemIndexUsedByLara() != -1)
			ng_item_index_tgroup = NGGetItemIndexUsedByLara();
		else
			NGItemFlagError("ERROR: missing index of last used item by Lara", group, entry);
	}

	// 0x10075d4b: a flipeffect hands the chosen moveable on as the current item.
	if ((flags & TGROUP_FLIPEFFECT) && ng_item_index_tgroup != -1)
		NGStoreItemIndexCurrent(ng_item_index_tgroup);

	// T4P_DEBUG_TG_ITEM=1: one line per entry whose flags chose or kept a moveable.
	static const bool dbg = T4P_GETENV("T4P_DEBUG_TG_ITEM") != nullptr;
	if (dbg && (before != -1 || ng_item_index_tgroup != -1 || (flags & 0x0905))) {
		fprintf(stderr, "TG_ITEM: gc=%u group=%u entry=%d flags=%#06x owner=%d executor=%d found=%d usedbylara=%d tgroup %d -> %d current=%d\n",
		        (uint32_t)GlobalCounter, group, entry, flags, (int32_t)NGGetItemIndexAnimCommand(),
		        (int32_t)NGGetItemIndexEnabledTrigger(), (int32_t)NGGetItemIndexConditional(),
		        (int32_t)NGGetItemIndexUsedByLara(), (int32_t)before, (int32_t)ng_item_index_tgroup,
		        (int32_t)NGGetItemIndexCurrent());
		fflush(stderr);
	}
}

// The moveable an action or condition with TGROUP_MOVEABLE works on (0x10075e08): the chosen
// one, else its own NGLE id through the level's table; NO_ITEM when that id names nothing.
static int16_t NGTriggerGroupEntryMoveable(const NG_TRIGGER_GROUP_DATA &entry) {
	if (ng_item_index_tgroup != -1)
		return ng_item_index_tgroup;
	return entry.object < NG_SCRIPT_ID_TABLE_SIZE ? ng_script_id_table[entry.object].script_index : (int16_t)NO_ITEM;
}

// The timer word a flipeffect of a TriggerGroup is performed with. In TRNG 1.3.1.0 TGROUP_USE_FOUND_ITEM_INDEX on one of the
// flipeffects that name a static (160-165, 174, 177, 180-190) puts the last static found there (IndexNgleStaticCondition,
// 0x1007a460; read by each handler through FoundIndexForStaticItem, 0x103ec85b); none found: an error line, the step's own.
// Three errors of that version are corrected (the port's ruling, log 1254):
//   - it hands EVERY such step the index of whatever moveable is current (0x1007a627) - Lara's, once a floor trigger has run
//     a flipeffect - so that a step without the flag works on another static than the one it names;
//   - a step with the flag that works on a MOVEABLE (87, 370) is given the static's number as an item index; here it gets
//     the moveable found last, as in 1.3.0.7 (NGTriggerGroupItemFlags);
//   - 166 takes the static's number for the id of its PARAM_MOVE_ITEM record; here it keeps the record it names.
// Up to 1.3.0.7 there is no such number: the flag leaves the static the step names.
static bool NGTriggerGroupTakesFoundStatic(const NG_TRIGGER_GROUP_DATA &entry) {
	if (!(entry.flags & TGROUP_FLIPEFFECT) || !(entry.flags & TGROUP_USE_FOUND_ITEM_INDEX) || entry.plugin_id != 0)
		return false;
	const int32_t flip = entry.object;
	const bool names_static = (flip >= STATIC_SHATTER && flip <= STATIC_REMOVE_TRANSPARENCY) || flip == STATIC_STOP_ALL_ROTATION_FOR_X_STATIC ||
	                          flip == STATIC_STOP_THE_MOTION_OF_X_STATIC ||
	                          (flip >= STATIC_EXPLODE && flip <= STATIC_VISIBILITY_RENDER_NEWLY_VISIBLE);
	return names_static && is_mod_trng_version_equal_or_greater_than_target(1, 3, 1, 0);
}

static int16_t NGTriggerGroupFlipTimer(const NG_TRIGGER_GROUP_DATA &entry, uint32_t group, int32_t index) {
	const int16_t own = (int16_t)(entry.timer & 0x7fff);
	if (!NGTriggerGroupTakesFoundStatic(entry))
		return own;
	if (ng_last_static_found == -1) {
		NGItemFlagError("ERROR: cann't locate found static index from condition", group, index);
		return own;
	}
	static const bool dbg = T4P_GETENV("T4P_DEBUG_TG_ITEM") != nullptr;
	if (dbg) {
		fprintf(stderr, "TG_ITEM: gc=%u group=%u entry=%d flipeffect %d on static %d found last (names %d)\n", (uint32_t)GlobalCounter, group, index,
		        (int32_t)entry.object, (int32_t)ng_last_static_found, (int32_t)own);
		fflush(stderr);
	}
	return ng_last_static_found;
}

static bool NGTriggerGroupFunctionInner(uint32_t trigger_group_id, uint8_t execution_type) {
	// TEMP DEBUG (bell-finale repro): one compact line per trigger-group
	// invocation. T4P_DEBUG_NG_TRACE below dumps every command too, which is
	// far too noisy to read a whole scene's choreography out of; this answers
	// "which groups fired, in what order" on its own.
	if (T4P_GETENV("T4P_DEBUG_TG_BRIEF")) {
		fprintf(stderr, "TG_FIRE: gc=%u id=%u\n", (uint32_t)GlobalCounter, trigger_group_id);
		fflush(stderr);
	}

	// TEMP DEBUG (Movement At The Monastery book-cutscene repro): trace
	// every trigger-group invocation and the raw command data it holds.
	if (T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
		NG_TRIGGER_GROUP &dbg_tg = *NGGetTriggerGroupOrEmpty(trigger_group_id);
		fprintf(stderr, "NGTRIGGERGROUP: id=%u execution_type=%u data_size=%d\n", trigger_group_id, execution_type, dbg_tg.data_size);
		for (int32_t di = 0; di < dbg_tg.data_size; di++) {
			fprintf(stderr, "  [%d] flags=%#06x object=%d timer=%#06x plugin_id=%u",
			        di, dbg_tg.data[di].flags, (int32_t)dbg_tg.data[di].object, dbg_tg.data[di].timer, dbg_tg.data[di].plugin_id);
			int32_t dbg_obj = dbg_tg.data[di].object;
			if (dbg_obj >= 0 && dbg_obj < NG_SCRIPT_ID_TABLE_SIZE) {
				int16_t dbg_item_idx = ng_script_id_table[dbg_obj].script_index;
				if (dbg_item_idx >= 0) {
					ITEM_INFO* dbg_item = T4PlusGetItemInfoForID(dbg_item_idx);
					if (dbg_item) {
						fprintf(stderr, " -> item=%d obj_num=%d room=%d pos=(%d,%d,%d)",
						        dbg_item_idx, dbg_item->object_number, dbg_item->room_number,
						        dbg_item->pos.x_pos, dbg_item->pos.y_pos, dbg_item->pos.z_pos);
					}
				}
			}
			fprintf(stderr, "\n");
		}
		fflush(stderr);
	}

	if (execution_type == TRIGGER_GROUP_EXECUTION_CONTINUOUS) {
		NGSetTriggerGroupContinuous(trigger_group_id, true);
	} else if (execution_type != TRIGGER_GROUP_EXECUTION_MULTIPLE && execution_type != TRIGGER_GROUP_EXECUTION_SINGLE) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "Unknown TriggerGroup execution type not implemented yet!");
		return false;
	}

	// The target is forgotten at the start of every group (0x1007627f). When a
	// group names its target AFTER its camera, TRNG's action 41 aims the first
	// frame at Lara and the record below brings the target in from the second;
	// `selected_camera` / `selected_target` (upstream) aim the first frame too.
	ng_camera_target_id = NO_ITEM;
	int16_t selected_camera = -1;
	int16_t selected_target = -1;

	// One action step: the action, and the camera / target bookkeeping of the
	// workaround above. `target` is a moveable's item index for a step with
	// TGROUP_MOVEABLE, the record's word as it stands for one without (log 904).
	// TRNG's entry routine (0x1007599d) hands either to the action performer with
	// flags 0x1000 only. (Upstream added SCANF_HEAVY, which action 41 took for a
	// heavy camera until log 923 and nothing read after it; dropped in log 1050.)
	auto perform_group_action = [&](int32_t target, uint16_t action_timer) {
		NGExecuteActionTrigger(0, action_timer, target, SCANF_SCRIPT_TRIGGER);

		// Workaround to some weird behaviour which allows cameras and targets to be assigned out of order from a script trigger.
		switch ((uint8_t)(action_timer & 0xff)) {
			case ACTIVATE_CAMERA_WITH_TIMER: {
				if (target < 0 || target >= number_cameras) {
					NGLog(NG_LOG_TYPE_ERROR, "Invalid camera number.");
					break;
				}

				if (camera.fixed[target].flags & 0x100)
					break;

				selected_camera = (int16_t)target;
				break;
			}
			case SET_MOVEABLE_AS_TARGET_FOR_CAMERA: {
				if (target < 0 || target >= ITEM_COUNT) {
					NGLog(NG_LOG_TYPE_ERROR, "Invalid camera target.");
					break;
				}

				selected_target = (int16_t)target;
				break;
			}
		}
	};

	NG_TRIGGER_GROUP &trigger_group = *NGGetTriggerGroupOrEmpty(trigger_group_id);
	int32_t index = 0;

	bool parsed_first_operation = false;
	bool operation_result = false;
	// The AND-chain's value just BEFORE the most recently EXECUTED non-OR
	// entry. A TGROUP_OR entry extends that entry into a parenthesized
	// OR-block - "A AND (B OR C)" - so it may only rescue a false result
	// that came from its own block (B), never one from an earlier part of
	// the chain (A). Movement At The Monastery's pickup-name dispatcher is
	// the proof: every branch is [near item X] AND [anim 135 OR anim 291],
	// and letting the OR'd anim-291 test run after "near item X" already
	// failed labelled every crouch-pickup in the level "Crocodile Cake"
	// (the first branch of its dispatch group).
	bool or_block_prefix_ok = true;

	// A TriggerGroup id the level never defines. The empty group runs no
	// entry, so the result is false - a GlobalTrigger conditioned on it never
	// fires, as on TRNG. Coyote Creek 2's Golden City has four GlobalTriggers
	// (10, 11, 12, 14) conditioned on group 76, which NO level of the game
	// defines - an authoring leftover, polled once a frame each. Report it
	// once per level (entry -1 in the shared dedupe list), not 470 times a run.
	// (By its record COUNT: a defined group can begin with a record whose flags are 0 - log 802.)
	if (trigger_group.data_size <= 0 && NGShouldReportBadTargetIndex(trigger_group_id, -1)) {
		NGLog(NG_LOG_TYPE_ERROR, "TriggerGroup %u is referenced but not defined in this level - it evaluates false (reported once per level)", trigger_group_id);
	}

	// The once-only gate belongs to the group's FIRST entry and is taken once,
	// before any entry runs - DLL performer 0x1007624e: `if (word[rec+6] &
	// 0x200) return`, then `if (word[entry0+2] & 0x408) word[entry0+2] |= 0x200`
	// at 0x10076384, and only then the entry loop, which never looks at those
	// bits again. In a later entry 0x08 and 0x400 mean nothing.
	//
	// Until log 710 this test sat inside the loop and ran for every entry. A
	// group that carried the bit on a later entry as well aborted there on its
	// very first run, having just marked itself spent at entry 0 - Movement At
	// The Monastery's TriggerGroup 85 (`9008 ... 9048 ...`) never reached its
	// ELSE branch - and one carrying it ONLY on a later entry ran its head every
	// time and cut itself short from the second run on.
	if (trigger_group.data_size > 0 &&
	        ((trigger_group.data[0].flags & TGROUP_SINGLE_SHOT) ||
	         NGIsTriggerGroupDataResumed(&trigger_group.data[0]))) {
		if (trigger_group.oneshot_triggered) {
			// A spent group answers TRUE - `mov eax, 1` at 0x1007633b - the value
			// a group has before any entry runs (0x100763c4), so a spent one-shot
			// never holds back a chain that asks for it (condition 15, a
			// GlobalTrigger's condition group, ENV_CONDITION_TRIGGER_GROUP, the
			// plugins' PerformTriggerGroup). False until log 821; no installed
			// script or level reads the result of a single-shot group.
			return true;
		}
		trigger_group.oneshot_triggered = true;
	}

	// 0x10076365: `if (camera.type != 5) first_pass(group)`, before any entry runs.
	if (camera.type != HEAVY_CAMERA)
		NGTriggerGroupCameraRecord(trigger_group);

	while (index < trigger_group.data_size) {
		if (trigger_group.data[index].flags & TGROUP_ELSE) {
			// ELSE
			if (operation_result == true) {
				break;
			} else {
				parsed_first_operation = false;
				operation_result = false;
				or_block_prefix_ok = true;
			}
		}

		if (trigger_group.data[index].flags == 0x0000)
			break;

		bool entry_is_or = (trigger_group.data[index].flags & TGROUP_OR) != 0;
		bool execute_entry;
		if (entry_is_or) {
			// This entry extends the previous entry's OR-block. It only runs
			// while that block's prefix held, and only if the block has not
			// already produced a true result.
			execute_entry = or_block_prefix_ok && operation_result == false;
		} else {
			execute_entry = operation_result == true || !parsed_first_operation;
			// Executed or skipped, a non-OR entry starts a new block: record
			// the chain value ahead of it so its OR tail knows whether it is
			// allowed to rescue a false result.
			or_block_prefix_ok = execute_entry;
		}

		if (execute_entry) {
			bool current_result = false;

			// TRNG's performer (0x1007599d): a record flagged TGROUP_COMMAND (both low
			// bits), or one with none of the three type bits, does nothing and counts
			// as done - a plugin's record too (log 802).
			const uint16_t entry_flags = trigger_group.data[index].flags;
			// A command record returns before the item flags; any other record - one with no
			// type bit too - takes them first (0x100759b5, 0x10075aa1; log 1206).
			if ((entry_flags & 3) != 3)
				NGTriggerGroupItemFlags(NGTriggerGroupTakesFoundStatic(trigger_group.data[index]) ? (uint16_t)(entry_flags & ~TGROUP_USE_FOUND_ITEM_INDEX) : entry_flags,
				                        trigger_group_id, index);
			if ((entry_flags & 3) == 3 || !(entry_flags & (TGROUP_FLIPEFFECT | TGROUP_ACTION | TGROUP_CONDITION_TRIGGER))) {
				current_result = true;
			} else if (trigger_group.data[index].plugin_id != 0) {
				int32_t t4_plugin_id = NGGetT4PluginID(trigger_group.data[index].plugin_id);
				char *plugin_string = NGGetPluginString(trigger_group.data[index].plugin_id);

				// Hand-authored AkyVMix02 support (see trng_akyvmix.h) — this
				// plugin isn't part of the generic builtin-plugin table
				// (its own behavior is level-specific, not a reusable
				// interface), so it's recognized here by name instead.
				bool akyvmix_handled = false;
				if (plugin_string && strstr(plugin_string, "AkyVMix02")) {
					if (trigger_group.data[index].flags & TGROUP_CONDITION_TRIGGER) {
						current_result = NGAkyVMix02Condition(trigger_group.data[index].timer & 0xff, trigger_group.data[index].object, (trigger_group.data[index].timer >> 8) & 0xff);
						akyvmix_handled = true;
					} else if (trigger_group.data[index].flags & TGROUP_FLIPEFFECT) {
						current_result = NGAkyVMix02FlipEffect(trigger_group.data[index].object, (int16_t)(trigger_group.data[index].timer & 0x7fff), 0);
						akyvmix_handled = true;
					}
				} else if (plugin_string && strstr(plugin_string, "AkyVMix03")) {
					// Flipeffect 603 only (the sound sample editor). Timer is
					// the Parameters record id and Extra the enable flag, packed
					// the usual (extra<<8)|timer way.
					if ((trigger_group.data[index].flags & TGROUP_CONDITION_TRIGGER) &&
					        NGAkyVMix03IsConditionImplemented(trigger_group.data[index].timer & 0xff)) {
						// Condition 109 (log 782): the distance between two objects.
						current_result = NGAkyVMix03Condition(trigger_group.data[index].timer & 0xff, trigger_group.data[index].object,
						                                      (trigger_group.data[index].timer >> 8) & 0xff);
						akyvmix_handled = true;
					} else if (trigger_group.data[index].flags & TGROUP_FLIPEFFECT) {
						uint16_t packed = (uint16_t)(trigger_group.data[index].timer & 0x7fff);
						if (NGAkyVMix03FlipEffect(trigger_group.data[index].object,
						                          (int16_t)(packed & 0xff),
						                          (int16_t)((packed >> 8) & 0xff))) {
							current_result = true;
							akyvmix_handled = true;
						}
					}
				} else if (plugin_string && strstr(plugin_string, "AkyVMix01")) {
					// The implemented ones are NGAkyVMix01IsConditionImplemented's; the rest
					// stay unhandled below.
					if (trigger_group.data[index].flags & TGROUP_CONDITION_TRIGGER) {
						uint16_t condition_code = trigger_group.data[index].timer & 0xff;
						if (NGAkyVMix01IsConditionImplemented(condition_code)) {
							// TRNG hands a plugin the moveable as an item, chosen as for its own
							// conditions (source 38539; log 1270).
							const int32_t item_index = (trigger_group.data[index].flags & TGROUP_MOVEABLE)
							                           ? (int32_t)NGTriggerGroupEntryMoveable(trigger_group.data[index]) : (int32_t)trigger_group.data[index].object;
							current_result = NGAkyVMix01Condition(condition_code, trigger_group.data[index].object, (trigger_group.data[index].timer >> 8) & 0xff, item_index);
							akyvmix_handled = true;
						} else if (condition_code < 116) {
							// The plugin's condition dispatcher only accepts
							// 116-255; anything below falls to its unhandled
							// path, which warns and returns 0x10 — CTRET flags
							// WITHOUT CTRET_IS_TRUE, i.e. faithfully FALSE.
							// ABC level 2 polls a mis-authored condition 2
							// from a GlobalTrigger every frame; without this
							// it spammed the log thousands of times a minute.
							current_result = false;
							akyvmix_handled = true;
						}
					} else if (trigger_group.data[index].flags & TGROUP_ACTION) {
						// Its four actions (log 1301); the moveable is chosen as for TRNG's own.
						const int32_t item_index = (trigger_group.data[index].flags & TGROUP_MOVEABLE)
						                           ? (int32_t)NGTriggerGroupEntryMoveable(trigger_group.data[index]) : (int32_t)trigger_group.data[index].object;
						if (NGAkyVMix01Action((uint16_t)(trigger_group.data[index].timer & 0xff), item_index, 0)) {
							current_result = true;
							akyvmix_handled = true;
						}
					} else if (trigger_group.data[index].flags & TGROUP_FLIPEFFECT) {
						if (NGAkyVMix01FlipEffect(trigger_group.data[index].object,
						                          (int16_t)(trigger_group.data[index].timer & 0xff),
						                          (int16_t)((trigger_group.data[index].timer >> 8) & 0xff))) {
							current_result = true;
							akyvmix_handled = true;
						}
					}
				} else if (plugin_string && strstr(plugin_string, "AutomaticFov")) {
					// Flipeffects only (the plugin registers no conditions or
					// actions); object = flip number, timer = its parameter.
					if (trigger_group.data[index].flags & TGROUP_FLIPEFFECT) {
						if (NGAutomaticFovFlipEffect(trigger_group.data[index].object,
						                             trigger_group.data[index].timer & 0x7fff)) {
							current_result = true;
							akyvmix_handled = true;
						}
					}
				} else if (plugin_string && strstr(plugin_string, "AODfanChocolateFanTR1") &&
				           NGChocolateFanTR1Build() != NG_TR1_BUILD_NONE) {
					// Flipeffects 1 / 2: the save crystals held to / from CurrentValue (log 1265).
					// No conditions, no actions.
					if (!(trigger_group.data[index].flags & TGROUP_CONDITION_TRIGGER) &&
					        (trigger_group.data[index].flags & TGROUP_FLIPEFFECT) &&
					        NGTR1CrystalsFlipEffect(trigger_group.data[index].object)) {
						current_result = true;
						akyvmix_handled = true;
					}
				} else if (NGIsFlepPluginName(plugin_string)) {
					// Plugin_FLEP and Plugin_FlexiblePatcher (log 1311, trng_flep_triggers.h). The whole word goes over:
					// what the plugins' Timer (its low byte) cuts off, their own descriptions offer.
					if (trigger_group.data[index].flags & TGROUP_CONDITION_TRIGGER) {
						current_result = NGFlepCondition(plugin_string, trigger_group.data[index].timer & 0xff, trigger_group.data[index].object, &akyvmix_handled);
					} else if (trigger_group.data[index].flags & TGROUP_ACTION) {
						// The submarine's six (log 1317); number 6 names an OCB, the others a moveable.
						const int32_t number = trigger_group.data[index].timer & 0xff;
						const int32_t object = (trigger_group.data[index].flags & TGROUP_MOVEABLE) && number != 6
						                       ? (int32_t)NGTriggerGroupEntryMoveable(trigger_group.data[index]) : (int32_t)trigger_group.data[index].object;
						if (NGFlepAction(plugin_string, number, object, 0)) {
							current_result = true;
							akyvmix_handled = true;
						}
					} else if (trigger_group.data[index].flags & TGROUP_FLIPEFFECT) {
						int32_t answer = 0;
						if (NGFlepFlipEffect(plugin_string, trigger_group.data[index].object, (uint16_t)trigger_group.data[index].timer,
						                     SCANF_SCRIPT_TRIGGER, &answer)) {
							current_result = true;
							akyvmix_handled = true;
						}
					}
				} else if (NGIsDronesPluginName(plugin_string)) {
					// Plugin_Drones (log 1318, trng_drones.h). No actions.
					if (trigger_group.data[index].flags & TGROUP_CONDITION_TRIGGER) {
						current_result = NGDronesCondition(trigger_group.data[index].timer & 0xff, trigger_group.data[index].object, (trigger_group.data[index].timer >> 8) & 0xff);
						akyvmix_handled = NGDronesHasTrigger(trigger_group.data[index].timer & 0xff, true);
					} else if (trigger_group.data[index].flags & TGROUP_FLIPEFFECT) {
						int32_t answer = 0;
						if (NGDronesFlipEffect(trigger_group.data[index].object, (uint16_t)trigger_group.data[index].timer, SCANF_SCRIPT_TRIGGER, &answer)) {
							current_result = true;
							akyvmix_handled = true;
						}
					}
				} else if (plugin_string && strstr(plugin_string, "footprints")) {
					// PlugIn_footprints: flipeffects only - 1 sets the maximum
					// number of prints, 2 removes them all (footprnt.cpp).
					if (trigger_group.data[index].flags & TGROUP_FLIPEFFECT) {
						// The plugin looks at Timer, the word's low byte (0x100015cd).
						if (NGFootprintsFlipEffect(trigger_group.data[index].object,
						                           trigger_group.data[index].timer & 0xff)) {
							current_result = true;
							akyvmix_handled = true;
						}
					}
				} else if (NGIsPluginCameraName(plugin_string) && NGPluginCameraPresent()) {
					// Plugin_Camera (log 1112): flipeffects 1-5 set up and switch its camera;
					// TRNG splits the record's third word as for a floordata trigger (Timer =
					// its low byte). No conditions, no actions.
					if (!(trigger_group.data[index].flags & TGROUP_CONDITION_TRIGGER) &&
					        (trigger_group.data[index].flags & TGROUP_FLIPEFFECT)) {
						NGPluginCameraFlipEffect(trigger_group.data[index].object, trigger_group.data[index].timer & 0xff);
						current_result = true;
						akyvmix_handled = true;
					}
				} else if (NGIsPluginBassName(plugin_string) && NGPluginBassPresent()) {
					// Plugin_BASS (log 1121): flipeffects 1-24 on its six channels; TRNG splits the record's
					// third word as for a floordata trigger (Timer its low byte, Extra the next seven bits -
					// the track is Timer + 256 x Extra). No conditions, no actions.
					if (!(trigger_group.data[index].flags & TGROUP_CONDITION_TRIGGER) &&
					        (trigger_group.data[index].flags & TGROUP_FLIPEFFECT)) {
						NGPluginBassFlipEffect(trigger_group.data[index].object, trigger_group.data[index].timer & 0xff,
						                       (trigger_group.data[index].timer >> 8) & 0x7f);
						current_result = true;
						akyvmix_handled = true;
					}
				} else if (plugin_string && strstr(plugin_string, "ClassicInventory")) {
					// Conditions first: the plugin's 100-105 space, all six in
					// NGCinvCondition since log 983; any other number falls
					// through to the unhandled path below so it still reports
					// itself.
					if (trigger_group.data[index].flags & TGROUP_CONDITION_TRIGGER) {
						bool cinv_condition_handled = false;
						bool cinv_result = NGCinvCondition(trigger_group.data[index].timer & 0xff,
						                                   trigger_group.data[index].object,
						                                   (trigger_group.data[index].timer >> 8) & 0xff,
						                                   &cinv_condition_handled);
						if (cinv_condition_handled) {
							current_result = cinv_result;
							akyvmix_handled = true;
						}
					}
					// The plugin's 700-series inventory-quantity flips; object
					// = flip number, timer = (extra<<8)|invobj packed as usual.
					if (!akyvmix_handled && (trigger_group.data[index].flags & TGROUP_FLIPEFFECT)) {
						uint16_t packed = (uint16_t)(trigger_group.data[index].timer & 0x7fff);
						if (NGCinvFlipEffect(trigger_group.data[index].object,
						                     packed & 0xff, (packed >> 8) & 0x7f)) {
							current_result = true;
							akyvmix_handled = true;
						}
					}
				} else if (plugin_string && strstr(plugin_string, "ChocolateFanFlareSFX")) {
					// Flipeffects only (the plugin's actions and conditions are the
					// SDK's warnings); object = flip number, the third word split
					// as for a floordata trigger (log 1122).
					// A number past its eight gets only the plugin's own warning (the
					// SDK template's), so it is no gap of the port's.
					if ((trigger_group.data[index].flags & TGROUP_FLIPEFFECT) && NGChocolateFanFlareSFXPresent()) {
						const uint16_t word = (uint16_t)trigger_group.data[index].timer;
						if (!NGChocolateFanFlareSFXFlipEffect(trigger_group.data[index].object,
						                                      word & 0xff, (word >> 8) & 0x7f)) {
							NGLog(NG_LOG_TYPE_PRINT,
							      "Plugin_ChocolateFanFlareSFX: flipeffect %d is not one of its eight - the plugin warns and does nothing",
							      (int32_t)trigger_group.data[index].object);
						}
						current_result = true;
						akyvmix_handled = true;
					}
				} else if (plugin_string && strstr(plugin_string, "ParticleSystem")) {
					// Plugin_ParticleSystem (log 844): one flipeffect, 1 = run the Lua
					// function or group bound to Timer | Extra << 8. TRNG's performer
					// hands the record's third word to 0x1007e99f (0x10075d63), which
					// splits it as for a floordata trigger; the plugin's answer is not
					// used. The plugin has no conditions or actions - such a record
					// falls to the unhandled report below.
					if (!(trigger_group.data[index].flags & TGROUP_CONDITION_TRIGGER) &&
					        (trigger_group.data[index].flags & TGROUP_FLIPEFFECT)) {
						NGParticleSystemFlipeffect(trigger_group.data[index].object, trigger_group.data[index].timer & 0x7fff);
						current_result = true;
						akyvmix_handled = true;
					}
				}

				if (akyvmix_handled) {
					// current_result already set above; fall through to the
					// shared NOT/OR/operation_result combination logic below.
				} else if ((trigger_group.data[index].flags & 0xF000) == 0x8000 || (trigger_group.data[index].flags & 0xF000) == 0x9000) {
					current_result = false;
				} else {
					current_result = true;
				}

				if (!akyvmix_handled) {
					if (t4_plugin_id != -1) {
						// Flipeffect
						if ((trigger_group.data[index].flags & 0xF000) == 0x2000) {
							// The item flags chose the current item above (log 1206).
							current_result = NGExecuteFlipEffect(0, trigger_group.data[index].object, NGTriggerGroupFlipTimer(trigger_group.data[index], trigger_group_id, index), SCANF_SCRIPT_TRIGGER);

							if (!current_result) {
								NGLog(NG_LOG_TYPE_ERROR, "Flipeffect returned false!");
								current_result = true;
							}
						} else {
							NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "Plugin callback is unsupported!");
						}
					} else {
						// Name the trigger the way the plugin's own .trg and the
						// census do. The raw-field version this replaced read
						// "trigger_id: 25 ... second_field:20", which names
						// NEITHER: 25 was the TRIGGER GROUP and 20 the
						// condition's TARGET. The number lives in the LOW BYTE
						// of the third field for a condition or an action, and
						// only a flipeffect keeps it in the second - the same
						// trap the parse-time report was fixed for, which this
						// runtime one never got.
						const uint16_t tg_flags = trigger_group.data[index].flags;
						const bool tg_is_condition = (tg_flags & 0x8000) != 0;
						const bool tg_is_action = !tg_is_condition && (tg_flags & 0x4000) != 0;
						const char *tg_kind = tg_is_condition ? "condition" : (tg_is_action ? "action" : "flipeffect");
						const int32_t tg_number = (tg_is_condition || tg_is_action)
						                          ? (int32_t)(trigger_group.data[index].timer & 0xff)
						                          : (int32_t)trigger_group.data[index].object;
						const int32_t tg_extra = (int32_t)((trigger_group.data[index].timer >> 8) & 0xff);

						if (plugin_string) {
							NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "TriggerGroup %u - unimplemented plugin trigger: %s %s %d (target/param %d, extra %d) (flags:0x%04x second_field:0x%x third_field:0x%x)",
							      trigger_group_id,
							      plugin_string,
							      tg_kind, tg_number,
							      ((int32_t)trigger_group.data[index].object), tg_extra,
							      tg_flags,
							      ((int32_t)trigger_group.data[index].object),
							      ((int32_t)trigger_group.data[index].timer));
						} else {
							NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "TriggerGroup %u - unimplemented plugin trigger: plugin_id %u %s %d (target/param %d, extra %d) (flags:0x%04x second_field:0x%x third_field:0x%x)",
							      trigger_group_id,
							      trigger_group.data[index].plugin_id,
							      tg_kind, tg_number,
							      ((int32_t)trigger_group.data[index].object), tg_extra,
							      tg_flags,
							      ((int32_t)trigger_group.data[index].object),
							      ((int32_t)trigger_group.data[index].timer));
						}
					}
				}
			} else {
				// ActionNG
				if (trigger_group.data[index].flags & TGROUP_ACTION) {
					if (trigger_group.data[index].flags & TGROUP_MOVEABLE) {

						// The moveable the item flags chose, else the entry's own (log 1206). The
						// bound matters: `object` is a full 16-bit NGLE id while the table holds
						// 8192 entries, so an id above that used to read past the array.
						const int16_t item_id = NGTriggerGroupEntryMoveable(trigger_group.data[index]);

						if (item_id == NO_ITEM) {
							// The script names a moveable this level does not
							// contain - authoring residue: the object was deleted
							// in NGLE, which frees its id, but the TriggerGroup
							// entry naming it stayed behind. TRNG does nothing
							// here either, so this is a diagnostic only; the rest
							// of the group still runs. Without the id in the
							// message this surfaced as the useless "NGAction 43:
							// item number 65535 out of range", 65535 being NO_ITEM
							// widened to the uint16_t parameter.
							if (NGShouldReportBadTargetIndex(trigger_group_id, index)) {
								const uint16_t act_flags = trigger_group.data[index].flags;
								NGLog(NG_LOG_TYPE_ERROR,
								      "TriggerGroup %u entry %d: action %u (extra %u) cannot resolve its target%s - "
								      "NGLE moveable id %u is not defined in this level (reads as -1 in the level's 0x8005 table). "
								      "Skipping this entry; reported once per group entry.",
								      trigger_group_id, index,
								      (uint32_t)(trigger_group.data[index].timer & 0xff),
								      (uint32_t)((trigger_group.data[index].timer >> 8) & 0xff),
								      (act_flags & 0x0905) ? " (its item flag found no item)" : "",
								      (uint32_t)trigger_group.data[index].object);
							}

						} else {
							if (T4P_GETENV("T4P_DEBUG_TG_ITEM")) {
								fprintf(stderr, "TG_TARGET: gc=%u group=%u entry=%d action %u on item %d (own id %u)\n",
								        (uint32_t)GlobalCounter, trigger_group_id, index, (uint32_t)(trigger_group.data[index].timer & 0xff),
								        (int32_t)item_id, (uint32_t)trigger_group.data[index].object);
								fflush(stderr);
							}
							perform_group_action(item_id, trigger_group.data[index].timer & 0x7fff);
						}

						if (!current_result) {
							current_result = true;
						}
					} else {
						// An action step WITHOUT TGROUP_MOVEABLE (log 904). TRNG's entry
						// routine 0x1007599d converts the target word through its moveable
						// table (0x1036c1ec) only when 0x1000 is set; without it the word
						// goes to the action performer (0x10001816 -> 0x100412ca) as it
						// stands - the raw index a floordata action trigger carries, which is
						// what actions on something other than a moveable take: 41 a fixed
						// camera, 45 a flyby sequence, 83 / 84 a static (TRNG hands 83's index
						// negated to its AddEffect routine; the port has no static AddEffect,
						// so 83 / 84 log "Unimplemented NGAction"). The step answers true, as
						// any action does (0x10075f9a). NGLE exports every action with 0x1000,
						// cameras and flybys included: none of 6,794 installed steps lacks it,
						// so such a step comes only from a hand-typed $4000.
						if (T4P_GETENV("T4P_DEBUG_TG_TRACE")) {
							fprintf(stderr, "T4P_DEBUG_TG_TRACE: group %u entry %d: action %u (extra %u) without the moveable flag, target %u as it stands\n",
							        trigger_group_id, index, (uint32_t)(trigger_group.data[index].timer & 0xff),
							        (uint32_t)((trigger_group.data[index].timer >> 8) & 0x7f), (uint32_t)trigger_group.data[index].object);
						}
						perform_group_action(trigger_group.data[index].object, trigger_group.data[index].timer & 0x7fff);
						if (!current_result) {
							current_result = true;
						}
					}
				} else if (trigger_group.data[index].flags & TGROUP_CONDITION_TRIGGER) {
					int32_t condition_index = -1;
					// ConditionNG (item id)
					if (trigger_group.data[index].flags & TGROUP_MOVEABLE) {
						// The moveable the item flags chose, else the entry's own (log 1206).
						condition_index = NGTriggerGroupEntryMoveable(trigger_group.data[index]);
					} else {
						// Without TGROUP_MOVEABLE the word goes to the condition as it stands;
						// the item flags only set the chosen index (0x10075dfa).
						condition_index = trigger_group.data[index].object;
					}

					if (condition_index >= 0) {
						bool test_restore = false;
						bool test_skip = false;
						int32_t repeat_type = 0;

						current_result = NGRunCondition(0, trigger_group.data[index].timer & 0xff, condition_index, (trigger_group.data[index].timer >> 8) & 0xff, &test_restore, &test_skip, &repeat_type, SCANF_SCRIPT_TRIGGER);
						if (T4P_GETENV("T4P_DEBUG_TG_ITEM")) {
							fprintf(stderr, "TG_TARGET: gc=%u group=%u entry=%d condition %u on %d (own id %u) -> %d\n",
							        (uint32_t)GlobalCounter, trigger_group_id, index, (uint32_t)(trigger_group.data[index].timer & 0xff),
							        condition_index, (uint32_t)trigger_group.data[index].object, (int32_t)current_result);
							fflush(stderr);
						}
					} else if (NGShouldReportBadTargetIndex(trigger_group_id, index)) {
						// current_result is already false, and stays false -
						// the condition simply cannot be satisfied. Name what
						// could not be resolved so the next reader does not
						// have to reverse the script to find out.
						const uint16_t cond_flags = trigger_group.data[index].flags;
						NGLog(NG_LOG_TYPE_ERROR,
						      "TriggerGroup %u entry %d: condition %u (extra %u) cannot resolve its target%s - "
						      "NGLE moveable id %u is not defined in this level (reads as -1 in the level's 0x8005 table). "
						      "Treating the condition as FALSE; reported once per group entry.",
						      trigger_group_id, index,
						      (uint32_t)(trigger_group.data[index].timer & 0xff),
						      (uint32_t)((trigger_group.data[index].timer >> 8) & 0xff),
						      (cond_flags & 0x0905) ? " (its item flag found no item)" : "",
						      (uint32_t)trigger_group.data[index].object);
					}
				} else if (trigger_group.data[index].flags & TGROUP_FLIPEFFECT) {
					// The item flags chose the current item above (log 1206).
					NGExecuteFlipEffect(0, trigger_group.data[index].object, NGTriggerGroupFlipTimer(trigger_group.data[index], trigger_group_id, index), SCANF_SCRIPT_TRIGGER);

					current_result = true;

				} else if (trigger_group.data[index].flags == 0x0000) {
					break;
				} else {
					NGLog(NG_LOG_TYPE_ERROR, "Unknown triggergroup command!");
					operation_result = false;
					break;
				}
			}

			if (trigger_group.data[index].flags & TGROUP_NOT)
				current_result = !current_result;

			if (trigger_group.data[index].flags & TGROUP_OR) {
				if (current_result == true)
					operation_result = true;
			} else {
				operation_result = current_result;
			}

			// NOTE: "single" execution (way 1) must NOT force operation_result
			// to true. It governs how often the group is performed, not its
			// condition logic - forcing true made every ELSE break out
			// immediately (operation_result true at an ELSE means "an earlier
			// branch succeeded, stop"), so any multi-branch group invoked from
			// floordata flip 118 way-1 executed only its first branch's
			// unconditional prefix. Movement At The Monastery's meditation-mat
			// pads (TG 197: relief glow + shootable-teapot activation) were
			// cut short exactly this way.

			parsed_first_operation = true;
		}
		index++;
	}

	if (operation_result == true) {
		trigger_group.was_executed = true;
	}

	if (selected_camera != NO_ITEM && selected_target != NO_ITEM) {
		ITEM_INFO *item = T4PlusGetItemInfoForID(selected_target);
		if (item) {
			camera.item = item;
		}
	}

	return operation_result;
}

// T4P_DEBUG_RUN_TRIGGER_GROUP="<frame>:<group id>[,<group id>...]" - execute
// real trigger groups at an exact frame. This runs the level's OWN authored
// records through the normal dispatcher, so unlike a per-feature force hook it
// proves the real path end to end rather than just the thing it forces. Added
// while verifying AkyVMix02 flipeffect 595, where the rank-up group (574) is
// otherwise only reachable by meditating on a mat in real play.
// T4P_DEBUG_RUN_TRIGGER_GROUP="<frame>:<id>[-<last id>][,<id>...][;<frame>:<id>...]"
// Runs real trigger groups at given frames, "700-790" as a range (log 1267). Several STAGES separated by ';' so a
// sequence can be reproduced - a level that starts something with one group and
// stops it with another needs both, at different frames, to be testable at all.
// T4P_DEBUG_TG_DEFINE="<id>:<flags>,<object>,<timer>[,<flags>,<object>,<timer>...][;<id>:...]" -
// from the first frame of a level on, the level's TriggerGroup <id> is these records (plugin 0),
// replacing one the script defines (log 1206: no installed script has the item flags 0x02 /
// 0x04 / 0x100 / 0x800). Numbers in C notation (0x...).
static void NGDebugDefineTriggerGroups() {
	const char *spec = T4P_GETENV("T4P_DEBUG_TG_DEFINE");
	static int32_t defined_level = -1;
	if (!spec || gfCurrentLevel == 0 || defined_level == gfCurrentLevel)
		return;
	defined_level = gfCurrentLevel;
	for (const char *p = spec; p && *p; ) {
		char *q = NULL;
		const long id = strtol(p, &q, 0);
		if (q && *q == ':') {
			NG_TRIGGER_GROUP *group = NGCreateTriggerGroup((uint32_t)id);
			if (group) {
				*group = NG_TRIGGER_GROUP();
				q++;
				uint16_t w[3];
				int32_t n = 0;
				while (*q && *q != ';' && group->data_size < NG_TRIGGER_GROUP_DATA_SIZE) {
					w[n++] = (uint16_t)strtol(q, &q, 0);
					if (*q == ',')
						q++;
					if (n == 3) {
						NG_TRIGGER_GROUP_DATA &d = group->data[group->data_size++];
						d.plugin_id = 0;
						d.flags = w[0];
						d.object = w[1];
						d.timer = w[2];
						n = 0;
					}
				}
				fprintf(stderr, "TG_DEFINE: level %d group %ld, %d records\n", gfCurrentLevel, id, group->data_size);
				fflush(stderr);
			}
		}
		const char *next = strchr(p, ';');
		p = next ? next + 1 : NULL;
	}
}

// T4P_DEBUG_TG_SOURCES="<frame>:<owner>,<executor>,<found>,<used by Lara>[;...]" - at that frame,
// just before T4P_DEBUG_RUN_TRIGGER_GROUP's groups of the same frame run, the four items the
// TriggerGroup item flags read (ItemIndexAnimCommand, ItemIndexEnabledTrigger,
// IndiceItemCondizione, ItemIndexUsedByLara); -2 leaves one as it is (log 1206).
// T4P_DEBUG_GIVE_TORCH=<gc> (log 1253): at that frame Lara has a burning torch in her hand, as if picked up and lit; the draw
// key throws it. While she has it: one line whenever what her left arm is doing (savegame memory 0x14) changes.
static void NGDebugGiveTorch() {
	static const char *spec = T4P_GETENV("T4P_DEBUG_GIVE_TORCH");
	if (!spec || !gfCurrentLevel || !objects[TORCH_ANIM].loaded)
		return;
	static bool given = false;
	static int32_t said = -1;
	if (!given && (int32_t)GlobalCounter >= atoi(spec)) {
		given = true;
		GetFlameTorch();
		lara.LitTorch = 1;
	}
	const int32_t now = given ? (lara.gun_type == WEAPON_TORCH ? NGNumericGetSavegameValue(0x14) : 100) : -1;
	if (now != said) {
		fprintf(stderr, "TORCH: gc=%u %s, memory 0x14 = %d, frame %d\n", (uint32_t)GlobalCounter,
		        lara.gun_type == WEAPON_TORCH ? "in hand" : "gone", NGNumericGetSavegameValue(0x14), (int32_t)lara.left_arm.frame_number);
		fflush(stderr);
		said = now;
	}
}

static void NGDebugSetTGSources() {
	const char *spec = T4P_GETENV("T4P_DEBUG_TG_SOURCES");
	if (!spec || gfCurrentLevel == 0)
		return;
	static bool fired[32];
	int32_t stage = 0;
	for (const char *p = spec; p && *p && stage < 32; stage++) {
		int32_t frame = 0, v[4] = { -2, -2, -2, -2 };
		if (sscanf(p, "%d:%d,%d,%d,%d", &frame, &v[0], &v[1], &v[2], &v[3]) == 5 && !fired[stage] &&
		        (int32_t)GlobalCounter >= frame) {
			fired[stage] = true;
			if (v[0] != -2) NGStoreItemIndexAnimCommand((int16_t)v[0]);
			if (v[1] != -2) NGStoreItemIndexEnabledTrigger((int16_t)v[1]);
			if (v[2] != -2) NGStoreItemIndexConditional((int16_t)v[2]);
			if (v[3] != -2) NGStoreItemIndexUsedByLara((int16_t)v[3]);
			fprintf(stderr, "TG_SOURCES: gc=%u owner=%d executor=%d found=%d usedbylara=%d tgroup=%d current=%d\n",
			        (uint32_t)GlobalCounter, (int32_t)NGGetItemIndexAnimCommand(), (int32_t)NGGetItemIndexEnabledTrigger(),
			        (int32_t)NGGetItemIndexConditional(), (int32_t)NGGetItemIndexUsedByLara(), (int32_t)ng_item_index_tgroup,
			        (int32_t)NGGetItemIndexCurrent());
			fflush(stderr);
		}
		const char *next = strchr(p, ';');
		p = next ? next + 1 : NULL;
	}
}

static void NGDebugRunTriggerGroup() {
	const char* spec = T4P_GETENV("T4P_DEBUG_RUN_TRIGGER_GROUP");
	if (!spec) {
		return;
	}

	#define NG_DEBUG_MAX_TG_STAGES 32
	static bool stage_fired[NG_DEBUG_MAX_TG_STAGES];

	char all[4096];
	strncpy(all, spec, sizeof(all) - 1);
	all[sizeof(all) - 1] = 0;

	int32_t stage = 0;
	char *stage_save = NULL;
	for (char *seg = strtok_r(all, ";", &stage_save); seg && stage < NG_DEBUG_MAX_TG_STAGES;
	     seg = strtok_r(NULL, ";", &stage_save), stage++) {
		if (stage_fired[stage]) {
			continue;
		}

		const char *list = strchr(seg, ':');
		if (!list) {
			continue;
		}
		if ((int32_t)GlobalCounter < atoi(seg)) {
			continue;
		}
		stage_fired[stage] = true;

		char buf[2048];
		strncpy(buf, list + 1, sizeof(buf) - 1);
		buf[sizeof(buf) - 1] = 0;
		char *group_save = NULL;
		for (char* tok = strtok_r(buf, ",", &group_save); tok; tok = strtok_r(NULL, ",", &group_save)) {
			const uint32_t first_id = (uint32_t)atoi(tok);
			const char *dash = strchr(tok, '-');
			const uint32_t last_id = dash ? (uint32_t)atoi(dash + 1) : first_id;
			for (uint32_t group_id = first_id; group_id <= last_id; group_id++) {
				fprintf(stderr, "T4P_DEBUG_RUN_TRIGGER_GROUP: GlobalCounter=%u executing group %u\n",
				        (uint32_t)GlobalCounter, group_id);
				fflush(stderr);
				NGTriggerGroupFunction(group_id, TRIGGER_GROUP_EXECUTION_SINGLE);
			}
		}
	}
}

// What Lara holds, after a forced inventory flipeffect (47..50, 96, 700..704): the
// fields as the engine stores them - a weapon's byte is PRESENT 1 | LASERSIGHT 4
// | AMMO1 8 ..., the shotgun counts in sixths of a shell, -1 is unlimited.
static void NGDebugPrintLaraInventory() {
	fprintf(stderr, "LARAINV: weapons pistols=%d uzi=%d shotgun=%d crossbow=%d grenade=%d revolver=%d | lasersight=%d binoculars=%d crowbar=%d"
	        " | ammo pistols=%d uzi=%d revolver=%d shotgun=%d/%d grenade=%d | flares=%d small=%d large=%d"
	        " | puzzle1=%d keys=%#x puzzlecombo=%#x examine1=%d skins=%d/%d gun_type=%d\n",
	        (int32_t)(uint8_t)lara.pistols_type_carried, (int32_t)(uint8_t)lara.uzis_type_carried, (int32_t)(uint8_t)lara.shotgun_type_carried,
	        (int32_t)(uint8_t)lara.crossbow_type_carried, (int32_t)(uint8_t)lara.grenade_type_carried, (int32_t)(uint8_t)lara.sixshooter_type_carried,
	        (int32_t)lara.lasersight, (int32_t)lara.binoculars, (int32_t)lara.crowbar,
	        (int32_t)lara.num_pistols_ammo, (int32_t)lara.num_uzi_ammo, (int32_t)lara.num_revolver_ammo,
	        (int32_t)lara.num_shotgun_ammo1, (int32_t)lara.num_shotgun_ammo2, (int32_t)lara.num_grenade_ammo1,
	        (int32_t)lara.num_flares, (int32_t)lara.num_small_medipack, (int32_t)lara.num_large_medipack,
	        (int32_t)lara.puzzleitems[0], (uint32_t)lara.keyitems, (uint32_t)lara.puzzleitemscombo, (int32_t)lara.examine1,
	        (int32_t)lara.small_water_skin, (int32_t)lara.big_water_skin, (int32_t)lara.gun_type);
	fflush(stderr);
}

// The six TRNG text variables, for the forced text flipeffects and conditions
// (log 1186). Printed with their length so an empty one is visible.
static void NGDebugPrintTextVariables(const char *when, int32_t number) {
	const uint16_t codes[6] = { 0x20, 0x21, 0x22, 0x23, 0x400, 0x1000 };
	const char *names[6] = { "Text1", "Text2", "Text3", "Text4", "LastInputText", "BigText" };
	fprintf(stderr, "NGTEXT: gc=%u %s %d:", (uint32_t)GlobalCounter, when, number);
	for (int32_t i = 0; i < 6; i++) {
		const char *t = (const char *)NGTextVariable(codes[i], NULL);
		fprintf(stderr, " %s(%u)=\"", names[i], (uint32_t)strlen(t));
		for (const char *c = t; *c; c++) {
			if (*c == '\n') fputs("\\n", stderr);
			else fputc(*c, stderr);
		}
		fputc('"', stderr);
	}
	fputc('\n', stderr);
	fflush(stderr);
}

// T4P_DEBUG_LARA_ANIM_STEPS=1 (log 1248): what a forced flipeffect makes of Lara's animation,
// for tools/dll_twin/laraanims_dll.py - the level's slots and animations once, then her five
// fields before and after each forced flipeffect.
static void NGDebugPrintLaraAnimation(const char *when) {
	if (!T4P_GETENV("T4P_DEBUG_LARA_ANIM_STEPS"))
		return;
	static bool layout_printed = false;
	if (!layout_printed) {
		layout_printed = true;
		fprintf(stderr, "ANIMSLOTS:");
		for (int32_t i = 0; i < NUMBER_OBJECTS; i++)
			if (objects[i].loaded || objects[i].anim_index)
				fprintf(stderr, " %d:%d:%d", i, (int32_t)objects[i].anim_index, objects[i].loaded ? 1 : 0);
		fprintf(stderr, "\nANIMTABLE:");
		for (int32_t i = 0; i < num_anims; i++)
			fprintf(stderr, " %d,%d,%d,%d,%d", (int32_t)(uint16_t)anims[i].interpolation, (int32_t)anims[i].current_anim_state,
			        anims[i].velocity, (int32_t)anims[i].frame_base, (int32_t)anims[i].frame_end);
		fputc('\n', stderr);
	}
	fprintf(stderr, "LARAANIM: gc=%u %s: anim %d frame %d state %d goal %d speed %d\n", (uint32_t)GlobalCounter, when,
	        (int32_t)lara_item->anim_number, (int32_t)lara_item->frame_number, (int32_t)lara_item->current_anim_state,
	        (int32_t)lara_item->goal_anim_state, (int32_t)lara_item->speed);
	fflush(stderr);
}

// T4P_DEBUG_FORCE_FLIPEFFECT="<frame>:<number>[,<T>[,<E>]][;<frame>:<number>...]"
// Fires real flipeffects through the normal dispatcher, in STAGES separated by
// ';' so a sequence can be reproduced. Most triggers that remain unimplemented
// sit on floordata deep inside games we cannot reach headlessly, or on HEAVY
// triggers a moveable must step on.

static void NGDebugForceFlipEffect() {
	const char *spec = T4P_GETENV("T4P_DEBUG_FORCE_FLIPEFFECT");
	if (!spec || gfCurrentLevel == 0) {
		return;
	}

	// 24 stages / 1024 characters until log 1187, whose memory-zone test needed
	// about eighty; a stage past the limit is dropped with a line saying so.
	// (512 / 16384 since log 1247, whose mesh sequences are compared with TRNG's step by step.)
	#define NG_DEBUG_MAX_FLIP_STAGES 512
	static bool stage_fired[NG_DEBUG_MAX_FLIP_STAGES];
	static bool overflow_reported = false;

	char all[16384];
	strncpy(all, spec, sizeof(all) - 1);
	all[sizeof(all) - 1] = 0;

	if (!overflow_reported && (strlen(spec) >= sizeof(all) - 1)) {
		fprintf(stderr, "T4P_DEBUG_FORCE_FLIPEFFECT: the list is longer than %d characters - the rest is dropped\n", (int)sizeof(all) - 1);
		overflow_reported = true;
	}

	int32_t stage = 0;
	char *save = NULL;
	char *seg = strtok_r(all, ";", &save);
	for (; seg && stage < NG_DEBUG_MAX_FLIP_STAGES;
	     seg = strtok_r(NULL, ";", &save), stage++) {
		if (stage_fired[stage]) {
			continue;
		}

		int32_t frame = 0, number = 0, t = 0, e = 0;
		if (sscanf(seg, "%d:%d,%d,%d", &frame, &number, &t, &e) < 2) {
			continue;
		}
		if ((int32_t)GlobalCounter < frame) {
			continue;
		}
		stage_fired[stage] = true;

		if (number >= 700 && number <= 708) {
			// ClassicInventory's own flip space (NGCinvFlipEffect) isn't reachable
			// through the stock dispatcher at all - it only fires via a
			// TriggerGroup record carrying plugin_id==2, which no installed
			// level's script has ever been found to author (log 433). This is
			// the only way to exercise it headlessly: <T>=item_index (our INV_
			// enum, newinv.h), <E>=qty for 700/701/702.
			NGCinvFlipEffect(number, t, e);
			fprintf(stderr, "T4P_DEBUG_FORCE_FLIPEFFECT: gc=%u fired CINV flipeffect %d item_index=%d qty=%d\n",
			        (uint32_t)GlobalCounter, number, t, e);
			fflush(stderr);
			NGDebugPrintLaraInventory();
			continue;
		}

		if (number >= 500 && number <= 599) {
			// Plugin_AkyVMix01's flip space: like ClassicInventory's it is only
			// reached from a TriggerGroup record carrying the plugin's id.
			const bool handled = NGAkyVMix01FlipEffect((uint16_t)number, (int16_t)(t & 0xff), (int16_t)(e & 0xff));
			fprintf(stderr, "T4P_DEBUG_FORCE_FLIPEFFECT: gc=%u fired AkyVMix01 flipeffect %d with <&>=%d (E)=%d - %s\n",
			        (uint32_t)GlobalCounter, number, t, e, handled ? "handled" : "NOT handled");
			fflush(stderr);
			continue;
		}

		int16_t full_timer = (int16_t)(((e & 0xff) << 8) | (t & 0xff));
		uint16_t flags_before = gfLevelFlags;
		NGDebugPrintMeshTable("before");
		NGDebugPrintLaraAnimation("before");
		NGPerformTRNGFlipEffect((uint16_t)number, full_timer, 0);
		// gfLevelFlags is reported because several of the effects worth forcing
		// are flag toggles with no other visible trace in a headless run.
		fprintf(stderr, "T4P_DEBUG_FORCE_FLIPEFFECT: gc=%u fired flipeffect %d with <&>=%d (E)=%d  gfLevelFlags %#06x -> %#06x\n",
		        (uint32_t)GlobalCounter, number, t, e, flags_before, gfLevelFlags);
		fflush(stderr);
		char mesh_step[48];
		snprintf(mesh_step, sizeof(mesh_step), "after %d,%d,%d", number, t, e);
		NGDebugPrintMeshTable(mesh_step);
		NGDebugPrintLaraAnimation(mesh_step);
		// ... and after the savegame-memory writes (246..250) and the variable
		// arithmetic (232..253), which can reach the same fields.
		if ((number >= 47 && number <= 50) || number == 96 || (number >= 232 && number <= 253)) {
			NGDebugPrintLaraInventory();
			fprintf(stderr, "LARAMEM: pickups=%#x quest=%#x scarab=%d blind=%d ammo_used=%u | current value %d\n",
			        (uint32_t)lara.pickupitems, (uint32_t)(uint16_t)lara.questitems, (int32_t)lara.beetle_uses,
			        (int32_t)lara.blindTimer, (uint32_t)savegame.Game.AmmoUsed, NGNumericGetVariable(0x800));
			fflush(stderr);
		}
		// The variable and memory family (log 1185): CurrentValue, the two TRNG
		// timers, and <&> in the one zone the flipeffect writes - each getter logs
		// a field it does not model, so only the right one is asked.
		// The text family (log 1186) prints the six text variables instead.
		const bool text_family = (number >= 238 && number <= 240) || number == 242 || number == 243 || number == 410;
		if (text_family)
			NGDebugPrintTextVariables("after flipeffect", number);
		if (((number >= 232 && number <= 410) || (number >= 434 && number <= 436)) && !text_family) {
			// Which zone <&> names. 244 / 245 copy BETWEEN a variable (<&>) and a
			// savegame field ((E)), so their <&> is a variable; 292 / 307 take a
			// slot / an animation number, no variable at all (log 1187 - reading
			// those as a variable or a savegame field put false "unimplemented"
			// lines into a test log).
			const bool savegame_zone = (number >= 246 && number <= 250) || number == 254 || number == 262 ||
			                           number == 273 || number == 274;
			const bool item_zone = (number >= 255 && number <= 261 && number != 256 && number != 257) || number == 275 || number == 276;
			const bool no_variable = number == 292 || number == 307 || number == 434;   // 434's <&> is an operation
			const int32_t value = no_variable ? (int32_t)(uint16_t)full_timer
			                    : savegame_zone ? NGNumericGetSavegameValue((uint32_t)t)
			                    : item_zone ? NGGetSelectedItemMemory((uint32_t)t) : NGNumericGetVariable((uint32_t)t);
			fprintf(stderr, "NGVARS: gc=%u after flipeffect %d: CurrentValue=%d %s<&>=%d global_timer=%d local_timer=%d\n",
			        (uint32_t)GlobalCounter, number, NGNumericGetVariable(0x800),
			        no_variable ? "number " : savegame_zone ? "savegame" : item_zone ? "item" : "variable", value,
			        (int32_t)ng_global_timer, (int32_t)ng_local_timer);
			fflush(stderr);
		}
	}

	if (seg && !overflow_reported) {
		fprintf(stderr, "T4P_DEBUG_FORCE_FLIPEFFECT: more than %d stages - the rest is dropped\n", NG_DEBUG_MAX_FLIP_STAGES);
		overflow_reported = true;
	}
}

// T4P_DEBUG_PLUGIN_FLIPEFFECT="<frame>:<fd|fs|tg|ts|as>,<level plugin id>,<number>,<timer word>[,<one-shot 0|1>][;...]"
// A plugin flipeffect through the engine's own routes (log 844) - no installed
// level has a floordata plugin trigger, and no installed script a TriggerGroup
// record of Plugin_ParticleSystem. <level plugin id> is the id the level's
// chunk 0x8047 gives the plugin (the byte a floor-ID table would hold); it goes
// through NGResolveLevelPluginID like a floordata trigger's. "fd" then calls
// NGExecuteFlipEffect as the floordata scan does (SCANF_FLOOR_DATA, plus the
// one-shot button when asked) and prints the repeat rule; "tg" makes a one-
// record TriggerGroup 65000 {that plugin, TGROUP_FLIPEFFECT, number, timer}
// and performs it. "ts" is "tg" with the SCRIPT's id of the plugin in place of
// the level's (a TriggerGroup record names it so; log 1112 - no installed level's
// chunk 0x8047 names a plugin at all). "fs" is "fd" with the script's id, "as" a floordata ACTION of it: <number> on the item
// <timer word> (log 1301).
static void NGDebugPluginFlipEffect() {
	const char *spec = T4P_GETENV("T4P_DEBUG_PLUGIN_FLIPEFFECT");
	if (!spec || gfCurrentLevel == 0) {
		return;
	}

	#define NG_DEBUG_MAX_PLUGIN_FLIP_STAGES 8
	static bool stage_fired[NG_DEBUG_MAX_PLUGIN_FLIP_STAGES];

	char all[512];
	strncpy(all, spec, sizeof(all) - 1);
	all[sizeof(all) - 1] = 0;

	int32_t stage = 0;
	char *save = NULL;
	for (char *seg = strtok_r(all, ";", &save); seg && stage < NG_DEBUG_MAX_PLUGIN_FLIP_STAGES;
	     seg = strtok_r(NULL, ";", &save), stage++) {
		if (stage_fired[stage]) {
			continue;
		}

		int32_t frame = 0, level_plugin_id = 0, number = 0, word = 0, one_shot = 0;
		char route[4] = {0};
		if (sscanf(seg, "%d:%2[a-z],%d,%d,%d,%d", &frame, route, &level_plugin_id, &number, &word, &one_shot) < 5) {
			continue;
		}
		if ((int32_t)GlobalCounter < frame) {
			continue;
		}
		stage_fired[stage] = true;

		const int32_t script_id = route[1] == 's' ? level_plugin_id : NGResolveLevelPluginID(level_plugin_id);
		const char *name = (script_id > 0 && script_id < MAX_NG_PLUGINS) ? NGGetPluginString((int16_t)script_id) : NULL;
		fprintf(stderr, "PLUGINFLIP: gc=%u level plugin id %d -> script id %d (%s)\n",
		        (uint32_t)GlobalCounter, level_plugin_id, script_id, name ? name : "none");

		if (!strcmp(route, "as")) {
			const int32_t repeat = NGExecuteActionTrigger((uint16_t)script_id, (uint16_t)number, word, SCANF_FLOOR_DATA | (one_shot ? SCANF_BUTTON_ONE_SHOT : 0));
			fprintf(stderr, "PLUGINFLIP: floordata action %d on item %d -> repeat rule %d\n", number, word, repeat);
		} else if (!strcmp(route, "fd") || !strcmp(route, "fs")) {
			uint32_t flags = SCANF_FLOOR_DATA | (one_shot ? SCANF_BUTTON_ONE_SHOT : 0);
			int32_t repeat = NGExecuteFlipEffect((uint16_t)script_id, (uint16_t)number, (int16_t)word, flags);
			fprintf(stderr, "PLUGINFLIP: floordata flipeffect %d timer word %#x -> repeat rule %d\n", number, word, repeat);
		} else if (!strcmp(route, "tg") || !strcmp(route, "ts")) {
			NG_TRIGGER_GROUP *group = NGCreateTriggerGroup(65000);
			if (group) {
				memset(group, 0, sizeof(*group));
				group->data[0].plugin_id = (uint16_t)script_id;
				group->data[0].flags = TGROUP_FLIPEFFECT;
				group->data[0].object = (uint16_t)number;
				group->data[0].timer = (uint16_t)word;
				group->data_size = 1;
				bool result = NGTriggerGroupFunction(65000, TRIGGER_GROUP_EXECUTION_SINGLE);
				fprintf(stderr, "PLUGINFLIP: TriggerGroup 65000 flipeffect %d timer word %#x -> %s\n", number, word, result ? "true" : "false");
			}
		}
		fflush(stderr);
	}
}

// T4P_DEBUG_FORCE_ACTION="<frame>:<action>,<item>[,<E>][;<frame>:<action>,...]"
// The action-trigger sibling of T4P_DEBUG_FORCE_FLIPEFFECT, in the same STAGES
// form. Added for NG action 80 (circular turning), whose only use anywhere is a
// HEAVY trigger under an offstage rolling ball in Coyote Creek 2's Aquatlantis -
// it fires once, early, and a savegame taken afterwards can never re-fire it.
static void NGDebugForceAction() {
	const char *spec = T4P_GETENV("T4P_DEBUG_FORCE_ACTION");
	if (!spec || gfCurrentLevel == 0) {
		return;
	}

	#define NG_DEBUG_MAX_ACTION_STAGES 400   // 8 until log 1251
	static bool stage_fired[NG_DEBUG_MAX_ACTION_STAGES];

	static char all[8192];
	strncpy(all, spec, sizeof(all) - 1);
	all[sizeof(all) - 1] = 0;

	int32_t stage = 0;
	char *save = NULL;
	for (char *seg = strtok_r(all, ";", &save); seg && stage < NG_DEBUG_MAX_ACTION_STAGES;
	     seg = strtok_r(NULL, ";", &save), stage++) {
		if (stage_fired[stage]) {
			continue;
		}

		int32_t frame = 0, action = 0, item = 0, e = 0;
		if (sscanf(seg, "%d:%d,%d,%d", &frame, &action, &item, &e) < 3) {
			continue;
		}
		if ((int32_t)GlobalCounter < frame) {
			continue;
		}
		stage_fired[stage] = true;

		NGPerformTRNGAction((uint16_t)(((e & 0xff) << 8) | (action & 0xff)), (uint16_t)item, 0);
		fprintf(stderr, "T4P_DEBUG_FORCE_ACTION: gc=%u fired action %d on item %d with (E)=%d\n",
		        (uint32_t)GlobalCounter, action, item, e);
		fflush(stderr);
	}
}

// T4P_DEBUG_PLACEHOLDER_TEXT="<frame>:<text>[|<frame>:<text>...]" (log 1186) - prints
// <text> after the variable placeholders are substituted, at GlobalCounter
// <frame>: no installed string uses #0033, #0073, #0200, #0400 or #1000.
static void NGDebugPlaceholderText() {
	const char *spec = T4P_GETENV("T4P_DEBUG_PLACEHOLDER_TEXT");
	if (!spec || gfCurrentLevel == 0)
		return;
	char all[512];
	strncpy(all, spec, sizeof(all) - 1);
	all[sizeof(all) - 1] = 0;
	char *save = NULL;
	for (char *seg = strtok_r(all, "|", &save); seg; seg = strtok_r(NULL, "|", &save)) {
		char *colon = strchr(seg, ':');
		if (!colon || atoi(seg) != (int32_t)GlobalCounter)
			continue;
		fprintf(stderr, "PLACEHOLDER: gc=%u \"%s\" -> \"%s\"\n", (uint32_t)GlobalCounter, colon + 1,
		        NGSubstituteVariablePlaceholders(colon + 1));
		fflush(stderr);
	}
}

// T4P_DEBUG_TEST_CONDITION="<from frame>:<to frame>:<condition>,<object>[,<E>][;<from>:...]"
// Asks a stock condition in every frame of a span of GlobalCounter and prints
// its answer - what a script group that polls the condition would get, without
// needing the group, its performer and the conditions in front of it. Added for
// condition 12 (log 932: is (E) = 3 true once or in every frame?).
static void NGDebugTestCondition() {
	const char *spec = T4P_GETENV("T4P_DEBUG_TEST_CONDITION");
	if (!spec || gfCurrentLevel == 0) {
		return;
	}

	char all[512];
	strncpy(all, spec, sizeof(all) - 1);
	all[sizeof(all) - 1] = 0;

	char *save = NULL;
	for (char *seg = strtok_r(all, ";", &save); seg; seg = strtok_r(NULL, ";", &save)) {
		int32_t from = 0, to = 0, condition = 0, object = 0, e = 0;
		if (sscanf(seg, "%d:%d:%d,%d,%d", &from, &to, &condition, &object, &e) < 4) {
			continue;
		}
		if ((int32_t)GlobalCounter < from || (int32_t)GlobalCounter > to) {
			continue;
		}
		// The flags start as a FLOOR trigger starts them (restore false, skip true),
		// so the line shows which ones the condition writes (log 1185).
		bool test_restore = false, test_skip = true;
		int32_t repeat_type = 0;
		const int32_t result = NGRunCondition(0, (uint16_t)condition, (uint16_t)object, (uint16_t)e,
		                                      &test_restore, &test_skip, &repeat_type, SCANF_SCRIPT_TRIGGER);
		// <object> is a numeric variable for conditions 41-45 and 56-58 only; asking
		// for it otherwise would log "variable type N unimplemented" lines.
		const bool object_is_variable = (condition >= 41 && condition <= 45) || (condition >= 56 && condition <= 58);
		fprintf(stderr, "T4P_DEBUG_TEST_CONDITION: gc=%u condition %d object %d (E)=%d -> %d (restore=%d skip=%d repeat=%d"
		        " CurrentValue=%d variable<object>=%d)\n",
		        (uint32_t)GlobalCounter, condition, object, e, result, (int32_t)test_restore, (int32_t)test_skip,
		        (int32_t)repeat_type, NGNumericGetVariable(0x800), object_is_variable ? NGNumericGetVariable((uint32_t)object) : 0);
		if (condition >= 93 && condition <= 97)
			NGDebugPrintTextVariables("after condition", condition);
	}
	fflush(stderr);
}

static void NGDebugAskEnvConditionOf(int32_t env, int32_t distance, int32_t extra, int32_t item_index) {
	const ITEM_INFO *item = item_index >= 0 ? T4PlusGetItemInfoForID(item_index) : lara_item;
	if (!item || item->anim_number < 0 || item->anim_number >= num_anims)
		return;

	NG_MULTI_ENV_TRIPLET triplet;
	triplet.env_condition = (uint16_t)env;
	triplet.distance_for_env = (int16_t)distance;
	triplet.extra = (uint16_t)extra;
	const int16_t found_before = NGGetItemIndexConditional();
	NGStoreItemIndexConditional(-1);
	const bool valid = TestEnvConditionTriplet(&triplet, false, item_index).is_valid;
	const int16_t found = NGGetItemIndexConditional();
	if (found == -1)
		NGStoreItemIndexConditional(found_before);
	bool listed = false;   // in its room's item list, where the ENV_ITEM_EXTRA conditions look
	for (int16_t i = room[item->room_number].item_number; i != NO_ITEM && !listed; i = items[i].next_item)
		listed = &items[i] == item;
	fprintf(stderr, "ENV_ASK: gc=%u env=%#x(%d) dist=%#x extra=%d item=%d -> %d found=%d | pos=(%d,%d,%d) rot=(%d,%d) room=%d"
	        " floor=%d speed=%d fall=%d grav=%d anim=%d frame=%d gun=%d/%d listed=%d\n",
	        (uint32_t)GlobalCounter, (uint32_t)(uint16_t)env, env & 0x7f, (uint32_t)(uint16_t)distance, extra, item_index,
	        (int32_t)valid, (int32_t)found, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, (int32_t)item->pos.x_rot,
	        (int32_t)item->pos.y_rot, (int32_t)item->room_number, (int32_t)item->floor, (int32_t)item->speed,
	        (int32_t)item->fallspeed, (int32_t)item->gravity_status, (int32_t)item->anim_number,
	        (int32_t)(item->frame_number - anims[item->anim_number].frame_base), (int32_t)lara.gun_status, (int32_t)lara.gun_type,
	        (int32_t)listed);
}

// T4P_DEBUG_ENV_ASK="<from frame>:<to frame>:<env word>,<distance>,<extra>[,<item>][;<from>:...]" (log 1207)
// Asks one ENVIRONMENT condition - the code with its flags, as in an Animation= or MultiEnvCondition= record, -1 for an
// IGNORE distance - in every frame of a span, of Lara, of item <item> (an engine index) or, with -2, of every item of the
// level, and prints the answer, what the condition reads of the object, and the "found item" it left.
static void NGDebugAskEnvCondition() {
	const char *spec = T4P_GETENV("T4P_DEBUG_ENV_ASK");
	if (!spec || gfCurrentLevel == 0 || !lara_item)
		return;

	static char all[65536];
	strncpy(all, spec, sizeof(all) - 1);
	all[sizeof(all) - 1] = 0;

	char *save = NULL;
	for (char *seg = strtok_r(all, ";", &save); seg; seg = strtok_r(NULL, ";", &save)) {
		int32_t from = 0, to = 0, env = 0, distance = 0, extra = 0, item_index = -1;
		if (sscanf(seg, "%d:%d:%i,%i,%i,%d", &from, &to, &env, &distance, &extra, &item_index) < 5)
			continue;
		if ((int32_t)GlobalCounter < from || (int32_t)GlobalCounter > to)
			continue;
		const bool every_item = item_index == -2;
		for (int32_t i = every_item ? 0 : item_index; i < (every_item ? level_items : item_index + 1); i++)
			NGDebugAskEnvConditionOf(env, distance, extra, i);
	}
	fflush(stderr);
}

// T4P_DEBUG_SHAPE_GRID="<frame>:<condition>,<object>,<E>[;...]" (log 1205) - at that
// GlobalCounter, asks the condition with Lara put on EVERY point of her sector in
// turn (x and z offsets 0..1023, her y and floor kept), as TestConDummy moves her
// for a height probe, then puts her back. Prints how many of the 1048576 points
// answered "true" and two sums over them of the point's index i = x * 1024 + z
// (offsets in the sector) - the sum of i and of i * i, each mod 2^64 - for
// comparing with an offline replay of TRNG's arithmetic.
static void NGDebugShapeGrid() {
	const char *spec = T4P_GETENV("T4P_DEBUG_SHAPE_GRID");
	if (!spec || gfCurrentLevel == 0) {
		return;
	}
	char all[1024];
	strncpy(all, spec, sizeof(all) - 1);
	all[sizeof(all) - 1] = 0;
	char *save = NULL;
	for (char *seg = strtok_r(all, ";", &save); seg; seg = strtok_r(NULL, ";", &save)) {
		int32_t frame = 0, condition = 0, object = 0, e = 0;
		if (sscanf(seg, "%d:%d,%d,%d", &frame, &condition, &object, &e) < 4 || (int32_t)GlobalCounter != frame) {
			continue;
		}
		const int32_t lx = lara_item->pos.x_pos, lz = lara_item->pos.z_pos;
		const int32_t base_x = lx & ~0x3ff, base_z = lz & ~0x3ff;
		uint64_t sum1 = 0, sum2 = 0;
		uint32_t count = 0;
		for (int32_t ns = 0; ns < 1024; ns++) {
			for (int32_t ew = 0; ew < 1024; ew++) {
				lara_item->pos.x_pos = base_x + ns;
				lara_item->pos.z_pos = base_z + ew;
				bool test_restore = false, test_skip = true;
				int32_t repeat_type = 0;
				const int32_t result = NGRunCondition(0, (uint16_t)condition, (uint16_t)object, (uint16_t)e,
				                                      &test_restore, &test_skip, &repeat_type, SCANF_SCRIPT_TRIGGER) ? 1 : 0;
				if (result) {
					const uint64_t index = (uint64_t)(ns * 1024 + ew);
					count++;
					sum1 += index;
					sum2 += index * index;
				}
			}
		}
		lara_item->pos.x_pos = lx;
		lara_item->pos.z_pos = lz;
		fprintf(stderr, "SHAPEGRID: gc=%u condition %d object %d (E)=%d level %d -> %u of 1048576 true, sums %llu %llu\n",
		        (uint32_t)GlobalCounter, condition, object, e, (int32_t)gfCurrentLevel, count,
		        (unsigned long long)sum1, (unsigned long long)sum2);
	}
	fflush(stderr);
}

// T4P_DEBUG_CINV_CONDITION="<from>:<to>:<number>,<item>,<E>[;...]" (log 983) - asks
// ClassicInventory's condition <number> (100 - 105) about <item> (the INV_ index,
// as a TriggerGroup record delivers it) with <E>, on every frame from..to, and
// prints the answer; the plugin's numbers collide with TRNG's own, so
// T4P_DEBUG_TEST_CONDITION cannot name them.
static void NGDebugCinvCondition() {
	const char *spec = T4P_GETENV("T4P_DEBUG_CINV_CONDITION");
	if (!spec || gfCurrentLevel == 0) {
		return;
	}
	char all[512];
	strncpy(all, spec, sizeof(all) - 1);
	all[sizeof(all) - 1] = 0;
	char *save = NULL;
	for (char *seg = strtok_r(all, ";", &save); seg; seg = strtok_r(NULL, ";", &save)) {
		int32_t from = 0, to = 0, condition = 0, object = 0, e = 0;
		if (sscanf(seg, "%d:%d:%d,%d,%d", &from, &to, &condition, &object, &e) < 4) {
			continue;
		}
		if ((int32_t)GlobalCounter < from || (int32_t)GlobalCounter > to) {
			continue;
		}
		bool handled = false;
		const bool result = NGCinvCondition(condition, object, e, &handled);
		fprintf(stderr, "T4P_DEBUG_CINV_CONDITION: gc=%u condition %d item %d (E)=%d -> %d%s\n",
		        (uint32_t)GlobalCounter, condition, object, e, (int32_t)result, handled ? "" : " (not handled)");
	}
	fflush(stderr);
}

// T4P_DEBUG_FORCE_AKYVMIX="<level>:<frame>:<plugin 1|2|3>,<number>[,<T>[,<E>]][;<level>:...]"
// Fires a flipeffect of Plugin_AkyVMix01 (1, since log 934), Plugin_AkyVMix02 (2) or Plugin_AkyVMix03 (3) as a
// TriggerGroup step with the word (E) << 8 | <&> would - once per stage, in the
// named level, at the first frame with GlobalCounter >= <frame>. The two
// plugins share the numbers 592..601, so T4P_DEBUG_FORCE_FLIPEFFECT cannot
// name them. Added for the level door (log 933).
static void NGDebugForceAkyVMix() {
	const char *spec = T4P_GETENV("T4P_DEBUG_FORCE_AKYVMIX");
	if (!spec || gfCurrentLevel == 0) {
		return;
	}

	static bool stage_fired[16];
	char all[512];
	strncpy(all, spec, sizeof(all) - 1);
	all[sizeof(all) - 1] = 0;

	int32_t stage = 0;
	char *save = NULL;
	for (char *seg = strtok_r(all, ";", &save); seg && stage < 16; seg = strtok_r(NULL, ";", &save), stage++) {
		int32_t level = 0, frame = 0, plugin = 0, number = 0, t = 0, e = 0;
		if (stage_fired[stage] || sscanf(seg, "%d:%d:%d,%d,%d,%d", &level, &frame, &plugin, &number, &t, &e) < 4) {
			continue;
		}
		if (gfCurrentLevel != level || (int32_t)GlobalCounter < frame) {
			continue;
		}
		stage_fired[stage] = true;
		bool handled = false;
		if (plugin == 1 && number < 500) {
			handled = NGAkyVMix01Action((uint16_t)number, t, 0) != 0;   // <T> the item (log 1301)
		} else if (plugin == 1) {
			handled = NGAkyVMix01FlipEffect((uint16_t)number, (int16_t)(t & 0xff), (int16_t)(e & 0xff));
		} else if (plugin == 2) {
			handled = NGAkyVMix02FlipEffect((uint16_t)number, (int16_t)((((e & 0x7f) << 8) | (t & 0xff)) & 0x7fff), 0);
		} else if (plugin == 3) {
			handled = NGAkyVMix03FlipEffect((uint16_t)number, (int16_t)(t & 0xff), (int16_t)(e & 0xff));
		}
		fprintf(stderr, "T4P_DEBUG_FORCE_AKYVMIX: gc=%u level %d fired AkyVMix0%d flipeffect %d with <&>=%d (E)=%d - %s\n",
		        (uint32_t)GlobalCounter, gfCurrentLevel, plugin, number, t, e, handled ? "handled" : "NOT handled");
		fflush(stderr);
	}
}

// T4P_DEBUG_DISABLE_ITEM_COLLISION="<csv of item indices>" - one-shot, fires
// once per level (a fresh `static bool` per call site would re-latch on level
// change if this file ever needs a second one - see the debug-hooks doc's
// "per-level hooks must re-arm" trap). For isolating "is this item's solid
// ObjectCollision the whole story" from "something else is also missing" -
// e.g. Kitten3's room-31 note post/board, where the item's default ANIMATING
// collision looks like it might be standing in for a real invisible wall.
static void NGDebugDisableItemCollision() {
	const char *spec = T4P_GETENV("T4P_DEBUG_DISABLE_ITEM_COLLISION");
	if (!spec || gfCurrentLevel == 0) {
		return;
	}

	static bool fired = false;
	if (fired) {
		return;
	}
	fired = true;

	char all[512];
	strncpy(all, spec, sizeof(all) - 1);
	all[sizeof(all) - 1] = 0;

	char *save = NULL;
	for (char *tok = strtok_r(all, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
		int32_t item_num = atoi(tok);
		NGDisableItemCollision((uint32_t)item_num);
		fprintf(stderr, "T4P_DEBUG_DISABLE_ITEM_COLLISION: gc=%u disabled collision on item %d\n",
		        (uint32_t)GlobalCounter, item_num);
	}
	fflush(stderr);
}

// One-shot per level: dumps the exact inventory counts TriggerGroup 11's
// condition list (Kitten3's "ritual ingredients" gate) checks, so this can be
// answered offline instead of guessing: has the player already met every
// precondition for the room-102 backstage ball that grants EXAMINE2?
static void NGDebugRitualCheck() {
	if (!T4P_GETENV("T4P_DEBUG_RITUAL_CHECK") || gfCurrentLevel == 0) {
		return;
	}
	static bool fired = false;
	if (fired) {
		return;
	}
	fired = true;
	fprintf(stderr, "RITUAL_CHECK: PUZZLE_ITEM1=%d(need>=3) PUZZLE_ITEM2=%d(need>=2) PUZZLE_ITEM4=%d(need>=1) "
	        "EXAMINE2=%d(need>=1) small_water_skin=%d(need==4) item64_coll_disabled=%d organizer10_enabled=%d\n",
	        (int32_t)T4PlusGetInventoryCount(PUZZLE_ITEM1), (int32_t)T4PlusGetInventoryCount(PUZZLE_ITEM2),
	        (int32_t)T4PlusGetInventoryCount(PUZZLE_ITEM4), (int32_t)T4PlusGetInventoryCount(EXAMINE2),
	        (int32_t)lara.small_water_skin, (int32_t)NGIsItemCollisionDisabled(64),
	        (int32_t)NGIsOrganizerEnabled(10));
	fflush(stderr);
}

// T4P_DEBUG_SET_ITEM_Y="<frame>:<item_index>,<y>[;<frame>:<item_index>,<y>...]"
// One-shot reposition of an item's world Y, so a MoveItem= record (or anything
// else driven off an item's starting height) can be re-tested from a clean
// starting point without a fresh level entry - e.g. re-arm flipeffect 167 on
// an item that already finished its drop by first putting it back above the
// floor it is supposed to land on.
static void NGDebugSetItemY() {
	const char *spec = T4P_GETENV("T4P_DEBUG_SET_ITEM_Y");
	if (!spec || gfCurrentLevel == 0) {
		return;
	}

	#define NG_DEBUG_MAX_SET_Y_STAGES 8
	static bool stage_fired[NG_DEBUG_MAX_SET_Y_STAGES];

	char all[256];
	strncpy(all, spec, sizeof(all) - 1);
	all[sizeof(all) - 1] = 0;

	int32_t stage = 0;
	char *save = NULL;
	for (char *seg = strtok_r(all, ";", &save); seg && stage < NG_DEBUG_MAX_SET_Y_STAGES;
	     seg = strtok_r(NULL, ";", &save), stage++) {
		if (stage_fired[stage]) {
			continue;
		}

		int32_t frame = 0, item_index = 0, y = 0;
		if (sscanf(seg, "%d:%d,%d", &frame, &item_index, &y) != 3) {
			continue;
		}
		if ((int32_t)GlobalCounter < frame) {
			continue;
		}
		stage_fired[stage] = true;

		ITEM_INFO *item = T4PlusGetItemInfoForID(item_index);
		if (item) {
			int32_t old_y = item->pos.y_pos;
			item->pos.y_pos = y;
			fprintf(stderr, "T4P_DEBUG_SET_ITEM_Y: gc=%u item=%d y %d -> %d\n",
			        (uint32_t)GlobalCounter, item_index, old_y, y);
			fflush(stderr);
		}
	}
}

void NGProcessTriggerGroups() {
	NGDebugDefineTriggerGroups();
	NGDebugSetTGSources();
	NGDebugGiveTorch();
	NGDebugSavegameMemoryTwin();
	NGDebugRunTriggerGroup();
	NGDebugSetItemY();
	NGDebugForceFlipEffect();
	NGDebugPluginFlipEffect();
	NGDebugForceAction();
	NGDebugTestCondition();
	NGDebugAskEnvCondition();
	NGDebugShapeGrid();
	NGDebugPlaceholderText();
	NGDebugCinvCondition();
	NGDebugForceAkyVMix();
	NGDebugDisableItemCollision();
	NGDebugRitualCheck();

	// Over the DEFINED groups, not the id space: ids run to 65535 while a level
	// defines a few hundred, and only a defined group has anything to process.
	for (int32_t slot = 0; slot < ng_trigger_group_pool_count; slot++) {
		NG_TRIGGER_GROUP &group = ng_trigger_group_pool[slot];
		int32_t i = ng_trigger_group_id_for_slot[slot];

		// First entry only - the bit has no meaning anywhere else (see the gate
		// in NGTriggerGroupFunctionInner).
		if (group.data_size > 0 && NGIsTriggerGroupDataResumed(&group.data[0])) {
			if (!group.was_executed) {
				group.oneshot_triggered = false;
			}
		}

		group.was_executed = false;

		if (NGIsTriggerGroupContinuous(i)) {
			NGTriggerGroupFunction(i, TRIGGER_GROUP_EXECUTION_MULTIPLE);
		}
	}
}
// --- TGROUP_SINGLE_SHOT carry-over, TRNG chunk 0x803F --------------------
//
// TRNG marks a spent one-shot group by setting TGROUP_DISABLED (0x200) in the
// group's FIRST command's flags word, at record offset +6 (= array base +
// index*0x206 + 0xa). Decoded from Tomb_NextGeneration.dll:
//
//   performer  0x1007624e : `if (word[rec+6] & 0x200) { log "TriggerGroup
//                            DISABLED"; return }`, then `if (word[cmd0+2] &
//                            0x408) word[cmd0+2] |= 0x200` - i.e. the gate is
//                            SINGLE_SHOT or SINGLE_SHOT_RESUMED on the FIRST
//                            command only (ours tested every command until
//                            log 710). The DLL returns 1, not 0, for a
//                            DISABLED group, and so does the port (log 821)
//   flipeffect 345 0x100a5d0f : `word[rec+6] &= ~0x200` ("enable newly the
//                            oneshot TriggerGroup already performed")
//   chunk 0x803F writer 0x100686e0 : one u16 per record, count = the level's
//                            record count, in record order
//   chunk 0x803F reader 0x100b33fb : a MASKED MERGE, not an overwrite -
//                            `live = (live & ~0x608) | (saved & 0x608)`
//
// Our pool is keyed by slot with an id -> slot map, and collapses a duplicate
// id onto one slot; TRNG's array is one entry per RECORD. Walking the level's
// own record table keeps our chunk in TRNG's order and length either way,
// which is what interoperability needs - a save of ours must be readable by
// the real engine and vice versa.
int32_t NGGetTriggerGroupRecordCount() {
	NG_LEVEL_RECORD_DATA *records = ng_levels[gfCurrentLevel].records;
	return records ? records->trigger_group_count : 0;
}

static NG_TRIGGER_GROUP *NGTriggerGroupForRecord(int32_t record_index) {
	NG_LEVEL_RECORD_DATA *records = ng_levels[gfCurrentLevel].records;
	if (!records || record_index < 0 || record_index >= (int32_t)records->trigger_group_count) {
		return NULL;
	}

	return NGGetTriggerGroup(records->trigger_group_table[record_index].record_id);
}

uint16_t NGGetTriggerGroupSaveWord(int32_t record_index) {
	NG_TRIGGER_GROUP *group = NGTriggerGroupForRecord(record_index);
	if (!group) {
		return 0;
	}

	// The word TRNG would hold: the script's own flags for the first command,
	// with the runtime "already performed" bit folded in. We keep that state in
	// `oneshot_triggered` rather than in the flags word itself, so it has to be
	// merged here - the on-disk word is identical either way.
	uint16_t flags = group->data[0].flags;
	// TRNG's script parser adds TGROUP_USE_TRIGGER_ITEM_INDEX (0x0002) to every
	// command that is not a flipeffect and names no other item source (USE_FOUND
	// 0x1, USE_OWNER_ANIM 0x4, USE_EXECUTOR 0x100, USE_ITEM_USED_BY_LARA 0x800):
	// `and 0x2000 / and 0x905 / or dl, 2` at 0x10072c61 in 1.3.0.7 and 0x10068aaf
	// in Requiem's 1.2.2.7+ (Tomb_NextGeneration.cpp 36859). So the word it saves
	// carries the bit; every Windows save of a 1.2.2.7+ game shows it. Our parser
	// keeps the script's word, so the bit is added here, at the save boundary -
	// both readers take only 0x608 back (log 1129; until then we wrote 0x8000
	// where TRNG writes 0x8002).
	if (!(flags & 0x2000) && !(flags & 0x0905)) {
		flags |= 0x0002;
	}
	if (group->oneshot_triggered) {
		flags |= TGROUP_DISABLED;
	} else {
		flags &= (uint16_t)~TGROUP_DISABLED;
	}

	return flags;
}

void NGRestoreTriggerGroupSaveWord(int32_t record_index, uint16_t saved) {
	NG_TRIGGER_GROUP *group = NGTriggerGroupForRecord(record_index);
	if (!group) {
		return;
	}

	// TRNG's own read is a masked merge: everything outside the mask stays as
	// the freshly parsed script has it, and only these three bits come from the
	// file. Reproduced rather than overwriting the word, so a script edited
	// between save and load still wins on everything it owns.
	group->data[0].flags = (uint16_t)((group->data[0].flags & ~NG_TRIGGER_GROUP_SAVE_MASK) |
	                                  (saved & NG_TRIGGER_GROUP_SAVE_MASK));
	group->oneshot_triggered = (group->data[0].flags & TGROUP_DISABLED) != 0;
}

// ---------------------------------------------------------------------------
// Switch= SwitchId, VariablePlaceFolder, FlagsSwitch (SWT_...), TriggerGroup
// indices (script block 0x25) and flipeffect 289, "Perform the <&>Switch script
// command" (log 1189). Read from Tomb_NextGeneration.dll 1.3.0.7 - the parse at
// 0x100738ac, the performer EseguiSwitch at 0x1009be7c (thunk 0x10003427, called
// from 289's handler 0x100a4cfc with the whole timer word) - and Paolone's 1.3.1.0
// source, which agree:
//
//   parse     words: id, variable (IGNORE -> 0x200, Last Input Number), flags
//             (IGNORE -> 0), then the TriggerGroup ids, as many as the record
//             has. At most 128 records a level, ids below 0x500; a later record
//             with the same id replaces the earlier (VetID[id] = n).
//   perform   SWT_RANDOM_MODE (2): position = Casuale(count) - rand(), reduced
//             modulo count when not below it. Otherwise position = the variable
//             (read as TRNG's LeggiVariabile reads a script code: 0x200 Last Input
//             Number, 0x800 CurrentValue, 0x100 a store variable, else a numeric
//             one) minus 1, or minus 0 with SWT_BASE_ZERO (1). Outside 0..count-1
//             nothing happens; an IGNORE (-1) entry does nothing; any other entry
//             is performed as a TriggerGroup (EseguiTriggerGroup).
//
// Where TRNG would read stray memory or stop, the port logs and does nothing
// (docs/deliberate-deviations.md): a switch id of 0x500 or more indexes past
// TRNG's id table, and SWT_RANDOM_MODE on a record with no indices divides by
// zero. No installed game has a Switch= record.
#define NG_MAX_SWITCH_RECORDS 128
#define NG_SWITCH_ID_LIMIT 0x500
#define NG_SWT_BASE_ZERO 0x0001
#define NG_SWT_RANDOM_MODE 0x0002

struct NG_SWITCH_RECORD {
	uint16_t id;
	uint16_t flags;
	uint16_t variable;
	std::vector<int16_t> indices;
};

static std::vector<NG_SWITCH_RECORD> ng_switch_records[MAX_NG_LEVELS];

void NGSwitchRegister(int32_t level, const uint16_t *words, int32_t word_count) {
	if (level < 0 || level >= MAX_NG_LEVELS)
		return;
	if (word_count < 3) {
		NGLog(NG_LOG_TYPE_ERROR, "Switch= with %d words (level %d) - TRNG needs at least the id, the variable and the flags", word_count, level);
		return;
	}
	const uint16_t id = words[0];
	if (id >= NG_SWITCH_ID_LIMIT) {
		NGLog(NG_LOG_TYPE_ERROR, "Switch=%u (level %d): too big an id - TRNG takes ids below %d", (uint32_t)id, level, NG_SWITCH_ID_LIMIT);
		return;
	}
	NG_SWITCH_RECORD record;
	record.id = id;
	record.variable = words[1] == 0xffff ? 0x200 : words[1];
	record.flags = words[2] == 0xffff ? 0 : words[2];
	for (int32_t i = 3; i < word_count; i++)
		record.indices.push_back((int16_t)words[i]);

	std::vector<NG_SWITCH_RECORD> &records = ng_switch_records[level];
	for (NG_SWITCH_RECORD &r : records) {
		if (r.id == id) {   // the script parsed again, or a second record with this id
			r = record;
			return;
		}
	}
	if ((int32_t)records.size() >= NG_MAX_SWITCH_RECORDS) {
		NGLog(NG_LOG_TYPE_ERROR, "Switch=%u (level %d): more than %d Switch= records in a level - TRNG drops the rest", (uint32_t)id, level, NG_MAX_SWITCH_RECORDS);
		return;
	}
	records.push_back(record);
	NGLog(NG_LOG_TYPE_PRINT, "Switch=%u (level %d): variable %#x, flags %#x, %d TriggerGroup(s)",
	      (uint32_t)id, level, (uint32_t)record.variable, (uint32_t)record.flags, (int32_t)record.indices.size());
}

// TRNG's LeggiVariabile (0x10021182) on a script code: the special bits first,
// in its order, then the numeric variable the low seven bits name.
static int32_t NGSwitchReadVariable(uint16_t code) {
	if (code & 0x200)
		return ng_last_input_number;
	if (code & 0x800)
		return ng_current_value;
	if (code & 0x100)
		return NGStoreVariableGet(code & 0xff);
	return NGNumericGetVariable(code & 0x7f);
}

// T4P_DEBUG_SWITCH_RECORD="id,variable,flags,group,...;id,..." (log 1189): adds
// these Switch= records to the current level the first time a 289 runs - no
// installed game has one. Numbers decimal or 0x-hex; IGNORE is 65535.
static void NGSwitchDebugRecords() {
	static int32_t added_level = -1;
	const char *spec = T4P_GETENV("T4P_DEBUG_SWITCH_RECORD");
	if (!spec || added_level == gfCurrentLevel || gfCurrentLevel >= MAX_NG_LEVELS)
		return;
	added_level = gfCurrentLevel;
	std::vector<uint16_t> words;
	const char *p = spec;
	while (true) {
		char *end = nullptr;
		long v = strtol(p, &end, 0);
		if (end == p)
			break;
		words.push_back((uint16_t)v);
		p = end;
		if (*p == ',') {
			p++;
		} else {
			NGSwitchRegister(gfCurrentLevel, words.data(), (int32_t)words.size());
			words.clear();
			if (*p != ';')
				break;
			p++;
		}
	}
}

void NGSwitchPerform(uint32_t switch_id) {
	const bool trace = T4P_GETENV("T4P_DEBUG_NG_MEMORY") != nullptr;
	NGSwitchDebugRecords();
	const NG_SWITCH_RECORD *record = nullptr;
	if (gfCurrentLevel < MAX_NG_LEVELS) {
		for (const NG_SWITCH_RECORD &r : ng_switch_records[gfCurrentLevel]) {
			if (r.id == switch_id) {
				record = &r;
				break;
			}
		}
	}
	if (!record) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 289: can't find the Switch=%u script command", switch_id);
		return;
	}

	const int32_t count = (int32_t)record->indices.size();
	int32_t position;
	if (record->flags & NG_SWT_RANDOM_MODE) {
		if (count == 0) {
			NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 289: Switch=%u is SWT_RANDOM_MODE with no TriggerGroup - TRNG divides by zero here; nothing done", switch_id);
			return;
		}
		position = (int32_t)GetRandomControl() % count;
	} else {
		const int32_t value = NGSwitchReadVariable(record->variable);
		position = value - ((record->flags & NG_SWT_BASE_ZERO) ? 0 : 1);
	}

	if (position < 0 || position >= count) {
		if (trace) {
			fprintf(stderr, "NG_MEMORY: flip 289 Switch=%u position %d is outside 0..%d - nothing performed\n", switch_id, position, count - 1);
			fflush(stderr);
		}
		return;
	}
	const int16_t group = record->indices[position];
	if (trace) {
		fprintf(stderr, "NG_MEMORY: flip 289 Switch=%u position %d -> TriggerGroup %d%s\n",
		        switch_id, position, (int32_t)group, group == -1 ? " (IGNORE: nothing)" : "");
		fflush(stderr);
	}
	if (group == -1)
		return;
	NGTriggerGroupFunction((uint16_t)group, TRIGGER_GROUP_EXECUTION_MULTIPLE);
}

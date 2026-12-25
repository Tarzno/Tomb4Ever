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
#include "trng_keypad.h"
#include "trng_elevator.h"
#include "trng_globaltrigger.h"
#include "trng_vscroll.h"
#include "trng_diary.h"
#include "trng_savegame.h"   // NGTrngRecordNamesItem (GT_NO_ACTION_ON_ITEM)
#include "../camera.h"       // BinocularRange, LaserSight (GT_USING_BINOCULAR)
#include "../savegame.h"     // savegame.Level.Timer (GT_SCREEN_TIMER_REACHED)
#include "../../specific/input.h"
#include "../../specific/dxshell.h"
#include "../newinv.h"
#include "../items.h"
#include "../../tomb4/tomb4plus/t4plus_items.h"
#include "trng_drones.h"

// GT_CREATED_NEW_ITEM (type 40) - see the header. Items dynamically spawned
// this frame, recorded by CreateItem() (the sole runtime-spawn path). Indices,
// not slots, because CreateItem allocates the slot before its caller sets
// object_number; the slot is resolved at the GlobalTrigger pass (NGFrameFinish,
// after Lara/item control), by which time object_number is set. Cap mirrors the
// SDK's MAX_NEW_ITEMS.
#define NG_MAX_CREATED_ITEMS 256
static int16_t ng_created_items[NG_MAX_CREATED_ITEMS];
// The slot the item was CREATED as, when a later same-frame reskin hides it.
// ABC's FLEP crossbow-grenade path fires a real CROSSBOW_BOLT and immediately
// rewrites object_number to the coal slot (509/510), but the level's GT 150
// watches slot 360 - the author's "coals fly burning" GlobalTrigger. -1 = the
// item still wears its birth slot.
static int16_t ng_created_item_alias_slot[NG_MAX_CREATED_ITEMS];
static int32_t ng_created_item_count = 0;

void NGResetCreatedItemsForFrame() {
	ng_created_item_count = 0;
}

void NGNotifyItemCreated(int16_t item_number) {
	if (ng_created_item_count >= NG_MAX_CREATED_ITEMS) {
		// A frame that spawns more than we track loses the tail - a missed
		// event, never a crash. No installed level comes near this in a frame.
		return;
	}
	ng_created_item_alias_slot[ng_created_item_count] = -1;
	ng_created_items[ng_created_item_count++] = item_number;
}

void NGNotifyCreatedItemAliasSlot(int16_t item_number, int16_t birth_slot) {
	// Newest first: the reskin follows its CreateItem in the same call chain.
	for (int32_t i = ng_created_item_count - 1; i >= 0; i--) {
		if (ng_created_items[i] == item_number) {
			ng_created_item_alias_slot[i] = birth_slot;
			return;
		}
	}
}

// T4P_DEBUG_DUMP_GLOBAL_TRIGGERS - one-shot dump of the whole GlobalTrigger
// table for the current level: which condition group gates each one and which
// group it performs. The existing T4P_DEBUG_GLOBALTRIGGER_ENABLE only fires
// when a trigger is enabled by a flipeffect, so it cannot answer "who fires
// trigger group N?" for triggers that were already enabled at level start.
static void NGDebugDumpGlobalTriggers() {
	if (!T4P_GETENV("T4P_DEBUG_DUMP_GLOBAL_TRIGGERS")) {
		return;
	}
	static int32_t dumped_level = -1;
	if (dumped_level == (int32_t)gfCurrentLevel) {
		return;
	}
	dumped_level = (int32_t)gfCurrentLevel;

	NG_LEVEL_RECORD_DATA *records = ng_levels[gfCurrentLevel].records;
	if (!records) {
		return;
	}
	for (int32_t i = 0; i < records->global_trigger_count; i++) {
		const NG_GLOBAL_TRIGGER &gt = records->global_trigger_table[i].record;
		fprintf(stderr, "GLOBAL_TRIGGER[%d] id=%d flags=%#06x type=%u parameter=%d condition_tg=%u perform_tg=%u on_false_tg=%u\n",
		        i, (int32_t)records->global_trigger_table[i].record_id, gt.flags, gt.type, gt.parameter,
		        gt.condition_trigger_group, gt.perform_trigger_group, gt.on_false_trigger_group);
	}
	fflush(stderr);
}

// Set by NGExecuteSingleGlobalTrigger whenever it runs a record's perform group
// OR its on-false group - what TRNG's perform routine returns (1.3.0.7
// 0x1005b250: 1 when it called 0x1005ad7b, which runs either, log 1162). The
// single-event walk (0x100cb839) counts a record by it; until log 1162 the port
// counted only a perform group.
static bool ng_global_trigger_ran_group;

// TRNG's patch 0x53 (tomb4.exe 0x424E3E, the `return 0` of UseInventoryItems,
// lara_as_stop's item use - see lara.cpp) -> Tomb_NextGeneration.dll 0x100d57b6
// -> ControllaItemScelto (0x100c63d2, Paolone's zPatchesTomb4.cpp). It runs on
// every frame Lara stands with an item chosen, whatever her animation or hands,
// and does two things:
//
//   - the single-event walk over the GlobalTriggers for GT_USED_INVENTORY_ITEM
//     with the chosen slot (0x100cb839, VerificaSingleGlobalTrigger(1, slot,
//     false)): EVERY such record not switched off goes through the perform
//     routine - "true" when its Parameter is the slot, FGT_NOT_TRUE inverting -,
//     so a record for another item runs its on-false group and re-arms a
//     FGT_SINGLE_SHOT_RESUMED shot. That is NGDetectedGlobalTriggerEvent below.
//     TRNG evaluates this type nowhere else: its per-frame pass leaves type 1 out
//     (0x1005b695: `type - 2 > 0x23` -> 0x1005c062, no perform call). Until log
//     1162 the port also evaluated it there every frame, as "false" whenever no
//     item was being used (running an on-false group every frame, had any
//     installed record one). Of that only the re-arm of a FGT_SINGLE_SHOT_RESUMED
//     record is kept, as a correction (the per-frame case below);
//   - a diary whose Diary= record names the slot is opened (TestStartDiary,
//     page 1; 0x100c6428-0x100c6449), and counts as a use. TRNG opens a diary
//     from the inventory nowhere else, so on Windows the diary item opens only
//     while Lara stands; anywhere else she says "No" (the port's ruling, log
//     1162: follow TRNG).
//
// Returns true when the item counts as used: a record ran a group, or a diary
// opens. The caller then clears OggettoInventarioInMano (0x4ac064,
// GLOBAL_inventoryitemchosen here), which is what keeps ControlPhase's
// end-of-frame "nothing consumed the item -> SayNo" (0x4490E3) quiet - Mists of
// Avalon's PLS said "No" on top of working until log 577.
bool NGProcessUsedInventoryItem(int32_t inventory_object_id) {
	bool used = NGDetectedGlobalTriggerEvent(GT_USED_INVENTORY_ITEM, inventory_object_id, false);

	const int32_t diary_id = NGDiaryForInventorySlot((int16_t)inventory_object_id);
	if (diary_id > 0) {
		NGDiaryRequestOpen(diary_id);
		used = true;
	}
	return used;
}

// A plugin's own GT_ event, signalled through TRNG's service 16
// (SRV_F_DetectedGlobalTriggerEvent -> Tomb_NextGeneration.dll 0x100cb839,
// read in Shadow of Darkness' 1.3.0.7 for log 894). TRNG walks every
// GlobalTrigger record; one whose TYPE is the event (a signed word compare,
// so a plugin's 300 is matched as it stands in the script) is "true" when the
// caller asked to ignore the parameter or the record's parameter is the
// caller's; FGT_NOT_TRUE inverts that; the record then goes through the same
// perform routine (0x1005b250) as the per-frame pass - condition group,
// perform group or on-false group, single-shot bits. FGT_DISABLED records
// are skipped. The per-frame pass leaves such a type alone: it asks the
// plugins first and a type above TRNG's own range (2..37) that none claims is
// not evaluated at all (0x1005b545 -> 0x1005c062), so a plugin event fires
// only when the plugin signals it.
static bool ng_global_trigger_event_active = false;
static bool ng_global_trigger_event_condition = false;

// The GlobalTrigger types a ported plugin signals itself. Plugin_Cranes:
// GT_DRIVING_CRANE_START 300 / GT_DRIVING_CRANE_QUIT 301 (constants_mine.h).
static bool NGGlobalTriggerTypeIsPluginEvent(uint16_t type) {
	if ((type == 300 || type == 301) && NGLevelPluginIsLoaded("Plugin_Cranes")) {
		return true;
	}
	return false;
}

bool NGDetectedGlobalTriggerEvent(int32_t gt_event, int32_t parameter, bool ignore_parameter) {
	if (!ng_levels[gfCurrentLevel].records) {
		return false;
	}
	bool performed = false;
	const int32_t count = ng_levels[gfCurrentLevel].records->global_trigger_count;
	for (int32_t i = 0; i < count; i++) {
		const NG_GLOBAL_TRIGGER &gt = ng_levels[gfCurrentLevel].records->global_trigger_table[i].record;
		if ((int16_t)gt.type != (int16_t)gt_event) {
			continue;
		}
		ng_global_trigger_event_active = true;
		ng_global_trigger_event_condition = ignore_parameter || gt.parameter == parameter ||
		                                    (gt_event == GT_CREATED_NEW_ITEM && (gt.parameter & 0xffff) == 0xffff);   // IGNORE: any
		ng_global_trigger_ran_group = false;
		NGExecuteSingleGlobalTrigger(i, NO_ITEM);
		ng_global_trigger_event_active = false;
		// 0x100cb92e: a record that ran a group counts unless it is a
		// GT_SELECTED_INVENTORY_ITEM (0x27) without FGT_REPLACE_MANAGEMENT.
		if (ng_global_trigger_ran_group && ((gt.flags & FGT_REPLACE_MANAGEMENT) || gt.type != GT_SELECTED_INVENTORY_ITEM)) {
			performed = true;
		}
		if (T4P_GETENV("T4P_DEBUG_GT_FIRE")) {
			fprintf(stderr, "GT_EVENT: gc=%u type=%d parameter=%d record %d (parameter %d) ran a group=%d\n",
			        (uint32_t)GlobalCounter, gt_event, parameter, i, gt.parameter, (int32_t)ng_global_trigger_ran_group);
		}
	}
	return performed;
}

// GestioneCreatedItems (1.3.0.7 0x1005fc09), the first act of TRNG's end of a pass: EVERY object made in this pass - a bolt, a
// grenade, a flare, a torch let go of, the model of a drawn gun - becomes the "found item" (0x1005fc58), and the
// GT_CREATED_NEW_ITEM records are asked about each. Until log 1253 the records were asked with the others, once a pass, and
// only an object one of them watched was noted: the Monastery's group 902 gives the torch Lara has let go of its smoke by
// that index, and found none.
void NGProcessCreatedItems() {
	if (!ng_script_is_trng)
		return;
	for (int32_t i = 0; i < ng_created_item_count; i++) {
		const int16_t item_number = ng_created_items[i];
		if (item_number < 0 || item_number >= ITEM_COUNT)
			continue;
		NGStoreItemIndexConditional(item_number);
		NGDetectedGlobalTriggerEvent(GT_CREATED_NEW_ITEM, items[item_number].object_number, false);
		if (ng_created_item_alias_slot[i] >= 0 && ng_created_item_alias_slot[i] != items[item_number].object_number)
			NGDetectedGlobalTriggerEvent(GT_CREATED_NEW_ITEM, ng_created_item_alias_slot[i], false);
	}
	ng_created_item_count = 0;
}

// GT_PICKED_UP_ITEM (type 41), TRNG 1.3.1.0 only (RaccoltoPickup 0x100dbfee, log 1246):
// the single-event walk with the object slot, so a record for ANOTHER item is "false" and
// runs its on-false group. Every way into the pickup routine counts, flipeffect 48 with its
// animation as well as Lara's hand - and a group that gives an item that way is inside the
// event of the first: giving itself it would never end (TRNG runs out of stack).
void NGNotifyPickedUpItem(int16_t object_number) {
	static int32_t depth = 0;
	if (!ng_script_is_trng)
		return;
	if (depth >= 8) {
		NGLog(NG_LOG_TYPE_ERROR, "GT_PICKED_UP_ITEM: the groups of this event give items without end (slot %d) - stopped here",
		      (int32_t)object_number);
		return;
	}
	depth++;
	NGDetectedGlobalTriggerEvent(GT_PICKED_UP_ITEM, object_number, false);
	NGDronesPickedUp(object_number);   // the plugin's CB_EVENT_GLOBAL_TRIGGER (log 1318)
	depth--;
}

// GT_FMV_COMPLETED (type 26): the FMV that last finished, TRNG's
// BaseFMV.IndiceUltimoFMVAttivato (1.3.0.7 0x1036b357, -1 at start-up, 0x10044e16).
// Set when one of TRNG's own FMVs ends (trng_fmv.cpp, log 1268).
static int32_t ng_last_completed_fmv = -1;

void NGSetLastCompletedFmv(int32_t number) {
	ng_last_completed_fmv = number;
}

// GT_GAME_KEY1_COMMAND / GT_GAME_KEY2_COMMAND / GT_KEYBOARD_CODE: the three types
// about the player's keys have a pass of their own in TRNG, at the head of its
// filter of the input just read (DLL 1.3.0.7 0x1008089c, called from the exe's
// S_UpdateInput at 0x475D27; the same in 1.2.2.6 at 0x1006f3db and 1.2.2.7 at
// 0x100826e9). Two things follow, and the port had neither until log 1037, when
// it asked the finished input word at the end of the frame:
//
//   - they read the keys AS PRESSED: before flipeffect 51 takes disabled keys
//     away and flipeffect 53 adds simulated ones, both further down in the same
//     routine. A level can disable every key and still wait for one, and Peak
//     Pyramid's choice menus do; its reversed-controls curse (LEFT: simulate
//     RIGHT, disable LEFT - and the other way round) would answer its own
//     simulated key;
//   - the only flags with a meaning are FGT_SINGLE_SHOT (switched off BEFORE the
//     group runs, so the group may switch it on again) and FGT_REMOVE_INPUT (the
//     key is taken out of this read). FGT_SINGLE_SHOT_RESUMED, FGT_NOT_TRUE and
//     the on-false group are not looked at: the perform group runs on EVERY frame
//     the key is held.
//
// KEY1_ bits are the input word's own; KEY2_ ones its high half. All the keys the
// parameter names must be down.
//
// The exe reads the keys in its menus too, and TRNG runs these triggers there;
// here they run in the game's own frames only (the caller arms each read).
bool ng_key_global_triggers_armed = false;

int32_t NGProcessKeyGlobalTriggers(int32_t linput) {
	NGClearRemovedKeys();

	if (!ng_key_global_triggers_armed)
		return linput;

	// A performed group may open a screen that reads the keys itself.
	ng_key_global_triggers_armed = false;

	NG_LEVEL_RECORD_DATA *records = ng_levels[gfCurrentLevel].records;
	if (!records)
		return linput;

	for (int32_t i = 0; i < records->global_trigger_count; i++) {
		const NG_GLOBAL_TRIGGER *gt = &records->global_trigger_table[i].record;
		const int32_t record_id = records->global_trigger_table[i].record_id;

		if (ng_global_trigger_states[record_id].is_disabled)
			continue;

		uint32_t mask = 0;

		if (gt->type == GT_GAME_KEY1_COMMAND || gt->type == GT_GAME_KEY2_COMMAND) {
			mask = (uint32_t)gt->parameter;
			if (gt->type == GT_GAME_KEY2_COMMAND)
				mask <<= 16;
			if (((uint32_t)linput & mask) != mask)
				continue;
		} else if (gt->type == GT_KEYBOARD_CODE) {
			if (gt->parameter < 0 || gt->parameter > 0xff || !IsKeyPressed(gt->parameter))
				continue;
		} else {
			continue;
		}

		if (gt->condition_trigger_group != 0xffff &&
		        !NGTriggerGroupFunction(gt->condition_trigger_group, TRIGGER_GROUP_EXECUTION_MULTIPLE))
			continue;

		if (gt->flags & FGT_SINGLE_SHOT)
			ng_global_trigger_states[record_id].is_disabled = true;

		if (gt->flags & FGT_REMOVE_INPUT) {
			if (gt->type == GT_KEYBOARD_CODE)
				NGRemoveKeyUntilNextRead(gt->parameter);
			else
				linput &= (int32_t)~mask;
		}

		if (T4P_GETENV("T4P_DEBUG_GT_FIRE"))
			fprintf(stderr, "GT_FIRE: gc=%u record_id=%d type=%u (key) cond_tg=%u perform_tg=%u\n",
			        (uint32_t)GlobalCounter, record_id, gt->type,
			        (uint32_t)gt->condition_trigger_group, (uint32_t)gt->perform_trigger_group);

		if (gt->perform_trigger_group != 0xffff)
			NGTriggerGroupFunction(gt->perform_trigger_group, TRIGGER_GROUP_EXECUTION_MULTIPLE);
	}

	return linput;
}

bool NGExecuteSingleGlobalTrigger(int32_t global_trigger_id, int32_t selected_inventory_object_id) {
	NGDebugDumpGlobalTriggers();

	NG_GLOBAL_TRIGGER* global_trigger = &ng_levels[gfCurrentLevel].records->global_trigger_table[global_trigger_id].record;
	int32_t record_id = ng_levels[gfCurrentLevel].records->global_trigger_table[global_trigger_id].record_id;

#if T4P_LEGACY_SAVES
	// A plain FGT_SINGLE_SHOT trigger that fired under an older build was left
	// halted instead of disabled (see the end of this function) - heal it.
	// (Since log 1293 the reader of chunk 0x801A does this at the load, in every build.)
	if ((global_trigger->flags & FGT_SINGLE_SHOT) && !(global_trigger->flags & FGT_SINGLE_SHOT_RESUMED) &&
	        ng_global_trigger_states[record_id].is_halted) {
		ng_global_trigger_states[record_id].is_halted = false;
		ng_global_trigger_states[record_id].is_disabled = true;
	}
#endif

	// A switched-off trigger is passed over before its type is even looked at:
	// all three of TRNG's walks over the records open with `flags & 8` (1.3.0.7:
	// the per-frame pass 0x1005b58c, the key pass 0x100808de, the single event
	// 0x100cb884; CC2's 1.2.2.6 and Requiem's 1.2.2.7 the same). Until log 1037
	// the port evaluated the type first and tested this last, so a switched-off
	// GT_COLLIDE_* or GT_CREATED_NEW_ITEM still changed the "found item" a
	// TriggerGroup may ask for, and a switched-off trigger of a type the port
	// does not know wrote its log line every frame (The Tale of Hatshepsut).
	if (ng_global_trigger_states[record_id].is_disabled) {
		return false;
	}

	bool global_trigger_condition_passed = false;
	bool title_screen_type_off_title = false;

	uint16_t condition_trigger_group_id = global_trigger->condition_trigger_group;

	if (ng_global_trigger_event_active) {
		// NGDetectedGlobalTriggerEvent decided the condition.
		global_trigger_condition_passed = ng_global_trigger_event_condition;
	} else if (selected_inventory_object_id == NO_ITEM) {
		// What the difference between GT_CONDITION_GROUP and GT_ALWAYS?
		switch (global_trigger->type) {
			case GT_USED_INVENTORY_ITEM:
				// Not a per-frame type in TRNG: its pass leaves type 1 out (1.3.0.7
				// 0x1005b695 -> 0x1005c062), no group of it runs here. It is
				// evaluated only when Lara uses an item - NGProcessUsedInventoryItem.
				//
				// A CORRECTION of the original (log 1162, the port's ruling): a
				// FGT_SINGLE_SHOT_RESUMED record re-arms here, every frame its item is
				// not being used. TRNG re-arms one only at a use that finds it false,
				// so Mists of Avalon's PLS (GT_USED_INVENTORY_ITEM 232, flags 0x20)
				// works once from the inventory and says "No" after its light has gone
				// out, until another item is used while Lara stands. Its flare-key twin
				// (a per-frame key type) re-arms itself every frame. No group runs.
				if (global_trigger->flags & FGT_SINGLE_SHOT_RESUMED)
					ng_global_trigger_states[record_id].is_halted = false;
				return false;
			case GT_USED_BIG_MEDIPACK: {
				if (ng_used_large_medipack) {
					global_trigger_condition_passed = true;
				}
				break;
			}
			case GT_USED_LITTLE_MEDIPACK: {
				if (ng_used_small_medipack) {
					global_trigger_condition_passed = true;
				}
				break;
			}
			case GT_ENEMY_KILLED: {
				int32_t enemy_id = NGScriptItemIndex(global_trigger->parameter);
				ITEM_INFO *item = T4PlusGetItemInfoForID(enemy_id);
				if (item) {
					// TRNG tests the item's collidable bit, not after_death
					// (DLL GT monitor 0x1005b6fa: passed when bit 0x20 of the
					// ITEM_INFO bitfield dword is CLEAR). CreatureDie() clears
					// collidable in BOTH death paths - the death-animation one
					// AND the CreatureDie(explode) gib - so an enemy blown up
					// by explosive ammo satisfies the trigger too. after_death
					// stays 0 on the gib path, which is how ABC L4's Van Croy
					// reveal soft-locked when the boss was exploded.
					if (!item->collidable)
						global_trigger_condition_passed = true;
				}
				break;
			}
			case GT_LARA_HP_LESS_THAN: {
				if (lara_item->hit_points < global_trigger->parameter)
					global_trigger_condition_passed = true;
				break;
			}
			case GT_LARA_HP_HIGHER_THAN: {
				if (lara_item->hit_points > global_trigger->parameter)
					global_trigger_condition_passed = true;
				break;
			}
			case GT_DAMAGE_BAR_LESS_THAN: {
				// TRNG 1.3.0.7 0x1005b889: Lara's room is a damage room AND the
				// bar (0..10000) is below parameter * 10 - the parameter is in
				// thousandths of the bar. Log 912; it was "unimplemented" before.
				if ((room[lara_item->room_number].flags & ROOM_DAMAGE) && ng_damage_bar.value < global_trigger->parameter * 10)
					global_trigger_condition_passed = true;
				break;
			}
			case GT_LARA_POISONED: {
				// 0x80DEF2, without sign. Until log 1236 the item's bit 0x100, which Lara never has.
				if ((uint16_t)lara.dpoisoned > (int32_t)global_trigger->parameter)
					global_trigger_condition_passed = true;
				break;
			}
			case GT_CONDITION_GROUP: {
				global_trigger_condition_passed = true;
				break;
			}
			case GT_DISTANCE_FROM_ITEM: {
				if (is_mod_trng_version_equal_or_greater_than_target(1, 2, 2, 4)) {
					NGScriptIDTableEntry *entry = &ng_script_id_table[global_trigger->parameter  & 0x1fff];
					int32_t distance = (global_trigger->parameter >> 13) & 0x1ffff;
					if (entry->script_index != -1) {
						ITEM_INFO *item = T4PlusGetItemInfoForID(entry->script_index);
						if (item) {
							global_trigger_condition_passed = NGIsSourcePositionLessThanDistanceToTargetPosition(&lara_item->pos, &item->pos, distance, global_trigger->parameter & GTD_IGNORE_HEIGHT);
						}
					}
				} else {
					NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "GT_DISTANCE_FROM_ITEM for version prior to (1, 2, 2, 4) is unimplemented.");
				}
				break;
			}
			case GT_DISTANCE_FROM_STATIC: {
				// Mirrors GT_DISTANCE_FROM_ITEM's parameter packing (13-bit
				// index, 17-bit distance, GTD_IGNORE_HEIGHT flag), but the
				// index resolves through ng_static_id_table/ng_room_remap_table
				// (same tables NGIsLaraCollidingWithStaticSlot uses) instead of
				// ng_script_id_table, since it addresses a static instance.
				int32_t static_id = global_trigger->parameter & 0x1fff;
				int32_t distance = (global_trigger->parameter >> 13) & 0x1ffff;
				if (static_id >= 0 && static_id < NG_STATIC_ID_TABLE_SIZE) {
					NGStaticTableEntry *entry = &ng_static_id_table[static_id];
					if (entry->remapped_room_index >= 0 && entry->remapped_room_index < NG_ROOM_REMAP_TABLE_SIZE) {
						int16_t static_room_index = ng_room_remap_table[entry->remapped_room_index].room_index;
						if (static_room_index >= 0 && static_room_index < number_rooms) {
							if (entry->mesh_id >= 0 && entry->mesh_id < room[static_room_index].num_meshes) {
								MESH_INFO *static_mesh = &room[static_room_index].mesh[entry->mesh_id];
								PHD_3DPOS static_pos {};
								static_pos.x_pos = static_mesh->x;
								static_pos.y_pos = static_mesh->y;
								static_pos.z_pos = static_mesh->z;
								global_trigger_condition_passed = NGIsSourcePositionLessThanDistanceToTargetPosition(&lara_item->pos, &static_pos, distance, global_trigger->parameter & GTD_IGNORE_HEIGHT);
								if (global_trigger_condition_passed)
									ng_last_static_found = (int16_t)static_id;
							}
						}
					}
				}
				break;
			}
			case GT_COLLIDE_ITEM: {
				ITEM_INFO *item = T4PlusGetItemInfoForID(NGScriptItemIndex(global_trigger->parameter));

				ITEM_INFO* collided_item = NGIsLaraCollidingWithItem(item, global_trigger->flags & FGT_PUSHING_COLLISION ? NG_COLLISION_TYPE_PUSH : NG_COLLISION_TYPE_BOUNDS);
				if (collided_item) {
					global_trigger_condition_passed = true;
					NGStoreItemIndexConditional(T4PlusGetIDForItemInfo(collided_item));
				}
				break;
			}
			case GT_COLLIDE_SLOT: {
				ITEM_INFO *collided_item = NGIsLaraCollidingWithMoveableSlot(global_trigger->parameter, global_trigger->flags & FGT_PUSHING_COLLISION ? NG_COLLISION_TYPE_PUSH : NG_COLLISION_TYPE_BOUNDS);
				if (collided_item) {
					global_trigger_condition_passed = true;
					NGStoreItemIndexConditional(T4PlusGetIDForItemInfo(collided_item));
				}
				break;
			}
			case GT_COLLIDE_CREATURE: {
				ITEM_INFO *collided_item = NGIsLaraCollidingWithCreature(NG_CREATURE_TYPE_ANY, global_trigger->flags & FGT_PUSHING_COLLISION ? NG_COLLISION_TYPE_PUSH : NG_COLLISION_TYPE_BOUNDS);
				if (collided_item) {
					global_trigger_condition_passed = true;
					NGStoreItemIndexConditional(T4PlusGetIDForItemInfo(collided_item));
				}
				break;
			}
			case GT_LOADED_SAVEGAME: {
				// `>= 0` on a bool was ALWAYS TRUE, so this fired on a fresh
				// start as readily as after a load - the neighbouring
				// GT_COLLIDE_STATIC_SLOT below legitimately tests `>= 0`
				// because its helper returns an index or -1, and the shape was
				// copied to a boolean where it means nothing. Movement At The
				// Monastery level 1 is the only installed user (two records,
				// both FGT_SINGLE_SHOT_RESUMED), so its TriggerGroup 975 ran
				// once at level start on a NEW GAME too.
				//
				// `ng_loaded_savegame` is set at level init from gfGameMode and
				// cleared at the end of the first frame (NGFrameFinishExtraState),
				// so every record that is on in that frame sees the load, once.
				// TRNG's flag (byte +0x4657 of its GlobalTrigger block) is eaten
				// by the FIRST record that asks (0x1005be1f): a second one never
				// hears of the load (the Monastery has two) - an error, not
				// followed; and with none switched on it waits until one is,
				// which installed levels cannot tell apart (Moonlight Temple,
				// Magic Amulet of Bastet: the same group runs then anyway).
				global_trigger_condition_passed = ng_loaded_savegame;
				break;
			}
			case GT_AFTER_RELOADING_VARIABLES: {
				// "True when the player has loaded a save game, or when Lara
				// enters a new level using a finish trigger with no ResetHub
				// command... In the Parameter field type the level number after
				// the reloading of the game." So the parameter is a LEVEL
				// filter, not a value to compare: the record only performs in
				// the level it names.
				//
				// Mists Of Avalon is the only installed user - one record in
				// level 6 (MoA07-XMarks2) whose parameter is 6, which is what
				// confirms the reading. Its group re-activates four moveables
				// after a reload, i.e. it restores state the savegame does not
				// carry.
				//
				// We fire the savegame half only. The hub half (a no-ResetHub
				// level change) needs a "variables carried across the finish
				// trigger" signal this port does not have yet; MoA's record is
				// reached by loading a save, and nothing installed depends on
				// the other path.
				//
				// This is a ONE-FRAME event, unlike GT_LOADED_SAVEGAME's
				// level-scoped flag: MoA's record carries no FGT_SINGLE_SHOT,
				// and its group's action 43 (activate moveable WITH TIMER)
				// re-issued every frame would keep resetting those timers.
				if (!ng_after_reloading_variables) {
					break;
				}
				if (global_trigger->parameter != -1 &&
				    global_trigger->parameter != (int32_t)gfCurrentLevel) {
					break;
				}
				global_trigger_condition_passed = true;
				break;
			}
			case GT_COLLIDE_STATIC_SLOT: {
				int32_t result = NGIsLaraCollidingWithStaticSlot(global_trigger->parameter);
				if (result >= 0) {
					global_trigger_condition_passed = true;
					ng_last_static_found = (int16_t)result;
				}
				break;
			}
			case GT_LARA_HOLDS_ITEM: {
				global_trigger_condition_passed = NGIsLaraHolding(global_trigger->parameter);
				break;
			}
			case GT_KEYBOARD_CODE:
			case GT_GAME_KEY1_COMMAND:
			case GT_GAME_KEY2_COMMAND:
				// Not in this pass, nor in TRNG's (jump table 0x1005c0b2: types
				// 23..25 go to "no such type"): NGProcessKeyGlobalTriggers.
				return false;
			case GT_SAVED_SAVEGAME:
			case GT_BEFORE_SAVING_VARIABLES:
			case GT_COMPLETED_SCALING_ON_ITEM:
				// Events only (log 1199), as in TRNG: its per-frame table sends 17 and 30
				// to "no such type" and 38 is past its end (type - 2 > 0x23). They are
				// fired by sgSaveGame, the save and hub writers and NGStepScaleItems
				// through NGDetectedGlobalTriggerEvent.
				return false;
			case GT_PICKED_UP_ITEM:
				// An event only (log 1246): NGNotifyPickedUpItem. TRNG re-arms a
				// FGT_SINGLE_SHOT_RESUMED record only at a pickup that finds it false, so a
				// second item of the same slot right after the first would pass unseen - the
				// same error as GT_USED_INVENTORY_ITEM's above, corrected the same way.
				if (global_trigger->flags & FGT_SINGLE_SHOT_RESUMED)
					ng_global_trigger_states[record_id].is_halted = false;
				return false;
			case GT_SCREEN_TIMER_REACHED:
				// TRNG 1.3.0.7 0x1005b6af (and 1.2.2.6, 1.2.2.7+ alike): the screen
				// timer in whole seconds (a signed division by 30) at or above the
				// parameter, a signed compare (log 1199). A stopped timer is 0.
				if ((int32_t)savegame.Level.Timer / 30 >= global_trigger->parameter)
					global_trigger_condition_passed = true;
				break;
			case GT_USING_BINOCULAR:
				// From TRNG 1.2.2.7 (Requiem's 1.2.2.7+ 0x10052649, 1.3.0.7 0x1005b83c):
				// FindSkipPhase's SKIP_BINOCULARS - a zoom (0x4BF2BC) and no laser sight
				// (0x4BF2C8) - with the parameter not read. TRNG 1.2.2.6 (Coyote Creek 2,
				// 0x100483a4) compares the zoom itself with the parameter, as the manual
				// still says: 128, the zoom the binoculars open at, or 0 for "not using".
				// Each game gets its own TRNG's (log 1199, as condition 20 in log 1198).
				if (is_mod_trng_version_equal_or_greater_than_target(1, 2, 2, 7)) {
					if (BinocularRange != 0 && !LaserSight)
						global_trigger_condition_passed = true;
				} else if (BinocularRange == global_trigger->parameter) {
					global_trigger_condition_passed = true;
				}
				break;
			case GT_FMV_COMPLETED:
				// TRNG 1.3.0.7 0x1005b954: the parameter is the FMV that last finished,
				// which is then forgotten (log 1199). See ng_last_completed_fmv.
				if (global_trigger->parameter == ng_last_completed_fmv) {
					global_trigger_condition_passed = true;
					ng_last_completed_fmv = -1;
				}
				break;
			case GT_NO_ACTION_ON_ITEM: {
				// TRNG 1.3.0.7 0x1005ba1c: the parameter's low 10 bits are an NGLE
				// moveable; true when it is in the level and no running effect names it
				// (log 1199; NGTrngRecordNamesItem).
				const int32_t item_number = NGScriptItemIndex(global_trigger->parameter & 0x3ff);
				if (item_number != -1 && !NGTrngRecordNamesItem((int16_t)item_number))
					global_trigger_condition_passed = true;
				break;
			}
			case GT_ALWAYS:
				global_trigger_condition_passed = true;
				break;
			case GT_TITLE_SCREEN:
				// TRNG 1.3.0.7 0x1005bf1b: outside the title level nothing (the
				// "not true" flag does not count there either); on it, true while
				// the menu on show is the one the parameter names - TSCR_MAIN_TITLES
				// 0, TSCR_NEW_GAME 1, the load list 2, TSCR_OPTIONS 3, which is the
				// exe's own word at 0x4BF54C. Until log 1037 the parameter was not
				// read, so every such record was true for as long as the title was.
				if (gfGameMode == GF_GAME_MODE_TITLE) {
					global_trigger_condition_passed = (global_trigger->parameter == TitleMenuNow());
				} else {
					title_screen_type_off_title = true;
				}
				break;
			case GT_TRNG_G_TIMER_EQUALS:
				// We don't evaluate AT ALL if the timer is inactive
				if (ng_global_timer_frame_increment == 0)
					return false;

				if (ng_global_timer == global_trigger->parameter) {
					global_trigger_condition_passed = true;
				}
				break;
			case GT_TRNG_L_TIMER_EQUALS:
				// We don't evaluate AT ALL if the timer is inactive
				if (ng_local_timer_frame_increment == 0)
					return false;

				if (ng_local_timer == global_trigger->parameter) {
					global_trigger_condition_passed = true;
				}
				break;
			case GT_SELECTED_INVENTORY_ITEM:
				return false;
			case GT_VSCROLL_COMPLETE:
				// The parameter is the NG-extra string being watched; the
				// manual's wording is "the vertical scrolling text of a given
				// string index has been completed".
				if (NGIsVerticalScrollComplete(global_trigger->parameter))
					global_trigger_condition_passed = true;
				break;
			case GT_VSCROLL_LAST_VISIBLE:
				if (NGIsVerticalScrollLastRowVisible(global_trigger->parameter))
					global_trigger_condition_passed = true;
				break;
			case GT_KEYPAD_SHOWED:
				// One-frame event from trng_keypad.cpp, raised when the pad
				// becomes interactive (after Lara's reach animation).
				// ASSUMPTION (no installed level uses GT 35/36): the
				// parameter names the keypad item, 0xffff/-1 meaning any.
				if (ng_keypad_shown_event_item >= 0) {
					if (global_trigger->parameter < 0 || (global_trigger->parameter & 0xffff) == 0xffff ||
					    NGScriptItemIndex(global_trigger->parameter) == ng_keypad_shown_event_item)
						global_trigger_condition_passed = true;
				}
				break;
			case GT_KEYPAD_REMOVED:
				if (ng_keypad_removed_event_item >= 0) {
					if (global_trigger->parameter < 0 || (global_trigger->parameter & 0xffff) == 0xffff ||
					    NGScriptItemIndex(global_trigger->parameter) == ng_keypad_removed_event_item)
						global_trigger_condition_passed = true;
				}
				break;
			case GT_ELEVATOR_STOPS_AT_FLOOR: {
				// Manual (script reference, "GT_ELEVATOR_STOPS_AT_FLOOR",
				// worked example "(1*4096)+137=4233"): Parameter packs
				// (FloorNumber[1-based] * 4096) + ElevatorIndex. Fired once
				// per configured elevator at level init (floor 1) and again
				// on every real arrival - see NGElevatorFireStopsAtFloor.
				int32_t elevator_ngle_id = global_trigger->parameter & 0xFFF;
				int32_t floor_index = ((global_trigger->parameter >> 12) & 0xF) - 1;
				for (int32_t gi = 0; gi < ng_elevator_stopped_event_count; gi++) {
					if (ng_elevator_stopped_events[gi].elevator_ngle_id == elevator_ngle_id &&
					    ng_elevator_stopped_events[gi].floor_index == floor_index) {
						global_trigger_condition_passed = true;
						break;
					}
				}
				break;
			}
			case GT_ELEVATOR_STARTS_FROM_FLOOR: {
				// Mirrors GT_ELEVATOR_STOPS_AT_FLOOR's parameter packing and
				// event-list mechanism, against the departure event instead.
				int32_t elevator_ngle_id = global_trigger->parameter & 0xFFF;
				int32_t floor_index = ((global_trigger->parameter >> 12) & 0xF) - 1;
				for (int32_t gi = 0; gi < ng_elevator_started_event_count; gi++) {
					if (ng_elevator_started_events[gi].elevator_ngle_id == elevator_ngle_id &&
					    ng_elevator_started_events[gi].floor_index == floor_index) {
						global_trigger_condition_passed = true;
						break;
					}
				}
				break;
			}
			case GT_CREATED_NEW_ITEM:
				// An event, not a state: NGProcessCreatedItems. FGT_SINGLE_SHOT_RESUMED re-arms here, as it did
				// before log 1253 and as GT_USED_INVENTORY_ITEM does by the ruling of log 1162.
				if (global_trigger->flags & FGT_SINGLE_SHOT_RESUMED)
					ng_global_trigger_states[record_id].is_halted = false;
				return false;
			default:
				if (NGGlobalTriggerTypeIsPluginEvent(global_trigger->type)) {
					// Event-only: see NGDetectedGlobalTriggerEvent.
					return false;
				}
				NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "Unimplemented GlobalTrigger type %u!", global_trigger->type);
				return false;
		}
	} else {
		switch (global_trigger->type) {
			case GT_SELECTED_INVENTORY_ITEM:
				if (selected_inventory_object_id == global_trigger->parameter)
					global_trigger_condition_passed = true;
				break;
			default:
				return false;
		}
	}

	bool management_replaced = false;

	// T4P_DEBUG_GT_TYPE_TRACE=1 (log 1199): each evaluation of the per-frame types built in
	// log 1199, before FGT_NOT_TRUE.
	if (T4P_GETENV("T4P_DEBUG_GT_TYPE_TRACE") && (global_trigger->type == GT_SCREEN_TIMER_REACHED ||
	        global_trigger->type == GT_USING_BINOCULAR || global_trigger->type == GT_FMV_COMPLETED ||
	        global_trigger->type == GT_NO_ACTION_ON_ITEM)) {
		fprintf(stderr, "GT_TYPE: gc=%u record_id=%d type=%u parameter=%d -> %d (timer=%u binoc=%d laser=%d item=%d)\n",
		        (uint32_t)GlobalCounter, record_id, global_trigger->type, global_trigger->parameter,
		        (int32_t)global_trigger_condition_passed, (uint32_t)savegame.Level.Timer, BinocularRange, LaserSight,
		        global_trigger->type == GT_NO_ACTION_ON_ITEM ? NGScriptItemIndex(global_trigger->parameter & 0x3ff) : -1);
	}

	// FGT_NOT_TRUE inverts the TYPE's own test, and TRNG applies it inside each
	// case of its per-frame switch (1.3.0.7: jump table 0x1005c0b2 at type - 2).
	// GT_CONDITION_GROUP (0x1005ba13) and GT_ALWAYS (0x1005b94b) set "true" and
	// jump past it, and nothing after the switch inverts (0x1005c066) - the
	// manual: the flag "does not affect the further Condition Trigger Group".
	// Until log 1000 the port inverted these two as well, so such a trigger never
	// performed its group. Peak Pyramid level 1's GT 97 (NOT_TRUE +
	// SINGLE_SHOT_RESUMED over the condition of GT 96) re-enables GT 96 that way
	// on TRNG; Coyote Creek 2 Eldorado's GT 11 tests a group no level defines.
	if ((global_trigger->flags & FGT_NOT_TRUE) && global_trigger->type != GT_CONDITION_GROUP && global_trigger->type != GT_ALWAYS && !title_screen_type_off_title)
		global_trigger_condition_passed = !global_trigger_condition_passed;

	if (global_trigger->flags & FGT_REPLACE_MANAGEMENT) {
		if (global_trigger_condition_passed)
			management_replaced = true;
	}

	bool global_trigger_should_on_false_triggergroup = false;

	if (global_trigger_condition_passed) {
		if ((condition_trigger_group_id == 0xffff || NGTriggerGroupFunction(condition_trigger_group_id, TRIGGER_GROUP_EXECUTION_MULTIPLE))) {
			if (!ng_global_trigger_states[record_id].is_halted) {
				uint32_t perform_trigger_group_id = global_trigger->perform_trigger_group;

				if (perform_trigger_group_id != 0xffff) {
					if (T4P_GETENV("T4P_DEBUG_GT_FIRE"))
						fprintf(stderr, "GT_FIRE: gc=%u record_id=%d type=%u cond_tg=%u perform_tg=%u\n",
						        (uint32_t)GlobalCounter, record_id, global_trigger->type,
						        (uint32_t)condition_trigger_group_id, perform_trigger_group_id);
					NGTriggerGroupFunction(perform_trigger_group_id, TRIGGER_GROUP_EXECUTION_MULTIPLE);
				} else {
					NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "Unimplemented 'default' perform parameter in GlobalTrigger");
				}
				ng_global_trigger_ran_group = true;

				// Both tests, in the DLL's order (0x1005ae2c / 0x1005ae6e): a record
				// with both bits is disabled for good (log 821; none installed).
				if (global_trigger->flags & FGT_SINGLE_SHOT)
					ng_global_trigger_states[record_id].is_disabled = true;
				if (global_trigger->flags & FGT_SINGLE_SHOT_RESUMED)
					ng_global_trigger_states[record_id].is_halted = true;
			} else {
				// A waiting (halted) trigger counts as FALSE and runs its on-false
				// group - DLL 0x1005b479: `if (flags & 0x4000) result = 0`, read
				// for log 821.
				global_trigger_should_on_false_triggergroup = true;
			}
		} else {
			if (global_trigger->flags & FGT_SINGLE_SHOT_RESUMED)
				ng_global_trigger_states[record_id].is_halted = false;

			global_trigger_should_on_false_triggergroup = true;
		}
	} else {
		// A SINGLE_SHOT_RESUMED one-shot re-arms whenever the trigger's own
		// base condition (distance, collision, ...) stops being true - that
		// is what distinguishes it from plain SINGLE_SHOT: it fires once per
		// approach/entry, not once ever. Previously the only re-arm was in
		// the condition-TRIGGER-GROUP-false branch above, which never runs
		// for the common case condition_trigger_group == 0xffff, leaving
		// such triggers permanently dead after their first shot even when a
		// script explicitly re-enables them (Movement At The Monastery's
		// staged Yeshe conversation, GT 100, relies on exactly that).
		if (global_trigger->flags & FGT_SINGLE_SHOT_RESUMED)
			ng_global_trigger_states[record_id].is_halted = false;

		global_trigger_should_on_false_triggergroup = true;
	}

	if (global_trigger_should_on_false_triggergroup) {
		uint32_t on_false_trigger_group_id = global_trigger->on_false_trigger_group;
		if (on_false_trigger_group_id != 0xffff) {
			NGTriggerGroupFunction(on_false_trigger_group_id, TRIGGER_GROUP_EXECUTION_MULTIPLE);
			ng_global_trigger_ran_group = true;
			// TRNG's perform routine (0x1005ad7b) runs the perform OR the on-false
			// group and THEN disables a FGT_SINGLE_SHOT trigger - either branch
			// spends the shot. Easter Gardens' GT 13 picks the ending once
			// (all eggs -> organizer 22, else 21); disabling only after the
			// true branch let both endings run on top of each other (log 694).
			//
			// FGT_SINGLE_SHOT_RESUMED with an on-false group is NOT taken from
			// the DLL (log 821): its perform routine sets the waiting bit 0x4000
			// after the on-false group as well (0x1005ae6e), and a waiting
			// trigger is forced false (0x1005b479) - so there the perform group
			// can only ever run if the condition holds on the very first frame.
			// That is an error of the original; here the trigger waits only
			// after its PERFORM group and re-arms on a false frame. No installed
			// script has such a record (census of log 821), nor one with both
			// single-shot bits (the DLL lets plain FGT_SINGLE_SHOT win there).
			if (global_trigger->flags & FGT_SINGLE_SHOT)
				ng_global_trigger_states[record_id].is_disabled = true;
		}
	}

	return management_replaced;
}
#include "../../tomb4/pch.h"
#ifdef __APPLE__
#include <execinfo.h>
#endif

#include "trng_flep_objects.h"
#include "trng.h"
#include "trng_akyvmix.h"   // Plugin_AkyVMix01's actions (log 1301)
#include "trng_action.h"
#include "trng_flep_triggers.h"   // FLEP's submarine's (log 1317)
#include "trng_scale_item.h"   // actions 98 - 101
#include "trng_transform.h"    // action 102
#include "trng_add_effect.h"
#include "trng_cutscene_actor.h"
#include "trng_cutscene_camera.h"
#include "trng_speech.h"
#include "trng_elevator.h"
#include "trng_extra_state.h"
#include "trng_flipeffect.h"
#include "trng_script_parser.h"

#include "../../specific/function_stubs.h"
#include "../../specific/file.h"
#include "../../tomb4/mod_config.h"

#include "../../tomb4/tomb4plus/t4plus_items.h"

#include "../objects/creatures/baboon.h"

#include "../control.h"
#include "../effects.h"
#include "../objects.h"
#include "../door.h"
#include "../items.h"
#include "../lot.h"
#include "../effect2.h"
#include "../lara1gun.h"
#include "../sound.h"
#include "../box.h"
#include "../camera.h"
#include "../spotcam.h"
#include "../lara.h"
#include "../traps.h"
#include "../gameflow.h"
#include "trng_inventory.h"
#include "trng_progressive_action.h"

uint32_t scanned_action_count;
NGScannedAction scanned_actions[NG_MAX_SCANNED_ACTIONS];
uint32_t old_action_count;
NGOldTrigger old_actions[NG_MAX_OLD_ACTIONS];

// TRNG 1.3.1.0's CreateNewMoveable (0x1003020d). Its item keeps the OCB of whatever was made in its place before
// (CreateItem and InitialiseItem clear every other field); here it starts without, and without a freeze, a move or
// the like the port keeps beside the item. No free item: TRNG's callers write to items[-1].
int16_t NGCreateNewMoveable(int16_t object_number, int32_t x, int32_t y, int32_t z, int16_t room_number) {
	const int16_t item_number = CreateItem();
	if (item_number == NO_ITEM)
		return NO_ITEM;

	ITEM_INFO *item = &items[item_number];
	NGResetItemExtraData(item_number);
	item->object_number = object_number;
	item->pos.x_pos = x;
	item->pos.y_pos = y;
	item->pos.z_pos = z;
	item->trigger_flags = 0;

	FLOOR_INFO *floor = GetFloor(x, y - 128, z, &room_number);
	item->floor = GetHeight(floor, x, y, z);
	item->room_number = room_number;

	InitialiseItem(item_number);
	AddActiveItem(item_number);
	return item_number;
}

// Action 97 (TRNG 1.3.1.0 only, 0x100428a4 with CreateNewMoveable 0x1003020d, log 1246): an
// inventory item lies where `at` stands - on the floor below it, 20 units up, turned as it is
// turned, lit by the room (shade 0xC210) - and is the "found item" from now on. It is picked up
// like any other, and GT_CREATED_NEW_ITEM sees it.
// [port] TRNG's item keeps the OCB of whatever was made in its place before (CreateItem and
// InitialiseItem clear every other field), which is the way it is picked up: cleared here (the
// port's ruling, as that the item is still there after a save or a return to the
// level - sgIsLaidItem). An object the level does not have is not made, nor one the item table
// has no place for (TRNG writes to items[-1]).
static void NGLayDownInventoryItem(const ITEM_INFO *at, int16_t object_number) {
	if (!objects[object_number].loaded) {
		NGLog(NG_LOG_TYPE_ERROR, "NGAction 97: the level has no object %d to lay down", (int32_t)object_number);
		return;
	}

	const int16_t item_number = NGCreateNewMoveable(object_number, at->pos.x_pos, at->floor - 20, at->pos.z_pos, at->room_number);
	if (item_number == NO_ITEM) {
		NGLog(NG_LOG_TYPE_ERROR, "NGAction 97: no free item for object %d", (int32_t)object_number);
		return;
	}

	ITEM_INFO *item = &items[item_number];
	item->pos.x_rot = 0;
	item->pos.y_rot = at->pos.y_rot;
	item->pos.z_rot = 0;
	item->shade = (int16_t)0xC210;
	NGStoreItemIndexConditional(item_number);

	if (T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
		fprintf(stderr, "NGACTION 97: gc=%u item %d (obj %d) laid down at (%d,%d,%d) y_rot=%d room %d floor=%d under obj %d at (%d,%d,%d) floor=%d\n",
		        (uint32_t)GlobalCounter, (int32_t)item_number, (int32_t)object_number, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
		        (int32_t)item->pos.y_rot, (int32_t)item->room_number, item->floor, (int32_t)at->object_number,
		        at->pos.x_pos, at->pos.y_pos, at->pos.z_pos, at->floor);
		fflush(stderr);
	}
}

// See trng_action.h. Small per-level set of object slots NG action 14
// (KILL_OBJECT) has genuinely killed via KillItem() - populated the moment a
// permanent (item_id < level_items) item is killed, and persisted across
// reload by savegame chunk 0x8455 (trng_savegame.cpp), the same shape as the
// subtitle-slot chunk 0x8452: reset at level init, restored from the save
// file BEFORE RestoreLevelData's classic item loop runs.
int32_t ng_script_killed_slots[NG_MAX_SCRIPT_KILLED_SLOTS];
int32_t ng_script_killed_slot_count = 0;

void NGResetScriptKilledSlots() {
	ng_script_killed_slot_count = 0;
}

bool NGWasSlotScriptKilled(int32_t object_number) {
	for (int32_t i = 0; i < ng_script_killed_slot_count; i++) {
		if (ng_script_killed_slots[i] == object_number) {
			return true;
		}
	}
	return false;
}

void NGMarkSlotScriptKilled(int32_t object_number) {
	if (T4P_GETENV("T4P_DEBUG_SCRIPT_KILL")) {
		fprintf(stderr, "SCRIPTKILL: mark slot %d (already=%d count=%d)\n",
		        object_number, (int32_t)NGWasSlotScriptKilled(object_number), ng_script_killed_slot_count);
		fflush(stderr);
	}
	if (NGWasSlotScriptKilled(object_number)) {
		return;
	}
	if (ng_script_killed_slot_count >= NG_MAX_SCRIPT_KILLED_SLOTS) {
		NGLog(NG_LOG_TYPE_ERROR, "NGMarkSlotScriptKilled: too many distinct killed slots this level");
		return;
	}
	ng_script_killed_slots[ng_script_killed_slot_count++] = object_number;
}

// Action 38, "Hurt <#>enemy removing (E)Vitality points", as TRNG 1.3.0.7 does it
// (handler 0x1003f71b; Paolone's source, case 38, agrees): (E) is taken from the hit
// points as a 16-bit word and a negative result is raised to 0 - for any item, alive or
// not, Lara included (Kitten level 2's thorns hurt LARA this way, 5 x 50: NGLE id 54 is
// her item). Until log 1197 the port subtracted only while the hit points were above 0
// and never clamped (upstream's first TRNG layer): an overkill left them negative, and
// an item already at or below 0 (an animating's -16384, a dead Lara's -1) kept its value
// where TRNG sets 0.
void NGHurtEnemy(uint16_t item_id, uint16_t damage) {
	ITEM_INFO *item = T4PlusGetItemInfoForID(item_id);
	if (item) {
		const int16_t before = item->hit_points;
		item->hit_points = (int16_t)(item->hit_points - (int16_t)damage);
		if (item->hit_points < 0) {
			item->hit_points = 0;
		}
		if (T4P_GETENV("T4P_DEBUG_CREATURE")) {
			fprintf(stderr, "ACTION38: gc=%u item=%d slot=%d hp %d - %d -> %d\n", (uint32_t)GlobalCounter, (int)item_id,
				(int)item->object_number, (int)before, (int)damage, (int)item->hit_points);
		}
	}
}

// Backing store for NG actions 55/56/57. TRNG keeps these in its savegame
// memory, so they survive a save/load; the keys it generates sit in a narrow
// band (0x1C0..0x202) but the array is sized generously and bounds-checked
// rather than assuming that stays true.
#define NG_POSITION_SLOT_COUNT 0x400
static int32_t ng_position_slots[NG_POSITION_SLOT_COUNT];

void NGSetPositionSlot(int32_t key, int32_t value) {
	if (key < 0 || key >= NG_POSITION_SLOT_COUNT) {
		NGLog(NG_LOG_TYPE_ERROR, "NGAction: position slot key %d out of range", key);
		return;
	}
	ng_position_slots[key] = value;
}

int32_t NGGetPositionSlot(int32_t key) {
	if (key < 0 || key >= NG_POSITION_SLOT_COUNT) {
		NGLog(NG_LOG_TYPE_ERROR, "NGAction: position slot key %d out of range", key);
		return 0;
	}
	return ng_position_slots[key];
}

void NGResetPositionSlots() {
	memset(ng_position_slots, 0, sizeof(ng_position_slots));
}

// The DLL's move-item speed provider (thunk 0x100036b1 -> 0x1003b41c), shared
// by the whole action 30-36 move family: an item in the ANIMATING slots
// (ANIMATING1..ANIMATING16_MIP) whose OCB low byte is non-zero moves at its
// OCB value in units per frame; everything else takes the engine default of
// 32. Yeshe the levitating monk in Movement At The Monastery is ANIMATING4
// with OCB 2 - hardcoding 32 made his one-click hover a 8-frames-per-half-
// cycle vibration instead of a gentle four-second bob.
int32_t NGGetMoveActionSpeed(uint16_t item_id) {
	ITEM_INFO* item = T4PlusGetItemInfoForID(item_id);
	if (item &&
	        item->object_number >= ANIMATING1 && item->object_number <= ANIMATING16_MIP &&
	        (item->trigger_flags & 0xff) != 0) {
		return item->trigger_flags;
	}
	// Not a hard-coded 32: the engine default is 32, but `Customize=
	// CUST_SPEED_MOVING, Speed` overrides it per level for exactly the items
	// this branch covers. Confirmed against Tomb_NextGeneration.dll 0x1003b41c,
	// which applies the OCB override only for slots 0x1ab..0x1ca
	// (ANIMATING1..ANIMATING16_MIP) with a non-zero OCB low byte and otherwise
	// reads a settings field — the field CUST_SPEED_MOVING writes.
	if (gfCurrentLevel >= 0 && gfCurrentLevel < MAX_NG_LEVELS) {
		return ng_levels[gfCurrentLevel].move_action_speed;
	}
	return 32;
}

// TRNG's AttivaMoveable: action 43 "activate <#>moveable with (E) timer", 44 "untrigger
// <#>moveable", flipeffects 145 / 146 for an ItemGroup, and (E) 0 of action 86. The same
// routine in every installed build (1.3.0.7 0x1003b634, 1.2.2.7 0x10034993, 1.2.2.6
// 0x10030fe3): the exe's own TO_OBJECT (0x44A51E) over again, with all five code bits.
// Until log 1239 the two actions used T4PlusActivateItem, which tests no one-shot flag.
//  - activate: nothing for an object a one-shot trigger has used up (0x100; a dead enemy
//    has it too) or for a running dart emitter; the timer in seconds, but 1 is one TICK,
//    as in the exe; negative = it starts after that time.
//  - untrigger: a dart emitter is taken off the active list (its control does not ask
//    for the code bits); nothing for an object a one-shot antitrigger has used up (0x80);
//    the timer is not touched.
// TRNG's `Flags & 4` (mark the object as used up itself) never runs: its callers pass
// SCANF_ flags, which start at 0x100 - the same slip as in the camera action (41).
void NGActivateMoveable(int16_t item_number, int16_t seconds, bool untrigger) {
	ITEM_INFO *item = T4PlusGetItemInfoForID(item_number);
	if (!item)
		return;

	if (untrigger) {
		if (item->object_number == DART_EMITTER)
			RemoveActiveItem(item_number);
		if (item->flags & IFL_ANTITRIGGER_ONESHOT)
			return;
		if (item->object_number == EARTHQUAKE) {
			item->item_flags[0] = 0;
			item->item_flags[1] = 100;
		}
		item->flags &= ~(IFL_CODEBITS | IFL_REVERSE);
		return;
	}

	if (item->flags & IFL_INVISIBLE)
		return;
	if (item->object_number == DART_EMITTER && item->active)
		return;

	item->timer = seconds;
	if (seconds != 1)
		item->timer = (int16_t)(seconds * NG_TICKS_PER_SECOND);
	item->flags |= IFL_CODEBITS | IFL_TRIGGERED;

	if (item->active)
		return;

	if (objects[item->object_number].intelligent) {
		if (item->status == ITEM_INACTIVE) {
			item->status = ITEM_ACTIVE;
			AddActiveItem(item_number);
			EnableBaddieAI(item_number, 1);
		} else if (item->status == ITEM_INVISIBLE) {
			item->status = EnableBaddieAI(item_number, 0) ? ITEM_ACTIVE : ITEM_INVISIBLE;
			AddActiveItem(item_number);
		}
		return;
	}

	item->touch_bits = 0;
	AddActiveItem(item_number);
	item->status = ITEM_ACTIVE;
}

// Does a door (one that asks TriggerActive) stand open / shut for good - no time running,
// nothing that will turn it round again? The animation may still be on its way there.
static bool NGDoorStandsForGood(const ITEM_INFO *item, bool open) {
	const bool reverse = (item->flags & IFL_REVERSE) != 0;
	const bool triggered = (item->flags & IFL_CODEBITS) == IFL_CODEBITS;
	if (triggered && item->timer != 0 && item->timer != -1)
		return false;
	return ((triggered && item->timer == 0) ? !reverse : reverse) == open;
}

// Action 26, "(E) open / close <#>door": (E) 0 closes, anything else opens. The same in
// every installed build (1.3.0.7 0x1003ef38, 1.2.2.7 0x100380a4, 1.2.2.6 0x1003201a): it
// acts only on a door that stands the other way - animation state 0 is closed - or when the
// floor trigger has a time, and then it is AttivaMoveable, as action 43 / 44.
//  - a time on a door PLACED open shuts it for that time, since its reverse bit turns the
//    trigger round (Ashes Beyond Time's door 157 with its countdown on the screen; The Tale
//    of Hatshepsut's three platforms, trapdoors 306-308, 14 seconds after the lever);
//  - push / pull, kick and underwater doors do not ask for the code bits: they are set
//    going by their animation.
// Until log 1240 the port undid the reverse bit's meaning instead (upstream's version: a
// door placed open got its code bits inverted and no time), reset the timer every time and
// set the code bits of a push, kick or underwater door, which does not read them.
//
// DEVIATION (the port's ruling): TRNG's test of the animation state drops an
// order without a time when the door is open on a running time or still swinging shut - a
// second lever's "open" is lost and the door shuts all the same (Another Bloody Christmas,
// trapdoor 153 and door 112; Secrets of Cleopatra's Tomb, door 125). Here a door or
// trapdoor obeys unless it stands that way for good already. The same test covers a door
// that was placed open and shut by an ordinary trigger: TRNG's "open" leaves its reverse bit
// and with it the door shut. A save made before log 1240 holds such doors too.
void NGOpenOrCloseDoor(int16_t item_number, bool open) {
	ITEM_INFO *item = T4PlusGetItemInfoForID(item_number);
	if (!item)
		return;

	const int16_t seconds = (int16_t)NGGetLastTriggerTimer();
	void (*const control)(int16_t) = objects[item->object_number].control;
	// FLEP's lift doors too (log 1312): their animation never leaves state 0, so TRNG takes every one for shut and its "close" does
	// nothing to an open one. And FLEP's old-style trapdoors (log 1313), which ask TriggerActive as TR4's do.
	const bool obeys = control == DoorControl || control == TrapDoorControl || control == LiftDoorsControl || control == OldTrapDoorControl;

	if (!seconds) {
		if (obeys ? NGDoorStandsForGood(item, open) : (item->current_anim_state != 0) == open)
			return;
	}

	if (!open) {
		NGActivateMoveable(item_number, seconds, true);
	} else if (item->object_number >= PUSHPULL_DOOR1 && item->object_number <= UNDERWATER_DOOR) {
		item->status = ITEM_ACTIVE;
		AddActiveItem(item_number);
		item->goal_anim_state = 1;
		AnimateItem(item);
	} else {
		if (!seconds && obeys && !(item->flags & IFL_INVISIBLE))
			item->flags &= ~IFL_REVERSE;
		NGActivateMoveable(item_number, seconds, false);
	}
}

int32_t NGPerformTRNGAction(uint16_t action_timer, uint16_t item_id, int32_t flags) {
	static uint16_t degrees_table[] = { 0x2000,0x4000,0x6000,0x8000,0xA000,0xC000,0xE000,0x0000 };
	const int32_t DEGREES_TABLE_COUNT = sizeof(degrees_table) / sizeof(uint16_t);

	uint8_t action_type = (uint8_t)action_timer & 0xff;
	// (E) is 7 bits for EVERY action: TRNG's action performer (1.3.0.7, 0x1003e315,
	// the one routine floor triggers, TriggerGroups, GlobalTriggers, Organizers and
	// animation commands all reach) masks the high byte with 0x7f (0x1003e332)
	// before it dispatches, so no handler ever sees bit 7. Masked here once, as
	// there, since log 1197 - until then each handler masked or not on its own.
	uint8_t extra_timer = (uint8_t)((action_timer >> 8) & 0x7f);

	int32_t repeat_type = 1;

	// TEMP DEBUG (Movement At The Monastery book-cutscene repro): trace every
	// NG Action dispatch so we can see exactly which action codes a level's
	// trigger group fires, since NGLog's "unimplemented" messages are
	// silently discarded in this build (Log() is a no-op unless DO_LOG is
	// defined at compile time).
	if (T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
		fprintf(stderr, "NGACTION: type=%u extra_timer=%u item_id=%d flags=%#x\n", action_type, extra_timer, item_id, flags);
		fflush(stderr);
	}

	// Narrow trace for the move-item family (actions 30-35). These start a
	// multi-second slide that only shows up long after the trigger fired, so
	// knowing the frame it was requested on - and that it was requested at all
	// - is what connects a drifting object back to its cause.
	if (T4P_GETENV("T4P_DEBUG_MOVE_ACTIONS") && action_type >= 30 && action_type <= 35) {
		ITEM_INFO* moved = T4PlusGetItemInfoForID(item_id);
		fprintf(stderr, "MOVEACTION: gc=%u action=%u item=%d obj=%d E=%u clicks=%d pos=(%d,%d,%d) flags=%#x\n",
		        (uint32_t)GlobalCounter, action_type, item_id, moved ? moved->object_number : -1,
		        extra_timer, (extra_timer + 1),
		        moved ? moved->pos.x_pos : 0, moved ? moved->pos.y_pos : 0, moved ? moved->pos.z_pos : 0,
		        flags);
#ifdef __APPLE__
		// Who asked for this? These come from a floor-data sector that Lara is
		// nowhere near, so the call path is the whole question.
		void* move_frames[24];
		int32_t move_frame_count = backtrace(move_frames, 24);
		backtrace_symbols_fd(move_frames, move_frame_count, fileno(stderr));
#endif
		fflush(stderr);
	}

	if (item_id < 0) {
		NGLog(NG_LOG_TYPE_ERROR, "ActionNG: Negative item ID!");
		return repeat_type;
	}

	if (item_id >= ITEM_COUNT) {
		NGLog(NG_LOG_TYPE_ERROR, "NGAction %u: item number %d out of range (E=%u)", action_type, item_id, extra_timer);
		return repeat_type;
	}

	switch (action_type) {
		// TRNG 1.3.0.7 0x1003e3ad (1.2.2.7 0x100374fa, 1.2.2.6 0x100314bd), read
		// in log 951: speed 0xa0 for actions 1 / 2, 0x160 for 3 / 4; duration
		// degrees[(E)] / speed, at least 1; an odd action turns +, an even one -.
		// An item that is ALREADY turning keeps its record: the first record of
		// the item's that is a horizontal turn (type 1) or a "turn until facing"
		// (type 9) is overwritten and the turn starts over from where the item
		// stands. Until log 951 the port compared the record's type with the
		// ACTION number - two numberings - so action 1 refused while the item
		// turned, action 2 refused while it TILTED, and 3 / 4 added a second
		// record: two turns at once.
		case TURN_X_ANIMATING_MOVING_SLOWLY_IN_CLOCKWISE_OF_DEGREES:
		case TURN_X_ANIMATING_MOVING_SLOWLY_IN_INVERSE_CLOCKWISE_OF_DEGREES:
		case TURN_X_ANIMATING_MOVING_FASTLY_IN_CLOCKWISE_OF_DEGREES:
		case TURN_X_ANIMATING_MOVING_FASTLY_IN_INVERSE_CLOCKWISE_OF_DEGREES: {
			if (extra_timer >= DEGREES_TABLE_COUNT) {
				break;
			}

			NGProgressiveAction* progressive_action = nullptr;
			for (int32_t i = 0; i < progressive_action_count; i++) {
				if (progressive_actions[i].item_index == item_id &&
				        (progressive_actions[i].type == AZ_ROTATE_ITEM_HORIZONTAL || progressive_actions[i].type == AZ_TURN_FACING_HORIZONTAL)) {
					progressive_action = &progressive_actions[i];
					break;
				}
			}

			if (!progressive_action) {
				progressive_action = NGCreateProgressiveAction();
				if (!progressive_action) {
					break;
				}
			}

			int32_t speed = 352;
			if (action_type == TURN_X_ANIMATING_MOVING_SLOWLY_IN_CLOCKWISE_OF_DEGREES ||
			        action_type == TURN_X_ANIMATING_MOVING_SLOWLY_IN_INVERSE_CLOCKWISE_OF_DEGREES) {
				speed = 160;
			}

			progressive_action->type = AZ_ROTATE_ITEM_HORIZONTAL;
			progressive_action->duration = (degrees_table[extra_timer] / speed) & 0xffff;
			if (progressive_action->duration < 1) {
				progressive_action->duration = 1;
			}
			progressive_action->argument1_u16 = speed;

			NGAddItemMoved(item_id);

			progressive_action->item_index = item_id;
			if (action_type == TURN_X_ANIMATING_MOVING_SLOWLY_IN_CLOCKWISE_OF_DEGREES ||
			        action_type == TURN_X_ANIMATING_MOVING_FASTLY_IN_CLOCKWISE_OF_DEGREES) {
				progressive_action->argument2_i32[0] = 1;
			} else {
				progressive_action->argument2_i32[0] = -1;
			}

			repeat_type = 1;

			break;
		}
		case TURN_X_ANIMATING_MOVING_ENDLESSLY_IN_WAY: {
			NGProgressiveAction *progressive_action = nullptr;
			for (int32_t i = 0; i < progressive_action_count; i++) {
				if (progressive_actions[i].item_index == item_id &&
				        (progressive_actions[i].type == AZ_ROTATE_ITEM_HORIZONTAL || progressive_actions[i].type == AZ_TURN_FACING_HORIZONTAL)) {
					progressive_action = &progressive_actions[i];
					break;
				}
			}

			if (!progressive_action) {
				progressive_action = NGCreateProgressiveAction();
				if (!progressive_action) {
					break;
				}
			}

			int32_t speed = 352;
			if ((extra_timer & 1) == 0)
				speed = 160;

			progressive_action->duration = 0xffff;
			progressive_action->argument1_u16 = speed;
			progressive_action->type = AZ_ROTATE_ITEM_HORIZONTAL;
			// A newly created action defaults item_index to 0, so without this
			// an endless turn rotates item 0 instead of its target (the finite
			// case at TURN_..._OF_DEGREES and the vertical case both set it).
			// This is what spun ABC coldinside's DOUBLE_DOORS (item 0) forever.
			progressive_action->item_index = item_id;

			NGAddItemMoved(item_id);

			if (extra_timer & 2)
				progressive_action->argument2_i32[0] = -1;
			else
				progressive_action->argument2_i32[0] = 1;

			repeat_type = 1;

			break;
		}
		case TURN_VERTICALLY_X_ANIMATING_MOVING_SLOWLY_IN_CLOCKWISE_OF_DEGREES:
		case TURN_VERTICALLY_X_ANIMATING_MOVING_SLOWLY_IN_INVERSE_CLOCKWISE_OF_DEGREES:
		case TURN_VERTICALLY_X_ANIMATING_MOVING_FASTLY_IN_CLOCKWISE_OF_DEGREES:
		case TURN_VERTICALLY_X_ANIMATING_MOVING_FASTLY_IN_INVERSE_CLOCKWISE_OF_DEGREES: {
			if (extra_timer >= DEGREES_TABLE_COUNT) {
				break;
			}

			NGProgressiveAction* progressive_action = nullptr;
			for (int32_t i = 0; i < progressive_action_count; i++) {
				if (progressive_actions[i].item_index == item_id &&
				        (progressive_actions[i].type == AZ_ROTATE_ITEM_VERTICAL || progressive_actions[i].type == AZ_TURN_FACING_VERTICAL)) {
					progressive_action = &progressive_actions[i];
					break;
				}
			}

			if (!progressive_action) {
				progressive_action = NGCreateProgressiveAction();
				if (!progressive_action) {
					break;
				}
			}

			// FAITHFUL, do not "fix": this compares against the HORIZONTAL actions
			// (1, 2), so inside the vertical cases (6..9) it is never true and
			// "turn vertically SLOWLY" runs at the fast speed. TRNG does exactly
			// that - its vertical handler (Tomb_NextGeneration.dll 0x1003e69a)
			// carries the horizontal handler's test unchanged, `cmp action, 3;
			// jge -> 0x160 else 0xa0`, and every vertical action number is >= 3.
			// Checked against the DLL in the 2026-11-13 code review, which had
			// flagged this as a copy-paste error.
			int32_t speed = 352;
			if (action_type == TURN_X_ANIMATING_MOVING_SLOWLY_IN_CLOCKWISE_OF_DEGREES ||
			        action_type == TURN_X_ANIMATING_MOVING_SLOWLY_IN_INVERSE_CLOCKWISE_OF_DEGREES) {
				speed = 160;
			}

			progressive_action->type = AZ_ROTATE_ITEM_VERTICAL;
			progressive_action->duration = (degrees_table[extra_timer] / speed) & 0xffff;
			if (progressive_action->duration < 1) {
				progressive_action->duration = 1;
			}
			progressive_action->argument1_u16 = speed;

			NGAddItemMoved(item_id);

			progressive_action->item_index = item_id;
			// The way is `action & 1` in the DLL (1.3.0.7 0x1003e70d, 1.2.2.7
			// 0x10037873): ODD actions (7, 9, "inverse clockwise") get +1, which
			// the per-frame step (0x1004eb11) adds to x_rot; EVEN ones (6, 8,
			// "clockwise") get -1. The horizontal twin's test reads the same
			// there and comes out the other way only because its "clockwise"
			// numbers (1, 3) are odd. Until log 951 the port gave 6 / 8 the +1,
			// so every timed tilt went the opposite way to TRNG's (Requiem's
			// inferno, Another Bloody Christmas, Peak Pyramid).
			progressive_action->argument2_i32[0] = (action_type & 1) ? 1 : -1;

			repeat_type = 1;

			break;
		}
		case TURN_VERTICALLY_X_ANIMATING_MOVING_ENDLESS_IN_WAY: {
			NGProgressiveAction* progressive_action = nullptr;
			for (int32_t i = 0; i < progressive_action_count; i++) {
				if (progressive_actions[i].item_index == item_id &&
				        (progressive_actions[i].type == AZ_ROTATE_ITEM_VERTICAL || progressive_actions[i].type == AZ_TURN_FACING_VERTICAL)) {
					progressive_action = &progressive_actions[i];
					break;
				}
			}

			if (!progressive_action) {
				progressive_action = NGCreateProgressiveAction();
				if (!progressive_action) {
					break;
				}
			}

			int32_t speed = 352;
			if ((extra_timer & 1) == 0)
				speed = 160;

			progressive_action->duration = 0xffff;
			progressive_action->argument1_u16 = speed;
			progressive_action->type = AZ_ROTATE_ITEM_VERTICAL;
			// The record's item, as TRNG stores it (DLL 0x1003e823: `mov [rec+2],
			// item`) and as the horizontal twin above does. Without it a new
			// record tilted item 0, and a recycled one whatever index its last
			// user left behind (code review 2026-11-13).
			progressive_action->item_index = item_id;

			NGAddItemMoved(item_id);

			if (extra_timer & 2)
				progressive_action->argument2_i32[0] = -1;
			else
				progressive_action->argument2_i32[0] = 1;

			repeat_type = 1;

			break;
		}
		case TURN_IMMEDIATELY_X_OF_DEGREES_CLOCKWISE: {
			// Should we add NGAddItemMoved here?

			ITEM_INFO *item = T4PlusGetItemInfoForID(item_id);
			if (item && extra_timer < DEGREES_TABLE_COUNT) {
				item->pos.y_rot += degrees_table[extra_timer];
			}
			break;
		}
		case TURN_IMMEDIATELY_X_OF_DEGREES_INVERSE_CLOCKWISE: {
			// Should we add NGAddItemMoved here?

			ITEM_INFO* item = T4PlusGetItemInfoForID(item_id);
			if (item && extra_timer < DEGREES_TABLE_COUNT) {
				item->pos.y_rot -= degrees_table[extra_timer];
			}
			break;
		}
		case PERFORM_FLIPEFFECT_ON_ITEM: {
			// TRNG's handler (1.3.0.7 0x1003e8a1, 1.2.2.6 0x100319b3, log 951):
			// LastFlipEffect = (E), the item marked moved, ValTimerTrigger
			// (0x4BF2D4, the exe's TriggerTimer) = 0, then effect_routines[(E)]
			// called with the item. Nothing else - no "extra item routine". A
			// routine that ends itself (`flipeffect = -1`) is run again while
			// Lara stays on the trigger (0); one still running is not (1) - the
			// rule of the classic flipeffects below 47 too. This was the other
			// way round until log 951. (In 1.3.0.x the wrapper around the
			// dispatcher returns 1 for every stock action whatever this says;
			// the port keeps the dispatcher's own rule, as 1.2.2.x does - the
			// port's ruling, log 951.)
			repeat_type = 0;
			flipeffect = extra_timer;

			NGAddItemMoved(item_id);

			ITEM_INFO *item = T4PlusGetItemInfoForID(item_id);
			if (item) {
				TriggerTimer = 0;
				effect_routines[extra_timer](item);
			}

			if (flipeffect != -1) {
				repeat_type = 1;
			}

			break;
		}
		case KILL_OBJECT: {
			ITEM_INFO *item = T4PlusGetItemInfoForID(item_id);
			if (T4P_GETENV("T4P_DEBUG_SCRIPT_KILL")) {
				fprintf(stderr, "SCRIPTKILL: KILL_OBJECT item_id=%d extra_timer=%d item=%p level_items=%d active=%d status=%d obj=%d\n",
				        (int32_t)item_id, (int32_t)extra_timer, (void*)item, (int32_t)level_items,
				        item ? (int32_t)item->active : -1, item ? (int32_t)item->status : -1,
				        item ? (int32_t)item->object_number : -1);
				fflush(stderr);
			}
			if (item) {
				if (item->object_number != get_game_mod_level_objects_info(gfCurrentLevel)->lara_slot
				        && !item->active
				        && item->status == ITEM_ACTIVE) {

					if (item->collidable) {
						repeat_type = 0;
					}
					break;
				}

				switch (extra_timer) {
					// 0 vitality
					case 0x00: {
						item->hit_points = 0;
						break;
					}
					// Remove immediately
					case 0x01: {
						if (item_id < level_items) {
							NGMarkSlotScriptKilled(item->object_number);
						}
						KillItem(item_id);
						break;
					}
					// Explosion / Underwater Explosion
					case 0x02:
					case 0x03: {
						if (extra_timer == 0x02) {
							TriggerExplosionSparks(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, 3, -2, 0, item->room_number);
							for (int32_t i = 0; i < 3; i++) {
								TriggerExplosionSparks(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, 3, -1, 0, item->room_number);
							}
						} else {
							TriggerUnderwaterExplosion(item, 0);
						}

						if (item_id < level_items) {
							NGMarkSlotScriptKilled(item->object_number);
						}
						KillItem(item_id);

						item->status = ITEM_DEACTIVATED;

						SoundEffect(SFX_EXPLOSION1, nullptr, 0);
						SoundEffect(SFX_EXPLOSION2, nullptr, 0);

						item->hit_points = INFINITE_HEALTH;
						break;
					}
					// Explode Creature
					case 0x04: {
						// Mark the slot BEFORE CreatureDie, for the same reason
						// cases 0x01/0x02/0x03/0x07 above do: CreatureDie sets
						// IFL_CLEARBODY, which routes this item down the
						// savegame's cleared-body path (a bare marker - see
						// sgWriteLevelData). On reload the fixture heal treats a
						// cleared body in a slot that "can never legitimately be
						// one" as save damage and restores it as LIVE, and
						// without this mark an ANIMATING slot killed here is
						// exactly that shape.
						//
						// This case was the only kill sub-mode missing the mark.
						// Kitten4 shatters the centaur's STATUE with it (item
						// 200, ANIMATING2_MIP, co-located with the centaur on its
						// plinth) as the live creature emerges; the heal put the
						// statue back on every reload, which read in play as
						// "the defeated centaur is here again" while the door it
						// opened correctly stayed open (log 457).
						if (item_id < level_items) {
							NGMarkSlotScriptKilled(item->object_number);
						}
						CreatureDie(item_id, true);
						SoundEffect(SFX_EXPLOSION1, nullptr, 0);
						SoundEffect(SFX_EXPLOSION2, nullptr, 0);
						item->hit_points = INFINITE_HEALTH;
						break;
					}
					// Creature Die
					case 0x05: {
						// We may not want to set this if using persistent enemy bodies.
						// T4Plus' implementation is different though.
						//
						// Marked for the same reason as 0x04: `after_death` on an
						// intelligent object is the writer's OTHER route into the
						// cleared-body path, so this kill can be healed away too.
						if (item_id < level_items) {
							NGMarkSlotScriptKilled(item->object_number);
						}
						item->after_death = 1;
						item->status = ITEM_DEACTIVATED;
						item->hit_points = 0;

						break;
					}
					// Hide
					case 0x06: {
						// Seems accurate but WTF?
						item->pos.x_pos = 0;
						// This teleports the item off-map to hide it, but the base
						// TR4 item-save only persists a position for items flagged
						// IFL_CODEBITS/INVISIBLE/TRIGGERED - a hidden scenery item
						// carries none of those, so without registering it as a
						// moved item (chunk 0x8006, exactly as every MOVE_ITEM_*
						// action above does) the hide is lost on the next reload and
						// the item snaps back to its authored spot. In ABC L1 that
						// is the bell-shot pool table returning to block its trap
						// door while the one-shot bell can no longer be re-fired.
						NGAddItemMoved(item_id);
						break;
					}
					// Antitrigger
					case 0x07: {
						// Accurate!
						if (item_id < level_items) {
							NGMarkSlotScriptKilled(item->object_number);
						}
						item->flags |= IFL_CLEARBODY;
						item->item_flags[0] = 0;
						break;
					}
					// Smoke emitter
					case 0x08: {
						RemoveActiveItem(item_id);
						break;
					}
					default: {
						NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "KILL_OBJECT: action data %u unimplemented!", extra_timer);
						break;
					}
				}
			}
			break;
		}
		case FORCE_ANIMATION_0_TO_31_ON_ITEM: {
			NGSetItemAnimation(item_id, extra_timer & 0x1f, true, false, false, true);
			break;
		}
		case FORCE_ANIMATION_32_TO_63_ON_ITEM: {
			NGSetItemAnimation(item_id, (extra_timer & 0x1f) + 32, true, false, false, true);
			break;
		}
		case FORCE_ANIMATION_64_TO_95_ON_ITEM: {
			NGSetItemAnimation(item_id, (extra_timer & 0x1f) + 64, true, false, false, true);
			break;
		}
		// Actions 18-25, "turn until (E) facing" (log 1195). TRNG 1.3.0.7: the
		// action table 0x10041072 + 4 * (n - 1) sends 18-21 to 0x1003ec27 and
		// 22-25 to 0x1003edad (Paolone's source reads the same). The facing is
		// (E << 12) + 0x4000 in 16 bits - the manual offers E = 0 North, 2
		// North-East ... 14 North-West. An item that already faces it is left
		// alone (and so is a turn it may be running); otherwise the item's first
		// record of a horizontal turn (types 1 / 9; vertical: 2 / 10) is taken
		// over, or a new one made, and becomes type 9 (10): +4 the facing, +6 the
		// step 0x100 (18, 19, 22, 23) or 0x200 (20, 21, 24, 25), +8 +1 for 18 /
		// 20 / 22 / 24 and -1 for the others. The step is in
		// trng_progressive_action.cpp. CORRECTED (the port's ruling, 1195): TRNG
		// compares the item's angle SIGN-extended with the facing ZERO-extended,
		// so East, South-East, South and South-West (0x8000-0xE000) are never
		// "already faced" here - the item starts a turn that never ends; the
		// port compares the two as 16-bit angles.
		case TURN_X_ANIMATION_MOVING_SLOWLY_IN_CLOCKWISE_UNTIL_FACING:
		case TURN_X_ANIMATION_MOVING_SLOWLY_IN_INVERSE_CLOCKWISE_UNTIL_FACING:
		case TURN_X_ANIMATION_MOVING_FASTLY_IN_CLOCKWISE_UNTIL_FACING:
		case TURN_X_ANIMATION_MOVING_FASTLY_IN_INVERSE_CLOCKWISE_UNTIL_FACING:
		case TURN_VERTICALLY_X_ANIMATION_MOVING_SLOWLY_IN_CLOCKWISE_UNTIL_FACING:
		case TURN_VERTICALLY_X_ANIMATION_MOVING_SLOWLY_IN_INVERSE_CLOCKWISE_UNTIL_FACING:
		case TURN_VERTICALLY_X_ANIMATION_MOVING_FASTLY_IN_CLOCKWISE_UNTIL_FACING:
		case TURN_VERTICALLY_X_ANIMATION_MOVING_FASTLY_IN_INVERSE_CLOCKWISE_UNTIL_FACING: {
			const bool vertical = action_type >= TURN_VERTICALLY_X_ANIMATION_MOVING_SLOWLY_IN_CLOCKWISE_UNTIL_FACING;
			ITEM_INFO *item = T4PlusGetItemInfoForID(item_id);
			if (!item) {
				break;
			}
			const uint16_t facing = (uint16_t)(((uint32_t)extra_timer << 12) + 0x4000);
			const uint16_t angle_now = (uint16_t)(vertical ? item->pos.x_rot : item->pos.y_rot);
			if (angle_now == facing) {
				break;
			}

			const NGProgressiveActionType timed = vertical ? AZ_ROTATE_ITEM_VERTICAL : AZ_ROTATE_ITEM_HORIZONTAL;
			const NGProgressiveActionType until = vertical ? AZ_TURN_FACING_VERTICAL : AZ_TURN_FACING_HORIZONTAL;
			NGProgressiveAction *progressive_action = nullptr;
			for (int32_t i = 0; i < progressive_action_count; i++) {
				if ((progressive_actions[i].type == until || progressive_actions[i].type == timed) &&
				        progressive_actions[i].item_index == item_id) {
					progressive_action = &progressive_actions[i];
					break;
				}
			}
			if (!progressive_action) {
				progressive_action = NGCreateProgressiveAction();
				if (!progressive_action) {
					break;
				}
			}

			const int32_t n = action_type - (vertical ? TURN_VERTICALLY_X_ANIMATION_MOVING_SLOWLY_IN_CLOCKWISE_UNTIL_FACING
			                                          : TURN_X_ANIMATION_MOVING_SLOWLY_IN_CLOCKWISE_UNTIL_FACING);
			progressive_action->duration = facing;
			progressive_action->argument1_u16 = (n < 2) ? 0x100 : 0x200;
			progressive_action->type = until;
			NGAddItemMoved(item_id);
			progressive_action->item_index = item_id;
			progressive_action->argument2_i32[0] = (n & 1) ? -1 : 1;

			if (T4P_GETENV("T4P_DEBUG_TURN_FACING")) {
				fprintf(stderr, "TURNFACING: gc=%u action=%u item=%d E=%u start %s=0x%04x facing=0x%04x step=0x%x way=%d\n",
				        (uint32_t)GlobalCounter, action_type, item_id, extra_timer, vertical ? "x_rot" : "y_rot",
				        angle_now, facing, progressive_action->argument1_u16, progressive_action->argument2_i32[0]);
			}
			break;
		}
		case OPEN_OR_CLOSE_DOOR_ITEM: {
			repeat_type = 0;

			const ITEM_INFO *item = T4PlusGetItemInfoForID(item_id);
			if (!item)
				break;
			const uint32_t flags_before = (uint16_t)item->flags;
			const int32_t timer_before = item->timer;
			NGOpenOrCloseDoor((int16_t)item_id, extra_timer != 0);
			if (T4P_GETENV("T4P_DEBUG_MOVEABLE_TRIGGER")) {
				fprintf(stderr, "MOVEABLE_TRIGGER: gc=%u action=26 item=%d slot=%d E=%u floor timer=%d state=%d flags=%#x timer=%d -> flags=%#x timer=%d status=%d active=%d\n",
				        (uint32_t)GlobalCounter, (int32_t)item_id, (int32_t)item->object_number, (uint32_t)extra_timer, NGGetLastTriggerTimer(),
				        (int32_t)item->current_anim_state, flags_before, timer_before, (uint32_t)(uint16_t)item->flags, (int32_t)item->timer,
				        (int32_t)item->status, (int32_t)item->active);
			}
			break;
		}
		case MOVE_ELEVATOR_TO_FLOOR: {
			// (E) is the destination floor, 0-based - confirmed directly
			// against Level2.tr4's real floordata (two call switches for the
			// same elevator cage encode extra=0x001b/0x011b, i.e. floor 0/1
			// packed with action type 27 in the low byte).
			repeat_type = 0;
			NGElevatorRequestFloor((int16_t)item_id, extra_timer);
			break;
		}
		case MOVE_ELEVATOR_TO_KEYPAD_FLOOR: {
			// As above, but the floor comes from the elevator's own inner
			// keypad instead of (E). No installed level exercises this path.
			repeat_type = 0;
			NGElevatorRequestKeypadFloor((int16_t)item_id);
			break;
		}
		case MOVE_CONTINUOUSLY_FORWARD_BACKWARD_X_ANIMATING_FOR_CLICKS:
			// TRNG (0x1003f1a0, shared with action 36): a type-0xd record
			// already oscillating this item means DO NOTHING - the action is
			// fired from GT_ALWAYS triggers every frame (Mists of Avalon's
			// blade cylinders, log 584), and re-arming at each bounce, when
			// the leg's remaining units pass through zero, crept the items
			// 48000 units off the map. The axis lane guard in
			// NGArmItemHorizontalMove is not this guard: it is per axis and
			// only while a leg is in flight.
			if (NGItemHasContinuousHorizontalMove(item_id))
				break;

			NGAddItemMoved(item_id);

			{
				ITEM_INFO *item = T4PlusGetItemInfoForID(item_id);
				// TRNG moves only along a compass axis: facing 0 -> +Z, 0x4000 ->
				// +X, 0x8000 -> -Z, 0xC000 -> -X (1.3.0.7 0x1003f2d9-0x1003f3a7,
				// an exact compare of the facing word). Any other facing gets the
				// error line below and NOTHING moves - the record is made, then
				// cleared (0x1003f3d3); the item stays on the moved-items list,
				// added just before (0x1003f25f), as here. Until log 1201 the
				// port moved such an item along its facing, which TRNG never
				// does - and rounded each leg unevenly, so a diagonal item crept
				// 16 units a cycle. An every-frame trigger therefore retries, as
				// on Windows, until the facing is a compass point.
				const uint16_t facing = item ? (uint16_t)item->pos.y_rot : 0;
				if (item && facing != 0x0000 && facing != 0x4000 && facing != 0x8000 && facing != 0xC000) {
					NGLog(NG_LOG_TYPE_ERROR, "ERROR action %u: animating with index=%d has not correct orienting aligned with cardinal points",
					      (uint32_t)action_type, (int32_t)item_id);
					break;
				}
				if (item && NGArmItemHorizontalMove(item_id, item->pos.y_rot, (extra_timer + 1) * CLICK_SIZE,
				                                    (extra_timer + 1) * CLICK_SIZE, NGGetMoveActionSpeed(item_id))) {
					NGSetItemMovementInProgressSound(item_id, -1);
					NGSetItemMovementFinishedSound(item_id, -1);
					NGSetItemMovementTriggerHeavyAtEnd(item_id, false);
					NGSetItemMovementTriggerNormalWhenMoving(item_id, false);
					NGSetItemMovementTriggerHeavyWhenMoving(item_id, false);
				}
			}
			break;
		case MOVE_ITEM_UP_FOR_CLICKS:
			NGAddItemMoved(item_id);

			if (!NGGetItemVerticalMovementRemainingUnits(item_id)) {
				NGSetItemVerticalMovementRemainingUnits(item_id, (extra_timer + 1) * -CLICK_SIZE);
				NGSetItemVerticalMovementRepeatUnits(item_id, 0);
				NGSetItemVerticalMovementSpeed(item_id, -NGGetMoveActionSpeed(item_id));
				NGSetItemMovementInProgressSound(item_id, -1);
				NGSetItemMovementFinishedSound(item_id, -1);
				NGSetItemMovementTriggerHeavyAtEnd(item_id, false);
				NGSetItemMovementTriggerNormalWhenMoving(item_id, false);
				NGSetItemMovementTriggerHeavyWhenMoving(item_id, false);
				// An exact, author-chosen click count - not a "fall until it lands"
				// gesture, so the new MoveItem= floor-collision stop (see
				// trng_extra_state.cpp) must not cut it short.
				NGSetItemMovementIgnoreFloorCollision(item_id, true);
				NGDebugTraceItemMovement("arm-up", item_id);
			}
			break;
		case MOVE_ITEM_DOWN_FOR_CLICKS:
			NGAddItemMoved(item_id);

			if (!NGGetItemVerticalMovementRemainingUnits(item_id)) {
				NGSetItemVerticalMovementRemainingUnits(item_id, (extra_timer + 1) * CLICK_SIZE);
				NGSetItemVerticalMovementRepeatUnits(item_id, 0);
				NGSetItemVerticalMovementSpeed(item_id, NGGetMoveActionSpeed(item_id));
				NGSetItemMovementInProgressSound(item_id, -1);
				NGSetItemMovementFinishedSound(item_id, -1);
				NGSetItemMovementTriggerHeavyAtEnd(item_id, false);
				NGSetItemMovementTriggerNormalWhenMoving(item_id, false);
				NGSetItemMovementTriggerHeavyWhenMoving(item_id, false);
				// Same reasoning as MOVE_ITEM_UP_FOR_CLICKS above.
				NGSetItemMovementIgnoreFloorCollision(item_id, true);
				NGDebugTraceItemMovement("arm-down", item_id);
			}
			break;
		case MOVE_ITEM_WEST_FOR_CLICKS:
			NGAddItemMoved(item_id);

			if (NGArmItemHorizontalMove(item_id, (int16_t)0xC000, (extra_timer + 1) * CLICK_SIZE, 0, NGGetMoveActionSpeed(item_id))) {
				NGSetItemMovementInProgressSound(item_id, -1);
				NGSetItemMovementFinishedSound(item_id, -1);
				NGSetItemMovementTriggerHeavyAtEnd(item_id, false);
				NGSetItemMovementTriggerNormalWhenMoving(item_id, false);
				NGSetItemMovementTriggerHeavyWhenMoving(item_id, false);
			}
			break;
		case MOVE_ITEM_NORTH_FOR_CLICKS:
			NGAddItemMoved(item_id);

			if (NGArmItemHorizontalMove(item_id, (int16_t)0x0000, (extra_timer + 1) * CLICK_SIZE, 0, NGGetMoveActionSpeed(item_id))) {
				NGSetItemMovementInProgressSound(item_id, -1);
				NGSetItemMovementFinishedSound(item_id, -1);
				NGSetItemMovementTriggerHeavyAtEnd(item_id, false);
				NGSetItemMovementTriggerNormalWhenMoving(item_id, false);
				NGSetItemMovementTriggerHeavyWhenMoving(item_id, false);
			}
			break;
		case MOVE_ITEM_EAST_FOR_CLICKS:
			NGAddItemMoved(item_id);

			if (NGArmItemHorizontalMove(item_id, (int16_t)0x4000, (extra_timer + 1) * CLICK_SIZE, 0, NGGetMoveActionSpeed(item_id))) {
				NGSetItemMovementInProgressSound(item_id, -1);
				NGSetItemMovementFinishedSound(item_id, -1);
				NGSetItemMovementTriggerHeavyAtEnd(item_id, false);
				NGSetItemMovementTriggerNormalWhenMoving(item_id, false);
				NGSetItemMovementTriggerHeavyWhenMoving(item_id, false);
			}
			break;
		case MOVE_ITEM_SOUTH_FOR_CLICKS:
			NGAddItemMoved(item_id);

			if (NGArmItemHorizontalMove(item_id, (int16_t)0x8000, (extra_timer + 1) * CLICK_SIZE, 0, NGGetMoveActionSpeed(item_id))) {
				NGSetItemMovementInProgressSound(item_id, -1);
				NGSetItemMovementFinishedSound(item_id, -1);
				NGSetItemMovementTriggerHeavyAtEnd(item_id, false);
				NGSetItemMovementTriggerNormalWhenMoving(item_id, false);
				NGSetItemMovementTriggerHeavyWhenMoving(item_id, false);
			}
			break;
		case MOVE_CONTINUOUSLY_UPSTAIRS_DOWNSTAIRS_X_ANIMATING_FOR_CLICKS:
			NGAddItemMoved(item_id);

			if (!NGGetItemVerticalMovementRemainingUnits(item_id)) {
				NGSetItemVerticalMovementRemainingUnits(item_id, (extra_timer + 1) * -CLICK_SIZE);
				NGSetItemVerticalMovementRepeatUnits(item_id, -((extra_timer + 1) * -CLICK_SIZE));
				NGSetItemVerticalMovementSpeed(item_id, -NGGetMoveActionSpeed(item_id));
				NGSetItemMovementInProgressSound(item_id, -1);
				NGSetItemMovementFinishedSound(item_id, -1);
				NGSetItemMovementTriggerHeavyAtEnd(item_id, false);
				NGSetItemMovementTriggerNormalWhenMoving(item_id, false);
				NGSetItemMovementTriggerHeavyWhenMoving(item_id, false);
				// A continuous up/down cycle, not a "fall until it lands" gesture -
				// see MOVE_ITEM_UP_FOR_CLICKS above.
				NGSetItemMovementIgnoreFloorCollision(item_id, true);
				NGDebugTraceItemMovement("arm-loop", item_id);
			}
			break;
		case SWAP_MESH_OF_MOVEABLE_WITH_SLOT: {
			// "Swap Mesh of <#>moveable with (E)Slot." Decoded from
			// Tomb_NextGeneration.dll (action handler 0x1003f6f1 -> SwapMesh worker
			// 0x1003b32b): <#> names a placed item, and the DLL swaps the mesh
			// pointers of THAT ITEM'S SLOT with the (E) slot's, mesh for mesh, for
			// all of the item slot's meshes. (E) is an index into the
			// #SWAP_MESH_SLOT# list, not a raw slot - the same list the mesh-swap
			// flipeffects use - hence NGResolveSwapMeshSlot. item_id is already the
			// resolved item index (ng_script_id_table); its object_number is slot A.
			// NGSwapSlotMeshes does the swap and notes it for savegame restore,
			// exactly as the DLL's SalvaRecordSwapMesh persistence does.
			ITEM_INFO *swap_item = T4PlusGetItemInfoForID(item_id);
			if (!swap_item) {
				NGLog(NG_LOG_TYPE_ERROR, "ActionNG 37 (swap mesh): item %d is not valid", item_id);
				break;
			}
			int32_t swap_slot_b = NGResolveSwapMeshSlot(extra_timer, 37);
			if (swap_slot_b >= 0) {
				NGSwapSlotMeshes(swap_item->object_number, swap_slot_b, 37);
				NGNoteMeshSwapRecord(0, swap_item->object_number, swap_slot_b);
			}
			break;
		}
		case HURT_ENEMY: {
			NGHurtEnemy(item_id, extra_timer & 0x7f);
			break;
		}
		case ENEMY_SET_NEXT_STATE_ID: {
			// 39: "Enemy. Set (E)Next State Id for <#>enemy". TRNG 1.3.0.7, handler
			// 0x1003f74d (Paolone's source, case 39, agrees): (E) is the high byte of
			// the trigger word masked to 0x7f by the dispatcher (0x1003e332), and the
			// handler writes it into the item's goal state (+0x10) - nothing else: no
			// test that the item is a creature, alive or active. Whether the state is
			// ever reached is the animation's state-change table and the object's own
			// control routine, which may write its goal again in its next frame - the
			// same in both engines.
			ITEM_INFO *state_item = T4PlusGetItemInfoForID(item_id);
			if (state_item) {
				if (T4P_GETENV("T4P_DEBUG_CREATURE")) {
					fprintf(stderr, "ACTION39: gc=%u item=%d slot=%d anim=%d state=%d goal %d -> %d\n",
						GlobalCounter, (int)item_id, (int)state_item->object_number, (int)state_item->anim_number,
						(int)state_item->current_anim_state, (int)state_item->goal_anim_state, (int)(extra_timer & 0x7f));
				}
				state_item->goal_anim_state = (int16_t)(extra_timer & 0x7f);
			}
			break;
		}
		// 96 (TRNG 1.3.1.0 only, 0x100427b7, log 1246) is 40 for the Animating objects of the
		// level editor's list: the same record, place and turn. TRNG's 96 writes the new room
		// into the item BEFORE it puts off the room change, so the change takes the item out of
		// the wrong room's list: it stays in the old room's as well, the old room loses the items
		// behind it and shows the new room's (run in the emulator: tools/dll_twin/
		// itemtriggers_dll.py). And a creature keeps its old room. Both are errors, corrected by
		// the port's ruling: the room goes with the place, as in 40.
		case MOVE_ANIMATING_IMMEDIATELY_TO_LARA_START_POS_WITH_E_OCB:
		case MOVE_ITEM_IMMEDIATELY_TO_LARA_START_POS_WITH_MATCHING_OCB_SETTINGS: {
			int32_t lara_start_pos_id = NGFindIndexForLaraStartPosWithMatchingOCB(extra_timer & 0x7f);
			if (lara_start_pos_id >= 0) {
				AIOBJECT *ai = &AIObjects[lara_start_pos_id];
				if (ai) {
					ITEM_INFO *item = T4PlusGetItemInfoForID(item_id);
					if (item) {
						item->pos.x_pos = ai->x;
						item->pos.y_pos = ai->y;
						item->pos.z_pos = ai->z;
						item->pos.y_rot = ai->y_rot;

						// ItemNewRoom, NOT a raw write to room_number. Items are
						// drawn by walking each visible room's own linked list,
						// so assigning the field alone leaves the moveable
						// linked into the room it came FROM: it is then drawn
						// only when that room is in view, and at its new
						// position, which reads as "the object vanished".
						// Movement At The Monastery teleports its winged horse
						// (a JEEP) with this action for the flying finale, and
						// the horse was invisible for exactly this reason.
						if (item->room_number != ai->room_number) {
							ItemNewRoom(item_id, ai->room_number);
						}
					}
				}
			}
			break;
		}
		case ACTIVATE_CAMERA_WITH_TIMER: {
			if (item_id >= number_cameras) {
				NGLog(NG_LOG_TYPE_ERROR, "Invalid camera number.");
				break;
			}

			if (camera.fixed[item_id].flags & 0x100)
				break;

			camera.number = item_id;
			if (T4P_GETENV("T4P_DEBUG_CAMERA_TRACE")) {
				fprintf(stderr, "CAMSET: gc=%u ActionNG 41 -> number=%d (raw script <#>, (E)=%d)\n",
				        (uint32_t)GlobalCounter, (int32_t)item_id, (int32_t)extra_timer);
				fflush(stderr);
			}

			if (camera.type == LOOK_CAMERA || camera.type == COMBAT_CAMERA) {
				if (!(camera.fixed[item_id].flags & 0x01)) {
					break;
				}
			}

			if (NGGetLastTriggerTimer() != 0) {
				camera.timer = NGGetLastTriggerTimer() * NG_TICKS_PER_SECOND;
			} else {
				camera.timer = extra_timer * NG_TICKS_PER_SECOND;
			}

			camera.speed = 1;
			if (ng_camera_target_id == NO_ITEM) {
				ng_camera_target_id = lara.item_number;
			}

			ITEM_INFO *camera_item = T4PlusGetItemInfoForID(ng_camera_target_id);
			if (camera_item) {
				camera.item = camera_item;
			}

			// TRNG's camera routine (0x1003b47e) ends with `if (flags & 4) the
			// CAMERA's own flags |= 0x100`, `camera.type = (flags & 4) + 1` - a
			// heavy, once-only camera for flag 4, a FIXED one otherwise. No
			// SCANF_ flag has the value 4 (they start at 0x100), so what an action
			// 41 starts is a fixed camera, which lasts one frame; a TriggerGroup's
			// camera is kept on by its AZ_CAMERA_TARGET record (log 923). Until
			// then the port made a HEAVY camera here for SCANF_HEAVY, which every
			// TriggerGroup step carries in this port - a camera that lasts by
			// itself, cannot be broken by drawn weapons, and keeps speed 1.
			if (flags & 4) {
				camera.fixed[item_id].flags |= 0x100;
				camera.type = HEAVY_CAMERA;
			} else {
				camera.type = FIXED_CAMERA;
			}

			break;
		}
		case SET_MOVEABLE_AS_TARGET_FOR_CAMERA: {
			if (item_id >= ITEM_COUNT) {
				NGLog(NG_LOG_TYPE_ERROR, "Invalid camera target.");
				break;
			}

			ng_camera_target_id = item_id;
			break;
		}
		case TRIGGER_MOVEABLE_ACTIVATE_WITH_TIMER:
		case UNTRIGGER_MOVEABLE_ACTIVATE_WITH_TIMER: {
			// (E) 0-63 are seconds, 64-127 stand for -1 .. -64: the object starts after
			// that time (0x1003f868; 1.2.2.7 0x100389f4, 1.2.2.6 0x100328e3). From 1.3.0.x on
			// the floor trigger's own time, if it has one, takes the place of (E) - Movement
			// at the Monastery's boulders that start 1 and 8 seconds late.
			int32_t seconds = extra_timer <= 63 ? extra_timer : 63 - (int32_t)extra_timer;
			if (NGGetLastTriggerTimer() != 0 && is_mod_trng_version_equal_or_greater_than_target(1, 3, 0, 0))
				seconds = NGGetLastTriggerTimer();
			NGActivateMoveable((int16_t)item_id, (int16_t)seconds, action_type == UNTRIGGER_MOVEABLE_ACTIVATE_WITH_TIMER);
			if (T4P_GETENV("T4P_DEBUG_MOVEABLE_TRIGGER")) {
				const ITEM_INFO *item = T4PlusGetItemInfoForID(item_id);
				if (item)
					fprintf(stderr, "MOVEABLE_TRIGGER: gc=%u action=%u item=%d slot=%d E=%u floor timer=%d -> flags=%#x timer=%d status=%d active=%d\n",
					        (uint32_t)GlobalCounter, (uint32_t)action_type, (int32_t)item_id, (int32_t)item->object_number, (uint32_t)extra_timer,
					        NGGetLastTriggerTimer(), (uint32_t)(uint16_t)item->flags, (int32_t)item->timer, (int32_t)item->status, (int32_t)item->active);
			}
			break;
		}
		case ACTIVATE_OR_UNTRIGGER_FLYBY_SEQUENCE: {
			if (item_id < 0 || item_id >= MAXIMUM_SPOTCAMS) {
				NGLog(NG_LOG_TYPE_ERROR, "ACTIVATE_OR_UNTRIGGER_FLYBY_SEQUENCE: spotcam %d does not exist - ignored", (int32_t)item_id);
				break;
			}

			if (T4P_GETENV("T4P_DEBUG_STANDBY_TRACE")) {
				fprintf(stderr, "STANDBY_TRACE: ACTIVATE_OR_UNTRIGGER_FLYBY_SEQUENCE item_id=%d extra_timer=%d bUseSpotCam(before)=%d\n",
				        item_id, extra_timer, bUseSpotCam);
				fflush(stderr);
			}

			if (extra_timer == 0) {
				// TRNG 1.3.0.7 0x1003b934, the exe's own TO_FLYBY (0x44A892) over
				// again: not a one-shot already spent; no start while ANY fly-by
				// runs, except on the title. Until log 1037 the port started it over
				// the running one. The action itself spends no sequence: TRNG tests
				// `flags & 4` for that, and no SCANF_ flag has that value (as in
				// actions 41, 43 and 26). Until log 1240 a one-shot trigger here did.
				if (SpotCam[item_id].flags & SP_FLYBYONESHOT)
					break;

				if (gfGameMode != GF_GAME_MODE_TITLE && bUseSpotCam)
					break;

				// No such sequence: InitialiseSpotCam would leave at once, with
				// bUseSpotCam on and nothing to show (see TO_FLYBY, control.cpp).
				if (item_id >= CAMERA_COUNT)
					break;

				bUseSpotCam = 1;

				if (LastSequence != item_id)
					bTrackCamInit = 0;

				InitialiseSpotCam(item_id);
			} else if (extra_timer == 1) {
					NGDebugSpotCamStop("NG action 45 untrigger");
				if (bUseSpotCam) {
					SpotcamResetFOV();
					bUseSpotCam = 0;
				}
			} else {
				NGLog(NG_LOG_TYPE_ERROR, "ACTIVATE_OR_UNTRIGGER_FLYBY_SEQUENCE invalid action data!");
			}
			break;
		}
		case DISABLE_ALL_CONTINUOUS_ACTIONS_ON_MOVEABLE: {
			// "Disable. Disable all continuous actions on <#>Moveable" (handler
			// 0x1003f904): zero every progressive-action record targeting the
			// item and run each type's cancel hook. No installed level fires
			// it directly; flipeffect 147 performs it per ItemGroup member.
			repeat_type = 0;
			NGDisableContinuousActionsOnItem(item_id);
			break;
		}
		case TRIGGER_SINK_ACTIVATE: {
			// "Trigger. (Sink) Activate the <#>Sink".
			//
			// TRNG action handler 0x1003f8ea is five instructions, and this is
			// all of them:
			//
			//     [ebp-0x58] = 0                  ; repeat_type
			//     edx = [ebp+0xc] + 1             ; <#> + 1
			//     *(WORD*)*(DWORD*)0x1015c59c = dx
			//
			// That indirect resolves to exe address 0x80DEDC, which TRNG's own
			// sources name `ZonaSave_73_SinkAttive` and declare as
			// `WORD *PSinkAttiva` - i.e. tomb4's `lara.current_active`. So the
			// action is exactly the engine's classic `TO_SINK` trigger case
			// (`control.cpp`: `lara.current_active = value + 1;`), performed
			// from script instead of from floordata.
			//
			// `item_id` is the index the caller already resolved through the
			// level's NGLE id table, and it indexes `camera.fixed[]` once
			// `LaraWaterCurrent` subtracts the 1 back off. No bound check:
			// TRNG has none here, and neither does the classic case.
			repeat_type = 0;
			lara.current_active = (int16_t)(item_id + 1);

			if (T4P_GETENV("T4P_DEBUG_SINK")) {
				const int32_t sinkval = (int32_t)item_id;
				fprintf(stderr, "SINK: gc=%u action 46 -> lara.current_active=%d (sink %d of %d)",
				        (uint32_t)GlobalCounter, (int32_t)lara.current_active, sinkval, (int32_t)number_cameras);
				if (sinkval >= 0 && sinkval < number_cameras) {
					fprintf(stderr, " pos=(%d,%d,%d) strength=%d",
					        camera.fixed[sinkval].x, camera.fixed[sinkval].y, camera.fixed[sinkval].z,
					        (int32_t)camera.fixed[sinkval].data);
				} else {
					fprintf(stderr, " OUT OF RANGE");
				}
				fprintf(stderr, "\n");
				fflush(stderr);
			}
			break;
		}
		case EFFECT_ADD_TO_ENEMY: {
			// "Add to <#>Enemy the (E)AddEffect from script.txt". Despite the
			// name it is used on ordinary props, not just enemies - see
			// trng_add_effect.h.
			NGAddEffectToItem((int16_t)item_id, extra_timer);
			break;
		}
		case EFFECT_REMOVE_TO_ENEMY: {
			NGRemoveEffectFromItem((int16_t)item_id, extra_timer);
			break;
		}
		// Actions 83 / 84, the same for a STATIC (1.3.0.7 0x10040b79 / 0x10040b9a; Paolone's
		// source Tomb_NextGeneration.cpp, cases 83 / 84): the object is the static's NGLE
		// index, and TRNG stores it as a NEGATIVE item number (AddScriptAddEffect(-index)),
		// which its tick resolves through the statics table each frame (OttieneStatic) -
		// so the effect follows a moved static, and ends when the static is gone (mesh
		// flag 1) unless FADD_IGNORE_STATUS. 84 removes every such record of the static
		// with that id, and says so in the log when the level has no record of the id.
		// Three corrections, by the port's ruling (log 1203): static 0 -
		// "-0" is moveable item 0 to TRNG - gets the effect itself; a "lasts as long as
		// the animation / state" record lasts while the static stands (TRNG reads memory
		// before its item table there); a spot light's cone points along the static's
		// facing (TRNG's far point reads past the exe's object table). No installed game
		// uses 83 or 84.
		case STATIC_APPLY_ON_X_STATIC_THE_E_ADD_EFFECT: {
			NGAddEffectToStatic((int32_t)item_id, extra_timer);
			break;
		}
		case STATIC_REMOVE_FROM_X_STATIC_THE_E_ADD_EFFECT: {
			NGRemoveEffectFromStatic((int32_t)item_id, extra_timer);
			break;
		}
		case ENEMY_SET_MESH_AS_INVISIBLE: {
			NGToggleItemMeshVisibilityMaskBit(item_id, extra_timer, false);
			break;
		}
		case ENEMY_SET_MESH_AS_VISIBLE: {
			NGToggleItemMeshVisibilityMaskBit(item_id, extra_timer, true);
			break;
		}
		case SHOW_TRIGGER_COUNTDOWN_TIMER_FOR_ENEMY: {
			NGSetDisplayTimerForMoveableWithType(item_id, (NGTimerTrackerType)(extra_timer & 0x7f));
			break;
		}
		case VARIABLES_SET_THE_INDEX_OF_X_MOVEABLE_AS_SELECTED_ITEM: {
			// Action 54. The script's writer of TRNG's "Selected Item" - the
			// whole Selected-Item-Memory flipeffect family (255-261, 275, ...)
			// reads through it. Implemented for completeness because flipeffect
			// 256 is meaningless without it; NO installed level calls it, so the
			// levels that use 256 are reading item 0, which is what TRNG's
			// zero-initialised global gives them too - unless Plugin_AkyVMix03's
			// enemy bars write the enemy Lara aims at into it (log 896).
			ng_selected_item_index = item_id;
			break;
		}
		case SET_ENEMY_TRANSPARENCY_LEVEL: {
			NGSetFadeOverride(item_id, extra_timer);
			ITEM_INFO *item = T4PlusGetItemInfoForID(item_id);
			if (item) {
				item->after_death = extra_timer;
			}
			break;
		}
		case FREEZE_ENEMY_FOR_SECONDS: {
			// TRNG keeps a {item, ticks} list (DLL 0x101d826b, count at
			// 0x101d8269; the handler is 0x1003ff5c) and does two things with
			// it: the control routine is skipped (T4ObjectControlRoutine), and
			// Patch 0x95 in LaraGetNewTarget skips the item for auto-aim
			// (log 625). frozen_ticks IS that list entry.
			if (!NGIsItemFrozen(item_id)) {
				if (extra_timer == 0) {
					NGSetItemFreezeTimer(item_id, 0xffff);
				} else {
					NGSetItemFreezeTimer(item_id, extra_timer * NG_TICKS_PER_SECOND);
				}
			}
			break;
		}
		case UNFREEZE_ENEMY_WITH_EFFECT: {
			// "Remove freeze for <#>Enemy in (E)way". The four ways, read out
			// of Tomb_NextGeneration.dll's handler at 0x1004000a (reached from
			// the action jump table 0x10041072 at index action-1, base and
			// stride confirmed against action 93 -> 0x10040fcb):
			//
			//   0  unfreeze now, no effect
			//   1  unfreeze now, with the explosion effect
			//   2  shake for four seconds, then unfreeze
			//   3  shake for four seconds, then unfreeze with the explosion
			//
			// Only (E)==1 is special-cased inline; 2 and 3 leave the item
			// frozen and hand it to the progressive thaw (see
			// NGScheduleItemThaw). Everything else falls through to the plain
			// removal, which is what the DLL does too - there is no validation
			// and no fifth way.
			if (!NGIsItemFrozen(item_id)) {
				break;
			}

			if (extra_timer == 2 || extra_timer == 3) {
				NGScheduleItemThaw(item_id, extra_timer);
				break;
			}

			if (extra_timer == 1) {
				ITEM_INFO* item = T4PlusGetItemInfoForID(item_id);
				if (item) {
					SoundEffect(105, &item->pos, 2);
					TriggerExplosionSparks(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
					                       3, -2, 0, item->room_number);
					for (int32_t i = 0; i < 3; i++) {
						TriggerExplosionSparks(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
						                       3, -1, 0, item->room_number);
					}
				}
			}

			NGSetItemFreezeTimer(item_id, 0);
			break;
		}
		case ENEMY_SAVE_THE_COORDINATES_AND_FACING_OF_X_MOVEABLE_IN_SAVEGAME: {
			NGAddItemMoved(item_id);
			break;
		}
		case DISABLE_ITEM_COLLISION:
			NGDisableItemCollision(item_id);
			break;
		case ENABLE_ITEM_COLLISION:
			NGEnableItemCollision(item_id);
			break;
		case MOVE_ITEM_UP_BY_UNITS_X8: {
			NGAddItemMoved(item_id);
			NGMoveItemByUnits(item_id, NG_UP, 8 * ((extra_timer)+1));
			break;
		}
		case MOVE_ITEM_DOWN_BY_UNITS_X8: {
			NGAddItemMoved(item_id);
			NGMoveItemByUnits(item_id, NG_DOWN, 8 * ((extra_timer)+1));
			break;
		}
		// NAMING, because it looks wrong and is not: our NG_DIRECTIONS enum calls
		// +Z north and +X east, while TRNG calls -X north and +Z east. The two
		// conventions are opposite and they CANCEL here - action 65 routed through
		// NG_WEST does `x -= units`, which is exactly what the DLL's handler for 65
		// does (0x10040364). Verified for all four: 65 -> x-=, 66 -> z+=, 67 -> x+=,
		// 68 -> z-=, matching handlers 0x10040364/0x100403b6/0x10040408/0x1004045a,
		// and the `8 * ((E)+1)` scaling matches `((E)+1) << 3` at 0x10040383. Do not
		// "fix" one side of this without the other.
		case MOVE_ITEM_WEST_BY_UNITS_X8: {
			NGAddItemMoved(item_id);
			NGMoveItemByUnits(item_id, NG_WEST, 8 * ((extra_timer)+1));
			break;
		}
		case MOVE_ITEM_NORTH_BY_UNITS_X8: {
			NGAddItemMoved(item_id);
			NGMoveItemByUnits(item_id, NG_NORTH, 8 * ((extra_timer)+1));
			break;
		}
		case MOVE_ITEM_EAST_BY_UNITS_X8: {
			NGAddItemMoved(item_id);
			NGMoveItemByUnits(item_id, NG_EAST, 8 * ((extra_timer)+1));
			break;
		}
		case MOVE_ITEM_SOUTH_BY_UNITS_X8: {
			NGAddItemMoved(item_id);
			NGMoveItemByUnits(item_id, NG_SOUTH, 8 * ((extra_timer)+1));
			break;
		}
		case ENEMY_PHYSICS_OVER_MODE_ATTRACT_TO_NORTH:
		case ENEMY_PHYSICS_OVER_MODE_ATTRACT_TO_SOUTH:
		case ENEMY_PHYSICS_OVER_MODE_ATTRACT_TO_EAST:
		case ENEMY_PHYSICS_OVER_MODE_ATTRACT_TO_WEST:
		case ENEMY_PHYSICS_PAD_MODE_ATTRACT_TO_NORTH:
		case ENEMY_PHYSICS_PAD_MODE_ATTRACT_TO_SOUTH:
		case ENEMY_PHYSICS_PAD_MODE_ATTRACT_TO_EAST:
		case ENEMY_PHYSICS_PAD_MODE_ATTRACT_TO_WEST: {
			// "Enemy. (Physics) OVER Mode. Attract to <dir> <#>Moveable with (E)speed."
			// "Enemy. (Physics) PAD Mode. Attract to <dir> <#>Moveable with (E)speed."
			//
			// Handlers 0x100404ac / 0x100404e6 / 0x10040520 / 0x1004055a (action jump
			// table 0x10041072, index action-1, base and stride re-confirmed against
			// the known action 93 -> 0x10040fcb). Each is six instructions of
			// substance and they differ only in the axis and the sign:
			//
			//     69 North: x_pos -= (E)      71 East: z_pos += (E)
			//     70 South: x_pos += (E)      72 West: z_pos -= (E)
			//
			// which is the SAME axis convention the corner-triangle conditions and
			// the MOVE_ITEM_* family give: north/south run along X with north at the
			// low end, east/west along Z with east at the high end.
			//
			// "OVER Mode" is the guard at the top of each handler: it acts only while
			// the item is ABOVE its floor (`y_pos < floor`; +y is down), and returns
			// immediately otherwise.
			//
			// (E) is used RAW here - unlike the MOVE_ITEM_* family just above, which
			// scales it as `((E)+1) * 8`. The attract handlers take the dispatcher's
			// own `(arg >> 8)` straight from [ebp-0x70] with no adjustment.
			//
			// These also return repeat_type 0 where most actions return 1: every one
			// of the four writes `[ebp-0x58] = 0` as its first instruction, including
			// on the not-over-the-floor early exit.
			//
			// "PAD Mode", actions 73-76 (log 1202): handlers 0x10040594 / 0x100405ce /
			// 0x10040608 / 0x10040642, the same six instructions with the guard
			// reversed - `cmp [item+0x44], [item+0]; jge` - so they act only while the
			// item stands ON (or below) its floor, `y_pos >= floor`. Axes, signs, the
			// raw (E) and repeat_type 0 are those of 69-72 (Paolone's source,
			// Tomb_NextGeneration.cpp 7284, says the same). No installed game uses
			// 73-76 (scripts, floordata and animation commands searched, log 1202).
			const bool pad_mode = action_type >= ENEMY_PHYSICS_PAD_MODE_ATTRACT_TO_NORTH;
			const int32_t direction = pad_mode ? action_type - ENEMY_PHYSICS_PAD_MODE_ATTRACT_TO_NORTH
			                                   : action_type - ENEMY_PHYSICS_OVER_MODE_ATTRACT_TO_NORTH;
			ITEM_INFO* attract_item = T4PlusGetItemInfoForID(item_id);
			if (attract_item &&
			        (pad_mode ? attract_item->pos.y_pos >= attract_item->floor
			                  : attract_item->pos.y_pos < attract_item->floor)) {
				NGAddItemMoved(item_id);
				switch (direction) {
				case 0: // North
					attract_item->pos.x_pos -= extra_timer;
					break;
				case 1: // South
					attract_item->pos.x_pos += extra_timer;
					break;
				case 2: // East
					attract_item->pos.z_pos += extra_timer;
					break;
				default: // West
					attract_item->pos.z_pos -= extra_timer;
					break;
				}
				if (T4P_GETENV("T4P_DEBUG_ATTRACT")) {
					Log(0, "ATTRACT: action %u (%s) item %d (E)=%u -> pos %d %d %d floor %d", (uint32_t)action_type,
					    pad_mode ? "PAD" : "OVER", (int32_t)item_id, (uint32_t)extra_timer,
					    (int)attract_item->pos.x_pos, (int)attract_item->pos.y_pos, (int)attract_item->pos.z_pos,
					    (int)attract_item->floor);
				}
			}
			repeat_type = 0;
			break;
		}
		case TURN_X_ANIMATING_AROUND_THE_CENTRE_AT_NORTH_E_DISTANCE: {
			// "Turn. Turn <#>Animating around the centre at North (E)Distance in
			// circular way", transcribed from Tomb_NextGeneration.dll 0x100406dc
			// (action jump table 0x10041072, indexed by `action - 1`).
			//
			// The author places the animating AT the centre of the circle in
			// NGLE; the action then treats its authored spot as a point on the
			// rim, `distance` units along +X from a centre it derives by walking
			// `distance` in the opposite direction (the DLL's start angle is
			// 0x4000 and it seeds the centre with the offset at 0xC000). So the
			// centre ends up (E * 1024) units WEST of where the item stands, and
			// the item begins its orbit exactly where it was placed.
			//
			// Coyote Creek 2's "Aquatlantis" is the only installed level that
			// uses this (5 triggers, all on the four ANIMATING6 balls of its
			// central hall); each is started by a HEAVY trigger under an
			// offstage rolling ball, which is what staggers their phases.
			for (int32_t i = 0; i < progressive_action_count; i++) {
				if (progressive_actions[i].type == AZ_H_CIRCULAR_ROTATE &&
				        progressive_actions[i].item_index == item_id) {
					// Already circling: the DLL leaves the existing record
					// untouched rather than restarting it.
					return repeat_type;
				}
			}

			ITEM_INFO *circle_item = T4PlusGetItemInfoForID(item_id);
			if (!circle_item) {
				break;
			}

			NGAddItemMoved(item_id);

			NGProgressiveAction *progressive_action = NGCreateProgressiveAction();
			if (!progressive_action) {
				break;
			}

			// The turn rate is the ITEM'S OWN OCB when that is >= 128, and 256
			// otherwise (0x100 -> 256 ticks, about 8.5 seconds, for a lap).
			uint16_t speed = 0x100;
			if ((uint16_t)circle_item->trigger_flags >= 0x80) {
				speed = (uint16_t)circle_item->trigger_flags;
			}

			// The dispatcher masks (E) to 7 bits (the manual's "Sectors=1..127").
			// The DLL seeds the centre with the FULL `E << 10` but stores only its
			// low word in the record, so an (E) above 63 loses the top bits from
			// then on; both halves are reproduced rather than tidied.
			const int32_t distance = (int32_t)(extra_timer & 0x7f) << 10;

			int32_t dx = 0;
			int32_t dz = 0;
			NGCircularOffset(0xc000, distance, &dx, &dz);

			progressive_action->type = AZ_H_CIRCULAR_ROTATE;
			progressive_action->item_index = (int16_t)item_id;
			progressive_action->duration = 0xffff;
			progressive_action->argument1_u16 = 0;
			// Laid out at the byte offsets TRNG uses inside its 0x20-byte slot
			// record, because savegame chunk 0x8007 stores the record raw and a
			// save has to remain readable by the real engine.
			progressive_action->argument2_i32[0] = circle_item->pos.x_pos + dx;   // +0x08 centre x
			progressive_action->argument2_i32[1] = circle_item->pos.y_pos;        // +0x0c centre y
			progressive_action->argument2_i32[2] = circle_item->pos.z_pos + dz;   // +0x10 centre z
			progressive_action->argument2_u16[6] = 0x4000;                        // +0x14 angle
			progressive_action->argument2_u16[7] = speed;                         // +0x16 speed
			progressive_action->argument2_u16[8] = (uint16_t)distance;            // +0x18 distance (low word only, as in the DLL)
			progressive_action->argument2_u16[9] = 0;                             // +0x1a stop mode

			if (T4P_GETENV("T4P_DEBUG_CIRCULAR_TURN")) {
				fprintf(stderr, "CIRCLESTART: gc=%u item=%d obj=%d E=%u dist=%d centre=(%d,%d,%d) speed=%u\n",
				        (uint32_t)GlobalCounter, item_id, circle_item->object_number, extra_timer, distance,
				        progressive_action->argument2_i32[0], progressive_action->argument2_i32[1],
				        progressive_action->argument2_i32[2], speed);
				fflush(stderr);
			}

			break;
		}
		case TURN_STOP_CIRCULAR_TURNING_FOR_X_ANIMATION_ITEM_IN_WAY: {
			// The counterpart of action 80, transcribed from
			// Tomb_NextGeneration.dll 0x10040831 (sub-table 0x10041272, indexed
			// by `(E) - 1`; the compass sub-table for E=4..7 is 0x10041292).
			// Nothing in any installed level fires this; it was first run by
			// log 1196's test (T4P_DEBUG_FORCE_ACTION, Mists of Avalon 1).
			//
			// Modes 3-7 set a countdown in the record's +4. TRNG's is
			// `(point - angle) / speed + 1` in 32 bits with an unsigned `div`
			// (0x10040a23-0x10040a53), kept to a word: whole steps, the last one
			// at or before the point. Two corrections (the port's ruling, log
			// 1196, docs/deliberate-deviations.md):
			// - a point the item has already passed on this lap (North 0xC000,
			//   South 0x4000, West 0x8000 below the angle) is the NEXT lap's:
			//   TRNG's subtraction wraps there, and the word it keeps is a
			//   countdown of about 36 minutes, or 0xFFFF (circles for ever), or
			//   0xFFFE (frozen as by mode 8), depending on how far past it was;
			// - the turn lands ON the point at any speed up to 0x2000 (a lap in 8
			//   frames or more): the count takes the last partial step too, and
			//   the tick (trng_progressive_action.cpp) shortens that step to the
			//   point. TRNG stops up to one step short when the speed does not
			//   divide the way; at its default speed 256 both are the same.
			// Above 0x2000 the steps stay whole, as TRNG's. A save keeps TRNG's
			// form (a frame count at +4): Windows, running our count in whole
			// steps, ends at most one step past the point.
			for (int32_t i = 0; i < progressive_action_count; i++) {
				NGProgressiveAction *record = &progressive_actions[i];
				if (record->type != AZ_H_CIRCULAR_ROTATE || record->item_index != item_id) {
					continue;
				}

				const uint16_t angle = record->argument2_u16[6];
				const uint16_t speed = record->argument2_u16[7];
				uint32_t target = 0;
				bool count_to_target = false;

				switch (extra_timer) {
				case 1:  // Immediately
					record->type = AZ_NONE;
					break;
				case 2:  // Slow down until stopping (the tick bleeds the speed off)
					record->argument2_u16[9] = extra_timer;
					break;
				case 3:  // Stop at the next east/west/south/north of the centre
					if (angle < 0x4000) {
						target = 0x4000;
					} else if (angle < 0x8000) {
						target = 0x8000;
					} else if (angle < 0xc000) {
						target = 0xc000;
					} else {
						target = 0x10000;
					}
					count_to_target = true;
					break;
				case 4:  // North
				case 5:  // South
				case 6:  // East
				case 7:  // West
					target = (extra_timer == 4) ? 0xc000 : (extra_timer == 5) ? 0x4000
					       : (extra_timer == 6) ? 0x10000 : 0x8000;
					if (target < angle) {
						target += 0x10000;  // passed on this lap: the next one (corrected)
					}
					count_to_target = true;
					break;
				case 8:  // Pause
					record->duration = 0xfffe;
					break;
				default:
					break;
				}

				if (count_to_target && speed) {
					const uint32_t way = target - angle;  // 0 .. 0x10000
					const uint32_t moves = (speed <= NG_CIRCLE_EXACT_STOP_MAX_SPEED)
					                     ? (way + speed - 1) / speed : way / speed;
					record->duration = (uint16_t)(moves + 1);  // at most 513: never 0xFFFE / 0xFFFF
				}

				if (T4P_GETENV("T4P_DEBUG_CIRCULAR_TURN")) {
					fprintf(stderr, "CIRCLESTOP: gc=%u item=%d slot=%d mode=%u angle=%#06x speed=%u target=%#x count=%u\n",
					        (uint32_t)GlobalCounter, item_id, i, extra_timer, angle, speed, target,
					        record->duration);
					fflush(stderr);
				}

				break;
			}

			break;
		}
		case TURN_RESUME_CIRCULAR_TURNING_OF_X_ANIMATING_PREVIOUSLY_PAUSED: {
			// "Turn. Resume circular turning of <#>Animating previously put in
			// Pause" - the partner of action 81's mode 8, which writes 0xFFFE
			// into the record's word at +4 (our duration). TRNG 1.3.0.7
			// 0x10040c7e (action table 0x10041072, `action - 1`; Paolone's
			// source, case 85, does the same): the item's AZ_H_CIRCULAR_ROTATE
			// record (type 0x37) whose +4 is 0xFFFE gets 0xFFFF - endless again,
			// whatever countdown action 81 had set before the pause. RepeatType 1.
			//
			// The search is corrected (the port's ruling, log 1196,
			// docs/deliberate-deviations.md): TRNG starts at record 0 and steps
			// BACK 0x20 bytes per pass (`sub eax, 0x20` at 0x10040ce4; the
			// source's `pAzione--`), so it finds the paused turn only in the
			// list's first slot and otherwise reads the memory before the list.
			// Here it walks forward over every record, as action 81 does.
			// Action 80 never makes a second circular record for one item, so
			// there is at most one to find.
			for (int32_t i = 0; i < progressive_action_count; i++) {
				NGProgressiveAction *record = &progressive_actions[i];
				if (record->type == AZ_H_CIRCULAR_ROTATE && record->item_index == item_id &&
				        record->duration == 0xfffe) {
					record->duration = 0xffff;
					if (T4P_GETENV("T4P_DEBUG_CIRCULAR_TURN")) {
						fprintf(stderr, "CIRCLERESUME: gc=%u item=%d slot=%d angle=%#06x speed=%u\n",
						        (uint32_t)GlobalCounter, item_id, i, record->argument2_u16[6], record->argument2_u16[7]);
						fflush(stderr);
					}
					break;
				}
			}
			break;
		}
		case ENEMY_EFFECTS_APPLY_ON_X_MOVEABLE_THE_E_EFFECT: {
			ITEM_INFO *item = T4PlusGetItemInfoForID(item_id);
			switch (extra_timer) {
				case 0:
					item->after_death = 100;
					ExplodeBaboon(item);
					break;
				case 1:
					item->item_flags[0] = 150;
					ControlMineHelicopter(item_id);
					CreatureDie(item_id, false);
					break;
				// TRNG 0x10040adf / 0x10040b3c (action table 0x10041072). Both
				// queue a progressive record (types 57 / 58, ticked in
				// trng_progressive_action.cpp). Easter Gardens fires 2 then 3 on
				// every egg it picks up: the shockwave ring, then the harpy's
				// converging star (log 692).
				case 2: { // "Baboon teleport (trigger moveable)"
					NGProgressiveAction *rec = NGCreateProgressiveAction();
					if (rec) {
						*rec = NGProgressiveAction();
						rec->type = AZ_ENABLE_FREEZE_TRASP;
						rec->item_index = (int16_t)item_id;
						rec->duration = 0x7e;
					}
					ExplodeBaboon(item);
					NGPerformTRNGAction(TRIGGER_MOVEABLE_ACTIVATE_WITH_TIMER, item_id, SCANF_DIRECT_CALL);
					break;
				}
				case 3: { // "Harpy (loading by power)"
					NGProgressiveAction *rec = NGCreateProgressiveAction();
					if (rec) {
						*rec = NGProgressiveAction();
						rec->type = AZ_HARPY_LOADING_EFFECT;
						rec->item_index = (int16_t)item_id;
						rec->duration = 0;
					}
					break;
				}
				default:
					NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "ENEMY_EFFECTS_APPLY_ON_X_MOVEABLE_THE_E_EFFECT unsupported mode (%u)!", extra_timer);
			}
			break;
		}
		case CREATURE_FORCE_FRAME_OF_CURRENT_ANIMATION: {
			ITEM_INFO *item = T4PlusGetItemInfoForID(item_id);
			if (item) {
				item->frame_number = anims[item->anim_number].frame_base + extra_timer;
			}
			break;
		}
		case CREATURE_FORCE_STATE_ID: {
			ITEM_INFO *item = T4PlusGetItemInfoForID(item_id);
			if (item) {
				item->current_anim_state = extra_timer;
				item->goal_anim_state = extra_timer; // Do we need to change the goal state too or not?
			}
			break;
		}
		// TRNG 0x1004067c / 0x1004069d: set / clear status bit 0 (0x02 of the
		// status dword) on ANY moveable, whatever the manual's "tight-rope" says.
		// Easter Gardens fires 78 at FLAME_EMITTER2 items.
		case TRIGGER_TIGHT_ROPE_DISABLE: {
			ITEM_INFO *item = T4PlusGetItemInfoForID(item_id);
			if (item) {
				item->status |= 1;
			}
			break;
		}
		case TRIGGER_TIGHT_ROPE_ENABLE_NEWLY: {
			ITEM_INFO *item = T4PlusGetItemInfoForID(item_id);
			if (item) {
				item->status &= ~1;
			}
			break;
		}
		case CHANGE_OCB_VALUE_OF_MOVEABLE_WITH_BIG_NUMBER: {
			ITEM_INFO *item = T4PlusGetItemInfoForID(item_id);
			if (item) {
				if (extra_timer < MAX_NG_BIG_NUMBERS) {
					item->trigger_flags = (int16_t)current_big_numbers[extra_timer].big_number;
				} else {
					NGLog(NG_LOG_TYPE_ERROR, "NGAction: CHANGE_OCB big number index %u out of range", extra_timer);
				}
			}
			break;
		}
		case TRIGGER_SET_X_MOVEABLE_AS_ACTIVE_ITEM: {
			AddActiveItem(item_id);
			break;
		}
		case TRIGGER_REMOVE_X_MOVEABLE_AS_ACTIVE_ITEM: {
			RemoveActiveItem(item_id);
			break;
		}
		case INVENTORY_CREATE_E_INVENTORY_ITEM_AT_POSITION_OF_X_CREATURE: {
			ITEM_INFO *item = T4PlusGetItemInfoForID(item_id);
			const int16_t object_number = NGGetInventoryObjectIDForByte((uint8_t)(extra_timer & 0x7f));
			if (item && object_number != NO_ITEM)
				NGLayDownInventoryItem(item, object_number);
			break;
		}
		case SCALE_REDUCE_SIZE_OF_ITEMS_OF_X_SLOT_AT_E_PERCENTAGE:
		case SCALE_INCREASE_SIZE_OF_ITEMS_OF_X_SLOT_AT_E_PERCENTAGE:
		case SCALE_MOVE_UP_X_SLOT_ITEMS_OF_E_UNITS:
		case SCALE_MOVE_DOWN_X_SLOT_ITEMS_OF_E_UNITS: {
			NGSlotScaleAction(action_type, item_id, extra_timer);
			break;
		}
		case TRANSFORM_X_MOVEABLE_TO_ANOTHER_USING_E_PARAM_TRANSFORMER: {
			NGTransformStart(item_id, extra_timer);
			break;
		}
		case MOVEABLE_SAVE_POSITION_OF_MOVEABLE_IN_X_SLOT:
		case MOVEABLE_MOVE_MOVEABLE_TO_POSITION_SAVED_IN_X_SLOT:
		case MOVEABLE_MOVE_MOVEABLE_TO_SECTOR_SAVED_IN_X_SLOT: {
			// Undocumented in the cached manual (its action list ends at 85),
			// read out of Tomb_NextGeneration.dll: handlers 0x1003fc3a (55),
			// 0x1003fcdf (56) and the shared action==57 branches inside 56.
			// They are a position save/restore pair. Action 55 writes the
			// moveable's x, y, z and room into four consecutive slots keyed
			// from (E); 56 puts a moveable back at those coordinates exactly;
			// 57 does the same but takes only the stored SECTOR, keeping the
			// moveable's own offset within it.
			//
			// The level uses this five times and always the same way: save
			// Lara's live position (her LARA item is a normal moveable, so
			// action 55 on it captures where she is right now), then teleport
			// something onto her. That is how the fire that closes in on her
			// during the bell push is staged.
			//
			// The slot key is TRNG's own: (E | 0x01C0), then +1/+2/+3. It is a
			// flat keyed space, so nearby (E) values deliberately overlap -
			// this level uses E=11 and E=12, whose four-slot runs share three
			// slots. That is reproduced rather than tidied up, because a level
			// may well depend on it.
			ITEM_INFO* item = T4PlusGetItemInfoForID(item_id);
			if (!item) {
				NGLog(NG_LOG_TYPE_ERROR, "NGAction %u: no such moveable %u", action_type, item_id);
				break;
			}

			int32_t key = (int32_t)extra_timer | 0x01c0;

			if (action_type == MOVEABLE_SAVE_POSITION_OF_MOVEABLE_IN_X_SLOT) {
				NGSetPositionSlot(key + 0, item->pos.x_pos);
				NGSetPositionSlot(key + 1, item->pos.y_pos);
				NGSetPositionSlot(key + 2, item->pos.z_pos);
				NGSetPositionSlot(key + 3, item->room_number);
				break;
			}

			bool sector_only = (action_type == MOVEABLE_MOVE_MOVEABLE_TO_SECTOR_SAVED_IN_X_SLOT);
			int32_t keep_x = item->pos.x_pos & (BLOCK_SIZE - 1);
			int32_t keep_z = item->pos.z_pos & (BLOCK_SIZE - 1);

			int32_t new_x = NGGetPositionSlot(key + 0);
			int32_t new_y = NGGetPositionSlot(key + 1);
			int32_t new_z = NGGetPositionSlot(key + 2);
			int16_t new_room = (int16_t)NGGetPositionSlot(key + 3);

			if (sector_only) {
				if (item->object_number == LARA) {
					// Faithful to the DLL, oddities included: it centres X in
					// the sector, masks Z to the sector base without centring
					// it, and adds half a block to Y rather than to Z. That
					// last one looks like a slip in TRNG, but a level built
					// against it would depend on the result, so leave it.
					new_x = (new_x & ~(BLOCK_SIZE - 1)) + (BLOCK_SIZE / 2);
					new_z = new_z & ~(BLOCK_SIZE - 1);
					new_y = new_y + (BLOCK_SIZE / 2);
				} else {
					new_x = (new_x & ~(BLOCK_SIZE - 1)) | keep_x;
					new_z = (new_z & ~(BLOCK_SIZE - 1)) | keep_z;
				}
			}

			item->pos.x_pos = new_x;
			item->pos.y_pos = new_y;
			item->pos.z_pos = new_z;

			if (new_room >= 0 && new_room < number_rooms && new_room != item->room_number) {
				ItemNewRoom(item_id, new_room);
			}

			if (T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
				fprintf(stderr, "NGACTION %u: moved item %u (obj %d) to (%d,%d,%d) room %d from slot key %#x\n",
				        action_type, item_id, (int32_t)item->object_number, new_x, new_y, new_z,
				        (int32_t)new_room, key);
				fflush(stderr);
			}
			break;
		}
		case SET_X_MOVEABLE_AS_CUTSCENE_CAMERA_ACTOR: {
			// Nominate this moveable as a cutscene-camera actor. Not in the
			// cached manual (its action list ends at 85), but the level's
			// usage is unambiguous: all eleven occurrences sit immediately
			// before a "look at actor" flipeffect, with (E) selecting which
			// one - 0 pairs with flipeffect 381 (leading), 1 with 382
			// (extra). See trng_cutscene_camera.h.
			NGSetCutsceneActor(item_id, extra_timer);
			break;
		}
		case CUTSCENE_TRANSFORM_X_MOVEABLE_IN_E_ACTOR_OR_RESET_ENEMY: {
			// 0x10040cf1 (log 1238): (E) 0, 2, 4, 5 make the enemy an actor, 1 and 3 an enemy again - trng_cutscene_actor.h.
			NGTransformEnemyInActor((int16_t)item_id, extra_timer);
			break;
		}
		case CUTSCENE_SET_FOR_ACTOR_X_MOVEABLE_THE_E_BASIC_COLLISION_STATUS: {
			// 0x10040e04 (log 1237): (E) 0 adds the basic collision, 1 removes it - trng_cutscene_actor.h.
			NGSetActorBasicCollision((int16_t)item_id, extra_timer);
			break;
		}
		case CUTSCENE_SPEECH_APPLY_E_SPEECH_PARAMETERS_FOR_X_MOVEABLE: {
			// 0x10040f8e: the moveable speaks the PARAM_ACTOR_SPEECH record (E) - trng_speech.h.
			NGStartSpeech((int16_t)item_id, extra_timer);
			break;
		}
		case SWAP_E_MESH_OF_X_MOVEABLE_SLOT_WITH_ITS_ALTERNATE: {
			// Not in the cached manual (its action list ends at 85). Handler
			// 0x10040faa: the worker 0x1003e1eb with the item's SLOT, (E) as the
			// mesh number and "record". The exchange is the slot's, not the
			// item's - see NGSwapObjectMeshWithAlternate (log 931). Peak Pyramid
			// runs it once, on Von Croy's mesh 18.
			ITEM_INFO* item = T4PlusGetItemInfoForID(item_id);
			if (!item) {
				NGLog(NG_LOG_TYPE_ERROR, "NGAction 92: no such moveable %u", item_id);
				break;
			}
			NGSwapObjectMeshWithAlternate(item->object_number, extra_timer);
			break;
		}
		case UPDATE_ROOM_AND_FLOOR_OF_X_MOVEABLE: {
			// "Update the room and floor of <#>moveable". Not in the cached
			// manual (its action list ends at 85); read out of
			// Tomb_NextGeneration.dll: the action dispatcher (jump table
			// 0x10041072, index = action - 1) routes 93 to 0x10040fcb, whose
			// worker (0x10082a15) re-derives the item's sector from its
			// CURRENT coordinates - GetFloor probed at y + offset, the item's
			// floor refreshed, ItemNewRoom when the room changed. (E) picks
			// the probe offset from a signed table at 0x1015c578: E<8 probes
			// BELOW (+{0,64,128,192,256,512,768,1024}[E]), E 16..22 probes
			// ABOVE (-{64..1024}[E-15]). Movement At The Monastery runs it
			// after script-side teleports so the moved flame emitter belongs
			// to the room it now sits in.
			ITEM_INFO* item = T4PlusGetItemInfoForID(item_id);
			if (!item) {
				NGLog(NG_LOG_TYPE_ERROR, "NGAction 93: no such moveable %u", item_id);
				break;
			}

			static const int32_t probe_offsets[8] = { 0, 64, 128, 192, 256, 512, 768, 1024 };
			int32_t probe = 0;
			if (extra_timer < 8) {
				probe = probe_offsets[extra_timer];
			} else if (extra_timer >= 16 && extra_timer <= 22) {
				probe = -probe_offsets[extra_timer - 15];
			} else {
				NGLog(NG_LOG_TYPE_ERROR, "NGAction 93: probe offset code %u out of table", extra_timer);
			}

			int16_t room_number = item->room_number;
			FLOOR_INFO* floor = GetFloor(item->pos.x_pos, item->pos.y_pos + probe, item->pos.z_pos, &room_number);
			item->floor = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
			if (room_number != item->room_number) {
				ItemNewRoom(item_id, room_number);
			}

			if (T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
				fprintf(stderr, "NGACTION 93: item %u (obj %d) room refreshed -> %d floor=%d (probe %+d)\n",
				        item_id, (int32_t)item->object_number, (int32_t)item->room_number,
				        (int32_t)item->floor, probe);
				fflush(stderr);
			}
			break;
		}
		case ACTION_NONE: {
			// Action 0 is not a trigger and never was: the manual's action table
			// (TRIGGERWHAT_11_T_H) has no entry 0, and TRNG's dispatcher cannot
			// reach one - it indexes by `action - 1` under an unsigned bound, so 0
			// underflows to 0xFFFFFFFF, misses the table and falls to a default
			// branch that jumps straight to the ordinary exit (0x1004104a) leaving
			// repeat_type at the prologue's 1. TRNG does nothing and says nothing.
			//
			// It reaches us because Mists of Avalon's MoA08-GoodEvil.tr4 carries one
			// (room 46, sector (56,15)): a DUMMY trigger whose action entry has an
			// all-zero extra word, between two plain OBJECT entries on the same item
			// - an unfinished action slot left in the level data. Handled explicitly
			// so it is a no-op rather than an "Unimplemented NGAction 0" log line,
			// which is what made the trigger census count it as an engine gap.
			break;
		}
		default: {
			// A number above TRNG's own table is not an action the port lacks: the
			// dispatcher takes `number - 1`, compares it unsigned with the table's
			// last index and leaves by its ordinary exit when it is larger - 1.3.0.7
			// (both builds the installed games ship) 0x1003e38a `sub ecx, 1` /
			// 0x1003e393 `cmp [ebp-0xa4], 0x5e` / 0x1003e39a `ja 0x1004104a`, table
			// 0x10041072, so 1..95; 1.2.2.6 `cmp .., 0x54` at 0x100314a3, so 1..85.
			// Nothing is done, as for action 0 above. Such a word is a slip of the
			// script: Mists of Avalon's fifth level runs a group at its start (group
			// 8, GlobalTrigger 3) whose entries 21 / 22 read $0471 between
			// neighbours of $0743 / $0443 - "action 113" on two objects, which the
			// original leaves where they stand; Coyote Creek 2 has a group with the
			// action words $ffff / $fffd / $fffc. Until 2026-11-29 these logged
			// "Unimplemented NGAction N", which a search of the logs for
			// "Unimplemented" counted as work. Said once per number, as a note on
			// the script.
			if (action_type > NG_LAST_STOCK_ACTION && action_type <= NG_LAST_TRNG_1310_ACTION) {
				NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "Unimplemented NGAction %u (TRNG 1.3.1.0 only)", action_type);
				break;
			}
			if (action_type > NG_LAST_STOCK_ACTION) {
				static bool reported[256];
				if (!reported[action_type]) {
					reported[action_type] = true;
					NGLog(NG_LOG_TYPE_ERROR,
					      "NGAction %u (extra %u, item %d) is not in TRNG's action table (1..%d): the original does nothing with it and nor does the port - "
					      "an empty or mistyped word in the level or its script (said once per number)",
					      (uint32_t)action_type, (uint32_t)extra_timer, (int32_t)item_id, NG_LAST_STOCK_ACTION);
				}
				break;
			}
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "Unimplemented NGAction %u", action_type);
			break;
		}
	};

	if (repeat_type != 0 && (flags & SCANF_BUTTON_ONE_SHOT)) {
		repeat_type = 2;
	}

	return repeat_type;
};

void NGResetScanActions() {
	uint32_t j = 0;
	for (uint32_t i = 0; i < scanned_action_count; i++) {
		if (scanned_actions[i].flags & SCANF_YET_TO_PERFORM) {
			scanned_actions[j++] = scanned_actions[i];
		}
	}
	scanned_action_count = j;
}

void NGPerformActionTrigger(uint16_t action_number, int32_t item_index, uint16_t flags) {
	if (item_index & NGLE_INDEX) {
		int32_t masked_index = item_index & MASK_NGLE_INDEX;
		if (masked_index < NG_SCRIPT_ID_TABLE_SIZE) {
			// masked_index, not the table SIZE - indexing with the bound read one
			// past the end of the array and returned the same wrong item for
			// every NGLE id. Nothing calls this today, which is why it never
			// showed; it is on the same path as the floordata action dispatch,
			// so leaving it armed is a trap.
			NGScriptIDTableEntry* table_entry = &ng_script_id_table[masked_index];
			item_index = table_entry->script_index;
		} else {
			NGLog(NG_LOG_TYPE_ERROR, "Script item index is out of range!");
		}
	}

	NGExecuteActionTrigger(0, action_number, item_index, flags);
}

void NGCaptureAction(uint16_t item_index, uint16_t extra_timer, uint32_t floor_offset) {
	uint32_t offset_now = floor_offset;
	uint32_t offset_sector = 0;

	// The move-item actions are captured here and only executed later from the
	// scanned queue, so a backtrace at execution time shows nothing useful.
	// This is the point that answers "who walked that sector's floor data?".
	if (T4P_GETENV("T4P_DEBUG_MOVE_ACTIONS") && (extra_timer & 0xff) >= 30 && (extra_timer & 0xff) <= 35) {
		fprintf(stderr, "MOVECAPTURE: gc=%u item=%d action=%d E=%d floor_offset=%#x heavy=%d\n",
		        (uint32_t)GlobalCounter, (int32_t)item_index, extra_timer & 0xff,
		        (extra_timer >> 8) & 0xff, floor_offset, NGGetIsHeavyTesting() ? 1 : 0);
#ifdef __APPLE__
		void* cap_frames[24];
		int32_t cap_count = backtrace(cap_frames, 24);
		backtrace_symbols_fd(cap_frames, cap_count, fileno(stderr));
#endif
		fflush(stderr);
	}

	if (!NGUsingLegacyNGTriggerBehaviour()) {
		// The global trigger_index only reflects *this* trigger right after a
		// heavy (shatter-object) test freshly ran GetHeight() just before
		// TestTriggers (see NGShatterFireHeavyTriggers). For Lara's own non-heavy
		// trigger testing it can be stale - any GetHeight() call for an unrelated
		// sector since then can leave it pointing elsewhere, or NULL (most often
		// when that other query lands on a NO_HEIGHT/collapsed-floor sector,
		// since GetHeight() skips resetting it on that early-return path).
		// NGGetLastFloorAddress() is set at the top of every TestTriggers call
		// straight from its own data argument, so it always matches the trigger
		// actually being processed here.
		int16_t *base = NGGetIsHeavyTesting() ? trigger_index : NGGetLastFloorAddress();
		offset_sector = uint32_t(base - floor_data) * sizeof(uint16_t);
		offset_now |= (offset_sector << 24);
	}

	for (uint32_t i = 0; i < scanned_action_count; i++) {
		if (scanned_actions[i].offset_floor_data == offset_now) {
			return;
		}
	}

	// See NGCaptureFlipEffect: the most any installed sector carries is 19.
	if (scanned_action_count >= NG_MAX_SCANNED_ACTIONS) {
		NGLog(NG_LOG_TYPE_ERROR, "NGCaptureAction: more than %d action triggers in one frame - one dropped (item %d)",
		      NG_MAX_SCANNED_ACTIONS, item_index);
		return;
	}

	int32_t current_action_id = scanned_action_count;
	scanned_actions[current_action_id].flags = SCANF_YET_TO_PERFORM;

	if (NGGetIsHeavyTesting()) {
		scanned_actions[current_action_id].flags |= SCANF_HEAVY;
	}

	if (NGGetFloorTriggerNow()[1] & IFL_INVISIBLE) {
		scanned_actions[current_action_id].flags |= SCANF_BUTTON_ONE_SHOT;
	}

	scanned_actions[current_action_id].item_index = item_index;
	scanned_actions[current_action_id].offset_floor_data = offset_now;
	scanned_actions[current_action_id].timer = extra_timer;
	scanned_actions[current_action_id].floor_timer = NGGetFloorTriggerTimer();

	// floor_offset is already the byte offset of this action trigger from
	// floor_data (computed from the live data pointer in TestTriggers,
	// control.cpp), so it can be used directly - no need to (and, since it
	// dereferenced the possibly-stale/NULL trigger_index, no longer should) be
	// recomputed here.
	uint16_t plugin_id = NGGetPluginIDForFloorData(floor_offset >> 1, false);
	scanned_actions[current_action_id].plugin_id = plugin_id;

	// TEMP DEBUG (pot-shatter repro): trace every captured action trigger.
	if (T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
		fprintf(stderr, "NGCAPTUREACTION: item_index=%u extra_timer=%u floor_offset=%u heavy=%d plugin_id=%u\n",
		        item_index, extra_timer, floor_offset, (int32_t)NGGetIsHeavyTesting(), plugin_id);
		fflush(stderr);
	}

	scanned_action_count++;
}

// TRNG's animation commands: a SETPOS whose first word is 0x8000..0xBFFF (the patches 0x44 / 0x45 skip it at the end
// of the animation, EseguiNgAnimCommand / DLL 1.2.2.7 0x10081c67 runs it on its frame). Low byte: the frame, 0xFF =
// every one. 0x2000 set = a flipeffect; else an ACTION, on the item whose animation it is or - 0x1000 - on the one
// its words name. Until log 1055 only the flipeffect with no other bit (0xA0xx) was known, and the rest MOVED the item
// by some 32000 units.
bool NGAnimCommandIsTrigger(const int16_t* cmd) {
	return ((uint16_t)cmd[0] & 0xC000) == 0x8000 && NGIsUsingNGAnimCommands();
}

void NGRunAnimCommandTrigger(ITEM_INFO* item, const int16_t* cmd, int32_t frame) {
	const uint16_t w0 = (uint16_t)cmd[0], w1 = (uint16_t)cmd[1], w2 = (uint16_t)cmd[2];

	if ((w0 & 0xFF) != 0xFF && frame != (w0 & 0xFF))
		return;

	int32_t index = int32_t(item - items);

	// 1.3.0.7 0x10081cdf: past the frame test the item is ItemIndexAnimCommand,
	// whatever the command is (flipeffect 102 turns it); a flipeffect also makes it
	// ItemIndexCurrent (0x10081d12; flipeffect 87 adds its effect to it) - log 1190.
	NGStoreItemIndexAnimCommand((int16_t)index);

	if (w0 & TGROUP_FLIPEFFECT) {
		NGStoreItemIndexCurrent((int16_t)index);
		NGExecuteFlipEffect(0, cmd[1], cmd[2], SCANF_ANIM_COMMAND);
		return;
	}

	if (w0 & TGROUP_MOVEABLE) {
		index = NGScriptItemIndex((w1 >> 8) | (w0 & 0x0F00));

		if (index < 0)
			return;
	}

	NGExecuteActionTrigger(0, uint16_t((w1 & 0xFF) | (w2 & 0xFF00)), index, SCANF_ANIM_COMMAND);
}

// T4P_DEBUG_ANIM_COMMAND="<frame>:<item>,<flipeffect>[,<T>[,<E>[,<dx>,<dy>,<dz>]]][;...]" (log 1190):
// runs a flipeffect as a TRNG animation command of <item> (-1 = Lara) - the 0xA0FF form,
// every frame - in that item's own animation routine, at the place its real commands run,
// on the first frame from GlobalCounter <frame> on. Each stage runs once. <dx>,<dy>,<dz>
// first move the item by that much in WORLD units, as an animation's SETPOS would just
// before (no room update) - what flipeffect 103 is for.
void NGDebugInjectAnimCommand(ITEM_INFO* item) {
	const char *spec = T4P_GETENV("T4P_DEBUG_ANIM_COMMAND");
	if (!spec || gfCurrentLevel == 0 || !item)
		return;
	static bool fired[32];
	char all[1024];
	strncpy(all, spec, sizeof(all) - 1);
	all[sizeof(all) - 1] = 0;
	char *save = NULL;
	int32_t stage = 0;
	for (char *seg = strtok_r(all, ";", &save); seg && stage < 32; seg = strtok_r(NULL, ";", &save), stage++) {
		int32_t frame = 0, target = -1, number = 0, t = 0, e = 0, dx = 0, dy = 0, dz = 0;
		if (fired[stage] || sscanf(seg, "%d:%d,%d,%d,%d,%d,%d,%d", &frame, &target, &number, &t, &e, &dx, &dy, &dz) < 3)
			continue;
		if (target < 0)
			target = lara.item_number;
		if ((int32_t)GlobalCounter < frame || item != &items[target])
			continue;
		fired[stage] = true;
		if (dx || dy || dz) {
			fprintf(stderr, "ANIM_COMMAND: gc=%u item %d moved by (%d,%d,%d) from (%d,%d,%d)\n", (uint32_t)GlobalCounter, target, dx, dy, dz,
			        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
			item->pos.x_pos += dx;
			item->pos.y_pos += dy;
			item->pos.z_pos += dz;
		}
		const int16_t cmd[3] = { (int16_t)0xA0FF, (int16_t)number, (int16_t)(((e & 0xff) << 8) | (t & 0xff)) };
		fprintf(stderr, "ANIM_COMMAND: gc=%u item %d (anim %d frame %d) runs flipeffect %d <&>=%d (E)=%d as its animation command\n",
		        (uint32_t)GlobalCounter, target, (int32_t)item->anim_number, (int32_t)item->frame_number, number, t, e);
		fflush(stderr);
		NGRunAnimCommandTrigger(item, cmd, 0);
	}
}

int32_t NGExecuteActionTrigger(uint16_t plugin_id, uint16_t action_timer, int32_t item_index, uint16_t flags) {
	uint16_t action_number = action_timer & 0xff;
	// (There used to be an `extra_timer` here, derived as `action_number >> 8` -
	// from the value that had ALREADY been masked to its low byte, so it was
	// always 0. It was never read. NGPerformTRNGAction() re-derives the real
	// one from action_timer.)
	int32_t repeat_type = 1;

	if (NGGetIsInsideDummyTrigger()) {
		// TEMP DEBUG (pot-shatter repro)
		if (T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
			fprintf(stderr, "NGEXECUTEACTION: skipped - inside dummy trigger (action_number=%u item_index=%d)\n", action_number, item_index);
			fflush(stderr);
		}
		return 1;
	}

	if (plugin_id > 0) {
		// TEMP DEBUG (pot-shatter repro): this is the branch that SKIPS running
		// the real action entirely - confirms/refutes the plugin_id-misroute theory.
		if (T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
			fprintf(stderr, "NGEXECUTEACTION: SKIPPED real action - plugin_id=%u > 0 (action_number=%u item_index=%d)\n",
			        plugin_id, action_number, item_index);
			fflush(stderr);
		}

		if (plugin_id > 255) {
			NGLog(NG_LOG_TYPE_ERROR, "Invalid plugin ID for action trigger %d", action_number);
			return 2;
		}

		// Plugin_AkyVMix01's four (log 1301), with the answer its cbActionMine gives (0x100092f4).
		const char *plugin_string = NGGetPluginString((int16_t)plugin_id);
		if (plugin_string && strstr(plugin_string, "AkyVMix01")) {
			const int32_t answer = NGAkyVMix01Action(action_number, item_index, flags);
			if (answer)
				return answer;
		}
		// FlexiblePatcher's six, the submarine's (log 1317).
		if (const int32_t answer = NGFlepAction(plugin_string, action_number, item_index, flags))
			return answer;

		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "Floordata action %u of plugin %s (id %u) is not routed", (uint32_t)action_number,
		      plugin_string ? plugin_string : "?", (uint32_t)plugin_id);
		return 2;
	}

	// TODO: Callback First

	// TODO: Callback Replace

	// DELIBERATE DEVIATION in 1.3.0.x games (log 951, the port's ruling): TRNG
	// 1.3.0.7's wrapper here (0x100412ca) starts its result at 1, calls the
	// stock dispatcher (0x1004153c) and DROPS what it returns, so there every
	// stock action counts as "done while Lara stays" - a one-shot floordata
	// action (2) runs again when she comes back. Its flipeffect twin keeps the
	// value (0x1007ec08); 1.2.2.7 (0x10080fe2) and 1.2.2.6 (0x1006efe5) call
	// the dispatcher directly and keep it. Read as a slip of 1.3.0: the port
	// returns each action's own rule in every build.
	repeat_type = NGPerformTRNGAction(action_timer, item_index, flags);

	// TODO: Callback After

	return repeat_type;
}

void NGProcessScannedActions() {
	if (scanned_action_count == 0) {
		for (uint32_t i = 0; i < old_action_count; i++) {
			if (old_actions[i].flags & SCANF_TEMP_ONE_SHOT) {
				old_actions[i].offset_floor_data = 0;
			}
		}
	}

	for (uint32_t i = 0; i < scanned_action_count; i++) {
		uint32_t offset_floor = scanned_actions[i].offset_floor_data;
		scanned_actions[i].flags &= ~SCANF_YET_TO_PERFORM;

		bool test_run = true;
		for (uint32_t j = 0; j < old_action_count; j++) {
			if (old_actions[j].offset_floor_data == offset_floor) {
				test_run = false;
				break;
			} else {
				if (!NGUsingLegacyNGTriggerBehaviour()) {
					if (old_actions[j].offset_floor_data != 0 &&
					        old_actions[j].flags & SCANF_TEMP_ONE_SHOT &&
					        (scanned_actions[i].flags & SCANF_HEAVY) == 0) {
						if ((old_actions[j].offset_floor_data & 0xff000000) != (offset_floor & 0xff000000)) {
							old_actions[j].offset_floor_data = 0;
						}
					}
				}
			}
		}

		if (test_run) {
			NGScannedAction* current_action = &scanned_actions[i];
			NGStoreLastTriggerTimer(current_action->floor_timer);
			int32_t repeat_type = NGExecuteActionTrigger(current_action->plugin_id, current_action->timer, current_action->item_index, current_action->flags);
			NGStoreLastTriggerTimer(0);
			if (repeat_type > 0 && !NGGetIsInsideDummyTrigger()) {
				uint32_t last_action = 0;
				for (last_action = 0; last_action < old_action_count; last_action++) {
					if (old_actions[last_action].offset_floor_data == 0) {
						break;
					}
				}

				// As in NGExecuteFlipEffects: TRNG's table is 512 and untested.
				if (last_action >= NG_MAX_OLD_ACTIONS) {
					NGLog(NG_LOG_TYPE_ERROR, "NGProcessScannedActions: old-action table full (%d) - action not recorded as performed",
					      NG_MAX_OLD_ACTIONS);
					continue;
				}

				if (last_action == old_action_count) {
					old_action_count++;
				}

				old_actions[last_action].offset_floor_data = current_action->offset_floor_data;
				old_actions[last_action].flags = 0;
				if (repeat_type == 1) {
					old_actions[last_action].flags = SCANF_TEMP_ONE_SHOT;
				}
			}
		}
	}
}
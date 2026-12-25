#include "../../tomb4/pch.h"

#include "trng_elevator.h"
#include "trng.h"
#include "trng_script_parser.h"
#include "trng_extra_state.h"
#include "trng_keypad.h"
#include "../control.h"
#include "../gameflow.h"
#include "../lara.h"
#include "../items.h"
#include "../objects.h"
#include "../effects.h"
#include "../../tomb4/tomb4plus/t4plus_items.h"
#include "../../specific/input.h"
#include "../traps.h"
#include "../sound.h"
#include "../lara_states.h"
#include "trng_add_effect.h"
#include "../../specific/file.h"   // num_anims
#include "../../specific/dxsound.h"   // MAX_VOICES, S_SoundStopSample

// See trng_elevator.h for the feature description and real-content coverage.

NGElevatorRuntime ng_elevators[MAX_NG_ELEVATORS];
int32_t ng_elevator_count = 0;

NGElevatorFloorEvent ng_elevator_stopped_events[NG_MAX_ELEVATOR_FLOOR_EVENTS];
int32_t ng_elevator_stopped_event_count = 0;
NGElevatorFloorEvent ng_elevator_started_events[NG_MAX_ELEVATOR_FLOOR_EVENTS];
int32_t ng_elevator_started_event_count = 0;

// T4P_DEBUG_ELEVATOR=1 logs setup + every state transition + a throttled
// per-elevator trace, styled after T4P_DEBUG_ROLLINGBALL.
static bool ElevatorDebugLogEnabled() {
	static int32_t enabled = -1;
	if (enabled < 0)
		enabled = T4P_GETENV("T4P_DEBUG_ELEVATOR") ? 1 : 0;
	return enabled == 1;
}
#define ELEVATOR_DEBUG_LOG(...) \
	do { if (ElevatorDebugLogEnabled()) { fprintf(stderr, "T4P_DEBUG_ELEVATOR: " __VA_ARGS__); fputc('\n', stderr); } } while (0)

// -----------------------------------------------------------------------
// Cage-slot control-override trampoline.
//
// The manual never ties Elevator= to a specific object slot (ElevatorIndex
// is just "the item you clicked in NGLE"), so the override is installed
// dynamically per resolved cage item, not hard-coded to TWOBLOCK_PLATFORM in
// setup.cpp. A real conflict this solves (confirmed against TRBiohazard's
// Level2.tr4): the level's call switch fires a genuine classic SET_OFF/
// TO_OBJECT trigger on the cage IN ADDITION to its action-27 entry, so
// TriggerActive() goes true for the cage and the vanilla
// ControlTwoBlockPlatform (traps.cpp, left completely unmodified) is not a
// no-op for it - it would fight this FSM for item->pos.y_pos if allowed to
// run. Every other instance of the SAME slot elsewhere (ordinary vanilla
// platforms in levels that don't declare Elevator=) must be unaffected.
struct NGElevatorOverriddenSlot {
	int16_t slot = -1;
	void (*original_control)(int16_t) = nullptr;
};
#define MAX_NG_ELEVATOR_OVERRIDDEN_SLOTS 8
static NGElevatorOverriddenSlot ng_elevator_overridden_slots[MAX_NG_ELEVATOR_OVERRIDDEN_SLOTS];
static int32_t ng_elevator_overridden_slot_count = 0;

bool NGElevatorItemIsCage(int16_t item_number) {
	for (int32_t i = 0; i < ng_elevator_count; i++) {
		if (ng_elevators[i].configured && ng_elevators[i].cage_item_index == item_number)
			return true;
	}
	return false;
}

// TRNG's slot-150 floor and ceiling (DLL 1.3.0.7 0x100973f2 / 0x10097457, the same
// bytes in Mists of Avalon's and TRBiohazard's build; Coyote Creek 2's 0x10090f09 /
// 0x1004e540) first look the item up among the cages (0x1009737f, ImpostaGapSoffitto)
// and take its Soffitto, else 0, and lift the stock surface by that much.
int32_t NGElevatorCageSurfaceGap(int16_t item_number) {
	for (int32_t i = 0; i < ng_elevator_count; i++) {
		if (ng_elevators[i].configured && ng_elevators[i].cage_item_index == item_number)
			return ng_elevators[i].surface_gap;
	}
	return 0;
}

// The cage's control chooses its Soffitto before anything else, every frame
// (1.3.0.7 0x100961c6, Coyote Creek 2 0x1008fe31): "(lara y - 0x400) >= (cage y -
// 0x800)" - Lara's feet no more than 0x400 above the cage's origin - gives the
// cabin floor, anything higher the roof. TRNG keeps every cage on the active list
// (PreparaElevator), so that is every frame.
// `cage_y`: where the cage stood before this frame's step - TRNG's control chooses the
// surface before it moves the cage (log 1157).
static void NGElevatorUpdateSurface(NGElevatorRuntime &e, int32_t cage_y) {
	if (!lara_item)
		return;
	e.surface_gap = (lara_item->pos.y_pos - 0x400 >= cage_y - 0x800) ? 0 : NG_ELEVATOR_CAGE_ROOF_HEIGHT;
}

static void NGElevatorUpdateSurface(NGElevatorRuntime &e) {
	const ITEM_INFO *cage = T4PlusGetItemInfoForID(e.cage_item_index);
	if (cage)
		NGElevatorUpdateSurface(e, cage->pos.y_pos);
}

// Installed as objects[slot].control for every slot a resolved cage uses.
// Elevator-tagged items are swallowed here (the real per-frame tick lives in
// NGUpdateAllElevators(), which is unconditional and does not depend on this
// item being on the active-items list); anything else sharing the slot falls
// through to the slot's real vanilla control function untouched - except in
// slot 150 itself, where TRNG leaves nothing of the stock routine (below).
static void NGElevatorCageControlOverride(int16_t item_number) {
	if (NGElevatorItemIsCage(item_number))
		return;

	int16_t slot = items[item_number].object_number;

	// In a level with at least one Elevator, TRNG puts its elevator routine
	// in the place of slot 150's control for EVERY item of the slot (DLL
	// 0x100989a4: objects[150] control / floor / ceiling <- 0x10096116 /
	// 0x100973f2 / 0x10097457, when the elevator count is not 0). That
	// routine looks the item up among the cages and returns when it is none
	// (0x1009616c), so a two-block platform that is not a cage never runs
	// tomb4's ControlTwoBlockPlatform in such a level (log 916). Coyote Creek
	// 2's older build does the same (0x10091c2a, inline: control 0x1008fd84
	// returns for an item that is no cage; log 1155) - so every build that
	// ships a level with an Elevator record has this rule.
	if (slot == TWOBLOCK_PLATFORM)
		return;
	for (int32_t i = 0; i < ng_elevator_overridden_slot_count; i++) {
		if (ng_elevator_overridden_slots[i].slot == slot && ng_elevator_overridden_slots[i].original_control) {
			ng_elevator_overridden_slots[i].original_control(item_number);
			return;
		}
	}
}

static void NGElevatorInstallControlOverride(int16_t slot) {
	for (int32_t i = 0; i < ng_elevator_overridden_slot_count; i++) {
		if (ng_elevator_overridden_slots[i].slot == slot)
			return; // already installed this level
	}
	if (ng_elevator_overridden_slot_count >= MAX_NG_ELEVATOR_OVERRIDDEN_SLOTS) {
		NGLog(NG_LOG_TYPE_ERROR, "NGElevatorSetupLevel: too many distinct elevator cage slots!");
		return;
	}
	if (slot < 0 || slot >= NUMBER_OBJECTS)
		return;

	ng_elevator_overridden_slots[ng_elevator_overridden_slot_count].slot = slot;
	ng_elevator_overridden_slots[ng_elevator_overridden_slot_count].original_control = objects[slot].control;
	ng_elevator_overridden_slot_count++;

	objects[slot].control = NGElevatorCageControlOverride;
}

// -----------------------------------------------------------------------
// Setup

static void NGElevatorResolveDoors(NGElevatorRuntime &e, ITEM_INFO *first_door, uint16_t flags) {
	int16_t first_door_index = (int16_t)T4PlusGetIDForItemInfo(first_door);

	if (flags & EF_SINGLE_DOOR) {
		// Moves WITH the cage (armed alongside the frame items) and opens/
		// closes at each floor - see NGElevatorArmMovement/SetDoorOpen.
		e.single_door.item_index = first_door_index;
		if (flags & EF_DOUBLE_DOOR) {
			int32_t sib = first_door_index + 1;
			if (sib < level_items)
				e.single_door.secondary_item_index = (int16_t)sib;
		}
		return;
	}

	if (flags & EF_MULTI_DOORS) {
		// Stationary, one per floor: auto-discovered by same room/X/Z as
		// FirstDoorIndex (the door lives in the shaft room itself, at the
		// sector where the cage stops) and Y matching that floor's height.
		int16_t room = first_door->room_number;
		int32_t x = first_door->pos.x_pos;
		int32_t z = first_door->pos.z_pos;

		for (int32_t floor = 0; floor < e.number_of_floors && floor < NG_MAX_ELEVATOR_DOOR_FLOORS; floor++) {
			int32_t target_y = e.base_y + floor * e.click_floor_distance_units;
			int16_t found = -1;
			for (int32_t i = 0; i < level_items; i++) {
				ITEM_INFO *it = &items[i];
				if (it->object_number < DOOR_TYPE1 || it->object_number > DOUBLE_DOORS)
					continue;
				if (it->room_number != room || it->pos.x_pos != x || it->pos.z_pos != z)
					continue;
				if (it->pos.y_pos != target_y)
					continue;
				found = (int16_t)i;
				break;
			}
			e.multi_doors[floor].item_index = found;
			if (found >= 0 && (flags & EF_DOUBLE_DOOR)) {
				int32_t sib = found + 1;
				e.multi_doors[floor].secondary_item_index = (sib < level_items) ? (int16_t)sib : (int16_t)-1;
			}
			if (found < 0) {
				// Verbatim DLL phrasing (confirmed via disassembly this session).
				NGLog(NG_LOG_TYPE_ERROR, "NGElevatorSetupLevel: cann't find the door for %dth floor", floor + 1);
			}
		}
	}
}

void NGElevatorSetupLevel() {
	ng_elevator_count = 0;
	ng_elevator_overridden_slot_count = 0;
	ng_elevator_stopped_event_count = 0;
	ng_elevator_started_event_count = 0;

	NG_LEVEL_RECORD_DATA *records = ng_levels[gfCurrentLevel].records;
	if (!records)
		return;

	// TRNG's own replacement is tied to slot 150 and to the COUNT of Elevator
	// records, not to a cage being found (see NGElevatorCageControlOverride).
	if (records->elevator_count > 0)
		NGElevatorInstallControlOverride(TWOBLOCK_PLATFORM);

	for (int32_t i = 0; i < records->elevator_count; i++) {
		if (ng_elevator_count >= MAX_NG_ELEVATORS) {
			NGLog(NG_LOG_TYPE_ERROR, "NGElevatorSetupLevel: too many Elevator records for MAX_NG_ELEVATORS!");
			break;
		}

		const NG_ELEVATOR &rec = records->elevator_table[i].record;
		if (rec.elevator_ngle_id == 0xffff)
			continue;

		int32_t cage_script_index = NGScriptItemIndex(rec.elevator_ngle_id);
		ITEM_INFO *cage = T4PlusGetItemInfoForID(cage_script_index);
		if (!cage) {
			NGLog(NG_LOG_TYPE_ERROR, "NGElevatorSetupLevel: elevator %u's item could not be resolved!", rec.elevator_ngle_id);
			continue;
		}

		NGElevatorRuntime &e = ng_elevators[ng_elevator_count];
		e = NGElevatorRuntime();
		e.configured = true;
		e.elevator_ngle_id = rec.elevator_ngle_id;
		e.cage_item_index = (int16_t)cage_script_index;
		e.elevator_flags = rec.elevator_flags;
		e.number_of_floors = (rec.elevator_flags & EF_MODE_YO_YO) ? 2 : (int32_t)rec.number_of_floors;
		e.click_floor_distance_units = (int32_t)rec.click_floor_distance << 8;
		e.speed = (rec.speed == 0xffff) ? 20 : (int32_t)rec.speed;
		e.base_y = cage->pos.y_pos;
		e.cage_y_before_step = cage->pos.y_pos;

		if ((rec.elevator_flags & EF_INNER_KEYPAD) && rec.inner_keypad_ngle_id != 0xffff) {
			int32_t kp_index = NGScriptItemIndex(rec.inner_keypad_ngle_id);
			if (kp_index >= 0)
				e.keypad_item_index = (int16_t)kp_index;
		}

		e.frame_item_count = 0;
		for (int32_t f = 0; f < rec.frame_item_count && e.frame_item_count < MAX_NG_ELEVATOR_FRAME_ITEMS; f++) {
			if (rec.frame_item_ngle_id[f] == 0xffff)
				continue;
			int32_t fi = NGScriptItemIndex(rec.frame_item_ngle_id[f]);
			if (fi >= 0)
				e.frame_item_index[e.frame_item_count++] = fi;
		}

		if ((rec.elevator_flags & (EF_MULTI_DOORS | EF_SINGLE_DOOR)) && rec.first_door_ngle_id != 0xffff) {
			int32_t first_door_index = NGScriptItemIndex(rec.first_door_ngle_id);
			ITEM_INFO *first_door = T4PlusGetItemInfoForID(first_door_index);
			if (first_door) {
				NGElevatorResolveDoors(e, first_door, rec.elevator_flags);
			} else {
				NGLog(NG_LOG_TYPE_ERROR, "NGElevatorSetupLevel: elevator %u's FirstDoorIndex could not be resolved!", rec.elevator_ngle_id);
			}
		}

		// TRNG's MaxRoom (PreparaElevator; 1.3.0.7 0x10098520..0x100985a2, the same in
		// 89e32926 and Coyote Creek 2's build): the room GetFloor finds from the cage's
		// room at the first floor's height less ClickDistance * 256 * the floor count -
		// one floor's distance above the top floor.
		{
			int16_t top_room = cage->room_number;
			GetFloor(cage->pos.x_pos, e.base_y - e.click_floor_distance_units * e.number_of_floors, cage->pos.z_pos, &top_room);
			e.top_room = top_room;
		}

		NGElevatorInstallControlOverride(cage->object_number);

		ELEVATOR_DEBUG_LOG("setup[%d]: ngle_id=%u cage_item=%d obj=%d base_y=%d floors=%d flags=%#06x speed=%d dist=%d frame_items=%d keypad_item=%d top_room=%d",
		                    ng_elevator_count, e.elevator_ngle_id, e.cage_item_index, cage->object_number,
		                    e.base_y, e.number_of_floors, e.elevator_flags, e.speed, e.click_floor_distance_units,
		                    e.frame_item_count, e.keypad_item_index, e.top_room);

		ng_elevator_count++;
	}
}

// -----------------------------------------------------------------------
// Per-frame tick

static bool NGElevatorHasDoors(const NGElevatorRuntime &e) {
	return (e.elevator_flags & (EF_MULTI_DOORS | EF_SINGLE_DOOR)) != 0;
}

static int32_t NGElevatorDwellFrames(const NGElevatorRuntime &e) {
	// Manual: "2 seconds for an elevator with no doors, 3 seconds for an
	// elevator with doors" (STOP_AND_GO mode only).
	return (NGElevatorHasDoors(e) ? 3 : 2) * NG_TICKS_PER_SECOND;
}

static int32_t NGElevatorFloorY(const NGElevatorRuntime &e, int32_t floor_index) {
	// Sign confirmed 2026-08-24 against TRBiohazard's Level2.tr4 ("The Mines"):
	// this elevator (ElevatorIndex 921, cage item 2) has base_y=9216 (its
	// authored, floor-0 position, manual-confirmed) and
	// click_floor_distance_units=9216 - i.e. ClickFloorDistance in clicks
	// exactly equals the cage's own Y in world units, which is not a
	// coincidence: the level author set the click distance to match the real
	// vertical gap between the cage's resting spot and Lara's landing at
	// Y=0 one floor up. With a "+" sign floor 1 computes to 18432 (deeper
	// still - physically impossible for Lara to reach on foot, and nothing
	// in the level places her there); with "-" floor 1 lands at exactly Y=0,
	// matching Lara's landing pixel-for-pixel. Real play confirms this is the
	// platform Lara is meant to walk onto at the top before it descends - see
	// docs/port-changes.md, log 434.
	return e.base_y - floor_index * e.click_floor_distance_units;
}

// TRNG's way (InitMovimentoAscensore): +1 - down, the positive step - when the floor the lift leaves is above the one
// it goes to (FloorNow > FloorTarget), else -1, also when the two are the same.
static int32_t NGElevatorDirection(const NGElevatorRuntime &e) {
	return e.current_floor > e.target_floor ? 1 : -1;
}

static void NGElevatorSetDoorOpen(NGElevatorRuntime &e, int32_t floor_index, bool open) {
	if (e.elevator_flags & EF_MULTI_DOORS) {
		if (floor_index < 0 || floor_index >= NG_MAX_ELEVATOR_DOOR_FLOORS)
			return;
		NGElevatorDoor &d = e.multi_doors[floor_index];
		if (d.item_index >= 0)
			T4PlusActivateItem(d.item_index, !open);
		if (d.secondary_item_index >= 0)
			T4PlusActivateItem(d.secondary_item_index, !open);
	} else if (e.elevator_flags & EF_SINGLE_DOOR) {
		if (e.single_door.item_index >= 0)
			T4PlusActivateItem(e.single_door.item_index, !open);
		if (e.single_door.secondary_item_index >= 0)
			T4PlusActivateItem(e.single_door.secondary_item_index, !open);
	}
}

// Self-healing after a savegame restore: door open/closed state is fully
// re-derivable from (current_floor, state), so re-assert it idempotently
// every WAITING tick instead of persisting it. T4PlusActivateItem() is cheap
// and safe to call every frame on an already-active item (it just refreshes
// IFL_CODEBITS and returns).
static void NGElevatorReconcileDoors(NGElevatorRuntime &e) {
	if (!NGElevatorHasDoors(e))
		return;
	if (e.elevator_flags & EF_MULTI_DOORS) {
		for (int32_t f = 0; f < e.number_of_floors && f < NG_MAX_ELEVATOR_DOOR_FLOORS; f++) {
			NGElevatorSetDoorOpen(e, f, f == e.current_floor);
		}
	} else {
		NGElevatorSetDoorOpen(e, e.current_floor, true);
	}
}

static void NGElevatorArmSingleItem(int16_t item_index, int32_t delta, int32_t speed) {
	if (item_index < 0)
		return;
	// NGAddItemMoved() is what registers this item into the classic
	// moved-item position chunk (0x8006) - actions 30/31 call it for exactly
	// the same reason, and it's how the level's authored elevator item was
	// found to already be tracked there (unmoved) before this feature existed.
	NGAddItemMoved(item_index);
	NGSetItemVerticalMovementRemainingUnits(item_index, delta);
	NGSetItemVerticalMovementSpeed(item_index, (uint32_t)(delta >= 0 ? speed : -speed));
	// Always a single non-repeating leg: the engine's own RepeatUnits bounce
	// happens inside the same call that zeroes remaining, before this FSM
	// could react to arrival, so YO_YO/STOP_AND_GO bounce is driven by
	// re-arming a fresh leg from this FSM instead - see trng_elevator.h.
	NGSetItemVerticalMovementRepeatUnits(item_index, 0);
	NGSetItemMovementInProgressSound(item_index, -1);
	NGSetItemMovementFinishedSound(item_index, -1);
	NGSetItemMovementTriggerHeavyAtEnd(item_index, false);
	NGSetItemMovementTriggerNormalWhenMoving(item_index, false);
	NGSetItemMovementTriggerHeavyWhenMoving(item_index, false);
	// An elevator cage must ride PAST every intermediate floor to reach its
	// target - the vertical mover's floor-collision stop (added for MoveItem=
	// records, which are meant to land ON a floor) would otherwise strand a
	// multi-floor cage at the first sector boundary it crosses.
	NGSetItemMovementIgnoreFloorCollision(item_index, true);
}

static void NGElevatorArmMovement(NGElevatorRuntime &e) {
	ITEM_INFO *cage = T4PlusGetItemInfoForID(e.cage_item_index);
	if (!cage)
		return;

	int32_t target_y = NGElevatorFloorY(e, e.target_floor);
	// TRNG's EST_MOVIMENTO (1.3.0.7 / 89e32926 0x1009682d, Coyote Creek 2's build 0x10090445) tests "arrived" on
	// the cage's height BEFORE the frame's step - at or past the stop, the way it goes - and takes the whole speed
	// on every other frame. So the cage travels whole steps, the last one up to speed - 1 past the stop, and that
	// step is still a moving one (the crush test); the next frame takes it back onto the stop and arrives
	// (log 1164). The movers are armed for the whole steps; the way back is NGElevatorStepBack's.
	const int32_t direction = NGElevatorDirection(e);
	const int32_t way = direction * (target_y - cage->pos.y_pos);
	const int32_t steps = way > 0 && e.speed > 0 ? (way + e.speed - 1) / e.speed : 0;
	int32_t delta = direction * steps * e.speed;

	NGElevatorArmSingleItem(e.cage_item_index, delta, e.speed);
	for (int32_t i = 0; i < e.frame_item_count; i++) {
		NGElevatorArmSingleItem((int16_t)e.frame_item_index[i], delta, e.speed);
	}
	if (e.elevator_flags & EF_SINGLE_DOOR) {
		NGElevatorArmSingleItem(e.single_door.item_index, delta, e.speed);
		NGElevatorArmSingleItem(e.single_door.secondary_item_index, delta, e.speed);
	}

	ELEVATOR_DEBUG_LOG("arm: cage_item=%d floor %d -> %d, target_y=%d delta=%d speed=%d",
	                    e.cage_item_index, e.current_floor, e.target_floor, target_y, delta, e.speed);
}

// An elevator of one of the port's own saves that was under way: the item-movement chunk (0x8445) brings every move
// back at the speed of a click move, 32, unless it was a PARAM_MOVE_ITEM's - so until log 1053 a lift saved on its way
// went on two to ten times as fast. NGElevatorAfterRestore arms it again (log 1164).
void NGElevatorAfterRestore(int32_t index) {
	NGElevatorRuntime &e = ng_elevators[index];
	// The original takes the Soffitto its save holds, worked out one frame before
	// the save from where Lara stood then; this works it out from where she stands.
	NGElevatorUpdateSurface(e);
	if (const ITEM_INFO *cage = T4PlusGetItemInfoForID(e.cage_item_index))
		e.cage_y_before_step = cage->pos.y_pos;
	if (e.state != NG_ELEVATOR_MOVING)
		return;
	// TRNG goes on from the cage's height in whole steps; a save of a build before 1164 holds the rest of the way
	// to the stop exactly, so the way is armed again from where the cage is (log 1164) - which also gives back
	// the speed the item-movement chunk lost (log 1053).
	NGElevatorArmMovement(e);
}

static void NGElevatorFireStopsAtFloor(NGElevatorRuntime &e, int32_t floor_index) {
	if (ng_elevator_stopped_event_count < NG_MAX_ELEVATOR_FLOOR_EVENTS) {
		ng_elevator_stopped_events[ng_elevator_stopped_event_count].elevator_ngle_id = e.elevator_ngle_id;
		ng_elevator_stopped_events[ng_elevator_stopped_event_count].floor_index = floor_index;
		ng_elevator_stopped_event_count++;
	}
	ELEVATOR_DEBUG_LOG("elevator %u stopped at floor %d", e.elevator_ngle_id, floor_index);
}

static void NGElevatorFireStartsFromFloor(NGElevatorRuntime &e, int32_t floor_index) {
	if (ng_elevator_started_event_count < NG_MAX_ELEVATOR_FLOOR_EVENTS) {
		ng_elevator_started_events[ng_elevator_started_event_count].elevator_ngle_id = e.elevator_ngle_id;
		ng_elevator_started_events[ng_elevator_started_event_count].floor_index = floor_index;
		ng_elevator_started_event_count++;
	}
	ELEVATOR_DEBUG_LOG("elevator %u starts from floor %d", e.elevator_ngle_id, floor_index);
}

// EF_INNER_KEYPAD only: not floordata-driven at all (the manual is explicit
// that an elevator floor's dummy trigger leaves no room for a real switch
// trigger too), so Lara's proximity + ACTION press is polled directly here.
// Zero installed content exercises this path - implemented per the manual's
// description, not measured against a real level.
static void NGElevatorPollKeypad(NGElevatorRuntime &e) {
	if (!(e.elevator_flags & EF_INNER_KEYPAD) || e.keypad_item_index < 0)
		return;

	ITEM_INFO *keypad_item = T4PlusGetItemInfoForID(e.keypad_item_index);
	if (!keypad_item)
		return;

	if (!NGIsKeypadActive()) {
		if ((input & IN_ACTION) && ItemNearLara(&keypad_item->pos, HALF_BLOCK_SIZE)) {
			NGKeypadOpenForElevator(e.keypad_item_index, e.number_of_floors);
		}
		return;
	}

	int32_t selected = -1;
	if (NGKeypadConsumeElevatorSuccess(e.keypad_item_index, &selected)) {
		e.last_keypad_selected_floor = selected;
		ELEVATOR_DEBUG_LOG("elevator %u keypad selected floor %d", e.elevator_ngle_id, selected);
	}
}

void NGElevatorNoteCagesBeforeMovers() {
	for (int32_t i = 0; i < ng_elevator_count; i++) {
		NGElevatorRuntime &e = ng_elevators[i];
		const ITEM_INFO *cage = e.configured ? T4PlusGetItemInfoForID(e.cage_item_index) : NULL;
		if (cage)
			e.cage_y_before_step = cage->pos.y_pos;
	}
}

// TRNG's lift sounds (log 1158). InizializzaSuoni (1.3.0.7 0x100b10e3, the same in 89e32926; Coyote Creek 2's build
// 0x100842c9) sets them for each level: in a level with the global sound map (FLT_EXTRA_SOUND_TABLE, which the port
// keeps as is_using_global_sound_map - log 1139) 0x172 and 0x173, else the standard map's 309 (SFX_MAPPER_MOVE) and
// 64 (SFX_DOOR_GENERAL). A level without a sample for the number is silent, as on Windows.
static int32_t NGElevatorSound(bool stop) {
	const bool global_map = ng_level_info[gfCurrentLevel].is_using_global_sound_map;
	if (stop)
		return global_map ? 0x173 : SFX_DOOR_GENERAL;
	return global_map ? 0x172 : SFX_MAPPER_MOVE;
}

// For T4P_DEBUG_ELEVATOR: the voice a sound plays on, -1 for none (no sample in the level, out of range, or not started).
static int32_t NGElevatorSoundVoice(int32_t sfx) {
	if (!sound_active || !sample_lut || sfx < 0 || sfx >= sample_lut_size || sample_lut[sfx] < 0)
		return -1;
	for (int32_t i = 0; i < MAX_VOICES; i++) {
		if (LaSlot[i].nSampleInfo == sample_lut[sfx])
			return i;
	}
	return -1;
}

// TRNG's arriving frame (log 1164): IncY = the stop's height less the cage's, and the cage, its frame items and its
// one door move by it (AggiornaPosY - the item's height, then its room from 0x200 above) - back from where the last
// whole step left them, or by 0 when that step ended on the stop.
static void NGElevatorStepBack(NGElevatorRuntime &e, int32_t dy) {
	int32_t riders[2 + MAX_NG_ELEVATOR_FRAME_ITEMS + 1];
	int32_t count = 0;
	riders[count++] = e.cage_item_index;
	for (int32_t i = 0; i < e.frame_item_count; i++)
		riders[count++] = e.frame_item_index[i];
	if (e.elevator_flags & EF_SINGLE_DOOR) {
		riders[count++] = e.single_door.item_index;
		riders[count++] = e.single_door.secondary_item_index;
	}
	for (int32_t i = 0; i < count; i++) {
		if (riders[i] < 0 || !T4PlusGetItemInfoForID((int16_t)riders[i]))
			continue;
		NGSetItemVerticalMovementRemainingUnits(riders[i], 0);
		NGSetItemVerticalMovementSpeed(riders[i], 0);
		if (dy) {
			NGMoveItemVerticalByUnits((uint16_t)riders[i], dy);
			NGRehomeItem((int16_t)riders[i], -HALF_CLICK_SIZE);
		}
	}
}

// A crush stops the lift where it is (TRNG: Status = EST_ATTESA, the floor it left kept).
static void NGElevatorHaltForCrush(NGElevatorRuntime &e) {
	const int32_t riders[2] = { e.single_door.item_index, e.single_door.secondary_item_index };
	NGSetItemVerticalMovementRemainingUnits(e.cage_item_index, 0);
	NGSetItemVerticalMovementSpeed(e.cage_item_index, 0);
	for (int32_t i = 0; i < e.frame_item_count; i++) {
		NGSetItemVerticalMovementRemainingUnits(e.frame_item_index[i], 0);
		NGSetItemVerticalMovementSpeed(e.frame_item_index[i], 0);
	}
	if (e.elevator_flags & EF_SINGLE_DOOR) {
		for (int32_t r : riders) {
			if (r >= 0) {
				NGSetItemVerticalMovementRemainingUnits(r, 0);
				NGSetItemVerticalMovementSpeed(r, 0);
			}
		}
	}
	e.state = NG_ELEVATOR_WAITING;
	e.halted_by_crush = true;
}

// TRNG's EseguiAnimazione(n, 0, false) (1.3.0.7 0x100552ec): Lara's n-th animation, unless
// she plays it already or the level has none of that number; the goal state is left alone.
// The DLL sets her speed from the low word of the animation's velocity, which her own
// control overwrites later in the same frame; the port takes the whole speed.
static void NGElevatorForceLaraAnim(int32_t animation) {
	const int32_t anim = objects[LARA].anim_index + animation;
	if (lara_item->anim_number == anim)
		return;
	if (anim < 0 || anim >= num_anims || ((anims[anim].interpolation >> 8) & 0xff) == 0) {
		NGLog(NG_LOG_TYPE_ERROR, "Elevator: missing animation number %d for Lara", animation);
		return;
	}
	lara_item->frame_number = anims[anim].frame_base;
	lara_item->current_anim_state = anims[anim].current_anim_state;
	lara_item->speed = (int16_t)(anims[anim].velocity >> 16);
	lara_item->anim_number = (int16_t)anim;
}

// TRNG's lift crushes Lara: the moving branch of its cage control (Paolone's
// trng_elevator.cpp, EST_MOVIMENTO; 1.3.0.7 0x10096885..0x10096fc3, byte for byte the same
// in 89e32926 - Mists of Avalon, TRBiohazard - and in Coyote Creek 2's build at
// 0x1008ff2c..0x10090b7b). Every frame the cage moves but does not arrive. `cage_y_before`
// is where it stood before this frame's step, `step` the step (positive = down).
static void NGElevatorCrushLara(NGElevatorRuntime &e, ITEM_INFO *cage, int32_t cage_y_before, int32_t step) {
	if (!lara_item)
		return;
	const int32_t lara_y = lara_item->pos.y_pos;
	const int32_t floor_y = cage_y_before + 30;
	// "Inside": her feet between the cabin floor and seven clicks above it. TRNG moves
	// her with the cage then; the port's cabin floor carries her (logs 583, 1155).
	const bool inside = lara_y <= floor_y && lara_y > floor_y - 0x700;
	const bool over = OnTwoBlockPlatform(cage, lara_item->pos.x_pos, lara_item->pos.z_pos) != 0;

	// Her height by state (the DLL's table at 0x10097340 / 0x1009734c).
	bool crouching = false;
	int32_t height = 0x300;
	switch (lara_item->current_anim_state) {
		case AS_DUCK: case AS_DUCKROLL: case AS_ALL4S: case AS_CRAWL: case AS_ALL4TURNL:
		case AS_ALL4TURNR: case AS_CRAWLBACK: case AS_DUCKROTL: case AS_DUCKROTR:
			crouching = true;
			height = 0x150;
			break;
		case AS_CLIMBSTNC: case AS_CLIMBING: case AS_CLIMBLEFT: case AS_CLIMBEND:
		case AS_CLIMBRIGHT: case AS_CLIMBDOWN:
			height = 0x250;
			break;
	}

	if (lara.burn || inside || lara_item->hit_points <= 0)
		return;

	if (e.surface_gap == 0) {
		// The cabin floor is hers: a cage coming DOWN onto her, over its footprint, its
		// underside a click below the cabin floor, her head at or above it.
		if (step < 0 || !over)
			return;
		const int32_t underside = cage->pos.y_pos + 0x100;
		if (lara_y - height > underside)
			return;
		if (lara_item->floor <= lara_y) {
			// On the floor: killed, and the lift stops.
			NGElevatorHaltForCrush(e);
			NGAddOwnBloodEffect(lara.item_number, 8, 0, -80, 0, 60, 1, 29);
			NGElevatorForceLaraAnim(LARA_ANIM_RBALL_DEATH);
			lara_item->hit_points = 0;
			ELEVATOR_DEBUG_LOG("elevator %u (item %d): crushed Lara under the cabin (lara y %d, cage y %d)",
			                    e.elevator_ngle_id, e.cage_item_index, lara_y, cage->pos.y_pos);
		} else {
			// In the air or hanging: let go, pushed a click down, and falling.
			input &= ~IN_ACTION;
			NGAddOwnBloodEffect(lara.item_number, 8, 0, -80, 0, 90, 1, 29);
			SoundEffect(NGCustSfx(NG_TS_ELEVATOR_SQUASHED_LARA), NULL, SFX_ALWAYS);
			lara_item->pos.y_pos += 0x100;
			if (!lara_item->fallspeed)
				lara_item->fallspeed = (int16_t)(step * 2);
			NGElevatorForceLaraAnim(103);
			ELEVATOR_DEBUG_LOG("elevator %u (item %d): pushed Lara down under the cabin (lara y %d, cage y %d)",
			                    e.elevator_ngle_id, e.cage_item_index, lara_y, cage->pos.y_pos);
		}
		return;
	}

	// The roof is hers: a cage going up (or standing), over its footprint.
	if (step > 0 || !over)
		return;
	const int32_t dif = (floor_y - 0x800) - lara_y;
	if (dif >= -0x100 && dif < 0x1a0 && lara.gun_status == LG_HANDS_BUSY && !crouching) {
		NGElevatorForceLaraAnim(103);   // made to let go of what she holds
		ELEVATOR_DEBUG_LOG("elevator %u (item %d): the roof made Lara let go (dif %d, lara y %d, cage y %d)",
		                    e.elevator_ngle_id, e.cage_item_index, dif, lara_y, cage->pos.y_pos);
	}
	if (lara_item->room_number != e.top_room)
		return;
	if (dif < 0 || dif >= 0x40)
		return;
	if (lara.gun_status == LG_HANDS_BUSY && !crouching && dif < 0x20) {
		// Made to drop, both feet bleeding (joints 6 and 3).
		NGElevatorForceLaraAnim(98);
		NGAddOwnBloodEffect(lara.item_number, 6, 0, 0, -30, 90, 1, 29);
		NGAddOwnBloodEffect(lara.item_number, 3, 0, 0, -30, 90, 1, 29);
		// TRNG's EseguiAnimazione leaves her hands busy, so on Windows this runs again on
		// every frame of the ride (anim 98 forced each frame keeps the idle rule from freeing
		// them): a blood fountain and TRNG's 100-entry action table overflowing. Corrected
		// (the port's ruling, log 1171): her hands are freed as a stock drop from a hang
		// frees them (LaraHangTest), so it happens once.
		lara.gun_status = LG_NO_ARMS;
		ELEVATOR_DEBUG_LOG("elevator %u (item %d): the roof under her feet in the top room - dropped, feet bleeding (dif %d, lara y %d, cage y %d)",
		                    e.elevator_ngle_id, e.cage_item_index, dif, lara_y, cage->pos.y_pos);
	}
	// Standing on the roof in the shaft's top room: squashed against its ceiling.
	int16_t room_number = lara_item->room_number;
	FLOOR_INFO *floor = GetFloor(lara_item->pos.x_pos, lara_y, lara_item->pos.z_pos, &room_number);
	const int32_t ceiling = GetCeiling(floor, lara_item->pos.x_pos, lara_y, lara_item->pos.z_pos);
	if (lara_y - ceiling <= height - 0x50) {
		NGAddOwnBloodEffect(lara.item_number, 8, 0, -80, -40, 60, 1, 29);
		NGElevatorHaltForCrush(e);
		NGElevatorForceLaraAnim(LARA_ANIM_RBALL_DEATH);
		lara_item->hit_points = 0;
		ELEVATOR_DEBUG_LOG("elevator %u (item %d): crushed Lara on the roof (lara y %d, ceiling %d, cage y %d)",
		                    e.elevator_ngle_id, e.cage_item_index, lara_y, ceiling, cage->pos.y_pos);
	}
}

// T4P_DEBUG_ELEVATOR_CALL="<GlobalCounter>:<cage item>:<floor, from 0>" - calls a lift once, as action 27 (a switch's
// "move elevator to floor") does (log 1158).
static void NGElevatorDebugCall() {
	static int32_t pending = -1;   // -1 not read yet
	static int32_t at = 0, item = -1, floor = 0;
	if (pending < 0) {
		const char *spec = T4P_GETENV("T4P_DEBUG_ELEVATOR_CALL");
		pending = (spec && sscanf(spec, "%d:%d:%d", &at, &item, &floor) == 3) ? 1 : 0;
	}
	if (pending == 1 && (int32_t)GlobalCounter >= at) {
		pending = 0;
		fprintf(stderr, "T4P_DEBUG_ELEVATOR_CALL: gc %d: cage item %d to floor %d\n", (int32_t)GlobalCounter, item, floor);
		NGElevatorRequestFloor((int16_t)item, floor);
	}
}

void NGUpdateAllElevators() {
	NGElevatorDebugCall();
	for (int32_t i = 0; i < ng_elevator_count; i++) {
		NGElevatorRuntime &e = ng_elevators[i];
		if (!e.configured)
			continue;

		ITEM_INFO *cage = T4PlusGetItemInfoForID(e.cage_item_index);
		if (!cage)
			continue;
		const int32_t cage_y_before = e.cage_y_before_step;
		const int32_t gap_before = e.surface_gap;
		NGElevatorUpdateSurface(e, cage_y_before);
		if (gap_before != e.surface_gap) {
			ELEVATOR_DEBUG_LOG("elevator %u (item %d): surface %s (lara y %d, cage y %d)", e.elevator_ngle_id,
			                    e.cage_item_index, e.surface_gap ? "ROOF" : "cabin floor",
			                    lara_item ? lara_item->pos.y_pos : 0, cage->pos.y_pos);
		}
		int32_t state_before = e.state;

		switch (e.state) {
			case NG_ELEVATOR_WAITING: {
				NGElevatorReconcileDoors(e);
				NGElevatorPollKeypad(e);

				if (e.halted_by_crush) {
					// TRNG's EST_ATTESA: only a call moves it now.
				} else if (e.elevator_flags & EF_MODE_YO_YO) {
					int32_t next = e.current_floor + e.bounce_direction;
					if (next < 0 || next >= e.number_of_floors) {
						e.bounce_direction = -e.bounce_direction;
						next = e.current_floor + e.bounce_direction;
					}
					e.target_floor = next;
					e.state = NG_ELEVATOR_WAIT_LARA_ALIGNMENT;
				} else if (e.elevator_flags & EF_MODE_STOP_AND_GO) {
					if (e.wait_timer > 0) {
						e.wait_timer--;
					} else {
						int32_t next = e.current_floor + e.bounce_direction;
						if (next < 0 || next >= e.number_of_floors) {
							e.bounce_direction = -e.bounce_direction;
							next = e.current_floor + e.bounce_direction;
						}
						e.target_floor = next;
						e.state = NG_ELEVATOR_WAIT_LARA_ALIGNMENT;
					}
				}
				break;
			}

			// Inferred pass-throughs (no confirmed real duration for the
			// non-auto-cycling request path) - one-line to extend with a
			// real delay/animation gate if testing shows otherwise.
			case NG_ELEVATOR_WAIT_LARA_ALIGNMENT:
				e.state = NG_ELEVATOR_WAIT_KEYPAD_INPUT;
				break;
			case NG_ELEVATOR_WAIT_KEYPAD_INPUT:
				e.state = NG_ELEVATOR_WAIT_DELAY;
				break;

			case NG_ELEVATOR_WAIT_DELAY:
				if (e.wait_timer > 0) {
					e.wait_timer--;
					break;
				}
				e.state = NGElevatorHasDoors(e) ? NG_ELEVATOR_CLOSE_AND_GO : NG_ELEVATOR_STARTING_MOVEMENT;
				break;

			case NG_ELEVATOR_CLOSE_AND_GO:
				NGElevatorSetDoorOpen(e, e.current_floor, false);
				NGElevatorFireStartsFromFloor(e, e.current_floor);
				e.state = NG_ELEVATOR_STARTING_MOVEMENT;
				break;

			case NG_ELEVATOR_STARTING_MOVEMENT:
				if (!NGElevatorHasDoors(e)) {
					// No-door elevators skip CLOSE_AND_GO entirely, so fire
					// the departure event here instead.
					NGElevatorFireStartsFromFloor(e, e.current_floor);
				}
				NGElevatorArmMovement(e);
				e.state = NG_ELEVATOR_MOVING;
				// TRNG's InitMovimentoAscensore: the cage's fall speed is the step (only the save shows it, log
				// 1164), and the running sound at the cage, land and water (log 1158).
				cage->fallspeed = (int16_t)(NGElevatorDirection(e) * e.speed);
				SoundEffect(NGElevatorSound(false), &cage->pos, SFX_ALWAYS);
				ELEVATOR_DEBUG_LOG("elevator %u (item %d): running sound %d started, voice %d", e.elevator_ngle_id,
				                    e.cage_item_index, NGElevatorSound(false), NGElevatorSoundVoice(NGElevatorSound(false)));
				break;

			case NG_ELEVATOR_MOVING: {
				// TRNG's test, on the height before this frame's step (log 1164; NGElevatorArmMovement).
				const int32_t direction = NGElevatorDirection(e);
				const int32_t stop_y = NGElevatorFloorY(e, e.target_floor);
				const bool arrived = direction > 0 ? cage_y_before >= stop_y : cage_y_before <= stop_y;
				if (!arrived) {
					// Under way - also on the step that reaches or passes the stop: the cage's fall speed is
					// the step (TRNG's SpeedV = LastIncy), the running sound again (a looped one lasts only as
					// long as it is played every frame - a crush that stops the lift lets it end), then TRNG's
					// crush test (log 1157).
					cage->fallspeed = (int16_t)(direction * e.speed);
					SoundEffect(NGElevatorSound(false), &cage->pos, SFX_ALWAYS);
					NGElevatorCrushLara(e, cage, cage_y_before, cage->pos.y_pos - cage_y_before);
				} else {
					// Arriving: back onto the stop, from up to a step past it (log 1164), the fall speed 0.
					const int32_t back = stop_y - cage->pos.y_pos;
					NGElevatorStepBack(e, back);
					cage->fallspeed = 0;
					if (back)
						ELEVATOR_DEBUG_LOG("elevator %u (item %d): back %d onto the stop at %d", e.elevator_ngle_id,
						                    e.cage_item_index, back, stop_y);
					// Arrived: the running sound stopped, and a lift without doors plays the stopping sound
					// (TRNG's arrival branch; log 1158).
					const int32_t stopped_voice = NGStopSoundEffect(NGElevatorSound(false));
					if (!NGElevatorHasDoors(e))
						SoundEffect(NGElevatorSound(true), &cage->pos, SFX_DEFAULT);
					ELEVATOR_DEBUG_LOG("elevator %u (item %d): running sound %d stopped on voice %d; stopping sound %d, voice %d",
					                    e.elevator_ngle_id, e.cage_item_index, NGElevatorSound(false), stopped_voice,
					                    NGElevatorSound(true), NGElevatorHasDoors(e) ? -1 : NGElevatorSoundVoice(NGElevatorSound(true)));
					e.current_floor = e.target_floor;
					NGElevatorFireStopsAtFloor(e, e.current_floor);

					if (e.elevator_flags & EF_MODE_YO_YO) {
						// No doors, no stop - continuous back-and-forth.
						e.bounce_direction = -e.bounce_direction;
						e.target_floor = e.current_floor + e.bounce_direction;
						e.state = NG_ELEVATOR_STARTING_MOVEMENT;
					} else if (NGElevatorHasDoors(e)) {
						e.state = NG_ELEVATOR_OPEN_AND_STOP;
					} else {
						// No doors: OPEN_AND_STOP is skipped, so the
						// STOP_AND_GO dwell (manual: 2 s without doors)
						// must be armed here or the cage leaves again
						// after the pass-through states - 6 frames (583).
						if (e.elevator_flags & EF_MODE_STOP_AND_GO)
							e.wait_timer = NGElevatorDwellFrames(e);
						e.state = NG_ELEVATOR_WAITING;
					}
				}
				break;
			}

			case NG_ELEVATOR_OPEN_AND_STOP:
				NGElevatorSetDoorOpen(e, e.current_floor, true);
				if (e.elevator_flags & EF_MODE_STOP_AND_GO) {
					e.wait_timer = NGElevatorDwellFrames(e);
				}
				e.state = NG_ELEVATOR_WAITING;
				break;
		}

		if (state_before != e.state) {
			ELEVATOR_DEBUG_LOG("elevator %u (item %d): state %d -> %d, floor %d -> %d",
			                    e.elevator_ngle_id, e.cage_item_index, state_before, e.state,
			                    e.current_floor, e.target_floor);
		}
	}
}

// -----------------------------------------------------------------------
// Action 27/28 entry points

void NGElevatorRequestFloor(int16_t cage_item_index, int32_t floor_index_0based) {
	for (int32_t i = 0; i < ng_elevator_count; i++) {
		NGElevatorRuntime &e = ng_elevators[i];
		if (!e.configured || e.cage_item_index != cage_item_index)
			continue;

		if (e.state != NG_ELEVATOR_WAITING) {
			ELEVATOR_DEBUG_LOG("elevator %u: ignoring floor request %d (busy, state=%d)",
			                    e.elevator_ngle_id, floor_index_0based, e.state);
			return;
		}
		if (floor_index_0based < 0 || floor_index_0based >= e.number_of_floors) {
			NGLog(NG_LOG_TYPE_ERROR, "NGElevatorRequestFloor: floor %d out of range (elevator %u has %d floors)",
			      floor_index_0based, e.elevator_ngle_id, e.number_of_floors);
			return;
		}
		if (floor_index_0based == e.current_floor) {
			ELEVATOR_DEBUG_LOG("elevator %u: already at floor %d, no-op", e.elevator_ngle_id, floor_index_0based);
			return;
		}

		e.target_floor = floor_index_0based;
		e.state = NG_ELEVATOR_WAIT_LARA_ALIGNMENT;
		e.halted_by_crush = false;
		ELEVATOR_DEBUG_LOG("elevator %u (item %d): requested floor %d", e.elevator_ngle_id, cage_item_index, floor_index_0based);
		return;
	}
	ELEVATOR_DEBUG_LOG("NGElevatorRequestFloor: item %d is not a configured elevator cage", cage_item_index);
}

void NGElevatorRequestKeypadFloor(int16_t cage_item_index) {
	for (int32_t i = 0; i < ng_elevator_count; i++) {
		NGElevatorRuntime &e = ng_elevators[i];
		if (!e.configured || e.cage_item_index != cage_item_index)
			continue;

		if (e.last_keypad_selected_floor < 0) {
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGElevatorRequestKeypadFloor: elevator %u has no prior keypad selection", e.elevator_ngle_id);
			return;
		}
		NGElevatorRequestFloor(cage_item_index, e.last_keypad_selected_floor);
		return;
	}
}

// -----------------------------------------------------------------------
// TRNG's own chunk 0x8012 (log 1053): per Elevator= command of the level, in the
// script's order, StrElevator as it lies in memory (Paolone's structures.h, packed;
// 0xa0 bytes in every shipped build - 1.3.0.7 0x103caac1, its Soffitto read at +0x0b):
//
//   +0x00 i32 the step of a move (positive = down)   +0x04 i32 the height it goes to
//   +0x08 u8 status   +0x09 u8 floor now   +0x0a u8 floor it goes to   +0x0b i32 the
//   Soffitto, 0 or 0x800 (worked out anew each frame; written as 0 here - the original
//   works it out again in the first frame after a load; taken from a Windows save, log 1155)
//   +0x0f u8 the status after a delay
//   +0x10 u8 frames of the delay   +0x11 i16 the last step   +0x13 u8 -
//   +0x14 i32 the first floor's height   +0x18 i32[30] the frame items' heights
//   +0x90 i32 the cage's height   +0x94 12 bytes no longer used
//
// The Windows original puts every height back from it when it loads a savegame or comes
// back to a hub level - and takes whatever the record holds when the save has no such
// chunk: zero, so until log 1053 a save of the port's own put the cage of every
// lift at the height 0 there.
// -----------------------------------------------------------------------

enum { TRNG_EST_WAITING = 0, TRNG_EST_KEYPAD, TRNG_EST_LARA_ALIGNS, TRNG_EST_DELAY, TRNG_EST_MOVING,
       TRNG_EST_START, TRNG_EST_OPEN_AND_STOP, TRNG_EST_CLOSE_AND_GO, TRNG_EST_STOPPED };

// TRNG's loop over the frame items has no bound: a 31st lies where the cage's height is
// (and is what the original loads the cage at), the next three in the 12 bytes behind.
// Challenge of the Highpriest's sphinx lift has 33; its 31st is at the cage's own height.
// The cage's height is written here - it is put there last.
#define NG_ELEVATOR_TRNG_FRAMES 34

static void NGElevatorPut32(uint8_t *at, int32_t value) {
	for (int32_t i = 0; i < 4; i++)
		at[i] = (uint8_t)((uint32_t)value >> (8 * i));
}

static int32_t NGElevatorGet32(const uint8_t *at) {
	return (int32_t)((uint32_t)at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 | (uint32_t)at[3] << 24);
}

// The floor an elevator of YO_YO or STOP_AND_GO goes to next.
static int32_t NGElevatorNextFloor(const NGElevatorRuntime &e) {
	const int32_t next = e.current_floor + e.bounce_direction;
	return (next < 0 || next >= e.number_of_floors) ? e.current_floor - e.bounce_direction : next;
}

void NGElevatorFillTrngRecord(int32_t index, uint8_t out[NG_ELEVATOR_TRNG_RECORD_BYTES]) {
	const NGElevatorRuntime &e = ng_elevators[index];
	memset(out, 0, NG_ELEVATOR_TRNG_RECORD_BYTES);
	uint8_t status = TRNG_EST_WAITING, after_delay = 0, delay = 0;
	int32_t target = e.target_floor;
	const bool automatic = (e.elevator_flags & (EF_MODE_YO_YO | EF_MODE_STOP_AND_GO)) != 0;
	const uint8_t leave = NGElevatorHasDoors(e) ? TRNG_EST_CLOSE_AND_GO : TRNG_EST_START;
	switch (e.state) {
		case NG_ELEVATOR_WAITING:
			if (!automatic) {
				target = e.current_floor;
				break;
			}
			target = NGElevatorNextFloor(e);
			status = leave;
			if ((e.elevator_flags & EF_MODE_STOP_AND_GO) && e.wait_timer > 0) {
				status = TRNG_EST_DELAY;
				delay = (uint8_t)(e.wait_timer > 255 ? 255 : e.wait_timer);
				after_delay = leave;
			}
			break;
		case NG_ELEVATOR_STARTING_MOVEMENT:
			status = TRNG_EST_START;
			break;
		case NG_ELEVATOR_MOVING:
			status = TRNG_EST_MOVING;
			break;
		case NG_ELEVATOR_OPEN_AND_STOP:
			status = TRNG_EST_OPEN_AND_STOP;
			break;
		default:   // a call taken, the doors closing
			status = leave;
			break;
	}
	// Its way: down is the positive step.
	int32_t step = target < e.current_floor ? e.speed : -e.speed;
	if (target == e.current_floor)
		step = e.bounce_direction > 0 ? -e.speed : e.speed;
	NGElevatorPut32(out + 0x00, status == TRNG_EST_MOVING ? step : 0);
	NGElevatorPut32(out + 0x04, NGElevatorFloorY(e, target));
	out[0x08] = status;
	out[0x09] = (uint8_t)e.current_floor;
	out[0x0a] = (uint8_t)target;
	out[0x0f] = after_delay;
	out[0x10] = delay;
	out[0x11] = (uint8_t)((uint16_t)step & 0xff);
	out[0x12] = (uint8_t)((uint16_t)step >> 8);
	NGElevatorPut32(out + 0x14, e.base_y);
	for (int32_t i = 0; i < e.frame_item_count && i < NG_ELEVATOR_TRNG_FRAMES; i++) {
		const ITEM_INFO *frame = T4PlusGetItemInfoForID(e.frame_item_index[i]);
		NGElevatorPut32(out + 0x18 + 4 * i, frame ? frame->pos.y_pos : 0);
	}
	const ITEM_INFO *cage = T4PlusGetItemInfoForID(e.cage_item_index);
	NGElevatorPut32(out + 0x90, cage ? cage->pos.y_pos : e.base_y);
}

// A save the Windows original wrote.
void NGElevatorTakeTrngRecord(int32_t index, const uint8_t in[NG_ELEVATOR_TRNG_RECORD_BYTES]) {
	if (index < 0 || index >= ng_elevator_count)
		return;
	NGElevatorRuntime &e = ng_elevators[index];
	ITEM_INFO *cage = T4PlusGetItemInfoForID(e.cage_item_index);
	if (!cage || in[0x09] >= e.number_of_floors || in[0x0a] >= e.number_of_floors)
		return;
	e.base_y = NGElevatorGet32(in + 0x14);
	cage->pos.y_pos = NGElevatorGet32(in + 0x90);
	e.cage_y_before_step = cage->pos.y_pos;
	ITEM_INFO *door = (e.elevator_flags & EF_SINGLE_DOOR) ? T4PlusGetItemInfoForID(e.single_door.item_index) : NULL;
	if (door)
		door->pos.y_pos = cage->pos.y_pos;
	for (int32_t i = 0; i < e.frame_item_count && i < NG_ELEVATOR_TRNG_FRAMES; i++) {
		ITEM_INFO *frame = T4PlusGetItemInfoForID(e.frame_item_index[i]);
		if (frame)
			frame->pos.y_pos = NGElevatorGet32(in + 0x18 + 4 * i);
	}
	e.current_floor = in[0x09];
	e.target_floor = in[0x0a];
	const int32_t gap = NGElevatorGet32(in + 0x0b);   // the original's Soffitto, as it loads it
	if (gap == 0 || gap == NG_ELEVATOR_CAGE_ROOF_HEIGHT)
		e.surface_gap = gap;
	else
		NGElevatorUpdateSurface(e);
	const int16_t last_step = (int16_t)(uint16_t)(in[0x11] | in[0x12] << 8);
	if (last_step)
		e.bounce_direction = last_step > 0 ? -1 : 1;
	e.wait_timer = 0;
	e.state = NG_ELEVATOR_WAITING;
	const uint8_t status = in[0x08] == TRNG_EST_DELAY && in[0x0f] != TRNG_EST_CLOSE_AND_GO ? in[0x0f] : in[0x08];
	switch (status) {
		case TRNG_EST_DELAY:
			e.wait_timer = in[0x10];
			break;
		case TRNG_EST_MOVING:
			NGElevatorArmMovement(e);
			e.state = NG_ELEVATOR_MOVING;
			break;
		case TRNG_EST_START:
			e.state = NG_ELEVATOR_STARTING_MOVEMENT;
			break;
		case TRNG_EST_OPEN_AND_STOP:
			e.state = NG_ELEVATOR_OPEN_AND_STOP;
			break;
		case TRNG_EST_CLOSE_AND_GO:
			if (e.target_floor != e.current_floor)
				e.state = NG_ELEVATOR_CLOSE_AND_GO;
			break;
	}
	ELEVATOR_DEBUG_LOG("elevator %u out of a Windows save: status %u, floor %d -> %d, cage at %d (first floor %d)",
	                    e.elevator_ngle_id, in[0x08], e.current_floor, e.target_floor, cage->pos.y_pos, e.base_y);
}

// Whether an elevator under way carries this item (its cage, a frame item, its one door).
bool NGElevatorMovesItem(int16_t item_number) {
	for (int32_t i = 0; i < ng_elevator_count; i++) {
		const NGElevatorRuntime &e = ng_elevators[i];
		if (!e.configured || e.state != NG_ELEVATOR_MOVING)
			continue;
		if (item_number == e.cage_item_index)
			return true;
		if ((e.elevator_flags & EF_SINGLE_DOOR) &&
		        (item_number == e.single_door.item_index || item_number == e.single_door.secondary_item_index))
			return true;
		for (int32_t f = 0; f < e.frame_item_count; f++) {
			if (item_number == e.frame_item_index[f])
				return true;
		}
	}
	return false;
}

// -----------------------------------------------------------------------
// GT event-list plumbing

void NGElevatorClearEvents() {
	ng_elevator_stopped_event_count = 0;
	ng_elevator_started_event_count = 0;
}

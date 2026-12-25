#pragma once

#include <cstdint>

#include "trng_script_parser.h" // NG_ELEVATOR, EF_*, MAX_NG_ELEVATOR_FRAME_ITEMS

// TRNG NGLE "Elevator=" feature (script block type 0x0c) — a multi-floor
// scripted lift, distinct from the vanilla TWOBLOCK_PLATFORM object it's
// usually authored on top of. See NG_ELEVATOR (trng_script_parser.h) for the
// compiled record layout; this header is the runtime side: NGLE-id
// resolution, the 8-state machine, the cage-slot control override, floordata
// actions 27/28, GT_ELEVATOR_STARTS_FROM_FLOOR/STOPS_AT_FLOOR, and savegame
// chunk 0x8456.
//
// Real-content coverage (confirmed 2026-08-23 against the 3 installed games
// that declare Elevator= records): TRBiohazard (Level2.tr4, level32.tr4) and
// TheTeam-CoyoteCreek2 exercise the plain switch-triggered, no-door, 2-floor
// case via floordata action 27 only. Titak-MistsOfAvalon-final additionally
// exercises EF_MODE_STOP_AND_GO. Doors (EF_MULTI_DOORS/EF_SINGLE_DOOR/
// EF_DOUBLE_DOOR), EF_INNER_KEYPAD, EF_MODE_YO_YO, action 28, and both
// GT_ELEVATOR_* triggers have ZERO installed-content coverage — implemented
// from the manual and DLL disassembly, flagged inline where inferred.

enum NGElevatorState {
	NG_ELEVATOR_WAITING = 0,             // idle; doors open (if any) at current_floor
	NG_ELEVATOR_WAIT_LARA_ALIGNMENT = 1, // request accepted, aligning (inferred pass-through)
	NG_ELEVATOR_WAIT_KEYPAD_INPUT = 2,   // request accepted, holding (inferred pass-through)
	NG_ELEVATOR_WAIT_DELAY = 3,          // wait_timer counts down (STOP_AND_GO dwell only)
	NG_ELEVATOR_CLOSE_AND_GO = 4,        // closing the departure floor's door(s)
	NG_ELEVATOR_STARTING_MOVEMENT = 5,   // arming the shared vertical-movement engine
	NG_ELEVATOR_MOVING = 6,              // per-frame Y interpolation toward target_floor
	NG_ELEVATOR_OPEN_AND_STOP = 7,       // arrived; opening the arrival floor's door(s)
};

#define NG_MAX_ELEVATOR_DOOR_FLOORS 10    // manual: "maximum number of floors is 10" (line 24983)

struct NGElevatorDoor {
	int16_t item_index = -1;             // resolved item index, -1 = not found/not configured
	int16_t secondary_item_index = -1;   // EF_DOUBLE_DOOR sibling (main door's NGLE id + 1)
};

struct NGElevatorRuntime {
	bool configured = false;
	uint16_t elevator_ngle_id = 0xffff;
	int16_t cage_item_index = -1;
	int16_t keypad_item_index = -1;        // EF_INNER_KEYPAD only, -1 = none
	uint16_t elevator_flags = 0;           // EF_ bits, see trng_script_parser.h
	int32_t number_of_floors = 0;          // forced to 2 under EF_MODE_YO_YO
	int32_t click_floor_distance_units = 0; // ClickFloorDistance << 8
	int32_t speed = 20;                    // resolved (0xffff -> 20, manual line 24941)
	int32_t frame_item_index[MAX_NG_ELEVATOR_FRAME_ITEMS] = {};
	int32_t frame_item_count = 0;

	// EF_MULTI_DOORS: stationary, one per floor, auto-discovered. EF_SINGLE_DOOR:
	// one door that moves with the cage (armed like a frame item), only
	// single_door is used. Mutually exclusive per the manual.
	NGElevatorDoor multi_doors[NG_MAX_ELEVATOR_DOOR_FLOORS];
	NGElevatorDoor single_door;

	int32_t base_y = 0;    // floor-0 Y; the cage's own .tr4-authored position,
	                        // re-captured fresh every level entry (manual: the
	                        // elevator MUST be placed at the first floor)

	// Mutable, persisted in savegame chunk 0x8456.
	int32_t state = NG_ELEVATOR_WAITING;
	int32_t current_floor = 0;              // 0-based
	int32_t target_floor = 0;               // 0-based
	int32_t wait_timer = 0;                 // STOP_AND_GO dwell countdown, in frames
	int32_t bounce_direction = 1;           // +1/-1, YO_YO and STOP_AND_GO auto-cycling
	int32_t last_keypad_selected_floor = -1; // 0-based, -1 = none (action 28's source)

	// TRNG's Soffitto (StrElevator +0x0b): 0 or NG_ELEVATOR_CAGE_ROOF_HEIGHT,
	// chosen each frame by NGElevatorUpdateSurface (log 1155). Not in the
	// port's chunk 0x8456: a restore works it out again from Lara.
	int32_t surface_gap = 0;

	// Not saved (log 1157). The cage's height before this frame's step, noted by
	// NGElevatorNoteCagesBeforeMovers: TRNG's cage control reads the cage before it
	// moves it. TRNG's MaxRoom (StrScriptElevator +0x204): the room one floor's distance
	// above the top floor - the shaft's top, where a cage going up squashes Lara on its
	// roof. A crush stops the lift where it is, and it then waits for a call (TRNG's
	// EST_ATTESA), without the YO_YO / STOP_AND_GO round.
	int32_t cage_y_before_step = 0;
	int16_t top_room = -1;
	bool halted_by_crush = false;
};

extern NGElevatorRuntime ng_elevators[MAX_NG_ELEVATORS];
extern int32_t ng_elevator_count;

// Level setup: resolve every parsed record's NGLE ids to item indices (via
// the same ng_script_id_table every other NG feature uses), auto-discover
// doors, force EF_MODE_YO_YO's floor count to 2, capture base_y fresh, and
// install the cage-slot control-override trampoline for every distinct
// object slot a resolved elevator cage actually uses this level (NOT
// hard-coded to TWOBLOCK_PLATFORM - the manual never ties Elevator= to a
// specific slot). Called from NGLevelSetup() (trng.cpp), which always runs
// before sgRestoreGame() - so base_y is correct even on a savegame load.
extern void NGElevatorSetupLevel();

// Is this item a resolved elevator cage this level?
extern bool NGElevatorItemIsCage(int16_t item_number);

// The cabin's walkable ROOF, in units above the cage's origin. TRNG's own
// platform-surface helper (DLL 0x1005ab2d: for a TWOBLOCK_PLATFORM in a level
// with elevators, "surface = y - 0x800 for anything more than 0x400 above
// the origin, else y") uses exactly this, and ng2.wad's cabin mesh puts its
// full-width roof faces at y = -2048 (the -2288 extreme is a light fixture).
#define NG_ELEVATOR_CAGE_ROOF_HEIGHT 2048

// How far above the cage's origin its floor and ceiling callbacks put its
// surface this frame: 0 (the cabin floor) or NG_ELEVATOR_CAGE_ROOF_HEIGHT (the
// roof); 0 for an item that is no cage. TRNG's GapSoffittoY (log 1155): the
// cage's control chooses it once a frame from LARA's height, and every probe
// of that cage - hers, a creature's, the camera's - gets that surface.
extern int32_t NGElevatorCageSurfaceGap(int16_t item_number);

// Central per-frame tick: drives every elevator's 8-state machine and, while
// MOVING, arms the cage + frame items + (EF_SINGLE_DOOR) the door through the
// shared NGSetItemVerticalMovement* engine (trng_extra_state.h) - this is
// what gets the in-flight interpolation persisted via the EXISTING savegame
// chunk 0x8445 for free. MUST be unconditional (not gated on any item's
// active-list membership): frame items, doors and the keypad item are
// ordinary placed items with no guarantee of being on the active-items list,
// so a per-item .control tick cannot reliably drive them. Call from
// control.cpp immediately after the real NGUpdateAllItems()/
// NGUpdateAllStatics() pair. Arrival is TRNG's test on the cage's height
// before the frame's step (log 1164): the movers travel whole steps, the last
// one past the stop, and the arriving frame steps back onto it.
extern void NGUpdateAllElevators();
// Right before the movers step (control.cpp): note each cage's height (log 1157).
extern void NGElevatorNoteCagesBeforeMovers();

// Floordata action 27/28 handlers (see trng_action.cpp's MOVE_ELEVATOR_TO_FLOOR /
// MOVE_ELEVATOR_TO_KEYPAD_FLOOR cases). cage_item_index arrives already a
// resolved raw item index (confirmed: floordata TO_ACTION entries carry a
// raw item index, not an NGLE id - see trng_action.cpp's dispatch path).
// floor_index_0based follows action 27/28's own 0-based convention (E used
// directly as the floor index, confirmed against Level2.tr4's real switches).
// Policy: a request is ignored unless the elevator is currently WAITING.
extern void NGElevatorRequestFloor(int16_t cage_item_index, int32_t floor_index_0based);
extern void NGElevatorRequestKeypadFloor(int16_t cage_item_index);

// GT_ELEVATOR_STOPS_AT_FLOOR (0x1c) / GT_ELEVATOR_STARTS_FROM_FLOOR (0x1d)
// one-frame event lists, mirroring trng_keypad.h's ng_keypad_shown_event_item
// pattern. Consumed by trng_globaltrigger.cpp; the manual's packed Parameter
// format is (FloorNumber[1-based] * 4096) + ElevatorIndex (manual line
// 16379) - convert to/from 0-based only at that boundary, not here.
struct NGElevatorFloorEvent {
	int32_t elevator_ngle_id;
	int32_t floor_index; // 0-based
};
#define NG_MAX_ELEVATOR_FLOOR_EVENTS 8
extern NGElevatorFloorEvent ng_elevator_stopped_events[NG_MAX_ELEVATOR_FLOOR_EVENTS];
extern int32_t ng_elevator_stopped_event_count;
extern NGElevatorFloorEvent ng_elevator_started_events[NG_MAX_ELEVATOR_FLOOR_EVENTS];
extern int32_t ng_elevator_started_event_count;
// Called from NGFrameFinish, right after NGProcessGlobalTriggers - mirrors
// NGKeypadClearEvents()'s placement (trng.cpp).
extern void NGElevatorClearEvents();

// Savegame chunk 0x8456: both the writer (NGWriteElevatorState) and the
// read-side case live directly in trng_savegame.cpp, matching every other
// T4Plus-private chunk's style (ng_savegame_buffer is that file's own array,
// not exposed via a header).

// TRNG's record of an elevator, chunk 0x8012 (log 1053; trng_elevator.cpp has its fields).
#define NG_ELEVATOR_TRNG_RECORD_BYTES 0xa0
extern void NGElevatorFillTrngRecord(int32_t index, uint8_t out[NG_ELEVATOR_TRNG_RECORD_BYTES]);
extern void NGElevatorTakeTrngRecord(int32_t index, const uint8_t in[NG_ELEVATOR_TRNG_RECORD_BYTES]);
extern bool NGElevatorMovesItem(int16_t item_number);
// After 0x8456 and the item movement of one of the port's own saves are read.
extern void NGElevatorAfterRestore(int32_t index);

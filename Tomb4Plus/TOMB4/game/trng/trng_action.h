#pragma once

#include "trng.h" // NGOldTrigger

enum NG_ACTION_TYPE {
	// NOT an action. TRNG's action dispatcher indexes its jump table by
	// `action - 1` and bounds the result with an UNSIGNED `cmp .., 0x5e / ja`
	// (0x1003e38e..0x1003e39b), so action 0 becomes 0xFFFFFFFF, fails the bound
	// and lands on the default branch - which jumps to the dispatcher's ordinary
	// exit at 0x1004104a and does nothing at all. It is silently ignored, not
	// unimplemented; see the case in trng_action.cpp.
	ACTION_NONE = 0,
	TURN_X_ANIMATING_MOVING_SLOWLY_IN_CLOCKWISE_OF_DEGREES = 1,
	TURN_X_ANIMATING_MOVING_SLOWLY_IN_INVERSE_CLOCKWISE_OF_DEGREES = 2,
	TURN_X_ANIMATING_MOVING_FASTLY_IN_CLOCKWISE_OF_DEGREES = 3,
	TURN_X_ANIMATING_MOVING_FASTLY_IN_INVERSE_CLOCKWISE_OF_DEGREES = 4,
	TURN_X_ANIMATING_MOVING_ENDLESSLY_IN_WAY = 5,
	TURN_VERTICALLY_X_ANIMATING_MOVING_SLOWLY_IN_CLOCKWISE_OF_DEGREES = 6,
	TURN_VERTICALLY_X_ANIMATING_MOVING_SLOWLY_IN_INVERSE_CLOCKWISE_OF_DEGREES = 7,
	TURN_VERTICALLY_X_ANIMATING_MOVING_FASTLY_IN_CLOCKWISE_OF_DEGREES = 8,
	TURN_VERTICALLY_X_ANIMATING_MOVING_FASTLY_IN_INVERSE_CLOCKWISE_OF_DEGREES = 9,
	TURN_VERTICALLY_X_ANIMATING_MOVING_ENDLESS_IN_WAY = 10,
	TURN_IMMEDIATELY_X_OF_DEGREES_CLOCKWISE = 11,
	TURN_IMMEDIATELY_X_OF_DEGREES_INVERSE_CLOCKWISE = 12,
	PERFORM_FLIPEFFECT_ON_ITEM = 13,
	KILL_OBJECT = 14,
	FORCE_ANIMATION_0_TO_31_ON_ITEM = 15,
	FORCE_ANIMATION_32_TO_63_ON_ITEM = 16,
	FORCE_ANIMATION_64_TO_95_ON_ITEM = 17,
	TURN_X_ANIMATION_MOVING_SLOWLY_IN_CLOCKWISE_UNTIL_FACING = 18,
	TURN_X_ANIMATION_MOVING_SLOWLY_IN_INVERSE_CLOCKWISE_UNTIL_FACING = 19,
	TURN_X_ANIMATION_MOVING_FASTLY_IN_CLOCKWISE_UNTIL_FACING = 20,
	TURN_X_ANIMATION_MOVING_FASTLY_IN_INVERSE_CLOCKWISE_UNTIL_FACING = 21,
	TURN_VERTICALLY_X_ANIMATION_MOVING_SLOWLY_IN_CLOCKWISE_UNTIL_FACING = 22,
	TURN_VERTICALLY_X_ANIMATION_MOVING_SLOWLY_IN_INVERSE_CLOCKWISE_UNTIL_FACING = 23,
	TURN_VERTICALLY_X_ANIMATION_MOVING_FASTLY_IN_CLOCKWISE_UNTIL_FACING = 24,
	TURN_VERTICALLY_X_ANIMATION_MOVING_FASTLY_IN_INVERSE_CLOCKWISE_UNTIL_FACING = 25,
	OPEN_OR_CLOSE_DOOR_ITEM = 26,
	MOVE_ELEVATOR_TO_FLOOR = 27,
	MOVE_ELEVATOR_TO_KEYPAD_FLOOR = 28,
	MOVE_CONTINUOUSLY_FORWARD_BACKWARD_X_ANIMATING_FOR_CLICKS = 29,
	MOVE_ITEM_UP_FOR_CLICKS = 30,
	MOVE_ITEM_DOWN_FOR_CLICKS = 31,
	MOVE_ITEM_WEST_FOR_CLICKS = 32,
	MOVE_ITEM_NORTH_FOR_CLICKS = 33,
	MOVE_ITEM_EAST_FOR_CLICKS = 34,
	MOVE_ITEM_SOUTH_FOR_CLICKS = 35,
	MOVE_CONTINUOUSLY_UPSTAIRS_DOWNSTAIRS_X_ANIMATING_FOR_CLICKS = 36,
	SWAP_MESH_OF_MOVEABLE_WITH_SLOT = 37,
	HURT_ENEMY = 38,
	ENEMY_SET_NEXT_STATE_ID = 39,
	MOVE_ITEM_IMMEDIATELY_TO_LARA_START_POS_WITH_MATCHING_OCB_SETTINGS = 40,
	ACTIVATE_CAMERA_WITH_TIMER = 41,
	SET_MOVEABLE_AS_TARGET_FOR_CAMERA = 42,
	TRIGGER_MOVEABLE_ACTIVATE_WITH_TIMER = 43,
	UNTRIGGER_MOVEABLE_ACTIVATE_WITH_TIMER = 44,
	ACTIVATE_OR_UNTRIGGER_FLYBY_SEQUENCE = 45,
	TRIGGER_SINK_ACTIVATE = 46,
	DISABLE_ALL_CONTINUOUS_ACTIONS_ON_MOVEABLE = 47,
	EFFECT_ADD_TO_ENEMY = 48,
	EFFECT_REMOVE_TO_ENEMY = 49,
	ENEMY_SET_MESH_AS_INVISIBLE = 50,
	ENEMY_SET_MESH_AS_VISIBLE = 51,
	SHOW_TRIGGER_COUNTDOWN_TIMER_FOR_ENEMY = 52,
	SET_ENEMY_TRANSPARENCY_LEVEL = 53,
	// 55-57 are undocumented in the cached manual; read out of
	// Tomb_NextGeneration.dll (handlers 0x1003fc3a / 0x1003fcdf).
	VARIABLES_SET_THE_INDEX_OF_X_MOVEABLE_AS_SELECTED_ITEM = 54,
	MOVEABLE_SAVE_POSITION_OF_MOVEABLE_IN_X_SLOT = 55,
	MOVEABLE_MOVE_MOVEABLE_TO_POSITION_SAVED_IN_X_SLOT = 56,
	MOVEABLE_MOVE_MOVEABLE_TO_SECTOR_SAVED_IN_X_SLOT = 57,
	FREEZE_ENEMY_FOR_SECONDS = 58,
	UNFREEZE_ENEMY_WITH_EFFECT = 59,
	ENEMY_SAVE_THE_COORDINATES_AND_FACING_OF_X_MOVEABLE_IN_SAVEGAME = 60,
	DISABLE_ITEM_COLLISION = 61,
	ENABLE_ITEM_COLLISION = 62,
	MOVE_ITEM_UP_BY_UNITS_X8 = 63,
	MOVE_ITEM_DOWN_BY_UNITS_X8 = 64,
	MOVE_ITEM_WEST_BY_UNITS_X8 = 65,
	MOVE_ITEM_NORTH_BY_UNITS_X8 = 66,
	MOVE_ITEM_EAST_BY_UNITS_X8 = 67,
	MOVE_ITEM_SOUTH_BY_UNITS_X8 = 68,
	// TRNG's compass names, as the manual shows them to the level author. Our
	// own NG_DIRECTIONS enum uses the OPPOSITE convention (see the note on the
	// MOVE_ITEM_* family in trng_action.cpp), so these are spelled out in axis
	// terms where they are implemented rather than routed through it.
	ENEMY_PHYSICS_OVER_MODE_ATTRACT_TO_NORTH = 69,
	ENEMY_PHYSICS_OVER_MODE_ATTRACT_TO_SOUTH = 70,
	ENEMY_PHYSICS_OVER_MODE_ATTRACT_TO_EAST = 71,
	ENEMY_PHYSICS_OVER_MODE_ATTRACT_TO_WEST = 72,
	ENEMY_PHYSICS_PAD_MODE_ATTRACT_TO_NORTH = 73,
	ENEMY_PHYSICS_PAD_MODE_ATTRACT_TO_SOUTH = 74,
	ENEMY_PHYSICS_PAD_MODE_ATTRACT_TO_EAST = 75,
	ENEMY_PHYSICS_PAD_MODE_ATTRACT_TO_WEST = 76,
	TRIGGER_TIGHT_ROPE_DISABLE = 77,
	TRIGGER_TIGHT_ROPE_ENABLE_NEWLY = 78,
	CHANGE_OCB_VALUE_OF_MOVEABLE_WITH_BIG_NUMBER = 79,
	TURN_X_ANIMATING_AROUND_THE_CENTRE_AT_NORTH_E_DISTANCE = 80,
	TURN_STOP_CIRCULAR_TURNING_FOR_X_ANIMATION_ITEM_IN_WAY = 81,
	ENEMY_EFFECTS_APPLY_ON_X_MOVEABLE_THE_E_EFFECT = 82,
	STATIC_APPLY_ON_X_STATIC_THE_E_ADD_EFFECT = 83,
	STATIC_REMOVE_FROM_X_STATIC_THE_E_ADD_EFFECT = 84,
	TURN_RESUME_CIRCULAR_TURNING_OF_X_ANIMATING_PREVIOUSLY_PAUSED = 85,
	CREATURE_FORCE_FRAME_OF_CURRENT_ANIMATION = 89,
	CREATURE_FORCE_STATE_ID = 90,
	// 87, 92 and 93 are past the end of the cached manual's action list, so they
	// have no manual name and used to be written as bare `case 87:`/`case 93:`.
	// That made them INVISIBLE to tools/ng_coverage.py, which finds handlers by
	// matching `case <UPPERCASE_ENUM>:` - both read as "missing" in every gap
	// report while being fully implemented. Named here so the census can see
	// them; see the case bodies in trng_action.cpp for the decode.
	CUTSCENE_TRANSFORM_X_MOVEABLE_IN_E_ACTOR_OR_RESET_ENEMY = 86,
	SET_X_MOVEABLE_AS_CUTSCENE_CAMERA_ACTOR = 87,
	CUTSCENE_SET_FOR_ACTOR_X_MOVEABLE_THE_E_BASIC_COLLISION_STATUS = 88,
	CUTSCENE_SPEECH_APPLY_E_SPEECH_PARAMETERS_FOR_X_MOVEABLE = 91,
	SWAP_E_MESH_OF_X_MOVEABLE_SLOT_WITH_ITS_ALTERNATE = 92,
	UPDATE_ROOM_AND_FLOOR_OF_X_MOVEABLE = 93,
	TRIGGER_SET_X_MOVEABLE_AS_ACTIVE_ITEM = 94,
	TRIGGER_REMOVE_X_MOVEABLE_AS_ACTIVE_ITEM = 95,
	// TRNG 1.3.1.0 only, from here on.
	MOVE_ANIMATING_IMMEDIATELY_TO_LARA_START_POS_WITH_E_OCB = 96,
	INVENTORY_CREATE_E_INVENTORY_ITEM_AT_POSITION_OF_X_CREATURE = 97,
	// <#> is a SLOT in these four.
	SCALE_REDUCE_SIZE_OF_ITEMS_OF_X_SLOT_AT_E_PERCENTAGE = 98,
	SCALE_INCREASE_SIZE_OF_ITEMS_OF_X_SLOT_AT_E_PERCENTAGE = 99,
	SCALE_MOVE_UP_X_SLOT_ITEMS_OF_E_UNITS = 100,
	SCALE_MOVE_DOWN_X_SLOT_ITEMS_OF_E_UNITS = 101,
	TRANSFORM_X_MOVEABLE_TO_ANOTHER_USING_E_PARAM_TRANSFORMER = 102,
};

// The last number of TRNG's own action table (1.3.0.7: dispatcher bound 0x5e on
// `number - 1` at 0x1003e393). A larger number does nothing in the original -
// see the default arm of NGPerformTRNGAction.
#define NG_LAST_STOCK_ACTION 95
// ... and of 1.3.1.0's (bound 0x65 at 0x1003f8c5). All of them are built.
#define NG_LAST_TRNG_1310_ACTION 102

struct NGScannedAction {
	uint16_t timer;
	uint16_t item_index;
	uint16_t flags;
	uint32_t offset_floor_data;
	uint16_t plugin_id;
	int32_t floor_timer;   // NGGetFloorTriggerTimer() of its own floor trigger (log 1239)
};

#define NG_MAX_SCANNED_ACTIONS 64
#define NG_MAX_OLD_ACTIONS 512

extern uint32_t scanned_action_count;
extern NGScannedAction scanned_actions[NG_MAX_SCANNED_ACTIONS];
extern uint32_t old_action_count;
extern NGOldTrigger old_actions[NG_MAX_OLD_ACTIONS];

extern int32_t NGGetMoveActionSpeed(uint16_t item_id);
int32_t NGPerformTRNGAction(uint16_t action_timer, uint16_t item_id, int32_t flags);

// Actions 43 / 44 on one object (log 1239).
void NGActivateMoveable(int16_t item_number, int16_t seconds, bool untrigger);
// Action 26 on one door; its time is the floor trigger's (NGGetLastTriggerTimer, log 1240).
void NGOpenOrCloseDoor(int16_t item_number, bool open);
extern int32_t NGExecuteActionTrigger(uint16_t plugin_id, uint16_t action_timer, int32_t item_index, uint16_t flags);
extern void NGProcessScannedActions();
extern void NGCaptureAction(uint16_t item_index, uint16_t extra_timer, uint32_t floor_offset);

extern void NGResetScanActions();

// TRNG 1.3.1.0's CreateNewMoveable (0x1003020d): an object made during play (actions 97 and 102), at work at once.
// NO_ITEM: the item table is full.
int16_t NGCreateNewMoveable(int16_t object_number, int32_t x, int32_t y, int32_t z, int16_t room_number);

// Slot store behind NG actions 55/56/57 (see trng_action.cpp). Keys are
// TRNG's own (E | 0x01C0) + 0..3, a deliberately flat keyed space.
#define NG_POSITION_SLOT_SAVE_COUNT 0x400
extern void NGSetPositionSlot(int32_t key, int32_t value);
extern int32_t NGGetPositionSlot(int32_t key);
extern void NGResetPositionSlots();

// For the savegame cleared-body heal (NGIsNeverClearedFixture in savegame.cpp):
// an ANIMATING-range slot that NG action 14 (KILL_OBJECT) genuinely removed in
// THIS level is a legitimate "actor puppet" kill (a level's staged NPC
// disappearing after its scene, e.g. Kitten3's Leon the Tiger), not
// pre-after_death-fix save damage. Without this exemption the heal resurrected
// a killed conversation actor on every reload. Persisted across reload by
// savegame chunk 0x8455 (trng_savegame.cpp), which reads the array directly.
#define NG_MAX_SCRIPT_KILLED_SLOTS 32
extern int32_t ng_script_killed_slots[NG_MAX_SCRIPT_KILLED_SLOTS];
extern int32_t ng_script_killed_slot_count;
extern void NGResetScriptKilledSlots();
extern bool NGWasSlotScriptKilled(int32_t object_number);
// Also called by the savegame restore for a cleared-body record that the
// ORIGINAL engine wrote (log 787): its saves have no chunk 0x8455, and the slot
// has to be in this set for the port's own next save to carry it.
extern void NGMarkSlotScriptKilled(int32_t object_number);

// KNOWN LIMITATION (log 457), recorded here rather than half-built.
//
// The marker above only knows about kills it WATCHED happen, so it cannot help a
// savegame written by an older build - nothing was ever recorded in that file's
// chunk 0x8455. A STATIC counterpart would fix old saves: scan the level for
// ActionNG 14 (KILL_OBJECT) entries whose sub-mode leaves a cleared body,
// resolve each target to its object slot, and treat that slot as legitimately
// killable regardless of what this session observed.
//
// That was built against the TriggerGroup table and then REMOVED, because it is
// the wrong half: Kitten4 shatters the centaur's plinth statue (item 200,
// ANIMATING2_MIP) from FLOORDATA - `room 1, ACTION param=200 extra=0x040e` -
// and no installed level fires KILL_OBJECT from a TriggerGroup at all, so the
// TriggerGroup scan was dead code that would have implied coverage it did not
// have. Doing it properly needs a floordata walk, and this engine has exactly
// one correct NG floordata decoder (the trigger walker, which has side effects);
// a second one is the documented way this project invents entries. Left
// unimplemented deliberately - a save written since log 457 is correct without
// it, and only a save written BEFORE it is affected.

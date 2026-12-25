#pragma once
#include "../../tomb4/legacy_saves.h"

#include "../sound.h"

#define NG_MAX_FLOORSTATE_ACTIONS 128

#define NG_MAX_TRIGGERED_ITEMS 128
extern bool ng_loaded_savegame;
// Its companion for GT_AFTER_RELOADING_VARIABLES. Both are true in the first frame
// after a load only: this one is consumed by that frame's GlobalTrigger pass, the
// other cleared at the frame's end (NGFrameFinishExtraState).
extern bool ng_after_reloading_variables;

extern int16_t ng_camera_target_id;

enum NGTimerTrackerType {
	TTT_ONLY_SHOW_SECONDS = 0,
	TTT_SECONDS_AND_ONE_DECIMAL_POINT_SEPERATOR,
	TTT_SECONDS_AND_TWO_DECIMAL_POINT_SEPERATOR,
	TTT_SECONDS_AND_ONE_DECIMAL_COLON_SEPERATOR,
	TTT_SECONDS_AND_TWO_DECIMAL_COLON_SEPERATOR,
	TTT_SECONDS_WITH_THREE_NOUGHTS
};

// How many GlobalTrigger RECORDS one level may define. This is a capacity, not
// an id ceiling - see MAX_NG_GLOBAL_TRIGGER_ID. The two were one constant until
// it was found that raising the cap for one level's ids also grew a per-level
// scratch table for every level.
#define MAX_NG_GLOBAL_TRIGGERS 2000

// The highest GlobalTrigger ID that can carry state. Ids are SPARSE and bear no
// relation to how many records a level defines: Movement At The Monastery runs
// to 1201, and Kitten Adventure gives its HUD-counter trigger id 3000. A script
// id is a u16, so covering the whole range (128 KB of bools) ends this class of
// bug rather than moving the cliff - an id past the ceiling was dropped AT
// PARSE TIME with only a log line, so the level simply behaved as though the
// trigger had never been written.
#define MAX_NG_GLOBAL_TRIGGER_ID 65536
// Again a capacity, not an id ceiling (see MAX_NG_TRIGGER_GROUP_ID). Raised from
// 1000 because *Movement At The Monastery* already defines 997 groups in one
// level — it was one authoring session away from silently losing records.
#define MAX_NG_TRIGGER_GROUPS 2048

// Highest trigger-group ID that can be defined or carry state. Levels really do
// scatter ids across the range: Another Bloody Christmas uses 1000-1088 and
// 2000-2004, Kitten Adventure 1850/1851, Mists of Avalon 1000-1002 — all of
// which were dropped outright while this and MAX_NG_TRIGGER_GROUPS were one
// constant pinned at 1000.
#define MAX_NG_TRIGGER_GROUP_ID 65536
#define MAX_NG_ORGANIZERS 4999
#define MAX_NG_ITEM_GROUPS 999
#define MAX_NG_ANIMATIONS 9999
#define MAX_NG_MULTI_ENV_CONDITIONS 9999
#define MAX_NG_TEST_POSITIONS 9999

extern int32_t ng_input_to_simulate;
extern int32_t ng_input_to_disable;
extern int32_t ng_single_input_to_simulate;

extern int32_t resumed_trigger_group_count;
extern uint16_t resumed_trigger_groups[MAX_NG_TRIGGER_GROUPS];
extern int32_t last_performed_trigger_group;
extern uint16_t performed_trigger_groups[MAX_NG_TRIGGER_GROUPS];

struct NG_GLOBAL_TRIGGER_STATE {
	bool is_disabled = false;
	bool is_halted = false;
};

struct NG_TRIGGER_GROUP_STATE {
	bool continuous = false;
	bool one_shot = false;
};

// TRNG's own organizer runtime state is {u16 enabled; u16 next_appointment;
// u32 reference_time} at [StrGlob + id*8 + 0x320ce], and its processor fires when
// `now - reference_time >= appointments[next].time` - so its appointment times are
// RELATIVE waits and `next_appointment` is a separate schedule position.
//
// We mirror that: `current_tick` IS TRNG's `now - reference_time` (ticks since the
// last appointment fired, or since the organizer was resumed), and
// `next_appointment` indexes the appointment we are waiting for. Our parser
// accumulates the script's relative waits into ABSOLUTE times, which are a prefix
// sum, so appointment i's own wait is `time[i] - time[i-1]`.
//
// The index is not optional bookkeeping: flipeffect 378 resumes an organizer by
// moving its clock BACKWARDS, and with only a clock that replays every appointment
// the tick re-crosses (measured - see log 526).
struct NG_ORGANIZER_STATE {
	bool is_enabled = false;
	int32_t current_tick = 0;
	int32_t next_appointment = 0;
	// Ticks a script has set the game clock forward by since this organizer's last step (NGSetGameClock, log 1253).
	int32_t clock_shift = 0;
};

extern NG_GLOBAL_TRIGGER_STATE ng_global_trigger_states[MAX_NG_GLOBAL_TRIGGER_ID];
extern NG_TRIGGER_GROUP_STATE ng_trigger_group_states[MAX_NG_TRIGGER_GROUP_ID];
extern NG_ORGANIZER_STATE ng_organizer_states[MAX_NG_ORGANIZERS];
// current_tick as it stands now: with a clock_shift its next step has yet to take in.
extern int32_t NGOrganizerElapsed(const NG_ORGANIZER_STATE *state);

extern bool ng_lara_infinite_air;

// Flipeffect 365's super zoom (TRNG's StatusNG bit SNG_SUPER_BINOCULARS, 0x200):
// the binoculars zoom to 2048 instead of 1536. Off at every level start, kept
// in a save (log 1189).
extern bool ng_super_binoculars;
extern int32_t NGBinocularMaxRange();

// Timers
enum NGTimerPosition {
	NG_TIMER_POSITION_INVISIBLE = 0,
	NG_TIMER_POSITION_BOTTOM_CENTER,
	NG_TIMER_POSITION_TOP_CENTER,
	NG_TIMER_POSITION_CENTER_CENTER,
	NG_TIMER_POSITION_TOP_LEFT,
	NG_TIMER_POSITION_TOP_RIGHT,
	NG_TIMER_POSITION_BOTTOM_LEFT,
	NG_TIMER_POSITION_BOTTOM_RIGHT,
	NG_TIMER_POSITION_DOWN_DAMAGE_BAR,
	NG_TIMER_POSITION_DOWN_COLD_BAR,
	NG_TIMER_POSITION_DOWN_LEFT_BARS,
	NG_TIMER_POSITION_DOWN_RIGHT_BARS,
};

// Where TRNG puts a text that has a position number instead of coordinates (a
// timer, a print string) - see the definition. Positions are NGTimerPosition's,
// which are the FT_ alignment presets; y is the text's BASELINE.
extern void NGTextPresetPlace(int32_t position, int32_t lines, int32_t band, bool little_text,
                              int32_t *out_x, int32_t *out_y, uint16_t *out_align);

extern int32_t ng_animation_target_item;
extern int16_t ng_animation_trigger_group_in_progress;
extern int32_t ng_animation_target_test_position;

extern int32_t ng_global_timer;
extern int8_t ng_global_timer_frame_increment;
extern NGTimerPosition ng_global_timer_position;
extern int32_t ng_global_timer_time_until_hide;
extern bool ng_global_timer_by_flyby;   // NGFlybyPutsUp when it was put on screen

extern int32_t ng_local_timer;
extern int8_t ng_local_timer_frame_increment;
extern NGTimerPosition ng_local_timer_position;
extern int32_t ng_local_timer_time_until_hide;
extern bool ng_local_timer_by_flyby;

// Level
extern int32_t pending_level_load_timer;
extern int32_t pending_level_load_id;

// Variables
extern int32_t ng_current_value;

// TRNG's "Selected Item": the moveable that the Selected-Item-Memory family of
// triggers reads and writes. Set by ACTION 54 and by nothing else - confirmed by
// scanning Tomb_NextGeneration.dll, whose global at 0x1036c19c has exactly one
// writer - and it is zero-filled at load, so with no selector call the family
// operates on item 0. That is well-defined TRNG behaviour, not undefined, which
// matters because no installed level calls the selector at all.
extern int32_t ng_selected_item_index;

// TRNG's "Selected Slot": the OBJECT_INFO the Selected-Slot-Memory family reads
// (flipeffect 293). Its selector is savegame memory field 0x54, and the usual
// source is the Selected Item's own Slot Id - that is how a level asks "what is
// this enemy's maximum vitality?", which is a slot property, not an item one.
extern int32_t ng_selected_slot_index;

// TRNG's "Selected Animation": the anims[] record the Selected-Animation-Memory
// pair reads and writes (flipeffects 295 / 296), picked by flipeffect 307 or
// savegame memory field 0x55 (log 1187). A plain DLL global (0x1036c1a2), like
// the selected slot: never reset by a level load, never saved.
extern int32_t ng_selected_animation_index;


extern int32_t ng_global_alfa;
extern int32_t ng_global_beta;
extern int32_t ng_global_delta;
extern int32_t ng_local_alfa;
extern int32_t ng_local_beta;
extern int32_t ng_local_delta;
extern int32_t ng_last_input_number;

// Flipeffects 121/122, "Lara. (Skills) Disable/Restore <&>Skill": TRNG's word at
// 0x10269a75. Bit 0 = LOOK disabled (S_UpdateInput's hook 0x10080f30 strips
// IN_LOOK while it is set), bit 1 = combat camera disabled (patch 0x6A at every
// "enter combat camera" site in LaraGun, 0x100d5da1, returns without setting
// camera.type = COMBAT_CAMERA). Cleared at level init (0x1004a541, `& ~3`), saved
// whole in chunk 0x800F at +0x10 ("disable feature flags") and restored whole.
#define NG_SKILL_LOOK           0x0001
#define NG_SKILL_COMBAT_CAMERA  0x0002
extern uint16_t ng_disabled_skills;
extern bool NGCombatCameraDisabled();
extern int32_t NGApplyDisabledSkillsToInput(int32_t input);

#define STORE_VARIABLE_COUNT 16
extern int32_t ng_store_variables[STORE_VARIABLE_COUNT];

#define REGULAR_TEXT_BUFFER_SIZE 80
extern int8_t ng_last_text_input[REGULAR_TEXT_BUFFER_SIZE];

extern int8_t ng_string1[REGULAR_TEXT_BUFFER_SIZE];
extern int8_t ng_string2[REGULAR_TEXT_BUFFER_SIZE];
extern int8_t ng_string3[REGULAR_TEXT_BUFFER_SIZE];
extern int8_t ng_string4[REGULAR_TEXT_BUFFER_SIZE];

#define BIG_TEXT_BUFFER_SIZE 320
// TRNG's Big Text field is 320 bytes, but the 80 bytes after it in TRNG's
// variable block (VetExtra, never used) take an overflow: a Big Text is a C
// string of up to 399 characters before it reaches the local variables. The
// port's buffer is that whole room, and chunk 0x8038 writes it in the field's
// place and VetExtra's - the same bytes TRNG writes (log 1186).
#define BIG_TEXT_ROOM_SIZE 400
extern int8_t ng_text_big[BIG_TEXT_ROOM_SIZE];

// Visual

enum NG_DRAW_STATE {
	NG_DRAW_STATE_ACTIVE,
	NG_DRAW_STATE_FROZEN,
	NG_DRAW_STATE_BLANK
};

extern NG_DRAW_STATE ng_drawing_state;

// Inventory
extern uint8_t ng_selected_inventory_item_memory;
extern bool ng_used_large_medipack;
extern bool ng_used_small_medipack;

extern void NGSetupLevelExtraState();

// T4P_DEBUG_TIMER_TRACE - see trng_extra_state.cpp.
extern void NGDebugTimerTrace(const char* where);

extern void NGFrameStartExtraState();
extern void NGFrameFinishExtraState();

extern NG_DRAW_STATE NGGetDrawState();

// True while TRNG's flipeffect 54 keeps the screen hidden (0x10377d45; FROZEN or BLANK here).
// The exe's DXShowFrame (0x491B40) asks the DLL before every present (0x100c5537) and shows
// nothing while the flag is set - the loading screen included, which is how flipeffect 98's
// (E) 1 and 2 load a backup without one (log 884).
extern bool NGScreenHidden();

// When the HUD and TRNG's on-screen records rest (log 1231) - see trng_extra_state.cpp.
extern bool NGHudRests();        // the exe's own HUD: bars, pickups, level timer
extern bool NGTextPassRuns();    // TRNG's pass over its records: prints, timers, sprites, custom bars, scrolls
extern bool NGFlybyPutsUp();     // a record made now belongs to the fly-by on screen
extern bool NGRecordRuns(bool put_up_by_flyby);   // the pass, for one record
extern void NGNoteFlybyEnd();    // once a frame: what outlives its fly-by is HUD from then on
extern void NGDebugTextPassTrace();
extern void NGCountTimerDisplays();

extern int32_t NGValidateAgainstBlockedInput(int32_t input);
extern uint32_t NGGetStoppedKeys();   // what the last of these calls was given, 0 when nothing is blocked (Plugin_Drones, log 1318)
extern int32_t NGApplySimulatedInput(int32_t input);
extern bool NGValidateInputSavegame();
extern bool NGValidateInputLoadgame();
extern bool NGValidateInputWeaponHotkeys();
extern bool NGValidateInputMedipackHotkeys();

extern bool NGIsSimulatingInputSavegame();
extern bool NGIsSimulatingInputLoadgame();

extern void NGDisableInputForTime(uint32_t mask, int32_t ticks);
extern void NGDisableSaving(int32_t frames);   // the plugins' service SRV_F_DisableSaving
// The level's current key-disable mask (flipeffect 51's), read and restored
// whole by StandBy=' FSB_FREEZE_LARA.
extern uint32_t NGGetDisabledInput();
extern void NGSetDisabledInput(uint32_t mask);
// What is blocked in this frame, whoever blocks it: Lara's mask above, the level's own
// (CutScene=, below), all keys before a cross-faded picture.
extern uint32_t NGGetBlockedInputNow();

// The script's level command CutScene=ENABLED (log 1244, port-changes "1244"): every key is
// dead in the level and Lara's hands are emptied at its start. TRNG puts the block into
// Lara's key mask - lost on entering the level from another one, and taken along into the
// next. Both corrected (the port's ruling): the block is the level's own.
struct NG_CUTSCENE_LEVEL_SAVE {
	uint32_t keys;         // what the level still blocks
	uint32_t keys_timed;   // of these, what a flipeffect 51 with a time gives back when it ends
	uint32_t laras_keys;   // Lara's own mask beside it (a savegame file only)
};
extern void NGCutsceneLevelStart(bool level_known, bool from_savegame);
extern void NGProcessCutsceneLevel();
extern bool NGCutsceneLevelLocked();   // all keys still blocked
extern bool NGCutsceneLevelForSave(NG_CUTSCENE_LEVEL_SAVE *out);
extern void NGCutsceneLevelReadSave(const NG_CUTSCENE_LEVEL_SAVE &in);
extern void NGTimedInputBlockEnds(uint32_t mask);
extern void NGSimulateInputForTime(uint32_t mask, int32_t ticks);
extern void NGEnableInput(uint32_t mask);
extern void NGClearSimulatedSingleInputForFrame();

extern void NGResetItemExtraData(int32_t item_number);
extern bool NGIsItemFrozen(uint32_t item_num);
extern void NGSetItemFreezeTimer(uint32_t item_num, uint32_t ticks);

// NG action 59 "Enemy. Freeze. Remove freeze for <#>Enemy in (E)way", the
// (E)=2/3 half: the thaw is PROGRESSIVE. TRNG does not unfreeze at trigger
// time - it parks a progressive-action record (type 0x31) that shakes the
// item for 120 ticks and only then lifts the freeze. See the decode in
// trng_action.cpp beside the action itself.
#define NG_THAW_TICKS            120   // 0x78, the DLL's hard-coded duration
#define NG_THAW_SHAKE_AMPLITUDE  15    // 0xf, likewise hard-coded at schedule time

extern void NGScheduleItemThaw(uint32_t item_num, uint16_t effect);
extern int32_t NGGetThawingItemCount();
extern bool NGGetThawSaveData(int32_t index, uint16_t* out_item, uint16_t* out_ticks,
                              uint16_t* out_effect, int32_t* out_base_y);
extern void NGRestoreItemThaw(uint32_t item_num, uint16_t ticks, uint16_t effect, int32_t base_y);

// NG flipeffect 406, "camera. get or remove x infinite durate for current
// camera". The lock is a single slot - TRNG stores it as one progressive-action
// record and its set path refuses to add a second while one is held.
extern void NGSetInfiniteCameraLock(int16_t camera_number, struct ITEM_INFO* camera_item);
extern void NGClearInfiniteCameraLock();
extern bool NGIsInfiniteCameraLocked();
extern void NGUpdateInfiniteCameraLock();
extern bool NGGetInfiniteCameraLockSaveData(uint16_t* out_camera, uint16_t* out_item);
extern void NGRestoreInfiniteCameraLock(uint16_t camera_number, uint16_t item_index);

// Moveables

extern int16_t NGGetItemHorizontalMovementAngle(uint32_t item_num);

// Arm an axis-aligned horizontal move on a free lane; false if this item is
// already moving on that axis (TRNG's rule, 0x1003f533) or both lanes are busy.
// Which "already moving" test an arming site applies - TRNG has two, see
// NGLaneRefusesArm in trng_extra_state.cpp.
enum NGMoveArmRule {
	NG_MOVE_ARM_SAME_AXIS,        // actions 30-35: refuse an overlapping axis mask
	NG_MOVE_ARM_SAME_DIRECTION,   // flipeffects 166/167: refuse the same direction only
};
extern bool NGArmItemHorizontalMove(uint32_t item_num, int16_t angle, int32_t units, int32_t repeat_units, int32_t speed,
                                    NGMoveArmRule rule = NG_MOVE_ARM_SAME_AXIS);
extern bool NGArmStaticHorizontalMove(uint32_t static_num, int16_t angle, int32_t units, int32_t repeat_units, int32_t speed);
// Tag the item's vertical lane as a PARAM_MOVE_ITEM move (flipeffect 167);
// the horizontal lanes are tagged by NGArmItemHorizontalMove's arm rule.
// A vertical PARAM_MOVE_ITEM arm (flipeffects 167 / 166) under StartMoveItem's
// rule: refused only while a vertical move in the same direction is running;
// a second, opposite one runs beside the first. Negative units / speed are up.
extern bool NGArmItemVerticalParamMove(uint32_t item_num, int32_t signed_units, bool loops, int32_t signed_speed);
extern bool NGArmStaticVerticalMove(uint32_t static_num, int32_t signed_units, bool loops, int32_t signed_speed);
// Action 47's accident: stop every moving static whose index within its room equals `index_in_room`.
extern int32_t NGStopStaticMovesWithRoomIndex(int32_t index_in_room);
// Flipeffect 178: stop the PARAM_MOVE_ITEM moves of every moveable in a room
// (click moves survive, as in TRNG). Returns how many items were stopped.
extern int32_t NGStopItemParamMovesInRoom(int32_t room_number);
extern int32_t NGStopAllItemMoves(int32_t item_index);            // action 47: every lane, every origin
extern bool NGCancelCountdownDisplayForItem(int32_t item_index);  // action 47: the action-52 readout
extern bool NGStaticHasHorizontalMoveInFlight(uint32_t static_num);
extern void NGStopStaticMovement(uint32_t static_num);
extern void NGClearStaticMovementLanes(uint32_t static_num);

extern int32_t NGGetItemHorizontalMovementRemainingUnits(uint32_t item_num);

extern int32_t NGGetItemVerticalMovementRemainingUnits(uint32_t item_num);
extern void NGSetItemVerticalMovementRemainingUnits(uint32_t item_num, int32_t units);

extern int32_t NGGetItemHorizontalMovementRepeatUnits(uint32_t item_num);
// Does either horizontal lane carry a CONTINUOUS (repeat != 0) move for this
// item? TRNG's action 29 guard (0x1003f1cd: a type-0xd record for this item
// with the forward-backward flag) - a running oscillation refuses re-arming
// whatever axis it is on (log 584).
extern bool NGItemHasContinuousHorizontalMove(uint32_t item_num);
extern void NGClearItemMovementLanes(uint32_t item_num);
// Zero every NG movement lane of one item (debug heal, log 584).
extern void NGResetItemMovementLanes(int32_t item_num);

extern int32_t NGGetItemVerticalMovementRepeatUnits(uint32_t item_num);
extern void NGSetItemVerticalMovementRepeatUnits(uint32_t item_num, int32_t units);

extern int32_t NGGetItemHorizontalMovementSpeed(uint32_t item_num);
extern int32_t NGGetItemVerticalMovementSpeed(uint32_t item_num);
extern void NGSetItemVerticalMovementSpeed(uint32_t item_num, uint32_t movement_speed);

extern int32_t NGGetItemMovementInProgressSound(uint32_t item_num);
extern void NGSetItemMovementInProgressSound(uint32_t item_num, int32_t sound_effect_id);
extern void NGSetItemMovementFinishedSound(uint32_t item_num, int32_t sound_effect_id);
extern int32_t NGGetItemMovementFinishedSound(uint32_t item_num);

extern bool NGGetItemMovementTriggerHeavyAtEnd(uint32_t item_num);
extern void NGSetItemMovementTriggerHeavyAtEnd(uint32_t item_num, bool trigger_heavy_at_end);
extern bool NGGetItemMovementTriggerNormalWhenMoving(uint32_t item_num);
extern void NGSetItemMovementTriggerNormalWhenMoving(uint32_t item_num, bool trigger_normal_when_moving);
extern bool NGGetItemMovementTriggerHeavyWhenMoving(uint32_t item_num);
extern void NGSetItemMovementTriggerHeavyWhenMoving(uint32_t item_num, bool trigger_heavy_when_moving);
extern void NGSetItemMovementIgnoreFloorCollision(uint32_t item_num, bool ignore_floor_collision);

// Statics



extern int32_t NGGetStaticVerticalMovementRemainingUnits(uint32_t static_num);
extern void NGSetStaticVerticalMovementRemainingUnits(uint32_t static_num, int32_t units);

extern int32_t NGGetStaticHorizontalMovementRepeatUnits(uint32_t static_num);

extern int32_t NGGetStaticVerticalMovementRepeatUnits(uint32_t static_num);

extern int32_t NGGetStaticVerticalMovementSpeed(uint32_t static_num);
extern void NGSetStaticVerticalMovementSpeed(uint32_t static_num, uint32_t movement_speed);

extern int32_t NGGetStaticMovementInProgressSound(uint32_t static_num);
extern void NGSetStaticMovementInProgressSound(uint32_t static_num, int32_t sound_effect_id);
extern void NGSetStaticMovementFinishedSound(uint32_t static_num, int32_t sound_effect_id);
extern int32_t NGGetStaticMovementFinishedSound(uint32_t static_num);

extern bool NGGetStaticMovementTriggerHeavyAtEnd(uint32_t static_num);
extern void NGSetStaticMovementTriggerHeavyAtEnd(uint32_t static_num, bool trigger_heavy_at_end);
extern bool NGGetStaticMovementTriggerNormalWhenMoving(uint32_t static_num);
extern void NGSetStaticMovementTriggerNormalWhenMoving(uint32_t static_num, bool trigger_normal_when_moving);
extern bool NGGetStaticMovementTriggerHeavyWhenMoving(uint32_t static_num);
extern void NGSetStaticMovementTriggerHeavyWhenMoving(uint32_t static_num, bool trigger_heavy_when_moving);

//

struct NGItemCollision {
	ITEM_INFO* item_info;
	int32_t flags;
};


#define MAX_LARA_COLLISONS 20
#define MAX_LARA_STATIC_COLLISONS 20

#define NG_COLLISION_TYPE_BOUNDS 1
#define NG_COLLISION_TYPE_PUSH 2

extern void NGAddLaraItemCollision(ITEM_INFO *item_info, int32_t flags);
extern void NGAddLaraStaticCollision(int32_t room_number, int32_t mesh_number);
extern void NGClearLaraCollisions();
extern ITEM_INFO *NGIsLaraCollidingWithItem(ITEM_INFO *item_info, int32_t mask);
extern ITEM_INFO *NGIsLaraCollidingWithMoveableSlot(int32_t slot_number, int32_t mask);

enum NGCreatureType {
	NG_CREATURE_TYPE_ANY,
	NG_CREATURE_TYPE_MORTAL,
	NG_CREATURE_TYPE_IMMORTAL,
	NG_CREATURE_TYPE_FRIEND
};

ITEM_INFO *NGIsLaraCollidingWithCreature(NGCreatureType creature_type, int32_t mask);
extern int32_t NGIsLaraCollidingWithStaticID(int32_t id);
extern int32_t NGIsLaraCollidingWithStaticSlot(int32_t slot);

extern bool NGIsLaraHolding(int32_t hold_type);

extern bool NGIsItemCollisionDisabled(uint32_t item_num);
extern void NGDisableItemCollision(uint32_t item_num);
extern void NGEnableItemCollision(uint32_t item_num);

extern void NGToggleItemMeshVisibilityMaskBit(uint32_t item_num, uint32_t mask_bit, bool enabled);

extern void NGSetFadeOverride(int32_t item_id, int16_t fade_override);
extern int16_t NGGetFadeOverride(int32_t item_id);


extern bool NGIsTriggerGroupContinuous(int32_t trigger_group_id);
extern void NGSetTriggerGroupContinuous(int32_t trigger_group_id, bool is_continuous);

// The port's own state as TRNG's progressive-action records (log 1053).
struct NGProgressiveAction;
extern int32_t NGSynthesizeExtraStateRecords(NGProgressiveAction *out, int32_t max_out);
extern bool NGRestoreSharedStateRecord(const NGProgressiveAction *record);
extern bool NGRestoreExtraStateRecord(const NGProgressiveAction *record);

extern void NGToggleOrganizer(int32_t organizer_id, bool is_enabled);
extern bool NGIsOrganizerEnabled(int32_t organizer_id);
extern void NGResetOrganizer(int32_t organizer_id);

extern void NGSetDisplayTimerForMoveableWithType(int32_t item_id, NGTimerTrackerType timer_type);

// Savegame support for the on-screen trigger-countdown readout (T4Plus chunk
// 0x8453). Action 52's display state lives in three globals that reset on
// every level load; the tracked item's own timer IS saved (classic item
// stream), so without this chunk a reload kept the countdown mechanics running
// with no number on screen (Kitten level 2's lever countdown, log 419).
// NGGetDisplayTimerState returns false when no (other) timer is being displayed.
// The first live countdown at or behind *slot, which it sets to the place found.
extern bool NGGetDisplayTimerState(int32_t *slot, int32_t* item_id, uint16_t* timer_type, uint16_t* remaining_timeout);
extern void NGRestoreDisplayTimerState(int32_t item_id, uint16_t timer_type, uint16_t remaining_timeout);

// Savegame support for the TRNG local/global timer RUN + DISPLAY state
// (T4Plus chunk 0x8454, log 420 - the sibling of 0x8453 above). The timer
// VALUES ride in TRNG chunks 0x8038/0x8039, but the frame increment (flip
// 264/265), screen position (flip 269) and hide countdown (flip 270, -1 =
// forever) reset on every level load - so a reload froze a running timer at
// its restored value AND lost its on-screen readout.
// NGGetTimerDisplayState returns false when everything is at its default.
extern bool NGGetTimerDisplayState(int16_t* global_inc, uint16_t* global_pos, int32_t* global_hide,
                                   int16_t* local_inc, uint16_t* local_pos, int32_t* local_hide);
#if T4P_LEGACY_SAVES
extern void NGRestoreTimerDisplayState(int16_t global_inc, uint16_t global_pos, int32_t global_hide,
                                       int16_t local_inc, uint16_t local_pos, int32_t local_hide);
#endif

// Granular per-record restore for the Windows-format slot records in chunk
// 0x8007 (log 421): a type-0x2f record carries one timer's run state, a
// type-0x30 record one timer's display state.
extern void NGRestoreTimerRunState(bool global_timer, int16_t increment);
extern void NGRestoreTimerShowState(bool global_timer, uint16_t position, int32_t hide);

extern bool NGProcessGlobalTriggers(int32_t selected_inventory_object_id);

extern void NGDrawPhase();
// Savegame support for in-flight NG item movement (T4Plus chunk 0x8445). NG
// actions 30-35 set a per-item "remaining units / speed / repeat" that
// NGHandleItemMovement() carries out over many frames; none of it used to be
// saved, so a moving or endlessly-looping item froze on reload. See the block
// comment at the bottom of trng_extra_state.cpp.
#define NG_ITEM_MOVEMENT_SAVE_WORDS 14

// TRNG's SECOND mover, for PARAM_MOVE_ITEM records that carry a gravity or
// speed profile or a direction relative to the item's own facing (see the block
// comment above NGStartItemProfileMovement in trng_extra_state.cpp). It is a
// different integrator with its own state, so it gets its own savegame chunk
// (0x845D) rather than widening 0x8445 - which would desync every save written
// before it. Since log 1143 only the moves chunk 0x8007 cannot carry go there
// (count | NG_ITEM_MOVEMENT_CHUNK_V2; see NGRestoreProfileMovingItemSaveData).
#define NG_ITEM_PROFILE_MOVEMENT_SAVE_WORDS 14

extern bool NGItemMovementNeedsProfileMover(uint16_t flags, uint16_t direction);
extern bool NGStartItemProfileMovement(uint32_t item_num, const struct NG_MOVE_ITEM *record, uint16_t param_id);
extern bool NGStartStaticProfileMovement(uint32_t static_num, const struct NG_MOVE_ITEM *record, uint16_t param_id);

extern int32_t NGGetProfileMovingItemCount();
extern bool NGGetProfileMovingItemSaveData(int32_t index, uint16_t *out_item, uint16_t *out_words);
extern void NGRestoreProfileMovingItemSaveData(uint16_t item, const uint16_t *words, bool v2);

// TRNG interop for in-flight item movement: a move is a progressive-action
// record of type 13 there, not a chunk (log 611). Synthesised into chunk
// 0x8007 on save, converted back on load.
struct NGProgressiveAction;
extern void NGSetStaticMoveParamId(uint32_t static_num, uint16_t param_id);
extern int32_t NGSynthesizeStaticMovementRecords(NGProgressiveAction *out, int32_t max_records);
extern void NGRestoreStaticMovementFromProgressiveRecord(const NGProgressiveAction *rec);
extern int32_t NGSynthesizeItemMovementRecords(NGProgressiveAction *out, int32_t max_records);
extern bool NGRestoreItemMovementFromProgressiveRecord(const NGProgressiveAction *rec);

extern int32_t NGGetMovingItemCount();
extern bool NGGetMovingItemSaveData(int32_t index, uint16_t *out_item, uint16_t *out_words);
// Chunk 0x8445 layout version (log 658). The chunk's COUNT word carries
// NG_ITEM_MOVEMENT_CHUNK_V2 when every entry's flags word follows the v2 rules:
// 0x80 marks a lane-1 entry and, on it, 0x20 is lane 1's param flag; on a lane-0
// entry 0x10/0x20/0x40 are the lane-0 / lane-1 / vertical param flags. Older
// chunks (no bit) used 0x10 for BOTH the lane-1 marker (620) and the lane-0
// param flag (629); NGMovementEntryIsLane1Legacy() decides those from content.
#define NG_ITEM_MOVEMENT_CHUNK_V2 0x8000
#define NG_ITEM_MOVEMENT_LANE1_ENTRY 0x80
extern void NGRestoreMovingItemSaveData(uint16_t item, const uint16_t *words, bool lane1_entry);
#if T4P_LEGACY_SAVES
extern bool NGMovementEntryIsLane1Legacy(const uint16_t *words, bool item_seen_before);
#endif

// T4P_DEBUG_MOVEITEM="<item>[,<item>...]" (or "all"): trace every point at which
// an item's NG movement is ARMED, RESTORED or TURNS AROUND, with the item's y at
// that moment. A looping vertical move oscillates about wherever it was armed,
// so "where was the item when this was armed" is the whole story for a lift that
// travels the right distance between the wrong two heights - the distance comes
// from the trigger, the anchor comes from the position, and only the trace
// distinguishes them.
extern void NGDebugTraceItemMovement(const char *what, int32_t item_id);
extern void NGDebugOverrideMoveRecord(uint16_t id, struct NG_MOVE_ITEM *record);

// The same thing for STATICS, moved by flipeffect 166. Statics share the item
// NG_MOVEMENT_INFO layout exactly, so the payload is identical - only the table
// and its index (an NG static id) differ.
#define NG_STATIC_MOVEMENT_SAVE_WORDS NG_ITEM_MOVEMENT_SAVE_WORDS

extern int32_t NGGetMovingStaticCount();
extern bool NGGetMovingStaticSaveData(int32_t index, uint16_t *out_static, uint16_t *out_words);
extern void NGRestoreMovingStaticSaveData(uint16_t static_id, const uint16_t *words);

// Per-item transparency set by NG action 53 ("Enemy. Mesh. Set for <#>enemy the
// (E)transparency level"). It lives only in ng_items_extradata, so before this
// it was lost on every save: Movement At The Monastery uses it to fade out the
// PULLEY that stands in for Yeshe's dangling legs, and on reload the object's
// 2086-unit chain came back fully opaque, hanging through the whole room.
extern int32_t NGGetFadeOverrideCount();
extern bool NGGetFadeOverrideSaveData(int32_t index, uint16_t *out_item, uint16_t *out_fade);
extern void NGRestoreFadeOverride(uint16_t item, uint16_t fade);

// ---------------------------------------------------------------------------
// Parameters=PARAM_SET_CAMERA (NG block 0x1b, category 6) + flipeffect 214,
// "Camera. Set for (E) time the camera mode of <&>parameters".
//
//   Syntax: IdSetCamera, Flags (FSCAM_), DistanceCam, VOrientCam, HOrientCam,
//           SpeedCamera        (script manual 1.2.2.7, page 400)
//
// Every field but the id may be IGNORE, meaning "keep the value the level's
// own CUST_CAMERA (or the engine default) already supplies" - so this is a
// TEMPORARY OVERRIDE LAYER over `MOD_LEVEL_CAMERA_INFO`, not a write to it.
// The (E) is a `#TIME_LIST_128#` duration in seconds.
//
// **CORRECTED 2026-09-03 (log 519): TRBiohazard DOES fire 214.** The claim here
// used to be "no installed level fires flipeffect 214 - checked positively";
// three savegames in script level 10 ("The Chase") carry chunk
// 0x845F with record 1 running and an ENDLESS duration, which only a real 214
// with (E)==0 can produce. A static sweep of that game's 16 `.tr4` floordata
// (85 flipeffect entries, none 214) and all 349 TriggerGroups still does not
// show where from, so the dispatch is reached by a route those two scans cannot
// see - treat "no level fires this" here as UNKNOWN, not as false.
// `NGSetCameraStart` logs through NGLog so the next occurrence names itself.
//
// Exercise it with `T4P_DEBUG_FORCE_FLIPEFFECT="<frame>:214,<record>,<seconds>"`
// and cancel it with `...:215,0,0`.

// FSCAM_ constants (manual, "FSCAM_ constants").
#define FSCAM_DISABLE_COMBAT_CAM 0x0001
#define FSCAM_DISABLE_LOOK_CAM   0x0002

extern bool NGRegisterSetCameraRecord(uint32_t level, const uint16_t *words, uint32_t word_count);
extern bool NGSetCameraStart(uint16_t record_id, int32_t seconds);
extern void NGSetCameraStop(void);
extern void NGUpdateSetCamera();
extern void NGResetSetCamera();

// The camera reads these instead of MOD_LEVEL_CAMERA_INFO's fields directly, so
// an active PARAM_SET_CAMERA can shadow them without disturbing the level's own
// configuration.
extern int32_t NGGetChaseCameraDistance();
extern int32_t NGGetChaseCameraVerticalOrientation();
extern int32_t NGGetChaseCameraHorizontalOrientation();
extern int32_t NGGetCameraSpeed();
extern bool NGSetCameraDisablesCombatCam();

// Savegame support (T4Plus chunk 0x845F): the override is timed, so a save
// taken while one is running has to come back with it running.
extern bool NGGetSetCameraSaveState(uint16_t *out_record, uint16_t *out_frames);
extern void NGRestoreSetCameraSaveState(uint16_t record, uint16_t frames);

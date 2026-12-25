#pragma once

enum NGGlobalTriggerTypes {
	GT_USED_INVENTORY_ITEM = 0x0001,
	GT_SCREEN_TIMER_REACHED = 0x0002,
	GT_ENEMY_KILLED = 0x0003,
	GT_LARA_HP_LESS_THAN = 0x0004,
	GT_LARA_HP_HIGHER_THAN = 0x0005,
	GT_USED_BIG_MEDIPACK = 0x0006,
	GT_USED_LITTLE_MEDIPACK = 0x0007,
	GT_USING_BINOCULAR = 0x0008,
	GT_DAMAGE_BAR_LESS_THAN = 0x0009,
	GT_LARA_POISONED = 0x000a,
	GT_CONDITION_GROUP = 0x000b,
	GT_DISTANCE_FROM_ITEM = 0x000c,
	GT_COLLIDE_ITEM = 0x000d,
	GT_COLLIDE_SLOT = 0x000e,
	GT_COLLIDE_CREATURE = 0x000f,
	GT_LOADED_SAVEGAME = 0x0010,
	GT_SAVED_SAVEGAME = 0x0011,
	GT_COLLIDE_STATIC_SLOT = 0x0012,
	GT_DISTANCE_FROM_STATIC = 0x0013,
	GT_LARA_HOLDS_ITEM = 0x0014,
	GT_VSCROLL_COMPLETE = 0x0015,
	GT_VSCROLL_LAST_VISIBLE = 0x0016,
	GT_GAME_KEY1_COMMAND = 0x0017,
	GT_GAME_KEY2_COMMAND = 0x0018,
	GT_KEYBOARD_CODE = 0x0019,
	GT_FMV_COMPLETED = 0x001a,
	GT_TITLE_SCREEN = 0x001b,
	GT_ELEVATOR_STOPS_AT_FLOOR = 0x001c,
	GT_ELEVATOR_STARTS_FROM_FLOOR = 0x001d,
	GT_BEFORE_SAVING_VARIABLES = 0x001e,
	GT_AFTER_RELOADING_VARIABLES = 0x001f,
	GT_ALWAYS = 0x0020,
	GT_TRNG_G_TIMER_EQUALS = 0x0021,
	GT_TRNG_L_TIMER_EQUALS = 0x0022,
	GT_KEYPAD_SHOWED = 0x0023,
	GT_KEYPAD_REMOVED = 0x0024,
	GT_NO_ACTION_ON_ITEM = 0x0025,
	GT_COMPLETED_SCALING_ON_ITEM = 0x0026,
	GT_SELECTED_INVENTORY_ITEM = 0x0027,
	GT_CREATED_NEW_ITEM = 0x0028,
	GT_PICKED_UP_ITEM = 0x0029,
};

#define GTD_IGNORE_HEIGHT 0x40000000

enum NGGlobalTriggerFlags {
	FGT_SINGLE_SHOT = 0x0001,
	FGT_NOT_TRUE = 0x0002,
	FGT_PUSHING_COLLISION = 0x0004,
	FGT_DISABLED = 0x0008,
	FGT_REMOVE_INPUT = 0x0010,
	FGT_SINGLE_SHOT_RESUMED = 0x0020,
	FGT_REPLACE_MANAGEMENT = 0x0040,
	FGT_HIDE_IN_DEBUG = 0x2000,
	FGT_PAUSE_ONE_SHOT = 0x4000
};

extern bool NGExecuteSingleGlobalTrigger(int32_t global_trigger_id, int32_t selected_inventory_object_id);
// The key types (GT_GAME_KEY1/2_COMMAND, GT_KEYBOARD_CODE), run by S_UpdateInput on
// the keys as pressed when the game's own frame armed the read; returns the word.
extern bool ng_key_global_triggers_armed;
extern int32_t NGProcessKeyGlobalTriggers(int32_t linput);
// A plugin's own GT_ event (TRNG service 16, DLL 0x100cb839); true = a record performed.
extern bool NGDetectedGlobalTriggerEvent(int32_t gt_event, int32_t parameter, bool ignore_parameter);
// GT_FMV_COMPLETED (type 26): this video has just ended (trng_fmv.cpp, log 1268).
extern void NGSetLastCompletedFmv(int32_t number);
// GT_PICKED_UP_ITEM (type 41, TRNG 1.3.1.0): tomb4's pickup routine is called for this object slot (log 1246).
extern void NGNotifyPickedUpItem(int16_t object_number);
// GT_USED_INVENTORY_ITEM evaluated at the moment of use (tomb4.exe patch 0x53); true = a trigger performed.
extern bool NGProcessUsedInventoryItem(int32_t inventory_object_id);

// GT_CREATED_NEW_ITEM (type 40): record every item created at runtime this
// frame so the GlobalTrigger can fire when one of the watched object slot
// spawns. CreateItem() is the only path for dynamic spawns (level-placed items
// never pass through it), so this is exactly TRNG's "new items" set. Reset once
// per frame at NGFrameStart.
extern void NGNotifyItemCreated(int16_t item_number);
extern void NGResetCreatedItemsForFrame();
extern void NGProcessCreatedItems();   // the end of a pass: each one is the found item, and its events
// A same-frame reskin (ABC's FLEP coal bolts: CROSSBOW_BOLT -> slot 509/510)
// records the slot the item was CREATED as, so a GlobalTrigger watching the
// birth slot still matches. No-op if the item was not created this frame.
extern void NGNotifyCreatedItemAliasSlot(int16_t item_number, int16_t birth_slot);
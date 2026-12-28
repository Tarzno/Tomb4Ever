#pragma once

#include <cstdint>
#include <vector>

// ---------------------------------------------------------------------------
// ClassicInventory (Plugin_ClassicInventory) support — data model + parser.
//
// A port of Plugin_ClassicInventory, transcribed in large parts from its source
// (https://github.com/jacquesmn/trng_plugin_classicinventory, release 1.2.0.0;
// a copy is in resources/trng_plugin_classicinventory_src/):
//     Tomb Raider Next Generation Plugin - Classic Inventory
//     Copyright (C) 2018 Jacques Niemand
//     GNU General Public License, version 3 or (at your option) any later version.
// Adapted for Tomb4Plus in 2026 (this file, trng_classic_inventory.cpp,
// ../newinv.cpp and the CUST_CINV_* reader in trng_script_parser.cpp; log 991).
// It replaces TR4's flat/linear inventory with the classic multi-ring wheel that
// ABC and MatM ship. See docs/classicinventory-port-plan.md for the full spec.
//
// Phase 2 (this file): parse and store the level's CUST_CINV_* configuration and
// the plugin defaults, and expose a debug dump to verify offline. The ring
// renderer that consumes this is Phase 3.
// ---------------------------------------------------------------------------

// Ring ids — mirror the plugin's ring::RingId (ring.h).
#define NG_CINV_RING_CONTEXT    (-2)
#define NG_CINV_RING_NONE        0
#define NG_CINV_RING_OPTIONS     1
#define NG_CINV_RING_DOCUMENTS   2
#define NG_CINV_RING_INVENTORY   3
#define NG_CINV_RING_WEAPONS     4
#define NG_CINV_RING_ITEMS       5
#define NG_CINV_RING_MISC1       6
#define NG_CINV_RING_MISC5      10
#define NG_CINV_MAX_RING_ID     10

#define NG_CINV_MAX_ITEMS      256
#define NG_CINV_ANIM_TYPE_COUNT  7   // ItemAnimationType runs 1..6 (item.h)

// CUST_CINV_TEXT (cat 14): one of the plugin's text slots (text.h TextType).
// x / y in micro units (0..1000 of the screen), size = FT_ flags (0, 0x10
// LITTLE_ALWAYS, 0x80 SIZE_ATOMIC_CHAR), colour = FC_ number, align = FTS_ flags,
// line_height in micro units (what a second text at the same spot is moved down by).
struct NGCinvTextConfig {
	int16_t x, y;
	int16_t size;
	int16_t colour;
	uint16_t align;
	int16_t line_height;
	bool enabled;
};
#define NG_CINV_TEXT_RING_NAME          1
#define NG_CINV_TEXT_ITEM_NAME_IDLE     2
#define NG_CINV_TEXT_ITEM_DESC_IDLE     3
#define NG_CINV_TEXT_ITEM_AMMO_IDLE     4
#define NG_CINV_TEXT_ITEM_QTY_IDLE      5
#define NG_CINV_TEXT_ITEM_NAME_ACTIVE   6
#define NG_CINV_TEXT_ITEM_DESC_ACTIVE   7
#define NG_CINV_TEXT_ITEM_AMMO_ACTIVE   8
#define NG_CINV_TEXT_ITEM_QTY_ACTIVE    9
#define NG_CINV_TEXT_EXAMINE_1         10
#define NG_CINV_TEXT_EXAMINE_2         11
#define NG_CINV_TEXT_EXAMINE_3         12
#define NG_CINV_TEXT_ACTION_MENU       13
#define NG_CINV_TEXT_ACTION_MENU_HIGHLIGHT 14
#define NG_CINV_TEXT_CONTEXT_ACTION    15
#define NG_CINV_TEXT_SPECIAL_ACTION    16   // a passport page's action
#define NG_CINV_TEXT_NAV_UP_LEFT       17   // a ring lies above (IdleState)
#define NG_CINV_TEXT_NAV_UP_RIGHT      18
#define NG_CINV_TEXT_NAV_DOWN_LEFT     19   // a ring lies below
#define NG_CINV_TEXT_NAV_DOWN_RIGHT    20
#define NG_CINV_TEXT_NAV_LEFT          21
#define NG_CINV_TEXT_NAV_RIGHT         22
#define NG_CINV_TEXT_TYPE_COUNT        23

// The plugin's SfxType (sound.h): which inventory event a sound belongs to.
#define NG_CINV_SFX_INVENTORY_OPEN  1
#define NG_CINV_SFX_INVENTORY_CLOSE 2
#define NG_CINV_SFX_RING_ROTATE     3
#define NG_CINV_SFX_RING_CHANGE     4
#define NG_CINV_SFX_ITEM_ACTIVATE   5
#define NG_CINV_SFX_ITEM_ACTIVE     6   // no inventory default: only an item's own record plays
#define NG_CINV_SFX_ITEM_CANCEL     7
#define NG_CINV_SFX_MENU_CHANGE     8
#define NG_CINV_SFX_LOAD_AMMO       9
#define NG_CINV_SFX_COMBINE         10
#define NG_CINV_SFX_SEPARATE        11
#define NG_CINV_SFX_FAIL            12
#define NG_CINV_SFX_TYPE_COUNT      13
#define NG_CINV_SFX_UNSET           ((int16_t)-32768)

// The plugin's ItemActionType (item.h) and the per-action flags of
// CUST_CINV_ITEM_ACTION (ItemActionFlag).
#define NG_CINV_ACTION_USE           1
#define NG_CINV_ACTION_EQUIP         2
#define NG_CINV_ACTION_CHOOSE_AMMO   3
#define NG_CINV_ACTION_COMBINE       4
#define NG_CINV_ACTION_SEPARATE      5
#define NG_CINV_ACTION_EXAMINE       6
#define NG_CINV_ACTION_LOAD_GAME     7
#define NG_CINV_ACTION_SAVE_GAME     8
#define NG_CINV_ACTION_STATISTICS    9
#define NG_CINV_ACTION_OPTIONS       10
#define NG_CINV_ACTION_CONTROLS      11
#define NG_CINV_ACTION_EXIT_TO_TITLE 12
#define NG_CINV_ACTION_CUSTOM        13
#define NG_CINV_ACTION_TYPE_COUNT    14
#define NG_CINV_ACTION_FLAG_CONFIRM  1   // in the record's own flags word: a single action still shows its menu
#define NG_CINV_ACTION_FLAG_DISABLE  2
#define NG_CINV_ACTION_FLAG_REPLACE  4
#define NG_CINV_ACTION_FLAG_INSTANT  8
#define NG_CINV_ACTION_FLAG_CONTEXT_HIDE_QTY 16

// Plugin-made items (CINV_ITEM_NEW1.., script ids 0 and up): an inventory item
// that is not one of tomb4's. Its INV_ index is id + 120, the plugin's own
// "item index" (the timer of its flipeffects); newinv.h reserves the slots.
#define NG_CINV_NEW_ITEM_FIRST_INDEX 120
#define NG_CINV_NEW_ITEM_COUNT       16

// CUST_CINV_COMBO (cat 19) records of a level.
#define NG_CINV_MAX_COMBO_RECORDS 32
#define NG_CINV_QTY_UNSET ((int16_t)-32768)
// CUST_CINV_AMMO (cat 18) records of a level: which ammunition a weapon takes, what its
// pickup brings, how it is loaded (log 1261).
#define NG_CINV_MAX_AMMO_WITH_WEAPON 24
#define NG_CINV_MAX_AMMO_PAIRS (NG_CINV_MAX_AMMO_WITH_WEAPON + 3)
struct NGCinvAmmoPair {      // the plugin's ItemAmmo
	int16_t ammo;            // INV_ index
	int16_t qty;             // qty_with_weapon; negative = makes the ammunition unlimited
	int8_t bit;              // tomb4's own pair: W_AMMO1..3 in the weapon's flags; else 0
	int16_t loaded_cg, load_tg, unload_tg;   // the level's groups, -1 = none
};

// CUST_CINV_CHEATS (cat 17) and the plugin's three built-in cheats (log 895:
// cheat.cpp, setup_cheats and customize_cheats, the same code in all five
// builds the installed games ship). A cheat belongs to one item: with that item
// selected on the ring and every one of its keys held (DirectInput codes, the
// keyboard array TRNG hands the plugin), it runs once per visit to the inventory.
#define NG_CINV_CHEAT_KEY_COUNT      10
#define NG_CINV_MAX_CHEAT_RECORDS    16   // 9-word groups per level
#define NG_CINV_MAX_CHEATS           (3 + NG_CINV_MAX_CHEAT_RECORDS)
#define NG_CINV_RECORD_CATEGORIES    27   // CUST_CINV 1 .. CUST_CINV_DEBUG 26, for NGCinvRecordIsRead
#define NG_CINV_CHEAT_BUILTIN_NONE   0
#define NG_CINV_CHEAT_BUILTIN_BITS   1    // large medipack + B I T S: every key / puzzle / pickup / quest item ...
#define NG_CINV_CHEAT_BUILTIN_GUN    2    // small medipack + G U N: every weapon, unlimited ammunition ...
#define NG_CINV_CHEAT_BUILTIN_HELP   3    // Load + H E L P: flipeffect 4, the next level
#define NG_CINV_CHEAT_HINT_NONE      1
#define NG_CINV_CHEAT_HINT_COMPASS   2    // COMPASS_TRANSPARENT: the needle goes half transparent while it could be entered
struct NGCinvCheat {
	int16_t inv_index;
	int16_t keys[NG_CINV_CHEAT_KEY_COUNT];   // 0 = no key; a code of 255 or more is never held (input.cpp key_active)
	int16_t hint_type;
	int16_t enabled_cg;    // -1: Lara faces exactly north (cheat::facing_north)
	int16_t action_tg;     // -1: no TriggerGroup (the built-in action, if any, alone)
	int8_t builtin;        // NG_CINV_CHEAT_BUILTIN_*
	bool active;           // armed when the inventory opens, cleared once it ran
};

// CUST_CINV_MAP (cat 25, log 895): an item whose model carries one marker mesh
// per destination; the item's actions, in the plugin's order, are the markers'.
#define NG_CINV_MAX_MAP_ITEMS        8
#define NG_CINV_MAX_MAP_MARKERS      16
struct NGCinvMapMarker {
	int16_t mesh;          // mesh index in the item's model
	int16_t orient[3];     // the item's ACTIVE orientation while this marker is shown, degrees (IGNORE = 0)
};
struct NGCinvMap {
	int16_t inv_index;
	bool cancelable;       // the inventory key leaves the map (default true)
	int32_t marker_count;
	NGCinvMapMarker marker[NG_CINV_MAX_MAP_MARKERS];
};

// What the groups of an item's CUST_CINV_ITEM_ACTION record put on one action, in their
// order (log 1263; the plugin reads one record per item, log 984): customize_item_action wraps the action's `enabled` and `action` functions anew for each
// group (the same two wrappers in all five builds; 1.2.0.1 0x10049f70 and 0x1004a090).
#define NG_CINV_MAX_ACTION_CHAIN   6
struct NGCinvActionChain {
	bool disabled;               // DISABLE: not offered, until a later group has a condition with REPLACE
	bool own_test_off;           // a condition with REPLACE: the action's own test (ammunition to choose, a partner) is not asked
	bool own_fn_off;             // a TriggerGroup with REPLACE: the action's own function does not run
	uint8_t cg_count, tg_count;
	int16_t cg[NG_CINV_MAX_ACTION_CHAIN];   // all must be true; the first that is not ends the asking
	int16_t tg[NG_CINV_MAX_ACTION_CHAIN];   // all run
};

// CUSTOM item actions (type 13) in record order: unlike every other type, each
// group of a CUST_CINV_ITEM_ACTION record adds a new one (customize_item_action).
#define NG_CINV_MAX_CUSTOM_ACTIONS   32
struct NGCinvCustomAction {
	int16_t inv_index;
	int16_t type;          // 13 CUSTOM, or a number the plugin does not define (log 939): one per item and number
	int16_t name_str, context_str, sort_index;
	uint8_t flags;
	NGCinvActionChain chain;
	int8_t seq;            // its place among the item's record actions (see NGCinvItemActionList)
	int8_t replace_tr4;    // see NGCinvListActionUse: 1 for a CUSTOM action, always
};

// One group of a CUST_CINV_COMBO record as the script has it (INV_ indices; -1 = IGNORE).
// trng_cinv_combo.cpp lays the level's over the plugin's own 53 combinations.
struct NGCinvComboRecord {
	int16_t first, second, final_item, extra;
	int16_t vice_versa, separable, enabled;   // 1 = CINV_TRUE, 0 = CINV_FALSE
	int16_t combine_tg, separate_tg;
};

// Script IGNORE as it appears in SCRIPT.DAT: a single 0xffff word (== -1 read as
// int16_t). The plugin treats -1 as "use default" for every field consumed here
// (camera coords test `!= -1`; non-negative fields test `>= 0`; -1 satisfies
// neither), so a single sentinel is correct across the board.
#define NG_CINV_IGNORE ((int16_t)-1)

// One group of a CUST_CINV_ITEM_MODEL record (customize_item_model, the same in
// all five shipped builds): which of the item's models it is (ItemModelType) and
// what it is made of. -1 = the script's IGNORE.
#define NG_CINV_MODEL_IDLE   1   // on its ring
#define NG_CINV_MODEL_ACTIVE 2   // taken out of it
#define NG_CINV_MODEL_PICKUP 3   // the spinning picture of an item just picked up
#define NG_CINV_MAX_MODEL_GROUPS 128
struct NGCinvModelGroup {
	int16_t inv_index;
	int16_t type;
	int16_t slot;
	int16_t sprite;           // a picture of a sprite slot, for PICKUP only
	int16_t size_x, size_y;   // ... its size in thousandths of the screen
	int16_t mesh_mask;
};

// One of an item's models with everything resolved.
struct NGCinvModel {
	int32_t slot;         // -1 = the item has none in this level
	uint32_t mesh_mask;
	int32_t sprite;       // -1 = the model is drawn
	int32_t size_x, size_y;
	bool by_level;        // a record gave the slot
};

// Per-item ClassicInventory config, indexed by our INV_ index. Fields carry
// NG_CINV_IGNORE (or 0 for scale) when the script did not set them.
struct NGCinvItemConfig {
	int16_t ring_id;        // CUST_CINV_ITEM_RING (cat 4): NG_CINV_IGNORE = default classification
	int16_t sort_index;     // CUST_CINV_ITEM_RING: NG_CINV_IGNORE = the item's default index (NGCinvRingPlacement)
	bool ring_rec;          // a CUST_CINV_ITEM_RING record named the item (the plugin reads the FIRST one only)
	int16_t name_str;       // CUST_CINV_ITEM (cat 3)
	int16_t desc_str;       // CUST_CINV_ITEM
	// CUST_CINV_ITEM_DISPLAY (cat 6), IDLE (Type==1) group
	int16_t pos_x, pos_y, pos_z;          // game units (1024 = 1 sector)
	int16_t orient_x, orient_y, orient_z; // degrees
	int16_t tilt;                         // degrees
	uint16_t scale;                       // percent; 0 = default
	// CUST_CINV_ITEM_DISPLAY, PICKUP (Type==5) group — the plugin's pickup
	// notifier (render.cpp draw_pickups). pos is a SCREEN position in TRNG
	// micro units (0-1000 across each screen dimension; plugin default
	// 850,850), scale is percent of the plugin's base draw distance 0x300
	// (bigger percent = bigger on screen), fade is the spin-in/out alpha ramp.
	int16_t pickup_pos_x, pickup_pos_y;   // micro units; NG_CINV_IGNORE = default
	int16_t pickup_orient_x, pickup_orient_y, pickup_orient_z; // degrees; NG_CINV_IGNORE = default
	uint16_t pickup_scale;                // percent; 0 = default
	int16_t pickup_fade;                  // 0/1; NG_CINV_IGNORE = default (on)
	// CUST_CINV_ITEM_DISPLAY, the ACTIVE (2), CONTEXT (3) and EXAMINE (4) groups:
	// the pose an item moves to when it is activated, while CHOOSE AMMO / COMBINE is
	// up, and while it is examined. Same units as the IDLE group above.
	struct {
		int16_t pos_x, pos_y, pos_z;
		int16_t orient_x, orient_y, orient_z;
		int16_t tilt;
		uint16_t scale;                   // percent; 0 = default
	} disp[3];
	// Spin / PosIgnoreAnim / OrientIgnoreAnim per display type (IDLE, ACTIVE,
	// CONTEXT, EXAMINE). -1 = no record of that type set it (the plugin's default:
	// spin on, both "ignore" flags off). A record always writes the two ignore
	// flags (the plugin assigns them unconditionally), and the spin only when the
	// field is >= 0 - so a flag >= 0 also means "the level has a record of this type".
	int8_t disp_spin[4];
	int8_t disp_pos_ignore_anim[4];
	int8_t disp_orient_ignore_anim[4];
	// CUST_CINV_ITEM_ANIMATION (cat 8), indexed by the plugin's ItemAnimationType.
	struct {
		bool present;          // a record named this type
		int16_t anim_index;    // relative to the item slot's first animation
		int16_t frame_start, frame_end;
		bool wait_for_motions;
	} anim[NG_CINV_ANIM_TYPE_COUNT];
	// CUST_CINV_ITEM_SFX (cat 10), indexed by the plugin's SfxType: the sound this
	// item plays for an event INSTEAD of the inventory's own. NG_CINV_SFX_UNSET =
	// no record (the inventory's sound plays); a record with a negative sound
	// silences the event for this item (state.cpp add_sfx returns without a sound).
	int16_t sfx[NG_CINV_SFX_TYPE_COUNT];
	// CUST_CINV_ITEM_QUANTITY (cat 7): what the level changes about the item's
	// quantity (item.h ItemQuantity) - resolved against the item's own defaults by
	// the NGCinvQty* routines (logs 758, 1260). Min / Max are in the engine's units,
	// -1 = not given; qty_pickup is what ONE PICKUP adds, NG_CINV_QTY_UNSET = the
	// plugin's default for the item, negative = the pickup makes it unlimited;
	// qty_unlimited -1 and qty_divider 0 = the item's default. The two TriggerGroups
	// replace the item's getter and setter: each hands the quantity over in TRNG's
	// CurrentValue (-1 = none). `qty_rec` = a record long enough to be applied named
	// the item: an item without a quantity (the burning torch) then has one.
	int32_t qty_rec_min, qty_rec_max;
	int16_t qty_pickup;
	int8_t qty_unlimited;
	int16_t qty_divider;
	int16_t qty_get_tg, qty_set_tg;
	bool qty_rec;
	// CUST_CINV_ITEM (cat 3) named the item - what makes a plugin-made item exist.
	bool item_rec;
	// CUST_CINV_ITEM_ACTION (cat 9), indexed by the plugin's ItemActionType: what
	// the level changes about one of the item's actions (or, for a plugin-made
	// item, the actions it has). `present` = a record named the type.
	struct {
		bool present;
		int16_t name_str, context_str;   // -1 = the action's own text
		int16_t sort_index;              // -1 = unchanged
		int8_t seq;                      // order in which the level's records first named it
		uint8_t flags;                   // NG_CINV_ACTION_FLAG_*
		NGCinvActionChain chain;         // its conditions and TriggerGroups
		int8_t replace_tr4;              // -1 = as the plugin made the action; else what a record set (NGCinvListActionUse)
	} action[NG_CINV_ACTION_TYPE_COUNT];
	bool actions_confirm;            // a single action still shows its menu
	// CUST_CINV_PASSPORT (cat 24): the item is a passport; its page-turn sound.
	bool passport;
	int16_t passport_sound;
	// CUST_CINV_EXAMINE (cat 20, log 901): the level makes the item examinable and
	// gives its examine view up to three texts - script string numbers, split at 358
	// like every plugin string (NGCinvScriptString); -1 = the item's own (EXAMINE2 and
	// EXAMINE3 have texts of their own, everything else none). The plugin reads the
	// FIRST record for an item.
	bool examine_rec;
	int16_t examine_text[3];
};

// The plugin's ItemDisplayType / ItemAnimationType values that this port uses.
#define NG_CINV_DISPLAY_IDLE    1
#define NG_CINV_DISPLAY_ACTIVE  2
#define NG_CINV_DISPLAY_CONTEXT 3
#define NG_CINV_DISPLAY_EXAMINE 4
#define NG_CINV_ANIM_SELECTED   1   // loops while the item is selected and idle
#define NG_CINV_ANIM_ACTIVATE   2
#define NG_CINV_ANIM_CANCEL     4
#define NG_CINV_ANIM_PASSPORT_PAGE2 5   // a passport's page 1 -> 2 (reversed for 2 -> 1)
#define NG_CINV_ANIM_PASSPORT_PAGE3 6   // page 2 -> 3
// The plugin's DurationType values (CUST_CINV_DURATION, cat 11).
#define NG_CINV_DURATION_INVENTORY_OPEN 1
#define NG_CINV_DURATION_RING_ROTATE    2
#define NG_CINV_DURATION_RING_CHANGE    3
#define NG_CINV_DURATION_ITEM_ACTIVATE  4
#define NG_CINV_DURATION_ITEM_SPIN      5
#define NG_CINV_DURATION_COUNT          6

// One item's display configuration of one type with everything resolved: the
// plugin's default for the type, its per-item setup tweak, then the level's
// CUST_CINV_ITEM_DISPLAY record field by field (a field left IGNORE keeps the
// value beneath it - the record REPLACES a field, it does not add to it).
struct NGCinvDisplay {
	float pos_x, pos_y, pos_z;           // item units, in the ring-rim frame (after the tilt)
	float orient_x, orient_y, orient_z;  // degrees, applied X then Y then Z
	float tilt;                          // degrees, about the rim's X before the position
	float scale;                         // 1.0 = the inventory's item base size
	bool spin;                           // the selected item turns while idle
	bool pos_ignore_anim;                // do not apply the animation frame's root offset
	bool orient_ignore_anim;             // do not apply the animation frame's root rotation
	bool level_set;                      // the level has a record of this display type for the item
};
void NGCinvResolveDisplay(int16_t inv_index, int32_t display_type, NGCinvDisplay* out);

struct NGCinvConfig {
	bool present;    // any CUST_CINV_* seen for this level (level uses the plugin)
	bool enabled;    // CUST_CINV (cat 1); default true when present

	// CUST_CINV_DISPLAY (cat 12)
	int32_t ring_radius;      // default 800
	int32_t item_base_size;   // default 16384
	bool ring_rotate_lock;    // default true
	bool always_show_ammo;    // default false

	// CUST_CINV_CAMERA (cat 15), "open" view (the one the ring is seen through).
	int32_t camera_fov;                 // degrees; default 80
	int32_t cam_pos_open_x, cam_pos_open_y, cam_pos_open_z;  // default (0, -210, 700)
	int32_t cam_tgt_open_x, cam_tgt_open_y, cam_tgt_open_z;  // default (0,  -70,   0)
	int32_t cam_pos_closed_x, cam_pos_closed_y, cam_pos_closed_z;  // default (0, -2000, 800): where the opening starts
	int32_t cam_tgt_closed_x, cam_tgt_closed_y, cam_tgt_closed_z;  // default (0,   -70,   0)
	int32_t ring_change_pitch;          // degrees; default 40

	// CUST_CINV_RING (cat 2): per-ring name string; NG_CINV_IGNORE = default name.
	int16_t ring_name_str[NG_CINV_MAX_RING_ID + 1];

	// CUST_CINV_SFX (cat 13): per-event sound-sample override; -1 = engine default.
	// Indexed by the plugin's SfxType enum (1=open,2=close,3=rotate,4=change,
	// 5=item_activate,6=item_cancel,...); we consume open/close/rotate/select.
	int16_t sfx[16];

	// CUST_CINV_TEXT (cat 14), indexed by NG_CINV_TEXT_*.
	NGCinvTextConfig text[NG_CINV_TEXT_TYPE_COUNT];

	// CUST_CINV_COMBO (cat 19): the Enabled / Separable fields of a record that
	// names a pair tomb4 already combines (INV_ indices; -1 = field left IGNORE).
	// Kitten and Shadow of Darkness switch crossbow + lasersight off this way.
	NGCinvComboRecord combo[NG_CINV_MAX_COMBO_RECORDS];
	int32_t combo_count;

	// CUST_CINV_AMMO (cat 18): how much of an ammunition a WEAPON PICKUP brings
	// (ItemAmmo::qty_with_weapon), where the level changes the plugin's default -
	// negative = it makes that ammunition unlimited -, ammunition the weapon does not
	// take by itself, and the groups that say and do the loading (log 1261).
	struct {
		int16_t weapon, ammo;   // INV_ indices
		int16_t qty;            // NG_CINV_QTY_UNSET = the plugin's
		int16_t loaded_cg, load_tg, unload_tg;   // -1 = tomb4's flags
	} ammo_with_weapon[NG_CINV_MAX_AMMO_WITH_WEAPON];
	int32_t ammo_with_weapon_count;

	// CUST_CINV_DURATION (cat 11), in frames, indexed by NG_CINV_DURATION_*.
	// Defaults 18 / 10 / 14 / 10 / 120 (setup.cpp).
	int16_t duration[NG_CINV_DURATION_COUNT];

	// CUST_CINV_LIGHTING (cat 16): the point IN THE LEVEL whose lighting the ring
	// items are drawn with. The plugin moves Lara there (offset around a circle of
	// `light_radius` by each item's ring angle), recalculates the engine's
	// lighting and draws with it, so the inventory takes the colour of a chosen
	// spot - ABC's compass lid is green because of this. Only the level's FIRST
	// record counts, and only with all five values (log 958); without one the ring
	// is lit from the plugin's default spot in the brightest room - the merge is
	// NGCinvLightingLocation, the only reader of these fields.
	int32_t light_room;
	int32_t light_x, light_y, light_z;
	int32_t light_radius;
	bool light_rec_seen;    // the level's first CUST_CINV_LIGHTING has been met
	bool light_rec_valid;   // ... and it had its five values, so it is applied

	// CUST_CINV_CHEATS (cat 17): the raw 9-word groups (ItemId, Key1..Key5,
	// HintType, EnabledCGroup, ActionTGroup), applied over the built-in cheats
	// by NGCinvBuildCheats.
	int16_t cheat_rec[NG_CINV_MAX_CHEAT_RECORDS][9];
	int32_t cheat_rec_count;
	bool cheat_rec_seen;   // the level's first CUST_CINV_CHEATS record has been read

	// CUST_CINV_MAP (cat 25).
	NGCinvMap maps[NG_CINV_MAX_MAP_ITEMS];
	int32_t map_count;

	// CUSTOM actions of CUST_CINV_ITEM_ACTION, in record order.
	NGCinvCustomAction custom_actions[NG_CINV_MAX_CUSTOM_ACTIONS];
	int32_t custom_action_count;

	// CUST_CINV_DEBUG (cat 26): the Roll key inside the inventory opens the
	// plugin's DebugState (log 945). Default off (InventoryDebug()).
	bool debug_enabled;

	// The records NGCinvRecordIsRead has let through, one bit per category and key
	// (log 984): key 0 = the level's record, an item id + 121 (1..248), a ring / type id.
	uint32_t record_seen[NG_CINV_RECORD_CATEGORIES][8];

	NGCinvItemConfig items[NG_CINV_MAX_ITEMS];

	// CUST_CINV_ITEM_MODEL (cat 5): the groups of the level's records in their
	// order, applied by NGCinvResolveModel (log 1260).
	NGCinvModelGroup model_rec[NG_CINV_MAX_MODEL_GROUPS];
	int32_t model_rec_count;
};

// Which CUST_CINV_* records the plugin reads (log 984; all five shipped builds).
// The plugin keeps every record of the level, but applies most of them by looking
// one up (find_customize_command, inlined in each build's customize_inventory):
// the FIRST record of a category for an item, or for the level - its NG_Center
// help says so for every category: "You can use one such command per item per
// level". A later record is never read, and neither is a later one after a first
// that its reader then refuses as too short.
//   1.1.1.0 and later (all games but TRBiohazard): categories 1, 2 and 11-15, 26
//     are applied as each record arrives, every one (customize_phase1; 1.2.0.1
//     `0x10039210`); 3-10, 18, 20-25 first per item id (-120..127, not -1); 16, 17,
//     19 the level's first.
//   1.1.0.0 (TRBiohazard; customize_inventory `0x1002d6d0`, no per-record call):
//     EVERY category through the lookup - 1, 12, 15, 16, 17, 19, 26 the level's
//     first; 2 per ring 1..10, 11 per type 1..5, 13 per 1..12, 14 per 1..20 (an id
//     outside is never read); the item categories as above.
// Call it once per ClassicInventory record, in script order, before reading it;
// false: skip the record (logged).
bool NGCinvRecordIsRead(int32_t level, int32_t category, int32_t nargs, int16_t arg0);

// Maps a ClassicInventory plugin CINV_ITEM_ id (signed, see the plugin's own
// .script constants) to Tomb4Plus's INV_ enum index (newinv.h): id + 120 for
// the whole stock list, -120 (UZI) .. -2 (EXAMINE3) - including
// CLOCKWORK_BEETLE -7 and its two combos, which the plugin calls COMBO2 / COMBO1
// and the engine MECHANICAL_SCARAB / WINDING_KEY (log 716; the comment that
// stood here until log 895 still said those three were refused) - and
// id + 120 for the plugin-made items NEW1.. (ids 0 and up). Returns -1 for
// NONE and for anything outside both ranges.
int16_t NGMapClassicInventoryItemId(int16_t cinv_item_id);

// Resolves our INV_ index (newinv.h) to a tomb4 object slot via
// inventry_objects_list, or -1 out of range. The 700-series flipeffects
// (NGCinvFlipEffect) receive their item argument ALREADY in this space, not
// as the signed CINV_ITEM_ id: the plugin's own cbFlipEffectMine converts
// its script-facing "Timer" through item_index_to_item_id() before touching
// the ECS, and that "item_index" is 0-based from the enum's first entry
// exactly like our INV_ enum (confirmed against the already-shipped flip 704
// switch, whose case values - 8=shotgun ammo1, 9=shotgun ammo2, ... -
// are literally 0-based positions counted from the plugin's UZI=0, matching
// NGMapClassicInventoryItemId's "+120" bridge with no further shift needed).
int16_t NGCinvInvIndexToObjectNumber(int16_t inv_index);

// Lifecycle / access.
void NGCinvResetLevel(int32_t level);        // clear + set plugin defaults
NGCinvConfig* NGCinvForLevel(int32_t level); // storage for the parser (lazily initialised)
const NGCinvConfig* NGCinvCurrent();         // current level if present && enabled, else nullptr
bool NGCinvActive();                         // == (NGCinvCurrent() != nullptr)

// Parser setters (called from trng_script_parser.cpp). Each marks the level present.
void NGCinvSetEnabled(int32_t level, bool enabled);
void NGCinvSetRingName(int32_t level, int16_t ring_id, int16_t name_str);
// CUST_CINV_LIGHTING: `nargs` is the record's value count. Returns false for a record
// after the level's first (the plugin reads only that one).
bool NGCinvSetLighting(int32_t level, int32_t nargs, int32_t room, int32_t x, int32_t y, int32_t z, int32_t radius);
// The plugin's default lighting spot for the level just loaded (setup_lighting); called
// from NGLevelSetup, after the rooms and items are in place.
void NGCinvLightingLevelStart();
// Where the ring is lit from now: the default spot, overridden by the level's record.
// false = the plugin moves nothing (no default spot, or a negative room / x / z / radius).
bool NGCinvLightingLocation(int32_t *room_index, int32_t *x, int32_t *y, int32_t *z, int32_t *radius);
void NGCinvSetItemRing(int32_t level, int16_t inv_index, int16_t ring_id, int16_t sort_index);
void NGCinvSetItemName(int32_t level, int16_t inv_index, int16_t name_str, int16_t desc_str);
void NGCinvSetItemDisplayIdle(int32_t level, int16_t inv_index,
                              int16_t px, int16_t py, int16_t pz,
                              int16_t ox, int16_t oy, int16_t oz,
                              int16_t tilt, uint16_t scale);
void NGCinvSetItemDisplayOther(int32_t level, int16_t inv_index, int32_t display_type,
                               int16_t px, int16_t py, int16_t pz,
                               int16_t ox, int16_t oy, int16_t oz,
                               int16_t tilt, uint16_t scale);
void NGCinvSetText(int32_t level, int16_t type, int16_t x, int16_t y, int16_t size,
                   int16_t colour, int16_t align, int16_t line_height, int16_t enabled);
const char* NGCinvItemDescription(int32_t inv_index);
// display_type NG_CINV_DISPLAY_IDLE / _ACTIVE; the raw script words of the record.
void NGCinvSetItemDisplayFlags(int32_t level, int16_t inv_index, int32_t display_type,
                               int16_t pos_ignore_anim, int16_t orient_ignore_anim, int16_t spin);
void NGCinvSetItemAnimation(int32_t level, int16_t inv_index, int16_t type,
                            int16_t anim_index, int16_t frame_start, int16_t frame_end,
                            int16_t wait_for_motions);
void NGCinvSetDuration(int32_t level, int16_t type, int16_t frames);
void NGCinvSetItemDisplayPickup(int32_t level, int16_t inv_index,
                                int16_t px, int16_t py,
                                int16_t ox, int16_t oy, int16_t oz,
                                uint16_t scale, int16_t fade);
void NGCinvSetDisplay(int32_t level, int16_t radius, int16_t base_size,
                      int16_t rotate_lock, int16_t always_ammo);
// CUST_CINV_CAMERA's fourteen words: fov, closed position and target, open position and
// target, the pitch of a ring change.
void NGCinvSetCamera(int32_t level, const int16_t w[14]);
void NGCinvSetSfx(int32_t level, int16_t type_id, int16_t sound_id);
void NGCinvSetItemSfx(int32_t level, int16_t inv_index, int16_t type_id, int16_t sound_id);
void NGCinvSetCombo(int32_t level, const NGCinvComboRecord &record);
void NGCinvSetItemQuantity(int32_t level, int16_t inv_index, int16_t qty_min, int16_t qty_max,
                           int16_t qty_pickup, int16_t supports_unlimited, int16_t divider,
                           int16_t get_tg, int16_t set_tg);

// --- The plugin's items as it sets them up (setup.cpp), log 758 --------------
// Does the item exist in this level? A tomb4 item only when its object slot is
// in the level (setup_tr4_item: "skip if not present"); a plugin-made item
// when the level's script makes it. An item that does not exist is on no ring
// and no trigger can change it.
bool NGCinvItemExists(int32_t inv_index);
// Where the item sits: its ring, its sort index and its place in the plugin's
// creation order (the tie-break of the ring's stable sort). False when the
// item does not exist. The default sort index is the item's position among
// the items of its DEFAULT ring that exist in the level, in setup_items order;
// a CUST_CINV_ITEM_RING record replaces ring and index in that same space.
bool NGCinvRingPlacement(int32_t inv_index, int32_t *ring, int32_t *sort, int32_t *rank);
// The plugin's quantity of an item (item.h ItemQuantity): what its triggers and
// conditions read and write. -1 = unlimited. Get returns 0 for an item without
// a quantity; the three writers return false when nothing changed.
#define NG_CINV_QTY_UNLIMITED (-1)
bool NGCinvQtyDefined(int32_t inv_index);
int32_t NGCinvQtyGet(int32_t inv_index);
bool NGCinvQtySet(int32_t inv_index, int32_t qty);
bool NGCinvQtyIncrease(int32_t inv_index, int32_t qty);
bool NGCinvQtyDecrease(int32_t inv_index, int32_t qty);
void NGCinvQtyExchange(bool begin);   // around the steps of one combination
// The level's record makes the quantity something else than what the engine counts
// (a TriggerGroup that says it, or a divider), so the engine's own list of what Lara
// holds cannot be asked whether the item is on its ring (log 1260).
bool NGCinvQtyIsLevels(int32_t inv_index);
bool NGCinvQtyHasRecord(int32_t inv_index);
bool NGCinvHasAmmoRecord(int32_t level, int16_t weapon_inv);   // the plugin reads a weapon's first record only
void NGCinvSetAmmoPair(int32_t level, int16_t weapon_inv, int16_t ammo_inv, int16_t qty, int16_t loaded_cg, int16_t load_tg, int16_t unload_tg);
// item.cpp get_loaded_ammo / load_ammo / unload_ammo and inventory.cpp build_ammo_ring,
// for any item the level has (log 1261). Ruled = a record of the current level gives the
// weapon an ammunition of its own or groups; every other weapon is tomb4's.
int32_t NGCinvAmmoPairs(int32_t weapon_inv, NGCinvAmmoPair *out);   // out[NG_CINV_MAX_AMMO_PAIRS]
bool NGCinvAmmoRuled(int32_t weapon_inv);
int32_t NGCinvPairLoaded(int32_t weapon_inv);                       // the loaded ammunition's INV_ index, -1 = none
void NGCinvPairLoad(int32_t weapon_inv, int32_t ammo_inv, bool unload_first);
void NGCinvSetItemAction(int32_t level, int16_t inv_index, int16_t type, int16_t name_str, int16_t context_str,
                         int16_t sort_index, int16_t flags, int16_t enabled_cg, int16_t action_tg);
void NGCinvSetItemActionsConfirm(int32_t level, int16_t inv_index);
void NGCinvAddItemModel(int32_t level, const NGCinvModelGroup &group);
void NGCinvSetPassport(int32_t level, int16_t inv_index, int16_t page_sound);

// CUST_CINV_CHEATS (cat 17, log 895). The plugin applies the level's FIRST record
// only (setup.cpp find_customize_command), with every 9-word group in it: Begin
// says whether this record is that one.
bool NGCinvBeginCheatRecord(int32_t level);
void NGCinvAddCheatGroup(int32_t level, const int16_t w[9]);
// The cheats of the current level: the three built-in ones on the items the
// level has (setup_cheats), then the record's groups - a group whose item and
// five keys match a cheat changes it, any other adds one (customize_cheats).
int32_t NGCinvBuildCheats(NGCinvCheat *out, int32_t max);

// CUST_CINV_MAP (cat 25, log 895): the first record per item counts. Begin is
// false for a later one; markers with a negative mesh are skipped, as in the plugin.
bool NGCinvBeginMapRecord(int32_t level, int16_t inv_index, int16_t cancelable);
void NGCinvAddMapMarker(int32_t level, int16_t inv_index, int16_t mesh, int16_t ox, int16_t oy, int16_t oz);
const NGCinvMap *NGCinvItemMap(int32_t inv_index);   // nullptr: not a map in this level
// The map marker last shown per item: the plugin's GLOBAL save block
// (inventory_data.map_marker_active[], kept across levels; private chunk 0x8470 here).
int32_t NGCinvMapMarkerSaved(int32_t inv_index);     // -1 = none
void NGCinvSetMapMarkerSaved(int32_t inv_index, int32_t marker);
int32_t NGCinvWriteMapMarkers(int16_t *out, int32_t max_pairs);   // (inv_index, marker) pairs, returns the count
void NGCinvRestoreMapMarkers(const int16_t *pairs, int32_t count);
void NGCinvResetMapMarkers();                        // a new game

// CUST_CINV_COMPASS (cat 22) and CUST_CINV_STOPWATCH (cat 23), log 1258: meshes of an
// item's model that turn by themselves, a compass's pointers and a watch's hands
// (trng_cinv_pointers.cpp). The readers take the whole record, the item id first.
enum { NG_CINV_AXIS_X, NG_CINV_AXIS_Y, NG_CINV_AXIS_Z };   // CINV_AXIS_
struct NGCinvMeshTurn {
	int16_t angle;
	int32_t axis;
	bool is_pointer;       // a compass pointer: the cheats' hint draws it half transparent
};
void NGCinvReadCompassRecord(int32_t level, int16_t inv_index, const int16_t *words, int32_t count);
void NGCinvReadStopwatchRecord(int32_t level, int16_t inv_index, const int16_t *words, int32_t count);
void NGCinvPointersOpen();                           // the inventory opens
void NGCinvPointersUpdate(uint32_t frames);          // once a frame while it is open; the game's clock in frames
NGCinvMeshTurn NGCinvMeshTurnOf(int32_t inv_index, int32_t mesh);
// The turn at rest of the current level's compass needle for a heading of Lara's (log 1351); false = that mesh points at a target or turns otherwise.
bool NGCinvCompassTurn(int32_t heading, int32_t mesh, int32_t *turn);

// CUST_CINV_HEALTH (cat 21), log 1259: items that change Lara's hit points, air and
// poison, the two medipacks among them (trng_cinv_health.cpp). The reader takes the
// whole record, the item id first.
enum { NG_CINV_SLOW_HEALTH = 1, NG_CINV_SLOW_AIR = 2 };   // the plugin's AXN_HEALTH_UPDATE, AXN_AIR_UPDATE
struct NGCinvSlowChange {
	uint16_t type;
	uint16_t frames;       // left
	float per_frame;
	float rest;
};
void NGCinvReadHealthRecord(int32_t level, int16_t inv_index, const int16_t *words, int32_t count);
bool NGCinvItemHasHealthRecord(int32_t inv_index);
bool NGCinvItemHealthUse(int32_t inv_index, int32_t entry);   // the entry is a USE that a record (not the item itself) gives the effect
bool NGCinvHealthAddsUse(int32_t inv_index);         // the item has no USE but for the record: it comes first
bool NGCinvUseHealth(int32_t inv_index, bool silent);         // true = used; silent: Lara says nothing when it is refused
void NGCinvUseOwnAction(int32_t inv_index, bool *binoculars_up);   // trng_cinv_use.cpp (log 1261): what the plugin does itself with a used item
void NGCinvMedipackKeys(bool large_down, bool small_down);    // the keys 9 and 0
void NGCinvHealthBars(int32_t inv_index, bool *health, bool *air);   // the bars shown with the selected item
void NGCinvHealthFrame();                            // once a game cycle: the changes spread over time
void NGCinvHealthLevelStart();
const std::vector<NGCinvSlowChange> &NGCinvSlowChanges();
void NGCinvRestoreSlowChanges(const std::vector<NGCinvSlowChange> &changes);

// The map's state while the level runs (MapData): the marker shown, whether it
// is active (only then is its mesh drawn - on the ring too), and the orientation
// it wrote into the item's ACTIVE display. Reset at every level start.
struct NGCinvMapState {
	int16_t inv_index;
	int32_t marker;
	bool marker_active;
	bool orient_set;
	float orient[3];
};
void NGCinvMapLevelStart();
NGCinvMapState *NGCinvMapStateOf(int32_t inv_index);   // nullptr: not a map in this level

// CUST_CINV_DEBUG (log 945). customize_debug: one argument; a value that is not
// negative switches the debug view on when it is CINV_TRUE (1), off otherwise.
void NGCinvSetDebug(int32_t level, int16_t enabled);
// What DebugState changes that lives as long as the level (the plugin's
// entities are built at the level's start): the inventory's item base size and
// each item's display configs, IDLE..EXAMINE. Kept as amounts ADDED to what the
// script resolves (NGCinvResolveDisplay adds them), reset at every level start.
// The camera and the ring radius are the inventory's live values and belong to
// newinv.cpp (they go back to the configured ones whenever the ring opens).
enum { NG_CINV_DBG_PX, NG_CINV_DBG_PY, NG_CINV_DBG_PZ, NG_CINV_DBG_OX, NG_CINV_DBG_OY, NG_CINV_DBG_OZ,
       NG_CINV_DBG_TILT, NG_CINV_DBG_SCALE, NG_CINV_DBG_COUNT };
void NGCinvDebugLevelStart();
float *NGCinvDebugDisplayEdit(int32_t inv_index, int32_t display_type);   // nullptr: no such item / type
float *NGCinvDebugBaseSizeEdit();

// CUSTOM actions (type 13): each group of a CUST_CINV_ITEM_ACTION record adds one.
void NGCinvAddCustomAction(int32_t level, int16_t inv_index, int16_t name_str, int16_t context_str,
                           int16_t sort_index, int16_t flags, int16_t enabled_cg, int16_t action_tg);
// The item's actions in the plugin's component order (what a map's markers are
// matched to): its one default action from setup_<ITEM> (if it has one), then
// CHOOSE AMMO, COMBINE and SEPARATE for every item the setup made (not for a
// plugin-made one, which is created after them), then what the level's records
// added - a type the item lacked, or a CUSTOM action. Each entry is a type, or
// -1 - k for the k-th CUSTOM action of custom_actions[].
#define NG_CINV_MAX_ITEM_ACTIONS 24
int32_t NGCinvItemActionList(int32_t inv_index, int32_t *out, int32_t max);
// What one entry of that list is: it has something to run (the plugin's
// `action` function), it is enabled, its name.
bool NGCinvListActionRuns(int32_t inv_index, int32_t entry);
bool NGCinvListActionEnabled(int32_t inv_index, int32_t entry);
const char *NGCinvListActionName(int32_t inv_index, int32_t entry);
int32_t NGCinvRunActionGroups(int32_t inv_index, int32_t entry);        // the action's TriggerGroups in their order; how many
uint8_t NGCinvListActionFlags(int32_t inv_index, int32_t entry);
// log 939 (REPLACE, and the actions a record adds to an item):
int32_t NGCinvListActionSortIndex(int32_t inv_index, int32_t entry);   // a record's SortIndex, -1 = none
bool NGCinvItemHasAction(int32_t inv_index, int32_t type);              // a record of the level names this action of the item
int32_t NGCinvItemDefaultAction(int32_t inv_index);                    // the one action the plugin's setup gives the item (0 = none)
void NGCinvListActionUse(int32_t inv_index, int32_t entry, bool *own_function_runs, bool *handed_to_tomb4);

// Settings= SET_DISABLE_CHEATS (0x0001) - what the plugin's cheats_enabled() tests.
bool NGScriptCheatsDisabled();

// CUST_CINV_ITEM_ACTION for the current level. Enabled = no record switched the
// action off (DISABLE), and the condition groups it has hold.
bool NGCinvActionEnabled(int32_t inv_index, int32_t type);
// The level's own text for the action / for its context line, or nullptr.
const char* NGCinvActionName(int32_t inv_index, int32_t type);
const char* NGCinvActionContext(int32_t inv_index, int32_t type);
// While `keep` is on, an action's conditions are asked once and the answer stands, until a
// call with `anew` (log 1263: the action menu is built every frame here).
void NGCinvKeepConditions(bool keep, bool anew);
// The same with the action's own test, which comes first (log 1263).
bool NGCinvActionOffered(int32_t inv_index, int32_t type, bool own_test);
// Has a record put a TriggerGroup on the action (an NGCinvItemActionList entry)?
bool NGCinvActionHasGroup(int32_t inv_index, int32_t entry);
bool NGCinvActionsConfirm(int32_t inv_index);
// A script string by the plugin's index rule (script.cpp get_string): up to 358
// the level's classic table, above it an NG extra string. nullptr if empty.
const char* NGCinvScriptString(int32_t index);
// CUST_CINV_EXAMINE (log 901).
void NGCinvSetItemExamine(int32_t level, int16_t inv_index, int16_t text1, int16_t text2, int16_t text3);
// This level's EXAMINE record names the item: it has an Examine action beside the others.
bool NGCinvItemHasExamineRecord(int32_t inv_index);
// The string number this level's EXAMINE record puts in examine text slot 1..3, or -1.
int32_t NGCinvExamineTextIndex(int32_t inv_index, int32_t slot);
// One of an item's models (NG_CINV_MODEL_*); a type no record gives is the IDLE one.
// False when there is nothing to draw in this level.
bool NGCinvResolveModel(int32_t inv_index, int32_t type, NGCinvModel *out);
// The object slot of its IDLE model.
int32_t NGCinvItemModelSlot(int32_t inv_index);
// Plugin-made items: is this INV_ index one, and has the current level made it?
bool NGCinvGetNewItemQtys(int32_t out[NG_CINV_NEW_ITEM_COUNT]);          // true if any is not 0
void NGCinvRestoreNewItemQtys(const int32_t in[NG_CINV_NEW_ITEM_COUNT]);
void NGCinvResetNewItemQtys();                                           // a new game
bool NGCinvIsNewItem(int32_t inv_index);
bool NGCinvNewItemDefined(int32_t inv_index);
bool NGCinvItemIsPassport(int32_t inv_index);
int32_t NGCinvPassportSound(int32_t inv_index);
// The actions of a plugin-made item, in menu order (sort index, then record
// order): fills `types` and returns the count of enabled ones.
int32_t NGCinvNewItemActions(int32_t inv_index, int32_t *types, int32_t max_types);

// The plugin's pickup rule for WEAPONS and AMMUNITION (action.cpp pickup_item,
// which the plugin patches over tomb4's picked_up_object). True when it handled
// the object; false = not a weapon or ammunition, or the ClassicInventory is not
// active - tomb4's own rule applies.
bool NGCinvPickedUpObject(int16_t object_number);

// What combines in the ring inventory (trng_cinv_combo.cpp, log 1262): the plugin's own table
// and the level's CUST_CINV_COMBO. Is COMBINE / SEPARATE offered for an item?
bool NGCinvComboOffered(int32_t inv);
bool NGCinvSeparateOffered(int32_t inv);
// The combine ring for the item that is out, in the plugin's order; returns the count.
int32_t NGCinvComboRing(int32_t active, int16_t *out, int32_t max);
// Combine the item that is out with the picked one / take one apart. False = they do not fit;
// `result` = the item whose ring is shown next (-1 = none).
bool NGCinvComboTry(int32_t active, int32_t picked, int16_t *result);
bool NGCinvComboSeparate(int32_t active, int16_t *result);
void NGCinvDebugDumpCombos();

// The sound an item's own CUST_CINV_ITEM_SFX record gives an event:
// NG_CINV_SFX_UNSET when it has none, else the sound id (negative = silent).
int16_t NGCinvItemSfx(int32_t inv_index, int32_t type_id);

// CUST_CINV_ITEM (cat 3) name override for one INV_ index, or nullptr when the
// current level set none (or the plugin is not active there).
//
// The plugin builds every item's label from its own `ItemData::name`
// (script::ScriptString), which setup_tr4_item() seeds from the tomb4
// inventory-object string index and CUST_CINV_ITEM then REPLACES
// (setup.cpp customize_item -> `item_data.name = ScriptString(name_stridex)`).
// That is the only way a game can rename a FIXED inventory slot per level: the
// classic script has no `Crowbar=` record, so tomb4's own name for the slot is
// the one global [Strings] entry (#90 for the crowbar) and nothing else.
// TRBiohazard renames the crowbar to "Crowbar" in "The Locomotion" this way
// (its global #90 reads "Machete", the earlier level's re-skin of the same
// slot).
//
// Index space is the plugin's own ScriptString split (script.cpp
// get_string()): 0..358 is the level's COMBINED classic string table
// (standard + PSX + PC, exactly what GetCustomStringForTextID indexes), and
// anything above that is NG-extra string (index - 359).
const char* NGCinvItemName(int32_t inv_index);

// Sound-sample override for a plugin SfxType (1=open,2=close,3=rotate,4=change,...),
// or -1 if the current level didn't customise it. Reads the current level's config.
int16_t NGCinvSfx(int32_t type_id);   // NG_CINV_SFX_UNSET = no record; a negative id = silent
const char *NGCinvRingName(int32_t ring_id);

// Default ring an item's GAME object_number belongs to, per the plugin's default
// setup (weapons/ammo/equipment -> INVENTORY, puzzles/keys/pickups/quest/examine/
// waterskins/beetle -> ITEMS, memcard load/save -> OPTIONS). Overridden by
// CUST_CINV_ITEM_RING when the level sets one.
int32_t NGCinvDefaultRing(int32_t object_number);

// Back-compat: existing newinv.cpp per-item render-scale reader (linear view).
uint16_t NGGetClassicInventoryItemScale(int16_t inv_index);

// Effective pickup-notifier pose for one INV_ index at the current level:
// plugin defaults (pos 850,850 micro units; scale 100; fade on) merged with
// the plugin's own per-item setup tweaks (a baked table transcribed from
// setup.cpp) and then the level's CUST_CINV_ITEM_DISPLAY Type==5 overrides.
void NGCinvPickupDisplay(int16_t inv_index, int32_t* pos_x_micro, int32_t* pos_y_micro,
                         int32_t* scale_percent, bool* fade);

// Base orientation of the pickup notifier, in the plugin's own terms.
//
// ClassicInventory does NOT reuse the level's `Puzzle=`/`Key=` inventory
// rotation here. Every item's PICKUP display inherits IDLE, whose orient is
// (0,0,0), and only the ~45 STOCK items whose setup_ function calls
// set_tr4_pickup_orientation() take the TR4 inventory-object angles
// (setup.cpp). `use_tr4_orient` reports which of the two an item is; the three
// orient values are the level's CUST_CINV_ITEM_DISPLAY Type==5 overrides in
// DEGREES, or NG_CINV_IGNORE where the script left them alone.
void NGCinvPickupOrientation(int16_t inv_index, bool* use_tr4_orient,
                             int16_t* orient_x_deg, int16_t* orient_y_deg, int16_t* orient_z_deg);

// T4P_DEBUG_CINV_DUMP: print the parsed config for the current level (rings,
// per-item ring assignment/display, and the display/camera settings).
void NGCinvDebugDump();

// The plugin's own flipeffect triggers (700-series, from its open source:
// Plugin_ClassicInventory.cpp cbFlipEffectMine). Timer = the TR4
// inventory-object INDEX (0-118, the same table invobj_types mirrors);
// Extra = the quantity where one applies.
//   700 increase qty   701 decrease qty   702 set qty   703 set unlimited
//   704 set qty 0 (remove from inventory) 705-707 open-at-item  708 notifier
// Only what an installed level uses is implemented (ABC: 704). Returns true
// when the flip number was recognised and handled.
bool NGCinvFlipEffect(int32_t flip_number, int32_t timer, int32_t extra);

// --- Plugin-private item quantities ----------------------------------------
// Most ClassicInventory items proxy their quantity straight to an engine
// counter (`lara.num_*`), which is why flip 700-704 can just poke those. THREE
// do not: the plugin gives COMPASS, MEMCARD_LOAD_INV and MEMCARD_SAVE_INV a
// quantity that lives only in its OWN savegame block
// (`MyData.Save.Global.inventory_data.item_qty[]`, setup.cpp
// setup_COMPASS/_MEMCARD_LOAD_INV/_MEMCARD_SAVE_INV) - there is no engine-side
// count for "do you have the save floppy". This mirrors that store.
//
// Why it matters: the plugin builds each ring by walking its items and
// skipping any whose quantity is 0 ("exclude items with zero quantity",
// inventory.cpp), so setting one of these to 0 REMOVES that entry from the
// ring. TRBiohazard's Nightmare mode uses exactly that - flip 704 on item 26
// (MEMCARD_SAVE_INV) at level start - to take Save Game out of the options
// ring, leaving the typewriters (which simulate the save KEY via TRNG
// flipeffect 53) as the only way to save.
//
// CORRECTED in log 724 (review round 2, entry 7). This comment used to say the
// state is per level load and deliberately not saved, because the plugin
// re-seeds all three to 1 in `cbInitLoadNewLevel`. It does - and then TRNG
// gives the plugin its GLOBAL save block back (`cbLoadMyData`, "called when a
// savegame will be loaded (but also when lara move from a level to another)"),
// and `item_qty[]` is in that block. So the quantities survive a savegame load
// and a level change, and only the title level / a New Game start from 1.
// Here: `NGLevelSetup` resets them for the title level and before a savegame
// restore, a level change keeps them, and chunk 0x8465 (file saves only, never
// a hub block - it is global, not per level) carries them in a savegame.
void NGCinvResetItemQuantities();
bool NGCinvGetPrivateQtys(int32_t out[3]);
void NGCinvRestorePrivateQtys(const int32_t in[3]);
bool NGCinvItemQtyIsPluginPrivate(int16_t inv_index);
int32_t NGCinvGetItemQty(int16_t inv_index);
void NGCinvSetItemQty(int16_t inv_index, int32_t qty);

// True when this item must be left out of its ring entirely (quantity 0).
// Only ever true for the three plugin-private items above.
bool NGCinvItemHidden(int16_t inv_index);

// ClassicInventory condition 103, "the item is the selected one". The plugin
// keeps `item_id_selected` in its own saved block and writes it when the
// inventory closes; NGCinvSetSelectedInvItem is the same publish, called when
// the inventory loop ends (log 797), and it uses the engine's INV_ item index rather
// than the plugin's signed item id (the two differ by a constant, so the
// comparison is identical).
//
// `handled` distinguishes a condition of the plugin's six (100 - 105, all
// answered since log 983) from any other number, which the trigger group
// dispatcher keeps reporting.
bool NGCinvCondition(int32_t condition_number, int32_t object, int32_t extra, bool *handled);
void NGCinvSetSelectedInvItem(int16_t inv_item);
int16_t NGCinvGetSelectedInvItem();
void NGCinvResetSelectedInvItem();         // a level start: selection, last used item, a pending 707
// Condition 104's `item_id_used` (log 983): set when a visit ends by an item's
// action (newinv.cpp, the close), cleared at every opening; -1 = none.
void NGCinvSetUsedInvItem(int16_t inv_item);
int16_t NGCinvGetUsedInvItem();
// Flipeffect 707 asked the next ring to take its selected item out at once:
// true once, on the ring's first idle frame (newinv.cpp).
bool NGCinvTakeActivateOnOpen();
// trng_script_parser.cpp: the game ships the plugin build of 2019-06 (1.1.0.0,
// TRBiohazard) - its item-action record, and a few routines, differ.
bool NGCinvPluginHasOldActionRecord();
int32_t NGCinvSelectedRing();              // newinv.cpp: the ring the inventory opens on
void NGCinvSetSelectedRing(int32_t ring);
bool NGCinvHasLevelAction(int32_t inv_index, int32_t type);   // a level record gave the item this action, and it is enabled

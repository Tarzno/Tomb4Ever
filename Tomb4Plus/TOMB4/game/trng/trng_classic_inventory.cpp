// Portions transcribed from Plugin_ClassicInventory
// (https://github.com/jacquesmn/trng_plugin_classicinventory, release 1.2.0.0),
// Copyright (C) 2018 Jacques Niemand, GNU General Public License version 3 or
// later; adapted for Tomb4Plus in 2026. See trng_classic_inventory.h.

#include "../../tomb4/pch.h"
#include "trng_classic_inventory.h"

#include <cstdio>
#include <cstring>
#include <cstdlib>

#include "trng_script_parser.h"   // MAX_NG_LEVELS
#include "../gameflow.h"          // gfCurrentLevel
#include "../objects.h"           // game object-slot enum for default-ring classification
#include "../newinv.h"            // INV_ indices for the pickup-notifier baseline table
#include "../../tomb4/tomb4plus/t4plus_inventory.h" // T4Plus{Get,Set}InventoryCount, T4ShowObjectPickup
#include "trng.h"                 // NGLog
#include "trng_triggergroup.h"    // NGTriggerGroupFunction (action condition groups)

// ---------------------------------------------------------------------------
// Storage. Lazily initialised per level: the first setter/access for a level
// resets it to the plugin defaults, so levels that never use the plugin cost
// nothing and never report present=true. Matches the parse-once lifecycle of
// the gameflow reader.
// ---------------------------------------------------------------------------
static NGCinvConfig g_cinv[MAX_NG_LEVELS];
static bool g_cinv_inited[MAX_NG_LEVELS];

int16_t NGMapClassicInventoryItemId(int16_t cinv_item_id) {
	// NEW1.. (ids 0 and up): plugin-made items. Their index is id + 120 too -
	// the plugin's own item index - and newinv.h reserves that many INV_ slots.
	if (cinv_item_id >= 0 && cinv_item_id < NG_CINV_NEW_ITEM_COUNT) {
		return (int16_t)(cinv_item_id + NG_CINV_NEW_ITEM_FIRST_INDEX);
	}

	// The plugin's CINV_ITEM_ constants run -120 (UZI) .. -2 (EXAMINE3) in the
	// engine's own INV_ order, so index = id + 120 throughout - including
	// CLOCKWORK_BEETLE -7, its COMBO2 -6 and COMBO1 -5 (113/114/115 =
	// INV_CLOCKWORK_BEETLE / MECHANICAL_SCARAB / WINDING_KEY), which this used
	// to refuse as "not safe to map", dropping every customization for them
	// (scripts/Plugin_ClassicInventory.script in the plugin's source; log 716).
	if (cinv_item_id >= -120 && cinv_item_id <= -2) {
		return (int16_t)(cinv_item_id + 120);
	}

	// NONE (-1), NEW ids past the reserved slots, anything else: not mapped.
	return -1;
}

// --- Plugin-private item quantities ----------------------------------------
// See the header for why only these three items need it. Values mirror the
// plugin's `item_qty[]` entries: 1 = present (its cbInitLoadNewLevel seeds all
// three with 1), 0 = removed from the ring.
//
// Slots 3 and up are the plugin-made items (NEW1.., log 730): customize_item
// gives each one a quantity in the same global table, which starts at 0 - the
// item is not on any ring until a flipeffect of the level gives it (Shadow of
// Darkness sets its passport to 1 with flipeffect 702). Unlike the three above
// they are NOT re-seeded at a level load; they are the plugin's global data and
// travel from level to level and in the savegame (private chunk 0x8466).
static int32_t g_cinv_private_qty[3 + NG_CINV_NEW_ITEM_COUNT] = {1, 1, 1};   // COMPASS, MEMCARD_LOAD, MEMCARD_SAVE, NEW1..

static int32_t cinv_private_slot(int16_t inv_index) {
	if (inv_index >= NG_CINV_NEW_ITEM_FIRST_INDEX && inv_index < NG_CINV_NEW_ITEM_FIRST_INDEX + NG_CINV_NEW_ITEM_COUNT) {
		return 3 + (inv_index - NG_CINV_NEW_ITEM_FIRST_INDEX);
	}
	switch (inv_index) {
		case INV_COMPASS_ITEM:      return 0;
		case INV_MEMCARD_LOAD_ITEM: return 1;
		case INV_MEMCARD_SAVE_ITEM: return 2;
		default:                    return -1;
	}
}

// The plugin-made items' quantities, for the savegame and for a new game.
bool NGCinvGetNewItemQtys(int32_t out[NG_CINV_NEW_ITEM_COUNT]) {
	bool any = false;
	for (int32_t i = 0; i < NG_CINV_NEW_ITEM_COUNT; i++) {
		out[i] = g_cinv_private_qty[3 + i];
		if (out[i] != 0) any = true;
	}
	return any;
}

void NGCinvRestoreNewItemQtys(const int32_t in[NG_CINV_NEW_ITEM_COUNT]) {
	for (int32_t i = 0; i < NG_CINV_NEW_ITEM_COUNT; i++) {
		g_cinv_private_qty[3 + i] = in[i];
	}
}

void NGCinvResetNewItemQtys() {
	for (int32_t i = 0; i < NG_CINV_NEW_ITEM_COUNT; i++) {
		g_cinv_private_qty[3 + i] = 0;
	}
}

bool NGCinvItemQtyIsPluginPrivate(int16_t inv_index) {
	return cinv_private_slot(inv_index) >= 0;
}

void NGCinvResetItemQuantities() {
	for (int32_t i = 0; i < 3; i++) {
		g_cinv_private_qty[i] = 1;
	}
}

// For savegame chunk 0x8465 (log 724). The plugin keeps these in its GLOBAL
// save block (`MyData.Save.Global.inventory_data.item_qty[]`, written with
// NGTAG_GLOBAL_DATA by cbSaveMyData): cbInitLoadNewLevel seeds them to 1 at
// every level load, and TRNG then hands the global block back through
// cbLoadMyData - from the savegame on a load, from the level just left on a
// level change. So a removed Save Game entry stays removed across both.
bool NGCinvGetPrivateQtys(int32_t out[3]) {
	bool any = false;
	for (int32_t i = 0; i < 3; i++) {
		out[i] = g_cinv_private_qty[i];
		if (out[i] != 1)
			any = true;
	}
	return any;
}

void NGCinvRestorePrivateQtys(const int32_t in[3]) {
	// -1 is "unlimited" (flipeffect 703: these three support it); the item is
	// on its ring for any quantity but 0.
	for (int32_t i = 0; i < 3; i++)
		g_cinv_private_qty[i] = in[i] < -1 ? 0 : in[i];
}

int32_t NGCinvGetItemQty(int16_t inv_index) {
	const int32_t slot = cinv_private_slot(inv_index);
	return slot >= 0 ? g_cinv_private_qty[slot] : 0;
}

void NGCinvSetItemQty(int16_t inv_index, int32_t qty) {
	const int32_t slot = cinv_private_slot(inv_index);
	if (slot < 0) {
		return;
	}
	if (qty < -1) {
		qty = 0;
	}
	g_cinv_private_qty[slot] = qty;
}

bool NGCinvItemHidden(int16_t inv_index) {
	if (NGCinvQtyIsLevels(inv_index)) return NGCinvQtyGet(inv_index) == 0;   // log 1260
	const int32_t slot = cinv_private_slot(inv_index);
	return slot >= 0 && g_cinv_private_qty[slot] == 0;
}

int16_t NGCinvInvIndexToObjectNumber(int16_t inv_index) {
	if (inv_index < 0 || inv_index >= NUM_INVOBJ) {
		return -1;
	}
	return inventry_objects_list[inv_index].object_number;
}

void NGCinvResetLevel(int32_t level) {
	if (level < 0 || level >= MAX_NG_LEVELS) {
		return;
	}

	NGCinvConfig &c = g_cinv[level];
	memset(&c, 0, sizeof(c));

	c.present = false;
	c.enabled = true;

	// Defaults from the plugin (setup.cpp / camera.h; see the port plan doc).
	c.ring_radius = 800;
	c.item_base_size = 16384;
	c.ring_rotate_lock = true;
	c.always_show_ammo = false;

	c.camera_fov = 80;
	c.cam_pos_open_x = 0; c.cam_pos_open_y = -210; c.cam_pos_open_z = 700;
	c.cam_tgt_open_x = 0; c.cam_tgt_open_y =  -70; c.cam_tgt_open_z =   0;
	c.cam_pos_closed_x = 0; c.cam_pos_closed_y = -2000; c.cam_pos_closed_z = 800;
	c.cam_tgt_closed_x = 0; c.cam_tgt_closed_y =   -70; c.cam_tgt_closed_z =   0;
	c.ring_change_pitch = 40;

	// CUST_CINV_LIGHTING: unset until a level's own record supplies it.
	c.light_room = -1;
	c.light_x = c.light_y = c.light_z = 0;
	c.light_radius = 0;

	for (int32_t i = 0; i <= NG_CINV_MAX_RING_ID; i++) {
		c.ring_name_str[i] = NG_CINV_IGNORE;
	}

	for (int32_t i = 0; i < 16; i++) {
		c.sfx[i] = NG_CINV_SFX_UNSET;   // no record -> the plugin's default sound for that event
	}

	for (int32_t i = 0; i < NG_CINV_MAX_ITEMS; i++) {
		NGCinvItemConfig &it = c.items[i];
		it.ring_id = NG_CINV_IGNORE;
		it.sort_index = NG_CINV_IGNORE;
		it.name_str = NG_CINV_IGNORE;
		it.desc_str = NG_CINV_IGNORE;
		it.pos_x = it.pos_y = it.pos_z = NG_CINV_IGNORE;
		it.orient_x = it.orient_y = it.orient_z = NG_CINV_IGNORE;
		it.tilt = NG_CINV_IGNORE;
		it.scale = 0;
		it.pickup_pos_x = it.pickup_pos_y = NG_CINV_IGNORE;
		it.pickup_orient_x = it.pickup_orient_y = it.pickup_orient_z = NG_CINV_IGNORE;
		it.pickup_scale = 0;
		it.pickup_fade = NG_CINV_IGNORE;
		for (int32_t t = 0; t < 3; t++) {
			auto &o = it.disp[t];
			o.pos_x = o.pos_y = o.pos_z = NG_CINV_IGNORE;
			o.orient_x = o.orient_y = o.orient_z = NG_CINV_IGNORE;
			o.tilt = NG_CINV_IGNORE;
			o.scale = 0;
		}
		for (int32_t t = 0; t < 4; t++) {
			it.disp_spin[t] = -1;
			it.disp_pos_ignore_anim[t] = -1;
			it.disp_orient_ignore_anim[t] = -1;
		}
		// it.anim[]: memset above = not present, animation 0, frames 0..0, no wait
		for (int32_t t = 0; t < NG_CINV_SFX_TYPE_COUNT; t++) {
			it.sfx[t] = NG_CINV_SFX_UNSET;
		}
		it.qty_rec_min = it.qty_rec_max = -1;
		it.qty_pickup = NG_CINV_QTY_UNSET;
		it.qty_unlimited = -1;
		it.qty_divider = 0;
		it.qty_get_tg = it.qty_set_tg = -1;
		for (int32_t t = 0; t < NG_CINV_ACTION_TYPE_COUNT; t++) {
			it.action[t].name_str = it.action[t].context_str = -1;
			it.action[t].sort_index = -1;
			it.action[t].replace_tr4 = -1;
		}
		it.passport_sound = -1;
		it.examine_rec = false;
		it.examine_text[0] = it.examine_text[1] = it.examine_text[2] = -1;
		// (item.h ItemAnimation's own defaults).
	}

	// setup.cpp setup_text. The colours are the plugin's FC_ numbers, which are
	// PrintString's own (TRNG's PrintText, service 50 at 0x10075483, hands the
	// colour to PrintString unchanged). The three NAME texts are GOLD (6) in all five
	// builds the installed games ship - 1.1.0.0 (TRBiohazard), 1.1.1.0 (Shadow of
	// Darkness, Monastery), 1.2.0.0 (ABC, Kitten, Louvre), 1.2.0.1 (Beyond the Basics,
	// Monkey King), 1.2.0.2 (Cleopatra): the colour is the plugin's enumFC.GOLD, which
	// each build fills with 6 (in 1.2.0.1 0x1009bd6c, set at 0x100601cd). Until log 978 the port drew them in YELLOW (8),
	// carried over from the stock ring's drawer; no installed script changes a name
	// text's colour (Goddess of Time's and Kitten's CUST_CINV_TEXT records are for
	// the count and the description).
	static const NGCinvTextConfig text_default[NG_CINV_TEXT_TYPE_COUNT] = {
		{ 0, 0, 0, 0, 0, 0, false },
		{ 500, 100, 0,    6, 0x8000,  0, true },   //  1 RING_NAME
		{ 500, 900, 0,    6, 0x8000, 45, true },   //  2 ITEM_NAME_IDLE
		{ 500, 945, 0x80, 6, 0x8000, 40, true },   //  3 ITEM_DESC_IDLE
		{ 500, 945, 0x10, 6, 0x8000, 40, true },   //  4 ITEM_AMMO_IDLE
		{ 650, 750, 0x10, 5, 0x4000, 40, true },   //  5 ITEM_QTY_IDLE
		{ 500, 100, 0,    6, 0x8000, 50, true },   //  6 ITEM_NAME_ACTIVE
		{ 500, 150, 0x80, 6, 0x8000, 50, true },   //  7 ITEM_DESC_ACTIVE
		{ 500, 150, 0x10, 6, 0x8000, 50, true },   //  8 ITEM_AMMO_ACTIVE
		{ 500, 150, 0x10, 5, 0x8000, 50, true },   //  9 ITEM_QTY_ACTIVE
		{ 500, 100, 0,    5, 0x8000, 300, true },  // 10 EXAMINE_1
		{ 500, 400, 0,    5, 0x8000, 300, true },  // 11 EXAMINE_2
		{ 500, 700, 0,    5, 0x8000, 300, true },  // 12 EXAMINE_3
		{ 500, 600, 0,    5, 0x8000, 70, true },   // 13 ACTION_MENU
		{ 500, 600, 0,    1, 0x8000, 70, true },   // 14 ACTION_MENU_HIGHLIGHT
		{ 500, 180, 0,    1, 0x8000, 70, true },   // 15 CONTEXT_ACTION
		{ 500, 900, 0,    1, 0x8000, 50, true },   // 16 SPECIAL_ACTION
		{  50, 100, 0,    5, 0x8000,  0, true },   // 17 NAV_UP_LEFT
		{ 950, 100, 0,    5, 0x8000,  0, true },   // 18 NAV_UP_RIGHT
		{  50, 900, 0,    5, 0x8000,  0, true },   // 19 NAV_DOWN_LEFT
		{ 950, 900, 0,    5, 0x8000,  0, true },   // 20 NAV_DOWN_RIGHT
		{  50, 900, 0,    5, 0x8000,  0, true },   // 21 NAV_LEFT
		{ 950, 900, 0,    5, 0x8000,  0, true },   // 22 NAV_RIGHT
	};
	memcpy(c.text, text_default, sizeof(c.text));

	// setup.cpp setup_inventory: InventoryDuration.
	c.duration[NG_CINV_DURATION_INVENTORY_OPEN] = 18;
	c.duration[NG_CINV_DURATION_RING_ROTATE] = 10;
	c.duration[NG_CINV_DURATION_RING_CHANGE] = 14;
	c.duration[NG_CINV_DURATION_ITEM_ACTIVATE] = 10;
	c.duration[NG_CINV_DURATION_ITEM_SPIN] = 120;

	g_cinv_inited[level] = true;
}

static NGCinvConfig *ensure(int32_t level) {
	if (level < 0 || level >= MAX_NG_LEVELS) {
		return nullptr;
	}
	if (!g_cinv_inited[level]) {
		NGCinvResetLevel(level);
	}
	return &g_cinv[level];
}

NGCinvConfig *NGCinvForLevel(int32_t level) {
	return ensure(level);
}

const NGCinvConfig *NGCinvCurrent() {
	NGCinvConfig *c = ensure((int32_t)gfCurrentLevel);
	if (!c || !c->present || !c->enabled) {
		return nullptr;
	}
	return c;
}

bool NGCinvActive() {
	return NGCinvCurrent() != nullptr;
}

// The plugin's record lookup, per build (log 984; the rule is in the header). Read
// in all five builds: the inlined lookup loops of customize_inventory - 1.1.0.0
// `0x1002d6d0`, 1.1.1.0 `0x1002dd10`, 1.2.0.0 `0x100388c0`, 1.2.0.2 `0x10038a80`,
// 1.2.0.1 `0x10038a00` - and the record callback: the four later builds call their
// per-record switch from it (`0x1002e520`, `0x100390d0`, `0x10039290`,
// `0x10039210`; the same 26 cases in each), 1.1.0.0 only stores the record.
bool NGCinvRecordIsRead(int32_t level, int32_t category, int32_t nargs, int16_t arg0) {
	NGCinvConfig *c = ensure(level);
	if (!c || category < 1 || category >= NG_CINV_RECORD_CATEGORIES) {
		return true;   // not a category of the plugin: its own case says so
	}
	const bool build110 = NGCinvPluginHasOldActionRecord();
	const bool item_category = (category >= 3 && category <= 10) || category == 18 || (category >= 20 && category <= 25);
	int32_t key = -1;      // -1: applied record by record
	int32_t lo = 0, hi = 0;
	const char *per = "level";
	if (item_category) {
		lo = -120;   // item::MIN_INVENTORY_ITEM_ID .. MAX_INVENTORY_ITEM_ID, -1 skipped
		hi = 127;
		per = "item";
	} else if (!build110) {
		if (category == 16 || category == 17 || category == 19) {
			key = 0;
		}
	} else {
		switch (category) {
		case 1: case 12: case 15: case 16: case 17: case 19: case 26:
			key = 0;
			break;
		case 2:  lo = 1; hi = 10; per = "ring"; break;
		case 11: lo = 1; hi = 5;  per = "type"; break;
		case 13: lo = 1; hi = 12; per = "type"; break;
		case 14: lo = 1; hi = 20; per = "type"; break;
		default: break;
		}
	}
	if (hi != 0) {
		if (nargs < 1 || arg0 < lo || arg0 > hi || arg0 == -1) {
			NGLog(NG_LOG_TYPE_PRINT, "ClassicInventory: level %d: a CUST_CINV record of category %d for %s id %d, which the plugin never looks up - not read",
			      level, category, per, nargs < 1 ? -1 : (int32_t)arg0);
			return false;
		}
		key = arg0 - lo + 1;
	}
	if (key < 0) {
		return true;
	}
	uint32_t &word = c->record_seen[category][(key >> 5) & 7];
	const uint32_t bit = 1u << (key & 31);
	if (T4P_GETENV("T4P_DEBUG_CINV")) {
		fprintf(stderr, "CINV_RECORD_GATE: level=%d category=%d key=%d %s\n", level, category, key, (word & bit) ? "later - skipped" : "first");
	}
	if (word & bit) {
		if (hi != 0) {
			NGLog(NG_LOG_TYPE_PRINT, "ClassicInventory: level %d: a second CUST_CINV record of category %d for %s id %d - the plugin reads only the first (\"one such command per %s per level\"), and so does the port",
			      level, category, per, (int32_t)arg0, per);
		} else {
			NGLog(NG_LOG_TYPE_PRINT, "ClassicInventory: level %d: a second CUST_CINV record of category %d - the plugin reads only the level's first, and so does the port",
			      level, category);
		}
		return false;
	}
	word |= bit;
	return true;
}

// --- Parser setters --------------------------------------------------------

void NGCinvSetEnabled(int32_t level, bool enabled) {
	NGCinvConfig *c = ensure(level);
	if (!c) return;
	c->present = true;
	c->enabled = enabled;
}

void NGCinvSetRingName(int32_t level, int16_t ring_id, int16_t name_str) {
	NGCinvConfig *c = ensure(level);
	if (!c) return;
	c->present = true;
	// setup.cpp customize_ring: rings 1..10 only, and -1 leaves the name alone.
	if (ring_id >= 1 && ring_id <= NG_CINV_MAX_RING_ID && name_str != NG_CINV_IGNORE) {
		c->ring_name_str[ring_id] = name_str;
	}
}

// The ring's own name, when the level's CUST_CINV_RING record gives one - NULL
// = the plugin's default. A negative id other than -1 makes an empty name
// there (script.cpp get_string() only looks an index up when it is >= 0).
const char *NGCinvRingName(int32_t ring_id) {
	const NGCinvConfig *c = NGCinvCurrent();
	if (!c || ring_id < 1 || ring_id > NG_CINV_MAX_RING_ID) return nullptr;
	const int16_t name_str = c->ring_name_str[ring_id];
	if (name_str == NG_CINV_IGNORE) return nullptr;
	const char *text = NGCinvScriptString(name_str);
	return text ? text : "";
}

void NGCinvSetItemRing(int32_t level, int16_t inv_index, int16_t ring_id, int16_t sort_index) {
	NGCinvConfig *c = ensure(level);
	if (!c) return;
	c->present = true;
	if (inv_index < 0 || inv_index >= NG_CINV_MAX_ITEMS) return;
	// customize_inventory looks up ONE record per item (find_customize_command
	// returns the first), and customize_item_ring drops a record whose ring is
	// not one of the ten - index and all.
	if (c->items[inv_index].ring_rec) return;
	c->items[inv_index].ring_rec = true;
	if (ring_id < 1 || ring_id > NG_CINV_MAX_RING_ID) return;
	c->items[inv_index].ring_id = ring_id;
	if (sort_index >= 0) c->items[inv_index].sort_index = sort_index;
}

void NGCinvSetItemName(int32_t level, int16_t inv_index, int16_t name_str, int16_t desc_str) {
	NGCinvConfig *c = ensure(level);
	if (!c) return;
	c->present = true;
	if (inv_index < 0 || inv_index >= NG_CINV_MAX_ITEMS) return;
	c->items[inv_index].item_rec = true;   // customize_item makes the item whatever its texts are
	if (name_str != NG_CINV_IGNORE) c->items[inv_index].name_str = name_str;
	if (desc_str != NG_CINV_IGNORE) c->items[inv_index].desc_str = desc_str;
}

void NGCinvSetItemDisplayIdle(int32_t level, int16_t inv_index,
                              int16_t px, int16_t py, int16_t pz,
                              int16_t ox, int16_t oy, int16_t oz,
                              int16_t tilt, uint16_t scale) {
	NGCinvConfig *c = ensure(level);
	if (!c) return;
	c->present = true;
	if (inv_index < 0 || inv_index >= NG_CINV_MAX_ITEMS) return;
	NGCinvItemConfig &it = c->items[inv_index];
	if (px != NG_CINV_IGNORE) it.pos_x = px;
	if (py != NG_CINV_IGNORE) it.pos_y = py;
	if (pz != NG_CINV_IGNORE) it.pos_z = pz;
	if (ox != NG_CINV_IGNORE) it.orient_x = ox;
	if (oy != NG_CINV_IGNORE) it.orient_y = oy;
	if (oz != NG_CINV_IGNORE) it.orient_z = oz;
	if (tilt != NG_CINV_IGNORE) it.tilt = tilt;
	// scale: 0xffff (IGNORE) leaves the default 0; the parser already filters it.
	if (scale != 0xffff) it.scale = scale;
}

// The ACTIVE (2), CONTEXT (3) and EXAMINE (4) groups of CUST_CINV_ITEM_DISPLAY.
void NGCinvSetItemDisplayOther(int32_t level, int16_t inv_index, int32_t display_type,
                               int16_t px, int16_t py, int16_t pz,
                               int16_t ox, int16_t oy, int16_t oz,
                               int16_t tilt, uint16_t scale) {
	NGCinvConfig *c = ensure(level);
	if (!c) return;
	c->present = true;
	if (inv_index < 0 || inv_index >= NG_CINV_MAX_ITEMS) return;
	if (display_type < NG_CINV_DISPLAY_ACTIVE || display_type > NG_CINV_DISPLAY_EXAMINE) return;
	auto &o = c->items[inv_index].disp[display_type - NG_CINV_DISPLAY_ACTIVE];
	if (px != NG_CINV_IGNORE) o.pos_x = px;
	if (py != NG_CINV_IGNORE) o.pos_y = py;
	if (pz != NG_CINV_IGNORE) o.pos_z = pz;
	if (ox != NG_CINV_IGNORE) o.orient_x = ox;
	if (oy != NG_CINV_IGNORE) o.orient_y = oy;
	if (oz != NG_CINV_IGNORE) o.orient_z = oz;
	if (tilt != NG_CINV_IGNORE) o.tilt = tilt;
	if (scale != 0xffff) o.scale = scale;
}

// setup.cpp customize_item_display: `pos_ignore_anim = (word == CINV_TRUE)` and the
// same for the orientation flag, assigned for EVERY record of the type; the spin
// only `if (spin >= 0)`. CINV_TRUE is 1.
void NGCinvSetItemDisplayFlags(int32_t level, int16_t inv_index, int32_t display_type,
                               int16_t pos_ignore_anim, int16_t orient_ignore_anim, int16_t spin) {
	NGCinvConfig *c = ensure(level);
	if (!c) return;
	if (inv_index < 0 || inv_index >= NG_CINV_MAX_ITEMS) return;
	if (display_type < NG_CINV_DISPLAY_IDLE || display_type > NG_CINV_DISPLAY_EXAMINE) return;
	const int32_t t = display_type - NG_CINV_DISPLAY_IDLE;
	NGCinvItemConfig &it = c->items[inv_index];
	it.disp_pos_ignore_anim[t] = (pos_ignore_anim == 1) ? 1 : 0;
	it.disp_orient_ignore_anim[t] = (orient_ignore_anim == 1) ? 1 : 0;
	if (spin >= 0) it.disp_spin[t] = (spin == 1) ? 1 : 0;
}

// setup.cpp customize_item_animation: every field but the type keeps its value on -1.
void NGCinvSetItemAnimation(int32_t level, int16_t inv_index, int16_t type,
                            int16_t anim_index, int16_t frame_start, int16_t frame_end,
                            int16_t wait_for_motions) {
	NGCinvConfig *c = ensure(level);
	if (!c) return;
	c->present = true;
	if (inv_index < 0 || inv_index >= NG_CINV_MAX_ITEMS) return;
	if (type < 1 || type >= NG_CINV_ANIM_TYPE_COUNT) return;
	auto &a = c->items[inv_index].anim[type];
	a.present = true;
	if (anim_index != -1) a.anim_index = anim_index;
	if (frame_start != -1) a.frame_start = frame_start;
	if (frame_end != -1) a.frame_end = frame_end;
	if (wait_for_motions != -1) a.wait_for_motions = (wait_for_motions == 1);
}

// setup.cpp customize_text (CUST_CINV_TEXT, cat 14).
void NGCinvSetText(int32_t level, int16_t type, int16_t x, int16_t y, int16_t size,
                   int16_t colour, int16_t align, int16_t line_height, int16_t enabled) {
	NGCinvConfig *c = ensure(level);
	if (!c) return;
	c->present = true;
	if (type < 1 || type >= NG_CINV_TEXT_TYPE_COUNT) return;
	NGCinvTextConfig &t = c->text[type];
	if (x >= 0 && x <= 1000) t.x = x;
	if (y >= 0 && y <= 1000) t.y = y;
	if (size != -1) t.size = size;
	if (colour != -1) t.colour = colour;
	if (align != -1) t.align = (uint16_t)align;
	if (line_height >= 0) t.line_height = line_height;
	if (enabled != -1 && type != NG_CINV_TEXT_ACTION_MENU && type != NG_CINV_TEXT_ACTION_MENU_HIGHLIGHT) {
		t.enabled = (enabled == 1);
	}
}

// The item's description (CUST_CINV_ITEM's second string), or nullptr. An item
// has none unless the level gives it one.
const char *NGCinvItemDescription(int32_t inv_index) {
	const NGCinvConfig *c = NGCinvCurrent();
	if (!c || inv_index < 0 || inv_index >= NG_CINV_MAX_ITEMS) {
		return nullptr;
	}
	const int16_t desc_str = c->items[inv_index].desc_str;
	if (desc_str < 0) {   // -1 = none given; any other negative id names no string
		return nullptr;
	}
	const char *desc = (desc_str <= 358)
		? GetCustomStringForTextID(desc_str)
		: NGGetString((int16_t)((desc_str - 359) | 0x8000));
	if (!desc || !desc[0]) {
		return nullptr;
	}
	return desc;
}

// setup.cpp customize_duration.
void NGCinvSetDuration(int32_t level, int16_t type, int16_t frames) {
	NGCinvConfig *c = ensure(level);
	if (!c) return;
	c->present = true;
	if (type < 1 || type >= NG_CINV_DURATION_COUNT) return;
	if (frames >= 0) c->duration[type] = frames;
}

// ---------------------------------------------------------------------------
// The plugin's built-in display configurations (setup.cpp).
//
// set_default_item_displays gives every item an IDLE display of all zeroes at
// scale 1 and an ACTIVE display that is a copy of THAT (taken before the item's
// own setup routine runs) with pos.z = -200, orient.x += 40 and tilt = -45. The
// item's `setup_<ITEM>` routine then assigns single fields of either. The table
// below is those routines' assignments applied to the two defaults, generated
// from the source; an item that is not listed has the two defaults unchanged.
// Field order: pos x y z, orient x y z, tilt, scale.
//
// QUEST_ITEM1..6 are the plugin's QUEST1..6 (`enumSLOT.QUEST_ITEM1`, slot 252).
// The table this replaces had their idle orientations on PUZZLE_ITEM1..5.
// ---------------------------------------------------------------------------
struct NGCinvDisplayDefault { int16_t object_number; float display[4][8]; };   // IDLE, ACTIVE, CONTEXT, EXAMINE
static const NGCinvDisplayDefault g_cinv_display_default[] = {
	{ MEMCARD_LOAD_INV_ITEM,
	  { { 0, 0, 0, 0, 0, 0, 0, 0.25 }, { 0, 0, -200, 40, 0, 0, -45, 0.25 }, { 0, 0, 200, -40, 0, 0, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ MEMCARD_SAVE_INV_ITEM,
	  { { 0, 0, 0, 0, 0, 0, 0, 0.25 }, { 0, 0, -200, 40, 0, 0, -45, 0.25 }, { 0, 0, 200, -40, 0, 0, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ COMPASS_ITEM,
	  { { 0, 0, 0, 0, 0, 0, 0, 1 }, { 0, 0, -200, 100, 0, 0, -45, 1 }, { 0, 0, 200, -40, 0, 0, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ SMALLMEDI_ITEM,
	  { { 0, 0, 0, 0, -180, 0, 0, 1 }, { 0, 0, -200, 40, 135, 0, -45, 1 }, { 0, 0, 200, -40, 0, 0, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ BIGMEDI_ITEM,
	  { { 0, 0, 0, 0, 0, 0, 0, 1 }, { 0, 0, -200, 40, -35, 0, -45, 1 }, { 0, 0, 200, -40, 0, 0, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ FLARE_INV_ITEM,
	  { { 0, 0, 0, 0, 0, 0, 0, 1 }, { 0, 0, -200, 40, -90, 0, -45, 1 }, { 0, 0, 200, -40, 0, 0, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ BINOCULARS_ITEM,
	  { { 0, 0, 0, 0, 0, 0, 0, 1 }, { 0, 0, -200, 30, 35, 6, -45, 1 }, { 0, 0, 200, -40, 0, 0, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ CROWBAR_ITEM,
	  { { 0, 0, 0, 0, 0, 0, 0, 1 }, { 25, 0, -200, 90, 35, -85, -45, 1 }, { 0, 0, 200, -40, 0, 0, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ PISTOLS_ITEM,
	  { { 0, 0, 0, 0, 0, 0, 0, 0.8 }, { -5, -20, -200, 120, -210, 0, -35, 0.8 }, { -5, -20, 200, 45, -210, 0, 45, 0.8 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ SHOTGUN_ITEM,
	  { { 0, 0, 0, 0, -180, 0, 0, 1 }, { 25, 20, -350, -75, -2, -35, -35, 1 }, { 25, 20, 200, -150, -2, -45, 35, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ UZI_ITEM,
	  { { 0, 0, 0, 0, 0, 0, 0, 0.8 }, { 35, 0, -270, -100, -220, 40, -45, 0.8 }, { 35, 0, 200, -170, -220, 40, 45, 0.8 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ SIXSHOOTER_ITEM,
	  { { 0, 0, 0, 0, 30, 0, 0, 1 }, { 25, 0, -280, 135, -18, 225, -35, 1 }, { 25, 0, 200, 70, -18, 225, 35, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ CROSSBOW_ITEM,
	  { { 0, 0, 0, 0, 90, 0, 0, 1 }, { 22, 0, -200, 5, -145, -20, -45, 1 }, { 22, 0, 200, -85, -145, -20, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ GRENADE_GUN_ITEM,
	  { { 0, 0, 0, 75, 90, 0, 0, 1 }, { 30, 0, -214, 20, -135, 70, -45, 1 }, { 30, 0, 200, -65, -135, 70, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ PISTOLS_AMMO_ITEM,
	  { { 0, 0, 0, 0, 0, 0, 0, 1 }, { 0, 0, -200, 60, -128, 0, -45, 1 }, { 0, 0, 200, -30, -128, 0, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ SHOTGUN_AMMO1_ITEM,
	  { { 0, 0, 0, 0, 0, 0, 0, 1 }, { 0, 0, -200, 50, 90, 0, -45, 1 }, { 0, 0, 200, -40, 90, 0, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ SHOTGUN_AMMO2_ITEM,
	  { { 0, 0, 0, 0, 0, 0, 0, 1 }, { 0, 0, -200, 50, 90, 0, -45, 1 }, { 0, 0, 200, -40, 90, 0, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ UZI_AMMO_ITEM,
	  { { 0, 0, 0, 0, 0, 0, 0, 1 }, { 0, 0, -200, 60, -180, 0, -45, 1 }, { 0, 0, 200, -30, -180, 0, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ SIXSHOOTER_AMMO_ITEM,
	  { { 0, 0, 0, 0, 0, 0, 0, 1 }, { 0, 0, -200, 60, 180, 0, -45, 1 }, { 0, 0, 200, -30, 180, 0, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ CROSSBOW_AMMO1_ITEM,
	  { { 0, 0, 0, 0, 0, 0, 0, 1 }, { 0, 0, -200, 55, 90, 0, -45, 1 }, { 0, 0, 200, -40, 90, 0, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ CROSSBOW_AMMO2_ITEM,
	  { { 0, 0, 0, 0, 0, 0, 0, 1 }, { 0, 0, -200, 55, 90, 0, -45, 1 }, { 0, 0, 200, -40, 90, 0, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ CROSSBOW_AMMO3_ITEM,
	  { { 0, 0, 0, 0, 0, 0, 0, 1 }, { 0, 0, -200, 55, 90, 0, -45, 1 }, { 0, 0, 200, -40, 90, 0, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ GRENADE_GUN_AMMO1_ITEM,
	  { { 0, 0, 0, 0, 90, 0, 0, 1 }, { 0, 0, -200, 55, 60, 0, -45, 1 }, { 0, 0, 200, -40, 60, 0, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ GRENADE_GUN_AMMO2_ITEM,
	  { { 0, 0, 0, 0, 90, 0, 0, 1 }, { 0, 0, -200, 55, 60, 0, -45, 1 }, { 0, 0, 200, -40, 60, 0, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ GRENADE_GUN_AMMO3_ITEM,
	  { { 0, 0, 0, 0, 90, 0, 0, 1 }, { 0, 0, -200, 55, 60, 0, -45, 1 }, { 0, 0, 200, -40, 60, 0, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ LASERSIGHT_ITEM,
	  { { 0, 0, 0, 0, 90, 0, 0, 1 }, { 15, 0, -200, 30, -140, -10, -45, 1 }, { 15, 0, 200, -60, -140, -10, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ QUEST_ITEM1,
	  { { 0, 0, 0, 0, 180, 0, 0, 1 }, { 0, 0, -200, 130, 180, 0, -45, 1 }, { 0, 0, 200, -40, 0, 0, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ QUEST_ITEM2,
	  { { 0, 0, 0, 0, 180, 0, 0, 1 }, { 0, 0, -200, 40, 150, 0, -45, 1 }, { 0, 0, 200, -40, 0, 0, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ QUEST_ITEM3,
	  { { 0, 0, 0, -180, -10, 92, 0, 1 }, { 0, 0, -200, -140, 20, 92, -45, 1 }, { 0, 0, 200, -40, 0, 0, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ QUEST_ITEM4,
	  { { 0, 0, 0, -180, -10, 92, 0, 1 }, { 0, 0, -200, -140, 20, 92, -45, 1 }, { 0, 0, 200, -40, 0, 0, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ QUEST_ITEM5,
	  { { 0, 0, 0, 0, 180, 0, 0, 1 }, { 0, 0, -200, 50, 180, 70, -45, 1 }, { 0, 0, 200, -40, 0, 0, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ QUEST_ITEM6,
	  { { 0, 0, 0, 0, 0, 0, 0, 1 }, { 0, 0, -200, 20, -70, 55, -45, 1 }, { 0, 0, 200, -40, 0, 0, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ EXAMINE1,
	  { { 0, 0, 0, 0, 180, 0, 0, 1 }, { 0, 0, -156, 120, 180, 0, -45, 1 }, { 0, 0, 200, -40, 0, 0, 45, 1 }, { 0, 0, -156, 120, 180, 0, -45, 1 } } },
	{ EXAMINE2,
	  { { 0, 0, 0, -90, 0, 0, 0, 1 }, { 0, 0, -156, 40, 0, 0, -45, 1 }, { 0, 0, 200, -40, 0, 0, 45, 1 }, { 0, 0, -156, 40, 0, 0, -45, 1 } } },
	{ EXAMINE3,
	  { { 0, 0, 0, 0, 180, 0, 0, 1 }, { 0, 0, -156, 120, 180, 0, -45, 1 }, { 0, 0, 200, -40, 0, 0, 45, 1 }, { 0, 0, -156, 120, 180, 0, -45, 1 } } },
	{ WATERSKIN1_EMPTY,
	  { { 0, 0, 0, 0, -140, 0, 0, 0.5 }, { 10, 0, -200, -60, 0, -45, -45, 0.5 }, { 10, 0, 200, -130, 0, -45, 45, 0.5 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ WATERSKIN1_1,
	  { { 0, 0, 0, 0, -140, 0, 0, 0.5 }, { 10, 0, -200, -60, 0, -45, -45, 0.5 }, { 10, 0, 200, -130, 0, -45, 45, 0.5 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ WATERSKIN1_2,
	  { { 0, 0, 0, 0, -140, 0, 0, 0.5 }, { 10, 0, -200, -60, 0, -45, -45, 0.5 }, { 10, 0, 200, -130, 0, -45, 45, 0.5 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ WATERSKIN1_3,
	  { { 0, 0, 0, 0, -140, 0, 0, 0.5 }, { 10, 0, -200, -60, 0, -45, -45, 0.5 }, { 10, 0, 200, -130, 0, -45, 45, 0.5 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ WATERSKIN2_EMPTY,
	  { { 0, 0, 0, 0, -140, 0, 0, 0.5 }, { 25, 0, -200, -60, 0, -45, -45, 0.5 }, { 10, 0, 200, -130, 0, -45, 45, 0.5 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ WATERSKIN2_1,
	  { { 0, 0, 0, 0, -140, 0, 0, 0.5 }, { 25, 0, -200, -60, 0, -45, -45, 0.5 }, { 10, 0, 200, -130, 0, -45, 45, 0.5 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ WATERSKIN2_2,
	  { { 0, 0, 0, 0, -140, 0, 0, 0.5 }, { 25, 0, -200, -60, 0, -45, -45, 0.5 }, { 10, 0, 200, -130, 0, -45, 45, 0.5 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ WATERSKIN2_3,
	  { { 0, 0, 0, 0, -140, 0, 0, 0.5 }, { 25, 0, -200, -60, 0, -45, -45, 0.5 }, { 10, 0, 200, -130, 0, -45, 45, 0.5 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ WATERSKIN2_4,
	  { { 0, 0, 0, 0, -140, 0, 0, 0.5 }, { 25, 0, -200, -60, 0, -45, -45, 0.5 }, { 10, 0, 200, -130, 0, -45, 45, 0.5 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ WATERSKIN2_5,
	  { { 0, 0, 0, 0, -140, 0, 0, 0.5 }, { 25, 0, -200, -60, 0, -45, -45, 0.5 }, { 10, 0, 200, -130, 0, -45, 45, 0.5 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ CLOCKWORK_BEETLE,
	  { { 0, 0, 0, 0, 180, 0, 0, 1 }, { 0, 0, -200, 30, 150, 0, -40, 1 }, { 0, 0, 200, 30, 150, 0, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ CLOCKWORK_BEETLE_COMBO1,
	  { { 0, 0, 0, 0, 90, 0, 0, 1 }, { 0, 0, -200, 30, 45, 0, -30, 1 }, { 0, 0, 200, -40, 45, 0, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
	{ CLOCKWORK_BEETLE_COMBO2,
	  { { 0, 0, 0, 0, 180, 0, 0, 1 }, { 0, 0, -200, 30, 150, 0, -40, 1 }, { 0, 0, 200, -50, 150, 0, 45, 1 }, { 0, 0, -200, 40, 0, 0, -45, 1 } } },
};

// set_default_item_displays: IDLE; ACTIVE = IDLE with pos.z -200, orient.x +40,
// tilt -45; CONTEXT = IDLE with pos.z 200, orient.x -40, tilt 45; EXAMINE = a copy
// of ACTIVE.
static const float g_cinv_display_base[4][8] = {
	{ 0, 0,    0,   0, 0, 0,   0, 1 },
	{ 0, 0, -200,  40, 0, 0, -45, 1 },
	{ 0, 0,  200, -40, 0, 0,  45, 1 },
	{ 0, 0, -200,  40, 0, 0, -45, 1 },
};

void NGCinvResolveDisplay(int16_t inv_index, int32_t display_type, NGCinvDisplay* out) {
	if (display_type < NG_CINV_DISPLAY_IDLE || display_type > NG_CINV_DISPLAY_EXAMINE) {
		display_type = NG_CINV_DISPLAY_IDLE;
	}
	const int32_t t = display_type - NG_CINV_DISPLAY_IDLE;
	const float *v = g_cinv_display_base[t];

	int32_t object_number = -1;
	if (inv_index >= 0 && inv_index < NUM_INVOBJ) {
		object_number = inventry_objects_list[inv_index].object_number;
	}
	// The PC load/save books are the same item to the plugin as the memory-card
	// ones (the port has drawn all four at the plugin's 0.25 since log 369).
	int32_t lookup = object_number;
	if (lookup == PC_LOAD_INV_ITEM) lookup = MEMCARD_LOAD_INV_ITEM;
	if (lookup == PC_SAVE_INV_ITEM) lookup = MEMCARD_SAVE_INV_ITEM;
	for (size_t i = 0; i < sizeof(g_cinv_display_default) / sizeof(g_cinv_display_default[0]); i++) {
		if (g_cinv_display_default[i].object_number == lookup) {
			v = g_cinv_display_default[i].display[t];
			break;
		}
	}
	out->pos_x = v[0]; out->pos_y = v[1]; out->pos_z = v[2];
	out->orient_x = v[3]; out->orient_y = v[4]; out->orient_z = v[5];
	out->tilt = v[6];
	out->scale = v[7];
	out->spin = true;
	out->pos_ignore_anim = false;
	out->orient_ignore_anim = false;
	out->level_set = false;

	const NGCinvConfig *c = NGCinvCurrent();
	if (!c || inv_index < 0 || inv_index >= NG_CINV_MAX_ITEMS) {
		return;
	}
	const NGCinvItemConfig &it = c->items[inv_index];
	int16_t px, py, pz, ox, oy, oz, tilt;
	uint16_t scale;
	if (t == 0) {
		px = it.pos_x; py = it.pos_y; pz = it.pos_z;
		ox = it.orient_x; oy = it.orient_y; oz = it.orient_z;
		tilt = it.tilt; scale = it.scale;
	} else {
		const auto &o = it.disp[t - 1];
		px = o.pos_x; py = o.pos_y; pz = o.pos_z;
		ox = o.orient_x; oy = o.orient_y; oz = o.orient_z;
		tilt = o.tilt; scale = o.scale;
	}
	if (px != NG_CINV_IGNORE) out->pos_x = px;
	if (py != NG_CINV_IGNORE) out->pos_y = py;
	if (pz != NG_CINV_IGNORE) out->pos_z = pz;
	if (ox != NG_CINV_IGNORE) out->orient_x = ox;
	if (oy != NG_CINV_IGNORE) out->orient_y = oy;
	if (oz != NG_CINV_IGNORE) out->orient_z = oz;
	if (tilt != NG_CINV_IGNORE) out->tilt = tilt;
	if (scale != 0) out->scale = (float)scale / 100.0f;
	if (it.disp_spin[t] >= 0) out->spin = it.disp_spin[t] != 0;
	if (it.disp_pos_ignore_anim[t] >= 0) {
		// A record of this type exists (the two flags are written by every one).
		out->pos_ignore_anim = it.disp_pos_ignore_anim[t] != 0;
		out->level_set = true;
	}
	if (it.disp_orient_ignore_anim[t] >= 0) out->orient_ignore_anim = it.disp_orient_ignore_anim[t] != 0;
	// A map writes its marker's orientation into the item's ACTIVE display, for
	// the next time it comes out (MapState::update_map_marker, log 895).
	if (display_type == NG_CINV_DISPLAY_ACTIVE) {
		const NGCinvMapState *ms = NGCinvMapStateOf(inv_index);
		if (ms && ms->orient_set) {
			out->orient_x = ms->orient[0];
			out->orient_y = ms->orient[1];
			out->orient_z = ms->orient[2];
		}
	}
	// What the debug view changed in this display (CUST_CINV_DEBUG, log 945) -
	// after the map's write, as DebugState edits the config the marker wrote.
	if (const float *e = NGCinvDebugDisplayEdit(inv_index, display_type)) {
		out->pos_x += e[NG_CINV_DBG_PX]; out->pos_y += e[NG_CINV_DBG_PY]; out->pos_z += e[NG_CINV_DBG_PZ];
		out->orient_x += e[NG_CINV_DBG_OX]; out->orient_y += e[NG_CINV_DBG_OY]; out->orient_z += e[NG_CINV_DBG_OZ];
		out->tilt += e[NG_CINV_DBG_TILT];
		out->scale += e[NG_CINV_DBG_SCALE];
	}
}

void NGCinvSetItemDisplayPickup(int32_t level, int16_t inv_index,
                                int16_t px, int16_t py,
                                int16_t ox, int16_t oy, int16_t oz,
                                uint16_t scale, int16_t fade) {
	NGCinvConfig *c = ensure(level);
	if (!c) return;
	c->present = true;
	if (inv_index < 0 || inv_index >= NG_CINV_MAX_ITEMS) return;
	NGCinvItemConfig &it = c->items[inv_index];
	if (px != NG_CINV_IGNORE) it.pickup_pos_x = px;
	if (py != NG_CINV_IGNORE) it.pickup_pos_y = py;
	if (ox != NG_CINV_IGNORE) it.pickup_orient_x = ox;
	if (oy != NG_CINV_IGNORE) it.pickup_orient_y = oy;
	if (oz != NG_CINV_IGNORE) it.pickup_orient_z = oz;
	if (scale != 0xffff) it.pickup_scale = scale;
	if (fade >= 0) it.pickup_fade = (fade != 0);   // plugin: `fade_in_out >= 0` gates
}

void NGCinvSetDisplay(int32_t level, int16_t radius, int16_t base_size,
                      int16_t rotate_lock, int16_t always_ammo) {
	NGCinvConfig *c = ensure(level);
	if (!c) return;
	c->present = true;
	if (radius >= 0)     c->ring_radius = radius;
	if (base_size >= 0)  c->item_base_size = base_size;
	if (rotate_lock != NG_CINV_IGNORE) c->ring_rotate_lock = (rotate_lock == 1 /*CINV_TRUE*/);
	if (always_ammo != NG_CINV_IGNORE) c->always_show_ammo = (always_ammo == 1 /*CINV_TRUE*/);
}

void NGCinvSetCamera(int32_t level, const int16_t w[14]) {
	NGCinvConfig *c = ensure(level);
	if (!c) return;
	c->present = true;
	if (w[0] >= 0) c->camera_fov = w[0];
	int32_t *const to[13] = {
		&c->cam_pos_closed_x, &c->cam_pos_closed_y, &c->cam_pos_closed_z, &c->cam_tgt_closed_x, &c->cam_tgt_closed_y, &c->cam_tgt_closed_z,
		&c->cam_pos_open_x, &c->cam_pos_open_y, &c->cam_pos_open_z, &c->cam_tgt_open_x, &c->cam_tgt_open_y, &c->cam_tgt_open_z,
		&c->ring_change_pitch
	};
	for (int32_t i = 0; i < 13; i++) if (w[i + 1] != NG_CINV_IGNORE) *to[i] = w[i + 1];
}

void NGCinvSetSfx(int32_t level, int16_t type_id, int16_t sound_id) {
	NGCinvConfig *c = ensure(level);
	if (!c) return;
	c->present = true;
	// setup.cpp customize_sfx: types 1..12, and the id is stored as it comes - a
	// negative one silences the event (sound.cpp skips it). ITEM_ACTIVE (6) is
	// in the range and not in the plugin's switch: nothing is stored for it.
	if (type_id >= 1 && type_id < NG_CINV_SFX_TYPE_COUNT && type_id != NG_CINV_SFX_ITEM_ACTIVE) {
		c->sfx[type_id] = sound_id;
	}
}

// CUST_CINV_ITEM_SFX (setup.cpp customize_item_sfx): the record's sound replaces
// whatever the item had for that event, a negative one included.
void NGCinvSetItemSfx(int32_t level, int16_t inv_index, int16_t type_id, int16_t sound_id) {
	NGCinvConfig *c = ensure(level);
	if (!c) return;
	c->present = true;
	if (inv_index < 0 || inv_index >= NG_CINV_MAX_ITEMS) return;
	if (type_id < 1 || type_id >= NG_CINV_SFX_TYPE_COUNT) return;
	c->items[inv_index].sfx[type_id] = sound_id;
}

int16_t NGCinvItemSfx(int32_t inv_index, int32_t type_id) {
	const NGCinvConfig *c = NGCinvCurrent();
	if (!c || inv_index < 0 || inv_index >= NG_CINV_MAX_ITEMS) return NG_CINV_SFX_UNSET;
	if (type_id < 1 || type_id >= NG_CINV_SFX_TYPE_COUNT) return NG_CINV_SFX_UNSET;
	return c->items[inv_index].sfx[type_id];
}

// CUST_CINV_COMBO, one group: kept as written, applied in trng_cinv_combo.cpp.
void NGCinvSetCombo(int32_t level, const NGCinvComboRecord &record) {
	NGCinvConfig *c = ensure(level);
	if (!c) return;
	c->present = true;
	if (c->combo_count >= NG_CINV_MAX_COMBO_RECORDS) {
		NGLog(NG_LOG_TYPE_ERROR, "ClassicInventory: more than %d combinations in a level's CUST_CINV_COMBO - the rest are ignored",
		      NG_CINV_MAX_COMBO_RECORDS);
		return;
	}
	c->combo[c->combo_count++] = record;
}

// CUST_CINV_ITEM_QUANTITY (setup.cpp customize_item_quantity). The plugin clamps
// the values as it reads them; crossed limits are swapped where they are resolved.
void NGCinvSetItemQuantity(int32_t level, int16_t inv_index, int16_t qty_min, int16_t qty_max,
                           int16_t qty_pickup, int16_t supports_unlimited, int16_t divider,
                           int16_t get_tg, int16_t set_tg) {
	NGCinvConfig *c = ensure(level);
	if (!c) return;
	c->present = true;
	if (inv_index < 0 || inv_index >= NG_CINV_MAX_ITEMS) return;
	NGCinvItemConfig &it = c->items[inv_index];
	it.qty_rec = true;
	if (qty_min != -1) it.qty_rec_min = qty_min > 0 ? qty_min : 0;
	if (qty_max != -1) it.qty_rec_max = qty_max > 0 ? qty_max : 0;
	if (qty_pickup != -1) it.qty_pickup = qty_pickup > -1 ? qty_pickup : (int16_t)-1;
	if (supports_unlimited >= 0) it.qty_unlimited = (supports_unlimited == 1 /*CINV_TRUE*/) ? 1 : 0;
	if (divider > 0) it.qty_divider = divider;
	if (get_tg != -1) it.qty_get_tg = get_tg;
	if (set_tg != -1) it.qty_set_tg = set_tg;
}

// CUST_CINV_AMMO (setup.cpp customize_ammo): `qty_with_weapon = max(-1, value)`; a group
// field that is not negative takes the place of tomb4's flags (log 1261).
bool NGCinvHasAmmoRecord(int32_t level, int16_t weapon_inv) {
	const NGCinvConfig *c = ensure(level);
	for (int32_t k = 0; c && k < c->ammo_with_weapon_count; k++) {
		if (c->ammo_with_weapon[k].weapon == weapon_inv) return true;
	}
	return false;
}

void NGCinvSetAmmoPair(int32_t level, int16_t weapon_inv, int16_t ammo_inv, int16_t qty, int16_t loaded_cg, int16_t load_tg, int16_t unload_tg) {
	NGCinvConfig *c = ensure(level);
	if (!c) return;
	c->present = true;
	int32_t k;
	for (k = 0; k < c->ammo_with_weapon_count; k++) {
		if (c->ammo_with_weapon[k].weapon == weapon_inv && c->ammo_with_weapon[k].ammo == ammo_inv) break;
	}
	if (k == c->ammo_with_weapon_count) {
		if (k >= NG_CINV_MAX_AMMO_WITH_WEAPON) {
			NGLog(NG_LOG_TYPE_ERROR, "ClassicInventory: more than %d CUST_CINV_AMMO pairs in a level - the rest are ignored",
			      NG_CINV_MAX_AMMO_WITH_WEAPON);
			return;
		}
		c->ammo_with_weapon[k] = { weapon_inv, ammo_inv, NG_CINV_QTY_UNSET, -1, -1, -1 };
		c->ammo_with_weapon_count++;
	}
	auto &r = c->ammo_with_weapon[k];
	if (qty != -1) r.qty = qty < -1 ? (int16_t)-1 : qty;
	if (loaded_cg >= 0) r.loaded_cg = loaded_cg;
	if (load_tg >= 0) r.load_tg = load_tg;
	if (unload_tg >= 0) r.unload_tg = unload_tg;
}

static int32_t cinv_default_action(int32_t inv, bool *has_fn);

// One group's condition and TriggerGroup on an action (log 1263):
//   if (disable) enabled = false;
//   else if (cg >= 0) enabled = (replace || enabled()) && PerformTriggerGroup(cg) > 0;
//   if (tg >= 0) action = { if (!replace) action(); PerformTriggerGroup(tg); }
static void cinv_chain_add(NGCinvActionChain *c, int32_t inv_index, int16_t flags, int16_t cg, int16_t tg) {
	const bool replace = flags > 0 && (flags & NG_CINV_ACTION_FLAG_REPLACE);
	if (flags > 0 && (flags & NG_CINV_ACTION_FLAG_DISABLE)) {
		c->disabled = true;
		c->cg_count = 0;
	} else if (cg >= 0) {
		if (replace) {
			c->disabled = false;
			c->own_test_off = true;
			c->cg_count = 0;
		}
		if (c->cg_count < NG_CINV_MAX_ACTION_CHAIN) c->cg[c->cg_count++] = cg;
		else NGLog(NG_LOG_TYPE_ERROR, "ClassicInventory: item index %d has more than %d conditions on one action - the rest are ignored", inv_index, NG_CINV_MAX_ACTION_CHAIN);
	}
	if (tg >= 0) {
		if (replace) {
			c->own_fn_off = true;
			c->tg_count = 0;
		}
		if (c->tg_count < NG_CINV_MAX_ACTION_CHAIN) c->tg[c->tg_count++] = tg;
		else NGLog(NG_LOG_TYPE_ERROR, "ClassicInventory: item index %d has more than %d TriggerGroups on one action - the rest are ignored", inv_index, NG_CINV_MAX_ACTION_CHAIN);
	}
}

static struct {
	bool keep;
	int32_t count;
	struct { const NGCinvActionChain *chain; bool enabled; } answer[32];
} cinv_asked;

void NGCinvKeepConditions(bool keep, bool anew) {
	cinv_asked.keep = keep;
	if (anew) cinv_asked.count = 0;
}

static bool cinv_chain_ask(const NGCinvActionChain &c) {
	for (int32_t i = 0; i < c.cg_count; i++) {
		// `PerformTriggerGroup(id) > 0`. A group the level does not define is not
		// "true": TRBiohazard gates CHOOSE AMMO on TriggerGroup 1, which only
		// its last two levels have - everywhere else the action is simply off.
		const NG_TRIGGER_GROUP *group = NGGetTriggerGroupOrEmpty((uint32_t)c.cg[i]);
		if (!group || group->data_size <= 0) return false;
		if (!NGTriggerGroupFunction((uint32_t)c.cg[i], TRIGGER_GROUP_EXECUTION_MULTIPLE)) return false;
	}
	return true;
}

static bool cinv_chain_enabled(const NGCinvActionChain &c) {
	if (c.disabled) return false;
	if (c.cg_count == 0) return true;
	for (int32_t i = 0; cinv_asked.keep && i < cinv_asked.count; i++) {
		if (cinv_asked.answer[i].chain == &c) return cinv_asked.answer[i].enabled;
	}
	const bool enabled = cinv_chain_ask(c);
	if (cinv_asked.keep && cinv_asked.count < 32) cinv_asked.answer[cinv_asked.count++] = { &c, enabled };
	return enabled;
}
static void cinv_set_other_action(NGCinvConfig *c, int16_t inv_index, int16_t type, int16_t name_str, int16_t context_str,
                                  int16_t sort_index, int16_t flags, int16_t enabled_cg, int16_t action_tg);

// CUST_CINV_ITEM_ACTION (setup.cpp customize_item_action), one action group.
void NGCinvSetItemAction(int32_t level, int16_t inv_index, int16_t type, int16_t name_str, int16_t context_str,
                         int16_t sort_index, int16_t flags, int16_t enabled_cg, int16_t action_tg) {
	NGCinvConfig *c = ensure(level);
	if (!c) return;
	c->present = true;
	if (inv_index < 0 || inv_index >= NG_CINV_MAX_ITEMS) return;
	if (type < 1 || type >= NG_CINV_ACTION_TYPE_COUNT) {
		// A type the plugin does not define (log 939; Mystery of the Dark Pyramid
		// writes 40): customize_item_action looks for the item's action of that
		// number, finds none and adds one. It then behaves as any action without a
		// state of its own - chosen, it runs its TriggerGroup and the item is used.
		cinv_set_other_action(c, inv_index, type, name_str, context_str, sort_index, flags, enabled_cg, action_tg);
		return;
	}
	auto &a = c->items[inv_index].action[type];
	const bool replace = flags > 0 && (flags & NG_CINV_ACTION_FLAG_REPLACE);
	{
		// `if (type != CUSTOM && !item_action->action) item_action->replace_tr4 = replace;`
		// (DLL 1.2.0.1 0x10036b17) - the record decides it only while the action has
		// no function: none of its own (see cinv_default_action) and no TriggerGroup yet.
		bool fn = false;
		const bool own = !NGCinvIsNewItem(inv_index) && cinv_default_action(inv_index, &fn) == type && fn;
		if (!own && a.chain.tg_count == 0) a.replace_tr4 = replace ? 1 : 0;
	}
	if (!a.present) {
		// One counter for every action the records add to the item, CUSTOM ones
		// included (log 895): it is the plugin's component order.
		int32_t seen = 0;
		for (int32_t t = 1; t < NG_CINV_ACTION_TYPE_COUNT; t++) seen += c->items[inv_index].action[t].present ? 1 : 0;
		for (int32_t k = 0; k < c->custom_action_count; k++) seen += c->custom_actions[k].inv_index == inv_index ? 1 : 0;
		a.seq = (int8_t)seen;
	}
	a.present = true;
	if (name_str >= 0) a.name_str = name_str;
	if (context_str >= 0) a.context_str = context_str;
	if (sort_index >= 0) a.sort_index = sort_index;
	// `instant` and `context_hide_qty` are assigned from every record.
	a.flags = flags > 0 ? (uint8_t)(flags & 0xff) : 0;
	cinv_chain_add(&a.chain, inv_index, flags, enabled_cg, action_tg);
}

void NGCinvSetItemActionsConfirm(int32_t level, int16_t inv_index) {
	NGCinvConfig *c = ensure(level);
	if (!c || inv_index < 0 || inv_index >= NG_CINV_MAX_ITEMS) return;
	c->present = true;
	c->items[inv_index].actions_confirm = true;
}

void NGCinvAddItemModel(int32_t level, const NGCinvModelGroup &group) {
	NGCinvConfig *c = ensure(level);
	if (!c || group.inv_index < 0 || group.inv_index >= NG_CINV_MAX_ITEMS) return;
	c->present = true;
	if (c->model_rec_count >= NG_CINV_MAX_MODEL_GROUPS) {
		NGLog(NG_LOG_TYPE_ERROR, "ClassicInventory: more than %d item models in a level - the rest are ignored", NG_CINV_MAX_MODEL_GROUPS);
		return;
	}
	c->model_rec[c->model_rec_count++] = group;
}

void NGCinvSetPassport(int32_t level, int16_t inv_index, int16_t page_sound) {
	NGCinvConfig *c = ensure(level);
	if (!c || inv_index < 0 || inv_index >= NG_CINV_MAX_ITEMS) return;
	c->present = true;
	c->items[inv_index].passport = true;
	if (page_sound >= 0) c->items[inv_index].passport_sound = page_sound;
}

static const NGCinvItemConfig *cinv_item(int32_t inv_index) {
	const NGCinvConfig *c = NGCinvCurrent();
	if (!c || inv_index < 0 || inv_index >= NG_CINV_MAX_ITEMS) return nullptr;
	return &c->items[inv_index];
}

// setup.cpp customize_examine - in the 1.2.0.1 build (Lair of the Monkey King, the
// sixteen BtB games) at 0x100370b0, called from customize_inventory's inlined
// find_customize_command (0x10038c30: the FIRST record of category 0x14 whose
// first argument is the item). A text is set only when its number is not negative.
//
// A [Title] record stays the title's: TRNG parses only the section of the level
// being loaded (0x1006db6c .. 0x1006dbd6: the 0x800c block whose index is the
// level number) and calls the plugin's CB_CUSTOMIZE_MINE from there, after its
// CB_INIT_LOAD_NEW_LEVEL dropped what the plugin had (log 901).
void NGCinvSetItemExamine(int32_t level, int16_t inv_index, int16_t text1, int16_t text2, int16_t text3) {
	NGCinvConfig *c = ensure(level);
	if (!c) return;
	c->present = true;
	if (inv_index < 0 || inv_index >= NG_CINV_MAX_ITEMS) return;
	NGCinvItemConfig &it = c->items[inv_index];
	if (it.examine_rec) return;
	it.examine_rec = true;
	it.examine_text[0] = text1 >= 0 ? text1 : -1;
	it.examine_text[1] = text2 >= 0 ? text2 : -1;
	it.examine_text[2] = text3 >= 0 ? text3 : -1;
}

bool NGCinvItemHasExamineRecord(int32_t inv_index) {
	const NGCinvItemConfig *it = cinv_item(inv_index);
	return it && it->examine_rec;
}

int32_t NGCinvExamineTextIndex(int32_t inv_index, int32_t slot) {
	const NGCinvItemConfig *it = cinv_item(inv_index);
	if (!it || !it->examine_rec || slot < 1 || slot > 3) return -1;
	return it->examine_text[slot - 1];
}

bool NGCinvActionEnabled(int32_t inv_index, int32_t type) {
	const NGCinvItemConfig *it = cinv_item(inv_index);
	if (!it || type < 1 || type >= NG_CINV_ACTION_TYPE_COUNT) return true;
	return cinv_chain_enabled(it->action[type].chain);
}

// The same for an action with a test of its own (CHOOSE AMMO, COMBINE, SEPARATE): that
// comes first, unless a condition with REPLACE took its place (log 1263).
bool NGCinvActionOffered(int32_t inv_index, int32_t type, bool own_test) {
	const NGCinvItemConfig *it = cinv_item(inv_index);
	const bool off = it && type > 0 && type < NG_CINV_ACTION_TYPE_COUNT && it->action[type].chain.own_test_off;
	return (own_test || off) && NGCinvActionEnabled(inv_index, type);
}

bool NGCinvHasLevelAction(int32_t inv_index, int32_t type) {
	const NGCinvItemConfig *it = cinv_item(inv_index);
	if (!it || type < 1 || type >= NG_CINV_ACTION_TYPE_COUNT) return false;
	return it->action[type].present && NGCinvActionEnabled(inv_index, type);
}

const char *NGCinvScriptString(int32_t index) {
	if (index < 0) return nullptr;
	// The plugin's own split (script.cpp get_string()): up to 358 is the
	// combined classic table, above it an NG-extra string. The classic side is
	// a RAW table index, not a TXT_ enum ordinal.
	const char *text = (index <= 358)
		? GetCustomStringForTextID(index)
		: NGGetString((int16_t)((index - 359) | 0x8000));
	return (text && text[0]) ? text : nullptr;
}

const char *NGCinvActionName(int32_t inv_index, int32_t type) {
	const NGCinvItemConfig *it = cinv_item(inv_index);
	if (!it || type < 1 || type >= NG_CINV_ACTION_TYPE_COUNT) return nullptr;
	return NGCinvScriptString(it->action[type].name_str);
}

const char *NGCinvActionContext(int32_t inv_index, int32_t type) {
	const NGCinvItemConfig *it = cinv_item(inv_index);
	if (!it || type < 1 || type >= NG_CINV_ACTION_TYPE_COUNT) return nullptr;
	return NGCinvScriptString(it->action[type].context_str);
}

bool NGCinvActionsConfirm(int32_t inv_index) {
	const NGCinvItemConfig *it = cinv_item(inv_index);
	return it && it->actions_confirm;
}

// An item's models (log 1260). setup_tr4_item gives an item ONE, its own object with
// the mesh mask of tomb4's table (the weapons' lasersights); customize_item gives a
// plugin-made item the object of LARA_START_POS. customize_item_model then goes
// through the record's groups: a group without a type, or whose slot the level does
// not ship, is skipped; one of a type the item has changes it, field by field (a
// group's IGNORE keeps the sprite, the size and the MASK that were there), and one of
// a new type makes that model, every mesh shown, no sprite. get_item_model_config
// answers a type the item does not have with the IDLE one - so a changed IDLE model is
// the picture of the picked-up item too.
bool NGCinvResolveModel(int32_t inv_index, int32_t type, NGCinvModel *out) {
	*out = { -1, 0xffffffffu, -1, 0, 0, false };
	if (inv_index < 0 || inv_index >= NUM_INVOBJ) return false;
	const NGCinvConfig *c = NGCinvCurrent();
	const bool made = NGCinvIsNewItem(inv_index);
	NGCinvModel idle = *out;
	idle.slot = made ? (int32_t)LARA_START_POS : (int32_t)inventry_objects_list[inv_index].object_number;
	if (!made) idle.mesh_mask = (uint32_t)inventry_objects_list[inv_index].meshbits;
	NGCinvModel other = *out;
	for (int32_t k = 0; c && k < c->model_rec_count; k++) {
		const NGCinvModelGroup &g = c->model_rec[k];
		if (g.inv_index != inv_index || (g.type != NG_CINV_MODEL_IDLE && g.type != type)) continue;
		if (g.slot < 0 || g.slot >= NUMBER_OBJECTS || !objects[g.slot].loaded) continue;
		NGCinvModel &m = g.type == NG_CINV_MODEL_IDLE ? idle : other;
		m.slot = g.slot;
		m.by_level = true;
		if (g.sprite >= 0) m.sprite = g.sprite;
		if (g.size_x > 0) m.size_x = g.size_x;
		if (g.size_y > 0) m.size_y = g.size_y;
		if (g.mesh_mask >= 0) m.mesh_mask = (uint32_t)g.mesh_mask;
	}
	*out = other.by_level ? other : idle;
	if (out->slot < 0 || out->slot >= NUMBER_OBJECTS || !objects[out->slot].loaded) {
		out->slot = -1;
		return false;
	}
	return true;
}

int32_t NGCinvItemModelSlot(int32_t inv_index) {
	NGCinvModel m;
	NGCinvResolveModel(inv_index, NG_CINV_MODEL_IDLE, &m);
	return m.slot;
}

bool NGCinvIsNewItem(int32_t inv_index) {
	return inv_index >= NG_CINV_NEW_ITEM_FIRST_INDEX && inv_index < NG_CINV_NEW_ITEM_FIRST_INDEX + NG_CINV_NEW_ITEM_COUNT;
}

// A plugin-made item exists in a level when a CUST_CINV_ITEM record names it
// (customize_item creates it).
bool NGCinvNewItemDefined(int32_t inv_index) {
	if (!NGCinvIsNewItem(inv_index)) return false;
	const NGCinvItemConfig *it = cinv_item(inv_index);
	return it && it->item_rec;
}

bool NGCinvItemIsPassport(int32_t inv_index) {
	const NGCinvItemConfig *it = cinv_item(inv_index);
	return it && it->passport;
}

int32_t NGCinvPassportSound(int32_t inv_index) {
	const NGCinvItemConfig *it = cinv_item(inv_index);
	return it ? it->passport_sound : -1;
}

int32_t NGCinvNewItemActions(int32_t inv_index, int32_t *types, int32_t max_types) {
	const NGCinvItemConfig *it = cinv_item(inv_index);
	if (!it) return 0;
	int32_t n = 0, key[NG_CINV_ACTION_TYPE_COUNT];
	for (int32_t t = 1; t < NG_CINV_ACTION_TYPE_COUNT && n < max_types; t++) {
		if (!it->action[t].present || !NGCinvActionEnabled(inv_index, t)) continue;
		// add_item_action gives an action the next sort index (the order the
		// records name them in); a record's own SortIndex replaces it.
		const int32_t k = it->action[t].sort_index >= 0 ? it->action[t].sort_index : it->action[t].seq;
		int32_t at = n;
		while (at > 0 && key[at - 1] > k) { key[at] = key[at - 1]; types[at] = types[at - 1]; at--; }
		key[at] = k;
		types[at] = t;
		n++;
	}
	return n;
}

const char *NGCinvItemName(int32_t inv_index) {
	const NGCinvConfig *c = NGCinvCurrent();
	if (!c || inv_index < 0 || inv_index >= NG_CINV_MAX_ITEMS) {
		return nullptr;
	}

	const int16_t name_str = c->items[inv_index].name_str;
	if (name_str < 0) {   // -1 = none given; any other negative id names no string
		return nullptr;
	}

	// The plugin's own split (script.cpp get_string()): up to 358 is the
	// combined classic table, above it an NG-extra string. Note the classic
	// side is a RAW table index, not a TXT_ enum ordinal, so it must NOT go
	// through GetFixedStringForTextID's ordinal-to-file adjustment.
	const char *name = (name_str <= 358)
		? GetCustomStringForTextID(name_str)
		: NGGetString((int16_t)((name_str - 359) | 0x8000));

	if (!name || !name[0]) {
		return nullptr;
	}
	return name;
}

int16_t NGCinvSfx(int32_t type_id) {
	const NGCinvConfig *c = NGCinvCurrent();
	if (!c || type_id < 1 || type_id >= NG_CINV_SFX_TYPE_COUNT) return NG_CINV_SFX_UNSET;
	return c->sfx[type_id];
}

// --- Default ring classification -------------------------------------------
// Mirrors the plugin's default setup: which ring each item type lands on when
// the level does not override it with CUST_CINV_ITEM_RING. Uses GAME object
// slots (game/objects.h), which is what inventry_objects_list[].object_number
// carries.
int32_t NGCinvDefaultRing(int32_t obj) {
	// ITEMS ring: puzzles (+combos), keys (+combos), pickups (+combos),
	// examine notes, clockwork beetle (+combos), quest items, waterskins.
	if (obj >= PUZZLE_ITEM1 && obj <= PUZZLE_ITEM8_COMBO2) return NG_CINV_RING_ITEMS;
	if (obj >= KEY_ITEM1    && obj <= KEY_ITEM8_COMBO2)    return NG_CINV_RING_ITEMS;
	if (obj >= PICKUP_ITEM1 && obj <= PICKUP_ITEM4_COMBO2) return NG_CINV_RING_ITEMS;
	if (obj >= EXAMINE1     && obj <= EXAMINE3)            return NG_CINV_RING_ITEMS;
	if (obj >= CLOCKWORK_BEETLE && obj <= CLOCKWORK_BEETLE_COMBO2) return NG_CINV_RING_ITEMS;
	if (obj >= QUEST_ITEM1  && obj <= QUEST_ITEM6)         return NG_CINV_RING_ITEMS;
	if (obj >= WATERSKIN1_EMPTY && obj <= WATERSKIN2_5)    return NG_CINV_RING_ITEMS;

	// OPTIONS ring: the load/save "floppies".
	if (obj >= MEMCARD_LOAD_INV_ITEM && obj <= PC_SAVE_INV_ITEM) return NG_CINV_RING_OPTIONS;

	// INVENTORY ring: weapons, ammo, medipacks, flare, lasersight, binoculars,
	// crowbar, compass — everything else that can appear in the inventory.
	return NG_CINV_RING_INVENTORY;
}

// --- Back-compat -----------------------------------------------------------

uint16_t NGGetClassicInventoryItemScale(int16_t inv_index) {
	NGCinvConfig *c = ensure((int32_t)gfCurrentLevel);
	if (!c || inv_index < 0 || inv_index >= NG_CINV_MAX_ITEMS) {
		return 0;
	}
	return c->items[inv_index].scale;
}

// The plugin's own per-item setup tweaks to the PICKUP display, transcribed
// from setup.cpp (every `item_display_pickup->...` write in a setup_ function).
// Everything not listed keeps the constructor defaults: pos (850, 850) micro
// units, scale 1.0, fade on.
struct NGCinvPickupBaseline { int16_t inv_index; int16_t pos_y; int16_t scale; };
static const NGCinvPickupBaseline g_pickup_baseline[] = {
	{ INV_FLARE_INV_ITEM,       800,  -1 },
	{ INV_CROWBAR_ITEM,         800,  75 },
	{ INV_PISTOLS_ITEM,          -1,  75 },
	{ INV_UZI_ITEM,             800,  -1 },
	{ INV_CROSSBOW_AMMO1_ITEM,  800,  -1 },
	{ INV_CROSSBOW_AMMO2_ITEM,  800,  -1 },
	{ INV_CROSSBOW_AMMO3_ITEM,  800,  -1 },
	{ INV_QUEST1_ITEM,           -1,  50 },
	{ INV_QUEST2_ITEM,           -1,  50 },
	{ INV_QUEST3_ITEM,           -1,  50 },
	{ INV_QUEST4_ITEM,           -1,  50 },
	{ INV_QUEST5_ITEM,           -1,  50 },
	{ INV_QUEST6_ITEM,           -1,  50 },
	{ INV_BURNING_TORCH_ITEM,    -1,  50 },
	{ INV_EXAMINE1_ITEM,         -1,  50 },
	{ INV_EXAMINE2_ITEM,         -1,  50 },
	{ INV_EXAMINE3_ITEM,         -1,  50 },
	{ INV_WATERSKIN1_EMPTY_ITEM, -1,  50 },
	{ INV_WATERSKIN1_1_ITEM,     -1,  50 },
	{ INV_WATERSKIN1_2_ITEM,     -1,  50 },
	{ INV_WATERSKIN1_3_ITEM,     -1,  50 },
	{ INV_WATERSKIN2_EMPTY_ITEM, -1,  50 },
	{ INV_WATERSKIN2_1_ITEM,     -1,  50 },
	{ INV_WATERSKIN2_2_ITEM,     -1,  50 },
	{ INV_WATERSKIN2_3_ITEM,     -1,  50 },
	{ INV_WATERSKIN2_4_ITEM,     -1,  50 },
	{ INV_WATERSKIN2_5_ITEM,     -1,  50 },
};

void NGCinvPickupDisplay(int16_t inv_index, int32_t* pos_x_micro, int32_t* pos_y_micro,
                         int32_t* scale_percent, bool* fade) {
	// Plugin defaults (set_default_item_displays / the ItemDisplayConfig ctor).
	int32_t px = 850, py = 850, scale = 100;
	bool fd = true;

	for (size_t i = 0; i < sizeof(g_pickup_baseline) / sizeof(g_pickup_baseline[0]); i++) {
		if (g_pickup_baseline[i].inv_index == inv_index) {
			if (g_pickup_baseline[i].pos_y >= 0) py = g_pickup_baseline[i].pos_y;
			if (g_pickup_baseline[i].scale >= 0) scale = g_pickup_baseline[i].scale;
			break;
		}
	}

	NGCinvConfig *c = ensure((int32_t)gfCurrentLevel);
	if (c && inv_index >= 0 && inv_index < NG_CINV_MAX_ITEMS) {
		const NGCinvItemConfig &it = c->items[inv_index];
		if (it.pickup_pos_x != NG_CINV_IGNORE) px = it.pickup_pos_x;
		if (it.pickup_pos_y != NG_CINV_IGNORE) py = it.pickup_pos_y;
		if (it.pickup_scale != 0) scale = it.pickup_scale;
		if (it.pickup_fade != NG_CINV_IGNORE) fd = (it.pickup_fade != 0);
	}

	if (pos_x_micro) *pos_x_micro = px;
	if (pos_y_micro) *pos_y_micro = py;
	if (scale_percent) *scale_percent = scale > 0 ? scale : 100;
	if (fade) *fade = fd;
}

// Which items take the TR4 inventory-object angles for the pickup notifier.
//
// Transcribed one-for-one from every set_tr4_pickup_orientation() call in the
// plugin's setup.cpp. Everything NOT listed - all PUZZLE/KEY/PICKUP items, the
// compass, the two memcard entries and EXAMINE2 - keeps the ItemDisplayConfig
// default of (0,0,0), i.e. the model's own pose. That is the whole difference
// between this presenter and TR4's own corner display, which always applies
// the level's `Puzzle=`/`Key=` rotation.
//
// EXAMINE2's absence is the plugin's, not a transcription slip: setup.cpp
// calls this for EXAMINE1 and EXAMINE3 only.
static const int16_t g_pickup_tr4_orientation[] = {
	INV_UZI_ITEM, INV_PISTOLS_ITEM, INV_SHOTGUN_ITEM,
	INV_REVOLVER_ITEM, INV_REVOLVER_LASER_ITEM,
	INV_CROSSBOW_ITEM, INV_CROSSBOW_LASER_ITEM, INV_GRENADEGUN_ITEM,
	INV_SHOTGUN_AMMO1_ITEM, INV_SHOTGUN_AMMO2_ITEM,
	INV_GRENADEGUN_AMMO1_ITEM, INV_GRENADEGUN_AMMO2_ITEM, INV_GRENADEGUN_AMMO3_ITEM,
	INV_CROSSBOW_AMMO1_ITEM, INV_CROSSBOW_AMMO2_ITEM, INV_CROSSBOW_AMMO3_ITEM,
	INV_REVOLVER_AMMO_ITEM, INV_UZI_AMMO_ITEM, INV_PISTOLS_AMMO_ITEM,
	INV_LASERSIGHT_ITEM, INV_BIGMEDI_ITEM, INV_SMALLMEDI_ITEM,
	INV_BINOCULARS_ITEM, INV_FLARE_INV_ITEM,
	INV_WATERSKIN1_EMPTY_ITEM, INV_WATERSKIN1_1_ITEM, INV_WATERSKIN1_2_ITEM, INV_WATERSKIN1_3_ITEM,
	INV_WATERSKIN2_EMPTY_ITEM, INV_WATERSKIN2_1_ITEM, INV_WATERSKIN2_2_ITEM,
	INV_WATERSKIN2_3_ITEM, INV_WATERSKIN2_4_ITEM, INV_WATERSKIN2_5_ITEM,
	INV_QUEST1_ITEM, INV_QUEST2_ITEM, INV_QUEST3_ITEM,
	INV_QUEST4_ITEM, INV_QUEST5_ITEM, INV_QUEST6_ITEM,
	INV_BURNING_TORCH_ITEM, INV_CROWBAR_ITEM,
	INV_CLOCKWORK_BEETLE_ITEM, INV_MECHANICAL_SCARAB_ITEM, INV_WINDING_KEY_ITEM,
	INV_EXAMINE1_ITEM, INV_EXAMINE3_ITEM,
};

void NGCinvPickupOrientation(int16_t inv_index, bool* use_tr4_orient,
                             int16_t* orient_x_deg, int16_t* orient_y_deg, int16_t* orient_z_deg) {
	bool tr4 = false;
	for (size_t i = 0; i < sizeof(g_pickup_tr4_orientation) / sizeof(g_pickup_tr4_orientation[0]); i++) {
		if (g_pickup_tr4_orientation[i] == inv_index) {
			tr4 = true;
			break;
		}
	}

	int16_t ox = NG_CINV_IGNORE, oy = NG_CINV_IGNORE, oz = NG_CINV_IGNORE;
	NGCinvConfig *c = ensure((int32_t)gfCurrentLevel);
	if (c && inv_index >= 0 && inv_index < NG_CINV_MAX_ITEMS) {
		const NGCinvItemConfig &it = c->items[inv_index];
		ox = it.pickup_orient_x;
		oy = it.pickup_orient_y;
		oz = it.pickup_orient_z;
	}

	if (use_tr4_orient) *use_tr4_orient = tr4;
	if (orient_x_deg) *orient_x_deg = ox;
	if (orient_y_deg) *orient_y_deg = oy;
	if (orient_z_deg) *orient_z_deg = oz;
}

// CUST_CINV_LIGHTING (log 958). The plugin looks the level's FIRST record up
// (find_customize_command) and customize_lighting returns at once below FIVE
// values - the same count in all five shipped builds (1.1.0.0 0x1002dccb, 1.1.1.0
// 0x1002e15d, 1.2.0.0 0x10038d0d, 1.2.0.1 0x10038e4d, 1.2.0.2 0x10038ecd, each
// `cmp word [reg+2], 5; jb`) - so a short first record is ignored WHOLE and a later
// one is never read. Kitten (levels 2, 4, 5, 8) and Louvre (1, 2) have four values:
// their rings are lit from the default spot (NGCinvLightingLevelStart). The port
// used to read the fifth word from whatever followed the record.
bool NGCinvSetLighting(int32_t level, int32_t nargs, int32_t room, int32_t x, int32_t y, int32_t z, int32_t radius) {
	NGCinvConfig *c = ensure(level);
	if (!c) {
		return false;
	}
	c->present = true;
	if (c->light_rec_seen) {
		return false;
	}
	c->light_rec_seen = true;
	if (nargs < 5) {
		return true;
	}
	c->light_rec_valid = true;
	c->light_room = room;
	c->light_x = x;
	c->light_y = y;
	c->light_z = z;
	// The plugin only takes the radius when it is >= 0; IGNORE keeps the default
	// location's 0.
	if (radius >= 0) {
		c->light_radius = radius;
	}
	return true;
}

// The plugin's default lighting location, setup.cpp setup_lighting - the same
// routine in all five shipped builds (1.1.0.0 0x10028d40.., 1.1.1.0 0x10029100..,
// 1.2.0.0 0x10033c70..0x10033de6; read in the 2020 build whole, the others by
// their room loop and LightingLocation construction): run at every level load,
// before the level's CUST_CINV_LIGHTING is applied over it.
//
// The "brightest" room is the one with the highest packed ambient word
// (ROOM_INFO +0x2c compared UNSIGNED - red outranks green outranks blue), not in
// a flip group (+0x35 FlipNumber), not water, not quicksand. Its sectors are tried
// from 1.5 sectors in from its corner, X outer, Z inner (X runs along y_size,
// Z along x_size), at the room's floor level (minfloor), through the SDK's
// CheckFloor: GetFloor from the room, GetHeight, NO_HEIGHT = a wall. The first
// open one is the spot - its x, z and floor height, the brightest room's index,
// radius 0. With none the plugin makes no LightingLocation at all, and even a
// full CUST_CINV_LIGHTING then changes nothing (customize_lighting finds no
// entity).
#include "../control.h"

static struct {
	int32_t level;   // gfCurrentLevel the spot was made for; -1 = none yet
	bool found;
	int32_t room, x, y, z;
} g_cinv_light_default = { -1, false, 0, 0, 0, 0 };

void NGCinvLightingLevelStart() {
	g_cinv_light_default.level = (int32_t)gfCurrentLevel;
	g_cinv_light_default.found = false;

	ROOM_INFO *best = nullptr;
	int32_t best_index = -1;
	for (int32_t i = 0; i < number_rooms; i++) {
		ROOM_INFO *r = &room[i];
		const bool brighter = !best || (uint32_t)r->ambient > (uint32_t)best->ambient;
		if (brighter && r->FlipNumber == 0 && !(r->flags & ROOM_UNDERWATER) && !(r->flags & ROOM_SWAMP)) {
			best = r;
			best_index = i;
		}
	}

	if (best) {
		const int32_t x_max = best->x + (best->y_size - 1) * 1024;
		const int32_t z_max = best->z + (best->x_size - 1) * 1024;
		for (int32_t x = best->x + 1536; x <= x_max && !g_cinv_light_default.found; x += 1024) {
			for (int32_t z = best->z + 1536; z <= z_max; z += 1024) {
				int16_t rn = (int16_t)best_index;   // CheckFloor's own copy: GetFloor writes it
				FLOOR_INFO *floor = GetFloor(x, best->minfloor, z, &rn);
				if (!floor) {
					continue;
				}
				const int32_t h = GetHeight(floor, x, best->minfloor, z);
				if (h == NO_HEIGHT) {
					continue;
				}
				g_cinv_light_default.found = true;
				g_cinv_light_default.room = best_index;
				g_cinv_light_default.x = x;
				g_cinv_light_default.y = h;
				g_cinv_light_default.z = z;
				break;
			}
		}
	}

	if (T4P_GETENV("T4P_DEBUG_CINV_LIGHT")) {
		int32_t lr = 0, lx = 0, ly = 0, lz = 0, lrad = 0;
		const bool lit = NGCinvLightingLocation(&lr, &lx, &ly, &lz, &lrad);
		const NGCinvConfig *cfg = NGCinvCurrent();
		fprintf(stderr, "CINV_LIGHT_LEVEL: level %d default %s room %d (%d,%d,%d) ambient %08X; record %s -> %s room %d (%d,%d,%d) radius %d\n",
		        (int32_t)gfCurrentLevel, g_cinv_light_default.found ? "found" : "NONE", g_cinv_light_default.room,
		        g_cinv_light_default.x, g_cinv_light_default.y, g_cinv_light_default.z,
		        best ? (uint32_t)best->ambient : 0u,
		        !cfg ? "(no ring inventory)" : cfg->light_rec_valid ? "applied" : cfg->light_rec_seen ? "SHORT, ignored" : "none",
		        lit ? "lit from" : "NOT moved", lr, lx, ly, lz, lrad);
		fflush(stderr);
	}
}

// render.cpp set_lighting's own test: a location with a negative room, x, z or
// radius moves nothing. The room is also bounded here (memory safety: the plugin
// would put Lara in a room that does not exist).
bool NGCinvLightingLocation(int32_t *room_index, int32_t *x, int32_t *y, int32_t *z, int32_t *radius) {
	const NGCinvConfig *cfg = NGCinvCurrent();
	if (!cfg || g_cinv_light_default.level != (int32_t)gfCurrentLevel || !g_cinv_light_default.found) {
		return false;
	}
	int32_t lr = g_cinv_light_default.room, lx = g_cinv_light_default.x, ly = g_cinv_light_default.y,
	        lz = g_cinv_light_default.z, lrad = cfg->light_radius;
	if (cfg->light_rec_valid) {
		lr = cfg->light_room;
		lx = cfg->light_x;
		ly = cfg->light_y;
		lz = cfg->light_z;
	}
	// The test also throws away the plugin's OWN default spot when that lies at a
	// negative world coordinate (Kitten level 6: x -3584 - the ring is then lit as
	// Lara stands). Kept: lit from that spot instead, the ring is just as dark
	// (the level's brightest ambient is 0x202020, no light reaches it; log 958).
	if (lr < 0 || lr >= number_rooms || lx < 0 || lz < 0 || lrad < 0) {
		return false;
	}
	*room_index = lr;
	*x = lx;
	*y = ly;
	*z = lz;
	*radius = lrad;
	return true;
}

// --- Debug dump ------------------------------------------------------------

void NGCinvDebugDump() {
	const int32_t level = (int32_t)gfCurrentLevel;
	NGCinvConfig *c = ensure(level);
	if (!c) {
		fprintf(stderr, "CINV_DUMP: level %d out of range\n", level);
		return;
	}

	fprintf(stderr, "CINV_DUMP: level=%d present=%d enabled=%d\n", level, c->present, c->enabled);
	if (!c->present) {
		fprintf(stderr, "CINV_DUMP: (level does not use Plugin_ClassicInventory)\n");
		return;
	}

	fprintf(stderr, "CINV_DUMP: ring_radius=%d item_base_size=%d rotate_lock=%d always_ammo=%d\n",
	        c->ring_radius, c->item_base_size, c->ring_rotate_lock, c->always_show_ammo);
	fprintf(stderr, "CINV_DUMP: camera fov=%d pos_closed=(%d,%d,%d) tgt_closed=(%d,%d,%d) pos_open=(%d,%d,%d) tgt_open=(%d,%d,%d) ring_change_pitch=%d\n",
	        c->camera_fov,
	        c->cam_pos_closed_x, c->cam_pos_closed_y, c->cam_pos_closed_z,
	        c->cam_tgt_closed_x, c->cam_tgt_closed_y, c->cam_tgt_closed_z,
	        c->cam_pos_open_x, c->cam_pos_open_y, c->cam_pos_open_z,
	        c->cam_tgt_open_x, c->cam_tgt_open_y, c->cam_tgt_open_z,
	        c->ring_change_pitch);

	for (int32_t r = 0; r <= NG_CINV_MAX_RING_ID; r++) {
		if (c->ring_name_str[r] != NG_CINV_IGNORE) {
			fprintf(stderr, "CINV_DUMP: ring %d name_str=%d\n", r, c->ring_name_str[r]);
		}
	}

	int32_t item_overrides = 0;
	for (int32_t i = 0; i < NG_CINV_MAX_ITEMS; i++) {
		const NGCinvItemConfig &it = c->items[i];
		const bool any =
			it.ring_id != NG_CINV_IGNORE || it.sort_index != NG_CINV_IGNORE ||
			it.name_str != NG_CINV_IGNORE || it.desc_str != NG_CINV_IGNORE ||
			it.pos_x != NG_CINV_IGNORE || it.pos_y != NG_CINV_IGNORE || it.pos_z != NG_CINV_IGNORE ||
			it.orient_x != NG_CINV_IGNORE || it.orient_y != NG_CINV_IGNORE || it.orient_z != NG_CINV_IGNORE ||
			it.tilt != NG_CINV_IGNORE || it.scale != 0;
		if (!any) {
			continue;
		}
		item_overrides++;
		// Print the RESOLVED name text, not just its index: a name override
		// that parses and then resolves to the wrong (or an empty) string
		// looks identical to a correct one at index level.
		const char *resolved = NGCinvItemName(i);
		fprintf(stderr,
		        "CINV_DUMP: inv[%d] ring=%d sort=%d name=%d(\"%s\") desc=%d pos=(%d,%d,%d) orient=(%d,%d,%d) tilt=%d scale=%u\n",
		        i, it.ring_id, it.sort_index, it.name_str, resolved ? resolved : "-", it.desc_str,
		        it.pos_x, it.pos_y, it.pos_z, it.orient_x, it.orient_y, it.orient_z, it.tilt, it.scale);
	}
	fprintf(stderr, "CINV_DUMP: %d item override record(s)\n", item_overrides);
	fprintf(stderr, "CINV_DUMP: durations open=%d rotate=%d change=%d item_activate=%d item_spin=%d\n",
	        c->duration[NG_CINV_DURATION_INVENTORY_OPEN], c->duration[NG_CINV_DURATION_RING_ROTATE],
	        c->duration[NG_CINV_DURATION_RING_CHANGE], c->duration[NG_CINV_DURATION_ITEM_ACTIVATE],
	        c->duration[NG_CINV_DURATION_ITEM_SPIN]);
	for (int32_t i = 0; i < NG_CINV_MAX_ITEMS && i < NUM_INVOBJ; i++) {
		const NGCinvItemConfig &it = c->items[i];
		bool any_anim = false;
		for (int32_t t = 1; t < NG_CINV_ANIM_TYPE_COUNT; t++) any_anim = any_anim || it.anim[t].present;
		bool any_active = false;
		for (int32_t t = 0; t < 4; t++) any_active = any_active || (t > 0 && it.disp_pos_ignore_anim[t] >= 0);
		if (!any_anim && !any_active) continue;
		static const char *type_name[4] = { "IDLE", "ACTIVE", "CONTEXT", "EXAMINE" };
		for (int32_t t = 1; t < 4; t++) {
			NGCinvDisplay d;
			NGCinvResolveDisplay((int16_t)i, NG_CINV_DISPLAY_IDLE + t, &d);
			fprintf(stderr, "CINV_DUMP: inv[%d] obj=%d %s%s pos=(%g,%g,%g) orient=(%g,%g,%g) tilt=%g scale=%g\n",
			        i, (int32_t)inventry_objects_list[i].object_number, type_name[t], d.level_set ? " (level record)" : "",
			        (double)d.pos_x, (double)d.pos_y, (double)d.pos_z,
			        (double)d.orient_x, (double)d.orient_y, (double)d.orient_z, (double)d.tilt, (double)d.scale);
		}
		for (int32_t t = 1; t < NG_CINV_ANIM_TYPE_COUNT; t++) {
			if (!it.anim[t].present) continue;
			fprintf(stderr, "CINV_DUMP: inv[%d] animation type=%d anim=%d frames %d -> %d wait_for_motions=%d\n",
			        i, t, it.anim[t].anim_index, it.anim[t].frame_start, it.anim[t].frame_end, (int32_t)it.anim[t].wait_for_motions);
		}
	}
	for (int32_t t = 1; t < NG_CINV_SFX_TYPE_COUNT; t++) {
		if (c->sfx[t] != NG_CINV_SFX_UNSET) fprintf(stderr, "CINV_DUMP: sfx type=%d sound=%d\n", t, (int32_t)c->sfx[t]);
	}
	for (int32_t i = 0; i < NG_CINV_MAX_ITEMS && i < NUM_INVOBJ; i++) {
		for (int32_t t = 1; t < NG_CINV_SFX_TYPE_COUNT; t++) {
			if (c->items[i].sfx[t] == NG_CINV_SFX_UNSET) continue;
			fprintf(stderr, "CINV_DUMP: inv[%d] obj=%d item sfx type=%d sound=%d\n",
			        i, (int32_t)inventry_objects_list[i].object_number, t, (int32_t)c->items[i].sfx[t]);
		}
	}
	for (int32_t k = 0; k < c->combo_count; k++) {
		const NGCinvComboRecord &e = c->combo[k];
		fprintf(stderr, "CINV_DUMP: combo inv %d + inv %d -> %d (+%d): vice_versa=%d separable=%d enabled=%d tg=%d/%d (-1 = IGNORE)\n",
		        (int32_t)e.first, (int32_t)e.second, (int32_t)e.final_item, (int32_t)e.extra, (int32_t)e.vice_versa,
		        (int32_t)e.separable, (int32_t)e.enabled, (int32_t)e.combine_tg, (int32_t)e.separate_tg);
	}
	for (int32_t i = 0; i < NG_CINV_MAX_ITEMS && i < NUM_INVOBJ; i++) {
		const NGCinvItemConfig &it = c->items[i];
		if (!it.qty_rec) continue;
		fprintf(stderr, "CINV_DUMP: inv[%d] obj=%d quantity min=%d max=%d pickup=%d%s unlimited=%d divider=%d groups=%d/%d (-1 / 0 = the item's own)\n",
		        i, (int32_t)inventry_objects_list[i].object_number, it.qty_rec_min, it.qty_rec_max,
		        it.qty_pickup == NG_CINV_QTY_UNSET ? 0 : (int32_t)it.qty_pickup,
		        it.qty_pickup == NG_CINV_QTY_UNSET ? " (default)" : "", (int32_t)it.qty_unlimited,
		        (int32_t)it.qty_divider, (int32_t)it.qty_get_tg, (int32_t)it.qty_set_tg);
	}
	for (int32_t k = 0; k < c->ammo_with_weapon_count; k++) {
		const auto &r = c->ammo_with_weapon[k];
		fprintf(stderr, "CINV_DUMP: weapon inv %d brings %d%s of ammo inv %d, groups loaded %d load %d unload %d\n", (int32_t)r.weapon,
		        r.qty == NG_CINV_QTY_UNSET ? 0 : (int32_t)r.qty, r.qty == NG_CINV_QTY_UNSET ? " (default)" : "", (int32_t)r.ammo,
		        (int32_t)r.loaded_cg, (int32_t)r.load_tg, (int32_t)r.unload_tg);
	}
}

// ---------------------------------------------------------------------------
// The plugin's flipeffect triggers (see the header). Decoded straight from the
// plugin's open source (resources/trng_plugin_classicinventory_src,
// Plugin_ClassicInventory.cpp cbFlipEffectMine): Timer names a TR4
// inventory-object index, and 700-704 adjust its quantity. Only the quantity
// zeroing (704) is implemented — the single use any installed level makes
// (ABC: TG 151 removes the grenade gun's Normal Ammo, invobj 10, as part of
// an ammo-management scene). The others log so a level that uses them shows
// up in the census rather than silently doing nothing.
// ---------------------------------------------------------------------------
#include "../lara.h"
#include "../sound.h"          // SayNo, SoundEffect (flipeffects 706 / 707)
#include "trng.h"
#include "trng_flipeffect.h"    // flipeffect 53, the inventory key (706 / 707)

// ---------------------------------------------------------------------------
// The plugin's items: which exist, in what order, and what "quantity" means for
// each (setup.cpp setup_items / setup_<ITEM>, item.cpp ItemQuantity) - log 758.
// ---------------------------------------------------------------------------

// setup_items: the order in which the plugin makes its items. An item's place
// here decides its default sort index and breaks ties in the ring's sort.
static const int16_t cinv_setup_order[] = {
	INV_MEMCARD_LOAD_ITEM, INV_MEMCARD_SAVE_ITEM, INV_COMPASS_ITEM,
	INV_PISTOLS_ITEM, INV_PISTOLS_AMMO_ITEM,
	INV_SHOTGUN_ITEM, INV_SHOTGUN_AMMO1_ITEM, INV_SHOTGUN_AMMO2_ITEM,
	INV_UZI_ITEM, INV_UZI_AMMO_ITEM,
	INV_REVOLVER_ITEM, INV_REVOLVER_LASER_ITEM, INV_REVOLVER_AMMO_ITEM,
	INV_CROSSBOW_ITEM, INV_CROSSBOW_LASER_ITEM,
	INV_CROSSBOW_AMMO1_ITEM, INV_CROSSBOW_AMMO2_ITEM, INV_CROSSBOW_AMMO3_ITEM,
	INV_GRENADEGUN_ITEM, INV_GRENADEGUN_AMMO1_ITEM, INV_GRENADEGUN_AMMO2_ITEM, INV_GRENADEGUN_AMMO3_ITEM,
	INV_LASERSIGHT_ITEM, INV_CROWBAR_ITEM, INV_BINOCULARS_ITEM, INV_FLARE_INV_ITEM,
	INV_BIGMEDI_ITEM, INV_SMALLMEDI_ITEM,
	INV_PUZZLE1_ITEM, INV_PUZZLE2_ITEM, INV_PUZZLE3_ITEM, INV_PUZZLE4_ITEM, INV_PUZZLE5_ITEM, INV_PUZZLE6_ITEM,
	INV_PUZZLE7_ITEM, INV_PUZZLE8_ITEM, INV_PUZZLE9_ITEM, INV_PUZZLE10_ITEM, INV_PUZZLE11_ITEM, INV_PUZZLE12_ITEM,
	INV_PUZZLE1_COMBO1_ITEM, INV_PUZZLE1_COMBO2_ITEM, INV_PUZZLE2_COMBO1_ITEM, INV_PUZZLE2_COMBO2_ITEM,
	INV_PUZZLE3_COMBO1_ITEM, INV_PUZZLE3_COMBO2_ITEM, INV_PUZZLE4_COMBO1_ITEM, INV_PUZZLE4_COMBO2_ITEM,
	INV_PUZZLE5_COMBO1_ITEM, INV_PUZZLE5_COMBO2_ITEM, INV_PUZZLE6_COMBO1_ITEM, INV_PUZZLE6_COMBO2_ITEM,
	INV_PUZZLE7_COMBO1_ITEM, INV_PUZZLE7_COMBO2_ITEM, INV_PUZZLE8_COMBO1_ITEM, INV_PUZZLE8_COMBO2_ITEM,
	INV_KEY1_ITEM, INV_KEY2_ITEM, INV_KEY3_ITEM, INV_KEY4_ITEM, INV_KEY5_ITEM, INV_KEY6_ITEM,
	INV_KEY7_ITEM, INV_KEY8_ITEM, INV_KEY9_ITEM, INV_KEY10_ITEM, INV_KEY11_ITEM, INV_KEY12_ITEM,
	INV_KEY1_COMBO1_ITEM, INV_KEY1_COMBO2_ITEM, INV_KEY2_COMBO1_ITEM, INV_KEY2_COMBO2_ITEM,
	INV_KEY3_COMBO1_ITEM, INV_KEY3_COMBO2_ITEM, INV_KEY4_COMBO1_ITEM, INV_KEY4_COMBO2_ITEM,
	INV_KEY5_COMBO1_ITEM, INV_KEY5_COMBO2_ITEM, INV_KEY6_COMBO1_ITEM, INV_KEY6_COMBO2_ITEM,
	INV_KEY7_COMBO1_ITEM, INV_KEY7_COMBO2_ITEM, INV_KEY8_COMBO1_ITEM, INV_KEY8_COMBO2_ITEM,
	INV_PICKUP1_ITEM, INV_PICKUP2_ITEM, INV_PICKUP3_ITEM, INV_PICKUP4_ITEM,
	INV_PICKUP1_COMBO1_ITEM, INV_PICKUP1_COMBO2_ITEM, INV_PICKUP2_COMBO1_ITEM, INV_PICKUP2_COMBO2_ITEM,
	INV_PICKUP3_COMBO1_ITEM, INV_PICKUP3_COMBO2_ITEM, INV_PICKUP4_COMBO1_ITEM, INV_PICKUP4_COMBO2_ITEM,
	INV_QUEST1_ITEM, INV_QUEST2_ITEM, INV_QUEST3_ITEM, INV_QUEST4_ITEM, INV_QUEST5_ITEM, INV_QUEST6_ITEM,
	INV_BURNING_TORCH_ITEM,
	INV_EXAMINE1_ITEM, INV_EXAMINE2_ITEM, INV_EXAMINE3_ITEM,
	INV_WATERSKIN1_EMPTY_ITEM, INV_WATERSKIN1_1_ITEM, INV_WATERSKIN1_2_ITEM, INV_WATERSKIN1_3_ITEM,
	INV_WATERSKIN2_EMPTY_ITEM, INV_WATERSKIN2_1_ITEM, INV_WATERSKIN2_2_ITEM, INV_WATERSKIN2_3_ITEM,
	INV_WATERSKIN2_4_ITEM, INV_WATERSKIN2_5_ITEM,
	INV_CLOCKWORK_BEETLE_ITEM, INV_WINDING_KEY_ITEM /*COMBO1*/, INV_MECHANICAL_SCARAB_ITEM /*COMBO2*/,
};

bool NGCinvItemExists(int32_t inv_index) {
	if (NGCinvIsNewItem(inv_index)) {
		return NGCinvNewItemDefined(inv_index);
	}
	if (inv_index < 0 || inv_index > INV_EXAMINE3_ITEM) {
		return false;
	}
	const int32_t slot = inventry_objects_list[inv_index].object_number;
	return slot >= 0 && slot < NUMBER_OBJECTS && objects[slot].loaded;
}

bool NGCinvRingPlacement(int32_t inv_index, int32_t *ring_out, int32_t *sort_out, int32_t *rank_out) {
	if (inv_index < 0 || inv_index >= NUM_INVOBJ) {
		return false;
	}
	const NGCinvConfig *c = NGCinvCurrent();

	// Small enough to do whole each time: about 135 items, asked a few dozen
	// times when a ring is built.
	int32_t ring[NUM_INVOBJ], sort[NUM_INVOBJ], rank[NUM_INVOBJ];
	int32_t in_ring[NG_CINV_MAX_RING_ID + 1] = {};
	int32_t made = 0;
	for (int32_t i = 0; i < NUM_INVOBJ; i++) {
		ring[i] = -1;
		sort[i] = rank[i] = 0;
	}

	// setup_items: add_to_ring gives each item the number of items already on
	// its ring.
	for (size_t k = 0; k < sizeof(cinv_setup_order) / sizeof(cinv_setup_order[0]); k++) {
		const int32_t inv = cinv_setup_order[k];
		if (!NGCinvItemExists(inv)) continue;
		ring[inv] = NGCinvDefaultRing(inventry_objects_list[inv].object_number);
		sort[inv] = in_ring[ring[inv]]++;
		rank[inv] = made++;
	}

	// customize_inventory: item id by item id (= INV_ index order, the
	// plugin-made items last). customize_item makes a new item and appends it
	// to the INVENTORY ring AS IT STANDS THEN - after the moves of every item
	// before it; customize_item_ring then moves the item.
	for (int32_t inv = 0; inv < NUM_INVOBJ; inv++) {
		if (NGCinvIsNewItem(inv)) {
			if (!NGCinvNewItemDefined(inv)) continue;
			int32_t n = 0;
			for (int32_t j = 0; j < NUM_INVOBJ; j++) {
				if (ring[j] == NG_CINV_RING_INVENTORY) n++;
			}
			ring[inv] = NG_CINV_RING_INVENTORY;
			sort[inv] = n;
			rank[inv] = made++;
		}
		if (ring[inv] < 0 || !c) continue;
		const NGCinvItemConfig &it = c->items[inv];
		if (it.ring_id != NG_CINV_IGNORE) {
			ring[inv] = it.ring_id;
			if (it.sort_index != NG_CINV_IGNORE) sort[inv] = it.sort_index;
		}
	}

	if (ring[inv_index] < 0) {
		return false;
	}
	if (ring_out) *ring_out = ring[inv_index];
	if (sort_out) *sort_out = sort[inv_index];
	if (rank_out) *rank_out = rank[inv_index];
	return true;
}

// --- quantities ----------------------------------------------------------------
// Each item's ItemQuantity is a getter, a setter, limits, a divider and
// "supports unlimited". The kinds below are setup.cpp's lambdas.
enum CinvQtyKind {
	CINV_QTY_NONE,        // no ItemQuantity (the burning torch): triggers do nothing
	CINV_QTY_PRIVATE,     // the plugin's own table (compass, load, save, plugin-made items)
	CINV_QTY_COUNT16,     // a 16-bit counter of Lara's (medipacks, flares, ammunition)
	CINV_QTY_COUNT8,      // an 8-bit counter / flag byte
	CINV_QTY_BITS8,       // "all of these bits" of a byte - set / clear them all
	CINV_QTY_BITS16,
	CINV_QTY_WEAPON_BARE, // revolver / crossbow WITHOUT the lasersight: reads PRESENT && !LASERSIGHT, writes PRESENT
	CINV_QTY_WATERSKIN,   // the skin is at fill level `mask`; writes that level (qty 1) or no skin
};

struct CinvQty {
	CinvQtyKind kind;
	void *field;
	int32_t mask;
	int32_t max;          // the default quantity_max (quantity_min is 0 throughout)
	int32_t divider;
	bool unlimited;       // supports_unlimited
	int16_t get_tg = -1, set_tg = -1;   // the level's groups in place of the getter / setter
};

static CinvQty cinv_qty_of(int32_t inv) {
	const int32_t MAX16 = 32767;
	if (inv == INV_COMPASS_ITEM || inv == INV_MEMCARD_LOAD_ITEM || inv == INV_MEMCARD_SAVE_ITEM)
		return { CINV_QTY_PRIVATE, nullptr, 0, MAX16, 1, true };
	if (NGCinvIsNewItem(inv))
		return { CINV_QTY_PRIVATE, nullptr, 0, MAX16, 1, false };

	if (inv >= INV_PUZZLE1_ITEM && inv <= INV_PUZZLE12_ITEM)
		return { CINV_QTY_COUNT8, &lara.puzzleitems[inv - INV_PUZZLE1_ITEM], 0, 255, 1, false };
	if (inv >= INV_PUZZLE1_COMBO1_ITEM && inv <= INV_PUZZLE8_COMBO2_ITEM)
		return { CINV_QTY_BITS16, &lara.puzzleitemscombo, 1 << (inv - INV_PUZZLE1_COMBO1_ITEM), 1, 1, false };
	if (inv >= INV_KEY1_ITEM && inv <= INV_KEY12_ITEM)
		return { CINV_QTY_BITS16, &lara.keyitems, 1 << (inv - INV_KEY1_ITEM), 1, 1, false };
	if (inv >= INV_KEY1_COMBO1_ITEM && inv <= INV_KEY8_COMBO2_ITEM)
		return { CINV_QTY_BITS16, &lara.keyitemscombo, 1 << (inv - INV_KEY1_COMBO1_ITEM), 1, 1, false };
	if (inv >= INV_PICKUP1_ITEM && inv <= INV_PICKUP4_ITEM)
		return { CINV_QTY_BITS16, &lara.pickupitems, 1 << (inv - INV_PICKUP1_ITEM), 1, 1, false };
	if (inv >= INV_PICKUP1_COMBO1_ITEM && inv <= INV_PICKUP4_COMBO2_ITEM)
		return { CINV_QTY_BITS16, &lara.pickupitemscombo, 1 << (inv - INV_PICKUP1_COMBO1_ITEM), 1, 1, false };
	if (inv >= INV_QUEST1_ITEM && inv <= INV_QUEST6_ITEM)
		return { CINV_QTY_BITS16, &lara.questitems, 1 << (inv - INV_QUEST1_ITEM), 1, 1, false };
	if (inv >= INV_WATERSKIN1_EMPTY_ITEM && inv <= INV_WATERSKIN1_3_ITEM)
		return { CINV_QTY_WATERSKIN, &lara.small_water_skin, inv - INV_WATERSKIN1_EMPTY_ITEM + 1, 1, 1, false };
	if (inv >= INV_WATERSKIN2_EMPTY_ITEM && inv <= INV_WATERSKIN2_5_ITEM)
		return { CINV_QTY_WATERSKIN, &lara.big_water_skin, inv - INV_WATERSKIN2_EMPTY_ITEM + 1, 1, 1, false };

	switch (inv) {
		case INV_SMALLMEDI_ITEM:  return { CINV_QTY_COUNT16, &lara.num_small_medipack, 0, MAX16, 1, true };
		case INV_BIGMEDI_ITEM:    return { CINV_QTY_COUNT16, &lara.num_large_medipack, 0, MAX16, 1, true };
		case INV_FLARE_INV_ITEM:  return { CINV_QTY_COUNT16, &lara.num_flares, 0, MAX16, 1, true };
		case INV_BINOCULARS_ITEM: return { CINV_QTY_COUNT8, &lara.binoculars, 0, 1, 1, false };
		case INV_CROWBAR_ITEM:    return { CINV_QTY_COUNT8, &lara.crowbar, 0, 1, 1, false };
		case INV_LASERSIGHT_ITEM: return { CINV_QTY_COUNT8, &lara.lasersight, 0, 1, 1, false };
		case INV_EXAMINE1_ITEM:   return { CINV_QTY_COUNT8, &lara.examine1, 0, 1, 1, false };
		case INV_EXAMINE2_ITEM:   return { CINV_QTY_COUNT8, &lara.examine2, 0, 1, 1, false };
		case INV_EXAMINE3_ITEM:   return { CINV_QTY_COUNT8, &lara.examine3, 0, 1, 1, false };

		// A weapon is its PRESENT bit: quantity 1 or 0, and writing a quantity
		// touches that bit only.
		case INV_PISTOLS_ITEM:    return { CINV_QTY_BITS8, &lara.pistols_type_carried, W_PRESENT, MAX16, 1, false };
		case INV_SHOTGUN_ITEM:    return { CINV_QTY_BITS8, &lara.shotgun_type_carried, W_PRESENT, MAX16, 1, false };
		case INV_UZI_ITEM:        return { CINV_QTY_BITS8, &lara.uzis_type_carried, W_PRESENT, MAX16, 1, false };
		case INV_GRENADEGUN_ITEM: return { CINV_QTY_BITS8, &lara.grenade_type_carried, W_PRESENT, MAX16, 1, false };
		case INV_REVOLVER_ITEM:   return { CINV_QTY_WEAPON_BARE, &lara.sixshooter_type_carried, 0, MAX16, 1, false };
		case INV_CROSSBOW_ITEM:   return { CINV_QTY_WEAPON_BARE, &lara.crossbow_type_carried, 0, MAX16, 1, false };
		case INV_REVOLVER_LASER_ITEM: return { CINV_QTY_BITS8, &lara.sixshooter_type_carried, W_PRESENT | W_LASERSIGHT, MAX16, 1, false };
		case INV_CROSSBOW_LASER_ITEM: return { CINV_QTY_BITS8, &lara.crossbow_type_carried, W_PRESENT | W_LASERSIGHT, MAX16, 1, false };

		case INV_PISTOLS_AMMO_ITEM:      return { CINV_QTY_COUNT16, &lara.num_pistols_ammo, 0, MAX16, 1, true };
		case INV_SHOTGUN_AMMO1_ITEM:     return { CINV_QTY_COUNT16, &lara.num_shotgun_ammo1, 0, MAX16, 6, true };
		case INV_SHOTGUN_AMMO2_ITEM:     return { CINV_QTY_COUNT16, &lara.num_shotgun_ammo2, 0, MAX16, 6, true };
		case INV_UZI_AMMO_ITEM:          return { CINV_QTY_COUNT16, &lara.num_uzi_ammo, 0, MAX16, 1, true };
		case INV_REVOLVER_AMMO_ITEM:     return { CINV_QTY_COUNT16, &lara.num_revolver_ammo, 0, MAX16, 1, true };
		case INV_CROSSBOW_AMMO1_ITEM:    return { CINV_QTY_COUNT16, &lara.num_crossbow_ammo1, 0, MAX16, 1, true };
		case INV_CROSSBOW_AMMO2_ITEM:    return { CINV_QTY_COUNT16, &lara.num_crossbow_ammo2, 0, MAX16, 1, true };
		case INV_CROSSBOW_AMMO3_ITEM:    return { CINV_QTY_COUNT16, &lara.num_crossbow_ammo3, 0, MAX16, 1, true };
		case INV_GRENADEGUN_AMMO1_ITEM:  return { CINV_QTY_COUNT16, &lara.num_grenade_ammo1, 0, MAX16, 1, true };
		case INV_GRENADEGUN_AMMO2_ITEM:  return { CINV_QTY_COUNT16, &lara.num_grenade_ammo2, 0, MAX16, 1, true };
		case INV_GRENADEGUN_AMMO3_ITEM:  return { CINV_QTY_COUNT16, &lara.num_grenade_ammo3, 0, MAX16, 1, true };

		// CBEET_BEETLE_WITH_KEY 1, CBEET_KEY_SINGLE 2 (COMBO1), CBEET_BEETLE_SINGLE 4 (COMBO2)
		case INV_CLOCKWORK_BEETLE_ITEM:  return { CINV_QTY_BITS8, &lara.mechanical_scarab, 1, 1, 1, false };
		case INV_WINDING_KEY_ITEM:       return { CINV_QTY_BITS8, &lara.mechanical_scarab, 2, 1, 1, false };
		case INV_MECHANICAL_SCARAB_ITEM: return { CINV_QTY_BITS8, &lara.mechanical_scarab, 4, 1, 1, false };
	}

	return { CINV_QTY_NONE, nullptr, 0, 0, 1, false };
}

// The getter / setter lambdas: the value as the engine stores it.
//
// Or the level's own (CUST_CINV_ITEM_QUANTITY, log 1260): `PerformTriggerGroup(id)`
// with the quantity handed over in TRNG's CurrentValue - read after the getter's
// group, set before the setter's. One group for each is enough for any variable the
// script can reach; what the engine counts is then not asked.
static void cinv_qty_group(int16_t tg) {
	if (tg >= 0) {
		const NG_TRIGGER_GROUP *group = NGGetTriggerGroupOrEmpty((uint32_t)tg);
		if (group && group->data_size > 0) NGTriggerGroupFunction((uint32_t)tg, TRIGGER_GROUP_EXECUTION_MULTIPLE);
	}
}

static int32_t cinv_qty_raw_get(int32_t inv, const CinvQty &q) {
	if (q.get_tg != -1) {
		cinv_qty_group(q.get_tg);
		return ng_current_value;
	}
	switch (q.kind) {
		case CINV_QTY_PRIVATE:     return NGCinvGetItemQty((int16_t)inv);
		case CINV_QTY_COUNT16:     return *(int16_t*)q.field;
		case CINV_QTY_COUNT8:      return *(uint8_t*)q.field;
		case CINV_QTY_BITS8:       return (*(uint8_t*)q.field & q.mask) == q.mask ? 1 : 0;
		case CINV_QTY_BITS16:      return (*(uint16_t*)q.field & q.mask) == q.mask ? 1 : 0;
		case CINV_QTY_WEAPON_BARE: return (*(uint8_t*)q.field & W_PRESENT) && !(*(uint8_t*)q.field & W_LASERSIGHT) ? 1 : 0;
		case CINV_QTY_WATERSKIN:   return *(uint8_t*)q.field == q.mask ? 1 : 0;
		default:                   return 0;
	}
}

static void cinv_qty_raw_set(int32_t inv, const CinvQty &q, int32_t qty) {
	if (q.set_tg != -1) {
		ng_current_value = qty;
		cinv_qty_group(q.set_tg);
		return;
	}
	switch (q.kind) {
		case CINV_QTY_PRIVATE:     NGCinvSetItemQty((int16_t)inv, qty); break;
		case CINV_QTY_COUNT16:     *(int16_t*)q.field = (int16_t)qty; break;
		case CINV_QTY_COUNT8:      *(uint8_t*)q.field = (uint8_t)qty; break;
		case CINV_QTY_BITS8:
			if (qty != 0) *(uint8_t*)q.field |= (uint8_t)q.mask;
			else *(uint8_t*)q.field &= (uint8_t)~q.mask;
			break;
		case CINV_QTY_BITS16:
			if (qty != 0) *(uint16_t*)q.field |= (uint16_t)q.mask;
			else *(uint16_t*)q.field &= (uint16_t)~q.mask;
			break;
		case CINV_QTY_WEAPON_BARE:
			if (qty != 0) *(uint8_t*)q.field |= W_PRESENT;
			else *(uint8_t*)q.field &= (uint8_t)~W_PRESENT;
			break;
		case CINV_QTY_WATERSKIN:   *(uint8_t*)q.field = qty == 1 ? (uint8_t)q.mask : 0; break;
		default: break;
	}
}

// The item's quantity component with the level's CUST_CINV_ITEM_QUANTITY laid
// over it (customize_item_quantity, in its order: min, max, swap if crossed,
// unlimited, divider). False = no item, or an item without a quantity.
static bool cinv_qty_resolve(int32_t inv, CinvQty *q, int32_t *qmin, int32_t *qmax) {
	if (!NGCinvItemExists(inv)) {
		return false;
	}
	*q = cinv_qty_of(inv);
	const NGCinvConfig *c = NGCinvCurrent();
	const NGCinvItemConfig *it = (c && inv >= 0 && inv < NG_CINV_MAX_ITEMS && c->items[inv].qty_rec) ? &c->items[inv] : nullptr;
	if (q->kind == CINV_QTY_NONE) {
		if (!it) return false;
		q->max = 32767;   // ItemQuantity(): reads 0, writes nothing, until a group does it
	}
	*qmin = 0;
	*qmax = q->max;
	if (it) {
		if (it->qty_rec_min != -1) *qmin = it->qty_rec_min;
		if (it->qty_rec_max != -1) *qmax = it->qty_rec_max;
		if (*qmin > *qmax) {
			const int32_t t = *qmin;
			*qmin = *qmax;
			*qmax = t;
		}
		if (it->qty_unlimited >= 0) q->unlimited = it->qty_unlimited != 0;
		if (it->qty_divider > 0) q->divider = it->qty_divider;
		q->get_tg = it->qty_get_tg;
		q->set_tg = it->qty_set_tg;
	}
	return true;
}

bool NGCinvQtyHasRecord(int32_t inv_index) {
	const NGCinvItemConfig *it = cinv_item(inv_index);
	return it && it->qty_rec;
}

bool NGCinvQtyIsLevels(int32_t inv_index) {
	const NGCinvItemConfig *it = cinv_item(inv_index);
	return it && it->qty_rec && (it->qty_get_tg != -1 || it->qty_divider > 0);
}

bool NGCinvQtyDefined(int32_t inv_index) {
	CinvQty q;
	int32_t qmin, qmax;
	return cinv_qty_resolve(inv_index, &q, &qmin, &qmax);
}

// ItemQuantity::get - unlimited passes through, anything else is divided and
// ROUNDED (core::round).
int32_t NGCinvQtyGet(int32_t inv_index) {
	CinvQty q;
	int32_t qmin, qmax;
	if (!cinv_qty_resolve(inv_index, &q, &qmin, &qmax)) {
		return 0;
	}
	const int32_t raw = cinv_qty_raw_get(inv_index, q);
	if (raw == NG_CINV_QTY_UNLIMITED) {
		return raw;
	}
	return (int32_t)lroundf((float)raw / (float)q.divider);
}

// ItemQuantity::set - the quantity times the divider must lie inside the
// limits (they are in the engine's units), or be "unlimited" on an item that
// supports it; anything else is REFUSED, not clamped.
static bool cinv_qty_store(int32_t inv_index, int32_t qty) {
	CinvQty q;
	int32_t qmin, qmax;
	if (!cinv_qty_resolve(inv_index, &q, &qmin, &qmax)) {
		return false;
	}
	if (qty != NG_CINV_QTY_UNLIMITED) {
		qty *= q.divider;
	}
	if ((qty >= qmin && qty <= qmax) || (qty == NG_CINV_QTY_UNLIMITED && q.unlimited)) {
		cinv_qty_raw_set(inv_index, q, qty);
		return true;
	}
	return false;
}

static bool cinv_qty_exchange = false;

bool NGCinvQtySet(int32_t inv_index, int32_t qty) {
	if (!cinv_qty_store(inv_index, qty)) {
		return false;
	}
	if (!cinv_qty_exchange) T4PlusSetValidLaraGunType();   // a weapon taken out of Lara's hands is put away (the port's, as for TRNG's own triggers)
	return true;
}

// Between the two calls a combination takes a weapon away and gives it back with its sight:
// the look at Lara's hands waits for the end (log 1262).
void NGCinvQtyExchange(bool begin) {
	cinv_qty_exchange = begin;
	if (!begin) T4PlusSetValidLaraGunType();
}

// ItemQuantity::increase / decrease - an unlimited quantity is left alone; the
// new quantity is capped at the limit BEFORE set() multiplies it.
bool NGCinvQtyIncrease(int32_t inv_index, int32_t qty) {
	CinvQty q;
	int32_t qmin, qmax;
	if (!cinv_qty_resolve(inv_index, &q, &qmin, &qmax)) {
		return false;
	}
	const int32_t old = NGCinvQtyGet(inv_index);
	if (old == NG_CINV_QTY_UNLIMITED) {
		return false;
	}
	const int32_t want = old + qty;
	NGCinvQtySet(inv_index, want < qmax ? want : qmax);
	return NGCinvQtyGet(inv_index) != old;
}

bool NGCinvQtyDecrease(int32_t inv_index, int32_t qty) {
	CinvQty q;
	int32_t qmin, qmax;
	if (!cinv_qty_resolve(inv_index, &q, &qmin, &qmax)) {
		return false;
	}
	const int32_t old = NGCinvQtyGet(inv_index);
	if (old == NG_CINV_QTY_UNLIMITED) {
		return false;
	}
	const int32_t want = old - qty;
	NGCinvQtySet(inv_index, want > qmin ? want : qmin);
	return NGCinvQtyGet(inv_index) != old;
}

// --- ClassicInventory conditions ------------------------------------------
//
// The plugin's own `cbConditionMine` (Plugin_ClassicInventory.cpp) has six:
//   100 always <Extra>       101 qty >= Extra          102 qty < Extra
//   103 item is SELECTED     104 item was LAST USED    105 inventory enabled
// - the same six, in the same order, in all five builds the games ship (1.1.0.0
// TRBiohazard 0x10001970, Shadow of Darkness 0x10001b00, ABC 0x10001c60,
// Cleopatra / Monkey King 0x10001c50; log 983). All six are here since log 983;
// before it 100 was said to be "answered by the dispatcher" and was not (it fell
// to the unimplemented report and came out FALSE), 104 and 105 were missing. Only
// 101 - 103 have an installed use.
//
// `item_id_selected` is written when the inventory CLOSES, from whatever the
// ring highlights then (StateSystem::cleanup; log 797), and it persists - which is the point:
// TRBiohazard level 8 polls this from a GlobalTrigger, so that highlighting
// EXAMINE3 plays a voice track, prints a line and starts an organizer.
static int16_t ng_cinv_selected_inv_item = -1;

// `item_id_used` (condition 104), the plugin's LOCAL field beside it: written in
// the same cleanup, and only when the visit ended by an item's action - its
// USE / EQUIP, a CUSTOM or other added action, a map's marker (state.cpp sets
// `inventory_state.item_used` in ItemActiveState's last branch and in MapState;
// not for Statistics / Options / Controls / Exit to title, a context ring or a
// passport page); cleared at EVERY opening (OpeningState::start) and at a level
// start. So it reads "the item the last visit was closed with", and nothing once
// the ring is open again. Saved in the port's chunk 0x8474.
static int16_t ng_cinv_used_inv_item = -1;

// Flipeffect 707 (InventoryState::activate_selected_item_on_open): the next ring
// to open takes its item out at once - IdleState::update, the first idle frame.
// Not saved by the plugin (InventoryState is not in its save block).
static bool ng_cinv_activate_on_open = false;

void NGCinvSetUsedInvItem(int16_t inv_item) {
	ng_cinv_used_inv_item = (inv_item >= 0 && inv_item < NUM_INVOBJ) ? inv_item : -1;
	if (T4P_GETENV("T4P_DEBUG_CINV")) {
		fprintf(stderr, "CINV_USED: last used item -> %d\n", (int32_t)ng_cinv_used_inv_item);
		fflush(stderr);
	}
}

int16_t NGCinvGetUsedInvItem() {
	return ng_cinv_used_inv_item;
}

bool NGCinvTakeActivateOnOpen() {
	const bool on = ng_cinv_activate_on_open;
	ng_cinv_activate_on_open = false;
	return on;
}

void NGCinvSetSelectedInvItem(int16_t inv_item) {
	if (inv_item < 0 || inv_item >= NUM_INVOBJ) {
		return;
	}

	if (ng_cinv_selected_inv_item != inv_item && T4P_GETENV("T4P_DEBUG_CINV")) {
		fprintf(stderr, "CINV_SELECTED: inv_item %d -> %d\n", ng_cinv_selected_inv_item, inv_item);
		fflush(stderr);
	}

	ng_cinv_selected_inv_item = inv_item;
}

int16_t NGCinvGetSelectedInvItem() {
	return ng_cinv_selected_inv_item;
}

// cbInitLoadNewLevel: ring INVENTORY, no item selected or used - a savegame's own
// values (chunks 0x8469, 0x845E, 0x8474) follow. The inventory's state (a pending
// 707) is the level's setup's and goes with it.
void NGCinvResetSelectedInvItem() {
	ng_cinv_selected_inv_item = -1;
	ng_cinv_used_inv_item = -1;
	ng_cinv_activate_on_open = false;
	NGCinvSetSelectedRing(NG_CINV_RING_INVENTORY);
}

bool NGCinvCondition(int32_t condition_number, int32_t object, int32_t extra, bool *handled) {
	if (handled) {
		*handled = false;
	}

	// 101 / 102 - "the item's quantity is at least / less than Extra"
	// (trigger.cpp): unlimited is "at least" anything; an item that does not
	// exist or has no quantity makes both false.
	if (condition_number == 101 || condition_number == 102) {
		if (handled) {
			*handled = true;
		}
		if (!NGCinvQtyDefined(object)) {
			return false;
		}
		const int32_t qty = NGCinvQtyGet(object);
		if (condition_number == 101) {
			return qty == NG_CINV_QTY_UNLIMITED || qty >= extra;
		}
		return qty != NG_CINV_QTY_UNLIMITED && qty < extra;
	}

	// 100 - "Always (E)": true when Extra is not 0. 105 - "the classic ring
	// inventory is (E)": Extra 1 asks for enabled, 0 for disabled; enabled is the
	// level's CUST_CINV record (the plugin's InventoryData::enabled, true without
	// one - NGCinvActive).
	if (condition_number == 100 || condition_number == 105) {
		if (handled) {
			*handled = true;
		}
		const bool result = condition_number == 100 ? extra != 0 : (extra != 0) == NGCinvActive();
		if (T4P_GETENV("T4P_DEBUG_CINV")) {
			fprintf(stderr, "CINV_COND%d: extra=%d%s -> %d\n", condition_number, extra,
			        condition_number == 105 ? (NGCinvActive() ? " (ring on)" : " (ring off)") : "", (int32_t)result);
			fflush(stderr);
		}
		return result;
	}

	if (condition_number != 103 && condition_number != 104) {
		return false;
	}

	if (handled) {
		*handled = true;
	}

	// `object` arrives in the same 0-based item_index space the 700-series
	// flipeffects use - the plugin converts both with item_index_to_item_id and
	// compares item ids, which is the same comparison one step later.
	if (condition_number == 104) {
		const bool used = (object >= 0 && object < NUM_INVOBJ && (int16_t)object == ng_cinv_used_inv_item);
		if (T4P_GETENV("T4P_DEBUG_CINV")) {
			fprintf(stderr, "CINV_COND104: item_index=%d last used=%d -> %d\n", object, (int32_t)ng_cinv_used_inv_item, (int32_t)used);
			fflush(stderr);
		}
		return used;
	}
	const bool result = (object >= 0 && object < NUM_INVOBJ &&
	                     (int16_t)object == ng_cinv_selected_inv_item);

	if (T4P_GETENV("T4P_DEBUG_CINV")) {
		static int32_t dbg_last = -2;
		const int32_t packed = (int32_t)result + 1;
		if (dbg_last != packed) {
			dbg_last = packed;
			fprintf(stderr, "CINV_COND103: item_index=%d selected=%d -> %d\n",
			        object, (int32_t)ng_cinv_selected_inv_item, (int32_t)result);
			fflush(stderr);
		}
	}

	return result;
}

bool NGCinvFlipEffect(int32_t flip_number, int32_t timer, int32_t extra) {
	if (flip_number < 700 || flip_number > 708) {
		return false;
	}

	// 700 / 701 / 702 / 703 / 704 - more, less, set, unlimited, none
	// (Plugin_ClassicInventory.cpp cbFlipEffectMine -> trigger.cpp -> the item's
	// ItemQuantity). `timer` is the plugin's item index, which is the INV_ index
	// here (UZI 0 ... EXAMINE3 118, the plugin-made items from 120).
	//
	// The rules are the quantity's own (NGCinvQty*, above) and were raw
	// arithmetic on the engine's field until log 758: an item that is not in
	// the level, or has no quantity, is left alone; an unlimited quantity is
	// not counted up or down; a weapon is its PRESENT bit (one more of a
	// weapon Lara holds changes nothing - it used to take the weapon away);
	// shotgun shells count in shells, six units each; a quantity outside the
	// item's limits is refused; and "unlimited" is refused by an item that
	// does not support it (weapons, puzzle items, keys ...).
	if (flip_number >= 700 && flip_number <= 704) {
		const int32_t before = NGCinvQtyGet(timer);
		bool defined = NGCinvQtyDefined(timer);
		bool changed = false;
		if (flip_number == 700) {
			changed = NGCinvQtyIncrease(timer, extra);
		} else if (flip_number == 701) {
			changed = NGCinvQtyDecrease(timer, extra);
		} else if (flip_number == 702) {
			changed = NGCinvQtySet(timer, extra);
		} else if (flip_number == 703) {
			changed = NGCinvQtySet(timer, NG_CINV_QTY_UNLIMITED);
		} else {
			changed = NGCinvQtySet(timer, 0);
		}
		if (T4P_GETENV("T4P_DEBUG_CINV")) {
			fprintf(stderr, "CINV_FLIP%d: item_index=%d qty=%d: %s, quantity %d -> %d%s\n",
			        flip_number, timer, extra,
			        !defined ? (NGCinvItemExists(timer) ? "the item has no quantity" : "no such item in this level") : "ok",
			        before, NGCinvQtyGet(timer), defined && !changed ? " (unchanged)" : "");
			fflush(stderr);
		}
		return true;
	}

	// 705 / 706 / 707 - "Set <&> as selected for next inventory opening", "... as
	// selected and open inventory in (E) way", "... as activated and open
	// inventory in (E) way" (trigger.cpp flipeffect_open_inventory_at_item; the
	// same routine in all five shipped builds: 1.1.0.0 0x10059cf0, Shadow of
	// Darkness 0x1005b070, ABC 0x1005fcf0, Cleopatra 0x1005fd30, Monkey King
	// 0x1005fc80 - log 983). An item that is not in the level, has no quantity,
	// a quantity of 0 or no ring is "missing": nothing happens, and with (E) = 2
	// Lara says no (the exe's SayNo, 0x45ECB0; 1.1.0.0 calls SoundEffect(2, 0, 0)
	// itself - the same sample without SFX_ALWAYS). Otherwise the item's ring
	// and the item become the selection the next opening uses (build_inventory),
	// and 706 / 707 open the inventory at once: the plugin sets its force_open
	// past its own first-press guard and performs TRNG flipeffects 51 / 52 / 53
	// with the inventory command (14) - disable, enable, and a one-frame press.
	// The first two only reset the plugin's own key state, which this port does
	// not keep apart from the engine's; the press is the same flipeffect 53 here,
	// so the inventory opens on the next frame's input, through every gate a
	// player's press meets. 707 also takes the item out on the ring's first idle
	// frame (IdleState::update -> ItemActivateState). No installed level uses
	// any of the three.
	if (flip_number >= 705 && flip_number <= 707) {
		int32_t ring = 0, sort = 0, rank = 0;
		const bool found = NGCinvQtyDefined(timer) && NGCinvQtyGet(timer) != 0 &&
		                   NGCinvRingPlacement(timer, &ring, &sort, &rank) && ring >= 0;
		if (T4P_GETENV("T4P_DEBUG_CINV")) {
			fprintf(stderr, "CINV_FLIP%d: item_index=%d (E)=%d: %s\n", flip_number, timer, extra,
			        found ? "selected" : (flip_number != 705 && extra == 2 ? "missing, Lara says no" : "missing"));
			fflush(stderr);
		}
		if (!found) {
			if (flip_number != 705 && extra == 2) {
				if (NGCinvPluginHasOldActionRecord()) {
					SoundEffect(SFX_LARA_NO, nullptr, 0);   // 1.1.0.0 (TRBiohazard's build)
				} else {
					SayNo();
				}
			}
			return true;
		}
		NGCinvSetSelectedRing(ring);
		NGCinvSetSelectedInvItem((int16_t)timer);
		if (flip_number != 705) {
			if (flip_number == 707) {
				ng_cinv_activate_on_open = true;
			}
			keyboard_simulate_receivement_of_keyboard_command(14, 0);
		}
		return true;
	}

	if (flip_number == 708) {
		// PickupDisplay(item_id): any item, a plugin-made one too; one the level does
		// not have shows nothing (log 1260).
		const bool exists = NGCinvItemExists(timer);
		if (exists) {
			T4ShowObjectPickup(NGCinvInvIndexToObjectNumber((int16_t)timer), MAX_PICKUP_DISPLAYABLE_LIFETIME, false, (int16_t)timer);
		}
		if (T4P_GETENV("T4P_DEBUG_CINV")) {
			fprintf(stderr, "CINV_FLIP708: item_index=%d %s\n", timer, exists ? "pickup notifier shown" : "is not in this level");
			fflush(stderr);
		}
		return true;
	}

	NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
	      "ClassicInventory flipeffect %d (inv object %d, qty %d) is not implemented",
	      flip_number, timer, extra);
	return true;
}

// ---------------------------------------------------------------------------
// The plugin's PICKUP rule (logs 730, 1260).
//
// The builds from 2020 on replace tomb4's picked_up_object (0x43E380) with their own
// routine (Plugin_ClassicInventory.cpp patch_01_picked_up_object -> action.cpp
// pickup_item): the item's quantity grows by its `pickup` amount, a WEAPON also
// brings `qty_with_weapon` of each of its ammunition types and loads the first
// one that came with it if nothing is loaded, and an AMMUNITION loads itself
// into any of its weapons that has nothing loaded. The amounts are the plugin's
// defaults (setup.cpp) unless the level sets its own with
// Customize=CUST_CINV_ITEM_QUANTITY (cat 7) / CUST_CINV_AMMO (cat 18).
//
// The defaults are tomb4's amounts with ONE difference: GRENADE_GUN_AMMO1 brings 10
// grenades, where tomb4 gives 4. A pickup goes through the item's quantity, its
// limits and its groups (log 1260; weapons and ammunition only until then), and an
// item the level does not have, or one without a quantity (the torch), gets nothing.
//
// The two 2019 builds (TRBiohazard; Shadow of Darkness, Monastery) have neither the
// patch nor the amounts: there tomb4's routine runs, with the amounts TRNG's CUST_AMMO
// gives a level - Shadow of Darkness sets four. Until log 1260 the port gave those
// three games the rule of 2020.
// ---------------------------------------------------------------------------
bool NGCinvPluginIsBuild2019();   // trng_script_parser.cpp

struct CinvPickupAmount { int16_t inv; int16_t pickup; };
struct CinvWeaponInfo { int16_t inv, combo; int8_t *carried; int16_t ammo[3]; int16_t with_weapon[3]; };

// setup.cpp's `pickup` of an item, in the item's own unit (a shotgun shell is six of
// tomb4's): 1 but for these.
static int32_t cinv_default_pickup(int32_t inv) {
	static const CinvPickupAmount table[] = {
		{ INV_PISTOLS_AMMO_ITEM,     -1 },
		{ INV_SHOTGUN_AMMO1_ITEM,     6 },
		{ INV_SHOTGUN_AMMO2_ITEM,     6 },
		{ INV_UZI_AMMO_ITEM,         30 },
		{ INV_REVOLVER_AMMO_ITEM,     6 },
		{ INV_CROSSBOW_AMMO1_ITEM,   10 },
		{ INV_CROSSBOW_AMMO2_ITEM,   10 },
		{ INV_CROSSBOW_AMMO3_ITEM,   10 },
		{ INV_GRENADEGUN_AMMO1_ITEM, 10 },
		{ INV_GRENADEGUN_AMMO2_ITEM,  4 },
		{ INV_GRENADEGUN_AMMO3_ITEM,  4 },
		{ INV_FLARE_INV_ITEM,        12 },
	};
	for (const CinvPickupAmount &a : table) {
		if (a.inv == inv) return a.pickup;
	}
	return 1;
}

// setup.cpp, the setup_tr4_ammo list (the two lasersight combinations are weapons of
// their own there, with the same flags and the same amounts).
static const CinvWeaponInfo *cinv_weapon_info(int32_t inv) {
	static const CinvWeaponInfo table[] = {
		{ INV_PISTOLS_ITEM,    -1,                      &lara.pistols_type_carried,    { INV_PISTOLS_AMMO_ITEM, -1, -1 },                                                  { -1, 0, 0 } },
		{ INV_SHOTGUN_ITEM,    -1,                      &lara.shotgun_type_carried,    { INV_SHOTGUN_AMMO1_ITEM, INV_SHOTGUN_AMMO2_ITEM, -1 },                             { 6, 0, 0 } },
		{ INV_UZI_ITEM,        -1,                      &lara.uzis_type_carried,       { INV_UZI_AMMO_ITEM, -1, -1 },                                                      { 30, 0, 0 } },
		{ INV_REVOLVER_ITEM,   INV_REVOLVER_LASER_ITEM, &lara.sixshooter_type_carried, { INV_REVOLVER_AMMO_ITEM, -1, -1 },                                                 { 6, 0, 0 } },
		{ INV_CROSSBOW_ITEM,   INV_CROSSBOW_LASER_ITEM, &lara.crossbow_type_carried,   { INV_CROSSBOW_AMMO1_ITEM, INV_CROSSBOW_AMMO2_ITEM, INV_CROSSBOW_AMMO3_ITEM },      { 10, 0, 0 } },
		{ INV_GRENADEGUN_ITEM, -1,                      &lara.grenade_type_carried,    { INV_GRENADEGUN_AMMO1_ITEM, INV_GRENADEGUN_AMMO2_ITEM, INV_GRENADEGUN_AMMO3_ITEM }, { 10, 0, 0 } },
	};
	for (const CinvWeaponInfo &w : table) {
		if (w.inv == inv || (w.combo >= 0 && w.combo == inv)) return &w;
	}
	return nullptr;
}

// A weapon's ammunition in the plugin's order: setup_tr4_ammo's, each only when the level
// has both items, then what the level's record adds.
int32_t NGCinvAmmoPairs(int32_t weapon_inv, NGCinvAmmoPair *out) {
	const NGCinvConfig *c = NGCinvCurrent();
	if (!c || !NGCinvItemExists(weapon_inv)) return 0;
	int32_t n = 0;
	const CinvWeaponInfo *w = cinv_weapon_info(weapon_inv);
	for (int32_t a = 0; w && a < 3 && w->ammo[a] >= 0; a++) {
		if (NGCinvItemExists(w->ammo[a])) out[n++] = { w->ammo[a], w->with_weapon[a], (int8_t)(W_AMMO1 << a), -1, -1, -1 };
	}
	for (int32_t k = 0; k < c->ammo_with_weapon_count; k++) {
		const auto &r = c->ammo_with_weapon[k];
		if (r.weapon != weapon_inv) continue;
		if (!NGCinvItemExists(r.ammo)) break;   // customize_ammo leaves the record at an item the level has not
		int32_t i = 0;
		while (i < n && out[i].ammo != r.ammo) i++;
		if (i == n) out[n++] = { r.ammo, 0, 0, -1, -1, -1 };
		if (r.qty != NG_CINV_QTY_UNSET) out[i].qty = r.qty;
		if (r.loaded_cg >= 0) out[i].loaded_cg = r.loaded_cg;
		if (r.load_tg >= 0) out[i].load_tg = r.load_tg;
		if (r.unload_tg >= 0) out[i].unload_tg = r.unload_tg;
	}
	return n;
}

bool NGCinvAmmoRuled(int32_t weapon_inv) {
	const NGCinvConfig *c = NGCinvCurrent();
	const CinvWeaponInfo *w = cinv_weapon_info(weapon_inv);
	for (int32_t k = 0; c && k < c->ammo_with_weapon_count; k++) {
		const auto &r = c->ammo_with_weapon[k];
		if (r.weapon != weapon_inv) continue;
		if (r.loaded_cg >= 0 || r.load_tg >= 0 || r.unload_tg >= 0) return true;
		if (!w || (r.ammo != w->ammo[0] && r.ammo != w->ammo[1] && r.ammo != w->ammo[2])) return true;
	}
	return false;
}

static bool cinv_pair_loaded(const CinvWeaponInfo *w, const NGCinvAmmoPair &p) {
	if (p.loaded_cg >= 0) return NGTriggerGroupFunction((uint32_t)p.loaded_cg, TRIGGER_GROUP_EXECUTION_MULTIPLE);
	return w && p.bit && (*w->carried & p.bit);
}

int32_t NGCinvPairLoaded(int32_t weapon_inv) {
	NGCinvAmmoPair pairs[NG_CINV_MAX_AMMO_PAIRS];
	const int32_t n = NGCinvAmmoPairs(weapon_inv, pairs);
	const CinvWeaponInfo *w = cinv_weapon_info(weapon_inv);
	for (int32_t i = 0; i < n; i++) {
		if (cinv_pair_loaded(w, pairs[i])) return pairs[i].ammo;
	}
	return -1;
}

void NGCinvPairLoad(int32_t weapon_inv, int32_t ammo_inv, bool unload_first) {
	NGCinvAmmoPair pairs[NG_CINV_MAX_AMMO_PAIRS];
	const int32_t n = NGCinvAmmoPairs(weapon_inv, pairs);
	const CinvWeaponInfo *w = cinv_weapon_info(weapon_inv);
	bool loaded[NG_CINV_MAX_AMMO_PAIRS] = {};   // unload_ammo: asks all of them first, then unloads
	for (int32_t i = 0; unload_first && i < n; i++) loaded[i] = cinv_pair_loaded(w, pairs[i]);
	for (int32_t i = 0; i < n; i++) {
		if (!loaded[i]) continue;
		if (pairs[i].unload_tg >= 0) NGTriggerGroupFunction((uint32_t)pairs[i].unload_tg, TRIGGER_GROUP_EXECUTION_MULTIPLE);
		else if (w && pairs[i].bit) *w->carried &= (int8_t)~pairs[i].bit;
	}
	for (int32_t i = 0; i < n; i++) {
		if (pairs[i].ammo != ammo_inv) continue;
		if (pairs[i].load_tg >= 0) NGTriggerGroupFunction((uint32_t)pairs[i].load_tg, TRIGGER_GROUP_EXECUTION_MULTIPLE);
		else if (w && pairs[i].bit) *w->carried |= pairs[i].bit;
		if (T4P_GETENV("T4P_DEBUG_CINV"))
			fprintf(stderr, "CINV_AMMO: inv %d loaded with inv %d (%s %d), weapon flags %#x\n", weapon_inv, ammo_inv,
			        pairs[i].load_tg >= 0 ? "TriggerGroup" : "flag", pairs[i].load_tg >= 0 ? (int32_t)pairs[i].load_tg : (int32_t)pairs[i].bit,
			        w ? (uint32_t)(uint8_t)*w->carried : 0u);
		return;
	}
}

// action.cpp pickup_item's update_qty: ItemQuantity::increase, or ::unlimited for a
// negative amount.
static void cinv_pickup_add(int32_t inv, int32_t qty) {
	CinvQty q;
	int32_t qmin, qmax;
	if (!cinv_qty_resolve(inv, &q, &qmin, &qmax)) return;
	if (qty < 0) {
		cinv_qty_store(inv, NG_CINV_QTY_UNLIMITED);
		return;
	}
	const int32_t have = NGCinvQtyGet(inv);
	if (have == NG_CINV_QTY_UNLIMITED) return;   // unlimited stays unlimited
	cinv_qty_store(inv, have + qty < qmax ? have + qty : qmax);
}

bool NGCinvPickedUpObject(int16_t object_number) {
	const NGCinvConfig *c = NGCinvCurrent();
	if (!c || NGCinvPluginIsBuild2019()) return false;
	const int32_t inv = convert_obj_to_invobj(object_number);
	if (inv < 0 || inv >= NG_CINV_MAX_ITEMS || inventry_objects_list[inv].object_number != object_number) return false;

	const bool trace = T4P_GETENV("T4P_DEBUG_CINV") != nullptr;

	// The plugin has no item for a slot the level does not ship (setup_tr4_item),
	// and its pickup routine does nothing for one, or for one without a quantity.
	if (!NGCinvQtyDefined(inv)) {
		if (trace) { fprintf(stderr, "CINV_PICKUP: obj %d is not in this level or has no quantity - nothing happens\n", (int32_t)object_number); fflush(stderr); }
		return true;
	}

	const int32_t before = trace ? NGCinvQtyGet(inv) : 0;
	const int16_t level_amount = c->items[inv].qty_pickup;
	cinv_pickup_add(inv, level_amount == NG_CINV_QTY_UNSET ? cinv_default_pickup(inv) : level_amount);

	NGCinvAmmoPair pairs[NG_CINV_MAX_AMMO_PAIRS];
	int32_t n = NGCinvAmmoPairs(inv, pairs);
	for (int32_t a = 0; a < n; a++) {
		// A weapon brings its ammunition, the first that came loads it if nothing is loaded.
		if (pairs[a].qty == 0 || !NGCinvQtyDefined(pairs[a].ammo)) continue;
		cinv_pickup_add(pairs[a].ammo, pairs[a].qty);
		if (NGCinvPairLoaded(inv) < 0) NGCinvPairLoad(inv, pairs[a].ammo, false);
		if (trace) fprintf(stderr, "CINV_PICKUP: weapon obj %d brings %d of ammo inv %d -> %d\n",
			                   (int32_t)object_number, (int32_t)pairs[a].qty, (int32_t)pairs[a].ammo, NGCinvQtyGet(pairs[a].ammo));
	}
	for (int32_t weapon = 0; weapon < NUM_INVOBJ; weapon++) {
		if (!cinv_weapon_info(weapon) && !NGCinvAmmoRuled(weapon)) continue;
		n = NGCinvAmmoPairs(weapon, pairs);
		for (int32_t a = 0; a < n; a++) {   // an ammunition loads a weapon that is not loaded
			if (pairs[a].ammo == inv && NGCinvPairLoaded(weapon) < 0) NGCinvPairLoad(weapon, inv, false);
		}
	}
	if (trace) { fprintf(stderr, "CINV_PICKUP: obj %d (inv %d) %d -> %d\n", (int32_t)object_number, inv, before, NGCinvQtyGet(inv)); fflush(stderr); }
	return true;
}



// ===========================================================================
// Cheats, the map item and CUSTOM actions (log 895). Read from the plugin's
// source and checked in all five builds the installed games ship (1.1.0.0
// TRBiohazard, 1.1.1.0 Shadow of Darkness / Monastery, 1.2.0.0 ABC / Kitten /
// Louvre, 1.2.0.1 Monkey King, 1.2.0.2 Cleopatra): setup_cheats,
// customize_cheats, IdleState::input, CheatState::update, CheatSystem::init /
// cleanup, add_active_cheats and customize_map are the same code in all of them.
// ===========================================================================

bool NGCinvBeginCheatRecord(int32_t level) {
	NGCinvConfig *c = ensure(level);
	if (!c) return false;
	c->present = true;
	if (c->cheat_rec_seen) return false;
	c->cheat_rec_seen = true;
	return true;
}

void NGCinvAddCheatGroup(int32_t level, const int16_t w[9]) {
	NGCinvConfig *c = ensure(level);
	if (!c || c->cheat_rec_count >= NG_CINV_MAX_CHEAT_RECORDS) return;
	memcpy(c->cheat_rec[c->cheat_rec_count++], w, 9 * sizeof(int16_t));
}

int32_t NGCinvBuildCheats(NGCinvCheat *out, int32_t max) {
	int32_t n = 0;
	// setup_cheats: each on its item, if the level has that item (get_item_by_item_id).
	const auto builtin = [&](int16_t inv, int16_t k1, int16_t k2, int16_t k3, int16_t k4, int8_t kind) {
		if (n >= max || !NGCinvItemExists(inv)) return;
		NGCinvCheat &ch = out[n++];
		memset(&ch, 0, sizeof(ch));
		ch.inv_index = inv;
		ch.keys[0] = k1; ch.keys[1] = k2; ch.keys[2] = k3; ch.keys[3] = k4;
		ch.hint_type = NG_CINV_CHEAT_HINT_COMPASS;   // CheatConfig's default
		ch.enabled_cg = -1;                          // cheat::facing_north
		ch.action_tg = -1;
		ch.builtin = kind;
	};
	builtin(INV_BIGMEDI_ITEM, 0x30, 0x17, 0x14, 0x1f, NG_CINV_CHEAT_BUILTIN_BITS);     // B I T S
	builtin(INV_SMALLMEDI_ITEM, 0x22, 0x16, 0x31, 0, NG_CINV_CHEAT_BUILTIN_GUN);        // G U N
	builtin(INV_MEMCARD_LOAD_ITEM, 0x23, 0x12, 0x26, 0x19, NG_CINV_CHEAT_BUILTIN_HELP); // H E L P

	const NGCinvConfig *c = NGCinvCurrent();
	if (!c) return n;
	for (int32_t r = 0; r < c->cheat_rec_count; r++) {
		const int16_t *g = c->cheat_rec[r];
		const int16_t inv = NGMapClassicInventoryItemId(g[0]);
		if (inv < 0 || !NGCinvItemExists(inv)) continue;   // the item must exist (find_entity_with_component)
		// The cheat of this item whose five keys are the group's (IGNORE = 0)
		// and which has no sixth to tenth key; else a new one, enabled while
		// Lara faces north.
		NGCinvCheat *ch = nullptr;
		for (int32_t i = 0; i < n && !ch; i++) {
			bool same = out[i].inv_index == inv;
			for (int32_t k = 0; k < 5 && same; k++) same = out[i].keys[k] == (g[1 + k] > 0 ? g[1 + k] : 0);
			for (int32_t k = 5; k < NG_CINV_CHEAT_KEY_COUNT && same; k++) same = out[i].keys[k] == 0;
			if (same) ch = &out[i];
		}
		if (!ch) {
			if (n >= max) continue;
			ch = &out[n++];
			memset(ch, 0, sizeof(*ch));
			ch->inv_index = inv;
			ch->hint_type = NG_CINV_CHEAT_HINT_COMPASS;
			ch->enabled_cg = -1;
			ch->action_tg = -1;
			ch->builtin = NG_CINV_CHEAT_BUILTIN_NONE;   // CheatConfig()'s action does nothing
		}
		for (int32_t k = 0; k < 5; k++) {
			if (g[1 + k] > 0) ch->keys[k] = g[1 + k];
		}
		if (g[6] >= 0) ch->hint_type = g[6];
		if (g[7] > 0) ch->enabled_cg = g[7];
		if (g[8] > 0) {
			// The TriggerGroup REPLACES the cheat's action (a built-in one included).
			ch->action_tg = g[8];
			ch->builtin = NG_CINV_CHEAT_BUILTIN_NONE;
		}
	}
	return n;
}

bool NGCinvBeginMapRecord(int32_t level, int16_t inv_index, int16_t cancelable) {
	NGCinvConfig *c = ensure(level);
	if (!c || inv_index < 0 || inv_index >= NG_CINV_MAX_ITEMS) return false;
	c->present = true;
	for (int32_t i = 0; i < c->map_count; i++) {
		if (c->maps[i].inv_index == inv_index) return false;   // find_customize_command: the first record
	}
	if (c->map_count >= NG_CINV_MAX_MAP_ITEMS) return false;
	NGCinvMap &m = c->maps[c->map_count++];
	memset(&m, 0, sizeof(m));
	m.inv_index = inv_index;
	m.cancelable = cancelable >= 0 ? cancelable == 1 : true;   // CINV_TRUE = 1
	return true;
}

void NGCinvAddMapMarker(int32_t level, int16_t inv_index, int16_t mesh, int16_t ox, int16_t oy, int16_t oz) {
	NGCinvConfig *c = ensure(level);
	if (!c || mesh < 0) return;
	for (int32_t i = 0; i < c->map_count; i++) {
		NGCinvMap &m = c->maps[i];
		if (m.inv_index != inv_index) continue;
		if (m.marker_count >= NG_CINV_MAX_MAP_MARKERS) return;
		NGCinvMapMarker &mk = m.marker[m.marker_count++];
		mk.mesh = mesh;
		mk.orient[0] = ox != -1 ? ox : 0;
		mk.orient[1] = oy != -1 ? oy : 0;
		mk.orient[2] = oz != -1 ? oz : 0;
		return;
	}
}

const NGCinvMap *NGCinvItemMap(int32_t inv_index) {
	const NGCinvConfig *c = NGCinvCurrent();
	if (!c) return nullptr;
	for (int32_t i = 0; i < c->map_count; i++) {
		if (c->maps[i].inv_index == inv_index) return &c->maps[i];
	}
	return nullptr;
}

// MyData.Save.Global.inventory_data.map_marker_active[256]: a byte per item
// index, zero until a map is opened - so a map opens on marker 0 at first.
static uint8_t g_cinv_map_marker[256];

int32_t NGCinvMapMarkerSaved(int32_t inv_index) {
	return (inv_index >= 0 && inv_index < 256) ? g_cinv_map_marker[inv_index] : -1;
}

void NGCinvSetMapMarkerSaved(int32_t inv_index, int32_t marker) {
	if (inv_index >= 0 && inv_index < 256) g_cinv_map_marker[inv_index] = (uint8_t)marker;
}

int32_t NGCinvWriteMapMarkers(int16_t *out, int32_t max_pairs) {
	int32_t n = 0;
	for (int32_t i = 0; i < 256 && n < max_pairs; i++) {
		if (g_cinv_map_marker[i] == 0) continue;
		out[2 * n] = (int16_t)i;
		out[2 * n + 1] = (int16_t)g_cinv_map_marker[i];
		n++;
	}
	return n;
}

void NGCinvRestoreMapMarkers(const int16_t *pairs, int32_t count) {
	memset(g_cinv_map_marker, 0, sizeof(g_cinv_map_marker));
	for (int32_t i = 0; i < count; i++) {
		const int32_t idx = pairs[2 * i];
		if (idx >= 0 && idx < 256) g_cinv_map_marker[idx] = (uint8_t)pairs[2 * i + 1];
	}
}

void NGCinvResetMapMarkers() {
	memset(g_cinv_map_marker, 0, sizeof(g_cinv_map_marker));
}

// A CUSTOM action (each group adds one), or one of a number the plugin does not
// define (one per item and number, changed by a later group like any other type).
static void cinv_set_other_action(NGCinvConfig *c, int16_t inv_index, int16_t type, int16_t name_str, int16_t context_str,
                                  int16_t sort_index, int16_t flags, int16_t enabled_cg, int16_t action_tg) {
	const uint8_t f = flags > 0 ? (uint8_t)(flags & 0xff) : 0;
	if (type != NG_CINV_ACTION_CUSTOM) {
		for (int32_t k = 0; k < c->custom_action_count; k++) {
			NGCinvCustomAction &a = c->custom_actions[k];
			if (a.inv_index != inv_index || a.type != type) continue;
			if (name_str >= 0) a.name_str = name_str;
			if (context_str >= 0) a.context_str = context_str;
			if (sort_index >= 0) a.sort_index = sort_index;
			if (a.chain.tg_count == 0) a.replace_tr4 = (f & NG_CINV_ACTION_FLAG_REPLACE) ? 1 : 0;
			a.flags = f;
			cinv_chain_add(&a.chain, inv_index, f, enabled_cg, action_tg);
			return;
		}
	}
	if (c->custom_action_count >= NG_CINV_MAX_CUSTOM_ACTIONS) {
		NGLog(NG_LOG_TYPE_ERROR, "ClassicInventory: more than %d CUSTOM actions in a level - the rest are ignored", NG_CINV_MAX_CUSTOM_ACTIONS);
		return;
	}
	int32_t seen = 0;
	for (int32_t t = 1; t < NG_CINV_ACTION_TYPE_COUNT; t++) seen += c->items[inv_index].action[t].present ? 1 : 0;
	for (int32_t k = 0; k < c->custom_action_count; k++) seen += c->custom_actions[k].inv_index == inv_index ? 1 : 0;
	NGCinvCustomAction &a = c->custom_actions[c->custom_action_count++];
	a.inv_index = inv_index;
	a.type = type;
	a.name_str = name_str;
	a.context_str = context_str;
	a.sort_index = sort_index;
	a.flags = f;
	a.chain = {};
	cinv_chain_add(&a.chain, inv_index, f, enabled_cg, action_tg);
	a.seq = (int8_t)seen;
	// ItemAction's constructor: replace_tr4(true). customize_item_action then
	// writes the record's REPLACE into it for every type but CUSTOM.
	a.replace_tr4 = (type == NG_CINV_ACTION_CUSTOM || (f & NG_CINV_ACTION_FLAG_REPLACE)) ? 1 : 0;
}

void NGCinvAddCustomAction(int32_t level, int16_t inv_index, int16_t name_str, int16_t context_str,
                           int16_t sort_index, int16_t flags, int16_t enabled_cg, int16_t action_tg) {
	NGCinvConfig *c = ensure(level);
	if (!c || inv_index < 0 || inv_index >= NG_CINV_MAX_ITEMS) return;
	c->present = true;
	cinv_set_other_action(c, inv_index, NG_CINV_ACTION_CUSTOM, name_str, context_str, sort_index, flags, enabled_cg, action_tg);
}

// The one default action setup_<ITEM> gives a stock item (0 = none: the compass),
// and whether it has an `action` function of its own (use_health, use_flare,
// use_binoculars, exchange_waterskins, equip_weapon). Every other USE is done by
// tomb4 once the inventory has closed, and has none.
static int32_t cinv_default_action(int32_t inv, bool *has_fn) {
	*has_fn = false;
	if (inv == INV_COMPASS_ITEM) return 0;
	if (inv >= INV_UZI_ITEM && inv <= INV_GRENADEGUN_ITEM) { *has_fn = true; return NG_CINV_ACTION_EQUIP; }
	if (inv == INV_MEMCARD_LOAD_ITEM) return NG_CINV_ACTION_LOAD_GAME;
	if (inv == INV_MEMCARD_SAVE_ITEM) return NG_CINV_ACTION_SAVE_GAME;
	if (inv >= INV_EXAMINE1_ITEM && inv <= INV_EXAMINE3_ITEM) return NG_CINV_ACTION_EXAMINE;
	if (inv == INV_SMALLMEDI_ITEM || inv == INV_BIGMEDI_ITEM || inv == INV_FLARE_INV_ITEM || inv == INV_BINOCULARS_ITEM ||
	    (inv >= INV_WATERSKIN1_EMPTY_ITEM && inv <= INV_WATERSKIN2_5_ITEM)) {
		*has_fn = true;
	}
	return NG_CINV_ACTION_USE;
}

int32_t NGCinvItemActionList(int32_t inv_index, int32_t *out, int32_t max) {
	int32_t n = 0;
	const auto has = [&](int32_t e) { for (int32_t i = 0; i < n; i++) if (out[i] == e) return true; return false; };
	if (!NGCinvIsNewItem(inv_index)) {
		bool fn = false;
		const int32_t d = cinv_default_action(inv_index, &fn);
		if (d > 0 && n < max) out[n++] = d;
		// setup_ammo_and_combo_actions, for every item the setup made.
		const int32_t trio[3] = { NG_CINV_ACTION_CHOOSE_AMMO, NG_CINV_ACTION_COMBINE, NG_CINV_ACTION_SEPARATE };
		for (int32_t t = 0; t < 3; t++) if (!has(trio[t]) && n < max) out[n++] = trio[t];
	}
	const NGCinvConfig *c = NGCinvCurrent();
	const NGCinvItemConfig *it = cinv_item(inv_index);
	if (!c || !it) return n;
	// The records' additions in the order they made them.
	for (int32_t seq = 0; seq < 64 && n < max; seq++) {
		for (int32_t t = 1; t < NG_CINV_ACTION_TYPE_COUNT; t++) {
			if (it->action[t].present && it->action[t].seq == seq && !has(t) && n < max) out[n++] = t;
		}
		for (int32_t k = 0; k < c->custom_action_count; k++) {
			if (c->custom_actions[k].inv_index == inv_index && c->custom_actions[k].seq == seq && n < max) out[n++] = -1 - k;
		}
	}
	// customize_health, after them: an item without a USE gets one (log 1259).
	if (NGCinvHealthAddsUse(inv_index) && n < max) out[n++] = NG_CINV_ACTION_USE;
	return n;
}

// setup.cpp customize_health (log 1259). The medipacks are left out: their own USE is
// the health function already, and a record changes only its numbers.
bool NGCinvItemHealthUse(int32_t inv_index, int32_t entry) {
	return entry == NG_CINV_ACTION_USE && inv_index != INV_SMALLMEDI_ITEM && inv_index != INV_BIGMEDI_ITEM &&
	       NGCinvItemHasHealthRecord(inv_index);
}

bool NGCinvHealthAddsUse(int32_t inv_index) {
	if (!NGCinvItemHealthUse(inv_index, NG_CINV_ACTION_USE)) return false;
	const NGCinvItemConfig *it = cinv_item(inv_index);
	if (it && it->action[NG_CINV_ACTION_USE].present) return false;
	bool fn = false;
	return NGCinvIsNewItem(inv_index) || cinv_default_action(inv_index, &fn) != NG_CINV_ACTION_USE;
}

static const NGCinvCustomAction *cinv_custom(int32_t entry) {
	const NGCinvConfig *c = NGCinvCurrent();
	const int32_t k = -1 - entry;
	if (!c || entry >= 0 || k >= c->custom_action_count) return nullptr;
	return &c->custom_actions[k];
}

static const NGCinvActionChain *cinv_action_chain(int32_t inv_index, int32_t entry) {
	if (entry > 0) {
		const NGCinvItemConfig *it = cinv_item(inv_index);
		return (it && entry < NG_CINV_ACTION_TYPE_COUNT) ? &it->action[entry].chain : nullptr;
	}
	const NGCinvCustomAction *a = cinv_custom(entry);
	return a ? &a->chain : nullptr;
}

bool NGCinvActionHasGroup(int32_t inv_index, int32_t entry) {
	const NGCinvActionChain *c = cinv_action_chain(inv_index, entry);
	return c && c->tg_count > 0;
}

int32_t NGCinvRunActionGroups(int32_t inv_index, int32_t entry) {
	const NGCinvActionChain *c = cinv_action_chain(inv_index, entry);
	if (!c) return 0;
	const NGCinvActionChain run = *c;
	for (int32_t i = 0; i < run.tg_count; i++) {
		if (T4P_GETENV("T4P_DEBUG_CINV")) { fprintf(stderr, "CINV_ACTION: invitem %d action %d runs TriggerGroup %d\n", inv_index, entry, (int32_t)run.tg[i]); fflush(stderr); }
		NGTriggerGroupFunction((uint32_t)run.tg[i], TRIGGER_GROUP_EXECUTION_MULTIPLE);
	}
	return run.tg_count;
}

bool NGCinvListActionRuns(int32_t inv_index, int32_t entry) {
	if (NGCinvActionHasGroup(inv_index, entry) || NGCinvItemHealthUse(inv_index, entry)) return true;
	if (entry <= 0) return false;
	bool fn = false;
	return cinv_default_action(inv_index, &fn) == entry && fn && !NGCinvIsNewItem(inv_index);
}

bool NGCinvListActionEnabled(int32_t inv_index, int32_t entry) {
	if (entry > 0) return NGCinvActionEnabled(inv_index, entry);
	const NGCinvCustomAction *a = cinv_custom(entry);
	return a && cinv_chain_enabled(a->chain);
}

const char *NGCinvListActionName(int32_t inv_index, int32_t entry) {
	if (entry > 0) return NGCinvActionName(inv_index, entry);
	const NGCinvCustomAction *a = cinv_custom(entry);
	return a ? NGCinvScriptString(a->name_str) : nullptr;
}

uint8_t NGCinvListActionFlags(int32_t inv_index, int32_t entry) {
	if (entry > 0) {
		const NGCinvItemConfig *it = cinv_item(inv_index);
		return (it && entry < NG_CINV_ACTION_TYPE_COUNT) ? it->action[entry].flags : 0;
	}
	const NGCinvCustomAction *a = cinv_custom(entry);
	return a ? a->flags : 0;
}

int32_t NGCinvListActionSortIndex(int32_t inv_index, int32_t entry) {
	if (entry > 0) {
		const NGCinvItemConfig *it = cinv_item(inv_index);
		return (it && entry < NG_CINV_ACTION_TYPE_COUNT) ? it->action[entry].sort_index : -1;
	}
	const NGCinvCustomAction *a = cinv_custom(entry);
	return a ? a->sort_index : -1;
}

bool NGCinvItemHasAction(int32_t inv_index, int32_t type) {
	const NGCinvItemConfig *it = cinv_item(inv_index);
	return it && type > 0 && type < NG_CINV_ACTION_TYPE_COUNT && it->action[type].present;
}

int32_t NGCinvItemDefaultAction(int32_t inv_index) {
	if (NGCinvIsNewItem(inv_index) || inv_index < 0 || inv_index >= NUM_INVOBJ) return 0;
	bool fn = false;
	return cinv_default_action(inv_index, &fn);
}

// What happens once an action of the item has been used (log 939). The plugin,
// when the inventory has closed (state.cpp "perform action if item used"; DLL
// 1.2.0.1 0x1004d2ef..0x1004d331): the action's function runs, if it has one, and
// the item is handed to tomb4 (InventoryChosenItem) unless that action's
// `replace_tr4` is set - an action WITHOUT a function always hands it over.
//
// The function: the action's own (use_health, use_flare, use_binoculars,
// exchange_waterskins, equip_weapon - see cinv_default_action), then the record's
// TriggerGroup; one with REPLACE drops the own one and the TriggerGroups before it (log
// 1263: a record can name an action several times, they run one after another).
//
// `replace_tr4`: the constructor's 1, which setup changes to 0 for the ten
// waterskins only; a record writes its REPLACE flag into it for every type but
// CUSTOM, while the action has no function yet (NGCinvSetItemAction). So:
//   a key with a TriggerGroup            - the group, then tomb4 uses the key;
//   the same with REPLACE                - the group alone (Peak Pyramid's quest item);
//   a CUSTOM action                      - its group alone;
//   REPLACE with no TriggerGroup         - nothing changes (Peak Pyramid's waterskins).
// The own functions: NGCinvUseOwnAction (log 1261; until then tomb4's use of the item
// stood in for them).
//
// A CUST_CINV_HEALTH record (log 1259) wraps the item's USE: whatever the action does,
// then use_health. So the action has a function, and a key that is a health item is not
// handed to tomb4 - it opens no lock - unless a USE record without REPLACE says so.
void NGCinvListActionUse(int32_t inv_index, int32_t entry, bool *own_function_runs, bool *handed_to_tomb4) {
	const NGCinvActionChain *chain = cinv_action_chain(inv_index, entry);
	const bool is_new = NGCinvIsNewItem(inv_index);
	bool fn = false;
	const bool own = entry > 0 && !is_new && inv_index >= 0 && inv_index < NUM_INVOBJ && cinv_default_action(inv_index, &fn) == entry && fn;
	int32_t rep = -1;
	if (entry > 0) {
		const NGCinvItemConfig *it = cinv_item(inv_index);
		if (it && entry < NG_CINV_ACTION_TYPE_COUNT) rep = it->action[entry].replace_tr4;
	} else if (const NGCinvCustomAction *a = cinv_custom(entry)) {
		rep = a->replace_tr4;
	}
	*own_function_runs = own && !(chain && chain->own_fn_off);
	bool hand;
	if (!own && !NGCinvActionHasGroup(inv_index, entry) && !NGCinvItemHealthUse(inv_index, entry)) hand = true;
	else if (rep >= 0) hand = rep == 0;
	else hand = own && inv_index >= INV_WATERSKIN1_EMPTY_ITEM && inv_index <= INV_WATERSKIN2_5_ITEM;
	// A plugin-made item has no tomb4 slot (item_id_to_tr4_slot: -1).
	*handed_to_tomb4 = hand && !is_new;
}

// The map's MapData as the plugin keeps it while the level runs: the entity is
// built at the level's start, so the marker shown, whether it is active and the
// orientation written into the ACTIVE display last until the next level load.
static NGCinvMapState g_cinv_map_state[NG_CINV_MAX_MAP_ITEMS];
static int32_t g_cinv_map_state_level = -1;

void NGCinvMapLevelStart() {
	memset(g_cinv_map_state, 0, sizeof(g_cinv_map_state));
	g_cinv_map_state_level = (int32_t)gfCurrentLevel;
}

// CUST_CINV_DEBUG (log 945). setup.cpp customize_debug - the same reader in the
// kit's build 1.2.0.1, whose DebugState start / update / input (0x10056680,
// 0x10056850, 0x10057a50) match the cached source line for line.
void NGCinvSetDebug(int32_t level, int16_t enabled) {
	NGCinvConfig *c = ensure(level);
	if (!c) return;
	c->present = true;
	if (enabled >= 0) c->debug_enabled = (enabled == 1);
}

// DebugState's edits that last as long as the level: the item base size
// (InventoryDisplay) and the display configs of every item, IDLE..EXAMINE - the
// plugin builds both with the level and nothing writes them back.
static float g_cinv_dbg_display[NG_CINV_MAX_ITEMS][4][NG_CINV_DBG_COUNT];
static float g_cinv_dbg_base_size = 0.0f;
static int32_t g_cinv_dbg_level = -1;

void NGCinvDebugLevelStart() {
	memset(g_cinv_dbg_display, 0, sizeof(g_cinv_dbg_display));
	g_cinv_dbg_base_size = 0.0f;
	g_cinv_dbg_level = (int32_t)gfCurrentLevel;
}

float *NGCinvDebugDisplayEdit(int32_t inv_index, int32_t display_type) {
	if (g_cinv_dbg_level != (int32_t)gfCurrentLevel) return nullptr;
	if (inv_index < 0 || inv_index >= NG_CINV_MAX_ITEMS) return nullptr;
	if (display_type < NG_CINV_DISPLAY_IDLE || display_type > NG_CINV_DISPLAY_EXAMINE) return nullptr;
	return g_cinv_dbg_display[inv_index][display_type - NG_CINV_DISPLAY_IDLE];
}

float *NGCinvDebugBaseSizeEdit() {
	if (g_cinv_dbg_level != (int32_t)gfCurrentLevel) {
		NGCinvDebugLevelStart();
	}
	return &g_cinv_dbg_base_size;
}

NGCinvMapState *NGCinvMapStateOf(int32_t inv_index) {
	const NGCinvConfig *c = NGCinvCurrent();
	if (!c || g_cinv_map_state_level != (int32_t)gfCurrentLevel) return nullptr;
	for (int32_t i = 0; i < c->map_count; i++) {
		if (c->maps[i].inv_index == inv_index) {
			g_cinv_map_state[i].inv_index = (int16_t)inv_index;
			return &g_cinv_map_state[i];
		}
	}
	return nullptr;
}

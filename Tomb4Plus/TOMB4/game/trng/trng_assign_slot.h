#pragma once

#include <cstdint>

// General support for TRNG plugin `AssignSlot=<gameSlot>,<objType>` script
// commands - the plugin form, where the command's third word (plugin_id) is
// non-zero. (The plugin_id == 0 form re-types a slot to a built-in engine object
// like RUBBER_BOAT and is handled inline by the script parser via
// assign_slot_for_level; this module is only for the plugin form.)
//
// In the real engine a plugin AssignSlot binds a game (WAD) slot to one of the
// plugin's own OBJ_ types: TRNG core hands each binding to the plugin through
// CB_ASSIGN_SLOT_MINE (`cbAssignSlotMine(Slot, ObjType)` in the SDK), which just
// records it; the plugin then installs its control/collision/draw on that
// objects[gameSlot] at object-init time (CB_INIT_OBJECTS). The binding itself
// does NOT re-type objects[] - the slot keeps its WAD mesh; only behaviour is
// installed. Tomb4Plus does not run the DLLs, so this module reproduces that
// two-step shape:
//
//   * the script parser calls NGAssignSlotRegister() for every plugin binding,
//   * a per-plugin reimplementation registers an install handler with
//     NGAssignSlotRegisterHandler(),
//   * InitialiseObjects calls NGAssignSlotSetupObjects(), which invokes the
//     matching handler for each bound, loaded slot.
//
// A slot whose plugin object type has no registered handler (an un-shipped DLL,
// e.g. ABC's declared-but-absent Plugin_BBP_Turret, or a type not yet
// reimplemented) is left as inert WAD scenery - which is the faithful result,
// since the real engine could not install behaviour for it either.

// Called by the script parser for every plugin (plugin_id != 0) AssignSlot=
// command. `level` is the parser's current level index (matches gfCurrentLevel);
// level 0 is [Title], whose bindings are its own. game_slot is the WAD slot (the command's first
// word), obj_type the plugin's own OBJ_ type (its second word). Idempotent per
// (level, game_slot).
extern void NGAssignSlotRegister(int32_t level, int32_t plugin_id, int32_t game_slot, int32_t obj_type);

// Install handler for one plugin object type. `plugin_name_substr` is matched
// with strstr against the level's resolved plugin name (NGGetPluginString), so a
// handler is plugin-scoped rather than plugin-id-scoped (ids are per-level).
// `obj_type` < 0 matches any object type of that plugin. The handler is called
// once per matching bound, loaded slot from NGAssignSlotSetupObjects with that
// slot's (game_slot, plugin_id, obj_type); it should install the object's
// control/collision/floor/draw/savegame flags on objects[game_slot].
typedef void (*NGAssignSlotSetupFn)(int32_t game_slot, int32_t plugin_id, int32_t obj_type);
extern void NGAssignSlotRegisterHandler(const char *plugin_name_substr, int32_t obj_type, NGAssignSlotSetupFn fn);

// The FIND_ASSIGN_SLOT_MINE analogue: for the CURRENT level, return the game slot
// bound to `plugin_id`'s `obj_type`, or -1 if none. plugin_id <= 0 matches any
// plugin (useful when a reimplementation knows only the object type it wants).
extern int32_t NGAssignSlotFind(int32_t plugin_id, int32_t obj_type);

// Invoked from InitialiseObjects, after the stock object setup and BEFORE the
// savegame restore (so any save flags a handler sets are in place when the item
// stream is read back). Walks the current level's plugin bindings and, for each
// bound slot that is loaded, calls the matching registered handler; bindings with
// no handler are logged once as an unimplemented feature.
extern void NGAssignSlotSetupObjects();

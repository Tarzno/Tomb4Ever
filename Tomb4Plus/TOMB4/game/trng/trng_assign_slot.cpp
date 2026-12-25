#include "../../tomb4/pch.h"
#include "trng_assign_slot.h"
#include "trng.h"
#include "trng_script_parser.h"
#include "trng_chocolatefan.h"
#include "trng_cranes.h"
#include "trng_freeclimbing.h"
#include "trng_flep_objects.h"
#include "trng_flep_triggers.h"
#include "../objects.h"
#include "../gameflow.h"

#include <cstring>

// See trng_assign_slot.h. General framework for plugin AssignSlot= bindings: a
// per-level record of every (plugin_id, game_slot, obj_type) binding, plus a
// handler-registration dispatch invoked at object-init time. This is the
// prerequisite for any plugin that installs its own object control - once a
// binding is recorded here, a reimplementation is one NGAssignSlotRegisterHandler
// call, with no script-parser surgery.

// A plugin binding for one game slot in one level. plugin_id 0 = the slot is not
// bound (real plugin ids are >= 1), so plugin_id doubles as the "present" flag.
struct NGAssignSlotRecord {
	int16_t plugin_id;
	int16_t obj_type;
};

static NGAssignSlotRecord ng_assign_slot[MAX_NG_LEVELS][NUMBER_OBJECTS];

// Per-object-type install handlers registered by the plugin reimplementations.
struct NGAssignSlotHandler {
	const char *plugin_name_substr;
	int32_t obj_type; // < 0 = any type of that plugin
	NGAssignSlotSetupFn fn;
};

#define NG_ASSIGN_SLOT_MAX_HANDLERS 48
static NGAssignSlotHandler ng_assign_slot_handlers[NG_ASSIGN_SLOT_MAX_HANDLERS];
static int32_t ng_assign_slot_handler_count = 0;

// Register the built-in reimplementations once. Done lazily (rather than from a
// global constructor or a central init) so it is immune to static-init order and
// runs regardless of whether Register or Setup is reached first.
static void ng_assign_slot_ensure_handlers() {
	static bool done = false;
	if (done) {
		return;
	}
	done = true;

	// Plugin_AODfanChocolateFanTR1: save crystals, crumbling floor tile, spikes.
	NGChocolateFanRegisterAssignSlotHandler();

	// Plugin_Cranes object type 1 = the swinging crane (log 782).
	NGCranesRegisterAssignSlotHandler();

	// Plugin_Freeclimbing_Krystian object type 1 = the slot whose animations
	// its slope climbing plays (log 783).
	NGFreeclimbRegisterAssignSlotHandler();
}

void NGAssignSlotRegister(int32_t level, int32_t plugin_id, int32_t game_slot, int32_t obj_type) {
	ng_assign_slot_ensure_handlers();

	if (plugin_id <= 0 || game_slot < 0 || game_slot >= NUMBER_OBJECTS) {
		return;
	}

	NGAssignSlotRecord record = { (int16_t)plugin_id, (int16_t)obj_type };

	// Level 0 is [Title], and its binding the title's alone (log 1312; until then the port gave it to every level): TRNG hands
	// a level's own commands to the plugin at each level's load, after the plugin has forgotten the last level's. No installed
	// game binds a plugin's object in [Title].
	if (level >= 0 && level < MAX_NG_LEVELS) {
		ng_assign_slot[level][game_slot] = record;
	}

	if (T4P_GETENV("T4P_DEBUG_ASSIGN_SLOT")) {
		char *name = NGGetPluginString((int16_t)plugin_id);
		fprintf(stderr, "ASSIGN_SLOT: register level=%d slot=%d objType=%d plugin=%d (%s)\n",
		        level, game_slot, obj_type, plugin_id, name ? name : "?");
		fflush(stderr);
	}
}

void NGAssignSlotRegisterHandler(const char *plugin_name_substr, int32_t obj_type, NGAssignSlotSetupFn fn) {
	if (!plugin_name_substr || !fn) {
		return;
	}
	if (ng_assign_slot_handler_count >= NG_ASSIGN_SLOT_MAX_HANDLERS) {
		NGLog(NG_LOG_TYPE_ERROR, "NGAssignSlotRegisterHandler: handler table full (%s type %d)", plugin_name_substr, obj_type);
		return;
	}
	ng_assign_slot_handlers[ng_assign_slot_handler_count++] = { plugin_name_substr, obj_type, fn };
}

// True if the level's resolved plugin name for `plugin_id` contains `substr`.
static bool ng_assign_slot_plugin_name_matches(int32_t plugin_id, const char *substr) {
	char *name = NGGetPluginString((int16_t)plugin_id);
	return name && strstr(name, substr);
}

int32_t NGAssignSlotFind(int32_t plugin_id, int32_t obj_type) {
	int32_t level = gfCurrentLevel;
	if (level < 0 || level >= MAX_NG_LEVELS) {
		return -1;
	}
	for (int32_t slot = 0; slot < NUMBER_OBJECTS; slot++) {
		NGAssignSlotRecord *record = &ng_assign_slot[level][slot];
		if (record->plugin_id == 0) {
			continue;
		}
		if (record->obj_type != obj_type) {
			continue;
		}
		if (plugin_id > 0 && record->plugin_id != plugin_id) {
			continue;
		}
		return slot;
	}
	return -1;
}

void NGAssignSlotSetupObjects() {
	ng_assign_slot_ensure_handlers();

	// The free-climbing plugin starts every level without a slot and with its
	// state routines in the Lara tables only where its DLL runs.
	NGFreeclimbLevelSetup();
	NGChocolateFanLevelStart();   // Plugin_AODfanChocolateFanTR1's settings and crystals (log 1265)
	NGFlepObjectsLevelStart();

	int32_t level = gfCurrentLevel;
	if (level < 0 || level >= MAX_NG_LEVELS) {
		return;
	}

	for (int32_t slot = 0; slot < NUMBER_OBJECTS; slot++) {
		NGAssignSlotRecord *record = &ng_assign_slot[level][slot];
		int32_t plugin_id = record->plugin_id;
		int32_t obj_type = record->obj_type;
		if (plugin_id == 0) {
			continue;
		}
		if (!objects[slot].loaded) {
			// A binding for a slot the level did not load: nothing to install.
			continue;
		}

		// FLEP's two plugins have a hundred types: trng_flep_objects.cpp (log 1312).
		const char *plugin = NGGetPluginString((int16_t)plugin_id);
		if (NGIsFlepPluginName(plugin)) {
			if (!NGFlepHasObjectType(plugin, obj_type)) {
				NGLog(NG_LOG_TYPE_PRINT, "NGAssignSlotSetupObjects: %s has no object type %d or does not run - slot %d stays scenery, as in the original (level %d)",
				      plugin, obj_type, slot, level);
				continue;
			}
			if (NGFlepInstallObject(plugin, slot, obj_type)) {
				continue;
			}
		}

		NGAssignSlotSetupFn handler = nullptr;
		for (int32_t h = 0; h < ng_assign_slot_handler_count; h++) {
			NGAssignSlotHandler *entry = &ng_assign_slot_handlers[h];
			if (entry->obj_type >= 0 && entry->obj_type != obj_type) {
				continue;
			}
			if (!ng_assign_slot_plugin_name_matches(plugin_id, entry->plugin_name_substr)) {
				continue;
			}
			handler = entry->fn;
			break;
		}

		if (T4P_GETENV("T4P_DEBUG_ASSIGN_SLOT")) {
			char *name = NGGetPluginString((int16_t)plugin_id);
			fprintf(stderr, "ASSIGN_SLOT: setup level=%d slot=%d objType=%d plugin=%d (%s) -> %s\n",
			        level, slot, obj_type, plugin_id, name ? name : "?", handler ? "handled" : "no handler");
			fflush(stderr);
		}

		if (handler) {
			handler(slot, plugin_id, obj_type);
		} else {
			char *name = NGGetPluginString((int16_t)plugin_id);
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
			      "NGAssignSlotSetupObjects: Plugin (%s) AssignSlot object type %d on slot %d has no reimplementation (level %d) - slot left as inert scenery",
			      name ? name : "?", obj_type, slot, level);
		}
	}
	NGFlepInstallBats();
}

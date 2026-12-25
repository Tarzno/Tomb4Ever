#include "../../tomb4/pch.h"
#include "../../tomb4/legacy_saves.h"
#include "trng_blade.h"
#include "trng_script_parser.h"
#include "../control.h"
#include "../objects.h"
#include "../items.h"
#include "../effects.h"
#include "../collide.h"
#include "../lara.h"
#include "../../specific/function_stubs.h"
#include "../../specific/file.h"

// ---------------------------------------------------------------------------
// Plugin_Blade — spinning instant-kill blade on the CATWALK_BLADE slot.
//
// Faithful reimplementation of Plugin_Blade.dll's control proc (0x10001680),
// which its CB_INIT_OBJECTS callback (0x100017d0) installs onto the
// CATWALK_BLADE object with:
//     initialise = 0x10001610
//     control    = 0x10001680  (this routine)
//     collision  = NULL        (the control does its own collision)
//     flags      = 0x368  (the save bits; applied since log 1116, below)
//
// The classic engine gives CATWALK_BLADE a swinging animation and a deadly
// bounding box that merely damages Lara (ControlCatwalkBlade +
// GenericDeadlyBoundingBoxCollision).  The plugin replaces that with a blade
// that only ever SPINS its mesh (never animates, never moves in world space)
// and, while its trigger is active, kills Lara outright on contact.
//
// Decoded control (0x10001680), esi=lara_item, edi=blade item:
//     if (TriggerActive(blade)) {
//         blade.pos.y_rot += 0x200;                          // spin ~2.8 deg/frame
//         if (lara.hit_points > 0 &&
//             ItemNearLara(&blade.pos, 0x1800) &&            // within 6144
//             TestBoundsCollide(blade, lara, 0x64)) {        // bbox +100
//             lara.hit_points = -1;                          // instant kill
//             DoLotsOfBlood(lara.x, lara.y - 0x200, lara.z,
//                           (rand & 3) + 8, lara.y_rot, lara.room, 5);
//         }
//     } else {                                               // disarmed
//         if (lara.hit_points > 0 &&
//             ItemNearLara(&blade.pos, 0x1800) &&
//             TestBoundsCollide(blade, lara, 0x64)) {
//             // COLL_INFO{ radius=0x64, old = lara pos }
//             ItemPushLara(blade, lara, &coll, 0, 1);        // solid push, no damage
//         }
//     }
// The spin is INSIDE the active branch — a disarmed blade is a stationary but
// solid body.  Both branches skip when Lara is already dead (hit_points <= 0).
// ---------------------------------------------------------------------------

void NGBladeControl(int16_t item_number) {
	static const bool dbg = T4P_GETENV("T4P_DEBUG_BLADE") != NULL;
	ITEM_INFO *item = &items[item_number];

	if (TriggerActive(item)) {
		item->pos.y_rot += 0x200;

		if (dbg) {
			// Throttled proof the armed control is running (spin advances y_rot).
			static int32_t spin_log = 0;
			if ((spin_log++ % 30) == 0) {
				fprintf(stderr, "T4P_DEBUG_BLADE: item %d armed, spinning y_rot=%d\n",
				        item_number, item->pos.y_rot);
				fflush(stderr);
			}
		}

		if (lara_item->hit_points > 0 &&
		    ItemNearLara(&item->pos, 0x1800) &&
		    TestBoundsCollide(item, lara_item, 0x64)) {
			lara_item->hit_points = -1;
			DoLotsOfBlood(
				lara_item->pos.x_pos,
				lara_item->pos.y_pos - 0x200,
				lara_item->pos.z_pos,
				(int16_t)((GetRandomControl() & 3) + 8),
				lara_item->pos.y_rot,
				lara_item->room_number,
				5);
			if (dbg) {
				fprintf(stderr, "T4P_DEBUG_BLADE: item %d KILLED Lara (instant, +blood)\n", item_number);
				fflush(stderr);
			}
		}
	} else {
		if (lara_item->hit_points > 0 &&
		    ItemNearLara(&item->pos, 0x1800) &&
		    TestBoundsCollide(item, lara_item, 0x64)) {
			COLL_INFO coll = {};
			coll.radius = 0x64;
			coll.old.x = lara_item->pos.x_pos;
			coll.old.y = lara_item->pos.y_pos;
			coll.old.z = lara_item->pos.z_pos;
			ItemPushLara(item, lara_item, &coll, 0, 1);
			if (dbg) {
				fprintf(stderr, "T4P_DEBUG_BLADE: item %d disarmed, pushed Lara (solid)\n", item_number);
				fflush(stderr);
			}
		}
	}
}

// strstr rather than an exact strcmp: a level that DOES declare the plugin
// (unlike AnotherBloodyChristmas — see NGBladeIsInstalled below) would name it
// "Plugin_Blade", but stay tolerant of a path/extension prefix the way
// NGTokyoSULevelUsesPlugin does.  "Blade" is distinctive enough that no other
// installed plugin collides with it.
static bool NGBladeLevelUsesPlugin() {
	for (int32_t i = 0; i < MAX_NG_PLUGINS; i++) {
		char *name = NGGetPluginString((int16_t)i);
		if (name && strstr(name, "Blade")) {
			return true;
		}
	}
	return false;
}

// AnotherBloodyChristmas ships Plugin_Blade.dll beside tomb4.exe but has NO
// "Plugin=" script record naming it (log 373 v2, corrects the "never
// referenced, so the real engine loads the classic blade" reading this file
// carried before). Plugin_Blade defines no new flip/action/condition
// triggers - its whole job is done from CB_INIT_OBJECTS, silently repurposing
// CATWALK_BLADE - so it never needed a script declaration in the first place.
// Tomb_NextGeneration.dll's own plugin loader confirms this: it enumerates
// "PlugIn*.dll" in the level folder directly (string "PlugIn*.dll" at DLL
// offset 0x158da4) and calls each one's callbacks regardless of whether a
// Plugin= record names it - a "%s.dll has not a Plugin= command in the
// script" warning (0x158e4c) is logged for the undeclared case, but the
// callback still runs right after it (disassembled 2026-08-19: the warning
// site falls through into the same [+0x18]/[+0x1c] callback-pointer calls the
// declared path takes). So the faithful gate is the DLL's presence on disk,
// not a script record - matching how this project already keys FLEP patches
// off patches.bin's own bytes rather than a script flag.
static bool NGBladeIsInstalled() {
	return T4PFileExists("Plugin_Blade.dll");
}

// The plugin's CB_INIT_OBJECTS (0x100017d0) writes the slot's whole flag word: 0x368 = save_position,
// save_flags, save_anim, water_creature and using_drawanimating_item (the SDK calls them CHANGE_POS_ITEM,
// SAVE_ALL_DATA, AFFECT_LARA_AT_CONTACT, SFX_LOCAL_SOUND and USE_COLLISION_BOX) - and drops `loaded`, which
// the port keeps, as for Plugin_Cranes' crane (log 1110): its own code asks that bit about every slot.
// TRNG calls the plugin at the very end of its own slot set-up (zPatchesTomb4.cpp, "tenere alla fine di
// inizializza nuovi slot"), after the exe's TrapObjects, so the word is what the original runs with.
// Against the stock bits (save_flags, save_anim, using_drawanimating_item) it adds save_position and
// water_creature (a sound in a water room - the blade's one-frame animation has none).
//
// The save bits are the classic item stream's LAYOUT (log 1116). The exe writes an armed item's place
// and y rotation when `[slot+32h] & 8` (0x459C3D); with the stock bits the port did not, and in a save
// made after the blade was armed (Another Bloody Christmas, level 5, item 618 of 940 - its PICKUP
// trigger in room 130) the two engines' streams parted at the blade: every later item read from the
// wrong bytes, in either direction. A save the port wrote before log 1116 is read with the old bits
// (NGBladeHasPre1116Question / NGBladeSlotUsesPre1116Bits, RestoreLevelData's legacy probe).
static const uint16_t BLADE_SLOT_WORD = 0x368;
static bool ng_blade_slot_bits = false; // this level's CATWALK_BLADE carries the plugin's word

static void NGBladeSetSlotWord(OBJECT_INFO *obj, uint16_t word) {
	obj->intelligent = (word >> 1) & 1;
	obj->non_lot = (word >> 2) & 1;
	obj->save_position = (word >> 3) & 1;
	obj->save_hitpoints = (word >> 4) & 1;
	obj->save_flags = (word >> 5) & 1;
	obj->save_anim = (word >> 6) & 1;
	obj->semi_transparent = (word >> 7) & 1;
	obj->water_creature = (word >> 8) & 1;
	obj->using_drawanimating_item = (word >> 9) & 1;
	obj->HitEffect = (word >> 10) & 3;
	obj->undead = (word >> 12) & 1;
	obj->save_mesh = (word >> 13) & 1;
}

#if T4P_LEGACY_SAVES
bool NGBladeHasPre1116Question(int32_t level_items) {
	if (!ng_blade_slot_bits || !objects[CATWALK_BLADE].loaded) {
		return false;
	}
	for (int32_t i = 0; i < level_items; i++) {
		if (items[i].object_number == CATWALK_BLADE) {
			return true;
		}
	}
	return false;
}

// Before log 1116 the slot had the stock bits: no save_position (the one stream bit the word changes).
void NGBladeSlotUsesPre1116Bits(bool old) {
	if (!ng_blade_slot_bits) {
		return;
	}
	objects[CATWALK_BLADE].save_position = old ? 0 : 1;
}
#endif

void NGBladeSetupSlot() {
	ng_blade_slot_bits = false;

	// T4P_DEBUG_FORCE_BLADE force-installs the behaviour even on a level whose
	// folder has no Plugin_Blade.dll at all, and arms every CATWALK_BLADE item
	// so the control's active branch runs without needing a live trigger.
	// Test-only; unset in normal play.
	const bool force = T4P_GETENV("T4P_DEBUG_FORCE_BLADE") != NULL;

	if (!force && !NGBladeLevelUsesPlugin() && !NGBladeIsInstalled()) {
		return;
	}

	OBJECT_INFO *obj = &objects[CATWALK_BLADE];
	obj->control = NGBladeControl;
	obj->collision = NULL; // the control pushes/kills Lara itself
	NGBladeSetSlotWord(obj, BLADE_SLOT_WORD); // its flag word, `loaded` kept (above)
	ng_blade_slot_bits = true;

	if (T4P_GETENV("T4P_DEBUG_BLADE") || force) {
		fprintf(stderr, "T4P_DEBUG_BLADE: CATWALK_BLADE slot overridden with Plugin_Blade behaviour%s\n",
		        force ? " (FORCED)" : "");
		fflush(stderr);
	}

	if (force) {
		// "push" arms the item into the active list WITHOUT the code bits, so
		// TriggerActive() reports it disarmed and the control exercises the
		// solid-push branch. Anything else fully arms it (kill branch).
		const char *mode = T4P_GETENV("T4P_DEBUG_FORCE_BLADE");
		const bool armed = !(mode && strcmp(mode, "push") == 0);
		for (int32_t i = 0; i < level_items; i++) {
			if (items[i].object_number != CATWALK_BLADE) {
				continue;
			}
			// Same activation a trigger performs (see control.cpp switch path):
			// add to the active list and mark active; the code bits decide
			// whether TriggerActive() reports the trap armed.
			AddActiveItem((int16_t)i);
			items[i].status = ITEM_ACTIVE;
			if (armed) {
				items[i].flags |= IFL_CODEBITS;
			}
			fprintf(stderr, "T4P_DEBUG_BLADE: activated CATWALK_BLADE item %d (room %d) %s\n",
			        i, items[i].room_number, armed ? "ARMED" : "disarmed");
			fflush(stderr);
		}
	}
}

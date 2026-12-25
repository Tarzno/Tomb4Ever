#include "../../tomb4/pch.h"
#include "../../tomb4/legacy_saves.h"

#include "../control.h"
#include "../collide.h"
#include "../lara.h"
#include "../gameflow.h"
#include "../objects.h"
#include "../effect2.h"

#include "../objects/creatures/guardian.h"
#include "../objects/creatures/hydra.h"
#include "../objects/vehicles/boat.h"

#include "../objects/general/tightrope.h"
#include "../objects/general/parallel_bars.h"

#include "../../tomb4/mod_config.h"
#include "../items.h"
#include "trng_script_parser.h"
#include "trng_objects.h"

// ---------------------------------------------------------------------------
// The save bits TRNG gives its own slots (log 1100)
//
// A slot's save bits are the LAYOUT of its items' records in the savegame's
// item stream, so a slot TRNG sets up must carry TRNG's bits or the stream
// parts from the Windows engine's at the first such record (log 1099: the
// kayak). TRNG's InitSlot (Paolone's source, zPatchesTomb4.cpp; the same code
// in all four builds the games ship - 1.2.2.6 0x10091cf6, 1.2.2.7 0x100aa518,
// both 1.3.0.7 builds 0x100bbfc0) writes, among others:
//   PANEL_BORDER..PANEL_MIDDLE_CORNER (472-479)  Flags = 0x60: save_flags and
//       save_anim, every other bit off (including `loaded`);
//   LASER_HEAD_BASE / LASER_HEAD_TENTACLE (482/483)  Flags = ANIMATING1's
//       word - the exe's ObjectObjects gives ANIMATING1 0x60 (0x45D936 / the
//       loop at 0x45D949), so no save_mesh.
// The port followed neither until log 1100 (the panels had no bits, the base
// and crest had save_mesh too). The word is written whole except `loaded`, as
// for Enemy= TombFlags (log 804). A save written before holds those records
// in the old layout; sgRestoreLevelData asks NGTRNGSlotsHavePre1100Question.
// ---------------------------------------------------------------------------
#if T4P_LEGACY_SAVES
struct NGSlotPre1100 {
	int16_t slot;
	uint8_t old_bits;
	uint8_t new_bits;
	bool eligible;
};
static NGSlotPre1100 ng_pre1100_slots[16];
static int32_t ng_pre1100_count = 0;

// The six bits that decide a record's layout (SaveLevelData).
static uint8_t NGLayoutBits(const OBJECT_INFO* obj) {
	return (uint8_t)((obj->intelligent ? 1 : 0) | (obj->save_position ? 2 : 0) | (obj->save_hitpoints ? 4 : 0) |
	                 (obj->save_flags ? 8 : 0) | (obj->save_anim ? 16 : 0) | (obj->save_mesh ? 32 : 0));
}

static void NGApplyLayoutBits(OBJECT_INFO* obj, uint8_t bits) {
	obj->intelligent = (bits & 1) != 0;
	obj->save_position = (bits & 2) != 0;
	obj->save_hitpoints = (bits & 4) != 0;
	obj->save_flags = (bits & 8) != 0;
	obj->save_anim = (bits & 16) != 0;
	obj->save_mesh = (bits & 32) != 0;
}
#endif

// The slot's flag word (+0x32 in the exe's OBJECT_INFO) as TRNG reads it.
static uint16_t NGSlotWord(const OBJECT_INFO* obj) {
	return (uint16_t)(obj->loaded | (obj->intelligent << 1) | (obj->non_lot << 2) | (obj->save_position << 3) |
	                  (obj->save_hitpoints << 4) | (obj->save_flags << 5) | (obj->save_anim << 6) |
	                  (obj->semi_transparent << 7) | (obj->water_creature << 8) |
	                  (obj->using_drawanimating_item << 9) | (obj->HitEffect << 10) | (obj->undead << 12) |
	                  (obj->save_mesh << 13));
}

// TRNG's `pSlot->Flags = word`, but `loaded` stays the level's (log 804).
static void NGSetSlotWordExceptLoaded(OBJECT_INFO* obj, uint16_t word) {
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

static void NGSetTRNGSlotWord(int32_t slot, uint16_t word) {
	OBJECT_INFO* obj = &objects[slot];
#if T4P_LEGACY_SAVES
	const uint8_t old_bits = NGLayoutBits(obj);
#endif
	NGSetSlotWordExceptLoaded(obj, word);

#if T4P_LEGACY_SAVES
	if (ng_pre1100_count < (int32_t)(sizeof(ng_pre1100_slots) / sizeof(ng_pre1100_slots[0]))) {
		NGSlotPre1100* e = &ng_pre1100_slots[ng_pre1100_count++];
		e->slot = (int16_t)slot;
		e->old_bits = old_bits;
		e->new_bits = NGLayoutBits(obj);
		e->eligible = false;
	}
#endif
}

#if T4P_LEGACY_SAVES
// Asked only for a slot that still has the bits this file gave it and that
// one of the level's items uses. An AssignSlot= or Enemy= record applied later
// owns the slot, in this build and the older ones alike - even when the bits
// it brings are TRNG's (the Monastery re-assigns PANEL_DIAGONAL and
// PANEL_STRIP, the first with flags + animation).
bool NGTRNGSlotsHavePre1100Question(int32_t level_items) {
	bool any = false;
	const MOD_LEVEL_OBJECTS_INFO* info = get_game_mod_level_objects_info(gfCurrentLevel);

	for (int32_t k = 0; k < ng_pre1100_count; k++) {
		NGSlotPre1100* e = &ng_pre1100_slots[k];
		e->eligible = false;

		if (e->old_bits == e->new_bits || NGLayoutBits(&objects[e->slot]) != e->new_bits)
			continue;

		if ((info && info->slot_override[e->slot] != e->slot) || T4PlusIsEnemyChangedSlot(e->slot))
			continue;

		for (int32_t i = 0; i < level_items; i++) {
			if (items[i].object_number == e->slot) {
				e->eligible = true;
				any = true;
				break;
			}
		}
	}

	return any;
}

void NGTRNGSlotsUsePre1100Bits(bool old) {
	for (int32_t k = 0; k < ng_pre1100_count; k++) {
		const NGSlotPre1100* e = &ng_pre1100_slots[k];
		if (e->eligible)
			NGApplyLayoutBits(&objects[e->slot], old ? e->old_bits : e->new_bits);
	}
}
#endif

int32_t NGGetObjectIDForInventoryItemMemoryID(int32_t id) {
	switch (id) {
		case 0:
			return UZI_ITEM;
		case 1:
			return PISTOLS_ITEM;
		case 2:
			return SHOTGUN_ITEM;
		case 3:
			return SIXSHOOTER_ITEM;
		default:
			return NO_ITEM;
	}
}

void NGSetupNGObjects() {
	OBJECT_INFO* obj;

#if T4P_LEGACY_SAVES
	ng_pre1100_count = 0;
#endif

	obj = &objects[TIGHT_ROPE];
	obj->initialise = InitialiseTightRope;
	obj->collision = TightRopeCollision;
	obj->draw_routine = 0;
	obj->using_drawanimating_item = 0;
	obj->save_flags = 1;

	obj = &objects[PARALLEL_BARS];
	obj->collision = ParallelBarsCollision;

	obj = &objects[RUBBER_BOAT];
	obj->initialise = InitialiseBoat;
	obj->collision = BoatCollision;
	obj->control = RubberBoatControl;
	obj->draw_routine = DrawBoat;
	obj->save_position = 1;
	obj->save_flags = 1;
	obj->save_anim = 1;
	bones[obj->bone_index + 4] |= Z_ROTATION_FLAG;

	obj = &objects[MOTOR_BOAT];
	obj->initialise = InitialiseBoat;
	obj->collision = BoatCollision;
	obj->control = MotorBoatControl;
	obj->draw_routine = DrawBoat;
	obj->save_position = 1;
	obj->save_flags = 1;
	obj->save_anim = 1;

	int16_t rubber_boat_slot = game_mod_config.level_info[gfCurrentLevel].objects_info.rubber_boat_slot;
	if (rubber_boat_slot >= 0 && rubber_boat_slot < NUMBER_OBJECTS) {
		obj = &objects[rubber_boat_slot];
		obj->initialise = InitialiseBoat;
		obj->collision = BoatCollision;
		obj->control = RubberBoatControl;
		obj->draw_routine = DrawBoat;
		obj->save_position = 1;
		obj->save_flags = 1;
		obj->save_anim = 1;
		bones[obj->bone_index + 4] |= Z_ROTATION_FLAG;
	}

	int16_t motor_boat_slot = game_mod_config.level_info[gfCurrentLevel].objects_info.motor_boat_slot;
	if (motor_boat_slot >= 0 && motor_boat_slot < NUMBER_OBJECTS) {
		obj = &objects[motor_boat_slot];
		obj->initialise = InitialiseBoat;
		obj->collision = BoatCollision;
		obj->control = MotorBoatControl;
		obj->draw_routine = DrawBoat;
		obj->save_position = 1;
		obj->save_flags = 1;
		obj->save_anim = 1;
	}

	int16_t laser_head_slot = game_mod_config.level_info[gfCurrentLevel].objects_info.laser_head_slot;
	if (laser_head_slot >= 0 && laser_head_slot < NUMBER_OBJECTS) {
		obj = &objects[laser_head_slot];
		obj->initialise = InitialiseGuardian;
		obj->control = GuardianControl;
		obj->collision = CreatureCollision;
		obj->explodable_meshbits = 6;
		obj->HitEffect = 3;
		obj->save_position = 1;
		obj->save_hitpoints = 1;
		obj->save_flags = 1;
		obj->save_anim = 1;
		obj->save_mesh = 1;
	}

	// PANEL_BORDER..PANEL_MIDDLE_CORNER (slots 472-479): TRNG's own additions,
	// "invisible moveables used only to set a specific collision in some side
	// of the rooms" (manual, COLL_PANELS). They collide as a plain BOX: TRNG's
	// ObjectCollision patch (0x100d52dd) tests the slot range 0x1d8..0x1df
	// right after TestBoundsCollide and, for a panel, skips both the sphere
	// test and the enable_baddie_push gate on the way to ItemPushLara(...,0,1).
	// This port never gave the slots a collision routine at all, so a level
	// that walls a passage with them had no wall - Mists of Avalon's Dig Site
	// puts two PANEL_MIDDLE behind its spiked-bar STARGATE, and Lara walked
	// straight through the bars (log 575). The panel branch of the patch
	// lives in ObjectCollision itself.
	// The slot's flag word is TRNG's InitSlot's since log 1100: 0x60, save_flags
	// and save_anim (the routine's panel loop, 0x1d8..0x1df, read in all four
	// DLL builds the games ship; the top of this file). A panel that a trigger
	// reached - the Monastery's two in room 166, by a HEAVY trigger - is a whole
	// record in the original's save, and was one word in ours.
	for (int32_t slot = PANEL_BORDER; slot <= PANEL_MIDDLE_CORNER; slot++) {
		obj = &objects[slot];
		obj->collision = ObjectCollision;

		if (ng_script_is_trng)
			NGSetTRNGSlotWord(slot, 0x60);
	}

	int16_t laser_head_base_slot = game_mod_config.level_info[gfCurrentLevel].objects_info.laser_head_base_slot;
	if (laser_head_base_slot >= 0 && laser_head_base_slot < NUMBER_OBJECTS) {
		obj = &objects[laser_head_base_slot];
		obj->control = ControlAnimatingSlots;
		obj->collision = ObjectCollision;
		obj->save_flags = 1;
		obj->save_anim = 1;
		obj->save_mesh = 1;
		bones[obj->bone_index] |= Y_ROTATION_FLAG;
		bones[obj->bone_index + 4] |= X_ROTATION_FLAG;

		// TRNG copies ANIMATING1's whole word (and its control and collision,
		// the two set above): flags and animation, no save_mesh (log 1100). The
		// guardian sets the code bits of the crests it wakes, so mid-fight each
		// crest is a whole record - 8 bytes longer in ours until then.
		if (ng_script_is_trng)
			NGSetTRNGSlotWord(laser_head_base_slot, NGSlotWord(&objects[ANIMATING1]));
	}

	int16_t laser_head_tentacle_slot = game_mod_config.level_info[gfCurrentLevel].objects_info.laser_head_tentacle_slot;
	if (laser_head_tentacle_slot >= 0 && laser_head_tentacle_slot < NUMBER_OBJECTS) {
		obj = &objects[laser_head_tentacle_slot];
		obj->control = ControlAnimatingSlots;
		obj->collision = ObjectCollision;
		obj->save_flags = 1;
		obj->save_anim = 1;
		obj->save_mesh = 1;
		bones[obj->bone_index] |= Y_ROTATION_FLAG;
		bones[obj->bone_index + 4] |= X_ROTATION_FLAG;

		if (ng_script_is_trng)
			NGSetTRNGSlotWord(laser_head_tentacle_slot, NGSlotWord(&objects[ANIMATING1]));
	}

	int16_t hydra_slot = game_mod_config.level_info[gfCurrentLevel].objects_info.hydra_slot;
	if (hydra_slot >= 0 && hydra_slot < NUMBER_OBJECTS) {
		obj = &objects[hydra_slot];
		obj->initialise = InitialiseHydra;
		obj->control = HydraControl;
		obj->collision = CreatureCollision;
		obj->shadow_size = 128;
		obj->hit_points = 30;
		obj->pivot_length = 50;
		obj->radius = 102;
		obj->bite_offset = 1024;
		// 0, not TR5's five sectors (DLL 0x100bb60e `mov [edi+24h],bp`). With a
		// distance here the draw swaps a far hydra for the NEXT slot whenever
		// that is loaded - and the next slot is the missile, which this setup
		// marks loaded and gives no meshes.
		obj->object_mip = 0;
		obj->intelligent = 1;
		obj->HitEffect = 3;
		obj->undead = 1;
		obj->save_position = 1;
		obj->save_hitpoints = 1;
		obj->save_flags = 1;
		obj->save_anim = 1;
		bones[obj->bone_index] |= Y_ROTATION_FLAG;
		bones[obj->bone_index + 32] |= Y_ROTATION_FLAG;
		bones[obj->bone_index + 32] |= X_ROTATION_FLAG;
		bones[obj->bone_index + 32] |= Z_ROTATION_FLAG;
	}

	int16_t hydra_missile_slot = game_mod_config.level_info[gfCurrentLevel].objects_info.hydra_missile_slot;
	if (hydra_missile_slot >= 0 && hydra_missile_slot < NUMBER_OBJECTS) {
		obj = &objects[hydra_missile_slot];
		obj->control = ControlEnemyMissile;
		obj->draw_routine = (void(*)(ITEM_INFO*))1;
		obj->nmeshes = 0;
		obj->loaded = 1;
	}
}
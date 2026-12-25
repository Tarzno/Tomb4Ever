#include "../../game/trng/trng_standby.h"
#include "../../game/trng/trng_cutscene_actor.h"
#include "../../tomb4/pch.h"

#include "../mod_config.h"

#include "../../game/gameflow.h"
#include "../../game/objects.h"
#include "../../game/trng/trng.h"
#include "../../game/trng/trng_tokyosu.h"
#include "../../game/trng/trng_progressive_action.h"   // NGFreezeAllActive
#include "../../game/control.h"   // anims
#include "../../game/lara.h"      // lara_item
#include "../../specific/file.h"  // num_anims

int16_t T4PlusGetLaraSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->lara_slot;
}

int16_t T4PlusGetPistolsAnimSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->lara_pistols_animations_slot;
}

int16_t T4PlusGetUziAnimSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->lara_uzi_animations_slot;
}

int16_t T4PlusGetShotgunAnimSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->lara_shotgun_animations_slot;
}

int16_t T4PlusGetCrossbowAnimSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->lara_crossbow_animations_slot;
}

int16_t T4PlusGetGrenadeGunAnimSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->lara_grenade_gun_animations_slot;
}

int16_t T4PlusGetRevolverAnimSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->lara_revolver_animations_slot;
}

int16_t T4PlusGetFlareAnimSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->lara_flare_animations_slot;
}

int16_t T4PlusGetLaraSkinSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->lara_skin_slot;
}

int16_t T4PlusGetLaraSkinJointsSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->lara_skin_joints_slot;
}

int16_t T4PlusGetLaraScreamSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->lara_scream_slot;
}

int16_t T4PlusGetLaraCrossbowLaserSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->lara_crossbow_laser;
}

int16_t T4PlusGetLaraRevolverLaserSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->lara_revolver_laser;
}

int16_t T4PlusGetLaraHolstersSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->lara_holsters;
}

int16_t T4PlusGetLaraHolstersPistolsSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->lara_holsters_pistols;
}

int16_t T4PlusGetLaraHolstersUzisSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->lara_holsters_uzis;
}

int16_t T4PlusGetLaraHolstersRevolverSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->lara_holsters_revolver;
}

int16_t T4PlusGetLaraHairSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->lara_hair_slot;
}

int16_t T4PlusGetMotorbikeSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->motorbike_slot;
}

int16_t T4PlusGetJeepSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->jeep_slot;
}

int16_t T4PlusGetMotorbikeExtraSlotID() {
	int16_t slot = get_game_mod_level_objects_info(gfCurrentLevel)->motorbike_extra_slot;

	// TRNG's "JEEP and SIDECAR in one level" (manual, CUST_SET_JEEP_KEY_SLOT, since 1.1.8.6):
	// the wad keeps the JEEP's Lara animations in VEHICLE_EXTRA (33) and copies the SIDECAR's
	// into the new slot MOTORBIKE_LARA (469). Tomb_NextGeneration.dll 1.3.0.7 decides at level
	// load (0x100b3f9a): if objects[469].anim_index != 0 it rewrites the eleven bike-code reads
	// of objects[VEHICLE_EXTRA].anim_index (exe operands 0x46392b..0x46618a, patcher 0x1000c8e8)
	// to objects[469].anim_index; otherwise it puts VEHICLE_EXTRA back. Mirror that whenever the
	// manifest keeps the stock slot. Movement At The Monastery's snowmobile (MOTORBIKE item 368)
	// rode on the jeep set without this: stuck in anim 774/779, seated at jeep height, no dismount.
	if (slot == VEHICLE_EXTRA && objects[MOTORBIKE_LARA].anim_index != 0)
		return MOTORBIKE_LARA;
	return slot;
}

int16_t T4PlusGetJeepExtraSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->jeep_extra_slot;
}

int16_t T4PlusGetMeshSwap1SlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->meshswap_1_slot;
}

int16_t T4PlusGetMeshSwap2SlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->meshswap_2_slot;
}

int16_t T4PlusGetMeshSwap3SlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->meshswap_3_slot;
}

int16_t T4PlusGetBubblesSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->bubbles_slot;
}

int16_t T4PlusGetDefaultSpritesSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->default_sprites_slot;
}

int16_t T4PlusGetHorizonSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->horizon_slot;
}

int16_t T4PlusGetSkyGraphicsSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->sky_graphics_slot;
}

int16_t T4PlusGetBinocularGraphicsSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->binocular_graphics_slot;
}

int16_t T4PlusGetTargetGraphicsSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->target_graphics_slot;
}

int16_t T4PlusGetLightningConductorTargetSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->lightning_conductor_target_slot;
}

int16_t T4PlusGetRubberBoatSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->rubber_boat_slot;
}

int16_t T4PlusGetMotorBoatSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->motor_boat_slot;
}

int16_t T4PlusGetRubberBoatExtraSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->rubber_boat_extra_slot;
}

int16_t T4PlusGetMotorBoatExtraSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->motor_boat_extra_slot;
}

int16_t T4PlusGetHydraSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->hydra_slot;
}

int16_t T4PlusGetHydraMissileSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->hydra_missile_slot;
}

int16_t T4PlusGetChefSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->chef_slot;
}

int16_t T4PlusGetLaraDoubleSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->lara_double_slot;
}

int16_t T4PlusGetEnemyJeepSlotID() {
	return get_game_mod_level_objects_info(gfCurrentLevel)->enemy_jeep_slot;
}

void T4PlusSetupDefaultObjectCustomization() {
	MOD_LEVEL_OBJECTS_INFO *objects_info = get_game_mod_level_objects_info(0);

	for (int32_t i = 0; i < NUMBER_OBJECTS; i++) {
		objects_info->object_customization[i].initialise_routine = "";
		objects_info->object_customization[i].collision_routine = "";
		objects_info->object_customization[i].control_routine = "";
		objects_info->object_customization[i].draw_routine = "DrawAnimatingItem";
		objects_info->object_customization[i].draw_routine_extra = "";
		objects_info->object_customization[i].ceiling_routine = "";
		objects_info->object_customization[i].floor_routine = "";

		objects_info->object_customization[i].is_amphibious = false;
		objects_info->object_customization[i].is_agent = false;
		objects_info->object_customization[i].is_undead = false;

		objects_info->object_customization[i].save_position = 0;
		objects_info->object_customization[i].save_hitpoints = 0;
		objects_info->object_customization[i].save_flags = 0;
		objects_info->object_customization[i].save_animation = 0;
		objects_info->object_customization[i].save_mesh = 0;

		objects_info->object_customization[i].pivot_length = 0;
		objects_info->object_customization[i].radius = 10;
		objects_info->object_customization[i].shadow_size = 0;

		objects_info->object_customization[i].explodable_meshbits = 0;
		//obj->frame_base = (int16_t*)((int32_t)(size_t(obj->frame_base) & 0xffffffff) + (int8_t*)frames);
		//obj->object_mip = 0;
	}

	MOD_LEVEL_OBJECT_CUSTOMIZATION* obj;

	obj = &objects_info->object_customization[LARA];
	obj->initialise_routine = "InitialiseLaraLoad";
	obj->draw_routine = "";
	obj->shadow_size = 160;
	obj->hit_points = 1000;
	obj->save_hitpoints = 1;
	obj->save_position = 1;
	obj->save_flags = 1;
	obj->save_animation = 1;

	obj = &objects_info->object_customization[MOTORBIKE];
	obj->initialise_routine = "InitialiseBike";
	obj->control_routine = "BikeControl";
	obj->collision_routine = "BikeCollision";
	obj->draw_routine_extra = "DrawBikeExtras";
	obj->save_hitpoints = true;
	obj->save_position = true;
	obj->save_flags = true;
	obj->save_animation = true;
	//bones[obj->bone_index + 4] |= X_ROTATION_FLAG;
	//bones[obj->bone_index + 12] |= X_ROTATION_FLAG;
	//bones[obj->bone_index + 28] |= X_ROTATION_FLAG;

	obj = &objects_info->object_customization[JEEP];
	obj->initialise_routine = "InitialiseJeep";
	obj->control_routine = "JeepControl";
	obj->collision_routine = "JeepCollision";
	obj->draw_routine_extra = "DrawJeepExtras";
	obj->save_hitpoints = true;
	obj->save_position = true;
	obj->save_flags = true;
	obj->save_animation = true;
	//bones[obj->bone_index + 4] |= X_ROTATION_FLAG;
	//bones[obj->bone_index + 12] |= X_ROTATION_FLAG;
	//bones[obj->bone_index + 28] |= X_ROTATION_FLAG;
}

bool T4ObjectControlRoutine(int16_t object_number, int16_t item_num) {
	NGStoreLastItemMovedIndex(item_num);

	// An item before this one in the pass took it out of the level (action 86, log 1238).
	if (NGCutsceneEnemyTakenOut(item_num))
		return false;

	// The same hook's head: an actor's fall, floor, ceiling and wall (action 88), before
	// the freezes as there (log 1237).
	NGActorBasicCollision(item_num);

	// TRNG's freeze byte 0x10237A12, set by flipeffect 347 and by StandBy='s
	// FSB_FREEZE_ENEMIES: the hook before each item's control (0x100bfc9c) stops
	// EVERY item but the flames, ropes and smoke emitters (log 909; until then
	// the StandBy half stopped the creatures only, on an assumption).
	if ((NGFreezeAllActive() || NGStandbyFreezesEnemies()) && NGFreezeAllSkipsSlot(object_number)) {
		if (T4P_GETENV("T4P_DEBUG_FREEZE_ALL")) {
			static uint32_t said_gc = 0xffffffff;
			static int32_t skipped = 0;
			skipped++;
			if (said_gc != (uint32_t)GlobalCounter || (skipped % 600) == 0) {
				said_gc = (uint32_t)GlobalCounter;
				fprintf(stderr, "FREEZE_ALL: gc=%u control skipped (item %d slot %d; %d skips so far)\n",
				        (uint32_t)GlobalCounter, (int32_t)item_num, (int32_t)object_number, skipped);
				fflush(stderr);
			}
		}
		return false;
	}

	// A TokyoSU projectile slot's control works on effects[], not on items[].
	if (NGTokyoSUIsEffectOnlySlot(object_number)) {
		if (T4P_GETENV("T4P_DEBUG_TOKYOSU")) {
			static int32_t said = 0;
			if (said < 4) {
				said++;
				fprintf(stderr, "T4P_DEBUG_TOKYOSU: item %d is of projectile slot %d - its effect control is not run on an item\n",
				        item_num, object_number);
			}
		}
		return false;
	}

	if (!NGIsItemFrozen(item_num)) {
		return NGActorHeavyTriggers(item_num);   // the hook's tail (log 1237)
	} else {
		// TEMP DEBUG (smoke repro): report items skipped as "frozen".
		if (T4P_GETENV("T4P_DEBUG_FROZEN")) {
			static int32_t dbg_cnt = 0;
			if (++dbg_cnt % 30 == 0) {
				fprintf(stderr, "FROZEN skip: item=%d obj=%d ticks=%d\n",
				        item_num, object_number, NGGetItemFrozenTimer(item_num));
				fflush(stderr);
			}
		}
		return false;
	}
}

int32_t T4PlusObjectAnimCount(int32_t slot) {
	if (slot < 0 || slot >= NUMBER_OBJECTS || !objects[slot].loaded)
		return 0;

	// A slot's animations run up to the next slot's first one: the level stores
	// one table, in slot order, and each object only its starting index.
	const int32_t first = objects[slot].anim_index;
	if (first < 0 || first >= num_anims)
		return 0;

	int32_t end = num_anims;
	for (int32_t i = 0; i < NUMBER_OBJECTS; i++) {
		if (objects[i].loaded && objects[i].anim_index > first && objects[i].anim_index < end)
			end = objects[i].anim_index;
	}
	return end - first;
}

bool T4PlusRiderAnimMirrors(int32_t vehicle_slot, int32_t rider_slot) {
	if (vehicle_slot < 0 || rider_slot < 0 || vehicle_slot >= NUMBER_OBJECTS || rider_slot >= NUMBER_OBJECTS)
		return false;

	const int32_t relative = lara_item->anim_number - objects[rider_slot].anim_index;
	return relative >= 0 && relative < T4PlusObjectAnimCount(rider_slot) && relative < T4PlusObjectAnimCount(vehicle_slot);
}


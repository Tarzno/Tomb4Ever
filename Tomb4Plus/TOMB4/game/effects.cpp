#include "../tomb4/pch.h"
#include "effects.h"
#include "lara1gun.h"
#include "lara2gun.h"
#include "trng/trng_tokyosu.h"
#include "../specific/polyinsert.h"
#include "../specific/function_table.h"
#include "sound.h"
#include "deltapak.h"
#include "objects.h"
#include "items.h"
#include "lot.h"
#include "hair.h"
#include "objects/effects/scarabs.h"
#include "tomb4fx.h"
#include "footprnt.h"
#include "effect2.h"
#include "control.h"
#include "draw.h"
#include "lara_states.h"
#include "../specific/function_stubs.h"
#include "../specific/3dmath.h"
#include "../specific/dxsound.h"
#include "../specific/bgfx.h"
#include "camera.h"
#include "lara.h"
#include "savegame.h"
#include "pickup.h"
#include "gameflow.h"

#include "delstuff.h"
#include "../tomb4/mod_config.h"
#include "../tomb4/tomb4plus/t4plus_weather.h"
#include "trep/furr.h"
#include "../tomb4/tomb4plus/t4plus_objects.h"
#include "../tomb4/tomb4plus/t4plus_environment.h"
#include "trng/trng.h"
#include "trng/trng_condition.h"
#include "collide.h"
#include "trng/trng_flep_patches.h"
#include "trng/trng_mist_emitter.h"

FX_INFO* effects;
OBJECT_VECTOR* sound_effects;
int32_t GlobalFogOff = 0;
int32_t number_sound_effects;

int32_t FogTableColor[FOG_TABLE_SIZE] = {
	0,
	RGBONLY(245,200,60),
	RGBONLY(120,196,112),
	RGBONLY(202,204,230),
	RGBONLY(128,64,0),
	RGBONLY(64,64,64),
	RGBONLY(243,232,236),
	RGBONLY(0,64,192),
	RGBONLY(0,128,0),
	RGBONLY(150,172,157),
	RGBONLY(128,128,128),
	RGBONLY(204,163,123),
	RGBONLY(177,162,140),
	RGBONLY(0,223,191),
	RGBONLY(111,255,223),
	RGBONLY(244,216,152),
	RGBONLY(248,192,60),
	RGBONLY(252,0,0),
	RGBONLY(198,95,87),
	RGBONLY(226,151,118),
	RGBONLY(248,235,206),
	RGBONLY(0,30,16),
	RGBONLY(250,222,167),
	RGBONLY(218,175,117),
	RGBONLY(225,191,78),
	RGBONLY(77,140,141),
	RGBONLY(4,181,154),
	RGBONLY(255,174,0)
};

// Base TR4 has 47 fileeffects, NGLE and TREP extends it
void(*effect_routines[])(ITEM_INFO* item) = {
	turn180_effect,
	floor_shake_effect,
	PoseidonSFX,
	LaraBubbles,
	finish_level_effect,
	ActivateCamera,
	ActivateKey,
	RubbleFX,
	SwapCrowbar,
	void_effect,
	SoundFlipEffect,
	ExplosionFX,
	lara_hands_free,
	void_effect,
	draw_right_gun,
	draw_left_gun,
	shoot_right_gun,
	shoot_left_gun,
	swap_meshes_with_meshswap1,
	swap_meshes_with_meshswap2,
	swap_meshes_with_meshswap3,
	invisibility_on,
	invisibility_off,
	void_effect,
	void_effect,
	void_effect,
	reset_hair,
	void_effect,
	SetFog,
	GhostTrap,
	LaraLocation,
	ClearScarabsPatch,
	AddFootPrint,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	MeshSwapToPour,
	MeshSwapFromPour,
	LaraLocationPad,
	KillActiveBaddies,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
	void_effect,
};
const int32_t num_effect_routines = (int32_t)(sizeof(effect_routines) / sizeof(effect_routines[0]));

void SetFog(ITEM_INFO* item) {
	GlobalFogOff = 0;

	if (TriggerTimer == 100)
		GlobalFogOff = 1;
	else {
		SetVolumetricFogColor(CLRR(FogTableColor[TriggerTimer]), CLRG(FogTableColor[TriggerTimer]), CLRB(FogTableColor[TriggerTimer]));
		savegame.fog_colour.r = gfVolumetricFog.r;
		savegame.fog_colour.g = gfVolumetricFog.g;
		savegame.fog_colour.b = gfVolumetricFog.b;
	}

	flipeffect = -1;
}

void finish_level_effect(ITEM_INFO* item) {
	// TEMP DEBUG (Kitten Adventure level-1-does-not-advance repro)
	fprintf(stderr, "FINISH_LEVEL_EFFECT: gc=%u gfCurrentLevel=%d -> gfLevelComplete=%d\n",
	        (uint32_t)GlobalCounter, gfCurrentLevel, gfCurrentLevel + 1);
	fflush(stderr);
	gfLevelComplete = gfCurrentLevel + 1;
}

void turn180_effect(ITEM_INFO* item) {
	// TRLE - safety check
	if (!item)
		return;

	item->pos.y_rot += 0x8000;
	item->pos.x_rot = -item->pos.x_rot;
}

void floor_shake_effect(ITEM_INFO* item) {
	// TRLE - safety check
	if (!item)
		return;

	int32_t dx, dy, dz, dist;

	dx = item->pos.x_pos - camera.pos.x;
	dy = item->pos.y_pos - camera.pos.y;
	dz = item->pos.z_pos - camera.pos.z;

	if (abs(dx) < 0x4000 && abs(dy) < 0x4000 && abs(dz) < 0x4000) {
		dist = SQUARE(dx) + SQUARE(dy) + SQUARE(dz);
		camera.bounce = -66 * (0x100000 - dist / 256) / 0x100000;
	}
}

void SoundFlipEffect(ITEM_INFO* item) {
	SoundEffect(TriggerTimer, 0, SFX_DEFAULT);
	flipeffect = -1;
}

void RubbleFX(ITEM_INFO* item) {
	ITEM_INFO* eq;

	eq = find_an_item_with_object_type(EARTHQUAKE);

	if (eq) {
		AddActiveItem(int16_t(eq - items));
		eq->status = ITEM_ACTIVE;
		eq->flags |= IFL_CODEBITS;

		// Bound the shake unless the object is one of the self-terminating
		// kinds. EarthQuake()'s OCB 888 and 333 branches kill themselves
		// after a set time, but its default branch never stops on its own -
		// it just shakes for as long as the item stays triggered. A level
		// with one earthquake object shared between a scripted scene and
		// this rubble effect therefore ends up shaking forever once rubble
		// falls, because the object's own untrigger sits back in the scene
		// that owns it (Movement At The Monastery does exactly this: rubble
		// during the bell push starts a tremor whose only off-switch is a
		// one-shot trigger in a room Lara left long before).
		//
		// A timer makes TriggerActive expire it. One second matches the
		// felt duration of the no-earthquake-object fallback just below,
		// which is this effect's own definition of a rubble jolt.
		if (eq->trigger_flags != 888 && eq->trigger_flags != 333 && !eq->timer) {
			eq->timer = 30;
		}
	} else
		camera.bounce = -150;

	flipeffect = -1;
}

void PoseidonSFX(ITEM_INFO* item) {
	SoundEffect(SFX_WATER_FLUSHES, 0, SFX_DEFAULT);
	flipeffect = -1;
}

void ActivateCamera(ITEM_INFO* item) {
	KeyTriggerActive = 2;
}

void ActivateKey(ITEM_INFO* item) {
	KeyTriggerActive = 1;
}

void SwapCrowbar(ITEM_INFO* item) {
	int16_t* tmp;

	tmp = meshes[objects[T4PlusGetLaraSlotID()].mesh_index + 2 * LM_RHAND];

	if (lara.mesh_ptrs[LM_RHAND] == tmp)
		lara.mesh_ptrs[LM_RHAND] = meshes[objects[CROWBAR_ANIM].mesh_index + (2 * LM_RHAND)];
	else
		lara.mesh_ptrs[LM_RHAND] = tmp;
}

void ExplosionFX(ITEM_INFO* item) {
	SoundEffect(SFX_EXPLOSION1, 0, SFX_DEFAULT);
	camera.bounce = -75;
	flipeffect = -1;
}

void LaraLocation(ITEM_INFO* item) {
	lara.location = TriggerTimer;

	if (TriggerTimer > lara.highest_location)
		lara.highest_location = TriggerTimer;

	flipeffect = -1;
}

void LaraLocationPad(ITEM_INFO* item) {
	flipeffect = -1;
	lara.locationPad = TriggerTimer;
	lara.location = TriggerTimer;
}

void GhostTrap(ITEM_INFO* item) {
	ITEM_INFO* wraith;
	int16_t nex;

	nex = next_item_active;

	if (next_item_active != NO_ITEM) {
		while (nex != NO_ITEM) {
			wraith = &items[nex];

			if (wraith->object_number == WRAITH3 && !wraith->hit_points) {
				wraith->hit_points = int16_t(item - items);
				break;
			}

			nex = wraith->next_active;
		}
	}

	flipeffect = -1;
}

void KillActiveBaddies(ITEM_INFO* item) {
	ITEM_INFO* target_item;
	int16_t item_num;

	for (item_num = next_item_active; item_num != NO_ITEM; item_num = target_item->next_active) {
		target_item = &items[item_num];

		// TokyoSU-driven NPCs must be swept too. Until log 851 this port left
		// plugin-reassigned ANIMATING slots NON-intelligent (log 456; they carry
		// the plugin's `intelligent` since), and `intelligent` is the only thing
		// this sweep looks at - so "kill all enemies" quietly spared every plugin
		// creature. Kitten Adventure level 5 depends on it: the boss arena's
		// invulnerable doppelganger (hp 10000) is removed by a HEAVY flipeffect
		// 46 on the sector where the ball starts rolling, one sector before the
		// ball activates the VULNERABLE doppelganger (hp 450). Without the
		// sweep the old one survived and the player faced two doubles at once
		// instead of the one the level's own message ("The double is vulnerable
		// now.") describes. Same shape as log 456: a deliberate deviation
		// silently removes the protections built on what was deviated from.
		if (objects[target_item->object_number].intelligent ||
		        NGTokyoSUIsDrivenNPCSlot(target_item->object_number)) {
			target_item->status = ITEM_INVISIBLE;

			if (item != ((void*)0xABCDEF)) {
				RemoveActiveItem(item_num);
				DisableBaddieAI(item_num);
				target_item->flags |= IFL_INVISIBLE;
			}
		}
	}

	flipeffect = -1;
}

// T4P_DEBUG_HANDS_FREE=1 (log 1183): one line before and one after each run of
// flipeffect 12 - Lara's gun state, and which object's mesh each hand shows
// ("skin" = Lara's own hand, else the slot whose table holds that mesh).
static void NGDebugHandsFreeTrace(const char* when) {
	if (!T4P_GETENV("T4P_DEBUG_HANDS_FREE")) {
		return;
	}

	int32_t owner[2] = {-1, -1};
	const int32_t hand[2] = {LM_LHAND, LM_RHAND};
	for (int32_t h = 0; h < 2; h++) {
		int16_t* ptr = lara.mesh_ptrs[hand[h]];
		if (ptr == meshes[objects[T4PlusGetLaraSlotID()].mesh_index + 2 * hand[h]]) {
			owner[h] = -2;
			continue;
		}
		for (int32_t o = 0; o < NUMBER_OBJECTS; o++) {
			if (objects[o].loaded && objects[o].nmeshes > hand[h] && meshes[objects[o].mesh_index + 2 * hand[h]] == ptr) {
				owner[h] = o;
				break;
			}
		}
	}

	char l[16], r[16];
	if (owner[0] == -2) snprintf(l, sizeof(l), "skin"); else snprintf(l, sizeof(l), "slot%d", owner[0]);
	if (owner[1] == -2) snprintf(r, sizeof(r), "skin"); else snprintf(r, sizeof(r), "slot%d", owner[1]);
	fprintf(stderr, "HANDS_FREE: gc=%u %s anim=%d frame=%d gun_status=%d gun_type=%d request=%d last=%d hands L=%s R=%s holster=%d back_gun=%d weapon_item=%d\n",
	        (uint32_t)GlobalCounter, when, (int32_t)lara_item->anim_number,
	        (int32_t)(lara_item->frame_number - anims[lara_item->anim_number].frame_base),
	        (int32_t)lara.gun_status, (int32_t)lara.gun_type, (int32_t)lara.request_gun_type, (int32_t)lara.last_gun_type,
	        l, r, (int32_t)lara.holster, (int32_t)lara.back_gun, (int32_t)lara.weapon_item);
	fflush(stderr);
}

// Lara's weapons put away on the spot (log 1183, the port's ruling).
// Flipeffect 12 and the animation command FREEHANDS are one instruction in the
// exe - `mov word [lara.gun_status],0` (0x437420 and 0x4307D4; TRNG patches
// neither) - written for animations that start with her hands busy (vaults,
// climbing out of water). When one fires with her guns OUT - an author forcing
// an animation (the Cursed Conundrum's floor triggers fire flipeffect 12 with
// flipeffect 80) - the exe leaves the pistols in her hands, unusable, until the
// next draw and holster. That error of the original is corrected here: what a
// normal holster leaves (hands, holsters or the gun on her back, no weapon item,
// arms at rest) is set at once. A flare is left alone (it is held with hands
// "free"), and nothing else is touched: her weapon choice and her hand meshes
// stay - upstream's version cleared both on every vault, which dropped a hand
// swapped in by flipeffect 100 (log 1183). The game_mod_config key
// fix_lara_hands_free_flipeffect_bugs (default on) switches the correction off.
void LaraHolsterDrawnWeaponsAtOnce(const char* source) {
	if (!get_game_mod_global_info()->fix_lara_hands_free_flipeffect_bugs)
		return;

	if (lara.gun_status != LG_DRAW_GUNS && lara.gun_status != LG_UNDRAW_GUNS && lara.gun_status != LG_READY)
		return;

	switch (lara.gun_type) {
		case WEAPON_PISTOLS:
		case WEAPON_UZI:
		case WEAPON_REVOLVER:
			undraw_pistol_mesh_left(lara.gun_type);
			undraw_pistol_mesh_right(lara.gun_type);
			break;
		case WEAPON_SHOTGUN:
		case WEAPON_GRENADE:
		case WEAPON_CROSSBOW:
			undraw_shotgun_meshes(lara.gun_type);
			break;
		default:
			return;
	}

	if (lara.weapon_item != NO_ITEM) {
		KillItem(lara.weapon_item);
		lara.weapon_item = NO_ITEM;
	}

	lara.left_arm.frame_number = 0;
	lara.right_arm.frame_number = 0;
	lara.left_arm.x_rot = lara.left_arm.y_rot = lara.left_arm.z_rot = 0;
	lara.right_arm.x_rot = lara.right_arm.y_rot = lara.right_arm.z_rot = 0;
	lara.target = 0;
	lara.right_arm.lock = 0;
	lara.left_arm.lock = 0;
	lara.gun_status = LG_NO_ARMS;

	if (T4P_GETENV("T4P_DEBUG_HANDS_FREE")) {
		fprintf(stderr, "HANDS_FREE: gc=%u %s found guns out - holstered at once\n", (uint32_t)GlobalCounter, source);
		fflush(stderr);
	}
}

void lara_hands_free(ITEM_INFO* item) {
	NGDebugHandsFreeTrace("before");
	LaraHolsterDrawnWeaponsAtOnce("flipeffect 12");
	lara.gun_status = LG_NO_ARMS;   // the exe's whole routine (0x437420)
	NGDebugHandsFreeTrace("after");
}

void draw_right_gun(ITEM_INFO* item) {
	int16_t* tmp;

	tmp = lara.mesh_ptrs[LM_RTHIGH];
	lara.mesh_ptrs[LM_RTHIGH] = meshes[objects[T4PlusGetPistolsAnimSlotID()].mesh_index + LM_RTHIGH * 2];
	meshes[objects[T4PlusGetPistolsAnimSlotID()].mesh_index + LM_RTHIGH * 2] = tmp;

	tmp = lara.mesh_ptrs[LM_RHAND];
	lara.mesh_ptrs[LM_RHAND] = meshes[objects[T4PlusGetPistolsAnimSlotID()].mesh_index + LM_RHAND * 2];
	meshes[objects[T4PlusGetPistolsAnimSlotID()].mesh_index + LM_RHAND * 2] = tmp;
}

void draw_left_gun(ITEM_INFO* item) {
	int16_t* tmp;

	tmp = lara.mesh_ptrs[LM_LTHIGH];
	lara.mesh_ptrs[LM_LTHIGH] = meshes[objects[T4PlusGetPistolsAnimSlotID()].mesh_index + LM_LTHIGH * 2];
	meshes[objects[T4PlusGetPistolsAnimSlotID()].mesh_index + LM_LTHIGH * 2] = tmp;

	tmp = lara.mesh_ptrs[LM_LHAND];
	lara.mesh_ptrs[LM_LHAND] = meshes[objects[T4PlusGetPistolsAnimSlotID()].mesh_index + LM_LHAND * 2];
	meshes[objects[T4PlusGetPistolsAnimSlotID()].mesh_index + LM_LHAND * 2] = tmp;
}

void shoot_right_gun(ITEM_INFO* item) {
	lara.right_arm.flash_gun = 3;
}

void shoot_left_gun(ITEM_INFO* item) {
	lara.left_arm.flash_gun = 3;
}

void swap_meshes_with_meshswap1(ITEM_INFO* item) {
	// TRLE - safety check
	if (!item)
		return;

	OBJECT_INFO* obj;
	int16_t* tmp;

	obj = &objects[item->object_number];

	for (int32_t i = 0; i < obj->nmeshes; i++) {
		// Changed this to only use single index offsets.
		// Seems to be more compatible with TRLE, but may
		// require more extensive testing.
		tmp = meshes[obj->mesh_index + i];
		meshes[obj->mesh_index + i] = meshes[objects[T4PlusGetMeshSwap1SlotID()].mesh_index + i];
		meshes[objects[T4PlusGetMeshSwap1SlotID()].mesh_index + i] = tmp;
	}
}

void swap_meshes_with_meshswap2(ITEM_INFO* item) {
	// TRLE - safety check
	if (!item)
		return;

	OBJECT_INFO* obj;
	int16_t* tmp;

	obj = &objects[item->object_number];

	for (int32_t i = 0; i < obj->nmeshes; i++) {
		// Changed this to only use single index offsets.
		// Seems to be more compatible with TRLE, but may
		// require more extensive testing.
		tmp = meshes[obj->mesh_index + i];
		meshes[obj->mesh_index + i] = meshes[objects[T4PlusGetMeshSwap2SlotID()].mesh_index + i];
		meshes[objects[T4PlusGetMeshSwap2SlotID()].mesh_index + i] = tmp;
	}
}

void swap_meshes_with_meshswap3(ITEM_INFO* item) {
	// TRLE
	if (!item)
		return;

	OBJECT_INFO* obj;
	int16_t* tmp;

	obj = &objects[item->object_number];

	for (int32_t i = 0; i < obj->nmeshes; i++) {
		tmp = meshes[obj->mesh_index + i * 2];
		meshes[obj->mesh_index + i] = meshes[objects[T4PlusGetMeshSwap3SlotID()].mesh_index + i * 2];

		if (item == lara_item)
			lara.mesh_ptrs[i] = meshes[objects[T4PlusGetMeshSwap3SlotID()].mesh_index + i * 2];

		meshes[objects[T4PlusGetMeshSwap3SlotID()].mesh_index + i * 2] = tmp;
	}
}

void invisibility_on(ITEM_INFO* item) {
	// TRLE
	if (!item)
		return;

	item->status = ITEM_INVISIBLE;
}

void invisibility_off(ITEM_INFO* item) {
	if (game_mod_config.global_info.tomo_enable_weather_flipeffect) {
		// effects.bin +0x477C: the timer's low byte is the new weather (1 rain,
		// 2 snow, 3 none; anything else is ignored), and `flipeffect = -1` - the
		// routine runs ONCE. Until log 784 it was left running here, so every
		// later trigger with a timer of 1..3 changed the weather.
		T4PlusTomoWeatherSet(TriggerTimer & 0xFF);
		flipeffect = -1;
	} else {
		// TRLE
		if (!item)
			return;

		item->status = ITEM_ACTIVE;
	}
}

void reset_hair(ITEM_INFO* item) {
	InitialiseHair();
}

void ClearScarabsPatch(ITEM_INFO* item) {
	ClearScarabs();
}

void MeshSwapToPour(ITEM_INFO* item) {
	lara.mesh_ptrs[LM_LHAND] = meshes[objects[item->item_flags[2]].mesh_index + LM_LHAND * 2];
}

void MeshSwapFromPour(ITEM_INFO* item) {
	lara.mesh_ptrs[LM_LHAND] = meshes[objects[T4PlusGetLaraSkinSlotID()].mesh_index + LM_LHAND * 2];
}

void void_effect(ITEM_INFO* item) {
	if (flipeffect >= FIRST_FURR_FLIPEFFECT) {
		furr_execute_furr_flipeffect(flipeffect);
	}
}

void WaterFall(int16_t item_number) {
	ITEM_INFO* item;
	int32_t dx, dy, dz;

	item = &items[item_number];

	// FLEP 0x436FAA: the mist runs only while its item is triggered.
	if (NGFlepExePatches()->waterfall_mist_needs_trigger && !TriggerActive(item))
		return;
	dx = item->pos.x_pos - lara_item->pos.x_pos;
	dy = item->pos.y_pos - lara_item->pos.y_pos;
	dz = item->pos.z_pos - lara_item->pos.z_pos;

	if (dx >= -0x4000 && dx <= 0x4000 && dz >= -0x4000 && dz <= 0x4000 && dy >= -0x4000 && dy <= 0x4000) {
		// TRNG's patch 0x10D (0x43700E): an OCB other than 0 is TRNG's mist emitter,
		// which leaves the stock mist and its sound out (log 1062).
		if (NGMistEmitterByOcb(item))
			return;

		if (!(wibble & 0xC)) {
			dx = (136 * phd_sin(item->pos.y_rot)) >> 12;
			dz = (136 * phd_cos(item->pos.y_rot)) >> 12;
			TriggerWaterfallMist(item->pos.x_pos + dx, item->pos.y_pos, item->pos.z_pos + dz, item->pos.y_rot >> 4);
		}

		SoundEffect(SFX_WATERFALL_LOOP, &item->pos, 0);
	}
}

void WadeSplash(ITEM_INFO* item, int32_t water, int32_t depth) {
	int16_t* bounds;
	int16_t room_number;

	room_number = item->room_number;
	GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);

	if (!(room[room_number].flags & ROOM_UNDERWATER))
		return;

	bounds = GetBestFrame(item);

	if (item->pos.y_pos + bounds[2] > water || item->pos.y_pos + bounds[3] < water)
		return;

	if (item->fallspeed > 0 && depth < 474 && !SplashCount) {
		splash_setup.x = item->pos.x_pos;
		splash_setup.y = water;
		splash_setup.z = item->pos.z_pos;
		splash_setup.InnerRad = 16;
		splash_setup.InnerSize = 12;
		splash_setup.InnerRadVel = 160;
		splash_setup.InnerYVel = -72 * item->fallspeed;
		splash_setup.pad1 = 24;
		splash_setup.MiddleRad = 24;
		splash_setup.MiddleSize = 224;
		splash_setup.MiddleRadVel = -36 * item->fallspeed;
		splash_setup.MiddleYVel = 32;
		splash_setup.pad2 = 32;
		splash_setup.OuterRad = 272;
		SetupSplash(&splash_setup);
		SplashCount = 16;
	} else if (!(wibble & 0xF) && (!(GetRandomControl() & 0xF) || item->current_anim_state != AS_STOP)) {
		if (item->current_anim_state == AS_STOP)
			SetupRipple(item->pos.x_pos, water, item->pos.z_pos, (GetRandomControl() & 0xF) + 112, 16);
		else
			SetupRipple(item->pos.x_pos, water, item->pos.z_pos, (GetRandomControl() & 0xF) + 112, 18);
	}
}

void Splash(ITEM_INFO* item) {
	int16_t room_number;

	room_number = item->room_number;
	GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);

	if (room[room_number].flags & ROOM_UNDERWATER) {
		splash_setup.x = item->pos.x_pos;
		splash_setup.y = GetWaterHeight(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, room_number);
		splash_setup.z = item->pos.z_pos;
		splash_setup.InnerRad = 32;
		splash_setup.InnerSize = 8;
		splash_setup.InnerRadVel = 320;
		splash_setup.InnerYVel = -40 * item->fallspeed;
		splash_setup.pad1 = 48;
		splash_setup.MiddleRad = 32;
		splash_setup.MiddleSize = 480;
		splash_setup.MiddleRadVel = -20 * item->fallspeed;
		splash_setup.MiddleYVel = 32;
		splash_setup.pad2 = 128;
		splash_setup.OuterRad = 544;
		SetupSplash(&splash_setup);
	}
}

int16_t DoBloodSplat(int32_t x, int32_t y, int32_t z, int16_t speed, int16_t ang, int16_t room_number) {
	if (room[room_number].flags & ROOM_UNDERWATER)
		TriggerUnderwaterBlood(x, y, z, speed);
	else
		TriggerBlood(x, y, z, ang >> 4, speed);

	return -1;
}

void DoLotsOfBlood(int32_t x, int32_t y, int32_t z, int16_t speed, int16_t ang, int16_t room_number, int32_t num) {
	int32_t bx, by, bz;

	for (; num > 0; num--) {
		bx = x - (GetRandomControl() << 9) / 0x8000 + CLICK_SIZE;
		by = y - (GetRandomControl() << 9) / 0x8000 + CLICK_SIZE;
		bz = z - (GetRandomControl() << 9) / 0x8000 + CLICK_SIZE;
		DoBloodSplat(bx, by, bz, speed, ang, room_number);
	}
}

void Richochet(GAME_VECTOR* pos) {
	TriggerRicochetSpark(pos, mGetAngle(pos->z, pos->x, lara_item->pos.z_pos, lara_item->pos.x_pos) >> 4, NGFlepExePatches()->ricochet_sparks_effect, 0);   // 3 (0x436BB8, log 784)
	SoundEffect(SFX_LARA_RICOCHET, (PHD_3DPOS*)pos, SFX_DEFAULT);
}

void SoundEffects() {
	OBJECT_VECTOR* sfx;

	for (int32_t i = 0; i < number_sound_effects; i++) {
		sfx = &sound_effects[i];

		if (flip_status) {
			if (sfx->flags & 0x40)
				SoundEffect(sfx->data, (PHD_3DPOS*)sfx, 0);
		} else if (sfx->flags & 0x80)
			SoundEffect(sfx->data, (PHD_3DPOS*)sfx, 0);
	}

	if (NGIsUsingNGNewTriggers()) {
		NGProcessConditions();
	} else {
		if (flipeffect != -1) {
			// Defense in depth: never index past the routine table (wild
			// call). Covers corrupt savegames and bogus trigger data.
			if (flipeffect >= FIRST_FURR_FLIPEFFECT && flipeffect < LAST_FURR_FLIPEFFECT) {
				furr_run_triggered(flipeffect);   // a TREP game's own (log 1299: up to 1070, and T4Larson's rules)
			} else if (flipeffect >= 0 && flipeffect < num_effect_routines) {
				effect_routines[flipeffect](0);
			} else {
				Log(0, "SoundEffects: flipeffect %d out of range, resetting!", flipeffect);
				flipeffect = -1;
			}
		}
	}

	SOUND_EndScene();   // the exe's SoundEffects ends with `jmp SOUND_EndScene` (0x436B87)
}

int32_t ItemNearLara(PHD_3DPOS* pos, int32_t rad) {
	int16_t* bounds;
	int32_t dx, dy, dz;

	dx = pos->x_pos - lara_item->pos.x_pos;
	dy = pos->y_pos - lara_item->pos.y_pos;
	dz = pos->z_pos - lara_item->pos.z_pos;

	if (dx >= -rad && dx <= rad && dz >= -rad && dz <= rad && dy >= -COLLISION_RANGE && dy <= COLLISION_RANGE && SQUARE(dx) + SQUARE(dz) <= SQUARE(rad)) {
		bounds = GetBoundsAccurate(lara_item);

		if (dy >= bounds[2] && dy <= bounds[3] + 100)
			return 1;
	}

	return 0;
}

// TRLE

// TREP's cold breath (0x44918F -> 0xC485BF, log 795): gun-smoke puffs from the
// head. Standing, surface-treading, crouching and on all fours (animations 103,
// 110, 222, 263) one puff a frame from frame 30 / 21 / 32 / 28 on; otherwise a
// counter runs by 1 + |animation speed| / 16 a frame, wraps at 0x70, and two
// puffs a frame come while it is 0x50 or more and Lara is alive.
static void TrepBreathPuff() {
	PHD_VECTOR p = { 0, -2, 80 };
	GetLaraJointPos(&p, LMX_HEAD);
	TriggerGunSmoke(p.x, p.y, p.z, 0, 0, 0, 0, 1, 16);
}

static void TrepLaraBreath() {
	static int32_t counter;

	if (lara.water_status == 1 || !T4PlusDoesRoomCauseColdBreath(&room[lara_item->room_number]))
		return;

	const ANIM_STRUCT *anim = &anims[lara_item->anim_number];
	int32_t frame = lara_item->frame_number - anim->jump_frame_num, from;

	switch (lara_item->anim_number) {
	case 103: from = 30; break;
	case 110: from = 21; break;
	case 222: from = 32; break;
	case 263: from = 28; break;
	default: {
		int32_t speed = (int16_t)(anim->velocity >> 16);
		counter += 1 + (abs(speed) >> 4);
		if (counter >= 0x70)
			counter = 0;
		if (counter >= 0x50 && lara_item->hit_points > 0) {
			TrepBreathPuff();
			TrepBreathPuff();
		}
		return;
	}
	}

	if (frame >= from)
		TrepBreathPuff();
}

void LaraBreath(ITEM_INFO* item) {
	PHD_VECTOR p;
	PHD_VECTOR v;

	if (NGFlepExePatches()->trep_cold_breath) {
		TrepLaraBreath();
		return;
	}

	if (lara.water_status == 1 || lara_item->hit_points < 0 || !(T4PlusDoesRoomCauseColdBreath(&room[lara_item->room_number])))
		return;

	if (lara_item->current_anim_state == AS_STOP) {
		if (lara_item->frame_number < anims[LARA_ANIM_BREATH].frame_base + 30)
			return;
	} else if (lara_item->current_anim_state == AS_SURFSWIM) {
		if (lara_item->frame_number < anims[LARA_ANIM_SURF].frame_base + 21)
			return;
	} else if (lara_item->current_anim_state == AS_DUCK) {
		if (lara_item->frame_number < anims[LARA_ANIM_DUCKBREATHE].frame_base + 32)
			return;
	} else if (lara_item->current_anim_state == AS_ALL4S) {
		if (lara_item->frame_number < anims[LARA_ANIM_ALL4S].frame_base + 28)
			return;
	} else if (wibble < 80 || wibble > 192)
		return;

	p.x = 0;
	p.y = -4;
	p.z = 64;
	GetLaraJointPos(&p, LMX_HEAD);

	v.x = (GetRandomControl() & 7) - 4;
	v.y = (GetRandomControl() & 7) - 8;
	v.z = (GetRandomControl() & 0x7F) + 64;
	GetLaraJointPos(&v, LMX_HEAD);

	TriggerBreath(p.x, p.y, p.z, v.x - p.x, v.y - p.y, v.z - p.z);
}
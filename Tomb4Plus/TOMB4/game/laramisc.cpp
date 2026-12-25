#include "../tomb4/pch.h"
#include "laramisc.h"
#include "objects.h"
#include "laraswim.h"
#include "lara_states.h"
#include "control.h"
#include "collide.h"
#include "sound.h"
#include "effects.h"
#include "rope.h"
#include "../specific/audio.h"
#include "lara.h"
#include "trng/trng_akyvmix.h"
#include "trng/trng_chocolatefanflaresfx.h"
#include "trng/trng_cutscene_actor.h"
#include "larasurf.h"
#include "../specific/3dmath.h"
#include "spotcam.h"
#include "camera.h"
#include "newinv.h"
#include "../specific/dxshell.h"
#include "../specific/input.h"
#include "savegame.h"
#include "gameflow.h"
#include "../specific/file.h"
#include "../tomb4/tomb4.h"
#include "../specific/dxsound.h"

#include "trng/trng.h"
#include "trng/trng_flipeffect.h"
#include "trng/trng_flep_patches.h"
#include "trng/trng_flep_triggers.h"
#include "trng/trng_script_parser.h"
#include "trep/furr.h"
#include "../tomb4/mod_config.h"
#include "../tomb4/tomb4plus/t4plus_objects.h"
#include "../tomb4/tomb4plus/t4plus_environment.h"

COLL_INFO mycoll;

static COLL_INFO* lara_coll = &mycoll;

void LaraCheatyBits() {
	// T4P_DEBUG_GIVE_TESTGEAR forces the "give all weapons/ammo/lasersight" cheat
	// without cheats enabled or the STUF key combo held - used to populate the
	// inventory (crossbow/revolver/grenade + all ammo + lasersight) for headless
	// combine / choose-ammo testing of the ClassicInventory ring.
	bool force_gear = T4P_GETENV("T4P_DEBUG_GIVE_TESTGEAR") != nullptr;
	if (!tomb4.cheats && !force_gear)
		return;

#ifdef DEBUG
	if (force_gear || keymap[convert_tomb_keycode_to_sdl_scancode(T4P_KEY_F1)])
#else
	if (
	    force_gear || (
	    keymap[convert_tomb_keycode_to_sdl_scancode(T4P_KEY_S)] &&
	    keymap[convert_tomb_keycode_to_sdl_scancode(T4P_KEY_T)] &&
	    keymap[convert_tomb_keycode_to_sdl_scancode(T4P_KEY_U)] &&
	    keymap[convert_tomb_keycode_to_sdl_scancode(T4P_KEY_F)]))
#endif
	{
		lara.num_large_medipack = -1;
		lara.num_small_medipack = -1;
		lara.num_revolver_ammo = -1;
		lara.num_uzi_ammo = -1;
		lara.num_crossbow_ammo1 = -1;
		lara.num_crossbow_ammo2 = -1;
		lara.num_crossbow_ammo3 = -1;
		lara.num_grenade_ammo1 = -1;
		lara.num_grenade_ammo2 = -1;
		lara.num_grenade_ammo3 = -1;
		lara.num_flares = -1;
		lara.num_shotgun_ammo1 = -1;
		lara.num_shotgun_ammo2 = -1;
		savegame.HaveBikeBooster = 1;

		if (objects[LASERSIGHT_ITEM].loaded)
			lara.lasersight = 1;

		if (!(gfLevelFlags & GF_YOUNGLARA)) {
			lara.pistols_type_carried |= W_PRESENT;
			lara.uzis_type_carried |= W_PRESENT;
			lara.shotgun_type_carried |= W_PRESENT;
			lara.crossbow_type_carried |= W_PRESENT;
			lara.grenade_type_carried |= W_PRESENT;
			lara.sixshooter_type_carried |= W_PRESENT;
		}

		dels_give_lara_items_cheat();
		lara_item->hit_points = DEFAULT_LARA_MAX_HEALTH;
	}

#ifdef DEBUG
	if (keymap[convert_tomb_keycode_to_sdl_scancode(T4P_KEY_F2)])
#else
	if (
	    keymap[convert_tomb_keycode_to_sdl_scancode(T4P_KEY_D)] &&
	    keymap[convert_tomb_keycode_to_sdl_scancode(T4P_KEY_O)] &&
	    keymap[convert_tomb_keycode_to_sdl_scancode(T4P_KEY_Z)] &&
	    keymap[convert_tomb_keycode_to_sdl_scancode(T4P_KEY_Y)])
#endif
	{
		if (lara.vehicle != NO_ITEM)
			return;

		// AkyVMix01 flipeffect 519 lets a level disable the flycheat. A run
		// already in flycheat keeps flying (the plugin's own notes say so);
		// this only blocks STARTING it.
		if (!NGAkyVMix01IsFlyCheatEnabled() && lara.water_status != LW_FLYCHEAT)
			return;

		lara_item->pos.y_pos -= HALF_CLICK_SIZE;

		if (lara.water_status != LW_FLYCHEAT) {
			lara.water_status = LW_FLYCHEAT;
			lara_item->frame_number = anims[LARA_ANIM_SWIMCHEAT].frame_base;
			lara_item->anim_number = LARA_ANIM_SWIMCHEAT;
			lara_item->current_anim_state = AS_SWIM;
			lara_item->goal_anim_state = AS_SWIM;
			lara_item->gravity_status = 0;
			lara_item->pos.x_rot = 0;
			lara.air = NGFlepExePatches()->lara_air_max;
			lara.death_count = 0;
			lara.torso_y_rot = 0;
			lara.torso_x_rot = 0;
			lara.head_y_rot = 0;
			lara.head_x_rot = 0;
		}
	}

#ifdef DEBUG
	if (keymap[convert_tomb_keycode_to_sdl_scancode(T4P_KEY_F3)])
#else
	if (
	    keymap[convert_tomb_keycode_to_sdl_scancode(T4P_KEY_M)] &&
	    keymap[convert_tomb_keycode_to_sdl_scancode(T4P_KEY_O)] &&
	    keymap[convert_tomb_keycode_to_sdl_scancode(T4P_KEY_V)] &&
	    keymap[convert_tomb_keycode_to_sdl_scancode(T4P_KEY_E)])
#endif
	{
		if (gfCurrentLevel == 2 || gfCurrentLevel == 6 || gfCurrentLevel == 13 || gfCurrentLevel == 21 || gfCurrentLevel == 27)
			skipped_level = 1;

		gfRequiredStartPos = 0;
		gfLevelComplete = gfCurrentLevel + 1;
	}

#ifdef DEBUG
	if (keymap[convert_tomb_keycode_to_sdl_scancode(T4P_KEY_F7)])
#else
	if (
	    keymap[convert_tomb_keycode_to_sdl_scancode(T4P_KEY_F)] &&
	    keymap[convert_tomb_keycode_to_sdl_scancode(T4P_KEY_R)] &&
	    keymap[convert_tomb_keycode_to_sdl_scancode(T4P_KEY_E)] &&
	    keymap[convert_tomb_keycode_to_sdl_scancode(T4P_KEY_Z)])
#endif
	{
		if (!freeze_camera_button_pressed) {
			camera_frozen = !camera_frozen;
		}
		freeze_camera_button_pressed = true;
	} else {
		freeze_camera_button_pressed = false;
	}
}

void LaraCheat(ITEM_INFO* item, COLL_INFO* coll) {
	lara_item->hit_points = DEFAULT_LARA_MAX_HEALTH;
	LaraUnderWater(item, coll);

	if (input & IN_WALK && !(input & IN_LOOK)) {
		lara.water_status = LW_ABOVE_WATER;
		item->frame_number = anims[LARA_ANIM_STOP].frame_base;
		item->anim_number = LARA_ANIM_STOP;
		item->pos.z_rot = 0;
		item->pos.x_rot = 0;
		lara.torso_y_rot = 0;
		lara.torso_x_rot = 0;
		lara.head_y_rot = 0;
		lara.head_x_rot = 0;
		lara.gun_status = 0;
		LaraInitialiseMeshes();
		lara.mesh_effects = 0;
	}
}

void InitialiseLaraLoad(int16_t item_number) {
	lara.item_number = item_number;
	lara_item = &items[item_number];
}

void InitialiseLaraAnims(ITEM_INFO* item) {
	if (room[item->room_number].flags & ROOM_UNDERWATER) {
		item->anim_number = LARA_ANIM_TREAD;
		item->frame_number = anims[LARA_ANIM_TREAD].frame_base;
		item->current_anim_state = AS_TREAD;
		item->goal_anim_state = AS_TREAD;
		lara.water_status = LW_UNDERWATER;
		item->fallspeed = 0;
	} else {
		item->anim_number = LARA_ANIM_STOP;
		item->frame_number = anims[LARA_ANIM_STOP].frame_base;
		item->current_anim_state = AS_STOP;
		item->goal_anim_state = AS_STOP;
		lara.water_status = LW_ABOVE_WATER;
	}
}

void LaraInitialiseMeshes() {
	for (int32_t i = 0; i < LARA_MESH_PTR_COUNT; i++) {
		meshes[objects[T4PlusGetLaraSlotID()].mesh_index + i * 2] = meshes[objects[T4PlusGetLaraSkinSlotID()].mesh_index + i * 2];
		lara.mesh_ptrs[i] = meshes[objects[T4PlusGetLaraSlotID()].mesh_index + i * 2];
	}

	if (lara.gun_type == WEAPON_GRENADE)
		lara.back_gun = GRENADE_GUN_ANIM;
	else if (lara.shotgun_type_carried)
		lara.back_gun = SHOTGUN_ANIM;
	else if (lara.grenade_type_carried)
		lara.back_gun = GRENADE_GUN_ANIM;

	lara.gun_status = LG_NO_ARMS;
	lara.left_arm.frame_number = 0;
	lara.right_arm.frame_number = 0;
	lara.target = 0;
	lara.right_arm.lock = 0;
	lara.left_arm.lock = 0;
}

void AnimateLara(ITEM_INFO* item) {
	ANIM_STRUCT* anim;
	int16_t* cmd;
	int32_t speed;
	uint16_t type;

	item->frame_number++;
	anim = &anims[item->anim_number];

	if (anim->number_changes > 0) {
		if (GetChange(item, anim)) {
			anim = &anims[item->anim_number];
			item->current_anim_state = anim->current_anim_state;
		}
	}

	if (item->frame_number > anim->frame_end) {
		if (anim->number_commands > 0) {
			cmd = &commands[anim->command_index];

			for (int32_t i = anim->number_commands; i > 0; i--) {
				switch (*cmd++) {
					case ACMD_SETPOS:
						if (NGAnimCommandIsTrigger(cmd)) {   // TRNG
							cmd += 3;
							break;
						}

						TranslateItem(item, cmd[0], cmd[1], cmd[2]);
						UpdateLaraRoom(item, -(LARA_STANDARD_HEIGHT / 2));
						cmd += 3;
						break;

					// TRNG feature - make Lara respect the kill command
					case ACMD_KILL:
						break;

					case ACMD_JUMPVEL:
						item->fallspeed = cmd[0];
						item->speed = cmd[1];
						item->gravity_status = 1;

						if (lara.calc_fallspeed) {
							item->fallspeed = lara.calc_fallspeed;
							lara.calc_fallspeed = 0;
						}

						cmd += 2;
						break;

					case ACMD_FREEHANDS:

						// FLEP 0x4307D4: not while heading back into a crawl (crawl pickup).
						if (lara.gun_status != LG_FLARE &&
						        !(item->goal_anim_state == AS_ALL4S && NGFlepExePatches()->freehands_keep_in_crawl)) {
							// Guns out: put away at once (log 1183, effects.cpp).
							LaraHolsterDrawnWeaponsAtOnce("animation command FREEHANDS");
							lara.gun_status = LG_NO_ARMS;
						}

						break;

					case ACMD_PLAYSFX:
					case ACMD_FLIPEFFECT:
						cmd += 2;
						break;
				}
			}
		}

		item->anim_number = anim->jump_anim_num;
		item->frame_number = anim->jump_frame_num;
		NGFitLinkedFrame(item);   // flipeffect 393 (log 1241)
		anim = &anims[item->anim_number];
		item->current_anim_state = anim->current_anim_state;
	}

	if (anim->number_commands > 0) {
		cmd = &commands[anim->command_index];

		for (int32_t i = anim->number_commands; i > 0; i--) {
			switch (*cmd++) {
				case ACMD_SETPOS: {
					if (NGAnimCommandIsTrigger(cmd)) {   // TRNG
						const uint32_t swaps = NGAnimSwapSerial();
						NGRunAnimCommandTrigger(item, cmd, item->frame_number - anim->frame_base);
						if (swaps != NGAnimSwapSerial())   // it exchanged animations (log 1241): the item went with its own
							anim = &anims[item->anim_number];
					}

					cmd += 3;
					break;
				}

				// TRNG feature - make Lara respect the kill command
				case ACMD_KILL:
					break;

				case ACMD_JUMPVEL:
					cmd += 2;
					break;

				case ACMD_PLAYSFX:

					if (item->frame_number == cmd[0]) {
						type = cmd[1] & 0xC000;

						// Customize=CUST_DISABLE_MISSING_SOUNDS: no sound 62 from the pickup animation (log 802).
						const bool missing_pickup_sound = NGDisableMissingSounds() && (cmd[1] & 0x3FFF) == 62 && item->anim_number == 135;

						// Swamp. TRNG's patch 0x23 drops exactly two samples, 18 and
						// 33 (the wade and the water foot step), whatever their
						// land / water type, while Lara's FOOT is in a swamp room
						// (NGLaraFeetInQuicksand) - and leaves every other
						// sound alone. Upstream dropped every water-only sound
						// while her ROOM was swamp; a non-TRNG game keeps that
						// (log 835).
						const int32_t sfx_id = cmd[1] & 0x3FFF;
						const bool swamp_mute = ng_script_is_trng ? ((sfx_id == 18 || sfx_id == 33) && NGLaraFeetInQuicksand())
						                                          : (type == SFX_WATERONLY && T4PlusIsRoomSwamp(&room[item->room_number]));

						if (!missing_pickup_sound && !swamp_mute &&
						        (type == SFX_LANDANDWATER || (type == SFX_LANDONLY && (lara.water_surface_dist >= 0 || lara.water_surface_dist == NO_HEIGHT)) ||
						        (type == SFX_WATERONLY && lara.water_surface_dist < 0 && lara.water_surface_dist != NO_HEIGHT)))
							SoundEffect(cmd[1] & 0x3FFF, &item->pos, SFX_ALWAYS);
					}

					cmd += 2;
					break;

				case ACMD_FLIPEFFECT:

					if (item->frame_number == *cmd) {
						FXType = cmd[1] & 0xC000;
						// A FURR game (TREP; AoD Redux, Himalayan Mysteries) runs the
						// routine of the COMMAND's number here (exe 0x4308DC /
						// 0x449563 -> table 0xC12F44); void_effect would run the
						// trigger's running effect instead (log 785).
						if (!ng_script_is_trng && (cmd[1] & 0x3FFF) >= FIRST_FURR_FLIPEFFECT && (cmd[1] & 0x3FFF) < LAST_FURR_FLIPEFFECT)
							furr_run_from_animation(cmd[1] & 0x3FFF);
						else if ((cmd[1] & 0x3FFF) < num_effect_routines)
							effect_routines[cmd[1] & 0x3FFF](item);
					}

					cmd += 2;
					break;
			}
		}
	}

	NGDebugInjectAnimCommand(item);   // T4P_DEBUG_ANIM_COMMAND (log 1190)

	if (item->gravity_status) {
		// TRNG's patch 0x25 asks for the swamp room alone - no "wading" test
		// (patch 0x24, the branch below, has one). A fall into a swamp is
		// braked from the first frame in the room (log 835).
		if ((ng_script_is_trng || lara.water_status == LW_WADE) && T4PlusIsRoomSwamp(&room[item->room_number])) {
			item->speed -= item->speed >> 3;

			if (abs(item->speed) < 8) {
				item->speed = 0;
				item->gravity_status = 0;
			}

			if (item->fallspeed > 128)
				item->fallspeed >>= 1;

			item->fallspeed -= item->fallspeed >> 2;

			if (item->fallspeed < 4)
				item->fallspeed = 4;
		} else {
			speed = anim->velocity + anim->acceleration * (item->frame_number - anim->frame_base - 1);
			item->speed -= speed >> 16;
			speed += anim->acceleration;
			item->speed += speed >> 16;
			item->fallspeed += item->fallspeed < 128 ? 6 : 1;
		}
		item->pos.y_pos += item->fallspeed;
	} else {
		if (lara.water_status == LW_WADE && T4PlusIsRoomSwamp(&room[item->room_number])) {
			speed = anim->velocity >> 1;

			if (anim->acceleration)
				speed += (anim->acceleration * (item->frame_number - anim->frame_base)) >> 2;
		} else {
			speed = anim->velocity;

			if (anim->acceleration)
				speed += anim->acceleration * (item->frame_number - anim->frame_base);
		}
		item->speed = speed >> 16;
	}

	if (lara.RopePtr != -1)
		AlignLaraToRope(item);

	if (!lara.IsMoving) {
		item->pos.x_pos += item->speed * phd_sin(lara.move_angle) >> W2V_SHIFT;
		item->pos.z_pos += item->speed * phd_cos(lara.move_angle) >> W2V_SHIFT;
	}
}

void LaraControl(int16_t item_number) {
	ITEM_INFO* l;
	int32_t oldx, oldy, oldz;
	int32_t wh, wd, hfw, room_water_state;

	l = lara_item;
	NGFlepElectricControl();   // FlexiblePatcher's electricity on Lara, its hook on the routine's first instruction (log 1311)
	// (TRNG's still-collision frame start moved to ControlPhase's pass head,
	// where the DLL's 0x1007b60c runs - log 969.)

	if (lara.IsMoving && lara.MoveCount++ > 90) {
		lara.IsMoving = 0;
		lara.gun_status = LG_NO_ARMS;
	}

	LaraCheatyBits();

	if (!bDisableLaraControl)
		lara.locationPad = -128;

	oldx = l->pos.x_pos;
	oldy = l->pos.y_pos;
	oldz = l->pos.z_pos;

	if (lara.gun_status == LG_HANDS_BUSY && l->current_anim_state == AS_STOP && l->goal_anim_state == AS_STOP && l->anim_number == LARA_ANIM_BREATH && !l->gravity_status)
		lara.gun_status = LG_NO_ARMS;

	if (l->current_anim_state != AS_DASH && DashTimer < 120)
		DashTimer++;

	lara.IsDucked = 0;
	room_water_state = room[l->room_number].flags & ROOM_UNDERWATER;
	if (T4PlusIsRoomSwamp(&room[l->room_number]))
		room_water_state |= ROOM_SWAMP;

	wd = GetWaterDepth(l->pos.x_pos, l->pos.y_pos, l->pos.z_pos, l->room_number);
	wh = GetWaterHeight(l->pos.x_pos, l->pos.y_pos, l->pos.z_pos, l->room_number);

	if (wh != NO_HEIGHT)
		hfw = l->pos.y_pos - wh;
	else
		hfw = NO_HEIGHT;

	lara.water_surface_dist = -hfw;

	// T4P_DEBUG_WATER_STATUS - the whole LaraControl water decision in one
	// line: the room's water flags, GetWaterDepth/GetWaterHeight, the derived
	// height-from-water, and the floor under Lara. "Why is she swimming in
	// shallow water?" is answered by comparing hfw against the 265 / CLICK /
	// 474 / 730 thresholds right here.
	if (T4P_GETENV("T4P_DEBUG_WATER_STATUS")) {
		int16_t dbg_room = l->room_number;
		FLOOR_INFO *dbg_floor = GetFloor(l->pos.x_pos, l->pos.y_pos, l->pos.z_pos, &dbg_room);
		int32_t dbg_h = GetHeight(dbg_floor, l->pos.x_pos, l->pos.y_pos, l->pos.z_pos);
		int32_t dbg_c = GetCeiling(dbg_floor, l->pos.x_pos, l->pos.y_pos, l->pos.z_pos);
		// flip_stats says whether a flipmap is currently ON, and that decides
		// WHICH room's data `room[n]` actually holds - after FlipMap() the two
		// rooms have swapped in place and `flipped_room` is -1 on both, so this
		// is the only way to tell the original room from its alternate.
		char dbg_flips[64]; int32_t dbg_used = 0; dbg_flips[0] = 0;
		for (int32_t fi = 0; fi < MAX_FLIPMAPS; fi++) {
			if (flip_stats[fi] && dbg_used < (int32_t)sizeof(dbg_flips) - 8)
				dbg_used += snprintf(dbg_flips + dbg_used, sizeof(dbg_flips) - dbg_used, " %d", fi);
		}
		fprintf(stderr, "WATERSTATUS: gc=%u status=%d room=%d room_flags=%#x water_state=%#x "
		        "wd=%d wh=%d hfw=%d lara_y=%d floor=%d ceiling=%d anim=%d state=%d flips_on:%s\n",
		        (uint32_t)GlobalCounter, (int32_t)lara.water_status, (int32_t)l->room_number,
		        (uint32_t)room[l->room_number].flags, (uint32_t)room_water_state,
		        wd, wh, hfw, l->pos.y_pos, dbg_h, dbg_c,
		        l->anim_number, l->current_anim_state, dbg_flips[0] ? dbg_flips : " none");
		fflush(stderr);
	}

	if (lara.vehicle == NO_ITEM) {
		WadeSplash(l, wh, wd);

		switch (lara.water_status) {
			case LW_ABOVE_WATER:

				// The exe compares with one click (0x42FF44 `cmp edi,100h; jl`,
				// stock and TRNG's patch 0x84 alike); upstream had 265 (log 835).
				if (hfw != NO_HEIGHT && hfw >= CLICK_SIZE) {
					if (wd <= 474 || room_water_state & ROOM_SWAMP) {
						if (hfw > CLICK_SIZE) {
							lara.water_status = LW_WADE;

							if (!l->gravity_status)
								l->goal_anim_state = AS_STOP;
							else if (room_water_state & ROOM_SWAMP) {
								if (lara_item->current_anim_state == AS_SWANDIVE || lara_item->current_anim_state == AS_FASTDIVE)
									lara_item->pos.y_pos = wh + 1000;

								lara_item->anim_number = LARA_ANIM_WADE;
								lara_item->frame_number = anims[LARA_ANIM_WADE].frame_base;
								lara_item->current_anim_state = AS_WADE;
								lara_item->goal_anim_state = AS_WADE;
							}
						}

						// TRNG's patch 0x85 leaves the switch from every exit of
						// the wade entry; tomb4 fell into the wade case (log 835).
						if (ng_script_is_trng)
							break;
					} else if (room_water_state) {
						lara.air = NGFlepExePatches()->lara_air_max;
						lara.water_status = LW_UNDERWATER;
						l->gravity_status = 0;
						l->pos.y_pos += 100;
						UpdateLaraRoom(l, 0);
						StopSoundEffect(SFX_LARA_FALL);

						if (l->current_anim_state == AS_SWANDIVE) {
							l->pos.x_rot = -DEGREES_TO_ROTATION(45);
							l->goal_anim_state = AS_DIVE;
							AnimateLara(l);
							l->fallspeed *= 2;
						} else if (l->current_anim_state == AS_FASTDIVE) {
							l->pos.x_rot = -DEGREES_TO_ROTATION(85);
							l->goal_anim_state = AS_DIVE;
							AnimateLara(l);
							l->fallspeed *= 2;
						} else {
							l->pos.x_rot = -DEGREES_TO_ROTATION(45);
							l->anim_number = 112;
							l->frame_number = anims[112].frame_base;
							l->current_anim_state = AS_DIVE;
							l->goal_anim_state = AS_SWIM;
							l->fallspeed = 3 * l->fallspeed / 2;
						}

						lara.torso_x_rot = 0;
						lara.torso_y_rot = 0;
						lara.head_x_rot = 0;
						lara.head_y_rot = 0;
						Splash(l);
					}
					else if (ng_script_is_trng) {
						// TRNG's patch 0x84: deep, and the room is neither water
						// nor swamp -> out. tomb4 fell into the wade case, which
						// could put her on the "surface" of an air room.
						break;
					}
				} else
					break;
				// OG bug, needed for certain custom levels.
				if (get_game_mod_level_misc_info(gfCurrentLevel)->fix_vertical_water_warp) {
					break;
				}
				[[fallthrough]];
			case LW_WADE:
				camera.target_elevation = -DEGREES_TO_ROTATION(22);

				// The exe leaves wading only BELOW one click (0x43007F `cmp
				// edi,100h; jge`); FLEP's "Fix hysteresis in one click deep
				// water" makes it `jg`, i.e. at exactly one click too (log 739).
				if (NGFlepExePatches()->wade_exit_at_one_click ? hfw <= CLICK_SIZE : hfw < CLICK_SIZE) {
					lara.water_status = LW_ABOVE_WATER;

					if (l->current_anim_state == AS_WADE)
						l->goal_anim_state = AS_RUN;
				} else if (hfw > 730 && !(room_water_state & ROOM_SWAMP)) {
					lara.water_status = LW_SURFACE;
					l->pos.y_pos += 1 - hfw;

					switch (l->current_anim_state) {
						case AS_BACK:
							l->anim_number = 140;
							l->frame_number = anims[140].frame_base;
							l->current_anim_state = AS_SURFBACK;
							l->goal_anim_state = AS_SURFBACK;
							break;

						case AS_STEPRIGHT:
							l->anim_number = 144;
							l->frame_number = anims[144].frame_base;
							l->current_anim_state = AS_SURFRIGHT;
							l->goal_anim_state = AS_SURFRIGHT;
							break;

						case AS_STEPLEFT:
							l->anim_number = 143;
							l->frame_number = anims[143].frame_base;
							l->current_anim_state = AS_SURFLEFT;
							l->goal_anim_state = AS_SURFLEFT;
							break;

						default:
							l->anim_number = 116;
							l->frame_number = anims[116].frame_base;
							l->current_anim_state = AS_SURFSWIM;
							l->goal_anim_state = AS_SURFSWIM;
							break;
					}

					l->gravity_status = 0;
					l->fallspeed = 0;
					lara.dive_count = 0;
					l->pos.x_rot = 0;
					l->pos.z_rot = 0;
					lara.torso_x_rot = 0;
					lara.torso_y_rot = 0;
					lara.head_x_rot = 0;
					lara.head_y_rot = 0;

					// TRNG's patch 0x89 (exe 0x430189): Lara's room is swamp by
					// now - only after the dive above moved her this frame - so
					// she is not on a surface (log 835).
					if (ng_script_is_trng && T4PlusIsRoomSwamp(&room[l->room_number]))
						lara.water_status = LW_ABOVE_WATER;

					UpdateLaraRoom(l, 0);
				}

				break;

			case LW_UNDERWATER:

				if (!room_water_state) {
					if (wd != NO_HEIGHT && abs(hfw) < CLICK_SIZE) {
						lara.water_status = LW_SURFACE;
						l->pos.y_pos += 1 - hfw;   // 0x43028F (log 1055)
						l->anim_number = 114;
						l->frame_number = anims[114].frame_base;
						l->current_anim_state = AS_SURFTREAD;
						l->goal_anim_state = AS_SURFTREAD;
						l->fallspeed = 0;
						lara.dive_count = 11;
						l->pos.x_rot = 0;
						l->pos.z_rot = 0;
						lara.torso_x_rot = 0;
						lara.torso_y_rot = 0;
						lara.head_x_rot = 0;
						lara.head_y_rot = 0;
						UpdateLaraRoom(l, -(LARA_STANDARD_HEIGHT / 2));
						// FLEP 0x43031A NOPs this call.
						if (!get_game_mod_level_lara_info(gfCurrentLevel)->disable_hardcoded_breath_sound &&
						        !NGFlepExePatches()->no_surfacing_breath)
							SoundEffect(SFX_LARA_BREATH, &l->pos, SFX_ALWAYS);
					} else {
						lara.water_status = LW_ABOVE_WATER;
						l->anim_number = LARA_ANIM_FALLDOWN;
						l->frame_number = anims[LARA_ANIM_FALLDOWN].frame_base;
						l->current_anim_state = AS_FORWARDJUMP;
						l->goal_anim_state = AS_FORWARDJUMP;
						l->speed = l->fallspeed / 4;
						l->gravity_status = 1;
						l->fallspeed = 0;
						l->pos.x_rot = 0;
						l->pos.z_rot = 0;
						lara.torso_x_rot = 0;
						lara.torso_y_rot = 0;
						lara.head_x_rot = 0;
						lara.head_y_rot = 0;
					}
				}

				break;

			case LW_SURFACE:

				if (!room_water_state) {
					if (hfw <= CLICK_SIZE) {
						lara.water_status = LW_ABOVE_WATER;
						l->anim_number = LARA_ANIM_FALLDOWN;
						l->frame_number = anims[LARA_ANIM_FALLDOWN].frame_base;
						l->goal_anim_state = AS_FORWARDJUMP;
						l->current_anim_state = AS_FORWARDJUMP;
						l->speed = l->fallspeed / 4;
						l->gravity_status = 1;
					} else {
						lara.water_status = LW_WADE;
						l->anim_number = LARA_ANIM_BREATH;
						l->frame_number = anims[LARA_ANIM_BREATH].frame_base;
						l->current_anim_state = AS_STOP;
						l->goal_anim_state = AS_WADE;
						AnimateItem(l);
					}

					l->fallspeed = 0;
					l->pos.x_rot = 0;
					l->pos.z_rot = 0;
					lara.torso_x_rot = 0;
					lara.torso_y_rot = 0;
					lara.head_x_rot = 0;
					lara.head_y_rot = 0;
				}

				break;
		}
	}

	S_SetReverbType(room[camera.pos.room_number].ReverbType);

	if (l->hit_points <= 0) {
		l->hit_points = -1;

		if (!lara.death_count) {
			// TRNG (patch 0x6d over 0x4303C8, DLL 0x100d5df4): the music of
			// both channels fades out over the long length (log 940).
			if (S_NGMusicFades())
				S_NGMusicStop(-1);
			else
				S_CDStop();
		}

		// TREP's music winds down like a stopping record (exe 0x4303D6, every
		// frame she is dead; log 837). Nothing in any other game.
		S_TrepMusicDeathSlide();

		lara.death_count++;

		if (l->flags & IFL_INVISIBLE) {
			lara.death_count++;
			return;
		}
	}

	switch (lara.water_status) {
		case LW_ABOVE_WATER:
		case LW_WADE:

			// Drowning in a swamp: deeper than 710 in TRNG (patch 0x22,
			// `ALTEZZA_ACQUA -710 ; era -775` in the SDK header; -710 in every
			// installed DLL build); 775 is Tomb Raider 3's, kept for the rest.
			if (T4PlusIsRoomSwamp(&room[lara_item->room_number]) && lara.water_surface_dist < (ng_script_is_trng ? -710 : -775)) {
				if (lara_item->hit_points >= 0) {
					lara.air -= 6;

					if (lara.air < 0) {
						lara.air = -1;
						lara_item->hit_points -= 10;
					}
				}
			} else if (lara.vehicle == NO_ITEM) {
				lara.air = NGFlepExePatches()->lara_air_max;
			}

			LaraAboveWater(l, lara_coll);
			break;

		case LW_UNDERWATER:

			if (l->hit_points >= 0) {
				// NGLE
				if (!NGLaraHasInfiniteAir() && !(gfLevelFlags & NGFlepExePatches()->lara_air_exempt_level_flag)) {
					lara.air--;

					if (lara.air < 0) {
						lara.air = -1;
						l->hit_points -= NGFlepExePatches()->no_air_drain;   // 5 (0x430450, log 745)
					}
				}
			}

			LaraUnderWater(l, lara_coll);
			break;

		case LW_SURFACE:

			if (l->hit_points >= 0) {
				const NG_FLEP_EXE_PATCHES *flep = NGFlepExePatches();
				lara.air += flep->lara_air_refill;

				if (lara.air > flep->lara_air_max)
					lara.air = flep->lara_air_max;
			}

			LaraSurface(l, lara_coll);
			break;

		case LW_FLYCHEAT:
			LaraCheat(l, lara_coll);
			break;
	}

	savegame.Game.Distance += phd_sqrt(SQUARE(l->pos.x_pos - oldx) + SQUARE(l->pos.y_pos - oldy) + SQUARE(l->pos.z_pos - oldz));

	// Plugin_ChocolateFanFlareSFX's CB_LARA_CONTROL: an add-on hook (see
	// trng_chocolatefanflaresfx.h), so it runs after Lara's own control above,
	// not instead of it. No-op unless the current level declares the plugin.
	NGChocolateFanFlareSFXLaraControl(l);
}

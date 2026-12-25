#include "../../../tomb4/pch.h"
#include "horse.h"
#include "../../objects.h"
#include "../../box.h"
#include "../../effect2.h"
#include "../../../specific/function_stubs.h"
#include "../../../specific/3dmath.h"
#include "../../control.h"
#include "../../items.h"
#include "../../sound.h"
#include "../../sphere.h"
#include "../../effects.h"
#include "../../lara.h"
#include "../../../tomb4/mod_config.h"
#include "../../trep/trep_extras.h"

static BITE_INFO horseman_axe = { 0, 0, 0, 6 };
static BITE_INFO horseman_lfoot = { 0, 0, 0, 14 };
static BITE_INFO horseman_shield = { 0, 0, 0, 10 };
static BITE_INFO horse_lfoot = { 0, 0, 0, 13 };
static BITE_INFO horse_rfoot = { 0, 0, 0, 17 };
static BITE_INFO horse_head = { 0, 0, 0, 19 };

void InitialiseHorseman(int16_t item_number) {
	ITEM_INFO* item;

	item = &items[item_number];
	InitialiseCreature(item_number);
	item->anim_number = objects[HORSEMAN].anim_index + 8;
	item->frame_number = anims[item->anim_number].frame_base;
	item->goal_anim_state = 9;
	item->current_anim_state = 9;
	item->item_flags[0] = -1;
	item->dynamic_light = 0;
}

#pragma warning(push)
#pragma warning(disable : 4551)
void HorsemanControl(int16_t item_number) {
	ITEM_INFO* item;
	ITEM_INFO* item2;
	CREATURE_INFO* horseman;
	AI_INFO info, larainfo;
	PHD_VECTOR v;
	int32_t x, z, c, s, h1, h2;
	int16_t room_number, angle, rot;

	room_number = 0;

	if (CreatureActive(item_number)) {
		item = &items[item_number];

		if (item->item_flags[0] == -1) {
			for (int32_t i = 0; i < level_items; i++) {
				item2 = &items[i];

				if (item2->object_number == HORSE && item->trigger_flags == item2->trigger_flags) {
					item->item_flags[0] = i;
					item2->flags |= IFL_TRIGGERED;
				}
			}

			if (item->item_flags[0] == -1)
				item->item_flags[0] = 0;
		}

		if (item->item_flags[0])
			item2 = &items[item->item_flags[0]];
		else
			item2 = nullptr;

		horseman = (CREATURE_INFO*)item->data;
		angle = 0;

		// T4P_DEBUG_HORSEMAN also traces the whole life of every horseman -
		// every frame its hit points, state or animation changes. "It woke up
		// and then vanished" needs the hit points, not the position: a
		// horseman that reaches its death animation is removed by ACMD_KILL
		// and leaves nothing behind to look at.
		if (T4P_GETENV("T4P_DEBUG_HORSEMAN")) {
			static int16_t last_hp[ITEM_COUNT] = {};
			static int16_t last_state[ITEM_COUNT] = {};
			static int16_t last_anim[ITEM_COUNT] = {};
			static bool primed[ITEM_COUNT] = {};
			if (!primed[item_number] || last_hp[item_number] != item->hit_points ||
			    last_state[item_number] != item->current_anim_state ||
			    last_anim[item_number] != item->anim_number) {
				primed[item_number] = true;
				last_hp[item_number] = item->hit_points;
				last_state[item_number] = item->current_anim_state;
				last_anim[item_number] = item->anim_number;
				fprintf(stderr, "HORSEMAN gc=%u item=%d hp=%d state=%d goal=%d anim=%d (rel %d) pos=(%d,%d,%d) room=%d mounted=%d horse=%d enemy=%d lara_hp=%d\n",
				        (uint32_t)GlobalCounter, (int32_t)item_number, (int32_t)item->hit_points,
				        (int32_t)item->current_anim_state, (int32_t)item->goal_anim_state,
				        (int32_t)item->anim_number, (int32_t)(item->anim_number - objects[HORSEMAN].anim_index),
				        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, (int32_t)item->room_number,
				        (int32_t)item->item_flags[1], (int32_t)item->item_flags[0],
				        horseman && horseman->enemy ? (int32_t)(horseman->enemy - items) : -1,
				        (int32_t)lara_item->hit_points);
				fflush(stderr);
			}
		}

		if (item2) {
			room_number = item->room_number;
			c = 341 * phd_cos(item2->pos.y_rot) >> W2V_SHIFT;
			s = 341 * phd_sin(item2->pos.y_rot) >> W2V_SHIFT;
			x = item2->pos.x_pos + s;
			z = item2->pos.z_pos + c;
			h1 = GetHeight(GetFloor(x, item2->pos.y_pos, z, &room_number), x, item2->pos.y_pos, z);
			x = item2->pos.x_pos - s;
			z = item2->pos.z_pos - c;
			h2 = GetHeight(GetFloor(x, item2->pos.y_pos, z, &room_number), x, item2->pos.y_pos, z);
			rot = (int16_t)phd_atan(682, h2 - h1);
		}

		if (item->hit_points <= 0) {
			item->hit_points = 0;

			if (!item->item_flags[1]) {
				if (item->current_anim_state != 16) {
					item->anim_number = objects[HORSEMAN].anim_index + 21;
					item->frame_number = anims[item->anim_number].frame_base;
					item->current_anim_state = 16;

					if (item->item_flags[0])
						items[item->item_flags[0]].after_death = trep_extras.corpses_stay ? 1 : NGCorpseFadeStartValue();
				}
			} else {
				item->hit_points = 100;
				item->ai_bits = 0;
				item->item_flags[1] = 0;
				horseman->enemy = 0;
				item->anim_number = objects[HORSEMAN].anim_index + 3;
				item->frame_number = anims[item->anim_number].frame_base;
				item->current_anim_state = 8;
				item2->goal_anim_state = 1;
				item->dynamic_light = 1;	//Flag for enemy bar to use the new health. bite me.
			}
		} else {
			if (item->ai_bits)
				GetAITarget(horseman);
			else if (horseman->hurt_by_lara)
				horseman->enemy = lara_item;

			CreatureAIInfo(item, &info);

			if (horseman->enemy == lara_item) {
				larainfo.angle = info.angle;
				larainfo.distance = info.distance;
			} else {
				// Lara, not his target (0x40833F..0x4083A0): these two decide whether her
				// shots reach him. The decomp measured to the target (log 1054).
				z = lara_item->pos.z_pos - item->pos.z_pos;
				x = lara_item->pos.x_pos - item->pos.x_pos;
				larainfo.angle = int16_t(phd_atan(z, x) - item->pos.y_rot);
				larainfo.distance = SQUARE(x) + SQUARE(z);
			}

			if (item->hit_status) {
				item->hit_status = 0;

				// TEMP DEBUG (horseman no-damage repro): every consumed hit with
				// the full damage gate, so "he never takes damage" decomposes
				// into out-of-arc / out-of-range / mounted-wrong-side / shield.
				if (T4P_GETENV("T4P_DEBUG_HORSEMAN")) {
					fprintf(stderr, "HORSEMAN HIT: angle=%d dist=%d state=%d on_horse=%d shield=%d hp=%d\n",
					        (int32_t)larainfo.angle, (int32_t)larainfo.distance,
					        (int32_t)item->current_anim_state, (int32_t)item->item_flags[1],
					        (item->mesh_bits & 0x400) ? 1 : 0, (int32_t)item->hit_points);
					fflush(stderr);
				}

				if (larainfo.angle < 12288 && larainfo.angle > -12288 && larainfo.distance < 0x400000) {
					if (item->current_anim_state == 15 || larainfo.angle > 0 || !item->item_flags[1]) {
						// Shield gate (mesh 10 = 0x400): the original (tomb4.exe
						// 0x4083FE) BLOCKS a front-left hit while the shield mesh is
						// still PRESENT - branching to the 1-in-8 knock-the-shield-off
						// path below - and damages only once it is gone. This test
						// shipped inverted (present -> damage), which skipped the
						// shield phase of the on-foot fight entirely.
						if (item->current_anim_state != 15 && (larainfo.angle > 0 || !(item->mesh_bits & 0x400))) {
							if (lara.gun_type == WEAPON_SHOTGUN) {
								item->hit_points -= get_game_mod_enemy_damage(HORSEMAN, 1, 10);
								item->hit_status = 1;
							} else if (lara.gun_type == WEAPON_REVOLVER) {
								item->hit_points -= get_game_mod_enemy_damage(HORSEMAN, 2, 20);
								item->hit_status = 1;
							} else
								item->hit_points--;

							SoundEffect(SFX_HORSEMAN_TAKEHIT, &item->pos, SFX_DEFAULT);
							SoundEffect(SFX_HORSE_RICOCHETS, &item->pos, SFX_DEFAULT);
							v.x = 0;
							v.y = -128;
							v.z = 80;
							GetJointAbsPosition(item, &v, 1);
							TriggerHorsemanRicochets(&v, item->pos.y_rot, 7);
						} else if (!(GetRandomControl() & 7)) {
							if (item->current_anim_state == 15)
								item->goal_anim_state = 9;

							ExplodeItemNode(item, 10, 1, -24);
						}
					}

					if (!item->item_flags[1] && item->mesh_bits & 0x400)
						item->required_anim_state = 15;
				}
			}

			horseman->hurt_by_lara = false;   // 0x4084DC (log 1054)
			GetCreatureMood(item, &info, true);
			CreatureMood(item, &info, true);
			angle = CreatureTurn(item, horseman->maximum_turn);

			switch (item->current_anim_state) {
				case 1:
					horseman->maximum_turn = DEGREES_TO_ROTATION(3);
					item2->goal_anim_state = 2;

					if (item->required_anim_state) {
						item->goal_anim_state = 17;
						item2->goal_anim_state = 5;
					} else if (horseman->flags || horseman->reached_goal || item->hit_status && !GetRandomControl) {
						if (larainfo.distance <= 0x1000000 && !horseman->reached_goal) {
							item->ai_bits = FOLLOW;

							if (item->item_flags[3] == 1)
								item->item_flags[3] = 2;
							else
								item->item_flags[3] = 1;
						} else {
							horseman->flags = 0;
							horseman->enemy = lara_item;

							if (larainfo.angle > -8192 && larainfo.angle < 8192) {
								item->goal_anim_state = 3;
								item2->goal_anim_state = 1;
							}
						}
					}

					if (info.bite) {
						if (info.distance < 0x100000 && info.angle < 1820 && info.angle > -1820) {
							item->goal_anim_state = 3;
							item2->goal_anim_state = 1;
						} else if (info.angle < -1820 && (info.distance < 0x100000 || info.distance < 0x1C6E39 && info.angle > -DEGREES_TO_ROTATION(20))) {
							horseman->maximum_turn = 0;
							item->goal_anim_state = 7;
						} else if (info.angle > 1820 && (info.distance < 0x100000 || info.distance < 0x1C6E39 && info.angle < DEGREES_TO_ROTATION(20))) {
							horseman->maximum_turn = 0;
							item->goal_anim_state = 6;
						}
					}

					break;

				case 2:
					horseman->maximum_turn = HALF_DEGREES_TO_ROTATION(3);

					if (larainfo.distance > 0x1000000 || horseman->reached_goal || horseman->enemy == lara_item) {
						horseman->reached_goal = false;
						horseman->flags = 0;
						item->goal_anim_state = 1;
						item2->goal_anim_state = 2;
						horseman->enemy = lara_item;
					}

					break;

				case 3:
					horseman->maximum_turn = 0;
					item2->goal_anim_state = 1;

					if (horseman->flags) {
						item->ai_bits = FOLLOW;

						if (item->item_flags[3] == 1)
							item->item_flags[3] = 2;
						else
							item->item_flags[3] = 1;
					} else
						horseman->flags = 0;

					if (item->required_anim_state) {
						item->goal_anim_state = 1;
						item2->goal_anim_state = 2;
						item2->flags = 0;
					} else if (!horseman->reached_goal && (item2->flags || info.distance >= 0x100000 || !info.bite || info.angle >= 1820 || info.angle <= -1820)) {
						item->goal_anim_state = 1;
						item2->goal_anim_state = 2;
						item2->flags = 0;
					} else {
						item->goal_anim_state = 4;

						if (horseman->reached_goal)
							item->required_anim_state = 17;

						item2->flags = 0;
					}

					break;

				case 4:
					horseman->maximum_turn = 0;

					if (item->frame_number == anims[item->anim_number].frame_base) {
						item2->anim_number = objects[HORSE].anim_index + 1;
						item2->frame_number = anims[item->anim_number].frame_base;
						item2->current_anim_state = 4;
					}

					if (!item2->flags && item2->touch_bits & 0x22000) {
						lara_item->hit_points -= get_game_mod_enemy_damage(HORSE, 1, 150);
						lara_item->hit_status = 1;

						if (item2->touch_bits & 0x2000)
							CreatureEffectT(item2, &horse_lfoot, 10, -1, DoBloodSplat);
						else
							CreatureEffectT(item2, &horse_rfoot, 10, -1, DoBloodSplat);

						item2->flags = 1;
					}

					break;

				case 12:
				case 13:
				case 14:
					horseman->maximum_turn = 0;

					if (abs(info.angle) < DEGREES_TO_ROTATION(3))
						item->pos.y_rot += info.angle;
					else if (info.angle < 0)
						item->pos.y_rot -= DEGREES_TO_ROTATION(3);
					else
						item->pos.y_rot += DEGREES_TO_ROTATION(3);

					// No break: the on-foot sword attacks FALL THROUGH into case 6's
					// axe-hit test, exactly as tomb4.exe does (0x408B97 runs on into
					// 0x408BCA). With a break here a horseman fighting on foot swung
					// at Lara but never damaged her.
					[[fallthrough]];

				case 6:

					if (!horseman->flags && item->touch_bits & 0x60) {
						lara_item->hit_points -= get_game_mod_enemy_damage(HORSE, 2, 250);
						lara_item->hit_status = 1;
						CreatureEffectT(item, &horseman_axe, 10, item->pos.y_rot, DoBloodSplat);
						horseman->flags = 1;
					}

					if (item->hit_status)
						item->goal_anim_state = 9;

					break;

				case 7:

					if (!horseman->flags && item->touch_bits & 0x4000) {
						lara_item->hit_points -= get_game_mod_enemy_damage(HORSE, 3, 100);
						lara_item->hit_status = 1;
						CreatureEffectT(item, &horseman_lfoot, 3, item->pos.y_rot, DoBloodSplat);
						horseman->flags = 1;
					}

					break;

				case 9:
					horseman->maximum_turn = 0;
					horseman->flags = 0;

					if (item->ai_bits && !item->item_flags[3])
						item->goal_anim_state = 10;
					else if (item->required_anim_state)
						item->goal_anim_state = item->required_anim_state;
					else if (info.bite && info.distance < 0x718E4)
						item->goal_anim_state = 14;
					else if (info.distance < 0x2400000 && info.distance > 0x718E4)
						item->goal_anim_state = 10;

					break;

				case 10:
					horseman->maximum_turn = DEGREES_TO_ROTATION(3);
					horseman->flags = 0;

					// A horseman sent to an AI node in a level with no HORSE of his
					// number: the exe mounts through a NULL horse here, and every
					// mounted state goes on using it. He stays on foot instead - a
					// horseman with no AI node never gets here (review round 2,
					// entry 20; many installed levels place horsemen without horses).
					if (horseman->reached_goal && item2) {
						room_number = item->room_number;
						item->item_flags[1] = 1;
						item->ai_bits = 0;
						item->pos = item2->pos;
						horseman->reached_goal = false;
						horseman->enemy = NULL;
						item->anim_number = objects[HORSEMAN].anim_index + 14;
						item->frame_number = anims[item->anim_number].frame_base;
						item->current_anim_state = 5;
						horseman->maximum_turn = 0;
					} else if (item->hit_status)
						item->goal_anim_state = 9;
					else if (info.bite && info.distance < 0x718E4) {
						if (GetRandomControl() & 1)
							item->goal_anim_state = 12;
						else if (GetRandomControl() & 1)
							item->goal_anim_state = 13;
						else
							item->goal_anim_state = 9;
					} else if (info.distance < 0x1900000 && info.distance > 0x1C6E39)
						item->goal_anim_state = 11;

					break;

				case 11:

					if (info.distance < 0x1C6E39)
						item->goal_anim_state = 10;

					break;

				case 15:

					if (lara.target != item || info.bite && info.distance < 0x718E4)
						item->goal_anim_state = 9;

					break;

				case 17:
					horseman->reached_goal = false;
					horseman->maximum_turn = DEGREES_TO_ROTATION(3);

					if (!item2->flags && item2->touch_bits & 0xA2000) {
						lara_item->hit_points -= get_game_mod_enemy_damage(HORSEMAN, 3, 150);
						lara_item->hit_status = 1;

						if (item2->touch_bits & 0x2000)
							CreatureEffectT(item2, &horse_lfoot, 10, -1, DoBloodSplat);

						if (item2->touch_bits & 0x20000)
							CreatureEffectT(item2, &horse_rfoot, 10, -1, DoBloodSplat);

						if (item2->touch_bits & 0x80000)
							CreatureEffectT(item2, &horse_head, 10, -1, DoBloodSplat);

						item2->flags = 1;
					}

					if (!horseman->flags && item->touch_bits & 0x460) {
						lara_item->hit_status = 1;

						if (item->touch_bits & 0x60) {
							CreatureEffectT(item2, &horseman_axe, 20, -1, DoBloodSplat);
							lara_item->hit_points -= 250;
						} else if (item->touch_bits & 0x400) {
							CreatureEffectT(item2, &horseman_shield, 10, -1, DoBloodSplat);
							lara_item->hit_points -= get_game_mod_enemy_damage(HORSEMAN, 3, 150);
						}

						horseman->flags = 1;
					}

					if (item->anim_number == objects[HORSEMAN].anim_index + 29 && item->frame_number == anims[item->anim_number].frame_base) {
						item2->anim_number = objects[HORSE].anim_index + 10;
						item2->frame_number = anims[item2->anim_number].frame_base;
					}

					if (larainfo.distance <= 0x1000000 && !horseman->reached_goal) {
						if (!info.ahead) {
							item->goal_anim_state = 3;
							item2->goal_anim_state = 1;
						}
					} else {
						horseman->reached_goal = false;
						horseman->flags = 0;
						horseman->enemy = lara_item;
					}

					break;
			}
		}

		if (item2 && item->item_flags[1]) {
			if (abs(rot - item->pos.x_rot) < CLICK_SIZE)
				item->pos.x_rot = rot;   // 0x408CA1 (the decomp: 0 - the horse jerked level on every slope, log 1054)
			else if (rot > item->pos.x_rot)
				item->pos.x_rot += CLICK_SIZE;
			else if (rot < item->pos.x_rot)
				item->pos.x_rot -= CLICK_SIZE;

			item2->pos = item->pos;

			if (item2->room_number != item->room_number)
				ItemNewRoom(item->item_flags[0], item->room_number);

			AnimateItem(item2);
		}

		if (item->item_flags[1])
			objects[HORSEMAN].radius = 409;
		else
			objects[HORSEMAN].radius = 170;

		CreatureAnimation(item_number, angle, 0);
	}
}
#pragma warning(pop)

void TriggerHorsemanRicochets(PHD_VECTOR* pos, int32_t yrot, int32_t num) {
	SPARKS* sptr;
	int32_t random, rot;

	for (int32_t i = 0; i < num; i++) {
		sptr = &spark[GetFreeSpark()];
		random = GetRandomControl();
		sptr->On = 1;
		sptr->sR = 0;
		sptr->sG = 128;
		sptr->sB = (random & 0xF) + 16;
		sptr->dR = 0;
		sptr->dG = 96;
		sptr->dB = (random >> 4 & 0x1F) + 48;
		sptr->ColFadeSpeed = 2;
		sptr->FadeToBlack = 4;
		sptr->Life = 9;
		sptr->sLife = 9;
		sptr->TransType = 2;
		sptr->x = pos->x;
		sptr->y = pos->y;
		sptr->z = pos->z;
		sptr->Gravity = random >> 7 & 0x1F;
		rot = 2 * ((random >> 3 & 0x7FF) + yrot - BLOCK_SIZE & 0xFFF);
		sptr->Xvel = -rcossin_tbl[rot] >> 2;
		sptr->Yvel = (random & 0xFFF) - (BLOCK_SIZE * 2);
		sptr->Zvel = rcossin_tbl[rot + 1] >> 2;
		sptr->Friction = 34;
		sptr->Flags = SF_NONE;
		sptr->MaxYvel = 0;
	}

	for (int32_t i = 0; i < num; i++) {
		sptr = &spark[GetFreeSpark()];
		random = GetRandomControl();
		sptr->On = 1;
		sptr->sR = 0;
		sptr->sG = 128;
		sptr->sB = (random & 0xF) + 16;
		sptr->dR = 0;
		sptr->dG = 96;
		sptr->dB = (random >> 4 & 0x1F) + 48;
		sptr->ColFadeSpeed = 2;
		sptr->FadeToBlack = 4;
		sptr->Life = 9;
		sptr->sLife = 9;
		sptr->TransType = 2;
		sptr->x = pos->x;
		sptr->y = pos->y;
		sptr->z = pos->z;
		rot = 2 * ((random >> 3 & 0x7FF) + yrot - BLOCK_SIZE & 0xFFF);
		sptr->Xvel = -rcossin_tbl[rot] >> 2;
		sptr->Yvel = (random & 0xFFF) - (BLOCK_SIZE * 2);
		sptr->Zvel = rcossin_tbl[rot + 1] >> 2;
		sptr->Gravity = random >> 7 & 0x1F;
		sptr->RotAng = int16_t(random >> 3);

		if (random & 1)
			sptr->RotAdd = 240 - (random & 0xF);
		else
			sptr->RotAdd = (random & 0xF) + 0x10;

		sptr->Scalar = 3;
		sptr->sSize = (random >> 5 & 0x7) + 4;
		sptr->Size = sptr->sSize;
		sptr->dSize = sptr->sSize >> 1;
		sptr->Friction = 34;
		sptr->Flags = SF_SCALE | SF_DEF | SF_ROTATE;
		sptr->MaxYvel = 0;
	}
}

void InitialiseHorse(int16_t item_number) {
	ITEM_INFO* item;

	item = &items[item_number];
	item->anim_number = objects[HORSE].anim_index + 2;
	item->frame_number = anims[item->anim_number].frame_base;
	item->goal_anim_state = 1;
	item->current_anim_state = 1;
}

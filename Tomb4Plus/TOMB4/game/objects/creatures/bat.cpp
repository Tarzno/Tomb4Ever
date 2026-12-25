#include "../../../tomb4/pch.h"
#include "../../../tomb4/legacy_saves.h"
#include "bat.h"
#include "../../box.h"
#include "../../objects.h"
#include "../../../specific/function_stubs.h"
#include "../../effects.h"
#include "../../lara.h"
#include "../../control.h"
#include "../../lot.h"
#include "../../../tomb4/mod_config.h"
#include "../../gameflow.h"
#include "../../trng/trng_flep_patches.h"

static BITE_INFO bat_bite = { 0, 16, 45, 4 };

void InitialiseBat(int16_t item_number) {
	ITEM_INFO* item;

	item = &items[item_number];
	InitialiseCreature(item_number);

	// FLEP "bat OCB" patch (0x402a1c -> 0x818a50): a bat with a NON-ZERO OCB
	// starts already FLYING - anim_index + 0, state 1 - instead of hanging in
	// the roost. Games carrying it: TRBiohazard (baked into its tomb4.exe),
	// ABC, Mists of Avalon, Louvre Galleries, Cleopatra's Tomb. Without the
	// patch, or with OCB 0, this is the stock roost exactly as before.
	//
	// This matters far beyond the pose: the roost state's ONLY exit is
	// `info.distance < 0x1900000`, measured to the bat's ENEMY - and TR4 bats
	// prefer the nearest creature in the VON_CROY slot. In a game that
	// reassigns that slot (TRBiohazard runs `AssignSlot= VON_CROY, MUMMY`) a
	// roosting bat locks onto a zombie rooms away, the distance comes back
	// 0x7FFFFFFF, and it hangs in mid-air forever. The OCB start is how the
	// author sidesteps that. See log entry 481.
	const bool ocb_flying = NGFlepExePatches()->bat_ocb_flying_start && item->trigger_flags != 0;

	if (ocb_flying) {
		item->anim_number = objects[BAT].anim_index;
		item->frame_number = anims[item->anim_number].frame_base;
		item->goal_anim_state = 1;
		item->current_anim_state = 1;
	} else {
		item->anim_number = objects[BAT].anim_index + 5;
		item->frame_number = anims[item->anim_number].frame_base;
		item->goal_anim_state = 6;
		item->current_anim_state = 6;
	}
}

void BatControl(int16_t item_number) {
	ITEM_INFO* item;
	ITEM_INFO* item2;
	CREATURE_INFO* bat;
	CREATURE_INFO* baddie;
	AI_INFO info;
	int32_t max_dist, dist, dx, dz;
	int16_t angle;

	if (!CreatureActive(item_number))
		return;

	item = &items[item_number];
	bat = (CREATURE_INFO*)item->data;
	angle = 0;

	MOD_LEVEL_OBJECT_CUSTOMIZATION *mod_object_customization = get_game_mod_level_object_customization_for_slot(gfCurrentLevel, BAT);

#if T4P_LEGACY_SAVES
	// LEGACY SAVE REPAIR. A savegame stores each item's animation and state, so
	// a bat that this port had already put in the roost keeps hanging there
	// after a load - InitialiseBat does not re-run. Under the FLEP OCB patch a
	// live bat with a non-zero OCB can NEVER be roosting (InitialiseBat starts
	// it flying and nothing returns to state 6), so this condition only ever
	// matches a save written before that patch was honoured, and it cannot
	// disturb a legitimately roosting bat - those have OCB 0.
	if (item->hit_points > 0 && item->current_anim_state == 6 &&
	        NGFlepExePatches()->bat_ocb_flying_start && item->trigger_flags != 0) {
		item->anim_number = objects[BAT].anim_index;
		item->frame_number = anims[item->anim_number].frame_base;
		item->current_anim_state = 1;
		item->goal_anim_state = 1;
	}
#endif

	if (item->hit_points <= 0) {
		if (item->current_anim_state == 3) {
			item->anim_number = objects[BAT].anim_index + 1;
			item->frame_number = anims[item->anim_number].frame_base;
			item->current_anim_state = 2;
			item->goal_anim_state = 2;
		} else {
			if (item->pos.y_pos >= item->floor) {
				item->goal_anim_state = 5;
				item->pos.y_pos = item->floor;
				item->gravity_status = 0;
			} else {
				item->gravity_status = 1;
				item->speed = 0;
				item->anim_number = objects[BAT].anim_index + 3;
				item->frame_number = anims[item->anim_number].frame_base;
				item->current_anim_state = 4;
				item->goal_anim_state = 4;
			}
		}
	} else {
		if (item->ai_bits)
			GetAITarget(bat);
		else {
			// FAITHFULNESS FIX (2026-08-29): the original re-points the bat at
			// Lara EVERY frame before looking for a Von Croy, and this line was
			// missing. tomb4.exe's ControlSlot_90_BAT does it at 0x402B57:
			//     MOV EDX,DWORD PTR [Ptr_Lara]
			//     MOV EBX,0x7FFFFFFF
			//     MOV DWORD PTR [EDI+12h],EDX     ; creature->enemy = lara_item
			// (EDI is item->data, +0x12 is CREATURE_INFO::enemy), immediately
			// before the 32-slot baddie_slots scan below. Without it the enemy
			// pointer is whatever the recycled baddie slot happened to hold -
			// a savegame restore does not rewrite it either - so a bat can sit
			// aimed at a creature that is not even in the AI list any more.
			// That is the whole of the TRBiohazard "The Mines" hovering bat:
			// item 197 kept enemy = item 18 (a VON_CROY-slot NPC rooms away),
			// so the roost wake-up test below - which measures info.distance to
			// the ENEMY, not to Lara - never came near its 0x1900000 threshold
			// and the bat stayed in state 6 forever with Lara 545 units away.
			bat->enemy = lara_item;

			// TEMP DEBUG: skip the Von Croy hunt below, so the bat keeps the
			// Lara target just set. Answers "is the enemy choice the whole
			// reason this bat ignores her?" in one run - with it set, the
			// TRBiohazard bat leaves the roost state on the next frame and
			// bites her; without it, it never leaves state 6. NOT a fix:
			// tomb4.exe really does hunt Von Croy here (0x402b57), so this
			// stays a diagnostic.
			static const bool dbg_bat_lara = T4P_GETENV("T4P_DEBUG_BAT_TARGET_LARA") != NULL;

			max_dist = 0x7FFFFFFF;

			for (int32_t i = 0; !dbg_bat_lara && i < MAXIMUM_BADDIES; i++) {
				baddie = &baddie_slots[i];

				if (baddie->item_num != NO_ITEM && baddie->item_num != item_number) {
					item2 = &items[baddie->item_num];

					if (item2->object_number == VON_CROY) {
						dx = item2->pos.x_pos - item->pos.x_pos;
						dz = item2->pos.z_pos - item->pos.z_pos;
						dist = SQUARE(dx) + SQUARE(dz);

						if (dist < max_dist) {
							bat->enemy = item2;
							max_dist = dist;
						}
					}
				}
			}
		}

		CreatureAIInfo(item, &info);

		// Second half of the same FLEP patch (0x402bf4 -> 0x818a72): the
		// `violent` argument of BOTH mood calls becomes (OCB != 0) rather than
		// the stock constant 0. A violent mood keeps the creature aggressive
		// instead of letting it drift to BORED.
		const bool violent = NGFlepExePatches()->bat_ocb_violent_mood && item->trigger_flags != 0;

		GetCreatureMood(item, &info, violent);

		if (bat->flags)
			bat->mood = ESCAPE_MOOD;

		CreatureMood(item, &info, violent);
		angle = CreatureTurn(item, DEGREES_TO_ROTATION(20));

		switch (item->current_anim_state) {
			case 2:

				if (info.distance < 0x10000 || !(GetRandomControl() & 0x3F))
					bat->flags = 0;

				if (!bat->flags && (item->touch_bits || bat->enemy != lara_item && info.distance < 0x10000 &&
				                    info.ahead && abs(item->pos.y_pos - bat->enemy->pos.y_pos) < ((CLICK_SIZE * 3) + HALF_CLICK_SIZE)))
					item->goal_anim_state = 3;

				break;

			case 3:

				// `flags` (has bitten) holds back both bites (0x402C72), not only Lara's: the
				// decomp lacked the parentheses, and an enemy of the bat's that is not Lara was
				// bitten every frame (log 1057).
				if (!bat->flags && (item->touch_bits || bat->enemy != lara_item && info.distance < 0x10000 &&
				                    info.ahead && abs(item->pos.y_pos - bat->enemy->pos.y_pos) < ((CLICK_SIZE * 3) + HALF_CLICK_SIZE))) {
					CreatureEffect(item, &bat_bite, DoBloodSplat);

					if (bat->enemy == lara_item) {
						lara_item->hit_points -= mod_object_customization->damage_1;
						lara_item->hit_status = 1;
					}

					bat->flags = 1;
				} else {
					item->goal_anim_state = 2;
					bat->mood = BORED_MOOD;
				}

				break;

			case 6:

				if (info.distance < 0x1900000 || item->hit_status || bat->hurt_by_lara)
					item->goal_anim_state = 1;

				break;
		}
	}

	CreatureAnimation(item_number, angle, 0);
}

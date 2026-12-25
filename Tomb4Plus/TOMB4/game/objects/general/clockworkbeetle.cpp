#include "../../../tomb4/pch.h"
#include "clockworkbeetle.h"
#include "../../lara_states.h"
#include "../../items.h"
#include "../../objects.h"
#include "../../delstuff.h"
#include "../../control.h"
#include "../../sound.h"
#include "../../../specific/function_stubs.h"
#include "../../../specific/3dmath.h"
#include "../../lara.h"
#include "../../trep/trep_extras.h"

ITEM_INFO* TriggerClockworkBeetle(int32_t flag) {
	ITEM_INFO* item;
	ITEM_INFO* item2;
	int32_t dx, dy, dz;
	int16_t item_number;

	if (flag || lara_item->current_anim_state == AS_STOP && lara_item->anim_number == LARA_ANIM_BREATH &&
	        !lara_item->gravity_status && lara.gun_status == LG_NO_ARMS) {
		item_number = CreateItem();

		if (item_number != NO_ITEM) {
			lara.mechanical_scarab &= ~1;
			item = &items[item_number];
			item->shade = -0x3DF0;
			item->object_number = CLOCKWORK_BEETLE;
			item->room_number = lara_item->room_number;
			item->pos.x_pos = lara_item->pos.x_pos;
			item->pos.y_pos = lara_item->pos.y_pos;
			item->pos.z_pos = lara_item->pos.z_pos;
			InitialiseItem(item_number);
			item->pos.z_rot = 0;
			item->pos.x_rot = 0;
			item->pos.y_rot = lara_item->pos.y_rot;

			if (lara.beetle_uses)
				item->item_flags[0] = lara.OnBeetleFloor;
			else
				item->item_flags[0] = 0;

			item->speed = 0;
			AddActiveItem(item_number);

			if (item->item_flags[0]) {
				for (item_number = room[item->room_number].item_number; item_number != NO_ITEM; item_number = item2->next_item) {
					item2 = &items[item_number];

					if (item2->object_number == MAPPER) {
						dx = item->pos.x_pos - item2->pos.x_pos;
						dy = item->pos.y_pos - item2->pos.y_pos;
						dz = item->pos.z_pos - item2->pos.z_pos;

						if (dx > -BLOCK_SIZE && dx < BLOCK_SIZE && dz > -BLOCK_SIZE && dz < BLOCK_SIZE && dy > -BLOCK_SIZE && dy < BLOCK_SIZE) {
							item->item_flags[1] = item2->pos.y_rot + 0x8000;

							if (item2->item_flags[0])
								item->item_flags[0] = 0;
							else
								item2->item_flags[0] = 1;
						}
					}
				}
			}

			if (!item->item_flags[0])
				item->item_flags[3] = 150;

			return item;
		}
	}

	return 0;
}

// How far it has to turn: two angles of 16 bits WITHOUT sign, the difference in 32 (0x4455DA-0x445607; with
// the decomp's 16 bits the test for more than half a turn never held - log 1057).
static int32_t BeetleTurn(int16_t to, int16_t from) {
	int32_t turn = (int32_t)(uint16_t)to - (int32_t)(uint16_t)from;

	if (abs(turn) > 0x8000)
		turn = (int32_t)(uint16_t)from - (int32_t)(uint16_t)to;

	return turn;
}

void ControlClockworkBeetle(int16_t item_number) {
	ITEM_INFO* item;
	ITEM_INFO* item2;
	FLOOR_INFO* floor;
	PHD_VECTOR pos;
	int32_t bounce, h, x, z, dx, dy, dz, turn;
	int16_t frame, base, room_number, rotY, angle;

	bounce = 0;
	item = &items[item_number];

	if (lara_item->anim_number == LARA_ANIM_USEBEETLE) {
		frame = lara_item->frame_number;
		base = anims[LARA_ANIM_USEBEETLE].frame_base;

		if (frame < base + 14) {
			item->status = ITEM_INVISIBLE;
			return;
		}

		if (frame < base + 104) {
			pos.x = 0;
			pos.y = 0;
			pos.z = -32;
			GetLaraJointPos(&pos, LMX_HAND_R);
			item->pos.x_pos = pos.x;
			item->pos.y_pos = pos.y;
			item->pos.z_pos = pos.z;
			item->pos.y_rot = lara_item->pos.y_rot;
			item->pos.z_rot = -DEGREES_TO_ROTATION(70);
			item->status = ITEM_ACTIVE;
			return;
		}

		if (frame == base + 104) {
			room_number = item->room_number;
			floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
			h = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

			if (abs(lara_item->pos.y_pos - h) > QUARTER_CLICK_SIZE) {
				item->pos.x_pos = lara_item->pos.x_pos;
				item->pos.y_pos = lara_item->pos.y_pos;
				item->pos.z_pos = lara_item->pos.z_pos;
			}

			return;
		}
	}

	SoundEffect(SFX_BEETLE_CLK_WHIRR, &item->pos, SFX_DEFAULT);
	item->fallspeed += 12;
	item->pos.y_pos += item->fallspeed;
	room_number = item->room_number;
	floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	h = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

	if (item->pos.y_pos > h) {
		item->pos.y_pos = h;

		if (item->fallspeed <= 32)
			item->fallspeed = 0;
		else
			item->fallspeed = -item->fallspeed >> 1;

		bounce = 1;
	}

	TestTriggers(trigger_index, false, 0);

	if (room_number != item->room_number)
		ItemNewRoom(item_number, room_number);

	if (item->item_flags[0]) {
		item->pos.z_rot = (0x1000 * phd_sin(0x1000 * (GlobalCounter & 15))) >> W2V_SHIFT;

		switch (item->item_flags[2]) {
			case 0:
				x = ((item->pos.x_pos & -512) | 512) - item->pos.x_pos;
				z = ((item->pos.z_pos & -512) | 512) - item->pos.z_pos;

				if (x > -8 && z > -8 && x < 8 && z < 8) {
					// The corner it walked to (0x44559E, 0x4455A1; without the `| 512` it
					// could jump half a block back - log 1054).
					item->pos.x_pos = (item->pos.x_pos & -512) | 512;
					item->pos.z_pos = (item->pos.z_pos & -512) | 512;
					item->item_flags[2] = 2;
				} else {
					angle = (int16_t)phd_atan(z, x);
					turn = BeetleTurn(angle, item->pos.y_rot);

					if (abs(turn) < CLICK_SIZE) {
						item->pos.y_rot = angle;
						item->item_flags[2] = 1;
					} else if (turn < 0)
						item->pos.y_rot -= CLICK_SIZE;
					else
						item->pos.y_rot += CLICK_SIZE;
				}

				break;

			case 1:
			case 4:
				x = ((item->pos.x_pos & -HALF_BLOCK_SIZE) | HALF_BLOCK_SIZE) - item->pos.x_pos;
				z = ((item->pos.z_pos & -HALF_BLOCK_SIZE) | HALF_BLOCK_SIZE) - item->pos.z_pos;

				if (x > -8 && z > -8 && x < 8 && z < 8) {
					item->pos.x_pos = (item->pos.x_pos & -512) | 512;
					item->pos.z_pos = (item->pos.z_pos & -512) | 512;

					if (item->item_flags[2] == 1)
						item->item_flags[2] = 2;
					else {
						lara.beetle_uses--;
						item->item_flags[2] = 5;

						for (int32_t i = room[item->room_number].item_number; i != NO_ITEM; i = item2->next_item) {
							item2 = &items[i];

							if (item2->object_number == MAPPER) {
								dx = item->pos.x_pos - item2->pos.x_pos;
								dy = item->pos.y_pos - item2->pos.y_pos;
								dz = item->pos.z_pos - item2->pos.z_pos;

								if (dx > -BLOCK_SIZE && dx < BLOCK_SIZE && dz > -BLOCK_SIZE && dz < BLOCK_SIZE && dy > -BLOCK_SIZE && dy < BLOCK_SIZE)
									item2->item_flags[0] = 1;
							}
						}
					}
				} else {
					angle = (int16_t)phd_atan(z, x);
					item->pos.y_rot = angle;

					if (SQUARE(x) + SQUARE(z) >= 0x19000) {
						if (item->speed < 32)
							item->speed++;
					} else if (item->speed > 4) {
						if (item->item_flags[2] == 4)
							item->speed -= 2;
						else
							item->speed--;
					} else if (item->speed < 4)
						item->speed++;

					item->pos.x_pos += item->speed * phd_sin(item->pos.y_rot) >> W2V_SHIFT;
					item->pos.z_pos += item->speed * phd_cos(item->pos.y_rot) >> W2V_SHIFT;
				}

				break;

			case 2:
				turn = BeetleTurn(item->item_flags[1], item->pos.y_rot);

				if (abs(turn) < CLICK_SIZE) {
					item->item_flags[2] = 3;
					item->pos.y_rot = item->item_flags[1];
				} else if (turn < 0)
					item->pos.y_rot -= CLICK_SIZE;
				else
					item->pos.y_rot += CLICK_SIZE;

				break;

			case 3:

				if (item->speed < 32)
					item->speed++;

				item->pos.x_pos += item->speed * phd_sin(item->pos.y_rot) >> W2V_SHIFT;
				item->pos.z_pos += item->speed * phd_cos(item->pos.y_rot) >> W2V_SHIFT;

				if (!lara.OnBeetleFloor)
					item->item_flags[3] = 1;
				else if (item->item_flags[3])
					item->item_flags[2] = 4;

				break;
		}
	} else {
		// T4Larson's TREP games (0x44548F ff., log 1300): it stands still, and used up it bursts at once.
		const bool plain = trep_extras.beetle_plain;
		item->pos.z_rot = plain ? 0 : (0x2000 * phd_sin(0x2000 * (GlobalCounter & 7))) >> W2V_SHIFT;

		if (item->item_flags[3])
			item->item_flags[3]--;

		if (lara.beetle_uses) {
			if (item->item_flags[3] > 75)
				rotY = 150 - item->item_flags[3];
			else
				rotY = item->item_flags[3];

			if (!plain)
				item->pos.y_rot += rotY << 5;
			rotY >>= 1;

			if (!plain && bounce && item->item_flags[3] > 30 && rotY)
				item->fallspeed = -((rotY >> 1) + GetRandomControl() % rotY);
		} else {
			item->pos.z_rot <<= 1;
			rotY = (150 - item->item_flags[3]) >> 1;
			item->pos.y_rot += rotY << 7;

			if (!plain && bounce && rotY)
				item->fallspeed = -((rotY >> 1) + GetRandomControl() % rotY);
			else if (plain || item->item_flags[3] < 30) {
				SoundEffect(SFX_BEETLE_CLK_EXP, &item->pos, 0);
				ExplodeItemNode(item, 0, 0, 128);
				KillItem(item_number);
			}
		}
	}
}

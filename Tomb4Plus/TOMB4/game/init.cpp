#include "../tomb4/pch.h"
#include "trng/trng_flep_patches.h"

#include "objects/effects/locusts.h"
#include "objects/effects/scarabs.h"
#include "trng/trng_fish.h"

#include "init.h"
#include "objects.h"
#include "../specific/function_stubs.h"
#include "control.h"
#include "door.h"
#include "items.h"
#include "traps.h"
#include "draw.h"
#include "rope.h"
#include "../specific/3dmath.h"
#include "debris.h"
#include "box.h"
#include "effect2.h"
#include "tomb4fx.h"
#include "pickup.h"
#include "../tomb4/tomb4plus/t4plus_objects.h"
#include "../tomb4/mod_config.h"

void InitialiseMapper(int16_t item_number) {
	items[item_number].mesh_bits = 0xFFFFFFFD;	//hide laser
}

void InitialiseLightningConductor(int16_t item_number) {
	ITEM_INFO* item;
	int32_t pack;

	item = &items[item_number];

	if (item->trigger_flags == 2) {
		pack = 0;

		int16_t lightning_conductor_target = T4PlusGetLightningConductorTargetSlotID();
		for (int32_t i = 0; i < level_items; i++) {
			if (items[i].object_number == lightning_conductor_target) {
				item->item_flags[2] |= i << (pack != 0 ? 8 : 0);
				pack++;
			}
		}
	}
}

void InitialiseDoor(int16_t item_number) {
	ITEM_INFO* item;
	ROOM_INFO* r;
	ROOM_INFO* b;
	DOOR_DATA* door;
	int32_t dx, dy;
	int16_t two_room, box_number, room_number;

	item = &items[item_number];
	door = (DOOR_DATA*)game_malloc(sizeof(DOOR_DATA));
	item->data = door;
	door->Opened = 0;
	dx = 0;
	dy = 0;

	if (!item->pos.y_rot)
		dx = -1;
	else if (item->pos.y_rot == -0x8000)
		dx = 1;
	else if (item->pos.y_rot == 0x4000)
		dy = -1;
	else
		dy = 1;

	r = &room[item->room_number];
	door->d1.floor = &r->floor[(((item->pos.z_pos - r->z) >> WALL_SHIFT) + dx) + (((item->pos.x_pos - r->x) >> WALL_SHIFT) + dy) * r->x_size];
	room_number = GetDoor(door->d1.floor);

	if (room_number == 255)
		box_number = door->d1.floor->box;
	else {
		b = &room[room_number];
		box_number = b->floor[(((item->pos.z_pos - b->z) >> WALL_SHIFT) + dx) + (((item->pos.x_pos - b->x) >> WALL_SHIFT) + dy) * b->x_size].box;
	}

	door->d1.block = (boxes[box_number].overlap_index & BLOCKABLE) ? box_number : NO_BOX;
	memcpy(&door->d1.data, door->d1.floor, sizeof(FLOOR_INFO));

	if (r->flipped_room == -1)
		door->d1flip.floor = 0;
	else {
		r = &room[r->flipped_room];
		door->d1flip.floor = &r->floor[(((item->pos.z_pos - r->z) >> WALL_SHIFT) + dx) + (((item->pos.x_pos - r->x) >> WALL_SHIFT) + dy) * r->x_size];
		room_number = GetDoor(door->d1flip.floor);

		if (room_number == 255)
			box_number = door->d1flip.floor->box;
		else {
			b = &room[room_number];
			box_number = b->floor[(((item->pos.z_pos - b->z) >> WALL_SHIFT) + dx) + (((item->pos.x_pos - b->x) >> WALL_SHIFT) + dy) * b->x_size].box;
		}

		door->d1flip.block = (boxes[box_number].overlap_index & BLOCKABLE) ? box_number : NO_BOX;
		memcpy(&door->d1flip.data, door->d1flip.floor, sizeof(FLOOR_INFO));
	}

	two_room = GetDoor(door->d1.floor);
	ShutThatDoor(&door->d1);
	ShutThatDoor(&door->d1flip);

	if (two_room == 255) {
		door->d2.floor = 0;
		door->d2flip.floor = 0;
	} else {
		r = &room[two_room];
		door->d2.floor = &r->floor[((item->pos.z_pos - r->z) >> WALL_SHIFT) + ((item->pos.x_pos - r->x) >> WALL_SHIFT) * r->x_size];
		room_number = GetDoor(door->d2.floor);

		if (room_number == 255)
			box_number = door->d2.floor->box;
		else {
			b = &room[room_number];
			box_number = b->floor[((item->pos.z_pos - b->z) >> WALL_SHIFT) + ((item->pos.x_pos - b->x) >> WALL_SHIFT) * b->x_size].box;
		}

		door->d2.block = (boxes[box_number].overlap_index & BLOCKABLE) ? box_number : NO_BOX;
		memcpy(&door->d2.data, door->d2.floor, sizeof(FLOOR_INFO));

		if (r->flipped_room == -1)
			door->d2flip.floor = 0;
		else {
			r = &room[r->flipped_room];
			door->d2flip.floor = &r->floor[((item->pos.z_pos - r->z) >> WALL_SHIFT) + ((item->pos.x_pos - r->x) >> WALL_SHIFT) * r->x_size];
			room_number = GetDoor(door->d2flip.floor);

			if (room_number == 255)
				box_number = door->d2flip.floor->box;
			else {
				b = &room[room_number];
				box_number = b->floor[((item->pos.z_pos - b->z) >> WALL_SHIFT) + ((item->pos.x_pos - b->x) >> WALL_SHIFT) * b->x_size].box;
			}

			door->d2flip.block = (boxes[box_number].overlap_index & BLOCKABLE) ? box_number : NO_BOX;
			memcpy(&door->d2flip.data, door->d2flip.floor, sizeof(FLOOR_INFO));
		}

		ShutThatDoor(&door->d2);
		ShutThatDoor(&door->d2flip);
		room_number = item->room_number;
		ItemNewRoom(item_number, two_room);
		item->room_number = room_number;
	}
}

void InitialiseTrapDoor(int16_t item_number) {
	CloseTrapDoor(&items[item_number]);
}

void InitialiseFallingBlock2(int16_t item_number) {
	items[item_number].mesh_bits = 1;
}

void InitialiseFlameEmitter(int16_t item_number) {
	ITEM_INFO* item;

	item = &items[item_number];

	if (item->trigger_flags < 0) {
		item->item_flags[0] = (GetRandomControl() & 0x3F) + 90;
		item->item_flags[2] = 0x100;

		if ((-item->trigger_flags & 7) == 7) {
			if (!item->pos.y_rot)
				item->pos.z_pos += HALF_BLOCK_SIZE;
			else if (item->pos.y_rot == 0x4000)
				item->pos.x_pos += HALF_BLOCK_SIZE;
			else if (item->pos.y_rot == -0x8000)
				item->pos.z_pos -= HALF_BLOCK_SIZE;
			else if (item->pos.y_rot == -0x4000)
				item->pos.x_pos -= HALF_BLOCK_SIZE;
		}
	}
}

void InitialiseFlameEmitter2(int16_t item_number) {
	ITEM_INFO* item;

	item = &items[item_number];
	item->pos.y_pos -= QUARTER_CLICK_SIZE;

	if (item->trigger_flags != 123) {
		if (!item->pos.y_rot) {
			if (item->trigger_flags == 2)
				item->pos.z_pos += QUARTER_CLICK_SIZE + (QUARTER_CLICK_SIZE / 4);
			else
				item->pos.z_pos += CLICK_SIZE;
		} else if (item->pos.y_rot == 0x4000) {
			if (item->trigger_flags == 2)
				item->pos.x_pos += QUARTER_CLICK_SIZE + (QUARTER_CLICK_SIZE / 4);
			else
				item->pos.x_pos += CLICK_SIZE;
		} else if (item->pos.y_rot == -0x8000) {
			if (item->trigger_flags == 2)
				item->pos.z_pos -= QUARTER_CLICK_SIZE + (QUARTER_CLICK_SIZE / 4);
			else
				item->pos.z_pos -= CLICK_SIZE;
		} else if (item->pos.y_rot == -0x4000) {
			if (item->trigger_flags == 2)
				item->pos.x_pos -= QUARTER_CLICK_SIZE + (QUARTER_CLICK_SIZE / 4);
			else
				item->pos.x_pos -= CLICK_SIZE;
		}
	}
}

void InitialiseFlameEmitter3(int16_t item_number) {
	ITEM_INFO* item;
	ITEM_INFO* item2;

	item = &items[item_number];

	if (item->trigger_flags < 3)
		return;

	for (int32_t i = 0; i < level_items; i++) {
		item2 = &items[i];

		if (item2->object_number == ANIMATING3) {
			if (item2->trigger_flags == item->trigger_flags)
				item->item_flags[2] = i;
			else if (!item2->trigger_flags)
				item->item_flags[3] = i;
		}
	}
}

void InitialiseJobySpike(int16_t item_number) {
	ITEM_INFO* item;
	FLOOR_INFO* floor;
	int32_t h, c;
	int16_t room_number;

	item = &items[item_number];
	item->pos.y_rot = int16_t(GetRandomControl() << 10);
	item->item_flags[2] = GetRandomControl() & 1;
	room_number = item->room_number;
	floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	h = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
	c = GetCeiling(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
	item->item_flags[3] = int16_t(((BLOCK_SIZE * 4) * (h - c)) / 3328);
}

void InitialiseTwoBlockPlatform(int16_t item_number) {
	ITEM_INFO* item;

	item = &items[item_number];
	item->item_flags[0] = (int16_t)item->pos.y_pos;
	item->item_flags[1] = 1;
}

void InitialiseSlicerDicer(int16_t item_number) {
	ITEM_INFO* item;

	item = &items[item_number];
	item->pos.x_pos += HALF_BLOCK_SIZE * phd_sin(item->pos.y_rot + 0x4000) >> W2V_SHIFT;
	item->pos.z_pos += HALF_BLOCK_SIZE * phd_cos(item->pos.y_rot + 0x4000) >> W2V_SHIFT;
	item->item_flags[3] = get_game_mod_enemy_damage(SLICER_DICER, 1, 50);
	item->item_flags[0] = int16_t(item->pos.x_pos >> 8);
	item->item_flags[1] = int16_t((item->pos.y_pos - ((BLOCK_SIZE * 4) + HALF_BLOCK_SIZE)) >> 8);
	item->item_flags[2] = int16_t(item->pos.z_pos >> 8);
}

void InitialiseScaledSpike(int16_t item_number) {
	ITEM_INFO* item;
	int16_t xzrots[8];

	item = &items[item_number];
	xzrots[0] = -0x8000;
	xzrots[1] = -0x6000;
	xzrots[2] = -0x4000;
	xzrots[3] = -0x2000;
	xzrots[4] = 0;
	xzrots[5] = 0x2000;
	xzrots[6] = 0x4000;
	xzrots[7] = 0x6000;
	item->status = ITEM_INVISIBLE;

	if (item->trigger_flags & 0x8) {
		item->pos.x_rot = xzrots[item->trigger_flags & 0x7];
		item->pos.y_rot = 0x4000;
		item->pos.z_pos -= SPxzoffs[item->trigger_flags & 0x7];
	} else {
		item->pos.z_rot = xzrots[item->trigger_flags & 0x7];
		item->pos.x_pos += SPxzoffs[item->trigger_flags & 0x7];
	}

	item->item_flags[0] = 0x400;
	item->item_flags[2] = 0;
	item->pos.y_pos += SPyoffs[item->trigger_flags & 0x7];
}

void InitialiseRaisingBlock(int16_t item_number) {
	ITEM_INFO* item;
	FLOOR_INFO* floor;
	int16_t room_num;

	item = &items[item_number];
	room_num = item->room_number;
	floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_num);
	boxes[floor->box].overlap_index &= (~BLOCKED);

	if (item->object_number == EXPANDING_PLATFORM) {
		if (!item->pos.y_rot) {
			item->pos.z_pos += (HALF_BLOCK_SIZE - 1);
		} else if (item->pos.y_rot == 0x4000) {
			item->pos.x_pos += (HALF_BLOCK_SIZE - 1);
		} else if (item->pos.y_rot == -0x8000) {
			item->pos.z_pos -= (HALF_BLOCK_SIZE - 1);
		} else if (item->pos.y_rot == -0x4000) {
			item->pos.x_pos -= (HALF_BLOCK_SIZE - 1);
		}
	}

	if (item->trigger_flags == 2) {
		item->flags |= IFL_CODEBITS;
		AddActiveItem(item_number);
		item->status = ITEM_ACTIVE;
	}
}

void InitialiseBurningFloor(int16_t item_number) {
	items[item_number].required_anim_state = 127;
}

void InitialiseSethBlade(int16_t item_number) {
	ITEM_INFO* item;

	item = &items[item_number];
	item->anim_number = objects[SETH_BLADE].anim_index + 1;
	item->frame_number = anims[item->anim_number].frame_base;
	item->current_anim_state = 2;
	item->goal_anim_state = 2;
	item->item_flags[2] = abs(item->trigger_flags);
}

void InitialiseObelisk(int16_t item_number) {
	ITEM_INFO* item;
	ITEM_INFO* item2;
	int16_t* ifl;

	item = &items[item_number];
	item->anim_number = objects[item->object_number].anim_index + 3;
	item->frame_number = anims[item->anim_number].frame_base;
	AddActiveItem(item_number);
	item->status = ITEM_ACTIVE;

	if (item->trigger_flags == 2) {
		ifl = item->item_flags;

		for (int32_t i = 0; i < level_items; i++) {
			item2 = &items[i];

			if (item2->object_number == OBELISK && i != item_number) {
				*ifl++ = i;
			}

			if (item2->object_number == ANIMATING3) {
				item->item_flags[2] = i;
			}
		}
	}
}

void InitialiseMineHelicopter(int16_t item_number) {
	ITEM_INFO* item;

	item = &items[item_number];

	if (!item->trigger_flags)
		item->mesh_bits = 0;
}

void InitialiseSmashObject(int16_t item_number) {
	ITEM_INFO* item;
	ROOM_INFO* rinfo;
	FLOOR_INFO* floor;

	item = &items[item_number];
	item->flags = 0;
	item->mesh_bits = 1;
	rinfo = &room[item->room_number];
	floor = &rinfo->floor[((item->pos.z_pos - rinfo->z) >> WALL_SHIFT) + ((item->pos.x_pos - rinfo->x) >> WALL_SHIFT) * rinfo->x_size];

	if (boxes[floor->box].overlap_index & BLOCKABLE)
		boxes[floor->box].overlap_index |= BLOCKED;
}

void InitialiseStatuePlinth(int16_t item_number) {
	ITEM_INFO* item;

	item = &items[item_number];

	if (!item->trigger_flags)
		item->mesh_bits = 1;
}

void InitialiseSmokeEmitter(int16_t item_number) {
	ITEM_INFO* item;

	item = &items[item_number];

	if (item->object_number != STEAM_EMITTER)
		return;

	if (item->trigger_flags & 8) {
		item->item_flags[0] = item->trigger_flags >> 4;

		if (!item->pos.y_rot)
			item->pos.z_pos += (CLICK_SIZE + QUARTER_CLICK_SIZE);
		else if (item->pos.y_rot == 0x4000)
			item->pos.x_pos += (CLICK_SIZE + QUARTER_CLICK_SIZE);
		else if (item->pos.y_rot == -0x4000)
			item->pos.x_pos -= (CLICK_SIZE + QUARTER_CLICK_SIZE);
		else if (item->pos.y_rot == -0x8000)
			item->pos.z_pos -= (CLICK_SIZE + QUARTER_CLICK_SIZE);
	} else if (room[item->room_number].flags & ROOM_UNDERWATER && item->trigger_flags == 1) {
		item->item_flags[0] = 20;
		item->item_flags[1] = 1;
	}
}

void InitialisePulley(int16_t item_number) {
	ITEM_INFO* item;

	item = &items[item_number];
	item->item_flags[3] = item->trigger_flags;
	item->trigger_flags = abs(item->trigger_flags);

	if (item->status == ITEM_INVISIBLE) {
		item->item_flags[1] = 1;
		item->status = ITEM_INACTIVE;
	}
}

void InitialisePickUp(int16_t item_number) {
	ITEM_INFO* item;
	int16_t* bounds;
	int16_t ocb;

	item = &items[item_number];
	ocb = item->trigger_flags & 0x3F;
	bounds = GetBoundsAccurate(item);

	if (ocb == 0 || ocb == 3 || ocb == 4)
		item->pos.y_pos -= bounds[3];

	if (item->trigger_flags & 128 && NumRPickups < MAX_RPICKUPS) {
		RPickups[NumRPickups] = item_number;
		NumRPickups++;
	}

	if (item->trigger_flags & 256)
		item->mesh_bits = 0;

	if (item->status == ITEM_INVISIBLE)
		item->flags |= IFL_TRIGGERED;
}

void CreateRope(ROPE_STRUCT* rope, PHD_VECTOR* pos, PHD_VECTOR* dir, int32_t slength, ITEM_INFO* item) {
	rope->Position = *pos;
	rope->SegmentLength = slength << 16;
	dir->x <<= (W2V_SHIFT + 2);
	dir->y <<= (W2V_SHIFT + 2);
	dir->z <<= (W2V_SHIFT + 2);
	Normalise(dir);

	for (int32_t n = 0; n < MAX_ROPE_SEGMENTS; ++n) {
		rope->Segment[n].x = (int64_t)(rope->SegmentLength * n) * dir->x >> (W2V_SHIFT + 2);
		rope->Segment[n].y = (int64_t)(rope->SegmentLength * n) * dir->y >> (W2V_SHIFT + 2);
		rope->Segment[n].z = (int64_t)(rope->SegmentLength * n) * dir->z >> (W2V_SHIFT + 2);
		rope->Velocity[n].x = 0;
		rope->Velocity[n].y = 0;
		rope->Velocity[n].z = 0;

		// FLEP's "Rope drop" (stub at 0x453542; `left` is the exe's loop
		// counter, 24 down to 1): a rope that still has to drop is built
		// bunched up under its anchor and on its way down.
		if (rope->DropTimer == 30) {
			const int32_t left = MAX_ROPE_SEGMENTS - n;
			rope->Segment[n].x = 0x6000 - (left << 10);
			rope->Segment[n].y >>= 4;
			rope->Velocity[n].x = 0x4000;
			rope->Velocity[n].y = left << 17;
			rope->Velocity[n].z = 0x4000;
		}
	}

	rope->Active = 0;
}

void InitialiseRope(int16_t item_number) {
	PHD_VECTOR RopePos, RopeDir;
	ITEM_INFO* item;
	FLOOR_INFO* floor;
	int16_t room_number;

	item = &items[item_number];
	room_number = item->room_number;
	RopePos.x = item->pos.x_pos;
	RopePos.y = item->pos.y_pos;
	RopePos.z = item->pos.z_pos;
	floor = GetFloor(RopePos.x, RopePos.y, RopePos.z, &room_number);
	RopePos.y = GetCeiling(floor, RopePos.x, RopePos.y, RopePos.z);
	RopeDir.x = 0;
	RopeDir.y = 0x4000;
	RopeDir.z = 0;
	// FLEP's "Rope drop" (stub at 0x4535F7): OCB -1 = this rope comes down
	// from the ceiling when it is triggered. Without the patch the field is 0
	// and nothing reads it.
	RopeList[nRope].DropTimer = (NGFlepExePatches()->rope_drop && item->trigger_flags == -1 &&
	                             !T4P_GETENV("T4P_DEBUG_FLEP_NO_ROPE_DROP")) ? 30 : 0;   // the env var: an A/B against the stock rope

	if (T4P_GETENV("T4P_DEBUG_FLEP_ROPE_DROP")) {
		fprintf(stderr, "FLEP_ROPE_DROP: rope %d = item %d (OCB %d): %s\n", nRope, (int32_t)item_number,
		        (int32_t)item->trigger_flags, RopeList[nRope].DropTimer ? "drops when triggered" : "hangs");
	}

	CreateRope(&RopeList[nRope], &RopePos, &RopeDir, 128, item);
	item->trigger_flags = (int16_t)nRope;
	// At work from the start, triggered or not (exe 0x453614) - RopeControl asks
	// TriggerActive every frame. Missing until log 1052, when a save of the Windows
	// original had a record for a rope nobody had triggered and the port's had none.
	AddActiveItem(item_number);
	nRope++;
}

// FLEP's "Rope drop" rebuilds a dropping rope bunched under its anchor whenever
// a level is set up, and a load sets it up: without "Save ropes" (Movement At
// The Monastery), or at the return to a level of the hub, every rope that had
// long come down came down again at each load. An error of the original, put
// right (log 1021): a rope whose item the save holds active hangs, as any rope
// does after a load. `first` ropes and rope `except` were read from the file.
void HangDroppedRopes(int32_t first, int32_t except) {
	for (int32_t i = 0; i < level_items; i++) {
		ITEM_INFO item = items[i]; // a copy: TriggerActive counts its timer down

		if (item.object_number != ROPE)
			continue;

		const int32_t r = item.trigger_flags; // the rope's index, see InitialiseRope

		if (r < first || r >= nRope || r == except || !RopeList[r].DropTimer || !TriggerActive(&item))
			continue;

		PHD_VECTOR pos = RopeList[r].Position, dir = { 0, 0x4000, 0 };
		RopeList[r].DropTimer = 0;
		CreateRope(&RopeList[r], &pos, &dir, 128, &items[i]);

		if (T4P_GETENV("T4P_DEBUG_FLEP_ROPE_DROP"))
			fprintf(stderr, "FLEP_ROPE_DROP: rope %d = item %d was down when the game was saved: hangs\n", r, i);
	}
}

void init_all_ropes() {
	for (int32_t i = 0; i < MAXIMUM_ROPES; i++) {
		RopeList[i].Active = 0;
	}

	nRope = 0;
}

void InitialiseEffects() {
	memset(spark, 0, sizeof(spark));
	memset(fire_spark, 0, sizeof(fire_spark));
	memset(smoke_spark, 0, sizeof(smoke_spark));
	memset(Gunshells, 0, sizeof(Gunshells));
	memset(Gunflashes, 0, sizeof(Gunflashes));
	memset(debris, 0, sizeof(debris));
	memset(blood, 0, sizeof(blood));
	memset(splashes, 0, sizeof(splashes));
	memset(ripples, 0, sizeof(ripples));
	memset(Bubbles, 0, sizeof(Bubbles));
	memset(Drips, 0, sizeof(Drips));
	memset(ShockWaves, 0, sizeof(ShockWaves));

	for (int32_t i = 0; i < MAX_SPARKS; i++) {
		spark[i].Dynamic = -1;
	}

	next_fire_spark = 1;
	next_smoke_spark = 0;
	next_gunshell = 0;
	next_bubble = 0;
	next_drip = 0;
	next_debris = 0;
	next_blood = 0;
	NGClearFish();   // TRNG's patch 0xFC at this place (0x452E70): the fish first
	ClearScarabs();

	for (int32_t i = 0; i < MAX_LOCUSTS; i++) {
		Locusts[i].On = 0;
	}
}

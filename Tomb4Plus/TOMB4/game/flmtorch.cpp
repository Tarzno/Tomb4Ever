#include "../tomb4/pch.h"
#include "flmtorch.h"
#include "effect2.h"
#include "../specific/function_stubs.h"
#include "sound.h"
#include "lara_states.h"
#include "objects.h"
#include "collide.h"
#include "switch.h"
#include "items.h"
#include "laraflar.h"
#include "delstuff.h"
#include "larafire.h"
#include "../specific/3dmath.h"
#include "draw.h"
#include "../specific/input.h"
#include "laramisc.h"
#include "lara.h"
#include "control.h"
#include "tomb4fx.h"
#include "../tomb4/tomb4plus/t4plus_objects.h"
#include "../specific/file.h"
#include "trng/trng_kitten.h"
#include "trng/trng_flep_patches.h"
#include "trng/trng_script_parser.h"   // NG_STATIC_OCB_SCALE

static int16_t FireBounds[12] = { 0, 0, 0, 0, 0, 0, -1820, 1820, -5460, 5460, -1820, 1820 };
static ITEM_INFO* TorchItem = 0;

void TriggerTorchFlame(int16_t item_number, int32_t node) {
	SPARKS* sptr;

	sptr = &spark[GetFreeSpark()];
	sptr->On = 1;
	sptr->sR = 255;
	sptr->sG = (GetRandomControl() & 0x1F) + 48;
	sptr->sB = 48;
	sptr->dR = (GetRandomControl() & 0x3F) + 192;
	sptr->dG = (GetRandomControl() & 0x3F) + 128;
	sptr->dB = 32;
	sptr->FadeToBlack = 8;
	sptr->ColFadeSpeed = (GetRandomControl() & 3) + 12;
	sptr->TransType = 2;
	sptr->Life = (GetRandomControl() & 7) + 24;
	sptr->sLife = sptr->Life;
	sptr->x = (GetRandomControl() & 0xF) - 8;
	sptr->y = 0;
	sptr->z = (GetRandomControl() & 0xF) - 8;
	sptr->Xvel = (GetRandomControl() & 0xFF) - 128;
	sptr->Yvel = -16 - (GetRandomControl() & 0xF);
	sptr->Zvel = (GetRandomControl() & 0xFF) - 128;
	sptr->Friction = 5;
	sptr->Flags = SF_ATTACHEDNODE | SF_UNUSED2 | SF_ITEM | SF_ROTATE | SF_DEF | SF_SCALE;
	sptr->RotAng = GetRandomControl() & 0xFFF;

	if (GetRandomControl() & 1)
		sptr->RotAdd = -16 - (GetRandomControl() & 0xF);
	else
		sptr->RotAdd = (GetRandomControl() & 0xF) + 16;

	sptr->Gravity = -16 - (GetRandomControl() & 0x1F);
	sptr->NodeNumber = (uint8_t)node;
	sptr->MaxYvel = -16 - (GetRandomControl() & 7);
	sptr->FxObj = (uint8_t)item_number;
	sptr->Scalar = 1;
	sptr->Size = (GetRandomControl() & 0x1F) + 80;
	sptr->sSize = sptr->Size;
	sptr->dSize = sptr->Size >> 3;
	SoundEffect(SFX_LOOP_FOR_SMALL_FIRES, &items[item_number].pos, SFX_DEFAULT);
}

void FireCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	ITEM_INFO* item;
	int16_t rot;

	item = &items[item_number];

	if (lara.gun_type == WEAPON_TORCH && lara.gun_status == LG_READY && !lara.left_arm.lock && (item->status & 1) != lara.LitTorch &&
	        item->timer != -1 && input & IN_ACTION && l->current_anim_state == AS_STOP && l->anim_number == LARA_ANIM_BREATH && !l->gravity_status) {
		rot = item->pos.y_rot;

		if (item->object_number == FLAME_EMITTER) {
			FireBounds[0] = -CLICK_SIZE;
			FireBounds[1] = CLICK_SIZE;
			FireBounds[2] = 0;
			FireBounds[3] = BLOCK_SIZE;
			FireBounds[4] = -(HALF_BLOCK_SIZE + CLICK_SIZE + (QUARTER_CLICK_SIZE / 2));
			FireBounds[5] = (HALF_BLOCK_SIZE + CLICK_SIZE + (QUARTER_CLICK_SIZE / 2));
		} else if (item->object_number == FLAME_EMITTER2) {
			FireBounds[0] = -CLICK_SIZE;
			FireBounds[1] = CLICK_SIZE;
			FireBounds[2] = 0;
			FireBounds[3] = BLOCK_SIZE;
			FireBounds[4] = -(HALF_BLOCK_SIZE + QUARTER_CLICK_SIZE) - 24;	// -600 (0x41F494; the decomp -552 - log 1057)
			FireBounds[5] = (HALF_BLOCK_SIZE + QUARTER_CLICK_SIZE) + 24;
		} else if (item->object_number == SPRINKLER) {
			FireBounds[0] = -CLICK_SIZE;
			FireBounds[1] = CLICK_SIZE;
			FireBounds[2] = 0;
			FireBounds[3] = BLOCK_SIZE;
			FireBounds[4] = -(CLICK_SIZE + HALF_CLICK_SIZE);
			FireBounds[5] = 0;
		}

		item->pos.y_rot = l->pos.y_rot;

		if (TestLaraPosition(FireBounds, item, l)) {
			if (item->object_number == SPRINKLER)
				l->anim_number = LARA_ANIM_LIGHT_TORCH4;
			else {
				// Plugin_Kitten's 0x41F525 binary hook overwrites exactly this
				// write with `item_flags[3] = 0`: in Kitten Adventure the torch
				// is a crystal-sampling device, so the lighting animation must
				// complete WITHOUT leaving the torch lit (LaraTorch copies this
				// flag into lara.LitTorch when the animation ends).
				l->item_flags[3] = NGKittenPluginPresent() ? 0 : 1;
				l->anim_number = int16_t((abs(l->pos.y_pos - item->pos.y_pos) >> 8) + LARA_ANIM_LIGHT_TORCH1);
			}

			l->current_anim_state = AS_CONTROLLED;
			l->frame_number = anims[l->anim_number].frame_base;
			lara.flare_control_left = 0;
			lara.left_arm.lock = 3;
			lara.GeneralPtr = item_number;
		}

		item->pos.y_rot = rot;
	}

	if (lara.GeneralPtr == item_number && item->status != ITEM_ACTIVE && l->current_anim_state == AS_CONTROLLED &&
	        l->anim_number >= LARA_ANIM_LIGHT_TORCH1 && l->anim_number <= LARA_ANIM_LIGHT_TORCH5 && l->frame_number - anims[l->anim_number].frame_base == 40) {
		if (item->object_number == SPRINKLER) {
			l->item_flags[3] = 0;
			lara.LitTorch = 0;
		}

		// The ignition's trigger test accepts EVERY trigger type on the
		// emitter's sector, matching the real engine's torch context global
		// (see TestTriggers' heavy default case).
		FireTriggerTest = true;
		TestTriggersAtXYZ(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, 1, item->flags & IFL_CODEBITS);
		FireTriggerTest = false;
		item->flags |= IFL_CODEBITS;
		item->item_flags[3] = 0;
		item->status = ITEM_ACTIVE;
		AddActiveItem(item_number);
	}
}

void DoFlameTorch() {
	PHD_VECTOR pos;

	switch (lara.left_arm.lock) {
		case 0:	//holding it

			if (lara.request_gun_type != lara.gun_type) {
				lara.left_arm.lock = 2;	//drop it
				lara.left_arm.frame_number = 31;
				lara.left_arm.anim_number = objects[TORCH_ANIM].anim_index + 2;
			} else if (input & IN_DRAW && !lara_item->gravity_status && !lara_item->fallspeed && lara_item->current_anim_state != AS_COMPRESS &&
			           lara_item->current_anim_state != AS_UPJUMP && lara_item->current_anim_state != AS_FORWARDJUMP &&
			           lara_item->current_anim_state != AS_BACKJUMP && lara_item->current_anim_state != AS_RIGHTJUMP &&
			           lara_item->current_anim_state != AS_LEFTJUMP || lara.water_status == LW_UNDERWATER) {
				lara.left_arm.lock = 1;	//throw it
				lara.left_arm.frame_number = 1;
				lara.left_arm.anim_number = objects[TORCH_ANIM].anim_index + 1;

				if (lara.water_status == LW_UNDERWATER)
					lara.LitTorch = 0;
			}

			break;

		case 1:	//throwing it

			if (lara.left_arm.frame_number < 12 && lara_item->gravity_status) {
				lara.left_arm.lock = 0;	//keep holding it
				lara.left_arm.frame_number = 0;
				lara.left_arm.anim_number = objects[TORCH_ANIM].anim_index;
			} else {
				lara.left_arm.frame_number++;

				if (lara.left_arm.frame_number == 27) {
					lara.flare_control_left = 0;
					lara.LitTorch = 0;
					lara.left_arm.lock = 0;
					lara.gun_type = lara.last_gun_type;
					lara.request_gun_type = WEAPON_NONE;
					lara.gun_status = LG_NO_ARMS;
				} else if (lara.left_arm.frame_number == 12) {
					lara.mesh_ptrs[LM_LHAND] = meshes[objects[T4PlusGetLaraSlotID()].mesh_index + LM_LHAND * 2];
					CreateFlare(BURNING_TORCH_ITEM, 1);
				}
			}

			break;

		case 2:	//dropping it (when pulling out a weapon)

			lara.left_arm.frame_number++;

			if (lara.left_arm.frame_number == 41) {
				lara.flare_control_left = 0;
				lara.LitTorch = 0;
				lara.left_arm.lock = 0;
				lara.last_gun_type = WEAPON_NONE;
				lara.gun_type = WEAPON_NONE;
				lara.gun_status = LG_NO_ARMS;
			} else if (lara.left_arm.frame_number == 36) {
				lara.mesh_ptrs[LM_LHAND] = meshes[objects[T4PlusGetLaraSlotID()].mesh_index + LM_LHAND * 2];
				CreateFlare(BURNING_TORCH_ITEM, 0);
			}

			break;

		case 3:	//lighting it

			if (lara_item->current_anim_state != AS_CONTROLLED) {
				lara.LitTorch = lara_item->item_flags[3];
				lara.flare_control_left = 1;
				lara.left_arm.lock = 0;
				lara.left_arm.frame_number = 0;
				lara.left_arm.anim_number = objects[TORCH_ANIM].anim_index;
			}

			break;
	}

	if (lara.flare_control_left)
		lara.gun_status = LG_READY;

	lara.left_arm.frame_base = anims[lara.left_arm.anim_number].frame_ptr;

	if (lara.LitTorch) {
		pos.x = -(QUARTER_CLICK_SIZE / 2);
		pos.y = QUARTER_CLICK_SIZE;
		pos.z = CLICK_SIZE;
		GetLaraJointPos(&pos, LMX_HAND_L);
		TriggerDynamic(pos.x, pos.y, pos.z, 12 - (GetRandomControl() & 1), (GetRandomControl() & 0x3F) + 192, (GetRandomControl() & 0x1F) + 96, 0);

		// FLEP 0x41F8EA: a particle every frame instead of every 8th.
		if (!(wibble & 7) || NGFlepExePatches()->torch_flame_every_frame_held)
			TriggerTorchFlame(int16_t(lara_item - items), 0);

		TorchItem = lara_item;
	}
}

void GetFlameTorch() {
	if (lara.gun_type == WEAPON_FLARE)
		CreateFlare(FLARE_ITEM, 0);

	lara.request_gun_type = WEAPON_TORCH;
	lara.gun_type = WEAPON_TORCH;
	lara.flare_control_left = 1;
	lara.left_arm.anim_number = objects[TORCH_ANIM].anim_index;
	lara.gun_status = LG_READY;
	lara.left_arm.lock = 0;
	lara.left_arm.frame_number = 0;
	lara.left_arm.frame_base = anims[objects[TORCH_ANIM].anim_index].frame_ptr;
	lara.mesh_ptrs[LM_LHAND] = meshes[objects[TORCH_ANIM].mesh_index + LM_LHAND * 2];
}

void FlameTorchControl(int16_t item_number) {
	ITEM_INFO** itemlist;
	MESH_INFO** meshlist;
	ITEM_INFO* item;
	STATIC_INFO* sinfo;
	PHD_3DPOS pos;
	int32_t x, y, z, xv, yv, zv;

	item = &items[item_number];

	if (item->fallspeed)
		item->pos.z_rot += DEGREES_TO_ROTATION(5);
	else if (!item->speed) {
		item->pos.x_rot = 0;
		item->pos.z_rot = 0;
	}

	x = item->pos.x_pos;
	y = item->pos.y_pos;
	z = item->pos.z_pos;
	xv = item->speed * phd_sin(item->pos.y_rot) >> W2V_SHIFT;
	zv = item->speed * phd_cos(item->pos.y_rot) >> W2V_SHIFT;
	item->pos.x_pos += xv;
	item->pos.z_pos += zv;

	if (room[item->room_number].flags & ROOM_UNDERWATER) {
		item->fallspeed += (5 - item->fallspeed) / 2;
		item->speed += (5 - item->speed) / 2;

		if (item->item_flags[3])
			item->item_flags[3] = 0;
	} else
		item->fallspeed += 6;

	yv = item->fallspeed;
	item->pos.y_pos += yv;
	DoProperDetection(item_number, x, y, z, xv, yv, zv);
	itemlist = (ITEM_INFO**)&tsv_buffer[0];
	meshlist = (MESH_INFO**)&tsv_buffer[1024];

	if (GetCollidedObjects(item, 0, 1, itemlist, meshlist, 0)) {
		mycoll.enable_baddie_push = true;

		// A push that ends inside a wall puts the pushed thing back to `coll->old` (ItemPushLara, ItemPushLaraStatic).
		// The record is Lara's own, so the exe (0x41FB34, 0x41FB65; 0x447632) sets a torch down where LARA stands, in
		// mid-air and through walls. Here it goes back to where the torch itself was, and Lara's record is left alone.
		const auto laras_old = mycoll.old;
		static const bool as_the_exe = T4P_GETENV("T4P_DEBUG_TORCH_PUSH_EXE") != NULL;

		if (!as_the_exe) {
			mycoll.old.x = x;
			mycoll.old.y = y;
			mycoll.old.z = z;
		}

		if (itemlist[0]) {
			if (!objects[itemlist[0]->object_number].intelligent)
				ObjectCollision(int16_t(itemlist[0] - items), item, &mycoll);
		} else {
			sinfo = &static_objects[meshlist[0]->static_number];
			pos.x_pos = meshlist[0]->x;
			pos.y_pos = meshlist[0]->y;
			pos.z_pos = meshlist[0]->z;
			pos.y_rot = meshlist[0]->y_rot;

			// TRNG (patch 0x121 at 0x41FB92, 1.3.0.7 0x100d9e0f): pushed off a static scaled by
			// its OCB at its scaled size (log 1060).
			int16_t* box = (int16_t*)&sinfo->x_minc;
			int16_t scaled[6];

			if (meshlist[0]->Flags & NG_STATIC_OCB_SCALE) {
				const int32_t units = meshlist[0]->Flags & NG_STATIC_OCB_SCALE_MASK;

				if (units > 0 && units != NG_STATIC_OCB_SCALE_IDENTITY) {
					for (int32_t b = 0; b < 6; b++)
						scaled[b] = (int16_t)(((int32_t)box[b] * units) / NG_STATIC_OCB_SCALE_IDENTITY);

					box = scaled;
				}
			}

			ItemPushLaraStatic(item, box, &pos, &mycoll);
		}

		if (!as_the_exe)
			mycoll.old = laras_old;

		item->speed >>= 1;
	}

	if (item->item_flags[3]) {
		TriggerDynamic(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, 12 - (GetRandomControl() & 1),
		               (GetRandomControl() & 0x3F) + 192, (GetRandomControl() & 0x1F) + 96, 0);

		// FLEP 0x41FBFF: likewise for a torch lying on the floor.
		if (!(wibble & 7) || NGFlepExePatches()->torch_flame_every_frame_floor)
			TriggerTorchFlame(item_number, 1);

		TorchItem = item;
	}
}

// Where a torch that has come to rest is DRAWN; its position, which the pickup, the savegame and the burning floors go
// by, stays the exe's. The exe draws it level at that position, and the position is on the floor while the mesh reaches
// below its origin (by 20 of its 56 units in most levels): a part of it is in the ground, and on a slope one end goes
// straight into the hill. Here it lies on the ground with its lowest point and leans with the slope, as a thrown flare
// rests on it (DrawFlareInAir). One that lies anywhere but on the floor - on a pedestal, in a holder - is left alone.
PHD_3DPOS FlameTorchDrawnPos(ITEM_INFO* item) {
	PHD_3DPOS drawn = item->pos;
	static const bool as_the_exe = T4P_GETENV("T4P_DEBUG_TORCH_DRAW_EXE") != NULL;

	if (as_the_exe || item->fallspeed || item->anim_number < 0 || item->anim_number >= num_anims)
		return drawn;

	const MESH_DATA* mesh = (MESH_DATA*)meshes[objects[BURNING_TORCH_ITEM].mesh_index];

	if (!mesh || !mesh->Buffer || mesh->nVerts <= 0)
		return drawn;

	const int16_t* frame = GetBestFrame(item);
	float low = -32768.0F, front = -32768.0F, rear = 32767.0F;

	for (int32_t i = 0; i < mesh->nVerts; i++) {
		low = fmaxf(low, mesh->Buffer[i].y);
		front = fmaxf(front, mesh->Buffer[i].z);
		rear = fminf(rear, mesh->Buffer[i].z);
	}

	low += frame[7];
	front += frame[8];
	rear += frame[8];

	// GetHeight answers in globals too; whoever asked before this drawing still finds the own answer there.
	int16_t* const was_trigger_index = trigger_index;
	const int32_t was_height_type = height_type, was_tiltxoff = tiltxoff, was_tiltyoff = tiltyoff;
	const int32_t was_on_object = OnObject, was_bridge_slide = NGBridgeSlide;
	const float sin_yaw = (float)phd_sin(item->pos.y_rot) / (1 << W2V_SHIFT);
	const float cos_yaw = (float)phd_cos(item->pos.y_rot) / (1 << W2V_SHIFT);

	// The floor `along` in front of the torch's origin and `across` to its right, seen from the origin; nothing steeper
	// than a thing can lie on: a wall, a step or an edge counts as level ground.
	auto ground = [&](float along, float across) {
		const int32_t x = item->pos.x_pos + (int32_t)(along * sin_yaw + across * cos_yaw);
		const int32_t z = item->pos.z_pos + (int32_t)(along * cos_yaw - across * sin_yaw);
		int16_t room_number = item->room_number;
		FLOOR_INFO* floor = GetFloor(x, item->pos.y_pos - CLICK_SIZE, z, &room_number);
		const int32_t height = GetHeight(floor, x, item->pos.y_pos - CLICK_SIZE, z);

		if (height == NO_HEIGHT || fabsf((float)(height - item->pos.y_pos)) > fmaxf(fabsf(along), fabsf(across)) * 0.6F + 8.0F)
			return 0.0F;

		return (float)(height - item->pos.y_pos);
	};

	int16_t room_number = item->room_number;
	FLOOR_INFO* floor = GetFloor(item->pos.x_pos, item->pos.y_pos - CLICK_SIZE, item->pos.z_pos, &room_number);
	const int32_t under = GetHeight(floor, item->pos.x_pos, item->pos.y_pos - CLICK_SIZE, item->pos.z_pos);

	if (under != NO_HEIGHT && abs(under - item->pos.y_pos) <= 8) {
		float lift = low;

		if (!item->speed && front - rear > 32.0F) {
			const float ground_front = ground(front, 0.0F), ground_rear = ground(rear, 0.0F);
			const float rise = (ground_front - ground_rear) / (front - rear);
			const float roll = (ground(0.0F, 32.0F) - ground(0.0F, -32.0F)) / 64.0F;
			float above = 0.0F;

			// A ridge between the two ends carries it.
			for (int32_t i = 1; i < 4; i++) {
				const float along = rear + (front - rear) * i / 4;
				above = fmaxf(above, ground_rear + rise * (along - rear) - ground(along, 0.0F));
			}

			drawn.x_rot = (int16_t)(-atanf(rise) * 32768.0F / (float)M_PI);
			drawn.z_rot = (int16_t)(atanf(roll) * 32768.0F / (float)M_PI);
			lift = low * sqrtf(1.0F + rise * rise + roll * roll) + above - (ground_rear - rise * rear);
		}

		drawn.y_pos -= (int32_t)ceilf(lift);
	}

	trigger_index = was_trigger_index;
	height_type = was_height_type;
	tiltxoff = was_tiltxoff;
	tiltyoff = was_tiltyoff;
	OnObject = was_on_object;
	NGBridgeSlide = was_bridge_slide;

	if (T4P_GETENV("T4P_DEBUG_TORCH_DRAWN"))
		fprintf(stderr, "TORCHDRAWN: gc=%u item=%d pos=(%d,%d,%d) drawn y=%d x_rot=%.1f z_rot=%.1f mesh low=%.0f rear=%.0f front=%.0f\n",
		        (uint32_t)GlobalCounter, (int32_t)(item - items), item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, drawn.y_pos,
		        drawn.x_rot * 360.0 / 65536, drawn.z_rot * 360.0 / 65536, low, rear, front);

	return drawn;
}

void DrawFlameTorch(ITEM_INFO* item) {
	const PHD_3DPOS placed = item->pos;

	item->pos = FlameTorchDrawnPos(item);
	DrawAnimatingItem(item);
	item->pos = placed;
}

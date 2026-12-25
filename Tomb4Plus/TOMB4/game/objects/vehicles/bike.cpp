#include "../../../tomb4/pch.h"
#include "bike.h"
#include "../../trng/trng_vehicle_collision.h"
#include "jeep.h"
#include "../../../specific/function_stubs.h"
#include "../../../specific/specificfx.h"
#include "../../sphere.h"
#include "../../camera.h"
#include "../../objects.h"
#include "../../control.h"
#include "../../../specific/3dmath.h"
#include "../../draw.h"
#include "../../../specific/output.h"
#include "../../effect2.h"
#include "../../lara1gun.h"
#include "../../tomb4fx.h"
#include "../../items.h"
#include "../../sound.h"
#include "../../lara_states.h"
#include "../../delstuff.h"
#include "../../laraflar.h"
#include "../../collide.h"
#include "../../effects.h"
#include "../../debris.h"
#include "../../lara.h"
#include "../../../specific/input.h"
#include "../../trng/trng_akyvmix.h"
#include "../../trng/trng.h"
#include "../../newinv.h"
#include "../../savegame.h"
#include "../../gameflow.h"
#include "../../../tomb4/mod_config.h"
#include "../../trng/trng_script_parser.h"   // ng_script_is_trng
#include "../../../tomb4/tomb4plus/t4plus_objects.h"
#include "../../../specific/file.h"
#include "../../trng/trng_flep_patches.h"
#include "../../box.h"
#include "../../trng/trng_flep_patches.h"

static ITEM_INFO* GlobalBikeItem;
static int32_t bikefspeed = 0;
static int16_t broomies[22];
static int8_t dont_exit_bike = 0;

void InitialiseBike(int16_t item_number) {
	ITEM_INFO* item;
	BIKEINFO* bike;

	item = &items[item_number];
	bike = (BIKEINFO*)game_malloc(sizeof(BIKEINFO));
	item->data = bike;
	bike->velocity = 0;
	bike->bike_turn = 0;
	bike->pitch2 = 0;
	bike->move_angle = item->pos.y_rot;
	bike->rot_thing = 0;
	bike->extra_rotation = 0;
	bike->flags &= 0xFE00;
	bike->light_intensity = 0;
	bike->right_front_wheelrot = 0;
	bike->right_back_wheelrot = 0;
	bike->left_wheelrot = 0;
	item->mesh_bits = 1015;
	GlobalBikeItem = item;
}

// Which vehicle's speedometer is on screen.
//
// Stock tomb4 (0x463DB0 for the bike, 0x4665C0 for the jeep) asks one thing:
// is Lara riding ANYTHING. So every bike and every jeep being drawn puts its own
// dial in the corner while she rides - the bike's on top of the jeep's when both
// are in view. TRNG replaces the first test of both routines (numeric patches
// 0x99 and 0x98, "patch per controllare che veicolo sia proprio moto" / "per
// verifica veicolo effettivo"; installed at run time, always), and the two
// generations of the DLL do it differently:
//
//   1.2.2.6 (0x100a42fd / 0x100a4310), 1.2.2.7 (0x100c0d46 / 0x100c0d59): by the
//   slot of the vehicle Lara RIDES (helper 0x100b993f: items[lara.vehicle]
//   .object_number, 0xFFFF on foot). Jeep: that slot is JEEP -> dial, else
//   nothing. Bike: that slot is MOTORBIKE -> dial and beam, else the beam only.
//
//   1.3.0.7 (0x100d68d6 / 0x100d68ec): by the slot of the item being DRAWN.
//   Jeep: the item is a JEEP -> dial, and that is the whole test - "is Lara
//   riding" is gone, so a parked jeep in view shows its dial. Bike: the item is
//   not a MOTORBIKE -> the beam only; it is one and Lara is on foot -> nothing,
//   not even the beam; it is one and she rides -> dial and beam.
//   The jeep half is an ERROR of that build, corrected here: a dial needs Lara on a
//   vehicle (log 1017). Paolone's next one, 1.3.1.0, has the missing test in patch
//   0x98, and a frame of the original shows none: Challenge of the Highpriest opens
//   on a parked jeep, and the port had its gauge on screen from the first second.
//
// The slots are the DLL's literals (31 and 32), not the manifest's. No build
// between 1.2.2.7 and 1.3.0.7 is installed; the line is drawn at 1.3.0.0.
// T4P_DEBUG_STOCK_VEHICLE_EXTRAS=1 draws the stock way for an A/B. Log 762.
enum { VEHICLE_EXTRAS_STOCK, VEHICLE_EXTRAS_TRNG_BY_RIDDEN_SLOT, VEHICLE_EXTRAS_TRNG_BY_DRAWN_SLOT };

static int32_t VehicleExtrasRule() {
	if (!ng_script_is_trng || T4P_GETENV("T4P_DEBUG_STOCK_VEHICLE_EXTRAS"))
		return VEHICLE_EXTRAS_STOCK;
	return is_mod_trng_version_equal_or_greater_than_target(1, 3, 0, 0) ? VEHICLE_EXTRAS_TRNG_BY_DRAWN_SLOT
	                                                                    : VEHICLE_EXTRAS_TRNG_BY_RIDDEN_SLOT;
}

bool VehicleSpeedoIsDrawn(ITEM_INFO* item, int32_t vehicle_slot) {
	const bool riding = lara.vehicle != NO_ITEM;
	switch (VehicleExtrasRule()) {
	case VEHICLE_EXTRAS_TRNG_BY_RIDDEN_SLOT:
		return riding && items[lara.vehicle].object_number == vehicle_slot;
	case VEHICLE_EXTRAS_TRNG_BY_DRAWN_SLOT:
		return item->object_number == vehicle_slot && riding;
	default:
		return riding;
	}
}

void DrawBikeExtras(ITEM_INFO* item) {
	if (VehicleSpeedoIsDrawn(item, MOTORBIKE))
		DrawBikeSpeedo(phd_winwidth - QUARTER_CLICK_SIZE, phd_winheight - (QUARTER_CLICK_SIZE / 4), ((BIKEINFO*)item->data)->velocity, 0x8000, 0xC000, 32, 0);

	// 1.3.0.7: a MOTORBIKE item with Lara on foot returns before the beam.
	if (VehicleExtrasRule() == VEHICLE_EXTRAS_TRNG_BY_DRAWN_SLOT && item->object_number == MOTORBIKE && lara.vehicle == NO_ITEM)
		return;

	MOD_LEVEL_MISC_INFO* misc_info = get_game_mod_level_misc_info(gfCurrentLevel);
	if (!misc_info->disable_motorbike_headlights)
		DrawBikeBeam(GlobalBikeItem);
}

void TriggerBikeBeam(ITEM_INFO* item) {
	BIKEINFO* bike;
	PHD_VECTOR s;
	PHD_VECTOR d;
	int32_t intensity;

	// TRNG's patch 0xEE at the head of this routine (exe 0x4639F0): no beam
	// for a MOTORBIKE (slot 31) whose OCB has bit 1.
	if (ng_script_is_trng && item->object_number == MOTORBIKE && (item->trigger_flags & 1))
		return;

	bike = (BIKEINFO*)item->data;
	s.x = 0;
	s.y = -470;
	s.z = 1836;
	GetJointAbsPosition(item, &s, 0);
	d.x = 0;
	d.y = -470;
	d.z = 20780;
	GetJointAbsPosition(item, &d, 0);
	intensity = (bike->light_intensity << 1) - (GetRandomControl() & 0xF);

	if (intensity > 0)
		LaraTorch(&s, &d, item->pos.y_rot, intensity);
	else
		bLaraTorch = 0;
}

int32_t GetOnBike(int16_t item_number, COLL_INFO* coll) {
	ITEM_INFO* item;
	int32_t dx, dz;
	int16_t room_number, rot;

	item = &items[item_number];

	if (item->flags & IFL_INVISIBLE || lara.gun_status != LG_NO_ARMS || lara_item->gravity_status)
		return 0;

	int16_t nitrous_oxide_feeder_slot = get_game_mod_level_objects_info(gfCurrentLevel)->nitrous_oxide_feeder_slot;

	if (abs(item->pos.y_pos - lara_item->pos.y_pos) > CLICK_SIZE
	        || !(input & IN_ACTION) && GLOBAL_inventoryitemchosen != nitrous_oxide_feeder_slot)
		return 0;

	dx = lara_item->pos.x_pos - item->pos.x_pos;
	dz = lara_item->pos.z_pos - item->pos.z_pos;

	if (SQUARE(dx) + SQUARE(dz) > 170000)
		return 0;

	room_number = item->room_number;

	if (GetHeight(GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number),
	              item->pos.x_pos, item->pos.y_pos, item->pos.z_pos) < -32000)
		return 0;

	rot = int16_t(phd_atan(item->pos.z_pos - lara_item->pos.z_pos, item->pos.x_pos - lara_item->pos.x_pos) - item->pos.y_rot);

	if (rot > -DEGREES_TO_ROTATION(45) && rot < DEGREES_TO_ROTATION(135))
		return 0;

	rot = lara_item->pos.y_rot - item->pos.y_rot;

	if (rot <= -(DEGREES_TO_ROTATION(135) + 16) || rot >= -(DEGREES_TO_ROTATION(45) + 16))
		return 0;

	return 1;
}

void DrawBikeBeam(ITEM_INFO* item) {
	BIKEINFO* bike;
	OBJECT_INFO* obj;
	int16_t** meshpp;
	int32_t* bone;
	int16_t* frm[2];
	int16_t* rot;
	int32_t frac, rate, bounds, r, g, b;
	int16_t* rot2;

	// T4Plus: Animation safety check
	if (item->anim_number < 0 || item->anim_number >= num_anims) {
		return;
	}

	bike = (BIKEINFO*)item->data;

	// TRNG's patch 0xEF at the head of this routine (exe 0x463BD0): an item
	// whose OCB has bit 1 gets no cone - the motorbike's "no headlight".
	if (ng_script_is_trng && (item->trigger_flags & 1))
		return;

	if (!bike->light_intensity)
		return;

	frac = GetFrames(item, frm, &rate);
	phd_PushMatrix();
	phd_TranslateAbs(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
	phd_RotYXZ(item->pos.y_rot, item->pos.x_rot, item->pos.z_rot);
	bounds = S_GetObjectBounds(frm[0]);

	if (bounds) {
		CalculateObjectLighting(item, frm[0]);
		// FLEP's vertex shader subject (0x463C4B / 0x463CCE, log 898): the slot,
		// and the loop's count from 0 - so the beam, mesh 3, is the patch's
		// mesh 2.
		NGFlepVSSubject(item->object_number, -1);
		bounds = 1;
		obj = &objects[item->object_number];
		meshpp = &meshes[obj->mesh_index];
		meshpp += 2;
		bone = &bones[obj->bone_index];

		if (frac) {
			InitInterpolate(frac, rate);
			phd_TranslateRel_ID(frm[0][6], frm[0][7], frm[0][8], frm[1][6], frm[1][7], frm[1][8]);

			rot = frm[0] + 9;
			rot2 = frm[1] + 9;
			gar_RotYXZsuperpack_I(&rot, &rot2, 0);

			for (int32_t i = 0; i < obj->nmeshes - 1; i++) {
				NGFlepVSSubject(item->object_number, i);
				if (bone[0] & POP_BONE_FLAG)
					phd_PopMatrix_I();

				if (bone[0] & PUSH_BONE_FLAG)
					phd_PushMatrix_I();

				phd_TranslateRel_I(bone[1], bone[2], bone[3]);
				gar_RotYXZsuperpack_I(&rot, &rot2, 0);

				if (i == 2) {
					r = bike->light_intensity;
					g = bike->light_intensity;
					b = bike->light_intensity;

					if (bike->light_intensity >= 127) {
						r = bike->light_intensity + (GetRandomDraw() & 0xF) - 32;
						g = r;
						b = r;
					}

					GlobalAmbient = RGBA(r, g, b, 255);
					phd_PutPolygons_I(meshpp[0], -1);
				}

				bone += 4;
				meshpp += 2;
			}
		} else {
			phd_TranslateRel(frm[0][6], frm[0][7], frm[0][8]);
			rot = frm[0] + 9;
			gar_RotYXZsuperpack(&rot, 0);

			for (int32_t i = 0; i < obj->nmeshes - 1; i++) {
				NGFlepVSSubject(item->object_number, i);
				if (bone[0] & POP_BONE_FLAG)
					phd_PopMatrix();

				if (bone[0] & PUSH_BONE_FLAG)
					phd_PushMatrix();

				phd_TranslateRel(bone[1], bone[2], bone[3]);
				gar_RotYXZsuperpack(&rot, 0);

				if (i == 2) {
					r = bike->light_intensity;
					g = bike->light_intensity;
					b = bike->light_intensity;

					if (bike->light_intensity >= 127) {
						r = bike->light_intensity + (GetRandomDraw() & 0xF) - 32;
						g = r;
						b = r;
					}

					GlobalAmbient = RGBA(r, g, b, 255);
					phd_PutPolygons(meshpp[0], -1);
				}

				bone += 4;
				meshpp += 2;
			}
		}
	}

	phd_PopMatrix();
}

static void TriggerExhaustSmoke(int32_t x, int32_t y, int32_t z, int16_t angle, int32_t velocity, int32_t thing) {
	SPARKS* sptr;

	sptr = &spark[GetFreeSpark()];
	sptr->On = 1;
	sptr->dR = 96;
	sptr->dG = 96;
	sptr->dB = 128;
	sptr->sR = 0;
	sptr->sG = 0;
	sptr->sB = 0;

	if (thing) {
		sptr->dR = uint8_t((96 * velocity) >> 5);
		sptr->dG = uint8_t((96 * velocity) >> 5);
		sptr->dB = uint8_t((128 * velocity) >> 5);
	}

	sptr->ColFadeSpeed = 4;
	sptr->FadeToBlack = 4;
	sptr->Life = uint8_t((GetRandomControl() & 3) - (velocity >> 12) + 20);
	sptr->sLife = sptr->Life;

	if (sptr->Life < 9) {
		sptr->Life = 9;
		sptr->sLife = 9;
	}

	sptr->TransType = 2;
	sptr->x = (GetRandomControl() & 0xF) + x - 8;
	sptr->y = (GetRandomControl() & 0xF) + y - 8;
	sptr->z = (GetRandomControl() & 0xF) + z - 8;
	sptr->Xvel = velocity * phd_sin(angle) >> 16;
	sptr->Yvel = -8 - (GetRandomControl() & 7);
	sptr->Zvel = velocity * phd_cos(angle) >> 16;
	sptr->Friction = 4;

	if (GetRandomControl() & 1) {
		sptr->Flags = SF_SCALE | SF_DEF | SF_ROTATE | SF_UNUSED2;
		sptr->RotAng = GetRandomControl() & 0xFFF;

		if (GetRandomControl() & 1)
			sptr->RotAdd = -24 - (GetRandomControl() & 7);
		else
			sptr->RotAdd = (GetRandomControl() & 7) + 24;
	} else
		sptr->Flags = SF_SCALE | SF_DEF | SF_UNUSED2;

	sptr->Scalar = 1;
	sptr->Def = (uint8_t)objects[T4PlusGetDefaultSpritesSlotID()].mesh_index;
	sptr->Gravity = -4 - (GetRandomControl() & 3);
	sptr->MaxYvel = -8 - (GetRandomControl() & 7);
	sptr->dSize = uint8_t((GetRandomControl() & 7) + (velocity >> 7) + 32);
	sptr->sSize = sptr->dSize >> 1;
	sptr->Size = sptr->dSize >> 1;
}

void T4PlusTriggerBikeExhaustSmoke(int32_t x, int32_t y, int32_t z, int16_t angle, int32_t velocity, int32_t thing) {
	TriggerExhaustSmoke(x, y, z, angle, velocity, thing);
}

static int32_t CanGetOff(int16_t num) {	//always called with num = 1
	ITEM_INFO* item;
	FLOOR_INFO* floor;
	int32_t x, y, z, h, c;
	int16_t yrot, room_number;

	item = &items[lara.vehicle];
	yrot = item->pos.y_rot + 0x4000;	//right side
	x = item->pos.x_pos + (HALF_BLOCK_SIZE * phd_sin(yrot) >> W2V_SHIFT);
	y = item->pos.y_pos;
	z = item->pos.z_pos + (HALF_BLOCK_SIZE * phd_cos(yrot) >> W2V_SHIFT);
	room_number = item->room_number;
	floor = GetFloor(x, y, z, &room_number);
	h = GetHeight(floor, x, y, z);

	if (height_type == BIG_SLOPE || height_type == DIAGONAL || h == NO_HEIGHT)
		return 0;

	if (abs(h - item->pos.y_pos) > 272)
		return 0;

	c = GetCeiling(floor, x, y, z);

	if (c - item->pos.y_pos > -((HALF_BLOCK_SIZE + CLICK_SIZE) - 6) || h - c < ((HALF_BLOCK_SIZE + CLICK_SIZE) - 6))
		return 0;

	x = item->pos.x_pos + (HALF_CLICK_SIZE * phd_sin(yrot) >> W2V_SHIFT);
	y = item->pos.y_pos;
	// phd_cos, not phd_sin: this probe is meant to sit half a click to the
	// bike's right, the same direction as the probe above. Using sin for both
	// axes offsets it diagonally instead, so whether the dismount check passes
	// depended on which way the bike happened to be facing.
	z = item->pos.z_pos + (HALF_CLICK_SIZE * phd_cos(yrot) >> W2V_SHIFT);
	floor = GetFloor(x, y, z, &room_number);
	h = GetHeight(floor, x, y, z);

	if (height_type == BIG_SLOPE || height_type == DIAGONAL || h == NO_HEIGHT)
		return 0;

	if (abs(h - item->pos.y_pos) > 80)
		return 0;

	c = GetCeiling(floor, x, y, z);

	if (c - item->pos.y_pos > -762 || h - c < 762)
		return 0;

	return 1;
}

// T4P_DEBUG_BIKE - which of the several ways a vehicle can destroy itself fired?
//
// All of them look identical on screen (bang, Lara dead) and several are
// reachable without the player doing anything wrong, so the useful question is
// never "did it explode" but "which branch". Callers set this before calling
// BikeExplode; the print below names the branch and dumps the state each
// branch tests, so one run distinguishes them.
const char *bike_explode_reason = "unknown";

void BikeExplode(ITEM_INFO* item) {
	if (T4P_GETENV("T4P_DEBUG_BIKE")) {
		BIKEINFO *dbg_bike = (BIKEINFO *)item->data;
		fprintf(stderr, "BIKE EXPLODE (%s): item=%d room=%d roomflags=%#06x underwater=%d "
		        "y=%d floor=%d fallspeed=%d velocity=%d bike->flags=%#x lara_state=%d lara_hp=%d\n",
		        bike_explode_reason, (int32_t)lara.vehicle, (int32_t)item->room_number,
		        (uint32_t)room[item->room_number].flags,
		        (room[item->room_number].flags & ROOM_UNDERWATER) ? 1 : 0,
		        item->pos.y_pos, item->floor, (int32_t)item->fallspeed,
		        dbg_bike ? (int32_t)dbg_bike->velocity : -1,
		        dbg_bike ? (uint32_t)dbg_bike->flags : 0u,
		        (int32_t)lara_item->current_anim_state, (int32_t)lara_item->hit_points);
		fflush(stderr);
	}

	if (room[item->room_number].flags & ROOM_UNDERWATER)
		TriggerUnderwaterExplosion(item, 1);
	else {
		TriggerExplosionSparks(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, 3, -2, 0, item->room_number);

		for (int32_t i = 0; i < 3; i++)
			TriggerExplosionSparks(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, 3, -1, 0, item->room_number);
	}

	// The exe names the bike as lara.vehicle here (0x464A40 on); the item it
	// was handed is the same one while Lara rides, and stays a real item when
	// something cleared lara.vehicle earlier in the frame (log 774).
	const int16_t bike_number = (int16_t)(item - items);
	ExplodingDeath2(bike_number, -2, CLICK_SIZE);
	KillItem(bike_number);
	item->status = ITEM_DEACTIVATED;
	SoundEffect(SFX_EXPLOSION1, 0, SFX_DEFAULT);
	SoundEffect(SFX_EXPLOSION2, 0, SFX_DEFAULT);

	// A hand patch (log 784, Quest of Gold 0x466DF7): `CreatureDie(0, 1)`. Item 0
	// is Lara in the one level of that game with a motorbike, so she bursts
	// into her meshes with the bike; the number is the patch's, not "Lara".
	if (NGFlepExePatches()->bike_explode_kills_item0)
		CreatureDie(0, true);

	lara.vehicle = NO_ITEM;
}

void AnimateBike(ITEM_INFO* item, int32_t hitWall, int32_t killed) {
	BIKEINFO* bike;
	int16_t state, dmg;

	bike = (BIKEINFO*)item->data;
	state = lara_item->current_anim_state;

	if (item->pos.y_pos != item->floor && state != 8 && state != 17 && state != 20 && !killed) {
		if (bike->velocity < 0)
			lara_item->anim_number = objects[T4PlusGetMotorbikeExtraSlotID()].anim_index + 6;
		else
			lara_item->anim_number = objects[T4PlusGetMotorbikeExtraSlotID()].anim_index + 22;

		lara_item->goal_anim_state = 8;
		lara_item->current_anim_state = 8;
		lara_item->frame_number = anims[lara_item->anim_number].frame_base;
	} else if (hitWall && state != 12 && state != 11 && state != 13 && state != 14 && state != 20 && bike->velocity > 10922 && !killed) {
		switch (hitWall) {
			case 13:
				lara_item->goal_anim_state = 12;
				lara_item->current_anim_state = 12;
				lara_item->anim_number = objects[T4PlusGetMotorbikeExtraSlotID()].anim_index + 12;
				break;

			case 14:
				lara_item->goal_anim_state = 11;
				lara_item->current_anim_state = 11;
				lara_item->anim_number = objects[T4PlusGetMotorbikeExtraSlotID()].anim_index + 11;
				break;

			case 11:
				lara_item->goal_anim_state = 13;
				lara_item->current_anim_state = 13;
				lara_item->anim_number = objects[T4PlusGetMotorbikeExtraSlotID()].anim_index + 14;
				break;

			default:
				lara_item->goal_anim_state = 14;
				lara_item->current_anim_state = 14;
				lara_item->anim_number = objects[T4PlusGetMotorbikeExtraSlotID()].anim_index + 13;
				break;
		}

		lara_item->frame_number = anims[lara_item->anim_number].frame_base;
	} else {
		switch (lara_item->current_anim_state) {
			case 1:

				if (killed) {
					if (bike->velocity > 0x4000)
						lara_item->goal_anim_state = 19;
					else
						lara_item->goal_anim_state = 7;
				} else {
					if (bike->velocity & 0xFFFFFF00 || input & (IN_ACTION | IN_JUMP)) {
						if (input & IN_LEFT)
							lara_item->goal_anim_state = 2;
						else if (input & IN_RIGHT)
							lara_item->goal_anim_state = 22;
						else if (input & IN_JUMP) {
							if (bike->velocity > 21844)
								lara_item->goal_anim_state = 6;
							else
								lara_item->goal_anim_state = 5;
						} else if (input & IN_BACK && bike->velocity <= (BLOCK_SIZE * 2))
							lara_item->goal_anim_state = 3;
					} else
						lara_item->goal_anim_state = 15;
				}

				break;

			case 2:

				if (bike->velocity & 0xFFFFFF00) {
					if (input & IN_RIGHT || !(input & IN_LEFT))
						lara_item->goal_anim_state = 1;
				} else
					lara_item->goal_anim_state = 15;

				break;

			case 3:

				if (input & IN_BACK)
					lara_item->goal_anim_state = 4;
				else
					lara_item->goal_anim_state = 15;

				break;

			case 5:
			case 6:
			case 18:

				if (bike->velocity & 0xFFFFFF00) {
					if (input & IN_LEFT)
						lara_item->goal_anim_state = 2;
					else if (input & IN_RIGHT)
						lara_item->goal_anim_state = 22;
				} else
					lara_item->goal_anim_state = 15;

				break;

			case 8:

				if (item->pos.y_pos == item->floor) {
					lara_item->goal_anim_state = 17;
					dmg = int16_t(bikefspeed - 140);

					if (dmg > 0) {
						if (dmg > 100)
							lara_item->hit_points = -1;
						else
							lara_item->hit_points += -1000 * dmg * dmg / 10000;
					}
				} else if (item->fallspeed > 220)
					bike->flags |= 0x40;

				break;

			case 11:
			case 12:
			case 13:
			case 14:

				if (input & (IN_ACTION | IN_JUMP))
					lara_item->goal_anim_state = 1;

				break;

			case 15:

				if (killed)
					lara_item->goal_anim_state = 7;
				else if (((input & (IN_JUMP | IN_RIGHT)) != (IN_JUMP | IN_RIGHT)) || bike->velocity || dont_exit_bike) {
					if (input & IN_ACTION && !(input & IN_JUMP))
						lara_item->goal_anim_state = 1;
					else if (input & IN_BACK)
						lara_item->goal_anim_state = 3;
				} else if (CanGetOff(1))
					lara_item->goal_anim_state = 10;

				break;

			case 22:

				if (bike->velocity & 0xFFFFFF00) {
					if (input & IN_LEFT || !(input & IN_RIGHT))
						lara_item->goal_anim_state = 1;
				} else
					lara_item->goal_anim_state = 15;

				break;
		}
	}

	// The stock water explosion, TRNG's swamp widening and FLEP's depth
	// limit - see NGVehicleExplodesInWater (log 788).
	if (NGVehicleExplodesInWater(item, false)) {
		lara_item->goal_anim_state = 20;
		lara_item->hit_points = 0;
		bike_explode_reason = "the vehicle's room is water deeper than the game allows";
		BikeExplode(item);
	}
}

void BikeStart(ITEM_INFO* item, ITEM_INFO* l) {
	BIKEINFO* bike;

	bike = (BIKEINFO*)item->data;
	lara.gun_status = LG_HANDS_BUSY;
	lara.hit_direction = -1;
	l->goal_anim_state = 15;
	l->current_anim_state = 15;
	l->anim_number = objects[T4PlusGetMotorbikeExtraSlotID()].anim_index + 18;
	l->frame_number = anims[l->anim_number].frame_base;
	l->gravity_status = 0;
	item->anim_number = l->anim_number + objects[T4PlusGetMotorbikeSlotID()].anim_index - objects[T4PlusGetMotorbikeExtraSlotID()].anim_index;
	item->frame_number= l->frame_number + anims[item->anim_number].frame_base - anims[l->anim_number].frame_base;
	item->flags |= IFL_TRIGGERED;
	item->hit_points = 1;
	bike->unused1 = 0;
}

int32_t TestHeight(ITEM_INFO* item, int32_t z, int32_t x, PHD_VECTOR* pos) {
	FLOOR_INFO* floor;
	int32_t sx, sz, sy, cy, c, h;
	int16_t room_number;

	sz = z * phd_sin(item->pos.x_rot) >> W2V_SHIFT;
	sx = x * phd_sin(item->pos.z_rot) >> W2V_SHIFT;
	pos->y = item->pos.y_pos + sx - sz;
	sy = phd_sin(item->pos.y_rot);
	cy = phd_cos(item->pos.y_rot);
	pos->z = item->pos.z_pos + ((z * cy - x * sy) >> W2V_SHIFT);
	pos->x = item->pos.x_pos + ((x * cy + z * sy) >> W2V_SHIFT);
	room_number = item->room_number;
	floor = GetFloor(pos->x, pos->y, pos->z, &room_number);
	c = GetCeiling(floor, pos->x, pos->y, pos->z);

	if (pos->y < c || c == NO_HEIGHT)
		return NO_HEIGHT;

	h = GetHeight(floor, pos->x, pos->y, pos->z);

	// The jeep of The Jerusalem Project, a camel (0x466FCC -> 0xC49C00, log 1300): a drop of two clicks is a wall.
	if (NGFlepExePatches()->trep_test_height_drop && item->object_number == JEEP && h - pos->y >= 512)
		return NO_HEIGHT;

	if (pos->y > h)
		pos->y = h;

	return h;
}

static int32_t BikeCheckGetOff() {
	ITEM_INFO* item;
	BIKEINFO* bike;
	PHD_VECTOR pos;
	int16_t state;

	item = &items[lara.vehicle];
	bike = (BIKEINFO*)item->data;
	state = lara_item->current_anim_state;

	if (state == 10 && lara_item->frame_number == anims[lara_item->anim_number].frame_end) {
		lara_item->pos.y_rot -= 0x4000;
		lara_item->anim_number = LARA_ANIM_STOP;
		lara_item->frame_number = anims[LARA_ANIM_STOP].frame_base;
		lara_item->goal_anim_state = AS_STOP;
		lara_item->current_anim_state = AS_STOP;
		lara_item->pos.x_pos -= HALF_BLOCK_SIZE * phd_sin(lara_item->pos.y_rot) >> W2V_SHIFT;
		lara_item->pos.z_pos -= HALF_BLOCK_SIZE * phd_cos(lara_item->pos.y_rot) >> W2V_SHIFT;
		lara_item->pos.z_rot = 0;
		lara_item->pos.x_rot = 0;
		lara.vehicle = NO_ITEM;
		lara.gun_status = 0;
		DashTimer = 120;
	} else if (lara_item->frame_number == anims[lara_item->anim_number].frame_end) {
		if (state == 20) {
			lara_item->anim_number = LARA_ANIM_FASTFALL;
			lara_item->frame_number = anims[LARA_ANIM_FASTFALL].frame_base;
			lara_item->current_anim_state = AS_FASTFALL;
			pos.x = 0;
			pos.y = 0;
			pos.z = 0;
			GetLaraJointPos(&pos, LM_HIPS);
			lara_item->pos.x_pos = pos.x;
			lara_item->pos.y_pos = pos.y;
			lara_item->pos.z_pos = pos.z;
			lara_item->pos.x_rot = 0;
			lara_item->pos.z_rot = 0;
			lara_item->fallspeed = item->fallspeed;
			lara_item->gravity_status = 1;
			lara_item->hit_points = 0;
			lara.gun_status = LG_NO_ARMS;
			item->flags |= IFL_INVISIBLE;
			return 0;
		}

		if (state == 19) {
			lara_item->goal_anim_state = AS_DEATH;
			lara_item->fallspeed = 240;
			lara_item->speed = 0;
			bike->flags |= 0x80;
			return 0;
		}
	}

	return 1;
}

static int32_t DoDynamics(int32_t height, int32_t fallspeed, int32_t* ypos, int32_t zero) {
	int32_t bounce;

	if (height <= *ypos) {
		if (zero)
			return fallspeed;
		else {
			bounce = height - *ypos;

			if (height - *ypos < -80)
				bounce = -80;

			fallspeed += ((bounce - fallspeed) >> 4);

			if (*ypos > height)
				*ypos = height;
		}
	} else {
		*ypos += fallspeed;

		if (*ypos <= height - 32) {
			if (zero)
				fallspeed += zero;
			else
				fallspeed += 6;
		} else {
			*ypos = height;
			fallspeed = 0;
		}
	}

	return fallspeed;
}

void BikeCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	ITEM_INFO* item;
	BIKEINFO* bike;
	int16_t angle;

	if (l->hit_points < 0 || lara.vehicle != NO_ITEM)
		return;

	item = &items[item_number];
	bike = (BIKEINFO*)item->data;

	if (bike->light_intensity) {
		bike->light_intensity = bike->light_intensity - (bike->light_intensity >> 3) - 1;

		MOD_LEVEL_MISC_INFO* misc_info = get_game_mod_level_misc_info(gfCurrentLevel);
		if (!misc_info->disable_motorbike_headlights)
			TriggerBikeBeam(item);
	}

	if (GetOnBike(item_number, coll)) {
		if (T4P_GETENV("T4P_DEBUG_BIKE")) {
			fprintf(stderr, "BIKE MOUNT: item=%d obj=%d room=%d roomflags=%#06x underwater=%d "
			        "bike=(%d,%d,%d) lara=(%d,%d,%d) chosen_inv_item=%d\n",
			        (int32_t)item_number, (int32_t)item->object_number, (int32_t)item->room_number,
			        (uint32_t)room[item->room_number].flags,
			        (room[item->room_number].flags & ROOM_UNDERWATER) ? 1 : 0,
			        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
			        l->pos.x_pos, l->pos.y_pos, l->pos.z_pos,
			        (int32_t)GLOBAL_inventoryitemchosen);
			fflush(stderr);
		}

		lara.vehicle = item_number;

		if (lara.gun_type == WEAPON_FLARE) {
			CreateFlare(FLARE_ITEM, 0);
			undraw_flare_meshes();
			lara.flare_control_left = 0;
			lara.gun_type = WEAPON_NONE;
			lara.request_gun_type = WEAPON_NONE;
			lara.flare_age = 0;
		}

		lara.gun_status = LG_HANDS_BUSY;
		angle = int16_t(phd_atan(item->pos.z_pos - l->pos.z_pos, item->pos.x_pos - l->pos.x_pos) - item->pos.y_rot);

		int16_t nitrous_oxide_feeder_slot = get_game_mod_level_objects_info(gfCurrentLevel)->nitrous_oxide_feeder_slot;

		if (angle <= -DEGREES_TO_ROTATION(45) || angle >= DEGREES_TO_ROTATION(135)) {
			if (GLOBAL_inventoryitemchosen == nitrous_oxide_feeder_slot) {
				l->anim_number = objects[T4PlusGetMotorbikeExtraSlotID()].anim_index + 28;
				GLOBAL_inventoryitemchosen = NO_ITEM;
				savegame.HaveBikeBooster = 1;
			} else
				l->anim_number = objects[T4PlusGetMotorbikeExtraSlotID()].anim_index + 9;

			l->goal_anim_state = 9;
			l->current_anim_state = 9;
		}

		l->frame_number = anims[l->anim_number].frame_base;
		item->hit_points = 1;
		l->pos.x_pos = item->pos.x_pos;
		l->pos.y_pos = item->pos.y_pos;
		l->pos.z_pos = item->pos.z_pos;
		l->pos.y_rot = item->pos.y_rot;
		lara.head_x_rot = 0;
		lara.head_y_rot = 0;
		lara.torso_x_rot = 0;
		lara.torso_y_rot = 0;
		lara.hit_direction = -1;
		AnimateItem(l);
		bike->unused1 = 0;
		item->flags |= IFL_TRIGGERED;
	} else
		ObjectCollision(item_number, l, coll);
}

int32_t BikeBaddieCollision(ITEM_INFO* bike) {
	ITEM_INFO* item;
	OBJECT_INFO* obj;
	int16_t* doors;
	int32_t j, dx, dy, dz;
	int16_t room_count, item_number;

	room_count = 1;
	broomies[0] = bike->room_number;
	doors = room[bike->room_number].door;

	// NULL for a portal-less room - see JeepBaddieCollision.
	for (int32_t i = doors ? *doors++ : 0; i > 0; i--, doors += 16) {
		for (j = 0; j < room_count; j++) {
			if (broomies[j] == *doors)
				break;
		}

		// 22 entries, and the exe counts nothing; no installed room has more
		// than 16 neighbours. A room with more leaves the rest out (log 774).
		if (j == room_count && room_count < (int16_t)(sizeof(broomies) / sizeof(broomies[0]))) {
			broomies[room_count] = *doors;
			room_count++;
		}
	}

	for (int32_t i = 0; i < room_count; i++) {
		for (item_number = room[broomies[i]].item_number; item_number != NO_ITEM; item_number = item->next_item) {
			item = &items[item_number];

			if (item->collidable && item->status != ITEM_INVISIBLE && item != lara_item && item != bike) {
				obj = &objects[item->object_number];

				// TRNG's patch 0x12E (exe 0x4653D9): a creature its table gives more than KILL
				// is left to NGCollBikeFinale (log 1067).
				if (obj->collision && obj->intelligent && NGBikeMayRunOver(item->object_number)) {
					dx = bike->pos.x_pos - item->pos.x_pos;
					dy = bike->pos.y_pos - item->pos.y_pos;
					dz = bike->pos.z_pos - item->pos.z_pos;

					if (dx > -(BLOCK_SIZE * 2) && dx < (BLOCK_SIZE * 2) && dz > -(BLOCK_SIZE * 2) && dz < (BLOCK_SIZE * 2) && dy > -(BLOCK_SIZE * 2) && dy < (BLOCK_SIZE * 2)) {
						if (TestBoundsCollide(item, bike, 500)) {
							if (item->object_number == MUTANT)
								return 1;

							if (item->hit_points)
								SoundEffect(SFX_BIKE_HIT_ENEMIES, &item->pos, SFX_DEFAULT);

							DoLotsOfBlood(item->pos.x_pos, bike->pos.y_pos - CLICK_SIZE, item->pos.z_pos, (GetRandomControl() & 3) + 8,
							              bike->pos.y_rot, item->room_number, 3);
							item->hit_points = 0;
						}
					}
				}
			}
		}
	}

	return 0;
}

void BikeCollideStaticObjects(int32_t x, int32_t y, int32_t z, int16_t room_number, int32_t height) {
	MESH_INFO* mesh;
	STATIC_INFO* sinfo;
	ROOM_INFO* r;
	PHD_VECTOR pos;
	int16_t* doors;
	int32_t j;
	static int32_t BikeBounds[6] = { 0, 0, 0, 0, 0, 0 };
	static int32_t CollidedStaticBounds[6] = { 0, 0, 0, 0, 0, 0 };
	int16_t room_count, rn;

	pos.x = x;
	pos.y = y;
	pos.z = z;
	BikeBounds[0] = x + CLICK_SIZE;
	BikeBounds[1] = x - CLICK_SIZE;
	BikeBounds[2] = y;
	BikeBounds[3] = y - height;
	BikeBounds[4] = z + CLICK_SIZE;
	BikeBounds[5] = z - CLICK_SIZE;
	room_count = 1;
	broomies[0] = room_number;
	doors = room[room_number].door;

	// NULL for a portal-less room - see JeepBaddieCollision.
	for (int32_t i = doors ? *doors++ : 0; i > 0; i--, doors += 16) {
		for (j = 0; j < room_count; j++) {
			if (broomies[j] == *doors)
				break;
		}

		// 22 entries, and the exe counts nothing; no installed room has more
		// than 16 neighbours. A room with more leaves the rest out (log 774).
		if (j == room_count && room_count < (int16_t)(sizeof(broomies) / sizeof(broomies[0]))) {
			broomies[room_count] = *doors;
			room_count++;
		}
	}

	for (int32_t i = 0; i < room_count; i++) {
		rn = broomies[i];
		r = &room[rn];
		mesh = r->mesh;

		for (j = r->num_meshes; j > 0; j--, mesh++) {
			sinfo = &static_objects[mesh->static_number];

			if (mesh->Flags & 1) {
				MOD_LEVEL_STATIC_INFO* static_info = &get_game_mod_level_statics_info(gfCurrentLevel)->static_info[mesh->static_number];
				if (static_info->large_objects_can_shatter && NGShatterAllowsVehicle(mesh)) {
					CollidedStaticBounds[2] = mesh->y + sinfo->y_maxc;
					CollidedStaticBounds[3] = mesh->y + sinfo->y_minc;

					if (mesh->y_rot == -0x8000) {
						CollidedStaticBounds[0] = mesh->x - sinfo->x_minc;
						CollidedStaticBounds[1] = mesh->x - sinfo->x_maxc;
						CollidedStaticBounds[4] = mesh->z - sinfo->z_minc;
						CollidedStaticBounds[5] = mesh->z - sinfo->z_maxc;
					} else if (mesh->y_rot == -0x4000) {
						CollidedStaticBounds[0] = mesh->x - sinfo->z_minc;
						CollidedStaticBounds[1] = mesh->x - sinfo->z_maxc;
						CollidedStaticBounds[4] = mesh->z + sinfo->x_maxc;
						CollidedStaticBounds[5] = mesh->z + sinfo->x_minc;
					} else if (mesh->y_rot == 0x4000) {
						CollidedStaticBounds[0] = mesh->x + sinfo->z_maxc;
						CollidedStaticBounds[1] = mesh->x + sinfo->z_minc;
						CollidedStaticBounds[4] = mesh->z - sinfo->x_minc;
						CollidedStaticBounds[5] = mesh->z - sinfo->x_maxc;
					} else {
						CollidedStaticBounds[0] = mesh->x + sinfo->x_maxc;
						CollidedStaticBounds[1] = mesh->x + sinfo->x_minc;
						CollidedStaticBounds[4] = mesh->z + sinfo->z_maxc;
						CollidedStaticBounds[5] = mesh->z + sinfo->z_minc;
					}

					if (BikeBounds[0] > CollidedStaticBounds[1] &&
					        BikeBounds[1] < CollidedStaticBounds[0] &&
					        BikeBounds[2] > CollidedStaticBounds[3] &&
					        BikeBounds[3] < CollidedStaticBounds[2] &&
					        BikeBounds[4] > CollidedStaticBounds[5] &&
					        BikeBounds[5] < CollidedStaticBounds[4]) {
						ShatterObject(0, mesh, -128, rn, 0);
						if (static_info->shatter_sound_id >= 0) {
							SoundEffect(static_info->shatter_sound_id, (PHD_3DPOS*)&pos, SFX_DEFAULT);
						}
						SmashedMeshRoom[SmashedMeshCount] = rn;
						SmashedMesh[SmashedMeshCount] = mesh;
						SmashedMeshCount++;
						mesh->Flags &= ~1;
					}
				}
			}
		}
	}
}

static int32_t UserControl(ITEM_INFO* item, int32_t height, int32_t* pitch) {
	BIKEINFO* bike;
	PHD_VECTOR pos;
	int32_t turn, vel;
	int16_t frame, base;

	bike = (BIKEINFO*)item->data;

	if (bike->light_intensity < 127) {
		bike->light_intensity += (GetRandomControl() & 7) + 3;

		if (bike->light_intensity > 127)
			bike->light_intensity = 127;
	}

	if (bike->unused1 > 16) {
		bike->velocity += bike->unused1 >> 4;
		bike->unused1 -= bike->unused1 >> 3;
	} else
		bike->unused1 = 0;

	if (input & IN_SPRINT && input & IN_ACTION && DashTimer && savegame.HaveBikeBooster) {
		bike->flags |= 0x100;
		DashTimer -= 2;

		if (DashTimer < 0) {
			bike->flags &= ~0x100;
			DashTimer = 0;
		}
	} else
		bike->flags &= ~0x100;

	if (item->pos.y_pos >= height - CLICK_SIZE) {
		if (bike->velocity > 0x4000)
			turn = DEGREES_TO_ROTATION(5);
		else
			turn = (DEGREES_TO_ROTATION(5) * bike->velocity) >> W2V_SHIFT;

		if (!bike->velocity && input & IN_LOOK)
			LookUpDown();

		if (bike->velocity > 0) {
			if (input & IN_LEFT) {
				if (bike->velocity > 0x4000)
					bike->bike_turn -= HALF_DEGREES_TO_ROTATION(3);
				else
					bike->bike_turn -= HALF_DEGREES_TO_ROTATION(2) + ((HALF_DEGREES_TO_ROTATION(1) * bike->velocity) >> W2V_SHIFT);

				if (bike->bike_turn < -turn)
					bike->bike_turn = -turn;
			} else if (input & IN_RIGHT) {
				if (bike->velocity > 0x4000)
					bike->bike_turn += HALF_DEGREES_TO_ROTATION(3);
				else
					bike->bike_turn += HALF_DEGREES_TO_ROTATION(2) + ((HALF_DEGREES_TO_ROTATION(1) * bike->velocity) >> W2V_SHIFT);

				if (bike->bike_turn > turn)
					bike->bike_turn = turn;
			}
		} else if (bike->velocity < 0) {
			if (input & IN_RIGHT) {
				bike->bike_turn -= 91;

				if (bike->bike_turn < -DEGREES_TO_ROTATION(5))
					bike->bike_turn = -DEGREES_TO_ROTATION(5);
			} else if (input & IN_LEFT) {
				bike->bike_turn += 91;

				if (bike->bike_turn > DEGREES_TO_ROTATION(5))
					bike->bike_turn = DEGREES_TO_ROTATION(5);
			}
		}

		if (input & IN_JUMP) {
			pos.x = 0;
			pos.y = -(HALF_CLICK_SIZE + (QUARTER_CLICK_SIZE / 4));
			pos.z = -BLOCK_SIZE;
			GetJointAbsPosition(item, &pos, 0);
			TriggerDynamic(pos.x, pos.y, pos.z, 10, QUARTER_CLICK_SIZE, 0, 0);
			item->mesh_bits = 0x5F7;
		} else
			item->mesh_bits = 0x3F7;

		if (input & IN_JUMP) {
			if (bike->velocity > 0) {
				bike->velocity -= 0x300;

				if (bike->velocity < 0)
					bike->velocity = 0;
			} else if (bike->velocity < 0) {
				bike->velocity += 0x300;

				if (bike->velocity > 0)
					bike->velocity = 0;
			}
		} else if (input & IN_ACTION) {
			if (bike->velocity < 0xC000) {
				if (bike->velocity < 0x4000)
					bike->velocity += ((0x4800 - bike->velocity) >> 3) + 8;
				else if (bike->velocity < 0x7000)
					bike->velocity += ((0x7800 - bike->velocity) >> 4) + 4;
				else
					bike->velocity += ((0xC000 - bike->velocity) >> 4) + 2;

				if (bike->flags & 0x100)
					bike->velocity += 0x100;
			} else
				bike->velocity = 0xC000;

			bike->velocity -= abs(item->pos.y_rot - bike->move_angle) >> 6;
		}

		if (lara_item->current_anim_state == 3) {
			frame = lara_item->frame_number;
			base = anims[lara_item->anim_number].frame_base;

			if (frame >= base + 24 && frame <= base + 29) {
				if (bike->velocity > -0x3000)
					bike->velocity -= 0x600;
			}
		}

		if (!(input & IN_ACTION)) {
			if (bike->velocity > (CLICK_SIZE + HALF_CLICK_SIZE))
				bike->velocity -= (CLICK_SIZE + HALF_CLICK_SIZE);
			else if (bike->velocity < -(CLICK_SIZE + HALF_CLICK_SIZE))
				bike->velocity += (CLICK_SIZE + HALF_CLICK_SIZE);
			else
				bike->velocity = 0;
		}

		item->speed = int16_t(bike->velocity >> 8);

		if (bike->pitch1 > 0xC000)
			bike->pitch1 = (GetRandomControl() & 0x1FF) + 0xBF00;

		vel = bike->velocity;

		if (vel < 0)
			vel >>= 1;

		bike->pitch1 += (abs(vel) - 0x2000 - bike->pitch1) >> 3;
	} else if (bike->pitch1 < 0xFFFF)
		bike->pitch1 += (0xFFFF - bike->pitch1) >> 3;

	*pitch = bike->pitch1;
	return 0;
}

int32_t BikeDynamics(ITEM_INFO* item) {
	BIKEINFO* bike;
	FLOOR_INFO* floor;
	PHD_VECTOR pos, newPos;
	PHD_VECTOR flPos, frPos, blPos, brPos, fmPos, flPos2, frPos2, blPos2, brPos2, fmPos2;
	int32_t front_left, front_right, back_left, back_right, front_mid, front_left2, front_right2, back_left2, back_right2, front_mid2;
	int32_t h, speed, shift, shift2, anim, dx, dz;
	int16_t ang, ang2, vel, room_number;

	dont_exit_bike = 0;
	bike = (BIKEINFO*)item->data;
	front_left = TestHeight(item, 500, -350, &flPos);
	front_right = TestHeight(item, 500, 128, &frPos);
	back_left = TestHeight(item, -500, -350, &blPos);
	back_right = TestHeight(item, -500, 128, &brPos);
	front_mid = TestHeight(item, -500, 0, &fmPos);
	pos.x = item->pos.x_pos;
	pos.y = item->pos.y_pos;
	pos.z = item->pos.z_pos;

	if (blPos.y > back_left)
		blPos.y = back_left;

	if (brPos.y > back_right)
		brPos.y = back_right;

	if (flPos.y > front_left)
		flPos.y = front_left;

	if (frPos.y > front_right)
		frPos.y = front_right;

	if (fmPos.y > front_mid)
		fmPos.y = front_mid;

	if (item->pos.y_pos <= item->floor - 8) {
		if (bike->bike_turn < -91)
			bike->bike_turn += 91;
		else if (bike->bike_turn > 91)
			bike->bike_turn -= 91;
		else
			bike->bike_turn = 0;

		item->pos.y_rot += int16_t(bike->bike_turn + bike->extra_rotation);
		bike->move_angle += int16_t(item->pos.y_rot - bike->move_angle) >> 5;
	} else {
		if (bike->bike_turn < -DEGREES_TO_ROTATION(1))
			bike->bike_turn += DEGREES_TO_ROTATION(1);
		else if (bike->bike_turn > DEGREES_TO_ROTATION(1))
			bike->bike_turn -= DEGREES_TO_ROTATION(1);
		else
			bike->bike_turn = 0;

		item->pos.y_rot += int16_t(bike->bike_turn + bike->extra_rotation);
		ang = item->pos.y_rot - bike->move_angle;
		vel = int16_t(DEGREES_TO_ROTATION(4) - ((2 * bike->velocity) >> WALL_SHIFT));

		if (!(input & IN_ACTION) && bike->velocity > 0)
			vel += vel >> 1;

		if (ang < -HALF_DEGREES_TO_ROTATION(3)) {
			if (ang < -DEGREES_TO_ROTATION(45))
				bike->move_angle = item->pos.y_rot + DEGREES_TO_ROTATION(45);
			else
				bike->move_angle -= vel;
		} else if (ang > HALF_DEGREES_TO_ROTATION(3)) {
			if (ang > DEGREES_TO_ROTATION(45))
				bike->move_angle = item->pos.y_rot - DEGREES_TO_ROTATION(45);
			else
				bike->move_angle += vel;
		} else
			bike->move_angle = item->pos.y_rot;
	}

	room_number = item->room_number;
	floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	h = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

	if (item->pos.y_pos < h)
		speed = item->speed;
	else
		speed = (item->speed * phd_cos(item->pos.x_rot)) >> W2V_SHIFT;

	item->pos.x_pos += (speed * phd_sin(bike->move_angle)) >> W2V_SHIFT;
	item->pos.z_pos += (speed * phd_cos(bike->move_angle)) >> W2V_SHIFT;

	if (item->pos.y_pos >= h) {
		ang = (100 * phd_sin(item->pos.x_rot)) >> W2V_SHIFT;

		if (abs(ang) > 16) {
			ang2 = (100 * phd_sin(item->pos.x_rot)) >> W2V_SHIFT;

			if (ang < 0)
				ang2 = -ang;

			if (ang2 > 24)
				dont_exit_bike = 1;

			ang <<= 4;
			bike->velocity -= ang;
		}

		ang = (0x80 * phd_sin(item->pos.z_rot)) >> W2V_SHIFT;

		if (abs(ang) > 0x20) {
			dont_exit_bike = 1;

			if (ang < 0)
				ang2 = item->pos.y_rot - 0x4000;
			else
				ang2 = item->pos.y_rot + 0x4000;

			item->pos.x_pos += ((abs(ang) - 24) * phd_sin(ang2)) >> W2V_SHIFT;
			item->pos.z_pos += ((abs(ang) - 24) * phd_cos(ang2)) >> W2V_SHIFT;
		}
	}

	if (bike->velocity <= 0x8000 || bike->flags & 0x100) {
		if (bike->velocity > 0xC000)
			bike->velocity = 0xC000;
		else if (bike->velocity < -0x3000)
			bike->velocity = -0x3000;
	} else
		bike->velocity -= 0x440;

	newPos.x = item->pos.x_pos;
	newPos.z = item->pos.z_pos;

	if (!(item->flags & 0x100)) {
		if (BikeBaddieCollision(item))	//this returns = we hit the crocgod, explode her
			return -888;

		BikeCollideStaticObjects(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, 512);
	}

	shift = 0;
	shift2 = 0;
	front_left2 = TestHeight(item, 500, -350, &flPos2);

	if (front_left2 < flPos.y - CLICK_SIZE)
		shift = abs(DoShift(item, &flPos2, &flPos) << 2);

	back_left2 = TestHeight(item, -500, -350, &blPos2);

	if (back_left2 < blPos.y - CLICK_SIZE) {
		if (shift)
			shift += abs(DoShift(item, &blPos2, &blPos) << 2);
		else
			shift = -abs(DoShift(item, &blPos2, &blPos) << 2);
	}

	front_right2 = TestHeight(item, 500, 128, &frPos2);

	if (front_right2 < frPos.y - CLICK_SIZE)
		shift2 = -abs(DoShift(item, &frPos2, &frPos) << 2);

	front_mid2 = TestHeight(item, -500, 0, &fmPos2);

	if (front_mid2 < fmPos.y - CLICK_SIZE)
		DoShift(item, &fmPos2, &fmPos);

	back_right2 = TestHeight(item, -500, 128, &brPos2);

	if (back_right2 < brPos.y - CLICK_SIZE) {
		if (shift2)
			shift2 -= abs(DoShift(item, &brPos2, &brPos) << 2);
		else
			shift2 = abs(DoShift(item, &brPos2, &brPos) << 2);
	}

	if (shift)
		shift2 = shift;

	room_number = item->room_number;
	floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	h = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

	if (h < item->pos.y_pos - CLICK_SIZE)
		DoShift(item, (PHD_VECTOR*)&item->pos, &pos);

	if (!bike->velocity)
		shift2 = 0;

	bike->rot_thing = int16_t((bike->rot_thing + (int16_t)shift2) >> 1);

	if (abs(bike->rot_thing) < 2)
		bike->rot_thing = 0;

	// The exe tests the DIFFERENCE (0x464EB0: movsx/movsx/sub/abs, cmp 4), as
	// JeepDynamics does; this read abs(rot_thing) and snapped the wall-scrape
	// yaw to its target the moment the raw value fell under 4 (log 716).
	if (abs(bike->rot_thing - bike->extra_rotation) < 4)
		bike->extra_rotation = bike->rot_thing;
	else
		bike->extra_rotation += (bike->rot_thing - bike->extra_rotation) >> 2;

	anim = GetCollisionAnim(item, &newPos, bike);

	if (anim) {
		dx = item->pos.x_pos - pos.x;
		dz = item->pos.z_pos - pos.z;
		speed = (dx * phd_sin(bike->move_angle) + dz * phd_cos(bike->move_angle)) >> W2V_SHIFT;
		speed <<= 8;

		if (&items[lara.vehicle] == item && bike->velocity >= 0x8000 && speed < bike->velocity - 10) {	//did we just stop randomly (i.e hit a wall)
			lara_item->hit_points -= int16_t((bike->velocity - speed) >> 7);
			lara_item->hit_status = 1;
		}

		if (bike->velocity > 0 && speed < bike->velocity)
			bike->velocity = speed < 0 ? 0 : speed;
		else if (bike->velocity < 0 && speed > bike->velocity)
			bike->velocity = speed > 0 ? 0 : speed;

		if (bike->velocity < -0x3000)
			bike->velocity = -0x3000;
	}

	return anim;
}

// Nobody drives it any more: it does not go on at the old speed when Lara next gets on (AkyVMix01 flipeffect 532, log 1310).
void BikeStandStill(ITEM_INFO* item) {
	BIKEINFO* bike = (BIKEINFO*)item->data;
	if (bike) {
		bike->velocity = 0;
		bike->unused1 = 0;
		bike->bike_turn = 0;
		bike->extra_rotation = 0;
	}
}

void BikeControl(int16_t item_number) {
	ITEM_INFO* item;
	BIKEINFO* bike;
	FLOOR_INFO* floor;
	PHD_VECTOR flPos, frPos, fmPos;
	PHD_VECTOR pos;
	int32_t front_left, front_right, front_mid;
	int32_t hitWall, h, driving, killed, pitch, oldY, hdiff, smokeVel;
	int16_t room_number, wheelRot, xRot, zRot;
	static uint8_t ExhaustSmokeVel;

	// Both of these routines drive `items[lara.vehicle]` rather than the item
	// they were called for. That is fine while Lara is aboard, but a parked
	// vehicle that ends up in the active list for any reason would run this
	// with lara.vehicle == NO_ITEM, indexing items[-1] and then writing
	// through whatever `data` pointer it found there. Bail out instead: a
	// vehicle nobody is riding must not move.
	if (lara.vehicle == NO_ITEM || item_number != lara.vehicle) {
		return;
	}

	driving = -1;
	killed = 0;
	pitch = 0;
	item = &items[lara.vehicle];
	bike = (BIKEINFO*)item->data;

	// T4P_DEBUG_BIKE: one line per ridden frame. The explosion print alone is
	// not enough - if the mount never happens, or Lara dies some other way,
	// there is no explosion line and the absence looks like the same thing.
	if (T4P_GETENV("T4P_DEBUG_BIKE")) {
		static int32_t dbg_bike_frame = 0;
		fprintf(stderr, "BIKE %3d: item=%d room=%d roomflags=%#06x underwater=%d pos=(%d,%d,%d) floor=%d "
		        "fallspeed=%d velocity=%d bike->flags=%#x lara_state=%d lara_anim=%d lara_hp=%d\n",
		        dbg_bike_frame++, (int32_t)lara.vehicle, (int32_t)item->room_number,
		        (uint32_t)room[item->room_number].flags,
		        (room[item->room_number].flags & ROOM_UNDERWATER) ? 1 : 0,
		        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->floor,
		        (int32_t)item->fallspeed, (int32_t)bike->velocity, (uint32_t)bike->flags,
		        (int32_t)lara_item->current_anim_state, (int32_t)lara_item->anim_number,
		        (int32_t)lara_item->hit_points);
		fflush(stderr);
	}

	hitWall = BikeDynamics(item);

	if (hitWall == -888) {	//hit the crocgod
		ExplodingDeath2(lara.item_number, -1, CLICK_SIZE);
		lara_item->hit_points = 0;
		lara_item->flags |= IFL_INVISIBLE;
		bike_explode_reason = "BikeDynamics returned -888 (hit the crocgod)";
		BikeExplode(item);
		return;
	}

	room_number = item->room_number;
	floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
	GetCeiling(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
	front_left = TestHeight(item, 500, -350, &flPos);
	front_right = TestHeight(item, 500, 128, &frPos);
	front_mid = TestHeight(item, -500, 0, &fmPos);
	room_number = item->room_number;
	floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	h = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
	TestTriggers(trigger_index, false, 0);
	TestTriggers(trigger_index, true, 0);

	// A trigger under the bike can take Lara off it (AkyVMix01's "leave the
	// vehicle" does), and everything below names the bike as lara.vehicle -
	// ItemNewRoom(-1) for one. Nobody rides it any more: stop here (log 774).
	if (lara.vehicle != item_number) {
		return;
	}

	if (lara_item->hit_points <= 0) {
		killed = 1;
		input &= ~(IN_FORWARD | IN_BACK | IN_LEFT | IN_RIGHT);	//should be IN_ACTION instead?
	}

	if (bike->flags & 0xFF)
		hitWall = 0;
	else {
		MOD_LEVEL_MISC_INFO *misc_info = get_game_mod_level_misc_info(gfCurrentLevel);
		if (!misc_info->disable_motorbike_headlights)
			TriggerBikeBeam(item);

		if (lara_item->current_anim_state < 9 || lara_item->current_anim_state > 10)
			driving = UserControl(item, h, &pitch);
		else {
			driving = -1;
			hitWall = 0;
		}
	}

	if (bike->velocity > 0 || bike->unused1) {
		bike->pitch2 = pitch;

		if (bike->pitch2 < -0x8000)
			bike->pitch2 = -0x8000;
		else if (bike->pitch2 > 0xA000)
			bike->pitch2 = 0xA000;

		SoundEffect(SFX_BIKE_MOVING, &item->pos, (bike->pitch2 << 8) + (SFX_SETPITCH | 0x1000000));
	} else {
		if (driving != -1) {
			SoundEffect(SFX_BIKE_IDLE, &item->pos, SFX_DEFAULT);
			SoundEffect(SFX_BIKE_MOVING, &item->pos, (bike->pitch2 << 8) + (SFX_SETPITCH | 0x1000000));
		}

		bike->pitch2 = 0;
	}

	item->floor = h;
	wheelRot = int16_t(bike->velocity >> 2);
	bike->right_front_wheelrot -= wheelRot;
	bike->right_back_wheelrot -= wheelRot;
	bike->left_wheelrot -= wheelRot;
	bikefspeed = item->fallspeed;
	oldY = item->pos.y_pos;
	item->fallspeed = (int16_t)DoDynamics(h, item->fallspeed, &item->pos.y_pos, 0);
	hdiff = (frPos.y + flPos.y) >> 1;

	if (fmPos.y < front_mid) {
		if (hdiff < (front_left + front_right) >> 1)
			xRot = (int16_t)phd_atan(125, oldY - item->pos.y_pos);
		else
			xRot = (int16_t)phd_atan(500, item->pos.y_pos - hdiff);
	} else {
		if (hdiff < (front_left + front_right) >> 1)
			xRot = (int16_t)phd_atan(500, front_mid - item->pos.y_pos);
		else
			xRot = (int16_t)phd_atan(1000, front_mid - hdiff);
	}

	zRot = (int16_t)phd_atan(350, hdiff - flPos.y);
	item->pos.x_rot += (xRot - item->pos.x_rot) >> 2;
	item->pos.z_rot += (zRot - item->pos.z_rot) >> 2;

	if (!(bike->flags & 0x80)) {
		if (room_number != item->room_number) {
			ItemNewRoom(lara.vehicle, room_number);
			ItemNewRoom(lara.item_number, room_number);
		}

		// A script can force Lara into an animation that is not the bike's while she is still
		// marked as riding. Movement At The Monastery's "you ran over Bobby" punishment (TriggerGroup
		// 754, Organizer 85) does exactly that: flipeffect 79 teleports Lara to a LARA_START_POS and
		// flipeffect 77 forces LARA animation 103 (standing), and neither TRNG handler touches
		// lara.vehicle (DLL 0x1009e09a / 0x1009e1b7 + 0x100828b1). Stock tomb4 and the TRNG-patched
		// exe have no guard for that: the line below then reads anims[] at a NEGATIVE index for the
		// bike (677 + 103 - 1864 here), undefined behaviour on Windows and a GetJointAbsPosition
		// fatal error in this port (log 647). Treat it as the dismount the level evidently intends:
		// Lara keeps the forced animation where the script put her, the bike is parked in its idle
		// pose where it stands. DEVIATION by necessity - the original has no defined behaviour here.
		// The set is the level's own (log 1148): the rider animations Lara's slot and the bike's
		// both have, as the jeep's guard counts them (log 762). Until then it was a fixed 29
		// (relative 0-28, the stock wad's), and TRBiohazard's bike has 31 - its reverse, states 3
		// and 4, is relative 29 / 30 - so BACK at a standstill threw Lara off in `level6`.
		{
			int32_t extra_base = objects[T4PlusGetMotorbikeExtraSlotID()].anim_index;
			if (!T4PlusRiderAnimMirrors(T4PlusGetMotorbikeSlotID(), T4PlusGetMotorbikeExtraSlotID())) {
				const int32_t set_count = std::min(T4PlusObjectAnimCount(T4PlusGetMotorbikeExtraSlotID()),
				                                   T4PlusObjectAnimCount(T4PlusGetMotorbikeSlotID()));
				Log(1, "BikeControl: Lara's animation %d is outside the bike set [%d..%d] - a script moved her off the bike; dismounting (log 647)",
				    (int32_t)lara_item->anim_number, extra_base, extra_base + set_count - 1);
				NGLaraAnimWatchReport("BikeControl guard");
				item->anim_number = objects[T4PlusGetMotorbikeSlotID()].anim_index + 18;
				item->frame_number = anims[item->anim_number].frame_base;
				item->current_anim_state = 15;
				item->goal_anim_state = 15;
				item->speed = 0;
				bike->velocity = 0;
				lara.vehicle = NO_ITEM;
				lara.gun_status = LG_NO_ARMS;
				lara.hit_direction = -1;
				return;
			}
		}

		// TRNG's patch 0x12D (exe 0x4641A6): the bike against the objects and statics near
		// it - a jump, a shake, a bounce, a blow to Lara's head, an enemy pushed away (log
		// 1067). Every game while the vehicle collision is on (log 1066); its enemy table
		// only in TRNG games. A bike it blew up is not ridden on (the exe carries on with it).
		if (NGCollBikeFinale(&hitWall, killed) && lara.vehicle == NO_ITEM) {
			return;
		}

		lara_item->pos.x_pos = item->pos.x_pos;
		lara_item->pos.y_pos = item->pos.y_pos;
		lara_item->pos.z_pos = item->pos.z_pos;
		lara_item->pos.x_rot = item->pos.x_rot;
		lara_item->pos.y_rot = item->pos.y_rot;
		lara_item->pos.z_rot = item->pos.z_rot;
		AnimateBike(item, hitWall, killed);
		AnimateItem(lara_item);

		// The water explosion inside AnimateBike cleared lara.vehicle and killed
		// the item. The exe carries on - it mirrors the animation onto the dead
		// item, emits exhaust smoke and asks its get-off routine about
		// items[-1], all without effect there; here that index is out of
		// bounds, so the frame ends (log 788).
		if (lara.vehicle == NO_ITEM)
			return;
		item->anim_number = objects[T4PlusGetMotorbikeSlotID()].anim_index + lara_item->anim_number - objects[T4PlusGetMotorbikeExtraSlotID()].anim_index;
		item->frame_number = lara_item->frame_number + anims[item->anim_number].frame_base - anims[lara_item->anim_number].frame_base;
		camera.target_elevation = -DEGREES_TO_ROTATION(30);

		// AnimateBike can already have blown the bike up this frame (a
		// non-TRNG game's water reaction), which clears lara.vehicle. The exe
		// has no test and would explode item -1 here; one explosion is enough
		// (log 774).
		if (lara.vehicle != NO_ITEM && bike->flags & 0x40 && item->pos.y_pos == item->floor) {
			ExplodingDeath2(lara.item_number, -1, CLICK_SIZE);
			lara_item->hit_points = 0;
			lara_item->flags |= IFL_INVISIBLE;
			bike_explode_reason = "landed with the fatal-fall flag (0x40) set";
			BikeExplode(item);
			return;
		}
	}

	if (lara_item->current_anim_state == 9 || lara_item->current_anim_state == 10)
		ExhaustSmokeVel = 0;
	else {
		pos.x = 56;
		pos.y = -144;
		pos.z = -500;
		GetJointAbsPosition(item, &pos, 0);

		if (item->speed > (QUARTER_CLICK_SIZE / 2)) {
			if (item->speed < QUARTER_CLICK_SIZE)
				TriggerExhaustSmoke(pos.x, pos.y, pos.z, item->pos.y_rot + 0x8000, QUARTER_CLICK_SIZE - item->speed, 1);
		} else {
			if (ExhaustSmokeVel < 16) {
				smokeVel = ((GetRandomControl() & 7) + (GetRandomControl() & 0x10) + 2 * ExhaustSmokeVel) << 6;
				ExhaustSmokeVel++;
			} else if (GetRandomControl() & 3)
				smokeVel = 0;
			else
				smokeVel = ((GetRandomControl() & 0xF) + (GetRandomControl() & 0x10)) << 6;

			TriggerExhaustSmoke(pos.x, pos.y, pos.z, item->pos.y_rot + 0x8000, smokeVel, 0);
		}
	}

	// TEMP DEBUG: one line per frame while Lara is riding. dont_exit_bike is
	// the thing that blocks dismounting and it is set purely from the bike's
	// tilt, so seeing x_rot/z_rot alongside it says whether "cannot get off"
	// is its own fault or just a symptom of the model tumbling. can_get_off is
	// the geometry probe; state 15 is the idle-on-bike state from which both
	// dismount (JUMP+RIGHT) and push-back (BACK) are reachable.
	if (T4P_GETENV("T4P_DEBUG_BIKE")) {
		fprintf(stderr, "BIKE: gc=%u lara(anim=%d state=%d goal=%d) vel=%d speed=%d "
		        "rot=(x %d z %d y %d) dont_exit=%d can_get_off=%d room=%d pos=(%d,%d,%d) "
		        "flags=%#x mesh_bits=%#x input=%#x\n",
		        (uint32_t)GlobalCounter, (int32_t)lara_item->anim_number,
		        (int32_t)lara_item->current_anim_state, (int32_t)lara_item->goal_anim_state,
		        bike ? bike->velocity : -1, (int32_t)item->speed,
		        (int32_t)item->pos.x_rot, (int32_t)item->pos.z_rot, (int32_t)item->pos.y_rot,
		        (int32_t)dont_exit_bike, CanGetOff(1), (int32_t)item->room_number,
		        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
		        (int32_t)item->flags, (int32_t)item->mesh_bits, (uint32_t)input);
		fflush(stderr);
	}

	BikeCheckGetOff();
}

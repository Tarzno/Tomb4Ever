#include "../tomb4/pch.h"
#include "laraflar.h"
#include "../specific/3dmath.h"
#include "objects.h"
#include "../specific/output.h"
#include "../specific/function_stubs.h"
#include "effect2.h"
#include "delstuff.h"
#include "items.h"
#include "control.h"
#include "collide.h"
#include "lara_states.h"
#include "sound.h"
#include "larafire.h"
#include "lara.h"
#include "gameflow.h"
#include "draw.h"
#include "tomb4fx.h"

#include "../tomb4/mod_config.h"
#include "../tomb4/tomb4plus/t4plus_objects.h"
#include "../tomb4/tomb4plus/t4plus_environment.h"
#include "trng/trng_flep_patches.h"
#include "trng/trng_script_parser.h"   // ng_script_is_trng

// TREP (0x42F330 -> 0xC45CC0, logs 795 / 988): a burning flare in the air
// throws sparks from its tip, (-6, 6, 48) in its own frame, 4 to 8 a frame,
// along a direction scattered round its axis (the scatter is applied to the
// flare's rotation alone - the exe pops the tip offset first; log 795 kept it,
// which tilted every spark by the tip, fixed in log 988); every fourth one
// with smoke.
static void TrepThrownFlareSparks(ITEM_INFO* item) {
	phd_PushUnitMatrix();
	phd_RotYXZ(item->pos.y_rot, item->pos.x_rot, item->pos.z_rot);
	phd_PushMatrix();
	phd_TranslateRel(-6, 6, 48);
	const int32_t x = item->pos.x_pos + (int32_t)mMXPtr[M03];
	const int32_t y = item->pos.y_pos + (int32_t)mMXPtr[M13];
	const int32_t z = item->pos.z_pos + (int32_t)mMXPtr[M23];
	phd_PopMatrix();
	const int32_t rz = (GetRandomDraw() & 0x1FF) + 0x200;
	const int32_t ry = (GetRandomDraw() & 0x7F) - 0x40;
	const int32_t rx = (GetRandomDraw() & 0x7F) - 0x40;
	phd_TranslateRel(rx, ry, rz);
	const int32_t xv = (int32_t)mMXPtr[M03], yv = (int32_t)mMXPtr[M13], zv = (int32_t)mMXPtr[M23];
	phd_PopMatrix();

	for (int32_t n = 0; n < (GetRandomDraw() & 3) + (n ? 5 : 4); n++)
		TriggerFlareSparks(x, y, z, xv, yv, zv, n >> 2);
}

void DrawFlareInAir(ITEM_INFO* item) {
	int16_t* bounds;
	int16_t* frm[2];
	int32_t rate;
	const bool trep_draw = NGFlepExePatches()->trep_flare_air_draw;
	bool lit = false;

	// DELIBERATE DEVIATION (the port's ruling, log 988, to keep the
	// lift): the flare is lifted by its frame's lowest point so a lying one
	// rests on the floor. That is upstream's - GENERAL_FIXES in Troye's
	// decompilation, made unconditional in 2022; the exe, stock and TREP's
	// alike, draws the flare at its position, half in the floor.
	bounds = GetBoundsAccurate(item);
	PHD_3DPOS drawn = item->pos;
	drawn.y_pos -= bounds[3];

	if (trep_draw) {
		// TREP's own draw (AoD Redux, Himalayan Mysteries; 0x42F330 -> 0xC45CC0,
		// log 988): lit by the room and the lights round it as any animating
		// is, where stock draws the flare full bright; nothing - and no sparks -
		// when S_GetObjectBounds finds it off screen. (Its other test, the grey
		// screen of the inventory, has no counterpart: the port's inventory
		// backdrop is a still, no scene is drawn behind it.)
		GetFrames(item, frm, &rate);
		phd_PushMatrix();
		phd_TranslateAbs(drawn.x_pos, drawn.y_pos, drawn.z_pos);
		phd_RotYXZ(item->pos.y_rot, item->pos.x_rot, item->pos.z_rot);
		const int32_t clip = S_GetObjectBounds(frm[0]);

		if (clip) {
			CalculateObjectLighting(item, frm[0]);
			lit = true;
			phd_PutPolygons(meshes[objects[FLARE_ITEM].mesh_index], clip);

			if (size_t(item->data) & 0x8000)
				TrepThrownFlareSparks(item);
		}

		phd_PopMatrix();
	} else {
		phd_PushMatrix();
		phd_TranslateAbs(drawn.x_pos, drawn.y_pos, drawn.z_pos);
		phd_RotYXZ(item->pos.y_rot, item->pos.x_rot, item->pos.z_rot);
		phd_PutPolygons_train(meshes[objects[FLARE_ITEM].mesh_index], 0);
		phd_PopMatrix();
	}

	// The image in a mirror room. TREP's draw has none (Himalayan's original
	// shows no thrown flare in its mirrors); stock's branch draws one, and the
	// port keeps it in every game - DELIBERATE DEVIATION in the TREP games (the
	// port's ruling, log 988: it is an improvement).
	// It mirrors the flare as drawn: lifted as above (until log 988 it was
	// mirrored from the unlifted position - in Himalayan's floor mirrors on top
	// of the flare itself), and in the TREP games lit as the flare is.
	// It is turned as a reflection: in a TRNG game TRNG's patch 0x30 (exe
	// 0x42F393, 1.3.0.7 0x100d47bb; log 1063), elsewhere the port's ruling
	// (log 1064) - stock's keeps the flare's own rotation
	// (T4P_DEBUG_MIRROR_UNTURNED=1).
	for (int32_t i = 0; i < t4p_mirror_count; i++) {
		if (item->room_number == t4p_mirror_info[i].mirror_room) {
			phd_PushMatrix();
			PHD_3DPOS mirrored_pos = T4PMirrorTurnsObjectImages() ? T4PMirrorObjectOnPlane(&t4p_mirror_info[i], drawn)
			                                                      : T4PMirrorUnrotated3DPosOnPlane(&t4p_mirror_info[i], drawn);
			phd_TranslateAbs(mirrored_pos.x_pos, mirrored_pos.y_pos, mirrored_pos.z_pos);
			phd_RotYXZ(mirrored_pos.y_rot, mirrored_pos.x_rot, mirrored_pos.z_rot);

			if (trep_draw) {
				const int32_t clip = S_GetObjectBounds(frm[0]);

				if (clip) {
					if (!lit) {
						CalculateObjectLighting(item, frm[0]);
						lit = true;
					}

					phd_PutPolygons(meshes[objects[FLARE_ITEM].mesh_index], clip);
				}
			} else
				phd_PutPolygons_train(meshes[objects[FLARE_ITEM].mesh_index], 0);

			phd_PopMatrix();

			// T4P_DEBUG_FLARE_AIR_DRAW=1: a thrown flare's image in a mirror room,
			// every 30th frame - the flare's position, the lift, where the flare
			// and its image are drawn, and how (log 988).
			if (T4P_GETENV("T4P_DEBUG_FLARE_AIR_DRAW") && GlobalCounter % 30 == 0) {
				fprintf(stderr, "FLARE_AIR_DRAW: gc=%u item %d room %d at %d,%d,%d rot %d,%d,%d lift %d -> flare y %d, image %d,%d,%d rot %d,%d,%d (mirror %d, dir %d, plane %d) %s\n",
				        (uint32_t)GlobalCounter, int32_t(item - items), item->room_number, item->pos.x_pos, item->pos.y_pos,
				        item->pos.z_pos, (int32_t)item->pos.x_rot, (int32_t)item->pos.y_rot, (int32_t)item->pos.z_rot,
				        -bounds[3], drawn.y_pos, mirrored_pos.x_pos, mirrored_pos.y_pos, mirrored_pos.z_pos,
				        (int32_t)mirrored_pos.x_rot, (int32_t)mirrored_pos.y_rot, (int32_t)mirrored_pos.z_rot, i,
				        (int32_t)t4p_mirror_info[i].direction, t4p_mirror_info[i].pivot_point,
				        trep_draw ? (lit ? "lit (TREP)" : "lit (TREP), off screen") : "full bright (stock)");
				fflush(stderr);
			}
		}
	}
}

void draw_flare_meshes() {
	lara.mesh_ptrs[LM_LHAND] = meshes[objects[FLARE_ANIM].mesh_index + LM_LHAND * 2];
}

void undraw_flare_meshes() {
	lara.mesh_ptrs[LM_LHAND] = meshes[objects[T4PlusGetLaraSlotID()].mesh_index + LM_LHAND * 2];
}

// What the exe's DoFlareLight (0x42F0A0) takes for its random number when a
// hand patch has removed the GetRandomControl call (log 784, Quest of Gold:
// five NOPs at 0x42F0BC - "steady flare light"). `mov esi,eax` still follows,
// so the number is whatever the CALLER left in eax:
//  - DoFlareInHand: GetLaraJointPos ends on `mov eax,[phd_mxptr]; sub eax,30h`,
//    the matrix stack pointer after its pop - the stack's base in the control
//    phase, a constant (FLARE_STALE_IN_HAND). The light sits 200 above and 96
//    beside the hand and never moves, its colour never changes, the dying
//    flicker never comes (the number is above 0x2000);
//  - CreateFlare: Lara's flare age (`movsx eax, lara.flare_age`);
//  - FlareControl: DoProperDetection reloads the item's room number before it
//    returns (0x42EFEE) - so a lying flare's light is offset and coloured by
//    the room it lies in, and always takes the dying flicker.
// The two mirror-room calls hold a stack address and the mirror's plane; they
// get the same values here as the calls beside them (no installed game with
// this patch has a mirror room).
#define FLARE_STALE_IN_HAND 0x753C70

// What TRNG's Customize=CUST_FLARE hangs on a burning flare - Tomb_NextGeneration.dll
// 0x100ce20a, called by numeric patch 0xF8 (0x42F0CB) once for every light of
// the flare, and by patch 0xF9 (0x42F222) a second time, at the light's own
// place, in the last 24 frames (log 1056; until then one random spark and a
// glow of one size, upstream's):
//
//  FFL_ADD_SPARKS       two sparks straight up, the second 20 higher, slower and
//                       never with smoke; weak in the first second and at the end
//  FFL_ADD_FIRE         tomb4's fire, and its sound (150), no installed game
//  FFL_ADD_GLOW_LIGHT   a halo of 64 to 95 (80 with FFL_FLAT_LIGHT) in the script's
//                       colour, three smaller with every frame of the last second,
//                       30 units beside the flare - every Beyond the Basics game
static void NGFlareExtras(const PHD_VECTOR* pos, int32_t flare_age) {
	const MOD_LEVEL_FLARE_INFO* flare_info = get_game_mod_level_flare_info(gfCurrentLevel);
	const int32_t lifetime = flare_info->flare_lifetime_in_ticks;

	if (flare_info->has_sparks) {
		const int32_t yvel = (flare_age < 30 || flare_age > lifetime - 24) ? -100 : -256;

		TriggerFlareSparks(pos->x, pos->y, pos->z, 0, yvel, 0, flare_info->sparks_include_smoke);
		TriggerFlareSparks(pos->x, pos->y - 20, pos->z, 0, yvel / 2, 0, 0);
	}

	if (flare_info->has_fire) {
		AddFire(pos->x, pos->y - 50, pos->z, 0, lara_item->room_number, 0);
		SoundEffect(SFX_LOOP_FOR_SMALL_FIRES, 0, SFX_DEFAULT);
	}

	if (flare_info->has_glow) {
		int32_t size = flare_info->flat_light ? 80 : (GetRandomControl() & 0x1F) + 64;
		const int32_t late = 30 - (lifetime - flare_age);

		if (late >= 0) {
			size -= 3 * late;

			if (size < 0)
				size = 0;
		}

		TriggerLightningGlow(pos->x - 30, pos->y, pos->z, RGBA(flare_info->light_color_r, flare_info->light_color_g, flare_info->light_color_b, size));
	}
}

// TRNG's ADD_LIGHT_BLINK (AddEffect; the DLL's 0x100610db): the steady light of a
// flare in a colour of its own, of which the DLL keeps the two upper bits of each
// part - log 1056.
void NGFlareBlinkLight(const PHD_VECTOR* pos, int32_t falloff, int32_t r, int32_t g, int32_t b) {
	const int32_t rnd = GetRandomControl();

	TriggerDynamic(pos->x + ((rnd & 0xF) << 3), pos->y + (rnd >> 1 & 120) - CLICK_SIZE, pos->z + (rnd >> 5 & 120), falloff, r & 0xC0, g & 0xC0, b & 0xC0);
}

int32_t DoFlareLight(PHD_VECTOR* pos, int32_t flare_age, int32_t caller_value) {
	int32_t x, y, z, r, g, b, rnd, falloff, ret;

	MOD_LEVEL_FLARE_INFO *flare_info = get_game_mod_level_flare_info(gfCurrentLevel);
	const NG_FLEP_EXE_PATCHES *fp = NGFlepExePatches();

	if (flare_age >= flare_info->flare_lifetime_in_ticks || !flare_age)
		return 0;

	rnd = fp->flare_light_no_random ? caller_value : GetRandomControl();
	NGFlareExtras(pos, flare_age);

	// TRNG's patch 0xF8: FFL_FLAT_LIGHT takes the chance out of the light's place
	// and of its first colours.
	if (flare_info->flat_light)
		rnd = 0x3FFF;

	x = pos->x + ((rnd & 0xF) << 3);
	y = pos->y + (rnd >> 1 & 120) - CLICK_SIZE;
	z = pos->z + (rnd >> 5 & 120);
	ret = 1;

	// FLEP 0x42F0F6/0x42F148: no ignition ramp. Below this age the light is off
	// on half the frames (still reporting "lit"), otherwise it is the full light.
	const int32_t flicker_age = fp->flare_flicker_age;

	if (flicker_age && flare_age < flicker_age && (GetRandomControl() & 1))
		return 1;

	// The steady light: until 90 frames before the end, and on most frames of
	// the dying flicker (one block in the exe, 0x42F19A - the decompilation
	// had a second copy of it with another red, and a blue of `>> 6 & 0x7F >> 2`
	// where the exe adds bit 5 of `rnd >> 8` a second time).
	const bool dying = flare_age >= (flare_info->flare_lifetime_in_ticks - 90);
	const bool last = flare_age >= (flare_info->flare_lifetime_in_ticks - 24);

	if (!flicker_age && flare_age < 4) {
		falloff = (rnd & 3) + 4 + flare_age * 4;

		if (falloff > 16)
			falloff -= (rnd >> 12) & 3;

		// 0x42F108: a hand patch turns the mask into an add, and the exe's
		// TriggerDynamic keeps the low byte of what comes out.
		if (fp->flare_start_r_add >= 0)
			r = ((rnd >> 4) + fp->flare_start_r_add + 8 * flare_age + 32) & 0xFF;
		else
			r = (rnd >> 4 & 0x1F) + 8 * flare_age + 32;
		g = (rnd & 0x1F) + 16 * (flare_age + 10);
		b = 16 * flare_age + ((rnd >> 8) & 0x1F);

		// AoD Redux (0x42F13A, log 785) pushes the three in another order:
		// blue gets the green term, green the red term, and red the low byte
		// of the light's y.
		if (fp->flare_start_reordered) {
			b = g;
			g = r;
			r = y & 0xFF;
		}
	} else if (!flicker_age && flare_age < 16) {
		falloff = (rnd & 1) + flare_age + 2;
		r = ((rnd >> 4) & 0x1F) + 4 * flare_age + 64;
		g = (rnd & 0x3F) + 4 * flare_age + 128;
		b = ((rnd >> 8) & 0x1F) + 4 * flare_age + 16;

		// AoD Redux (0x42F171): `push edx` for `push eax` - the green is the
		// red's random term alone.
		if (fp->flare_mid_green_is_red_term)
			g = (rnd >> 4) & 0x1F;
	} else if (!dying || (!last && rnd > 0x2000)) {
		falloff = flare_info->light_intensity;

		if (ng_script_is_trng) {
			// TRNG's patch 0xE1 (0x42F19E; DLL 0x100d87ec): the colour as the
			// script has it, every frame the same. The routine means to add
			// tomb4's random part first, but the jump behind each addition asks
			// for a carry that never comes, so the plain colour is loaded over the
			// sum, with and without FFL_FLAT_LIGHT - log 1056.
			r = flare_info->light_color_r;
			g = flare_info->light_color_g;
			b = flare_info->light_color_b;
		} else {
			r = (rnd >> 4 & 0x1F) + flare_info->light_color_r;
			g = (rnd & 0x3F) + flare_info->light_color_g;
			b = ((rnd >> 8) & 0x3F) + ((rnd >> 8) & 0x20) + flare_info->light_color_b;
		}
	} else if (!last) {
		if (flicker_age) {
			// FLEP 0x42F198: the dim flicker becomes the light going out - the
			// patch re-rolls GetRandomControl until it is odd, then returns lit.
			while (!(GetRandomControl() & 1)) {
			}
			return 1;
		}
		// The exe pushes blue first (0x42F1D9).
		b = GetRandomControl() & 0x7F;
		g = (GetRandomControl() & 0x3F) + fp->flare_dim_g_base;   // 192; AoD Redux 0 (0x42F1EA)
		r = (GetRandomControl() & fp->flare_dim_r_mask) + 64;
		falloff = (GetRandomControl() & 6) + (flare_info->light_intensity / 2);
		ret = 0;
	} else {
		falloff = flare_info->light_intensity - int32_t(float(((flare_age - (flare_info->flare_lifetime_in_ticks - 24)) >> 1)) * ((float)flare_info->light_intensity / 16.0f));

		if (ng_script_is_trng) {
			// Patch 0xF9 (0x42F222): the extras once more, and the plain colour as
			// above. (Its falloff counts from frame 876 whatever the flare's life
			// is - with a longer life a light of no size: not followed.)
			const PHD_VECTOR light = { x, y, z };
			NGFlareExtras(&light, flare_age);
			GetRandomControl();
			GetRandomControl();
			GetRandomControl();
			r = flare_info->light_color_r;
			g = flare_info->light_color_g;
			b = flare_info->light_color_b;
		} else {
			b = GetRandomControl() & 0x1F;
			g = (GetRandomControl() & 0x3F) + fp->flare_end_g_base;   // 192; AoD Redux 0 (0x42F22F)
			r = (GetRandomControl() & 0x3F) + fp->flare_end_r_base;
		}

		ret = rnd & 1;
	}

	// Clamp the lighting values
	if (r >= 0xff)
		r = 0xff;
	if (g >= 0xff)
		g = 0xff;
	if (b >= 0xff)
		b = 0xff;

	// T4P_DEBUG_FLARE_LIGHT=1: the light of the first frames, then of every 30th.
	if (T4P_GETENV("T4P_DEBUG_FLARE_LIGHT") && (flare_age < 20 || flare_age % 30 == 0 || flare_age >= flare_info->flare_lifetime_in_ticks - 95)) {
		fprintf(stderr, "FLARE_LIGHT: gc=%u age=%d number=%#x (%s) offset=%d,%d,%d falloff=%d rgb=%d,%d,%d lit=%d\n", (uint32_t)GlobalCounter,
		        flare_age, (uint32_t)rnd, fp->flare_light_no_random ? "the caller's" : "random", x - pos->x, y - pos->y, z - pos->z,
		        falloff, r, g, b, ret);
		fflush(stderr);
	}

	TriggerDynamic(x, y, z, falloff, r, g, b);

	return ret;
}

// TREP's flare sound (0xC45ED9 in hand, 0x42FC4A thrown; log 795): the looping
// sample, under water with the water flag and now and then a bubble.
static void TrepFlareSound(PHD_3DPOS *at, PHD_VECTOR *bubble_at, int16_t room_number) {
	const int16_t sample = NGFlepExePatches()->trep_flare_sample;

	if (room[room_number].flags & ROOM_UNDERWATER) {
		SoundEffect(sample, at, SFX_WATER);
		if (GetRandomControl() > 0x2000)
			CreateBubble((PHD_3DPOS *)bubble_at, room_number, 8, 7);
	} else {
		SoundEffect(sample, at, 0x2000004);
	}
}

void DoFlareInHand(int32_t flare_age) {
	PHD_VECTOR pos;
	const NG_FLEP_EXE_PATCHES *fp = NGFlepExePatches();

	pos.x = 11;
	pos.y = 32;
	pos.z = 41;
	if (fp->trep_flare) {
		// TREP (0x42F270 -> stub, log 795): its own hand offset, and while the
		// flare has more than 22 frames left four sparks a frame thrown along the
		// flare, with smoke when the draw random says so.
		pos.x = fp->trep_flare_hand[0];
		pos.y = fp->trep_flare_hand[1];
		pos.z = fp->trep_flare_hand[2];
	}
	GetLaraJointPos(&pos, LMX_HAND_L);

	if (fp->trep_flare && flare_age + 22 < get_game_mod_level_flare_info(gfCurrentLevel)->flare_lifetime_in_ticks) {
		for (int32_t i = 0; i < 4; i++) {
			const int32_t smoke = GetRandomDraw() >= 0x4500;
			PHD_VECTOR along = { fp->trep_flare_hand[2], fp->trep_flare_hand[0], fp->trep_flare_hand[1] - 0x1FF };
			GetLaraJointPos(&along, LMX_HAND_L);
			TriggerFlareSparks(pos.x, pos.y - 3, pos.z, pos.x - along.x, pos.y - along.y, pos.z - along.z, smoke);
		}
	}

	lara.left_arm.flash_gun = (int16_t)DoFlareLight(&pos, flare_age, FLARE_STALE_IN_HAND);

	if (fp->trep_flare && lara.flare_age && lara.flare_age < get_game_mod_level_flare_info(gfCurrentLevel)->flare_lifetime_in_ticks)
		TrepFlareSound(&lara_item->pos, &pos, lara_item->room_number);

	for (int32_t i = 0; i < t4p_mirror_count; i++) {
		if (lara_item->room_number == t4p_mirror_info[i].mirror_room) {
			PHD_VECTOR mirrored_vector = pos;
			mirrored_vector = T4PMirrorVectorOnPlane(&t4p_mirror_info[i], mirrored_vector);
			DoFlareLight(&mirrored_vector, flare_age, FLARE_STALE_IN_HAND);
		}
	}

	// TRLE
	MOD_LEVEL_FLARE_INFO *flare_info = get_game_mod_level_flare_info(gfCurrentLevel);

	if (lara.flare_age < flare_info->flare_lifetime_in_ticks) {
		// One dropped before it was struck stays dark when it is picked up (0x42F2FB, log 1056).
		if (lara.flare_age)
			lara.flare_age++;
	} else if (lara.gun_status == LG_NO_ARMS) {
		// FLEP "Safe flare throw" (log 742): its stub around this routine puts
		// LG_NO_ARMS back while Lara is in the air.
		if (!(NGFlepExePatches()->safe_flare_throw && lara_item->gravity_status))
			lara.gun_status = LG_UNDRAW_GUNS;
	}
}

void CreateFlare(int16_t object, int32_t thrown) {
	ITEM_INFO** itemlist;
	MESH_INFO** meshlist;
	ITEM_INFO* flare;
	FLOOR_INFO* floor;
	PHD_VECTOR pos;
	int32_t collided;
	int16_t flare_item, room_number;

	flare_item = CreateItem();

	if (flare_item != NO_ITEM) {
		collided = 0;
		flare = &items[flare_item];
		flare->object_number = object;
		flare->room_number = lara_item->room_number;

		pos.x = -16;
		pos.y = 32;
		pos.z = 42;
		GetLaraJointPos(&pos, LMX_HAND_L);
		flare->pos.x_pos = pos.x;
		flare->pos.y_pos = pos.y;
		flare->pos.z_pos = pos.z;

		room_number = lara_item->room_number;
		floor = GetFloor(pos.x, pos.y, pos.z, &room_number);
		itemlist = (ITEM_INFO**)&tsv_buffer[0];
		meshlist = (MESH_INFO**)&tsv_buffer[1024];

		if (GetCollidedObjects(flare, 0, 1, itemlist, meshlist, 0) || pos.y > GetHeight(floor, pos.x, pos.y, pos.z)) {
			collided = 1;
			flare->pos.y_rot = lara_item->pos.y_rot - 0x8000;
			flare->pos.x_pos = lara_item->pos.x_pos + (80 * phd_sin(flare->pos.y_rot) >> W2V_SHIFT);
			flare->pos.z_pos = lara_item->pos.z_pos + (80 * phd_cos(flare->pos.y_rot) >> W2V_SHIFT);
			flare->room_number = lara_item->room_number;
		} else {
			if (thrown)
				flare->pos.y_rot = lara_item->pos.y_rot;
			else
				flare->pos.y_rot = lara_item->pos.y_rot - 0x2000;

			flare->room_number = room_number;
		}

		InitialiseItem(flare_item);
		flare->pos.x_rot = 0;
		flare->pos.z_rot = 0;
		flare->shade = -1;

		if (thrown) {
			flare->speed = lara_item->speed + 50;
			flare->fallspeed = lara_item->fallspeed - 50;
		} else {
			flare->speed = lara_item->speed + 10;
			flare->fallspeed = lara_item->fallspeed + 50;
		}

		if (collided)
			flare->speed >>= 1;

		if (object == FLARE_ITEM) {
			if (DoFlareLight((PHD_VECTOR*)&flare->pos, lara.flare_age, lara.flare_age))
				flare->data = (void*)size_t((uint16_t)(lara.flare_age | 0x8000));
			else
				flare->data = (void*)size_t((lara.flare_age & (int16_t)0x7FFF));
		} else
			flare->item_flags[3] = lara.LitTorch;

		AddActiveItem(flare_item);
		flare->status = ITEM_ACTIVE;
	}
}

void set_flare_arm(int32_t frame) {
	int16_t anim_base;

	anim_base = objects[FLARE_ANIM].anim_index;

	if (frame >= 1) {
		if (frame < 33)
			anim_base += 1;
		else if (frame < 72)
			anim_base += 2;
		else if (frame < 95)
			anim_base += 3;
		else
			anim_base += 4;
	}

	lara.left_arm.anim_number = anim_base;
	lara.left_arm.frame_base = anims[anim_base].frame_ptr;
}

void ready_flare() {
	lara.gun_status = LG_NO_ARMS;
	lara.left_arm.x_rot = 0;
	lara.left_arm.y_rot = 0;
	lara.left_arm.z_rot = 0;
	lara.right_arm.x_rot = 0;
	lara.right_arm.y_rot = 0;
	lara.right_arm.z_rot = 0;
	lara.right_arm.lock = 0;
	lara.left_arm.lock = 0;
	lara.target = 0;
}

void draw_flare() {
	int16_t ani;

	if (lara_item->current_anim_state == AS_FLAREPICKUP || lara_item->current_anim_state == AS_PICKUP) {
		DoFlareInHand(lara.flare_age);
		lara.flare_control_left = 0;
		ani = 93;
	} else {
		lara.flare_control_left = 1;
		ani = lara.left_arm.frame_number + 1;

		if (ani < 33 || ani > 94)
			ani = 33;
		else if (ani == 46)
			draw_flare_meshes();
		else if (ani >= 72 && ani <= 93) {
			if (ani == 72) {
				if (room[lara_item->room_number].flags & ROOM_UNDERWATER)
					SoundEffect(SFX_OBJ_GEM_SMASH, &lara_item->pos, SFX_WATER);
				else
					SoundEffect(SFX_OBJ_GEM_SMASH, &lara_item->pos, SFX_DEFAULT);

				lara.flare_age = 1;
			}

			DoFlareInHand(lara.flare_age);
		} else if (ani == 94) {
			ready_flare();
			ani = 0;
			DoFlareInHand(lara.flare_age);
		}
	}

	lara.left_arm.frame_number = ani;
	set_flare_arm(ani);
}

void undraw_flare() {
	int16_t ani, ani2;

	ani = lara.left_arm.frame_number;
	ani2 = lara.flare_frame;
	lara.flare_control_left = 1;

	if (lara_item->goal_anim_state == AS_STOP && lara.vehicle == NO_ITEM) {
		if (lara_item->anim_number == LARA_ANIM_BREATH) {
			lara_item->anim_number = LARA_ANIM_THROWFLARE;
			ani2 = ani + anims[LARA_ANIM_THROWFLARE].frame_base;
			lara.flare_frame = ani2;
			lara_item->frame_number = ani2;
		}

		if (lara_item->anim_number == LARA_ANIM_THROWFLARE) {
			lara.flare_control_left = 0;

			if (ani2 >= anims[LARA_ANIM_THROWFLARE].frame_base + 31) {
				lara.request_gun_type = lara.last_gun_type;
				lara.gun_type = lara.last_gun_type;
				lara.gun_status = LG_NO_ARMS;
				InitialiseNewWeapon();
				lara.target = 0;
				lara.right_arm.lock = 0;
				lara.left_arm.lock = 0;
				lara_item->anim_number = LARA_ANIM_STOP;
				lara_item->frame_number = anims[LARA_ANIM_STOP].frame_base;
				lara_item->current_anim_state = AS_STOP;
				lara_item->goal_anim_state = AS_STOP;
				lara.flare_frame = anims[LARA_ANIM_STOP].frame_base;
				return;
			}

			ani2++;
			lara.flare_frame = ani2;
		}
	} else if (lara_item->current_anim_state == AS_STOP && lara.vehicle == NO_ITEM) {
		lara_item->anim_number = LARA_ANIM_STOP;
		lara_item->frame_number = anims[LARA_ANIM_STOP].frame_base;
	}

	if (ani >= 33 && ani < 72)
		ani = 1;

	if (!ani)
		ani = 1;
	else if (ani >= 72 && ani < 95) {
		ani++;

		if (ani == 94)
			ani = 1;
	} else if (ani >= 1 && ani < 33) {
		ani++;

		if (ani == 21) {
			CreateFlare(FLARE_ITEM, 1);
			undraw_flare_meshes();
			lara.flare_age = 0;
		} else if (ani == 33) {
			ani = 0;
			lara.gun_type = lara.last_gun_type;
			lara.request_gun_type = lara.last_gun_type;
			lara.gun_status = LG_NO_ARMS;;
			InitialiseNewWeapon();
			lara.target = 0;
			lara.left_arm.lock = 0;
			lara.right_arm.lock = 0;
			lara.flare_control_left = 0;
			lara.flare_frame = 0;
		}
	} else if (ani >= 95 && ani < 110) {
		ani++;

		if (ani == 110)
			ani = 1;
	}

	if (ani >= 1 && ani < 21)
		DoFlareInHand(lara.flare_age);

	lara.left_arm.frame_number = ani;
	set_flare_arm(lara.left_arm.frame_number);
}

void FlareControl(int16_t item_number) {
	ITEM_INFO* flare;
	int32_t x, y, z, xv, yv, zv, flare_age;

	flare = &items[item_number];

	// T4Plus - swamp
	if (T4PlusIsRoomSwamp(&room[flare->room_number])) {
		KillItem(item_number);
		return;
	}

	if (flare->fallspeed) {
		flare->pos.x_rot += DEGREES_TO_ROTATION(3);
		flare->pos.z_rot += DEGREES_TO_ROTATION(5);
	} else {
		flare->pos.x_rot = 0;
		flare->pos.z_rot = 0;
	}

	x = flare->pos.x_pos;
	y = flare->pos.y_pos;
	z = flare->pos.z_pos;
	xv = flare->speed * phd_sin(flare->pos.y_rot) >> W2V_SHIFT;
	zv = flare->speed * phd_cos(flare->pos.y_rot) >> W2V_SHIFT;
	flare->pos.x_pos += xv;
	flare->pos.z_pos += zv;

	if (room[flare->room_number].flags & ROOM_UNDERWATER) {
		flare->fallspeed += (5 - flare->fallspeed) / 2;
		flare->speed += (5 - flare->speed) / 2;
	} else
		flare->fallspeed += 6;

	yv = flare->fallspeed;
	flare->pos.y_pos += yv;
	DoProperDetection(item_number, x, y, z, xv, yv, zv);
	flare_age = int32_t(size_t(flare->data) & 0x7FFF);

	// The exe's 0x42FC35, which TRNG rewrites with the level's lifetime at every level start, as the other five sites
	// (log 1131; it followed FLEP's value alone, so a thrown flare went out at 30 s where a script set 60 or 600).
	if (flare_age >= get_game_mod_level_flare_info(gfCurrentLevel)->flare_lifetime_in_ticks) {
		if (!flare->fallspeed && !flare->speed) {
			if (T4P_GETENV("T4P_DEBUG_FLARE_LIGHT")) {
				fprintf(stderr, "FLARE_LIGHT: gc=%u thrown flare item %d burnt out at age %d - removed\n", (uint32_t)GlobalCounter,
				        (int32_t)item_number, flare_age);
				fflush(stderr);
			}
			KillItem(item_number);
			return;
		}
	} else
		flare_age++;

	if (DoFlareLight((PHD_VECTOR*)&flare->pos, flare_age, flare->room_number)) {
		for (int32_t i = 0; i < t4p_mirror_count; i++) {
			if (flare->room_number == t4p_mirror_info[i].mirror_room) {
				flare->pos = T4PMirrorUnrotated3DPosOnPlane(&t4p_mirror_info[i], flare->pos);
				DoFlareLight((PHD_VECTOR*)&flare->pos, flare_age, flare->room_number);
				flare->pos = T4PMirrorUnrotated3DPosOnPlane(&t4p_mirror_info[i], flare->pos);
			}
		}

		flare_age |= 0x8000;

		if (NGFlepExePatches()->trep_flare)
			TrepFlareSound(&flare->pos, (PHD_VECTOR *)&flare->pos, flare->room_number);
	}

	flare->data = (void*)(size_t(flare_age) & 0xffffffff);
}

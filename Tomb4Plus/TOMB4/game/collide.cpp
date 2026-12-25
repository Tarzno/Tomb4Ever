#include "../tomb4/pch.h"
#include "collide.h"
#include "trng/trng_script_parser.h"
#include "draw.h"
#include "objects.h"
#include "control.h"
#include "../specific/function_stubs.h"
#include "effects.h"
#include "effect2.h"
#include "debris.h"
#include "sphere.h"
#include "../specific/3dmath.h"
#include "items.h"
#include "sound.h"
#include "lara_states.h"
#include "lara.h"
#include "lara1gun.h"
#include "switch.h"
#include "../specific/file.h"

#include "trng/trng.h"
#include "trng/trng_extra_state.h"
#include "trng/trng_animation.h"
#include "../tomb4/mod_config.h"
#include "../tomb4/tomb4plus/t4plus_objects.h"
#include "gameflow.h"
#include "traps.h"
#include "trng/trng_flep_patches.h"
#include "../specific/input.h"

static int16_t StarGateBounds[] = {
	-HALF_BLOCK_SIZE,
	HALF_BLOCK_SIZE,
	-BLOCK_SIZE,
	-((CLICK_SIZE * 3) + HALF_CLICK_SIZE),
	-(QUARTER_CLICK_SIZE + (QUARTER_CLICK_SIZE / 2)),
	(QUARTER_CLICK_SIZE + (QUARTER_CLICK_SIZE / 2)),

	-HALF_BLOCK_SIZE,
	HALF_BLOCK_SIZE,
	-(HALF_CLICK_SIZE),
	0,
	-(QUARTER_CLICK_SIZE + (QUARTER_CLICK_SIZE / 2)),
	(QUARTER_CLICK_SIZE + (QUARTER_CLICK_SIZE / 2)),

	-HALF_BLOCK_SIZE,
	-(CLICK_SIZE + HALF_CLICK_SIZE),
	-BLOCK_SIZE,
	0,
	-(QUARTER_CLICK_SIZE + (QUARTER_CLICK_SIZE / 2)),
	(QUARTER_CLICK_SIZE + (QUARTER_CLICK_SIZE / 2)),

	(CLICK_SIZE + HALF_CLICK_SIZE),
	HALF_BLOCK_SIZE,
	-BLOCK_SIZE,
	0,
	-(QUARTER_CLICK_SIZE + (QUARTER_CLICK_SIZE / 2)),
	(QUARTER_CLICK_SIZE + (QUARTER_CLICK_SIZE / 2))
};

int16_t GlobalCollisionBounds[6];

void ShiftItem(ITEM_INFO* item, COLL_INFO* coll) {
	item->pos.x_pos += coll->shift.x;
	item->pos.y_pos += coll->shift.y;
	item->pos.z_pos += coll->shift.z;
	coll->shift.z = 0;
	coll->shift.y = 0;
	coll->shift.x = 0;
}

int32_t GetCollidedObjects(ITEM_INFO* item, int32_t rad, int32_t noInvisible, ITEM_INFO** StoredItems, MESH_INFO** StoredStatics, int32_t StoreLara) {
	MESH_INFO* mesh;
	ROOM_INFO* r;
	ITEM_INFO* item2;
	int16_t* doors;
	int16_t* bounds;
	int32_t j, sy, cy, dx, dy, dz, num;
	int16_t rooms[22];
	int16_t switch_bounds[6];
	int16_t room_count, statics_count, items_count, item_number, next_item;

	rooms[0] = item->room_number;
	r = &room[rooms[0]];
	doors = r->door;
	room_count = 1;
	statics_count = 0;
	items_count = 0;

	if (doors) {
		for (int32_t i = *doors++; i > 0; i--, doors += 16) {
			for (j = 0; j < room_count; j++)
				if (rooms[j] == *doors)
					break;

			if (j == room_count) {
				rooms[room_count] = *doors;
				room_count++;
			}
		}
	}

	if (StoredStatics) {
		for (int32_t i = 0; i < room_count; i++) {
			r = &room[rooms[i]];
			mesh = r->mesh;

			for (j = r->num_meshes; j > 0; j--, mesh++) {
				if (mesh->Flags & 1) {
					// TRNG Patch 0xA0 (GetCollidedObjects): a static whose OCB
					// carries NG_STATIC_OCB_NO_COLLISION is skipped outright -
					// unless it is SCALED, where the low OCB bits are the scale
					// percentage and must not be read as flags (the DLL skips
					// the test exactly like this). CollideStaticObjects already
					// had the same gate (Patch 0x9F); this path lacked it, so
					// the minecart's overhead-obstacle scan bonked Lara on the
					// jinglehellrock wall lamps the author had explicitly
					// placed with collision OFF (room 173, Flags=0x0004).
					if (get_game_mod_global_info()->trng_statics_extended_ocb &&
					        !(mesh->Flags & NG_STATIC_OCB_SCALE) && (mesh->Flags & NG_STATIC_OCB_NO_COLLISION))
						continue;
					bounds = &static_objects[mesh->static_number].x_minc;
					// TRNG per-static SCALE also resizes the collision box (verified against
					// Tomb_NextGeneration.dll @0x100cec48 - same (flags & 0x0FF8)/400 factor
					// as the draw path). Without it a grown static lets Lara clip through and
					// a shrunk one blocks empty space. Off with T4P_DEBUG_DISABLE_STATIC_SCALE.
					int16_t ng_scaled_bounds[6];
					static const bool ng_static_scale_off = T4P_GETENV("T4P_DEBUG_DISABLE_STATIC_SCALE") != NULL;
					if (!ng_static_scale_off && (mesh->Flags & NG_STATIC_OCB_SCALE)) {
						int32_t ng_scale_units = mesh->Flags & NG_STATIC_OCB_SCALE_MASK;
						if (ng_scale_units > 0 && ng_scale_units != NG_STATIC_OCB_SCALE_IDENTITY) {
							for (int32_t b = 0; b < 6; b++)
								ng_scaled_bounds[b] = (int16_t)(((int32_t)bounds[b] * ng_scale_units) / NG_STATIC_OCB_SCALE_IDENTITY);
							bounds = ng_scaled_bounds;
						}
					}

					if (item->pos.y_pos + rad + 128 >= mesh->y + bounds[2] && item->pos.y_pos - rad - 128 <= mesh->y + bounds[3]) {
						sy = phd_sin(mesh->y_rot);
						cy = phd_cos(mesh->y_rot);
						dx = item->pos.x_pos - mesh->x;
						dz = item->pos.z_pos - mesh->z;
						num = (dx * cy - sy * dz) >> W2V_SHIFT;

						if (rad + num + 128 >= bounds[0] && num - rad - 128 <= bounds[1]) {
							num = (dx * sy + cy * dz) >> W2V_SHIFT;

							if (rad + num + 128 >= bounds[4] && num - rad - 128 <= bounds[5]) {
								StoredStatics[statics_count] = mesh;
								statics_count++;

								if (!rad) {
									StoredItems[0] = 0;
									return 1;
								}
							}
						}
					}
				}
			}
		}

		StoredStatics[statics_count] = 0;
	}

	for (int32_t i = 0; i < room_count; i++) {
		item_number = room[rooms[i]].item_number;

		while (item_number != NO_ITEM) {
			item2 = &items[item_number];
			next_item = item2->next_item;

			if (item2 == item) {	//don't get the item we're checking for
				item_number = next_item;
				continue;
			}

			if (!StoreLara && item2 == lara_item) {	//don't get lara if we don't want her
				item_number = next_item;
				continue;
			}

			// T4Plus: Animation safety check
			if (item2->anim_number < 0 || item2->anim_number >= num_anims) {
				item_number = next_item;
				continue;
			}

			if (item2->flags & IFL_CLEARBODY) {	//don't get clearbodies
				item_number = next_item;
				continue;
			}

			if (item2->object_number == BURNING_FLOOR || !objects[item2->object_number].collision && item2->object_number != T4PlusGetLaraSlotID()) {	//don't get objects without collision
				item_number = next_item;
				continue;
			}

			// Stock tomb4 also skipped any object with no draw_routine here.
			// TRNG NOPs that test out (Tomb4PatchedCode.txt 0x4487A9..0x4487B6,
			// 14 NOP bytes between the collision test and the mesh_bits one),
			// so on the TRNG engine an undrawn item such as a FLAME_EMITTER IS
			// a collision partner. Coyote Creek 2's TNT relies on exactly that:
			// its script activates a level-placed GRENADE at the same point as
			// the emitter that lit the fuse, and the grenade's first
			// ControlGrenade tick finds the emitter and detonates (log 619).
			// With the stock test it found nothing, lay armed in the rubble,
			// and blew up under Lara's feet later.
			// A game that does not run TRNG keeps the stock test (0x4487A9): an
			// object without a draw routine is no collision partner - unless its
			// own exe NOPs the jump too (Quest of Gold, Himalayan Mysteries). So
			// the test is back for Plain of Jars, Sanctuary and AoD Redux (log 785).
			if (!ng_script_is_trng && !NGFlepExePatches()->collided_without_draw_routine && !objects[item2->object_number].draw_routine) {
				item_number = next_item;
				continue;
			}

			// TREP's standing pushables (AoD Redux, Himalayan Mysteries; 0x4487BC
			// stub, log 785): a pushable with an OCB - a block Lara can stand
			// on - is never a collided object; its raised floor is what is left.
			if (NGFlepExePatches()->collided_skip_standing_pushables && item2->object_number >= PUSHABLE_OBJECT1 &&
			        item2->object_number <= PUSHABLE_OBJECT5 && item2->trigger_flags) {
				item_number = next_item;
				continue;
			}

			if (!item2->mesh_bits) {	//don't get objects that are not drawn
				item_number = next_item;
				continue;
			}

			if (noInvisible && item2->status == ITEM_INVISIBLE) {	//don't get invisibles if we don't want them
				item_number = next_item;
				continue;
			}

			dx = item->pos.x_pos - item2->pos.x_pos;
			dy = item->pos.y_pos - item2->pos.y_pos;
			dz = item->pos.z_pos - item2->pos.z_pos;

			if (dx < -(BLOCK_SIZE * 2) || dx > (BLOCK_SIZE * 2) || dy < -(BLOCK_SIZE * 2) || dy > (BLOCK_SIZE * 2) || dz < -(BLOCK_SIZE * 2) || dz > (BLOCK_SIZE * 2)) {	//further than 2 blocks? bye
				item_number = next_item;
				continue;
			}

			bounds = GetBestFrame(item2);

			if (item->pos.y_pos + rad + HALF_CLICK_SIZE < item2->pos.y_pos + bounds[2] || item->pos.y_pos - rad - HALF_CLICK_SIZE > item2->pos.y_pos + bounds[3]) {
				item_number = next_item;
				continue;
			}

			sy = phd_sin(item2->pos.y_rot);
			cy = phd_cos(item2->pos.y_rot);
			dx = item->pos.x_pos - item2->pos.x_pos;
			dz = item->pos.z_pos - item2->pos.z_pos;
			num = (dx * cy - sy * dz) >> W2V_SHIFT;

			if (item2->object_number == TURN_SWITCH) {
				switch_bounds[0] = -CLICK_SIZE;
				switch_bounds[1] = CLICK_SIZE;
				switch_bounds[4] = -CLICK_SIZE;
				switch_bounds[5] = CLICK_SIZE;
				bounds = switch_bounds;
			}

			if (rad + num + HALF_CLICK_SIZE >= bounds[0] && num - rad - HALF_CLICK_SIZE <= bounds[1]) {
				num = (dx * sy + cy * dz) >> W2V_SHIFT;

				if (rad + num + HALF_CLICK_SIZE >= bounds[4] && num - rad - HALF_CLICK_SIZE <= bounds[5]) {
					StoredItems[items_count] = item2;
					items_count++;

					if (!rad)
						return 1;
				}
			}

			item_number = next_item;
		}
	}

	StoredItems[items_count] = 0;
	return items_count | statics_count;
}

void GenericDeadlyBoundingBoxCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	ITEM_INFO* item;
	int32_t dx, dy, dz;

	item = &items[item_number];

	if (item->status != ITEM_INVISIBLE && item->item_flags[3] && TestBoundsCollide(item, l, coll->radius)) {
		dx = lara_item->pos.x_pos;
		dy = lara_item->pos.y_pos;
		dz = lara_item->pos.z_pos;

		if (ItemPushLara(item, l, coll, 1, 1)) {
			lara_item->hit_points -= item->item_flags[3];
			dx -= lara_item->pos.x_pos;
			dy -= lara_item->pos.y_pos;
			dz -= lara_item->pos.z_pos;

			if ((dx || dy || dz) && TriggerActive(item))
				DoBloodSplat(l->pos.x_pos + (GetRandomControl() & 0x3F) - 32, l->pos.y_pos - (GetRandomControl() & 0x1FF) - CLICK_SIZE, l->pos.z_pos + (GetRandomControl() & 0x3F) - (QUARTER_CLICK_SIZE / 2), (item->item_flags[3] >> 5) + (GetRandomControl() & 0x3) + 2, (int16_t)(2 * GetRandomControl()), l->room_number);

			if (!coll->enable_baddie_push) {
				lara_item->pos.x_pos += dx;
				lara_item->pos.y_pos += dy;
				lara_item->pos.z_pos += dz;
			}
		}
	}
}

void GenericSphereBoxCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	ITEM_INFO* item;
	SPHERE* sptr;
	int32_t TouchBits, DeadlyBits, dx, dy, dz;
	int16_t y_rot;

	item = &items[item_number];

	// TEMP DEBUG (ABC swinging-blade repro): trace the whole harm chain for
	// one sphere-box trap item every few frames.
	const bool dbg_chain = T4P_GETENV("T4P_DEBUG_CHAIN") &&
	        item_number == atoi(T4P_GETENV("T4P_DEBUG_CHAIN")) &&
	        (T4P_GETENV("T4P_DEBUG_CHAIN_EVERY_FRAME") || (GlobalCounter % 5) == 0);
	if (dbg_chain) {
		int16_t* db = GetBestFrame(item);
		int16_t* lb = GetBestFrame(l);
		fprintf(stderr, "CHAIN: gc=%u item=%d status=%d bounds=%d anim_rel=%d frame=%d flags01=%#x dmg=%d "
		        "ibox=[%d..%d, %d..%d, %d..%d] iy=%d ly=%d lbox_y=[%d..%d] dx=%d dz=%d\n",
		        (uint32_t)GlobalCounter, item_number, item->status,
		        TestBoundsCollide(item, l, coll->radius),
		        item->anim_number - objects[item->object_number].anim_index,
		        item->frame_number - anims[item->anim_number].frame_base,
		        *(int32_t*)&item->item_flags[0], item->item_flags[3],
		        db[0], db[1], db[2], db[3], db[4], db[5],
		        item->pos.y_pos, l->pos.y_pos, lb[2], lb[3],
		        l->pos.x_pos - item->pos.x_pos, l->pos.z_pos - item->pos.z_pos);
		fflush(stderr);
	}

	if (item->status != ITEM_INVISIBLE && TestBoundsCollide(item, l, coll->radius)) {
		TouchBits = TestCollision(item, l);
		if (dbg_chain) {
			fprintf(stderr, "CHAIN: gc=%u touchbits=%#x\n", (uint32_t)GlobalCounter, TouchBits);
			fflush(stderr);
		}

		// T4P_DEBUG_CHAIN_NOPUSH: report the touch and do nothing, so a parked
		// Lara can log a trap's whole cycle instead of being shoved off it on
		// the first contact (Requiem's lava-walkway blade, log 642).
		if (TouchBits && dbg_chain && T4P_GETENV("T4P_DEBUG_CHAIN_NOPUSH")) {
			TouchBits = 0;
		}

		if (TouchBits) {
			y_rot = item->pos.y_rot;
			item->pos.y_rot = 0;
			GetSpheres(item, Slist, 1);
			item->pos.y_rot = y_rot;
			DeadlyBits = *(int32_t*)&item->item_flags[0];

			if (item->item_flags[2])
				TouchBits &= ~0x1;

			if (TouchBits) {
				sptr = Slist;

				do {
					if (TouchBits & 0x1) {
						GlobalCollisionBounds[0] = (int16_t)(sptr->x - item->pos.x_pos - sptr->r);
						GlobalCollisionBounds[2] = (int16_t)(sptr->y - item->pos.y_pos - sptr->r);
						GlobalCollisionBounds[4] = (int16_t)(sptr->z - item->pos.z_pos - sptr->r);
						GlobalCollisionBounds[1] = (int16_t)(sptr->x - item->pos.x_pos + sptr->r);
						GlobalCollisionBounds[3] = (int16_t)(sptr->y - item->pos.y_pos + sptr->r);
						GlobalCollisionBounds[5] = (int16_t)(sptr->z - item->pos.z_pos + sptr->r);
						dx = lara_item->pos.x_pos;
						dy = lara_item->pos.y_pos;
						dz = lara_item->pos.z_pos;

						if (ItemPushLara(item, l, coll, DeadlyBits & 0x1, 3) && DeadlyBits & 0x1) {
							if (T4P_GETENV("T4P_DEBUG_CHAIN")) {
								fprintf(stderr, "CHAIN: gc=%u DAMAGE %d (hp %d -> %d)\n",
								        (uint32_t)GlobalCounter, item->item_flags[3],
								        lara_item->hit_points, lara_item->hit_points - item->item_flags[3]);
								fflush(stderr);
							}
							lara_item->hit_points -= item->item_flags[3];
							dx -= lara_item->pos.x_pos;
							dy -= lara_item->pos.y_pos;
							dz -= lara_item->pos.z_pos;

							if ((dx || dy || dz) && TriggerActive(item))
								DoBloodSplat(l->pos.x_pos + (GetRandomControl() & 0x3F) - 32, sptr->y + (GetRandomControl() & 0x1F) - 16, l->pos.z_pos + (GetRandomControl() & 0x3F) - 32, (item->item_flags[3] >> 5) + (GetRandomControl() & 0x3) + 2, (int16_t)(2 * GetRandomControl()), l->room_number);

							if (!coll->enable_baddie_push) {
								lara_item->pos.x_pos += dx;
								lara_item->pos.y_pos += dy;
								lara_item->pos.z_pos += dz;
							}
						}
					}

					TouchBits >>= 1;
					sptr++;
					DeadlyBits >>= 1;
				} while (TouchBits);
			}
		}
	}
}

void CreatureCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	ITEM_INFO* item;
	int16_t* bounds;
	int32_t x, z, rx, rz, c, s;

	item = &items[item_number];

	if (TestBoundsCollide(item, l, coll->radius) && TestCollision(item, l)) {
		// The water test (log 870). The stock exe (0x446C31) leaves Lara alone only while she is UNDER
		// water: `cmp ax,1 / je` - its second test (`xor ecx,ecx / test ax,ax / sete cl / cmp ecx,2 / je`)
		// compares a truth value with 2 and never holds, so at the surface only enable_baddie_push decides.
		// TRNG removes the underwater skip too: a start-up patch writes `74 15 90 90 90 90` over that
		// `je` at 0x446C3B (every installed TRNG build, from its unconditional start-up list - K
		// 0x1000d98f, Coyote Creek 2 0x1000e245), so in a TRNG game a creature pushes Lara in EVERY
		// water state. At the surface LaraSurface still leaves enable_baddie_push off unless the game
		// has FLEP's "Fix collision when swimming on water surface" (larasurf.cpp). Until log 870 the
		// port skipped at the surface as well, and under water in TRNG games too: there Lara swam through
		// a crocodile, and that FLEP fix never reached a creature. T4P_DEBUG_CREATURE_PUSH=1 traces it.
		// T4P_DEBUG_CREATURE_PUSH_BEFORE_870=1 brings back the port's old test, for an A/B.
		bool water_skip = T4P_GETENV("T4P_DEBUG_CREATURE_PUSH_BEFORE_870")
		                      ? (lara.water_status == LW_UNDERWATER || lara.water_status == LW_SURFACE)
		                      : (lara.water_status == LW_UNDERWATER && !ng_script_is_trng);

		int32_t px = l->pos.x_pos, py = l->pos.y_pos, pz = l->pos.z_pos;

		if (!water_skip) {
			if (coll->enable_baddie_push)
				ItemPushLara(item, l, coll, coll->enable_spaz, 0);
			else if (coll->enable_spaz) {
				bounds = GetBestFrame(item);
				// 0x446C81-0x446CDE: turned by the CREATURE's angle, and its middle in x and z
				// (the decomp: Lara's angle, and half its height for z - log 1057).
				s = phd_sin(item->pos.y_rot);
				c = phd_cos(item->pos.y_rot);
				x = (bounds[0] + bounds[1]) / 2;
				z = (bounds[4] + bounds[5]) / 2;
				rx = (l->pos.x_pos - item->pos.x_pos) - ((c * x + s * z) >> W2V_SHIFT);
				rz = (l->pos.z_pos - item->pos.z_pos) - ((c * z - s * x) >> W2V_SHIFT);

				if (bounds[3] - bounds[2] > CLICK_SIZE) {
					lara.hit_direction = uint16_t((l->pos.y_rot - phd_atan(rz, rx) - 0x6000)) >> W2V_SHIFT;
					lara.hit_frame++;

					if (lara.hit_frame > 30)
						lara.hit_frame = 30;
				}
			}
		}

		if (T4P_GETENV("T4P_DEBUG_CREATURE_PUSH")) {
			fprintf(stderr, "CREATURE_PUSH: gc=%u item %d (obj %d) water_status %d trng %d baddie_push %d spaz %d -> %s; lara %d,%d,%d moved %d,%d,%d\n",
			        (uint32_t)GlobalCounter, (int32_t)item_number, (int32_t)item->object_number, (int32_t)lara.water_status,
			        (int32_t)ng_script_is_trng, (int32_t)coll->enable_baddie_push, (int32_t)coll->enable_spaz,
			        water_skip ? "skipped" : (coll->enable_baddie_push ? "push" : (coll->enable_spaz ? "spaz" : "nothing")),
			        px, py, pz, l->pos.x_pos - px, l->pos.y_pos - py, l->pos.z_pos - pz);
			fflush(stderr);
		}
	}
}

int32_t FindGridShift(int32_t src, int32_t dst) {
	int32_t srcw, dstw;

	srcw = src >> WALL_SHIFT;
	dstw = dst >> WALL_SHIFT;

	if (srcw == dstw)
		return 0;

	src &= (BLOCK_SIZE - 1);

	if (dstw > srcw)
		return (BLOCK_SIZE + 1) - src;
	else
		return -1 - src;
}

int16_t GetTiltType(FLOOR_INFO* floor, int32_t x, int32_t y, int32_t z) {
	ROOM_INFO* r;
	int16_t* data;
	int16_t type, t0, t1, t2, t3, tilt, x2, z2, x3, y2;

	while (floor->pit_room != 255) {
		if (CheckNoColFloorTriangle(floor, x, z) == 1)
			break;

		r = &room[floor->pit_room];
		floor = &r->floor[((z - r->z) >> WALL_SHIFT) + (((x - r->x) >> WALL_SHIFT) * r->x_size)];
	}

	if (y + 512 < floor->floor << 8)
		return 0;

	if (floor->index) {
		data = &floor_data[floor->index];
		type = (data[0] & 0x1F);

		if (type == TILT_TYPE)
			return data[1];

		if (type == SPLIT1 || type == SPLIT2 || type == NOCOLF1T || type == NOCOLF2T || type == NOCOLF1B || type == NOCOLF2B) {
			tilt = data[1];
			t0 = tilt & 0xF;
			t1 = (tilt >> 4) & 0xF;
			t2 = (tilt >> 8) & 0xF;
			t3 = (tilt >> 12) & 0xF;
			x2 = x & 0x3FF;
			z2 = z & 0x3FF;
			type = type & 0x1F;

			if (type == SPLIT1 || type == NOCOLF1T || type == NOCOLF1B) {
				if (x2 > BLOCK_SIZE - z2) {
					x3 = t3 - t0;
					y2 = t3 - t2;
				} else {
					x3 = t2 - t1;
					y2 = t0 - t1;
				}
			} else if (x2 > z2) {
				x3 = t3 - t0;
				y2 = t0 - t1;
			} else {
				x3 = t2 - t1;
				y2 = t3 - t2;
			}

			return ((x3 << 8) | (y2 & 0xFF));
		}
	}

	return 0;
}

// ItemPushLara / ItemPushLaraStatic push Lara out of an overlapping object, then
// re-run GetCollisionInfo to validate the pushed position, rejecting the push (and
// resetting Lara to coll->old) if that query is anything but CT_NONE. In vanilla
// tomb4 that inner query has NO Lara-vs-static collision, so only real room-geometry
// walls reject a push. TRNG keeps its "still collision" (CUST_SET_STILL_COLLISION /
// COLL_STATICS) as a separate layer and never lets it poison this check. Our port
// routes still collision through CollideStaticObjects *inside* GetCollisionInfo, so
// without this guard a COLL_STATICS static merely BRUSHED on Lara's side returns a
// non-CT_NONE coll_type, the push is rejected every frame, and Lara freezes in place
// next to it - AnotherBloodyChristmas "Jingle Hell Rock" excavator cabin, where the
// south railing (static 136) sat one radius off the walkway and pinned her at the
// doorway. Set true only for the duration of those inner validation queries so the
// frontal "stop at a static wall" behaviour (via lara_col_run's own GetCollisionInfo)
// is untouched.
static bool g_suppress_still_static_collision = false;

// The still-collision WALL RESPONSE, shared by the static pass and the moveable
// (COLL_ANIMATINGS) pass below. Given the obstacle's world-space AABB and Lara's
// query box, it resolves the vanilla wall reaction - shift + CT_FRONT/LEFT/RIGHT -
// which her own state code then acts on (LaraDeflectEdge stops her on CT_FRONT and
// turns her 5 degrees per frame on CT_LEFT/CT_RIGHT).
//
// SINCE LOG 818 THIS IS THE OLD MODEL: a TRNG level's still collision is
// NGStillCollisionRoutine below (TRNG's own, FAST_TURNING included); this
// response is left for the per-static hard_collision flag and the A/B switch.
//
// NOTE (written for log 563, kept for the record): TRNG does not
// use this reaction for still collision at all. Its own routine
// (Tomb_NextGeneration.dll 0x100c6824) keeps a per-frame hit record at 0x10242ab5,
// gates on Lara's anim STATE through a byte table at 0x100c7571, and then either
// STOPS her (zeroes item->speed and restores the saved x/z, 0x100c749f) or TURNS
// her (0x100c7470: `lara_item->pos.y_rot += turn`). The turn is picked from a
// SIXTEEN-way table of the obstacle's facing crossed with the eight-way direction
// Lara approached from, as +/-step or +/-2*step, where step is 0x180 normally and
// 0x280 when COLL_FAST_TURNING is set (0x100c72c6). That is 2.1 / 3.5 degrees per
// frame, or 4.2 / 7.0 for the doubled facings; vanilla's deflection below is a
// flat 5 degrees with no dependence on the obstacle's facing at all.
//
// So the flag is not a knob that can be turned here: there is no per-facing turn
// for it to scale. Honouring it means porting TRNG's turn response wholesale,
// which would change the reaction in every COLL_STATICS level already
// play-confirmed on this one (ABC, TRBiohazard, MoA). See docs/port-changes.md.
static void ApplyStillCollisionResponse(COLL_INFO* coll, int32_t x, int32_t z,
                                        int32_t lxmin, int32_t lxmax, int32_t lzmin, int32_t lzmax,
                                        int32_t xmin, int32_t xmax, int32_t zmin, int32_t zmax) {
	int32_t ls, rs, xs, zs;

	ls = lxmax - xmin;
	rs = xmax - lxmin;
	xs = ls >= rs ? rs : -ls;

	ls = lzmax - zmin;
	rs = zmax - lzmin;
	zs = ls >= rs ? rs : -ls;

	switch (coll->quadrant) {
		case NORTH:
			if (xs > coll->radius || xs < -coll->radius) {
				coll->shift.x = coll->old.x - x;
				coll->shift.z = zs;
				coll->coll_type = CT_FRONT;
			} else if (xs > 0) {
				coll->shift.x = xs;
				coll->shift.z = 0;
				coll->coll_type = CT_LEFT;
			} else if (xs < 0) {
				coll->shift.x = xs;
				coll->shift.z = 0;
				coll->coll_type = CT_RIGHT;
			}

			break;
		case EAST:
			if (zs > coll->radius || zs < -coll->radius) {
				coll->shift.x = xs;
				coll->shift.z = coll->old.z - z;
				coll->coll_type = CT_FRONT;
			} else if (zs > 0) {
				coll->shift.x = 0;
				coll->shift.z = zs;
				coll->coll_type = CT_RIGHT;
			} else if (zs < 0) {
				coll->shift.x = 0;
				coll->shift.z = zs;
				coll->coll_type = CT_LEFT;
			}
			break;
		case SOUTH:
			if (xs > coll->radius || xs < -coll->radius) {
				coll->shift.x = coll->old.x - x;
				coll->shift.z = zs;
				coll->coll_type = CT_FRONT;
			} else if (xs > 0) {
				coll->shift.x = xs;
				coll->shift.z = 0;
				coll->coll_type = CT_RIGHT;
			} else if (xs < 0) {
				coll->shift.x = xs;
				coll->shift.z = 0;
				coll->coll_type = CT_LEFT;
			}
			break;
		case WEST:
			if (zs > coll->radius || zs < -coll->radius) {
				coll->shift.x = xs;
				coll->shift.z = coll->old.z - z;
				coll->coll_type = CT_FRONT;
			} else if (zs > 0) {
				coll->shift.x = 0;
				coll->shift.z = zs;
				coll->coll_type = CT_LEFT;
			} else if (zs < 0) {
				coll->shift.x = 0;
				coll->shift.z = zs;
				coll->coll_type = CT_RIGHT;
			}

			break;
	}
}

static bool NGStillCollisionOld();

// COLL_ANIMATINGS: is this object slot one of the ANIMATING1..16 slots (each of
// which is immediately followed by its _MIP twin, and a level may place either)?
static bool IsAnimatingSlot(int16_t object_number) {
	return object_number >= ANIMATING1 && object_number <= ANIMATING16_MIP;
}

// COLL_DOORS (log 816). TRNG does not test a class at run time: when it reads
// the customize it fills a table of one byte per slot from fixed slot lists
// (DLL 1.3.0.7 0x1006b3ec; doors 0x1015cf14, animatings 0x1015cf34 - the same
// 427..458 the predicate above uses, which anchors the read), and the recorder
// its ItemPushLara patch calls (0x100c7623) looks the touched item's slot up.
// The door list is DOOR_TYPE1..8, PUSHPULL_DOOR1/2, KICK_DOOR1/2 (322..333),
// DOUBLE_DOORS (335), SEQUENCE_DOOR1 (340) and SETH_DOOR (347). UNDERWATER_DOOR
// (334), the trapdoors and LIFT_DOORS are not in it.
static_assert(DOOR_TYPE1 == 322 && KICK_DOOR2 == 333 && DOUBLE_DOORS == 335 && SEQUENCE_DOOR1 == 340 && SETH_DOOR == 347,
              "TRNG's COLL_DOORS slot list is written in slot numbers");

// Because the record is made inside ItemPushLara, a listed door only becomes a
// wall where its own collision routine would have pushed Lara:
//   - DoorCollision (DOOR_TYPE*, SEQUENCE_DOOR1) pushes on contact;
//   - PushPullKickDoorCollision hands over to DoorCollision only while the door
//     is closed (state 0);
//   - DoubleDoorCollision never pushes, and SETH_DOOR has no collision routine,
//     so their table entries have no effect in the original either.
static bool IsStillCollisionDoor(const ITEM_INFO* item) {
	int16_t slot = item->object_number;

	if ((slot >= DOOR_TYPE1 && slot <= DOOR_TYPE8) || slot == SEQUENCE_DOOR1)
		return true;

	if (slot >= PUSHPULL_DOOR1 && slot <= KICK_DOOR2)
		return item->current_anim_state == 0;

	return false;
}

// Is this door, right now, a still-collision WALL for Lara? TRNG decides it
// inside ItemPushLara: its patch at the routine's entry (exe 0x446EC0 -> DLL
// 0x100c77a6) calls the recorder, and when that reports a wall hit the routine
// returns WITHOUT pushing her (0x100c77bf: `cmp byte [0x10242ab6],0 / jne` ->
// `xor eax,eax / ret`). The push has to go here too: a door pushes with Lara's
// radius added (BigPush 1), which puts her exactly one radius outside its box,
// and the wall pass in CollideStaticObjects - which runs afterwards, from her
// state's own GetCollisionInfo - then never finds an overlap. Measured in
// Another Bloody Christmas, level 3, door item 2: she ran on the spot against
// the closed door, 47 units in and 47 back each frame, with or without the pass.
// Same gates as the pass: the level's flag, the slot list, LowerHeight.
//
// Log 817: the ANIMATING slots go the same way. Measured in Mists of Avalon,
// level 1, item 37 (ANIMATING4_MIP): Lara ran on the spot one radius outside
// its box, 47 in and 47 back each frame, and the pass never fired - so
// COLL_ANIMATINGS (log 563) had no effect on a head-on run either.
static bool StillCollisionMoveableIsWall(const ITEM_INFO* item) {
	static const bool dbg_disable_still = T4P_GETENV("T4P_DEBUG_DISABLE_STILL_COLLISION") != nullptr;

	// Since log 818 this is the OLD model, kept behind T4P_DEBUG_OLD_STILL_COLLISION.
	if (dbg_disable_still || !ng_script_is_trng || !NGStillCollisionOld())
		return false;

	MOD_LEVEL_MISC_INFO* misc = get_game_mod_level_misc_info(gfCurrentLevel);

	bool listed = ((misc->still_collision_flags & COLL_DOORS) && IsStillCollisionDoor(item)) ||
	              ((misc->still_collision_flags & COLL_ANIMATINGS) && IsAnimatingSlot(item->object_number));

	if (!listed)
		return false;

	if (item->anim_number < 0 || item->anim_number >= num_anims)
		return false;

	int16_t* bounds = GetBestFrame((ITEM_INFO*)item);
	int32_t top = item->pos.y_pos + bounds[2];

	return (lara_item->pos.y_pos - top) >= misc->still_collision_lower_height ||
	       (misc->still_collision_flags & COLL_NO_SLIDING);
}

// ---------------------------------------------------------------------------
// TRNG's still collision, as the DLL does it (log 818).
//
// Until log 818 the port resolved a still-collision hit as a WALL inside
// GetCollisionInfo (shift + CT_FRONT / CT_LEFT / CT_RIGHT, then vanilla's
// LaraDeflectEdge). TRNG does none of that. Tomb_NextGeneration.dll 1.3.0.7:
//
//  * once a frame (0x1007b60c) it clears a record at 0x10242ab5 and stores
//    Lara's x / z there;
//  * its patches where a static is about to push Lara (exe 0x446B81 -> DLL
//    0x100d6ac3) and at ItemPushLara's entry (exe 0x446EC0 -> DLL 0x100c77a6 ->
//    recorder 0x100c7623) call ONE routine, 0x100c6824, with the obstacle's
//    box; when that routine STOPS her the push is skipped;
//  * the routine acts in nine of Lara's states only - walk, run, stop, forward
//    jump, splat, surface swim, swan dive, dash, crawl (byte table 0x100c7571);
//    in every other state the ordinary sliding push stays;
//  * it finds on which of eight sides of the box Lara stood at the start of
//    the frame (0x100c67a0) and which of sixteen ways she faces, and from the
//    two decides STOP or TURN. STOP puts her back where she stood and arms a
//    flag (and a second one for the wall bump); TURN leaves the push alone and
//    rotates her 0x180 / 0x100 / 0x300 a frame while forward is held;
//  * five of her collision routines read the flags: run 0x427960 (patch 0x104),
//    walk (0x105), forward jump (0x106), swan dive (0x107), dash (0x10B).
//
// This is that routine. The old wall response stays for the port's own
// per-static `hard_collision` flag and behind T4P_DEBUG_OLD_STILL_COLLISION=1.
static struct {
	bool touched;	// record +0: Lara touched a static this frame (log 971)
	bool stopped;	// record +1
	bool splat;	// record +2
	MESH_INFO* mesh;	// record +3: the LAST static the push loop met
	int16_t mesh_room;	// record +7: its room
	int32_t old_x;	// record +0x5d
	int32_t old_z;	// record +0x61
} ng_still;

static bool NGStillCollisionOld() {
	static const bool old_mode = T4P_GETENV("T4P_DEBUG_OLD_STILL_COLLISION") != nullptr;
	return old_mode;
}

static bool NGStillCollisionDisabled() {
	static const bool off = T4P_GETENV("T4P_DEBUG_DISABLE_STILL_COLLISION") != nullptr;
	return off;
}

// TRNG's "the customize is there" bit (0x8000 of the settings word).
bool NGStillCollisionInForce() {
	if (!ng_script_is_trng || NGStillCollisionOld() || NGStillCollisionDisabled())
		return false;

	return get_game_mod_level_misc_info(gfCurrentLevel)->still_collision_flags != 0;
}

void NGStillCollisionBeginFrame() {
	ng_still.touched = false;
	ng_still.stopped = false;
	ng_still.splat = false;
	ng_still.old_x = lara_item->pos.x_pos;
	ng_still.old_z = lara_item->pos.z_pos;
}

// TRNG steps its moves - the simple and the profile mover, its progressive
// actions - at the END of the pass: exe 0x4491DA `CALL [EseguiInGame]` ->
// DLL 0x100c430f -> 0x10052e7c -> 0x1004c6a9 (1.3.0.7). The note above
// (0x1007b60c, at the pass head) therefore already holds a step a mover made
// on Lara, and a stop puts her back where the mover left her. The port steps
// them earlier, before the items and Lara's control (control.cpp,
// NGUpdateAllItems), i.e. after its note; this moves the note by what the
// movers moved her, so the stop keeps the step as TRNG's does (log 1138:
// without it a move of Lara toward a cutscene actor stalled at its first step
// while a static stopped her). Zero unless a mover moved Lara.
void NGStillCollisionNoteMoverStep(int32_t dx, int32_t dz) {
	ng_still.old_x += dx;
	ng_still.old_z += dz;
}

bool NGStillCollisionStopped() {
	return ng_still.stopped;
}

bool NGStillCollisionSplat() {
	return ng_still.splat;
}

// DLL 0x100552ec with (anim, slot 0, set_goal): put Lara on one of her
// animations; set_goal 1 (the still hooks) also makes the goal state the
// animation's state, 0 (the mine of the static contact handler) leaves it.
void NGStillCollisionSetLaraAnim(int32_t anim, bool set_goal) {
	ITEM_INFO* l = lara_item;
	int32_t a = objects[LARA].anim_index + anim;

	if (a < 0 || a >= num_anims || l->anim_number == a)
		return;

	if (!(anims[a].interpolation & 0xFF00))	// the DLL's "no such animation" test (frame size 0)
		return;

	l->frame_number = anims[a].frame_base;
	l->current_anim_state = anims[a].current_anim_state;

	if (set_goal)
		l->goal_anim_state = l->current_anim_state;

	l->speed = (int16_t)(anims[a].velocity & 0xFFFF);	// the DLL copies this word; 0 for every animation used here
	l->anim_number = (int16_t)a;
}

// DLL 0x100d333f, called from lara_col_run only: stopped and forward released
// -> stand, and the stop is over.
void NGStillCollisionRunRelease() {
	if (!(input & IN_FORWARD) && ng_still.stopped) {
		NGStillCollisionSetLaraAnim(LARA_ANIM_BREATH);
		ng_still.stopped = false;
		ng_still.splat = false;
	}
}

// DLL 0x100d3382 (walk), 0x100d3415 (forward jump), 0x100d3470 (swan dive),
// 0x100d34a1 (dash): what each state does with a stop.
void NGStillCollisionWalkStop(COLL_INFO* coll) {
	ITEM_INFO* l = lara_item;

	if (coll->old_anim_state == AS_WALK && coll->old_anim_number == 1)
		NGStillCollisionSetLaraAnim(3);
	else if (coll->old_anim_number == 20)
		NGStillCollisionSetLaraAnim(LARA_ANIM_BREATH);
	else {
		l->current_anim_state = coll->old_anim_state;
		l->anim_number = coll->old_anim_number;
		l->frame_number = coll->old_frame_number;
	}
}

void NGStillCollisionJumpStop(COLL_INFO* coll) {
	if (coll->old_anim_state != AS_FORWARDJUMP)
		return;

	if (coll->old_anim_number == 77)
		NGStillCollisionSetLaraAnim(32);
	else if (coll->old_anim_number == 76)
		NGStillCollisionSetLaraAnim(91);
}

void NGStillCollisionSwandiveStop(COLL_INFO* coll) {
	if (coll->old_anim_number == 158)
		NGStillCollisionSetLaraAnim(32);
}

// Log 970 (the port's ruling): stopped, the swan dive and the
// forward jump still probe the floor and land - the DLL's hooks leave both
// routines at their end, landing test included, and Lara sank into the floor.
// T4P_DEBUG_STILL_LANDING_ORIGINAL=1 skips the landing as the original does.
bool NGStillCollisionSkipsLanding() {
	static const bool original = T4P_GETENV("T4P_DEBUG_STILL_LANDING_ORIGINAL") != nullptr;
	return original;
}

// TRNG's static contact handler (DLL 0x1005c767; 1.2.2.6's 0x1004921c is the
// same), called once a frame from the DLL's end-of-pass routine (0x1005fc80,
// which TRNG's stub on the exe's SoundEffects() call at the end of ControlPhase's
// pass runs - 0x100c4316) when the push hook noted a static: the effects of the
// ONE static Lara touched last, in this order. T4P_DEBUG_STATIC_CONTACT=1 prints
// a line each time.
void NGStaticContactFrameEnd() {
	static const bool dbg = T4P_GETENV("T4P_DEBUG_STATIC_CONTACT") != nullptr;

	// T4P_DEBUG_STATIC_CONTACT_FORCE="<from gc>-<to gc>:<room>:<mesh>": in those
	// frames, when Lara touched no static, the record names that one - drives
	// each branch of the handler on a real static without walking to it.
	static const char* const force = T4P_GETENV("T4P_DEBUG_STATIC_CONTACT_FORCE");

	if (force) {
		int32_t from = 0, to = 0, frn = -1, fmi = -1;

		if (sscanf(force, "%d-%d:%d:%d", &from, &to, &frn, &fmi) == 4 && !ng_still.touched &&
		        (int32_t)GlobalCounter >= from && (int32_t)GlobalCounter <= to && frn >= 0 && frn < number_rooms &&
		        fmi >= 0 && fmi < room[frn].num_meshes) {
			ng_still.touched = true;
			ng_still.mesh = &room[frn].mesh[fmi];
			ng_still.mesh_room = (int16_t)frn;
		}
	}

	if (!ng_still.touched || !ng_still.mesh || !lara_item)
		return;

	MESH_INFO* mesh = ng_still.mesh;
	const int16_t room_number = ng_still.mesh_room;
	MOD_LEVEL_MISC_INFO* misc = get_game_mod_level_misc_info(gfCurrentLevel);
	const uint16_t flags = (uint16_t)mesh->Flags;
	char done[96] = "";

	if (!(flags & NG_STATIC_OCB_SCALE)) {
		if (flags & NG_STATIC_OCB_DAMAGE) {
			lara_item->hit_points -= misc->damage_static_interaction;
			lara_item->hit_status = 1;
			strcat(done, " damage");
		}

		if ((flags & NG_STATIC_OCB_BURN) && !lara.burn) {
			LaraBurn();
			strcat(done, " burn");
		}

		// The mine (visible statics only): above water a burst of sparks and
		// three more, else the underwater explosion at the static (the DLL
		// builds an item on its stack for it); the static shatters (fragments
		// with y velocity -2), is hidden and queued as smashed (its sector's
		// heavy triggers run in the next pass's smashed-mesh loop) and flagged
		// 2; the explosion's sound and shake; and Lara takes her animation 438
		// (the mine death, state 8 - `lara_col_death` ends her) when the level
		// has it and she is out of water, else her hit points go to 0.
		if ((flags & NG_STATIC_OCB_MINE) && (flags & 1)) {
			if (lara.water_status == LW_ABOVE_WATER) {
				TriggerExplosionSparks(mesh->x, mesh->y, mesh->z, 3, -2, 0, room_number);

				for (int32_t i = 0; i < 3; i++)
					TriggerExplosionSparks(mesh->x, mesh->y, mesh->z, 3, -1, 0, room_number);
			} else {
				static ITEM_INFO at_static;
				at_static.pos.x_pos = mesh->x;
				at_static.pos.y_pos = mesh->y;
				at_static.pos.z_pos = mesh->z;
				at_static.room_number = room_number;
				TriggerUnderwaterExplosion(&at_static, 0);
			}

			ShatterObject(0, mesh, 128, room_number, -2);
			mesh->Flags &= ~1;

			if (SmashedMeshCount < 16) {	// the exe's array; the DLL does not check
				SmashedMeshRoom[SmashedMeshCount] = room_number;
				SmashedMesh[SmashedMeshCount] = mesh;
				SmashedMeshCount++;
			}

			mesh->Flags |= 2;
			ExplosionFX(lara_item);
			const int32_t a = objects[LARA].anim_index + LARA_ANIM_MINEDEATH;

			if (a >= 0 && a < num_anims && (anims[a].interpolation & 0xFF00) && lara.water_status == LW_ABOVE_WATER)
				NGStillCollisionSetLaraAnim(LARA_ANIM_MINEDEATH, false);
			else
				lara_item->hit_points = 0;

			strcat(done, lara.water_status == LW_ABOVE_WATER ? " mine" : " mine (under water)");
		}

		if ((flags & NG_STATIC_OCB_POISON) && !lara.poisoned && !lara.dpoisoned) {
			lara.poisoned = 0;
			lara.dpoisoned = misc->poison_static_interaction;
			strcat(done, " poison");
		}
	}

	// `Flags & 0x1800`: a static with the heavy-trigger OCB, and EVERY scaled
	// static - installed levels build "touch it and something happens" on the
	// second (Movement At The Monastery's urn and its bat, Moonlight Temple's
	// scorpions, Challenge of the Highpriest's hidden pickups; log 971).
	if (flags & (NG_STATIC_OCB_HEAVY | NG_STATIC_OCB_SCALE)) {
		int16_t rn = room_number;
		FLOOR_INFO* floor = GetFloor(mesh->x, mesh->y, mesh->z, &rn);
		GetHeight(floor, mesh->x, mesh->y, mesh->z);

		if (trigger_index)
			TestTriggers(trigger_index, true, 0);

		strcat(done, " heavy");
	}

	if (dbg) {
		fprintf(stderr, "STATIC_CONTACT: gc=%u room=%d mesh=%d slot=%d flags=0x%04x ->%s (hp %d, anim %d)\n",
		        (uint32_t)GlobalCounter, (int32_t)room_number, (int32_t)(mesh - room[room_number].mesh),
		        (int32_t)mesh->static_number, (uint32_t)flags, done[0] ? done : " nothing",
		        (int32_t)lara_item->hit_points, (int32_t)(lara_item->anim_number - objects[LARA].anim_index));
		fflush(stderr);
	}
}

// DLL 0x100c64e7: the world box of a frame box at one of the four right
// angles; at any other angle the box is taken UNROTATED and the result is
// "not orthogonal". box = xmin, xmax, ymin, ymax, zmin, zmax.
static bool NGStillBox(const int16_t* b, int32_t px, int32_t py, int32_t pz, int16_t y_rot, int32_t* box) {
	box[2] = py + b[2];
	box[3] = py + b[3];

	switch ((uint16_t)y_rot) {
		case 0x0000:
			box[0] = px + b[0]; box[1] = px + b[1]; box[4] = pz + b[4]; box[5] = pz + b[5];
			return true;

		case 0x4000:
			box[0] = px + b[4]; box[1] = px + b[5]; box[4] = pz - b[1]; box[5] = pz - b[0];
			return true;

		case 0x8000:
			box[0] = px - b[1]; box[1] = px - b[0]; box[4] = pz - b[5]; box[5] = pz - b[4];
			return true;

		case 0xC000:
			box[0] = px - b[5]; box[1] = px - b[4]; box[4] = pz + b[0]; box[5] = pz + b[1];
			return true;
	}

	box[0] = px + b[0]; box[1] = px + b[1]; box[4] = pz + b[4]; box[5] = pz + b[5];
	return false;
}

// DLL 0x100c67a0: 0 = west of the box, 2 = north, 4 = east, 6 = south, the odd
// numbers the corners between.
static int32_t NGStillSide(const int32_t* box, int32_t x, int32_t z) {
	if (x < box[0])
		return z > box[5] ? 1 : z < box[4] ? 7 : 0;

	if (x > box[1])
		return z > box[5] ? 3 : z < box[4] ? 5 : 4;

	return z > box[5] ? 2 : 6;
}

// DLL 0x100c6824. Returns true when Lara was stopped: the caller must not
// push her. `obj_x` / `obj_z` are the obstacle's own position.
// `slot` / `obj_y_rot` are the obstacle's, for the DLL's own case for the two
// diagonal panels; a static passes slot -1. (The DLL's static half does not
// write those two words, so a static met after a diagonal panel is read with
// the panel's - a stale value, an error of the original, not reproduced.)
static bool NGStillCollisionRoutine(COLL_INFO* coll, const int32_t* box, bool orth, int32_t obj_x, int32_t obj_z, int32_t dbg_id,
                                    int32_t slot = -1, int16_t obj_y_rot = 0) {
	static const bool dbg = T4P_GETENV("T4P_DEBUG_STILL_COLLISION") != nullptr;
	ITEM_INFO* l = lara_item;
	MOD_LEVEL_MISC_INFO* misc = get_game_mod_level_misc_info(gfCurrentLevel);
	int32_t flags = misc->still_collision_flags;
	bool crawl;

	switch (l->current_anim_state) {
		case AS_WALK: case AS_RUN: case AS_STOP: case AS_FORWARDJUMP: case AS_SPLAT:
		case AS_SURFSWIM: case AS_SWANDIVE: case AS_DASH:
			crawl = false;
			break;

		case AS_CRAWL:
			crawl = true;
			break;

		default:
			ng_still.stopped = false;
			ng_still.splat = false;
			return false;
	}

	if (ng_still.stopped) {
		// A second obstacle in the same frame: she is already stopped.
		if (l->speed < 40)
			l->pos.z_rot = 0;

		l->pos.x_pos = ng_still.old_x;
		l->pos.z_pos = ng_still.old_z;

		if (crawl)
			NGStillCollisionSetLaraAnim(LARA_ANIM_ALL4S);

		return true;
	}

	int32_t cx = obj_x, cz = obj_z;

	if (orth) {
		cx = box[0] + (box[1] - box[0]) / 2;
		cz = box[4] + (box[5] - box[4]) / 2;
	}

	int32_t box_top = box[2];
	int32_t box_bottom = box[3];
	int32_t lara_top = crawl ? l->pos.y_pos + coll->bad_neg : l->pos.y_pos - 768;
	int32_t side = 0;
	bool force_turn = false;

	if (orth)
		side = NGStillSide(box, ng_still.old_x, ng_still.old_z);
	else if (slot == PANEL_DIAGONAL || slot == PANEL_MIDDLE_CORNER) {
		// 0x100c6b21 (log 843): a panel that stands on its sector's diagonal.
		// The side comes from which sector Lara was in, or - in the panel's
		// own sector - from which half of it; and she is always turned along
		// it when she walks square to the grid near the sector's edge (the
		// corner panel: also near its middle).
		uint16_t pa = (uint16_t)obj_y_rot;

		if (slot == PANEL_MIDDLE_CORNER)
			pa += 0x4000;

		const bool other_x = (ng_still.old_x & ~0x3FF) != (cx & ~0x3FF);
		const bool other_z = (ng_still.old_z & ~0x3FF) != (cz & ~0x3FF);
		const int32_t lx = ng_still.old_x & 0x3FF, lz = ng_still.old_z & 0x3FF;

		if (pa == 0x2000 || pa == 0xA000) {
			if (other_x)
				side = ng_still.old_x < cx ? 0 : 4;
			else if (other_z)
				side = ng_still.old_z < cz ? 0 : 4;
			else
				side = lx < 0x400 - lz ? 0 : 4;
		} else if (pa == 0x6000 || pa == 0xE000) {
			if (other_x)
				side = ng_still.old_x < cx ? 2 : 6;
			else if (other_z)
				side = ng_still.old_z < cz ? 6 : 2;
			else
				side = lx > lz ? 6 : 2;
		}

		const uint16_t a = (uint16_t)l->pos.y_rot;
		const bool along_x = (a >= 0x3800 && a <= 0x4800) || (a >= 0xB800 && a <= 0xC800);
		const bool along_z = a >= 0xF800 || a <= 0x800 || (a >= 0x7800 && a <= 0x8800);

		for (int32_t pass = 0; pass < 2; pass++) {
			if (!(pass ? along_z : along_x))
				continue;

			const int32_t v = pass ? lx : lz;

			if (v > 0x3B6 || v < 0x3C || (slot == PANEL_MIDDLE_CORNER && v > 0x1C7 && v < 0x230))
				force_turn = true;
		}
	} else {
		uint16_t ang = (uint16_t)(mGetAngle(l->pos.x_pos, l->pos.z_pos, cx, cz) + 0x4000 + 0x8000);

		if (ang >= 0xC000)
			side = 2;
		else if (ang <= 0x4000)
			side = 4;
		else if (ang <= 0x8000)
			side = 6;
		else
			side = 0;

		uint16_t a = (uint16_t)l->pos.y_rot;

		if (a >= 0xF800 || a <= 0x800 || (a >= 0x3800 && a <= 0x4800) || (a >= 0x7800 && a <= 0x8800) ||
		        (a >= 0xB800 && a <= 0xC800))
			force_turn = true;
	}

	// Which of sixteen ways she faces: 0 north, 4 east, 8 south, 12 west.
	uint16_t facing = (uint16_t)l->pos.y_rot;

	if (!orth)
		facing += 0x2000;

	facing += 0x7FF;
	facing >>= 12;

	bool turn = false;

	if ((flags & COLL_STOP_ON_45_DEGREES) && (facing == 2 || facing == 6 || facing == 10 || facing == 14))
		turn = false;
	else {
		switch (side) {
			case 0: turn = facing >= 6 || facing <= 2; break;
			case 1: turn = facing != 6; break;
			case 2: turn = facing >= 10 || facing <= 6; break;
			case 3: turn = facing != 10; break;
			case 4: turn = facing <= 10 || facing >= 14; break;
			case 5: turn = facing != 14; break;
			case 6: turn = facing <= 14 && facing >= 2; break;
			case 7: turn = facing != 2; break;
		}
	}

	if (force_turn)
		turn = true;

	int32_t protrusion = l->pos.y_pos - box_top;

	if (protrusion < misc->still_collision_lower_height && !crawl)
		turn = true;

	if (flags & COLL_NO_SLIDING)
		turn = false;

	if (turn) {
		int32_t delta = 0;

		if (input & IN_FORWARD) {
			int32_t step = (flags & COLL_FAST_TURNING) ? 0x280 : 0x180;
			bool s345 = side == 3 || side == 4 || side == 5;
			bool s123 = side == 1 || side == 2 || side == 3;

			switch (facing) {
				case 1: case 5: case 9: case 13: delta = -step; break;
				case 3: case 7: case 11: case 15: delta = step; break;
				case 0: delta = s345 ? 0x100 : -0x100; break;
				case 4: delta = s123 ? -0x100 : 0x100; break;
				case 8: delta = s345 ? -0x100 : 0x100; break;
				case 12: delta = s123 ? 0x100 : -0x100; break;
				case 2: delta = (side == 5 || side == 6 || side == 7) ? 2 * step : -2 * step; break;
				case 6: delta = (side == 0 || side == 1 || side == 7) ? 2 * step : -2 * step; break;
				case 10: delta = s345 ? -2 * step : 2 * step; break;
				case 14: delta = s345 ? 2 * step : -2 * step; break;
			}

			l->pos.y_rot += (int16_t)delta;
			coll->facing += (int16_t)delta;
		}

		if (dbg) {
			fprintf(stderr, "STILL: gc=%u id=%d TURN side=%d facing=%d orth=%d protrusion=%d delta=%d state=%d\n",
			        (uint32_t)GlobalCounter, dbg_id, side, (int32_t)facing, (int32_t)orth, protrusion, delta,
			        (int32_t)l->current_anim_state);
			fflush(stderr);
		}

		return false;
	}

	ng_still.stopped = true;

	if (protrusion > 512 && box_bottom - lara_top > 256 && !(flags & COLL_NO_SPLAT) && !crawl && l->speed > 35)
		ng_still.splat = true;

	if (dbg) {
		fprintf(stderr, "STILL: gc=%u id=%d STOP side=%d facing=%d orth=%d protrusion=%d splat=%d speed=%d state=%d "
		        "pos=(%d,%d) -> (%d,%d)\n",
		        (uint32_t)GlobalCounter, dbg_id, side, (int32_t)facing, (int32_t)orth, protrusion, (int32_t)ng_still.splat,
		        (int32_t)l->speed, (int32_t)l->current_anim_state, l->pos.x_pos, l->pos.z_pos, ng_still.old_x, ng_still.old_z);
		fflush(stderr);
	}

	if (l->speed < 40)
		l->pos.z_rot = 0;

	l->pos.x_pos = ng_still.old_x;
	l->pos.z_pos = ng_still.old_z;

	if (crawl)
		NGStillCollisionSetLaraAnim(LARA_ANIM_ALL4S);

	return true;
}

// The static half (DLL 0x100d6ac3 -> 0x100c6708): true = do not push Lara.
bool NGStillCollisionStatic(COLL_INFO* coll, const int16_t* bounds, const PHD_3DPOS* pos, int32_t dbg_id) {
	if (!NGStillCollisionInForce() || !(get_game_mod_level_misc_info(gfCurrentLevel)->still_collision_flags & COLL_STATICS))
		return false;

	int32_t box[6];
	bool orth = NGStillBox(bounds, pos->x_pos, pos->y_pos, pos->z_pos, pos->y_rot, box);

	return NGStillCollisionRoutine(coll, box, orth, pos->x_pos, pos->z_pos, -1 - dbg_id);
}

// The moveable half (DLL recorder 0x100c7623): the slot table the DLL fills at
// 0x1006b3ec from its lists - doors 0x1015cf14, animatings 0x1015cf34, and
// since log 843 panels 0x1015cfa0, vehicles 0x1015cfb4 and "fake walls"
// 0x1015cf78 - and then from the record's MoveableArray, which adds a slot or,
// negative, takes one out again.
static bool NGStillCollisionMoveable(ITEM_INFO* item, COLL_INFO* coll) {
	if (!NGStillCollisionInForce())
		return false;

	int32_t flags = get_game_mod_level_misc_info(gfCurrentLevel)->still_collision_flags;
	int16_t slot = item->object_number;
	bool listed = false;

	if ((flags & COLL_DOORS) && ((slot >= DOOR_TYPE1 && slot <= KICK_DOOR2) || slot == DOUBLE_DOORS ||
	                             slot == SEQUENCE_DOOR1 || slot == SETH_DOOR))
		listed = true;

	if ((flags & COLL_ANIMATINGS) && IsAnimatingSlot(slot))
		listed = true;

	if ((flags & COLL_PANELS) && slot >= PANEL_BORDER && slot <= PANEL_MIDDLE_CORNER)
		listed = true;

	if ((flags & COLL_VEHICLES) && (slot == JEEP || slot == MOTORBIKE))
		listed = true;

	if ((flags & COLL_FAKE_WALLS) &&
	    ((slot >= FALLING_CEILING && slot <= SMASHABLE_BIKE_FLOOR) || slot == BURNING_FLOOR ||
	     (slot >= ONEBLOCK_PLATFORM && slot <= EXPANDING_PLATFORM) || (slot >= BRIDGE_FLAT && slot <= BRIDGE_TILT2) ||
	     (slot >= PUSHABLE_OBJECT1 && slot <= PUSHABLE_OBJECT5)))
		listed = true;

	switch (NGStillSlotOverride(slot)) {
		case 1: listed = true; break;
		case -1: listed = false; break;
	}

	if (!listed || item->anim_number < 0 || item->anim_number >= num_anims)
		return false;

	int32_t box[6];
	bool orth = NGStillBox(GetBestFrame(item), item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->pos.y_rot, box);

	return NGStillCollisionRoutine(coll, box, orth, item->pos.x_pos, item->pos.z_pos, (int32_t)(item - items), slot, item->pos.y_rot);
}

bool CollideStaticObjects(COLL_INFO* coll, int32_t x, int32_t y, int32_t z, int16_t room_number, int32_t hite) {
	ROOM_INFO* r;
	MESH_INFO* mesh;
	STATIC_INFO* sinfo;
	int16_t* door;
	int32_t lxmin, lxmax, lymin, lymax, lzmin, lzmax;
	int32_t xmin, xmax, ymin, ymax, zmin, zmax;
	int32_t i, j;
	int16_t num_nearby_rooms;
	int16_t nearby_rooms[22];

	coll->hit_static = 0;
	lxmin = x - coll->radius;
	lxmax = x + coll->radius;
	lymin = y - hite;
	lymax = y;
	lzmin = z - coll->radius;
	lzmax = z + coll->radius;
	num_nearby_rooms = 1;
	nearby_rooms[0] = room_number;
	door = room[room_number].door;

	if (door) {
		for (i = *door++; i > 0; i--) {
			for (j = 0; j < num_nearby_rooms; j++) {
				if (nearby_rooms[j] == *door)
					break;
			}

			if (j == num_nearby_rooms) {
				nearby_rooms[num_nearby_rooms] = *door;
				num_nearby_rooms++;
			}

			door += 16;
		}
	}

	for (i = 0; i < num_nearby_rooms; i++) {
		r = &room[nearby_rooms[i]];
		mesh = r->mesh;

		for (j = r->num_meshes; j > 0; j--, mesh++) {
			sinfo = &static_objects[mesh->static_number];

			if (!(mesh->Flags & 1))
				continue;

			// TRNG extended static OCB: bit 2 (0x4) marks the instance as
			// "no collision" (a decorative mesh the level author placed
			// with collision deliberately off, e.g. so it doesn't block a
			// ledge grab behind/around it). The other static-collision path
			// (the baddie-push code below in this file) already honors
			// this bit the same way; CollideStaticObjects didn't, so any
			// no-collision static still set coll->hit_static and silently
			// blocked lara_col_reach's entire edge-catch check for anyone
			// standing near it - confirmed via T4P_DEBUG_LARA_REACH against
			// Movement At The Monastery's swingpole ledge (static #70,
			// Flags=5, room 241), which sits right where a ledge grab is
			// needed.
			// Guard the SCALE bit first, exactly as the other OCB reads below do:
			// on a scaled static the low 12 bits are a percentage, so bit 2 there
			// is part of a number and must not be read as "no collision".
			if (get_game_mod_global_info()->trng_statics_extended_ocb &&
			        !(mesh->Flags & NG_STATIC_OCB_SCALE) && (mesh->Flags & NG_STATIC_OCB_NO_COLLISION))
				continue;

			// FLEP "Fix null static collision bounds" (0x4465D8, log 743).
			if (NGFlepExePatches()->skip_null_static_bounds && !sinfo->x_minc && !sinfo->x_maxc &&
			        !sinfo->y_minc && !sinfo->y_maxc && !sinfo->z_minc && !sinfo->z_maxc)
				continue;

			// TRNG per-static SCALE (Flags & 0x1000, units in bits 0x0FF8, 400 == 1.0x)
			// resizes the collision box exactly as the draw path resizes the mesh
			// (Tomb_NextGeneration.dll @0x100cec48). The other two static-collision
			// sites in this file (GetCollidedObjects, the baddie-push loop) already
			// scale; this wall-stop path didn't, so on a COLL_STATICS level every
			// scaled-DOWN static kept its FULL-SIZE box as an invisible wall - ABC
			// "Violent Night" rooms 8/9, where 0.3x/0.4x hanging Advent wreaths
			// (static slot 41, unscaled box ~3x3 blocks reaching down through the
			// floor) walled off the lounge and the hall between the two lounges.
			int32_t bxmin = sinfo->x_minc, bxmax = sinfo->x_maxc;
			int32_t bymin = sinfo->y_minc, bymax = sinfo->y_maxc;
			int32_t bzmin = sinfo->z_minc, bzmax = sinfo->z_maxc;
			static const bool ng_static_scale_off = T4P_GETENV("T4P_DEBUG_DISABLE_STATIC_SCALE") != NULL;
			if (!ng_static_scale_off && (mesh->Flags & NG_STATIC_OCB_SCALE)) {
				int32_t ng_scale_units = mesh->Flags & NG_STATIC_OCB_SCALE_MASK;
				if (ng_scale_units > 0 && ng_scale_units != NG_STATIC_OCB_SCALE_IDENTITY) {
					bxmin = bxmin * ng_scale_units / NG_STATIC_OCB_SCALE_IDENTITY;
					bxmax = bxmax * ng_scale_units / NG_STATIC_OCB_SCALE_IDENTITY;
					bymin = bymin * ng_scale_units / NG_STATIC_OCB_SCALE_IDENTITY;
					bymax = bymax * ng_scale_units / NG_STATIC_OCB_SCALE_IDENTITY;
					bzmin = bzmin * ng_scale_units / NG_STATIC_OCB_SCALE_IDENTITY;
					bzmax = bzmax * ng_scale_units / NG_STATIC_OCB_SCALE_IDENTITY;
				}
			}

			ymin = mesh->y + bymin;
			ymax = mesh->y + bymax;

			// Set by the non-cardinal branch below, and consumed by the
			// local-frame narrow phase after the world-AABB overlap test.
			bool non_cardinal = false;
			int32_t nc_sin = 0, nc_cos = 0;

			if (mesh->y_rot == -0x8000) {
				xmin = mesh->x - bxmax;
				xmax = mesh->x - bxmin;
				zmin = mesh->z - bzmax;
				zmax = mesh->z - bzmin;
			} else if (mesh->y_rot == -0x4000) {
				xmin = mesh->x - bzmax;
				xmax = mesh->x - bzmin;
				zmin = mesh->z + bxmin;
				zmax = mesh->z + bxmax;
			} else if (mesh->y_rot == 0x4000) {
				xmin = mesh->x + bzmin;
				xmax = mesh->x + bzmax;
				zmin = mesh->z - bxmax;
				zmax = mesh->z - bxmin;
			} else if (mesh->y_rot == 0) {
				xmin = mesh->x + bxmin;
				xmax = mesh->x + bxmax;
				zmin = mesh->z + bzmin;
				zmax = mesh->z + bzmax;
			} else {
				// Non-cardinal facing (a static rotated to e.g. +/-45 deg). The
				// classic four-case block above only maps 0/90/180/270; vanilla
				// tomb4 falls every other angle through to the 0-deg box, which
				// leaves the collision box at the WRONG position. That is harmless
				// in vanilla (a static box never stops Lara here), but once
				// CUST_SET_STILL_COLLISION / COLL_STATICS makes statics act as walls
				// it becomes an invisible wall offset from the real mesh - ABC
				// "Jingle Hell Rock", where the -45 deg railing static #112 pinned
				// Lara on the raised platform (she ran on the spot, exactly the
				// "diagonal item" trouble the TRNG manual warns of). Rotate the four
				// horizontal corners of the local box by the real facing and take
				// their axis-aligned extent, using the same phd_sin/phd_cos transform
				// GetCollidedObjects already applies to arbitrary-rotation statics.
				// The downstream shift/quadrant code keeps working on the now
				// correctly-placed AABB; y is the yaw axis, so the y bounds are
				// unaffected.
				int32_t sy = phd_sin(mesh->y_rot);
				int32_t cy = phd_cos(mesh->y_rot);
				non_cardinal = true;
				nc_sin = sy;
				nc_cos = cy;
				// The SCALED box (bx/bz), like every cardinal case above - this
				// loop read the raw table box, so a scaled-down DIAGONAL static
				// kept its full-size wall (the same defect the scale block above
				// fixed for cardinal statics).
				const int32_t local_x[2] = { bxmin, bxmax };
				const int32_t local_z[2] = { bzmin, bzmax };
				bool first = true;
				for (int32_t ci = 0; ci < 2; ci++) {
					for (int32_t cj = 0; cj < 2; cj++) {
						// local (lx,lz) -> world offset, matching the cardinal cases
						// above (e.g. +90 deg maps (x,z) -> (z,-x)).
						int32_t ox = (local_x[ci] * cy + local_z[cj] * sy) >> W2V_SHIFT;
						int32_t oz = (-local_x[ci] * sy + local_z[cj] * cy) >> W2V_SHIFT;
						if (first) {
							xmin = xmax = ox;
							zmin = zmax = oz;
							first = false;
						} else {
							if (ox < xmin) xmin = ox;
							if (ox > xmax) xmax = ox;
							if (oz < zmin) zmin = oz;
							if (oz > zmax) zmax = oz;
						}
					}
				}
				xmin += mesh->x;
				xmax += mesh->x;
				zmin += mesh->z;
				zmax += mesh->z;
			}

			if (lxmax <= xmin || lxmin >= xmax || lymax <= ymin || lymin >= ymax || lzmax <= zmin || lzmin >= zmax)
				continue;

			// Narrow phase for a non-cardinal static: the world AABB above is the
			// axis-aligned extent of a ROTATED box, so for anything long and thin
			// it covers far more ground than the static does. At 45 deg a box of
			// length L inflates to an L/sqrt(2) SQUARE, and the worst case is a
			// box with no thickness at all: Mists of Avalon's Croft Manor room 35
			// (the octagonal hall) hangs four arch planes there - static #45,
			// collision box x[0,0] z[-2171,2171] at 45 deg - and each one became a
			// 3069x3069 unit square, three sectors of invisible wall standing in
			// open floor. Lara could not even start walking: a number
			// of invisible barriers in the octagonal room.
			//
			// So test Lara's query against the box in the STATIC'S OWN frame
			// before letting it act as a wall: rotate her centre into local space
			// (the inverse of the corner transform above) and keep the same
			// +/-radius square and the same strict-inequality convention the
			// cardinal cases use. That square is rotation-invariant at 0/90/180/
			// 270, so this reduces EXACTLY to the cardinal tests and can only
			// reject overlaps the AABB accepted - it never blocks anything the
			// AABB did not already block. The wall response below deliberately
			// keeps working on the world AABB (log 342), which is what the
			// quadrant/shift code needs; this only decides WHETHER she is touching.
			if (non_cardinal) {
				int32_t dx = x - mesh->x;
				int32_t dz = z - mesh->z;
				int32_t local_x = (dx * nc_cos - dz * nc_sin) >> W2V_SHIFT;
				int32_t local_z = (dx * nc_sin + dz * nc_cos) >> W2V_SHIFT;
				if (local_x + coll->radius <= bxmin || local_x - coll->radius >= bxmax ||
				        local_z + coll->radius <= bzmin || local_z - coll->radius >= bzmax)
					continue;
			}

			// T4Plus - Hard collision (per-static flag) OR TRNG's level-wide
			// CUST_SET_STILL_COLLISION with COLL_STATICS: both make Lara register a
			// wall-style hit (coll_type set below -> her state code stops/deflects
			// her) instead of walking straight through the static. Verified against
			// AnotherBloodyChristmas "coldinside" (a COLL_STATICS level): with the
			// flag Lara stops at static 36's box face; without it she runs through
			// it into the next room. T4P_DEBUG_FORCE_/DISABLE_STILL_COLLISION
			// override the level flag for A/B testing (cached: hot loop).
			static const bool dbg_force_still = T4P_GETENV("T4P_DEBUG_FORCE_STILL_COLLISION") != nullptr;
			static const bool dbg_disable_still = T4P_GETENV("T4P_DEBUG_DISABLE_STILL_COLLISION") != nullptr;
			MOD_LEVEL_MISC_INFO* still_misc = get_game_mod_level_misc_info(gfCurrentLevel);
			// Log 818: the level's still collision is TRNG's own routine now
			// (NGStillCollisionRoutine); this wall response is left for the
			// per-static hard_collision flag, the debug force and the old model.
			bool still_statics = !dbg_disable_still && (still_misc->still_collision_flags & COLL_STATICS) &&
			                     (NGStillCollisionOld() || !ng_script_is_trng);

			// CUST_SET_STILL_COLLISION's LowerHeight gate. TRNG only turns a static
			// into a WALL once its collision box rises at least LowerHeight (script
			// field 2, IGNORE = 300) above LARA'S FEET; below that it leaves the
			// vanilla sliding push in charge, so she is not stopped dead by
			// something she merely brushes with her shins. The manual (p.289) is
			// explicit: "when Lara touches a small (low) item with her feet ... it
			// would be weird to see her stop immediately like the item was an
			// impassable obstacle".
			//
			// Transcribed from Tomb_NextGeneration.dll @0x100c7223, which builds a
			// world-space AABB for the static at [rec+0x39] (+0 xmin, +4 xmax,
			// +8 ymin, +0xc ymax, +0x10 zmin, +0x14 zmax) and does:
			//     [ebp-0x28] = lara_item->pos.y_pos - box.ymin   ; feet - box TOP
			//     cmp  [ebp-0x28], word [settings+2]             ; vs LowerHeight
			//     jge  keep-the-wall                             ; else allow sliding
			// with COLL_NO_SLIDING (0x400, checked at 0x100c7255) forcing the wall
			// back on regardless. Note the measure is the box's protrusion above her
			// FEET, not the box's own height - the same board is a wall when she
			// stands below it and a non-event when she stands level with it, which
			// is exactly the asymmetry seen on TRBiohazard "The Mines" room 60: its
			// scaffold ramp descends past a support plank whose top clears the flat
			// walkway by 24 units but stands 32 above the ramp, and without this
			// gate that 32-unit lip walled off a timed run (the level's own
			// LowerHeight is IGNORE = 300, so TRNG never treats it as a wall).
			//
			// The per-static `hard_collision` mod-config flag below is a separate
			// T4Plus feature and deliberately does NOT go through this gate.
			if (still_statics) {
				const int32_t protrusion_above_lara = lara_item->pos.y_pos - ymin;
				if (protrusion_above_lara < still_misc->still_collision_lower_height &&
				        !(still_misc->still_collision_flags & COLL_NO_SLIDING)) {
					still_statics = false;
				}
			}
			bool uses_hard_collision = !g_suppress_still_static_collision &&
			        (dbg_force_still || still_statics
			        || get_game_mod_level_statics_info(gfCurrentLevel)->static_info[mesh->static_number].hard_collision);

			static const bool dbg_hit_static =
			        T4P_GETENV("T4P_DEBUG_HIT_STATIC") != nullptr || T4P_GETENV("T4P_DEBUG_LARA_REACH") != nullptr;
			if (dbg_hit_static) {
				fprintf(stderr, "HIT_STATIC: GlobalCounter=%u room=%d static_number=%d mesh_flags=%d mesh_pos=(%d,%d,%d) mesh_y_rot=%d hard_collision=%d protrusion=%d lower_height=%d bounds=(%d,%d,%d,%d,%d,%d)\n",
				        (uint32_t)GlobalCounter, nearby_rooms[i], mesh->static_number, mesh->Flags, mesh->x, mesh->y, mesh->z, mesh->y_rot, uses_hard_collision,
				        lara_item->pos.y_pos - ymin, still_misc->still_collision_lower_height,
				        sinfo->x_minc, sinfo->x_maxc, sinfo->y_minc, sinfo->y_maxc, sinfo->z_minc, sinfo->z_maxc);
				fflush(stderr);
			}

			if (uses_hard_collision) {
				ApplyStillCollisionResponse(coll, x, z, lxmin, lxmax, lzmin, lzmax, xmin, xmax, zmin, zmax);
			}

			coll->hit_static = 1;
			if (dbg_hit_static) {
				fprintf(stderr, "HIT_STATIC:   query=(%d,%d,%d) hite=%d radius=%d quad=%d -> shift=(%d,%d,%d) coll_type=%d worldbox x[%d,%d] z[%d,%d] y[%d,%d]\n",
				        x, y, z, hite, coll->radius, (int32_t)coll->quadrant,
				        coll->shift.x, coll->shift.y, coll->shift.z, (int32_t)coll->coll_type,
				        xmin, xmax, zmin, zmax, ymin, ymax);
				fflush(stderr);
			}
			return uses_hard_collision;

		}
	}

	// ---- COLL_ANIMATINGS: the same wall stop, for ANIMATING moveables ----
	//
	// `Customize= CUST_SET_STILL_COLLISION` takes a bitmask of object CLASSES;
	// until now only COLL_STATICS (0x1) was honoured. Mists of Avalon asks for
	// 0x85 = COLL_STATICS|COLL_ANIMATINGS|COLL_FAST_TURNING on eight of its
	// levels (a census of every installed game's record type 0x2a: only three
	// games use this customize at all - ABC and TRBiohazard both ask for
	// COLL_STATICS|COLL_DOORS, MoA for the above).
	//
	// This lives inside CollideStaticObjects on purpose rather than beside the
	// vanilla push in LaraBaddieCollision: the wall reaction has to be written
	// into `coll` from INSIDE GetCollisionInfo, because Lara's per-state
	// collision routine calls GetCollisionInfo itself and would overwrite
	// anything LaraBaddieCollision had put there. Doing it here also inherits
	// the two things the static path already needs and has been play-confirmed
	// with - the `g_suppress_still_static_collision` guard (without which a
	// merely-brushed obstacle makes ItemPushLara reject its own push every
	// frame and freezes Lara, log 334/342) and the caller's shift validation.
	//
	// Deliberately does NOT set coll->hit_static: that flag means "a static is
	// here" and gates lara_col_reach's whole edge-catch test, so setting it for
	// a moveable would silently kill ledge grabs anywhere near a solid
	// animating - a change well beyond "she stops instead of sliding".
	MOD_LEVEL_MISC_INFO* still_moveable_misc = get_game_mod_level_misc_info(gfCurrentLevel);
	static const bool dbg_disable_still_moveables = T4P_GETENV("T4P_DEBUG_DISABLE_STILL_COLLISION") != nullptr;

	if (g_suppress_still_static_collision || dbg_disable_still_moveables ||
	        !(still_moveable_misc->still_collision_flags & (COLL_ANIMATINGS | COLL_DOORS)))
		return false;

	const bool still_animatings = (still_moveable_misc->still_collision_flags & COLL_ANIMATINGS) != 0;
	const bool still_doors = (still_moveable_misc->still_collision_flags & COLL_DOORS) != 0;

	static const bool dbg_hit_animating = T4P_GETENV("T4P_DEBUG_HIT_ANIMATING") != nullptr;

	// T4P_DEBUG_LIST_SOLID_ANIMATINGS=1: once, at GlobalCounter 100, every
	// still-collision moveable of the level whose first sphere has a radius -
	// the ones Lara can actually touch - with its frame box (log 817).
	static const bool dbg_list_solid = T4P_GETENV("T4P_DEBUG_LIST_SOLID_ANIMATINGS") != nullptr;
	static uint32_t dbg_list_done_at = 0xFFFFFFFF;

	if (dbg_list_solid && GlobalCounter == 100 && dbg_list_done_at != (uint32_t)gfCurrentLevel) {
		dbg_list_done_at = (uint32_t)gfCurrentLevel;

		for (int32_t n = 0; n < level_items; n++) {
			ITEM_INFO* it = &items[n];

			if (!IsAnimatingSlot(it->object_number) || !it->collidable || it->status == ITEM_INVISIBLE ||
			        !objects[it->object_number].collision || it->anim_number < 0 || it->anim_number >= num_anims)
				continue;

			int32_t ns = GetSpheres(it, Slist, 1);
			int16_t* bb = GetBestFrame(it);
			int16_t rn = it->room_number;
			FLOOR_INFO* fl = GetFloor(it->pos.x_pos, it->pos.y_pos, it->pos.z_pos, &rn);

			fprintf(stderr, "SOLID_ANIMATING: item=%d obj=%d room=%d pos=(%d,%d,%d) yrot=%d nspheres=%d r0=%d "
			        "box x[%d,%d] y[%d,%d] z[%d,%d] floor=%d\n",
			        n, (int32_t)it->object_number, (int32_t)it->room_number, it->pos.x_pos, it->pos.y_pos, it->pos.z_pos,
			        (int32_t)it->pos.y_rot, ns, ns > 0 ? (int32_t)Slist[0].r : -1,
			        (int32_t)bb[0], (int32_t)bb[1], (int32_t)bb[2], (int32_t)bb[3], (int32_t)bb[4], (int32_t)bb[5],
			        GetHeight(fl, it->pos.x_pos, it->pos.y_pos, it->pos.z_pos));
		}


		for (int32_t rn = 0; rn < number_rooms; rn++) {
			ROOM_INFO* rr = &room[rn];

			for (int32_t m = 0; m < rr->num_meshes; m++) {
				MESH_INFO* ms = &rr->mesh[m];
				STATIC_INFO* si = &static_objects[ms->static_number];

				if (!(ms->Flags & 1) || si->y_maxc - si->y_minc < 300)
					continue;

				int16_t frn = (int16_t)rn;
				FLOOR_INFO* fl = GetFloor(ms->x, ms->y, ms->z, &frn);

				fprintf(stderr, "SOLID_STATIC: room=%d static=%d pos=(%d,%d,%d) yrot=%d box x[%d,%d] y[%d,%d] z[%d,%d] floor=%d\n",
				        rn, (int32_t)ms->static_number, ms->x, ms->y, ms->z, (int32_t)ms->y_rot,
				        (int32_t)si->x_minc, (int32_t)si->x_maxc, (int32_t)si->y_minc, (int32_t)si->y_maxc,
				        (int32_t)si->z_minc, (int32_t)si->z_maxc, GetHeight(fl, ms->x, ms->y, ms->z));
			}
		}

		fflush(stderr);
	}

	// Log 818: TRNG's own routine handles the level's still collision; this
	// pass is the old model.
	if (!NGStillCollisionOld() && ng_script_is_trng)
		return false;

	for (i = 0; i < num_nearby_rooms; i++) {
		r = &room[nearby_rooms[i]];

		for (int16_t item_number = r->item_number; item_number != NO_ITEM; item_number = items[item_number].next_item) {
			ITEM_INFO* item = &items[item_number];

			bool is_still_door = still_doors && IsStillCollisionDoor(item);

			if (!(still_animatings && IsAnimatingSlot(item->object_number)) && !is_still_door)
				continue;

			// DoorCollision pushes only while Lara's state allows a push at all
			// (it is off while she works a door, a crowbar or a switch), so a
			// door is no wall then either.
			if (is_still_door && !coll->enable_baddie_push)
				continue;

			// The same three gates the vanilla push loop applies, so an
			// animating that is not solid there is not a wall here either.
			if (!item->collidable || item->status == ITEM_INVISIBLE)
				continue;

			if (!objects[item->object_number].collision)
				continue;

			if (item->anim_number < 0 || item->anim_number >= num_anims)
				continue;

			int16_t* ibounds = GetBestFrame(item);

			int32_t iymin = item->pos.y_pos + ibounds[2];
			int32_t iymax = item->pos.y_pos + ibounds[3];

			if (lymax <= iymin || lymin >= iymax)
				continue;

			// Narrow phase in the ITEM'S OWN frame - the same test
			// TestBoundsCollide already uses for moveables, and the
			// generalisation of the four cardinal cases above (Lara's query is
			// a +/-radius square, which is rotation-invariant at 0/90/180/270).
			// Without it a long thin object at 45 degrees would become a huge
			// square wall, which is exactly what log 561 had to undo for the
			// statics.
			int32_t isin = phd_sin(item->pos.y_rot);
			int32_t icos = phd_cos(item->pos.y_rot);
			int32_t idx = x - item->pos.x_pos;
			int32_t idz = z - item->pos.z_pos;
			int32_t local_x = (idx * icos - idz * isin) >> W2V_SHIFT;
			int32_t local_z = (idx * isin + idz * icos) >> W2V_SHIFT;

			if (local_x + coll->radius <= ibounds[0] || local_x - coll->radius >= ibounds[1] ||
			        local_z + coll->radius <= ibounds[4] || local_z - coll->radius >= ibounds[5])
				continue;

			// TRNG's LowerHeight gate, identical to the static path: the box's
			// top must rise at least LowerHeight above Lara's FEET before it
			// counts as a wall (DLL 0x100c7223, COLL_NO_SLIDING overrides).
			if ((lara_item->pos.y_pos - iymin) < still_moveable_misc->still_collision_lower_height &&
			        !(still_moveable_misc->still_collision_flags & COLL_NO_SLIDING))
				continue;

			// AND the object must actually be TOUCHING her, by the same test
			// vanilla uses to decide whether to push her out of it.
			//
			// This is the difference between a static and a moveable, and
			// getting it wrong put an invisible wall in Mists of Avalon's main
			// hall (item 173, `ANIMATING1_MIP`, frame box x[-688,512]
			// z[-512,688] - 1200 units square, far bigger than the mesh inside
			// it). A STATIC is box-collided in vanilla (`TestBoundsCollideStatic`),
			// which is why the pass above can decide on its box alone. A
			// MOVEABLE is not: `ObjectCollision` requires
			// `TestBoundsCollide(...) && TestCollision(...)`, and TestCollision
			// is a SPHERE test against Lara's own spheres. Deciding on the box
			// alone therefore walls off every animating whose mesh is smaller
			// than its bounding box, which is most of them.
			//
			// The manual is explicit that this customize changes the RESPONSE,
			// not the detection: "when Lara TOUCHES an item she continues to
			// move her legs and arms ... use CUST_SET_STILL_COLLISION to give
			// the item the same collision behaviour seen in the wall collision"
			// (p. 288). So an object only becomes a wall where vanilla would
			// have pushed her out of it.
			//
			// Ordering note: this runs after LaraBaddieCollision in the same
			// frame, so `GotLaraSpheres` already holds Lara's spheres at this
			// same position - the cache is consistent, not stale, and
			// item->touch_bits is recomputed to the value it already had.
			bool ianim_touching = TestBoundsCollide(item, lara_item, coll->radius) &&
			                      TestCollision(item, lara_item);

			if (!ianim_touching) {
				// Report the near-miss too: "the box overlapped but the spheres
				// did not" is the answer to "why is this thing NOT a wall", and
				// the inverse question cost a regression once already.
				if (dbg_hit_animating) {
					int32_t dbg_nspheres = GetSpheres(item, Slist, 1);
					fprintf(stderr, "HIT_ANIMATING: gc=%u room=%d item=%d obj=%d NO-TOUCH (box overlapped, spheres did not) "
					        "nspheres=%d r0=%d touch_bits=%#x\n",
					        (uint32_t)GlobalCounter, (int32_t)nearby_rooms[i], (int32_t)item_number,
					        (int32_t)item->object_number, dbg_nspheres,
					        dbg_nspheres > 0 ? (int32_t)Slist[0].r : -1, (uint32_t)item->touch_bits);
					fflush(stderr);
				}
				continue;
			}

			// World AABB for the response, by rotating the four horizontal
			// corners - the same transform the statics' non-cardinal case uses.
			int32_t ixmin = 0, ixmax = 0, izmin = 0, izmax = 0;
			const int32_t ilocal_x[2] = { ibounds[0], ibounds[1] };
			const int32_t ilocal_z[2] = { ibounds[4], ibounds[5] };
			bool ifirst = true;

			for (int32_t ci = 0; ci < 2; ci++) {
				for (int32_t cj = 0; cj < 2; cj++) {
					int32_t ox = (ilocal_x[ci] * icos + ilocal_z[cj] * isin) >> W2V_SHIFT;
					int32_t oz = (-ilocal_x[ci] * isin + ilocal_z[cj] * icos) >> W2V_SHIFT;

					if (ifirst) {
						ixmin = ixmax = ox;
						izmin = izmax = oz;
						ifirst = false;
					} else {
						if (ox < ixmin) ixmin = ox;
						if (ox > ixmax) ixmax = ox;
						if (oz < izmin) izmin = oz;
						if (oz > izmax) izmax = oz;
					}
				}
			}

			ixmin += item->pos.x_pos;
			ixmax += item->pos.x_pos;
			izmin += item->pos.z_pos;
			izmax += item->pos.z_pos;

			if (lxmax <= ixmin || lxmin >= ixmax || lzmax <= izmin || lzmin >= izmax)
				continue;

			ApplyStillCollisionResponse(coll, x, z, lxmin, lxmax, lzmin, lzmax, ixmin, ixmax, izmin, izmax);

			if (dbg_hit_animating) {
				fprintf(stderr, "HIT_ANIMATING: gc=%u room=%d item=%d obj=%d pos=(%d,%d,%d) yrot=%d "
				        "query=(%d,%d,%d) radius=%d quad=%d -> shift=(%d,%d,%d) coll_type=%d "
				        "worldbox x[%d,%d] z[%d,%d] y[%d,%d] protrusion=%d lower_height=%d\n",
				        (uint32_t)GlobalCounter, (int32_t)nearby_rooms[i], (int32_t)item_number,
				        (int32_t)item->object_number, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
				        (int32_t)item->pos.y_rot, x, y, z, coll->radius, (int32_t)coll->quadrant,
				        coll->shift.x, coll->shift.y, coll->shift.z, (int32_t)coll->coll_type,
				        ixmin, ixmax, izmin, izmax, iymin, iymax,
				        lara_item->pos.y_pos - iymin, still_moveable_misc->still_collision_lower_height);
				fflush(stderr);
			}

			return true;
		}
	}

	return false;
}

void UpdateLaraRoom(ITEM_INFO* item, int32_t height) {
	FLOOR_INFO* floor;
	int32_t x, y, z;
	int16_t room_number;

	x = item->pos.x_pos;
	y = item->pos.y_pos + height;
	z = item->pos.z_pos;
	room_number = item->room_number;
	floor = GetFloor(x, y, z, &room_number);
	item->floor = GetHeight(floor, x, y, z);

	if (item->room_number != room_number)
		ItemNewRoom(lara.item_number, room_number);
}

void LaraBaddieCollision(ITEM_INFO* l, COLL_INFO* coll) {
	ROOM_INFO* r;
	ITEM_INFO* item;
	MESH_INFO* mesh;
	PHD_3DPOS pos;
	int16_t* door;
	int16_t* bounds;
	int32_t i, j, dx, dy, dz;
	int16_t num_nearby_rooms, item_number, nex;
	int16_t nearby_rooms[22];

	l->hit_status = 0;
	lara.hit_direction = -1;

	if (l->hit_points <= 0)
		return;

	num_nearby_rooms = 1;
	nearby_rooms[0] = l->room_number;
	door = room[nearby_rooms[0]].door;

	if (door) {
		for (i = *door++; i > 0; i--) {
			for (j = 0; j < num_nearby_rooms; j++) {
				if (nearby_rooms[j] == *door)
					break;
			}

			if (j == num_nearby_rooms) {
				nearby_rooms[num_nearby_rooms] = *door;
				num_nearby_rooms++;
			}

			door += 16;
		}
	}

	MOD_GLOBAL_INFO *mod_config_global = get_game_mod_global_info();

	for (i = 0; i < num_nearby_rooms; i++) {
		{
			int16_t current_room_id = nearby_rooms[i];
			r = &room[current_room_id];
			item_number = r->item_number;

			while (item_number != NO_ITEM) {
				item = &items[item_number];
				nex = item->next_item;

				if (item->collidable && item->status != ITEM_INVISIBLE) {
					if (objects[item->object_number].collision) {
						dx = l->pos.x_pos - item->pos.x_pos;
						dy = l->pos.y_pos - item->pos.y_pos;
						dz = l->pos.z_pos - item->pos.z_pos;

						if (dx > -COLLISION_RANGE &&
						        dx < COLLISION_RANGE &&
						        dy > -COLLISION_RANGE &&
						        dy < COLLISION_RANGE &&
						        dz > -COLLISION_RANGE &&
						        dz < COLLISION_RANGE)
							objects[item->object_number].collision(item_number, l, coll);
					}
				}

				item_number = nex;
			}
		}

		if (coll->enable_baddie_push) {
			int16_t current_room_id = nearby_rooms[i];
			r = &room[current_room_id];

			for (j = 0; j < r->num_meshes; j++) {
				mesh = &r->mesh[j];

				if (!(mesh->Flags & 1))
					continue;

				// TRNG
				if (mod_config_global->trng_statics_extended_ocb) {
					STATIC_INFO static_info = static_objects[mesh->static_number];

					// No collision flag is enabled
					if ((mesh->Flags & 4))
						continue;
				}

				dx = l->pos.x_pos - mesh->x;
				dy = l->pos.y_pos - mesh->y;
				dz = l->pos.z_pos - mesh->z;

				if (dx > -COLLISION_RANGE &&
				        dx < COLLISION_RANGE &&
				        dy > -COLLISION_RANGE &&
				        dy < COLLISION_RANGE &&
				        dz > -COLLISION_RANGE &&
				        dz < COLLISION_RANGE) {
					bounds = &static_objects[mesh->static_number].x_minc;
					// TRNG per-static SCALE resizes the collision box to match the draw path
					// (Tomb_NextGeneration.dll @0x100cec48, factor (flags & 0x0FF8)/400).
					int16_t ng_scaled_bounds[6];
					static const bool ng_static_scale_off = T4P_GETENV("T4P_DEBUG_DISABLE_STATIC_SCALE") != NULL;
					if (!ng_static_scale_off && (mesh->Flags & NG_STATIC_OCB_SCALE)) {
						int32_t ng_scale_units = mesh->Flags & NG_STATIC_OCB_SCALE_MASK;
						if (ng_scale_units > 0 && ng_scale_units != NG_STATIC_OCB_SCALE_IDENTITY) {
							for (int32_t b = 0; b < 6; b++)
								ng_scaled_bounds[b] = (int16_t)(((int32_t)bounds[b] * ng_scale_units) / NG_STATIC_OCB_SCALE_IDENTITY);
							bounds = ng_scaled_bounds;
						}
					}
					pos.x_pos = mesh->x;
					pos.y_pos = mesh->y;
					pos.z_pos = mesh->z;
					pos.y_rot = mesh->y_rot;

					if (TestBoundsCollideStatic(bounds, &pos, coll->radius)) {
						bool uses_hard_collision = get_game_mod_level_statics_info(gfCurrentLevel)->static_info[mesh->static_number].hard_collision;

						// TRNG's hook on the exe's push call (DLL 0x100d6ac3), in every TRNG
						// game: the static is noted as the one Lara touched (the last one
						// met wins; the DLL's contact handler, GT 18 and conditions 33 / 34
						// read that one - the port answers the last two from its list of
						// every static touched, log 969), then the still collision, then the
						// push - except for
						// an unscaled MINE (OCB 128), which never pushes her: she walks into
						// it and it goes off at the frame's end (NGStaticContactFrameEnd).
						const bool ng_ocb = mod_config_global->trng_statics_extended_ocb;

						if (ng_ocb) {
							ng_still.touched = true;
							ng_still.mesh = mesh;
							ng_still.mesh_room = current_room_id;
						}

						if (!uses_hard_collision && !(l == lara_item && NGStillCollisionStatic(coll, bounds, &pos, mesh->static_number))) {
							if (!(ng_ocb && !(mesh->Flags & NG_STATIC_OCB_SCALE) && (mesh->Flags & NG_STATIC_OCB_MINE)))
								ItemPushLaraStatic(l, bounds, &pos, coll);
						}
						NGAddLaraStaticCollision(current_room_id, j); // TRNG
						// The contact OCBs (32 damage ... 2048 heavy trigger) are applied
						// once a frame, for the static noted above, at the end of
						// ControlPhase's pass - NGStaticContactFrameEnd (log 971; they were
						// applied here, for every static touched, from the NGLE dialog).
					}
				}
			}
		}
	}

	if (lara.hit_direction == -1)
		lara.hit_frame = 0;
}

void ObjectCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	ITEM_INFO* item;

	item = &items[item_number];

	// T4P_DEBUG_OBJECT_COLLISION="<csv of item indices>" - every gate of this
	// routine for those items, one line per frame while Lara is within
	// COLLISION_RANGE (log 594: "she walks straight through the water tank").
	bool dbg = false;
	if (const char* e = T4P_GETENV("T4P_DEBUG_OBJECT_COLLISION")) {
		char a[16], csv[512];
		snprintf(a, sizeof(a), ",%d,", (int32_t)item_number);
		snprintf(csv, sizeof(csv), ",%s,", e);
		dbg = strstr(csv, a) != nullptr;
	}
	if (dbg) {
		int16_t* b = (item->anim_number >= 0 && item->anim_number < num_anims) ? GetBestFrame(item) : nullptr;
		fprintf(stderr, "OBJCOLL: gc=%u item=%d obj=%d ng_disabled=%d bounds=%d anim=%d pos=(%d,%d,%d) rot=%d "
		        "box=[%d..%d %d..%d %d..%d] lara=(%d,%d,%d) rad=%d push=%d",
		        (uint32_t)GlobalCounter, (int32_t)item_number, (int32_t)item->object_number,
		        (int32_t)NGIsItemCollisionDisabled(item_number),
		        (int32_t)TestBoundsCollide(item, l, coll->radius), (int32_t)item->anim_number,
		        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, (int32_t)item->pos.y_rot,
		        b ? b[0] : 0, b ? b[1] : 0, b ? b[2] : 0, b ? b[3] : 0, b ? b[4] : 0, b ? b[5] : 0,
		        l->pos.x_pos, l->pos.y_pos, l->pos.z_pos, coll->radius, (int32_t)coll->enable_baddie_push);
		if (b && TestBoundsCollide(item, l, coll->radius))
			fprintf(stderr, " spheres=%d", (int32_t)TestCollision(item, l));
		fprintf(stderr, "\n");
		fflush(stderr);
	}

	if (NGIsItemCollisionDisabled(item_number)) {
		return;
	}

	if (!TestBoundsCollide(item, l, coll->radius)) {
		return;
	}

	// TRNG's ObjectCollision (patch 0x46 -> 0x100d52a5): a PANEL_* item (slots
	// 0x1d8..0x1df) is a solid BOX - its frame bounds, radius-expanded by
	// ItemPushLara's BigPush=1 - with neither the mesh-sphere test nor the
	// enable_baddie_push gate in the way (0x100d52e1..0x100d5306).
	const bool ng_panel = item->object_number >= PANEL_BORDER && item->object_number <= PANEL_MIDDLE_CORNER;

	if (ng_panel || (TestCollision(item, l) && coll->enable_baddie_push)) {
		ItemPushLara(item, l, coll, 0, 1);
	}
}

void ObjectCollisionNoBigPush(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	ITEM_INFO* item;

	// TODO: check if TRNG allows disabling of this special collision routine.
	if (NGIsItemCollisionDisabled(item_number)) {
		return;
	}

	item = &items[item_number];

	if (TestBoundsCollide(item, l, coll->radius) && TestCollision(item, l) && coll->enable_baddie_push) {
		ItemPushLara(item, l, coll, 0, 0);
	}
}

void TrapCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	ITEM_INFO* item;

	item = &items[item_number];

	if (item->status == ITEM_ACTIVE) {
		if (!TestBoundsCollide(item, l, coll->radius))
			return;
	} else if (item->status == ITEM_INVISIBLE)
		return;

	ObjectCollision(item_number, l, coll);
}

bool ItemPushLara(ITEM_INFO* item, ITEM_INFO* l, COLL_INFO* coll, int32_t spaz, int32_t BigPush) {
	int16_t* bounds;
	int32_t dx, dz, s, c, x, z;
	int32_t xmin, xmax, zmin, zmax, left, top, right, bottom;
	int16_t facing;

	// TRNG's still collision sits at this routine's ENTRY (exe 0x446EC0): when
	// it stops Lara there is no push.
	if (l == lara_item && NGStillCollisionMoveable(item, coll))
		return false;

	dx = l->pos.x_pos - item->pos.x_pos;
	dz = l->pos.z_pos - item->pos.z_pos;
	s = phd_sin(item->pos.y_rot);
	c = phd_cos(item->pos.y_rot);
	x = (dx * c - dz * s) >> W2V_SHIFT;
	z = (dx * s + dz * c) >> W2V_SHIFT;

	if (BigPush & 2)
		bounds = GlobalCollisionBounds;
	else
		bounds = GetBestFrame(item);

	xmin = bounds[0];
	xmax = bounds[1];
	zmin = bounds[4];
	zmax = bounds[5];

	if (BigPush & 1) {
		xmin -= coll->radius;
		xmax += coll->radius;
		zmin -= coll->radius;
		zmax += coll->radius;
	}

	NGAddLaraItemCollision(item, NG_COLLISION_TYPE_BOUNDS); // NGLE

	if (abs(dx) > 4608 || abs(dz) > 4608 || x <= xmin || x >= xmax || z <= zmin || z >= zmax)
		return false;

	// COLL_DOORS / COLL_ANIMATINGS: a moveable that is a wall does not push
	// (see the helper).
	if (l == lara_item && StillCollisionMoveableIsWall(item))
		return false;

	left = x - xmin;
	top = zmax - z;
	right = xmax - x;
	bottom = z - zmin;

	if (left <= right && left <= top && left <= bottom)
		x -= left;
	else if (right <= left && right <= top && right <= bottom)
		x += right;
	else if (top <= left && top <= right && top <= bottom)
		z += top;
	else
		z -= bottom;

	l->pos.x_pos = item->pos.x_pos + ((c * x + s * z) >> W2V_SHIFT);
	l->pos.z_pos = item->pos.z_pos + ((c * z - s * x) >> W2V_SHIFT);

	if (spaz && bounds[3] - bounds[2] > CLICK_SIZE && item->object_number != VON_CROY && item->object_number != GUIDE && item->object_number != T4PlusGetEnemyJeepSlotID() &&
	    !NGDisablePushAway()) {
		x = (bounds[0] + bounds[1]) / 2;
		z = (bounds[4] + bounds[5]) / 2;
		dx -= (c * x + s * z) >> W2V_SHIFT;
		dz -= (c * z - s * x) >> W2V_SHIFT;
		lara.hit_direction = uint16_t(l->pos.y_rot - phd_atan(dz, dx) - 0x6000) >> W2V_SHIFT;	//hmmmmm

		if (!lara.hit_frame)
			SoundEffect(SFX_LARA_INJURY, &l->pos, SFX_DEFAULT);

		lara.hit_frame++;

		if (lara.hit_frame > 34)
			lara.hit_frame = 34;
	}

	coll->bad_pos = -NO_HEIGHT;
	coll->bad_neg = -(CLICK_SIZE + HALF_CLICK_SIZE);
	coll->bad_ceiling = 0;
	facing = coll->facing;
	coll->facing = (int16_t)phd_atan(l->pos.z_pos - coll->old.z, l->pos.x_pos - coll->old.x);
	g_suppress_still_static_collision = true;
	GetCollisionInfo(coll, l->pos.x_pos, l->pos.y_pos, l->pos.z_pos, l->room_number, LARA_STANDARD_HEIGHT);
	g_suppress_still_static_collision = false;
	coll->facing = facing;

	if (coll->coll_type == CT_NONE) {
		coll->old.x = l->pos.x_pos;
		coll->old.y = l->pos.y_pos;
		coll->old.z = l->pos.z_pos;
		if (!NGFlepExePatches()->push_no_room_update_item)   // FLEP, 0x447225 (log 742)
			UpdateLaraRoom(l, -10);
	} else {
		l->pos.x_pos = coll->old.x;
		l->pos.z_pos = coll->old.z;
	}

	if (lara.IsMoving && lara.MoveCount > 15) {
		lara.IsMoving = 0;
		lara.gun_status = LG_NO_ARMS;
	}

	NGAddLaraItemCollision(item, NG_COLLISION_TYPE_PUSH); // NGLE

	return true;
}

int32_t TestBoundsCollide(ITEM_INFO* item, ITEM_INFO* l, int32_t rad) {
	int16_t* bounds;
	int16_t* lbounds;
	int32_t s, c, dx, dz, x, z;

	// T4Plus: Animation safety check
	if (item->anim_number < 0 || item->anim_number >= num_anims) {
		return 0;
	}

	bounds = GetBestFrame(item);
	lbounds = GetBestFrame(l);

	if (item->pos.y_pos + bounds[3] <= l->pos.y_pos + lbounds[2] || item->pos.y_pos + bounds[2] >= l->pos.y_pos + lbounds[3])
		return 0;

	s = phd_sin(item->pos.y_rot);
	c = phd_cos(item->pos.y_rot);
	dx = l->pos.x_pos - item->pos.x_pos;
	dz = l->pos.z_pos - item->pos.z_pos;
	x = (dx * c - dz * s) >> W2V_SHIFT;
	z = (dx * s + dz * c) >> W2V_SHIFT;
	return x >= bounds[0] - rad && x <= rad + bounds[1] && z >= bounds[4] - rad && z <= rad + bounds[5];
}

int32_t TestBoundsCollideStatic(int16_t* bounds, PHD_3DPOS* pos, int32_t rad) {
	int16_t* lbounds;
	int32_t s, c, dx, dz, x, z;

	if (!(bounds[0] | bounds[1] | bounds[2] | bounds[3] | bounds[4] | bounds[5]))
		return 0;

	lbounds = GetBestFrame(lara_item);

	if (pos->y_pos + bounds[3] <= lara_item->pos.y_pos + lbounds[2] || pos->y_pos + bounds[2] >= lara_item->pos.y_pos + lbounds[3])
		return 0;

	s = phd_sin(pos->y_rot);
	c = phd_cos(pos->y_rot);
	dx = lara_item->pos.x_pos - pos->x_pos;
	dz = lara_item->pos.z_pos - pos->z_pos;
	x = (dx * c - dz * s) >> W2V_SHIFT;
	z = (dx * s + dz * c) >> W2V_SHIFT;
	return x >= bounds[0] - rad && x <= rad + bounds[1] && z >= bounds[4] - rad && z <= rad + bounds[5];
}

int32_t ItemPushLaraStatic(ITEM_INFO* l, int16_t* bounds, PHD_3DPOS* pos, COLL_INFO* coll) {
	int32_t dx, dz, s, c, x, z;
	int32_t xmin, xmax, zmin, zmax, left, top, right, bottom;
	int16_t facing;

	dx = l->pos.x_pos - pos->x_pos;
	dz = l->pos.z_pos - pos->z_pos;
	s = phd_sin(pos->y_rot);
	c = phd_cos(pos->y_rot);
	x = (dx * c - dz * s) >> W2V_SHIFT;
	z = (dx * s + dz * c) >> W2V_SHIFT;
	xmin = bounds[0] - coll->radius;
	xmax = bounds[1] + coll->radius;
	zmin = bounds[4] - coll->radius;
	zmax = bounds[5] + coll->radius;

	if (abs(dx) > 4608 || abs(dz) > 4608 || x <= xmin || x >= xmax || z <= zmin || z >= zmax)
		return 0;

	left = x - xmin;
	top = zmax - z;
	right = xmax - x;
	bottom = z - zmin;

	if (left <= right && left <= top && left <= bottom)
		x -= left;
	else if (right <= left && right <= top && right <= bottom)
		x += right;
	else if (top <= left && top <= right && top <= bottom)
		z += top;
	else
		z -= bottom;

	l->pos.x_pos = pos->x_pos + ((c * x + s * z) >> W2V_SHIFT);
	l->pos.z_pos = pos->z_pos + ((c * z - s * x) >> W2V_SHIFT);
	coll->bad_pos = -NO_HEIGHT;
	coll->bad_neg = -384;
	coll->bad_ceiling = 0;
	facing = coll->facing;
	coll->facing = (int16_t)phd_atan(l->pos.z_pos - coll->old.z, l->pos.x_pos - coll->old.x);
	g_suppress_still_static_collision = true;
	GetCollisionInfo(coll, l->pos.x_pos, l->pos.y_pos, l->pos.z_pos, l->room_number, LARA_STANDARD_HEIGHT);
	g_suppress_still_static_collision = false;
	coll->facing = facing;

	if (coll->coll_type == CT_NONE) {
		coll->old.x = l->pos.x_pos;
		coll->old.y = l->pos.y_pos;
		coll->old.z = l->pos.z_pos;
		if (!NGFlepExePatches()->push_no_room_update_static)   // FLEP, 0x447655 (log 742)
			UpdateLaraRoom(l, -10);
	} else {
		l->pos.x_pos = coll->old.x;
		l->pos.z_pos = coll->old.z;
	}

	if (l == lara_item && lara.IsMoving && lara.MoveCount > 15) {
		lara.IsMoving = 0;
		lara.gun_status = LG_NO_ARMS;
	}

	return 1;
}

// TRNG's patch 0x14D (exe 0x4476E1): a range round 180 degrees (a script's TestPosition "facing the other way",
// e.g. 0x7000..0x9000) is compared without sign - as signed words its lower end is above its upper one (log 1055).
static bool YawInBounds(int16_t yrot, int16_t lo, int16_t hi) {
	if (ng_script_is_trng) {
		const uint16_t middle = uint16_t(uint16_t(hi - lo) / 2 + uint16_t(lo));

		if (middle >= 0x6000 && middle <= 0xA000)
			return uint16_t(yrot) >= uint16_t(lo) && uint16_t(yrot) <= uint16_t(hi);
	}

	return yrot >= lo && yrot <= hi;
}

int32_t TestLaraPosition(int16_t* bounds, ITEM_INFO* item, ITEM_INFO* l) {
	PHD_VECTOR pos;
	int32_t x, y, z;
	int16_t xrot, yrot, zrot;

	xrot = l->pos.x_rot - item->pos.x_rot;
	yrot = l->pos.y_rot - item->pos.y_rot;
	zrot = l->pos.z_rot - item->pos.z_rot;

	if (xrot < bounds[6] || xrot > bounds[7] || !YawInBounds(yrot, bounds[8], bounds[9]) ||
	        zrot < bounds[10] || zrot > bounds[11])
		return 0;

	phd_PushUnitMatrix();
	phd_RotYXZ(item->pos.y_rot, item->pos.x_rot, item->pos.z_rot);
	pos.x = l->pos.x_pos - item->pos.x_pos;
	pos.y = l->pos.y_pos - item->pos.y_pos;
	pos.z = l->pos.z_pos - item->pos.z_pos;
	x = int32_t(pos.x * mMXPtr[M00] + pos.y * mMXPtr[M10] + pos.z * mMXPtr[M20]);
	y = int32_t(pos.x * mMXPtr[M01] + pos.y * mMXPtr[M11] + pos.z * mMXPtr[M21]);
	z = int32_t(pos.x * mMXPtr[M02] + pos.y * mMXPtr[M12] + pos.z * mMXPtr[M22]);
	phd_PopMatrix();

	return x >= bounds[0] && x <= bounds[1] && y >= bounds[2] && y <= bounds[3] && z >= bounds[4] && z <= bounds[5];
}

void AlignLaraPosition(PHD_VECTOR* pos, ITEM_INFO* item, ITEM_INFO* l) {
	int32_t x, y, z;

	l->pos.x_rot = item->pos.x_rot;
	l->pos.y_rot = item->pos.y_rot;
	l->pos.z_rot = item->pos.z_rot;

	phd_PushUnitMatrix();
	phd_RotYXZ(item->pos.y_rot, item->pos.x_rot, item->pos.z_rot);
	x = item->pos.x_pos + int32_t(pos->x * mMXPtr[M00] + pos->y * mMXPtr[M01] + pos->z * mMXPtr[M02]);
	y = item->pos.y_pos + int32_t(pos->x * mMXPtr[M10] + pos->y * mMXPtr[M11] + pos->z * mMXPtr[M12]);
	z = item->pos.z_pos + int32_t(pos->x * mMXPtr[M20] + pos->y * mMXPtr[M21] + pos->z * mMXPtr[M22]);
	phd_PopMatrix();

	l->pos.x_pos = x;
	l->pos.y_pos = y;
	l->pos.z_pos = z;
}

int32_t Move3DPosTo3DPos(PHD_3DPOS* pos, PHD_3DPOS* dest, int32_t speed, int16_t rotation) {
	int32_t dx, dy, dz, distance;
	int16_t adiff;

	dx = dest->x_pos - pos->x_pos;
	dy = dest->y_pos - pos->y_pos;
	dz = dest->z_pos - pos->z_pos;
	distance = phd_sqrt(SQUARE(dx) + SQUARE(dy) + SQUARE(dz));

	if (speed < distance) {
		pos->x_pos += speed * dx / distance;
		pos->y_pos += speed * dy / distance;
		pos->z_pos += speed * dz / distance;
	} else {
		pos->x_pos = dest->x_pos;
		pos->y_pos = dest->y_pos;
		pos->z_pos = dest->z_pos;
	}

	if (!lara.IsMoving) {
		if (lara.water_status != LW_UNDERWATER) {
			switch (((uint32_t(mGetAngle(dest->x_pos, dest->z_pos, pos->x_pos, pos->z_pos) + (BLOCK_SIZE * 8)) >> W2V_SHIFT) - (uint16_t(dest->y_rot + (BLOCK_SIZE * 8)) >> W2V_SHIFT)) & 3) {
				case 0:
					lara_item->anim_number = LARA_ANIM_STEPLEFT;
					lara_item->frame_number = anims[lara_item->anim_number].frame_base;
					lara_item->current_anim_state = AS_STEPLEFT;
					lara_item->goal_anim_state = AS_STEPLEFT;
					break;

				case 1:
					lara_item->anim_number = LARA_ANIM_WALK_FORWARD;
					lara_item->frame_number = anims[lara_item->anim_number].frame_base;
					lara_item->current_anim_state = AS_WALK;
					lara_item->goal_anim_state = AS_WALK;
					break;

				case 2:
					lara_item->anim_number = LARA_ANIM_STEPRIGHT;
					lara_item->frame_number = anims[lara_item->anim_number].frame_base;
					lara_item->current_anim_state = AS_STEPRIGHT;
					lara_item->goal_anim_state = AS_STEPRIGHT;
					break;

				default:
					lara_item->anim_number = LARA_ANIM_WALK_BACKWARDS;
					lara_item->frame_number = anims[lara_item->anim_number].frame_base;
					lara_item->current_anim_state = AS_BACK;
					lara_item->goal_anim_state = AS_BACK;
					break;
			}

			lara.gun_status = LG_HANDS_BUSY;
		}

		lara.IsMoving = 1;
		lara.MoveCount = 0;
	}

	adiff = dest->x_rot - pos->x_rot;

	if (adiff > rotation)
		pos->x_rot += rotation;
	else if (adiff < -rotation)
		pos->x_rot -= rotation;
	else
		pos->x_rot = dest->x_rot;

	adiff = dest->y_rot - pos->y_rot;

	if (adiff > rotation)
		pos->y_rot += rotation;
	else if (adiff < -rotation)
		pos->y_rot -= rotation;
	else
		pos->y_rot = dest->y_rot;

	adiff = dest->z_rot - pos->z_rot;

	if (adiff > rotation)
		pos->z_rot += rotation;
	else if (adiff < -rotation)
		pos->z_rot -= rotation;
	else
		pos->z_rot = dest->z_rot;

	return pos->x_pos == dest->x_pos && pos->y_pos == dest->y_pos && pos->z_pos == dest->z_pos && pos->x_rot == dest->x_rot && pos->y_rot == dest->y_rot && pos->z_rot == dest->z_rot;
}

int32_t MoveLaraPosition(PHD_VECTOR* v, ITEM_INFO* item, ITEM_INFO* l, const int16_t* facing) {
	PHD_3DPOS pos;
	int32_t height;
	int16_t room_number;

	pos.x_rot = item->pos.x_rot;
	pos.y_rot = item->pos.y_rot;
	pos.z_rot = item->pos.z_rot;
	phd_PushUnitMatrix();
	phd_RotYXZ(item->pos.y_rot, item->pos.x_rot, item->pos.z_rot);
	pos.x_pos = item->pos.x_pos + int32_t(v->x * mMXPtr[M00] + v->y * mMXPtr[M01] + v->z * mMXPtr[M02]);
	pos.y_pos = item->pos.y_pos + int32_t(v->x * mMXPtr[M10] + v->y * mMXPtr[M11] + v->z * mMXPtr[M12]);
	pos.z_pos = item->pos.z_pos + int32_t(v->x * mMXPtr[M20] + v->y * mMXPtr[M21] + v->z * mMXPtr[M22]);
	phd_PopMatrix();

	if (item->object_number == FLARE_ITEM || item->object_number == BURNING_TORCH_ITEM || item->object_number == CLOCKWORK_BEETLE) {
		room_number = l->room_number;
		height = GetHeight(GetFloor(pos.x_pos, pos.y_pos, pos.z_pos, &room_number), pos.x_pos, pos.y_pos, pos.z_pos);

		if (abs(height - l->pos.y_pos) > 512) {
			if (lara.IsMoving) {
				lara.IsMoving = 0;
				lara.gun_status = LG_NO_ARMS;
			}

			return 0;
		}

		if (phd_sqrt(SQUARE(pos.x_pos - l->pos.x_pos) + SQUARE(pos.y_pos - l->pos.y_pos) + SQUARE(pos.z_pos - l->pos.z_pos)) < 128)
			return 1;
	}

	if (facing)
		pos.y_rot = *facing;
	return Move3DPosTo3DPos(&l->pos, &pos, 12, DEGREES_TO_ROTATION(2));
}

int32_t TestBoundsCollide2(ITEM_INFO* item, ITEM_INFO* l, int32_t rad) {
	int16_t* bounds;
	int32_t s, c, dx, dz, x, z;

	bounds = GetBestFrame(l);

	if (item->pos.y_pos + GlobalCollisionBounds[3] <= l->pos.y_pos + bounds[2] ||
	        item->pos.y_pos + GlobalCollisionBounds[2] >= l->pos.y_pos + bounds[3])
		return 0;

	s = phd_sin(item->pos.y_rot);
	c = phd_cos(item->pos.y_rot);
	dx = l->pos.x_pos - item->pos.x_pos;
	dz = l->pos.z_pos - item->pos.z_pos;
	x = (c * dx - s * dz) >> W2V_SHIFT;
	z = (c * dz + s * dx) >> W2V_SHIFT;
	return x >= GlobalCollisionBounds[0] - rad && x <= rad + GlobalCollisionBounds[1] && z >= GlobalCollisionBounds[4] - rad && z <= rad + GlobalCollisionBounds[5];
}

void StargateCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	ITEM_INFO* item;
	SPHERE* sphere;
	int16_t* bounds;
	int32_t touchedBits, hurtfulBits, x, y, z;

	item = &items[item_number];

	if (item->status == ITEM_INVISIBLE)
		return;

	if (!TestBoundsCollide(item, l, coll->radius))
		return;

	bounds = StarGateBounds;

#define STARGATE_PUSH_COUNT 4

	for (int32_t i = 0; i < STARGATE_PUSH_COUNT; i++) {
		GlobalCollisionBounds[0] = bounds[0];
		GlobalCollisionBounds[1] = bounds[1];
		GlobalCollisionBounds[2] = bounds[2];
		GlobalCollisionBounds[3] = bounds[3];
		GlobalCollisionBounds[4] = bounds[4];
		GlobalCollisionBounds[5] = bounds[5];

		if (TestBoundsCollide2(item, l, coll->radius)) {
			int32_t bx = l->pos.x_pos, bz = l->pos.z_pos;
			int32_t pushed = ItemPushLara(item, l, coll, 0, 2);
			if (T4P_GETENV("T4P_DEBUG_STARGATE")) {
				fprintf(stderr, "STARGATE: gc=%u item=%d frame-box %d hit: push=%d lara (%d,%d) -> (%d,%d)\n",
				        (uint32_t)GlobalCounter, item_number, i, pushed, bx, bz, l->pos.x_pos, l->pos.z_pos);
			}
		} else if (T4P_GETENV("T4P_DEBUG_STARGATE") && i == 1) {
			int16_t *lb = GetBestFrame(l);
			fprintf(stderr, "STARGATE: gc=%u item=%d frame-box 1 MISS: item_y=%d lara_y=%d lara_bounds_y=[%d,%d] box_y=[%d,%d]\n",
			        (uint32_t)GlobalCounter, item_number, item->pos.y_pos, l->pos.y_pos, lb[2], lb[3],
			        GlobalCollisionBounds[2], GlobalCollisionBounds[3]);
		}

		bounds += 6;
	}

	touchedBits = TestCollision(item, l);

	// T4P_DEBUG_STARGATE - which of the gate's mesh spheres Lara touches
	// against the deadly-mesh mask in item_flags. "She walks through it"
	// reads straight off touched bits that the mask does not cover.
	if (T4P_GETENV("T4P_DEBUG_STARGATE") && touchedBits) {
		fprintf(stderr, "STARGATE: gc=%u item=%d nmeshes=%d touched=%#x mask=%#x active=%d lara=(%d,%d,%d)\n",
		        (uint32_t)GlobalCounter, item_number, (int32_t)objects[item->object_number].nmeshes,
		        (uint32_t)touchedBits, (uint32_t)*(int32_t*)&item->item_flags[0], (int32_t)TriggerActive(item),
		        l->pos.x_pos, l->pos.y_pos, l->pos.z_pos);
		fflush(stderr);
	}

	if (!touchedBits)
		return;

	hurtfulBits = *(int32_t*)&item->item_flags[0] & touchedBits;
	touchedBits = *(int32_t*)&item->item_flags[0];

	if (!hurtfulBits)
		return;

	sphere = Slist;

	while (hurtfulBits) {
		if (hurtfulBits & 1) {
			GlobalCollisionBounds[0] = int16_t(sphere->x - sphere->r - item->pos.x_pos);
			GlobalCollisionBounds[1] = int16_t(sphere->x + sphere->r - item->pos.x_pos);
			GlobalCollisionBounds[2] = int16_t(sphere->y - sphere->r - item->pos.y_pos);
			GlobalCollisionBounds[3] = int16_t(sphere->y + sphere->r - item->pos.y_pos);
			GlobalCollisionBounds[4] = int16_t(sphere->z - sphere->r - item->pos.z_pos);
			GlobalCollisionBounds[5] = int16_t(sphere->z + sphere->r - item->pos.z_pos);
			x = lara_item->pos.x_pos;
			y = lara_item->pos.y_pos;
			z = lara_item->pos.z_pos;

			if (ItemPushLara(item, l, coll, touchedBits & 1, 2)) {
				if (touchedBits & 1 && (x != lara_item->pos.x_pos || y != lara_item->pos.y_pos || z != lara_item->pos.z_pos)) {
					if (TriggerActive(item)) {
						x = l->pos.x_pos + (GetRandomControl() & 0x3F) - 32;
						y = (GetRandomControl() & 0x1F) + sphere->y - 16;
						z = l->pos.z_pos + (GetRandomControl() & 0x3F) - 32;
						DoBloodSplat(x, y, z, (GetRandomControl() & 3) + 2, int16_t(GetRandomControl() << 1), l->room_number);
						lara_item->hit_points -= get_game_mod_enemy_damage(STARGATE, 2, 100);
					}
				}
			}
		}

		hurtfulBits >>= 1;
		touchedBits >>= 1;
		sphere++;
	}
}

void CogCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	ITEM_INFO* item;
	int32_t x, y, z;

	item = &items[item_number];

	if (item->status == ITEM_INVISIBLE)
		return;

	if (!TestBoundsCollide(item, l, coll->radius))
		return;

	if (TriggerActive(item)) {
		x = l->pos.x_pos + (GetRandomControl() & 0x3F) - 32;
		y = item->pos.y_pos + (GetRandomControl() & 0x1F) - 16;
		z = l->pos.z_pos + (GetRandomControl() & 0x3F) - 32;
		DoBloodSplat(x, y, z, (GetRandomControl() & 3) + 2, int16_t(GetRandomControl() << 1), l->room_number);
		// Stock 10; Enemy= can override (defaults seeded in mod_config.cpp).
		lara_item->hit_points -= get_game_mod_level_object_customization_for_slot(gfCurrentLevel, COG)->damage_1;
	} else if (coll->enable_baddie_push)
		ItemPushLara(item, l, coll, 0, 0);
}

// The walk's "lava is a pit" rule (exe GetCollisionInfo 0x445D25 and its four
// side twins): with coll->lava_is_pit (lara_col_walk only), a probe whose floor
// is lower than Lara (> 0) on a sector whose floordata has a LAVA entry
// (trigger_index) counts as a 512 drop, so a careful walk never steps into lava.
//
// DELIBERATE DEVIATION (log 957, the port's ruling, every game):
// the exe tests the SECTOR, not the floor the probe found. When an object - a
// bridge, a platform - gave that probe its height (OnObject after the probe's
// own GetHeight), the step lands on the object and the lava is somewhere below
// it, so the rule does not apply. In the exe a walk down a tilted bridge over a
// lava / death floor was refused on every frame: the walk started, moved two
// units and was cancelled back to the stand (CT_FRONT restores one axis only), so
// Lara crept along in the standing pose ("gliding"), and a walk across the
// slope was turned away from its downhill side. The Quest of Gold builds its
// pits that way (Foret room 48, BRIDGE_TILT1 item 154; 100 such sectors in 12
// levels), Coyote Creek 2 has two. A step from an object down onto the lava
// floor itself is still refused; the exe's other choices (the front test reads
// the trigger_index of the SECOND front probe) are kept.
// T4P_DEBUG_LAVA_PIT=1 prints each probe the deviation lets through;
// T4P_DEBUG_LAVA_PIT_ORIGINAL=1 applies the exe's rule as it stands.
static bool LavaProbeIsPit(COLL_INFO* coll, int32_t probe_floor, bool probe_on_object, const char* probe) {
	if (!coll->lava_is_pit || probe_floor <= 0 || !trigger_index || (trigger_index[0] & 0x1F) != LAVA_TYPE)
		return false;

	if (!probe_on_object || T4P_GETENV("T4P_DEBUG_LAVA_PIT_ORIGINAL"))
		return true;

	if (T4P_GETENV("T4P_DEBUG_LAVA_PIT")) {
		fprintf(stderr, "LAVA_PIT: gc=%u probe=%s floor=+%d on an object above a lava sector - not a pit (exe: 512)\n",
		        (uint32_t)GlobalCounter, probe, probe_floor);
		fflush(stderr);
	}

	return false;
}

void GetCollisionInfo(COLL_INFO* coll, int32_t x, int32_t y, int32_t z, int16_t room_number, int32_t hite) {
	FLOOR_INFO* floor;
	static int32_t xfront, zfront;
	bool on_object; // OnObject right after the current probe's own GetHeight (log 957)
	int32_t yT, h, c, tx, tz;
	int32_t fspeed, ang, xright, xleft, zright, zleft, xright2, xleft2, zright2, zleft2;
	int16_t room_num, room_num2, tilt;

	coll->coll_type = CT_NONE;
	coll->shift.x = 0;
	coll->shift.y = 0;
	coll->shift.z = 0;
	coll->quadrant = uint16_t(coll->facing + 0x2000) / 0x4000;

	ang = abs(lara_item->pos.y_rot - coll->facing) > 0x7000 ? 0x3000 : 0x4000;
	xright2 = (250 * phd_sin(coll->facing + ang)) >> W2V_SHIFT;
	xleft2 = (250 * phd_sin(coll->facing - ang)) >> W2V_SHIFT;
	zright2 = (250 * phd_cos(coll->facing + ang)) >> W2V_SHIFT;
	zleft2 = (250 * phd_cos(coll->facing - ang)) >> W2V_SHIFT;

	yT = y - hite - 160;
	fspeed = yT - lara_item->fallspeed;

	room_num = room_number;
	floor = GetFloor(x, yT, z, &room_num);
	h = GetHeight(floor, x, yT, z);

	if (h != NO_HEIGHT)
		h -= y;

	c = GetCeiling(floor, x, fspeed, z);

	if (c != NO_HEIGHT)
		c -= y - hite;

	coll->mid_floor = h;
	coll->mid_ceiling = c;
	coll->mid_type = height_type;
	coll->trigger_index = trigger_index;
	if (NGBridgeSlide) {
		// TRNG's patch 0x126 (exe 0x445AA5, "patch per poter scivolare anche su bridge"):
		// the floor just probed is a steep bridge (objects.cpp, NGBridgeFloorAt), so the
		// tilt is the one it set - the exe's InclinationX / InclinationZ bytes, this
		// port's tiltyoff / tiltxoff - not the floordata's under it (log 1007).
		coll->tilt_x = (int8_t)tiltyoff;
		coll->tilt_z = (int8_t)tiltxoff;
	} else {
		tilt = GetTiltType(floor, x, lara_item->pos.y_pos, z);
		coll->tilt_x = (int8_t)tilt;
		coll->tilt_z = tilt >> 8;
	}

	switch (coll->quadrant) {
		case NORTH:
			xfront = (coll->radius * phd_sin(coll->facing)) >> W2V_SHIFT;
			zfront = coll->radius;
			xright = coll->radius;
			zright = coll->radius;
			zleft = coll->radius;
			xleft = -coll->radius;
			break;

		case EAST:
			xfront = coll->radius;
			zfront = (coll->radius * phd_cos(coll->facing)) >> W2V_SHIFT;
			xright = coll->radius;
			zright = -coll->radius;
			zleft = coll->radius;
			xleft = coll->radius;
			break;

		case SOUTH:
			xfront = (coll->radius * phd_sin(coll->facing)) >> W2V_SHIFT;
			zfront = -coll->radius;
			xright = -coll->radius;
			zright = -coll->radius;
			zleft = -coll->radius;
			xleft = coll->radius;
			break;

		case WEST:
			xfront = -coll->radius;
			zfront = (coll->radius * phd_cos(coll->facing)) >> W2V_SHIFT;
			xright = -coll->radius;
			zright = coll->radius;
			zleft = -coll->radius;
			xleft = -coll->radius;
			break;

		default:
			xfront = 0;
			zfront = 0;
			xright = 0;
			zright = 0;
			zleft = 0;
			xleft = 0;
			break;
	}

	/*front*/
	tx = x + xfront;
	tz = z + zfront;
	floor = GetFloor(tx, yT, tz, &room_num);
	h = GetHeight(floor, tx, yT, tz);
	on_object = OnObject != 0;   // front_floor's own (the second front probe below overwrites OnObject)

	if (h != NO_HEIGHT)
		h -= y;

	c = GetCeiling(floor, tx, fspeed, tz);

	if (c != NO_HEIGHT)
		c -= y - hite;

	coll->front_ceiling = c;
	coll->front_floor = h;
	coll->front_type = height_type;

	tx += xfront;
	tz += zfront;
	floor = GetFloor(tx, yT, tz, &room_num);
	h = GetHeight(floor, tx, yT, tz);

	if (h != NO_HEIGHT)
		h -= y;

	if (coll->slopes_are_walls && (coll->front_type == BIG_SLOPE || coll->front_type == DIAGONAL) &&
	        coll->front_floor < coll->mid_floor && h < coll->front_floor && coll->front_floor < 0)
		coll->front_floor = -(0x8000 - 1);
	else if (coll->slopes_are_pits && (coll->front_type == BIG_SLOPE || coll->front_type == DIAGONAL) && coll->front_floor > coll->mid_floor)
		coll->front_floor = HALF_BLOCK_SIZE;
	else if (LavaProbeIsPit(coll, coll->front_floor, on_object, "front"))
		coll->front_floor = HALF_BLOCK_SIZE;

	/*left*/
	room_num2 = room_number;
	tx = x + xleft;
	tz = z + zleft;
	floor = GetFloor(tx, yT, tz, &room_num2);
	h = GetHeight(floor, tx, yT, tz);
	on_object = OnObject != 0;

	if (h != NO_HEIGHT)
		h -= y;

	c = GetCeiling(floor, tx, fspeed, tz);

	if (c != NO_HEIGHT)
		c -= y - hite;

	coll->left_ceiling = c;
	coll->left_floor = h;
	coll->left_type = height_type;

	if (coll->slopes_are_walls == 1 && (coll->left_type == BIG_SLOPE || coll->left_type == DIAGONAL) && coll->left_floor < 0)
		coll->left_floor = -(0x8000 - 1);
	else if (coll->slopes_are_pits && (coll->left_type == BIG_SLOPE || coll->left_type == DIAGONAL) && coll->left_floor > 0)
		coll->left_floor = HALF_BLOCK_SIZE;
	else if (LavaProbeIsPit(coll, coll->left_floor, on_object, "left"))
		coll->left_floor = HALF_BLOCK_SIZE;

	floor = GetFloor(tx, yT, tz, &room_num);
	h = GetHeight(floor, tx, yT, tz);
	on_object = OnObject != 0;

	if (h != NO_HEIGHT)
		h -= y;

	c = GetCeiling(floor, tx, fspeed, tz);

	if (c != NO_HEIGHT)
		c -= y - hite;

	coll->left_ceiling2 = c;
	coll->left_floor2 = h;
	coll->left_type2 = height_type;

	if (coll->slopes_are_walls == 1 && (coll->left_type2 == BIG_SLOPE || coll->left_type2 == DIAGONAL) && coll->left_floor2 < 0)
		coll->left_floor2 = -(0x8000 - 1);
	else if (coll->slopes_are_pits && (coll->left_type2 == BIG_SLOPE || coll->left_type2 == DIAGONAL) && coll->left_floor2 > 0)
		coll->left_floor2 = HALF_BLOCK_SIZE;
	else if (LavaProbeIsPit(coll, coll->left_floor2, on_object, "left2"))
		coll->left_floor2 = HALF_BLOCK_SIZE;

	/*right*/
	room_num2 = room_number;
	tx = x + xright;
	tz = z + zright;
	floor = GetFloor(tx, yT, tz, &room_num2);
	h = GetHeight(floor, tx, yT, tz);
	on_object = OnObject != 0;

	if (h != NO_HEIGHT)
		h -= y;

	c = GetCeiling(floor, tx, fspeed, tz);

	if (c != NO_HEIGHT)
		c -= y - hite;

	coll->right_ceiling = c;
	coll->right_floor = h;
	coll->right_type = height_type;

	if (coll->slopes_are_walls == 1 && (coll->right_type == BIG_SLOPE || coll->right_type == DIAGONAL) && coll->right_floor < 0)
		coll->right_floor = -(0x8000 - 1);
	else if (coll->slopes_are_pits && (coll->right_type == BIG_SLOPE || coll->right_type == DIAGONAL) && coll->right_floor > 0)
		coll->right_floor = HALF_BLOCK_SIZE;
	else if (LavaProbeIsPit(coll, coll->right_floor, on_object, "right"))
		coll->right_floor = HALF_BLOCK_SIZE;

	floor = GetFloor(tx, yT, tz, &room_num);
	h = GetHeight(floor, tx, yT, tz);
	on_object = OnObject != 0;

	if (h != NO_HEIGHT)
		h -= y;

	c = GetCeiling(floor, tx, fspeed, tz);

	if (c != NO_HEIGHT)
		c -= y - hite;

	coll->right_ceiling2 = c;
	coll->right_floor2 = h;
	coll->right_type2 = height_type;

	if (coll->slopes_are_walls == 1 && (coll->right_type2 == BIG_SLOPE || coll->right_type2 == DIAGONAL) && coll->right_floor2 < 0)
		coll->right_floor2 = -32767;
	else if (coll->slopes_are_pits && (coll->right_type2 == BIG_SLOPE || coll->right_type2 == DIAGONAL) && coll->right_floor2 > 0)
		coll->right_floor2 = 512;
	else if (LavaProbeIsPit(coll, coll->right_floor2, on_object, "right2"))
		coll->right_floor2 = 512;

	room_num2 = room_number;
	tx = x + xleft2;
	tz = z + zleft2;
	floor = GetFloor(tx, yT, tz, &room_num2);
	GetHeight(floor, tx, yT, tz);
	GetCeiling(floor, tx, yT, tz);

	room_num2 = room_number;
	tx = x + xright2;
	tz = z + zright2;
	floor = GetFloor(tx, yT, tz, &room_num2);
	GetHeight(floor, tx, yT, tz);
	GetCeiling(floor, tx, yT, tz);

	// The statics round the room the last probe ended in, not round Lara's own (0x44614F; log 1055). TRNG's patch 0x11B
	// (exe 0x446162, every build) asks them only while she jumps up, reaches or hangs - in every other state, the
	// monkey bars' among them, `hit_static` keeps the answer of the last time she did.
	const int8_t ng_hit_static = coll->hit_static;
	const bool statics_moved_her = CollideStaticObjects(coll, x, y, z, room_num, hite);

	if (ng_script_is_trng) {
		const int16_t state = lara_item->current_anim_state;

		if (state != AS_UPJUMP && state != AS_REACH && state != AS_HANG && state != AS_HANGLEFT && state != AS_HANGRIGHT)
			coll->hit_static = ng_hit_static;
	}

	if (statics_moved_her) {
		tx = x + coll->shift.x;
		tz = z + coll->shift.z;
		floor = GetFloor(tx, y, tz, &room_num);
		h = GetHeight(floor, tx, y, tz);
		c = GetCeiling(floor, tx, y, tz);

		if (h < y - HALF_BLOCK_SIZE || c > y - hite) {
			coll->shift.x = -coll->shift.x;
			coll->shift.z = -coll->shift.z;
		}
	}

	if (coll->mid_floor == NO_HEIGHT) {
		coll->shift.x = coll->old.x - x;
		coll->shift.y = coll->old.y - y;
		coll->shift.z = coll->old.z - z;
		coll->coll_type = CT_FRONT;
		return;
	}

	if (coll->mid_floor - coll->mid_ceiling <= 0) {
		coll->shift.x = coll->old.x - x;
		coll->shift.y = coll->old.y - y;
		coll->shift.z = coll->old.z - z;
		coll->coll_type = CT_CLAMP;
		return;
	}

	if (coll->mid_ceiling >= 0) {
		coll->hit_ceiling = 1;
		coll->shift.y = coll->mid_ceiling;
		coll->coll_type = CT_TOP;
	}

	if (coll->front_floor > coll->bad_pos || coll->front_floor < coll->bad_neg || coll->front_ceiling > coll->bad_ceiling) {
		if (coll->front_type == DIAGONAL || coll->front_type == SPLIT_TRI) {
			coll->shift.x = coll->old.x - x;
			coll->shift.z = coll->old.z - z;
		} else {
			switch (coll->quadrant) {
				case NORTH:
				case SOUTH:
					coll->shift.x = coll->old.x - x;
					coll->shift.z = FindGridShift(z + zfront, z);
					break;

				case EAST:
				case WEST:
					coll->shift.x = FindGridShift(x + xfront, x);
					coll->shift.z = coll->old.z - z;
					break;
			}
		}

		coll->coll_type = CT_FRONT;
		return;
	}

	if (coll->front_ceiling >= coll->bad_ceiling) {
		coll->shift.x = coll->old.x - x;
		coll->shift.y = coll->old.y - y;
		coll->shift.z = coll->old.z - z;
		coll->coll_type = CT_TOP_FRONT;
		return;
	}

	if (coll->left_floor > coll->bad_pos || coll->left_floor < coll->bad_neg || coll->left_ceiling>coll->bad_ceiling) {
		if (coll->left_type == SPLIT_TRI) {
			coll->shift.x = coll->old.x - x;
			coll->shift.z = coll->old.z - z;
		} else {
			switch (coll->quadrant) {
				case NORTH:
				case SOUTH:
					coll->shift.x = FindGridShift(x + xleft, x + xfront);
					break;

				case EAST:
				case WEST:
					coll->shift.z = FindGridShift(z + zleft, z + zfront);
					break;
			}
		}

		coll->coll_type = CT_LEFT;
		return;
	}

	if (coll->bad_pos < coll->right_floor || coll->right_floor < coll->bad_neg || coll->bad_ceiling < coll->right_ceiling) {
		if (coll->right_type == SPLIT_TRI) {
			coll->shift.x = coll->old.x - x;
			coll->shift.z = coll->old.z - z;
		} else {
			switch (coll->quadrant) {
				case NORTH:
				case SOUTH:
					coll->shift.x = FindGridShift(x + xright, x + xfront);
					break;

				case EAST:
				case WEST:
					coll->shift.z = FindGridShift(z + zright, z + zfront);
					break;
			}
		}

		coll->coll_type = CT_RIGHT;
		return;
	}
}

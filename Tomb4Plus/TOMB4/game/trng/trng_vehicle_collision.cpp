#include "../../tomb4/pch.h"
#include "trng.h"
#include "trng_vehicle_collision.h"
#include "trng_script_parser.h"
#include "../../specific/function_stubs.h"
#include "../../specific/3dmath.h"
#include "../../tomb4/tomb4plus/t4plus_objects.h"
#include "../objects.h"
#include "../control.h"
#include "../draw.h"
#include "../lara.h"
#include "../gameflow.h"
#include "../items.h"
#include "../sphere.h"
#include "../sound.h"
#include "../objects/vehicles/bike.h"
#include "../../tomb4/mod_config.h"
#include "trng_action.h"
#include "trng_cranes.h"
#include "trng_progressive_action.h"

// TRNG's vehicle collision (log 1065), read in Paolone's source (zPatchesTomb4.cpp:
// EseguiVeicoli, ImpostaItemCollisioneVeicoli, AnalisiCollVeicoli, AdvGetHeight;
// Oggetti.cpp: CollideItemPoint, CollideStaticPoint) and confirmed in the four DLL
// builds the games ship: 1.3.0.7 da4285a5 / 89e32926 (setup 0x100bc84a, test 0x100cf06f,
// AdvGetHeight 0x100dc8de, item point 0x10011094, static point 0x100111c4, dispatcher
// 0x100bd3a8), Requiem's b28a8a65 (setup 0x100aacf7) and Coyote Creek 2's 7f25e665
// (setup 0x100924d4, dispatcher with the kayak 0x10092bb9) - same constants throughout.
//
// The stock engine lets a vehicle pass through every moveable and static. TRNG, while
// Lara's jeep, motorbike or kayak runs its control routine:
//  1. lists the collidable moveables and statics near the vehicle (its room and the
//     rooms its portals join, 3072 units in each axis);
//  2. at the end of every GetHeight that is not a wall, asks whether the point at the
//     floor - and then the point asked about - lies inside one of their collision
//     boxes (64 units of slack up and down); if so, the floor is the top of that box.
// The vehicle's own height probes then drive it over low objects and stop it at tall
// ones. The motorbike's own reactions (jumps, a hit on the head, pushing enemies aside)
// are TRNG's patch 0x12D, not here.
//
// The games that are not TRNG games get the same for objects and statics (the port's
// ruling, log 1066); their creatures are left to the vehicle's own enemy routine.

bool ng_vehicle_collision_on = false;

// ---------------------------------------------------------------------------------------
// Customize=CUST_BIKE_VS_ENEMIES

#define NG_BIKE_VS_ENEMIES_MAX 400   // MAX_SLOT_COLLIDE; TRNG writes past it unchecked

static uint16_t ng_bike_vs_enemies[MAX_NG_LEVELS][NG_BIKE_VS_ENEMIES_MAX];
static uint16_t ng_bike_vs_enemies_count[MAX_NG_LEVELS];

void NGBikeVsEnemiesReset() {
	// InitCustomize's VetDefSlotColl (DLL 1.3.0.7 the same twenty words).
	static const uint16_t defaults[] = {
		35 | NG_HIT_PUSH_AWAY,                 // SKELETON
		37 | NG_HIT_PUSH_AWAY,                 // GUIDE
		39 | NG_HIT_PUSH_AWAY,                 // VON_CROY
		45 | NG_HIT_PUSH_AWAY,                 // SETHA
		47 | NG_HIT_PUSH_AWAY,                 // MUMMY
		49 | NG_HIT_WALL,                      // SPHINX
		53 | NG_HIT_WALL,                      // HORSEMAN
		55 | NG_HIT_WALL,                      // SCORPION
		57 | NG_HIT_PUSH_AWAY,                 // JEAN_YVES
		61 | NG_HIT_WALL,                      // KNIGHTS_TEMPLAR
		63 | NG_HIT_PUSH_AWAY,                 // MUTANT
		65 | NG_HIT_WALL,                      // HORSE
		77 | NG_HIT_PUSH_AWAY | NG_HIT_HURT,   // DEMIGOD1
		79 | NG_HIT_PUSH_AWAY | NG_HIT_HURT,   // DEMIGOD2
		81 | NG_HIT_PUSH_AWAY | NG_HIT_HURT,   // DEMIGOD3
		102 | NG_HIT_PUSH_AWAY | NG_HIT_HURT,  // AHMET
		481 | NG_HIT_WALL,                     // LASER_HEAD
		482 | NG_HIT_WALL,                     // LASER_HEAD_BASE
		483 | NG_HIT_WALL,                     // LASER_HEAD_TENTACLE
		484 | NG_HIT_HURT,                     // HYDRA
	};
	const uint16_t n = (uint16_t)(sizeof(defaults) / sizeof(defaults[0]));
	for (int32_t level = 0; level < MAX_NG_LEVELS; level++) {
		memcpy(ng_bike_vs_enemies[level], defaults, sizeof(defaults));
		ng_bike_vs_enemies_count[level] = n;
	}
}

void NGBikeVsEnemiesSet(uint32_t level, uint16_t value) {
	if (level >= MAX_NG_LEVELS) {
		return;
	}
	// A slot already in the table takes the new word, a new slot is added.
	uint16_t* table = ng_bike_vs_enemies[level];
	uint16_t& count = ng_bike_vs_enemies_count[level];
	uint16_t i;
	for (i = 0; i < count; i++) {
		if ((table[i] & NG_HIT_MASK_SLOT) == (value & NG_HIT_MASK_SLOT)) {
			break;
		}
	}
	if (i == count) {
		if (count >= NG_BIKE_VS_ENEMIES_MAX) {
			return;
		}
		count++;
	}
	table[i] = value;
}

bool NGBikeVsEnemiesFlags(int32_t slot, uint16_t* flags) {
	const int32_t level = gfCurrentLevel;
	if (level < 0 || level >= MAX_NG_LEVELS) {
		return false;
	}
	for (uint16_t i = 0; i < ng_bike_vs_enemies_count[level]; i++) {
		const uint16_t word = ng_bike_vs_enemies[level][i];
		if ((int32_t)(word & NG_HIT_MASK_SLOT) == slot) {
			*flags = word & NG_HIT_MASK_FLAGS;
			return true;
		}
	}
	return false;
}

// ---------------------------------------------------------------------------------------
// The list of what the vehicle can meet (StrVetItemCollision)

#define NG_VEHICLE_COLL_MAX 100   // VetMoveables[100], VetStatics[100], VetRooms[100]; TRNG does not bound them

struct NGVehicleStatic {
	int16_t room_number;
	int16_t mesh_index;
};

static ITEM_INFO* ng_vc_vehicle;
static int32_t ng_vc_old_speed;   // OldSpeed: the vehicle's speed when its list was made
static int16_t ng_vc_moveables[NG_VEHICLE_COLL_MAX];
static int32_t ng_vc_moveable_count;
static NGVehicleStatic ng_vc_statics[NG_VEHICLE_COLL_MAX];
static int32_t ng_vc_static_count;
static bool ng_vc_trace;
static bool ng_vc_trace_every;   // =2: every floor it raises, every frame

// DistanzaTraPunti (0x100126a2): the largest of the three axis distances.
static uint32_t NGVehicleDistance(int32_t x1, int32_t y1, int32_t z1, int32_t x2, int32_t y2, int32_t z2) {
	uint32_t d = (uint32_t)abs(x1 - x2);
	const uint32_t dy = (uint32_t)abs(y1 - y2);
	const uint32_t dz = (uint32_t)abs(z1 - z2);
	if (dy > d) d = dy;
	if (dz > d) d = dz;
	return d;
}

// VetSlotIgnora: what is never an obstacle - fish, darts, the bike's own smashable wall
// and floor, flames, the one- and two-block platforms (floors of their own), emitters,
// the camera target. Ascending, as TRNG's early exit needs.
static bool NGVehicleSlotIgnored(int32_t slot) {
	static const int16_t ignored[] = {
		LARA, 107, 114, 115, 116, 120, 121, 142, 143, 144, 145, 149, 150, 380, 381, 382, 385, 422,
	};
	for (size_t i = 0; i < sizeof(ignored) / sizeof(ignored[0]); i++) {
		if (slot == ignored[i]) {
			return true;
		}
		if (slot < ignored[i]) {
			break;
		}
	}
	return false;
}

static bool NGVehicleMoveableCounts(ITEM_INFO* vehicle, int16_t item_number) {
	ITEM_INFO* item = &items[item_number];
	const int32_t slot = item->object_number;

	if (item == vehicle || slot < 0 || slot >= NUMBER_OBJECTS) {
		return false;
	}

	OBJECT_INFO* obj = &objects[slot];

	if (obj->intelligent && item->collidable) {
		if (item->status == ITEM_INVISIBLE) {
			return false;   // not yet triggered
		}
		// Which creature is an obstacle is TRNG's table (Customize=CUST_BIKE_VS_ENEMIES and
		// its defaults). A game that is not a TRNG game meets objects and statics by the
		// port's ruling (log 1066), but its creatures stay with the vehicle's own enemy
		// routine, as its author played them: the jeep and the bike run them over.
		if (!ng_script_is_trng) {
			return false;
		}
		// A creature the vehicle can kill is left to the vehicle's own enemy routine,
		// unless the table gives its slot more than KILL.
		// TRNG compares the slot's hit points, sign-extended, with 0xc000 - never equal,
		// so its "immortal enemy" exception never ran. Corrected (an error of TRNG, log
		// 1065): an untargetable creature (-16384) counts as an obstacle, as meant.
		if (obj->hit_points != -16384 && !obj->undead) {
			uint16_t flags;
			if (!NGBikeVsEnemiesFlags(slot, &flags) || flags == NG_HIT_KILL || flags == 0) {
				return false;
			}
		}
	}

	// TRNG asks a creature only whether it is still INVISIBLE (not yet triggered): any
	// other object that is not there yet - an object or pickup a trigger will make appear
	// - is an invisible wall or bump for the vehicle. The engine's own collision never
	// lets Lara meet such an item. Corrected with the hidden static below (log 1065).
	if (item->status == ITEM_INVISIBLE) {
		return false;
	}

	if (!obj->collision) {
		return false;
	}

	if (NGVehicleDistance(vehicle->pos.x_pos, vehicle->pos.y_pos, vehicle->pos.z_pos,
	                      item->pos.x_pos, item->pos.y_pos, item->pos.z_pos) > 3072) {
		return false;
	}

	if (NGVehicleSlotIgnored(slot)) {
		return false;
	}

	if (!obj->loaded || !obj->frame_base) {
		return false;   // no frames to take a box from (memory safety; the exe would read junk)
	}

	const int16_t* bounds = GetBestFrame(item);
	if (bounds[1] - bounds[0] == 0 || bounds[5] - bounds[4] == 0) {
		return false;   // a flat box in x or z
	}

	return true;
}

static bool NGVehicleStaticCounts(ITEM_INFO* vehicle, MESH_INFO* mesh) {
	const NG_LEVEL& level = ng_levels[gfCurrentLevel];

	if (mesh->static_number >= level.first_shatter_id && mesh->static_number <= level.last_shatter_id) {
		return false;   // a shatter static breaks instead
	}

	// OCBS_NO_COLLISIONI, unless OCBS_SCALABLE (which shares the bits).
	if (!(mesh->Flags & NG_STATIC_OCB_SCALE) && (mesh->Flags & NG_STATIC_OCB_NO_COLLISION)) {
		return false;
	}

	if (mesh->static_number < 0 || mesh->static_number >= NUMBER_STATIC_OBJECTS) {
		return false;
	}

	const STATIC_INFO* sinfo = &static_objects[mesh->static_number];
	if (sinfo->y_minc == 0 && sinfo->y_maxc == 0) {
		return false;
	}

	// OCBS_HUGE_COLLISION (0x200) or OCBS_SCALABLE: no distance test.
	if (!(mesh->Flags & 0x1200) &&
	        NGVehicleDistance(mesh->x, mesh->y, mesh->z, vehicle->pos.x_pos, vehicle->pos.y_pos, vehicle->pos.z_pos) >= 3072) {
		return false;
	}

	// TRNG does not ask whether the static is still there: one a trigger has hidden
	// stays a wall. Corrected as the same error was for the Cranes plugin's scan (the
	// port's ruling, log 894): a static that is not active is passed by, as the
	// engine's own static collision passes it.
	if (!(mesh->Flags & 1)) {
		return false;
	}

	return true;
}

void NGVehicleCollisionBegin(int16_t vehicle_item_number) {
	ng_vehicle_collision_on = false;
	ng_vc_moveable_count = 0;
	ng_vc_static_count = 0;

	if (vehicle_item_number < 0 || vehicle_item_number >= ITEM_COUNT) {
		return;
	}

	// T4P_DEBUG_VEHICLE_COLLISION_TRNG_ONLY=1: a game that is not a TRNG game as its own
	// engine has it - the vehicle passes through everything (before log 1066).
	if (!ng_script_is_trng && T4P_GETENV("T4P_DEBUG_VEHICLE_COLLISION_TRNG_ONLY")) {
		return;
	}

	ITEM_INFO* vehicle = &items[vehicle_item_number];
	ng_vc_vehicle = vehicle;
	ng_vc_old_speed = vehicle->speed;
	ng_vehicle_collision_on = true;

	// The vehicle's room and every room a portal of it leads to, each once.
	int16_t rooms[NG_VEHICLE_COLL_MAX];
	int32_t room_count = 0;
	rooms[room_count++] = vehicle->room_number;

	ROOM_INFO* r = &room[vehicle->room_number];
	if (r->door) {
		const int16_t* door = r->door;
		const int32_t n = *door++;
		for (int32_t i = 0; i < n; i++, door += 16) {
			const int16_t adjoining = door[0];
			int32_t j;
			for (j = 0; j < room_count; j++) {
				if (rooms[j] == adjoining) {
					break;
				}
			}
			if (j == room_count && room_count < NG_VEHICLE_COLL_MAX && adjoining >= 0 && adjoining < number_rooms) {
				rooms[room_count++] = adjoining;
			}
		}
	}

	for (int32_t i = 0; i < room_count; i++) {
		ROOM_INFO* rm = &room[rooms[i]];

		for (int16_t item_number = rm->item_number; item_number != NO_ITEM; item_number = items[item_number].next_item) {
			if (NGVehicleMoveableCounts(vehicle, item_number) && ng_vc_moveable_count < NG_VEHICLE_COLL_MAX) {
				ng_vc_moveables[ng_vc_moveable_count++] = item_number;
			}
		}

		for (int32_t j = 0; j < rm->num_meshes; j++) {
			if (NGVehicleStaticCounts(vehicle, &rm->mesh[j]) && ng_vc_static_count < NG_VEHICLE_COLL_MAX) {
				ng_vc_statics[ng_vc_static_count].room_number = rooms[i];
				ng_vc_statics[ng_vc_static_count].mesh_index = (int16_t)j;
				ng_vc_static_count++;
			}
		}
	}

	// T4P_DEBUG_VEHICLE_COLLISION=1: the list and the floors it raises, every 30 frames;
	// =2: the floors it raises on every frame too.
	const char* trace = T4P_GETENV("T4P_DEBUG_VEHICLE_COLLISION");
	ng_vc_trace = trace != NULL;
	ng_vc_trace_every = trace != NULL && atoi(trace) == 2;
	if (ng_vc_trace && GlobalCounter % 30 == 0) {
		fprintf(stderr, "VEHICLE_COLL: gc %d vehicle %d (slot %d) at %d,%d,%d room %d speed %d: %d moveables [",
		        (int)GlobalCounter, vehicle_item_number, vehicle->object_number, vehicle->pos.x_pos,
		        vehicle->pos.y_pos, vehicle->pos.z_pos, vehicle->room_number, vehicle->speed, ng_vc_moveable_count);
		for (int32_t i = 0; i < ng_vc_moveable_count; i++) {
			const ITEM_INFO* it = &items[ng_vc_moveables[i]];
			fprintf(stderr, "%s%d:%d@%d,%d,%d", i ? " " : "", ng_vc_moveables[i], it->object_number,
			        it->pos.x_pos, it->pos.y_pos, it->pos.z_pos);
		}
		fprintf(stderr, "], %d statics [", ng_vc_static_count);
		for (int32_t i = 0; i < ng_vc_static_count; i++) {
			const NGVehicleStatic& s = ng_vc_statics[i];
			const MESH_INFO* m = &room[s.room_number].mesh[s.mesh_index];
			const STATIC_INFO* si = &static_objects[m->static_number];
			fprintf(stderr, "%s%d/%d:%d@%d,%d,%d[y%+d..%+d]", i ? " " : "", s.room_number, s.mesh_index, m->static_number,
			        m->x, m->y, m->z, si->y_minc, si->y_maxc);
		}
		fprintf(stderr, "]\n");
	}
}

void NGVehicleCollisionEnd() {
	ng_vehicle_collision_on = false;
}

// The point's place in a box turned by `y_rot` about (ox, oz), as the exe's
// TestBoundsCollide turns it: 32-bit products, kept to 32 bits as the imul keeps them.
static void NGVehicleLocalXZ(int32_t x, int32_t z, int32_t ox, int32_t oz, int16_t y_rot, int32_t* local_x, int32_t* local_z) {
	const uint32_t s = (uint32_t)(int32_t)phd_sin(y_rot);
	const uint32_t c = (uint32_t)(int32_t)phd_cos(y_rot);
	const uint32_t dx = (uint32_t)(x - ox);
	const uint32_t dz = (uint32_t)(z - oz);
	*local_x = (int32_t)(dx * c - dz * s) >> W2V_SHIFT;
	*local_z = (int32_t)(dx * s + dz * c) >> W2V_SHIFT;
}

// CollideItemPoint / CollideStaticPoint: a box of +-`slack` in y about the point against
// the object's box; in x and z the point alone. Returns the box's top (its absolute
// minimum y) in *top.
static bool NGVehiclePointInBox(const int16_t* box, int32_t ox, int32_t oy, int32_t oz, int16_t y_rot,
                                int32_t x, int32_t y, int32_t z, int32_t slack, int32_t* top) {
	if (oy + box[3] <= y - slack) {
		return false;
	}
	if (oy + box[2] >= y + slack) {
		return false;
	}

	int32_t local_x, local_z;
	NGVehicleLocalXZ(x, z, ox, oz, y_rot, &local_x, &local_z);
	if (local_x < box[0] || local_x > box[1] || local_z < box[4] || local_z > box[5]) {
		return false;
	}

	*top = oy + box[2];
	return true;
}

// AnalisiCollVeicoli: the first listed moveable, then static, whose box holds the point.
static bool NGVehicleCollisionAt(int32_t x, int32_t y, int32_t z, int32_t* top, int32_t* what) {
	// On the motorbike, a slot the table marks HURT or PUSH_AWAY is no floor: the bike
	// meets it in patch 0x12D instead.
	const bool on_bike = lara.vehicle != NO_ITEM && items[lara.vehicle].object_number == T4PlusGetMotorbikeSlotID();

	for (int32_t i = 0; i < ng_vc_moveable_count; i++) {
		ITEM_INFO* item = &items[ng_vc_moveables[i]];

		if (on_bike) {
			uint16_t flags;
			if (NGBikeVsEnemiesFlags(item->object_number, &flags) && (flags & (NG_HIT_HURT | NG_HIT_PUSH_AWAY))) {
				continue;
			}
		}

		const int16_t* bounds = GetBestFrame(item);
		if (NGVehiclePointInBox(bounds, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->pos.y_rot,
		                        x, y, z, 64, top)) {
			*what = ng_vc_moveables[i];
			return true;
		}
	}

	for (int32_t i = 0; i < ng_vc_static_count; i++) {
		MESH_INFO* mesh = &room[ng_vc_statics[i].room_number].mesh[ng_vc_statics[i].mesh_index];
		const STATIC_INFO* sinfo = &static_objects[mesh->static_number];
		const int16_t* box = &sinfo->x_minc;

		// An all-zero box is no box (the static routine's own first test).
		if (!(box[0] | box[1] | box[2] | box[3] | box[4] | box[5])) {
			continue;
		}

		if (NGVehiclePointInBox(box, mesh->x, mesh->y, mesh->z, mesh->y_rot, x, y, z, 64, top)) {
			*what = -1000 - i;
			return true;
		}
	}

	return false;
}

int32_t NGVehicleCollisionFloor(int32_t height, int32_t x, int32_t y, int32_t z) {
	int32_t top, what;

	// The floor itself first: an object standing on it lifts it to its own top.
	bool hit = NGVehicleCollisionAt(x, height, z, &top, &what);
	if (!hit) {
		// Then the point asked about, for an object that is not on the floor.
		hit = NGVehicleCollisionAt(x, y, z, &top, &what);
	}

	if (!hit) {
		return height;
	}

	if (ng_vc_trace && (ng_vc_trace_every || GlobalCounter % 30 == 0)) {
		if (what >= 0) {
			fprintf(stderr, "VEHICLE_COLL:   floor at %d,%d,%d (asked y %d): %d -> %d, item %d slot %d\n",
			        x, height, z, y, height, top, what, items[what].object_number);
		} else {
			const NGVehicleStatic& s = ng_vc_statics[-1000 - what];
			fprintf(stderr, "VEHICLE_COLL:   floor at %d,%d,%d (asked y %d): %d -> %d, static %d/%d slot %d\n",
			        x, height, z, y, height, top, s.room_number, s.mesh_index,
			        room[s.room_number].mesh[s.mesh_index].static_number);
		}
	}

	return top;
}

// ---------------------------------------------------------------------------------------
// Part 2 (log 1067): the motorbike's own reactions - patch 0x12D (CollBikeFinale, exe
// 0x4641A6) and 0x12E (ControllaCollEnemy, exe 0x4653D9), with the progressive action
// AZ_PUSH_AWAY they start. Paolone's source (zPatchesTomb4.cpp; the tick in
// Tomb_NextGeneration.cpp) confirmed in the DLL builds the bike games ship: 1.3.0.7
// da4285a5 / 89e32926 (CollBikeFinale 0x100cf587, ControllaCollEnemy 0x100d0586, the
// push tick in the dispatcher at 0x1004d0b1) and Requiem's b28a8a65 (0x100bc3a9,
// 0x100bd37f, tick 0x100448b5). One difference between the builds: the older ones widen
// the objects' boxes by 120 (moveables) and 20 (statics) in the bike's box test, 1.3.0.7
// by nothing.

#include "../../specific/file.h"   // num_anims

// EseguiAnimNemico (DLL 0x10076cc0 in 1.3.0.7): the slot's animation `anim`, its first
// frame and state, and the next state unless -1. Nothing if it is already playing.
static void NGVehicleForceAnim(ITEM_INFO* item, int32_t anim, int16_t next_state) {
	const int32_t a = objects[item->object_number].anim_index + anim;
	if (a < 0 || a >= num_anims || item->anim_number == a) {
		return;   // (the bound is memory safety: a model with fewer animations than TRNG assumes)
	}
	item->frame_number = anims[a].frame_base;
	item->current_anim_state = anims[a].current_anim_state;
	if (next_state != -1) {
		item->goal_anim_state = next_state;
	}
	item->anim_number = (int16_t)a;
}

// The same on Lara, in the bike set's animations (VEHICLE_EXTRA, or MOTORBIKE_LARA where
// the game has it): what TRNG's calls on the bike were meant to do (the port's ruling, log
// 1067). The exe copies Lara's animation onto the bike at the end of BikeControl, so the
// bike shows it too.
static void NGBikeLaraForceAnim(int32_t anim, int16_t next_state) {
	const int32_t a = objects[T4PlusGetMotorbikeExtraSlotID()].anim_index + anim;
	if (a < 0 || a >= num_anims || lara_item->anim_number == a) {
		return;
	}
	lara_item->frame_number = anims[a].frame_base;
	lara_item->current_anim_state = anims[a].current_anim_state;
	if (next_state != -1) {
		lara_item->goal_anim_state = next_state;
	}
	lara_item->anim_number = (int16_t)a;
}

// DistanzaPrecisaXZ: the float distance, rounded.
static int32_t NGVehicleDistanceXZ(int32_t x1, int32_t z1, int32_t x2, int32_t z2) {
	const double dx = (double)(float)x1 - (double)(float)x2;
	const double dz = (double)(float)z1 - (double)(float)z2;
	return (int32_t)((float)sqrt(dx * dx + dz * dz) + 0.5f);
}

// Float2Int: half away from zero.
static int32_t NGVehicleRound(float f) {
	return (int32_t)(f > 0.0f ? f + 0.5f : f - 0.5f);
}

// IsOccupabile: could `item` (box `box`) stand `distance` further on in direction
// `orient`? The floor and ceiling a quarter of its width beyond, then no other object
// at the new place.
static bool NGPushIsFree(int16_t item_number, const int16_t* box, int16_t orient, int32_t distance, int32_t* ix, int32_t* iz) {
	ITEM_INFO* item = &items[item_number];
	const int32_t radius = (abs(box[1] - box[0]) + abs(box[5] - box[4])) / 4;

	NGCircularOffset((uint16_t)orient, distance + radius, ix, iz);
	int32_t nx = item->pos.x_pos + *ix;
	int32_t nz = item->pos.z_pos + *iz;
	const int32_t y = item->pos.y_pos;
	int16_t room_number = item->room_number;
	FLOOR_INFO* floor = GetFloor(nx, y, nz, &room_number);
	if (GetHeight(floor, nx, y, nz) < y + box[3]) {
		return false;
	}
	if (GetCeiling(floor, nx, y, nz) > y + box[2]) {
		return false;
	}

	NGCircularOffset((uint16_t)orient, distance, ix, iz);
	nx = item->pos.x_pos + *ix;
	nz = item->pos.z_pos + *iz;
	return !NGIsCollidingWithSomeItem(item_number, true, nx, y, nz, room_number, 3072);
}

// TrovaIncrementoValido: the direction itself, then its two mirror images (a wall north
// or south, a wall east or west), then straight back; else stand still.
static int16_t NGPushFindDirection(int16_t item_number, int16_t orient, int32_t* ix, int32_t* iz, int32_t distance) {
	const int16_t* box = GetBestFrame(&items[item_number]);
	const int16_t tries[4] = {
		orient,
		(int16_t)-orient,
		(int16_t)(-(int16_t)(orient + 0x4000) - 0x4000),
		(int16_t)(orient - 0x8000),
	};
	for (int32_t i = 0; i < 4; i++) {
		if (NGPushIsFree(item_number, box, tries[i], distance, ix, iz)) {
			return tries[i];
		}
	}
	*ix = 0;
	*iz = 0;
	return orient;
}

// GetAlignedOrient(orient, TRUE): the nearest of the four axes.
static uint16_t NGVehicleAxisOrient(int16_t orient) {
	static const uint16_t axes[4] = { 0x0000, 0x4000, 0x8000, 0xC000 };
	for (int32_t i = 0; i < 4; i++) {
		if (abs((int16_t)(orient - (int16_t)axes[i])) <= 0x2000) {
			return axes[i];
		}
	}
	return 0;
}

// GestioneBikeVsRollingBall: a rolling ball the table marks PUSH_AWAY starts rolling
// along the axis nearest the push, at the bike's speed; one already rolling at the bike
// hurts Lara by its speed.
static bool NGBikeVsRollingBall(int16_t item_number, int32_t speed, int16_t* orient) {
	ITEM_INFO* ball = &items[item_number];

	if ((ball->flags & IFL_CODEBITS) == IFL_CODEBITS) {
		const int16_t dif = (int16_t)(*orient - ball->pos.y_rot);
		if (abs(dif) > 0x4000 && (ball->item_flags[0] != 0 || ball->item_flags[1] != 0)) {
			lara_item->hit_points -= ball->speed;
			lara_item->hit_status = 1;
		}
		return true;
	}

	ball->flags |= IFL_CODEBITS;
	ball->timer = 0;
	ball->touch_bits = 0;
	AddActiveItem(item_number);
	ball->status = ITEM_ACTIVE;

	const uint16_t axis = NGVehicleAxisOrient(*orient);
	int32_t inc_x = 0, inc_z = 0;
	switch (axis) {
		case 0x0000: inc_z = speed; break;
		case 0x4000: inc_x = speed; break;
		case 0x8000: inc_z = -speed; break;
		case 0xC000: inc_x = -speed; break;
	}
	ball->item_flags[0] = (int16_t)inc_x;
	ball->item_flags[1] = (int16_t)inc_z;
	*orient = (int16_t)axis;
	return true;
}

// The animation TRNG gives a creature it pushes away (-1: its own), by slot and push.
static int32_t NGPushAwayAnim(int32_t slot, int32_t push) {
	switch (slot) {
		case SKELETON:       return push > 100 ? 17 : 35;
		case GUIDE:          return 57;
		case VON_CROY:       return push > 100 ? 22 : 51;
		case MUMMY:          return push > 100 ? 10 : 3;
		case SPHINX:         return 6;
		case SCORPION:       return 7;
		case KNIGHTS_TEMPLAR: return 6;
		case HORSE:          return push > 100 ? 13 : 3;
		case BABOON_NORMAL:  return push > 100 ? 27 : 7;
		case HARPY:          return push > 100 ? 17 : 12;
		case DOG:            return 2;
		case AHMET:          return push > 100 ? 4 : 8;
	}
	return -1;
}

static bool ng_bike_trace = false;

static void NGBikeTraceBranch(const char* what) {
	if (ng_bike_trace) {
		fprintf(stderr, "VEHICLE_COLL:   -> %s (lara state %d, anim %d)\n", what, lara_item->current_anim_state, lara_item->anim_number);
	}
}

int32_t NGCollBikeFinale(int32_t* hit_wall, int32_t killed) {
	if (!ng_vehicle_collision_on || killed || !ng_vc_vehicle || !hit_wall) {
		return 0;
	}
	ITEM_INFO* bike_item = ng_vc_vehicle;
	if (bike_item->object_number != T4PlusGetMotorbikeSlotID() || !bike_item->data) {
		return 0;
	}
	BIKEINFO* bike = (BIKEINFO*)bike_item->data;
	ng_bike_trace = ng_vc_trace;

	// TRNG sets its hop, wobble, shake and fall animations on the BIKE item and asks the
	// bike's state whether one is under way - but the exe copies Lara's animation onto the
	// bike every frame and never a state, so on Windows they never show and the state is
	// stale (after one hop the next low obstacle gives none). The port plays them on Lara and
	// asks her state, as TRNG's code evidently meant: the port's ruling (log 1067b).
	// T4P_DEBUG_BIKE_REACTIONS_ON_BIKE=1: as TRNG runs.
	const bool literal = T4P_GETENV("T4P_DEBUG_BIKE_REACTIONS_ON_BIKE") != NULL;
	ITEM_INFO* state_item = literal ? bike_item : lara_item;

	// The older DLL builds widen the objects' boxes (see above); a game that is not a
	// TRNG game takes 1.3.0.7's test.
	const bool old_build = ng_script_is_trng && !is_mod_trng_version_equal_or_greater_than_target(1, 3, 0, 0);

	// The first listed moveable, then static, whose box the bike's own touches.
	int16_t hit_number = NO_ITEM;
	int32_t ox = 0, oy = 0, oz = 0;
	const int16_t* obox = NULL;
	for (int32_t i = 0; i < ng_vc_moveable_count && hit_number == NO_ITEM; i++) {
		ITEM_INFO* item = &items[ng_vc_moveables[i]];
		const int16_t* bounds = GetBestFrame(item);
		if (NGCollideItemWithBox(bike_item, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, bounds, item->pos.y_rot,
		                         old_build ? 120 : 0)) {
			hit_number = ng_vc_moveables[i];
			ox = item->pos.x_pos;
			oy = item->pos.y_pos;
			oz = item->pos.z_pos;
			obox = bounds;
		}
	}
	int32_t hit_static = -1;
	if (hit_number == NO_ITEM) {
		for (int32_t i = 0; i < ng_vc_static_count; i++) {
			MESH_INFO* mesh = &room[ng_vc_statics[i].room_number].mesh[ng_vc_statics[i].mesh_index];
			const int16_t* box = &static_objects[mesh->static_number].x_minc;
			if (NGCollideItemWithBox(bike_item, mesh->x, mesh->y, mesh->z, box, mesh->y_rot, old_build ? 20 : 0)) {
				hit_static = i;
				ox = mesh->x;
				oy = mesh->y;
				oz = mesh->z;
				obox = box;
				break;
			}
		}
	}
	if (hit_number == NO_ITEM && hit_static < 0) {
		return 0;
	}

	const int32_t old_speed = ng_vc_old_speed;
	int32_t speed = *hit_wall == 0 ? bike_item->speed : old_speed - (old_speed >> 2);
	const bool backwards = speed < 0;
	bike->velocity = (speed << 8) | 0x80;

	// TRNG's "enemy": an item whose status has its low bit set (ACTIVE; an INVISIBLE one
	// is not on the list here). Its table flags (CUST_BIKE_VS_ENEMIES): TRNG games only.
	ITEM_INFO* hit = hit_number != NO_ITEM ? &items[hit_number] : NULL;
	bool enemy = false;
	uint16_t flags = 0;
	if (hit) {
		enemy = (hit->status & 1) != 0;
		if (ng_script_is_trng) {
			NGBikeVsEnemiesFlags(hit->object_number, &flags);
		}
	}

	if (ng_bike_trace) {
		fprintf(stderr, "VEHICLE_COLL: bike gc %d at %d,%d,%d speed %d (old %d) hit %s %d at %d,%d,%d box y %d..%d, flags %#x%s, "
		        "bike state %d, lara state %d\n", (int)GlobalCounter, bike_item->pos.x_pos, bike_item->pos.y_pos, bike_item->pos.z_pos,
		        speed, old_speed, hit ? "item" : "static", hit ? hit_number : hit_static, ox, oy, oz, oy + obox[2], oy + obox[3],
		        flags, enemy ? " enemy" : "", bike_item->current_anim_state, lara_item->current_anim_state);
	}

	int32_t exploded = 0;
	if (flags & NG_HIT_BIKE_EXPLODE) {
		lara_item->mesh_bits = 0;
		lara_item->hit_points = 0;
		lara_item->flags |= IFL_INVISIBLE;
		bike_explode_reason = "CUST_BIKE_VS_ENEMIES: HIT_BIKE_EXPLODE";
		BikeExplode(bike_item);
		exploded = 1;   // TRNG carries on with the bike that is gone
	}
	if (!(flags & NG_HIT_PUSH_AWAY) && (flags & NG_HIT_EXPLODE) && old_speed > 110) {
		NGPerformTRNGAction((1 << 8) | ENEMY_EFFECTS_APPLY_ON_X_MOVEABLE_THE_E_EFFECT, (uint16_t)hit_number, 0);
	}
	if (flags & NG_HIT_HURT) {
		hit->hit_points -= (int16_t)(old_speed >> 3);
	}
	if ((flags & (NG_HIT_BIKE_EXPLODE | NG_HIT_EXPLODE)) && !(flags & NG_HIT_PUSH_AWAY)) {
		return exploded;
	}
	if (flags & NG_HIT_KILL) {
		hit->hit_points = 0;
	}

	// Low enough to jump, to shake over, or to pass under; high enough to hit Lara's head.
	const int32_t top = oy + obox[2];
	const int32_t bottom = oy + obox[3];
	int32_t dif_y = bike_item->pos.y_pos - top;
	if (!(flags & NG_HIT_PUSH_AWAY)) {
		if (speed >= 42 && dif_y < 300 && dif_y >= 60) {
			// A hop, unless one is under way (Lara in the air, state 8).
			if (state_item->current_anim_state == 8) {
				NGBikeTraceBranch("hop under way");
				return exploded;
			}
			bike_item->pos.x_rot += 0x300;
			bike_item->fallspeed -= 10;
			if (literal) NGVehicleForceAnim(bike_item, 22, 8); else NGBikeLaraForceAnim(22, 8);
			NGBikeTraceBranch("hop");
			return exploded;
		}
		if (dif_y < 60 && dif_y > 10) {
			if (state_item->current_anim_state != 11 && !backwards) {
				if (literal) NGVehicleForceAnim(bike_item, 11, 11); else NGBikeLaraForceAnim(11, 11);   // a wobble
			}
			NGBikeTraceBranch("wobble");
			return exploded;
		}
		if (dif_y <= 10) {
			NGBikeTraceBranch("level");
			return exploded;
		}
		if (dif_y < 300 && speed < 42) {
			if (state_item->current_anim_state != 11 && !backwards) {
				if (literal) NGVehicleForceAnim(bike_item, 11, 11); else NGBikeLaraForceAnim(11, 11);
			}
			NGBikeTraceBranch("wobble (slow)");
			return exploded;
		}

		// Something at the height of Lara's head, its origin within 512 of hers.
		dif_y = bike_item->pos.y_pos - bottom;
		if (dif_y >= 360 && dif_y < 576) {
			if (abs(ox - lara_item->pos.x_pos) > 512 || abs(oz - lara_item->pos.z_pos) > 512) {
				NGBikeTraceBranch("head height, too far");
				return exploded;
			}
			int32_t impact = old_speed;
			if (abs(bike_item->fallspeed) > impact) {
				impact = abs(bike_item->fallspeed);
			}
			if (dif_y < 400 && impact >= 110 && !enemy) {
				lara_item->mesh_bits = 0;
				lara_item->hit_points = 0;
				lara_item->flags |= IFL_INVISIBLE;
				bike_explode_reason = "TRNG: a head-high object at speed";
				NGBikeTraceBranch("head: the bike explodes");
				BikeExplode(bike_item);
				return 1;
			}
			if (dif_y > 560 || enemy) {
				lara_item->hit_points -= (int16_t)(old_speed >> 3);
				lara_item->hit_status = 1;
				NGBikeTraceBranch("head: hurt");
				return exploded;
			}
			// Killed in the saddle: Lara in the bike set's first animation, dying (7).
			NGBikeTraceBranch("head: killed");
			lara_item->hit_points = -1;
			if (literal) NGVehicleForceAnim(bike_item, 0, 7); else NGBikeLaraForceAnim(0, 7);
			const int32_t a = objects[T4PlusGetMotorbikeExtraSlotID()].anim_index;
			if (a >= 0 && a < num_anims) {
				lara_item->anim_number = (int16_t)a;
				lara_item->current_anim_state = 0;
				lara_item->frame_number = anims[a].frame_base;
			}
			return exploded;
		}
	}

	// The direction from the bike to the object, and the bike's heading against it.
	const int16_t orient_dir = (int16_t)(mGetAngle(bike_item->pos.x_pos, bike_item->pos.z_pos, ox, oz) + 0x4000);
	const int16_t orient_dif = (int16_t)(bike_item->pos.y_rot - orient_dir);

	// At a standstill a creature that came close is held off (not a static, a wall, a door).
	const int32_t slot = hit ? hit->object_number : -1;
	const bool no_distance = slot == -1 || (flags & NG_HIT_WALL) || (slot >= 322 && slot <= 335);
	if (old_speed == 0 && !no_distance) {
		const int32_t d = NGVehicleDistanceXZ(bike_item->pos.x_pos, bike_item->pos.z_pos, ox, oz);
		if (d < 1024) {
			TestCollision(hit, lara_item);
		}
		if (d < 512) {
			int32_t ix, iz;
			NGCircularOffset((uint16_t)(hit->pos.y_rot - 0x7fff), 512, &ix, &iz);
			hit->pos.x_pos += ix;
			hit->pos.z_pos += iz;
			return exploded;
		}
	}

	bike->extra_rotation = orient_dif >= 0 ? 200 : -200;

	if (flags & NG_HIT_PUSH_AWAY) {
		if (!enemy) {
			NGAddItemMoved(hit_number);   // its place goes into the savegame (chunk 0x8006)
		}
		int16_t new_orient = orient_dir;
		if (abs(orient_dif) > 0x1000) {
			new_orient -= bike->extra_rotation;
		}
		bool push = true;
		if (slot == ROLLINGBALL) {
			push = NGBikeVsRollingBall(hit_number, old_speed, &new_orient);
		}
		if (push) {
			NGProgressiveAction* r = NULL;
			for (int32_t i = 0; i < progressive_action_count; i++) {
				if (progressive_actions[i].type == AZ_PUSH_AWAY && progressive_actions[i].item_index == hit_number) {
					r = &progressive_actions[i];
					break;
				}
			}
			if (!r) {
				r = NGCreateProgressiveAction();
			}
			if (r) {
				const int32_t size = abs(obox[1] - obox[0]) + abs(obox[5] - obox[4]) + abs(obox[3] - obox[2]);
				const float factor = ((float)size / 3.0f) / 512.0f;
				const int32_t s = abs(old_speed);
				// TRNG's record (32 bytes): Arg1 the direction, Arg2 the speed; VetArg[0] the
				// height, short 2 the vertical speed, 3 -1, word 4 the flags, short 5 the
				// fastest fall, 6 / 7 the slowing per frame, word 8 the slot's shadow.
				r->type = AZ_PUSH_AWAY;
				r->item_index = hit_number;
				r->duration = (uint16_t)new_orient;
				r->argument1_u16 = (uint16_t)(s + (s >> 1));
				memset(r->argument2_u32, 0, sizeof(r->argument2_u32));
				r->argument2_i32[0] = hit->pos.y_pos;
				r->argument2_s16[2] = (int16_t)-(s / 2);
				r->argument2_s16[3] = -1;
				r->argument2_u16[4] = flags;
				r->argument2_s16[5] = 0;
				if (abs(orient_dif) > 0x1200) {   // a glancing blow
					r->argument1_u16 /= 2;
					r->argument2_s16[2] /= 2;
				}
				r->argument2_s16[6] = (int16_t)NGVehicleRound(4.0f * factor);
				if (r->argument2_s16[6] < 1) r->argument2_s16[6] = 1;
				r->argument2_s16[7] = (int16_t)NGVehicleRound(6.0f * factor);
				if (r->argument2_s16[7] < 1) r->argument2_s16[7] = 1;
				r->argument2_u16[8] = (uint16_t)objects[slot].shadow_size;

				const int32_t anim = NGPushAwayAnim(slot, r->argument1_u16);
				if (anim != -1 && hit->anim_number != objects[slot].anim_index + anim) {
					NGVehicleForceAnim(hit, anim, -1);
				}
				if (ng_bike_trace) {
					fprintf(stderr, "VEHICLE_COLL:   push item %d (slot %d) toward %#x at %d, up %d, slowing %d / %d, anim %d\n",
					        hit_number, slot, (uint16_t)new_orient, r->argument1_u16, r->argument2_s16[2],
					        r->argument2_s16[6], r->argument2_s16[7], anim);
				}
			}
		}
	}

	// A shake, and at speed Lara is hurt - unless she is jolting already (12) or at rest (15).
	NGBikeTraceBranch("bounce");
	if (old_speed > 42 && state_item->current_anim_state != 12 && state_item->current_anim_state != 15) {
		if (literal) NGVehicleForceAnim(bike_item, 12, 12); else NGBikeLaraForceAnim(12, 12);
		if (old_speed > 60) {
			lara_item->hit_points -= (int16_t)(old_speed >> 3);
			lara_item->hit_status = 1;
		}
	}

	// The bike's own routine saw no wall: back it off, half its speed.
	if (*hit_wall == 0) {
		int32_t ix, iz;
		NGCircularOffset((uint16_t)(orient_dir + 0x7fff), old_speed, &ix, &iz);
		bike_item->pos.x_pos += ix;
		bike_item->pos.z_pos += iz;
		speed -= speed >> 1;
		bike_item->speed = (int16_t)speed;
		bike->velocity = (speed << 8) | 0x80;
	}
	*hit_wall = 13;
	return exploded;
}

// ControllaCollEnemy (patch 0x12E): the bike's stock enemy routine passes over a creature
// the table gives more than KILL - TRNG's reactions above deal with it. TRNG games only.
bool NGBikeMayRunOver(int32_t slot) {
	if (!ng_script_is_trng) {
		return true;
	}
	uint16_t flags;
	if (!NGBikeVsEnemiesFlags(slot, &flags)) {
		return true;
	}
	return flags == 0 || flags == NG_HIT_KILL;
}

// The AZ_PUSH_AWAY tick: the pushed object slides on, slowing, turned back by walls and
// other objects; it falls and lands; at rest, an EXPLODE flag blows it up.
void NGPushAwayTick(NGProgressiveAction* r) {
	const int16_t item_number = r->item_index;
	if (item_number < 0 || item_number >= level_items) {
		r->type = AZ_NONE;
		return;
	}
	ITEM_INFO* item = &items[item_number];

	if (r->argument1_u16 == 0 && r->argument2_s16[2] == 0) {
		r->type = AZ_NONE;
		if (item->object_number >= 0 && item->object_number < NUMBER_OBJECTS) {
			objects[item->object_number].shadow_size = (int16_t)r->argument2_u16[8];
		}
		if (r->argument2_u16[4] & NG_HIT_EXPLODE) {
			if (r->argument2_s16[5] > 60) {
				NGPerformTRNGAction((1 << 8) | ENEMY_EFFECTS_APPLY_ON_X_MOVEABLE_THE_E_EFFECT, (uint16_t)item_number, 0);
			} else {
				NGPerformTRNGAction((2 << 8) | KILL_OBJECT, (uint16_t)item_number, 0);
			}
		}
		return;
	}

	if (r->argument1_u16 > 0) {
		const uint16_t old_orient = r->duration;
		int32_t ix, iz;
		r->duration = (uint16_t)NGPushFindDirection(item_number, (int16_t)r->duration, &ix, &iz, r->argument1_u16);
		if (old_orient != r->duration) {
			SoundEffect(NGCustSfx(17), &item->pos, SFX_ALWAYS);   // TS_PUSHED_ITEM_IMPACT
		}
		item->pos.x_pos += ix;
		item->pos.z_pos += iz;
		if (r->argument1_u16 <= 20) {
			r->argument1_u16 = r->argument1_u16 > 1 ? r->argument1_u16 - 1 : 0;
		} else if (r->argument2_s16[6] >= r->argument1_u16) {
			// TRNG subtracts from its unsigned word and, for an object so big that the
			// slowing passes the speed left, wraps to 65000 units a frame. Stopped instead
			// (an error of TRNG; no installed creature is that big).
			r->argument1_u16 = 0;
		} else {
			r->argument1_u16 -= r->argument2_s16[6];
		}
	}

	// Rise and fall: a rolling ball's height is its centre.
	int16_t room_number = item->room_number;
	const int16_t old_room = room_number;
	const int32_t gap_y = item->object_number == ROLLINGBALL ? -512 : 0;
	int32_t y = r->argument2_i32[0] + r->argument2_s16[2];
	FLOOR_INFO* floor = GetFloor(item->pos.x_pos, y + gap_y, item->pos.z_pos, &room_number);
	const int32_t h = GetHeight(floor, item->pos.x_pos, y + gap_y, item->pos.z_pos);
	if (h <= y - gap_y) {
		y = h + gap_y;
		if (r->argument2_s16[2] > r->argument2_s16[5]) {
			r->argument2_s16[5] = r->argument2_s16[2];
		}
		r->argument2_s16[2] = 0;
	} else {
		r->argument2_s16[2] += r->argument2_s16[7];
		if (r->argument2_s16[2] == 0 && r->argument1_u16 == 0) {
			r->argument2_s16[2] = 5;
		}
	}
	item->pos.y_pos = y;
	item->floor = y - h;   // TRNG's HeightFloor: the height above the floor
	r->argument2_i32[0] = y;
	if (room_number != old_room) {
		ItemNewRoom(item_number, room_number);
	}
}

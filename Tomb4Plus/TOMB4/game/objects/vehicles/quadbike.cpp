// The quad bike in this file is transcribed from FLEP's C patches - the source Plugin_FlexiblePatcher ships (patches.cpp, version 20),
// by ChocolateFan, LoreRaider and Krys, GPL-3.0; the patches.dll of Secrets of Cleopatra's Tomb carries the same text. (Log 1315)
//
// Lara's animations are TR3's (TRBiohazard's and TR Requiem's motorbikes have them too). Flags: 0x01 the slope moves it, 0x02 its rear
// wheels spin on the spot (SPRINT with ACTION or JUMP), 0x04 it stands and may do that, 0x40 it falls too fast to survive, 0x80 Lara has
// fallen off, dead.
//
// In a savegame its record ends with its QUADINFO (SaveVehicle / RestoreVehicle, at exe 0x459F93 / 0x45AD68, where the minecart has its
// own); nothing seats Lara again after loading.

#include "../../../tomb4/pch.h"
#include "quadbike.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>

#include "../../../specific/3dmath.h"
#include "../../../specific/file.h"
#include "../../../specific/function_stubs.h"
#include "../../../specific/input.h"
#include "../../../tomb4/tomb4plus/t4plus_objects.h"
#include "../../camera.h"
#include "../../collide.h"
#include "../../control.h"
#include "../../delstuff.h"
#include "../../draw.h"
#include "../../effect2.h"
#include "../../effects.h"
#include "../../gameflow.h"
#include "../../items.h"
#include "../../lara.h"
#include "../../lara1gun.h"
#include "../../lara_states.h"
#include "../../laraflar.h"
#include "../../objects.h"
#include "../../sound.h"
#include "../../sphere.h"
#include "../../tomb4fx.h"
#include "../../trng/trng.h"
#include "../../trng/trng_flep_patches.h"
#include "../../trng/trng_flep_triggers.h"
#include "../../trng/trng_script_parser.h"

enum QUAD_STATES {
	QS_DRIVE = 1, QS_TURNL = 2, QS_SLOW = 5, QS_BRAKE = 6, QS_BIKEDEATH = 7, QS_FALL = 8, QS_GETONR = 9, QS_GETOFFR = 10,
	QS_HITBACK = 11, QS_HITFRONT = 12, QS_HITLEFT = 13, QS_HITRIGHT = 14, QS_STOP = 15, QS_LAND = 17, QS_STOPSLOWLY = 18,
	QS_FALLDEATH = 19, QS_FALLOFF = 20, QS_TURNR = 22, QS_GETONL = 23, QS_GETOFFL = 24,
};
enum { QF_SLIPS = 1, QF_SPINS = 2, QF_MAY_SPIN = 4, QF_DEADLY_FALL = 0x40, QF_LARA_OFF = 0x80 };
// What QuadBikeGetCollisionAnim answers: the side that met something.
enum { HIT_LEFT = 11, HIT_RIGHT = 12, HIT_FRONT = 13, HIT_BACK = 14 };

static const int32_t QUAD_FRONT = 550;                     // from the middle to an axle
static const int32_t QUAD_SIDE = 260;
static const int32_t QUAD_MAX_SPEED = 0xA000;
static const int32_t MAX_QUADS = 16, MAX_QUAD_TRAPS = 16;

// ---------------------------------------------------------------------------------------------------------------------------
// The script's records
// ---------------------------------------------------------------------------------------------------------------------------

struct QUAD_BIKE {
	int16_t slot = -1, rider = -1;                         // the quad's, and the one that holds Lara's animations
	int16_t sfx_impact = -1, sfx_move = -1, sfx_idle = -1;
	int16_t trap[MAX_QUAD_TRAPS], trap_health[MAX_QUAD_TRAPS];   // a slot, and what each frame of contact with one costs her
	int16_t wheel[4] = {7, 6, 3, 4};                       // the meshes: left and right front, left and right rear; 0 = does not turn
	int16_t deadly_fallspeed = 240;                        // 19 clicks
	int16_t deadly_water_depth = 0;
	int16_t detach_frame = 58;                             // of the animation in which she falls off, dead
	QUAD_BIKE() { std::fill_n(trap, MAX_QUAD_TRAPS, (int16_t)-1); std::fill_n(trap_health, MAX_QUAD_TRAPS, (int16_t)100); }
};

struct QUAD_RECORDS {
	std::array<QUAD_BIKE, MAX_QUADS> quad;
	std::string plugin;                                    // whose records they are: the setup asks whether that plugin runs
};
static std::map<int32_t, QUAD_RECORDS> records;             // by level: a plugin's [Title] record is the title's alone

static std::array<QUAD_BIKE, MAX_QUADS> quads;              // this level's
static int8_t quad_of_slot[NUMBER_OBJECTS];                 // -1 = no quad
static struct { int32_t count; bool front[4]; } wheels[MAX_QUADS];   // in the order of their meshes, as the drawing takes the angles

static_assert(sizeof(QUADINFO) == 47, "FLEP's quad bike writes its QUADINFO, pack(1)");

static bool Trace() {
	static const bool on = T4P_GETENV("T4P_DEBUG_QUADBIKE") != nullptr;
	return on;
}

bool QuadBikeCustomize(int32_t level, const char* plugin, int32_t category, const int16_t* words, int32_t count) {
	if (!NGIsFlepPluginName(plugin) || category < 10 || category > 12)
		return false;
	if (count < 1 || words[0] == -1)
		return true;
	// The source writes at any index the script gives.
	if (words[0] < 1 || words[0] > MAX_QUADS) {
		NGLog(NG_LOG_TYPE_ERROR, "%s: Customize= category %d of level %d names quad bike %d (1 - %d) - left out", plugin, category, level, words[0], MAX_QUADS);
		return true;
	}

	QUAD_RECORDS& r = records[level];
	QUAD_BIKE& q = r.quad[words[0] - 1];
	r.plugin = plugin;

	if (category == 10) {        // CUST_FLEP_QUAD_BIKE
		int16_t* const field[] = { nullptr, &q.slot, &q.rider, &q.sfx_impact, &q.sfx_move, &q.sfx_idle };
		for (int32_t i = 1; i < count && i < 6; i++) {
			if (words[i] != -1)
				*field[i] = words[i];
		}
	} else if (category == 11) { // CUST_FLEP_QUAD_BIKE_TRAPS, up to sixteen pairs, from the first place on in every record
		for (int32_t i = 1; i < count && i <= 2 * MAX_QUAD_TRAPS; i++) {
			if (words[i] != -1)
				(i % 2 ? q.trap : q.trap_health)[(i - 1) / 2] = words[i];
		}
	} else {                     // CUST_FLEP_QUAD_BIKE_OPTIONS
		for (int32_t i = 1; i < count && i <= 4; i++) {
			if (words[i] != -1)
				q.wheel[i - 1] = words[i];
		}
		if (count > 5 && words[5] >= 0)      // v * v = 2 * 6 (gravity) * 256 * clicks
			q.deadly_fallspeed = (int16_t)phd_sqrt(3072 * words[5]);
		if (count > 6 && words[6] != -1)
			q.deadly_water_depth = (int16_t)(256 * words[6]);
		if (count > 7 && words[7] != -1)
			q.detach_frame = words[7];
	}
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Getting on
// ---------------------------------------------------------------------------------------------------------------------------

bool IsQuadBike(const ITEM_INFO* item) {
	return item->object_number >= 0 && item->object_number < NUMBER_OBJECTS && quad_of_slot[item->object_number] >= 0;
}

bool IsOnQuadBike() {
	return lara.vehicle != NO_ITEM && IsQuadBike(&items[lara.vehicle]);
}

static const QUAD_BIKE& Kind(const ITEM_INFO* item) {
	return quads[quad_of_slot[item->object_number]];
}

static void SetRiderAnim(const QUAD_BIKE& kind, int32_t animation, int16_t state) {
	lara_item->anim_number = (int16_t)(objects[kind.rider].anim_index + animation);
	lara_item->frame_number = anims[lara_item->anim_number].frame_base;
	lara_item->current_anim_state = state;
	lara_item->goal_anim_state = state;
}

static void MirrorRiderAnim(ITEM_INFO* item, const QUAD_BIKE& kind) {
	item->anim_number = lara_item->anim_number + objects[kind.slot].anim_index - objects[kind.rider].anim_index;
	item->frame_number = lara_item->frame_number + anims[item->anim_number].frame_base - anims[lara_item->anim_number].frame_base;
}

static void InitialiseQuadBike(int16_t item_number) {
	ITEM_INFO* item = &items[item_number];
	// The savegame code writes a BIKEINFO or JEEPINFO too when the author's slot is the motorbike's or the jeep's, as the exe does.
	const size_t size = std::max({ sizeof(QUADINFO), sizeof(BIKEINFO), sizeof(JEEPINFO) });
	item->data = game_malloc((int32_t)size);
	memset(item->data, 0, size);
	((QUADINFO*)item->data)->momentum_angle = item->pos.y_rot;
}

// Seen from the quad, where Lara stands: on its left?
static bool StandsLeft(const ITEM_INFO* item, const ITEM_INFO* l) {
	const int16_t ang = (int16_t)(phd_atan(item->pos.z_pos - l->pos.z_pos, item->pos.x_pos - l->pos.x_pos) - item->pos.y_rot);
	return ang > -0x1FFE && ang < 0x5FFA;
}

static bool GetOnQuadBike(int16_t item_number) {
	ITEM_INFO* item = &items[item_number];

	if (!(input & IN_ACTION) || item->flags & IFL_INVISIBLE || lara.gun_status != LG_NO_ARMS || lara_item->gravity_status)
		return false;

	const int32_t dx = lara_item->pos.x_pos - item->pos.x_pos;
	const int32_t dz = lara_item->pos.z_pos - item->pos.z_pos;

	if (abs(item->pos.y_pos - lara_item->pos.y_pos) > 256 || SQUARE(dx) + SQUARE(dz) > 170000)
		return false;

	int16_t room_number = item->room_number;
	FLOOR_INFO* floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);

	if (GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos) < -32000)
		return false;

	const uint16_t faces = (uint16_t)(lara_item->pos.y_rot - item->pos.y_rot);
	return StandsLeft(item, lara_item) ? faces > 0x1FFE && faces < 0x5FFA : faces > 0x9FF6 && faces < 0xDFF2;
}

static void QuadBikeCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	if (l->hit_points < 0 || lara.vehicle != NO_ITEM)
		return;

	if (!GetOnQuadBike(item_number)) {
		ObjectCollision(item_number, l, coll);
		return;
	}

	ITEM_INFO* item = &items[item_number];
	QUADINFO* quad = (QUADINFO*)item->data;
	lara.vehicle = item_number;

	if (lara.gun_type == WEAPON_FLARE) {
		CreateFlare(FLARE_ITEM, 0);
		undraw_flare_meshes();
		lara.flare_control_left = 0;
		lara.gun_type = WEAPON_NONE;
		lara.request_gun_type = WEAPON_NONE;
	}

	lara.gun_status = LG_HANDS_BUSY;

	if (StandsLeft(item, l))
		SetRiderAnim(Kind(item), 23, QS_GETONL);
	else
		SetRiderAnim(Kind(item), 9, QS_GETONR);

	l->pos.x_pos = item->pos.x_pos;
	l->pos.y_pos = item->pos.y_pos;
	l->pos.z_pos = item->pos.z_pos;
	l->pos.y_rot = item->pos.y_rot;
	lara.head_y_rot = 0;
	lara.head_x_rot = 0;
	lara.torso_y_rot = 0;
	lara.torso_x_rot = 0;
	lara.hit_direction = -1;
	AnimateItem(l);
	quad->Revs = 0;

	// It stands, or she could not have got on. The original lets one she left at full speed (into another level of a hub, or moved off it
	// by a trigger) go on with that speed, or with the fall that was to kill her.
	quad->Velocity = 0;
	quad->skidoo_turn = 0;
	quad->Flags &= ~(QF_DEADLY_FALL | QF_LARA_OFF);
	item->speed = 0;

	item->flags |= IFL_TRIGGERED;

	if (Trace())
		fprintf(stderr, "QUADBIKE: gc=%u Lara gets on item %d from the %s\n", (uint32_t)GlobalCounter, item_number,
		        l->current_anim_state == QS_GETONL ? "left" : "right");
}

void QuadBikeSeat(ITEM_INFO* item, ITEM_INFO* l) {
	QUADINFO* quad = (QUADINFO*)item->data;

	lara.gun_status = LG_HANDS_BUSY;
	lara.hit_direction = -1;
	SetRiderAnim(Kind(item), 18, QS_STOP);
	l->gravity_status = 0;
	MirrorRiderAnim(item, Kind(item));
	item->flags |= IFL_TRIGGERED;
	item->speed = 0;
	memset(quad, 0, sizeof(QUADINFO));
	quad->momentum_angle = item->pos.y_rot;
}

// The savegame holds all of the ride but the floor under the quad, which the first frame asks for before it is measured again. In the
// original that is the floor of the place the level's author put it.
void QuadBikeResume(ITEM_INFO* item) {
	int16_t room_number = item->room_number;
	FLOOR_INFO* floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	item->floor = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
}

// ---------------------------------------------------------------------------------------------------------------------------
// Getting off, one way or the other
// ---------------------------------------------------------------------------------------------------------------------------

static void QuadBikeExplode(ITEM_INFO* item) {
	const int16_t item_number = (int16_t)(item - items);

	if (room[item->room_number].flags & ROOM_UNDERWATER) {
		TriggerUnderwaterExplosion(item, 0);
	} else {
		TriggerExplosionSparks(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, 3, -2, 0, item->room_number);

		for (int32_t i = 0; i < 3; i++)
			TriggerExplosionSparks(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, 3, -1, 0, item->room_number);
	}

	ExplodingDeath2(item_number, -2, 0);
	KillItem(item_number);
	item->status = ITEM_DEACTIVATED;
	SoundEffect(SFX_EXPLOSION1, 0, SFX_DEFAULT);
	SoundEffect(SFX_EXPLOSION2, 0, SFX_DEFAULT);
	lara.vehicle = NO_ITEM;

	if (Trace())
		fprintf(stderr, "QUADBIKE: gc=%u item %d explodes, Lara's health %d\n", (uint32_t)GlobalCounter, item_number, (int32_t)lara_item->hit_points);
}

static void QuadBikeCheckGetOff(ITEM_INFO* item) {
	const int16_t state = lara_item->current_anim_state;

	if ((state == QS_GETOFFR || state == QS_GETOFFL) && lara_item->frame_number == anims[lara_item->anim_number].frame_end) {
		lara_item->pos.y_rot += state == QS_GETOFFL ? 0x4000 : -0x4000;
		lara_item->anim_number = LARA_ANIM_STOP;
		lara_item->frame_number = anims[LARA_ANIM_STOP].frame_base;
		lara_item->current_anim_state = AS_STOP;
		lara_item->goal_anim_state = AS_STOP;
		lara_item->pos.x_pos -= (512 * phd_sin(lara_item->pos.y_rot)) >> W2V_SHIFT;
		lara_item->pos.z_pos -= (512 * phd_cos(lara_item->pos.y_rot)) >> W2V_SHIFT;
		lara_item->pos.x_rot = 0;
		lara_item->pos.z_rot = 0;
		lara.vehicle = NO_ITEM;
		lara.gun_status = LG_NO_ARMS;
		return;
	}

	if (state == QS_FALLDEATH && lara_item->frame_number == anims[lara_item->anim_number].frame_base + Kind(item).detach_frame) {
		lara_item->pos.x_rot = 0;
		lara_item->pos.z_rot = 0;
		lara_item->speed = 0;
		((QUADINFO*)item->data)->Flags |= QF_LARA_OFF;
	}
}

static bool QuadBikeCanGetOff(const ITEM_INFO* item, bool right) {
	const int16_t angle = item->pos.y_rot + (right ? 0x4000 : -0x4000);
	const int32_t x = item->pos.x_pos + ((512 * phd_sin(angle)) >> W2V_SHIFT);
	const int32_t y = item->pos.y_pos;
	const int32_t z = item->pos.z_pos + ((512 * phd_cos(angle)) >> W2V_SHIFT);

	int16_t room_number = item->room_number;
	FLOOR_INFO* floor = GetFloor(x, y, z, &room_number);
	const int32_t h = GetHeight(floor, x, y, z);
	const int32_t c = GetCeiling(floor, x, y, z);

	return height_type != BIG_SLOPE && height_type != DIAGONAL && h != NO_HEIGHT && abs(h - y) <= 512 && c - y <= -762 && h - c >= 762;
}

// ---------------------------------------------------------------------------------------------------------------------------
// The ride
// ---------------------------------------------------------------------------------------------------------------------------

// The point `ahead` of the quad's middle and `right` of it, and the floor there; NO_HEIGHT where the ceiling is too low for it.
static int32_t QuadBikeTestHeight(const ITEM_INFO* item, int32_t ahead, int32_t right, PHD_VECTOR* pos) {
	const int32_t s = phd_sin(item->pos.y_rot);
	const int32_t c = phd_cos(item->pos.y_rot);
	pos->x = item->pos.x_pos + ((right * c + ahead * s) >> W2V_SHIFT);
	pos->y = item->pos.y_pos + ((right * phd_sin(item->pos.z_rot)) >> W2V_SHIFT) - ((ahead * phd_sin(item->pos.x_rot)) >> W2V_SHIFT);
	pos->z = item->pos.z_pos + ((ahead * c - right * s) >> W2V_SHIFT);

	int16_t room_number = item->room_number;
	FLOOR_INFO* floor = GetFloor(pos->x, pos->y, pos->z, &room_number);
	const int32_t ceiling = GetCeiling(floor, pos->x, pos->y, pos->z);

	if (ceiling == NO_HEIGHT || pos->y - 762 < ceiling)
		return NO_HEIGHT;

	return GetHeight(floor, pos->x, pos->y, pos->z);
}

static void TriggerQuadExhaust(int32_t x, int32_t y, int32_t z, int16_t angle, int32_t speed, bool moving) {
	SPARKS* sptr = &spark[GetFreeSpark()];

	sptr->On = 1;
	sptr->sR = 0;
	sptr->sG = 0;
	sptr->sB = 0;
	sptr->dR = moving ? (uint8_t)((96 * speed) >> 5) : 96;
	sptr->dG = sptr->dR;
	sptr->dB = moving ? (uint8_t)((128 * speed) >> 5) : 128;
	sptr->ColFadeSpeed = 4;
	sptr->FadeToBlack = 4;
	sptr->Life = (uint8_t)((GetRandomControl() & 3) - (speed >> 12) + 20);

	if (sptr->Life < 9)
		sptr->Life = 9;

	sptr->sLife = sptr->Life;
	sptr->TransType = 2;
	sptr->extras = 0;
	sptr->Dynamic = -1;
	sptr->x = (GetRandomControl() & 0xF) + x - 8;
	sptr->y = (GetRandomControl() & 0xF) + y - 8;
	sptr->z = (GetRandomControl() & 0xF) + z - 8;
	sptr->Xvel = (int16_t)((GetRandomControl() & 0xFF) + ((speed * phd_sin(angle)) >> 16) - 128);
	sptr->Yvel = -8 - (GetRandomControl() & 7);
	sptr->Zvel = (int16_t)((GetRandomControl() & 0xFF) + ((speed * phd_cos(angle)) >> 16) - 128);
	sptr->Friction = 4;
	sptr->Flags = SF_DEF | SF_SCALE;

	if (GetRandomControl() & 1) {
		sptr->Flags |= SF_ROTATE;
		sptr->RotAng = GetRandomControl() & 0xFFF;

		if (GetRandomControl() & 1)
			sptr->RotAdd = -24 - (GetRandomControl() & 7);
		else
			sptr->RotAdd = (GetRandomControl() & 7) + 24;
	}

	sptr->Scalar = 2;
	sptr->Def = (uint8_t)objects[T4PlusGetDefaultSpritesSlotID()].mesh_index;
	sptr->Gravity = -4 - (GetRandomControl() & 3);
	sptr->MaxYvel = -8 - (GetRandomControl() & 7);
	sptr->dSize = (uint8_t)((GetRandomControl() & 7) + (speed >> 7) + 32);
	sptr->sSize = sptr->dSize >> 1;
	sptr->Size = sptr->dSize >> 1;
}

// `pos` is where the quad had got to before what stood in its way pushed it back; it is left as the way it was pushed.
static int32_t QuadBikeGetCollisionAnim(const ITEM_INFO* item, PHD_VECTOR* pos) {
	pos->x = item->pos.x_pos - pos->x;
	pos->z = item->pos.z_pos - pos->z;

	if (!pos->x && !pos->z)
		return 0;

	const int32_t s = phd_sin(item->pos.y_rot);
	const int32_t c = phd_cos(item->pos.y_rot);
	const int32_t ahead = (pos->x * s + pos->z * c) >> W2V_SHIFT;
	const int32_t right = (pos->x * c - pos->z * s) >> W2V_SHIFT;

	if (abs(ahead) > abs(right))
		return ahead > 0 ? HIT_BACK : HIT_FRONT;

	return right > 0 ? HIT_LEFT : HIT_RIGHT;
}

static int32_t QuadBikeDoDynamics(int32_t height, int32_t fallspeed, int32_t* ypos) {
	if (height <= *ypos) {
		int32_t bounce = (height - *ypos) << 2;

		if (bounce < -80)
			bounce = -80;

		fallspeed += (bounce - fallspeed) >> 3;

		if (*ypos > height)
			*ypos = height;
	} else {
		*ypos += fallspeed;

		if (*ypos <= height - 80) {
			fallspeed += 6;
		} else {
			*ypos = height;
			fallspeed = 0;
		}
	}

	return fallspeed;
}

static int32_t QuadBikeDoShift(ITEM_INFO* item, const PHD_VECTOR* newPos, const PHD_VECTOR* oldPos) {
	const int32_t nX = newPos->x >> WALL_SHIFT, nZ = newPos->z >> WALL_SHIFT;
	const int32_t oX = oldPos->x >> WALL_SHIFT, oZ = oldPos->z >> WALL_SHIFT;
	const int32_t sX = newPos->x & (BLOCK_SIZE - 1), sZ = newPos->z & (BLOCK_SIZE - 1);

	if (nX == oX) {
		if (nZ == oZ) {
			// newPos may be the quad's own place
			const int32_t dx = oldPos->x - newPos->x, dz = oldPos->z - newPos->z;
			item->pos.z_pos += dz;
			item->pos.x_pos += dx;
			return 0;
		}

		if (nZ <= oZ) {
			item->pos.z_pos += BLOCK_SIZE - sZ;
			return item->pos.x_pos - newPos->x;
		}

		item->pos.z_pos -= 1 + sZ;
		return newPos->x - item->pos.x_pos;
	}

	if (nZ == oZ) {
		if (nX <= oX) {
			item->pos.x_pos += BLOCK_SIZE - sX;
			return newPos->z - item->pos.z_pos;
		}

		item->pos.x_pos -= 1 + sX;
		return item->pos.z_pos - newPos->z;
	}

	int32_t x = 0, z = 0;
	int16_t room_number = item->room_number;
	FLOOR_INFO* floor = GetFloor(oldPos->x, newPos->y, newPos->z, &room_number);

	if (GetHeight(floor, oldPos->x, newPos->y, newPos->z) < oldPos->y - 256)
		z = newPos->z > oldPos->z ? -1 - sZ : BLOCK_SIZE - sZ;

	room_number = item->room_number;
	floor = GetFloor(newPos->x, newPos->y, oldPos->z, &room_number);

	if (GetHeight(floor, newPos->x, newPos->y, oldPos->z) < oldPos->y - 256)
		x = newPos->x > oldPos->x ? -1 - sX : BLOCK_SIZE - sX;

	if (x && z) {
		item->pos.x_pos += x;
		item->pos.z_pos += z;
		return 0;
	}

	if (z) {
		item->pos.z_pos += z;
		return z > 0 ? item->pos.x_pos - newPos->x : newPos->x - item->pos.x_pos;
	}

	if (x) {
		item->pos.x_pos += x;
		return x > 0 ? newPos->z - item->pos.z_pos : item->pos.z_pos - newPos->z;
	}

	const int32_t dx = oldPos->x - newPos->x, dz = oldPos->z - newPos->z;
	item->pos.x_pos += dx;
	item->pos.z_pos += dz;
	return 0;
}

// It runs over every creature; the slots of a "traps" record hurt Lara.
static void QuadBikeBaddieCollision(ITEM_INFO* quad) {
	const QUAD_BIKE& kind = Kind(quad);
	int16_t roomies[32];
	int32_t room_count = 0;
	roomies[room_count++] = quad->room_number;

	if (const int16_t* door = room[quad->room_number].door) {
		for (int32_t i = *door++; i > 0 && room_count < 32; i--, door += 16) {
			if (std::find(roomies, roomies + room_count, *door) == roomies + room_count)
				roomies[room_count++] = *door;
		}
	}

	for (int32_t i = 0; i < room_count; i++) {
		for (int16_t item_number = room[roomies[i]].item_number; item_number != NO_ITEM; item_number = items[item_number].next_item) {
			ITEM_INFO* item = &items[item_number];

			if (!item->collidable || item->status == ITEM_INVISIBLE || item == lara_item || item == quad)
				continue;

			const OBJECT_INFO* obj = &objects[item->object_number];
			const int32_t trap = (int32_t)(std::find(kind.trap, kind.trap + MAX_QUAD_TRAPS, item->object_number) - kind.trap);

			if (!obj->collision || (!obj->intelligent && trap == MAX_QUAD_TRAPS))
				continue;

			const int32_t dx = quad->pos.x_pos - item->pos.x_pos;
			const int32_t dy = quad->pos.y_pos - item->pos.y_pos;
			const int32_t dz = quad->pos.z_pos - item->pos.z_pos;

			if (dx <= -2048 || dx >= 2048 || dz <= -2048 || dz >= 2048 || dy <= -2048 || dy >= 2048 || !TestBoundsCollide(item, quad, 500))
				continue;

			if (trap < MAX_QUAD_TRAPS) {
				lara_item->hit_status = 1;
				lara_item->hit_points -= kind.trap_health[trap];
				continue;
			}

			DoLotsOfBlood(item->pos.x_pos, quad->pos.y_pos - 256, item->pos.z_pos, quad->speed, quad->pos.y_rot, item->room_number, 3);
			item->hit_points = 0;
		}
	}
}

// Moves the quad and answers which side of it met a wall (HIT_...), 0 for none.
static int32_t QuadBikeDynamics(ITEM_INFO* item) {
	// Five points along each side, front to back; the corners' pushes turn the quad.
	static const struct { int32_t ahead, right; bool corner; } point[10] = {
		{ QUAD_FRONT, -QUAD_SIDE, true }, { QUAD_FRONT / 2, -QUAD_SIDE, false }, { 0, -QUAD_SIDE, false }, { -QUAD_FRONT / 2, -QUAD_SIDE, false }, { -QUAD_FRONT, -QUAD_SIDE, true },
		{ QUAD_FRONT, QUAD_SIDE, true }, { QUAD_FRONT / 2, QUAD_SIDE, false }, { 0, QUAD_SIDE, false }, { -QUAD_FRONT / 2, QUAD_SIDE, false }, { -QUAD_FRONT, QUAD_SIDE, true } };
	QUADINFO* quad = (QUADINFO*)item->data;
	const PHD_VECTOR oldPos = { item->pos.x_pos, item->pos.y_pos, item->pos.z_pos };
	PHD_VECTOR before[10], now;

	quad->Flags &= ~QF_SLIPS;

	for (int32_t i = 0; i < 10; i++) {
		const int32_t h = QuadBikeTestHeight(item, point[i].ahead, point[i].right, &before[i]);

		if (before[i].y > h)
			before[i].y = h;
	}

	if (item->pos.y_pos <= item->floor - 256) {
		item->pos.y_rot += (int16_t)(quad->extra_rotation + quad->skidoo_turn);
	} else {
		if (quad->skidoo_turn < -364)
			quad->skidoo_turn += 364;
		else if (quad->skidoo_turn > 364)
			quad->skidoo_turn -= 364;
		else
			quad->skidoo_turn = 0;

		item->pos.y_rot += (int16_t)(quad->extra_rotation + quad->skidoo_turn);

		int16_t vel = (int16_t)(546 - (quad->Velocity >> 8));
		const int16_t ang = item->pos.y_rot - quad->momentum_angle;

		if (!(input & IN_ACTION) && quad->Velocity > 0)
			vel += vel >> 2;

		if (ang < -27300)
			quad->momentum_angle = item->pos.y_rot + 27300;
		else if (ang < -273)
			quad->momentum_angle -= vel;
		else if (ang > 27300)
			quad->momentum_angle = item->pos.y_rot - 27300;
		else if (ang > 273)
			quad->momentum_angle += vel;
		else
			quad->momentum_angle = item->pos.y_rot;
	}

	int16_t room_number = item->room_number;
	FLOOR_INFO* floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	int32_t h = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
	int32_t speed = item->pos.y_pos < h ? item->speed : (item->speed * phd_cos(item->pos.x_rot)) >> W2V_SHIFT;

	item->pos.x_pos += (speed * phd_sin(quad->momentum_angle)) >> W2V_SHIFT;
	item->pos.z_pos += (speed * phd_cos(quad->momentum_angle)) >> W2V_SHIFT;

	int32_t slip = (100 * phd_sin(item->pos.x_rot)) >> W2V_SHIFT;

	if (abs(slip) > 50) {
		quad->Flags |= QF_SLIPS;
		slip += slip > 0 ? -10 : 10;
		item->pos.x_pos -= (slip * phd_sin(item->pos.y_rot)) >> W2V_SHIFT;
		item->pos.z_pos -= (slip * phd_cos(item->pos.y_rot)) >> W2V_SHIFT;
	}

	slip = (50 * phd_sin(item->pos.z_rot)) >> W2V_SHIFT;

	if (abs(slip) > 25) {
		quad->Flags |= QF_SLIPS;
		item->pos.x_pos += (slip * phd_cos(item->pos.y_rot)) >> W2V_SHIFT;
		item->pos.z_pos -= (slip * phd_sin(item->pos.y_rot)) >> W2V_SHIFT;
	}

	PHD_VECTOR newPos = { item->pos.x_pos, 0, item->pos.z_pos };

	if (!(item->flags & IFL_INVISIBLE))
		QuadBikeBaddieCollision(item);

	int16_t shift = 0;

	for (int32_t i = 0; i < 10; i++) {
		if (QuadBikeTestHeight(item, point[i].ahead, point[i].right, &now) >= before[i].y - 256)
			continue;

		const int16_t turn = (int16_t)QuadBikeDoShift(item, &now, &before[i]);

		if (point[i].corner && ((turn > 0 && shift >= 0) || (turn < 0 && shift <= 0)))
			shift += turn;
	}

	room_number = item->room_number;
	floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	h = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

	if (h < item->pos.y_pos - 256) {
		const PHD_VECTOR here = { item->pos.x_pos, item->pos.y_pos, item->pos.z_pos };
		QuadBikeDoShift(item, &here, &oldPos);
	}

	quad->extra_rotation = shift;
	const int32_t hit = QuadBikeGetCollisionAnim(item, &newPos);

	if (hit) {
		// what is left of its speed along the way it was going
		speed = ((item->pos.x_pos - oldPos.x) * phd_sin(quad->momentum_angle) + (item->pos.z_pos - oldPos.z) * phd_cos(quad->momentum_angle)) >> W2V_SHIFT;
		speed <<= 8;

		if (quad->Velocity == QUAD_MAX_SPEED && speed < QUAD_MAX_SPEED - 10) {
			lara_item->hit_points -= (int16_t)((QUAD_MAX_SPEED - speed) >> 7);
			lara_item->hit_status = 1;
		}

		if (quad->Velocity > 0 && speed < quad->Velocity)
			quad->Velocity = speed < 0 ? 0 : speed;
		else if (quad->Velocity < 0 && speed > quad->Velocity)
			quad->Velocity = speed > 0 ? 0 : speed;

		if (quad->Velocity < -0x3000)
			quad->Velocity = -0x3000;
	}

	return hit;
}

static void AnimateQuadBike(ITEM_INFO* item, int32_t hit, bool killed) {
	const QUAD_BIKE& kind = Kind(item);
	QUADINFO* quad = (QUADINFO*)item->data;
	const int16_t state = lara_item->current_anim_state;
	const bool rolls = (quad->Velocity & 0xFFFFFF00) != 0;

	if (item->pos.y_pos != item->floor && state != QS_FALL && state != QS_LAND && state != QS_FALLOFF && !killed) {
		SetRiderAnim(kind, quad->Velocity < 0 ? 6 : 25, QS_FALL);
	} else if (hit && state != QS_HITFRONT && state != QS_HITBACK && state != QS_HITLEFT && state != QS_HITRIGHT && state != QS_FALLOFF &&
	           quad->Velocity > 0x3555 && !killed) {
		if (hit == HIT_FRONT)
			SetRiderAnim(kind, 12, QS_HITFRONT);
		else if (hit == HIT_BACK)
			SetRiderAnim(kind, 11, QS_HITBACK);
		else if (hit == HIT_LEFT)
			SetRiderAnim(kind, 14, QS_HITLEFT);
		else
			SetRiderAnim(kind, 13, QS_HITRIGHT);

		if (kind.sfx_impact != -1)
			SoundEffect(kind.sfx_impact, &item->pos, SFX_DEFAULT);
	} else {
		switch (state) {
		case QS_DRIVE:
			if (killed) {
				lara_item->goal_anim_state = quad->Velocity <= 0x5000 ? QS_BIKEDEATH : QS_FALLDEATH;
			} else if (!rolls && !(input & (IN_JUMP | IN_ACTION))) {
				lara_item->goal_anim_state = QS_STOP;
			} else if (input & IN_LEFT && !(quad->Flags & QF_SPINS)) {
				lara_item->goal_anim_state = QS_TURNL;
			} else if (input & IN_RIGHT && !(quad->Flags & QF_SPINS)) {
				lara_item->goal_anim_state = QS_TURNR;
			} else if (input & IN_JUMP) {
				lara_item->goal_anim_state = quad->Velocity <= 0x6AAA ? QS_SLOW : QS_BRAKE;
			}
			break;

		case QS_TURNL:
			if (!rolls)
				lara_item->goal_anim_state = QS_STOP;
			else if (input & IN_RIGHT)
				SetRiderAnim(kind, 20, QS_TURNR);
			else if (!(input & IN_LEFT))
				lara_item->goal_anim_state = QS_DRIVE;
			break;

		case QS_TURNR:
			if (!rolls)
				lara_item->goal_anim_state = QS_STOP;
			else if (input & IN_LEFT)
				SetRiderAnim(kind, 3, QS_TURNL);
			else if (!(input & IN_RIGHT))
				lara_item->goal_anim_state = QS_DRIVE;
			break;

		case QS_SLOW:
		case QS_BRAKE:
		case QS_STOPSLOWLY:
			if (!rolls)
				lara_item->goal_anim_state = QS_STOP;
			else if (input & IN_LEFT)
				lara_item->goal_anim_state = QS_TURNL;
			else if (input & IN_RIGHT)
				lara_item->goal_anim_state = QS_TURNR;
			break;

		case QS_FALL:
			if (item->pos.y_pos == item->floor)
				lara_item->goal_anim_state = QS_LAND;
			break;

		case QS_HITBACK:
		case QS_HITFRONT:
		case QS_HITLEFT:
		case QS_HITRIGHT:
			if (input & (IN_JUMP | IN_ACTION))
				lara_item->goal_anim_state = QS_DRIVE;
			break;

		case QS_STOP:
			if (killed) {
				lara_item->goal_anim_state = QS_BIKEDEATH;
			} else if (input & IN_ROLL && !quad->Velocity && !(quad->Flags & QF_SLIPS)) {
				if (input & IN_RIGHT && QuadBikeCanGetOff(item, true))
					lara_item->goal_anim_state = QS_GETOFFR;
				else if (input & IN_LEFT && QuadBikeCanGetOff(item, false))
					lara_item->goal_anim_state = QS_GETOFFL;
			} else if (input & (IN_JUMP | IN_ACTION)) {
				lara_item->goal_anim_state = QS_DRIVE;
			}
			break;
		}
	}

	if (item->fallspeed > kind.deadly_fallspeed)
		quad->Flags |= QF_DEADLY_FALL;
}

static void Steer(QUADINFO* quad, bool left, int32_t step, int32_t most) {
	quad->skidoo_turn = left ? std::max(quad->skidoo_turn - step, -most) : std::min(quad->skidoo_turn + step, most);
}

static int32_t QuadBikeUserControl(ITEM_INFO* item, int32_t height) {
	QUADINFO* quad = (QUADINFO*)item->data;

	if (quad->Velocity)
		quad->Flags &= ~QF_MAY_SPIN;
	else if (!(input & IN_SPRINT))
		quad->Flags |= QF_MAY_SPIN;

	if (!(input & IN_SPRINT))
		quad->Flags &= ~QF_SPINS;

	if (!(quad->Flags & QF_SPINS)) {
		if (quad->Revs > 16) {
			quad->Velocity += quad->Revs >> 4;
			quad->Revs -= quad->Revs >> 3;
		} else {
			quad->Revs = 0;
		}
	}

	if (item->pos.y_pos < height - 256) {
		if (quad->EngineRevs < QUAD_MAX_SPEED)
			quad->EngineRevs += (QUAD_MAX_SPEED - quad->EngineRevs) >> 3;

		return quad->EngineRevs;
	}

	if (!quad->Velocity && input & IN_LOOK) {
		camera.type = LOOK_CAMERA;

		if (input & IN_FORWARD) {
			input -= IN_FORWARD;

			if (lara.head_x_rot > -6370)
				lara.head_x_rot -= 364;
		} else if (input & IN_BACK) {
			input -= IN_BACK;

			if (lara.head_x_rot < 5460)
				lara.head_x_rot += 364;
		}
	}

	if (quad->Velocity && input & (IN_LEFT | IN_RIGHT)) {
		// Backwards the wheel works the other way round, and RIGHT is asked first.
		const bool left = quad->Velocity > 0 ? (input & IN_LEFT) != 0 : (input & IN_RIGHT) != 0;

		if (input & IN_SPRINT && !(quad->Flags & QF_SPINS) && (quad->Velocity > 0x3000 || quad->Velocity < -0x2800))
			Steer(quad, left, 500, 0x5B0);
		else
			Steer(quad, left, 455, 910);
	}

	const bool spins = input & IN_SPRINT && quad->Flags & (QF_SPINS | QF_MAY_SPIN);

	if (input & IN_JUMP) {
		if (spins) {
			quad->Flags |= QF_SPINS;
			quad->Revs = std::max(quad->Revs - 512, -0x3000);
		} else if (quad->Velocity > 0) {
			quad->Velocity -= 640;
		} else if (quad->Velocity > -0x3000) {
			quad->Velocity -= 768;
		}
	} else if (input & IN_ACTION) {
		if (spins) {
			quad->Flags |= QF_SPINS;
			quad->Revs = std::min(quad->Revs + 512, QUAD_MAX_SPEED);
		} else if (quad->Velocity >= QUAD_MAX_SPEED) {
			quad->Velocity = QUAD_MAX_SPEED;
		} else if (quad->Velocity < 0x4000) {
			quad->Velocity += ((0x4800 - quad->Velocity) >> 3) + 8;
		} else if (quad->Velocity < 0x7000) {
			quad->Velocity += ((0x7800 - quad->Velocity) >> 4) + 4;
		} else {
			quad->Velocity += ((QUAD_MAX_SPEED - quad->Velocity) >> 3) + 2;
		}
	} else if (quad->Velocity > 256) {
		quad->Velocity -= 256;
	} else if (quad->Velocity < -256) {
		quad->Velocity += 256;
	} else {
		quad->Velocity = 0;
	}

	if (quad->Flags & QF_SPINS && quad->Revs && !(input & (IN_JUMP | IN_ACTION)))
		quad->Revs = quad->Revs > 8 ? quad->Revs - (quad->Revs >> 3) : 0;

	item->speed = (int16_t)(quad->Velocity >> 8);

	if (quad->EngineRevs > 0x7000)
		quad->EngineRevs = -0x2000;

	int32_t revs = abs(quad->Revs);

	if (quad->Velocity < 0)
		revs += abs(quad->Velocity >> 1);
	else if (quad->Velocity < 0x7000)
		revs += 0x8800 * quad->Velocity / 0x7000 - 0x2000;
	else if (quad->Velocity <= QUAD_MAX_SPEED)
		revs += 0x9800 * (quad->Velocity - 0x7000) / 0x3000 - 0x2800;

	quad->EngineRevs += (revs - quad->EngineRevs) >> 3;
	return quad->EngineRevs;
}

static void QuadBikeExhaust(ITEM_INFO* item) {
	QUADINFO* quad = (QUADINFO*)item->data;

	for (int32_t i = 0; i < 2; i++) {
		PHD_VECTOR pos = { i ? 56 : -56, -32, -380 };
		const int16_t angle = item->pos.y_rot + (int16_t)(i ? 0x7000 : 0x9000);
		GetJointAbsPosition(item, &pos, 0);

		if (item->speed > 32) {
			if (item->speed < 64)
				TriggerQuadExhaust(pos.x, pos.y, pos.z, angle, 64 - item->speed, true);
			continue;
		}

		int32_t speed;

		if (quad->track_mesh < 16) {         // the engine starts
			speed = GetRandomControl() & 7;
			speed = (speed + (GetRandomControl() & 0x10) + 2 * quad->track_mesh) << 7;
			quad->track_mesh++;
		} else if (quad->Flags & QF_SPINS) {
			speed = (abs(quad->Revs) >> 2) + ((GetRandomControl() & 7) << 7);
		} else if (GetRandomControl() & 3) {
			speed = 0;
		} else {
			speed = GetRandomControl() & 0xF;
			speed = (speed + (GetRandomControl() & 0x10)) << 7;
		}

		TriggerQuadExhaust(pos.x, pos.y, pos.z, angle, speed, false);
	}
}

bool QuadBikeControl() {
	const int16_t item_number = lara.vehicle;
	ITEM_INFO* item = &items[item_number];
	QUADINFO* quad = (QUADINFO*)item->data;
	const QUAD_BIKE& kind = Kind(item);
	const auto gets_on_or_off = [] {
		const int16_t state = lara_item->current_anim_state;
		return state == QS_GETONR || state == QS_GETONL || state == QS_GETOFFR || state == QS_GETOFFL;
	};

	int32_t hit = QuadBikeDynamics(item);
	PHD_VECTOR flPos, frPos;
	const int32_t front_left = QuadBikeTestHeight(item, QUAD_FRONT, -QUAD_SIDE, &flPos);
	const int32_t front_right = QuadBikeTestHeight(item, QUAD_FRONT, QUAD_SIDE, &frPos);

	int16_t room_number = item->room_number;
	FLOOR_INFO* floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	int32_t h = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
	TestTriggers(trigger_index, 1, 0);
	TestTriggers(trigger_index, 0, 0);

	const bool killed = lara_item->hit_points <= 0;

	if (killed)
		input &= ~(IN_FORWARD | IN_BACK | IN_LEFT | IN_RIGHT | IN_ACTION | IN_JUMP | IN_SPRINT);

	const bool driving = !(quad->Flags & QF_DEADLY_FALL) && !gets_on_or_off();
	int32_t pitch = 0;

	if (driving)
		pitch = QuadBikeUserControl(item, h);
	else
		hit = 0;

	if (quad->Velocity || quad->Revs) {
		quad->pitch = std::clamp(pitch, -0x8000, QUAD_MAX_SPEED);

		if (kind.sfx_move != -1)
			SoundEffect(kind.sfx_move, &item->pos, (quad->pitch << 8) + 0x1000000 + SFX_SETPITCH);
	} else {
		if (driving && kind.sfx_idle != -1)
			SoundEffect(kind.sfx_idle, &item->pos, SFX_DEFAULT);

		quad->pitch = 0;
	}

	item->floor = h;

	const int16_t turn = (int16_t)(quad->Velocity >> 2);
	quad->FrontRot -= turn;
	quad->RearRot -= (int16_t)(turn + (quad->Revs >> 3));

	const auto& w = wheels[quad_of_slot[item->object_number]];
	for (int32_t i = 0; i < w.count; i++)
		quad->joint_rotation[i] = w.front[i] ? quad->FrontRot : quad->RearRot;

	quad->left_fallspeed = QuadBikeDoDynamics(front_left, quad->left_fallspeed, &flPos.y);
	quad->right_fallspeed = QuadBikeDoDynamics(front_right, quad->right_fallspeed, &frPos.y);
	item->fallspeed = (int16_t)QuadBikeDoDynamics(h, item->fallspeed, &item->pos.y_pos);

	h = (flPos.y + frPos.y) >> 1;
	const int16_t xrot = (int16_t)phd_atan(QUAD_FRONT, item->pos.y_pos - h);
	const int16_t zrot = (int16_t)phd_atan(QUAD_SIDE, h - flPos.y);
	item->pos.x_rot += (xrot - item->pos.x_rot) >> 1;
	item->pos.z_rot += (zrot - item->pos.z_rot) >> 1;

	if (room_number != item->room_number) {
		ItemNewRoom(item_number, room_number);

		if (!(quad->Flags & QF_LARA_OFF))
			ItemNewRoom(lara.item_number, room_number);
	}

	if (!(quad->Flags & QF_LARA_OFF))
		lara_item->pos = item->pos;

	AnimateQuadBike(item, hit, killed);

	const int32_t wh = GetWaterHeight(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number);

	if (wh != NO_HEIGHT && item->pos.y_pos - wh > kind.deadly_water_depth) {
		if (!(quad->Flags & QF_LARA_OFF)) {
			lara_item->anim_number = LARA_ANIM_FALLDOWN;
			lara_item->frame_number = anims[LARA_ANIM_FALLDOWN].frame_base;
			lara_item->current_anim_state = AS_FORWARDJUMP;
			lara_item->goal_anim_state = AS_FORWARDJUMP;
			lara_item->gravity_status = 1;
			lara_item->fallspeed = 1;
			lara_item->speed = 0;
			lara_item->pos.x_rot = 0;
			lara_item->pos.z_rot = 0;
			lara_item->hit_points = 0;
		}

		QuadBikeExplode(item);
		return false;
	}

	// A script gave Lara an animation that is none of the quad's: as on the other vehicles she keeps it, off the quad (log 762).
	if (!T4PlusRiderAnimMirrors(kind.slot, kind.rider)) {
		Log(1, "QuadBikeControl: Lara's animation %d is not one of the quad's rider set (from %d) - a script moved her off it; dismounting",
		    (int32_t)lara_item->anim_number, (int32_t)objects[kind.rider].anim_index);
		NGLaraAnimWatchReport("QuadBikeControl guard");
		quad->Velocity = 0;
		item->speed = 0;
		lara.vehicle = NO_ITEM;
		lara.gun_status = LG_NO_ARMS;
		return false;
	}

	AnimateItem(lara_item);

	if (T4PlusRiderAnimMirrors(kind.slot, kind.rider))
		MirrorRiderAnim(item, kind);

	if (!(quad->Flags & QF_LARA_OFF))
		camera.target_elevation = -5460;

	if (quad->Flags & QF_DEADLY_FALL && item->pos.y_pos == item->floor) {
		if (!(quad->Flags & QF_LARA_OFF)) {
			ExplodingDeath2(lara.item_number, -1, 0);
			lara_item->hit_points = 0;
			lara_item->flags |= IFL_INVISIBLE;
		}

		QuadBikeExplode(item);
		return false;
	}

	if (gets_on_or_off())
		quad->track_mesh = 0;
	else
		QuadBikeExhaust(item);

	if (Trace())
		fprintf(stderr, "QUADBIKE: gc=%u item=%d pos=(%d,%d,%d) room=%d rot=(%d,%d,%d) floor=%d fall=%d Velocity=%d Revs=%d engine=%d turn=%d way=%d flags=%#x hit=%d state=%d anim=%d frame=%d hp=%d wheels=(%d,%d,%d,%d)\n",
		        (uint32_t)GlobalCounter, item_number, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, (int32_t)item->room_number, (int32_t)item->pos.x_rot,
		        (int32_t)item->pos.y_rot, (int32_t)item->pos.z_rot, item->floor, (int32_t)item->fallspeed, (int32_t)quad->Velocity, (int32_t)quad->Revs,
		        (int32_t)quad->EngineRevs, (int32_t)quad->skidoo_turn, (int32_t)quad->momentum_angle, (uint32_t)quad->Flags, hit,
		        (int32_t)lara_item->current_anim_state, (int32_t)(lara_item->anim_number - objects[kind.rider].anim_index),
		        (int32_t)(lara_item->frame_number - anims[lara_item->anim_number].frame_base), (int32_t)lara_item->hit_points,
		        (int32_t)quad->joint_rotation[0], (int32_t)quad->joint_rotation[1], (int32_t)quad->joint_rotation[2], (int32_t)quad->joint_rotation[3]);

	QuadBikeCheckGetOff(item);
	return true;
}

void QuadBikeStopLoopingSounds() {
	if (!IsOnQuadBike())
		return;

	const QUAD_BIKE& kind = Kind(&items[lara.vehicle]);

	if (kind.sfx_move != -1)
		StopSoundEffect(kind.sfx_move);
	if (kind.sfx_idle != -1)
		StopSoundEffect(kind.sfx_idle);
}

// ---------------------------------------------------------------------------------------------------------------------------

void QuadBikeSetup() {
	std::fill_n(quad_of_slot, NUMBER_OBJECTS, (int8_t)-1);

	const auto found = records.find(gfCurrentLevel);
	if (found == records.end() || !NGFlepReadsCustomize(found->second.plugin.c_str(), 10))
		return;

	quads = found->second.quad;

	for (int32_t i = 0; i < MAX_QUADS; i++) {
		const QUAD_BIKE& kind = quads[i];

		if (kind.slot == -1 || kind.rider == -1)
			continue;

		// The original takes any slot.
		if (kind.slot < 0 || kind.slot >= NUMBER_OBJECTS || kind.rider < 0 || kind.rider >= NUMBER_OBJECTS || !objects[kind.slot].loaded ||
		        !objects[kind.rider].loaded) {
			NGLog(NG_LOG_TYPE_ERROR, "%s: quad bike %d of level %d has slot %d and Lara's animations in slot %d, which the level does not have - left out",
			      found->second.plugin.c_str(), i + 1, (int32_t)gfCurrentLevel, kind.slot, kind.rider);
			continue;
		}

		if (quad_of_slot[kind.slot] != -1)      // the first record of a slot counts
			continue;

		quad_of_slot[kind.slot] = (int8_t)i;

		OBJECT_INFO* obj = &objects[kind.slot];
		obj->initialise = InitialiseQuadBike;
		obj->collision = QuadBikeCollision;
		obj->control = nullptr;
		obj->draw_routine = DrawAnimatingItem;
		obj->using_drawanimating_item = 1;
		obj->save_position = 1;
		obj->save_hitpoints = 0;
		obj->save_flags = 1;
		obj->save_anim = 1;

		// The drawing takes one angle for each turning mesh, in the order of the meshes. The original sorts the wheels of an "options"
		// record the other way round, so the front ones spin on the spot instead of the rear ones, and counts a mesh named twice (one
		// axle) twice.
		wheels[i].count = 0;
		for (int32_t mesh = 1; mesh < obj->nmeshes; mesh++) {
			const int16_t* wheel = std::find(kind.wheel, kind.wheel + 4, mesh);

			if (wheel != kind.wheel + 4) {
				wheels[i].front[wheels[i].count++] = wheel < kind.wheel + 2;
				bones[obj->bone_index + 4 * (mesh - 1)] |= X_ROTATION_FLAG;
			}
		}

		if (Trace())
			fprintf(stderr, "QUADBIKE: level %d quad %d is slot %d (%d meshes), Lara's animations %d, sounds %d %d %d, %d wheels, dies of a fall at %d and in water %d deep\n",
			        (int32_t)gfCurrentLevel, i + 1, kind.slot, obj->nmeshes, kind.rider, kind.sfx_impact, kind.sfx_move, kind.sfx_idle, wheels[i].count,
			        kind.deadly_fallspeed, kind.deadly_water_depth);
	}
}

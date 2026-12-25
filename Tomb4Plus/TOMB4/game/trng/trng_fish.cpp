#include "../../tomb4/pch.h"
#include "../../tomb4/legacy_saves.h"

#include "trng.h"
#include "trng_fish.h"

#include "../../specific/function_stubs.h"
#include "../../specific/3dmath.h"
#include "../../specific/output.h"
#include "../../tomb4/mod_config.h"
#include "../objects/effects/scarabs.h"
#include "../objects.h"
#include "../control.h"
#include "../box.h"
#include "../items.h"
#include "../draw.h"
#include "../lara.h"
#include "../effects.h"
#include "../effect2.h"
#include "../tomb4fx.h"
#include "../sound.h"
#include "../gameflow.h"

// ---------------------------------------------------------------------------
// TRNG's fish - slot 491, FISH_EMITTER (log 928).
//
// Read from Tomb_NextGeneration.dll (Peak Pyramid's, md5 da4285a5...):
//   slot set-up 0x100bc26a   initialise 0x10012116   emitter control 0x100122a7
//   per-fish update 0x10012d57   draw 0x100ce540   Lara's box 0x100ce636
//   clear 0x100ce5eb   flipeffect 343 0x100a5b6a
//   savegame chunk 0x803E: writer 0x10068505, reader 0x100b30bf
//
// A fish is a record of the little beetles' swarm array (exe 0x80EBE0, 128
// records of 0x1a bytes - the SDK's StrFish is the beetle's record with other
// names) whose "in use" byte is 2 instead of 1. Four numeric patches hand such
// a record to the DLL: 0xFE at the top of the beetles' update (Lara's box), 0xFB
// in its loop (the update), 0xFD in the draw loop, 0xFC in the level set-up.
// TRNG's save of the beetles and its "clear the beetles" count only records
// whose byte is 1; the fish go into chunk 0x803E.
//
// The record, StrFish beside SCARAB_STRUCT:
//   +0x00 x, y, z                    pos.x_pos / y_pos / z_pos
//   +0x0c OrientV                    pos.x_rot
//   +0x0e OrientH                    pos.y_rot
//   +0x10 IndicePivot  (byte)        low byte of pos.z_rot
//   +0x11 Tempo        (byte)        high byte of pos.z_rot
//   +0x12 Room         (byte)        low byte of room_number
//   +0x13 FlagFish     (byte)        high byte of room_number
//   +0x14 SpeedH                     speed
//   +0x16 SpeedV                     fallspeed
//   +0x18 TipoUsato (1 beetle, 2 fish)  On
//   +0x19 TipoFase                   flags
// The bytes are kept where TRNG has them, so a record a beetle used before
// leaves a fish what it leaves it there (the emitter does not set Tempo).
// ---------------------------------------------------------------------------

static_assert(sizeof(SCARAB_STRUCT) == 0x1a, "the swarm record is the exe's 0x1a bytes");

// FlagFish
#define FISH_SLOW      0x02
#define FISH_TIMID     0x04
#define FISH_JUMP      0x08
#define FISH_NO_BRANCO 0x10   // no shoal: the fish is its own pivot
#define FISH_MASK_MESH 0x60   // 0 piranha, 1 clown, 2 butterfly, 3 angel fish
#define FISH_ATTACK    0x80

// TipoFase
#define FISH_NO_TARGET         0
#define FISH_FOLLOW_PIVOT      1
#define FISH_FOLLOW_LARA       2
#define FISH_JUMP_OUT          3
#define FISH_DYING_ON_GROUND   4
#define FISH_DEATH_ON_GROUND   5
#define FISH_BUBBLES           6
#define FISH_ESCAPE_FROM_LARA  7

// The emitter's OCB
#define OCB_FISH_MASK_NUMBER 0x007F
#define OCB_FISH_SLOW        0x0080
#define OCB_FISH_FRIEND_FISH 0x0100
#define OCB_FISH_NO_BRANCO   0x0200
#define OCB_FISH_PIRAHNA     0x0400
#define OCB_FISH_CLOWN       0x0800
#define OCB_FISH_BUTTERFLY   0x1000
#define OCB_FISH_ANGEL       0x2000
#define OCB_FISH_JUMP        0x4000
#define OCB_FISH_TIMID       0x8000

static inline int32_t FPivot(const SCARAB_STRUCT* f) { return (uint16_t)f->pos.z_rot & 0xff; }
static inline int32_t FTempo(const SCARAB_STRUCT* f) { return ((uint16_t)f->pos.z_rot >> 8) & 0xff; }
static inline int32_t FRoom(const SCARAB_STRUCT* f) { return (uint16_t)f->room_number & 0xff; }
static inline int32_t FFlag(const SCARAB_STRUCT* f) { return ((uint16_t)f->room_number >> 8) & 0xff; }
static inline void FSetPivot(SCARAB_STRUCT* f, int32_t v) { f->pos.z_rot = (int16_t)(((uint16_t)f->pos.z_rot & 0xff00) | (v & 0xff)); }
static inline void FSetTempo(SCARAB_STRUCT* f, int32_t v) { f->pos.z_rot = (int16_t)(((uint16_t)f->pos.z_rot & 0x00ff) | ((v & 0xff) << 8)); }
static inline void FSetRoom(SCARAB_STRUCT* f, int32_t v) { f->room_number = (int16_t)(((uint16_t)f->room_number & 0xff00) | (v & 0xff)); }
static inline void FSetFlag(SCARAB_STRUCT* f, int32_t v) { f->room_number = (int16_t)(((uint16_t)f->room_number & 0x00ff) | ((v & 0xff) << 8)); }

static const char* const fish_phase_names[8] = {   // the DLL's own names, 0x101545a4
	"NO_TARGET", "FOLLOW_PIVOT", "FOLLOW_LARA", "JUMP_OUT", "DYING_ON_GROUND", "DEATH_ON_GROUND", "FISH_BUBBLES", "FISH_ESCAPE_FROM_LARA"
};

static bool FishTrace() {
	return T4P_GETENV("T4P_DEBUG_FISH") != nullptr;
}

// ---------------------------------------------------------------------------
// The emitter
// ---------------------------------------------------------------------------

void NGInitialiseFishEmitter(int16_t item_number) {
	ITEM_INFO* item = &items[item_number];

	if (!item->trigger_flags) {
		item->trigger_flags = OCB_FISH_PIRAHNA | 8;   // "put 0 in the OCB and TRNG uses 8 fish in a shoal that attack Lara"
	}

	item->item_flags[0] = item->trigger_flags & OCB_FISH_MASK_NUMBER;   // fish still to come

	if (!item->item_flags[0]) {
		return;
	}

	if (item->room_number > 0xff) {
		// The fish's room is one byte. TRNG's own message.
		NGLog(NG_LOG_TYPE_ERROR, "ERROR in FISH_EMITTER. The FISH_EMITTER is in room (%d) higher than max limit (room=255)", (int32_t)item->room_number);
		item->item_flags[0] = 0;
		return;
	}

	// Half a sector against the facing, 400 up. Only the four straight facings.
	switch ((uint16_t)item->pos.y_rot) {
		case 0x0000:
			item->pos.z_pos -= 0x200;
			break;
		case 0x4000:
			item->pos.x_pos -= 0x200;
			break;
		case 0x8000:
			item->pos.z_pos += 0x200;
			break;
		case 0xc000:
			item->pos.x_pos += 0x200;
			break;
	}

	item->pos.y_pos -= 400;
	item->item_flags[1] = 0;    // frames until the next fish
	item->item_flags[2] = -1;   // the shoal's pivot: the first fish made
	item->item_flags[3] = 0;    // which of the OCB's fish types comes next
}

void NGFishEmitterControl(int16_t item_number) {
	ITEM_INFO* item = &items[item_number];

	// TRNG marks a spent emitter with bit 0x10 of the item's bit field at
	// +0x15EA, which is hit_status.
	if (item->hit_status) {
		return;
	}

	if (!item->item_flags[0]) {
		item->hit_status = 1;
		return;
	}

	if (item->item_flags[1]) {
		item->item_flags[1]--;
		return;
	}

	item->item_flags[0]--;
	item->item_flags[1] = (GetRandomControl() & 0xf) + 1;

	const int32_t index = GetFreeScarab();

	if (index == -1) {
		return;   // the fish is lost: its count is already taken
	}

	if (item->item_flags[2] == -1) {
		item->item_flags[2] = (int16_t)index;
	}

	SCARAB_STRUCT* f = &Scarabs[index];
	const uint16_t ocb = (uint16_t)item->trigger_flags;
	int32_t flag = 0;

	f->pos.x_pos = item->pos.x_pos;
	f->pos.y_pos = item->pos.y_pos;
	f->pos.z_pos = item->pos.z_pos;

	if (ocb & OCB_FISH_NO_BRANCO) {
		FSetPivot(f, index);
		flag |= FISH_NO_BRANCO;
	} else {
		FSetPivot(f, item->item_flags[2]);
	}

	if (ocb & OCB_FISH_SLOW) {
		flag |= FISH_SLOW;
	}

	if (ocb & OCB_FISH_JUMP) {
		flag |= FISH_JUMP;
	}

	if (ocb & OCB_FISH_TIMID) {
		flag |= FISH_TIMID;
	}

	f->pos.y_rot = (int16_t)(item->pos.y_rot + (GetRandomControl() & 0x1fff) - 0x1000);
	f->pos.x_rot = 0;
	FSetRoom(f, item->room_number);
	f->flags = FISH_NO_TARGET;
	f->On = NG_SWARM_FISH;
	f->speed = (GetRandomControl() & 0x2f) + 0x10;
	f->fallspeed = 0;

	if (!(ocb & OCB_FISH_FRIEND_FISH)) {
		flag |= FISH_ATTACK;
	}

	// The types the OCB names, taken in turn.
	int32_t types[4];
	int32_t type_count = 0;

	if (ocb & OCB_FISH_PIRAHNA) {
		types[type_count++] = 0;
	}

	if (ocb & OCB_FISH_CLOWN) {
		types[type_count++] = 1;
	}

	if (ocb & OCB_FISH_BUTTERFLY) {
		types[type_count++] = 2;
	}

	if (ocb & OCB_FISH_ANGEL) {
		types[type_count++] = 3;
	}

	if (!type_count) {
		types[type_count++] = 0;
	}

	int32_t turn = item->item_flags[3];

	if (turn < 0 || turn >= type_count) {
		turn = 0;   // only a damaged save can bring this; the DLL would read past its list
	}

	flag |= types[turn] << 5;
	turn++;

	if (turn >= type_count) {
		turn = 0;
	}

	item->item_flags[3] = (int16_t)turn;
	FSetFlag(f, flag);

	if (FishTrace()) {
		fprintf(stderr, "FISH: gc=%u emitter %d (item flags %#x) made fish %d (type %d, flags %#x, pivot %d, room %d) at (%d,%d,%d), %d to come\n",
		        (uint32_t)GlobalCounter, (int32_t)item_number, (uint32_t)(uint16_t)item->flags, index, (flag & FISH_MASK_MESH) >> 5, flag, FPivot(f),
		        FRoom(f), f->pos.x_pos, f->pos.y_pos, f->pos.z_pos, (int32_t)item->item_flags[0]);
		fflush(stderr);
	}
}

// ---------------------------------------------------------------------------
// Helpers of the update
// ---------------------------------------------------------------------------

// Lara's box of the frame (0x101d7e4a): x1, x2, y1, y2, z1, z2.
static int32_t fish_lara_box[6];

// T4P_DEBUG_FISH_PUT="<gc>:<record>,<x>,<y>,<z>,<y_rot>,<room>,<FlagFish>,<phase>,<speed>,<fallspeed>[;...]"
// (log 1018) - puts a fish of its own into that record at that frame, for the
// phases a level reaches only by chance: a leap that ends on dry ground.
static void FishDebugPut() {
	const char* spec = T4P_GETENV("T4P_DEBUG_FISH_PUT");
	static int32_t last_gc = -1;

	if (!spec || last_gc == (int32_t)GlobalCounter) {
		return;
	}

	last_gc = (int32_t)GlobalCounter;

	while (spec && *spec) {
		int32_t gc, n, x, y, z, rot, rn, flag, phase, speed, fall;

		if (sscanf(spec, "%d:%d,%d,%d,%d,%d,%d,%i,%d,%d,%d", &gc, &n, &x, &y, &z, &rot, &rn, &flag, &phase, &speed, &fall) == 11 &&
		        gc == last_gc && n >= 0 && n < MAX_SCARABS && rn >= 0 && rn < number_rooms) {
			SCARAB_STRUCT* f = &Scarabs[n];

			memset(f, 0, sizeof(*f));
			f->pos.x_pos = x;
			f->pos.y_pos = y;
			f->pos.z_pos = z;
			f->pos.y_rot = (int16_t)rot;
			FSetPivot(f, n);
			FSetRoom(f, rn);
			FSetFlag(f, flag | FISH_NO_BRANCO);
			FSetTempo(f, 0x1f);
			f->flags = (uint8_t)(phase & 7);
			f->speed = (int16_t)speed;
			f->fallspeed = (int16_t)fall;
			f->On = NG_SWARM_FISH;
			fprintf(stderr, "T4P_DEBUG_FISH_PUT: gc=%d fish %d put at (%d,%d,%d) room %d, flags %#x, %s\n", gc, n, x, y, z, rn, FFlag(f), fish_phase_names[f->flags]);
			fflush(stderr);
		}

		spec = strchr(spec, ';');

		if (spec) {
			spec++;
		}
	}
}

void NGFishPrepareFrame() {
	if (!objects[FISH_EMITTER].loaded) {
		return;
	}

	FishDebugPut();

	const int16_t* bounds = GetBoundsAccurate(lara_item);
	const int32_t x = lara_item->pos.x_pos;
	int32_t y = lara_item->pos.y_pos;
	const int32_t z = lara_item->pos.z_pos;

	if (lara.water_status == LW_SURFACE) {
		y += 250;
	}

	// Half her bounds, not turned with her.
	fish_lara_box[0] = x + (bounds[0] >> 1);
	fish_lara_box[1] = x + (bounds[1] >> 1);
	fish_lara_box[2] = y + (bounds[2] >> 1);
	fish_lara_box[3] = y + (bounds[3] >> 1);
	fish_lara_box[4] = z + (bounds[4] >> 1);
	fish_lara_box[5] = z + (bounds[5] >> 1);
}

static inline uint32_t FishMax3(uint32_t a, uint32_t b, uint32_t c) {
	uint32_t m = a;

	if (b > m) {
		m = b;
	}

	if (c > m) {
		m = c;
	}

	return m;
}

// 0x100125d5: the largest of the three axis distances to Lara.
static uint32_t FishDistToLara(int32_t x, int32_t y, int32_t z) {
	return FishMax3((uint32_t)abs(x - lara_item->pos.x_pos), (uint32_t)abs(y - lara_item->pos.y_pos), (uint32_t)abs(z - lara_item->pos.z_pos));
}

// 0x1005731f: the step of `dist` along an angle. dist 0x400 is the table's own
// quarter; anything else goes through a float (0x10057613), truncated.
static void FishVector(int16_t angle, int32_t* dx, int32_t* dz, int32_t dist) {
	if (!dist) {
		*dx = 0;
		*dz = 0;
		return;
	}

	const int32_t i = ((uint16_t)angle >> 3) & 0x1ffe;
	int32_t s = rcossin_tbl[i] >> 2;
	int32_t c = rcossin_tbl[i + 1] >> 2;

	if (dist != 0x400) {
		const double scale = (double)(float)((double)dist / 1024.0);
		s = (int32_t)((double)s * scale);
		c = (int32_t)((double)c * scale);
	}

	*dx = s;
	*dz = c;
}

// 0x10037a78: the sector has no box, or a box that can be blocked.
static bool FishBoxBlocked(const FLOOR_INFO* floor) {
	const int32_t box = floor->box;

	if (box == NO_BOX) {
		return true;
	}

	if (!boxes || box >= num_boxes) {
		return true;
	}

	return (boxes[box].overlap_index & BLOCKABLE) != 0;
}

// 0x10012b27: may a fish be at this point?
static bool FishPointIsFree(int32_t x, int32_t y, int32_t z, int32_t room_number) {
	int16_t rn = (int16_t)room_number;
	FLOOR_INFO* floor = GetFloor(x, y, z, &rn);

	if (FishBoxBlocked(floor)) {
		return false;
	}

	if (GetHeight(floor, x, y, z) < y) {
		return false;
	}

	if (y - 0x3c < GetCeiling(floor, x, y, z)) {
		return false;
	}

	return true;
}

// 0x10012bc4: turn in eighths until half a sector ahead is free.
static void FishTurnUntilFree(SCARAB_STRUCT* f) {
	for (int32_t i = 0; i < 8; i++) {
		int32_t dx, dz;

		f->pos.y_rot += 0x2000;
		FishVector(f->pos.y_rot, &dx, &dz, 0x200);

		if (FishPointIsFree(f->pos.x_pos + dx, f->pos.y_pos, f->pos.z_pos + dz, FRoom(f))) {
			break;
		}
	}
}

// 0x10012c63: straight on, or an eighth to either side, two sectors ahead.
// The three angles are ONE list for every fish (0x10153220), and each call
// swaps two neighbours of it - so the order they are tried in wanders.
static int16_t fish_side_angles[3] = { 0, 0x2000, -0x2000 };

static bool FishTrySideways(SCARAB_STRUCT* f) {
	const int32_t r = GetRandomControl() & 1;
	const int16_t swap = fish_side_angles[r];

	fish_side_angles[r] = fish_side_angles[r + 1];
	fish_side_angles[r + 1] = swap;

	for (int32_t i = 0; i < 3; i++) {
		const int16_t angle = (int16_t)(f->pos.y_rot + fish_side_angles[i]);
		int32_t dx, dz;

		FishVector(angle, &dx, &dz, 0x800);

		if (FishPointIsFree(f->pos.x_pos + dx, f->pos.y_pos, f->pos.z_pos + dz, FRoom(f))) {
			f->pos.y_rot = angle;
			return true;
		}
	}

	return false;
}

// 0x10037848: the distance between two angles.
static int32_t FishAngleDiff(int16_t a, int16_t b) {
	if (a > b) {
		const int16_t t = a;
		a = b;
		b = t;
	}

	if (a < -0x4000 && b > 0x4000) {
		return abs((int32_t)(uint16_t)a - (int32_t)b);
	}

	return abs((int32_t)a - (int32_t)b);
}

// 0x10012717: is the target in front of a fish that faces `angle`?
//
// CORRECTED (log 928). The DLL's first test reads "angle above 0xe000 AND
// below 0x2000", which no angle is, so a fish facing north fell through to
// the west arm and compared x. Joined with OR it is what the three other
// arms are: north looks at z.
static bool FishTargetIsAhead(const SCARAB_STRUCT* f, const GAME_VECTOR* target, int16_t angle) {
	const int32_t dx = target->x - f->pos.x_pos;
	const int32_t dz = target->z - f->pos.z_pos;
	const uint16_t a = (uint16_t)angle;

	if (a > 0xe000 || a <= 0x2000) {
		return dz > 0;
	}

	if (a < 0x6000) {
		return dx > 0;
	}

	if (a <= 0xa000) {
		return dz < 0;
	}

	return dx < 0;
}

// 0x100128ae: the way down the slope GetHeight last looked at, in eighths.
// (The exe's InclinationX 0x7FE0F4 is this engine's tiltyoff, InclinationZ
// 0x7FE0EC its tiltxoff - log 928, read at the exe's TILT_TYPE case.)
static bool FishSlopeDirection(int16_t* angle) {
	if (height_type == WALL) {
		return false;
	}

	const int32_t a = tiltyoff;
	const int32_t b = tiltxoff;
	int32_t code = 0;

	if (a > 0) {
		code |= 0xa0;
	}

	if (a < 0) {
		code |= 0xb0;
	}

	if (b > 0) {
		code |= 0x0a;
	}

	if (b < 0) {
		code |= 0x0b;
	}

	switch (code) {
		case 0x0a:
			*angle = 0x7fff;
			return true;
		case 0x0b:
			*angle = 0;
			return true;
		case 0xa0:
			*angle = (int16_t)0xc000;
			return true;
		case 0xaa:
			*angle = (int16_t)0xa000;
			return true;
		case 0xab:
			*angle = (int16_t)0xe000;
			return true;
		case 0xb0:
			*angle = 0x4000;
			return true;
		case 0xba:
			*angle = 0x6000;
			return true;
		case 0xbb:
			*angle = 0x2000;
			return true;
	}

	return false;
}

// 0x10012859: one grey puff - TRNG's mist ball (0x10060771) with count 1 and
// colour 0x808080, which is ADD_MIST's white.
static void FishPuff(const SCARAB_STRUCT* f, int32_t size, int32_t life) {
	TriggerAddMist(f->pos.x_pos, f->pos.y_pos, f->pos.z_pos, 0, 1, size, 0, life);
}

static void FishSetPhase(SCARAB_STRUCT* f, int32_t index, int32_t phase) {
	if (f->flags != phase && FishTrace()) {
		fprintf(stderr, "FISH: gc=%u fish %d %s -> %s at (%d,%d,%d) room %d\n", (uint32_t)GlobalCounter, index,
		        fish_phase_names[f->flags & 7], fish_phase_names[phase & 7], f->pos.x_pos, f->pos.y_pos, f->pos.z_pos, FRoom(f));
		fflush(stderr);
	}

	f->flags = (uint8_t)phase;
}

static inline void FishGameVector(GAME_VECTOR* v, int32_t x, int32_t y, int32_t z, int32_t room_number) {
	v->x = x;
	v->y = y;
	v->z = z;
	v->room_number = (int16_t)room_number;
	v->box_number = 0;
}

// ---------------------------------------------------------------------------
// One fish, one frame (0x10012d57)
// ---------------------------------------------------------------------------

void NGUpdateFish(SCARAB_STRUCT* f, int32_t index) {
	// Offsets around the pivot, by the low three bits of the fish's own number (0x10153260).
	static const int32_t pivot_offsets[8][3] = {
		{ 0, 0, 100 }, { 0, 0, -100 }, { 100, 0, 0 }, { -100, 0, 0 }, { 0, 100, 0 }, { 0, -100, 0 }, { 100, 0, 100 }, { -100, 0, 100 }
	};

	if (f->flags == FISH_DEATH_ON_GROUND) {
		return;
	}

	if (FRoom(f) >= number_rooms) {
		f->On = 0;   // only a damaged save can bring this
		return;
	}

	const bool lara_in_water = lara.water_status == LW_UNDERWATER || lara.water_status == LW_SURFACE;
	const bool lara_wade = lara.water_status == LW_WADE;
	const int32_t flag = FFlag(f);
	const int32_t tempo = FTempo(f);
	bool is_pivot;
	bool is_leader = false;
	SCARAB_STRUCT* pivot = nullptr;
	GAME_VECTOR target;   // the fish's own place beside its pivot
	uint32_t dist_pivot = 0;

	FishGameVector(&target, f->pos.x_pos, f->pos.y_pos, f->pos.z_pos, FRoom(f));

	if (FPivot(f) == index) {
		is_pivot = true;

		if (!(flag & FISH_NO_BRANCO)) {
			is_leader = true;
		}
	} else {
		is_pivot = false;

		if (FPivot(f) < MAX_SCARABS) {   // a byte: a damaged save can name 128..255
			const int32_t* offset = pivot_offsets[index & 7];

			pivot = &Scarabs[FPivot(f)];
			FishGameVector(&target, pivot->pos.x_pos + offset[0], pivot->pos.y_pos + offset[1], pivot->pos.z_pos + offset[2], FRoom(pivot));
			dist_pivot = FishMax3((uint32_t)abs(target.x - f->pos.x_pos), (uint32_t)abs(target.y - f->pos.y_pos), (uint32_t)abs(target.z - f->pos.z_pos));
		}
	}

	bool just_retimed = false;
	bool can_attack = false;
	const uint32_t dist_lara = FishDistToLara(f->pos.x_pos, f->pos.y_pos, f->pos.z_pos);
	const int32_t water_h = GetWaterHeight(f->pos.x_pos, f->pos.y_pos, f->pos.z_pos, (int16_t)FRoom(f));
	int16_t room_number = (int16_t)FRoom(f);
	FLOOR_INFO* floor = GetFloor(f->pos.x_pos, f->pos.y_pos, f->pos.z_pos, &room_number);
	int32_t height = GetHeight(floor, f->pos.x_pos, f->pos.y_pos, f->pos.z_pos);

	if (lara_in_water) {
		can_attack = true;
	} else if (lara_wade && lara_item->floor - water_h > 0x100) {
		can_attack = true;
	}

	const bool in_water = (room[FRoom(f)].flags & ROOM_UNDERWATER) != 0;
	const int32_t depth = in_water ? f->pos.y_pos - water_h : 0;

	// --- every time the fish's clock runs out: choose again ------------------
	if (!tempo) {
		just_retimed = true;
		FSetTempo(f, (GetRandomControl() & 0xf) + 0x10);

		switch (f->flags) {
			case FISH_NO_TARGET: {
				if ((flag & FISH_ATTACK) && dist_lara < 0x3000 && can_attack) {
					GAME_VECTOR from, to;

					FishGameVector(&from, lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos, lara_item->room_number);
					FishGameVector(&to, f->pos.x_pos, f->pos.y_pos, f->pos.z_pos, FRoom(f));

					if (LOS(&from, &to)) {
						FishSetPhase(f, index, FISH_FOLLOW_LARA);
						break;
					}
				}

				if (!is_pivot && pivot && dist_pivot > 0x400 && pivot->flags != FISH_FOLLOW_LARA) {
					GAME_VECTOR from, to;

					FishGameVector(&from, f->pos.x_pos, f->pos.y_pos, f->pos.z_pos, FRoom(f));
					FishGameVector(&to, pivot->pos.x_pos, pivot->pos.y_pos, pivot->pos.z_pos, FRoom(pivot));

					if (LOS(&from, &to)) {
						FishSetPhase(f, index, FISH_FOLLOW_PIVOT);
						break;
					}
				}

				if ((flag & FISH_JUMP) && !is_leader &&
				        (!in_water || (f->pos.y_pos - water_h < 0xfa && f->fallspeed <= 0 && height - water_h > 0x200))) {
					FishSetPhase(f, index, FISH_JUMP_OUT);
					FSetTempo(f, 0x1f);
					f->fallspeed = -60;
					f->speed = 0x32;
					break;
				}

				if (is_leader) {
					if (!FishTrySideways(f)) {
						f->pos.y_rot += (int16_t)((GetRandomControl() & 0x7ff) - 0x3ff);
					}

					f->speed = (GetRandomControl() & 0x1f) + 0xa;
					FSetTempo(f, (GetRandomControl() & 0x2f) + 0x10);
				} else if (!(flag & FISH_NO_BRANCO) && pivot && dist_pivot > 0x400) {
					f->pos.y_rot = (int16_t)(mGetAngle(f->pos.x_pos, f->pos.z_pos, pivot->pos.x_pos, pivot->pos.z_pos) + 0x4000);
					f->speed = pivot->speed + 0x14;
					break;
				} else {
					if (flag & FISH_SLOW) {
						f->pos.y_rot += 0x80;
					} else {
						f->pos.y_rot += (int16_t)((GetRandomControl() & 0x7fff) - 0x3fff);
					}

					f->speed = (GetRandomControl() & 0x2f) + 0xa;

					if (f->speed < 0x14) {
						FSetTempo(f, (GetRandomControl() & 0x1f) + 0x14);
					} else if (f->speed > 0x32) {
						FSetTempo(f, (GetRandomControl() & 0xf) + 5);
					} else {
						FSetTempo(f, (GetRandomControl() & 0x1f) + 0xa);
					}
				}

				// Nearer the floor than the surface: mostly up.
				if (f->pos.y_pos - water_h > height - f->pos.y_pos) {
					f->fallspeed = (GetRandomControl() & 0x1f) - 0x14;
				} else {
					f->fallspeed = (GetRandomControl() & 0xf) - 7;
				}

				// A friendly fish beside a resting Lara stops and blows bubbles.
				if (dist_lara < 0x400 && !(flag & FISH_ATTACK) && lara_item->fallspeed < 0x14 && f->speed < 0x1e) {
					FishSetPhase(f, index, FISH_BUBBLES);
					FSetTempo(f, 0x5a);
					f->speed = 0x10;
				}

				break;
			}

			case FISH_FOLLOW_PIVOT:
				if (pivot && pivot->flags == FISH_FOLLOW_LARA && dist_lara < 0x1388) {
					FishSetPhase(f, index, FISH_FOLLOW_LARA);
				} else if (dist_pivot < 0x200) {
					FishSetPhase(f, index, FISH_NO_TARGET);
					FSetTempo(f, 0x10);
				}

				break;

			case FISH_FOLLOW_LARA:
				if (!can_attack || dist_lara > 0x3000) {
					FishSetPhase(f, index, FISH_NO_TARGET);
				} else {
					GAME_VECTOR from, to;

					FishGameVector(&from, lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos, lara_item->room_number);
					FishGameVector(&to, f->pos.x_pos, f->pos.y_pos, f->pos.z_pos, FRoom(f));

					if (!LOS(&from, &to)) {
						FishSetPhase(f, index, FISH_NO_TARGET);
					}
				}

				break;

			case FISH_JUMP_OUT:
				FSetTempo(f, 0x1f);

				if (!in_water) {
					if (water_h == NO_HEIGHT && abs(height - f->pos.y_pos) < 0x28) {
						// Landed on dry ground.
						FishSetPhase(f, index, FISH_DYING_ON_GROUND);
						FSetTempo(f, 0x1f);
						f->speed += 0x14;
						f->fallspeed = -4;
					} else if (height + 0x32 < f->pos.y_pos) {
						f->pos.y_rot += (int16_t)((0xa000 - GetRandomControl()) & 0x3fff);
						f->speed += GetRandomControl() & 0x2f;

						if (f->speed > 0x78) {
							f->speed = 0x78;
						}
					}
				} else if (!f->pos.x_rot) {
					FishSetPhase(f, index, FISH_NO_TARGET);
				}

				break;

			case FISH_DYING_ON_GROUND:
				if (f->speed) {
					FSetTempo(f, 0x1f);
				} else {
					FishSetPhase(f, index, FISH_DEATH_ON_GROUND);
					FSetTempo(f, 0x1e);
				}

				break;

			case FISH_BUBBLES:
				FishSetPhase(f, index, FISH_NO_TARGET);
				f->speed += 1;
				break;

			case FISH_ESCAPE_FROM_LARA:
				f->speed -= 0x1e;
				FishSetPhase(f, index, FISH_NO_TARGET);

				if (f->speed < 0xa) {
					f->speed = 0xa;
				}

				break;
		}
	}

	// --- every frame: steer ---------------------------------------------------
	switch (f->flags) {
		case FISH_NO_TARGET: {
			if (flag & FISH_TIMID) {
				bool escape = lara_in_water || lara_wade;

				if (dist_lara > 0x640) {
					escape = false;
				}

				if (flag & FISH_ATTACK) {
					escape = false;
				}

				// A swimming Lara frightens only when she moves.
				if (escape && !lara_wade && lara_item->speed < 0x3c && lara_item->fallspeed < 0x3c) {
					escape = false;
				}

				if (escape) {
					f->pos.y_rot += (int16_t)((GetRandomControl() & 0x3fff) - 0x1fff);
					FishSetPhase(f, index, FISH_ESCAPE_FROM_LARA);
					f->speed += 0x32;

					if (f->speed > 0x5a) {
						f->speed = 0x5a;
					}

					const int32_t dy = f->pos.y_pos - 0x32 - lara_item->pos.y_pos;

					if (abs(dy) > 0x200) {
						f->fallspeed = dy > 0 ? 10 : -10;
					}

					FSetTempo(f, (GetRandomControl() & 0x1f) + 0x14);
					break;
				}
			}

			if (!(flag & FISH_NO_BRANCO) && !is_leader && pivot && dist_pivot > 0xbb8) {
				const int16_t to_pivot = (int16_t)(mGetAngle(f->pos.x_pos, f->pos.z_pos, pivot->pos.x_pos, pivot->pos.z_pos) + 0x4000);
				const int16_t turn = (int16_t)(to_pivot - f->pos.y_rot);

				f->pos.y_rot += (int16_t)(turn >> 6);
			} else {
				f->pos.y_rot += (index & 1) ? 0x80 : -0x80;
			}

			if (height - f->pos.y_pos < 0x14) {
				f->fallspeed -= 10;
			} else if (depth < 0x96) {
				f->fallspeed += 10;
			}

			if (f->speed > 0x1e) {
				f->speed--;
			}

			if (f->speed < 0xf) {
				f->speed++;
			}

			break;
		}

		case FISH_ESCAPE_FROM_LARA:
			f->pos.y_rot += (index & 1) ? 0x100 : -0x100;
			f->speed--;
			break;

		case FISH_FOLLOW_LARA: {
			if (!can_attack) {
				FSetTempo(f, 1);
				break;
			}

			// Each fish makes for its own corner of Lara's box, 50 inside it.
			const int32_t* box = fish_lara_box;
			int32_t tx, ty, tz;

			switch (index & 7) {
				default:
				case 0:
					tx = box[1] - 0x32, ty = box[3] - 0x32, tz = box[5] - 0x32;
					break;
				case 1:
					tx = box[1] - 0x32, ty = box[3] - 0x32, tz = box[4] + 0x32;
					break;
				case 2:
					tx = box[1] - 0x32, ty = box[2] + 0x32, tz = box[4] + 0x32;
					break;
				case 3:
					tx = box[0] + 0x32, ty = box[2] + 0x32, tz = box[4] + 0x32;
					break;
				case 4:
					tx = box[0] + 0x32, ty = box[3] - 0x32, tz = box[5] - 0x32;
					break;
				case 5:
					tx = box[0] + 0x32, ty = box[3] - 0x32, tz = box[4] + 0x32;
					break;
				case 6:
					tx = box[1] - 0x32, ty = box[2] + 0x32, tz = box[5] - 0x32;
					break;
				case 7:
					tx = box[0] + 0x32, ty = box[2] + 0x32, tz = box[5] - 0x32;
					break;
			}

			const int16_t to_target = (int16_t)(mGetAngle(f->pos.x_pos, f->pos.z_pos, tx, tz) + 0x4000);
			const int32_t lara_speed = lara_item->fallspeed >> 2;   // a swimming Lara's speed is her fallspeed
			const int16_t lara_facing = lara_item->pos.y_rot;

			if (f->speed > 0x1e && lara_speed > 0x14 && FishAngleDiff(to_target, lara_facing) > 0x6000 &&
			        FishAngleDiff(f->pos.y_rot, lara_facing) < 0x3000) {
				// Ahead of a fast Lara and swimming her way: slow down beside her.
				f->pos.y_rot = (int16_t)(lara_facing + (GetRandomControl() & 0x1fff) - 0x1000);
				f->speed -= 0x14;

				if (f->speed < 0xa) {
					f->speed = 0xa;
				}
			} else {
				const int16_t turn = (int16_t)(to_target - f->pos.y_rot);

				f->pos.y_rot += (int16_t)(dist_lara < 0x400 ? turn >> 3 : turn >> 4);

				if (just_retimed) {
					f->speed = (int16_t)(lara_speed + 0x1e);
				} else if (dist_lara > 0x400) {
					f->speed++;

					if (f->speed > 0x78) {
						f->speed = 0x78;
					}
				} else {
					f->speed--;

					if (f->speed < lara_speed + 0x1e) {
						f->speed = (int16_t)(lara_speed + 0x1e);
					}
				}
			}

			const int32_t dy = ty - f->pos.y_pos;

			if (abs(dy) > 0x64) {
				f->fallspeed += dy < 0 ? -4 : 4;
			} else {
				f->speed -= 2;

				if (f->speed < 5) {
					f->speed = 5;
				}

				f->fallspeed += f->fallspeed > 0 ? -2 : 2;
			}

			break;
		}

		case FISH_FOLLOW_PIVOT: {
			const int16_t to_target = (int16_t)(mGetAngle(f->pos.x_pos, f->pos.z_pos, target.x, target.z) + 0x4000);
			const int16_t turn = (int16_t)(to_target - f->pos.y_rot);
			const int16_t pivot_speed = pivot ? pivot->speed : f->speed;

			f->pos.y_rot += (int16_t)(turn >> 4);

			if (dist_pivot > 0x640) {
				if (FishTargetIsAhead(f, &target, f->pos.y_rot)) {
					f->speed = just_retimed ? pivot_speed + 0x14 : f->speed + 1;

					if (f->speed > 0x64) {
						f->speed = 0x64;
					}
				} else {
					f->speed = just_retimed ? pivot_speed - 0x14 : f->speed - 1;

					if (f->speed < 0xa) {
						f->speed = 0xa;
					}
				}
			} else if (just_retimed) {
				f->speed = pivot_speed;
			} else {
				if (f->speed < pivot_speed) {
					f->speed++;
				}

				if (f->speed > pivot_speed) {
					f->speed--;
				}
			}

			const int32_t dy = target.y - f->pos.y_pos;

			if (abs(dy) > 0x400) {
				if (dy < 0) {
					f->fallspeed = just_retimed ? -10 : f->fallspeed - 1;
				} else {
					f->fallspeed = just_retimed ? 10 : f->fallspeed + 1;
				}
			}

			break;
		}

		case FISH_JUMP_OUT:
			if (in_water) {
				if (f->fallspeed >= 0) {
					// Back in the water: brake.
					f->fallspeed -= 5;
					f->speed -= 2;

					if (f->speed < 0x19) {
						f->speed = 0x19;
					}

					if (f->fallspeed < 0) {
						f->fallspeed = 0;
					}

					if (f->fallspeed > 10) {
						f->pos.y_pos -= 0x1e;
						FishPuff(f, 5, 0xc);
						f->pos.y_pos += 0x1e;
					}
				}
			} else {
				// In the air: gravity.
				f->fallspeed += 5;

				if (f->fallspeed > 0x78) {
					f->fallspeed = 0x78;
				}

				if (f->speed > 0x50) {
					f->speed -= 2;
				}
			}

			break;

		case FISH_DYING_ON_GROUND:
			if (f->speed) {
				FSetTempo(f, 0x1e);
			}

			if (in_water || water_h != NO_HEIGHT) {
				// Water after all: jump on.
				FishSetPhase(f, index, FISH_JUMP_OUT);
				f->fallspeed = 0x1e;
				f->speed -= 0x14;

				if (f->speed < 0xa) {
					f->speed = 0xa;
				}
			} else {
				f->speed -= 2;

				if (f->speed < 0) {
					f->speed = 0;
				}

				f->pos.y_pos = height - (GetRandomControl() & 0x1f);
				f->pos.y_rot += (int16_t)((GetRandomControl() & 0xfff) - 0x7ff);
			}

			break;

		case FISH_DEATH_ON_GROUND:
			f->speed = 0;
			f->fallspeed = 0;
			break;

		case FISH_BUBBLES:
			if (!(FTempo(f) & 0xf)) {
				PHD_3DPOS pos;

				pos.x_pos = f->pos.x_pos;
				pos.y_pos = f->pos.y_pos - 0x32;
				pos.z_pos = f->pos.z_pos;
				pos.x_rot = 0;
				pos.y_rot = 0;
				pos.z_rot = 0;
				CreateBubble(&pos, (int16_t)FRoom(f), 4, 3);
			}

			break;
	}

	// Shallow water: slowly.
	if (in_water && height - water_h < 0x12c && f->speed > 0x1e) {
		f->speed = 0x1e;
	}

	// Sinking just under the surface near Lara: a ripple. (Out of water the
	// DLL asks for one at "no water" height as well; that one is left out.)
	if (f->flags != FISH_JUMP_OUT && f->pos.x_rot < -0x200 && depth < 0x50 && dist_lara < 0x1770 && water_h != NO_HEIGHT) {
		SetupRipple(f->pos.x_pos, water_h, f->pos.z_pos, 0x3c, 4);
	}

	// --- move -------------------------------------------------------------------
	if (f->flags != FISH_DEATH_ON_GROUND && f->flags != FISH_DYING_ON_GROUND) {
		int16_t speed_h = f->speed;
		int16_t speed_v = f->fallspeed;

		if (flag & FISH_SLOW) {
			speed_h >>= 1;
			speed_v >>= 1;
		}

		bool hit_wall = false;
		const int32_t old_x = f->pos.x_pos;
		const int32_t old_y = f->pos.y_pos;
		const int32_t old_z = f->pos.z_pos;
		int32_t dx, dz;

		FishVector(f->pos.y_rot, &dx, &dz, speed_h);
		f->pos.x_pos += dx;
		f->pos.z_pos += dz;
		f->pos.y_pos += speed_v;

		room_number = (int16_t)FRoom(f);
		floor = GetFloor(f->pos.x_pos, f->pos.y_pos, f->pos.z_pos, &room_number);

		if (room_number > 0xff) {
			f->On = 0;   // the fish's room is one byte
			return;
		}

		height = GetHeight(floor, f->pos.x_pos, f->pos.y_pos, f->pos.z_pos);

		const bool blocked = height != NO_HEIGHT ? FishBoxBlocked(floor) : false;

		if (blocked) {
			height = NO_HEIGHT;
		}

		int32_t dy = height - f->pos.y_pos;

		if (dy < 0) {
			if (dy < -200 || height_type == BIG_SLOPE || height_type == DIAGONAL) {
				// A wall, a step too high or a steep slope.
				int16_t slope;

				hit_wall = true;

				if (flag & FISH_SLOW) {
					f->speed += GetRandomControl() & 0xf;
				} else if (f->speed > 0x32) {
					f->speed -= GetRandomControl() & 0x1f;
				} else {
					f->speed += GetRandomControl() & 0x1f;
				}

				if (f->speed > 0x64) {
					f->speed = 0x64;
				}

				if (is_leader && f->speed > 0x50) {
					f->speed = 0x50;
				}

				if (!blocked && !in_water && FishSlopeDirection(&slope)) {
					f->pos.y_rot = (int16_t)(slope + (GetRandomControl() & 0x1fff) - 0x1000);
				} else if (f->flags == FISH_FOLLOW_PIVOT) {
					FishTurnUntilFree(f);
					FSetTempo(f, (GetRandomControl() & 0x2f) + 0x1f);
					f->speed = (GetRandomControl() & 0x2f) + 0x2f;
				} else if (is_leader) {
					FishTurnUntilFree(f);
				} else {
					f->pos.y_rot += (int16_t)((0xa000 - GetRandomControl()) & 0x3fff);
				}

				if (blocked && (flag & FISH_ATTACK)) {
					FishSetPhase(f, index, FISH_NO_TARGET);
					FSetTempo(f, (GetRandomControl() & 0x2f) + 0x1f);
				}
			} else if (in_water && f->pos.y_pos - water_h < 0x100) {
				// Aground in shallow water: along the slope.
				int16_t slope;

				hit_wall = true;
				f->fallspeed = -3;

				if (FishSlopeDirection(&slope)) {
					f->pos.y_rot = slope;
				} else {
					f->pos.y_rot += (index & 1) ? 0x100 : -0x100;
				}
			} else {
				// A low step: over it.
				f->pos.y_pos = height - 0x14;
				f->fallspeed = f->flags != FISH_JUMP_OUT ? -10 : 0;
			}
		}

		// At the surface: down again.
		if (f->flags != FISH_JUMP_OUT && f->pos.y_pos - 0x1e < water_h) {
			f->fallspeed = 0x14;
			f->speed -= 10;

			if (f->speed <= 0) {
				f->speed = 0x14;
			}
		}

		if (!hit_wall) {
			const int32_t ceiling = GetCeiling(floor, f->pos.x_pos, f->pos.y_pos, f->pos.z_pos);

			dy = f->pos.y_pos - 0x3c - ceiling;

			if (dy < 0) {
				f->fallspeed = 10;

				if (dy > -0x28) {
					f->pos.y_pos = ceiling + 0x64;
				} else {
					hit_wall = true;
					FishTurnUntilFree(f);
				}
			}
		}

		if (hit_wall) {
			f->pos.x_pos = old_x;
			f->pos.y_pos = old_y;
			f->pos.z_pos = old_z;

			if (f->flags == FISH_FOLLOW_PIVOT) {
				FishSetPhase(f, index, FISH_NO_TARGET);
				FSetTempo(f, (GetRandomControl() & 0x2f) + 0xf);
			}
		} else {
			// A jumping fish that changes room over water: through the surface.
			if (f->flags == FISH_JUMP_OUT && FRoom(f) != room_number && water_h != NO_HEIGHT) {
				SetupRipple(f->pos.x_pos, water_h, f->pos.z_pos, 0x3c, 4);

				if (f->fallspeed > 0) {
					SoundEffect(SFX_LARA_WADE, &f->pos, 0);   // sample 18, on the way in
				} else {
					FishPuff(f, 5, 0xc);
				}
			}

			FSetRoom(f, room_number);
			f->pos.x_rot = (int16_t)(-(f->fallspeed << 7));

			if (f->pos.x_rot > 0x2000) {
				f->pos.x_rot = 0x2000;
			}

			if (f->pos.x_rot < -0x2000) {
				f->pos.x_rot = -0x2000;
			}
		}
	}

	// --- bite ---------------------------------------------------------------------
	// (Distance, like everything measured at the top, is from before the move.)
	//
	// DELIBERATE DEVIATION (log 990, the port's ruling): no bite while Lara rides
	// a vehicle. The DLL's bite (0x10012d57 in 1.3.0.x, 0x10013dee in CC2's
	// 1.2.2.6 - the same tests in both) asks only for the attack flag, a fish
	// within 0x400, not dying, Lara not burning, and the fish inside her box -
	// never whether she is in the water, although TRNG's own hunt starts and keeps
	// following her only then (`can_attack`). Her box is half her bounds around
	// her origin, and sitting in the kayak her legs are under the surface, so the
	// box reaches about 100 units into the water: in Coyote Creek 2's Apache
	// Rapids a piranha swimming under the hull bit her seven times through it
	// (gc 1453-1459 of the 989 fixture). "It does not make sense for Lara to be
	// bitten by piranhas (or any other fish) while sitting in the kayak." The
	// boats, the jeep and the bike are vehicles too; a Lara hanging with her legs
	// in the water is not, and is bitten as in TRNG.
	// T4P_DEBUG_FISH_BITE_ON_VEHICLE=1 brings TRNG's bite back.
	const bool on_vehicle = lara.vehicle != NO_ITEM && !T4P_GETENV("T4P_DEBUG_FISH_BITE_ON_VEHICLE");

	if ((flag & FISH_ATTACK) && dist_lara < 0x400 && f->flags != FISH_DEATH_ON_GROUND && !lara.burn && !on_vehicle) {
		const int32_t* box = fish_lara_box;
		const int32_t ty = f->pos.y_pos - 0x1e;

		if (f->pos.x_pos >= box[0] && f->pos.x_pos <= box[1] && ty >= box[2] && ty <= box[3] && f->pos.z_pos >= box[4] && f->pos.z_pos <= box[5]) {
			// The Enemy= command's first damage value for slot 491, 5 without one (0x1015321a).
			lara_item->hit_points -= get_game_mod_level_object_customization_for_slot(gfCurrentLevel, FISH_EMITTER)->damage_1;

			const int16_t room_byte = (int16_t)FRoom(f);
			const int16_t behind = (int16_t)(f->pos.y_rot + 0x7fff);

			DoBloodSplat(f->pos.x_pos, ty, f->pos.z_pos, (int16_t)((GetRandomControl() & 3) + 3), behind, room_byte);

			if (FishTrace()) {
				static uint32_t last_gc = 0;

				// T4P_DEBUG_FISH=2 prints every bite, 1 one in thirty frames.
				if ((uint32_t)GlobalCounter - last_gc >= 30 || T4P_GETENV("T4P_DEBUG_FISH")[0] == '2') {
					last_gc = (uint32_t)GlobalCounter;
					fprintf(stderr, "FISH: gc=%u fish %d bites, Lara's hit points %d; fish at (%d,%d,%d) room %d phase %s water %d; "
					        "Lara's box x %d..%d y %d..%d z %d..%d, Lara at y %d water_status %d vehicle %d\n",
					        (uint32_t)GlobalCounter, index, (int32_t)lara_item->hit_points, f->pos.x_pos, f->pos.y_pos, f->pos.z_pos,
					        FRoom(f), f->flags < 8 ? fish_phase_names[f->flags] : "?", water_h, box[0], box[1], box[2], box[3], box[4], box[5],
					        lara_item->pos.y_pos, (int32_t)lara.water_status, (int32_t)lara.vehicle);
					fflush(stderr);
				}
			}
		}
	}

	// T4P_DEBUG_FISH=3: every frame of a fish that jumps or lies on the ground (log 1018).
	if (FishTrace() && T4P_GETENV("T4P_DEBUG_FISH")[0] == '3' && f->flags >= FISH_JUMP_OUT && f->flags <= FISH_DYING_ON_GROUND) {
		fprintf(stderr, "FISH: gc=%u fish %d %s at (%d,%d,%d) room %d in_water %d water %d floor %d speed %d fallspeed %d tempo %d\n",
		        (uint32_t)GlobalCounter, index, fish_phase_names[f->flags], f->pos.x_pos, f->pos.y_pos, f->pos.z_pos, FRoom(f),
		        (int32_t)in_water, water_h, height, (int32_t)f->speed, (int32_t)f->fallspeed, FTempo(f));
		fflush(stderr);
	}

	FSetTempo(f, FTempo(f) - 1);
}

// ---------------------------------------------------------------------------
// Drawing (0x100ce540 / 0x100ce40a)
// ---------------------------------------------------------------------------

void NGDrawFish(SCARAB_STRUCT* f) {
	if (!objects[FISH_EMITTER].loaded) {
		return;
	}

	const int32_t type = (FFlag(f) & FISH_MASK_MESH) >> 5;
	int16_t roll = 0;

	if (f->flags == FISH_DEATH_ON_GROUND) {
		// On its side - which one, the DLL takes from bit 2 of the record's ADDRESS.
		const uint32_t address = 0x80EBE0 + (uint32_t)(f - Scarabs) * 0x1a;

		roll = (address & 4) ? 0x4000 : -0x4000;
	}

	if (f->flags == FISH_DYING_ON_GROUND) {
		roll = (int16_t)((GetRandomControl() & 0x7ff) - 0x3ff);   // the control generator, in the draw routine: the DLL's
	}

	phd_PushMatrix();
	phd_TranslateAbs(f->pos.x_pos, f->pos.y_pos, f->pos.z_pos);
	phd_RotYXZ(f->pos.y_rot, f->pos.x_rot, roll);
	phd_PutPolygons_train(meshes[objects[FISH_EMITTER].mesh_index + 2 * type], 0);
	phd_PopMatrix();
}

// ---------------------------------------------------------------------------
// Clearing
// ---------------------------------------------------------------------------

int32_t NGFishCount() {
	int32_t count = 0;

	for (int32_t i = 0; i < MAX_SCARABS; i++) {
		if (Scarabs[i].On == NG_SWARM_FISH) {
			count++;
		}
	}

	return count;
}

void NGClearFish() {
	for (int32_t i = 0; i < MAX_SCARABS; i++) {
		if (Scarabs[i].On == NG_SWARM_FISH) {
			Scarabs[i].On = 0;
		}
	}
}

// Flipeffect 343 (0x100a5b6a): the manual's FISH_TYPE list.
void NGFishClearType(int32_t type) {
	int32_t cleared = 0;

	for (int32_t i = 0; i < MAX_SCARABS; i++) {
		SCARAB_STRUCT* f = &Scarabs[i];

		if (f->On != NG_SWARM_FISH) {
			continue;
		}

		const int32_t flag = FFlag(f);
		bool clear = false;

		switch (type) {
			case 0:   // all fish
				clear = true;
				break;
			case 1:   // predator fish
				clear = (flag & FISH_ATTACK) != 0;
				break;
			case 2:   // good fish
				clear = (flag & FISH_ATTACK) == 0;
				break;
			case 3:   // piranha
				clear = (flag & FISH_MASK_MESH) == 0x00;
				break;
			case 4:   // clown fish
				clear = (flag & FISH_MASK_MESH) == 0x20;
				break;
			case 5:   // butterfly fish
				clear = (flag & FISH_MASK_MESH) == 0x40;
				break;
			case 6:   // angel fish
				clear = (flag & FISH_MASK_MESH) == 0x60;
				break;
		}

		if (clear) {
			f->On = 0;
			cleared++;
		}
	}

	if (FishTrace()) {
		int32_t beetles = 0;

		for (int32_t i = 0; i < MAX_SCARABS; i++) {
			beetles += Scarabs[i].On == 1;
		}

		fprintf(stderr, "FISH: gc=%u flipeffect 343 type %d cleared %d fish, %d left (and %d little beetles)\n", (uint32_t)GlobalCounter, type, cleared, NGFishCount(), beetles);
		fflush(stderr);
	}
}

// ---------------------------------------------------------------------------
// Savegame: chunk 0x803E, TRNG's StrSalvaFish (18 bytes)
//   +0 x / 2   +2 y / 2   +4 z / 2   +6 OrientH   +8 OrientV   +0xa IndicePivot
//   +0xb the record's own number   +0xc Room   +0xd FlagFish   +0xe SpeedH
//   +0x10 SpeedV (one byte)   +0x11 TipoFase
// ---------------------------------------------------------------------------

static inline void FishPut16(uint8_t* p, int32_t v) {
	p[0] = (uint8_t)(v & 0xff);
	p[1] = (uint8_t)((v >> 8) & 0xff);
}

static inline uint16_t FishGet16(const uint8_t* p) {
	return (uint16_t)(p[0] | (p[1] << 8));
}

int32_t NGFishWriteSaveRecords(uint8_t* out, int32_t max_records) {
	int32_t count = 0;

	for (int32_t i = 0; i < MAX_SCARABS && count < max_records; i++) {
		const SCARAB_STRUCT* f = &Scarabs[i];

		if (f->On != NG_SWARM_FISH) {
			continue;
		}

		uint8_t* r = out + count * NG_FISH_SAVE_RECORD_SIZE;

		FishPut16(r + 0x0, f->pos.x_pos >> 1);
		FishPut16(r + 0x2, f->pos.y_pos >> 1);
		FishPut16(r + 0x4, f->pos.z_pos >> 1);
		// CORRECTED (log 928): the DLL's writer takes the two angles as BYTES
		// (`movsx cx, byte ptr [fish + 0xe]`, 0x100685cb / 0x100685dc), so a
		// load on the original turns every fish to within 1.4 degrees of north.
		// The field is a word and its reader takes the word.
		FishPut16(r + 0x6, f->pos.y_rot);
		FishPut16(r + 0x8, f->pos.x_rot);
		r[0xa] = (uint8_t)FPivot(f);
		r[0xb] = (uint8_t)i;
		r[0xc] = (uint8_t)FRoom(f);
		r[0xd] = (uint8_t)FFlag(f);
		FishPut16(r + 0xe, f->speed);
		r[0x10] = (uint8_t)(f->fallspeed & 0xff);
		r[0x11] = f->flags;
		count++;
	}

	return count;
}

// The reader (0x100b30bf) puts each record into the first free place and
// renumbers the pivots as it goes: a record that was its own pivot becomes
// the pivot of the records that follow it.
static int32_t fish_restore_pivot = 0;

void NGFishRestoreBegin() {
	fish_restore_pivot = 0;
}

void NGFishRestoreRecord(const uint8_t* r) {
	int32_t slot = -1;

	for (int32_t i = 0; i < MAX_SCARABS; i++) {
		if (!Scarabs[i].On) {
			slot = i;
			break;
		}
	}

	if (slot == -1) {
		return;   // the DLL writes behind the array here
	}

	SCARAB_STRUCT* f = &Scarabs[slot];
	const int32_t flag = r[0xd];

	if (!(flag & FISH_NO_BRANCO) && r[0xb] == r[0xa]) {
		fish_restore_pivot = slot;
	}

	if (flag & FISH_NO_BRANCO) {
		fish_restore_pivot = slot;
	}

	f->On = NG_SWARM_FISH;
	f->pos.x_pos = (int32_t)FishGet16(r + 0x0) << 1;
	f->pos.y_pos = (int32_t)(int16_t)FishGet16(r + 0x2) << 1;
	f->pos.z_pos = (int32_t)FishGet16(r + 0x4) << 1;
	f->pos.y_rot = (int16_t)FishGet16(r + 0x6);
	f->pos.x_rot = (int16_t)FishGet16(r + 0x8);
	f->pos.z_rot = 0;
	f->room_number = 0;
	FSetFlag(f, flag);
	FSetPivot(f, fish_restore_pivot);
	FSetRoom(f, r[0xc]);
	FSetTempo(f, 0xf);
	f->flags = r[0x11] & 7;
	f->speed = (int16_t)FishGet16(r + 0xe);
	f->fallspeed = (int8_t)r[0x10];
}

#if T4P_LEGACY_SAVES
// ---------------------------------------------------------------------------
// A save from before log 928
// ---------------------------------------------------------------------------

// Such a save holds an emitter that was running as a BARE record (the slot had
// no save_flags then, and no fish). The word says it had been switched on -
// AddActiveItem sets the triggered bit, which is what makes the record - so it
// is switched on here and emits its shoal, as it would have then. An emitter
// the level file starts is running already.
void NGFishEmitterTriggeredInOldSave(int16_t item_number) {
	ITEM_INFO* item = &items[item_number];

	if (item->active) {
		return;
	}

	item->flags |= IFL_CODEBITS;
	AddActiveItem(item_number);
	item->status = ITEM_ACTIVE;

	Log(1, "sgRestoreLevelData: fish emitter %d was switched on in a save from before the fish were built (log 928) - it starts now",
	    (int32_t)item_number);
}
#endif

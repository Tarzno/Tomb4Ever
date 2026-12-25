// The submarine in this file is transcribed from FLEP's C patches - the source Plugin_FlexiblePatcher ships (patches.cpp, version 20),
// by ChocolateFan, LoreRaider and Krys, GPL-3.0. No Plugin_FLEP of an installed game has it. (Log 1317)
//
// Lara's animations are those of TR3's UPV, and the submarine's own mirror them: 0 and 1 she dies, 5 it waits, 9 she gets off at the
// surface, 10 and 11 on, 12 off under water, 13 on, 17 she picks something up. JUMP drives, UP and DOWN steer it down and up, ROLL gets
// off, ACTION fires a harpoon of the crossbow's.
//
// In a savegame its record ends with its SUBINFO (SaveVehicle / RestoreVehicle, at exe 0x459F93 / 0x45AD68, where the minecart and the
// quad bike have theirs); nothing seats Lara again after loading.

#include "../../../tomb4/pch.h"
#include "submarine.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>

#include "../../../specific/3dmath.h"
#include "../../../specific/file.h"
#include "../../../specific/function_stubs.h"
#include "../../../specific/function_table.h"
#include "../../../specific/gamemain.h"
#include "../../../specific/input.h"
#include "../../../specific/specificfx.h"
#include "../../../tomb4/tomb4plus/t4plus_objects.h"
#include "../../camera.h"
#include "../../collide.h"
#include "../../control.h"
#include "../../delstuff.h"
#include "../../draw.h"
#include "../../effect2.h"
#include "../../effects.h"
#include "../../gameflow.h"
#include "../../health.h"
#include "../../items.h"
#include "../../lara.h"
#include "../../lara1gun.h"
#include "../../lara_states.h"
#include "../../larafire.h"
#include "../../laraflar.h"
#include "../../laraswim.h"
#include "../../objects.h"
#include "../../pickup.h"
#include "../../sound.h"
#include "../../sphere.h"
#include "../../tomb4fx.h"
#include "../../trng/trng.h"
#include "../../trng/trng_flep_triggers.h"
#include "../../trng/trng_script_parser.h"

enum SUB_STATES {
	SS_DEATH = 0, SS_GETOFF_SURFACE = 2, SS_MOVE = 4, SS_WAIT = 5, SS_GETON = 8, SS_GETOFF = 9, SS_PICKUP = 10,
};
enum { SUB_ON = 1, SUB_AT_SURFACE = 2 };                   // SUBINFO::Flags
enum { SUB_AIR_BUBBLES = 1, SUB_LOCKED = 2 };              // its item_flags[0], of actions 2 - 5

static const int32_t SUB_FLOAT_PITCH = 9100;               // 50 degrees: how it floats at the surface
static const int32_t SUB_MAX_PITCH = 14560;
static const int32_t SUB_MIN_WATER = 384;
static const int32_t MAX_SUBMARINES = 16;
static const int16_t LARA_SURFACE_TREAD_ANIM = 110, LARA_SURFACE_ANIM = 114, LARA_UWDEATH_ANIM = 124;

// ---------------------------------------------------------------------------------------------------------------------------
// The script's records
// ---------------------------------------------------------------------------------------------------------------------------

struct SUBMARINE {
	// CUST_FLEP_SUB
	int16_t slot = -1, rider = -1;                         // the submarine's, and the one that holds Lara's animations
	int32_t max_speed = 0x400000, max_sprint = 0x740000;
	int16_t responsive = 1;
	int16_t suit_collision = 0;
	int16_t pickup = 0, pickup_frame = 18;
	// _WAKE; a mesh 0 = none, here and below
	int16_t mesh_wake[2] = {1, 2}, smooth_wake = 1, tint = 1, mesh_mist[2] = {3, 0};
	// _GEAR
	int16_t mesh_lamp = 4, mesh_gun = 3, mesh_wing[2] = {1, 2}, mesh_fan[2] = {3, 0};
	// _MISC
	int16_t death_release = 1, surface_dismount = 1, sfx_start = -1, sfx_stop = -1, start_frame_underwater = 30, start_frame_surface = 15;
	int16_t surface_depth = 338;                           // how deep under the surface it floats
	// _BREATH
	int16_t sfx_breath = -1, sfx_clash = -1, clash_breath = 1, no_air_breath = 1, clash_speed = 100;
	// _FX
	int16_t mesh_engine = 7, sprite_air = -1, sprite_engine[2] = {-1, -1}, sfx_loop = -1, sfx_engine = -1;
};

struct SUBMARINE_RECORDS {
	std::array<SUBMARINE, MAX_SUBMARINES> sub;
	std::string plugin;                                    // whose records they are: the setup asks whether that plugin runs
};
static std::map<int32_t, SUBMARINE_RECORDS> records;        // by level: a plugin's [Title] record is the title's alone

static std::array<SUBMARINE, MAX_SUBMARINES> subs;          // this level's
static int8_t sub_of_slot[NUMBER_OBJECTS];                  // -1 = no submarine

// The meshes that turn, in the order in which the drawing takes their angles from the SUBINFO.
enum SUB_JOINT { LEFT_WING, RIGHT_WING, FAN };
static struct { int32_t count; SUB_JOINT joint[4]; } joints[MAX_SUBMARINES];

static_assert(sizeof(SUBINFO) == 28, "FLEP's submarine writes its SUBINFO, pack(1)");

struct SUB_WAKE_POINT {
	int32_t x[2], y[2], z[2];
	uint8_t life;
};
static SUB_WAKE_POINT wake[32][2];                          // [..][0] behind the left wing, [1] the right one
static uint8_t wake_head[2], wake_shade;
static int16_t wake_item = NO_ITEM;
static int32_t max_speed = 0x400000;                        // SPRINT raises it
static uint8_t breath;
static int16_t breath_count, breath_delay = 16;
static int8_t hit_count;                                    // frames until the next knock is heard
static int8_t gun_side;

static bool Trace() {
	static const bool on = T4P_GETENV("T4P_DEBUG_SUBMARINE") != nullptr;
	return on;
}

bool SubmarineCustomize(int32_t level, const char* plugin, int32_t category, const int16_t* words, int32_t count) {
	if (!NGIsFlepPluginName(plugin) || category < 14 || category > 19)
		return false;
	if (count < 1 || words[0] == -1)
		return true;
	// The source writes at any index the script gives.
	if (words[0] < 1 || words[0] > MAX_SUBMARINES) {
		NGLog(NG_LOG_TYPE_ERROR, "%s: Customize= category %d of level %d names submarine %d (1 - %d) - left out", plugin, category, level, words[0], MAX_SUBMARINES);
		return true;
	}

	SUBMARINE_RECORDS& r = records[level];
	SUBMARINE& s = r.sub[words[0] - 1];
	r.plugin = plugin;

	if (category == 14) {
		if (count > 3 && words[3] != -1)
			s.max_speed = words[3] * 0x10000;
		if (count > 4 && words[4] != -1)
			s.max_sprint = words[4] * 0x10000;
	}

	int16_t* const field[6][9] = {
		{ nullptr, &s.slot, &s.rider, nullptr, nullptr, &s.responsive, &s.suit_collision, &s.pickup, &s.pickup_frame },
		{ nullptr, &s.mesh_wake[0], &s.mesh_wake[1], &s.smooth_wake, &s.tint, &s.mesh_mist[0], &s.mesh_mist[1] },
		{ nullptr, &s.mesh_lamp, &s.mesh_gun, &s.mesh_wing[0], &s.mesh_wing[1], &s.mesh_fan[0], &s.mesh_fan[1] },
		{ nullptr, &s.death_release, &s.surface_dismount, &s.sfx_start, &s.sfx_stop, &s.start_frame_underwater, &s.start_frame_surface, &s.surface_depth },
		{ nullptr, &s.sfx_breath, &s.sfx_clash, &s.clash_breath, &s.no_air_breath, &s.clash_speed },
		{ nullptr, &s.mesh_engine, &s.sprite_air, &s.sprite_engine[0], &s.sprite_engine[1], &s.sfx_loop, &s.sfx_engine } };

	for (int32_t i = 1; i < count && i < 9; i++) {
		if (words[i] != -1 && field[category - 14][i])
			*field[category - 14][i] = words[i];
	}
	return true;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Getting on
// ---------------------------------------------------------------------------------------------------------------------------

bool IsSubmarine(const ITEM_INFO* item) {
	return item->object_number >= 0 && item->object_number < NUMBER_OBJECTS && sub_of_slot[item->object_number] >= 0;
}

bool IsOnSubmarine() {
	return lara.vehicle != NO_ITEM && IsSubmarine(&items[lara.vehicle]);
}

bool IsOnSubmarineNumber(int32_t number) {
	return IsOnSubmarine() && sub_of_slot[items[lara.vehicle].object_number] == number;
}

static const SUBMARINE& Kind(const ITEM_INFO* item) {
	return subs[sub_of_slot[item->object_number]];
}

static int32_t RiderAnim(const SUBMARINE& kind) {
	return lara_item->anim_number - objects[kind.rider].anim_index;
}

static int32_t RiderFrame() {
	return lara_item->frame_number - anims[lara_item->anim_number].frame_base;
}

static bool RiderAnimEnds() {
	return lara_item->frame_number == anims[lara_item->anim_number].frame_end;
}

static void SetAnim(ITEM_INFO* item, int32_t animation, int16_t state) {
	item->anim_number = (int16_t)animation;
	item->frame_number = anims[item->anim_number].frame_base;
	item->current_anim_state = state;
	item->goal_anim_state = state;
}

static void MirrorRiderAnim(ITEM_INFO* item, const SUBMARINE& kind) {
	item->anim_number = lara_item->anim_number + objects[kind.slot].anim_index - objects[kind.rider].anim_index;
	item->frame_number = lara_item->frame_number + anims[item->anim_number].frame_base - anims[lara_item->anim_number].frame_base;
}

static void ShowLamp(ITEM_INFO* item, bool on) {
	if (const int16_t mesh = Kind(item).mesh_lamp) {
		if (on)
			item->mesh_bits |= 1u << mesh;
		else
			item->mesh_bits &= ~(1u << mesh);
	}
}

// Nobody is on it any more.
static void SwitchOff(ITEM_INFO* item) {
	SUBINFO* sub = (SUBINFO*)item->data;
	SetAnim(item, objects[Kind(item).slot].anim_index + 5, SS_WAIT);
	ShowLamp(item, false);
	sub->Flags &= ~SUB_ON;
	sub->Vel = 0;
	sub->Rot = 0;
	sub->RotX = 0;
}

static void Park(ITEM_INFO* item) {
	SwitchOff(item);
	lara.vehicle = NO_ITEM;
	lara.IsMoving = 0;                                     // on her way to a pickup; the original goes on pulling her there
}

static void InitialiseSubmarine(int16_t item_number) {
	ITEM_INFO* item = &items[item_number];
	// The savegame code writes a BIKEINFO or JEEPINFO too when the author's slot is the motorbike's or the jeep's, as the exe does.
	const size_t size = std::max({ sizeof(SUBINFO), sizeof(BIKEINFO), sizeof(JEEPINFO) });
	item->data = game_malloc((int32_t)size);
	memset(item->data, 0, size);
	SetAnim(item, objects[Kind(item).slot].anim_index + 5, SS_WAIT);
	AddActiveItem(item_number);
	item->flags |= IFL_CODEBITS;
	item->status = ITEM_ACTIVE;
	ShowLamp(item, false);
}

static void PutAwayFlare() {
	if (lara.gun_type == WEAPON_FLARE) {
		CreateFlare(FLARE_ITEM, 0);
		undraw_flare_meshes();
		lara.flare_control_left = 0;
		lara.gun_type = WEAPON_NONE;
		lara.request_gun_type = WEAPON_NONE;
	}
}

static void TakeSeat(int16_t item_number) {
	ITEM_INFO* item = &items[item_number];
	lara.vehicle = item_number;
	wake_item = item_number;
	max_speed = Kind(item).max_speed;
	PutAwayFlare();
	lara_item->pos.x_pos = item->pos.x_pos;
	lara_item->pos.y_pos = item->pos.y_pos;
	lara_item->pos.z_pos = item->pos.z_pos;
	lara_item->pos.y_rot = item->pos.y_rot;

	// From here on she changes rooms with the submarine. The original leaves her in the room she comes from until it next does so.
	if (lara_item->room_number != item->room_number)
		ItemNewRoom(lara.item_number, item->room_number);
}

static bool GetOnSubmarine(int16_t item_number, COLL_INFO* coll) {
	ITEM_INFO* item = &items[item_number];

	if (!(input & IN_ACTION) || lara.gun_status != LG_NO_ARMS || lara_item->gravity_status)
		return false;

	// It is driven in the water alone: the original lets a wading Lara get on, and nothing ever moves her again.
	if (lara.water_status != LW_UNDERWATER && lara.water_status != LW_SURFACE)
		return false;

	if (!TestBoundsCollide(item, lara_item, coll->radius) || !TestCollision(item, lara_item))
		return false;

	int16_t room_number = item->room_number;
	FLOOR_INFO* floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	return GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos) >= -32000;
}

static void SubmarineCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll) {
	if (l->hit_points < 0 || lara.vehicle != NO_ITEM)
		return;

	if (!GetOnSubmarine(item_number, coll)) {
		ObjectCollision(item_number, l, coll);
		return;
	}

	const bool afloat = l->current_anim_state == AS_SURFTREAD || l->current_anim_state == AS_SURFSWIM;
	TakeSeat(item_number);
	SetAnim(l, objects[Kind(&items[item_number]).rider].anim_index + (afloat ? 10 : 13), SS_GETON);
	AnimateItem(l);

	if (Trace())
		fprintf(stderr, "SUBMARINE: gc=%u Lara gets on item %d %s\n", (uint32_t)GlobalCounter, item_number, afloat ? "at the surface" : "under water");
}

void SubmarineGetOnNow(int16_t item_number) {
	// The original seats a dead Lara too.
	if (lara.vehicle != NO_ITEM || lara_item->hit_points <= 0 || lara.gun_status != LG_NO_ARMS || lara_item->gravity_status)
		return;

	if (item_number < 0 || item_number >= level_items || !IsSubmarine(&items[item_number]) || !items[item_number].data)
		return;

	const SUBMARINE& kind = Kind(&items[item_number]);
	TakeSeat(item_number);
	lara.water_status = LW_UNDERWATER;
	SetAnim(lara_item, objects[kind.rider].anim_index + 13, SS_GETON);
	lara_item->frame_number = anims[lara_item->anim_number].frame_end;
	AnimateItem(lara_item);
	((SUBINFO*)items[item_number].data)->Flags |= SUB_ON;

	if (Trace())
		fprintf(stderr, "SUBMARINE: gc=%u a trigger puts Lara on item %d\n", (uint32_t)GlobalCounter, item_number);
}

// ---------------------------------------------------------------------------------------------------------------------------
// Getting off
// ---------------------------------------------------------------------------------------------------------------------------

static bool SubmarineCanGetOff(const ITEM_INFO* item) {
	const SUBINFO* sub = (const SUBINFO*)item->data;

	if (lara.current_xvel || lara.current_zvel || sub->Vel || (sub->Flags & SUB_AT_SURFACE && item->pos.x_rot != SUB_FLOAT_PITCH) ||
	        item->item_flags[0] & SUB_LOCKED)
		return false;

	// There must be room for her a sector behind it.
	const int32_t rad = (BLOCK_SIZE * phd_cos(item->pos.x_rot)) >> W2V_SHIFT;
	const int16_t back = item->pos.y_rot + 0x8000;
	const int32_t x = item->pos.x_pos + ((rad * phd_sin(back)) >> W2V_SHIFT);
	const int32_t y = item->pos.y_pos - ((BLOCK_SIZE * phd_sin(item->pos.x_rot)) >> W2V_SHIFT);
	const int32_t z = item->pos.z_pos + ((rad * phd_cos(back)) >> W2V_SHIFT);

	int16_t room_number = item->room_number;
	FLOOR_INFO* floor = GetFloor(x, y, z, &room_number);
	const int32_t h = GetHeight(floor, x, y, z);

	if (h == NO_HEIGHT || y > h)
		return false;

	const int32_t c = GetCeiling(floor, x, y, z);
	return c != NO_HEIGHT && h - c >= 256 && y >= c;
}

// She floats where the animation has brought her.
static void LaraLeaves(ITEM_INFO* item, int16_t animation, int16_t state, int16_t water_status) {
	PHD_VECTOR pos = {};
	GetLaraJointPos(&pos, LMX_HIPS);
	lara_item->pos.x_pos = pos.x;
	lara_item->pos.y_pos = pos.y;
	lara_item->pos.z_pos = pos.z;
	SetAnim(lara_item, animation, state);
	lara_item->fallspeed = 0;
	lara_item->gravity_status = 0;
	lara_item->pos.x_rot = 0;
	lara_item->pos.z_rot = 0;
	lara.water_status = water_status;
	lara.gun_status = LG_NO_ARMS;
	Park(item);

	if (Trace())
		fprintf(stderr, "SUBMARINE: gc=%u Lara is off, animation %d at (%d,%d,%d), health %d\n", (uint32_t)GlobalCounter, (int32_t)animation,
		        lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos, (int32_t)lara_item->hit_points);
}

void SubmarineGetOffNow(int16_t ocb) {
	if (!IsOnSubmarine() || lara.gun_status != LG_NO_ARMS || lara.current_xvel || lara.current_zvel)
		return;

	ITEM_INFO* item = &items[lara.vehicle];

	// Not while she picks something up. The original asks the submarine's own state, which is never that one, and she loses the item.
	if (lara_item->current_anim_state == SS_PICKUP)
		return;

	const AIOBJECT* ai = std::find_if(AIObjects, AIObjects + nAIObjects, [ocb](const AIOBJECT& a) {
		return a.object_number == LARA_START_POS && a.trigger_flags == ocb; });

	if (ai == AIObjects + nAIObjects)
		return;

	lara_item->pos.x_pos = ai->x;
	lara_item->pos.y_pos = ai->y;
	lara_item->pos.z_pos = ai->z;
	lara_item->pos.y_rot = ai->y_rot;
	SetAnim(lara_item, LARA_ANIM_TREAD, AS_TREAD);
	lara_item->fallspeed = 0;
	lara_item->gravity_status = 0;
	lara_item->pos.x_rot = 0;
	lara_item->pos.z_rot = 0;

	if (lara_item->room_number != ai->room_number)
		ItemNewRoom(lara.item_number, ai->room_number);

	lara.water_status = LW_UNDERWATER;
	Park(item);

	if (Trace())
		fprintf(stderr, "SUBMARINE: gc=%u a trigger takes Lara off to start position %d at (%d,%d,%d)\n", (uint32_t)GlobalCounter, (int32_t)ocb, ai->x, ai->y, ai->z);
}

// ---------------------------------------------------------------------------------------------------------------------------
// The ride
// ---------------------------------------------------------------------------------------------------------------------------

static int32_t TowardsZero(int32_t value, int32_t step) {
	return value > 0 ? std::max(value - step, 0) : std::min(value + step, 0);
}

// Picking something up from the submarine. True while she reaches for it.
static bool SubmarinePickup(ITEM_INFO* sub) {
	static int16_t bounds[12] = { -512, 512, -512, 512, -512, 512, -8190, 8190, -8190, 8190, -8190, 8190 };
	static PHD_VECTOR place = { 0, -200, -350 };
	const SUBMARINE& kind = Kind(sub);
	int16_t roomies[32];
	int32_t room_count = 0;
	bool reaches = false;
	roomies[room_count++] = sub->room_number;

	if (const int16_t* door = room[sub->room_number].door) {
		for (int32_t i = *door++; i > 0 && room_count < 32; i--, door += 16) {
			if (std::find(roomies, roomies + room_count, *door) == roomies + room_count)
				roomies[room_count++] = *door;
		}
	}

	for (int32_t i = 0; i < room_count; i++) {
		int16_t next;

		for (int16_t item_number = room[roomies[i]].item_number; item_number != NO_ITEM; item_number = next) {
			ITEM_INFO* item = &items[item_number];
			next = item->next_item;

			if (!item->collidable || item->status == ITEM_INVISIBLE || item->object_number == FLARE_ITEM || item->object_number == BURNING_TORCH_ITEM ||
			        objects[item->object_number].collision != PickUpCollision)
				continue;

			const int32_t dx = sub->pos.x_pos - item->pos.x_pos;
			const int32_t dy = sub->pos.y_pos - item->pos.y_pos;
			const int32_t dz = sub->pos.z_pos - item->pos.z_pos;

			if (dx <= -2048 || dx >= 2048 || dz <= -2048 || dz >= 2048 || dy <= -2048 || dy >= 2048)
				continue;

			const PHD_3DPOS lies = item->pos;
			const bool hers = lara.GeneralPtr == (uint32_t)item_number;
			item->pos.x_rot = -4550;
			item->pos.y_rot = sub->pos.y_rot;
			item->pos.z_rot = 0;

			if ((input & IN_ACTION && lara_item->current_anim_state == SS_WAIT && TestLaraPosition(bounds, item, sub)) || (lara.IsMoving && hers)) {
				if (TestLaraPosition(bounds, item, sub)) {
					reaches = true;

					if (MoveLaraPosition(&place, item, sub)) {
						SetAnim(lara_item, objects[kind.rider].anim_index + 17, SS_PICKUP);
						lara.IsMoving = 0;
					}

					lara.GeneralPtr = item_number;
				} else if (lara.IsMoving && hers) {
					lara.IsMoving = 0;
				}
			} else if (hers && lara_item->current_anim_state == SS_PICKUP && RiderFrame() == kind.pickup_frame) {
				AddDisplayPickup(item->object_number);

				if (!(item->trigger_flags & 0xC0)) {
					KillItem(item_number);
				} else {
					item->item_flags[3] = 1;
					item->flags |= IFL_TRIGGERED;
					item->status = ITEM_INVISIBLE;
				}
			}

			item->pos.x_rot = lies.x_rot;
			item->pos.y_rot = lies.y_rot;
			item->pos.z_rot = lies.z_rot;
		}
	}

	return reaches;
}

// How hard its two engines work: the bubbles behind them and their sound.
static void SubmarineEngines(ITEM_INFO* item, SUBINFO* sub) {
	const SUBMARINE& kind = Kind(item);
	const int16_t work = (int16_t)(16 * item->speed + abs(sub->RotX >> 16));
	const int16_t turn = std::clamp<int16_t>((int16_t)((8 * sub->Rot) >> 16), -0x1C0, 0x1C0);

	sub->EngineVel[0] = std::min<int16_t>(work + 2 * std::max<int16_t>(turn, 0), 1536);
	sub->EngineVel[1] = std::min<int16_t>(work - 2 * std::min<int16_t>(turn, 0), 1536);

	if (kind.sfx_engine != -1 && (sub->EngineVel[0] || sub->EngineVel[1])) {
		const int32_t vol = std::min((sub->EngineVel[0] + sub->EngineVel[1]) >> 6, 31);
		SoundEffect(kind.sfx_engine, &item->pos, (vol << 8) | SFX_SETVOL | SFX_ALWAYS);
	}
}

// True while she reaches for a pickup.
static bool SubmarineUserInput(ITEM_INFO* item) {
	ITEM_INFO* l = lara_item;
	SUBINFO* sub = (SUBINFO*)item->data;
	const SUBMARINE& kind = Kind(item);
	const int16_t state = l->current_anim_state;

	if (l->hit_points < 0)
		sub->Flags &= ~SUB_ON;

	SubmarineEngines(item, sub);

	const int32_t anim = RiderAnim(kind);

	switch (state) {
	case SS_DEATH:

		if (kind.death_release && (!anim || anim == 1) && RiderAnimEnds()) {
			LaraLeaves(item, LARA_UWDEATH_ANIM, AS_UWDEATH, LW_UNDERWATER);
			l->frame_number = anims[LARA_UWDEATH_ANIM].frame_base + 18;
		}

		break;

	case SS_GETOFF_SURFACE:

		if (kind.surface_dismount && item->pos.x_rot > 0)
			item->pos.x_rot = std::max(item->pos.x_rot - 182, 0);

		if (anim == 9 && RiderAnimEnds()) {
			const int32_t wh = GetWaterHeight(l->pos.x_pos, l->pos.y_pos, l->pos.z_pos, l->room_number);
			lara.water_surface_dist = -(wh == NO_HEIGHT ? NO_HEIGHT : l->pos.y_pos - wh);
			LaraLeaves(item, kind.surface_dismount ? LARA_SURFACE_TREAD_ANIM : LARA_SURFACE_ANIM, AS_SURFTREAD, LW_SURFACE);

			if (kind.surface_dismount && wh != NO_HEIGHT)
				l->pos.y_pos = wh + 1;

			UpdateLaraRoom(l, 0);
			lara.torso_x_rot = 0;
			lara.torso_y_rot = 0;
			lara.head_x_rot = 0;
			lara.head_y_rot = 0;
		}

		break;

	case SS_MOVE:
	case SS_WAIT: {
		if (l->hit_points <= 0) {
			l->goal_anim_state = SS_DEATH;
			break;
		}

		const int32_t turn = (state == SS_MOVE ? 0x400000 : 0x200000) + (kind.responsive ? 0x100000 : 0);

		if (input & IN_LEFT)
			sub->Rot -= turn;
		else if (input & IN_RIGHT)
			sub->Rot += turn;

		if (sub->Flags & SUB_AT_SURFACE) {
			if (item->pos.x_rot > SUB_FLOAT_PITCH)
				item->pos.x_rot = std::max(item->pos.x_rot - 182, SUB_FLOAT_PITCH);
			else
				item->pos.x_rot = std::min(item->pos.x_rot + 182, SUB_FLOAT_PITCH);
		} else if (input & IN_FORWARD) {
			sub->RotX -= 0x16C0000;
		} else if (input & IN_BACK) {
			sub->RotX += 0x16C0000;
		}

		if (state == SS_MOVE) {
			if (input & IN_JUMP) {
				if (sub->Flags & SUB_AT_SURFACE && input & IN_FORWARD && item->pos.x_rot > -2730) {   // it dives
					item->pos.x_rot -= 546;
					sub->RotX -= 0x16C0000;
				}

				sub->Vel += 0x40000;

				if (input & IN_SPRINT)
					max_speed += 0x40000;
			} else {
				l->goal_anim_state = SS_WAIT;
			}
		} else if (sub->Flags & SUB_ON) {
			if (input & IN_ROLL && SubmarineCanGetOff(item)) {
				l->goal_anim_state = sub->Flags & SUB_AT_SURFACE ? SS_GETOFF_SURFACE : SS_GETOFF;
				sub->Flags &= ~SUB_ON;

				if (kind.sfx_loop != -1)
					StopSoundEffect(kind.sfx_loop);
				if (kind.sfx_stop != -1)
					SoundEffect(kind.sfx_stop, &item->pos, SFX_ALWAYS);
			} else if (input & IN_JUMP) {
				l->goal_anim_state = SS_MOVE;
			}
		}

		break;
	}

	case SS_GETON:

		// It rights itself for the surface. One that floats upright already (she was taken off it, or died) tips over in the original.
		if (anim == 11) {
			item->pos.x_rot = std::max<int16_t>(item->pos.x_rot, std::min(item->pos.x_rot + 182, SUB_FLOAT_PITCH));
			item->pos.y_pos += 4;
		}

		if (anim == 11 || anim == 13) {
			if (kind.sfx_start != -1 && RiderFrame() == (anim == 11 ? kind.start_frame_surface : kind.start_frame_underwater))
				SoundEffect(kind.sfx_start, &item->pos, SFX_ALWAYS);

			if (RiderAnimEnds())
				sub->Flags |= SUB_ON;
		}

		break;

	case SS_GETOFF:

		if (anim == 12 && RiderAnimEnds()) {
			LaraLeaves(item, LARA_ANIM_TREAD, AS_TREAD, LW_UNDERWATER);
			UpdateLaraRoom(l, 0);
		}

		break;
	}

	// A normal speed above the sprint's (a script that raises the first alone) counts for both. In the original the limit then jumps
	// between the two from frame to frame.
	if (max_speed > kind.max_speed)
		max_speed -= 0x18000;

	max_speed = std::clamp(max_speed, kind.max_speed, std::max(kind.max_sprint, kind.max_speed));

	sub->Vel = std::clamp(TowardsZero(sub->Vel, 0x18000), -max_speed, max_speed);
	sub->Rot = std::clamp(TowardsZero(sub->Rot, kind.responsive ? 0x200000 : 0x100000), -0x1C00000, 0x1C00000);
	sub->RotX = std::clamp(TowardsZero(sub->RotX, 0xB60000), -0x16C0000, 0x16C0000);

	return kind.pickup && (sub->Flags & (SUB_ON | SUB_AT_SURFACE)) == SUB_ON && SubmarinePickup(item);
}

static int16_t CurrentDies(int16_t velocity) {
	const int32_t v = abs(velocity);
	const int16_t left = velocity - (velocity >> (v > 16 ? 4 : v > 8 ? 3 : 2));
	return abs(left) < 4 ? 0 : left;
}

static void SubmarineCurrent(ITEM_INFO* item) {
	if (lara.current_active) {
		const OBJECT_VECTOR& sink = camera.fixed[lara.current_active - 1];
		const int32_t angle = (((int32_t)mGetAngle(sink.x, sink.z, lara_item->pos.x_pos, lara_item->pos.z_pos) - 0x4000) >> 4) & 0xFFF;
		lara.current_xvel += (int16_t)((((sink.data * rcossin_tbl[2 * angle]) >> 2) - lara.current_xvel) >> 4);
		lara.current_zvel += (int16_t)((((sink.data * rcossin_tbl[2 * angle + 1]) >> 2) - lara.current_zvel) >> 4);
	} else {
		lara.current_xvel = CurrentDies(lara.current_xvel);
		lara.current_zvel = CurrentDies(lara.current_zvel);

		if (!lara.current_xvel && !lara.current_zvel)
			return;
	}

	item->pos.x_pos += lara.current_xvel >> 8;
	item->pos.z_pos += lara.current_zvel >> 8;
	lara.current_active = 0;
}

static void FireHarpoon(ITEM_INFO* item) {
	int16_t* ammo = get_current_ammo_pointer(WEAPON_CROSSBOW);

	if (!*ammo)
		return;

	PHD_VECTOR muzzle = { gun_side ? 22 : -22, 24, 230 };
	GetJointAbsPosition(item, &muzzle, Kind(item).mesh_gun);
	PHD_3DPOS pos = {};
	pos.x_pos = muzzle.x;
	pos.y_pos = muzzle.y;
	pos.z_pos = muzzle.z;
	pos.x_rot = item->pos.x_rot;
	pos.y_rot = item->pos.y_rot;
	FireCrossbow(&pos);
	gun_side ^= 1;

	// Paid after the shot: FireCrossbow fires nothing when the store is empty, and in the original, which pays first, the last harpoon
	// is gone without a shot.
	if (*ammo != -1)
		--*ammo;
}

static void SubmarineBackgroundCollision(ITEM_INFO* item) {
	const SUBMARINE& kind = Kind(item);
	SUBINFO* sub = (SUBINFO*)item->data;
	const PHD_3DPOS before = item->pos;
	bool hit = false;

	COLL_INFO coll = {};
	coll.bad_pos = -NO_HEIGHT;
	coll.bad_neg = -200;
	coll.bad_ceiling = 200;
	coll.old.x = item->pos.x_pos;
	coll.old.y = item->pos.y_pos;
	coll.old.z = item->pos.z_pos;
	coll.radius = 300;
	coll.enable_baddie_push = 1;
	lara.move_angle = item->pos.y_rot;
	coll.facing = item->pos.y_rot;

	if (kind.suit_collision)
		GetCollisionInfo(&coll, item->pos.x_pos, item->pos.y_pos + 100, item->pos.z_pos, item->room_number, 200);
	else
		GetCollisionInfo(&coll, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, 400);

	ShiftItem(item, &coll);

	switch (coll.coll_type) {
	case CT_FRONT:
		hit = true;

		if (item->pos.x_rot > 4550)
			item->pos.x_rot += 182;
		else if (item->pos.x_rot < -4550)
			item->pos.x_rot -= 182;
		else
			sub->Vel = 0;

		break;

	case CT_TOP:

		if (item->pos.x_rot >= -8190) {
			hit = true;
			item->pos.x_rot -= 364;
		}

		break;

	case CT_TOP_FRONT:
		hit = true;
		sub->Vel = 0;
		break;

	case CT_LEFT:
		hit = true;
		item->pos.y_rot += 364;
		break;

	case CT_RIGHT:
		hit = true;
		item->pos.y_rot -= 364;
		break;

	case CT_CLAMP:                                          // no knock is heard
		sub->Vel = 0;
		break;
	}

	if (coll.mid_floor != NO_HEIGHT && coll.mid_floor < 0) {
		hit = true;
		item->pos.y_pos += coll.mid_floor;
		item->pos.x_rot += 364;
	}

	const bool moved = before.x_pos != item->pos.x_pos || before.y_pos != item->pos.y_pos || before.z_pos != item->pos.z_pos ||
	                   before.x_rot != item->pos.x_rot || before.y_rot != item->pos.y_rot;

	if (moved && hit && !hit_count && item->speed > kind.clash_speed) {
		if (kind.sfx_clash != -1)
			SoundEffect(kind.sfx_clash, &item->pos, ((GetRandomControl() << 9) + 0x800000) | SFX_SETPITCH | SFX_ALWAYS);

		hit_count = 30;

		if (kind.clash_breath && breath < 96)
			breath += 16;

		if (Trace())
			fprintf(stderr, "SUBMARINE: gc=%u a knock (%d) at speed %d, breath %d\n", (uint32_t)GlobalCounter, (int32_t)coll.coll_type, (int32_t)item->speed, breath);
	}
}

// Lara in her suit: the harder she breathes, the louder, higher and sooner.
static void SubmarineBreathing(ITEM_INFO* item) {
	static const uint8_t volume[8] = { 4, 5, 6, 8, 11, 14, 18, 23 };

	if (++breath_count < breath_delay)
		return;

	const int32_t effort = std::min<int32_t>(breath, 127) & 0x70;
	const int16_t sfx = Kind(item).sfx_breath;

	if (sfx != -1 && lara_item->hit_points > 0)
		SoundEffect(sfx, &item->pos, (((effort << 8) + 0x8000) << 8) | (volume[effort >> 4] << 8) | SFX_ALWAYS | SFX_SETPITCH | SFX_SETVOL);

	breath_count = (int16_t)(-40 - (30 * (128 - effort) >> 7));

	if (breath) {
		breath = (uint8_t)std::max(breath - (breath > 128 ? 16 : 4), 0);
		breath_delay = 0;
	} else if (breath_delay < 16) {
		breath_delay += 2;
	}
}

bool SubmarineControl() {
	const int16_t item_number = lara.vehicle;
	ITEM_INFO* item = &items[item_number];
	SUBINFO* sub = (SUBINFO*)item->data;
	const SUBMARINE& kind = Kind(item);
	const PHD_VECTOR before = { item->pos.x_pos, item->pos.y_pos, item->pos.z_pos };

	const bool reaches = SubmarineUserInput(item);
	item->speed = (int16_t)(sub->Vel >> 16);
	item->pos.x_rot = (int16_t)std::clamp((int32_t)(int16_t)(item->pos.x_rot + (sub->RotX >> 16)), -SUB_MAX_PITCH, SUB_MAX_PITCH);
	item->pos.y_rot += sub->Rot >> 16;
	item->pos.z_rot = (int16_t)(sub->Rot >> 12);
	item->pos.x_pos += (phd_cos(item->pos.x_rot) * ((item->speed * phd_sin(item->pos.y_rot)) >> W2V_SHIFT)) >> W2V_SHIFT;
	item->pos.y_pos -= (item->speed * phd_sin(item->pos.x_rot)) >> W2V_SHIFT;
	item->pos.z_pos += (phd_cos(item->pos.x_rot) * ((item->speed * phd_cos(item->pos.y_rot)) >> W2V_SHIFT)) >> W2V_SHIFT;

	if (lara.vehicle == NO_ITEM)
		return false;

	if (kind.no_air_breath && lara.air < 0 && breath < 251)
		breath += 4;

	SubmarineCurrent(item);
	SubmarineBackgroundCollision(item);
	SubmarineBreathing(item);

	const auto& turning = joints[sub_of_slot[item->object_number]];

	for (int32_t i = 0; i < turning.count; i++) {
		const int32_t dive = sub->RotX >> 13;
		sub->joint_rotation[i] = turning.joint[i] == FAN ? sub->FanRot : (int16_t)(turning.joint[i] == LEFT_WING ? item->pos.z_rot + dive : dive - item->pos.z_rot);
	}

	int16_t room_number = item->room_number;
	FLOOR_INFO* floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	int32_t wd = GetWaterDepth(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, room_number);

	if (!(room[room_number].flags & ROOM_UNDERWATER) || wd == NO_HEIGHT || wd < SUB_MIN_WATER) {
		item->pos.x_pos = before.x;
		item->pos.y_pos = before.y;
		item->pos.z_pos = before.z;
		room_number = item->room_number;
		floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
		wd = GetWaterDepth(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, room_number);
	}

	item->floor = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

	if (room_number != item->room_number) {
		ItemNewRoom(item_number, room_number);
		ItemNewRoom(lara.item_number, room_number);
	}

	TestTriggers(trigger_index, 1, 0);
	TestTriggers(trigger_index, 0, 0);

	// The key that reaches for an item fires nothing. The original keeps the gun quiet while she picks it up, but not on the way there.
	if (kind.mesh_gun && lara_item->current_anim_state != SS_PICKUP && !reaches && input & IN_ACTION && sub->Flags & SUB_ON && !sub->WeaponTimer) {
		FireHarpoon(item);
		sub->WeaponTimer = 15;
	}

	bool surface = false;

	if (wd != NO_HEIGHT && wd != 0x7FFF) {
		const int32_t wh = GetWaterHeight(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, room_number);

		if (wh != NO_HEIGHT && wh - item->pos.y_pos >= -kind.surface_depth) {
			surface = true;
			item->pos.y_pos = wh + kind.surface_depth;

			if (!(sub->Flags & SUB_AT_SURFACE))
				SoundEffect(SFX_LARA_BREATH, &lara_item->pos, SFX_ALWAYS);
		}
	}

	sub->Flags = (int8_t)(surface ? sub->Flags | SUB_AT_SURFACE : sub->Flags & ~SUB_AT_SURFACE);
	lara.water_status = surface ? LW_SURFACE : LW_UNDERWATER;

	lara_item->pos = item->pos;

	// A script gave Lara an animation that is none of the submarine's: as on the other vehicles she keeps it, off it (log 762).
	if (!T4PlusRiderAnimMirrors(kind.slot, kind.rider)) {
		Log(1, "SubmarineControl: Lara's animation %d is not one of the submarine's rider set (from %d) - a script moved her off it; dismounting",
		    (int32_t)lara_item->anim_number, (int32_t)objects[kind.rider].anim_index);
		NGLaraAnimWatchReport("SubmarineControl guard");
		lara.gun_status = LG_NO_ARMS;
		Park(item);
		return false;
	}

	AnimateItem(lara_item);

	if (sub->Flags & SUB_ON && kind.sfx_loop != -1)
		SoundEffect(kind.sfx_loop, &item->pos, (item->speed << 16) | 0x1000000 | SFX_SETPITCH | SFX_ALWAYS);

	if (T4PlusRiderAnimMirrors(kind.slot, kind.rider))
		MirrorRiderAnim(item, kind);

	camera.target_elevation = surface ? -10920 : 0;

	if (kind.surface_dismount) {
		if (lara_item->current_anim_state == SS_GETOFF_SURFACE)
			camera.target_elevation = std::max(-4004 - item->pos.x_rot, -10920);
		else if (lara_item->current_anim_state == SS_GETON)
			camera.target_elevation = std::min(-4004 + item->pos.x_rot, 0);

		camera.flags = 1;
	}

	if (Trace())
		fprintf(stderr, "SUBMARINE: gc=%u item=%d pos=(%d,%d,%d) room=%d rot=(%d,%d,%d) floor=%d water=%d Vel=%#x/%#x Rot=%#x RotX=%#x fan=%d flags=%#x engines=(%d,%d) "
		        "current=(%d,%d) state=%d anim=%d frame=%d hp=%d air=%d breath=%d ammo=%d joints=(%d,%d,%d,%d)\n",
		        (uint32_t)GlobalCounter, item_number, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, (int32_t)item->room_number, (int32_t)item->pos.x_rot,
		        (int32_t)item->pos.y_rot, (int32_t)item->pos.z_rot, item->floor, wd, (int32_t)sub->Vel, max_speed, (int32_t)sub->Rot, (int32_t)sub->RotX,
		        (int32_t)sub->FanRot, (uint32_t)(uint8_t)sub->Flags, (int32_t)sub->EngineVel[0], (int32_t)sub->EngineVel[1], (int32_t)lara.current_xvel,
		        (int32_t)lara.current_zvel, (int32_t)lara_item->current_anim_state, RiderAnim(kind), RiderFrame(), (int32_t)lara_item->hit_points, (int32_t)lara.air,
		        (int32_t)breath, (int32_t)*get_current_ammo_pointer(WEAPON_CROSSBOW), (int32_t)sub->joint_rotation[0], (int32_t)sub->joint_rotation[1],
		        (int32_t)sub->joint_rotation[2], (int32_t)sub->joint_rotation[3]);

	return true;
}

void SubmarineStopLoopingSounds() {
	if (!IsOnSubmarine())
		return;

	const SUBMARINE& kind = Kind(&items[lara.vehicle]);

	if (kind.sfx_loop != -1)
		StopSoundEffect(kind.sfx_loop);
	if (kind.sfx_engine != -1)
		StopSoundEffect(kind.sfx_engine);
}

// ---------------------------------------------------------------------------------------------------------------------------
// Mist, bubbles, lamp and wake: the item's own control, every frame, ridden or not
// ---------------------------------------------------------------------------------------------------------------------------

static void TriggerSubmarineMist(const ITEM_INFO* item, const PHD_VECTOR& pos, int32_t speed, int16_t angle) {
	SPARKS* sptr = &spark[GetFreeSpark()];

	sptr->On = 1;
	sptr->sR = 0;
	sptr->sG = 0;
	sptr->sB = 0;

	if (Kind(item).tint) {
		const uint32_t ambient = room[item->room_number].ambient;
		sptr->dR = (uint8_t)((3 * CLRR(ambient) >> 2) + 16);
		sptr->dG = (uint8_t)((3 * CLRG(ambient) >> 2) + 16);
		sptr->dB = (uint8_t)((3 * CLRB(ambient) >> 2) + 16);
	} else {
		sptr->dR = 64;
		sptr->dG = 64;
		sptr->dB = 64;
	}

	sptr->FadeToBlack = 12;
	sptr->ColFadeSpeed = (GetRandomControl() & 3) + 4;
	sptr->TransType = 2;
	sptr->extras = 0;
	sptr->Life = (GetRandomControl() & 3) + 20;
	sptr->sLife = sptr->Life;
	sptr->Dynamic = -1;
	sptr->x = (GetRandomControl() & 0xF) + pos.x - 8;
	sptr->y = (GetRandomControl() & 0xF) + pos.y - 8;
	sptr->z = (GetRandomControl() & 0xF) + pos.z - 8;
	sptr->Xvel = (int16_t)((GetRandomControl() & 0x7F) + ((speed * phd_sin(angle)) >> (W2V_SHIFT + 2)) - 64);
	sptr->Yvel = 0;
	sptr->Zvel = (int16_t)((GetRandomControl() & 0x7F) + ((speed * phd_cos(angle)) >> (W2V_SHIFT + 2)) - 64);
	sptr->Friction = 3;
	sptr->Flags = SF_DEF | SF_SCALE;

	if (GetRandomControl() & 1) {
		sptr->Flags |= SF_ROTATE;
		sptr->RotAng = GetRandomControl() & 0xFFF;

		if (GetRandomControl() & 1)
			sptr->RotAdd = -16 - (GetRandomControl() & 0xF);
		else
			sptr->RotAdd = (GetRandomControl() & 0xF) + 16;
	}

	sptr->Scalar = 3;
	sptr->Def = (uint8_t)objects[T4PlusGetDefaultSpritesSlotID()].mesh_index;
	sptr->MaxYvel = 0;
	sptr->Gravity = 0;
	sptr->dSize = (uint8_t)((GetRandomControl() & 7) + (speed >> 1) + 16);
	sptr->sSize = sptr->dSize >> 2;
	sptr->Size = sptr->sSize;
}

// The colours and the life every bubble has; it goes from one point towards another.
static SPARKS* StartBubble(const PHD_VECTOR& from, const PHD_VECTOR& to, int32_t life) {
	SPARKS* sptr = &spark[GetFreeSpark()];

	sptr->On = 1;
	sptr->sR = 32;
	sptr->sG = 32;
	sptr->sB = 32;
	sptr->dR = 160;
	sptr->dG = 160;
	sptr->dB = 160;
	sptr->ColFadeSpeed = 2;
	sptr->FadeToBlack = 6;
	sptr->TransType = 2;
	sptr->Life = (uint8_t)((GetRandomControl() & 7) + life);
	sptr->sLife = sptr->Life;
	sptr->x = (GetRandomControl() & 0x1F) + from.x - 16;
	sptr->y = (GetRandomControl() & 0x1F) + from.y - 16;
	sptr->z = (GetRandomControl() & 0x1F) + from.z - 16;
	sptr->Xvel = (int16_t)(to.x - from.x + (GetRandomControl() & 0x7F) - 64);
	sptr->Yvel = (int16_t)(to.y - from.y + (GetRandomControl() & 0x7F) - 64);
	sptr->Zvel = (int16_t)(to.z - from.z + (GetRandomControl() & 0x7F) - 64);
	sptr->Friction = 0;
	sptr->MaxYvel = 0;
	sptr->Gravity = -4 - (GetRandomControl() & 3);
	sptr->Scalar = 1;
	return sptr;
}

static void TurnBubble(SPARKS* sptr) {
	sptr->Flags = SF_SCALE | SF_DEF | SF_ROTATE;
	sptr->RotAng = GetRandomControl() & 0xFFF;
	sptr->RotAdd = (GetRandomControl() & 0xF) - 8;
}

// Action 2 lets air out of it.
static void SubmarineAirBubbles(ITEM_INFO* item) {
	const SUBMARINE& kind = Kind(item);

	if (kind.sprite_air == -1)
		return;

	PHD_VECTOR from = { 0, -192, -160 };
	GetJointAbsPosition(item, &from, kind.mesh_engine);
	PHD_VECTOR to = { 0, -192, -512 - (GetRandomControl() & 0x7F) };
	GetJointAbsPosition(item, &to, kind.mesh_engine);

	const int32_t wh = GetWaterHeight(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number);

	if (wh == NO_HEIGHT || from.y < wh + 100)
		return;

	to.y = std::max(to.y, wh + 100);

	SPARKS* sptr = StartBubble(from, to, 16);
	sptr->Def = (uint8_t)(objects[T4PlusGetDefaultSpritesSlotID()].mesh_index + kind.sprite_air);
	TurnBubble(sptr);
	sptr->Size = (uint8_t)(16 + (GetRandomControl() & 15));
	sptr->sSize = sptr->Size;
	sptr->dSize = sptr->Size << 1;
}

static void SubmarineEngineBubbles(ITEM_INFO* item, const SUBINFO* sub) {
	const SUBMARINE& kind = Kind(item);
	const int32_t wh = GetWaterHeight(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number);

	if (wh == NO_HEIGHT)
		return;

	for (int32_t engine = 0; engine < 2; engine++) {
		// In the original the right engine's bubbles rise at the left one's place while that one is out of the water.
		const int32_t x = engine ? 80 : -80;

		// The record names two sprites, not one for each engine. In the original an engine whose number has no sprite gives no bubbles.
		if ((kind.sprite_engine[0] == -1 && kind.sprite_engine[1] == -1) || !sub->EngineVel[engine])
			continue;

		PHD_VECTOR from = { x, -192, -160 };
		GetJointAbsPosition(item, &from, kind.mesh_engine);

		if (from.y < wh + 100)
			continue;

		const int32_t spread = sub->EngineVel[engine] >> 2;
		const int32_t size = sub->EngineVel[engine] >> 8;

		for (int32_t cluster = 0; cluster < 2; cluster++) {
			PHD_VECTOR to = { x, -192, -160 };

			if (spread) {
				to.x += GetRandomControl() % spread - (spread >> 1);
				to.z += GetRandomControl() % spread - (spread >> 1);
			}

			GetJointAbsPosition(item, &to, kind.mesh_engine);
			to.y = std::max(to.y, wh + 100);

			if (kind.sprite_engine[cluster] == -1)
				continue;

			SPARKS* sptr = StartBubble(from, to, 16 - size);
			sptr->Def = (uint8_t)(objects[T4PlusGetDefaultSpritesSlotID()].mesh_index + kind.sprite_engine[cluster]);

			if (cluster) {
				TurnBubble(sptr);
				sptr->Size = (uint8_t)((GetRandomControl() & 0xF) + 2 * size + 8);
				sptr->sSize = sptr->Size;
				sptr->dSize = sptr->Size << 1;
			} else {
				sptr->Flags = SF_SCALE | SF_DEF;
				sptr->dSize = (uint8_t)((GetRandomControl() & 3) + size + 4);
				sptr->Size = sptr->dSize >> 1;
				sptr->sSize = sptr->Size >> 1;
			}
		}
	}
}

// The two edges of the wake at a wing: at the wing itself (dim) and 128 beside it (bright).
static PHD_VECTOR WakeEdge(ITEM_INFO* item, int32_t side, bool bright) {
	const int32_t x = bright ? 128 : 0;
	PHD_VECTOR pos = { side ? x : -x, 0, -64 };
	GetJointAbsPosition(item, &pos, Kind(item).mesh_wake[side]);
	return pos;
}

static void SubmarineWake(ITEM_INFO* item, int32_t side) {
	SUB_WAKE_POINT* point = &wake[wake_head[side]][side];

	if (point->life)
		return;

	point->life = 32;

	for (int32_t i = 0; i < 2; i++) {
		const PHD_VECTOR pos = WakeEdge(item, side, i == 0);
		point->x[i] = pos.x;
		point->y[i] = pos.y;
		point->z[i] = pos.z;
	}

	wake_head[side] = (wake_head[side] + 1) & 0x1F;
}

static void SubmarineItemControl(int16_t item_number) {
	ITEM_INFO* item = &items[item_number];
	SUBINFO* sub = (SUBINFO*)item->data;
	const SUBMARINE& kind = Kind(item);

	if (lara.vehicle == item_number) {
		if (sub->Vel) {
			sub->FanRot += (int16_t)(sub->Vel >> 12);

			for (const int16_t mesh : kind.mesh_mist) {
				if (!mesh)
					continue;

				PHD_VECTOR pos = {};
				GetJointAbsPosition(item, &pos, mesh);
				TriggerSubmarineMist(item, pos, sub->Vel >> 16, item->pos.y_rot + 0x8000);

				if (!(GetRandomControl() & 1)) {
					PHD_3DPOS bubble = {};
					bubble.x_pos = (GetRandomControl() & 0x3F) + pos.x - 32;
					bubble.y_pos = pos.y;
					bubble.z_pos = (GetRandomControl() & 0x3F) + pos.z - 32;
					int16_t room_number = item->room_number;
					GetFloor(bubble.x_pos, bubble.y_pos, bubble.z_pos, &room_number);
					CreateBubble(&bubble, room_number, 4, 8);
				}
			}
		} else {
			sub->FanRot += 364;
		}

		if (kind.mesh_lamp) {
			if (sub->Flags & SUB_ON) {
				PHD_VECTOR from = { 0, 96, 256 }, to = { 0, 96, 16384 };
				GetJointAbsPosition(item, &from, kind.mesh_lamp);
				GetJointAbsPosition(item, &to, kind.mesh_lamp);
				LaraTorch(&from, &to, item->pos.y_rot, (31 - (GetRandomControl() & 3)) << 3);
			} else {
				bLaraTorch = 0;
			}

			ShowLamp(item, sub->Flags & SUB_ON);
		}

		if (hit_count)
			hit_count--;

		if (kind.mesh_engine) {
			if (item->item_flags[0] & SUB_AIR_BUBBLES)
				SubmarineAirBubbles(item);

			SubmarineEngineBubbles(item, sub);
		}
	} else {
		// She rode it into another level and has come back on foot. In the original its lamp burns and its engines run until she gets on.
		if (sub->Flags & SUB_ON)
			SwitchOff(item);

		AnimateItem(item);
	}

	if (wake_item == item_number) {
		if (sub->Vel && (kind.smooth_wake || !(wibble & 0xF))) {
			for (int32_t side = 0; side < 2; side++) {
				if (kind.mesh_wake[side])
					SubmarineWake(item, side);
			}
		}

		if (sub->Vel)
			wake_shade = std::min(wake_shade + 1, 16);
		else if (wake_shade)
			wake_shade--;

		for (auto& points : wake) {
			for (SUB_WAKE_POINT& point : points) {
				if (point.life)
					point.life--;
			}
		}
	}

	if (sub->WeaponTimer)
		sub->WeaponTimer--;
}

// Two ribbons of light water, each from its wing back over the points it left, one edge brighter than the other.
static void DrawSubmarineWake(ITEM_INFO* item) {
	if (wake_item == NO_ITEM || &items[wake_item] != item)
		return;

	const SUBMARINE& kind = Kind(item);
	const uint32_t ambient = room[item->room_number].ambient;

	const auto seen = [item](int32_t x, int32_t y, int32_t z) {
		x -= item->pos.x_pos;
		y -= item->pos.y_pos;
		z -= item->pos.z_pos;
		return PHD_VECTOR { (phd_mxptr[M00] * x + phd_mxptr[M01] * y + phd_mxptr[M02] * z + phd_mxptr[M03]) >> W2V_SHIFT,
		                    (phd_mxptr[M10] * x + phd_mxptr[M11] * y + phd_mxptr[M12] * z + phd_mxptr[M13]) >> W2V_SHIFT,
		                    (phd_mxptr[M20] * x + phd_mxptr[M21] * y + phd_mxptr[M22] * z + phd_mxptr[M23]) >> W2V_SHIFT };
	};
	// The colours of the two edges at a point that has `life` left.
	const auto shade = [&](int32_t life, uint32_t* dim, uint32_t* bright) {
		if (wake_shade < 16)
			life = (life * wake_shade) >> 4;

		life <<= 1;
		int32_t r = 2 * life, g = r, b = r;

		if (kind.tint) {
			r = std::min((life * (int32_t)CLRR(ambient)) >> 5, 255);
			g = std::min((life * (int32_t)CLRG(ambient)) >> 5, 255);
			b = std::min((life * (int32_t)CLRB(ambient)) >> 5, 255);
		}

		*bright = RGBA(r, g, b, 0xFF);
		*dim = RGBA(r >> 1, g >> 1, b >> 1, 0xFF);
	};

	phd_PushMatrix();
	phd_TranslateAbs(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

	for (int32_t side = 0; side < 2; side++) {
		PHD_VECTOR edge[2];                                 // the dim one, the bright one

		for (int32_t i = 0; i < 2; i++) {
			const PHD_VECTOR pos = WakeEdge(item, side, i == 1);
			edge[i] = seen(pos.x, pos.y, pos.z);
		}

		uint32_t dim, bright;
		shade(63, &dim, &bright);

		int32_t at = (wake_head[side] - 1) & 0x1F;

		for (int32_t n = 0; n < 32 && wake[at][side].life; n++, at = (at - 1) & 0x1F) {
			const SUB_WAKE_POINT& point = wake[at][side];
			const PHD_VECTOR p0 = seen(point.x[0], point.y[0], point.z[0]), p1 = seen(point.x[1], point.y[1], point.z[1]);
			uint32_t next_dim, next_bright;
			shade(point.life, &next_dim, &next_bright);

			GFXTLVERTEX* v = MyVertexBuffer;
			setXYZ4(v, edge[0].x, edge[0].y, edge[0].z, edge[1].x, edge[1].y, edge[1].z, p0.x, p0.y, p0.z, p1.x, p1.y, p1.z, clipflags);
			v[0].color = dim;
			v[1].color = bright;
			v[2].color = next_bright;
			v[3].color = next_dim;

			for (int32_t i = 0; i < 4; i++)
				v[i].specular = 0xFF000000;

			TEXTURESTRUCT tex = {};
			tex.drawtype = 2;
			AddQuadSorted(v, 0, 1, 2, 3, &tex, 1);

			dim = next_dim;
			bright = next_bright;
			edge[0] = p1;
			edge[1] = p0;
		}
	}

	phd_PopMatrix();
}

// ---------------------------------------------------------------------------------------------------------------------------

void SubmarineLevelStart() {
	memset(wake, 0, sizeof(wake));
	memset(wake_head, 0, sizeof(wake_head));
	wake_shade = 0;
	wake_item = NO_ITEM;
	max_speed = 0x400000;
	breath = 0;
	breath_count = 0;
	breath_delay = 16;
	hit_count = 0;
	gun_side = 0;
}

void SubmarineGetState(SUBMARINE_STATE* state) {
	*state = { max_speed, wake_item, breath };
}

void SubmarineSetState(const SUBMARINE_STATE* state) {
	max_speed = state->max_speed;
	wake_item = state->wake_item;
	breath = state->breath;
}

void SubmarineSetup() {
	std::fill_n(sub_of_slot, NUMBER_OBJECTS, (int8_t)-1);

	const auto found = records.find(gfCurrentLevel);
	if (found == records.end() || !NGFlepReadsCustomize(found->second.plugin.c_str(), 14))
		return;

	subs = found->second.sub;

	for (int32_t i = 0; i < MAX_SUBMARINES; i++) {
		SUBMARINE& kind = subs[i];

		if (kind.slot == -1 || kind.rider == -1)
			continue;

		// The original takes any slot.
		if (kind.slot < 0 || kind.slot >= NUMBER_OBJECTS || kind.rider < 0 || kind.rider >= NUMBER_OBJECTS || !objects[kind.slot].loaded ||
		        !objects[kind.rider].loaded) {
			NGLog(NG_LOG_TYPE_ERROR, "%s: submarine %d of level %d has slot %d and Lara's animations in slot %d, which the level does not have - left out",
			      found->second.plugin.c_str(), i + 1, (int32_t)gfCurrentLevel, kind.slot, kind.rider);
			continue;
		}

		if (sub_of_slot[kind.slot] != -1)      // the first record of a slot counts
			continue;

		sub_of_slot[kind.slot] = (int8_t)i;

		OBJECT_INFO* obj = &objects[kind.slot];
		obj->initialise = InitialiseSubmarine;
		obj->collision = SubmarineCollision;
		obj->control = SubmarineItemControl;
		obj->draw_routine = DrawAnimatingItem;
		obj->draw_routine_extra = DrawSubmarineWake;
		obj->using_drawanimating_item = 1;
		obj->save_position = 1;
		obj->save_hitpoints = 0;
		obj->save_flags = 1;
		obj->save_anim = 1;
		obj->shadow_size = 256;

		// A mesh the model does not have (the defaults want eight) does nothing; the original reads past the model.
		for (int16_t* mesh : { &kind.mesh_wake[0], &kind.mesh_wake[1], &kind.mesh_mist[0], &kind.mesh_mist[1], &kind.mesh_lamp, &kind.mesh_gun,
		                       &kind.mesh_wing[0], &kind.mesh_wing[1], &kind.mesh_fan[0], &kind.mesh_fan[1], &kind.mesh_engine }) {
			if (*mesh < 0 || *mesh >= obj->nmeshes)
				*mesh = 0;
		}

		// The drawing takes one angle for each turning mesh, in the order of the meshes, a tilt before a roll. The original's count leaves
		// out the other fan: of two, the second one never turns.
		joints[i].count = 0;
		const auto turns = [&](SUB_JOINT joint, int32_t mesh, int32_t axis) {
			joints[i].joint[joints[i].count++] = joint;
			bones[obj->bone_index + 4 * (mesh - 1)] |= axis;
		};

		for (int32_t mesh = 1; mesh < obj->nmeshes; mesh++) {
			if (kind.mesh_wing[1] == mesh)
				turns(RIGHT_WING, mesh, X_ROTATION_FLAG);
			else if (kind.mesh_wing[0] == mesh)
				turns(LEFT_WING, mesh, X_ROTATION_FLAG);

			if (kind.mesh_fan[0] == mesh || kind.mesh_fan[1] == mesh)
				turns(FAN, mesh, Z_ROTATION_FLAG);
		}

		if (Trace())
			fprintf(stderr, "SUBMARINE: level %d submarine %d is slot %d (%d meshes), Lara's animations %d, speed %#x / %#x, wake %d %d, mist %d %d, lamp %d, gun %d, %d turning "
			        "meshes, engine %d\n",
			        (int32_t)gfCurrentLevel, i + 1, kind.slot, obj->nmeshes, kind.rider, kind.max_speed, kind.max_sprint, kind.mesh_wake[0], kind.mesh_wake[1],
			        kind.mesh_mist[0], kind.mesh_mist[1], kind.mesh_lamp, kind.mesh_gun, joints[i].count, kind.mesh_engine);
	}
}

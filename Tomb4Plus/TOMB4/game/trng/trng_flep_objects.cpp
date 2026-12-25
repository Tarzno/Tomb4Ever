// Transcribed from FLEP's C patches - the source Plugin_FlexiblePatcher ships (patches.cpp, version 20), by ChocolateFan, LoreRaider
// and Krys, GPL-3.0. The lift doors, the bridges and the sprites read the same in every source the games ship, the springboard, the
// trapdoors, the bats, the spinning blade and the train in the few that have them (tools/by_log/s1312/versions.py).
#include "../../tomb4/pch.h"
#include "trng_flep_objects.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>

#include "../camera.h"
#include "../collide.h"
#include "../control.h"
#include "../door.h"
#include "../draw.h"
#include "../effect2.h"
#include "../effects.h"
#include "../gameflow.h"
#include "../init.h"
#include "../items.h"
#include "../lara.h"
#include "../lara_states.h"
#include "../moveblok.h"
#include "../objects.h"
#include "../sound.h"
#include "../sphere.h"
#include "../traps.h"
#include "../../specific/3dmath.h"
#include "../../specific/file.h"
#include "../../specific/function_stubs.h"
#include "../../specific/lighting.h"
#include "../../specific/output.h"
#include "../../tomb4/tomb4plus/t4plus_objects.h"
#include "trng.h"
#include "trng_flep_patches.h"
#include "trng_flep_triggers.h"
#include "trng_script_parser.h"

enum {
	FLEP_BRIDGE_FLAT = 1, FLEP_BRIDGE_TILT1 = 2, FLEP_BRIDGE_TILT2 = 3,
	FLEP_LIFT_DOORS1 = 4, FLEP_LIFT_DOORS2 = 5,
	FLEP_SPRITE1 = 6, FLEP_SPRITE16 = 21,
	FLEP_ROLLINGBALL1 = 22, FLEP_ROLLINGBALL16 = 37,
	FLEP_TRAPDOOR1 = 38, FLEP_TRAPDOOR16 = 53,
	FLEP_TRAIN1 = 54, FLEP_TRAIN16 = 69,
	FLEP_SPRINGBOARD1 = 70, FLEP_SPRINGBOARD16 = 85,
	FLEP_SPINNING_BLADE1 = 86, FLEP_SPINNING_BLADE16 = 101,
};

static bool Trace() {
	static const bool on = T4P_GETENV("T4P_DEBUG_FLEP_OBJECTS") != nullptr;
	return on;
}

// ---------------------------------------------------------------------------------------------------------------------------
// The script's records
// ---------------------------------------------------------------------------------------------------------------------------

// How Lara dies by a blade: it meets her with its edge (she stands within a click of its middle line) or with a spike, from the front
// or from behind; or it does not run towards her at all.
enum { BLADE_FRONT, BLADE_BACK, SPIKE_FRONT, SPIKE_BACK, BLADE_DEATHS };

struct FLEP_BLADE {
	int16_t sound = -1;
	int16_t health = 100;                                  // what each frame of contact costs
	int16_t collision = 0;                                 // it turns before a step or a steep slope, not only at a wall
	int16_t fall = 0;                                      // it falls where the floor drops, instead of being set down there
	int16_t distance = 1536;                               // what the animation that stops it covers
	int16_t animation[BLADE_DEATHS] = {-1, -1, -1, -1};    // Lara's
	int16_t meshswap[BLADE_DEATHS + 1] = {-1, -1, -1, -1, -1};   // the last: any other way
};

static const int32_t MAX_BAT_EMITTERS = 16;
struct FLEP_BAT_SLOTS { int16_t emitter = -1, mesh = -1, sound = -1; };

struct FLEP_TRAIN {
	int16_t sound = -1;
	int16_t animation = -1;                                // Lara's death
	int16_t camera_distance = 8192;                        // how far ahead of the train the camera then stands
};

struct FLEP_OBJECT_RECORDS {
	int16_t lift_doors_sound = -1;                         // sfx_lift_doors
	int16_t board_speed[FLEP_SPRINGBOARD16 - FLEP_SPRINGBOARD1 + 1];   // springboard_fallspeed, -1 = 240
	FLEP_BLADE blade[FLEP_SPINNING_BLADE16 - FLEP_SPINNING_BLADE1 + 1];
	FLEP_TRAIN train;
	FLEP_BAT_SLOTS bats[MAX_BAT_EMITTERS];
	std::string bats_plugin;                               // whose record it was: the installing asks whether that plugin runs
	FLEP_OBJECT_RECORDS() { for (int16_t &speed : board_speed) speed = -1; }
};
static std::map<int32_t, FLEP_OBJECT_RECORDS> records;     // by level: a plugin's [Title] record is the title's alone

bool NGFlepObjectsCustomize(int32_t level, const char *plugin, int32_t category, const int16_t *words, int32_t count) {
	if (!NGIsFlepPluginName(plugin))
		return false;
	if (category == 2) {         // CUST_FLEP_LIFT_DOORS, the sound
		if (count > 0 && words[0] != -1)
			records[level].lift_doors_sound = words[0];
		return true;
	}
	if (category == 7) {         // CUST_FLEP_TRAIN, one for all sixteen types: the sound, Lara's death, the camera's distance
		FLEP_TRAIN &t = records[level].train;
		int16_t *const field[] = {&t.sound, &t.animation, &t.camera_distance};
		for (int32_t i = 0; i < count && i < 3; i++) {
			if (words[i] != -1)
				*field[i] = words[i];
		}
		return true;
	}
	if (category == 9) {         // CUST_FLEP_SPRINGBOARD, the type, the height of the jump in clicks
		if (count < 1 || words[0] == -1)
			return true;
		// The source writes its table at any index the script gives.
		if (words[0] < FLEP_SPRINGBOARD1 || words[0] > FLEP_SPRINGBOARD16) {
			NGLog(NG_LOG_TYPE_ERROR, "%s: Customize=CUST_FLEP_SPRINGBOARD of level %d names object type %d, which is no springboard - left out",
			      plugin, level, words[0]);
			return true;
		}
		if (count > 1 && words[1] != -1) {
			if (words[1] < 0)
				NGLog(NG_LOG_TYPE_ERROR, "%s: Customize=CUST_FLEP_SPRINGBOARD of level %d has the height %d - left out", plugin, level, words[1]);
			else     // v * v = 2 * 6 (gravity) * 256 * clicks
				records[level].board_speed[words[0] - FLEP_SPRINGBOARD1] = (int16_t)phd_sqrt(3072 * words[1]);
		}
		return true;
	}
	if (category == 8) {         // CUST_FLEP_BATS, up to sixteen times: the emitter's slot, the slot of the poses, the sound
		FLEP_OBJECT_RECORDS &r = records[level];
		r.bats_plugin = plugin;
		for (int32_t i = 0; i < count && i < 3 * MAX_BAT_EMITTERS; i++) {
			if (words[i] == -1)
				continue;
			FLEP_BAT_SLOTS &b = r.bats[i / 3];
			(i % 3 == 0 ? b.emitter : i % 3 == 1 ? b.mesh : b.sound) = words[i];
		}
		return true;
	}
	if (category == 13) {        // CUST_FLEP_SPINNING_BLADE, the type, then what FLEP_BLADE holds
		if (count < 1 || words[0] == -1)
			return true;
		// Here too the source writes at any index.
		if (words[0] < FLEP_SPINNING_BLADE1 || words[0] > FLEP_SPINNING_BLADE16) {
			NGLog(NG_LOG_TYPE_ERROR, "%s: Customize=CUST_FLEP_SPINNING_BLADE of level %d names object type %d, which is no spinning blade - left out",
			      plugin, level, words[0]);
			return true;
		}
		FLEP_BLADE &b = records[level].blade[words[0] - FLEP_SPINNING_BLADE1];
		int16_t *const field[] = {nullptr, &b.sound, &b.health, &b.collision, &b.fall, &b.distance,
		                          &b.animation[BLADE_FRONT], &b.animation[BLADE_BACK], &b.animation[SPIKE_FRONT], &b.animation[SPIKE_BACK],
		                          &b.meshswap[BLADE_FRONT], &b.meshswap[BLADE_BACK], &b.meshswap[SPIKE_FRONT], &b.meshswap[SPIKE_BACK],
		                          &b.meshswap[BLADE_DEATHS]};
		for (int32_t i = 1; i < count && i < (int32_t)(sizeof(field) / sizeof(field[0])); i++) {
			if (words[i] != -1)
				*field[i] = words[i];
		}
		return true;
	}
	return false;
}

// ---------------------------------------------------------------------------------------------------------------------------
// The lift doors of TR5: one mesh, drawn narrower and narrower towards its origin. item_flags[0] is its width, 4096 shut, 0 open.
// ---------------------------------------------------------------------------------------------------------------------------

static const int16_t LIFT_DOOR_SHUT = 4096;
static const int16_t LIFT_DOOR_STEP = 256;
static int16_t lift_doors_sound = -1;

static void InitialiseLiftDoors(int16_t item_number) {
	items[item_number].item_flags[0] = LIFT_DOOR_SHUT;
	InitialiseDoor(item_number);
}

void LiftDoorsControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];
	DOOR_DATA *door = (DOOR_DATA *)item->data;

	if (!TriggerActive(item)) {
		if (item->item_flags[0] >= LIFT_DOOR_SHUT) {
			if (door->Opened) {
				ShutThatDoor(&door->d1);
				ShutThatDoor(&door->d2);
				ShutThatDoor(&door->d1flip);
				ShutThatDoor(&door->d2flip);
				door->Opened = 0;
			}
		} else {
			if (!item->item_flags[0] && lift_doors_sound != -1)
				SoundEffect(lift_doors_sound, &item->pos, SFX_DEFAULT);

			item->item_flags[0] += LIFT_DOOR_STEP;
		}
	} else {
		if (item->item_flags[0] > 0) {
			if (item->item_flags[0] == LIFT_DOOR_SHUT && lift_doors_sound != -1)
				SoundEffect(lift_doors_sound, &item->pos, SFX_DEFAULT);

			item->item_flags[0] -= LIFT_DOOR_STEP;
		}

		if (!door->Opened) {
			OpenThatDoor(&door->d1);
			OpenThatDoor(&door->d2);
			OpenThatDoor(&door->d1flip);
			OpenThatDoor(&door->d2flip);
			door->Opened = 1;
		}
	}

	if (Trace())
		fprintf(stderr, "FLEP_OBJECTS: gc=%d lift door %d width %d floor %s\n", (int32_t)GlobalCounter, item_number, item->item_flags[0],
		        door->Opened ? "open" : "shut");
}

static void DrawLiftDoors(ITEM_INFO *item) {
	int16_t *frm[2];
	int32_t rate;

	if (!item->item_flags[0])
		return;

	GetFrames(item, frm, &rate);
	phd_PushMatrix();
	phd_TranslateAbs(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
	phd_RotYXZ(item->pos.y_rot, item->pos.x_rot, item->pos.z_rot);
	const int32_t clip = S_GetObjectBounds(frm[0]);

	if (clip) {
		NGFlepVSSubject(item->object_number, 0);
		phd_TranslateRel(frm[0][6], frm[0][7], frm[0][8]);
		PHD_VECTOR scale = { item->item_flags[0] << 2, 0x4000, 0x4000 };
		ScaleCurrentMatrix(&scale);
		CalculateObjectLighting(item, frm[0]);
		phd_PutPolygons(meshes[objects[item->object_number].mesh_index], clip);
	}

	phd_PopMatrix();
}

bool NGFlepIsLiftDoor(int16_t object_number) {
	return object_number >= 0 && object_number < NUMBER_OBJECTS && objects[object_number].control == LiftDoorsControl;
}

// ---------------------------------------------------------------------------------------------------------------------------
// The springboard of TR2: Lara on its square, at its height, is thrown up
// ---------------------------------------------------------------------------------------------------------------------------

static int16_t board_speed_of_slot[NUMBER_OBJECTS];
static const int16_t BOARD_SPEED = 240;                    // 19 clicks

void SpringBoardControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!item->current_anim_state && item->pos.y_pos == lara_item->pos.y_pos &&
	        !((item->pos.x_pos ^ lara_item->pos.x_pos) & ~(BLOCK_SIZE - 1)) &&
	        !((item->pos.z_pos ^ lara_item->pos.z_pos) & ~(BLOCK_SIZE - 1)) &&
	        // CORRECTED (log 1312): a board does nothing to a Lara who rides. The original gives her the jump there too, and the vehicle,
	        // which plays the animation at her own one's place in its set, reads one from outside its table (bike.cpp, jeep.cpp: their
	        // guards against it would take her off).
	        lara.vehicle == NO_ITEM) {
		if (lara_item->hit_points <= 0)
			return;

		if (lara_item->current_anim_state == AS_BACK || lara_item->current_anim_state == AS_FASTBACK)
			lara_item->speed = -lara_item->speed;

		lara_item->fallspeed = -board_speed_of_slot[item->object_number];
		lara_item->gravity_status = 1;
		lara_item->anim_number = LARA_ANIM_FALLDOWN;
		lara_item->frame_number = anims[LARA_ANIM_FALLDOWN].frame_base;
		lara_item->current_anim_state = AS_FORWARDJUMP;
		lara_item->goal_anim_state = AS_FORWARDJUMP;
		item->goal_anim_state = 1;

		// CORRECTED (log 1312): on all fours her hands are busy. The engine frees them whenever she falls out of a crawl
		// (LaraFallen's callers); the original's board does not, and she cannot reach for an edge until she has landed.
		if (lara.gun_status == LG_HANDS_BUSY)
			lara.gun_status = LG_NO_ARMS;

		if (Trace())
			fprintf(stderr, "FLEP_OBJECTS: gc=%d springboard %d throws Lara, fallspeed %d speed %d\n", (int32_t)GlobalCounter, item_number,
			        lara_item->fallspeed, lara_item->speed);
	}

	AnimateItem(item);
}

// ---------------------------------------------------------------------------------------------------------------------------
// The trapdoors of TR1 - 3 and the drawbridges of TR2: a floor, 256 thick, over the item's square and the one before it (the way it
// faces) as long as the animation state is 0. Like a bridge it holds only over squares whose trigger names it ("they need dummy
// triggers beneath them", FLEP's manual); the room under it stays open to the eye, where TR4's own trapdoors shut the way between
// two rooms.
// ---------------------------------------------------------------------------------------------------------------------------

static bool OnOldTrapDoor(ITEM_INFO *item, int32_t x, int32_t z) {
	x >>= WALL_SHIFT;
	z >>= WALL_SHIFT;
	const int32_t ix = item->pos.x_pos >> WALL_SHIFT;
	const int32_t iz = item->pos.z_pos >> WALL_SHIFT;

	switch ((uint16_t)item->pos.y_rot) {
		case 0x0000: return x == ix && (z == iz || z == iz + 1);
		case 0x8000: return x == ix && (z == iz || z == iz - 1);
		case 0x4000: return z == iz && (x == ix || x == ix + 1);
		case 0xC000: return z == iz && (x == ix || x == ix - 1);
	}
	return false;
}

static void OldTrapDoorFloor(ITEM_INFO *item, int32_t x, int32_t y, int32_t z, int32_t *height) {
	if (OnOldTrapDoor(item, x, z) && y <= item->pos.y_pos && !item->current_anim_state && item->pos.y_pos < *height) {
		*height = item->pos.y_pos;
		OnObject = 1;
		height_type = WALL;
	}
}

static void OldTrapDoorCeiling(ITEM_INFO *item, int32_t x, int32_t y, int32_t z, int32_t *height) {
	if (OnOldTrapDoor(item, x, z) && y > item->pos.y_pos && !item->current_anim_state && item->pos.y_pos > *height)
		*height = item->pos.y_pos + CLICK_SIZE;
}

void OldTrapDoorControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];
	const int16_t before = item->current_anim_state;

	if (TriggerActive(item)) {
		if (!item->current_anim_state)
			item->goal_anim_state = 1;
	} else if (item->current_anim_state == 1) {
		item->goal_anim_state = 0;
	}

	AnimateItem(item);

	// CORRECTED (log 1313): a pushable block that stands on it falls when it opens, as from TR4's trapdoors, where TRNG hangs that on
	// OpenTrapDoor. With the original it stays in the air.
	if (!before && item->current_anim_state)
		NGWakePushablesOnTrapdoor(item, OnOldTrapDoor);

	if (Trace())
		fprintf(stderr, "FLEP_OBJECTS: gc=%d trapdoor %d state %d frame %d\n", (int32_t)GlobalCounter, item_number, item->current_anim_state,
		        item->frame_number - anims[item->anim_number].frame_base);
}

// ---------------------------------------------------------------------------------------------------------------------------
// The sprite: an object that turns to the camera and shows one of its meshes a frame, in turn. Until a trigger starts it, it stands
// there as placed, with all its meshes ("these objects must be triggered to work as sprites", FLEP's manual).
// ---------------------------------------------------------------------------------------------------------------------------

static void FlepSpriteControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];
	int16_t angles[2];

	item->mesh_bits = 1u << (item->item_flags[0] & 31);
	item->item_flags[0]++;

	if (item->item_flags[0] >= objects[item->object_number].nmeshes)
		item->item_flags[0] = 0;

	AnimateItem(item);
	phd_GetVectorAngles(camera.pos.x - camera.target.x, camera.pos.y - camera.target.y, camera.pos.z - camera.target.z, angles);
	item->pos.y_rot = angles[0];
	item->pos.x_rot = angles[1];

	if (Trace())
		fprintf(stderr, "FLEP_OBJECTS: gc=%d sprite %d mesh_bits %#x turned %d, %d\n", (int32_t)GlobalCounter, item_number, (uint32_t)item->mesh_bits,
		        item->pos.y_rot, item->pos.x_rot);
}

// ---------------------------------------------------------------------------------------------------------------------------
// The bats of TR3: they fly away and harm nobody. The emitter's OCB is their number; each mesh of the other slot is a whole bat in one
// pose. As TR4's locusts they are no items: they are not in a savegame, and an emitter that has none left in the air is gone.
// ---------------------------------------------------------------------------------------------------------------------------

static const int32_t MAX_BATS = 64;
struct FLEP_BAT {
	PHD_VECTOR pos;
	int16_t angle, speed;       // angle: 0 - 4095
	uint8_t pose, life;
	int16_t emitter;
};
static FLEP_BAT bats[MAX_BATS];
static FLEP_BAT_SLOTS bat_slots[MAX_BAT_EMITTERS];         // this level's

static const FLEP_BAT_SLOTS *BatSlots(const ITEM_INFO *item) {
	for (const FLEP_BAT_SLOTS &slots : bat_slots) {
		if (slots.emitter == item->object_number)
			return &slots;
	}
	return nullptr;
}

static bool UpdateBats(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];
	const FLEP_BAT_SLOTS *slots = BatSlots(item);
	bool on = false;

	// The camera's room is always drawn, and with the whole window.
	if (item->room_number != camera.pos.room_number)
		ItemNewRoom(item_number, camera.pos.room_number);

	for (int32_t i = 0; i < MAX_BATS; i++) {
		FLEP_BAT *bat = &bats[i];

		if (!bat->life || bat->emitter != item_number)
			continue;

		on = true;

		if (slots) {
			if (slots->sound != -1 && !(i & 3) && !(GetRandomControl() & 7)) {
				PHD_3DPOS at = {};
				at.x_pos = bat->pos.x;
				at.y_pos = bat->pos.y;
				at.z_pos = bat->pos.z;
				SoundEffect(slots->sound, &at, SFX_DEFAULT);
			}

			bat->pose = (uint8_t)((bat->pose + 1) % objects[slots->mesh].nmeshes);
		}

		bat->pos.x -= (bat->speed * rcossin_tbl[(bat->angle << 1) + 1]) >> W2V_SHIFT;
		bat->pos.y -= GetRandomControl() & 3;
		bat->pos.z += (bat->speed * rcossin_tbl[bat->angle << 1]) >> W2V_SHIFT;

		if (bat->life < 128) {
			bat->pos.y += -4 - (i >> 1);

			if (!(GetRandomControl() & 3)) {
				bat->angle = (bat->angle + (GetRandomControl() & 0xFF) - 128) & 0xFFF;
				bat->speed += GetRandomControl() & 3;
			}
		}

		bat->speed += 12;

		if (bat->speed > 300)
			bat->speed = 300;

		if (wibble & 4)
			bat->life--;
	}

	return on;
}

static void TriggerBats(int16_t item_number) {
	const ITEM_INFO *item = &items[item_number];
	const int16_t ang = ((item->pos.y_rot >> 4) - 1024) & 0xFFF;

	for (int32_t i = 0; i < item->trigger_flags && i < MAX_BATS; i++) {
		// A free place, else the bat with the least life left.
		FLEP_BAT *bat = &bats[0];

		for (int32_t j = 1; bat->life && j < MAX_BATS; j++) {
			if (bats[j].life < bat->life)
				bat = &bats[j];
		}

		bat->pos.x = (GetRandomControl() & 0x1FF) + item->pos.x_pos - 256;
		bat->pos.y = item->pos.y_pos - (GetRandomControl() & 0xFF) + 256;
		bat->pos.z = (GetRandomControl() & 0x1FF) + item->pos.z_pos - 256;
		bat->angle = ((GetRandomControl() & 0x7F) + ang - 64) & 0xFFF;
		bat->speed = (GetRandomControl() & 0x1F) + 64;
		bat->pose = GetRandomControl() & 0x3F;
		bat->life = (GetRandomControl() & 7) + 144;
		bat->emitter = item_number;
	}
}

static void FlepBatEmitterControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	// CORRECTED (log 1314): bats in the air fly on when the trigger that let them out ends - its time is over, Lara steps off its pad. In
	// the original they stop where they are and hang there for good.
	if (!TriggerActive(item) && !item->item_flags[0])
		return;

	if (!item->item_flags[0]) {
		TriggerBats(item_number);
		item->item_flags[0] = 1;
	}

	const bool on = UpdateBats(item_number);

	if (Trace()) {
		int32_t count = 0;
		const FLEP_BAT *first = nullptr;
		for (const FLEP_BAT &bat : bats) {
			if (!bat.life || bat.emitter != item_number)
				continue;
			count++;
			if (!first)
				first = &bat;
		}
		fprintf(stderr, "FLEP_OBJECTS: gc=%d bats of emitter %d: %d", (int32_t)GlobalCounter, item_number, count);
		if (first)
			fprintf(stderr, ", the first at %d, %d, %d speed %d life %d pose %d", first->pos.x, first->pos.y, first->pos.z, first->speed, first->life, first->pose);
		fprintf(stderr, "\n");
	}

	if (!on)
		KillItem(item_number);
}

static void DrawBats(ITEM_INFO *item) {
	const int32_t item_number = int32_t(item - items);
	const FLEP_BAT_SLOTS *slots = BatSlots(item);
	PHD_VECTOR middle = {0, 0, 0};
	int32_t count = 0;

	if (!slots)
		return;

	for (const FLEP_BAT &bat : bats) {
		if (!bat.life || bat.emitter != item_number)
			continue;
		middle.x += (bat.pos.x - item->pos.x_pos);
		middle.y += (bat.pos.y - item->pos.y_pos);
		middle.z += (bat.pos.z - item->pos.z_pos);
		count++;
	}

	if (!count)
		return;

	// CORRECTED (log 1314): the light where the swarm is. The original sets none, and the bats are as bright as whatever was drawn before
	// them.
	current_item = item;
	item->il.item_pos.x = item->pos.x_pos + middle.x / count;
	item->il.item_pos.y = item->pos.y_pos + middle.y / count;
	item->il.item_pos.z = item->pos.z_pos + middle.z / count;
	CalcAmbientLight(item);
	CreateLightList(item);
	NGFlepVSSubject(slots->mesh, 0);

	for (const FLEP_BAT &bat : bats) {
		if (!bat.life || bat.emitter != item_number)
			continue;
		phd_PushMatrix();
		phd_TranslateAbs(bat.pos.x, bat.pos.y, bat.pos.z);
		phd_RotY((int16_t)(bat.angle << 4));
		phd_PutPolygons(meshes[objects[slots->mesh].mesh_index + 2 * bat.pose], 0);
		phd_PopMatrix();
	}
}

void NGFlepInstallBats() {
	const auto found = records.find(gfCurrentLevel);
	if (found == records.end() || !NGFlepReadsCustomize(found->second.bats_plugin.c_str(), 8))
		return;

	for (int32_t i = 0; i < MAX_BAT_EMITTERS; i++) {
		const FLEP_BAT_SLOTS &slots = found->second.bats[i];
		if (slots.emitter == -1 || slots.mesh == -1)
			continue;
		// The original takes any slot: without the poses it divides by their number, zero.
		if (slots.emitter < 0 || slots.emitter >= NUMBER_OBJECTS || slots.mesh < 0 || slots.mesh >= NUMBER_OBJECTS ||
		        !objects[slots.mesh].loaded || objects[slots.mesh].nmeshes < 1) {
			NGLog(NG_LOG_TYPE_ERROR, "%s: the bats of slot %d take their poses from slot %d, which level %d does not have - left out",
			      found->second.bats_plugin.c_str(), slots.emitter, slots.mesh, (int32_t)gfCurrentLevel);
			continue;
		}
		bat_slots[i] = slots;
		OBJECT_INFO *obj = &objects[slots.emitter];
		obj->initialise = nullptr;
		obj->collision = nullptr;
		obj->control = FlepBatEmitterControl;
		obj->draw_routine = DrawBats;
		obj->using_drawanimating_item = 0;
		obj->save_flags = 1;

		if (Trace())
			fprintf(stderr, "FLEP_OBJECTS: level %d slot %d lets out the bats of slot %d (%d poses), sound %d\n", (int32_t)gfCurrentLevel, slots.emitter,
			        slots.mesh, objects[slots.mesh].nmeshes, slots.sound);
	}
}

// ---------------------------------------------------------------------------------------------------------------------------
// The spinning blade of TR2 and 3. Its slot's fourth animation is the one it rests in. States: 1 rests and 2 / 3 run ahead (it turns
// round when it has come to rest in 1); TR3's comes to rest in 4 at the far end, runs back as 5 and rests in 6.
// ---------------------------------------------------------------------------------------------------------------------------

static FLEP_BLADE blades[FLEP_SPINNING_BLADE16 - FLEP_SPINNING_BLADE1 + 1];   // this level's
static int8_t blade_of_slot[NUMBER_OBJECTS];

static void InitialiseSpinningBlade(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	item->anim_number = objects[item->object_number].anim_index + 3;
	item->frame_number = anims[item->anim_number].frame_base;
	item->current_anim_state = anims[item->anim_number].current_anim_state;
	item->goal_anim_state = anims[item->anim_number].current_anim_state;
}

static void SwapLaraForBlade(int16_t slot) {
	if (slot < 0 || slot >= NUMBER_OBJECTS || !objects[slot].loaded || objects[slot].nmeshes < NUM_LARA_MESHES)
		return;                     // the original reads fifteen meshes of any slot

	for (int32_t i = 0; i < NUM_LARA_MESHES; i++)
		lara.mesh_ptrs[i] = meshes[objects[slot].mesh_index + 2 * i];
}

static int16_t BladeStop(int16_t state) {
	return state == 3 ? 4 : state == 5 ? 6 : 1;
}

// Lara is dead at the blade: how she lies, and what of her.
static void BladeKillsLara(ITEM_INFO *item, const FLEP_BLADE *blade) {
	const int16_t *bounds = GetBoundsAccurate(item);
	const bool backwards = item->current_anim_state >= 5;
	const int32_t end = bounds[backwards ? 4 : 5];
	const int32_t ox = item->pos.x_pos + (end * phd_sin(item->pos.y_rot) >> W2V_SHIFT);
	const int32_t oz = item->pos.z_pos + (end * phd_cos(item->pos.y_rot) >> W2V_SHIFT);
	const int32_t x = lara_item->pos.x_pos - ox;
	const int32_t z = lara_item->pos.z_pos - oz;
	const int16_t ang = (int16_t)phd_atan(z, x);
	const int16_t angle = ang - item->pos.y_rot;
	const bool ahead = angle > -0x4000 && angle < 0x4000;

	if (ahead == backwards) {
		SwapLaraForBlade(blade->meshswap[BLADE_DEATHS]);
		return;
	}

	const int16_t facing = ang - lara_item->pos.y_rot + 0x8000;
	const bool from_front = facing > -0x4000 && facing < 0x4000;
	const int32_t beside = (x * phd_cos(item->pos.y_rot) >> W2V_SHIFT) - (z * phd_sin(item->pos.y_rot) >> W2V_SHIFT);
	const bool edge = beside > -256 && beside < 256;
	const int32_t death = edge ? (from_front ? BLADE_FRONT : BLADE_BACK) : (from_front ? SPIKE_FRONT : SPIKE_BACK);
	const int16_t anim = blade->animation[death];

	SwapLaraForBlade(blade->meshswap[death]);

	if (Trace())
		fprintf(stderr, "FLEP_OBJECTS: gc=%d spinning blade %d kills Lara, way %d, animation %d, meshes of slot %d\n", (int32_t)GlobalCounter,
		        int32_t(item - items), death, anim, blade->meshswap[death]);

	if (anim < 0 || anim >= num_anims)
		return;

	if (edge) {
		const int32_t along = (x * phd_sin(item->pos.y_rot) >> W2V_SHIFT) + (z * phd_cos(item->pos.y_rot) >> W2V_SHIFT);
		lara_item->pos.x_pos = ox + (along * phd_sin(item->pos.y_rot) >> W2V_SHIFT);
		lara_item->pos.z_pos = oz + (along * phd_cos(item->pos.y_rot) >> W2V_SHIFT);
	}

	lara_item->fallspeed = 0;
	lara_item->gravity_status = 0;
	lara_item->pos.x_rot = 0;
	lara_item->pos.z_rot = 0;
	lara_item->pos.y_rot = from_front != backwards ? item->pos.y_rot - 0x8000 : item->pos.y_rot;
	lara_item->anim_number = anim;
	lara_item->frame_number = anims[anim].frame_base;
	lara_item->current_anim_state = anims[anim].current_anim_state;
	lara_item->goal_anim_state = lara_item->current_anim_state;
}

static void SpinningBladeControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];
	const FLEP_BLADE *blade = &blades[blade_of_slot[item->object_number]];
	const int16_t state = item->current_anim_state;
	const bool runs = state != 1 && state != 4 && state != 6;
	FLOOR_INFO *floor;
	int32_t x, y, z;
	int16_t room_number;

	if (!runs) {
		if (TriggerActive(item)) {
			item->goal_anim_state = state == 4 ? 5 : state == 6 ? 3 : 2;

			if (blade->sound != -1)
				SoundEffect(blade->sound, &item->pos, SFX_DEFAULT);
		}
	} else {
		if (item->goal_anim_state == state) {
			const int32_t distance = state < 5 ? blade->distance : -blade->distance;
			x = item->pos.x_pos + (distance * phd_sin(item->pos.y_rot) >> W2V_SHIFT);
			y = item->pos.y_pos - blade->distance / 2 - 256;
			z = item->pos.z_pos + (distance * phd_cos(item->pos.y_rot) >> W2V_SHIFT);
			room_number = item->room_number;
			floor = GetFloor(x, y, z, &room_number);
			const int32_t height = GetHeight(floor, x, y, z);

			if (height == NO_HEIGHT) {
				item->goal_anim_state = BladeStop(state);
			} else if (blade->collision) {
				x = item->pos.x_pos + ((distance + item->speed) * phd_sin(item->pos.y_rot) >> W2V_SHIFT);
				z = item->pos.z_pos + ((distance + item->speed) * phd_cos(item->pos.y_rot) >> W2V_SHIFT);
				room_number = item->room_number;
				floor = GetFloor(x, y, z, &room_number);
				const int32_t next_height = GetHeight(floor, x, y, z);

				if (next_height != NO_HEIGHT && height - next_height > 5 * abs(item->speed) / 8)
					item->goal_anim_state = BladeStop(state);
			}
		}

		if (item->touch_bits) {
			lara_item->hit_points -= blade->health;
			lara_item->hit_status = 1;
			DoLotsOfBlood(lara_item->pos.x_pos, lara_item->pos.y_pos - 512, lara_item->pos.z_pos, item->speed << 1, lara_item->pos.y_rot,
			              lara_item->room_number, 2);

			if (lara_item->hit_points <= 0)
				BladeKillsLara(item, blade);
		}

		if (blade->sound != -1)
			SoundEffect(blade->sound, &item->pos, SFX_DEFAULT);
	}

	AnimateItem(item);

	x = item->pos.x_pos;
	y = item->pos.y_pos - 256;
	z = item->pos.z_pos;
	room_number = item->room_number;
	floor = GetFloor(x, y, z, &room_number);
	const int32_t below = GetHeight(floor, x, y, z);

	// CORRECTED (log 1314): inside a wall, where a script's StoppingDistance is shorter than the way its animation takes, there is no floor
	// to stand on; the original sets the blade on "no height", 32 blocks up, and it never comes down.
	if (below != NO_HEIGHT) {
		item->floor = below;

		if (!blade->fall) {
			item->pos.y_pos = item->floor;
		} else if (item->pos.y_pos >= item->floor - 256) {
			if (item->gravity_status) {
				item->gravity_status = 0;
				item->fallspeed = 0;
			}

			item->pos.y_pos = item->floor;
		} else if (!item->gravity_status) {
			item->gravity_status = 1;
			item->fallspeed = -10;
		}
	}

	if (item->room_number != room_number)
		ItemNewRoom(item_number, room_number);

	if (runs && item->current_anim_state == 1)
		item->pos.y_rot += 0x8000;

	if (Trace())
		fprintf(stderr, "FLEP_OBJECTS: gc=%d spinning blade %d state %d goal %d at %d, %d, %d room %d turned %d speed %d Lara %d\n", (int32_t)GlobalCounter,
		        item_number, item->current_anim_state, item->goal_anim_state, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, room_number,
		        item->pos.y_rot, item->speed, lara_item->hit_points);
}

// ---------------------------------------------------------------------------------------------------------------------------
// The train of TR3 (Aldwych): once triggered it runs ahead over the floor under it, until there is none, and kills Lara at a touch. It
// then brakes, and the camera waits for it on the rails. Untriggered it stands and is solid. item_flags[0]: it has started; [1]: its speed.
// ---------------------------------------------------------------------------------------------------------------------------

static const int16_t TRAIN_SPEED = 260;
static FLEP_TRAIN train;                                   // this level's

// The floor under the middle of the train, or `ahead` of it along its tilt.
static int32_t TrainTestHeight(ITEM_INFO *item, int32_t ahead) {
	const int32_t x = item->pos.x_pos + (ahead * phd_sin(item->pos.y_rot) >> W2V_SHIFT);
	const int32_t y = item->pos.y_pos - (ahead * phd_sin(item->pos.x_rot) >> W2V_SHIFT);
	const int32_t z = item->pos.z_pos + (ahead * phd_cos(item->pos.y_rot) >> W2V_SHIFT);
	int16_t room_number = item->room_number;
	FLOOR_INFO *floor = GetFloor(x, y, z, &room_number);
	return GetHeight(floor, x, y, z);
}

static void TrainCollision(int16_t item_number, ITEM_INFO *l, COLL_INFO *coll) {
	ITEM_INFO *item = &items[item_number];

	if (!TriggerActive(item)) {
		ObjectCollision(item_number, l, coll);
		return;
	}

	if (!TestBoundsCollide(item, l, coll->radius) || !TestCollision(item, l))
		return;

	SoundEffect(SFX_LARA_GENERAL_DEATH, &l->pos, SFX_ALWAYS);
	SoundEffect(SFX_LARA_FALLDEATH, &l->pos, SFX_ALWAYS);

	if (train.sound != -1)
		StopSoundEffect(train.sound);

	if (train.animation >= 0 && train.animation < num_anims) {
		l->anim_number = train.animation;
		l->frame_number = anims[l->anim_number].frame_base;
		l->current_anim_state = AS_DEATH;
	}

	l->goal_anim_state = AS_DEATH;
	l->hit_points = 0;
	l->pos.y_rot = item->pos.y_rot;
	l->gravity_status = 0;
	l->fallspeed = 0;
	l->speed = 0;
	AnimateItem(l);
	lara.gun_status = LG_HANDS_BUSY;
	lara.gun_type = WEAPON_NONE;
	lara.hit_direction = -1;
	lara.air = -1;
	item->item_flags[1] = 160;
	DoLotsOfBlood(l->pos.x_pos + (256 * phd_sin(item->pos.y_rot) >> W2V_SHIFT), l->pos.y_pos - 512,
	              l->pos.z_pos + (256 * phd_cos(item->pos.y_rot) >> W2V_SHIFT), 1024, item->pos.y_rot, l->room_number, 15);

	if (Trace())
		fprintf(stderr, "FLEP_OBJECTS: gc=%d train %d kills Lara at %d, %d, %d, animation %d\n", (int32_t)GlobalCounter, item_number,
		        l->pos.x_pos, l->pos.y_pos, l->pos.z_pos, l->anim_number);
}

// Lara is hit: the camera stands on the floor, a way ahead of the train, and looks at her.
static void TrainCamera(ITEM_INFO *item) {
	const int32_t y = item->pos.y_pos - 512;

	// CORRECTED (log 1316): where that place lies in a wall, the nearest one before the wall. The original takes "no height" for the floor
	// and sets the camera 32 blocks up inside the wall, where nothing takes it out again.
	for (int32_t distance = train.camera_distance;; distance = abs(distance) <= 256 ? 0 : distance - (distance > 0 ? 256 : -256)) {
		const int32_t x = item->pos.x_pos + (distance * phd_sin(item->pos.y_rot) >> W2V_SHIFT);
		const int32_t z = item->pos.z_pos + (distance * phd_cos(item->pos.y_rot) >> W2V_SHIFT);
		int16_t room_number = item->room_number;
		FLOOR_INFO *floor = GetFloor(x, y, z, &room_number);
		const int32_t height = GetHeight(floor, x, y, z);

		if (height == NO_HEIGHT && distance)
			continue;

		ForcedFixedCamera.x = x;
		ForcedFixedCamera.y = height;
		ForcedFixedCamera.z = z;
		ForcedFixedCamera.room_number = room_number;
		UseForcedFixedCamera = 1;

		if (Trace())
			fprintf(stderr, "FLEP_OBJECTS: gc=%d the train's camera stands %d ahead at %d, %d, %d room %d\n", (int32_t)GlobalCounter, distance, x,
			        height, z, room_number);
		return;
	}
}

static void TrainControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];

	if (!TriggerActive(item))
		return;

	if (!item->item_flags[0]) {
		item->item_flags[0] = TRAIN_SPEED;
		item->item_flags[1] = TRAIN_SPEED;
	}

	const int32_t s = phd_sin(item->pos.y_rot);
	const int32_t c = phd_cos(item->pos.y_rot);
	item->pos.x_pos += item->item_flags[1] * s >> W2V_SHIFT;
	item->pos.z_pos += item->item_flags[1] * c >> W2V_SHIFT;
	const int32_t front = TrainTestHeight(item, 5120);
	const int32_t mid = TrainTestHeight(item, 0);
	item->pos.y_pos = mid;

	if (mid == NO_HEIGHT) {
		if (Trace())
			fprintf(stderr, "FLEP_OBJECTS: gc=%d train %d has left the rails\n", (int32_t)GlobalCounter, item_number);

		KillItem(item_number);
		return;
	}

	item->pos.y_pos -= 32;
	int16_t room_number = item->room_number;
	GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);

	if (room_number != item->room_number)
		ItemNewRoom(item_number, room_number);

	// CORRECTED (log 1316): with a wall five squares ahead there is no floor to tilt towards, and it keeps its tilt. The original reckons
	// with "no height": for its last twenty frames the train rears up or dives, the more the farther its floor is from height 0.
	if (front != NO_HEIGHT)
		item->pos.x_rot = (int16_t)((mid - front) << 1);

	TriggerDynamic(item->pos.x_pos + (3072 * s >> W2V_SHIFT), item->pos.y_pos, item->pos.z_pos + (3072 * c >> W2V_SHIFT), 16, 31, 31, 31);

	if (Trace())
		fprintf(stderr, "FLEP_OBJECTS: gc=%d train %d at %d, %d, %d room %d tilt %d speed %d Lara %d at %d, %d, %d anim %d camera %d, %d, %d\n",
		        (int32_t)GlobalCounter, item_number, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number, item->pos.x_rot,
		        item->item_flags[1], lara_item->hit_points, lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos,
		        lara_item->anim_number, camera.pos.x, camera.pos.y, camera.pos.z);

	if (item->item_flags[1] == TRAIN_SPEED) {
		if (train.sound != -1)
			SoundEffect(train.sound, &item->pos, SFX_ALWAYS);

		return;
	}

	// Not at full speed: it has hit her.
	item->item_flags[1] -= 48;

	if (item->item_flags[1] < 0)
		item->item_flags[1] = 0;

	if (!UseForcedFixedCamera)
		TrainCamera(item);
}

// ---------------------------------------------------------------------------------------------------------------------------

void NGFlepObjectsLevelStart() {
	lift_doors_sound = -1;
	for (int16_t &speed : board_speed_of_slot)
		speed = BOARD_SPEED;
	for (FLEP_BAT &bat : bats)
		bat.life = 0;
	for (FLEP_BAT_SLOTS &slots : bat_slots)
		slots = FLEP_BAT_SLOTS();
}

bool NGFlepInstallObject(const char *plugin, int32_t slot, int32_t obj_type) {
	const auto found = records.find(gfCurrentLevel);
	const FLEP_OBJECT_RECORDS none, *const record = found == records.end() ? &none : &found->second;
	OBJECT_INFO *obj = &objects[slot];

	if (obj_type >= FLEP_ROLLINGBALL1 && obj_type <= FLEP_ROLLINGBALL16) {
		NGFlepSetupRollingBall(slot);
	} else if (obj_type >= FLEP_BRIDGE_FLAT && obj_type <= FLEP_BRIDGE_TILT2) {
		// "Brings back the original bridges used in TR4": tomb4.exe's six routines from 0x455340 on, not those TRNG gives its bridge slots.
		obj->initialise = nullptr;
		obj->collision = nullptr;
		obj->control = nullptr;
		obj->floor = obj_type == FLEP_BRIDGE_FLAT ? StockBridgeFlatFloor : obj_type == FLEP_BRIDGE_TILT1 ? StockBridgeTilt1Floor : StockBridgeTilt2Floor;
		obj->ceiling = obj_type == FLEP_BRIDGE_FLAT ? StockBridgeFlatCeiling : obj_type == FLEP_BRIDGE_TILT1 ? StockBridgeTilt1Ceiling : StockBridgeTilt2Ceiling;
	} else if (obj_type >= FLEP_TRAPDOOR1 && obj_type <= FLEP_TRAPDOOR16) {
		obj->initialise = nullptr;
		obj->collision = nullptr;
		obj->control = OldTrapDoorControl;
		obj->floor = OldTrapDoorFloor;
		obj->ceiling = OldTrapDoorCeiling;
		obj->save_flags = 1;
		obj->save_anim = 1;
	} else if (obj_type == FLEP_LIFT_DOORS1 || obj_type == FLEP_LIFT_DOORS2) {
		lift_doors_sound = record->lift_doors_sound;
		obj->initialise = InitialiseLiftDoors;
		obj->collision = nullptr;
		obj->control = LiftDoorsControl;
		obj->draw_routine = DrawLiftDoors;
		obj->using_drawanimating_item = 0;
		obj->save_flags = 1;
	} else if (obj_type >= FLEP_SPRINGBOARD1 && obj_type <= FLEP_SPRINGBOARD16) {
		const int16_t speed = record->board_speed[obj_type - FLEP_SPRINGBOARD1];
		board_speed_of_slot[slot] = speed == -1 ? BOARD_SPEED : speed;
		obj->initialise = nullptr;
		obj->collision = nullptr;
		obj->control = SpringBoardControl;
		obj->save_anim = 1;
		obj->save_flags = 1;
	} else if (obj_type >= FLEP_SPRITE1 && obj_type <= FLEP_SPRITE16) {
		obj->initialise = nullptr;
		obj->collision = nullptr;
		obj->control = FlepSpriteControl;
		obj->draw_routine = DrawAnimatingItem;
		obj->save_flags = 1;
		obj->save_anim = 1;
	} else if (obj_type >= FLEP_TRAIN1 && obj_type <= FLEP_TRAIN16) {
		train = record->train;
		obj->initialise = nullptr;
		obj->collision = TrainCollision;
		obj->control = TrainControl;
		obj->save_position = 1;
		obj->save_flags = 1;
		obj->save_anim = 1;
	} else if (obj_type >= FLEP_SPINNING_BLADE1 && obj_type <= FLEP_SPINNING_BLADE16) {
		blade_of_slot[slot] = (int8_t)(obj_type - FLEP_SPINNING_BLADE1);
		blades[blade_of_slot[slot]] = record->blade[blade_of_slot[slot]];
		obj->initialise = InitialiseSpinningBlade;
		obj->collision = ObjectCollision;
		obj->control = SpinningBladeControl;
		obj->save_position = 1;
		obj->save_anim = 1;
		obj->save_flags = 1;
	} else {
		return false;
	}

	if (Trace())
		fprintf(stderr, "FLEP_OBJECTS: level %d slot %d is %s's object type %d (saved: position %d hit points %d flags %d animation %d)\n",
		        (int32_t)gfCurrentLevel, slot, plugin, obj_type, obj->save_position, obj->save_hitpoints, obj->save_flags, obj->save_anim);
	return true;
}

// Portions transcribed from Plugin_ClassicInventory
// (https://github.com/jacquesmn/trng_plugin_classicinventory, release 1.2.0.0),
// Copyright (C) 2018 Jacques Niemand, GNU General Public License version 3 or
// later; adapted for Tomb4Plus in 2026. See trng_classic_inventory.h.

// ClassicInventory's compass pointers and stopwatch hands (log 1258): the meshes of
// an item's model that turn by themselves - CompassSystem, StopwatchSystem and
// TimeSystem of special.cpp, the records CUST_CINV_COMPASS (22) and
// CUST_CINV_STOPWATCH (23) of setup.cpp, the turn in render.cpp draw_item.
//
// Read in the DLLs of all five builds the games ship:
//
//                              1.1.0.0      1.1.1.0      1.2.0.0      1.2.0.1      1.2.0.2
//   setup_COMPASS (its item id)  0x10019be3   0x10019d27   0x10024c77   0x10024dc7   0x10024e37
//   its bearing function         0x10033e60   0x1003fa80   0x1003f2e0   0x1003f470   0x1003f4c0
//   customize_compass (count)    0x1002c55b   0x1002c9c1   0x100374c1   0x10037601   0x10037681
//   customize_stopwatch (count)  0x1002c706   0x1002ccd6   0x10037816   0x10037956   0x100379d6
//   the clock, 0x7FD138          0x1004044d   0x10040d6d   0x1004b92d   0x1004ba0d   0x1004baed
//
// The motion is the same in all five. What differs:
//   * the record: 1.1.0.0 has ONE pointer of six fields (no jitter, no frequency),
//     1.1.1.0 groups of eight, the 1.2 builds groups of nine (RealisticNorth);
//   * 1.1.0.0 asks for the bearing once, when the inventory opens;
//   * NORTH. The two 2019 builds turn the needle by MINUS Lara's heading - a real
//     compass, the needle keeps pointing north - and the 1.2 builds by her heading
//     (RealisticNorth's default, "TR4's simpleton mode": the needle shows where she
//     looks). So the compass of TRBiohazard, Shadow of Darkness and the Monastery
//     reads the other way round than that of every other game.

#include "../../tomb4/pch.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

#include "trng_classic_inventory.h"
#include "trng_script_parser.h"
#include "trng_triggergroup.h"
#include "trng_extra_state.h"   // ng_current_value
#include "trng.h"
#include "../../specific/3dmath.h"
#include "../control.h"
#include "../gameflow.h"
#include "../lara.h"
#include "../newinv.h"

bool NGCinvPluginIsBuild2019();   // trng_script_parser.cpp

namespace {

const int32_t ONCE = 0;   // a pointer's frequency in 1.1.0.0: the bearing as the inventory opens

struct Pointer {   // special.h CompassPointer, with its defaults
	int32_t mesh = 1;
	int32_t axis = NG_CINV_AXIS_Y;
	float attraction = 1.0f;
	float friction = 0.03f;
	float offset = 180.0f;
	int32_t jitter = 0;
	int32_t frequency = 1;
	bool realistic_north = false;
	int16_t target_group = -1;

	float velocity = 0.0f;
	float swing = 0.0f;
	float bearing = 0.0f;
	float angle = 0.0f;
};

struct Hand {
	int32_t mesh = 0;
	int32_t axis = NG_CINV_AXIS_Y;
	float angle = 0.0f;
};

struct Compass {
	int32_t level = 0;
	int16_t item = 0;
	std::vector<Pointer> pointers;
};

struct Watch {
	int32_t level = 0;
	int16_t item = 0;
	Hand hands[3];   // hour, minute, second - draw_item asks in this order
	int32_t frequency = 30;
};

std::vector<Compass> compass_records;
std::vector<Watch> watch_records;

// The items of the level the inventory is open in.
std::vector<Compass> compasses;
std::vector<Watch> watches;
bool first_update = true;

Pointer DefaultPointer() {
	Pointer p;
	p.realistic_north = NGCinvPluginIsBuild2019();
	if (NGCinvPluginHasOldActionRecord())
		p.frequency = ONCE;
	return p;
}

int32_t Trace() {
	const char *v = T4P_GETENV("T4P_DEBUG_CINV_POINTERS");
	return v ? atoi(v) : 0;
}

// core.cpp random: a generator of its own, so the game's two random sequences do not
// notice an open inventory.
std::mt19937 &Generator() {
	static std::mt19937 engine{std::random_device{}()};
	return engine;
}

float Random(float from, float to) {
	return (float)std::uniform_real_distribution<>(from, to)(Generator());
}

float ToDegrees(uint16_t angle) {
	return (float)angle / 65536.0f * 360.0f;
}

int16_t ToAngle(float degrees) {
	const float units = std::fmod(degrees, 360.0f) * 65536.0f / 360.0f;
	return (int16_t)(uint16_t)(int32_t)(units > 0.0f ? units + 0.5f : units - 0.5f);
}

float NorthBearing(bool realistic_north) {
	const int32_t heading = lara_item ? lara_item->pos.y_rot : 0;
	return ToDegrees((uint16_t)(realistic_north ? -heading : heading));
}

// special.cpp get_lara_item_bearing: a moveable of that NGLE index, else a static,
// else North.
float TargetBearing(const Pointer &p) {
	const int32_t id = ng_current_value & 0x3FFF;   // MASK_NGLE_INDEX
	int32_t x = 0, z = 0;
	const int32_t item = NGScriptItemIndex(id);
	if (item >= 0 && item < ITEM_COUNT) {
		x = items[item].pos.x_pos;
		z = items[item].pos.z_pos;
	} else if (const MESH_INFO *mesh = NGResolveStaticMesh((uint32_t)id, nullptr)) {
		x = mesh->x;
		z = mesh->z;
	} else {
		static int32_t told = -1;
		if (told != p.target_group) {
			told = p.target_group;
			NGLog(NG_LOG_TYPE_PRINT, "ClassicInventory: TriggerGroup %d left %d in CurrentValue, which is no object of this level - the compass points north",
			      (int32_t)p.target_group, ng_current_value);
		}
		return NorthBearing(p.realistic_north);
	}
	if (!lara_item || (x == 0 && z == 0))
		return 0.0f;

	int32_t lara_x = lara_item->pos.x_pos, lara_z = lara_item->pos.z_pos;
	if (p.jitter > 0) {
		const int32_t jx = lara_x + (int32_t)Random((float)-p.jitter, (float)p.jitter);
		const int32_t jz = lara_z + (int32_t)Random((float)-p.jitter, (float)p.jitter);
		if (jx >= 0) lara_x = jx;
		if (jz >= 0) lara_z = jz;
	}
	const uint16_t direction = (uint16_t)(mGetAngle(lara_x, lara_z, x, z) + 0x4000);
	if (Trace())
		fprintf(stderr, "CINV_TARGET: group %d names %d -> %s %d at (%d,%d), seen from (%d,%d): direction %d, Lara faces %d\n", (int32_t)p.target_group, id,
		        item >= 0 ? "item" : "static", item, x, z, lara_x, lara_z, (int32_t)direction, (int32_t)(uint16_t)lara_item->pos.y_rot);
	return ToDegrees(direction) + ToDegrees((uint16_t)-lara_item->pos.y_rot);
}

float Bearing(const Pointer &p) {
	if (p.target_group < 0)
		return NorthBearing(p.realistic_north);
	const NG_TRIGGER_GROUP *group = NGGetTriggerGroupOrEmpty((uint32_t)p.target_group);
	if (group && group->data_size > 0)
		NGTriggerGroupFunction((uint32_t)p.target_group, TRIGGER_GROUP_EXECUTION_MULTIPLE);
	return TargetBearing(p);
}

void StepPointer(Pointer &p, uint32_t frames) {
	if (first_update || (p.frequency > 0 && frames % (uint32_t)p.frequency == 0))
		p.bearing = Bearing(p) - p.offset;

	if (p.friction == 1.0f) {
		p.swing = 0.0f;
	} else {
		p.velocity += -p.attraction * sinf(p.swing * (float)(M_PI / 180.0));
		p.swing += p.velocity;
		p.velocity *= 1.0f - p.friction;
	}
	p.angle = p.bearing + p.swing;
}

// TimeSystem::update and StopwatchSystem::update: the game's clock, which runs on
// while the inventory is open. The hands turn against the needle (draw_item negates them).
void StepWatch(Watch &w, uint32_t frames) {
	if (!first_update && frames % (uint32_t)w.frequency != 0)
		return;
	float ms = (float)((double)frames / (double)0.03f);
	const float hours = ms / 3600000.0f;
	ms = (float)((int32_t)ms % 3600000);
	const float minutes = ms / 60000.0f;
	ms = (float)((int32_t)ms % 60000);
	const float seconds = ms / 1000.0f;

	w.hands[0].angle = hours / 12.0f * 360.0f;
	w.hands[1].angle = minutes / 60.0f * 360.0f;
	w.hands[2].angle = seconds / 60.0f * 360.0f;
}

} // namespace

void NGCinvReadCompassRecord(int32_t level, int16_t inv_index, const int16_t *words, int32_t count) {
	const bool build110 = NGCinvPluginHasOldActionRecord();
	const bool build111 = !build110 && NGCinvPluginIsBuild2019();
	const int32_t fields = build110 ? 6 : build111 ? 8 : 9;
	if (count < 1 + fields) {
		NGLog(NG_LOG_TYPE_PRINT, "ClassicInventory: level %d: CUST_CINV_COMPASS with %d arguments - this build of the plugin ignores a record of fewer than %d",
		      level, count, 1 + fields);
		return;
	}

	Compass c;
	c.level = level;
	c.item = inv_index;
	for (int32_t at = 1; at < count; at += fields) {
		int16_t w[9];
		for (int32_t k = 0; k < 9; k++)
			w[k] = (k < fields && at + k < count) ? words[at + k] : (int16_t)-1;   // IGNORE

		Pointer p = DefaultPointer();
		if (w[0] >= 0) p.mesh = w[0];
		if (w[1] >= 0) p.axis = w[1];
		if (w[2] >= 0) p.attraction = (float)w[2] / 100.0f;
		if (w[3] >= 0) p.friction = (float)(w[3] < 100 ? w[3] : 100) / 100.0f;
		if (w[4] >= 0) p.offset = (float)(w[4] < 360 ? w[4] : 360);
		if (build110) {
			p.target_group = w[5];
		} else {
			if (w[5] >= 0) p.jitter = w[5];
			if (w[6] > 0) p.frequency = w[6];
			if (!build111) p.realistic_north = w[7] == 1;   // CINV_TRUE
			p.target_group = w[build111 ? 7 : 8];
		}
		c.pointers.push_back(p);
		if (build110)
			break;
	}
	compass_records.push_back(c);
}

void NGCinvReadStopwatchRecord(int32_t level, int16_t inv_index, const int16_t *words, int32_t count) {
	if (count < 8) {
		NGLog(NG_LOG_TYPE_PRINT, "ClassicInventory: level %d: CUST_CINV_STOPWATCH with %d arguments - the plugin ignores a record of fewer than 8", level, count);
		return;
	}
	Watch w;
	w.level = level;
	w.item = inv_index;
	for (int32_t i = 0; i < 3; i++) {
		if (words[1 + 2 * i] >= 0) w.hands[i].mesh = words[1 + 2 * i];
		if (words[2 + 2 * i] >= 0) w.hands[i].axis = words[2 + 2 * i];
	}
	if (words[7] > 0)   // the 2019 builds take a 0 too, and divide by it
		w.frequency = words[7];
	watch_records.push_back(w);
}

// CompassSystem::init and StopwatchSystem::init, as the inventory opens: every needle
// starts 45 to 179 degrees off, to either side, and swings in from there.
void NGCinvPointersOpen() {
	compasses.clear();
	watches.clear();
	first_update = true;
	if (!NGCinvActive())
		return;

	const int32_t level = (int32_t)gfCurrentLevel;
	bool own_record = false;
	for (const Compass &c : compass_records) {
		if (c.level != level || !NGCinvItemExists(c.item)) continue;
		compasses.push_back(c);
		if (c.item == INV_COMPASS_ITEM) own_record = true;
	}
	if (!own_record && NGCinvItemExists(INV_COMPASS_ITEM)) {   // setup_COMPASS
		Compass c;
		c.level = level;
		c.item = INV_COMPASS_ITEM;
		c.pointers.push_back(DefaultPointer());
		compasses.push_back(c);
	}
	for (const Watch &w : watch_records) {
		if (w.level == level && NGCinvItemExists(w.item)) watches.push_back(w);
	}

	if (const int32_t seed = Trace(); seed > 1)
		Generator().seed((uint32_t)seed);
	for (Compass &c : compasses) {
		for (Pointer &p : c.pointers) {
			const float size = Random(45.0f, 179.0f);
			p.velocity = 0.0f;
			p.swing = Random(0.0f, 1.0f) < 0.5f ? -size : size;
			if (Trace())
				fprintf(stderr, "CINV_POINTER: item %d mesh %d axis %d pull %.2f friction %.2f offset %.0f jitter %d every %d north %s group %d starts %.3f off\n",
				        (int32_t)c.item, p.mesh, p.axis, (double)p.attraction, (double)p.friction, (double)p.offset, p.jitter, p.frequency,
				        p.realistic_north ? "real" : "facing", (int32_t)p.target_group, (double)p.swing);
		}
	}
}

void NGCinvPointersUpdate(uint32_t frames) {
	for (Compass &c : compasses) {
		for (Pointer &p : c.pointers) {
			StepPointer(p, frames);
			if (Trace())
				fprintf(stderr, "CINV_POINTER: frame %u item %d mesh %d bearing %.3f swing %.3f angle %.3f\n",
				        frames, (int32_t)c.item, p.mesh, (double)p.bearing, (double)p.swing, (double)p.angle);
		}
	}
	for (Watch &w : watches) {
		StepWatch(w, frames);
		if (Trace())
			fprintf(stderr, "CINV_WATCH: frame %u item %d hour %.3f minute %.3f second %.3f\n", frames, (int32_t)w.item,
			        (double)w.hands[0].angle, (double)w.hands[1].angle, (double)w.hands[2].angle);
	}
	first_update = false;
}

// render.cpp draw_item: the first pointer that names the mesh, then the first hand,
// which takes the mesh over.
NGCinvMeshTurn NGCinvMeshTurnOf(int32_t inv_index, int32_t mesh) {
	NGCinvMeshTurn turn = {0, NG_CINV_AXIS_X, false};
	for (const Compass &c : compasses) {
		if (c.item != inv_index) continue;
		for (const Pointer &p : c.pointers) {
			if (p.mesh != mesh) continue;
			turn.angle = ToAngle(p.angle);
			turn.axis = p.axis;
			turn.is_pointer = true;
			break;
		}
	}
	for (const Watch &w : watches) {
		if (w.item != inv_index) continue;
		for (const Hand &h : w.hands) {
			if (h.mesh != mesh) continue;
			turn.angle = ToAngle(-h.angle);
			turn.axis = h.axis;
			break;
		}
	}
	return turn;
}

bool NGCinvCompassTurn(int32_t heading, int32_t mesh, int32_t *turn) {
	Pointer pointer = DefaultPointer();
	bool own_record = false, found = false;
	for (const Compass &c : compass_records) {
		if (c.level != (int32_t)gfCurrentLevel || c.item != INV_COMPASS_ITEM) continue;
		own_record = true;
		for (const Pointer &p : c.pointers) {
			if (p.mesh != mesh || found) continue;
			pointer = p;
			found = true;
		}
	}
	if ((own_record && !found) || pointer.mesh != mesh || pointer.axis != NG_CINV_AXIS_Y || pointer.target_group >= 0)
		return false;
	*turn = ToAngle(ToDegrees((uint16_t)(pointer.realistic_north ? -heading : heading)) - pointer.offset);
	return true;
}

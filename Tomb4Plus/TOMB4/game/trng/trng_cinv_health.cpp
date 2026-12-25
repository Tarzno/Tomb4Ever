// Portions transcribed from Plugin_ClassicInventory
// (https://github.com/jacquesmn/trng_plugin_classicinventory, release 1.2.0.0),
// Copyright (C) 2018 Jacques Niemand, GNU General Public License version 3 or
// later; adapted for Tomb4Plus in 2026. See trng_classic_inventory.h.

// ClassicInventory's health items (log 1259): action.cpp use_health, the record
// CUST_CINV_HEALTH (21) of setup.cpp, the progressive actions AXN_HEALTH_UPDATE and
// AXN_AIR_UPDATE, the bars of inventory.cpp add_health_bar and the medipack keys of
// special.cpp ShortcutSystem. The two medipacks are health items there like any other:
// in a game with the ring, tomb4's own medipack code is never reached.
//
// Read in the DLLs of all five builds the games ship:
//
//                              1.1.0.0      1.1.1.0      1.2.0.0      1.2.0.1      1.2.0.2
//   use_health                   0x10002950   0x100029c0   0x10002f00   0x10002ef0   0x10002ef0
//   setup_SMALLMEDI (its data)   0x10019eb7   0x1001a037   0x10024f6e   0x100250be   0x1002512e
//   customize_health             0x1002c290   0x1002c6f0   0x100371e0   0x10037320   0x100373a0
//   ShortcutSystem               0x10040ad0   0x100414b0   0x1004c070   0x1004c150   0x1004c230
//   the slow change              -            -            0x10001e10   0x10001e00   0x10001e00
//
// What differs: the 2019 builds (1.1) have a record of seven fields - no air, no
// duration -, and let Lara use any such item while she is hurt or poisoned; the 1.2
// builds ask what the item does. 1.1.0.0 plays the sounds so that they are not heard
// with the camera under water; corrected in the next build, and here.
//
// Corrected (the port's rulings, log 1259): a slow change ends when Lara dies - the
// plugin goes on and gives a dead Lara hit points; and the medipack keys fire TRNG's
// "used a medipack" GlobalTriggers as the inventory does.

#include "../../tomb4/pch.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "trng_classic_inventory.h"
#include "trng_flep_patches.h"
#include "trng_script_parser.h"
#include "trng.h"
#include "../camera.h"
#include "../control.h"
#include "../gameflow.h"
#include "../lara.h"
#include "../newinv.h"
#include "../savegame.h"
#include "../sound.h"
#include "../spotcam.h"

bool NGCinvPluginIsBuild2019();   // trng_script_parser.cpp

namespace {

const int32_t HEALTH_MAX = 1000;
const int32_t POISON_MAX = 4097;
const uint16_t ENDLESS = 0xFFFF;

struct HealthRecord {   // the fields as the script has them, IGNORE = -1
	int32_t level;
	int16_t item;
	int16_t health, air, poison, heal_sound, hurt_sound, cure, stats, duration;
};

struct HealthData {     // special.h HealthData, with its defaults
	int32_t health = 0;
	int32_t air = 0;
	int32_t poison = 0;
	int32_t heal_sound = 116;
	int32_t hurt_sound = 31;
	int32_t duration = 0;
	bool cure = true;
	bool stats = true;
};

std::vector<HealthRecord> records;
std::vector<NGCinvSlowChange> slow_changes;

bool Trace() {
	return T4P_GETENV("T4P_DEBUG_CINV_HEALTH") != nullptr;
}

const HealthRecord *RecordOf(int32_t inv_index) {
	for (const HealthRecord &r : records) {
		if (r.level == (int32_t)gfCurrentLevel && r.item == inv_index)
			return &r;   // find_customize_command: the first one
	}
	return nullptr;
}

bool IsMedipack(int32_t inv_index) {
	return inv_index == INV_SMALLMEDI_ITEM || inv_index == INV_BIGMEDI_ITEM;
}

bool DataOf(int32_t inv_index, HealthData *d) {
	const HealthRecord *r = RecordOf(inv_index);
	if ((!r && !IsMedipack(inv_index)) || !NGCinvItemExists(inv_index))
		return false;
	*d = HealthData();
	if (inv_index == INV_SMALLMEDI_ITEM) d->health = 500;
	if (inv_index == INV_BIGMEDI_ITEM) d->health = 1000;
	if (r) {
		if (r->health != -1) d->health = r->health;
		if (r->air != -1) d->air = r->air;
		if (r->poison >= 0) d->poison = r->poison;
		if (r->heal_sound >= 0) d->heal_sound = r->heal_sound;
		if (r->hurt_sound >= 0) d->hurt_sound = r->hurt_sound;
		if (r->cure >= 0) d->cure = r->cure == 1;   // CINV_TRUE
		if (r->stats >= 0) d->stats = r->stats == 1;
		if (r->duration > 0) d->duration = r->duration;
	}
	return true;
}

// The plugin's 1800, or what the game's FLEP patch made of it.
int32_t AirMax() {
	return NGFlepExePatches()->lara_air_max;
}

int32_t Clamp(int32_t v, int32_t max) {
	return v > max ? max : v < 0 ? 0 : v;
}

void AddSlowChange(int32_t type, int32_t amount, int32_t frames) {
	if (slow_changes.size() >= 100) {   // MAX_MYPROGR_ACTIONS
		NGLog(NG_LOG_TYPE_ERROR, "ClassicInventory: 100 slow changes are running - one more is dropped");
		return;
	}
	slow_changes.push_back({(uint16_t)type, (uint16_t)frames, (float)amount / (float)frames, 0.0f});
}

// Plugin_ClassicInventory.cpp update_value_progressively: whole points a frame, the rest
// carried over, and one point more on the last frame if a rest is left.
void StepSlowChange(NGCinvSlowChange &c, int16_t &value, int32_t max) {
	int32_t points = (int32_t)c.per_frame;
	c.rest += c.per_frame - (float)points;
	if (fabsf(c.rest) >= 1.0f) {
		points += (int32_t)c.rest;
		c.rest -= (float)(int32_t)c.rest;
	}
	if (c.frames == 0 && fabsf(c.rest) > 0.01f)
		points += c.per_frame < 0.0f ? -1 : 1;

	value = (int16_t)Clamp(value + points, max);
	if ((c.per_frame > 0.0f && value == max) || (c.per_frame < 0.0f && value == 0))
		c.frames = 0;
}

} // namespace

void NGCinvReadHealthRecord(int32_t level, int16_t inv_index, const int16_t *w, int32_t count) {
	const bool build2019 = NGCinvPluginIsBuild2019();
	const int32_t fields = build2019 ? 7 : 9;
	if (count < fields) {
		NGLog(NG_LOG_TYPE_PRINT, "ClassicInventory: level %d: CUST_CINV_HEALTH with %d arguments - this build of the plugin ignores a record of fewer than %d",
		      level, count, fields);
		return;
	}
	if (build2019)
		records.push_back({level, inv_index, w[1], -1, w[2], w[3], w[4], w[5], w[6], -1});
	else
		records.push_back({level, inv_index, w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8]});
}

bool NGCinvItemHasHealthRecord(int32_t inv_index) {
	return NGCinvItemExists(inv_index) && RecordOf(inv_index) != nullptr;
}

bool NGCinvUseHealth(int32_t inv_index, bool silent) {
	HealthData d;
	if (!lara_item || !DataOf(inv_index, &d) || !NGCinvQtyDefined(inv_index) || lara_item->hit_points <= 0)
		return false;

	const int32_t health = lara_item->hit_points, air = lara.air, poison = lara.poisoned, dpoison = lara.dpoisoned;
	const int32_t air_max = AirMax();
	const bool poisoned = poison > 0 || dpoison > 0;
	const bool hurt = health < HEALTH_MAX;
	const bool can_use = NGCinvPluginIsBuild2019()
	                   ? hurt || poisoned || d.health < 0 || d.poison > 0
	                   : (d.health > 0 && hurt) || (d.air > 0 && air < air_max) || (d.cure && poisoned) ||
	                     d.health < 0 || d.air < 0 || d.poison > 0;
	if (!can_use || (!NGCinvQtyDecrease(inv_index, 1) && NGCinvQtyGet(inv_index) != NG_CINV_QTY_UNLIMITED)) {
		if (Trace())
			fprintf(stderr, "CINV_HEALTH: gc=%u item %d refused: hit points %d air %d poison %d/%d, %d left\n",
			        (uint32_t)GlobalCounter, inv_index, health, air, poison, dpoison, NGCinvQtyGet(inv_index));
		if (!silent)
			SayNo();
		return false;
	}

	const int32_t health_after = Clamp(health + d.health, HEALTH_MAX);
	const int32_t air_after = Clamp(air + d.air, air > air_max ? air : air_max);
	const int32_t poison_after = d.cure ? 0 : Clamp(poison + d.poison, POISON_MAX);
	const int32_t dpoison_after = d.cure ? 0 : Clamp(dpoison + d.poison, POISON_MAX);

	if (d.duration > 0) {
		if (d.health != 0) AddSlowChange(NG_CINV_SLOW_HEALTH, d.health, d.duration);
		if (d.air != 0) AddSlowChange(NG_CINV_SLOW_AIR, d.air, d.duration);
	} else {
		lara_item->hit_points = (int16_t)health_after;
		lara.air = (int16_t)air_after;
	}
	lara.poisoned = (int16_t)poison_after;
	lara.dpoisoned = (int16_t)dpoison_after;

	if (health_after < health || air_after < air || poison_after > poison || dpoison_after > dpoison)
		SoundEffect(d.hurt_sound, 0, SFX_ALWAYS);
	else if (health_after > health || air_after > air || poison_after < poison || dpoison_after < dpoison)
		SoundEffect(d.heal_sound, 0, SFX_ALWAYS);

	if (d.stats)
		savegame.Game.HealthUsed++;
	SpotCamKeepMedipack(d.air > 0);

	if (inv_index == INV_SMALLMEDI_ITEM) NGSetUsedSmallMedipack();
	if (inv_index == INV_BIGMEDI_ITEM) NGSetUsedLargeMedipack();

	if (Trace())
		fprintf(stderr, "CINV_HEALTH: gc=%u item %d used (health %d air %d poison %d cure %d over %d frames): hit points %d -> %d, air %d -> %d, poison %d/%d -> %d/%d, %d left, %d used\n",
		        (uint32_t)GlobalCounter, inv_index, d.health, d.air, d.poison, d.cure ? 1 : 0, d.duration, health, (int32_t)lara_item->hit_points,
		        air, (int32_t)lara.air, poison, dpoison, (int32_t)lara.poisoned, (int32_t)lara.dpoisoned, NGCinvQtyGet(inv_index), (int32_t)savegame.Game.HealthUsed);
	return true;
}

// ShortcutSystem::update: a key counts once until it is let go, in plain play only.
void NGCinvMedipackKeys(bool large_down, bool small_down) {
	static bool large_spent = false, small_spent = false;
	large_spent = large_spent && large_down;
	small_spent = small_spent && small_down;
	if (InventoryActive || !gfCurrentLevel || bDisableLaraControl || bUseSpotCam || BinocularRange)
		return;

	int32_t item = -1;
	if (large_down && !large_spent) {
		large_spent = true;
		item = INV_BIGMEDI_ITEM;
	} else if (small_down && !small_spent) {
		small_spent = true;
		item = INV_SMALLMEDI_ITEM;
	}
	if (item >= 0)
		NGCinvUseHealth(item, true);
}

void NGCinvHealthBars(int32_t inv_index, bool *health, bool *air) {
	HealthData d;
	*health = *air = false;
	if (!DataOf(inv_index, &d))
		return;
	*health = NGCinvPluginIsBuild2019() || d.health != 0 || d.poison != 0 || d.cure;
	*air = d.air != 0;
}

void NGCinvHealthFrame() {
	if (slow_changes.empty() || !lara_item)
		return;
	if (lara_item->hit_points <= 0) {
		if (Trace())
			fprintf(stderr, "CINV_HEALTH: gc=%u Lara is dead - %d slow change(s) ended\n", (uint32_t)GlobalCounter, (int32_t)slow_changes.size());
		slow_changes.clear();
		return;
	}
	for (NGCinvSlowChange &c : slow_changes) {
		if (c.frames == 0)
			continue;
		if (c.frames != ENDLESS)
			c.frames--;
		if (c.type == NG_CINV_SLOW_HEALTH)
			StepSlowChange(c, lara_item->hit_points, HEALTH_MAX);
		else
			StepSlowChange(c, lara.air, AirMax());
		if (Trace())
			fprintf(stderr, "CINV_HEALTH: gc=%u slow %s: %d, %d frames left\n", (uint32_t)GlobalCounter, c.type == NG_CINV_SLOW_HEALTH ? "health" : "air",
			        c.type == NG_CINV_SLOW_HEALTH ? (int32_t)lara_item->hit_points : (int32_t)lara.air, (int32_t)c.frames);
	}
	SpotCamKeepMedipack(true);
	std::erase_if(slow_changes, [](const NGCinvSlowChange &c) { return c.frames == 0; });
}

void NGCinvHealthLevelStart() {
	slow_changes.clear();
}

const std::vector<NGCinvSlowChange> &NGCinvSlowChanges() {
	return slow_changes;
}

void NGCinvRestoreSlowChanges(const std::vector<NGCinvSlowChange> &changes) {
	slow_changes = changes;
	if (Trace() && !changes.empty())
		fprintf(stderr, "CINV_HEALTH: %d slow change(s) from the save, the first type %d, %d frames, %.4f a frame\n", (int32_t)changes.size(),
		        (int32_t)changes[0].type, (int32_t)changes[0].frames, (double)changes[0].per_frame);
}

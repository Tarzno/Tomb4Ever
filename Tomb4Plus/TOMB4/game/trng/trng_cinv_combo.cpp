// Portions transcribed from Plugin_ClassicInventory
// (https://github.com/jacquesmn/trng_plugin_classicinventory, release 1.2.0.0),
// Copyright (C) 2018 Jacques Niemand, GNU General Public License version 3 or
// later; adapted for Tomb4Plus in 2026. See trng_classic_inventory.h.

// What can be combined and taken apart in the ring inventory (log 1262): the plugin's own
// table and rules. Until log 1262 tomb4's combine table, its waterskin routine and TRNG's
// CombineItems= rules had stood in for them.
//
// Read in the DLLs of all five builds the games ship. The 53 combinations of setup_combos
// are the same in each, and so is every routine but for one thing: the two 2019 builds have
// no "enabled" flag, in the combination or in the record (groups of eight words).
//
//                              1.1.0.0      1.1.1.0      1.2.0.0      1.2.0.1      1.2.0.2
//   setup_combos               0x10026d70   0x10026f30   0x10031750   0x10031890   0x10031910
//   combo_combine              0x10026810   0x100269d0   0x100311f0   0x10031330   0x100313b0
//   combo_separate             0x100268f0   0x10026ab0   0x100312d0   0x10031410   0x10031490
//   action_enabled_combine     0x10027670   0x10027830   0x10032050   0x10032190   0x10032210
//   action_enabled_separate    0x1003dba0   0x1003e390   0x10049000   0x10049170   0x100491c0
//   ComboTryState's test       0x10050fa0   0x100523d0   0x1005c2a0   0x1005c370   0x1005c460
//   SeparateState's test       0x10051260   0x10052690   0x1005c560   0x1005c640   0x1005c730
//   customize_combo            0x1002ced0   0x1002d4b0   0x10038040   0x10038180   0x10038200
//
// The port's own: a pair whose result the level has no object for is not offered - the plugin
// takes both halves and gives nothing.
//
// None of them reads TRNG's combine table: "This replaces TRNG's CombineItems command. Any
// existing CombineItems commands will be ignored" (the plugin's manual, CUST_CINV_COMBO).

#include "../../tomb4/pch.h"

#include <cstdio>

#include "trng_classic_inventory.h"
#include "trng_extra_state.h"
#include "trng_script_parser.h"
#include "trng_triggergroup.h"
#include "trng.h"
#include "../gameflow.h"
#include "../lara.h"
#include "../newinv.h"

namespace {

// setup_combos: first, second, final, extra, vice versa, separable; `weapon` = the pair has
// the lasersight's own logic (the gun in her hand).
struct StockCombo {
	int16_t first, second, final_item, extra;
	bool vice_versa, separable;
	int8_t weapon;
};

#define HALVES(kind, n) { INV_##kind##n##_COMBO1_ITEM, INV_##kind##n##_COMBO2_ITEM, INV_##kind##n##_ITEM, -1, true, false, 0 }
#define S(n) (INV_WATERSKIN1_EMPTY_ITEM + (n))   // the small skin with n litres
#define B(n) (INV_WATERSKIN2_EMPTY_ITEM + (n))   // the big one

const StockCombo stock_combos[] = {
	{ INV_REVOLVER_ITEM, INV_LASERSIGHT_ITEM, INV_REVOLVER_LASER_ITEM, -1, true, true, WEAPON_REVOLVER },
	{ INV_CROSSBOW_ITEM, INV_LASERSIGHT_ITEM, INV_CROSSBOW_LASER_ITEM, -1, true, true, WEAPON_CROSSBOW },
	HALVES(PUZZLE, 1), HALVES(PUZZLE, 2), HALVES(PUZZLE, 3), HALVES(PUZZLE, 4),
	HALVES(PUZZLE, 5), HALVES(PUZZLE, 6), HALVES(PUZZLE, 7), HALVES(PUZZLE, 8),
	HALVES(KEY, 1), HALVES(KEY, 2), HALVES(KEY, 3), HALVES(KEY, 4),
	HALVES(KEY, 5), HALVES(KEY, 6), HALVES(KEY, 7), HALVES(KEY, 8),
	HALVES(PICKUP, 1), HALVES(PICKUP, 2), HALVES(PICKUP, 3), HALVES(PICKUP, 4),
	{ INV_WINDING_KEY_ITEM, INV_MECHANICAL_SCARAB_ITEM, INV_CLOCKWORK_BEETLE_ITEM, -1, true, false, 0 },

	{ S(0), B(1), S(1), B(0), true, false, 0 },
	{ S(0), B(2), S(2), B(0), true, false, 0 },
	{ S(0), B(3), S(3), B(0), true, false, 0 },
	{ S(0), B(4), S(3), B(1), true, false, 0 },
	{ S(0), B(5), S(3), B(2), true, false, 0 },
	{ S(1), B(0), B(1), S(0), true, false, 0 },
	{ S(1), B(1), B(2), S(0), false, false, 0 },
	{ S(1), B(2), B(3), S(0), false, false, 0 },
	{ S(1), B(3), B(4), S(0), false, false, 0 },
	{ S(1), B(4), B(5), S(0), false, false, 0 },
	{ S(1), B(5), S(3), B(3), true, false, 0 },
	{ S(2), B(0), B(2), S(0), true, false, 0 },
	{ S(2), B(1), B(3), S(0), false, false, 0 },
	{ S(2), B(2), B(4), S(0), false, false, 0 },
	{ S(2), B(3), B(5), S(0), false, false, 0 },
	{ S(2), B(4), B(5), S(1), false, false, 0 },
	{ S(2), B(5), S(3), B(4), true, false, 0 },
	{ S(3), B(0), B(3), S(0), true, false, 0 },
	{ S(3), B(1), B(4), S(0), true, false, 0 },
	{ S(3), B(2), B(5), S(0), true, false, 0 },
	{ S(3), B(3), B(5), S(1), true, false, 0 },
	{ S(3), B(4), B(5), S(2), true, false, 0 },
	{ B(1), S(1), S(2), B(0), false, false, 0 },
	{ B(1), S(2), S(3), B(0), false, false, 0 },
	{ B(3), S(1), S(3), B(1), false, false, 0 },
	{ B(3), S(2), S(3), B(2), false, false, 0 },
	{ B(2), S(1), S(3), B(0), false, false, 0 },
	{ B(2), S(2), S(3), B(1), false, false, 0 },
	{ B(4), S(1), S(3), B(2), false, false, 0 },
	{ B(4), S(2), S(3), B(3), false, false, 0 },
};
#undef HALVES
#undef S
#undef B

const int32_t STOCK_COUNT = (int32_t)(sizeof(stock_combos) / sizeof(stock_combos[0]));
const int32_t MAX_COMBOS = STOCK_COUNT + NG_CINV_MAX_COMBO_RECORDS;

struct Combo {
	int16_t first, second, final_item, extra;
	bool vice_versa, separable, enabled;
	int8_t weapon;
	int16_t combine_tg, separate_tg;   // -1 = the combination's own logic
};

// The level's combinations: the plugin's own whose two items the level has, then its record.
int32_t Build(Combo *t) {
	int32_t n = 0;
	for (int32_t i = 0; i < STOCK_COUNT; i++) {
		const StockCombo &s = stock_combos[i];
		if (!NGCinvItemExists(s.first) || !NGCinvItemExists(s.second)) continue;
		if (!NGCinvItemExists(s.final_item) || (s.extra >= 0 && !NGCinvItemExists(s.extra))) continue;
		t[n++] = { s.first, s.second, s.final_item, s.extra, s.vice_versa, s.separable, true, s.weapon, -1, -1 };
	}

	const NGCinvConfig *c = NGCinvCurrent();
	for (int32_t r = 0; c && r < c->combo_count; r++) {
		const NGCinvComboRecord &e = c->combo[r];
		if (!NGCinvItemExists(e.first) || !NGCinvItemExists(e.second)) continue;
		int32_t k;
		for (k = 0; k < n; k++) {
			if ((t[k].first == e.first && t[k].second == e.second) ||
			        (t[k].vice_versa && t[k].first == e.second && t[k].second == e.first)) break;
		}
		if (k == n) t[n++] = { e.first, e.second, -1, -1, true, false, true, 0, -1, -1 };
		// The result and the extra item are the record's whatever it says: IGNORE = none.
		t[k].final_item = NGCinvItemExists(e.final_item) ? e.final_item : (int16_t)-1;
		t[k].extra = NGCinvItemExists(e.extra) ? e.extra : (int16_t)-1;
		if (e.vice_versa >= 0) t[k].vice_versa = e.vice_versa == 1;   // CINV_TRUE
		if (e.separable >= 0) t[k].separable = e.separable == 1;
		if (e.enabled >= 0) t[k].enabled = e.enabled == 1;
		if (e.combine_tg >= 0) t[k].combine_tg = e.combine_tg;
		if (e.separate_tg >= 0) t[k].separate_tg = e.separate_tg;
	}
	return n;
}

bool Held(int32_t inv) {
	return NGCinvQtyDefined(inv) && NGCinvQtyGet(inv) != 0;
}

void RunGroup(int16_t tg) {
	const NG_TRIGGER_GROUP *group = NGGetTriggerGroupOrEmpty((uint32_t)tg);
	if (group && group->data_size > 0) NGTriggerGroupFunction((uint32_t)tg, TRIGGER_GROUP_EXECUTION_MULTIPLE);
}

void Trace(const char *what, const Combo &e, int32_t tg) {
	if (!T4P_GETENV("T4P_DEBUG_CINV")) return;
	fprintf(stderr, "CINV_COMBO: %s inv %d + %d, result %d, extra %d", what, (int32_t)e.first, (int32_t)e.second, (int32_t)e.final_item, (int32_t)e.extra);
	if (tg >= 0) fprintf(stderr, ", by TriggerGroup %d", tg);
	fprintf(stderr, " - she holds %d / %d, %d, %d; small skin %d big skin %d\n", NGCinvQtyGet(e.first), NGCinvQtyGet(e.second),
	        e.final_item >= 0 ? NGCinvQtyGet(e.final_item) : -1, e.extra >= 0 ? NGCinvQtyGet(e.extra) : -1,
	        (int32_t)lara.small_water_skin, (int32_t)lara.big_water_skin);
	fflush(stderr);
}

} // namespace

// setup.cpp action_enabled_combine: she holds a partner. The first item is one for the
// second only when the combination works both ways; the second always is one.
bool NGCinvComboOffered(int32_t inv) {
	Combo t[MAX_COMBOS];
	const int32_t n = Build(t);
	for (int32_t i = 0; i < n; i++) {
		const Combo &e = t[i];
		if (!e.enabled || (e.first != inv && e.second != inv)) continue;
		if (e.vice_versa && e.first != inv && Held(e.first)) return true;
		if (e.second != inv && Held(e.second)) return true;
	}
	return false;
}

// setup.cpp action_enabled_separate: the result of a separable combination, switched off or not.
bool NGCinvSeparateOffered(int32_t inv) {
	Combo t[MAX_COMBOS];
	const int32_t n = Build(t);
	for (int32_t i = 0; i < n; i++) {
		if (t[i].separable && t[i].final_item == inv) return true;
	}
	return false;
}

// inventory.cpp build_combo_ring: every item she holds that takes part in a combination,
// but the one that is out - not only those that fit it. The order is the table's.
int32_t NGCinvComboRing(int32_t active, int16_t *out, int32_t max) {
	Combo t[MAX_COMBOS];
	const int32_t n = Build(t);
	int32_t count = 0;
	for (int32_t i = 0; i < n; i++) {
		if (!t[i].enabled) continue;
		for (const int16_t inv : { t[i].first, t[i].second }) {
			if (inv == active || count >= max || !Held(inv)) continue;
			bool there = false;
			for (int32_t j = 0; j < count; j++) there |= out[j] == inv;
			if (!there) out[count++] = inv;
		}
	}
	return count;
}

// state.cpp ComboTryState::update and setup.cpp combo_combine. False = they do not fit.
// `result` is the item whose ring is shown next (-1 = none).
bool NGCinvComboTry(int32_t active, int32_t picked, int16_t *result) {
	Combo t[MAX_COMBOS];
	const int32_t n = Build(t);
	for (int32_t i = 0; i < n; i++) {
		const Combo &e = t[i];
		if (!e.enabled) continue;
		if (!(e.first == active && e.second == picked) && !(e.vice_versa && e.first == picked && e.second == active)) continue;
		*result = e.final_item;
		if (e.combine_tg >= 0) {
			RunGroup(e.combine_tg);
		} else {
			if (NGCinvQtyDefined(e.first) && NGCinvQtyDefined(e.second)) {
				NGCinvQtyExchange(true);
				NGCinvQtyDecrease(e.first, 1);
				NGCinvQtyDecrease(e.second, 1);
				if (e.final_item >= 0 && NGCinvQtyDefined(e.final_item)) NGCinvQtyIncrease(e.final_item, 1);
				if (e.extra >= 0 && NGCinvQtyDefined(e.extra)) NGCinvQtyIncrease(e.extra, 1);
				NGCinvQtyExchange(false);
			}
			// "if Lara is holding the revolver, set right-hand mesh to one with lasersight"
			// (condition 35 and flipeffect 100).
			if (e.weapon) NGShowSightInHand(e.weapon);
		}
		Trace("combined", e, e.combine_tg);
		return true;
	}
	return false;
}

// state.cpp SeparateState::update and setup.cpp combo_separate; `result` = the first item.
bool NGCinvComboSeparate(int32_t active, int16_t *result) {
	Combo t[MAX_COMBOS];
	const int32_t n = Build(t);
	for (int32_t i = 0; i < n; i++) {
		const Combo &e = t[i];
		if (!e.separable || e.final_item != active) continue;
		*result = e.first;
		if (e.separate_tg >= 0) {
			RunGroup(e.separate_tg);
		} else {
			if (NGCinvQtyDefined(e.first) && NGCinvQtyDefined(e.second) && NGCinvQtyDefined(e.final_item)) {
				NGCinvQtyExchange(true);
				NGCinvQtyDecrease(e.final_item, 1);
				NGCinvQtyIncrease(e.first, 1);
				NGCinvQtyIncrease(e.second, 1);
				NGCinvQtyExchange(false);
			}
			// "if Lara is holding the revolver, set right-hand mesh to one with lasersight"
			// (condition 35 and flipeffect 100).
			if (e.weapon) NGShowSightInHand(e.weapon);
		}
		Trace("separated", e, e.separate_tg);
		return true;
	}
	return false;
}

// T4P_DEBUG_CINV_DUMP: the level's combinations as they stand, and what each filling of the
// two waterskins makes of the other, whichever is out. Lara's skins are put back.
void NGCinvDebugDumpCombos() {
	Combo t[MAX_COMBOS];
	const int32_t n = Build(t);
	for (int32_t i = 0; i < n; i++) {
		const Combo &e = t[i];
		fprintf(stderr, "CINV_COMBOS: %d inv %d + %d -> %d + %d%s%s%s tg %d/%d\n", i, (int32_t)e.first, (int32_t)e.second, (int32_t)e.final_item,
		        (int32_t)e.extra, e.vice_versa ? " vice versa" : "", e.separable ? " separable" : "", e.enabled ? "" : " OFF",
		        (int32_t)e.combine_tg, (int32_t)e.separate_tg);
	}
	const auto small_skin = lara.small_water_skin;
	const auto big_skin = lara.big_water_skin;
	for (int32_t s = 0; s <= 3; s++) {
		for (int32_t b = 0; b <= 5; b++) {
			for (int32_t big_out = 0; big_out < 2; big_out++) {
				lara.small_water_skin = (uint8_t)(s + 1);
				lara.big_water_skin = (uint8_t)(b + 1);
				const int32_t active = big_out ? INV_WATERSKIN2_EMPTY_ITEM + b : INV_WATERSKIN1_EMPTY_ITEM + s;
				const int32_t picked = big_out ? INV_WATERSKIN1_EMPTY_ITEM + s : INV_WATERSKIN2_EMPTY_ITEM + b;
				const bool offered = NGCinvComboOffered(active);
				int16_t result = -1;
				const bool fits = NGCinvComboTry(active, picked, &result);
				fprintf(stderr, "CINV_SKINS: small %d big %d, the %s one out: offered %d fits %d -> small %d big %d, result inv %d\n", s, b,
				        big_out ? "big" : "small", offered, fits, (int32_t)lara.small_water_skin - 1, (int32_t)lara.big_water_skin - 1, (int32_t)result);
			}
		}
	}
	lara.small_water_skin = small_skin;
	lara.big_water_skin = big_skin;
	fflush(stderr);
}

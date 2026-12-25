#include "../../tomb4/pch.h"
#include "trng_chocolatefan.h"
#include "trng.h"
#include "trng_classic_inventory.h"
#include "trng_extra_state.h"
#include "trng_script_parser.h"
#include "trng_test_position.h"
#include "trng_triggergroup.h"
#include "../camera.h"
#include "../collide.h"
#include "../control.h"
#include "../draw.h"
#include "../effect2.h"
#include "../gameflow.h"
#include "../items.h"
#include "../lara.h"
#include "../newinv.h"
#include "../objects.h"
#include "../sound.h"
#include "../sphere.h"
#include "../lara_states.h"
#include "../../specific/3dmath.h"
#include "../../specific/file.h"
#include "../../specific/function_stubs.h"
#include "../../specific/input.h"

#include <cstring>

// Plugin_AODfanChocolateFanTR1's SAVE CRYSTALS (log 1265): object types 1 and 2, and the crystals of build 1.0.0.8
// that perform a TriggerGroup, types 19-26. Read from the three builds the installed games ship (no source, no .trg);
// no installed game binds one. DLL addresses: 1.0.0.7 (Another Bloody Christmas) / 1.0.0.8 (Easter Gardens); 1.0.0.3
// (Kitten Adventure) has 1.0.0.7's crystals instruction for instruction.
//
//   type 1   used where it stands: ACTION beside it opens the save panel; a save made there uses it up.
//            initialise 0x10001bc0 / 0x10002540, collision 0x10001c40 / 0x100025c0, control 0x10001d10 / 0x10002780
//   type 2   picked up and counted (to 255); every save made spends one.
//            collision 0x10001df0 / 0x100029b0, control 0x10001f20 / 0x10002bb0
//   19-26    (1.0.0.8) used like type 1, performs a TriggerGroup: collision 0x10003510, control 0x10003720
//   set-up   0x100026c0, 0x10002730 / 0x10003ac0, 0x10003b30, 0x10003cb0. Types 1 and 2 only where the game has
//            Plugin_ClassicInventory and its condition 105 says the ring is ENABLED - tomb4's own inventory always
//            offers "Save Game", the ring can leave it out. Without it the plugin clears its slot: scenery, F5 free.
//   F5       CB_INPUT_MANAGER 0x100028d0 / 0x10003d50 writes the key's byte (scan code 0x3f) while no grey screen
//            (inventory, pause, save panel) is up: down for one read when a crystal asks, up while saving is barred.
//   a save   numeric patch 0x72, 0x10002940 / 0x10003dc0: at the head of the exe's save routine, before anything is
//            written, so the file holds the crystal used up or the count one lower. Not for TRNG's silent backup
//            (flipeffect 97), whose file mask is "backgame.%d": the plugin looks for "savegame.%d" in it.
//   flips    1 the crystals held -> CurrentValue, 2 back (0..255); from a script TriggerGroup, in a level with type 2.
//
// CB_INIT_LEVEL (0x100010f0 / 0x100011e0) bars F5 in a level with type 2 when none is held or the script allows no
// saving with them, else in a level with type 1. Every other writer of the byte leaves it equal to that rule, so the
// port works it out (Barred). ONE DIFFERENCE, the port's ruling of log 1265: the original keeps the byte in what
// follows Lara into the next level, where CB_INIT_LEVEL only ever SETS it - F5 stayed dead in a level without
// crystals, and with crystals in hand. Here each level decides for itself. The count is carried on, as there.

namespace {

enum CrystalKind : uint8_t {
	CRYSTAL_NONE = 0,
	CRYSTAL_SAVE,      // type 1
	CRYSTAL_PICKUP,    // type 2
	CRYSTAL_TRIGGER,   // types 19-26
};

// One kind's settings: Customize 1, 2 and 19-26. Defaults: cbInitLoadNewLevel 0x10001470 / 0x10001670.
struct CrystalSettings {
	bool positioned_form = false;   // build 1.0.0.8: Lara may be led to it and play an animation
	bool flag_a = true;             // save crystal: only while Lara stands; pick-up: F5 is free while one is held
	bool by_action = true;          // pick-up: taken with ACTION, else by touch
	bool pulse = false;
	bool shatter = false;
	uint8_t r = 0, g = 0, b = 0;
	int16_t falloff = 8;
	int16_t uses = 1;               // 0 = without end
	int16_t sfx_last = -1;          // the last use, or the pick-up
	int16_t sfx_use = -1;           // a use that is not the last
	int16_t sfx_ambient = -1;
	int16_t lara_anim = -1;
	int16_t trigger_group = 0;
	int16_t test_position = 0;
	int16_t bounds[12] = {};
	PHD_VECTOR target = {};
};

CrystalSettings save_set, pickup_set, trigger_set[8];
uint8_t slot_kind[NUMBER_OBJECTS];
uint8_t slot_index[NUMBER_OBJECTS];
bool has_save = false, has_pickup = false;

// The plugin's GLOBAL struct (chunk 0x8046), but for its last byte (Barred).
int16_t crystal_item = -1;
int32_t crystals_held = 0;
bool f5_pressed = false, f5_asked = false;

const int32_t CRYSTALS_MAX = 255;

bool Debug() {
	return T4P_GETENV("T4P_DEBUG_TR1_CRYSTALS") != NULL;
}

bool Barred() {
	if (has_pickup)
		return !pickup_set.flag_a || crystals_held == 0;
	return has_save;
}

// The colour counts only when all three parts are 0..255, else black.
void SetColour(CrystalSettings *s, const int16_t *rgb) {
	const bool good = rgb[0] >= 0 && rgb[0] <= 255 && rgb[1] >= 0 && rgb[1] <= 255 && rgb[2] >= 0 && rgb[2] <= 255;
	s->r = good ? (uint8_t)rgb[0] : 0;
	s->g = good ? (uint8_t)rgb[1] : 0;
	s->b = good ? (uint8_t)rgb[2] : 0;
}

int16_t OrNone(int16_t v) {
	return v < 0 ? -1 : v;
}

int16_t PositionId(int16_t v) {
	return v > 0 && v < 1000 ? v : 0;
}

int32_t FarthestAxis(int32_t x, int32_t y, int32_t z, const PHD_3DPOS *to) {
	int32_t d = abs(x - to->x_pos);
	if (abs(y - to->y_pos) > d)
		d = abs(y - to->y_pos);
	if (abs(z - to->z_pos) > d)
		d = abs(z - to->z_pos);
	return d;
}

void SetLaraAnim(int16_t anim) {
	if (anim < 0 || anim >= num_anims)
		return;
	lara_item->anim_number = anim;
	lara_item->frame_number = anims[anim].frame_base;
	lara_item->current_anim_state = anims[anim].current_anim_state;
	lara_item->goal_anim_state = anims[anim].current_anim_state;
}

// 0x10002450 (inlined in 1.0.0.7): ACTION, standing still if asked for, hands free, within 400 units on each axis and
// the crystal no more than a quarter turn to either side of where Lara looks (0x10001000).
bool LaraReaches(const ITEM_INFO *item, bool standing_only) {
	if (!(input & IN_ACTION) || lara.gun_status != LG_NO_ARMS)
		return false;
	if (standing_only && lara_item->anim_number != LARA_ANIM_STOP && lara_item->anim_number != LARA_ANIM_BREATH)
		return false;
	if (FarthestAxis(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &lara_item->pos) > 400)
		return false;
	int32_t angle = (int32_t)mGetAngle(lara_item->pos.x_pos, lara_item->pos.z_pos, item->pos.x_pos, item->pos.z_pos) + 0x4000 -
	                lara_item->pos.y_rot;
	angle &= 0xffff;
	if (angle > 0x8000)
		angle = 0x10000 - angle;
	if (Debug()) {
		fprintf(stderr, "TR1_CRYSTALS: gc=%u ACTION beside a crystal (slot %d), %d degrees off%s\n", (uint32_t)GlobalCounter,
		        (int32_t)item->object_number, angle * 360 / 65536, angle <= 0x4000 ? "" : " - behind her");
		fflush(stderr);
	}
	return angle <= 0x4000;
}

// 0x100024d0: ready to be led to it, or on her way.
bool LaraReadyToMove(int16_t item_number) {
	return (input & IN_ACTION) && lara_item->anim_number == LARA_ANIM_BREATH && !lara_item->gravity_status &&
	       lara.gun_status == LG_NO_ARMS ||
	       lara.IsMoving && lara.GeneralPtr == item_number;
}

// The TestPosition= of a Customize= (its box and the box's middle as the place to stand): true when Lara has arrived.
// The plugin turns the crystal to Lara's facing for it, so it can be used from every side.
bool LeadLara(const CrystalSettings *s, int16_t item_number, ITEM_INFO *l) {
	ITEM_INFO *item = &items[item_number];
	if (!LaraReadyToMove(item_number))
		return false;

	bool arrived = false;
	int16_t bounds[12];
	PHD_VECTOR target = s->target;
	memcpy(bounds, s->bounds, sizeof(bounds));
	const int16_t facing = item->pos.y_rot;
	item->pos.y_rot = l->pos.y_rot;
	if (TestLaraPosition(bounds, item, l)) {
		if (MoveLaraPosition(&target, item, l)) {
			arrived = true;
			lara.IsMoving = 0;
			// The walk left her hands busy: LaraControl frees them once she stands idle again.
			SetLaraAnim(s->lara_anim);
		} else
			lara.GeneralPtr = item_number;
	} else if (lara.IsMoving && lara.GeneralPtr == item_number) {
		lara.IsMoving = 0;
		lara.gun_status = LG_NO_ARMS;
	}
	item->pos.y_rot = facing;
	return arrived;
}

// Lara's animation for it is over (the DLL compares with the animation she is in now), or there is none.
bool LaraAnimDone(const CrystalSettings *s) {
	return s->lara_anim < 0 || lara_item->frame_number == anims[lara_item->anim_number].frame_end;
}

bool Touches(ITEM_INFO *item, ITEM_INFO *l, COLL_INFO *coll) {
	return FarthestAxis(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &l->pos) <= 1024 &&
	       TestBoundsCollide(item, l, coll->radius) && TestCollision(item, l);
}

void Sound(int16_t sfx, ITEM_INFO *item) {
	if (sfx >= 0)
		SoundEffect(sfx, &item->pos, SFX_ALWAYS);
}

void Remove(const CrystalSettings *s, int16_t item_number) {
	ITEM_INFO *item = &items[item_number];
	if (s->shatter)
		ExplodeItemNode(item, 0, 0, 256);
	KillItem(item_number);
}

// The light in its middle, and its sound. 1.0.0.8 lights only a crystal near the camera; its pulse is the sine of a
// counter in the item's second free word, 64 frames a wave (0x1000286e).
void LightAndSound(const CrystalSettings *s, ITEM_INFO *item) {
	const bool lit = s->r || s->g || s->b;   // black would only take one of the frame's dynamic lights
	if (lit && (!s->positioned_form ||
	            FarthestAxis(camera.pos.x, camera.pos.y, camera.pos.z, &item->pos) <= 10240)) {
		const int16_t *frame = GetBestFrame(item);
		const int32_t y = item->pos.y_pos + (frame[2] + frame[3]) / 2;
		int32_t r = s->r, g = s->g, b = s->b;
		if (s->pulse) {
			item->item_flags[1] = (item->item_flags[1] + 1) % 64;
			const int32_t wave = abs(phd_sin(item->item_flags[1] * 1024)) >> 2;   // 0..0x1000
			r = r * wave >> 12;
			g = g * wave >> 12;
			b = b * wave >> 12;
		}
		TriggerDynamic(item->pos.x_pos, y, item->pos.z_pos, s->falloff, r, g, b);
	}
	Sound(s->sfx_ambient, item);
}

const CrystalSettings *SettingsOf(const ITEM_INFO *item) {
	switch (slot_kind[item->object_number]) {
		case CRYSTAL_PICKUP:
			return &pickup_set;
		case CRYSTAL_TRIGGER:
			return &trigger_set[slot_index[item->object_number] & 7];
		default:
			return &save_set;
	}
}

void CrystalInitialise(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];
	const OBJECT_INFO *obj = &objects[item->object_number];
	item->current_anim_state = 0;
	item->goal_anim_state = 0;
	item->anim_number = obj->anim_index;
	item->frame_number = anims[item->anim_number].frame_base;
	item->flags |= IFL_CODEBITS;
	item->status = ITEM_ACTIVE;
	AddActiveItem(item_number);   // it runs from the start, no trigger needed
}

// Used: for 1.0.0.8 the item's third free word counts 15 frames down before it answers again, the fourth says that
// Lara's animation for it is running.
void StartUse(ITEM_INFO *item) {
	item->item_flags[2] = 15;
	item->item_flags[3] = 1;
}

void SaveCrystalCollision(int16_t item_number, ITEM_INFO *l, COLL_INFO *coll) {
	ITEM_INFO *item = &items[item_number];
	const CrystalSettings *s = SettingsOf(item);

	if (!s->positioned_form) {
		if (!TriggerActive(item))
			return;
	} else if (s->test_position) {
		if (item->item_flags[2])
			item->item_flags[2]--;
		else if (LeadLara(s, item_number, l))
			StartUse(item);
	}

	if (Touches(item, l, coll))
		ItemPushLara(item, l, coll, 0, 1);
}

// True in the frame the crystal is used: at once, or at the end of Lara's animation.
bool CrystalUsed(const CrystalSettings *s, ITEM_INFO *item) {
	if (!s->positioned_form)
		return LaraReaches(item, s->flag_a);

	if (!s->test_position) {
		if (item->item_flags[2])
			item->item_flags[2]--;
		else if (LaraReaches(item, s->flag_a)) {
			StartUse(item);
			SetLaraAnim(s->lara_anim);
		}
	}
	if (!item->item_flags[3] || !LaraAnimDone(s))
		return false;
	item->item_flags[3] = 0;
	return true;
}

void SaveCrystalControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];
	const CrystalSettings *s = SettingsOf(item);

	AnimateItem(item);
	LightAndSound(s, item);

	if (!CrystalUsed(s, item))
		return;

	crystal_item = item_number;
	f5_asked = true;
	if (Debug()) {
		fprintf(stderr, "TR1_CRYSTALS: gc=%u crystal item %d used, asks for the save panel\n", (uint32_t)GlobalCounter,
		        (int32_t)item_number);
		fflush(stderr);
	}
}

void TriggerCrystalControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];
	const CrystalSettings *s = SettingsOf(item);

	AnimateItem(item);
	LightAndSound(s, item);

	if (!CrystalUsed(s, item))
		return;

	if (Debug()) {
		fprintf(stderr, "TR1_CRYSTALS: gc=%u trigger crystal item %d used (%d of %d), TriggerGroup %d\n", (uint32_t)GlobalCounter,
		        (int32_t)item_number, item->item_flags[0] + 1, (int32_t)s->uses, (int32_t)s->trigger_group);
		fflush(stderr);
	}
	if (s->trigger_group > 0)
		NGTriggerGroupFunction((uint32_t)s->trigger_group, TRIGGER_GROUP_EXECUTION_MULTIPLE);
	if (s->uses && ++item->item_flags[0] == s->uses) {
		Sound(s->sfx_last, item);
		Remove(s, item_number);
	} else
		Sound(s->sfx_use, item);
}

void TakeCrystal(const CrystalSettings *s, int16_t item_number) {
	crystals_held++;
	if (Debug()) {
		fprintf(stderr, "TR1_CRYSTALS: gc=%u crystal item %d picked up, %d held, F5 %s\n", (uint32_t)GlobalCounter,
		        (int32_t)item_number, crystals_held, Barred() ? "barred" : "free");
		fflush(stderr);
	}
	Sound(s->sfx_last, &items[item_number]);
	Remove(s, item_number);
}

void PickupCrystalCollision(int16_t item_number, ITEM_INFO *l, COLL_INFO *coll) {
	ITEM_INFO *item = &items[item_number];
	const CrystalSettings *s = SettingsOf(item);

	if (!s->positioned_form) {
		if (!TriggerActive(item))
			return;
	} else if (s->test_position && crystals_held < CRYSTALS_MAX && LeadLara(s, item_number, l))
		item->item_flags[3] = 1;

	if (!Touches(item, l, coll))
		return;

	if (!s->test_position && !s->by_action && crystals_held < CRYSTALS_MAX) {
		if (!s->positioned_form)
			TakeCrystal(s, item_number);
		else {
			item->item_flags[3] = 1;
			SetLaraAnim(s->lara_anim);
		}
	}
	ItemPushLara(item, l, coll, 0, 1);
}

void PickupCrystalControl(int16_t item_number) {
	ITEM_INFO *item = &items[item_number];
	const CrystalSettings *s = SettingsOf(item);

	AnimateItem(item);
	LightAndSound(s, item);

	if (!s->test_position && s->by_action && crystals_held < CRYSTALS_MAX && LaraReaches(item, true)) {
		if (!s->positioned_form) {
			TakeCrystal(s, item_number);
			return;
		}
		item->item_flags[3] = 1;
		SetLaraAnim(s->lara_anim);
	}
	if (item->item_flags[3] && LaraAnimDone(s)) {
		item->item_flags[3] = 0;
		TakeCrystal(s, item_number);
	}
}

// Customize 1, 2 and 19-26; a record of another length than the build's puts the defaults back.
void ReadSettings(int32_t category, const int16_t *w, int32_t count, bool build_1008) {
	CrystalSettings s;
	s.positioned_form = build_1008;
	if (category == 1) {
		if (count == (build_1008 ? 13 : 5)) {
			s.flag_a = w[0] != 0;
			s.sfx_last = OrNone(w[1]);
			SetColour(&s, &w[2]);
			if (build_1008) {
				s.lara_anim = OrNone(w[5]);
				s.uses = w[6] < 0 ? 1 : w[6];
				s.sfx_ambient = OrNone(w[7]);
				s.pulse = w[8] == 1;
				s.falloff = w[9] < 0 ? 8 : w[9];
				s.shatter = w[10] == 1;
				s.sfx_use = OrNone(w[11]);
				s.test_position = PositionId(w[12]);
			}
		}
		save_set = s;
	} else if (category == 2) {
		if (count == (build_1008 ? 12 : 6)) {
			s.flag_a = w[0] != 0;
			s.by_action = w[1] != 0;
			s.sfx_last = OrNone(w[2]);
			SetColour(&s, &w[3]);
			if (build_1008) {
				s.lara_anim = OrNone(w[6]);
				s.sfx_ambient = OrNone(w[7]);
				s.pulse = w[8] == 1;
				s.falloff = w[9] < 0 ? 8 : w[9];
				s.shatter = w[10] == 1;
				s.test_position = PositionId(w[11]);
			}
		}
		pickup_set = s;
	} else if (build_1008 && category >= 19 && category <= 26) {
		if (count == 13) {
			s.uses = w[0] < 0 ? 1 : w[0];
			s.pulse = w[1] == 1;
			s.falloff = w[2] < 0 ? 8 : w[2];
			SetColour(&s, &w[3]);
			s.sfx_ambient = OrNone(w[6]);
			s.sfx_last = OrNone(w[7]);
			s.trigger_group = w[8] > 0 ? w[8] : 0;
			s.lara_anim = OrNone(w[9]);
			s.shatter = w[10] == 1;
			s.sfx_use = OrNone(w[11]);
			s.test_position = PositionId(w[12]);
		}
		trigger_set[category - 19] = s;
	}
}

// CB_INIT_LEVEL's look-up (0x100010f0): the record's distances and angles as the exe's twelve bounds, the middle of
// the distances as the place to stand; a record the level lacks is none.
void ResolveTestPosition(CrystalSettings *s) {
	if (!s->test_position)
		return;
	if (!NGTestPositionDefined(s->test_position)) {
		NGLog(NG_LOG_TYPE_ERROR, "AODfanChocolateFanTR1: a crystal names TestPosition %d, which level %d does not have",
		      (int32_t)s->test_position, (int32_t)gfCurrentLevel);
		s->test_position = 0;
		return;
	}
	const NG_TEST_POSITION *t = &current_test_positions[s->test_position];
	const int16_t bounds[12] = {t->x_distance_min, t->x_distance_max, t->y_distance_min, t->y_distance_max,
	                            t->z_distance_min, t->z_distance_max, t->v_orient_diff_min, t->v_orient_diff_max,
	                            t->h_orient_diff_min, t->h_orient_diff_max, t->r_orient_diff_min, t->r_orient_diff_max};
	memcpy(s->bounds, bounds, sizeof(bounds));
	s->target.x = (bounds[0] + bounds[1]) / 2;
	s->target.y = (bounds[2] + bounds[3]) / 2;
	s->target.z = (bounds[4] + bounds[5]) / 2;
}

} // namespace

void NGTR1CrystalsLevelStart(bool build_1008) {
	memset(slot_kind, 0, sizeof(slot_kind));
	memset(slot_index, 0, sizeof(slot_index));
	has_save = has_pickup = false;
	crystal_item = -1;
	crystals_held = 0;
	f5_pressed = f5_asked = false;
	// The defaults, as a record of a wrong length leaves them.
	ReadSettings(1, NULL, 0, build_1008);
	ReadSettings(2, NULL, 0, build_1008);
	for (int32_t i = 19; i <= 26; i++)
		ReadSettings(i, NULL, 0, true);
}

void NGTR1CrystalsCustomize(int32_t category, const int16_t *words, int32_t count, bool build_1008) {
	ReadSettings(category, words, count, build_1008);
}

void NGTR1CrystalsInstall(int32_t slot, int32_t obj_type) {
	const bool trigger = obj_type >= 19;
	if (!trigger && !NGCinvActive()) {
		NGLog(NG_LOG_TYPE_PRINT,
		      "AODfanChocolateFanTR1: slot %d (type %d) stays scenery - the plugin's save crystals ask for ClassicInventory's "
		      "ring, which level %d does not have",
		      slot, obj_type, (int32_t)gfCurrentLevel);
		return;
	}
	slot_kind[slot] = trigger ? CRYSTAL_TRIGGER : obj_type == 1 ? CRYSTAL_SAVE : CRYSTAL_PICKUP;
	slot_index[slot] = trigger ? (uint8_t)(obj_type - 19) : 0;
	if (!trigger)
		(obj_type == 1 ? has_save : has_pickup) = true;

	// The slot's flag word becomes 0x360 whole (`loaded` stays the level's here, log 804).
	OBJECT_INFO *obj = &objects[slot];
	obj->initialise = CrystalInitialise;
	obj->collision = obj_type == 2 ? PickupCrystalCollision : SaveCrystalCollision;
	obj->control = obj_type == 2 ? PickupCrystalControl : trigger ? TriggerCrystalControl : SaveCrystalControl;
	obj->intelligent = 0;
	obj->non_lot = 0;
	obj->save_position = 0;
	obj->save_hitpoints = 0;
	obj->save_flags = 1;
	obj->save_anim = 1;
	obj->semi_transparent = 0;
	obj->water_creature = 1;
	obj->using_drawanimating_item = 1;
	obj->HitEffect = 0;
	obj->undead = 0;
	obj->save_mesh = 0;

	if (Debug()) {
		fprintf(stderr, "TR1_CRYSTALS: slot %d set up as type %d (%s)\n", slot, obj_type,
		        trigger ? "performs a TriggerGroup" : obj_type == 1 ? "save crystal" : "crystal to pick up");
		fflush(stderr);
	}
}

bool NGTR1CrystalsIsSlot(int32_t slot) {
	return slot >= 0 && slot < NUMBER_OBJECTS && slot_kind[slot] != CRYSTAL_NONE;
}

void NGTR1CrystalsInitLevel() {
	f5_pressed = f5_asked = false;
	ResolveTestPosition(&save_set);
	ResolveTestPosition(&pickup_set);
	for (CrystalSettings &s : trigger_set)
		ResolveTestPosition(&s);
	if (Debug() && (has_save || has_pickup)) {
		fprintf(stderr, "TR1_CRYSTALS: level %d starts, %d held, F5 %s\n", (int32_t)gfCurrentLevel, crystals_held,
		        Barred() ? "barred" : "free");
		fflush(stderr);
	}
}

bool NGTR1CrystalsSaveKey(bool key_down) {
	if (InventoryActive)
		return key_down;
	if (f5_pressed) {
		f5_pressed = f5_asked = false;
		return false;
	}
	if (f5_asked) {
		f5_pressed = true;
		return true;
	}
	if (key_down && Barred()) {
		if (Debug()) {
			fprintf(stderr, "TR1_CRYSTALS: gc=%u F5 barred\n", (uint32_t)GlobalCounter);
			fflush(stderr);
		}
		return false;
	}
	return key_down;
}

void NGTR1CrystalsBeforeSave() {
	if (!has_save && !has_pickup)
		return;

	if (f5_asked) {
		if (crystal_item < 0 || crystal_item >= level_items)
			return;
		ITEM_INFO *item = &items[crystal_item];
		const CrystalSettings *s = &save_set;
		const bool last = s->uses && ++item->item_flags[0] == s->uses;
		if (Debug()) {
			fprintf(stderr, "TR1_CRYSTALS: gc=%u a save with crystal item %d, use %d of %d%s\n", (uint32_t)GlobalCounter,
			        (int32_t)crystal_item, (int32_t)item->item_flags[0], (int32_t)s->uses, last ? " - used up" : "");
			fflush(stderr);
		}
		if (last) {
			Sound(s->sfx_last, item);
			Remove(s, crystal_item);
		} else
			Sound(s->sfx_use, item);
		return;
	}

	if (has_pickup && crystals_held > 0) {
		crystals_held--;
		if (Debug()) {
			fprintf(stderr, "TR1_CRYSTALS: gc=%u a save spends a crystal, %d held, F5 %s\n", (uint32_t)GlobalCounter, crystals_held,
			        Barred() ? "barred" : "free");
			fflush(stderr);
		}
	}
}

bool NGTR1CrystalsFlipEffect(int32_t number) {
	if (number != 1 && number != 2)
		return false;
	if (!has_pickup)
		return true;   // the plugin takes the trigger and does nothing
	if (number == 1)
		ng_current_value = crystals_held;
	else if (ng_current_value >= 0 && ng_current_value <= CRYSTALS_MAX)
		crystals_held = ng_current_value;
	if (Debug()) {
		fprintf(stderr, "TR1_CRYSTALS: gc=%u flipeffect %d, %d held, CurrentValue %d\n", (uint32_t)GlobalCounter, number,
		        crystals_held, ng_current_value);
		fflush(stderr);
	}
	return true;
}

// The plugin's GLOBAL struct: the crystal item, the count (a dword at +2), F5 down for a crystal, a crystal asks,
// saving barred, and the byte AddNGToken rounds 9 up with.
void NGTR1CrystalsGetGlobal(uint8_t out[10]) {
	const uint32_t held = (uint32_t)crystals_held;
	out[0] = (uint8_t)(crystal_item & 0xff);
	out[1] = (uint8_t)((uint16_t)crystal_item >> 8);
	for (int32_t i = 0; i < 4; i++)
		out[2 + i] = (uint8_t)(held >> (8 * i));
	out[6] = f5_pressed;
	out[7] = f5_asked;
	out[8] = Barred();
	out[9] = 0;
}

void NGTR1CrystalsSetGlobal(const uint8_t in[10]) {
	crystal_item = (int16_t)(in[0] | (in[1] << 8));
	const uint32_t held = (uint32_t)in[2] | ((uint32_t)in[3] << 8) | ((uint32_t)in[4] << 16) | ((uint32_t)in[5] << 24);
	crystals_held = held > (uint32_t)CRYSTALS_MAX ? CRYSTALS_MAX : (int32_t)held;
	f5_pressed = in[6] != 0;
	f5_asked = in[7] != 0;
}

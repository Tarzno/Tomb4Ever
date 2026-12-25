#include "../../tomb4/pch.h"
#include "trng_akyvmix02_tools.h"
#include <cstdio>
#include <cstring>
#include <vector>
#include "trng.h"
#include "trng_akyvmix.h"
#include "trng_akyvmix03_tools.h"
#include "trng_action.h"
#include "trng_condition.h"
#include "trng_diary.h"
#include "trng_extra_state.h"
#include "trng_flipeffect.h"
#include "trng_script_parser.h"
#include "trng_script_table.h"
#include "trng_triggergroup.h"
#include "../control.h"
#include "../gameflow.h"
#include "../lara.h"
#include "../spotcam.h"
#include "../text.h"
#include "../../specific/3dmath.h"
#include "../../specific/file.h"
#include "../../specific/function_stubs.h"
#include "../../specific/LoadSave.h"
#include "../../specific/output.h"

// Log 1308. Plugin_AkyVMix02 (one build, md5 a1f36606): flipeffects 585 / 586 (0x1000176f, 0x100017d6), 588 - 590 (0x1000a53a..),
// 593 (0x1000a747), 600 / 601 (0x1000ae63, 0x1000b020); conditions 110 (0x1000b6a3), 113 (0x1000c7d0), 115 (0x100124dc). No installed
// game uses one, and the plugin's help file was not to be had: names and meanings are from its code and its author's release note
// ("creature shadow on/off", "new diagnostic screen", "activating triggers during menus or loadscreens", "switch sequences",
// "checking the ID of the previous level"). What differs from the plugin is marked CORRECTED
// (nine slips); docs/deliberate-deviations.md lists it.

static bool Trace() {
	return T4P_GETENV("T4P_DEBUG_AKYVMIX") != NULL;
}

// The plugin's `Parameters=` records of categories 2 (the diagnostic screen), 4 (triggers in the menus) and 8 (switch sequences).
struct AkyVMix02ToolsRecord {
	uint32_t level;
	uint32_t category;
	uint16_t words[12];
};
static std::vector<AkyVMix02ToolsRecord> records;

bool NGAkyVMix02ToolsRecord(uint32_t level, uint32_t category, const uint16_t *words, uint32_t count) {
	if ((category != 2 && category != 4 && category != 8) || count < 2)
		return false;
	AkyVMix02ToolsRecord *record = NULL;
	for (AkyVMix02ToolsRecord &r : records) {
		if (r.level == level && r.category == category && r.words[0] == words[0])
			record = &r;   // read again
	}
	if (!record) {
		records.push_back({});
		record = &records.back();
	}
	record->level = level;
	record->category = category;
	for (uint32_t i = 0; i < 12; i++)
		record->words[i] = i < count ? words[i] : 0xffff;
	return true;
}

// The record's words behind its id, or NULL. CORRECTED: a missing one left the plugin with the record it had read last.
static const uint16_t *FindRecord(uint32_t category, uint16_t id, int32_t trigger) {
	for (const AkyVMix02ToolsRecord &r : records) {
		if (r.level == (uint32_t)gfCurrentLevel && r.category == category && r.words[0] == id)
			return r.words;
	}
	static int32_t reported = -1;
	if (reported != (trigger << 16 | id)) {
		reported = trigger << 16 | id;
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix02 flipeffect %d: this level has no Parameters record %u for it - nothing done", trigger, (uint32_t)id);
	}
	return NULL;
}

static uint16_t Get16(const uint8_t *p, int32_t at) {
	return (uint16_t)(p[at] | p[at + 1] << 8);
}

static void Put16(uint8_t *p, int32_t at, int32_t value) {
	p[at] = (uint8_t)value;
	p[at + 1] = (uint8_t)(value >> 8);
}

// ---------------------------------------------------------------------------
// A slot's shadow: flipeffects 585 "off" / 586 "on again", condition 115
// ---------------------------------------------------------------------------
//
// <&> a slot (0..126 as it is, from 127 on + 300: the slots TRNG added), (E) one of five places. The plugin writes 0 into the
// slot's shadow size (slot memory, field 12) and keeps the size it had. Its place is LEVEL data; after a load the slot table is
// fresh, so the zero is written again (cbInitLevel, 0x10001270).
//
// CORRECTED: a place taken by a second slot let the first one keep no shadow and gave the second one none to lose (only its number
// was changed); 586 naming another slot than the place holds gave THAT one the shadow; one slot in two places lost its shadow for
// good (the second place had saved the 0); the level's own "Selected Slot" (TRNG's slot memory) was changed; (E) above 4 wrote past
// the five places.

static const int32_t SHADOW_PLACES = 5;

struct ShadowPlace {
	bool off;
	uint16_t slot;
	int16_t size;   // what the slot had
};
static ShadowPlace shadows[SHADOW_PLACES];

static uint16_t SlotOfCode(int32_t code) {
	code &= 0xffff;
	return (uint16_t)(code < 127 ? code : code + 300);
}

static bool SlotHasNoShadow(uint16_t slot) {
	for (const ShadowPlace &p : shadows) {
		if (p.off && p.slot == slot)
			return true;
	}
	return false;
}

static void ShadowEnd(ShadowPlace &p) {
	if (!p.off)
		return;
	p.off = false;
	if (p.slot < NUMBER_OBJECTS && !SlotHasNoShadow(p.slot))
		objects[p.slot].shadow_size = p.size;
}

static void ShadowFlip(bool off, uint16_t slot, uint16_t place) {
	if (place >= SHADOW_PLACES || (off && slot >= NUMBER_OBJECTS)) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix02 flipeffect %d: place %u, slot %u - there are %d places and %d slots; nothing done",
		      off ? 585 : 586, (uint32_t)place, (uint32_t)slot, SHADOW_PLACES, (int32_t)NUMBER_OBJECTS);
		return;
	}
	ShadowPlace &p = shadows[place];
	if (!off) {
		ShadowEnd(p);
	} else if (!p.off || p.slot != slot) {
		ShadowEnd(p);
		p.size = objects[slot].shadow_size;
		for (const ShadowPlace &other : shadows) {
			if (other.off && other.slot == slot)
				p.size = other.size;
		}
		p.slot = slot;
		p.off = true;
		objects[slot].shadow_size = 0;
	}
	if (Trace()) {
		fprintf(stderr, "AKYVMIX02_SHADOW: gc=%u flipeffect %d place %u slot %u: size now %d\n", (uint32_t)GlobalCounter, off ? 585 : 586,
		        (uint32_t)place, (uint32_t)slot, slot < NUMBER_OBJECTS ? (int32_t)objects[slot].shadow_size : -1);
		fflush(stderr);
	}
}

// ---------------------------------------------------------------------------
// Switch sequences: flipeffects 600 "start / stop", 601 "from the beginning", condition 110
// ---------------------------------------------------------------------------
//
// Parameters=PARAM (category 8): id 1..30, mode, the animation of a switch that is ON, the one of a switch that goes OFF, two to five
// switches (NGLE numbers) in their right order; both animations counted from the slot's first. Every cycle (cbCycleBegin's end,
// 0x10016e71..0x10018e5a) each running sequence
//   * takes a step when exactly the first n switches are on and n - 1 steps were done,
//   * with all of them on is 1 "right" (every step done) or 2 "wrong", else 0 - what condition 110 asks (1),
//   * may push them all off again: mode 3 when the order was wrong; mode 2 is the last of several sequences over the SAME switches,
//     each another order (the numbers before it in modes 0, 1, 1..): when none of them was right,
//   * and when Lara pushes one off, the others go off too and the steps begin anew.
//
// CORRECTED: coming back to a level by the hub forgot the steps (cbInitLevel sets them for FIL 0x3c too), with the switches still on:
// never right again. Mode 2 with no running sequence before it read a byte that was not its own. A sequence with fewer switches than
// the one that had its number before took the old one's as on. 601 asked for a switch "-1" when there are only two.

static const int32_t SEQUENCES = 30;
static const int32_t SEQUENCE_SWITCHES = 5;

struct Sequence {
	bool running;
	uint8_t mode;
	uint8_t anim_on;
	uint8_t anim_off;
	uint8_t steps;    // 0..5
	uint8_t state;    // 0 not all on, 1 right, 2 wrong
	int16_t item[SEQUENCE_SWITCHES];   // -1 = none
};
static Sequence sequences[SEQUENCES];
static uint8_t sequence_last;   // 0x1003ed3f, the number given last - 1

static bool Asks(uint16_t condition, int32_t item, uint8_t extra) {
	bool restore = false, skip = false;
	int32_t repeat = 0;
	return NGRunCondition(0, condition, (uint16_t)item, extra, &restore, &skip, &repeat, SCANF_SCRIPT_TRIGGER) != 0;
}

static bool SwitchPlays(int16_t item, uint8_t animation) {   // TRNG's condition 21
	return item >= 0 && item < level_items && Asks(CREATURE_CURRENT_ANIMATION_0_31_IS, item, animation);
}

static void SwitchPushOff(int16_t item, uint8_t animation) {   // TRNG's action 15
	if (item >= 0 && item < level_items)
		NGExecuteActionTrigger(0, (uint16_t)(FORCE_ANIMATION_0_TO_31_ON_ITEM | animation << 8), item, SCANF_SCRIPT_TRIGGER);
}

static bool SwitchIsOn(int16_t item, uint8_t animation) {
	if (item < 0 || item >= level_items)
		return false;
	return items[item].anim_number == objects[items[item].object_number].anim_index + animation;
}

// How many switches: 2 to 5 without a gap, 0 for anything else (the plugin does nothing then).
static int32_t SequenceCount(const Sequence &q) {
	int32_t count = 2;
	while (count < SEQUENCE_SWITCHES && q.item[count] != -1)
		count++;
	for (int32_t i = count; i < SEQUENCE_SWITCHES; i++) {
		if (q.item[i] != -1)
			return 0;
	}
	return count;
}

static void SequenceFlip(int32_t number, uint16_t id, uint16_t extra) {
	const uint16_t *w = FindRecord(8, id, number);
	if (!w)
		return;
	if (id < 1 || id > SEQUENCES) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix02 flipeffect %d: a switch sequence has a number from 1 to %d, not %u - nothing done", number, SEQUENCES, (uint32_t)id);
		return;
	}
	Sequence &q = sequences[id - 1];
	sequence_last = (uint8_t)(id - 1);
	q.mode = (uint8_t)w[1];
	q.anim_on = (uint8_t)w[2];
	q.anim_off = (uint8_t)w[3];
	for (int32_t i = 0; i < SEQUENCE_SWITCHES; i++)
		q.item[i] = w[4 + i] == 0xffff ? (int16_t)-1 : (int16_t)NGScriptItemIndex(w[4 + i]);
	if (number == 600) {
		if (extra == 0)
			q.running = true;
		else if (extra == 1)
			q.running = false;
	} else {
		const int32_t count = SequenceCount(q);
		if (count)
			q.steps = 0;
		for (int32_t i = 0; i < count; i++) {
			if (SwitchPlays(q.item[i], q.anim_on))
				SwitchPushOff(q.item[i], q.anim_off);
		}
	}
	if (Trace()) {
		fprintf(stderr, "AKYVMIX02_SEQUENCE: gc=%u flipeffect %d number %u (E) %u: mode %u, animations %u / %u, switches %d %d %d %d %d, %s\n",
		        (uint32_t)GlobalCounter, number, (uint32_t)id, (uint32_t)extra, (uint32_t)q.mode, (uint32_t)q.anim_on, (uint32_t)q.anim_off,
		        q.item[0], q.item[1], q.item[2], q.item[3], q.item[4], q.running ? "running" : "off");
		fflush(stderr);
	}
}

static void SequencesCycle() {
	int32_t chain = 0;   // the sequences before this one over the same switches: 1 right, 2 wrong, added up; one right makes it odd
	int32_t chain_of = -1;
	for (int32_t k = 0; k < SEQUENCES; k++) {
		Sequence &q = sequences[k];
		if (!q.running)
			continue;
		const int32_t count = SequenceCount(q);
		if (!count)
			continue;
		int32_t on = 0, first = 0;
		for (int32_t i = 0; i < count; i++) {
			if (SwitchIsOn(q.item[i], q.anim_on)) {
				if (first == i)
					first++;
				on++;
			}
		}
		const uint8_t before = q.state, steps_before = q.steps;
		if (on == first && on == q.steps + 1)
			q.steps++;
		q.state = on < count ? 0 : q.steps == count ? 1 : 2;

		if (chain_of != k - 1)
			chain = 0;
		chain_of = k;
		if (q.state == 0)
			chain = 0;
		else if (q.mode == 1 || q.mode == 2)
			chain += q.state;
		else
			chain = q.state;
		if (Trace() && (q.state != before || q.steps != steps_before)) {
			fprintf(stderr, "AKYVMIX02_SEQUENCE: gc=%u number %d: step %u of %d, %d on, %s\n", (uint32_t)GlobalCounter, k + 1, (uint32_t)q.steps, count, on,
			        q.state == 1 ? "right" : q.state == 2 ? "wrong" : "not all on");
			fflush(stderr);
		}

		if (q.state && (q.mode == 2 || q.mode == 3) && !(chain & 1)) {
			for (int32_t i = 0; i < count; i++)
				SwitchPushOff(q.item[i], q.anim_off);
		}
		for (int32_t i = 0; i < count; i++) {
			if (!SwitchPlays(q.item[i], q.anim_off))
				continue;
			q.steps = 0;
			for (int32_t j = 0; j < count; j++) {
				if (j != i && SwitchPlays(q.item[j], q.anim_on))
					SwitchPushOff(q.item[j], q.anim_off);
			}
		}
	}
}

// ---------------------------------------------------------------------------
// Triggers in the menus: flipeffect 593
// ---------------------------------------------------------------------------
//
// Parameters=PARAM (category 4): id, one of five places (1..5), a TriggerGroup, three words of screens (below), a key's scan code
// that starts it (IGNORE = at once), a number of frames, a second TriggerGroup, "in turn". Each drawn frame a place whose screen is
// up performs its group (TRNG's flipeffect 118, once):
//   no frames, no second group     every frame
//   frames                         once, when that many have gone
//   a second group, with frames    the first every frame, the second at the end
//   "in turn"                      the first, and after so many frames the second, and so on: for ever (0), until the key of that
//                                  scan code (above 0) or for so many frames (below 0)
// Leaving the screen begins it all anew. A word with 0x400 means "not one of these". The place is LEVEL data, how far it is is not.
//
// CORRECTED: the plugin guesses that a screen is being left from the select key alone - a key press on an empty slot counted as a
// load, "Exit" as a new game; here it is what the player chose. An unknown screen bit made "left" impossible; a group above 255
// performed another one; the inventory's load list was over two frames after the choice, every other after ten.

enum {   // word 1: the title
	SCREENS_A_TITLE = 0x01, SCREENS_A_LEVELS = 0x02, SCREENS_A_LOAD = 0x04, SCREENS_A_OPTIONS = 0x08, SCREENS_A_KEYS = 0x10,
	// word 2: in the game
	SCREENS_B_PAUSE = 0x01, SCREENS_B_STATISTICS = 0x02, SCREENS_B_OPTIONS = 0x04, SCREENS_B_KEYS = 0x08, SCREENS_B_INVENTORY = 0x10,
	SCREENS_B_INVENTORY_LOAD = 0x20, SCREENS_B_LOAD = 0x40, SCREENS_B_INVENTORY_SAVE = 0x80, SCREENS_B_SAVE = 0x100, SCREENS_B_EXAMINE = 0x200,
	// word 3: the screen goes dark for a load - a new game, the level select, a savegame from the title / the inventory / the list; the
	// backup of flipeffect 594; "Exit to Title"; Lara's death; the level door of flipeffect 592, to another level / to level 99
	SCREENS_C_NEW_GAME = 0x01, SCREENS_C_LEVELS = 0x02, SCREENS_C_TITLE_LOAD = 0x04, SCREENS_C_INVENTORY_LOAD = 0x08, SCREENS_C_LOAD = 0x10,
	SCREENS_C_BACKUP = 0x20, SCREENS_C_EXIT = 0x40, SCREENS_C_DEATH = 0x80, SCREENS_C_DOOR = 0x100, SCREENS_C_DOOR_99 = 0x200,
	SCREENS_NOT = 0x400,
	SCREENS_A_ALL = 0x1f, SCREENS_B_ALL = 0x3ff, SCREENS_C_ALL = 0x3ff,
};

static const int32_t MENU_PLACES = 5;

struct MenuPlace {
	uint16_t group, screens[3], key, second;
	int16_t frames, in_turn;
	// not saved, as in the plugin
	uint8_t left;      // 0x1003edc2: 1 the screen is not up, 2 done
	bool started;      // 0x1003edc7
	bool ended;        // 0x1003edcc: "in turn" is over until the screen is left
	bool other;        // 0x1003eddb: the second group is next
	uint16_t count;    // 0x1003edb8
	uint16_t total;    // 0x1003edd1
};
static MenuPlace menu_places[2][MENU_PLACES];   // AkyVMix02's and AkyVMix03's
static uint8_t menu_last[2];   // 0x1003e71a / 0x10020559, the place given last - 1

struct ScreenBits {
	uint16_t up[3];
};

static void MenuPerform(uint16_t group) {
	if (group == 0xffff)
		return;
	NGTriggerGroupFunction(group, TRIGGER_GROUP_EXECUTION_SINGLE);
}

static void MenuPlaceFrame(MenuPlace &m, const ScreenBits &bits) {
	static const uint16_t all[3] = {SCREENS_A_ALL, SCREENS_B_ALL, SCREENS_C_ALL};
	const bool inverted = ((m.screens[0] | m.screens[1] | m.screens[2]) & SCREENS_NOT) != 0;
	bool any = false, any_not = false;
	for (int32_t w = 0; w < 3; w++) {
		if (m.screens[w] & bits.up[w] & all[w]) {
			any = true;
			if (m.screens[w] & SCREENS_NOT)
				any_not = true;
		}
	}
	const bool up = inverted ? !any_not : any;
	if (inverted ? any : !any)
		m.left = 1;

	if (!up)
		m.ended = false;
	else if (m.key == 0xffff || Asks(KEYBOARD_SCANCODE_IS_CURRENTLY, m.key, 1))
		m.started = true;

	const auto left_it = [&]() {
		m.count = 0;
		m.left = 0;
		m.started = false;
	};
	if (!m.started)
		return;
	if (m.frames != -1 && m.second == 0xffff) {
		if (m.left == 0)
			m.count++;
		else if (m.left == 1)
			left_it();
		if ((int32_t)m.count < m.frames)
			return;
		m.count = 0;
		m.left = 2;
	}

	if (m.in_turn == -1) {
		if (m.second == 0xffff) {
			MenuPerform(m.group);
			m.started = false;
			return;
		}
		if (m.left == 0) {
			m.count++;
			MenuPerform(m.group);
		} else if (m.left == 1) {
			left_it();
		}
		if ((int32_t)m.count < m.frames)
			return;
		m.count = 0;
		m.left = 2;
		MenuPerform(m.second);
		m.started = false;
		return;
	}

	if (m.left == 0 && !m.ended) {
		if ((int32_t)m.count == m.frames)
			m.count = 0;
		if (m.count == 0) {
			m.other = !m.other;
			MenuPerform(m.other ? m.group : m.second);
		}
		m.count++;
		if (m.in_turn < 0)
			m.total++;
	}
	if (m.left == 1 || (m.in_turn > 0 && Asks(KEYBOARD_SCANCODE_IS_CURRENTLY, m.in_turn, 1)) || (m.in_turn < 0 && (int32_t)m.total >= -m.in_turn)) {
		m.ended = m.left != 1;
		m.total = 0;
		m.other = false;
		left_it();
	}
}

// ---------------------------------------------------------------------------
// The builder's screen of numbers: flipeffects 588 "show / hide", 589 / 590 "a variable into the log / no more"
// ---------------------------------------------------------------------------
//
// The variables have the numbers of the text panels' selectors (NGAkyVMix02ReadSelector): 0..44 the game's whole numbers, 45..89 the
// level's, 90.. TRNG's memories. Parameters=PARAM (category 2): id, where the first line stands (1..4: 60, 200, 350, 550), the
// letters (1 little, 2 half, 3 normal, 4 double), how far right the values stand, the lines' distance, the colour, four words of
// pages, and a variable (0..89) whose bits are listed below. The page words name fixed runs of variables; each is one line, its name
// at 25 and its value at 25 + the distance. The state is GAME data.
//
// The original's numbers are pixels of the author's window; here of one 768 high. CORRECTED: the list of bits ended at 30; "relative"
// of an animation's Next Frame was counted from this animation's first frame, not from the next one's; a number above 305 wrote
// past the list. [port] The plugin writes a chosen variable into TRNG's log every frame; here when it changes, once a second at most.

static const int32_t VARIABLES = 306;

static const char *const variable_names[VARIABLES - 90 - 10] = {   // 90..223, 234..305
	"Save0(S)-Last found item", "Save1(S)-Last AnimCom item", "Save2(S)-Item Memory item", "Save3(S)-Lara index", "Save4(S)-Lara hand attached",
	"Save5(S)-Lara hand curr. item", "Save6(S)-Lara hand next item", "Save7(S)-Lara current weapon", "Save8(S)-Lara environment",
	"Save9(S)-Lara climb sector test", "Save10(S)-Lara air", "Save11(S)-Lara time in death", "Save12(S)-Lara flare time in hand",
	"Save13(S)-Big weapon fake item", "Save14(S)-Lara weapon on back", "Save15(S)-Lara poison1", "Save16(S)-Lara poison2",
	"Save17(B)-Lara special status", "Save18(B)-Lara special status2", "Save19(L)-Item addr.aimed by Lara", "Save20(S)-Lara torch status",
	"Save21(S)-Lara flare in hand test", "Save22(S)-Lara automatic.aim test", "Save23(S)-Lara horizontal rope pos.", "Save24(L)-Lara on rope test",
	"Save25(B)-Pistols in inventory", "Save26(B)-Uzi in inventory", "Save27(B)-Shotgun in inventory", "Save28(B)-Crossbow in inventory",
	"Save29(B)-Gren.gun in inventory", "Save30(B)-Revolver in inventory", "Save31(B)-Lasersight in inventory", "Save32(B)-Binoculars in inventory",
	"Save33(B)-Crowbar in inventory", "Save34(B)-Mech.scarab in invent.", "Save35(B)-Small w.skin in invent.", "Save36(B)-Big waterskin in invent.",
	"Save37(B)-Examine1 in inventory", "Save38(B)-Examine2 in inventory", "Save39(B)-Examine3 in inventory", "Save40(B)-Puzzle Item1 in invent.",
	"Save41(B)-Puzzle Item2 in invent.", "Save42(B)-Puzzle Item3 in invent.", "Save43(B)-Puzzle Item4 in invent.", "Save44(B)-Puzzle Item5 in invent.",
	"Save45(B)-Puzzle Item6 in invent.", "Save46(B)-Puzzle Item7 in invent.", "Save47(B)-Puzzle Item8 in invent.", "Save48(B)-Puzzle Item9 in invent.",
	"Save49(B)-Puzzle Item10 in invent.", "Save50(B)-Puzzle Item11 in invent.", "Save51(B)-Puzzle Item12 in invent.",
	"Save52(B)-Puz.Combo 1-4 in invent.", "Save53(B)-Puz.Combo 5-8 in invent.", "Save54(B)-Key Item1-8 in invent.", "Save55(B)-Key Item9-12 in invent.",
	"Save56(B)-Pickup Items in invent.", "Save57(B)-Quest Items in invent.", "Save58(S)-Small medipack in inv.", "Save59(S)-Big medipack in invent.",
	"Save60(S)-Flares in inventory", "Save61(S)-Pistols ammo in invent.", "Save62(S)-Uzi ammo in inventory", "Save63(S)-Revolver ammo in inv.",
	"Save64(S)-Sg.norm.ammo in inv.", "Save65(S)-Sg.wides.ammo in inv.", "Save66(S)-Normal grenade in inv.", "Save67(S)-Super grenade in inv.",
	"Save68(S)-Flash grenade in inv.", "Save69(S)-Normal arrow in inv.", "Save70(S)-Poisoned arrow in inv.", "Save71(S)-Explosive arrow in inv.",
	"Save72(S)-Mech.scarab still to use", "Save73(B)-Actual level ID", "Save74(L)-Stat.time (=game+inv.)", "Save75(L)-Distance travelled",
	"Save76(S)-Used ammos", "Save77(B)-Secrets found", "Save78(B)-Used medipacks", "Save79(L)-Screen timer", "Save80(S)-Killed enemies",
	"Save81(L)-Fog color", "Save82(B)-Auto-aiming", "Save83(L)-Inventory closed at item", "Save84(S)-Slot Memory slot",
	"Save85(S)-Animation memory anim.", "Save86(L)-Game time (no Stat.time!)", "Save87(S)-Lara last item", "Save88(S)-Weap.anim.curr.frame",
	"Save89(S)-Current weapon anim.", "Save90(S)-T/f/w anim.curr.frame", "Save91(S)-Curr.torch/flare/weap.an.", "Save92(S)-(removed)",
	"Save93(S)-Item enabled trigger", "Item0(L)-Floor level below", "Item1(L)-Contact flags", "Item2(L)-Visible mesh flags", "Item3(S)-Slot ID",
	"Item4(S)-State ID now", "Item5(S)-State ID next", "Item6(S)-State ID at AI objects", "Item7(S)-Animation Now", "Item8(S)-Frame Now",
	"Item9(S)-Actual room", "Item10(S)-Horizontal speed", "Item11(S)-Vertical/underwater speed", "Item12(S)-Actual health points",
	"Item13(S)-Object timer", "Item14(S)-Object buttons", "Item15(B)-Object status", "Item16(S)-Unknown (grenade)", "Item17(S)-OCB typed",
	"Item18(B)-Unknown (sprite1)", "Item19(B)-Unknown (sprite2)", "Item20(S)-Transparence level", "Item21(S)-Custom A", "Item22(S)-Custom B",
	"Item23(S)-Custom C", "Item24(S)-Custom D", "Item25(L)-Position X", "Item26(L)-Position Y", "Item27(L)-Position Z", "Item28(S)-Facing vertical",
	"Item29(S)-Facing horizontal", "Item30(S)-Facing rotation", "Item31(L)-Red ambience light", "Item32(L)-Green ambience light",
	"Item33(L)-Blue ambience light", "Item34(L)-RGB ambience light", "Item35(L)-Red ambience light diff.", "Item36(L)-Green amb. light diff.",
	"Item37(L)-Blue ambience light diff.", "Item38(L)-Amb.light change degrees", "Item39(L)-Item flags", "Invt0(S)-Item Slot",
	"Invt1(S)-Top border (vertical pos.)", "Invt2(S)-Distance of camera", "Invt3(S)-X facing", "Invt4(S)-Y facing", "Invt5(S)-Z facing",
	"Invt6(S)-View flags", "Invt7(S)-String of name", "Invt8(L)-Unknown", "Invt9(S)-Type flags", "Code0(S)-Audio on channel1",
	"Code1(S)-Audio on channel2", "Code2(B)-Script Options flags", "Code3(B)-Level ID", "Code4(S)-Script Level flags", "Code5(L)-Earthquake intensity",
	"Code6(S)-Screen width (pixels)", "Code7(S)-Screen height (pixels)", "Code8(L)-Keyboard command hit", "Code9(S)-Dash bar value",
	"Code10(L)-Inventory item required", "Code11(L)-Inventory item just chosen", "Code12(L)-Game+menus all time", "Code13(L)-Flyby-in-progress test",
	"Code14(B)-New game/save loaded", "Code15(L)-Music volume", "Code16(L)-Sound SFX volume", "Code17(L)-Camera mode now", "Code18(L)-Camera mode next",
	"Code19(B)-Speed layer1", "Code20(B)-Speed layer2", "Code21(B)-Fog bulbs disabled", "Code22(L)-Stat.time (=game+inv.)",
	"Code23(S)-Current vehicle index", "Slot0(S)-Number of meshes", "Slot1(S)-First mesh index", "Slot2(L)-Pointer (initialization proc.)",
	"Slot3(L)-Pointer (main cont.proc.)", "Slot4(L)-Pointer (special floor proc.)", "Slot5(L)-Pointer (special ceil.proc.)",
	"Slot6(L)-Pointer (emitter procedure)", "Slot7(L)-Pointer (collision procedure)", "Slot8(S)-Distance to enable MIP",
	"Slot9(S)-Maximal health points", "Slot10(S)-Distance to detect Lara", "Slot11(S)-Unknown (to Custom B)", "Slot12(S)-Footstep (shadow)",
	"Slot13(S)-Test attack Lara", "Slot14(S)-Main flags", "Slot15(L)-Pointer (draw extra proc.)", "Slot16(L)-Shatterable meshes", "Slot17(L)-Unknown",
	"Slot18(S)-First animation index", "Anim0(B)-Frame rate", "Anim1(B)-Frame size (byte/frame)", "Anim2(S)-State ID", "Anim3(S)-Unknown",
	"Anim4(S)-Speed", "Anim5(S)-Low Acceleration", "Anim6(S)-High Acceleration", "Anim7(S)-Unknown", "Anim8(S)-Next speed",
	"Anim9(S)-Next Low Acceleration", "Anim10(S)-Next High Acceleration", "Anim11(S)-First abs. Frame index", "Anim12(S)-Last abs. Frame index",
	"Anim13(S)-Next Animation", "Anim14(S)-Next Frame", "Anim15(S)-State Changes amount", "Anim16(S)-Abs.ID: 1st State Change",
	"Anim17(S)-AnimCommands amount", "Anim18(S)-Abs.ID: 1st AnimComm.",
};

struct PageRun {
	uint8_t word;
	uint16_t flag, from, to;
};
static const PageRun page_runs[] = {
	{0, 0x0001, 0, 89},     {0, 0x0002, 0, 44},     {0, 0x0004, 45, 89},    {0, 0x0008, 0, 22},     {0, 0x0010, 23, 44},
	{0, 0x0020, 45, 67},    {0, 0x0040, 68, 89},    {0, 0x0080, 0, 11},     {0, 0x0100, 12, 22},    {0, 0x0200, 23, 33},
	{0, 0x0400, 34, 44},    {0, 0x0800, 45, 56},    {0, 0x1000, 57, 67},    {0, 0x2000, 68, 78},    {0, 0x4000, 79, 89},
	{1, 0x0001, 90, 183},   {1, 0x0002, 90, 136},   {1, 0x0004, 137, 183},  {1, 0x0008, 90, 113},   {1, 0x0010, 114, 136},
	{1, 0x0020, 137, 160},  {1, 0x0040, 161, 183},  {1, 0x0080, 90, 101},   {1, 0x0100, 102, 113},  {1, 0x0200, 114, 125},
	{1, 0x0400, 126, 136},  {1, 0x0800, 137, 148},  {1, 0x1000, 149, 160},  {1, 0x2000, 161, 172},  {1, 0x4000, 173, 183},
	{2, 0x0001, 184, 223},  {2, 0x0002, 184, 203},  {2, 0x0004, 204, 223},  {2, 0x0008, 184, 193},  {2, 0x0010, 194, 203},
	{2, 0x0020, 204, 213},  {2, 0x0040, 214, 223},  {3, 0x0001, 224, 233},  {3, 0x0002, 234, 243},  {3, 0x0004, 244, 267},
	{3, 0x0008, 244, 255},  {3, 0x0010, 256, 267},  {3, 0x0020, 268, 286},  {3, 0x0040, 268, 277},  {3, 0x0080, 278, 286},
	{3, 0x0100, 287, 305},  {3, 0x0200, 287, 296},  {3, 0x0400, 297, 305},
};

struct NumbersScreen {
	uint8_t place, letters, colour, bits_of, shown;
	int16_t distance, line;
	uint16_t pages[4];
};
static NumbersScreen numbers;
static uint8_t logged[VARIABLES];
static uint16_t logged_last;

static void VariableName(int32_t v, char *out, size_t size) {
	if (v < 45)
		snprintf(out, size, "GIN%d", v + 1);
	else if (v < 90)
		snprintf(out, size, "LIN%d", v - 44);
	else if (v < 224)
		snprintf(out, size, "%s", variable_names[v - 90]);
	else if (v < 229)
		snprintf(out, size, "GFN%d", v - 223);
	else if (v < 234)
		snprintf(out, size, "LFN%d", v - 228);
	else
		snprintf(out, size, "%s", variable_names[v - 100]);
}

static int32_t NgleItem(int32_t item) {
	for (int32_t i = 0; item >= 0 && i < NG_SCRIPT_ID_TABLE_SIZE; i++) {
		if (ng_script_id_table[i].script_index == item)
			return i;
	}
	return -1;
}

static int32_t NgleRoom(int32_t room_number) {
	for (int32_t i = 0; room_number >= 0 && i < NG_ROOM_REMAP_TABLE_SIZE; i++) {
		if (ng_room_remap_table[i].room_index == room_number)
			return i;
	}
	return -1;
}

// The slot an animation belongs to: the one with the last first animation at or before it.
static int32_t SlotOfAnimation(int32_t animation) {
	int32_t slot = -1;
	for (int32_t s = 0; s < NUMBER_OBJECTS; s++) {
		if (objects[s].loaded && objects[s].nmeshes > 0 && objects[s].anim_index >= 0 && objects[s].anim_index <= animation &&
		    (slot < 0 || objects[s].anim_index > objects[slot].anim_index))
			slot = s;
	}
	return slot;
}

static void VariableText(int32_t v, char *out, size_t size) {
	bool decimal = false;
	int32_t value = 0;
	double real = 0.0;
	NGAkyVMix02ReadSelector((uint16_t)v, &decimal, &value, &real);
	if (decimal) {
		snprintf(out, size, "%0.3f", real);
		return;
	}
	if (v >= 184 && v <= 223) {   // the Selected Item
		const int32_t i = ng_selected_item_index;
		const bool there = i >= 0 && i < level_items;
		int32_t n = snprintf(out, size, "(Item %d, Slot %d, Room %d) %d", i, there ? (int32_t)items[i].object_number : -1,
		                     there ? NgleRoom(items[i].room_number) : -1, value);
		out += n;
		size -= (size_t)n;
		switch (v - 184) {
			case 7: snprintf(out, size, " (relative anim. %d)", there ? value - objects[items[i].object_number].anim_index : 0); break;
			case 8: snprintf(out, size, " (relative frame %d)", there ? value - anims[items[i].anim_number].frame_base : 0); break;
			case 9: snprintf(out, size, " (NGLE ID %d)", NgleRoom(value)); break;
			case 13: snprintf(out, size, " (%d seconds)", value / 30); break;
			case 14: snprintf(out, size, " (%d / %d)", value & 0xff, value >> 8); break;
			case 31: case 32: case 33: snprintf(out, size, " (color %d)", value / 8); break;
			default: break;
		}
		return;
	}
	if (v >= 234 && v <= 243) {
		snprintf(out, size, "(Inv.code %d) %d", (int32_t)ng_selected_inventory_item_memory, value);
		return;
	}
	if (v >= 268 && v <= 286) {
		int32_t n = snprintf(out, size, "(Slot %d) %d", ng_selected_slot_index, value);
		if (v == 269)
			snprintf(out + n, size - (size_t)n, " (real index %d)", value / 2);
		else if (v == 276)
			snprintf(out + n, size - (size_t)n, " (sector %d)", value / 256);
		return;
	}
	if (v >= 287) {
		const int32_t a = ng_selected_animation_index, slot = SlotOfAnimation(a), first = slot < 0 ? 0 : objects[slot].anim_index;
		int32_t n = snprintf(out, size, "(Anim %d Slot %d Slot's anim: %d) %d", a, slot, a - first, value);
		if (a >= 0 && a < num_anims) {
			const int32_t next = anims[a].jump_anim_num;
			if (v == 299)
				snprintf(out + n, size - (size_t)n, " (relative ID %d)", value - anims[a].frame_base);
			else if (v == 300)
				snprintf(out + n, size - (size_t)n, " (relative ID %d)", value - first);
			else if (v == 301)
				snprintf(out + n, size - (size_t)n, " (relative ID %d)", next >= 0 && next < num_anims ? value - anims[next].frame_base : 0);
		}
		return;
	}
	switch (v) {
		case 109:   // the item Lara aims at: an address there, its number here
			value = lara.target ? (int32_t)(lara.target - items) : -1;
			[[fallthrough]];
		case 90: case 91: case 92: case 93: case 177: case 183: case 267: {
			const bool there = value >= 0 && value < level_items;
			const int32_t slot = there ? items[value].object_number : -1, room_id = there ? NgleRoom(items[value].room_number) : -1;
			if (v == 93)
				snprintf(out, size, "%d (NGLE ID %d, Room %d)", value, NgleItem(value), room_id);
			else
				snprintf(out, size, v == 267 ? "%d (NGLE ID %d Slot %d Room %d)" : "%d (NGLE ID %d, Slot %d, Room %d)", value, NgleItem(value), slot, room_id);
			break;
		}
		case 100: case 101: case 102: case 164: case 176: case 256: case 266: snprintf(out, size, "%d (%d seconds)", value, value / 30); break;
		case 103: snprintf(out, size, "%d (tomb index!)", value); break;
		case 113: snprintf(out, size, "%d (click %d)", value, value / 1024); break;
		case 154: case 155: snprintf(out, size, "%d (Real amount: %d)", value, value / 6); break;
		case 165: snprintf(out, size, "%d (%d meters)", value, value / 419); break;
		case 169: snprintf(out, size, "%d (%d:%02d:%02d)", value, value / 1800, value / 30 % 60, value % 30 * 100 / 30); break;
		case 171: snprintf(out, size, "%d (RGB= %d/%d/%d)", value, value >> 16 & 0xff, value >> 8 & 0xff, value & 0xff); break;
		case 175: {
			const int32_t slot = SlotOfAnimation(value);
			snprintf(out, size, "%d (Slot %d Anim %d)", value, slot, slot < 0 ? 0 : value - objects[slot].anim_index);
			break;
		}
		case 179: case 181: snprintf(out, size, "%d (abs.!)", value); break;
		default: snprintf(out, size, "%d", value); break;
	}
}

static void NumbersFlip(int32_t number, uint16_t whole, uint16_t id, uint16_t extra) {
	if (number != 588) {
		if (whole >= VARIABLES) {
			NGLog(NG_LOG_TYPE_ERROR, "AkyVMix02 flipeffect %d: there is no variable %u (0..%d) - nothing done", number, (uint32_t)whole, VARIABLES - 1);
			return;
		}
		logged[whole] = number == 589;
		logged_last = whole;
		return;
	}
	if (extra == 1) {
		numbers.shown = 0;
	} else if (extra == 0) {
		const uint16_t *w = FindRecord(2, id, number);
		if (!w)
			return;
		numbers.place = (uint8_t)w[1];
		numbers.letters = (uint8_t)w[2];
		numbers.distance = (int16_t)w[3];
		numbers.line = (int16_t)w[4];
		numbers.colour = (uint8_t)w[5];
		for (int32_t i = 0; i < 4; i++)
			numbers.pages[i] = w[6 + i];
		numbers.bits_of = (uint8_t)w[10];
		numbers.shown = 1;
	}
}

static void NumbersFrame() {
	static uint32_t logged_at[VARIABLES];
	static char logged_text[VARIABLES][120];
	char name[80], text[200];
	for (int32_t v = 0; v < VARIABLES; v++) {
		if (!logged[v]) {
			logged_text[v][0] = 0;
			continue;
		}
		if (logged_text[v][0] && (uint32_t)GlobalCounter - logged_at[v] < 30)
			continue;
		VariableText(v, text, sizeof(text));
		if (!strncmp(text, logged_text[v], sizeof(logged_text[v]) - 1))
			continue;
		snprintf(logged_text[v], sizeof(logged_text[v]), "%s", text);
		logged_at[v] = GlobalCounter;
		VariableName(v, name, sizeof(name));
		NGLog(NG_LOG_TYPE_PRINT, "AkyVMix02: %s %s", name, text);
	}

	// The rulings for the plugin's other displays: none in a fly-by (1032), none over a diary (1256).
	if (numbers.shown != 1 || NGGetDrawState() == NG_DRAW_STATE_BLANK || (bUseSpotCam && gfCurrentLevel) || NGDiaryIsOpen())
		return;
	static const uint8_t sizes[5] = {0x00, 0x10, 0x03, 0x00, 0x0c};
	static const int16_t places[5] = {0, 60, 200, 350, 550};
	float scale_w, scale_h;
	NGPrintStringClassicScale(sizes[numbers.letters <= 4 ? numbers.letters : 0], &scale_w, &scale_h);
	const uint8_t colour = numbers.colour <= 8 ? numbers.colour : 0;
	int32_t y = places[numbers.place <= 4 ? numbers.place : 0];
	const auto print = [&](int32_t x, const char *line) {
		PrintStringScaled(x * phd_winheight / 768, y * phd_winheight / 768, colour, line, 0, scale_w, scale_h);
	};
	const bool trace = Trace() && GlobalCounter % 100 == 0;
	for (int32_t v = 0; v < VARIABLES; v++) {
		bool shown = false;
		for (const PageRun &run : page_runs) {
			if (numbers.pages[run.word] != 0xffff && (numbers.pages[run.word] & run.flag) && v >= run.from && v <= run.to)
				shown = true;
		}
		if (!shown)
			continue;
		VariableName(v, name, sizeof(name));
		VariableText(v, text, sizeof(text));
		print(25, name);
		print(25 + numbers.distance, text);
		if (trace)
			fprintf(stderr, "AKYVMIX02_NUMBERS: %d y=%d \"%s\" \"%s\"\n", v, y, name, text);
		y += numbers.line;
	}
	if (numbers.bits_of < 90) {
		bool decimal = false;
		int32_t value = 0;
		double real = 0.0;
		NGAkyVMix02ReadSelector(numbers.bits_of, &decimal, &value, &real);
		print(25, "The bits set (1) or clear (0) in the chosen variable:");
		for (int32_t b = 0; b < 32; b++) {
			y += numbers.line;
			snprintf(text, sizeof(text), "%u ----- Bit %d / $%08X / %u", (uint32_t)value >> b & 1, b, 1u << b, 1u << b);
			print(25 + numbers.distance, text);
			if (trace)
				fprintf(stderr, "AKYVMIX02_NUMBERS: bits y=%d \"%s\"\n", y, text);
		}
	}
	if (trace)
		fflush(stderr);
}

// ---------------------------------------------------------------------------
// The triggers, the frame, the level
// ---------------------------------------------------------------------------

bool NGAkyVMix02ToolsHasFlipEffect(int32_t number) {
	return number == 585 || number == 586 || (number >= 588 && number <= 590) || number == 593 || number == 600 || number == 601;
}

bool NGAkyVMix02ToolsHasCondition(int32_t number) {
	return number == 110 || number == 113 || number == 115;
}

void NGAkyVMixMenuFlip(int32_t plugin, uint16_t id, const uint16_t *w) {
	if (w[1] < 1 || w[1] > MENU_PLACES) {
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix0%d flipeffect 593: record %u names place %u - there are 1 to %d; nothing done", plugin + 2, (uint32_t)id, (uint32_t)w[1],
		      MENU_PLACES);
		return;
	}
	menu_last[plugin] = (uint8_t)(w[1] - 1);
	MenuPlace &m = menu_places[plugin][menu_last[plugin]];
	m.group = w[2];
	for (int32_t i = 0; i < 3; i++)
		m.screens[i] = w[3 + i] == 0xffff ? (uint16_t)0 : w[3 + i];
	m.key = w[6];
	m.frames = (int16_t)w[7];
	m.second = w[8];
	m.in_turn = (int16_t)w[9];
	if (Trace()) {
		fprintf(stderr, "AKYVMIX02_MENU: gc=%u flipeffect 593 record %u: place %u, group %u, screens %#x %#x %#x, key %d, frames %d, second %d, in turn %d\n",
		        (uint32_t)GlobalCounter, (uint32_t)id, (uint32_t)w[1], (uint32_t)m.group, m.screens[0], m.screens[1], m.screens[2],
		        (int32_t)(int16_t)m.key, m.frames, (int32_t)(int16_t)m.second, m.in_turn);
		fflush(stderr);
	}
}

bool NGAkyVMix02ToolsFlipEffect(uint16_t number, uint16_t timer, uint16_t extra) {
	const uint16_t whole = (uint16_t)(extra << 8 | timer);
	switch (number) {
		case 585: case 586: ShadowFlip(number == 585, SlotOfCode(timer), extra); return true;
		case 588: case 589: case 590: NumbersFlip(number, whole, timer, extra); return true;
		case 593:
			if (const uint16_t *w = FindRecord(4, whole, 593))
				NGAkyVMixMenuFlip(0, whole, w);
			return true;
		case 600: case 601: SequenceFlip(number, timer, extra); return true;
		default: return false;
	}
}

bool NGAkyVMix02ToolsCondition(uint16_t number, int32_t object, uint16_t extra) {
	bool result = false;
	switch (number) {
		case 110:   // sequence <#> stands in the right order
			result = object >= 1 && object <= SEQUENCES && sequences[object - 1].state == 1;
			break;
		case 113:   // the level before this one was <#>; 100: there was none
			if (object == 100)
				result = gfCurrentLevel == 0 && NGAkyVMix02GetLevelOld() == 0;
			else
				result = object == NGAkyVMix02GetLevelOld();
			break;
		case 115:   // slot <#>: (E) 0 its shadow is on, 1 it is off
			result = extra <= 1 && SlotHasNoShadow(SlotOfCode(object)) == (extra == 1);
			break;
		default:
			break;
	}
	if (Trace()) {
		static uint32_t last_at;
		static int32_t last_key;
		const int32_t key = number << 20 ^ object << 4 ^ extra << 1 ^ (result ? 1 : 0);
		if (key != last_key || (uint32_t)GlobalCounter - last_at >= 30) {
			last_key = key;
			last_at = GlobalCounter;
			fprintf(stderr, "AKYVMIX02_COND: gc=%u condition %u of %d (E) %u: %d\n", (uint32_t)GlobalCounter, (uint32_t)number, object, (uint32_t)extra, result ? 1 : 0);
			fflush(stderr);
		}
	}
	return result;
}

static int32_t cycle_backup_tick, cycle_door_tick, cycle_door_level;
static int32_t death_cycles, death_over;
static int32_t leaving_frames;
static AkyVMix02Screen screen_before;

void NGAkyVMix02ToolsCycleBegin(int32_t backup_tick, int32_t door_tick, int32_t door_level) {
	cycle_backup_tick = backup_tick;
	cycle_door_tick = door_tick;
	cycle_door_level = door_level;
	// 0x1001656e..: Lara is dead and her "time in death" stands still - the level only fades out.
	const int32_t dead = (int16_t)lara.death_count;
	if (dead) {
		if (++death_cycles > dead)
			death_over++;
	} else {
		death_cycles = death_over = 0;
	}
	SequencesCycle();
}

static ScreenBits BitsOf(AkyVMix02Screen screen) {
	ScreenBits b = {{0, 0, 0}};
	const int32_t n = leaving_frames;
	switch (screen) {
		case AKY02_SCREEN_TITLE: n < 9 ? b.up[0] = SCREENS_A_TITLE : b.up[2] = SCREENS_C_NEW_GAME; break;
		case AKY02_SCREEN_TITLE_LEVELS: n < 9 ? b.up[0] = SCREENS_A_LEVELS : b.up[2] = SCREENS_C_LEVELS; break;
		case AKY02_SCREEN_TITLE_LOAD: n < 9 ? b.up[0] = SCREENS_A_LOAD : b.up[2] = SCREENS_C_TITLE_LOAD; break;
		case AKY02_SCREEN_TITLE_OPTIONS: b.up[0] = SCREENS_A_OPTIONS; break;
		case AKY02_SCREEN_TITLE_KEYS: b.up[0] = SCREENS_A_KEYS; break;
		case AKY02_SCREEN_PAUSE: n < 10 ? b.up[1] = SCREENS_B_PAUSE : b.up[2] = SCREENS_C_EXIT; break;
		case AKY02_SCREEN_STATISTICS: b.up[1] = SCREENS_B_STATISTICS; break;
		case AKY02_SCREEN_OPTIONS: b.up[1] = SCREENS_B_OPTIONS; break;
		case AKY02_SCREEN_KEYS: b.up[1] = SCREENS_B_KEYS; break;
		case AKY02_SCREEN_INVENTORY: b.up[1] = SCREENS_B_INVENTORY; break;
		case AKY02_SCREEN_EXAMINE: b.up[1] = SCREENS_B_EXAMINE; break;
		case AKY02_SCREEN_INVENTORY_LOAD: n < 10 ? b.up[1] = SCREENS_B_INVENTORY_LOAD : b.up[2] = SCREENS_C_INVENTORY_LOAD; break;
		case AKY02_SCREEN_INVENTORY_SAVE: b.up[1] = SCREENS_B_INVENTORY_SAVE; break;
		case AKY02_SCREEN_LOAD: n < 10 ? b.up[1] = SCREENS_B_LOAD : b.up[2] = SCREENS_C_LOAD; break;
		case AKY02_SCREEN_SAVE: b.up[1] = SCREENS_B_SAVE; break;
		default: break;
	}
	if (cycle_backup_tick >= 2)
		b.up[2] |= SCREENS_C_BACKUP;
	if (death_over >= 9)
		b.up[2] |= SCREENS_C_DEATH;
	if (cycle_door_tick >= 2)
		b.up[2] |= cycle_door_level == 99 ? SCREENS_C_DOOR_99 : SCREENS_C_DOOR;
	return b;
}

static void MenuPlacesFrame() {
	const ScreenBits bits = BitsOf(screen_before);
	for (auto &plugin : menu_places) {
		for (MenuPlace &m : plugin)
			MenuPlaceFrame(m, bits);
	}
}

void NGAkyVMix02ScreenFrame(AkyVMix02Screen screen, bool leaving) {
	if (screen != screen_before || !leaving)
		leaving_frames = 0;
	if (leaving)
		leaving_frames++;
	if (Trace() && screen != screen_before) {
		fprintf(stderr, "AKYVMIX02_SCREEN: gc=%u screen %d -> %d\n", (uint32_t)GlobalCounter, (int32_t)screen_before, (int32_t)screen);
		fflush(stderr);
	}
	screen_before = screen;
	MenuPlacesFrame();
	NumbersFrame();
	if (screen >= AKY02_SCREEN_PAUSE)
		NGAkyVMix03ToolsMenuFrame();
}

// The screen that was left stays what it is; nobody can come back to it.
void NGAkyVMix02LoadingFrame() {
	if (screen_before != AKY02_SCREEN_LEVEL && leaving_frames)
		leaving_frames = 10;
	MenuPlacesFrame();
}

// A frame of a level or of the title, whose menus are drawn over its level.
void NGAkyVMix02LevelFrame() {
	if (gfGameMode != GF_GAME_MODE_TITLE) {
		NGAkyVMix02ScreenFrame(AKY02_SCREEN_LEVEL, false);
		return;
	}
	static const AkyVMix02Screen screens[4] = {AKY02_SCREEN_TITLE, AKY02_SCREEN_TITLE_LEVELS, AKY02_SCREEN_TITLE_LOAD, AKY02_SCREEN_TITLE_OPTIONS};
	bool leaving = false;
	const int32_t menu = TitleMenuShown(&leaving);
	AkyVMix02Screen screen = menu >= 0 && menu < 4 ? screens[menu] : AKY02_SCREEN_TITLE;
	if (screen == AKY02_SCREEN_TITLE_OPTIONS && DoOptionsShowsKeys())
		screen = AKY02_SCREEN_TITLE_KEYS;
	NGAkyVMix02ScreenFrame(screen, leaving);
}

void NGAkyVMix02ToolsLevelStart() {
	memset(shadows, 0, sizeof(shadows));
	memset(sequences, 0, sizeof(sequences));
	memset(menu_places, 0, sizeof(menu_places));
	sequence_last = menu_last[0] = menu_last[1] = 0;
	cycle_backup_tick = cycle_door_tick = cycle_door_level = 0;
	death_cycles = death_over = 0;
	leaving_frames = 0;
}

void NGAkyVMix02ToolsGameStart() {
	memset(&numbers, 0, sizeof(numbers));
	memset(logged, 0, sizeof(logged));
	logged_last = 0;
}

// --- the plugin's savegame blocks -----------------------------------------

void NGAkyVMixMenuWrite(int32_t plugin, uint8_t *b) {
	b[0] = menu_last[plugin];
	for (int32_t i = 0; i < MENU_PLACES; i++) {
		const MenuPlace &m = menu_places[plugin][i];
		const int32_t words[8] = {m.group, m.screens[0], m.screens[1], m.screens[2], m.key, m.frames, m.second, m.in_turn};
		for (int32_t w = 0; w < 8; w++)
			Put16(b, 1 + 10 * w + 2 * i, words[w]);
	}
}

void NGAkyVMixMenuRead(int32_t plugin, const uint8_t *b) {
	menu_last[plugin] = b[0];
	for (int32_t i = 0; i < MENU_PLACES; i++) {
		uint16_t w[8];
		for (int32_t k = 0; k < 8; k++)
			w[k] = Get16(b, 1 + 10 * k + 2 * i);
		MenuPlace &m = menu_places[plugin][i];
		m = {};
		m.group = w[0];
		for (int32_t k = 0; k < 3; k++)
			m.screens[k] = w[1 + k] == 0xffff ? (uint16_t)0 : w[1 + k];
		m.key = w[4];
		m.frames = (int16_t)w[5];
		m.second = w[6];
		m.in_turn = (int16_t)w[7];
	}
}

void NGAkyVMix02ToolsWriteLocal(uint8_t *b) {
	for (int32_t i = 0; i < SHADOW_PLACES; i++) {
		Put16(b, 0x000 + 2 * i, shadows[i].off ? shadows[i].size : 0);
		b[0x00a + i] = shadows[i].off;
		Put16(b, 0x00f + 2 * i, shadows[i].off ? shadows[i].slot : 0);
	}
	NGAkyVMixMenuWrite(0, b + 0x0e3);
	for (int32_t k = 0; k < SEQUENCES; k++) {
		const Sequence &q = sequences[k];
		b[0x4ce + k] = q.anim_on;
		b[0x4ec + k] = q.anim_off;
		b[0x50a + k] = q.mode;
		for (int32_t i = 0; i < SEQUENCE_SWITCHES; i++) {
			Put16(b, 0x528 + 60 * i + 2 * k, q.item[i]);
			b[0x654 + 30 * i + k] = q.running && SwitchIsOn(q.item[i], q.anim_on);
		}
		b[0x6ea + k] = q.running;
		b[0x709 + k] = q.state;
		b[0x727 + k] = (uint8_t)(6 * k + q.steps);
	}
	b[0x708] = sequence_last;
}

void NGAkyVMix02ToolsReadLocal(const uint8_t *b) {
	for (ShadowPlace &p : shadows)
		ShadowEnd(p);
	for (int32_t i = 0; i < SHADOW_PLACES; i++) {
		if (b[0x00a + i] == 1 && Get16(b, 0x00f + 2 * i) < NUMBER_OBJECTS)
			ShadowFlip(true, Get16(b, 0x00f + 2 * i), (uint16_t)i);
	}
	NGAkyVMixMenuRead(0, b + 0x0e3);
	for (int32_t k = 0; k < SEQUENCES; k++) {
		Sequence &q = sequences[k];
		q.anim_on = b[0x4ce + k];
		q.anim_off = b[0x4ec + k];
		q.mode = b[0x50a + k];
		for (int32_t i = 0; i < SEQUENCE_SWITCHES; i++) {
			q.item[i] = (int16_t)Get16(b, 0x528 + 60 * i + 2 * k);
			if (q.item[i] < -1 || q.item[i] >= level_items)
				q.item[i] = -1;
		}
		q.running = b[0x6ea + k] == 1;
		q.state = b[0x709 + k];
		const int32_t steps = b[0x727 + k] - 6 * k;
		q.steps = (uint8_t)(steps >= 0 && steps <= SEQUENCE_SWITCHES ? steps : 0);
	}
	sequence_last = b[0x708];
	if (Trace()) {
		for (int32_t k = 0; k < SEQUENCES; k++) {
			const Sequence &q = sequences[k];
			if (q.running)
				fprintf(stderr, "AKYVMIX02_SEQUENCE: read number %d: mode %u, step %u, state %u, switches %d %d %d %d %d\n", k + 1, (uint32_t)q.mode, (uint32_t)q.steps,
				        (uint32_t)q.state, q.item[0], q.item[1], q.item[2], q.item[3], q.item[4]);
		}
		fflush(stderr);
	}
}

void NGAkyVMix02ToolsWriteGlobal(uint8_t *b) {
	b[0x0c9] = numbers.place;
	b[0x0ca] = numbers.letters;
	Put16(b, 0x0cb, numbers.distance);
	Put16(b, 0x0cd, numbers.line);
	b[0x0cf] = numbers.colour;
	for (int32_t i = 0; i < 4; i++)
		Put16(b, 0x0d0 + 2 * i, numbers.pages[i]);
	b[0x0d8] = numbers.bits_of;
	b[0x0d9] = numbers.shown;
	memcpy(b + 0x0da, logged, VARIABLES);
	Put16(b, 0x20c, logged_last);
}

void NGAkyVMix02ToolsReadGlobal(const uint8_t *b) {
	numbers.place = b[0x0c9];
	numbers.letters = b[0x0ca];
	numbers.distance = (int16_t)Get16(b, 0x0cb);
	numbers.line = (int16_t)Get16(b, 0x0cd);
	numbers.colour = b[0x0cf];
	for (int32_t i = 0; i < 4; i++)
		numbers.pages[i] = Get16(b, 0x0d0 + 2 * i);
	numbers.bits_of = b[0x0d8];
	numbers.shown = b[0x0d9];
	for (int32_t v = 0; v < VARIABLES; v++)
		logged[v] = b[0x0da + v] == 1;
	logged_last = Get16(b, 0x20c);
}

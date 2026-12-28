#include "../tomb4/pch.h"
#include "level_facts.h"
#include "compass_sense.h"
#include "../specific/platform.h"
#include "../specific/function_stubs.h"
#include "../specific/gamemain.h"
#include "../specific/file.h"
#include "../specific/3dmath.h"
#include "../game/camera.h"
#include "../game/trng/trng_flep_patches.h"
#include "../game/trep/trep_extras.h"
#include "../game/gameflow.h"
#include "../game/init.h"
#include "../game/control.h"
#include "../game/door.h"
#include "../game/trng/trng_flep_objects.h"
#include "../game/moveblok.h"
#include "../game/newinv.h"
#include "../game/objects.h"
#include "../game/pickup.h"
#include "../game/savegame.h"
#include "../game/switch.h"
#include "../game/traps.h"
#include "../game/lara.h"
#include "../game/trng/trng.h"
#include "../game/trng/trng_extra_state.h"
#include "../game/trng/trng_globaltrigger.h"
#include "../game/trng/trng_script_parser.h"
#include "../game/trng/trng_default_font.h"
#include <unordered_map>
#include <vector>

// FACTS= (log 1294): the facts of one level for the game manager, which must not read level files, savegames
// and TRNG scripts a second way. The engine loads the level as it always does - for a savegame with everything
// the save changed - and prints what stands there before the level's first frame:
//
//   tomb4plus PATH=<game>/ FACTS=7        the level of savegame.7, as saved
//   tomb4plus PATH=<game>/ FACTS=7:3      level 3 as savegame.7 remembers it (a level of its hub Lara has left),
//                                         or as built where the save knows nothing of it
//   tomb4plus PATH=<game>/ FACTS=:3       level 3 as built
//
//   T4P_FACTS: {"facts":1,"slot":7,"level":3,"known":true,"here":true, ...}      or  {"facts":1,"error":"..."}
//
// "known": the state is the player's (a save holds this level); "here": the savegame was made in it. "lara" is
// where she stands: where the game was saved, or - not "here" - where the level puts her at its start; "yaw" is the
// way she faces (65536 to a turn, 0 = the way z grows, 16384 = the way x grows). "compass": the ways that are north
// and east on this game's compass, ["+z","+x"] in most (log 1351, compass_sense.cpp); left out where there is none.
// Nothing is judged here: which lever opens which door is worked out by the asker (manager/Sources/T4PCore/
// LevelFacts.swift) from four lists -
//   items      every object of the level, with its kind, place and state,
//   triggers   every trigger of the floor, walked as TestTriggers walks it; equal ones of one room are one entry
//              with all their squares,
//   groups     TRNG's TriggerGroups, each step's moveable resolved to its item,
//   globals / organizers   what else performs a group.
// Numbers are the engine's own; a name is the game's text (platform_json_string).
//
// The run is a conversion's twin (save_convert.cpp): T4PConvertRuns() is true, so no window is shown, no sound
// played, no journal written - and config.ini is not written either (registry.cpp): the player may be starting
// a game at this moment.

static bool facts_run = false;
static int32_t facts_slot = -1;
static int32_t facts_level = 0;      // 0: the savegame's own
static bool facts_on_the_way = false;

bool T4PFactsParse(const char* text) {
	int32_t slot = -1, level = 0, digits = 0;
	const char* p = text;
	if (*p >= '0' && *p <= '9') {
		slot = 0;
		for (; *p >= '0' && *p <= '9' && digits < 4; p++, digits++)
			slot = slot * 10 + (*p - '0');
	}
	if (*p == ':') {
		p++;
		for (digits = 0; *p >= '0' && *p <= '9' && digits < 3; p++, digits++)
			level = level * 10 + (*p - '0');
		if (!level)
			return false;
	}
	if (*p || (slot < 0 && !level))
		return false;
	facts_slot = slot;
	facts_level = level;
	facts_run = true;
	return true;
}

bool T4PFactsRuns() {
	return facts_run;
}

static int32_t answer_error(const std::string& text) {
	printf("T4P_FACTS: {\"facts\":1,\"error\":%s}\n", platform_json_string(text.c_str()).c_str());
	fflush(stdout);
	return 4;
}

int32_t T4PFactsStart() {
	if (facts_level && !GFLevelExists(facts_level))
		return answer_error("The game has no level " + std::to_string(facts_level) + ", or its file is missing.");
	if (facts_slot < 0) {
		gfLevelComplete = (uint8_t)facts_level;
		return 3;
	}
	if (!S_LoadGame(facts_slot))
		return answer_error("Savegame " + std::to_string(facts_slot) + " could not be loaded.");
	return 2;
}

namespace {

// What an object is to the player, by the routines the level's setup gave its slot - so a slot TRNG assigned
// another object's behaviour (AssignSlot) counts as what it does. An empty text: scenery, traps and the rest.
const char* kind_of(int32_t slot) {
	const OBJECT_INFO* obj = &objects[slot];
	if (obj->collision == TrepKeypadCollision)
		return "keypad";   // its "ocb" is the code (log 1300)
	if (slot >= PUZZLE_ITEM1 && slot < PUZZLE_HOLE1)
		return "quest";
	if (obj->collision == PickUpCollision)
		return "supply";
	if (obj->control == PushPullKickDoorControl)
		return "hand_door";
	if (obj->control == DoorControl || obj->control == SequenceDoorControl || obj->control == LiftDoorsControl)
		return "door";
	if (obj->collision == FloorTrapDoorCollision || obj->collision == CeilingTrapDoorCollision)
		return "hand_trapdoor";
	if (obj->control == TrapDoorControl || obj->control == OldTrapDoorControl)
		return "trapdoor";
	if (obj->control == SwitchControl || obj->control == TurnSwitchControl || obj->control == CogSwitchControl ||
	    obj->control == FullBlockSwitchControl || obj->collision == SwitchType78Collision)
		return "switch";
	if (obj->collision == KeyHoleCollision)
		return "keyhole";
	if (obj->collision == PuzzleHoleCollision)
		return "puzzlehole";
	if (obj->collision == PuzzleDoneCollision)
		return "puzzledone";
	if (obj->collision == MovableBlockCollision)
		return "pushable";
	if (obj->intelligent)
		return "enemy";
	return "";
}

void add(std::string* out, const char* key, int64_t value) {
	*out += std::string(",\"") + key + "\":" + std::to_string(value);
}

void add_text(std::string* out, const char* key, const char* text) {
	if (text && *text)
		*out += std::string(",\"") + key + "\":" + NGGameTextJson(text);
}

std::string items_json() {
	std::string out = "[";
	for (int32_t i = 0; i < level_items; i++) {
		const ITEM_INFO* it = &items[i];
		const int32_t slot = it->object_number;
		if (slot < 0 || slot >= NUMBER_OBJECTS)
			continue;
		const std::string kind = kind_of(slot);
		if (out.size() > 1)
			out += ',';
		out += "{\"i\":" + std::to_string(i) + ",\"slot\":" + std::to_string(slot);
		add_text(&out, "kind", kind.c_str());
		out += ",\"at\":[" + std::to_string(it->room_number) + "," + std::to_string(it->pos.x_pos) + "," + std::to_string(it->pos.y_pos) + "," +
		       std::to_string(it->pos.z_pos) + "]";
		add(&out, "flags", (uint16_t)it->flags);
		// A door's state 0 is "shut"; FLEP's lift doors have no states, but a width (log 1312).
		add(&out, "state", NGFlepIsLiftDoor((int16_t)slot) ? it->item_flags[0] < 4096 : it->current_anim_state);
		add(&out, "status", it->status);
		if (it->trigger_flags)
			add(&out, "ocb", it->trigger_flags);
		if (it->carried_item != NO_ITEM && it->carried_item >= 0 && it->carried_item < level_items)
			add(&out, "carries", it->carried_item);
		if (kind == "enemy")
			add(&out, "hp", it->hit_points);
		if (kind == "quest" || kind == "supply") {
			add_text(&out, "name", T4PInventoryName((int16_t)slot));
			// Picked up: KillItem's mark, or - a pickup whose OCB makes it start a trigger once it is gone (0x40, 0x80) -
			// PickUpCollision's, which only hides it.
			const bool taken = (it->flags & IFL_CLEARBODY) || (it->status == ITEM_INVISIBLE && it->item_flags[3] == 1 && (it->trigger_flags & 0xC0));
			add(&out, "taken", taken);
		}
		if (kind == "keyhole" || kind == "puzzlehole") {
			const int32_t fits = kind == "keyhole" ? KEY_ITEM1 + slot - KEY_HOLE1 : PUZZLE_ITEM1 + slot - PUZZLE_HOLE1;
			add(&out, "fits", fits);
			add_text(&out, "needs", T4PInventoryName((int16_t)fits));
		}
		out += "}";
	}
	return out + "]";
}

// What Lara carries of the things a level is about - keys, puzzle pieces, the crowbar: [slot, how many, name].
std::string bag_json() {
	std::string out = "[";
	for (int32_t slot = PUZZLE_ITEM1; slot < PUZZLE_HOLE1; slot++) {
		const int32_t held = have_i_got_object((int16_t)slot);
		if (held <= 0)
			continue;
		if (out.size() > 1)
			out += ',';
		out += "[" + std::to_string(slot) + "," + std::to_string(held) + "," + NGGameTextJson(T4PInventoryName((int16_t)slot)) + "]";
	}
	return out + "]";
}

std::string rooms_json() {
	std::string out = "[";
	for (int32_t i = 0; i < number_rooms; i++) {
		const ROOM_INFO* r = &room[i];
		if (i)
			out += ',';
		out += "[" + std::to_string(r->x) + "," + std::to_string(r->z) + "," + std::to_string(r->minfloor) + "," + std::to_string(r->maxceiling) + "," +
		       std::to_string(r->x_size) + "," + std::to_string(r->y_size) + "," + std::to_string((uint32_t)r->flags) + "," +
		       std::to_string((int32_t)r->flipped_room) + "]";
	}
	return out + "]";
}

struct FloorTrigger {
	std::string head;      // everything but the squares
	std::string squares;
};

// One sector's trigger, as TestTriggers reads it: the entries before it are passed over by their own lengths,
// and an action that takes a second word ends the list by THAT word's end bit. An empty text = no trigger here.
std::string trigger_json(int32_t index) {
	const bool ng = NGIsUsingNGNewTriggers();
	const int32_t size = num_floor_data;
	int32_t at = index;
	while (at > 0 && at < size) {
		const uint16_t word = (uint16_t)floor_data[at++];
		const int32_t fn = word & 0x1F;
		if (fn == TRIGGER_TYPE) {
			if (at >= size)
				return "";
			const uint16_t setup = (uint16_t)floor_data[at++];
			const int32_t type = (word >> 8) & 0x3F;
			std::string out = "\"type\":" + std::to_string(type) + ",\"setup\":" + std::to_string(setup);
			bool last = false;
			if (type == MONKEY && ng) {   // TRNG's conditional trigger: the condition's word comes first
				if (at + 1 > size)
					return "";
				const uint16_t condition = (uint16_t)floor_data[at++];
				last = (condition & 0x8000) != 0;
				out += ",\"cond\":" + std::to_string(condition & 0x7FFF);
			}
			out += ",\"do\":[";
			for (int32_t n = 0; !last && at < size; n++) {
				uint16_t action = (uint16_t)floor_data[at++];
				const int32_t what = (action >> 10) & 0xF, value = action & 0x3FF;
				int32_t extra = -1;
				if (what == TO_CAMERA || what == TO_FLYBY || (ng && (what == TO_FLIPEFFECT || what == TO_ACTION)) ||
				    (what == TO_FLIPEFFECT && NGFlepExePatches()->trep_flipeffect_two_words)) {
					if (at >= size)
						break;
					action = (uint16_t)floor_data[at++];
					extra = action & 0x7FFF;
				}
				if (n)
					out += ',';
				out += "[" + std::to_string(what) + "," + std::to_string(value);
				if (extra >= 0)
					out += "," + std::to_string(extra);
				out += "]";
				last = (action & 0x8000) != 0;
			}
			return out + "]";
		}
		if (word & 0x8000)
			return "";
		if (fn == DOOR_TYPE || fn == TILT_TYPE || fn == ROOF_TYPE || (fn >= SPLIT1 && fn <= NOCOLC2B))
			at++;
	}
	return "";
}

// A shut door blanks the squares it stands on (ShutThatDoor: no floor data, no height) and keeps what was there: the
// triggers under a shut door are read from the door's own copy.
std::unordered_map<const FLOOR_INFO*, const FLOOR_INFO*> squares_under_doors() {
	std::unordered_map<const FLOOR_INFO*, const FLOOR_INFO*> kept;
	for (int32_t i = 0; i < level_items; i++) {
		if (items[i].object_number < 0 || items[i].object_number >= NUMBER_OBJECTS ||
		    (objects[items[i].object_number].initialise != InitialiseDoor && !NGFlepIsLiftDoor(items[i].object_number)))
			continue;
		const DOOR_DATA* door = (const DOOR_DATA*)items[i].data;
		if (!door)
			continue;
		for (const DOORPOS_DATA* d : { &door->d1, &door->d1flip, &door->d2, &door->d2flip }) {
			// Two doors on one square: the second one kept what the first had blanked already.
			if (d->floor && d->data.index)
				kept.emplace(d->floor, &d->data);
		}
	}
	return kept;
}

std::string triggers_json() {
	const std::unordered_map<const FLOOR_INFO*, const FLOOR_INFO*> under_doors = squares_under_doors();
	std::string out = "[";
	for (int32_t rn = 0; rn < number_rooms; rn++) {
		const ROOM_INFO* r = &room[rn];
		std::vector<FloorTrigger> found;
		for (int32_t x = 0; x < r->y_size; x++) {
			for (int32_t z = 0; z < r->x_size; z++) {
				const FLOOR_INFO* sector = &r->floor[z + r->x_size * x];
				const auto under = under_doors.find(sector);
				if (under != under_doors.end())
					sector = under->second;
				if (!sector->index)
					continue;
				const std::string head = trigger_json(sector->index);
				if (head.empty())
					continue;
				const std::string square = "[" + std::to_string(x) + "," + std::to_string(z) + "," + std::to_string((int32_t)sector->floor) + "]";
				size_t n = 0;
				while (n < found.size() && found[n].head != head)
					n++;
				if (n == found.size())
					found.push_back({ head, square });
				else
					found[n].squares += "," + square;
			}
		}
		for (const FloorTrigger& trigger : found) {
			if (out.size() > 1)
				out += ',';
			out += "{\"room\":" + std::to_string(rn) + "," + trigger.head + ",\"on\":[" + trigger.squares + "]}";
		}
	}
	return out + "]";
}

// [plugin, flags, object, timer, item]: item is what the step's own moveable id names in this level, -1 when the
// step has none (not a moveable's, an id that is not here, or an item chosen when it runs).
std::string groups_json() {
	std::string out = "{";
	for (int32_t slot = 0; slot < ng_trigger_group_pool_count; slot++) {
		const NG_TRIGGER_GROUP* group = &ng_trigger_group_pool[slot];
		if (out.size() > 1)
			out += ',';
		out += "\"" + std::to_string(ng_trigger_group_id_for_slot[slot]) + "\":[";
		for (int32_t n = 0; n < group->data_size; n++) {
			const NG_TRIGGER_GROUP_DATA* step = &group->data[n];
			int32_t item = -1;
			if ((step->flags & TGROUP_MOVEABLE) && !(step->flags & TGROUP_FLIPEFFECT))
				item = NGScriptItemIndex(step->object);
			if (n)
				out += ',';
			out += "[" + std::to_string(step->plugin_id) + "," + std::to_string(step->flags) + "," + std::to_string(step->object) + "," +
			       std::to_string(step->timer) + "," + std::to_string(item) + "]";
		}
		out += "]";
	}
	return out + "}";
}

std::string globals_json() {
	std::string out = "[";
	for (int32_t id = 0; id < MAX_NG_GLOBAL_TRIGGER_ID; id++) {
		const NG_GLOBAL_TRIGGER* gt = &current_global_triggers[id];
		if (!gt->type)
			continue;
		if (out.size() > 1)
			out += ',';
		out += "{\"id\":" + std::to_string(id);
		add(&out, "type", gt->type);
		add(&out, "flags", gt->flags);
		add(&out, "param", gt->parameter);
		add(&out, "cond", gt->condition_trigger_group);
		add(&out, "do", gt->perform_trigger_group);
		add(&out, "else", gt->on_false_trigger_group);
		add(&out, "off", ng_global_trigger_states[id].is_disabled);
		switch (gt->type) {
			case GT_ENEMY_KILLED:
			case GT_DISTANCE_FROM_ITEM:
			case GT_COLLIDE_ITEM:
			case GT_NO_ACTION_ON_ITEM:
			case GT_COMPLETED_SCALING_ON_ITEM:
				add(&out, "item", NGScriptItemIndex(gt->parameter));
				break;
			case GT_USED_INVENTORY_ITEM:
			case GT_LARA_HOLDS_ITEM:
			case GT_SELECTED_INVENTORY_ITEM:
			case GT_PICKED_UP_ITEM:
				if (gt->parameter > 0 && gt->parameter < NUMBER_OBJECTS)
					add_text(&out, "name", T4PInventoryName((int16_t)gt->parameter));
				break;
			default:
				break;
		}
		out += "}";
	}
	return out + "]";
}

std::string organizers_json() {
	std::string out = "{";
	for (int32_t id = 0; id < MAX_NG_ORGANIZERS; id++) {
		const NG_ORGANIZER* organizer = &current_organizers[id];
		if (!organizer->appointment_count)
			continue;
		if (out.size() > 1)
			out += ',';
		out += "\"" + std::to_string(id) + "\":[";
		for (uint32_t n = 0; n < organizer->appointment_count && n < NG_ORGANIZER_MAX_APPOINTMENTS; n++)
			out += (n ? "," : "") + std::to_string(organizer->appointments[n].trigger_group);
		out += "]";
	}
	return out + "}";
}

// What only a running game has (log 1297): Lara's state at this moment, and which way the player looks.
std::string now_json() {
	std::string out = "{\"hp\":" + std::to_string((int32_t)lara_item->hit_points);
	add(&out, "air", lara.air);
	add(&out, "water", lara.water_status);
	add(&out, "poisoned", lara.poisoned || lara.dpoisoned);
	add(&out, "vehicle", lara.vehicle != NO_ITEM);
	add(&out, "small", lara.num_small_medipack);
	add(&out, "large", lara.num_large_medipack);
	add(&out, "flares", lara.num_flares);
	const int32_t dx = camera.target.x - camera.pos.x, dz = camera.target.z - camera.pos.z;
	if (dx || dz)
		add(&out, "look", (uint16_t)phd_atan(dz, dx));
	return out + "}";
}

std::string facts_json(int32_t slot, bool known, bool here, bool running) {
	std::string out = "{\"facts\":1";
	add(&out, "slot", slot);
	add(&out, "level", gfCurrentLevel);
	add_text(&out, "name", GetCustomStringForTextID(gfLevelNames[gfCurrentLevel]));
	out += std::string(",\"known\":") + (known ? "true" : "false") + ",\"here\":" + (here ? "true" : "false");
	out += std::string(",\"trng\":") + (ng_script_is_trng ? "true" : "false");
	if (lara_item) {
		out += ",\"lara\":[" + std::to_string(lara_item->room_number) + "," + std::to_string(lara_item->pos.x_pos) + "," +
		       std::to_string(lara_item->pos.y_pos) + "," + std::to_string(lara_item->pos.z_pos) + "]";
		add(&out, "yaw", (uint16_t)lara_item->pos.y_rot);
	}
	if (const std::string compass = T4PCompassJson(); !compass.empty())
		out += ",\"compass\":" + compass;
	if (running && lara_item)
		out += ",\"now\":" + now_json();
	if (here) {
		// TRNG's mask is a word: the exe's byte below, TRNG's flipeffect 404's above (t4plus_savegame.cpp).
		add(&out, "secrets", (uint32_t)savegame.Level.Secrets | ((uint32_t)savegame.Level.HealthUsed << 8));
	}
	if (slot >= 0 || running)
		out += ",\"bag\":" + bag_json();
	out += ",\"flips\":[";
	for (int32_t i = 0; i < MAX_FLIPMAPS; i++)
		out += (i ? "," : "") + std::to_string(flip_stats[i] ? 1 : 0);
	out += "]";
	out += ",\"rooms\":" + rooms_json();
	out += ",\"items\":" + items_json();
	out += ",\"triggers\":" + triggers_json();
	if (ng_script_is_trng) {
		out += ",\"groups\":" + groups_json();
		out += ",\"globals\":" + globals_json();
		out += ",\"organizers\":" + organizers_json();
	}
	return out + "}";
}

}   // namespace

std::string T4PFactsNow() {
	return facts_json(-1, true, true, true);
}

int32_t T4PFactsStep(bool level_known) {
	const int32_t wanted = facts_level ? facts_level : gfCurrentLevel;
	if (gfCurrentLevel != wanted) {
		// The savegame's own level stands; the one asked for is another of its hub (or one it does not know).
		if (facts_on_the_way)
			return answer_error("The game went to another level than the one asked for.");
		facts_on_the_way = true;
		gfLevelComplete = (uint8_t)wanted;
		return 3;
	}

	const bool known = facts_slot >= 0 && level_known, here = known && !facts_on_the_way;
	printf("T4P_FACTS: %s\n", facts_json(facts_slot, known, here, false).c_str());
	fflush(stdout);
	return 4;
}

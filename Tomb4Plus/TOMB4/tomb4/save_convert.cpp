#include "../tomb4/pch.h"
#include "legacy_saves.h"
#include "save_convert.h"
#include "level_facts.h"
#include "../specific/platform.h"
#include "../specific/function_stubs.h"
#include "../specific/gamemain.h"
#include "../game/gameflow.h"
#include "../game/control.h"
#include "../game/savegame.h"
#include "../game/lara.h"
#include "../game/trng/trng.h"
#include "../game/trng/trng_savegame.h"
#include "../game/trng/trng_savegame_shot.h"
#include "../game/trep/trepsave.h"
#include "../game/trep/furr.h"
#include "../tomb4/tomb4plus/t4plus_weather.h"
#include <string>
#include <vector>

// CONVERT=<slot> (log 1292).
//
// The port's savegames of 2026-07 .. 2026-12 were written while its save format was still being found:
// TRNG chunks not written yet, private chunks since replaced by TRNG's own, older record layouts. The
// readers of them all (the legacy paths of savegame.cpp and trng_savegame.cpp) are there in a build with
// T4P_LEGACY_SAVES=1, and what the engine writes today is what the Windows original reads. So a
// conversion is: read as ever, write as today - the engine itself is the converter, and no second
// description of the format exists.
//   Since log 1293 the readers are switched off (tomb4/legacy_saves.h): this engine then answers an old
// file with an error, and tomb4plus_1292c, the engine that converted the player's, is the one to ask.
// What is left for CONVERT= here is to say of a savegame whether it is in today's form.
//
// It is done on the frame of the restore, before the level's first ControlPhase: a re-save after a
// second of play (T4P_DEBUG_SAVE_AFTER) holds Lara 30 frames further on, her timers run on and a trap
// maybe sprung. The header keeps the old file's save counter; the name and the played time are what
// the writer makes of the restored game (the caller compares them with the old file's).
//
// THE OTHER LEVELS. A savegame also holds every level of its hub that Lara has left, as that level's
// writer of the day stored it - the classic half in savegame.buffer (HubLevels / HubOffsets /
// HubSizes), TRNG's half as a block of the hub chunk - and a save carries those bytes on untouched. So
// the run goes through them first, each as the game itself would: the level is entered from the hub
// (sgRestoreLevel, the legacy readers of the hub path) and stored again at once (sgSaveLevel), with no
// frame between. What it stored is kept aside; then the file is read once more, its own level restored
// as at the start, the kept blocks put in the old ones' places - same order in the classic table, same
// slot of TRNG's ring - and the file written. Nothing of the visits but those blocks reaches the file.
//   A level the classic table holds and TRNG's ring does not (a save from before the port kept TRNG's
// half of a stored level) gets a block in the ring, as Lara's next visit would give it one, and is
// named in the answer ("hub_new_ng").
//
// The original is not touched: the result is "savegame.<slot>.converted" in the same folder, and
// whoever asked for it (tools/saves_convert.py) puts it in place. A TREP game's second file of the slot
// is written again as well, as "trepsave.<slot>.converted" ("trep" in the answer).
//
// The answer is one line on stdout, as INFO=json's:
//   T4P_CONVERT: {"slot":7,"out":"savegame.7.converted","level":5,"counter":41,"hub":[3,4],"hub_left":[]}
//   T4P_CONVERT: {"slot":7,"error":"..."}
// Before it, the state the file was written from: "T4P_STATE ..." lines (items, Lara's record,
// flipmaps, rooms, static objects, the hub's blocks by their sums) - printed AFTER the writer ran, since
// the writer itself marks things (a changed static gets TRNG's save bit, log 1129; the level's own
// blob in the buffer is the one just written). Two files that give the same lines hold the same game
// as far as those fields go: the check that a converted file is the old one.

int32_t sgGetOverflowBytes();   // game/savegame.cpp

struct ConvertedLevel {
	int32_t level;
	std::vector<uint8_t> classic;
	bool has_ng;
	std::vector<uint8_t> ng;
};

static bool convert_active = false;
static int32_t convert_slot = -1;
static int32_t convert_counter = 0;
static int32_t convert_level = -1;            // the savegame's own level
static int32_t convert_phase = 0;             // 0 the file's level, first time; 1 a stored level; 2 the file's level again
static std::vector<int32_t> convert_todo;     // stored levels still to visit
static std::vector<int32_t> convert_left;     // stored levels left as they are (none since the ring gets a block for each)
static std::vector<int32_t> convert_new_ng;   // stored levels TRNG's ring had no block for
static std::vector<ConvertedLevel> convert_done;

bool T4PConvertRuns() {
	return platform_convert_slot >= 0 || convert_active || T4PFactsRuns();
}

static int32_t answer_error(const char* text) {
	printf("T4P_CONVERT: {\"slot\":%d,\"error\":%s}\n", convert_slot, platform_json_string(text).c_str());
	fflush(stdout);
	Log(0, "CONVERT=%d: %s", convert_slot, text);
	return 4;
}

void T4PConvertStop(const char* why) {
	answer_error(why);
	exit(1);
}

bool T4PConvertLoad() {
	convert_slot = platform_convert_slot;
	convert_active = true;
	platform_convert_slot = -1;

	char name[32];
	snprintf(name, sizeof(name), "savegame.%d", convert_slot);
	const std::string path = savegame_dir_path + name;
	FILE* file = platform_fopen(path.c_str(), "rb");
	char label[75];

	if (!file || fread(label, 1, 75, file) != 75 || fread(&convert_counter, sizeof(int32_t), 1, file) != 1) {
		if (file)
			fclose(file);
		answer_error("the savegame is missing or cut short");
		return false;
	}
	fclose(file);

	if (!S_LoadGame(convert_slot)) {
		answer_error("the savegame could not be loaded (see the log)");
		return false;
	}
	convert_level = savegame.CurrentLevel & 0x7F;
	Log(1, "CONVERT=%d: read (level %d, save counter %d)", convert_slot, convert_level, convert_counter);
	return true;
}

// `stored_level`: a level of the hub during its visit - the level's own state only. Lara is a passer-by
// there (and her record holds arm frame pointers of the level before until her first frame, another
// number in every run), and the hub's other blocks are those of the moment.
static void print_state(bool stored_level) {
	printf("T4P_STATE level %d timer %u items %d rooms %d flip_status %d flipeffect %d\n", gfCurrentLevel, (uint32_t)GameTimer,
	       level_items, (int32_t)number_rooms, flip_status, flipeffect);
	printf("T4P_STATE flipmaps");
	for (int32_t i = 0; i < MAX_FLIPMAPS; i++)
		printf(" %d:%d", flipmap[i], flip_stats[i]);
	printf("\n");
	for (int32_t i = 0; i < number_rooms; i++)
		printf("T4P_STATE room %d flags %04x flipped %d\n", i, (uint32_t)room[i].flags, (int32_t)room[i].flipped_room);
	for (int32_t i = 0; i < level_items; i++) {
		const ITEM_INFO* it = &items[i];
		printf("T4P_STATE item %d obj %d pos %d %d %d rot %d %d %d room %d st %d %d %d anim %d %d spd %d %d hp %d timer %d flags %04x tf %d "
		       "carried %d dead %d if %d %d %d %d bits %d%d%d%d%d%d ai %d mesh %08x swap %08x next %d %d\n",
		       i, it->object_number, it->pos.x_pos, it->pos.y_pos, it->pos.z_pos, it->pos.x_rot, it->pos.y_rot, it->pos.z_rot,
		       it->room_number, it->current_anim_state, it->goal_anim_state, it->required_anim_state, it->anim_number, it->frame_number,
		       it->speed, it->fallspeed, it->hit_points, it->timer, (uint32_t)(uint16_t)it->flags, it->trigger_flags, it->carried_item,
		       it->after_death, it->item_flags[0], it->item_flags[1], it->item_flags[2], it->item_flags[3], (int32_t)it->active,
		       (int32_t)it->status, (int32_t)it->gravity_status, (int32_t)it->collidable, (int32_t)it->looked_at, (int32_t)it->poisoned,
		       (int32_t)it->ai_bits, it->mesh_bits, it->meshswap_meshbits, it->next_item, it->next_active);
	}
	for (int32_t i = 0; i < number_rooms; i++) {
		for (int32_t m = 0; m < room[i].num_meshes; m++) {
			const MESH_INFO* mesh = &room[i].mesh[m];
			printf("T4P_STATE static %d/%d id %d pos %d %d %d rot %d shade %d flags %04x\n", i, m, mesh->static_number, mesh->x, mesh->y,
			       mesh->z, mesh->y_rot, mesh->shade, (uint32_t)(uint16_t)mesh->Flags);
		}
	}
	if (stored_level) {
		fflush(stdout);
		return;
	}
	// The other levels the game holds: the classic hub table (a level's bytes are in savegame.buffer) and TRNG's.
	for (int32_t i = 0; i < MAX_HUB_LEVELS; i++) {
		if (!savegame.HubLevels[i])
			continue;
		uint32_t sum = 0;
		for (uint32_t b = 0; b < savegame.HubSizes[i]; b++)
			sum = sum * 31 + (uint8_t)savegame.buffer[savegame.HubOffsets[i] + b];
		printf("T4P_STATE hub classic slot %d level %d bytes %d sum %08x\n", i, savegame.HubLevels[i], savegame.HubSizes[i], sum);
	}
	NGHubPrintState();
	// A TREP game's own block (trepsave.<slot>): the FURR one-shot flags set, the bar, the weather.
	if (get_game_mod_global_info()->trep_using_extended_saves) {
		printf("T4P_STATE trep bar %d on %d weather %d rain %d snow %d oneshot", trep_bar_value, (int32_t)trep_bar_on, (int32_t)trep_weather,
		       (int32_t)t4p_rain_type, (int32_t)t4p_snow_type);
		for (int32_t i = 0; i < FURR_ONESHOT_END; i++) {
			if (furr_oneshot_buffer[i])
				printf(" %d:%d", i, (int32_t)furr_oneshot_buffer[i]);
		}
		printf("\n");
	}
	printf("T4P_STATE cd_flags");
	for (int32_t i = 0; i < 128; i++)
		printf(" %d", cd_flags[i]);
	printf("\n");
	LEGACY_SAVEGAME_LARA_INFO l {};
	sgLaraToLegacyRecord(&l);
	printf("T4P_STATE lara");
	for (size_t i = 0; i < sizeof(l); i++)
		printf("%s%02x", i % 4 ? "" : " ", ((const uint8_t*)&l)[i]);
	printf("\n");
	fflush(stdout);
}

static int32_t hub_index(int32_t level) {
	for (int32_t i = 0; i < MAX_HUB_LEVELS; i++) {
		if (savegame.HubLevels[i] == level)
			return i;
	}
	return -1;
}

static std::vector<int32_t> hub_levels() {
	std::vector<int32_t> out;
	for (int32_t i = 0; i < MAX_HUB_LEVELS; i++) {
		if (savegame.HubLevels[i])
			out.push_back(savegame.HubLevels[i]);
	}
	return out;
}

static std::string list_json(const std::vector<int32_t>& v) {
	std::string out = "[";
	for (size_t i = 0; i < v.size(); i++)
		out += (i ? "," : "") + std::to_string(v[i]);
	return out + "]";
}

// The kept blocks into the places of the old ones: the classic table keeps its order (the engine drops
// its FIRST entry when the buffer is full), each blob following the one before as OpenSaveGame lays them.
static bool put_converted_levels() {
	static char rebuilt[SAVEGAME_BUFFER_SIZE];
	int32_t first = -1, at = 0;

	for (int32_t i = 0; i < MAX_HUB_LEVELS; i++) {
		if (!savegame.HubLevels[i])
			continue;
		if (first < 0)
			at = first = savegame.HubOffsets[i];
		const uint8_t* bytes = (const uint8_t*)&savegame.buffer[savegame.HubOffsets[i]];
		int32_t size = savegame.HubSizes[i];
		for (const ConvertedLevel& done : convert_done) {
			if (done.level == savegame.HubLevels[i]) {
				bytes = done.classic.data();
				size = (int32_t)done.classic.size();
			}
		}
		if (at + size > SAVEGAME_BUFFER_SIZE || size > 0xFFFF)
			return false;
		memcpy(&rebuilt[at], bytes, size);
		savegame.HubOffsets[i] = (uint16_t)at;
		savegame.HubSizes[i] = (uint16_t)size;
		at += size;
	}
	if (first >= 0)
		memcpy(&savegame.buffer[first], &rebuilt[first], at - first);
	for (const ConvertedLevel& done : convert_done) {
		if (done.has_ng && !NGHubReplaceBlock(done.level, done.ng.data(), (uint32_t)done.ng.size()))
			return false;
	}
	return true;
}

static int32_t write_converted() {
	const std::vector<int32_t> held = hub_levels();

	if (!convert_done.empty() && !put_converted_levels())
		return answer_error("the converted hub levels do not fit the savegame's buffer");

	char name[48];
	snprintf(name, sizeof(name), "savegame.%d.converted", convert_slot);

	// The picture inside the old file (Customize=CUST_INNER_SCREENSHOT, the load panel's) goes into the new one.
	{
		char old_name[32];
		snprintf(old_name, sizeof(old_name), "savegame.%d", convert_slot);
		const bool carried = NGCarryInnerScreenshotOfFile((savegame_dir_path + old_name).c_str());
		printf("T4P_STATE inner screenshot %d\n", (int32_t)carried);
	}

	SaveCounter = convert_counter;
	sgSaveGame(true);
	if (sgGetOverflowBytes() || hub_levels() != held)
		return answer_error("the savegame's buffer is too small for the converted game - a stored level would be dropped");
	print_state(false);
	if (!S_SaveGame(convert_slot, name))
		return answer_error("the converted savegame could not be written (see the log)");

	// A TREP game keeps a second file per slot (FURR one-shot flags, the bar, the weather): written
	// again beside it, by the same writer a save uses.
	char trep_name[48] = "";
	if (get_game_mod_global_info()->trep_using_extended_saves) {
		snprintf(trep_name, sizeof(trep_name), "trepsave.%d.converted", convert_slot);
		S_TREPSavegameAs(trep_name);
	}

	std::vector<int32_t> visited;
	for (const ConvertedLevel& done : convert_done)
		visited.push_back(done.level);
	Log(1, "CONVERT=%d: written as %s", convert_slot, name);
	printf("T4P_CONVERT: {\"slot\":%d,\"out\":%s,\"trep\":%s,\"level\":%d,\"counter\":%d,\"hub\":%s,\"hub_left\":%s,\"hub_new_ng\":%s}\n",
	       convert_slot, platform_json_string(name).c_str(), platform_json_string(trep_name).c_str(), gfCurrentLevel, convert_counter,
	       list_json(visited).c_str(), list_json(convert_left).c_str(), list_json(convert_new_ng).c_str());
	fflush(stdout);
	return 4;
}

int32_t T4PConvertStep(bool level_known) {
	// The readers of the port's old forms are switched off (log 1293): what such a file holds would be lost.
	if (T4POldSaveForms())
		return answer_error("an old form of the port's savegames that this engine does not read (see the log) - convert it with "
		                    "tomb4plus_1292c or a build with T4P_LEGACY_SAVES=1");
	if (convert_phase == 0) {
		if (gfCurrentLevel != convert_level)
			return answer_error("the savegame's level was not the one restored");
		// A file the ORIGINAL wrote (TRNG's SAVEGAME_INFOS chunk 0x8031, log 787) is in the original's format
		// already, and holds chunks this port does not write: left as it is.
		// (T4P_DEBUG_CONVERT_ANY=1, log 1293: go on all the same - a test of the READER on a Windows save, without a
		// window: compare two engines' T4P_STATE lines. The file it writes is a save of ours: never install it.)
		if (NGSavegameBlockIsOriginalEngines() && !T4P_GETENV("T4P_DEBUG_CONVERT_ANY")) {
			printf("T4P_CONVERT: {\"slot\":%d,\"skipped\":\"written by the original engine - left as it is\"}\n", convert_slot);
			fflush(stdout);
			Log(1, "CONVERT=%d: written by the original engine - left as it is", convert_slot);
			return 4;
		}
		// Which stored levels to go through: the classic table's, in its order, but for this one.
		for (int32_t level : hub_levels()) {
			if (level != convert_level)
				convert_todo.push_back(level);
		}
		if (convert_todo.empty())
			return write_converted();
		convert_phase = 1;
		gfLevelComplete = convert_todo.front();
		return 3;
	}

	if (convert_phase == 1) {
		const int32_t level = convert_todo.front();
		convert_todo.erase(convert_todo.begin());

		if (gfCurrentLevel != level || !level_known) {
			char text[160];
			snprintf(text, sizeof(text), "the stored level %d could not be entered from the hub (the game went to level %d)", level, gfCurrentLevel);
			return answer_error(text);
		}
		ConvertedLevel done;
		done.level = level;
		std::vector<uint8_t> before;
		if (get_game_mod_global_info()->trng_savegames && !NGHubCopyBlock(level, &before)) {
			// The classic table has the level and TRNG's ring has no block for it (a save from before the
			// port kept TRNG's half of a stored level): the level comes back with that half as the level
			// file has it, and storing it gives it a block of exactly that - as Lara's next visit would.
			convert_new_ng.push_back(level);
			Log(1, "CONVERT=%d: stored level %d had no NG block - it gets one", convert_slot, level);
		}
		{
			const std::vector<int32_t> held = hub_levels();
			sgSaveLevel();
			const int32_t index = hub_index(level);
			std::vector<int32_t> now = hub_levels();
			std::vector<int32_t> expected = held;   // the level stored moves to the table's end, nothing else
			for (size_t i = 0; i < expected.size(); i++) {
				if (expected[i] == level) {
					expected.erase(expected.begin() + i);
					break;
				}
			}
			expected.push_back(level);
			if (sgGetOverflowBytes() || index < 0 || now != expected)
				return answer_error("the savegame's buffer is too small to store a level again - a stored level would be dropped");
			const uint8_t* bytes = (const uint8_t*)&savegame.buffer[savegame.HubOffsets[index]];
			done.classic.assign(bytes, bytes + savegame.HubSizes[index]);
			done.has_ng = NGHubCopyBlock(level, &done.ng);
			if (get_game_mod_global_info()->trng_savegames && !done.has_ng)
				return answer_error("a stored level's NG block was not stored again");
			// The stored level as the hub gave it back: the same lines from the old file and from the
			// converted one say its new block restores what the old one did.
			print_state(true);
			Log(1, "CONVERT=%d: stored level %d again (%d classic bytes, %d NG bytes)", convert_slot, level, (int32_t)done.classic.size(),
			    (int32_t)done.ng.size());
			convert_done.push_back(done);
		}
		if (!convert_todo.empty()) {
			gfLevelComplete = convert_todo.front();
			return 3;
		}
		// Every stored level is done: the file once more, as the load panel reads one in a level.
		if (!S_LoadGame(convert_slot))
			return answer_error("the savegame could not be loaded a second time (see the log)");
		convert_phase = 2;
		return 2;
	}

	if (gfCurrentLevel != convert_level)
		return answer_error("the savegame's level was not the one restored the second time");
	return write_converted();
}

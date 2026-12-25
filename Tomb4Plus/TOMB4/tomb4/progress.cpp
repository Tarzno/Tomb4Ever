#include "../tomb4/pch.h"
#include "../tomb4/save_convert.h"
#include "progress.h"
#include "../specific/platform.h"
#include "../specific/function_stubs.h"
#include "../game/trng/trng_default_font.h"
#include <ctime>
#include <string>

// The player's progress journal (log 1280), for the game manager's info pane.
//
// File: <savegame folder>/<game_user_dir_name>/progress.jsonl - beside saves/, so it moves, is backed up and
// goes to the Trash with the game's saves. One JSON object per line, appended and never rewritten: a run that
// ends badly loses nothing that was written, and the engine needs no reader. "t" is the time in seconds since
// 1970 (UTC). A text is escaped as INFO=json escapes it (platform_json_string), so a level's name here is the
// name there.
//
//   {"t":N,"e":"session","last_level":7}                the game was started; "last_level" = the last level of the
//                                                       script that has a level file in the game's folder
//   {"t":N,"e":"level","level":3,"name":"...","how":H}  a level begins: H = "new" (a new game), "load" (from a
//                                                       savegame) or "next" (reached from another level)
//   {"t":N,"e":"left","level":3,"how":H,"to":4}         the level was left: H = "finished" (by a level finish;
//                                                       "to" = the level it leads to, 0 = the title, which is how a
//                                                       game ends - and how some games punish a fall, so the
//                                                       reader must judge by the level; "credits":true when the
//                                                       credits roll), "title" (back to the title, also after
//                                                       Lara's death), "load" (a savegame was loaded), "quit" (the
//                                                       program was closed)
//   {"t":N,"e":"quit"}                                  the program ended in the ordinary way
//
// What is NOT written: a run driven by the test switches (T4P_DEBUG_NEW_GAME, T4P_DEBUG_LOAD_SLOT,
// T4P_DEBUG_EXIT_AFTER, T4P_DEBUG_LEVEL_JUMP, T4P_DEBUG_INPUT) - nobody played it, and the sweep after an engine
// change starts every game that way. T4P_DEBUG_PROGRESS=1 writes it all the same, =0 never. The demos a TRNG
// title screen plays are left out by the caller.

static bool ProgressIsOn() {
	static int8_t on = -1;

	if (on < 0) {
		on = !platform_info_mode && !T4PConvertRuns() && !game_user_dir_path.empty();
		if (const char* forced = T4P_GETENV("T4P_DEBUG_PROGRESS"))
			on = on && atoi(forced) != 0;
		else if (T4P_GETENV("T4P_DEBUG_NEW_GAME") || T4P_GETENV("T4P_DEBUG_LOAD_SLOT") || T4P_GETENV("T4P_DEBUG_EXIT_AFTER") ||
		         T4P_GETENV("T4P_DEBUG_LEVEL_JUMP") || T4P_GETENV("T4P_DEBUG_INPUT"))
			on = 0;
	}
	return on > 0;
}

static void ProgressAppend(const std::string& fields) {
	if (!ProgressIsOn())
		return;

	const std::string path = game_user_dir_path + "progress.jsonl";
	FILE* file = fopen(path.c_str(), "ab");
	if (!file) {
		static bool said = false;
		if (!said)
			Log(1, "Progress journal: %s cannot be written - this run's progress is not recorded", path.c_str());
		said = true;
		return;
	}
	const std::string line = "{\"t\":" + std::to_string((long long)time(nullptr)) + fields + "}\n";
	fwrite(line.data(), 1, line.size(), file);
	fclose(file);
}

void T4PProgressSession(int32_t last_level) {
	ProgressAppend(",\"e\":\"session\",\"last_level\":" + std::to_string(last_level));
}

void T4PProgressLevel(int32_t level, const char* name, const char* how) {
	ProgressAppend(",\"e\":\"level\",\"level\":" + std::to_string(level) + ",\"name\":" + NGGameTextJson(name) +
	               ",\"how\":\"" + how + "\"");
}

// `status` is gfStatus as DoLevel left it: 1 to the title, 2 a savegame is loaded, 3 the level was finished
// (`to` = where its finish leads, 0 = the title), 4 the program ends.
void T4PProgressLeft(int32_t level, int32_t status, int32_t to, bool credits) {
	const char* how = status == 3 ? "finished" : status == 2 ? "load" : status == 4 ? "quit" : "title";
	std::string fields = ",\"e\":\"left\",\"level\":" + std::to_string(level) + ",\"how\":\"" + how + "\"";

	if (status == 3)
		fields += ",\"to\":" + std::to_string(to);
	if (credits)
		fields += ",\"credits\":true";
	ProgressAppend(fields);
}

void T4PProgressQuit() {
	ProgressAppend(",\"e\":\"quit\"");
}

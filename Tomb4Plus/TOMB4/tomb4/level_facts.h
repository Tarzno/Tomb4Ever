#pragma once
#include <string>

// FACTS=<slot>, FACTS=<slot>:<level>, FACTS=:<level> (log 1294): what a level holds and how it stands in a
// savegame, as one line of JSON on stdout - for the game manager's "Hints" (what opens a door, which secrets
// are left, what was not picked up). No window, no sound, nothing written. See level_facts.cpp.

// Reads the argument's value; false = it is not one of the three forms.
bool T4PFactsParse(const char* text);
// True from the argument on. T4PConvertRuns() (save_convert.h) is true as well: the run is as quiet as a conversion.
bool T4PFactsRuns();
// The title's first frame: the status the title ends with (2 a savegame, 3 a level, 4 nothing to show).
int32_t T4PFactsStart();
// DoLevel, the level standing and nothing run yet: prints the answer; the status the level ends with.
int32_t T4PFactsStep(bool level_known);
// The same description of the level that is being played, at this moment, with what only a running game has ("now";
// log 1297, tomb4/ask.cpp). The game's thread, between two frames.
std::string T4PFactsNow();

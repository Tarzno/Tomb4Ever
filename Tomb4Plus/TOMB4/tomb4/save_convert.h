#pragma once

// CONVERT=<slot> (log 1292): one savegame is read by today's readers and written again by today's
// writer, on the frame it was restored - nothing has moved. For the savegames of the port's own
// development years, whose older chunk layouts only the legacy readers understand. See save_convert.cpp.

// The slot named on the command line, -1 = none (specific/platform.cpp holds it, as platform_load_slot).
extern int32_t platform_convert_slot;

// True from the argument on: the run shows no window, makes no sound, writes no progress journal, and
// fires none of the triggers of a save or of leaving a level.
// Also true for FACTS= (level_facts.h, log 1294), which is as quiet and stops at the same place.
bool T4PConvertRuns();

// The title's first frame: reads the slot. False = it could not be read (the answer is printed).
bool T4PConvertLoad();
// DoLevel, the level restored and nothing run yet. Returns the status the level ends with: 3 (on to
// the next stored level, gfLevelComplete set), 2 (the savegame read again, for its own level) or
// 4 (done or failed - the answer is printed, the program ends).
int32_t T4PConvertStep(bool level_known);
// The file cannot be read on: answers with the error and ends the program (log 1293).
void T4PConvertStop(const char* why);

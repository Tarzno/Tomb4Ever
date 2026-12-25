#pragma once

// The player's progress journal (log 1280): game_data/<game>/progress.jsonl, one JSON object per line,
// appended while a game is played. The game manager reads it for "levels completed", "game completed" and
// "last played"; the engine itself never reads it. See progress.cpp for the events.
void T4PProgressSession(int32_t last_level);
void T4PProgressLevel(int32_t level, const char* name, const char* how);
void T4PProgressLeft(int32_t level, int32_t status, int32_t to, bool credits);
void T4PProgressQuit();

#pragma once
#include "../../global/types.h"

void S_TREPLoadgame(int32_t slot_num);
void S_TREPSavegame(int32_t slot_num);
// The same file under another name in the savegame folder (CONVERT=, log 1292: "trepsave.<slot>.converted").
void S_TREPSavegameAs(const char* name);

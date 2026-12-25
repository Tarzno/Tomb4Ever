#pragma once

#include <stdint.h>

// Plugin_AkyVMix02's own data in TRNG's savegame (chunk 0x8046, log 1104).
//
// One build ships in all 19 games (md5 a1f36606, Sep 2018). Its cbSaveMyData (0x10001330)
// writes the SDK's tokens: LOCAL = 0x74a bytes at 0x1003e637 (the level's), its progressive
// actions (always none - the plugin's CB_PROGR_ACTION_MINE is a bare `ret`), GLOBAL = 0x25f
// bytes at 0x1003e3d8 (the game's, a token of 608 bytes); cbLoadMyData (0x100014a0) copies
// each back whole. cbInitLoadNewLevel (0x10001650) clears LOCAL before every level,
// cbInitProgram (0x10001010) both once. Field by field (docs/trng_savegame_format.md):
//   GLOBAL  +0x000 a byte only ever cleared; +0x001 the game's 45 whole numbers, +0x0b5 its 5
//           decimals (float); +0x0c9..+0x20d flipeffects 588 / 589 / 590's (log 1308);
//           +0x20e the five text panels (flipeffect 591): x, y, style, colour, string, three
//           selectors, visible; +0x259 the slot written last.
//   LOCAL   +0x000..+0x01a flipeffects 585 / 586's (log 1308); +0x01b the level's 45
//           whole numbers, +0x0cf its 5 decimals; +0x0e3 flipeffect 593's (log 1308);
//           +0x134 the five sprite overlays (flipeffect 595): the channel written last, the
//           record's values and the fade's counters; +0x1fd the lens drops (flipeffect 596):
//           the record's values, the state, the 100 drops, from +0x3c1 on (and
//           +0x745) what trng_akyvmix02_lens.h counts; +0x3b6 flipeffect 598's flag;
//           +0x3c0 CB_CYCLE_END's latch; +0x3cd LevelOld, +0x3ce LevelNow and the 255
//           switches (flipeffect 599 / condition 111); +0x4ce flipeffects 600 / 601's (log
//           1308); +0x727 a table cbInitLevel writes (0, 6, 12 .. 174) for them.

// The chunk's words after its tag for this game, or 0 when it ships no AkyVMix02 DLL, the
// script disables it, or the build's two token sizes are not 0x74a / 0x25f.
int32_t NGAky02PluginDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global);
bool NGAky02PluginDataWritable();
int32_t NGAky02PluginNumber();

// A chunk 0x8046's words after its tag: true when they are AkyVMix02's (by its tokens' sizes)
// and were applied.
bool NGReadAky02PluginData(const uint16_t *words, int32_t count, bool hub_block);

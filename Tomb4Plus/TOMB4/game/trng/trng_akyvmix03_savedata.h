#pragma once

#include <stdint.h>

// Plugin_AkyVMix03's own data in TRNG's savegame (chunk 0x8046, log 1105).
//
// One build ships in all 20 games (md5 200217aa). Its cbSaveMyData (0x100011f0) writes the
// SDK's tokens: LOCAL = 0xe80 bytes at 0x10020559 (the level's), its progressive actions
// (always none - CB_PROGR_ACTION_MINE is a bare `ret`), GLOBAL = 0x1a1 bytes at 0x100203b8 (the
// game's, a token of 418 bytes); cbLoadMyData (0x10001360) copies each back whole and then
// re-applies flipeffect 609's room bytes and item facings, and has cbCycleBegin re-apply the
// enabled sound slots once. cbInitLoadNewLevel (0x100016c0) clears LOCAL before every level,
// cbInitProgram (0x10001010) both once; cbInitLevel touches neither. Field by field
// (docs/trng_savegame_format.md, "Plugin_AkyVMix03's chunk"):
//   GLOBAL  +0x000 a byte cbCycleBegin only ever clears; +0x197..+0x1a0 flipeffect 608's
//           (log 1309); nothing else is read or written by the plugin.
//   LOCAL   +0x000 flipeffect 593's, +0x051 602's (log 1309); +0x063 the sound slots
//           (flipeffect 603): the slot named last, then per slot (50) the record's target,
//           source, volume, radius (a byte), randomness, pitch, flags, the flags as applied,
//           enabled; +0x384 the enemy bar sets (flipeffect 604): per set (5) the copies of the
//           set record and of its bar / text / picture records, on, the six "this half is
//           complete" flags, the bar code, the sound and the frame code's flags, counters and
//           phases - with three regions of the frame code's scratch between them, rebuilt every
//           frame (written 0, the level-start state); +0xb92 flipeffects 605..609's
//           (log 1309).

// The chunk's words after its tag for this game, or 0 when it ships no AkyVMix03 DLL, the
// script disables it, or the build's two token sizes are not 0xe80 / 0x1a1.
int32_t NGAky03PluginDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global);
bool NGAky03PluginDataWritable();
int32_t NGAky03PluginNumber();

// A chunk 0x8046's words after its tag: true when they are AkyVMix03's (by its tokens' sizes)
// and were applied.
bool NGReadAky03PluginData(const uint16_t *words, int32_t count, bool hub_block);

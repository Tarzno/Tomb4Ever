#pragma once
#include <cstdint>

// Plugin_TokyoSU's own savegame data in TRNG's chunk 0x8046 (log 1107; docs/trng_savegame_format.md,
// "Plugin_TokyoSU's chunk"). Three builds ship, two layouts:
//
//   LOCAL, 0x12 bytes (2019 build: Kitten, Lair of the Monkey King - 0x1001f031; ABC's build: Another
//   Bloody Christmas and the sixteen Beyond the Basics games - 0x100211f9), or 0x16 bytes (Cleopatra's
//   build - 0x10036bc9):
//     +0x00 dword  "monks attack Lara" - set to 1 when Lara hurts a monk (log 856)
//     +0x08 word   0xffff - set by the level-load callback, never read
//     +0x12 word   Cleopatra's build: the plugin's copy of lara.poisoned as its Lizard's gas left it (log 874)
//     +0x14 word   Cleopatra's build: the copy of lara.dpoisoned
//     the rest     cleared by the level-load callback and never read or written otherwise
//   GLOBAL, one byte (the LOCAL block's address - 1), written by hand as a token {3, 3, byte}: only the
//     low byte of its data word is written (the high byte is what the reallocated buffer held). Only
//     cbInitProgram's clear, the save and the load touch it.
//   Progressive actions: the SDK's list (32-byte records, 100 of them) is saved and loaded, but no code
//     of the plugin creates one - always a count of 0.
//
// The level-load callback (CB 4: 2019 / ABC 0x10001490, Cleopatra 0x100014e0) clears LOCAL; TRNG then
// hands a savegame's, or on re-entering a hub level the hub block's, LOCAL back to the plugin.

// The words of the plugin's chunk after its tag (the number first); 0 when the port writes none.
int32_t NGTsuPluginDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global);
// True when the game folder's Plugin_TokyoSU.dll is a build whose layout the port knows (it logs
// the plugin's number once).
bool NGTsuPluginDataWritable();
int32_t NGTsuPluginNumber();
// A chunk 0x8046's words after its tag. True when they are TokyoSU's (its token sizes and its
// constant bytes) and were applied.
bool NGReadTsuPluginData(const uint16_t *words, int32_t count, bool hub_block);

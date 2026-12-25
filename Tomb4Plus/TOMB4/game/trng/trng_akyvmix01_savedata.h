#pragma once

#include <stdint.h>

// Plugin_AkyVMix01's own data in TRNG's savegame (chunk 0x8046, log 1106).
//
// One build ships in all 25 games (md5 60237a01). Its cbSaveMyData (0x100015c0) first copies into
// its level data what it restores after a load - the lens flare's place and colour (the exe's
// LensFlare_Org / _Colore), the load camera (LoadCamera_*), TRNG's earthquake variable (code memory
// 5, the exe's EarthQuake = camera.bounce) and two values of the unused flipeffects 571 / 576 with
// a "restore me" byte each - and then writes the SDK's tokens: LOCAL = 0x275 bytes at 0x10022410
// (a token of 630 bytes, whose last byte is whatever the SDK's realloc left there), its progressive
// actions (the live ones of up to 100 records of 32 bytes at 0x1002272a - the sun mover, type 9, and
// the earthquake, type 12, are the port's), GLOBAL = 0x58 bytes at 0x100223b8. cbLoadMyData
// (0x10001810) copies each back whole and writes the lens flare and the load camera back into the
// exe, each value only when it is not 0. cbInitLoadNewLevel (0x10001a70) clears LOCAL and the
// progressive actions before every level; cbInitLevel (0x10001040) clears most of GLOBAL at a new
// game. Field by field (docs/trng_savegame_format.md, "Plugin_AkyVMix01's chunk"):
//   LOCAL   +0x000 the lens flare x / y / z, +0x00c its colour 0x00RRGGBB; +0x011 flipeffect 531's
//           "a move is on"; +0x019 the load camera's room, +0x01a its source x / y / z and target
//           x / y / z; +0x032 flipeffect 529's "all walls climbable"; +0x071 531's speeds (x, z, y);
//           +0x0a1 532's vehicle exit, which the frame code consumes; +0x0e3 538's earthquake: keep
//           shaking, the intensity to restore after a load, stop the sound, the sound, the record's
//           seconds, "ended", the intensity; +0x0f3 542's enemy (on, item); +0x104 548's Baddy (item,
//           on); +0x142 554's mutant (item, mode, time, counter); +0x1cf 565's five places (on, item,
//           colour); +0x248 / +0x24f the two restored values; +0x25a the four statistics as the
//           frame code mirrors them every frame, each with its value at the level's start (log 1305;
//           before it +0x254 the level's medipacks); +0x274 583's look camera (log 1307).
//   GLOBAL  +0x021 "a game has been started since the title"; +0x035 the four statistics of the
//           whole game, mirrored every frame; +0x01b the medipacks, +0x022 .. +0x055 578's phase (log 1305).

// The chunk's words after its tag for this game, or 0 when it ships no AkyVMix01 DLL, the
// script disables it, or the build's two token sizes are not 0x275 / 0x58.
int32_t NGAky01PluginDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global);
bool NGAky01PluginDataWritable();
// At every level setup: GLOBAL's "a game has been started since the title" byte, which the plugin
// clears at the title (cbCycleBegin 0x10015162) and sets at a new game (cbInitLevel 0x10001555) - a
// savegame brings its own.
void NGAky01LevelSetup();
int32_t NGAky01PluginNumber();

// A chunk 0x8046's words after its tag: true when they are AkyVMix01's (by its tokens' sizes)
// and were applied.
bool NGReadAky01PluginData(const uint16_t *words, int32_t count, bool hub_block);

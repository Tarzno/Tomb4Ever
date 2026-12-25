#pragma once
#include <stdint.h>
#include <vector>

// Plugin_ParticleSystem (KrysB4k / asasas9500, GPL-3.0) - a Lua-scriptable
// particle engine for TRNG. The plugin's own sources, at the revision of the
// installed game's DLL, are in game/trng/particlesystem/ with Lua 5.4.8; this
// is the engine-facing side, the counterpart of the plugin's main file
// (Plugin_ParticleSystem.cpp: its TRNG callbacks and two code patches).
// Log 790; docs/unimplemented-and-open.md Part C.

// A Customize= record of the plugin, read from the script for `level`
// (category 1 = CUST_LEVEL_SCRIPTS: ExtraNG string ids of the level's scripts;
// 2 = CUST_SCRIPT_INTEGRITY).
void NGParticleSystemCustomize(int32_t level, int32_t category, int32_t count, const int16_t* args);
void NGParticleSystemResetScript();

// True when the game ships Plugin_ParticleSystem.dll and the current level
// has level scripts - nothing below does anything otherwise.
bool NGParticleSystemActive();

// Level start: a new Lua state, empty pools, then the level's scripts
// (the plugin's cbInitLoadNewLevel + cbInitLevel). After the level file is
// loaded and before a savegame is restored.
void NGParticleSystemLevelStart();

// Once a game tick, where tomb4 calls UpdateLightning (the plugin's patch at
// 0x4491D1): the groups' init functions, then every particle's update.
void NGParticleSystemControl();

// Once a drawn frame, behind S_DrawSparks (the plugin's patch at 0x44E863).
void NGParticleSystemDraw();

// The plugin's flipeffect 1: run the Lua function or group bound to `index`.
void NGParticleSystemFlipeffect(int32_t number, int32_t index);

// Savegame: the game tick and the particles of groups marked `saved`, with
// their data tables. An empty vector = nothing to save. The port's own chunk
// 0x8468 (log 790) - since log 1109 written only when the chunk below is not.
void NGParticleSystemSave(std::vector<uint8_t>& out);
void NGParticleSystemLoad(const uint8_t* data, size_t size);

// TRNG's chunk 0x8046 (log 1109): the plugin's number (NGTrngPluginNumber), then
// what its cbSaveMyData writes, in AddNGToken's form {size, tag, data}: LOCAL
// {3, 2, one byte - an empty struct}, the progressive actions {3, 1, 0}, the
// saved sprite particles {size, 4, count, 72-byte records} and their data tables
// {size, 6, short count, per particle a short count and the values}, the mesh
// particles likewise (5, 80 bytes; 7), GLOBAL {4, 3, the u32 game tick}, {0, 0}.
// A size past 0x7FFF words takes two words. Writable when the game ships the
// plugin build whose save routine the port knows (Cleopatra's, d08f170).
int32_t NGParticlePluginNumber();
bool NGParticlePluginDataWritable();
int32_t NGParticlePluginDataWords(uint16_t* out, int32_t max_words, bool with_local, bool with_global);
bool NGReadParticlePluginData(const uint16_t* words, int32_t count, bool hub_block);

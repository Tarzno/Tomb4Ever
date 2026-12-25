#pragma once

#include <cstdint>

// Partial support for the "Plugin_AODfanChocolateFanTR1" NGLE plugin, which
// Tomb4Plus does not run. The plugin recreates TR1-style objects.
//
// Object "type 3" is a TR1 crumbling floor tile - a hexagonal platform that
// hangs in mid-air, gives Lara a floor to stand on, and after she steps on it
// shakes briefly then falls away. A level attaches it to a game slot with
// `Plugin=... AssignSlot=<gameSlot>,3`. Without the plugin the slot has no
// control/floor, so Lara falls straight through the tiles (ABC level 2, "Baby
// It's Cold Inside", room 76). This reimplements the tile from the plugin DLL
// (control 0x100020b0, floor 0x100022c0, init 0x10002040): floor is provided
// only while intact (anim state 0/1) at the tile's mesh top; stepping on it
// once a trigger has switched it on starts the crumble; state 2 falls under gravity and lands as state 3.
//
// Object "type 4" is a TR1-style static spike/impale hazard - no animation,
// no control function, just a collision reaction: a slow graze does nothing,
// a fast touch (running/fast-walking or a soft fall) costs health and spawns
// blood, and falling onto it from height (gravity_status set, fallspeed > 6)
// is an instant kill; killed by it, Lara is impaled (log 1265). Kitten Adventure binds it with `AssignSlot=441,4`
// (engine levels 1/3 - verified via `T4P_DEBUG_LEVEL_INDEX`/`S_LoadLevelFile`
// to be Kitten1.tr4/Kitten3.tr4, i.e. engine level N IS Kitten<N>.tr4 here,
// no off-by-one - game slot 441 = ANIMATING8). Reimplemented from Kitten's
// own build of the plugin DLL
// (SHA256 663a09b9... - a DIFFERENT build from the one type 3 was decoded
// from, so its addresses do not correspond): cbAssignSlotMine 0x100019d0,
// CB_INIT_OBJECTS 0x10002670 installs initialise 0x100022a0 and collision
// 0x10002300 for the slot, and explicitly clears control/floor/ceiling to
// null - the object never animates or gives Lara a floor to stand on. The
// script carries no `Customize=` records for this plugin (id 6) anywhere in
// Kitten Adventure, so the damage amount (15) and enable flags are the
// compiled-in defaults there (read from script data since log 1265).

// The save crystals (types 1 and 2) and build 1.0.0.8's types 19-26 are in
// trng_tr1_crystals.cpp (log 1265).

// Register the AssignSlot install handler with the general AssignSlot framework
// (trng_assign_slot): one for every type of Plugin_AODfanChocolateFanTR1, which
// sorts them by the build of the DLL the game ships - the builds number their
// types differently (the table is in trng_chocolatefan.cpp).
extern void NGChocolateFanRegisterAssignSlotHandler();

enum NGTR1Build {
	NG_TR1_BUILD_NONE = 0,   // not a TRNG game, or the DLL is not in the folder / disabled
	NG_TR1_BUILD_1003,       // 31,744 bytes (Kitten Adventure)
	NG_TR1_BUILD_1007,       // 32,256 bytes (Another Bloody Christmas)
	NG_TR1_BUILD_1008,       // 37,888 bytes (Easter Gardens), or one not read yet
};
NGTR1Build NGChocolateFanTR1Build();

// One of the plugin's Customize= records, from the script parser.
void NGChocolateFanTR1Customize(int32_t level, int32_t category, const int16_t* words, int32_t count);
// cbInitLoadNewLevel: the defaults, then the level's records. Before the slots are set up and a savegame is read.
void NGChocolateFanLevelStart();

// trng_tr1_crystals.cpp
void NGTR1CrystalsLevelStart(bool build_1008);
void NGTR1CrystalsCustomize(int32_t category, const int16_t* words, int32_t count, bool build_1008);
void NGTR1CrystalsInstall(int32_t slot, int32_t obj_type);
// A slot the level's crystals stand in: a removed one was used up, not a damaged save's.
bool NGTR1CrystalsIsSlot(int32_t slot);
// CB_INIT_LEVEL: the level is set up, a savegame or what follows Lara has been read.
void NGTR1CrystalsInitLevel();
// CB_INPUT_MANAGER: whether F5 counts as down on the game's own read of the keys.
bool NGTR1CrystalsSaveKey(bool key_down);
// Numeric patch 0x72: a save is about to be written. Not for flipeffect 97's silent backup.
void NGTR1CrystalsBeforeSave();
// Flipeffects 1 / 2 from a TriggerGroup; false for a number the plugin does not have.
bool NGTR1CrystalsFlipEffect(int32_t number);
void NGTR1CrystalsGetGlobal(uint8_t out[10]);
void NGTR1CrystalsSetGlobal(const uint8_t in[10]);

// The plugin's savegame data in TRNG's chunk 0x8046 (log 1117; trng_chocolatefan.cpp, bottom): its save crystals'
// state (GLOBAL, 9 bytes), a LOCAL byte no code uses, no progressive action. TRNG's number for the plugin; whether
// the game's DLL is one of the three builds read; the chunk's words after the 0x8046 tag (0 when not writable);
// and its reader (true when the chunk is the plugin's).
int32_t NGChocolateFanTR1Number();
bool NGChocolateFanTR1DataWritable();
int32_t NGChocolateFanTR1DataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global);
bool NGReadChocolateFanTR1Data(const uint16_t *words, int32_t count, bool hub_block);

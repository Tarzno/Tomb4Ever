#pragma once

#include <stdint.h>

// The savegame data in TRNG's chunk 0x8046 of the plugins whose data is the Plugin SDK template's and
// nothing else: two empty one-byte structs, which no code of the plugin changes, and an empty list of
// progressive actions, which no code fills (docs/trng_savegame_format.md, "Plugin_ObjectHelper's,
// Plugin_Video's, Plugin_AODfanChocolateFanChronicles', Plugin_Blade's, Plugin_Rollingball's, Plugin_Fog's
// Plugin_MechWarrior's and Plugin_SW_Robot's chunks").
//
// Plugin_ObjectHelper (log 1113): what it DOES - the per-slot services it gives Plugin_TokyoSU - is
// built in trng_tokyosu.cpp (logs 733 on). Two builds: 30,720 bytes (19 games) and Cleopatra's Tomb's
// 33,792 bytes - the same code, the data 16 bytes apart.
// Plugin_Video (log 1114): what it does is for Windows only (log 529); four builds in 23 games, the data
// at one address in all.
// Plugin_AODfanChocolateFanChronicles (log 1115): one build, 29,184 bytes, in Cleopatra's Tomb and Another
// Bloody Christmas; what it does needs an AssignSlot= neither game has.
// Plugin_Blade (log 1116): one build, 27,648 bytes, in Another Bloody Christmas; what it does - the
// spinning blade on CATWALK_BLADE, and that slot's save bits - is trng_blade.cpp's.
// Plugin_Rollingball (log 1124): one build, 41,472 bytes, in Kitten Adventure and TRBiohazard; what it
// does - the TR1 boulder on CLASSIC_ROLLINGBALL, and that slot's save bits - is trng_rollingball.cpp's.
// Plugin_Fog (log 1126): one build, 27,136 bytes, in Easter Gardens; what it does - the fog bulbs' distance
// (polyinsert.cpp) and the diary's music left playing (trng_diary.cpp), log 682 - is not saved.
// Plugin_MechWarrior (log 1319): the SDK's two builds, in no installed game; its walking machine is trng_mechwarrior.cpp's.
//
// Each Writable: the game folder ships the DLL, the script does not disable it, and it is one of the
// builds read.

int32_t NGObjectHelperNumber();
bool NGObjectHelperDataWritable();
int32_t NGObjectHelperDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global);
bool NGReadObjectHelperData(const uint16_t *words, int32_t count, bool hub_block);

int32_t NGVideoNumber();
bool NGVideoDataWritable();
int32_t NGVideoDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global);
bool NGReadVideoData(const uint16_t *words, int32_t count, bool hub_block);

int32_t NGAODfanChroniclesNumber();
bool NGAODfanChroniclesDataWritable();
int32_t NGAODfanChroniclesDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global);
bool NGReadAODfanChroniclesData(const uint16_t *words, int32_t count, bool hub_block);

int32_t NGBladeNumber();
bool NGBladeDataWritable();
int32_t NGBladeDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global);
bool NGReadBladeData(const uint16_t *words, int32_t count, bool hub_block);

int32_t NGRollingballNumber();
bool NGRollingballDataWritable();
int32_t NGRollingballDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global);
bool NGReadRollingballData(const uint16_t *words, int32_t count, bool hub_block);

int32_t NGFogNumber();
bool NGFogDataWritable();
int32_t NGFogDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global);
bool NGReadFogData(const uint16_t *words, int32_t count, bool hub_block);

int32_t NGMechWarriorNumber();
bool NGMechWarriorDataWritable();
int32_t NGMechWarriorDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global);
bool NGReadMechWarriorData(const uint16_t *words, int32_t count, bool hub_block);

int32_t NGSwRobotNumber();
bool NGSwRobotDataWritable();
int32_t NGSwRobotDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global);
bool NGReadSwRobotData(const uint16_t *words, int32_t count, bool hub_block);

int32_t NGCleanerNumber();
bool NGCleanerDataWritable();
int32_t NGCleanerDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global);
bool NGReadCleanerData(const uint16_t *words, int32_t count, bool hub_block);

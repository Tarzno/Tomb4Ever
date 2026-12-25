#pragma once
#include "../global/types.h"

#include <vector>

const size_t X32_SAVEGAME_MESH_SIZE = 38;
const size_t INTERNAL_SAVEGAME_MESH_SIZE = sizeof(MESH_DATA);

#define MAX_HUB_LEVELS 10

int32_t CheckSumValid(char* buffer);
void sgInitialiseHub(int32_t dont_save_lara);
// Reads the classic savegame struct from a file positioned after the 87-byte
// header, tolerating a struct written at a different size (see the definition).
bool ReadLegacySavegameStruct(FILE* file, LEGACY_SAVEGAME_INFO* out);
// The size of the classic struct the last ReadLegacySavegameStruct found in its file.
long LastLegacySavegameStructSize();
// How far into savegame.buffer the hub's level blobs reach.
int32_t sgBufferBytesUsed();
// Lara's record in the exe's layout (LARA_INFO at exe 0x80DEC0): SaveLaraData's
// conversion, also read by TREP's FURR address comparisons (log 889).
void sgLaraToLegacyRecord(LEGACY_SAVEGAME_LARA_INFO* out);
void SaveLaraData();
void WriteSG(void* pointer, int32_t size);
void ReadSG(void* pointer, int32_t size);
void SaveHubData(int32_t index);
void RestoreLaraData(bool full_save);
void RestoreLaraVehicle(bool level_change = false, bool file_load = false);
void sgRestoreLevel();
void CreateCheckSum();
void sgSaveLevel();
void sgSaveGame(bool silent_backup = false);   // true: flipeffect 97's, TRNG's "backgame" file
void sgRestoreGame();
int32_t OpenSaveGame(uint8_t current_level, int32_t saving);
bool sgHubHoldsLevel(int32_t level);   // the hub keeps this level as Lara left it

// ---------------------------------------------------------------------------
// Dropped flares and burning torches of the hub's OTHER levels (log 925).
//
// A DELIBERATE DEVIATION (the port's decision): the original's
// level-to-level save leaves them out - SaveLevelData's flare block stands
// behind `if (full_save)` (exe 0x45A03E, the same in the TRNG-patched listing) -
// so a torch dropped before a level change is gone on the return, and a level
// that needs it can no longer be finished (Sanctuary of Water Ice and Fire).
//
// They are NOT added to the level's blob in savegame.buffer: that is the shared
// classic area, and the original would read the block as something else. They
// are kept here, one list per level the player has left, put back by
// sgRestoreLevel and written to a savegame file as the private chunk 0x8472
// (trng_savegame.cpp) - in a game without TRNG too, see NGWritePrivateSavegameInfo.
// A file's OWN level needs none of this: a real save has always carried them.
//
// The list of a level is taken out when the level is entered again, like its
// block in the NG hub; a Reset-Hub, a new game and a file load empty them all.
// ---------------------------------------------------------------------------
// What else TRNG's record of an item made during play holds (SalvaItemCreati 0x100da39f), and two things it leaves out.
struct SG_MADE_STATE {
	int16_t hit_points;
	int16_t timer;
	uint16_t flags;
	uint32_t bits;         // TRNG's dword of bit fields, as in an item's own record; `flags` is its other half
	uint32_t mesh_bits;
	int16_t item_flags[4];
	int16_t anim[5];       // current, goal and required state, animation, frame
	int16_t ocb;           // not in TRNG's record: 0 after its load
	int16_t after_death;   // neither
};
#define SG_MADE_OBJECT 3
#define SG_MADE_WORDS 18               // SG_MADE_STATE in chunk 0x847A, in words

struct SG_HUB_LIGHT {
	int16_t type;          // the classic stream's byte: 0 = FLARE_ITEM, 1 = BURNING_TORCH_ITEM, 2 = an inventory item laid down by action 97 (log 1246)
	                       // or, SG_MADE_OBJECT here, one action 102 turned something into (log 1252)
	PHD_3DPOS pos;
	int16_t room_number;
	int16_t speed;
	int16_t fallspeed;
	int32_t value;         // a flare's age in frames; a torch's item_flags[3] (burning or not); a laid item's or an object's slot
	SG_MADE_STATE made;    // SG_MADE_OBJECT only
};

#define SG_HUB_LIGHT_LEVELS 128        // a level number is 7 bits (savegame.CurrentLevel & 0x7F)
#define SG_HUB_LIGHTS_PER_LEVEL 255    // the classic stream counts them in one byte

void sgHubLightsReset();
void sgHubLightsForgetLevel(int32_t level);
// Take the live level's dropped flares and torches into its list (sgSaveLevel).
void sgHubLightsStoreLevel(int32_t level);
// Create the items of `level`'s list in the level just restored and empty the list.
void sgHubLightsRestoreLevel(int32_t level);
// For the savegame chunk: a level's list, and its replacement from a file.
int32_t sgHubLightsCount(int32_t level);
const SG_HUB_LIGHT* sgHubLightsOf(int32_t level);
void sgHubLightsPut(int32_t level, const SG_HUB_LIGHT* lights, int32_t count);
// One more for a level's list, at place `index` (the made objects have a chunk of their own).
void sgHubLightsInsert(int32_t level, int32_t index, const SG_HUB_LIGHT& light);
// The live level's list: its things made during play in the order a save holds them.
void sgMadeObjectsCollect(std::vector<SG_HUB_LIGHT>& list);
// What TRNG's record of made object `index` leaves out, after a file's classic area is read.
void sgMadeObjectFinish(int32_t index, int32_t object_number, const SG_MADE_STATE& made);
// The number item `item_number` has after a load: its own for an item the level placed, for one made during play its
// place among those the save holds (TRNG's loader makes them in that order too). -1: the save does not hold it.
int32_t sgSavedItemNumber(int32_t item_number);
// Called as a level ends, before the loading picture: where Lara leaves it (log 1022).
void sgNoteLaraLeavesLevel();
void SaveLevelData(bool full_save, bool use_full_flipmask);
void RestoreLevelData(bool full_save, bool use_full_flipmask);

// True if RestoreLaraData's classic mesh_ptrs restore found a mapping-table
// match for lara.mesh_ptrs[lara_mesh] (i.e. the pointer saved in the plain
// LEGACY savegame data was successfully reproduced). NG chunk 0x8439's
// flipeffect-100 mesh-swap restore (trng_savegame.cpp) uses this to avoid
// clobbering a correctly-restored weapon/held-item mesh with a STALE
// flipeffect-100 record - the record persists across every later mesh_ptrs
// assignment (a weapon draw, say) until flipeffect 100 fires again, so its
// mere presence does not mean it is still the active source.
bool NGWasLaraMeshRestoredFromClassicChunk(int32_t lara_mesh);

extern LEGACY_SAVEGAME_INFO savegame;
void NGDebugSavegameMemoryTwin();   // T4P_DEBUG_SAVEMEM_TWIN

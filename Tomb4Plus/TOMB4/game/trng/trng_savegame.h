#pragma once
#include <vector>
#include <cstdint>

#include <cstdint>
#include <cstdio>

bool NGIsNGSavegame();

// `for_hub` builds the block for the NG HUB (see below) rather than for a
// savegame file: it leaves out the two chunks that make no sense there - the
// CUST_INNER_SCREENSHOT picture (0x8460, up to 900 KB of "what the screen
// looked like when you pressed save") and the hub chunk itself (0x8461).
void NGWriteNGSavegameInfo(bool for_hub = false);
// The block of a game WITHOUT TRNG: only the port's own chunks, and no block at
// all when there is none to write (log 925).
void NGWritePrivateSavegameInfo();
void NGSnapshotRoomMeshes();
void NGWriteNGSavegameBuffer(FILE* file);

void NGReadNGSavegameInfo();
bool NGSavegameBlockIsOriginalEngines();
bool NGSavegameBlockIsOldPortForm();       // log 1293
// A chunk's length in words from its size word, healing the damage / cold bars of
// logs 912-1097, which said 7 for their 6 words (log 1098). For every size-stepping walker.
uint32_t NGChunkWords(uint16_t type, uint32_t words);
void NGReadNGSavegameBuffer(FILE *file);

// Settings= SET_BLIND_SAVEGAMES (0x0002, log 953). TRNG writes the first 15660
// bytes of the classic area (the 457-byte struct head and the start of the
// level buffer) in a scrambled order - 174 blocks of 90 bytes, each permuted by
// one fixed table - and on load undoes it whenever the SCRIPT has the flag.
// NGSavegameWritesBlind: this game's saves are written so (a TRNG script with
// the bit). NGBlindSavegameOrder: to_file = TRNG's save order, else back.
// NGSavegameFileIsBlind: the file's own chunk 0x8024 (always TRNG's last) says
// it was written so - bit 0 of its flags word, which TRNG sets from the same bit.
bool NGSavegameWritesBlind();
void NGBlindSavegameOrder(uint8_t* classic, size_t size, bool to_file);
bool NGSavegameFileIsBlind(FILE* file, long file_size);

// TRNG's tamper copy, chunk 0x8014 (log 953): 68 inventory bytes of the classic
// struct (+0x112..+0x155, each plus its index) and the level byte, written into
// every TRNG save. On load TRNG compares it with the struct and, in a game with
// SET_BLIND_SAVEGAMES, corrupts a driver pointer when they differ - an edited
// save crashes. This port REFUSES such a save instead, with a message, at the
// port's decision: the save list marks it and both load panels and
// S_LoadGame turn it away. NGSavegameFileRefused: `file` is the save, `save` its
// classic struct as read (in order); true = this game refuses it.
struct LEGACY_SAVEGAME_INFO;
bool NGSavegameFileRefused(FILE* file, const LEGACY_SAVEGAME_INFO* save);
// The comparison alone (log 1291): how many of the copy's 69 bytes differ from `save`, or -1 when the
// file has no copy that can be trusted (no NG block, one that cannot be walked, no chunk 0x8014).
// `copy_offset`, when given, gets the place in the file of the copy's first byte (-1 with none):
// byte i of the copy is the classic struct's byte NG_TAMPER_COPY_FIRST + i, plus i.
int32_t NGSavegameTamperCopyDiffering(FILE* file, const LEGACY_SAVEGAME_INFO* save, long* copy_offset);
#define NG_TAMPER_COPY_FIRST 0x112
#define NG_TAMPER_COPY_BYTES 0x44
#define NG_TAMPER_LEVEL_BYTE 0x190
// A TRNG script with Settings= SET_BLIND_SAVEGAMES: the author protects the game's savegames.
bool NGSavegameProtectsItsSaves();
// The message a load panel shows for a refused save, two lines ('\n' between).
const char* NGSavegameRefusedText();
// ...and the same in one line, for the stock panel's title row.
const char* NGSavegameRefusedLine();

// ---------------------------------------------------------------------------
// The NG HUB - per-level TRNG state carried across a level transition.
//
// tomb4 keeps every visited level's classic state in `savegame.buffer`, indexed
// by `savegame.HubLevels[]`, so walking out of a level and back in restores its
// items, flipmaps and the rest. NOTHING carried the TRNG layer's state the same
// way: `NGLevelSetup()` resets all of it on every level load and only a savegame
// FILE ever put it back. Leaving Croft Manor - Downstairs and returning wiped
// Mists of Avalon's Research PDA - the four book pages flipeffect 219 had added
// to diary 2 - and with it every other NG per-level state we save (organizer
// phases, moved statics, the keypad value, in-flight item movement...).
//
// The real engine does carry it. Tomb_NextGeneration.dll serialises its NG data
// into a 10-slot per-level ring of {level, size, ptr} records (the writer at
// 0x100cda60 logs "Prepared HUB For Level = %d", 0x1016c8c8) and reads it back
// on re-entry ("Scanning NG HUB for Level %d" / "Found HUB Data Level NG for
// level = %d", 0x1016b170 / 0x1016b148). Its diary chunk is 0x8043; ours is
// 0x8442, and this is the mechanism that was missing around it.
//
// Since log 1011 the hub is TRNG's own (Paolone's source, SalvataggioHubNg /
// FormattaHeaderSavegame / chunk 0x8035; the split read again in the 1.3.0.7
// DLL that Ashes Beyond Time and Goddess of Time ship). Leaving a level stores
// TWO blocks, each a sequence of chunks closed by two zero words:
//  * the LEVEL block of the level left, in a 10-slot ring (TotHub, LastIndex):
//    everything but what follows the player - and the port's own per-level
//    chunks, which TRNG's reader steps over;
//  * ONE "Lara" block, what follows the player: the FMV flags (0x8004), Lara's
//    five progressive records (types 3, 4, 5, 15, 16), the global variables
//    (0x8038), the diary (0x8043; the port's 0x8442 until 1011), Lara's variable data (0x8036) and the
//    port's invulnerability (0x8436) and weapons-off (0x8441) chunks.
// Entering a level other than from a savegame or a new game applies the Lara
// block, then the level's own block if the hub has it, then merges Lara's
// variable data (UnisciDatiVariabili). A Reset-Hub level change and a new game
// empty both (InizializzaHubNG). A savegame file carries the hub as chunk
// 0x8035 in TRNG's layout, so it crosses between the engines both ways; the
// port's private chunk 0x8461 (logs 559-1010) is still read.
//
// Until 1011 the port kept ONE full block per level, global variables
// included: returning to a level put back ITS old copy of them (measured: a
// Global Alfa set to 22 elsewhere read 11 again). An entry also stays in the
// ring after its level is entered again, as in TRNG; leaving it overwrites it.
// ---------------------------------------------------------------------------

#define MAX_NG_HUB_LEVELS 10

// Serialise the live NG state of `level` into its hub slot, and the player's
// state into the Lara block. Called from sgSaveLevel(), i.e. when the player
// walks out of a level (not at a Reset-Hub level change, which empties the hub).
void NGHubStoreLevel(int32_t level);
// GT_NO_ACTION_ON_ITEM (log 1199): does any record of TRNG's list of running effects, as a
// file save would hold it, name this item number?
bool NGTrngRecordNamesItem(int16_t item_index);

// Entering `level` by a level change (sgRestoreLevel, both branches; never a
// savegame load or a new game): apply the Lara block if there is one, then
// `level`'s own block when `with_level_block` and the hub has it, then merge
// Lara's variable data. Called after RestoreLevelData/RestoreLaraData and after
// NGLevelSetup() has done its resets. Returns true if a LEVEL block was applied.
bool NGHubRestoreLevel(int32_t level, bool with_level_block);
// Chunk 0x801E, the organizers, once every chunk is read (log 1051).
void NGOrganizersAfterLoad();

// Drop every stored block, the Lara block included. Called from
// sgInitialiseHub(), which is what a Reset-Hub gameflow command and a new game
// go through.
void NGHubReset();
void NGHubPrintState();   // CONVERT= (log 1292)
bool NGHubCopyBlock(int32_t level, std::vector<uint8_t>* out);
bool NGHubReplaceBlock(int32_t level, const uint8_t* data, uint32_t size);

// Forget one level's stored NG block - called when the classic hub table drops
// that level, so the two halves of a level's state leave together.
void NGHubForgetLevel(int32_t level);

// Savegame persistence: TRNG's chunk 0x8035, written into every TRNG savegame
// (empty, it is 23 zero words, as every Windows save holds).
uint32_t NGHubWriteChunk(uint32_t position);

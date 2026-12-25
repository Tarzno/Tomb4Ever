#pragma once

#include <stdint.h>
#include <vector>

// Plugin_ClassicInventory's own data in TRNG's savegame (chunk 0x8046, log 1103).
//
// TRNG gives every plugin of the game folder a chunk 0x8046: the plugin's NUMBER (TRNG's,
// from the DLL files' dates - NGTrngPluginNumber), then what the plugin's CB_SAVING_GAME
// wrote - tokens {size words, tag, data}: LOCAL data (tag 2), progressive actions (tag 1),
// GLOBAL data (tag 3), two zero words. A savegame gets LOCAL + GLOBAL, a hub's level block
// LOCAL only, the hub's Lara block GLOBAL only (FormattaHeaderSavegame). ClassicInventory's
// LOCAL / GLOBAL tokens are its StrSavegameLocalData / StrSavegameGlobalData, copied whole -
// two layouts among the five builds the games ship, read from each DLL (its cbSaveMyData's
// two AddNGToken sizes):
//   2019 builds (TRBiohazard, Shadow of Darkness, the Monastery): LOCAL 24 bytes = ring,
//     selected item, item used last, three spare ints; GLOBAL 2560 = item_qty[256] (int),
//     map_marker_active[256] (byte), a spare copy of both.
//   2020 and later (ABC, Kitten, Louvre, Cleopatra, Monkey King, Beyond the Basics): LOCAL
//     112 = the same three ints, Statistics (11 x u32), a spare copy of both; GLOBAL 2648 =
//     item_qty[256], map_marker_active[256], Statistics, a spare copy of the three.
// An item is named by the plugin's id there (INV_ index - 120; -1 = none) and indexed by the
// INV_ index. Its statistics are kept by a per-frame system (NGCinvStatisticsFrame) that no
// shipped build displays.

// The chunk's words after its tag (the number, the tokens, the end words) for this game, or 0
// when the game ships no ClassicInventory DLL, the script disables it, or its build's layout
// is not one of the two above (the port's own chunks are written then).
int32_t NGCinvPluginDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global);
bool NGCinvPluginDataWritable();

// A chunk 0x8046's words after its tag. True when they are ClassicInventory's (by the sizes of
// its tokens - TRNG's numbers belong to the machine that wrote the save) and were applied.
bool NGReadCinvPluginData(const uint16_t *words, int32_t count, bool hub_block);

void NGCinvSaveDataLevelStart();       // every level load: the plugin's LOCAL statistics
void NGCinvSaveDataGlobalReset();      // title level / before a savegame restore: its GLOBAL ones
void NGCinvStatisticsFrame();          // the plugin's StatisticsSystem, once per game frame
void NGCinvCountSave();                // a savegame is being written: times_saved

// TRNG's number for a plugin DLL of the game folder (CaricaPlugins): every "PlugIn*.dll" the
// script does not disable (MPS_DISABLE), in the folder's alphabetical order, sorted by the
// file's last-write time (UTC, to the MINUTE) with an exchange sort that never moves the file
// listed last. 1-based; 0 when the file is not in the folder.
int32_t NGTrngPluginNumber(const char *dll_file_name);

// Shared by the plugins' chunk-0x8046 translators (log 1104).
struct NGPluginTokenRef {
	uint16_t tag;            // 1 progressive actions, 2 LOCAL, 3 GLOBAL
	const uint16_t *data;
	int32_t bytes;
};
// The tokens after the chunk's plugin number (words[0]); false when the sizes do not fit.
bool NGPluginParseTokens(const uint16_t *words, int32_t count, std::vector<NGPluginTokenRef> &out);
// AddNGToken, NO_ARRAY: size words (the long form past 0x7FFF), the tag, the data.
void NGPluginAppendToken(std::vector<uint16_t> &w, uint16_t tag, const std::vector<uint8_t> &data);
// The plugin DLL of the game folder, whole; and the size cbSaveMyData's AddNGToken pushes for a
// tag (`push <size>; push 10000h; push 2|3`), -1 when two sites disagree.
bool NGPluginReadDll(const char *dll_name, std::vector<uint8_t> &out);
// A byte pattern anywhere in the DLL; -1 matches any byte (an absolute address). Logs 1110, 1111.
bool NGPluginDllHas(const std::vector<uint8_t> &dll, const int16_t *pat, size_t n);
int32_t NGPluginTokenSizePush(const std::vector<uint8_t> &dll, uint8_t tag, int32_t *count);

#include "../../tomb4/pch.h"
#include "../../tomb4/save_convert.h"
#include "trng_cinv_savedata.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cctype>
#include <cmath>
#include <string>
#include <vector>
#include <filesystem>
#include <sys/stat.h>
#include "../../specific/platform.h"   // working_dir_path
#include "../../specific/file.h"       // T4PFileOpen
#include "../gameflow.h"               // gfCurrentLevel, GameTimer
#include "../lara.h"                   // lara_item
#include "../control.h"                // GlobalCounter
#include "../savegame.h"               // savegame
#include "../newinv.h"                 // INV_ indices, NUM_INVOBJ
#include "trng.h"                      // NGLog
#include "trng_script_parser.h"        // ng_script_is_trng, ng_plugins
#include "trng_classic_inventory.h"

// Log 1103. What is here, and the reading of each piece, is in the header; the format is
// docs/trng_savegame_format.md, "0x8046".

// ---------------------------------------------------------------------------
// TRNG's plugin numbers (CaricaPlugins, plugin.cpp; confirmed in the 1.3.0.7 DLL of Beyond the
// Basics: the sort at 0x100343d0 runs j up to TotFiles-1, its date test 0x100335a7 compares
// year, month, day, hour and minute and never the seconds; GetDataDelFileSys 0x10119770 takes
// the last-write FILETIME through FileTimeToSystemTime, i.e. UTC).
// ---------------------------------------------------------------------------

static bool ng_ieq(const std::string &a, const char *b) {
	const size_t n = strlen(b);
	if (a.size() != n)
		return false;
	for (size_t i = 0; i < n; i++) {
		if (toupper((unsigned char)a[i]) != toupper((unsigned char)b[i]))
			return false;
	}
	return true;
}

static std::string ng_upper(const std::string &s) {
	std::string u = s;
	for (char &c : u)
		c = (char)toupper((unsigned char)c);
	return u;
}

// Is this DLL (a file name without its folder) a plugin the script switches off with MPS_DISABLE?
static bool ng_plugin_disabled_by_script(const std::string &file_name) {
	const std::string stem = file_name.substr(0, file_name.size() - 4);   // less ".dll"
	for (int32_t i = 0; i < MAX_NG_PLUGINS; i++) {
		if (!ng_plugins[i].is_enabled || !ng_plugins[i].disabled_by_script)
			continue;
		const char *name = NGGetPluginString(i);
		if (name && ng_ieq(stem, name))
			return true;
	}
	return false;
}

int32_t NGTrngPluginNumber(const char *dll_file_name) {
	static std::vector<std::string> order;
	static bool built = false;
	if (!built) {
		built = true;
		struct Entry { std::string name; int64_t minute; };
		std::vector<Entry> files;
		std::error_code ec;
		for (const auto &de : std::filesystem::directory_iterator(working_dir_path, ec)) {
			if (!de.is_regular_file(ec))
				continue;
			const std::string name = de.path().filename().string();
			const std::string up = ng_upper(name);
			if (up.size() < 10 || up.compare(0, 6, "PLUGIN") != 0 || up.compare(up.size() - 4, 4, ".DLL") != 0)
				continue;
			if (ng_plugin_disabled_by_script(name))
				continue;
			const std::string full = working_dir_path + name;
#ifdef _WIN32
			struct _stat64 st;
			const int64_t mtime = (_stat64(full.c_str(), &st) == 0) ? (int64_t)st.st_mtime : 0;
#else
			struct stat st;
			const int64_t mtime = (stat(full.c_str(), &st) == 0) ? (int64_t)st.st_mtime : 0;
#endif
			files.push_back({name, mtime >= 0 ? mtime / 60 : (mtime - 59) / 60});
		}
		// The folder's listing order on NTFS: by name, upper-cased.
		std::sort(files.begin(), files.end(), [](const Entry &a, const Entry &b) { return ng_upper(a.name) < ng_upper(b.name); });
		const size_t n = files.size();
		for (size_t i = 0; i < n; i++) {
			for (size_t j = i + 1; j + 1 < n; j++) {   // TRNG's bound: j < TotFiles-1
				if (files[i].minute > files[j].minute)
					std::swap(files[i], files[j]);
			}
		}
		for (const Entry &e : files)
			order.push_back(e.name);
		if (T4P_GETENV("T4P_DEBUG_CINV_SAVEDATA")) {
			for (size_t i = 0; i < order.size(); i++)
				fprintf(stderr, "CINV_SAVEDATA: TRNG plugin %d = %s\n", (int32_t)i + 1, order[i].c_str());
			fflush(stderr);
		}
	}
	for (size_t i = 0; i < order.size(); i++) {
		if (ng_ieq(order[i], dll_file_name))
			return (int32_t)i + 1;
	}
	return 0;
}

// ---------------------------------------------------------------------------
// The build's layout, read from the DLL: cbSaveMyData's AddNGToken(NGTAG_LOCAL_DATA / _GLOBAL_DATA,
// NO_ARRAY, sizeof(...), ...) is `push <size>; push 10000h; push 2|3` in every shipped build
// (2019-06 0x18 / 0xA00, 2019-08 the same, 2020-10 / 2022-07 / 2024-01 0x70 / 0xA58).
// ---------------------------------------------------------------------------

enum NGCinvLayout { CINV_LAYOUT_UNREAD, CINV_LAYOUT_NONE, CINV_LAYOUT_2019, CINV_LAYOUT_2020 };

static const char *const CINV_DLL = "Plugin_ClassicInventory.dll";
static NGCinvLayout cinv_layout = CINV_LAYOUT_UNREAD;
static int32_t cinv_local_size = 0, cinv_global_size = 0;
static bool cinv_kills_writeback = false;   // the 2020-10 build's "keep kills between levels"

int32_t NGPluginTokenSizePush(const std::vector<uint8_t> &dll, uint8_t tag, int32_t *count) {
	static const uint8_t pat[] = {0x68, 0x00, 0x00, 0x01, 0x00, 0x6A};
	int32_t size = -1;
	*count = 0;
	for (size_t i = 5; i + sizeof(pat) + 1 <= dll.size(); i++) {
		if (memcmp(&dll[i], pat, sizeof(pat)) != 0 || dll[i + sizeof(pat)] != tag)
			continue;
		int32_t s = -1;
		if (dll[i - 2] == 0x6A)
			s = dll[i - 1];
		else if (dll[i - 5] == 0x68)
			s = (int32_t)(dll[i - 4] | (dll[i - 3] << 8) | (dll[i - 2] << 16) | ((uint32_t)dll[i - 1] << 24));
		if (s < 0)
			continue;
		if (*count && s != size)
			return -1;   // two different sizes: not a layout to trust
		size = s;
		(*count)++;
	}
	return size;
}

bool NGPluginReadDll(const char *dll_name, std::vector<uint8_t> &dll) {
	dll.clear();
	FILE *f = T4PFileOpen(dll_name);
	if (!f)
		return false;
	fseek(f, 0, SEEK_END);
	const long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	dll.resize(n > 0 ? (size_t)n : 0);
	const size_t got = dll.empty() ? 0 : fread(dll.data(), 1, dll.size(), f);
	fclose(f);
	dll.resize(got);
	return got > 0;
}

bool NGPluginDllHas(const std::vector<uint8_t> &dll, const int16_t *pat, size_t n) {
	for (size_t i = 0; i + n <= dll.size(); i++) {
		size_t k = 0;
		while (k < n && (pat[k] < 0 || dll[i + k] == (uint8_t)pat[k])) {
			k++;
		}
		if (k == n) {
			return true;
		}
	}
	return false;
}

static NGCinvLayout ng_cinv_layout() {
	if (cinv_layout != CINV_LAYOUT_UNREAD)
		return cinv_layout;
	cinv_layout = CINV_LAYOUT_NONE;
	if (!ng_script_is_trng || NGTrngPluginNumber(CINV_DLL) <= 0)
		return cinv_layout;
	std::vector<uint8_t> dll;
	if (!NGPluginReadDll(CINV_DLL, dll))
		return cinv_layout;
	int32_t nl = 0, ng = 0;
	cinv_local_size = NGPluginTokenSizePush(dll, 2, &nl);
	cinv_global_size = NGPluginTokenSizePush(dll, 3, &ng);
	if (cinv_local_size == 24 && cinv_global_size == 2560)
		cinv_layout = CINV_LAYOUT_2019;
	else if (cinv_local_size == 112 && cinv_global_size == 2648)
		cinv_layout = CINV_LAYOUT_2020;
	// `mov eax, 7F7756h; cmp dword [eax], 0` (then `pop ebx; jne`) - the kill counter put back
	// (special.cpp); the later builds only read it (`mov eax, [7F7756h]`).
	static const uint8_t kills[] = {0xB8, 0x56, 0x77, 0x7F, 0x00, 0x83, 0x38, 0x00};
	for (size_t i = 0; i + sizeof(kills) <= dll.size() && cinv_layout == CINV_LAYOUT_2020; i++) {
		if (memcmp(&dll[i], kills, sizeof(kills)) == 0) {
			cinv_kills_writeback = true;
			break;
		}
	}
	if (cinv_layout == CINV_LAYOUT_NONE) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
		      "ClassicInventory: this build's savegame data (LOCAL %d bytes, GLOBAL %d bytes) is in no layout the port "
		      "knows - its chunk 0x8046 is neither written nor read; the port's own chunks carry the state", cinv_local_size,
		      cinv_global_size);
	} else {
		NGLog(NG_LOG_TYPE_PRINT, "ClassicInventory: savegame data in TRNG's chunk 0x8046 as plugin %d, the %s layout (LOCAL %d, "
		      "GLOBAL %d bytes)%s", NGTrngPluginNumber(CINV_DLL), cinv_layout == CINV_LAYOUT_2019 ? "2019" : "2020",
		      cinv_local_size, cinv_global_size, cinv_kills_writeback ? "; keeps the kill count between levels" : "");
	}
	return cinv_layout;
}

bool NGCinvPluginDataWritable() {
	return ng_cinv_layout() == CINV_LAYOUT_2019 || ng_cinv_layout() == CINV_LAYOUT_2020;
}

// ---------------------------------------------------------------------------
// The state the port keeps of the two blocks beyond what the ring itself holds.
// ---------------------------------------------------------------------------

enum { ST_TIME, ST_DIST, ST_AMMO, ST_HITS, ST_KILLS, ST_PICKUPS, ST_HP_USED, ST_HP_LOST, ST_FLARES, ST_SAVES, ST_SECRETS, ST_COUNT };
static uint32_t cinv_stats_local[ST_COUNT];
static uint32_t cinv_stats_global[ST_COUNT];
// item_qty[] as the last save read had it: the entries the port has no item for (a plugin-made
// item past NEW16) go back out as they came in.
static int32_t cinv_qty_carried[256];

void NGCinvSaveDataLevelStart() {
	memset(cinv_stats_local, 0, sizeof(cinv_stats_local));
}

void NGCinvSaveDataGlobalReset() {
	memset(cinv_stats_global, 0, sizeof(cinv_stats_global));
	memset(cinv_qty_carried, 0, sizeof(cinv_qty_carried));
}

void NGCinvCountSave() {
	if (ng_cinv_layout() != CINV_LAYOUT_2020)
		return;
	// A conversion (CONVERT=, log 1292) is no save of the player's: the count stays what the file held. Found by
	// converting twice - the second result held one save more.
	if (T4PConvertRuns())
		return;
	cinv_stats_global[ST_SAVES]++;
	cinv_stats_local[ST_SAVES]++;
}

// StatisticsSystem::update (special.cpp; the 2020-10 build 0x1004c140, 2022-07 0x1004c200,
// 2024-01 0x1004c2f0): each counter follows a value of the exe's, the local one by the same
// difference. The kill counter is read as a DWORD at 0x7F7756 - Level.Kills with
// Level.Secrets / HealthUsed above it, TRNG's 16-bit secrets mask (log 810). Only the 2020-10
// build puts it back when the exe has cleared it ("keep kills between levels"); the port puts
// back the count and not the mask, which it clears per level as stock (log 810's decision).
void NGCinvStatisticsFrame() {
	if (ng_cinv_layout() != CINV_LAYOUT_2020 || gfCurrentLevel == 0 || !lara_item || !NGCinvActive())
		return;
	auto follow = [](int32_t k, uint32_t value) {
		const uint32_t diff = value - cinv_stats_global[k];
		cinv_stats_global[k] += diff;
		cinv_stats_local[k] += diff;
	};
	follow(ST_TIME, GameTimer / 30);
	follow(ST_DIST, savegame.Game.Distance / 419);
	follow(ST_AMMO, savegame.Game.AmmoUsed);
	follow(ST_HITS, savegame.Game.AmmoHits);
	// T4P_DEBUG_CINV_KILLS="<GlobalCounter>:<n>": Level.Kills = n at that frame (a test of the write-back
	// without an enemy to kill).
	if (const char *dbg = T4P_GETENV("T4P_DEBUG_CINV_KILLS")) {
		int32_t at = -1, n = 0;
		if (sscanf(dbg, "%d:%d", &at, &n) == 2 && (int32_t)GlobalCounter == at)
			savegame.Level.Kills = (uint16_t)n;
	}
	uint32_t kills = (uint32_t)savegame.Level.Kills | ((uint32_t)savegame.Level.Secrets << 16) |
	                 ((uint32_t)savegame.Level.HealthUsed << 24);
	if (cinv_kills_writeback && kills == 0 && cinv_stats_global[ST_KILLS] != 0) {
		savegame.Level.Kills = (uint16_t)(cinv_stats_global[ST_KILLS] & 0xffff);
		kills = savegame.Level.Kills;
		if (T4P_GETENV("T4P_DEBUG_CINV_SAVEDATA")) {
			fprintf(stderr, "CINV_SAVEDATA: level %d - the kill count put back: %u (the plugin's %u)\n", (int32_t)gfCurrentLevel,
			        (uint32_t)savegame.Level.Kills, cinv_stats_global[ST_KILLS]);
			fflush(stderr);
		}
	}
	follow(ST_KILLS, kills);
	follow(ST_HP_USED, savegame.Game.HealthUsed);
	// Health lost: the system's own `health_before`, made once per run of the program.
	static int32_t health_before = 0;
	const int32_t health = lara_item->hit_points > 0 ? lara_item->hit_points : 0;
	const int32_t hdiff = health - health_before;
	health_before = health;
	if (hdiff < 0) {
		cinv_stats_global[ST_HP_LOST] += (uint32_t)-hdiff;
		cinv_stats_local[ST_HP_LOST] += (uint32_t)-hdiff;
	}
	follow(ST_SECRETS, savegame.Game.Secrets);
}

// ---------------------------------------------------------------------------
// Writing: the chunk's words after its tag.
// ---------------------------------------------------------------------------

static int16_t ng_cinv_item_id(int32_t inv_index) {
	return (int16_t)(inv_index >= 0 && inv_index < NUM_INVOBJ ? inv_index - 120 : -1);
}

static void ng_put32(std::vector<uint8_t> &b, size_t at, uint32_t v) {
	b[at] = (uint8_t)v;
	b[at + 1] = (uint8_t)(v >> 8);
	b[at + 2] = (uint8_t)(v >> 16);
	b[at + 3] = (uint8_t)(v >> 24);
}

static void ng_cinv_local_block(std::vector<uint8_t> &b) {
	b.assign((size_t)cinv_local_size, 0);
	ng_put32(b, 0, (uint32_t)(int32_t)NGCinvSelectedRing());
	ng_put32(b, 4, (uint32_t)(int32_t)ng_cinv_item_id(NGCinvGetSelectedInvItem()));
	ng_put32(b, 8, (uint32_t)(int32_t)ng_cinv_item_id(NGCinvGetUsedInvItem()));
	if (ng_cinv_layout() == CINV_LAYOUT_2020) {
		for (int32_t k = 0; k < ST_COUNT; k++)
			ng_put32(b, 12 + 4 * k, cinv_stats_local[k]);
	}
	// The spare copy stays 0: cbInitLoadNewLevel clears the whole block and nothing writes it.
}

static void ng_cinv_global_block(std::vector<uint8_t> &b) {
	b.assign((size_t)cinv_global_size, 0);
	int32_t qty[256];
	memcpy(qty, cinv_qty_carried, sizeof(qty));
	int32_t three[3];
	NGCinvGetPrivateQtys(three);
	qty[INV_COMPASS_ITEM] = three[0];
	qty[INV_MEMCARD_LOAD_ITEM] = three[1];
	qty[INV_MEMCARD_SAVE_ITEM] = three[2];
	int32_t made[NG_CINV_NEW_ITEM_COUNT];
	NGCinvGetNewItemQtys(made);
	for (int32_t i = 0; i < NG_CINV_NEW_ITEM_COUNT; i++)
		qty[NG_CINV_NEW_ITEM_FIRST_INDEX + i] = made[i];
	for (int32_t i = 0; i < 256; i++)
		ng_put32(b, 4 * i, (uint32_t)qty[i]);
	for (int32_t i = 0; i < 256; i++) {
		const int32_t m = NGCinvMapMarkerSaved(i);
		b[1024 + i] = (uint8_t)(m > 0 ? m : 0);
	}
	if (ng_cinv_layout() == CINV_LAYOUT_2020) {
		for (int32_t k = 0; k < ST_COUNT; k++)
			ng_put32(b, 1280 + 4 * k, cinv_stats_global[k]);
	}
}

void NGPluginAppendToken(std::vector<uint16_t> &w, uint16_t tag, const std::vector<uint8_t> &data) {
	// AddNGToken, NO_ARRAY: words = 2 + bytes / 2 (the blocks are even), the long form past 0x7FFF.
	const uint32_t words = 2 + (uint32_t)data.size() / 2;
	if (words > 0x7fff) {
		w.push_back((uint16_t)(0x8000 | ((words + 1) >> 16)));
		w.push_back((uint16_t)((words + 1) & 0xffff));
	} else {
		w.push_back((uint16_t)words);
	}
	w.push_back(tag);
	for (size_t i = 0; i + 1 < data.size(); i += 2)
		w.push_back((uint16_t)(data[i] | (data[i + 1] << 8)));
}

int32_t NGCinvPluginDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global) {
	if (!NGCinvPluginDataWritable())
		return 0;
	std::vector<uint16_t> w;
	std::vector<uint8_t> block;
	w.push_back((uint16_t)NGTrngPluginNumber(CINV_DLL));
	if (with_local) {
		ng_cinv_local_block(block);
		NGPluginAppendToken(w, 2, block);
		// The progressive actions (tag 1, an array: the count, then 32 bytes each) - the
		// plugin's two, health and air spread over time (log 1259).
		const std::vector<NGCinvSlowChange> &slow = NGCinvSlowChanges();
		w.push_back((uint16_t)(3 + 16 * slow.size()));
		w.push_back(1);
		w.push_back((uint16_t)slow.size());
		for (const NGCinvSlowChange &c : slow) {
			uint16_t r[16] = {c.type, 0, c.frames, 0};   // ActionType, ItemIndex, Arg1, Arg2, then VetArgFloat[6]
			memcpy(&r[4], &c.per_frame, sizeof(float));
			memcpy(&r[6], &c.rest, sizeof(float));
			w.insert(w.end(), r, r + 16);
		}
	}
	if (with_global) {
		ng_cinv_global_block(block);
		NGPluginAppendToken(w, 3, block);
	}
	w.push_back(0);
	w.push_back(0);
	if ((int32_t)w.size() > max_words)
		return 0;
	memcpy(out, w.data(), w.size() * sizeof(uint16_t));
	if (T4P_GETENV("T4P_DEBUG_CINV_SAVEDATA")) {
		fprintf(stderr, "CINV_SAVEDATA: write plugin %u%s%s, %d words; ring %d selected %d used %d; stats time %u dist %u kills %u saves %u\n",
		        (uint32_t)w[0], with_local ? " LOCAL" : "", with_global ? " GLOBAL" : "", (int32_t)w.size(),
		        NGCinvSelectedRing(), NGCinvGetSelectedInvItem(), NGCinvGetUsedInvItem(), cinv_stats_global[ST_TIME],
		        cinv_stats_global[ST_DIST], cinv_stats_global[ST_KILLS], cinv_stats_global[ST_SAVES]);
		fflush(stderr);
	}
	return (int32_t)w.size();
}

// ---------------------------------------------------------------------------
// Reading (cbLoadMyData: each token copied whole over the block).
// ---------------------------------------------------------------------------

static uint32_t ng_get32(const uint8_t *p) {
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

bool NGPluginParseTokens(const uint16_t *words, int32_t count, std::vector<NGPluginTokenRef> &toks) {
	toks.clear();
	int32_t i = 1;   // past the plugin's number
	while (i < count) {   // ParseNgField
		int32_t n, extra;
		if (words[i] & 0x8000) {
			if (i + 1 >= count)
				return false;
			n = (int32_t)(((uint32_t)(words[i] & 0x7fff) << 16) | words[i + 1]);
			extra = 3;
		} else {
			n = words[i];
			extra = 2;
		}
		if (n == 0)
			break;
		if (n < extra || i + n > count)
			return false;
		toks.push_back({words[i + extra - 1], &words[i + extra], (n - extra) * 2});
		i += n;
	}
	return true;
}

bool NGReadCinvPluginData(const uint16_t *words, int32_t count, bool hub_block) {
	if (!NGCinvPluginDataWritable() || count < 1)
		return false;
	std::vector<NGPluginTokenRef> toks;
	if (!NGPluginParseTokens(words, count, toks))
		return false;
	bool ours = false;
	for (const NGPluginTokenRef &t : toks) {
		if (t.tag == 2 && t.bytes != cinv_local_size)
			return false;
		if (t.tag == 3 && t.bytes != cinv_global_size)
			return false;
		if (t.tag == 2 || t.tag == 3)
			ours = true;
	}
	if (!ours)
		return false;

	const int32_t here = NGTrngPluginNumber(CINV_DLL);
	for (const NGPluginTokenRef &t : toks) {
		const uint8_t *p = (const uint8_t *)t.data;
		if (t.tag == 2) {
			const int32_t ring = (int32_t)ng_get32(p);
			const int32_t sel = (int32_t)ng_get32(p + 4);
			const int32_t used = (int32_t)ng_get32(p + 8);
			// cbInitLoadNewLevel's ring is INVENTORY; a 0 here is a block cleared and never set.
			NGCinvSetSelectedRing(ring >= NG_CINV_RING_OPTIONS && ring <= NG_CINV_RING_MISC5 ? ring : NG_CINV_RING_INVENTORY);
			if (sel >= -120 && sel < NUM_INVOBJ - 120 && sel != -1)
				NGCinvSetSelectedInvItem((int16_t)(sel + 120));
			NGCinvSetUsedInvItem((int16_t)(used >= -120 && used < NUM_INVOBJ - 120 && used != -1 ? used + 120 : -1));
			if (ng_cinv_layout() == CINV_LAYOUT_2020) {
				for (int32_t k = 0; k < ST_COUNT; k++)
					cinv_stats_local[k] = ng_get32(p + 12 + 4 * k);
			}
		} else if (t.tag == 3) {
			for (int32_t k = 0; k < 256; k++)
				cinv_qty_carried[k] = (int32_t)ng_get32(p + 4 * k);
			const int32_t three[3] = {cinv_qty_carried[INV_COMPASS_ITEM], cinv_qty_carried[INV_MEMCARD_LOAD_ITEM],
			                          cinv_qty_carried[INV_MEMCARD_SAVE_ITEM]};
			NGCinvRestorePrivateQtys(three);
			int32_t made[NG_CINV_NEW_ITEM_COUNT];
			for (int32_t k = 0; k < NG_CINV_NEW_ITEM_COUNT; k++)
				made[k] = cinv_qty_carried[NG_CINV_NEW_ITEM_FIRST_INDEX + k];
			NGCinvRestoreNewItemQtys(made);
			int16_t pairs[2 * 256];
			int32_t np = 0;
			for (int32_t k = 0; k < 256; k++) {
				if (p[1024 + k]) {
					pairs[2 * np] = (int16_t)k;
					pairs[2 * np + 1] = (int16_t)p[1024 + k];
					np++;
				}
			}
			NGCinvRestoreMapMarkers(pairs, np);
			if (ng_cinv_layout() == CINV_LAYOUT_2020) {
				for (int32_t k = 0; k < ST_COUNT; k++)
					cinv_stats_global[k] = ng_get32(p + 1280 + 4 * k);
			}
		} else if (t.tag == 1) {
			std::vector<NGCinvSlowChange> slow;
			const int32_t held = t.bytes >= 2 ? (t.bytes - 2) / 32 : 0;
			const int32_t n = t.bytes >= 2 && (int32_t)t.data[0] < held ? (int32_t)t.data[0] : held;
			for (int32_t k = 0; k < n && k < 100; k++) {   // MAX_MYPROGR_ACTIONS
				const uint16_t *r = t.data + 1 + 16 * k;
				NGCinvSlowChange c = {r[0], r[2], 0.0f, 0.0f};
				memcpy(&c.per_frame, &r[4], sizeof(float));
				memcpy(&c.rest, &r[6], sizeof(float));
				if ((c.type == NG_CINV_SLOW_HEALTH || c.type == NG_CINV_SLOW_AIR) && fabsf(c.per_frame) <= 32767.0f && fabsf(c.rest) < 1.0f)
					slow.push_back(c);
			}
			NGCinvRestoreSlowChanges(slow);
		}
	}
	if (words[0] != here || T4P_GETENV("T4P_DEBUG_CINV_SAVEDATA")) {
		NGLog(NG_LOG_TYPE_PRINT, "ClassicInventory: its data read from chunk 0x8046%s, plugin %u in the save (%d here)",
		      hub_block ? " of a hub block" : "", (uint32_t)words[0], here);
	}
	if (T4P_GETENV("T4P_DEBUG_CINV_SAVEDATA")) {
		fprintf(stderr, "CINV_SAVEDATA: read plugin %u%s; ring %d selected %d used %d; qty compass %d load %d save %d new1 %d; "
		        "stats time %u dist %u ammo %u hits %u kills %u pickups %u saves %u\n",
		        (uint32_t)words[0], hub_block ? " (hub block)" : "", NGCinvSelectedRing(), NGCinvGetSelectedInvItem(),
		        NGCinvGetUsedInvItem(), cinv_qty_carried[INV_COMPASS_ITEM], cinv_qty_carried[INV_MEMCARD_LOAD_ITEM],
		        cinv_qty_carried[INV_MEMCARD_SAVE_ITEM], cinv_qty_carried[NG_CINV_NEW_ITEM_FIRST_INDEX],
		        cinv_stats_global[ST_TIME], cinv_stats_global[ST_DIST], cinv_stats_global[ST_AMMO], cinv_stats_global[ST_HITS],
		        cinv_stats_global[ST_KILLS], cinv_stats_global[ST_PICKUPS], cinv_stats_global[ST_SAVES]);
		fflush(stderr);
	}
	return true;
}

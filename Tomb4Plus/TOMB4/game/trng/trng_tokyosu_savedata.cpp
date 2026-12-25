#include "../../tomb4/pch.h"
#include "trng_tokyosu_savedata.h"
#include <cstdio>
#include <cstring>
#include <vector>
#include "trng.h"                      // NGLog
#include "trng_script_parser.h"        // ng_script_is_trng
#include "trng_cinv_savedata.h"        // NGTrngPluginNumber, the token helpers
#include "trng_tokyosu.h"

// Log 1107. The layout is in the header and in docs/trng_savegame_format.md ("0x8046").

static const char *const TSU_DLL = "Plugin_TokyoSU.dll";
static const int32_t TSU_LOCAL_SHORT = 0x12;   // the 2019 build and ABC's
static const int32_t TSU_LOCAL_LONG = 0x16;    // Cleopatra's
static const int32_t TSU_GLOBAL_TOKEN = 2;     // one byte in a word

enum {
	L_MONKS_ATTACK = 0x00,   // dword
	L_CONST_FFFF = 0x08,     // word
	L_GAS_POISONED = 0x12,   // word, the long layout only
	L_GAS_DPOISONED = 0x14,
};

static int32_t tsu_local_size = -1;   // -1 unread, 0 no known layout, else 0x12 / 0x16

int32_t NGTsuPluginNumber() {
	return NGTrngPluginNumber(TSU_DLL);
}

static bool tsu_find(const std::vector<uint8_t> &dll, const uint8_t *pat, size_t n) {
	for (size_t i = 0; i + n <= dll.size(); i++) {
		if (memcmp(&dll[i], pat, n) == 0)
			return true;
	}
	return false;
}

static void tsu_put_va(uint8_t *at, uint32_t va) {
	at[0] = (uint8_t)va;
	at[1] = (uint8_t)(va >> 8);
	at[2] = (uint8_t)(va >> 16);
	at[3] = (uint8_t)(va >> 24);
}

// cbSaveMyData's `push <LOCAL>; push <size>; push 10000h; push 2` - the LOCAL block's address.
static uint32_t tsu_local_address(const std::vector<uint8_t> &dll, int32_t size) {
	static const uint8_t tail[] = {0x68, 0x00, 0x00, 0x01, 0x00, 0x6A, 0x02};
	for (size_t i = 7; i + sizeof(tail) <= dll.size(); i++) {
		if (memcmp(&dll[i], tail, sizeof(tail)) != 0 || dll[i - 7] != 0x68 || dll[i - 2] != 0x6A || dll[i - 1] != (uint8_t)size)
			continue;
		return (uint32_t)dll[i - 6] | ((uint32_t)dll[i - 5] << 8) | ((uint32_t)dll[i - 4] << 16) | ((uint32_t)dll[i - 3] << 24);
	}
	return 0;
}

// The build checks: the fields the port carries are where this build keeps them.
static bool tsu_layout_matches(const std::vector<uint8_t> &dll, int32_t size) {
	const uint32_t local = tsu_local_address(dll, size);
	if (!local)
		return false;
	uint8_t monks[10] = {0xC7, 0x05, 0, 0, 0, 0, 0x01, 0x00, 0x00, 0x00};   // mov dword [LOCAL], 1
	tsu_put_va(monks + 2, local + L_MONKS_ATTACK);
	uint8_t ffff[7] = {0x66, 0x89, 0x0D, 0, 0, 0, 0};                       // mov word [LOCAL+8], cx (cx = -1)
	tsu_put_va(ffff + 3, local + L_CONST_FFFF);
	// The GLOBAL token by hand: mov dword [eax+esi*2], 30003h; mov dl, [LOCAL-1]; mov [eax+esi*2+4], dl
	uint8_t global[17] = {0xC7, 0x04, 0x70, 0x03, 0x00, 0x03, 0x00, 0x8A, 0x15, 0, 0, 0, 0, 0x88, 0x54, 0x70, 0x04};
	tsu_put_va(global + 9, local - 1);
	if (!tsu_find(dll, monks, sizeof(monks)) || !tsu_find(dll, ffff, sizeof(ffff)) || !tsu_find(dll, global, sizeof(global)))
		return false;
	if (size == TSU_LOCAL_LONG) {
		uint8_t gas[6] = {0x66, 0xA3, 0, 0, 0, 0};   // mov word [LOCAL+0x12 / +0x14], ax (the gas's touch, 0x10017700)
		tsu_put_va(gas + 2, local + L_GAS_POISONED);
		if (!tsu_find(dll, gas, sizeof(gas)))
			return false;
		tsu_put_va(gas + 2, local + L_GAS_DPOISONED);
		if (!tsu_find(dll, gas, sizeof(gas)))
			return false;
	}
	return true;
}

bool NGTsuPluginDataWritable() {
	if (tsu_local_size >= 0)
		return tsu_local_size > 0;
	tsu_local_size = 0;
	if (!ng_script_is_trng || NGTsuPluginNumber() <= 0)
		return false;
	std::vector<uint8_t> dll;
	if (!NGPluginReadDll(TSU_DLL, dll))
		return false;
	int32_t nl = 0, ng = 0;
	const int32_t local = NGPluginTokenSizePush(dll, 2, &nl);
	const int32_t global = NGPluginTokenSizePush(dll, 3, &ng);   // none: the GLOBAL token is written by hand
	if ((local == TSU_LOCAL_SHORT || local == TSU_LOCAL_LONG) && nl == 1 && ng == 0 && tsu_layout_matches(dll, local)) {
		tsu_local_size = local;
		NGLog(NG_LOG_TYPE_PRINT, "TokyoSU: savegame data in TRNG's chunk 0x8046 as plugin %d (LOCAL %d bytes%s)",
		      NGTsuPluginNumber(), local, local == TSU_LOCAL_LONG ? ", with the gas poison" : "");
	} else {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
		      "TokyoSU: this build's savegame data (LOCAL %d bytes, %d GLOBAL token sites) is in no layout the port knows - "
		      "its chunk 0x8046 is neither written nor read; the port's own chunks carry the state", local, ng);
	}
	return tsu_local_size > 0;
}

static void put16(std::vector<uint8_t> &b, int32_t at, uint32_t v) {
	b[at] = (uint8_t)v;
	b[at + 1] = (uint8_t)(v >> 8);
}

static uint16_t get16(const uint8_t *p, int32_t at) {
	return (uint16_t)(p[at] | (p[at + 1] << 8));
}

// ---------------------------------------------------------------------------
// Writing
// ---------------------------------------------------------------------------

static void tsu_local_block(std::vector<uint8_t> &b) {
	b.assign(tsu_local_size, 0);
	b[L_MONKS_ATTACK] = NGTokyoSUGetMonksAttackLara() ? 1 : 0;   // a dword; the plugin writes 1
	put16(b, L_CONST_FFFF, 0xffff);
	if (tsu_local_size == TSU_LOCAL_LONG) {
		int16_t poisoned = 0, dpoisoned = 0;
		NGTokyoSUGetGasPoison(&poisoned, &dpoisoned);
		put16(b, L_GAS_POISONED, (uint16_t)poisoned);
		put16(b, L_GAS_DPOISONED, (uint16_t)dpoisoned);
	}
}

int32_t NGTsuPluginDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global) {
	if (!NGTsuPluginDataWritable())
		return 0;
	std::vector<uint16_t> w;
	std::vector<uint8_t> block;
	w.push_back((uint16_t)NGTsuPluginNumber());
	if (with_local) {
		tsu_local_block(block);
		NGPluginAppendToken(w, 2, block);
		w.push_back(3);   // the progressive actions: none (the plugin creates none)
		w.push_back(1);
		w.push_back(0);
	}
	if (with_global) {
		w.push_back(3);   // {3, 3, byte}: the plugin's GLOBAL byte, which it never sets
		w.push_back(3);
		w.push_back(0);
	}
	w.push_back(0);
	w.push_back(0);
	if ((int32_t)w.size() > max_words)
		return 0;
	memcpy(out, w.data(), w.size() * sizeof(uint16_t));
	if (T4P_GETENV("T4P_DEBUG_TSU_SAVEDATA")) {
		int16_t p = 0, dp = 0;
		NGTokyoSUGetGasPoison(&p, &dp);
		fprintf(stderr, "TSU_SAVEDATA: write plugin %u%s%s, %d words; monks attack Lara %d, gas poison copy %d/%d\n",
		        (uint32_t)w[0], with_local ? " LOCAL" : "", with_global ? " GLOBAL" : "", (int32_t)w.size(),
		        NGTokyoSUGetMonksAttackLara(), (int32_t)p, (int32_t)dp);
		fflush(stderr);
	}
	return (int32_t)w.size();
}

// ---------------------------------------------------------------------------
// Reading
// ---------------------------------------------------------------------------

// The bytes the plugin clears at a level load and never writes otherwise - they tell its LOCAL
// block from another plugin's of the same size (footprints' LOCAL block varies in size).
static bool tsu_constants_hold(const uint8_t *p) {
	if (get16(p, L_CONST_FFFF) != 0xffff)
		return false;
	for (int32_t i = 1; i < TSU_LOCAL_SHORT; i++) {
		if (i == L_CONST_FFFF || i == L_CONST_FFFF + 1)
			continue;
		if (p[i])
			return false;
	}
	return true;
}

bool NGReadTsuPluginData(const uint16_t *words, int32_t count, bool hub_block) {
	if (!NGTsuPluginDataWritable() || count < 1)
		return false;
	std::vector<NGPluginTokenRef> toks;
	if (!NGPluginParseTokens(words, count, toks))
		return false;
	const uint8_t *local = nullptr;
	bool global = false;
	uint32_t actions = 0;
	for (const NGPluginTokenRef &t : toks) {
		if (t.tag == 2) {
			if (t.bytes != tsu_local_size)
				return false;
			local = (const uint8_t *)t.data;
		} else if (t.tag == 3) {
			if (t.bytes != TSU_GLOBAL_TOKEN)
				return false;
			global = true;
		} else if (t.tag == 1 && t.bytes >= 2) {
			actions = t.data[0];
		}
	}
	if (!local && !global)
		return false;
	if (local && !tsu_constants_hold(local)) {
		NGLog(NG_LOG_TYPE_NOTE, "TokyoSU: a chunk 0x8046 with TokyoSU's token sizes but not its constant bytes (plugin %u in "
		      "the save) - not read as TokyoSU's", (uint32_t)words[0]);
		return false;
	}
	if (!local && words[0] != NGTsuPluginNumber())
		return false;   // a lone one-byte GLOBAL token is also footprints', ObjectHelper's, Video's ... form: ours only by number

	if (local) {
		// The plugin tests the dword against 0.
		const bool monks = get16(local, L_MONKS_ATTACK) || get16(local, L_MONKS_ATTACK + 2);
		NGTokyoSUSetMonksAttackLara(monks);
		if (tsu_local_size == TSU_LOCAL_LONG)
			NGTokyoSUSetGasPoison((int16_t)get16(local, L_GAS_POISONED), (int16_t)get16(local, L_GAS_DPOISONED));
	}
	if (actions) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
		      "TokyoSU: a save holds %u progressive action(s) of the plugin, which creates none - not read", actions);
	}
	const int32_t here = NGTsuPluginNumber();
	if (words[0] != here || T4P_GETENV("T4P_DEBUG_TSU_SAVEDATA")) {
		NGLog(NG_LOG_TYPE_PRINT, "TokyoSU: its data read from chunk 0x8046%s, plugin %u in the save (%d here)",
		      hub_block ? " of a hub block" : "", (uint32_t)words[0], here);
	}
	if (T4P_GETENV("T4P_DEBUG_TSU_SAVEDATA")) {
		int16_t p = 0, dp = 0;
		NGTokyoSUGetGasPoison(&p, &dp);
		fprintf(stderr, "TSU_SAVEDATA: read plugin %u%s:%s%s monks attack Lara %d, gas poison copy %d/%d\n", (uint32_t)words[0],
		        hub_block ? " (hub block)" : "", local ? " LOCAL" : "", global ? " GLOBAL" : "", NGTokyoSUGetMonksAttackLara(),
		        (int32_t)p, (int32_t)dp);
		fflush(stderr);
	}
	return true;
}

#include "../../tomb4/pch.h"
#include "trng_akyvmix03_savedata.h"
#include <cstdio>
#include <cstring>
#include <vector>
#include "trng.h"                      // NGLog
#include "trng_script_parser.h"        // ng_script_is_trng
#include "trng_cinv_savedata.h"        // NGTrngPluginNumber, the token helpers
#include "trng_akyvmix.h"
#include "trng_akyvmix03_tools.h"

// Log 1105. The layout is in the header and in docs/trng_savegame_format.md ("0x8046").

static const char *const AKY03_DLL = "Plugin_AkyVMix03.dll";
static const int32_t AKY03_LOCAL_SIZE = 0xe80;    // 3712
static const int32_t AKY03_GLOBAL_SIZE = 0x1a1;   // 417 - a token of 418 bytes
static const int32_t AKY03_GLOBAL_TOKEN = 0x1a2;

// GLOBAL (0x100203b8 +)
//   +0x197 .. 0x1a0: flipeffect 608's two byte[5] arrays (trng_akyvmix03_tools.cpp)

// LOCAL (0x10020559 +). [5] = one per bar set, [50] = one per sound slot.
enum {
	// 0x000 .. 0x062 flipeffects 593 and 602: trng_akyvmix03_tools.cpp
	L_SND_LAST = 0x063,       // byte
	L_SND_TARGET = 0x064,     // word[50]
	L_SND_SOURCE = 0x0c8,
	L_SND_VOLUME = 0x12c,
	L_SND_RADIUS = 0x190,     // byte[50]
	L_SND_RANDOM = 0x1c2,     // word[50]
	L_SND_PITCH = 0x226,
	L_SND_FLAGS = 0x28a,
	L_SND_APPLIED = 0x2ee,
	L_SND_ENABLED = 0x352,    // byte[50]
	L_BAR_ID = 0x384,         // word[5]: the set record's id (word 0)
	L_BAR_LAST = 0x38e,       // byte
	L_BAR_COUNT = 0x38f,      // byte
	L_BAR_W2 = 0x390,         // word[5] each: the bar / text / picture / - records, words 2..5
	L_BAR_W6 = 0x3b8,         // byte[5] each: words 6, 7, 8
	L_BAR_LOOK = 0x3c7,       // word[5] each: the bar record's words 1..21
	L_BAR_ON = 0x499,         // byte[5] each: on, bar aimed / list complete, bar code
	L_BAR_LOOK_AIMED = 0x49e,
	L_BAR_LOOK_LIST = 0x4a3,
	L_BAR_CODE = 0x4a8,
	L_BAR_SCRATCH1 = 0x4ad,   // the frame code's copies of the category-5 records, to 0x6b5
	L_BAR_TEXT = 0x6b5,       // word[5] each: the text record's words 1..11
	L_BAR_TEXT_AIMED = 0x723, // byte[5] each
	L_BAR_TEXT_LIST = 0x728,
	L_BAR_PICTURE = 0x72d,    // word[5] each: the picture record's words 1..11
	L_BAR_PICTURE_AIMED = 0x79b,
	L_BAR_PICTURE_LIST = 0x7a0,
	L_BAR_SCRATCH2 = 0x7a5,   // cbCycleBegin's candidates, the frame code's bar-id table, to 0x8fe
	L_BAR_W9 = 0x8fe,         // byte[5] each: the set record's words 9..12
	L_BAR_LOOK22 = 0x912,     // word[5]
	L_BAR_TEXT12 = 0x91c,     // word[5]
	L_BAR_SCRATCH3 = 0x926,   // the frame code's copies, to 0xb06
	L_BAR_SOUND = 0xb06,      // word[5] each: the sound, heard playing, asked about
	L_BAR_SOUND_PLAYING = 0xb10,
	L_BAR_SOUND_ARMED = 0xb1a,
	L_BAR_AIMED_MATCHED = 0xb24,   // byte[5]
	L_BAR_COUNTER = 0xb29,    // dword[5] x 4
	L_BAR_PHASE = 0xb79,      // byte[5] x 4
	L_BAR_SOUND_STARTED = 0xb8d,   // byte[5]
	// 0xb92 .. 0xe7f flipeffects 605 .. 609: trng_akyvmix03_tools.cpp
};

static const int32_t SETS = NG_AKYVMIX03_BAR_SETS;
static const int32_t SLOTS = AKYVMIX03_SOUND_SLOT_COUNT;
static const uint16_t IGNORE = 0xffff;

static int32_t aky03_layout = -1;   // -1 unread, 0 none, 1 the known build

int32_t NGAky03PluginNumber() {
	return NGTrngPluginNumber(AKY03_DLL);
}

bool NGAky03PluginDataWritable() {
	if (aky03_layout >= 0)
		return aky03_layout == 1;
	aky03_layout = 0;
	if (!ng_script_is_trng || NGAky03PluginNumber() <= 0)
		return false;
	std::vector<uint8_t> dll;
	if (!NGPluginReadDll(AKY03_DLL, dll))
		return false;
	int32_t nl = 0, ng = 0;
	const int32_t local = NGPluginTokenSizePush(dll, 2, &nl);
	const int32_t global = NGPluginTokenSizePush(dll, 3, &ng);
	if (local == AKY03_LOCAL_SIZE && global == AKY03_GLOBAL_SIZE) {
		aky03_layout = 1;
		NGLog(NG_LOG_TYPE_PRINT, "AkyVMix03: savegame data in TRNG's chunk 0x8046 as plugin %d (LOCAL %d, GLOBAL %d bytes)",
		      NGAky03PluginNumber(), local, global);
	} else {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
		      "AkyVMix03: this build's savegame data (LOCAL %d bytes, GLOBAL %d bytes) is in no layout the port knows - its "
		      "chunk 0x8046 is neither written nor read; the port's own chunks carry the state", local, global);
	}
	return aky03_layout == 1;
}

static void put16(std::vector<uint8_t> &b, int32_t at, uint32_t v) {
	b[at] = (uint8_t)v;
	b[at + 1] = (uint8_t)(v >> 8);
}

static void put32(std::vector<uint8_t> &b, int32_t at, uint32_t v) {
	put16(b, at, v & 0xffff);
	put16(b, at + 2, v >> 16);
}

static uint16_t get16(const uint8_t *p, int32_t at) {
	return (uint16_t)(p[at] | (p[at + 1] << 8));
}

static uint32_t get32(const uint8_t *p, int32_t at) {
	return (uint32_t)get16(p, at) | ((uint32_t)get16(p, at + 2) << 16);
}

// ---------------------------------------------------------------------------
// Writing
// ---------------------------------------------------------------------------

static void aky03_local_block(std::vector<uint8_t> &b) {
	b.assign(AKY03_LOCAL_SIZE, 0);
	NGAkyVMix03ToolsWriteLocal(b.data());

	b[L_SND_LAST] = NGAkyVMix03GetSoundLastSlot();
	for (int32_t s = 0; s < SLOTS; s++) {
		AkyVMix03SoundSlotCopy c;
		if (!NGAkyVMix03GetSoundSlotCopy(s, &c))
			continue;   // never named: all 0, as after the level load
		put16(b, L_SND_TARGET + 2 * s, c.words[2]);
		put16(b, L_SND_SOURCE + 2 * s, c.words[3]);
		put16(b, L_SND_VOLUME + 2 * s, c.words[4]);
		b[L_SND_RADIUS + s] = (uint8_t)c.words[5];
		put16(b, L_SND_RANDOM + 2 * s, c.words[6]);
		put16(b, L_SND_PITCH + 2 * s, c.words[7]);
		put16(b, L_SND_FLAGS + 2 * s, c.words[8]);
		put16(b, L_SND_APPLIED + 2 * s, c.flags_applied);
		b[L_SND_ENABLED + s] = c.enabled ? 1 : 0;
	}

	b[L_BAR_LAST] = NGAkyVMix03GetEnemyBarLastSet();
	b[L_BAR_COUNT] = NGAkyVMix03GetEnemyBarRecordCount();
	for (int32_t s = 0; s < SETS; s++) {
		AkyVMix03BarSetCopy c;
		NGAkyVMix03GetEnemyBarCopy(s, &c);
		put16(b, L_BAR_ID + 2 * s, c.set_words[0]);
		for (int32_t k = 2; k <= 5; k++)
			put16(b, L_BAR_W2 + 10 * (k - 2) + 2 * s, c.set_words[k]);
		for (int32_t k = 6; k <= 8; k++)
			b[L_BAR_W6 + 5 * (k - 6) + s] = (uint8_t)c.set_words[k];
		for (int32_t k = 9; k <= 12; k++)
			b[L_BAR_W9 + 5 * (k - 9) + s] = (uint8_t)c.set_words[k];
		for (int32_t k = 1; k <= 21; k++)
			put16(b, L_BAR_LOOK + 10 * (k - 1) + 2 * s, c.look[k]);
		put16(b, L_BAR_LOOK22 + 2 * s, c.look[22]);
		for (int32_t k = 1; k <= 11; k++)
			put16(b, L_BAR_TEXT + 10 * (k - 1) + 2 * s, c.text[k]);
		put16(b, L_BAR_TEXT12 + 2 * s, c.text[12]);
		for (int32_t k = 1; k <= 11; k++)
			put16(b, L_BAR_PICTURE + 10 * (k - 1) + 2 * s, c.picture[k]);
		b[L_BAR_ON + s] = c.on;
		b[L_BAR_LOOK_AIMED + s] = c.look_aimed;
		b[L_BAR_LOOK_LIST + s] = c.look_list;
		b[L_BAR_CODE + s] = c.barcode;
		b[L_BAR_TEXT_AIMED + s] = c.text_aimed;
		b[L_BAR_TEXT_LIST + s] = c.text_list;
		b[L_BAR_PICTURE_AIMED + s] = c.picture_aimed;
		b[L_BAR_PICTURE_LIST + s] = c.picture_list;
		put16(b, L_BAR_SOUND + 2 * s, (uint16_t)c.sound);
		put16(b, L_BAR_SOUND_PLAYING + 2 * s, c.sound_playing);
		put16(b, L_BAR_SOUND_ARMED + 2 * s, c.sound_armed);
		b[L_BAR_AIMED_MATCHED + s] = c.aimed_matched;
		for (int32_t k = 0; k < 4; k++) {
			put32(b, L_BAR_COUNTER + 0x14 * k + 4 * s, (uint32_t)c.counter[k]);
			b[L_BAR_PHASE + 5 * k + s] = c.phase[k];
		}
		b[L_BAR_SOUND_STARTED + s] = c.sound_started;
	}
}

static void aky03_global_block(std::vector<uint8_t> &b) {
	// The byte at +0 is only ever cleared; the token's last byte stays 0.
	b.assign(AKY03_GLOBAL_TOKEN, 0);
	NGAkyVMix03ToolsWriteGlobal(b.data());
}

int32_t NGAky03PluginDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global) {
	if (!NGAky03PluginDataWritable())
		return 0;
	std::vector<uint16_t> w;
	std::vector<uint8_t> block;
	w.push_back((uint16_t)NGAky03PluginNumber());
	if (with_local) {
		aky03_local_block(block);
		NGPluginAppendToken(w, 2, block);
		w.push_back(3);   // the progressive actions: none (CB_PROGR_ACTION_MINE is a bare `ret`)
		w.push_back(1);
		w.push_back(0);
	}
	if (with_global) {
		aky03_global_block(block);
		NGPluginAppendToken(w, 3, block);
	}
	w.push_back(0);
	w.push_back(0);
	if ((int32_t)w.size() > max_words)
		return 0;
	memcpy(out, w.data(), w.size() * sizeof(uint16_t));
	if (T4P_GETENV("T4P_DEBUG_AKY03_SAVEDATA")) {
		fprintf(stderr, "AKY03_SAVEDATA: write plugin %u%s%s, %d words\n", (uint32_t)w[0], with_local ? " LOCAL" : "",
		        with_global ? " GLOBAL" : "", (int32_t)w.size());
		fflush(stderr);
	}
	return (int32_t)w.size();
}

// ---------------------------------------------------------------------------
// Reading
// ---------------------------------------------------------------------------

static void aky03_read_local(const uint8_t *p) {
	NGAkyVMix03SetSoundLastSlot(p[L_SND_LAST]);
	for (int32_t s = 0; s < SLOTS; s++) {
		AkyVMix03SoundSlotCopy c;
		memset(&c, 0, sizeof(c));
		c.words[2] = get16(p, L_SND_TARGET + 2 * s);
		c.words[3] = get16(p, L_SND_SOURCE + 2 * s);
		c.words[4] = get16(p, L_SND_VOLUME + 2 * s);
		c.words[5] = p[L_SND_RADIUS + s] == 0xff ? IGNORE : p[L_SND_RADIUS + s];   // the plugin's IGNORE test is the byte's
		c.words[6] = get16(p, L_SND_RANDOM + 2 * s);
		c.words[7] = get16(p, L_SND_PITCH + 2 * s);
		c.words[8] = get16(p, L_SND_FLAGS + 2 * s);
		c.flags_applied = get16(p, L_SND_APPLIED + 2 * s);
		c.enabled = p[L_SND_ENABLED + s] == 1;   // the plugin applies a slot whose byte is 1
		const bool named = c.enabled || c.flags_applied || p[L_SND_RADIUS + s] ||
		                   memcmp(&c.words[2], "\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 14) != 0;
		if (named)
			NGAkyVMix03SetSoundSlotCopy(s, &c);
	}
	NGAkyVMix03ReapplySoundSlots();   // cbLoadMyData's flag 0x10021449: cbCycleBegin re-applies them once

	NGAkyVMix03SetEnemyBarLatches(p[L_BAR_LAST], p[L_BAR_COUNT]);
	for (int32_t s = 0; s < SETS; s++) {
		AkyVMix03BarSetCopy c;
		memset(&c, 0, sizeof(c));
		c.set_words[0] = get16(p, L_BAR_ID + 2 * s);
		c.set_words[1] = c.set_words[0] ? (uint16_t)(s + 1) : 0;   // the slot is the array index
		for (int32_t k = 2; k <= 5; k++)
			c.set_words[k] = get16(p, L_BAR_W2 + 10 * (k - 2) + 2 * s);
		for (int32_t k = 6; k <= 8; k++)
			c.set_words[k] = p[L_BAR_W6 + 5 * (k - 6) + s];
		for (int32_t k = 9; k <= 12; k++)
			c.set_words[k] = p[L_BAR_W9 + 5 * (k - 9) + s];
		for (int32_t k = 1; k <= 21; k++)
			c.look[k] = get16(p, L_BAR_LOOK + 10 * (k - 1) + 2 * s);
		c.look[22] = get16(p, L_BAR_LOOK22 + 2 * s);
		for (int32_t k = 1; k <= 11; k++)
			c.text[k] = get16(p, L_BAR_TEXT + 10 * (k - 1) + 2 * s);
		c.text[12] = get16(p, L_BAR_TEXT12 + 2 * s);
		for (int32_t k = 1; k <= 11; k++)
			c.picture[k] = get16(p, L_BAR_PICTURE + 10 * (k - 1) + 2 * s);
		// Word 0 of the bar / text / picture records is their id, which the plugin does not keep.
		c.look[0] = c.set_words[2];
		c.text[0] = c.set_words[3];
		c.picture[0] = c.set_words[4];
		c.on = p[L_BAR_ON + s] != 0;
		c.look_aimed = p[L_BAR_LOOK_AIMED + s] != 0;
		c.look_list = p[L_BAR_LOOK_LIST + s] != 0;
		c.barcode = p[L_BAR_CODE + s];
		c.text_aimed = p[L_BAR_TEXT_AIMED + s] != 0;
		c.text_list = p[L_BAR_TEXT_LIST + s] != 0;
		c.picture_aimed = p[L_BAR_PICTURE_AIMED + s] != 0;
		c.picture_list = p[L_BAR_PICTURE_LIST + s] != 0;
		c.sound = (int16_t)get16(p, L_BAR_SOUND + 2 * s);
		c.sound_playing = get16(p, L_BAR_SOUND_PLAYING + 2 * s) != 0;
		c.sound_armed = get16(p, L_BAR_SOUND_ARMED + 2 * s) != 0;
		c.aimed_matched = p[L_BAR_AIMED_MATCHED + s] != 0;
		for (int32_t k = 0; k < 4; k++) {
			c.counter[k] = (int32_t)get32(p, L_BAR_COUNTER + 0x14 * k + 4 * s);
			c.phase[k] = p[L_BAR_PHASE + 5 * k + s];
		}
		c.sound_started = p[L_BAR_SOUND_STARTED + s] != 0;
		NGAkyVMix03SetEnemyBarCopy(s, &c);
	}

	NGAkyVMix03ToolsReadLocal(p);
}

static void aky03_read_global(const uint8_t *p) {
	NGAkyVMix03ToolsReadGlobal(p);
}

bool NGReadAky03PluginData(const uint16_t *words, int32_t count, bool hub_block) {
	if (!NGAky03PluginDataWritable() || count < 1)
		return false;
	std::vector<NGPluginTokenRef> toks;
	if (!NGPluginParseTokens(words, count, toks))
		return false;
	bool ours = false;
	for (const NGPluginTokenRef &t : toks) {
		if (t.tag == 2 && t.bytes != AKY03_LOCAL_SIZE)
			return false;
		if (t.tag == 3 && t.bytes != AKY03_GLOBAL_TOKEN)
			return false;
		if (t.tag == 2 || t.tag == 3)
			ours = true;
	}
	if (!ours)
		return false;

	for (const NGPluginTokenRef &t : toks) {
		const uint8_t *p = (const uint8_t *)t.data;
		if (t.tag == 2)
			aky03_read_local(p);
		else if (t.tag == 3)
			aky03_read_global(p);
		else if (t.tag == 1 && t.bytes >= 2 && t.data[0] != 0)
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "AkyVMix03: a save holds %u progressive action(s) of the plugin - not read",
			      (uint32_t)t.data[0]);
	}
	const int32_t here = NGAky03PluginNumber();
	if (words[0] != here || T4P_GETENV("T4P_DEBUG_AKY03_SAVEDATA")) {
		NGLog(NG_LOG_TYPE_PRINT, "AkyVMix03: its data read from chunk 0x8046%s, plugin %u in the save (%d here)",
		      hub_block ? " of a hub block" : "", (uint32_t)words[0], here);
	}
	if (T4P_GETENV("T4P_DEBUG_AKY03_SAVEDATA")) {
		fprintf(stderr, "AKY03_SAVEDATA: read plugin %u%s; sound slot last %u, armed:", (uint32_t)words[0],
		        hub_block ? " (hub block)" : "", (uint32_t)NGAkyVMix03GetSoundLastSlot() + 1);
		for (int32_t s = 0; s < SLOTS; s++) {
			AkyVMix03SoundSlotCopy c;
			if (NGAkyVMix03GetSoundSlotCopy(s, &c) && c.enabled)
				fprintf(stderr, " %d(record %u, sfx %d, volume %d)", s + 1, c.words[0], (int16_t)c.words[2], (int16_t)c.words[4]);
		}
		fprintf(stderr, "; bar sets:");
		for (int32_t s = 0; s < SETS; s++) {
			AkyVMix03BarSetCopy c;
			NGAkyVMix03GetEnemyBarCopy(s, &c);
			if (c.set_words[0] || c.on)
				fprintf(stderr, " %d(record %u, %s, code %u, sound %d)", s + 1, c.set_words[0], c.on ? "on" : "off",
				        (uint32_t)c.barcode, c.sound);
		}
		fprintf(stderr, "; last set %u, records %u\n", (uint32_t)NGAkyVMix03GetEnemyBarLastSet() + 1,
		        (uint32_t)NGAkyVMix03GetEnemyBarRecordCount());
		fflush(stderr);
	}
	return true;
}

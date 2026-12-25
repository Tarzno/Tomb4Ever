#include "../../tomb4/pch.h"
#include "trng_akyvmix02_savedata.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "../gameflow.h"               // gfCurrentLevel
#include "trng.h"                      // NGLog
#include "trng_script_parser.h"        // ng_script_is_trng
#include "trng_cinv_savedata.h"        // NGTrngPluginNumber, the token helpers
#include "trng_akyvmix.h"
#include "trng_akyvmix02_tools.h"

// Log 1104. The layout is in the header and in docs/trng_savegame_format.md ("0x8046").

static const char *const AKY02_DLL = "Plugin_AkyVMix02.dll";
static const int32_t AKY02_LOCAL_SIZE = 0x74a;    // 1866
static const int32_t AKY02_GLOBAL_SIZE = 0x25f;   // 607 - a token of 608 bytes
static const int32_t AKY02_GLOBAL_TOKEN = 0x260;

// GLOBAL (0x1003e3d8 +)
enum {
	G_FLAG = 0x000,
	G_INTS = 0x001,          // 45 x int32
	G_FLOATS = 0x0b5,        // 5 x float
	// 0x0c9 .. 0x20d: flipeffects 588 / 589 / 590 (trng_akyvmix02_tools.cpp)
	G_PANEL_X = 0x20e,       // 5 x word each
	G_PANEL_Y = 0x218,
	G_PANEL_STYLE = 0x222,   // 5 x byte
	G_PANEL_COLOR = 0x227,   // 5 x byte
	G_PANEL_STRING = 0x22c,
	G_PANEL_SEL0 = 0x236,
	G_PANEL_SEL1 = 0x240,
	G_PANEL_SEL2 = 0x24a,
	G_PANEL_VISIBLE = 0x254, // 5 x byte
	G_PANEL_LAST = 0x259,
};

// LOCAL (0x1003e637 +)
enum {
	// 0 .. 0x18: flipeffects 585 / 586 (trng_akyvmix02_tools.cpp)
	L_INTS = 0x01b,
	L_FLOATS = 0x0cf,
	// 0x0e3 .. 0x133: flipeffect 593
	L_OV_LAST = 0x134,
	L_OV_OBJ = 0x135, L_OV_IDX = 0x13f, L_OV_X = 0x149, L_OV_Y = 0x153, L_OV_W = 0x15d, L_OV_H = 0x167,
	L_OV_OPACITY = 0x171,     // bytes
	L_OV_FADE_IN = 0x176, L_OV_FADE_OUT = 0x180, L_OV_TICK = 0x18a, L_OV_HOLD = 0x194, L_OV_HOLD_COUNT = 0x19e,
	L_OV_FADE_IN_SAVED = 0x1a8,
	L_OV_COLOUR = 0x1b2,      // dwords
	L_OV_STOP = 0x1c6,        // bytes
	L_OV_STEP = 0x1cb, L_OV_R = 0x1d5, L_OV_G = 0x1df, L_OV_B = 0x1e9,
	L_OV_FULL = 0x1f3, L_OV_STATE = 0x1f8,   // bytes
	L_LENS_REC = 0x1fd,       // the record's values, to 0x220
	L_LENS_ACTIVE = 0x220, L_LENS_MODE = 0x221, L_LENS_SHOWN = 0x222, L_LENS_ID = 0x224,
	L_LENS_XS = 0x226, L_LENS_YS = 0x2ee,
	L_FLARE_ARM = 0x3b6,
	L_LENS_FIRST = 0x3b7, L_LENS_NEW_LATCH = 0x3b9, L_LENS_LOST = 0x3ba, L_LENS_OUT_TICK = 0x3bb,
	L_LENS_IN_TICK = 0x3bd, L_LENS_REPLACE = 0x3bf,
	L_FLARE_LATCH = 0x3c0,
	L_LENS_ON = 0x3c1, L_LENS_OFF = 0x3c5, L_LENS_NEAR = 0x3c9,   // near the camera, near Lara
	L_LENS_DRIP = 0x3cb,      // 2 bytes: she drips meanwhile, afterwards
	L_LEVEL_OLD = 0x3cd,
	L_SWITCHES = 0x3ce,       // 256 bytes, [0] = LevelNow
	// 0x4ce .. 0x744: flipeffects 600 / 601
	L_LENS_DRY_NOW = 0x745,   // byte: dry her once (log 1310)
};

// ---------------------------------------------------------------------------

static int32_t aky02_layout = -1;   // -1 unread, 0 none, 1 the known build

int32_t NGAky02PluginNumber() {
	return NGTrngPluginNumber(AKY02_DLL);
}

bool NGAky02PluginDataWritable() {
	if (aky02_layout >= 0)
		return aky02_layout == 1;
	aky02_layout = 0;
	if (!ng_script_is_trng || NGAky02PluginNumber() <= 0)
		return false;
	std::vector<uint8_t> dll;
	if (!NGPluginReadDll(AKY02_DLL, dll))
		return false;
	int32_t nl = 0, ng = 0;
	const int32_t local = NGPluginTokenSizePush(dll, 2, &nl);
	const int32_t global = NGPluginTokenSizePush(dll, 3, &ng);
	if (local == AKY02_LOCAL_SIZE && global == AKY02_GLOBAL_SIZE) {
		aky02_layout = 1;
		NGLog(NG_LOG_TYPE_PRINT, "AkyVMix02: savegame data in TRNG's chunk 0x8046 as plugin %d (LOCAL %d, GLOBAL %d bytes)",
		      NGAky02PluginNumber(), local, global);
	} else {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
		      "AkyVMix02: this build's savegame data (LOCAL %d bytes, GLOBAL %d bytes) is in no layout the port knows - its "
		      "chunk 0x8046 is neither written nor read; the port's own chunks carry the state", local, global);
	}
	return aky02_layout == 1;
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

static void aky02_global_block(std::vector<uint8_t> &b) {
	b.assign(AKY02_GLOBAL_TOKEN, 0);   // the token's last byte stays 0
	for (int32_t i = 1; i <= 45; i++)
		put32(b, G_INTS + 4 * (i - 1), (uint32_t)NGAkyVMix02GetBankInt(true, i));
	for (int32_t i = 1; i <= 5; i++)
		put32(b, G_FLOATS + 4 * (i - 1), NGAkyVMix02GetBankFloatBits(true, i));
	AkyVMix02PanelCopy slots[AKYVMIX02_PANEL_SLOTS];
	uint8_t last = 0;
	NGAkyVMix02GetPanelState(slots, &last);
	for (int32_t s = 0; s < AKYVMIX02_PANEL_SLOTS; s++) {
		put16(b, G_PANEL_X + 2 * s, slots[s].x);
		put16(b, G_PANEL_Y + 2 * s, slots[s].y);
		b[G_PANEL_STYLE + s] = slots[s].style;
		b[G_PANEL_COLOR + s] = slots[s].color;
		put16(b, G_PANEL_STRING + 2 * s, slots[s].string_id);
		put16(b, G_PANEL_SEL0 + 2 * s, slots[s].sel[0]);
		put16(b, G_PANEL_SEL1 + 2 * s, slots[s].sel[1]);
		put16(b, G_PANEL_SEL2 + 2 * s, slots[s].sel[2]);
		b[G_PANEL_VISIBLE + s] = slots[s].visible;
	}
	b[G_PANEL_LAST] = last;
	NGAkyVMix02ToolsWriteGlobal(b.data());   // +0x0c9 .. +0x20d (log 1308)
}

static void aky02_local_block(std::vector<uint8_t> &b) {
	b.assign(AKY02_LOCAL_SIZE, 0);
	for (int32_t i = 1; i <= 45; i++)
		put32(b, L_INTS + 4 * (i - 1), (uint32_t)NGAkyVMix02GetBankInt(false, i));
	for (int32_t i = 1; i <= 5; i++)
		put32(b, L_FLOATS + 4 * (i - 1), NGAkyVMix02GetBankFloatBits(false, i));

	AkyVMix02OverlayChannel ch[AKYVMIX02_OVERLAY_SLOTS];
	uint8_t last = 0;
	NGAkyVMix02GetOverlayState(ch, &last);
	b[L_OV_LAST] = last;
	for (int32_t c = 0; c < AKYVMIX02_OVERLAY_SLOTS; c++) {
		put16(b, L_OV_OBJ + 2 * c, ch[c].sprite_object);
		put16(b, L_OV_IDX + 2 * c, ch[c].sprite_index);
		put16(b, L_OV_X + 2 * c, (uint16_t)ch[c].x);
		put16(b, L_OV_Y + 2 * c, (uint16_t)ch[c].y);
		put16(b, L_OV_W + 2 * c, (uint16_t)ch[c].w);
		put16(b, L_OV_H + 2 * c, (uint16_t)ch[c].h);
		b[L_OV_OPACITY + c] = ch[c].opacity;
		put16(b, L_OV_FADE_IN + 2 * c, (uint16_t)ch[c].fade_in);
		put16(b, L_OV_FADE_OUT + 2 * c, (uint16_t)ch[c].fade_out);
		put16(b, L_OV_TICK + 2 * c, ch[c].tick);
		put16(b, L_OV_HOLD + 2 * c, (uint16_t)ch[c].hold);
		put16(b, L_OV_HOLD_COUNT + 2 * c, ch[c].hold_count);
		put16(b, L_OV_FADE_IN_SAVED + 2 * c, (uint16_t)ch[c].fade_in_saved);
		put32(b, L_OV_COLOUR + 4 * c, ch[c].colour);
		b[L_OV_STOP + c] = ch[c].stop;
		put16(b, L_OV_STEP + 2 * c, ch[c].step);
		put16(b, L_OV_R + 2 * c, ch[c].r);
		put16(b, L_OV_G + 2 * c, ch[c].g);
		put16(b, L_OV_B + 2 * c, ch[c].b);
		b[L_OV_FULL + c] = ch[c].full;
		b[L_OV_STATE + c] = ch[c].state;
	}

	AkyVMix02LensSaved lens;
	NGAkyVMix02GetLensSaved(&lens);
	uint16_t rec_words[20];
	if (lens.record_id && NGAkyVMix02GetLensRecordWords(lens.record_id, rec_words)) {
		// The values flipeffect 596 copied (0x1000aa89): words, the two chances as bytes,
		// the stop mode as a byte; the opacity as the drawing turned it (0 -> 0xfe, 1 -> 0xff).
		static const int8_t at[19] = {0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 27, 28, 30, 32, 34};
		for (int32_t k = 0; k < 19; k++) {
			uint16_t v = rec_words[k];
			if (k == 8 && lens.active >= 2 && v <= 1)
				v = (uint16_t)(v ? 0xff : 0xfe);
			if (k == 13 || k == 14 || k == 18)
				b[L_LENS_REC + at[k]] = (uint8_t)v;
			else
				put16(b, L_LENS_REC + at[k], v);
		}
	}
	b[L_LENS_ACTIVE] = lens.active;
	b[L_LENS_MODE] = lens.mode;
	put16(b, L_LENS_SHOWN, (uint16_t)lens.shown);
	put16(b, L_LENS_ID, lens.record_id);
	for (int32_t i = 0; i < AKYVMIX02_LENS_SAVED_DROPS; i++) {
		put16(b, L_LENS_XS + 2 * i, lens.xs[i]);
		put16(b, L_LENS_YS + 2 * i, lens.ys[i]);
	}
	put16(b, L_LENS_FIRST, lens.first);
	b[L_LENS_NEW_LATCH] = lens.new_latch;
	b[L_LENS_LOST] = lens.lost;
	put16(b, L_LENS_OUT_TICK, (uint16_t)lens.out_tick);
	put16(b, L_LENS_IN_TICK, (uint16_t)lens.in_tick);
	b[L_LENS_REPLACE] = lens.replace;
	put32(b, L_LENS_ON, lens.rules.own_eyes);
	put32(b, L_LENS_OFF, lens.rules.not_own_eyes);
	b[L_LENS_NEAR] = lens.rules.near_camera;
	b[L_LENS_NEAR + 1] = lens.rules.near_lara;
	b[L_LENS_DRIP] = lens.rules.meanwhile;
	b[L_LENS_DRIP + 1] = lens.rules.afterwards;
	b[L_LENS_DRY_NOW] = lens.rules.dry_now;

	uint8_t armed = 0, latch = 0;
	NGAkyVMix02GetFlareArm(&armed, &latch);
	b[L_FLARE_ARM] = armed;
	b[L_FLARE_LATCH] = latch;

	b[L_LEVEL_OLD] = NGAkyVMix02GetLevelOld();
	for (int32_t n = 0; n < 256; n++)
		b[L_SWITCHES + n] = NGAkyVMix02GetSwitchByte(n);
	b[L_SWITCHES] = (uint8_t)gfCurrentLevel;   // LevelNow

	// +0 .. +0x18, +0x0e3 .. +0x133, +0x4ce .. +0x744 (log 1308); the last thirty are cbInitLevel's table for the sequences'
	// steps, 6 x number + step.
	NGAkyVMix02ToolsWriteLocal(b.data());
}

int32_t NGAky02PluginDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global) {
	if (!NGAky02PluginDataWritable())
		return 0;
	std::vector<uint16_t> w;
	std::vector<uint8_t> block;
	w.push_back((uint16_t)NGAky02PluginNumber());
	if (with_local) {
		aky02_local_block(block);
		NGPluginAppendToken(w, 2, block);
		w.push_back(3);   // the progressive actions: none (CB_PROGR_ACTION_MINE is a bare `ret`)
		w.push_back(1);
		w.push_back(0);
	}
	if (with_global) {
		aky02_global_block(block);
		NGPluginAppendToken(w, 3, block);
	}
	w.push_back(0);
	w.push_back(0);
	if ((int32_t)w.size() > max_words)
		return 0;
	memcpy(out, w.data(), w.size() * sizeof(uint16_t));
	if (T4P_GETENV("T4P_DEBUG_AKY02_SAVEDATA")) {
		fprintf(stderr, "AKY02_SAVEDATA: write plugin %u%s%s, %d words\n", (uint32_t)w[0], with_local ? " LOCAL" : "",
		        with_global ? " GLOBAL" : "", (int32_t)w.size());
		fflush(stderr);
	}
	return (int32_t)w.size();
}

// ---------------------------------------------------------------------------
// Reading
// ---------------------------------------------------------------------------

static void aky02_read_global(const uint8_t *p) {
	for (int32_t i = 1; i <= 45; i++)
		NGAkyVMix02SetBankInt(true, i, (int32_t)get32(p, G_INTS + 4 * (i - 1)));
	for (int32_t i = 1; i <= 5; i++)
		NGAkyVMix02SetBankFloatBits(true, i, get32(p, G_FLOATS + 4 * (i - 1)));
	AkyVMix02PanelCopy slots[AKYVMIX02_PANEL_SLOTS];
	for (int32_t s = 0; s < AKYVMIX02_PANEL_SLOTS; s++) {
		slots[s].x = get16(p, G_PANEL_X + 2 * s);
		slots[s].y = get16(p, G_PANEL_Y + 2 * s);
		slots[s].style = p[G_PANEL_STYLE + s];
		slots[s].color = p[G_PANEL_COLOR + s];
		slots[s].string_id = get16(p, G_PANEL_STRING + 2 * s);
		slots[s].sel[0] = get16(p, G_PANEL_SEL0 + 2 * s);
		slots[s].sel[1] = get16(p, G_PANEL_SEL1 + 2 * s);
		slots[s].sel[2] = get16(p, G_PANEL_SEL2 + 2 * s);
		slots[s].visible = p[G_PANEL_VISIBLE + s];
	}
	NGAkyVMix02SetPanelState(slots, p[G_PANEL_LAST]);
	NGAkyVMix02ToolsReadGlobal(p);
}

static void aky02_read_local(const uint8_t *p) {
	for (int32_t i = 1; i <= 45; i++)
		NGAkyVMix02SetBankInt(false, i, (int32_t)get32(p, L_INTS + 4 * (i - 1)));
	for (int32_t i = 1; i <= 5; i++)
		NGAkyVMix02SetBankFloatBits(false, i, get32(p, L_FLOATS + 4 * (i - 1)));

	AkyVMix02OverlayChannel ch[AKYVMIX02_OVERLAY_SLOTS];
	for (int32_t c = 0; c < AKYVMIX02_OVERLAY_SLOTS; c++) {
		ch[c].sprite_object = get16(p, L_OV_OBJ + 2 * c);
		ch[c].sprite_index = get16(p, L_OV_IDX + 2 * c);
		ch[c].x = (int16_t)get16(p, L_OV_X + 2 * c);
		ch[c].y = (int16_t)get16(p, L_OV_Y + 2 * c);
		ch[c].w = (int16_t)get16(p, L_OV_W + 2 * c);
		ch[c].h = (int16_t)get16(p, L_OV_H + 2 * c);
		ch[c].opacity = p[L_OV_OPACITY + c];
		ch[c].fade_in = (int16_t)get16(p, L_OV_FADE_IN + 2 * c);
		ch[c].fade_out = (int16_t)get16(p, L_OV_FADE_OUT + 2 * c);
		ch[c].tick = get16(p, L_OV_TICK + 2 * c);
		ch[c].hold = (int16_t)get16(p, L_OV_HOLD + 2 * c);
		ch[c].hold_count = get16(p, L_OV_HOLD_COUNT + 2 * c);
		ch[c].fade_in_saved = (int16_t)get16(p, L_OV_FADE_IN_SAVED + 2 * c);
		ch[c].colour = get32(p, L_OV_COLOUR + 4 * c);
		ch[c].stop = p[L_OV_STOP + c];
		ch[c].step = get16(p, L_OV_STEP + 2 * c);
		ch[c].r = get16(p, L_OV_R + 2 * c);
		ch[c].g = get16(p, L_OV_G + 2 * c);
		ch[c].b = get16(p, L_OV_B + 2 * c);
		ch[c].full = p[L_OV_FULL + c];
		ch[c].state = p[L_OV_STATE + c];
	}
	NGAkyVMix02SetOverlayState(ch, p[L_OV_LAST]);

	AkyVMix02LensSaved lens;
	memset(&lens, 0, sizeof(lens));
	lens.record_id = get16(p, L_LENS_ID);
	lens.active = p[L_LENS_ACTIVE];
	lens.mode = p[L_LENS_MODE];
	lens.shown = (int16_t)get16(p, L_LENS_SHOWN);
	for (int32_t i = 0; i < AKYVMIX02_LENS_SAVED_DROPS; i++) {
		lens.xs[i] = get16(p, L_LENS_XS + 2 * i);
		lens.ys[i] = get16(p, L_LENS_YS + 2 * i);
	}
	lens.first = get16(p, L_LENS_FIRST);
	lens.new_latch = p[L_LENS_NEW_LATCH];
	lens.lost = p[L_LENS_LOST];
	lens.out_tick = (int16_t)get16(p, L_LENS_OUT_TICK);
	lens.in_tick = (int16_t)get16(p, L_LENS_IN_TICK);
	lens.replace = p[L_LENS_REPLACE];
	lens.rules.own_eyes = get32(p, L_LENS_ON);
	lens.rules.not_own_eyes = get32(p, L_LENS_OFF);
	lens.rules.near_camera = p[L_LENS_NEAR];
	lens.rules.near_lara = p[L_LENS_NEAR + 1];
	lens.rules.meanwhile = p[L_LENS_DRIP];
	lens.rules.afterwards = p[L_LENS_DRIP + 1];
	lens.rules.dry_now = p[L_LENS_DRY_NOW];
	NGAkyVMix02SetLensSaved(&lens);
	// The plugin draws from its copy of the record; the port from the script's record of that id.
	uint16_t rec_words[20];
	if (lens.record_id && NGAkyVMix02GetLensRecordWords(lens.record_id, rec_words)) {
		static const int8_t at[19] = {0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 27, 28, 30, 32, 34};
		for (int32_t k = 0; k < 19; k++) {
			const bool byte = (k == 13 || k == 14 || k == 18);
			const uint16_t saved = byte ? p[L_LENS_REC + at[k]] : get16(p, L_LENS_REC + at[k]);
			const uint16_t script = byte ? (uint16_t)(rec_words[k] & 0xff) : rec_words[k];
			if (saved != script && !(k == 8 && script <= 1 && saved == (script ? 0xff : 0xfe))) {
				NGLog(NG_LOG_TYPE_ERROR, "AkyVMix02: the savegame's copy of lens-drop record %u differs from this script's in "
				      "field %d (%u, here %u) - the script's is used", lens.record_id, k, saved, script);
				break;
			}
		}
	}

	NGAkyVMix02SetFlareArm(p[L_FLARE_ARM], p[L_FLARE_LATCH]);
	NGAkyVMix02SetLevelOld(p[L_LEVEL_OLD]);
	for (int32_t n = 1; n < 256; n++)   // byte 0 is LevelNow - this level's
		NGAkyVMix02SetSwitchByte(n, p[L_SWITCHES + n]);

	NGAkyVMix02ToolsReadLocal(p);
}

bool NGReadAky02PluginData(const uint16_t *words, int32_t count, bool hub_block) {
	if (!NGAky02PluginDataWritable() || count < 1)
		return false;
	std::vector<NGPluginTokenRef> toks;
	if (!NGPluginParseTokens(words, count, toks))
		return false;
	bool ours = false;
	for (const NGPluginTokenRef &t : toks) {
		if (t.tag == 2 && t.bytes != AKY02_LOCAL_SIZE)
			return false;
		if (t.tag == 3 && t.bytes != AKY02_GLOBAL_TOKEN)
			return false;
		if (t.tag == 2 || t.tag == 3)
			ours = true;
	}
	if (!ours)
		return false;

	for (const NGPluginTokenRef &t : toks) {
		const uint8_t *p = (const uint8_t *)t.data;
		if (t.tag == 2)
			aky02_read_local(p);
		else if (t.tag == 3)
			aky02_read_global(p);
		else if (t.tag == 1 && t.bytes >= 2 && t.data[0] != 0)
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "AkyVMix02: a save holds %u progressive action(s) of the plugin - not read",
			      (uint32_t)t.data[0]);
	}
	const int32_t here = NGAky02PluginNumber();
	if (words[0] != here || T4P_GETENV("T4P_DEBUG_AKY02_SAVEDATA")) {
		NGLog(NG_LOG_TYPE_PRINT, "AkyVMix02: its data read from chunk 0x8046%s, plugin %u in the save (%d here)",
		      hub_block ? " of a hub block" : "", (uint32_t)words[0], here);
	}
	if (T4P_GETENV("T4P_DEBUG_AKY02_SAVEDATA")) {
		AkyVMix02PanelCopy slots[AKYVMIX02_PANEL_SLOTS];
		uint8_t last = 0;
		NGAkyVMix02GetPanelState(slots, &last);
		AkyVMix02OverlayChannel ch[AKYVMIX02_OVERLAY_SLOTS];
		uint8_t olast = 0;
		NGAkyVMix02GetOverlayState(ch, &olast);
		AkyVMix02LensSaved lens;
		NGAkyVMix02GetLensSaved(&lens);
		uint8_t armed = 0, latch = 0;
		NGAkyVMix02GetFlareArm(&armed, &latch);
		fprintf(stderr, "AKY02_SAVEDATA: read plugin %u%s; level ints 1-3 %d %d %d, game ints 1-3 %d %d %d; panels visible %u%u%u%u%u "
		        "(strings %u %u %u %u %u); overlays state %u%u%u%u%u; lens record %u active %u mode %u shown %d; flare %u; "
		        "LevelOld %u\n",
		        (uint32_t)words[0], hub_block ? " (hub block)" : "", NGAkyVMix02GetBankInt(false, 1), NGAkyVMix02GetBankInt(false, 2),
		        NGAkyVMix02GetBankInt(false, 3), NGAkyVMix02GetBankInt(true, 1), NGAkyVMix02GetBankInt(true, 2),
		        NGAkyVMix02GetBankInt(true, 3), slots[0].visible, slots[1].visible, slots[2].visible, slots[3].visible,
		        slots[4].visible, slots[0].string_id, slots[1].string_id, slots[2].string_id, slots[3].string_id,
		        slots[4].string_id, ch[0].state, ch[1].state, ch[2].state, ch[3].state, ch[4].state, lens.record_id, lens.active,
		        lens.mode, (int32_t)lens.shown, (uint32_t)armed, (uint32_t)NGAkyVMix02GetLevelOld());
		fflush(stderr);
	}
	return true;
}

#include "../../tomb4/pch.h"
#include "trng_chocolatefanflaresfx.h"
#include "trng.h"
#include "trng_script_parser.h"
#include "trng_cinv_savedata.h"   // NGTrngPluginNumber, NGPluginReadDll, NGPluginParseTokens
#include "../control.h"
#include "../objects.h"
#include "../items.h"
#include "../laraflar.h"
#include "../lara.h"
#include "../sound.h"
#include "../gameflow.h"
#include "../delstuff.h"
#include "../tomb4fx.h"
#include "../../tomb4/mod_config.h"
#include "../../specific/function_stubs.h"

#include <vector>

// See trng_chocolatefanflaresfx.h for the decode (log 1122). T4P_DEBUG_CFFSFX=1 prints each flipeffect that
// changes a value and each sound and bubble; T4P_DEBUG_CFFSFX_AGE=1 Lara's flare age each frame;
// T4P_DEBUG_CFFSFX_SAVEDATA=1 each chunk 0x8046 written and read.

namespace {

const char *const CF_DLL = "Plugin_ChocolateFanFlareSFX.dll";
const uint16_t CF_NONE = 0xffff;
const int32_t CF_GLOBAL_BYTES = 18;
// The GLOBAL struct's bytes past the six sounds.
const int32_t CF_BUBBLES_LARA = 12, CF_BUBBLES_THROWN = 13, CF_LIT_ONLY = 14; // + 0..3: Lara dry, Lara water, thrown dry, thrown water

int32_t cf_known = -1;            // -1 unread, 0 absent or another build, 1 the build read
uint8_t cf_global[CF_GLOBAL_BYTES]; // 0x100073b0
uint8_t cf_local = 0;             // 0x100073c2, the template's empty LOCAL struct: only a load sets it
bool cf_active = false;           // the level declares the plugin and the build is the one read

bool CfDebug() {
	return T4P_GETENV("T4P_DEBUG_CFFSFX") != NULL;
}

bool CfAgeDebug() {
	return T4P_GETENV("T4P_DEBUG_CFFSFX_AGE") != NULL;
}

bool CfSaveDebug() {
	return T4P_GETENV("T4P_DEBUG_CFFSFX_SAVEDATA") != NULL;
}

uint16_t CfSound(int32_t slot) {
	return (uint16_t)(cf_global[2 * slot] | (cf_global[2 * slot + 1] << 8));
}

// cbInitLoadNewLevel's tail (0x100014b5): the sounds none, the bubbles and the four switches 0.
void CfLevelStart() {
	for (int32_t i = 0; i < 12; i++) {
		cf_global[i] = 0xff;
	}
	for (int32_t i = 12; i < CF_GLOBAL_BYTES; i++) {
		cf_global[i] = 0;
	}
	cf_local = 0;
}

int32_t CfFlareLife() {
	// The operand at 0x42F0AA, which TRNG writes with the level's flare duration (zPatchesTomb4.cpp ~6977).
	return get_game_mod_level_flare_info(gfCurrentLevel)->flare_lifetime_in_ticks;
}

// SetSlot (0x10001000): the selector's bits 2 and 1 pick the pair, bit 0 the water one.
void CfSetSlot(uint16_t value, uint8_t selector) {
	const int32_t slot = (selector & 4) ? 2 + (selector & 3) : (selector & 1);
	if (CfSound(slot) != value && CfDebug()) {
		fprintf(stderr, "T4P_DEBUG_CFFSFX: sound %d = %u (selector %u)\n", slot, (uint32_t)value, (uint32_t)selector);
	}
	cf_global[2 * slot] = (uint8_t)(value & 0xff);
	cf_global[2 * slot + 1] = (uint8_t)(value >> 8);
}

void CfSetByte(int32_t index, uint8_t value, const char *what) {
	if (cf_global[index] != value && CfDebug()) {
		fprintf(stderr, "T4P_DEBUG_CFFSFX: %s = %u\n", what, (uint32_t)value);
	}
	cf_global[index] = value;
}

int64_t CfFindOnce(const std::vector<uint8_t> &dll, const int16_t *pat, size_t n) {
	int64_t found = -1;
	for (size_t i = 0; i + n <= dll.size(); i++) {
		size_t k = 0;
		while (k < n && (pat[k] < 0 || dll[i + k] == (uint8_t)pat[k])) {
			k++;
		}
		if (k == n) {
			if (found >= 0) {
				return -1;
			}
			found = (int64_t)i;
		}
	}
	return found;
}

uint32_t CfAddress(const std::vector<uint8_t> &dll, int64_t at, int32_t offset) {
	const size_t i = (size_t)at + (size_t)offset;
	if (at < 0 || i + 4 > dll.size()) {
		return 0;
	}
	return (uint32_t)dll[i] | ((uint32_t)dll[i + 1] << 8) | ((uint32_t)dll[i + 2] << 16) | ((uint32_t)dll[i + 3] << 24);
}

struct CfAddr {
	int32_t at;    // where in the piece the 32-bit address lies
	uint32_t rel;  // what it must be: the GLOBAL struct's base + rel
};

struct CfPiece {
	const char *name;
	const int16_t *pat;
	size_t n;
	CfAddr addr[6];
	int32_t addrs;
};

bool CfPresent() {
	if (cf_known >= 0) {
		return cf_known > 0;
	}
	cf_known = 0;
	if (!ng_script_is_trng || NGTrngPluginNumber(CF_DLL) <= 0) {
		return false;
	}
	// The pieces of the build read, -1 for an absolute address (generated from the check of log 1122). Each is found
	// once, and every address they hold is the GLOBAL struct's (CB_INIT_PROGRAM's memset base) plus the offset named:
	// CB_INIT_PROGRAM, SetSlot, cbSaveMyData's three tokens, cbLoadMyData's three cases, cbInitLoadNewLevel's LOCAL
	// and its reset of GLOBAL, cbFlipEffectMine's dispatch, flipeffects 2, 3, 5 and 7, the thrown flare's age test and
	// switch, Lara's hand and her flare's "gives light" test.
	static const int16_t cf_init_program[] = {0x68, 0xCF, 0x0F, 0x00, 0x00, 0x6A, 0x00, 0x68, -1, -1, -1, -1};
	static const int16_t cf_set_slot[] = {0x55, 0x8B, 0xEC, 0x8A, 0x45, 0x08, 0xA8, 0x04, 0x74, 0x30, 0xA8, 0x02, 0x74,
	                     0x16, 0xA8, 0x01, 0x74, 0x09, 0x66, 0x89, 0x0D, -1, -1, -1, -1, 0x5D, 0xC3, 0x66, 0x89, 0x0D,
	                     -1, -1, -1, -1, 0x5D, 0xC3, 0xA8, 0x01, 0x74, 0x09, 0x66, 0x89, 0x0D, -1, -1, -1, -1, 0x5D,
	                     0xC3, 0x66, 0x89, 0x0D, -1, -1, -1, -1, 0x5D, 0xC3, 0xA8, 0x01, 0x74, 0x09, 0x66, 0x89, 0x0D,
	                     -1, -1, -1, -1, 0x5D, 0xC3, 0x66, 0x89, 0x0D, -1, -1, -1, -1, 0x5D, 0xC3};
	static const int16_t cf_save_local[] = {0xC7, 0x40, 0x02, 0x03, 0x00, 0x02, 0x00, 0x8A, 0x15, -1, -1, -1, -1, 0x88,
	                     0x50, 0x06};
	static const int16_t cf_save_actions[] = {0x68, -1, -1, -1, -1, 0x6A, 0x20, 0x52, 0x6A, 0x01, 0xC7, 0x05, -1, -1,
	                     -1, -1, 0x00, 0x00, 0x00, 0x00, 0x89, 0x15, -1, -1, -1, -1};
	static const int16_t cf_save_global[] = {0xC7, 0x04, 0x70, 0x0B, 0x00, 0x03, 0x00, 0x8B, 0x15, -1, -1, -1, -1, 0x89,
	                     0x54, 0x70, 0x04, 0x8B, 0x15, -1, -1, -1, -1, 0x89, 0x54, 0x70, 0x08, 0x8B, 0x15, -1, -1, -1,
	                     -1, 0x89, 0x54, 0x70, 0x0C, 0x8B, 0x15, -1, -1, -1, -1, 0x89, 0x54, 0x70, 0x10, 0x66, 0x8B,
	                     0x15, -1, -1, -1, -1, 0x66, 0x89, 0x54, 0x70, 0x14, 0x83, 0xC6, 0x0B};
	static const int16_t cf_load_global[] = {0x8B, 0x4C, 0x46, 0x02, 0x89, 0x0D, -1, -1, -1, -1, 0x8B, 0x4C, 0x46, 0x06,
	                     0x89, 0x0D, -1, -1, -1, -1, 0x8B, 0x4C, 0x46, 0x0A, 0x89, 0x0D, -1, -1, -1, -1, 0x8B, 0x4C,
	                     0x46, 0x0E, 0x89, 0x0D, -1, -1, -1, -1, 0x66, 0x8B, 0x44, 0x46, 0x12, 0x03, 0xFA, 0x66, 0xA3,
	                     -1, -1, -1, -1};
	static const int16_t cf_load_local[] = {0x8A, 0x4C, 0x46, 0x02, 0x03, 0xFA, 0x88, 0x0D, -1, -1, -1, -1};
	static const int16_t cf_load_actions[] = {0x0F, 0xB7, 0x5C, 0x46, 0x02, 0x8B, 0xD3, 0xC1, 0xE2, 0x05, 0x52, 0x8D,
	                     0x44, 0x46, 0x04, 0x50, 0x68, -1, -1, -1, -1};
	static const int16_t cf_init_level[] = {0xA1, -1, -1, -1, -1, 0x53, 0x33, 0xDB, 0x56, 0x57, 0x88, 0x1D, -1, -1, -1,
	                     -1};
	static const int16_t cf_level_reset[] = {0x89, 0x1D, -1, -1, -1, -1, 0x66, 0x89, 0x1D, -1, -1, -1, -1, 0xC7, 0x05,
	                     -1, -1, -1, -1, 0xFF, 0xFF, 0xFF, 0xFF, 0xC7, 0x05, -1, -1, -1, -1, 0xFF, 0xFF, 0xFF, 0xFF,
	                     0xC7, 0x05, -1, -1, -1, -1, 0xFF, 0xFF, 0xFF, 0xFF};
	static const int16_t cf_flip_dispatch[] = {0x0F, 0xB7, 0x4D, 0x08, 0x8D, 0x41, 0xFF, 0x56, 0x8B, 0x35, -1, -1, -1,
	                     -1, 0x83, 0xF8, 0x07, 0x0F, 0x87, -1, -1, -1, -1, 0xFF, 0x24, 0x85, -1, -1, -1, -1};
	static const int16_t cf_flip2[] = {0x8B, 0x4D, 0x0C, 0x66, 0x83, 0xF9, 0x71, 0x76, 0x16, 0x8B, 0x45, 0x10, 0xB9,
	                     0xFF, 0xFF, 0x00, 0x00, 0x50, 0xE8, -1, -1, -1, -1, 0x83, 0xC4, 0x04, 0xE9, -1, -1, -1, -1,
	                     0x8B, 0x45, 0x10, 0x81, 0xC1, 0x00, 0x01, 0x00, 0x00};
	static const int16_t cf_flip3[] = {0x8B, 0x4D, 0x0C, 0xBA, 0xE7, 0x00, 0x00, 0x00, 0x66, 0x3B, 0xCA, 0x76, 0x16,
	                     0x8B, 0x45, 0x10, 0xB9, 0xFF, 0xFF, 0x00, 0x00, 0x50, 0xE8, -1, -1, -1, -1, 0x83, 0xC4, 0x04,
	                     0xE9, -1, -1, -1, -1, 0x8B, 0x45, 0x10, 0x81, 0xC1, 0x72, 0x01, 0x00, 0x00};
	static const int16_t cf_flip5[] = {0xF6, 0x45, 0x0C, 0x02, 0x74, 0x0C, 0xC6, 0x05, -1, -1, -1, -1, 0x01, 0xE9, -1,
	                     -1, -1, -1, 0xC6, 0x05, -1, -1, -1, -1, 0x01};
	static const int16_t cf_flip7[] = {0x8A, 0x45, 0x0C, 0xB1, 0x01, 0xA8, 0x02, 0x74, 0x14, 0x84, 0xC1, 0x74, 0x08,
	                     0x88, 0x0D, -1, -1, -1, -1, 0xEB, 0x5D, 0x88, 0x0D, -1, -1, -1, -1, 0xEB, 0x55, 0x84, 0xC1,
	                     0x74, 0x08, 0x88, 0x0D, -1, -1, -1, -1, 0xEB, 0x49, 0x88, 0x0D, -1, -1, -1, -1};
	static const int16_t cf_thrown[] = {0x8B, 0x75, 0x0C, 0x66, 0x8B, 0x46, 0x3C, 0xB9, 0xFF, 0x7F, 0x00, 0x00, 0x66,
	                     0x23, 0xC1, 0x0F, 0xB7, 0xC0, 0x66, 0x85, 0xC0, 0x0F, 0x84, -1, -1, -1, -1, 0x3B, 0x05, 0xAA,
	                     0xF0, 0x42, 0x00, 0x0F, 0x83, -1, -1, -1, -1, 0x0F, 0xBF, 0x46, 0x18, 0x8B, 0x0D, -1, -1, -1,
	                     -1, 0x69, 0xC0, 0x94, 0x00, 0x00, 0x00, 0x8B, 0x91, 0x4A, 0x34, 0x19, 0x00, 0x8B, 0x4A, 0x04,
	                     0xF6, 0x44, 0x08, 0x4E, 0x01, 0x74, -1, 0x80, 0x3D, -1, -1, -1, -1, 0x00, 0x74, -1, 0xF7, 0x46,
	                     0x3C, 0x00, 0x80, 0x00, 0x00};
	static const int16_t cf_lara_hand[] = {0x0F, 0xB7, 0x05, 0xE6, 0xDE, 0x80, 0x00, 0x56, 0x8B, 0x75, 0x0C, 0x66, 0x85,
	                     0xC0, 0x0F, 0x84, -1, -1, -1, -1, 0x3B, 0x05, 0xAA, 0xF0, 0x42, 0x00, 0x0F, 0x83, -1, -1, -1,
	                     -1, 0x8D, 0x4D, 0xF0, 0x6A, 0x0E, 0x51, 0xBA, 0x90, 0xD8, 0x41, 0x00, 0xC7, 0x45, 0xF0, 0x0B,
	                     0x00, 0x00, 0x00, 0xC7, 0x45, 0xF4, 0x20, 0x00, 0x00, 0x00, 0xC7, 0x45, 0xF8, 0x29, 0x00, 0x00,
	                     0x00};
	static const int16_t cf_lara_lit[] = {0x80, 0x3D, -1, -1, -1, -1, 0x00, 0x74, -1, 0x8B, 0x15, -1, -1, -1, -1, 0x8B,
	                     0x82, 0x4A, 0x34, 0x19, 0x00, 0x8B, 0x88, 0x98, 0x00, 0x00, 0x00, 0x66, 0x83, 0x39, 0x00, 0x0F,
	                     0x84};
	const CfPiece pieces[] = {
		{"init_program", cf_init_program, sizeof(cf_init_program) / 2, {{8, 0x0}}, 1},
		{"set_slot", cf_set_slot, sizeof(cf_set_slot) / 2, {{21, 0xa}, {30, 0x8}, {43, 0x6}, {52, 0x4}, {65, 0x2}, {74, 0x0}}, 6},
		{"save_local", cf_save_local, sizeof(cf_save_local) / 2, {{9, 0x12}}, 1},
		{"save_actions", cf_save_actions, sizeof(cf_save_actions) / 2, {{1, 0x1b}, {12, 0x17}, {22, 0x13}}, 3},
		{"save_global", cf_save_global, sizeof(cf_save_global) / 2, {{9, 0x0}, {19, 0x4}, {29, 0x8}, {39, 0xc}, {50, 0x10}}, 5},
		{"load_global", cf_load_global, sizeof(cf_load_global) / 2, {{6, 0x0}, {16, 0x4}, {26, 0x8}, {36, 0xc}, {49, 0x10}}, 5},
		{"load_local", cf_load_local, sizeof(cf_load_local) / 2, {{8, 0x12}}, 1},
		{"load_actions", cf_load_actions, sizeof(cf_load_actions) / 2, {{17, 0x1b}}, 1},
		{"init_level", cf_init_level, sizeof(cf_init_level) / 2, {{1, 0x13}, {12, 0x12}}, 2},
		{"level_reset", cf_level_reset, sizeof(cf_level_reset) / 2, {{2, 0xc}, {9, 0x10}, {15, 0x0}, {25, 0x4}, {35, 0x8}}, 5},
		{"flip_dispatch", cf_flip_dispatch, sizeof(cf_flip_dispatch) / 2, {}, 0},
		{"flip2", cf_flip2, sizeof(cf_flip2) / 2, {}, 0},
		{"flip3", cf_flip3, sizeof(cf_flip3) / 2, {}, 0},
		{"flip5", cf_flip5, sizeof(cf_flip5) / 2, {{8, 0xd}, {20, 0xc}}, 2},
		{"flip7", cf_flip7, sizeof(cf_flip7) / 2, {{15, 0x11}, {23, 0x10}, {35, 0xf}, {43, 0xe}}, 4},
		{"thrown", cf_thrown, sizeof(cf_thrown) / 2, {{73, 0x11}}, 1},
		{"lara_hand", cf_lara_hand, sizeof(cf_lara_hand) / 2, {}, 0},
		{"lara_lit", cf_lara_lit, sizeof(cf_lara_lit) / 2, {{2, 0xf}}, 1},
	};
	std::vector<uint8_t> dll;
	bool known = NGPluginReadDll(CF_DLL, dll) && dll.size() == 28160;
	uint32_t g = 0;
	for (const CfPiece &p : pieces) {
		if (!known) {
			break;
		}
		const int64_t at = CfFindOnce(dll, p.pat, p.n);
		if (at < 0) {
			known = false;
			break;
		}
		if (p.pat == cf_init_program) {
			g = CfAddress(dll, at, 8);
		}
		for (int32_t i = 0; i < p.addrs; i++) {
			if (g == 0 || CfAddress(dll, at, p.addr[i].at) != g + p.addr[i].rel) {
				known = false;
			}
		}
	}
	if (!known) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
		      "Plugin_ChocolateFanFlareSFX: %s is a build the port has not read - its flare sounds, flipeffects and chunk "
		      "0x8046 are left out",
		      CF_DLL);
		return false;
	}
	cf_known = 1;
	NGLog(NG_LOG_TYPE_PRINT,
	      "Plugin_ChocolateFanFlareSFX: its flipeffects 1-8 and the sounds and bubbles of a flare in Lara's hand and thrown; "
	      "savegame data in TRNG's chunk 0x8046 as plugin %d (the six sounds and five switches)",
	      NGTrngPluginNumber(CF_DLL));
	return true;
}

bool CfDeclared() {
	for (int32_t i = 0; i < MAX_NG_PLUGINS; i++) {
		const char *name = NGGetPluginString((int16_t)i);
		if (name && strstr(name, "ChocolateFanFlareSFX")) {
			return true;
		}
	}
	return false;
}

// CB_SLOT_CONTROL on FLARE_ITEM (0x10001860), CBT_AFTER: the stock control first.
void CfFlareControl(int16_t item_number) {
	FlareControl(item_number);

	ITEM_INFO *item = &items[item_number];
	if (item->object_number != FLARE_ITEM) {
		return;
	}
	const uint32_t data = (uint32_t)(size_t)item->data;
	const int32_t age = (int32_t)(data & 0x7fff);
	if (!age || age >= CfFlareLife()) {
		return;
	}
	if (room[item->room_number].flags & ROOM_UNDERWATER) {
		if (cf_global[CF_LIT_ONLY + 3] && !(data & 0x8000)) {
			return;
		}
		if (CfSound(5) != CF_NONE) {
			SoundEffect(CfSound(5), &item->pos, SFX_WATER);
			if (CfDebug()) {
				fprintf(stderr, "T4P_DEBUG_CFFSFX: thrown flare %d (age %d) under water -> sound %u\n", item_number, age,
				        (uint32_t)CfSound(5));
			}
		}
		if (cf_global[CF_BUBBLES_THROWN] && GetRandomControl() < 0x4000) {
			CreateBubble(&item->pos, item->room_number, 8, 7);
			if (CfDebug()) {
				fprintf(stderr, "T4P_DEBUG_CFFSFX: thrown flare %d -> a bubble\n", item_number);
			}
		}
	} else {
		if (cf_global[CF_LIT_ONLY + 2] && !(data & 0x8000)) {
			return;
		}
		if (CfSound(4) != CF_NONE) {
			SoundEffect(CfSound(4), &item->pos, SFX_DEFAULT);
			if (CfDebug()) {
				fprintf(stderr, "T4P_DEBUG_CFFSFX: thrown flare %d (age %d) dry -> sound %u\n", item_number, age,
				        (uint32_t)CfSound(4));
			}
		}
	}
}

void CfDebugWords(const char *what, const uint16_t *words, int32_t count, bool hub_block) {
	fprintf(stderr, "CFFSFX_SAVEDATA: %s plugin %u%s, %d words:", what, (uint32_t)words[0], hub_block ? " (hub block)" : "",
	        count);
	for (int32_t i = 1; i < count; i++) {
		fprintf(stderr, " %04x", (uint32_t)words[i]);
	}
	fprintf(stderr, "\n");
	fflush(stderr);
}

} // namespace

bool NGChocolateFanFlareSFXPresent() {
	return CfPresent();
}

bool NGChocolateFanFlareSFXFlipEffect(int32_t flip_number, int32_t timer, int32_t extra) {
	if (!CfPresent()) {
		return false;
	}
	const uint16_t t = (uint16_t)timer;
	switch (flip_number) {
	case 1:
		CfSetSlot(t <= 0xff ? t : CF_NONE, (uint8_t)extra);
		return true;
	case 2:
		CfSetSlot(t <= 0x71 ? (uint16_t)(t + 0x100) : CF_NONE, (uint8_t)extra);
		return true;
	case 3:
		CfSetSlot(t <= 0xe7 ? (uint16_t)(t + 0x172) : CF_NONE, (uint8_t)extra);
		return true;
	case 4:
		CfSetSlot(CF_NONE, (uint8_t)t); // the slot the TIMER names
		return true;
	case 5:
	case 6:
		CfSetByte((t & 2) ? CF_BUBBLES_THROWN : CF_BUBBLES_LARA, flip_number == 5 ? 1 : 0,
		          (t & 2) ? "bubbles from a thrown flare" : "bubbles from Lara's flare");
		return true;
	case 7:
	case 8: {
		static const char *const names[4] = {"Lara's flare dry only while it gives light",
		                                     "Lara's flare under water only while it gives light",
		                                     "a thrown flare dry only while it gives light",
		                                     "a thrown flare under water only while it gives light"};
		CfSetByte(CF_LIT_ONLY + (t & 3), flip_number == 7 ? 1 : 0, names[t & 3]);
		return true;
	}
	default:
		return false;
	}
}

void NGChocolateFanFlareSFXSetup() {
	CfLevelStart(); // cbInitLoadNewLevel, before a savegame's or a hub block's data
	cf_active = false;
	if (!CfPresent() || !CfDeclared()) {
		return;
	}
	cf_active = true;
	objects[FLARE_ITEM].control = CfFlareControl;
	if (CfDebug()) {
		fprintf(stderr, "T4P_DEBUG_CFFSFX: FLARE_ITEM's control followed by Plugin_ChocolateFanFlareSFX's\n");
	}
}

// CB_LARA_CONTROL (0x10001960), CBT_AFTER.
void NGChocolateFanFlareSFXLaraControl(ITEM_INFO *lara_item) {
	if (!cf_active) {
		return;
	}
	const int32_t age = (uint16_t)lara.flare_age;
	if (CfAgeDebug() && age) {
		fprintf(stderr, "T4P_DEBUG_CFFSFX_AGE: gc=%u flare_age=%d lit=%d\n", (uint32_t)GlobalCounter, age,
		        (int32_t)lara.left_arm.flash_gun);
	}
	if (!age || age >= CfFlareLife()) {
		return;
	}
	// The flare's place in her left hand, and the room there (from hers).
	PHD_VECTOR pos;
	pos.x = 11;
	pos.y = 32;
	pos.z = 41;
	GetLaraJointPos(&pos, LMX_HAND_L);
	int16_t room_number = lara_item->room_number;
	GetFloor(pos.x, pos.y, pos.z, &room_number);
	PHD_3DPOS at = {pos.x, pos.y, pos.z, 0, 0, 0};
	if (room[room_number].flags & ROOM_UNDERWATER) {
		if (age == 2 && CfSound(1) != CF_NONE) {
			SoundEffect(CfSound(1), &at, SFX_WATER);
			if (CfDebug()) {
				fprintf(stderr, "T4P_DEBUG_CFFSFX: Lara's flare lit under water -> sound %u\n", (uint32_t)CfSound(1));
			}
		}
		if (cf_global[CF_LIT_ONLY + 1] && !lara.left_arm.flash_gun) {
			return;
		}
		if (CfSound(3) != CF_NONE) {
			SoundEffect(CfSound(3), &at, SFX_WATER);
			if (CfDebug()) {
				fprintf(stderr, "T4P_DEBUG_CFFSFX: Lara's flare (age %d) under water -> sound %u\n", age, (uint32_t)CfSound(3));
			}
		}
		if (cf_global[CF_BUBBLES_LARA] && GetRandomControl() < 0x4000) {
			CreateBubble(&at, room_number, 8, 7);
			if (CfDebug()) {
				fprintf(stderr, "T4P_DEBUG_CFFSFX: Lara's flare -> a bubble in room %d\n", (int32_t)room_number);
			}
		}
	} else {
		if (age == 2 && CfSound(0) != CF_NONE) {
			SoundEffect(CfSound(0), &at, SFX_DEFAULT);
			if (CfDebug()) {
				fprintf(stderr, "T4P_DEBUG_CFFSFX: Lara's flare lit dry -> sound %u\n", (uint32_t)CfSound(0));
			}
		}
		if (cf_global[CF_LIT_ONLY + 0] && !lara.left_arm.flash_gun) {
			return;
		}
		if (CfSound(2) != CF_NONE) {
			SoundEffect(CfSound(2), &at, SFX_DEFAULT);
			if (CfDebug()) {
				fprintf(stderr, "T4P_DEBUG_CFFSFX: Lara's flare (age %d) dry -> sound %u\n", age, (uint32_t)CfSound(2));
			}
		}
	}
}

int32_t NGChocolateFanFlareSFXNumber() {
	return NGTrngPluginNumber(CF_DLL);
}

bool NGChocolateFanFlareSFXDataWritable() {
	return CfPresent();
}

int32_t NGChocolateFanFlareSFXDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global) {
	if (!CfPresent()) {
		return 0;
	}
	std::vector<uint16_t> w;
	w.push_back((uint16_t)NGChocolateFanFlareSFXNumber());
	if (with_local) {
		w.push_back(3); // LOCAL: the template's byte, and 0 for the heap's
		w.push_back(2);
		w.push_back(cf_local);
		w.push_back(3); // the progressive actions: none (the plugin makes none)
		w.push_back(1);
		w.push_back(0);
	}
	if (with_global) {
		w.push_back(2 + CF_GLOBAL_BYTES / 2); // GLOBAL: the six sounds, the bubbles, the four switches
		w.push_back(3);
		for (int32_t i = 0; i < CF_GLOBAL_BYTES; i += 2) {
			w.push_back((uint16_t)(cf_global[i] | (cf_global[i + 1] << 8)));
		}
	}
	w.push_back(0); // AddTokenFinalSequence
	w.push_back(0);
	if ((int32_t)w.size() > max_words) {
		return 0;
	}
	memcpy(out, w.data(), w.size() * sizeof(uint16_t));
	if (CfSaveDebug()) {
		CfDebugWords(with_local ? (with_global ? "written (LOCAL GLOBAL)" : "written (LOCAL)") : "written (GLOBAL)", w.data(),
		             (int32_t)w.size(), false);
	}
	return (int32_t)w.size();
}

bool NGReadChocolateFanFlareSFXData(const uint16_t *words, int32_t count, bool hub_block) {
	if (!CfPresent() || count < 1 || words[0] != (uint16_t)NGChocolateFanFlareSFXNumber()) {
		return false; // TRNG hands a chunk to a plugin by its number alone
	}
	std::vector<NGPluginTokenRef> toks;
	if (!NGPluginParseTokens(words, count, toks)) {
		return false;
	}
	int32_t local = -1;
	const uint16_t *global = NULL;
	for (const NGPluginTokenRef &t : toks) {
		switch (t.tag) {
		case 2:
			if (t.bytes != 2) {
				return false; // its one byte in a one-word token
			}
			local = t.data[0] & 0xff;
			break;
		case 1:
			if (t.bytes != 2 || t.data[0] != 0) {
				return false; // the plugin never makes a progressive action
			}
			break;
		case 3:
			if (t.bytes != CF_GLOBAL_BYTES) {
				return false; // the plugin copies 18 bytes whatever the token holds
			}
			global = t.data;
			break;
		default:
			return false;
		}
	}
	if (local < 0 && !global) {
		return false;
	}
	if (CfSaveDebug()) {
		CfDebugWords("read", words, count, hub_block);
	}
	if (local >= 0) {
		cf_local = (uint8_t)local;
	}
	if (global) {
		for (int32_t i = 0; i < CF_GLOBAL_BYTES / 2; i++) {
			cf_global[2 * i] = (uint8_t)(global[i] & 0xff);
			cf_global[2 * i + 1] = (uint8_t)(global[i] >> 8);
		}
		char sounds[80];
		int32_t n = 0;
		for (int32_t s = 0; s < 6; s++) {
			const uint16_t v = CfSound(s);
			n += v == CF_NONE ? snprintf(sounds + n, sizeof(sounds) - n, "%snone", s ? " " : "")
			                  : snprintf(sounds + n, sizeof(sounds) - n, "%s%u", s ? " " : "", (uint32_t)v);
		}
		NGLog(NG_LOG_TYPE_PRINT,
		      "Plugin_ChocolateFanFlareSFX: chunk 0x8046%s - sounds (Lara's flare lit dry / water, burning dry / water, thrown "
		      "dry / water) %s; bubbles Lara's %u, thrown %u; only while it gives light %u%u%u%u",
		      hub_block ? " (hub block)" : "", sounds, (uint32_t)cf_global[CF_BUBBLES_LARA],
		      (uint32_t)cf_global[CF_BUBBLES_THROWN], (uint32_t)cf_global[CF_LIT_ONLY], (uint32_t)cf_global[CF_LIT_ONLY + 1],
		      (uint32_t)cf_global[CF_LIT_ONLY + 2], (uint32_t)cf_global[CF_LIT_ONLY + 3]);
	}
	NGLog(NG_LOG_TYPE_PRINT, "Plugin_ChocolateFanFlareSFX: its data read from chunk 0x8046%s, plugin %u (%s)",
	      hub_block ? " (hub block)" : "", (uint32_t)words[0],
	      local >= 0 ? (global ? "LOCAL and GLOBAL" : "LOCAL") : "GLOBAL");
	return true;
}

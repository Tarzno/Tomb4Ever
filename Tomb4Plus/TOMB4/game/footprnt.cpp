#include "../tomb4/pch.h"
#include "footprnt.h"
#include "delstuff.h"
#include "control.h"
#include "sound.h"
#include "objects.h"
#include "../specific/specificfx.h"
#include "../specific/function_table.h"
#include "../specific/3dmath.h"
#include "../specific/function_stubs.h"
#include "../specific/gamemain.h"
#include "../specific/file.h"
#include "lara.h"
#include "../tomb4/tomb4.h"
#include "../tomb4/tomb4plus/t4plus_objects.h"
#include "trng/trng_flep_patches.h"
#include "trng/trng_script_parser.h"
#include "trng/trng.h"
#include "gameflow.h"
#include "trng/trng_cinv_savedata.h"

#define PRINT_HEIGHT_CORRECTION 128 // The maximum difference between the footprint and the floor


// tomb4.exe's VetSfxFootStep (0x4ABF3C), all 16 materials of floor->fx (the
// last two are zero in the exe; this table used to stop at 14).
static int8_t footsounds[16] = { 0, 5, 3, 2, 1, 9, 9, 4, 6, 5, 3, 9, 4, 6, 0, 0 };

FOOTPRINT FootPrint[32];
int32_t FootPrintNum;

// PlugIn_footprints (log 685, decoded from the DLL - identical in every game that
// ships it). In the original engine the stock footprint array is written but
// never drawn: footprints exist ONLY through this plugin. It takes over the
// footstep FX (exe effect_routines[32]): the stock AddFootprint still runs for
// its step sound, then a print goes into the plugin's own list when the floor's
// material has a non-zero lifetime in its per-material table (Customize= CUST 1,
// one record per material; a level with no record makes no prints). Prints are
// drawn after Lara with the material's sprite, draw type, lifetime and fade.
// The list holds up to `max` prints (32; plugin flipeffect 1), oldest dropped.
// Saved in TRNG's chunk 0x8046 as the plugin saves them (log 1111, at the end of
// this file): the prints survive a load, and cross to and from Windows.
struct NG_FOOTPRINT_MATERIAL {
	bool set;
	uint8_t drawtype;
	int16_t slot;
	int16_t frame;
	int16_t life;
	int16_t fade;
	bool conform;
};

#define NG_FOOTPRINT_MATERIALS 14
#define NG_FOOTPRINT_LEVELS 64
#define NG_FOOTPRINT_MAX 256

static NG_FOOTPRINT_MATERIAL ng_fp_table[NG_FOOTPRINT_LEVELS][NG_FOOTPRINT_MATERIALS];

struct NG_PLUGIN_FOOTPRINT {
	int32_t x, y, z;
	int16_t yrot;
	int16_t life;
	int16_t material;
};

static NG_PLUGIN_FOOTPRINT ng_fp[NG_FOOTPRINT_MAX];
static int32_t ng_fp_count;
// The plugin's word (flipeffect 1 stores any 16-bit value; log 1111): the list here
// is capped at NG_FOOTPRINT_MAX on its own, so a larger maximum changes nothing on
// screen - but it is what the plugin saves.
static int32_t ng_fp_max = 32;

static bool NGFootprintsPluginRuns() {
	static int32_t cached_level = -1;
	static bool runs = false;
	if (cached_level != gfCurrentLevel) {
		cached_level = gfCurrentLevel;
		runs = NGLevelPluginIsLoaded("PlugIn_footprints");
	}
	return runs;
}

// Customize= (plugin CUST 1): material, drawtype, slot, frame, life, fade,
// conform. The plugin's own defaults (0x100016D0) for a negative/IGNORE item.
void NGFootprintsRegisterMaterial(int32_t level, const int16_t *items, int32_t count) {
	if (level < 0 || level >= NG_FOOTPRINT_LEVELS || count != 7)
		return;
	const int32_t m = items[0];
	if (m < 0 || m >= NG_FOOTPRINT_MATERIALS)
		return;
	NG_FOOTPRINT_MATERIAL &t = ng_fp_table[level][m];
	t.set = true;
	t.drawtype = items[1] < 0 ? 5 : (uint8_t)items[1];
	t.slot = (items[2] >= 1 && items[2] <= 0x207) ? items[2] : 0x1CF;
	t.frame = items[3] < 0 ? 10 : items[3];
	t.life = items[4] < 0 ? 0x200 : items[4];
	t.fade = items[5] < 0 ? 0x1C : items[5];
	if (t.fade > t.life)
		t.fade = t.life;
	t.conform = items[6] != 0;   // IGNORE (-1) counts as on, as in the plugin
	NGLog(NG_LOG_TYPE_NOTE, "PlugIn_footprints: level %d material %d - drawtype %u, slot %d frame %d, life %d, fade %d, conform %d",
	      level, m, t.drawtype, t.slot, t.frame, t.life, t.fade, (int32_t)t.conform);
}

static void NGFootprintsClear() {
	ng_fp_count = 0;
}

// The plugin's INIT_LOAD_NEW_LEVEL (0x10001470): empty list, max back to 32.
void NGFootprintsResetList() {
	NGFootprintsClear();
	ng_fp_max = 32;
}

// Plugin flipeffects: 1 = max prints = PARAM_BIG_NUMBERS[param] (oldest beyond it
// removed), 2 = remove all prints.
bool NGFootprintsFlipEffect(int32_t flip_number, int32_t param) {
	if (flip_number == 1) {
		if (param >= 0 && param < MAX_NG_BIG_NUMBERS) {
			const int32_t m = current_big_numbers[param].big_number;   // 0x100015cd: the word as it is
			ng_fp_max = m;
			if (ng_fp_count > m) {
				memmove(ng_fp, ng_fp + (ng_fp_count - m), m * sizeof(ng_fp[0]));
				ng_fp_count = m;
			}
		}
		return true;
	}
	if (flip_number == 2) {
		NGFootprintsClear();
		return true;
	}
	return false;
}

void AddFootPrint(ITEM_INFO* item) {
	FOOTPRINT* print;
	FLOOR_INFO* floor;
	PHD_VECTOR pos;
	int16_t room_num;

	pos.x = 0;
	pos.y = 0;
	pos.z = 0;

	if (FXType == SFX_LANDONLY)
		GetLaraJointPos(&pos, LM_LFOOT);
	else
		GetLaraJointPos(&pos, LM_RFOOT);

	room_num = item->room_number;
	if (item->room_number == 0xff)
		return;

	floor = GetFloor(pos.x, pos.y, pos.z, &room_num);

	// FLEP: the footstep table can be repainted (0x4ABF3C), and the "silent on
	// materials 6/5/11" test removed (0x4377FA).
	const NG_FLEP_EXE_PATCHES* flep = NGFlepExePatches();
	const int8_t* steps = flep->footstep_table_patched ? flep->footstep_table : footsounds;

	if (flep->footstep_sound_all_materials || (floor->fx != 6 && floor->fx != 5 && floor->fx != 11))
		SoundEffect(steps[floor->fx & 0xF] + SFX_FOOTSTEPS_MUD, &lara_item->pos, SFX_DEFAULT);

	if (T4P_GETENV("T4P_DEBUG_FOOTPRINTS")) {
		fprintf(stderr, "FOOTPRINT: step on material %d (OnObject=%d) plugin=%d\n",
		        (int32_t)floor->fx, (int32_t)OnObject, (int32_t)NGFootprintsPluginRuns());
		fflush(stderr);
	}

	if (NGFootprintsPluginRuns()) {
		// The plugin's AddFootprintFX (0x10001920), after the stock call above.
		const int32_t m = floor->fx & 0xF;
		if (m >= NG_FOOTPRINT_MATERIALS || gfCurrentLevel < 0 || gfCurrentLevel >= NG_FOOTPRINT_LEVELS)
			return;
		const NG_FOOTPRINT_MATERIAL &t = ng_fp_table[gfCurrentLevel][m];
		if (!t.set || t.life <= 0 || OnObject)
			return;
		if (ng_fp_count >= NG_FOOTPRINT_MAX) {
			memmove(ng_fp, ng_fp + 1, (NG_FOOTPRINT_MAX - 1) * sizeof(ng_fp[0]));
			ng_fp_count--;
		}
		NG_PLUGIN_FOOTPRINT &p = ng_fp[ng_fp_count++];
		p.x = pos.x;
		p.y = GetHeight(floor, pos.x, pos.y, pos.z);
		p.z = pos.z;
		p.yrot = item->pos.y_rot;
		p.life = t.life;
		p.material = (int16_t)m;
		if (T4P_GETENV("T4P_DEBUG_FOOTPRINTS")) {
			fprintf(stderr, "FOOTPRINT: plugin print material=%d life=%d at (%d,%d,%d) count=%d/%d\n",
			        m, t.life, p.x, p.y, p.z, ng_fp_count, ng_fp_max);
			fflush(stderr);
		}
		if (ng_fp_count > ng_fp_max) {
			const int32_t drop = ng_fp_count - ng_fp_max;
			memmove(ng_fp, ng_fp + drop, ng_fp_max * sizeof(ng_fp[0]));
			ng_fp_count = ng_fp_max;
		}
		return;
	}

	if (floor->fx < 3 && !OnObject) {
		print = &FootPrint[FootPrintNum];
		print->x = pos.x;
		print->y = GetHeight(floor, pos.x, pos.y, pos.z);
		print->z = pos.z;
		print->YRot = item->pos.y_rot;
		print->Active = HALF_BLOCK_SIZE;
		FootPrintNum = (FootPrintNum + 1) & 0x1F;
	}
}

// One footprint triangle at (x, y, z) facing yrot: the stock shape, tinted grey
// `col`, textured with frame `frame` of sprite slot `slot`. `conform` lays each
// corner on the floor beneath it (within PRINT_HEIGHT_CORRECTION).
static void DrawOneFootPrint(int32_t px, int32_t py, int32_t pz, int16_t yrot, int32_t col,
                             int16_t slot, int16_t frame, uint16_t drawtype, bool conform) {
	SPRITESTRUCT* sprite;
	GFXTLVERTEX* v;
	PHD_VECTOR pos[3];
	TEXTURESTRUCT tex;
	float u1, v1, u2, v2;
	int32_t x, z, x1, y1, z1, x2, y2, z2, x3, y3, z3;
	int16_t room_number;

	v = MyVertexBuffer;

	pos[0].x = 0;
	pos[0].z = -QUARTER_CLICK_SIZE;
	pos[1].x = -HALF_CLICK_SIZE;
	pos[1].z = QUARTER_CLICK_SIZE;
	pos[2].x = HALF_CLICK_SIZE;
	pos[2].z = QUARTER_CLICK_SIZE;

	phd_PushUnitMatrix();
	phd_TranslateRel(px, py, pz);
	phd_RotY(yrot);

	for (int32_t j = 0; j < 3; j++) {
		pos[j].y = 0;
		if (!conform)
			continue;
		x = int32_t(pos[j].x * mMXPtr[M00] + pos[j].z * mMXPtr[M02] + mMXPtr[M03]);
		z = int32_t(pos[j].x * mMXPtr[M20] + pos[j].z * mMXPtr[M22] + mMXPtr[M23]);
		room_number = lara_item->room_number;
		pos[j].y = GetHeight(GetFloor(x, py, z, &room_number), x, py, z) - py;

		if (abs(pos[j].y) > PRINT_HEIGHT_CORRECTION)
			pos[j].y = 0;
	}

	phd_PopMatrix();

	phd_PushMatrix();
	phd_TranslateAbs(px, py - 16, pz);
	phd_RotY(yrot);

	ProjectTriPoints(&pos[0], x1, y1, z1);
	ProjectTriPoints(&pos[1], x2, y2, z2);
	ProjectTriPoints(&pos[2], x3, y3, z3);

	phd_PopMatrix();
	setXYZ3(v, x1, y1, z1, x2, y2, z2, x3, y3, z3, clipflags);

	for (int32_t j = 0; j < 3; j++) {
		v[j].color = RGBA(col, col, col, 0xFF);
		v[j].specular = 0xFF000000;
	}

	sprite = &spriteinfo[objects[slot].mesh_index + frame];
	tex.drawtype = drawtype;
	tex.flag = 0;
	tex.tpage = sprite->tpage;
	u1 = sprite->x1;
	u2 = sprite->x2;
	v1 = sprite->y1;
	v2 = sprite->y2;
	tex.u1 = u1;
	tex.v1 = v1;	//top left
	tex.u2 = u2;
	tex.v2 = v1;	//top right
	tex.u3 = u1;
	tex.v3 = v2;	//bottom left
	AddTriSorted(v, 0, 1, 2, &tex, 1);
}

void S_DrawFootPrints() {
	FOOTPRINT* print;
	int32_t col;

	if (NGFootprintsPluginRuns()) {
		// The plugin's LARA_DRAW (after) handler 0x10001AB0: age, fade, draw, drop.
		const NG_FOOTPRINT_MATERIAL *table = (gfCurrentLevel >= 0 && gfCurrentLevel < NG_FOOTPRINT_LEVELS)
			? ng_fp_table[gfCurrentLevel] : nullptr;
		int32_t kept = 0;
		for (int32_t i = 0; i < ng_fp_count; i++) {
			NG_PLUGIN_FOOTPRINT p = ng_fp[i];
			p.life--;
			if (table && tomb4.footprints && p.life > 0) {
				const NG_FOOTPRINT_MATERIAL &t = table[p.material];
				col = (t.fade > 0 && p.life < t.fade) ? p.life * 0x70 / t.fade : 0x70;
				const int16_t slot = t.slot == 0x1CF ? T4PlusGetDefaultSpritesSlotID() : t.slot;
				DrawOneFootPrint(p.x, p.y, p.z, p.yrot, col, slot, t.frame, t.drawtype, t.conform);
			}
			if (p.life > 0 && tomb4.footprints)
				ng_fp[kept++] = p;
		}
		ng_fp_count = kept;
		return;
	}

	for (int32_t i = 0; i < 32; i++) {
		print = &FootPrint[i];

		if (print->Active) {
			if (!tomb4.footprints) {
				print->Active = 0;
				continue;
			}

			print->Active--;

			if (print->Active < 29)
				col = print->Active << 2;
			else
				col = 112;

			DrawOneFootPrint(print->x, print->y, print->z, print->YRot, col,
			                 T4PlusGetDefaultSpritesSlotID(), 10, 5, true);
		}
	}
}

// ---------------------------------------------------------------------------
// TRNG's chunk 0x8046 (log 1111; docs/trng_savegame_format.md, "PlugIn_footprints'
// chunk"): what the plugin's cbSaveMyData (0x10001090) writes and cbLoadMyData
// (0x10001260) reads, in the one build every installed game ships (md5 e2eb1604):
//   LOCAL (tag 2): the maximum (a word: 32 from each level's start, flipeffect 1),
//     then every print of the list, oldest first, 18 bytes each - x, y, z (int32),
//     y rotation, the frames left, the material. Of the last word the plugin sets
//     only the low four bits (AddFootprintFX 0x10001a07); the rest is its stack's.
//   progressive actions (tag 1): none - no code of the plugin makes one: {3, 1, 0}.
//   GLOBAL (tag 3): a one-byte struct no code writes, as {3, 3, byte}; the plugin
//     writes the byte into a fresh allocation, so the word's high byte is the heap's.
// A savegame carries both, a hub's level block LOCAL, the Lara block GLOBAL. The load
// APPENDS the prints to the list cbInitLoadNewLevel (0x10001470) has emptied - here
// ClearFootPrints - and takes the maximum: a level's prints come back when Lara
// returns to it in a hub.
// ---------------------------------------------------------------------------

static const char* const FOOTPRINTS_DLL = "PlugIn_footprints.dll";
enum { FP_RECORD_BYTES = 18, FP_RECORD_WORDS = FP_RECORD_BYTES / 2 };
static int32_t fp_savedata = -1; // -1 unread, 0 no plugin or a build the port does not know, 1 the known layout

static bool FootprintSaveDataDebug() {
	return T4P_GETENV("T4P_DEBUG_FOOTPRINT_SAVEDATA") != NULL;
}

int32_t NGFootprintsPluginNumber() {
	return NGTrngPluginNumber(FOOTPRINTS_DLL);
}

bool NGFootprintsPluginDataWritable() {
	if (fp_savedata >= 0) {
		return fp_savedata > 0;
	}
	fp_savedata = 0;
	if (!ng_script_is_trng || NGFootprintsPluginNumber() <= 0) {
		return false;
	}
	// cbSaveMyData: mov eax,[count]; lea edx,[eax+eax*8]; lea eax,[edx+edx+2] (18 n + 2 bytes);
	// the copy of a node's x, y, z, the rotation and life as a dword, the material word, add ecx,12h;
	// lea edx,[ecx+ecx+2]; push edx; push 10000h; push 2; call AddNGToken; the actions as
	// push 20h; push edx; push 1; GLOBAL inline: mov [eax+esi*2],00030003h; mov dl,[Global];
	// mov [eax+esi*2+4],dl; add esi,3. cbLoadMyData: mov dx,[eax]; add ecx,eax; lea edi,[eax+2];
	// mov [max],dx, and add edi,12h.
	static const int16_t local_size[] = {0xA1, -1, -1, -1, -1, 0x8D, 0x14, 0xC0, 0x8D, 0x44, 0x12, 0x02};
	static const int16_t copy[] = {0x8B, 0x50, 0x08, 0x89, 0x11, 0x8B, 0x50, 0x0C, 0x89, 0x51, 0x04, 0x8B, 0x50, 0x10, 0x89, 0x51, 0x08, 0x8B,
	                               0x50, 0x14, 0x89, 0x51, 0x0C, 0x66, 0x8B, 0x50, 0x18, 0x66, 0x89, 0x51, 0x10, 0x8B, 0x00, 0x83, 0xC1, 0x12};
	static const int16_t local_push[] = {0x8D, 0x54, 0x09, 0x02, 0x52, 0x68, 0x00, 0x00, 0x01, 0x00, 0x6A, 0x02, 0xE8};
	static const int16_t actions[] = {0x6A, 0x20, 0x52, 0x6A, 0x01};
	static const int16_t global[] = {0xC7, 0x04, 0x70, 0x03, 0x00, 0x03, 0x00, 0x8A, 0x15, -1,
	                                 -1,   -1,   -1,   0x88, 0x54, 0x70, 0x04, 0x83, 0xC6, 0x03};
	static const int16_t load[] = {0x66, 0x8B, 0x10, 0x03, 0xC8, 0x8D, 0x78, 0x02, 0x66, 0x89, 0x15};
	static const int16_t load_step[] = {0x83, 0xC7, 0x12, 0x89, 0x02};
	std::vector<uint8_t> dll;
	const bool known = NGPluginReadDll(FOOTPRINTS_DLL, dll) && NGPluginDllHas(dll, local_size, sizeof(local_size) / 2) &&
	                   NGPluginDllHas(dll, copy, sizeof(copy) / 2) && NGPluginDllHas(dll, local_push, sizeof(local_push) / 2) &&
	                   NGPluginDllHas(dll, actions, sizeof(actions) / 2) && NGPluginDllHas(dll, global, sizeof(global) / 2) &&
	                   NGPluginDllHas(dll, load, sizeof(load) / 2) && NGPluginDllHas(dll, load_step, sizeof(load_step) / 2);
	if (!known) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
		      "footprints: PlugIn_footprints.dll is a build whose save layout the port does not know - its chunk 0x8046 is neither "
		      "written nor read; the prints on the floor do not survive a load");
		return false;
	}
	fp_savedata = 1;
	NGLog(NG_LOG_TYPE_PRINT,
	      "footprints: savegame data in TRNG's chunk 0x8046 as plugin %d (the maximum and the prints on the floor, %d bytes each)",
	      NGFootprintsPluginNumber(), (int32_t)FP_RECORD_BYTES);
	return true;
}

static void FootprintDebugWords(const char* what, const uint16_t* words, int32_t count, bool hub_block) {
	std::vector<NGPluginTokenRef> toks;
	NGPluginParseTokens(words, count, toks);
	fprintf(stderr, "FOOTPRINT_SAVEDATA: %s plugin %u%s, %d words:", what, (uint32_t)words[0], hub_block ? " (hub block)" : "", count);
	for (const NGPluginTokenRef& t : toks) {
		fprintf(stderr, " {tag %u, %d bytes}", (uint32_t)t.tag, t.bytes);
	}
	fprintf(stderr, "\n");
	for (const NGPluginTokenRef& t : toks) {
		if (t.tag == 3 && t.bytes == 2) {
			fprintf(stderr, "FOOTPRINT_SAVEDATA:   GLOBAL word %#06x\n", (uint32_t)t.data[0]);
		}
		if (t.tag != 2 || t.bytes < 2) {
			continue;
		}
		const int32_t n = (t.bytes - 2) / FP_RECORD_BYTES;
		fprintf(stderr, "FOOTPRINT_SAVEDATA:   maximum %u, %d print(s)\n", (uint32_t)t.data[0], n);
		for (int32_t i = 0; i < n; i++) {
			const uint16_t* r = t.data + 1 + i * FP_RECORD_WORDS;
			auto i32 = [r](int32_t k) { return (int32_t)((uint32_t)r[k] | ((uint32_t)r[k + 1] << 16)); };
			fprintf(stderr, "FOOTPRINT_SAVEDATA:   #%d (%d,%d,%d) yrot %u life %d material word %#06x\n", i, i32(0), i32(2), i32(4),
			        (uint32_t)r[6], (int32_t)(int16_t)r[7], (uint32_t)r[8]);
		}
	}
	fflush(stderr);
}

int32_t NGFootprintsPluginDataWords(uint16_t* out, int32_t max_words, bool with_local, bool with_global) {
	if (!NGFootprintsPluginDataWritable()) {
		return 0;
	}
	std::vector<uint16_t> w;
	w.push_back((uint16_t)NGFootprintsPluginNumber());
	if (with_local) {
		std::vector<uint8_t> local;
		auto put16 = [&local](uint16_t v) {
			local.push_back((uint8_t)(v & 0xff));
			local.push_back((uint8_t)(v >> 8));
		};
		auto put32 = [&put16](int32_t v) {
			put16((uint16_t)((uint32_t)v & 0xffff));
			put16((uint16_t)((uint32_t)v >> 16));
		};
		put16((uint16_t)ng_fp_max);
		for (int32_t i = 0; i < ng_fp_count; i++) {
			const NG_PLUGIN_FOOTPRINT& p = ng_fp[i];
			put32(p.x);
			put32(p.y);
			put32(p.z);
			put16((uint16_t)p.yrot);
			put16((uint16_t)p.life);
			put16((uint16_t)(p.material & 0xf));
		}
		NGPluginAppendToken(w, 2, local);
		w.push_back(3); // the progressive actions: none
		w.push_back(1);
		w.push_back(0);
	}
	if (with_global) {
		w.push_back(3);
		w.push_back(3);
		w.push_back(0); // the struct's byte (cleared at CB_INIT_PROGRAM, 0x10001050), and 0 for the heap's
	}
	w.push_back(0); // AddTokenFinalSequence
	w.push_back(0);
	if ((int32_t)w.size() > max_words) {
		return 0;
	}
	memcpy(out, w.data(), w.size() * sizeof(uint16_t));
	if (FootprintSaveDataDebug()) {
		FootprintDebugWords(with_local ? (with_global ? "write (LOCAL GLOBAL)" : "write (LOCAL)") : "write (GLOBAL)", w.data(),
		                    (int32_t)w.size(), false);
	}
	return (int32_t)w.size();
}

bool NGReadFootprintsPluginData(const uint16_t* words, int32_t count, bool hub_block) {
	if (!NGFootprintsPluginDataWritable() || count < 1) {
		return false;
	}
	// With no print on the floor the chunk has the shape of every empty-struct plugin's ({3,2,w}
	// {3,1,0} {3,3,b}: Video's and ObjectHelper's too, their word 0 where this is the maximum), and
	// TRNG hands a chunk to a plugin by its number alone: footprints' number it must be.
	if (words[0] != (uint16_t)NGFootprintsPluginNumber()) {
		return false;
	}
	std::vector<NGPluginTokenRef> toks;
	if (!NGPluginParseTokens(words, count, toks)) {
		return false;
	}
	const NGPluginTokenRef* local = nullptr;
	bool global = false;
	for (const NGPluginTokenRef& t : toks) {
		switch (t.tag) {
		case 2:
			if (t.bytes < 2 || (t.bytes - 2) % FP_RECORD_BYTES) {
				return false; // the plugin's load would read on past the token
			}
			local = &t;
			break;
		case 1:
			if (t.bytes != 2 || t.data[0] != 0) {
				return false; // the plugin never makes a progressive action
			}
			break;
		case 3:
			if (t.bytes != 2) {
				return false;
			}
			global = true; // its byte means nothing to any code of the plugin
			break;
		default:
			return false;
		}
	}
	if (!local && !global) {
		return false;
	}
	if (FootprintSaveDataDebug()) {
		FootprintDebugWords("read", words, count, hub_block);
	}
	int32_t restored = 0, dropped = 0, pushed_out = 0;
	if (local) {
		ng_fp_max = local->data[0];
		const int32_t n = (local->bytes - 2) / FP_RECORD_BYTES;
		for (int32_t i = 0; i < n; i++) {
			const uint16_t* r = local->data + 1 + i * FP_RECORD_WORDS;
			auto i32 = [r](int32_t k) { return (int32_t)((uint32_t)r[k] | ((uint32_t)r[k + 1] << 16)); };
			const int32_t m = r[8] & 0xf;
			if (m >= NG_FOOTPRINT_MATERIALS) {
				dropped++; // the plugin's table has 14 rows; it can make no print of another material
				continue;
			}
			if (ng_fp_count >= NG_FOOTPRINT_MAX) {
				// The plugin's list has no bound; this one keeps the newest, as AddFootPrint does.
				memmove(ng_fp, ng_fp + 1, (NG_FOOTPRINT_MAX - 1) * sizeof(ng_fp[0]));
				ng_fp_count--;
				pushed_out++;
			}
			NG_PLUGIN_FOOTPRINT& p = ng_fp[ng_fp_count++];
			p.x = i32(0);
			p.y = i32(2);
			p.z = i32(4);
			p.yrot = (int16_t)r[6];
			p.life = (int16_t)r[7];
			p.material = (int16_t)m;
			restored++;
		}
	}
	if (dropped) {
		NGLog(NG_LOG_TYPE_ERROR, "footprints: %d print(s) of the save name a material above 13 - not restored", dropped);
	}
	if (pushed_out) {
		NGLog(NG_LOG_TYPE_NOTE, "footprints: the save holds %d prints; the port's list keeps the newest %d", restored,
		      (int32_t)NG_FOOTPRINT_MAX);
	}
	if (restored || FootprintSaveDataDebug()) {
		NGLog(NG_LOG_TYPE_PRINT, "footprints: its data read from chunk 0x8046%s, plugin %u - %d print(s), maximum %d",
		      hub_block ? " of a hub block" : "", (uint32_t)words[0], restored - pushed_out, ng_fp_max);
	}
	return true;
}

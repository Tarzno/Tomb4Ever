// Plugin_DesertEagle (log 1128) - TRBiohazard's, built from its DLL (no source, no .trg).
//
//   Plugin_DesertEagle.dll  23,552 bytes, md5 de1ceed1.., 2020-09-19 (pdb "Plugin_Daniel\Release\PlugIn_trng.pdb").
//   The script's Plugin= list does not name it; TRNG loads every Plugin*.dll of the folder (number 4 there, as on
//   Windows when the files keep their dates). Undeclared, it has no script record of its own and no trigger can
//   reach it: its flipeffect, action and condition callbacks are the SDK's "has not been handled" warnings, its
//   CUSTOMIZE / PARAMETERS / ASSIGN_SLOT callbacks only store records, CB_INIT_GAME / CB_INIT_OBJECTS /
//   CB_PROGR_ACTION_MINE are the SDK's empty ret (0x10001040). What it does is in three routines:
//
//   cbInitLoadNewLevel 0x100013a0   LOCAL zeroed (its 6 bytes), the progressive actions none.
//   CB_INIT_LEVEL      0x10001050   if LOCAL.init != 1: Get(GET_INVENTORY); LOCAL.init = 1;
//                                   LOCAL.state = (WeaponPistols != 8) - the pistols' carried bits, 8 = ammunition
//                                   bit alone. After a savegame load the saved init (1) skips it.
//   CB_CYCLE_BEGIN     0x100015e0   every frame:
//       Get(GET_INFO_LARA) - its HoldedItem is lara.gun_type while gun_status is LG_READY (or the gun type is the
//         flare), else 0 (the SDK's Get compiled into the DLL, case 8 at 0x10002687);
//       LOCAL.mesh = VetMeshLara[Slot[LARA_HOLSTERS].mesh_index + 8] (see below);
//       state not 0, 1 or 2: recomputed as at the level start; "Pistols %d" / "Last Weapon %d" to TRNG's log;
//       HoldedItem pistols: state 1, meshes[SIX + 8] = meshes[PISTOLS + 8]; uzis: state 2, = meshes[UZIS + 8];
//       state 1 / 2: meshes[SIX + 8] = meshes[PISTOLS + 8] / meshes[UZIS + 8];
//       lara.last_gun_type the revolver: state 1 / 2: meshes[EMPTY + 8] = meshes[PISTOLS + 8] / meshes[UZIS + 8];
//       else the pistols or the uzis: meshes[EMPTY + 8] = LOCAL.mesh.
//     where EMPTY / PISTOLS / UZIS / SIX are LARA_HOLSTERS (13) / _PISTOLS (14) / _UZIS (15) / _SIXSHOOTER (16) and
//     +8 is the holster object's mesh 4, the one DrawLara puts on the LEFT thigh (0x41D57A; delstuff.cpp). In
//     TRBiohazard's levels (all sixteen alike) LARA_HOLSTERS' and LARA_HOLSTERS_SIXSHOOTER's meshes 4 and 8 are
//     EMPTY (0 vertices) and the pistols' / uzis' hold a gun: the revolver is the game's Desert Eagle, and the
//     plugin keeps the pistol (or uzi, whichever Lara last had ready) in the left holster while the Desert Eagle
//     is drawn or holstered; drawing the pistols or uzis empties it again.
//
//   The original's ERROR, corrected here (docs/deliberate-deviations.md): LOCAL.mesh is read through
//   pAdr->VetMeshLara (+0x44: lara.mesh_ptrs, 0x80DF1E, fifteen entries) instead of VetMeshPointer (+0x40: the
//   level's mesh table) - entry 390 + 8, so 0x80E556: bytes 6-9 of the exe's SkinVertNums[28] (BufferLaraVertici,
//   0x80E400), which CreateSkinningData never writes (its hair copy stops at the -1 of index 4, 0x4311CD). So on
//   Windows LOCAL.mesh is always 0, and "restore the empty holster" writes NULL into the mesh table; the exe's
//   phd_PutPolygons returns on a NULL mesh (0x47BB46), and the mesh it should have restored is empty, so nothing
//   different is drawn. The port restores the level's own mesh (taken at the level's first frame) and writes the
//   save's 4 bytes as 0 - what the original writes. A save's value is read and dropped: the plugin overwrites it
//   at its next CB_CYCLE_BEGIN before any use.
//
// Savegame data, TRNG's chunk 0x8046 (cbSaveMyData 0x10001090, cbLoadMyData 0x10001240):
//   {number} {5, 2, state | init << 8, mesh low, mesh high} {3, 1, 0} {3, 3, GLOBAL byte | heap byte << 8} {0, 0}
//   LOCAL first, inline (mov dword [ecx+2],00020005h; mov eax,[0x100063F1]; mov [ecx+6],eax; mov ax,[0x100063F5];
//   mov [ecx+0Ah],ax), then the actions through AddNGToken (none: the plugin makes none), then the template's GLOBAL
//   byte (0x100063F0), which only CB_INIT_PROGRAM's memset and a load set. The load copies 6 LOCAL bytes and the
//   GLOBAL byte whatever the token sizes.
//   MyData 0x100063F0: GLOBAL byte; LOCAL state 0x100063F1, init 0x100063F2, mesh 0x100063F3; the action count
//   0x100063F7, next 0x100063FB, 32-byte records from 0x100063FF.

#include "../../tomb4/pch.h"
#include "trng_deserteagle.h"
#include "trng.h"
#include "trng_cinv_savedata.h"   // NGTrngPluginNumber, NGPluginReadDll, NGPluginDllHas, the token helpers
#include "trng_script_parser.h"
#include "../control.h"
#include "../objects.h"
#include "../lara.h"
#include "../../global/types.h"

#include <cstring>
#include <vector>

namespace {

const char *const DE_DLL = "Plugin_DesertEagle.dll";
const uint32_t DE_DLL_SIZE = 23552;
const int32_t DE_LOCAL_BYTES = 6;

int32_t de_known = -1;      // -1 unread, 0 absent / disabled / another build, 1 the build read
uint8_t de_state = 0;       // LOCAL byte 0: 1 the pistols' holster, 2 the uzis', 0 neither
uint8_t de_init = 0;        // LOCAL byte 1: CB_INIT_LEVEL has run in this level
int16_t *de_empty_mesh = nullptr;   // LARA_HOLSTERS' mesh 4 as the level loaded it (the corrected restore)
bool de_empty_taken = false;

bool DeDebug() {
	return T4P_GETENV("T4P_DEBUG_DESERTEAGLE") != NULL;
}

uint32_t DeAddress(const std::vector<uint8_t> &dll, int64_t at, int32_t offset) {
	const size_t i = (size_t)at + (size_t)offset;
	if (at < 0 || i + 4 > dll.size()) {
		return 0;
	}
	return (uint32_t)dll[i] | ((uint32_t)dll[i + 1] << 8) | ((uint32_t)dll[i + 2] << 16) | ((uint32_t)dll[i + 3] << 24);
}

// The one place the pattern is in the DLL, or -1 (none, or more than one); -1 in the pattern matches any byte.
int64_t DeFindOnce(const std::vector<uint8_t> &dll, const int16_t *pat, size_t n) {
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

bool DeKnown() {
	if (de_known >= 0) {
		return de_known > 0;
	}
	de_known = 0;
	if (!ng_script_is_trng || NGTrngPluginNumber(DE_DLL) <= 0) {
		return false;
	}
	// cbSaveMyData's LOCAL token (0x1000111a) and GLOBAL token (0x100011d6).
	static const int16_t save_local[] = {0xC7, 0x41, 0x02, 0x05, 0x00, 0x02, 0x00, 0xA1, -1,   -1,   -1,   -1,  0x89,
	                                     0x41, 0x06, 0x66, 0xA1, -1,   -1,   -1,   -1,   0x66, 0x89, 0x41, 0x0A};
	static const int16_t save_global[] = {0xC7, 0x04, 0x72, 0x03, 0x00, 0x03, 0x00, 0xA0, -1, -1, -1, -1, 0x88, 0x44, 0x72, 0x04};
	// cbLoadMyData's LOCAL (0x10001299) and GLOBAL (0x1000128e) cases.
	static const int16_t load_local[] = {0x8B, 0x44, 0x4B, 0x04, 0xA3, -1, -1, -1, -1, 0x66,
	                                     0x8B, 0x44, 0x4B, 0x08, 0x66, 0xA3, -1, -1, -1, -1};
	static const int16_t load_global[] = {0x8A, 0x44, 0x4B, 0x04, 0xA2, -1, -1, -1, -1};
	// CB_INIT_LEVEL (0x10001050): cmp byte [init],1; je; Get(GET_INVENTORY); cmp byte [WeaponPistols],8;
	// mov byte [init],1; setne [state]; ret.
	static const int16_t init_level[] = {0x80, 0x3D, -1,   -1,   -1,   -1,   0x01, 0x74, 0x28, 0x8B, 0x0D, -1,   -1,
	                                     -1,   -1,   0x33, 0xD2, 0x6A, 0x00, 0xE8, -1,   -1,   -1,   -1,   0xA1, -1,
	                                     -1,   -1,   -1,   0x83, 0xC4, 0x04, 0x80, 0x38, 0x08, 0xC6, 0x05, -1,   -1,
	                                     -1,   -1,   0x01, 0x0F, 0x95, 0x05, -1,   -1,   -1,   -1,   0xC3};
	// CB_CYCLE_BEGIN's read (0x100015fd): mov eax,[edx+18h]; movzx ecx,word [eax+342h]; mov eax,[edx+44h] (VetMeshLara);
	// mov eax,[eax+ecx*4+20h]; mov ecx,[mesh] - and its restore (0x100017ad) through [esi+40h] (VetMeshPointer).
	static const int16_t cycle_read[] = {0x8B, 0x42, 0x18, 0x0F, 0xB7, 0x88, 0x42, 0x03, 0x00, 0x00, 0x8B,
	                                     0x42, 0x44, 0x8B, 0x44, 0x88, 0x20, 0x8B, 0x0D, -1,   -1,   -1,   -1};
	static const int16_t cycle_restore[] = {0x8B, 0x46, 0x18, 0x8B, 0x4E, 0x40, 0x0F, 0xB7, 0x90, 0x42, 0x03, 0x00,
	                                        0x00, 0xA1, -1,   -1,   -1,   -1,   0x89, 0x44, 0x91, 0x20, 0x5E, 0xC3};
	// cbInitLoadNewLevel (0x100013a0): mov ecx,[count]; xor eax,eax; mov [state..],eax; mov [mesh high],ax.
	static const int16_t init_new_level[] = {0x8B, 0x0D, -1, -1, -1, -1, 0x33, 0xC0, 0xA3, -1, -1, -1, -1, 0x66, 0xA3, -1, -1, -1, -1};
	// CB_INIT_PROGRAM (0x10001016): push 0FC3h ... push <the data> (memset).
	static const int16_t init_program[] = {0x68, 0xC3, 0x0F, 0x00, 0x00, 0xA3, -1,   -1,   -1,   -1,
	                                       0x8B, 0x45, 0x0C, 0x6A, 0x00, 0x68, -1,   -1,   -1,   -1};
	std::vector<uint8_t> dll;
	bool known = NGPluginReadDll(DE_DLL, dll) && dll.size() == DE_DLL_SIZE;
	if (known) {
		const int64_t sl = DeFindOnce(dll, save_local, sizeof(save_local) / 2);
		const int64_t sg = DeFindOnce(dll, save_global, sizeof(save_global) / 2);
		const int64_t ll = DeFindOnce(dll, load_local, sizeof(load_local) / 2);
		const int64_t lg = DeFindOnce(dll, load_global, sizeof(load_global) / 2);
		const int64_t il = DeFindOnce(dll, init_level, sizeof(init_level) / 2);
		const int64_t cr = DeFindOnce(dll, cycle_read, sizeof(cycle_read) / 2);
		const int64_t cs = DeFindOnce(dll, cycle_restore, sizeof(cycle_restore) / 2);
		const int64_t nl = DeFindOnce(dll, init_new_level, sizeof(init_new_level) / 2);
		const int64_t ip = DeFindOnce(dll, init_program, sizeof(init_program) / 2);
		// One struct: GLOBAL at the data's start, then LOCAL's state, init and the 4-byte mesh copy.
		const uint32_t g = DeAddress(dll, ip, 16);
		known = g != 0 && sl >= 0 && sg >= 0 && ll >= 0 && lg >= 0 && il >= 0 && cr >= 0 && cs >= 0 && nl >= 0 &&
		        DeAddress(dll, sg, 8) == g && DeAddress(dll, lg, 5) == g && DeAddress(dll, sl, 8) == g + 1 &&
		        DeAddress(dll, sl, 17) == g + 5 && DeAddress(dll, ll, 5) == g + 1 && DeAddress(dll, ll, 16) == g + 5 &&
		        DeAddress(dll, il, 2) == g + 2 && DeAddress(dll, il, 37) == g + 2 && DeAddress(dll, il, 45) == g + 1 &&
		        DeAddress(dll, cr, 19) == g + 3 && DeAddress(dll, cs, 14) == g + 3 && DeAddress(dll, nl, 9) == g + 1 &&
		        DeAddress(dll, nl, 15) == g + 5;
	}
	if (!known) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "DesertEagle: %s is a build the port has not read - it does not run, and its "
		      "chunk 0x8046 is left out", DE_DLL);
		return false;
	}
	de_known = 1;
	NGLog(NG_LOG_TYPE_PRINT, "DesertEagle: runs (the holstered pistol / uzi on Lara's left thigh while the revolver is in "
	      "use); savegame data in TRNG's chunk 0x8046 as plugin %d (LOCAL: that choice, \"level started\", a mesh copy "
	      "written 0; the template's GLOBAL byte; no progressive action)", NGTrngPluginNumber(DE_DLL));
	return true;
}

bool DeSlotsLoaded() {
	return objects[LARA_HOLSTERS].loaded && objects[LARA_HOLSTERS_PISTOLS].loaded && objects[LARA_HOLSTERS_UZIS].loaded &&
	       objects[LARA_HOLSTERS_SIXSHOOTER].loaded;
}

int16_t *&DeMesh4(int32_t slot) {
	return meshes[objects[slot].mesh_index + 8];
}

void DeDebugWords(const char *what, const uint16_t *words, int32_t count, bool hub_block) {
	fprintf(stderr, "DESERTEAGLE: %s plugin %u%s, %d words:", what, (uint32_t)words[0], hub_block ? " (hub block)" : "", count);
	for (int32_t i = 1; i < count; i++) {
		fprintf(stderr, " %04x", (uint32_t)words[i]);
	}
	fprintf(stderr, "; state %u init %u\n", (uint32_t)de_state, (uint32_t)de_init);
	fflush(stderr);
}

} // namespace

void NGDesertEagleLevelStart() {
	de_state = 0;   // cbInitLoadNewLevel: the 6 LOCAL bytes
	de_init = 0;
	de_empty_mesh = nullptr;   // the new level's own, taken at its first frame
	de_empty_taken = false;
}

void NGDesertEagleInitLevel() {
	if (!DeKnown() || de_init == 1) {
		return;
	}
	de_init = 1;
	de_state = (uint8_t)lara.pistols_type_carried != 8 ? 1 : 0;
	if (DeDebug()) {
		fprintf(stderr, "DESERTEAGLE: CB_INIT_LEVEL - pistols carried 0x%02x, state %u (uzis 0x%02x, revolver 0x%02x, last gun %d)\n",
		        (uint32_t)(uint8_t)lara.pistols_type_carried, (uint32_t)de_state, (uint32_t)(uint8_t)lara.uzis_type_carried,
		        (uint32_t)(uint8_t)lara.sixshooter_type_carried, (int32_t)lara.last_gun_type);
		fflush(stderr);
	}
}

void NGDesertEagleCycleBegin() {
	if (!DeKnown()) {
		return;
	}
	// The SDK's GET_INFO_LARA: HoldedItem is the gun type while it is ready in her hands (or a flare), else 0.
	const int32_t held = (lara.gun_status == LG_READY || lara.gun_type == WEAPON_FLARE) ? lara.gun_type : 0;
	const uint8_t state_was = de_state;
	if (de_state != 0 && de_state != 1 && de_state != 2) {
		de_state = (uint8_t)lara.pistols_type_carried != 8 ? 1 : 0;   // as CB_INIT_LEVEL
	}
	if (held == WEAPON_PISTOLS) {
		de_state = 1;
	}
	if (held == WEAPON_UZI) {
		de_state = 2;
	}
	if (DeDebug() && de_state != state_was) {
		fprintf(stderr, "DESERTEAGLE: frame %d - state %u -> %u (ready in hand: %d)\n", GlobalCounter, (uint32_t)state_was,
		        (uint32_t)de_state, held);
		fflush(stderr);
	}
	// The mesh table: only with the four holster objects in the level (all of TRBiohazard's have them; the DLL does
	// not look).
	if (!meshes || !DeSlotsLoaded()) {
		return;
	}
	if (!de_empty_taken) {
		de_empty_mesh = DeMesh4(LARA_HOLSTERS);
		de_empty_taken = true;
	}
	int16_t *const six_was = DeMesh4(LARA_HOLSTERS_SIXSHOOTER);
	int16_t *const empty_was = DeMesh4(LARA_HOLSTERS);
	if (de_state == 1) {
		DeMesh4(LARA_HOLSTERS_SIXSHOOTER) = DeMesh4(LARA_HOLSTERS_PISTOLS);
	} else if (de_state == 2) {
		DeMesh4(LARA_HOLSTERS_SIXSHOOTER) = DeMesh4(LARA_HOLSTERS_UZIS);
	}
	if (lara.last_gun_type == WEAPON_REVOLVER) {
		if (de_state == 1) {
			DeMesh4(LARA_HOLSTERS) = DeMesh4(LARA_HOLSTERS_PISTOLS);
		} else if (de_state == 2) {
			DeMesh4(LARA_HOLSTERS) = DeMesh4(LARA_HOLSTERS_UZIS);
		}
	} else if (lara.last_gun_type == WEAPON_PISTOLS || lara.last_gun_type == WEAPON_UZI) {
		DeMesh4(LARA_HOLSTERS) = de_empty_mesh;   // the original: NULL (its read error; nothing drawn either way)
	}
	if (DeDebug() && (DeMesh4(LARA_HOLSTERS_SIXSHOOTER) != six_was || DeMesh4(LARA_HOLSTERS) != empty_was)) {
		auto name = [](int16_t *m) {
			return m == DeMesh4(LARA_HOLSTERS_PISTOLS) ? "the pistols'" : m == DeMesh4(LARA_HOLSTERS_UZIS) ? "the uzis'"
			       : m == de_empty_mesh ? "the empty holster's" : "another";
		};
		fprintf(stderr, "DESERTEAGLE: frame %d - left holster mesh: SIXSHOOTER's = %s, LARA_HOLSTERS' = %s (last gun %d, "
		        "state %u)\n", GlobalCounter, name(DeMesh4(LARA_HOLSTERS_SIXSHOOTER)), name(DeMesh4(LARA_HOLSTERS)),
		        (int32_t)lara.last_gun_type, (uint32_t)de_state);
		fflush(stderr);
	}
}

int32_t NGDesertEagleNumber() {
	return NGTrngPluginNumber(DE_DLL);
}

bool NGDesertEagleDataWritable() {
	return DeKnown();
}

int32_t NGDesertEagleDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global) {
	if (!DeKnown()) {
		return 0;
	}
	std::vector<uint16_t> w;
	w.push_back((uint16_t)NGDesertEagleNumber());
	if (with_local) {
		// state, init, and the mesh copy as the original writes it: 0 (the head of this file).
		const std::vector<uint8_t> local = {de_state, de_init, 0, 0, 0, 0};
		NGPluginAppendToken(w, 2, local);
		w.push_back(3);   // the progressive actions: none (the plugin makes none)
		w.push_back(1);
		w.push_back(0);
	}
	if (with_global) {
		w.push_back(3);   // the template's GLOBAL byte, which nothing sets; 0 for the heap's
		w.push_back(3);
		w.push_back(0);
	}
	w.push_back(0);   // AddTokenFinalSequence
	w.push_back(0);
	if ((int32_t)w.size() > max_words) {
		return 0;
	}
	memcpy(out, w.data(), w.size() * sizeof(uint16_t));
	if (DeDebug()) {
		DeDebugWords(with_local ? (with_global ? "write (LOCAL GLOBAL)" : "write (LOCAL)") : "write (GLOBAL)", w.data(),
		             (int32_t)w.size(), false);
	}
	return (int32_t)w.size();
}

bool NGReadDesertEagleData(const uint16_t *words, int32_t count, bool hub_block) {
	if (!DeKnown() || count < 1) {
		return false;
	}
	// TRNG hands a chunk to a plugin by its number alone.
	if (words[0] != (uint16_t)NGDesertEagleNumber()) {
		return false;
	}
	std::vector<NGPluginTokenRef> toks;
	if (!NGPluginParseTokens(words, count, toks)) {
		return false;
	}
	const uint8_t *local = nullptr;
	int32_t global = -1;
	for (const NGPluginTokenRef &t : toks) {
		switch (t.tag) {
		case 2:
			if (t.bytes != DE_LOCAL_BYTES) {
				return false;
			}
			local = (const uint8_t *)t.data;
			break;
		case 1:
			if (t.bytes != 2 || t.data[0] != 0) {
				return false;   // the plugin never makes a progressive action
			}
			break;
		case 3:
			if (t.bytes != 2) {
				return false;
			}
			global = t.data[0] & 0xff;   // the high byte is the original's heap junk
			break;
		default:
			return false;
		}
	}
	if (!local && global < 0) {
		return false;
	}
	if (local) {
		// cbLoadMyData: the 6 bytes. The mesh copy the plugin overwrites at its next CB_CYCLE_BEGIN before any use.
		de_state = local[0];
		de_init = local[1];
		const uint32_t mesh = (uint32_t)local[2] | ((uint32_t)local[3] << 8) | ((uint32_t)local[4] << 16) | ((uint32_t)local[5] << 24);
		if (mesh != 0) {
			NGLog(NG_LOG_TYPE_PRINT, "DesertEagle: chunk 0x8046%s holds the mesh copy 0x%08x - the original reads 0 there every "
			      "frame (log 1128) and overwrites it before use; the port writes 0", hub_block ? " (hub block)" : "", mesh);
		}
		if (de_state > 2 || de_init > 1) {
			NGLog(NG_LOG_TYPE_PRINT, "DesertEagle: chunk 0x8046%s holds state %u, init %u - values its code makes only as 0-2 "
			      "and 0 / 1; kept, as its load does (state is recomputed at the next frame, init != 1 at the level start)",
			      hub_block ? " (hub block)" : "", (uint32_t)de_state, (uint32_t)de_init);
		}
	}
	if (global > 0) {
		NGLog(NG_LOG_TYPE_PRINT, "DesertEagle: chunk 0x8046%s holds GLOBAL byte %d - no code of the plugin reads it or makes "
		      "anything but 0; the port writes 0", hub_block ? " (hub block)" : "", global);
	}
	if (DeDebug()) {
		DeDebugWords(hub_block ? "read (hub block)" : "read", words, count, hub_block);
	}
	NGLog(NG_LOG_TYPE_PRINT, "DesertEagle: its data read from chunk 0x8046%s, plugin %u (%s)", hub_block ? " (hub block)" : "",
	      (uint32_t)words[0], local ? (global >= 0 ? "LOCAL and GLOBAL" : "LOCAL") : "GLOBAL");
	return true;
}

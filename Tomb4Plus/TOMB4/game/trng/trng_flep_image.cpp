#include "../../tomb4/pch.h"
#include "trng_flep_image.h"
#include "../trep/esse.h"
#include "../trep/furr.h"
#include "trng_script_parser.h"
#include "trng.h"
#include "../../specific/file.h"
#include "../../specific/function_stubs.h"
#include "../../tomb4/mod_config.h"

// See trng_flep_image.h. The .fpd half transcribes Plugin_FlexiblePatcher's
// `ApplyPatches` (source/plugin_patcher/PlugIn_trng.cpp; VERSION 20 build at
// DLL 0x10017010):
//
//   fpd = u16 version | u8 selected[patch_count] | u8 parameter_buffer[...]
//   for each selected patch N, in order:
//     memcpy(data_address[i],      data_buffer + data_buffer_segment[i])        for i in data_address_segment[N]
//     memcpy(parameter_address[i], parameter_buffer + parameter_buffer_segment[i]) for i in parameter_address_segment[N]
//   memcpy(0x812000, selected, patch_count)
//
// A segment is {int start, int count}. Verified 2026-10-19 on Easter Gardens:
// the tables read from the DLL equal patch_data.cpp entry for entry, and the
// image equals tools/fpd_patches.py --image byte for byte.

static const uint32_t kExeBase = 0x400000;
static const uint32_t kPatchMapVA = 0x812000;

const uint8_t *NG_FLEP_IMAGE::At(uint32_t va, size_t n) const {
	if (!data)
		return NULL;
	// T4P_DEBUG_FLEP_READS=<file>: every address a detector asks for, one "va length" per line (log 1323). A byte a game
	// changed and nobody reads is an option the port does not follow - tools/flep_unread.py compares the two.
	if (const char *reads = T4P_GETENV("T4P_DEBUG_FLEP_READS")) {
		static FILE *out = fopen(reads, "w");
		if (out) {
			fprintf(out, "%x %zu\n", va, n);
			fflush(out);
		}
	}
	uint32_t off;
	if (source == NG_FLEP_IMAGE_PATCHES_BIN && va >= 0x800000 && va < 0x914000)
		off = va - 0x750000;   // patches.bin keeps the patch area at its FILE offset
	else if (va >= kExeBase)
		off = va - kExeBase;
	else
		return NULL;
	if ((size_t)off + n > size)
		return NULL;
	return data + off;
}

static uint32_t Rd32(const uint8_t *p) {
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t Rd16(const uint8_t *p) {
	return (uint16_t)(p[0] | (p[1] << 8));
}

// A 32-bit PE file mapped the way the Windows loader maps it: headers and each
// section's raw data at its RVA, the rest zero. `min_size` grows the buffer
// (the FLEP patch area lies past tomb4.exe's last section).
struct PE_MAP {
	uint8_t *img;
	size_t size;
	uint32_t base;
	uint32_t rdata_lo, rdata_hi;   // the .rdata section, as VAs
	bool has_flep;                 // a `.flep` section: FLEP patched this file itself
};

static bool MapPE(const uint8_t *file, size_t file_size, size_t min_size, PE_MAP *out) {
	memset(out, 0, sizeof(*out));
	if (file_size < 0x40 || file[0] != 'M' || file[1] != 'Z')
		return false;
	const uint32_t pe = Rd32(file + 0x3C);
	if ((size_t)pe + 24 > file_size || memcmp(file + pe, "PE\0\0", 4) != 0)
		return false;
	const uint16_t nsect = Rd16(file + pe + 6);
	const uint16_t opt_size = Rd16(file + pe + 20);
	const uint32_t opt = pe + 24;
	if ((size_t)opt + 64 > file_size || Rd16(file + opt) != 0x10B)   // PE32 only
		return false;
	const uint32_t base = Rd32(file + opt + 28);
	const uint32_t image_size = Rd32(file + opt + 56);
	const uint32_t header_size = Rd32(file + opt + 60);
	const uint32_t sect = opt + opt_size;
	if ((size_t)sect + nsect * 40u > file_size || image_size > 0x4000000)
		return false;

	size_t size = image_size > min_size ? image_size : min_size;
	uint8_t *img = (uint8_t *)SYSTEM_MALLOC(size);
	if (!img)
		return false;
	memset(img, 0, size);
	memcpy(img, file, header_size < file_size && header_size < size ? header_size : 0);
	for (uint16_t i = 0; i < nsect; i++) {
		const uint8_t *s = file + sect + i * 40u;
		const uint32_t vsize = Rd32(s + 8), rva = Rd32(s + 12), raw_size = Rd32(s + 16), raw = Rd32(s + 20);
		size_t n = raw_size;
		if ((size_t)raw + n > file_size)
			n = raw < file_size ? file_size - raw : 0;
		if ((size_t)rva + n > size)
			n = rva < size ? size - rva : 0;
		memcpy(img + rva, file + raw, n);
		if (memcmp(s, ".rdata", 7) == 0) {
			out->rdata_lo = base + rva;
			out->rdata_hi = base + rva + vsize;
		}
		if (memcmp(s, ".flep", 6) == 0)
			out->has_flep = true;
	}
	out->img = img;
	out->size = size;
	out->base = base;
	return true;
}

static uint8_t *LoadGameFile(const char *name, size_t *size) {
	if (!T4PFileExists(name))
		return NULL;
	char *buf = NULL;
	*size = T4PLoadFileAtRelativePath(name, &buf);
	if (!buf || !*size) {
		if (buf)
			SYSTEM_FREE(buf);
		return NULL;
	}
	return (uint8_t *)buf;
}

static const uint8_t *FindIn(const uint8_t *hay, size_t hay_size, const uint8_t *needle, size_t n) {
	for (size_t i = 0; i + n <= hay_size; i++) {
		if (memcmp(hay + i, needle, n) == 0)
			return hay + i;
	}
	return NULL;
}

struct FPD_TABLES {
	uint16_t version;
	int32_t patch_count;
	uint32_t parameter_size;
	// Per half (0 = code, 1 = parameters): the four tables as VAs in the DLL.
	uint32_t address_segment[2], buffer_segment[2], address[2];
	uint32_t data_buffer;
};

// Locates ApplyPatches by the `push "patches.fpd"` that opens it, then reads
// the table addresses out of the instruction shapes that walk them - first the
// CODE half, then the PARAMETER half:
//   8B 1C C5 id   mov ebx,[eax*8+X]      address_segment[N].count  (X = table + 4)
//   8B 94 F8 id   mov edx,[eax+edi*8+X]  buffer_segment[i].start   (X = table)
//   81 C2 id      add edx,X              data_buffer / parameter_buffer
//   8D 04 BD id   lea eax,[edi*4+X]      data_address / parameter_address
// plus `mov ax,[version]; cmp ax,VERSION` (66 A1 id, then 66 83 F8 ib or 66 3D iw), the ReadFile length pushed
// right before the parameter_buffer address, and the loop's `cmp eax,<patch
// count>; jl` (3D id 0F 8C). Every table must then lie inside .rdata.
static bool FindFpdTables(const PE_MAP *dll, FPD_TABLES *t) {
	static const char kName[] = "patches.fpd";
	const uint8_t *str = FindIn(dll->img, dll->size, (const uint8_t *)kName, sizeof(kName));
	if (!str)
		return false;
	uint8_t push[5] = { 0x68 };
	const uint32_t str_va = dll->base + (uint32_t)(str - dll->img);
	memcpy(push + 1, &str_va, 4);
	const uint8_t *fn = FindIn(dll->img, dll->size, push, sizeof(push));
	if (!fn)
		return false;
	const size_t len = (size_t)(dll->img + dll->size - fn) < 0x300 ? (size_t)(dll->img + dll->size - fn) : 0x300;

	uint32_t seg_count[2], buf_seg[2], buffer[2], addrs[2];
	int32_t n_seg = 0, n_bseg = 0, n_buf = 0, n_addr = 0;
	bool have_version = false, have_count = false;
	for (size_t i = 0; i + 7 <= len; i++) {
		const uint8_t *c = fn + i;
		if (c[0] == 0x8B && c[1] == 0x1C && c[2] == 0xC5 && n_seg < 2)
			seg_count[n_seg++] = Rd32(c + 3);
		else if (c[0] == 0x8B && c[1] == 0x94 && c[2] == 0xF8 && n_bseg < 2)
			buf_seg[n_bseg++] = Rd32(c + 3);
		else if (c[0] == 0x81 && c[1] == 0xC2 && n_buf < 2)
			buffer[n_buf++] = Rd32(c + 2);
		else if (c[0] == 0x8D && c[1] == 0x04 && c[2] == 0xBD && n_addr < 2)
			addrs[n_addr++] = Rd32(c + 3);
		else if (!have_version && c[0] == 0x66 && c[1] == 0xA1 && i + 12 <= len) {
			// mov ax,[version]; then cmp ax,ib (sign-extended) or cmp ax,iw
			if (c[6] == 0x66 && c[7] == 0x83 && c[8] == 0xF8) {
				t->version = c[9];
				have_version = true;
			} else if (c[6] == 0x66 && c[7] == 0x3D) {
				t->version = Rd16(c + 8);
				have_version = true;
			}
		} else if (!have_count && c[0] == 0x3D && c[5] == 0x0F && c[6] == 0x8C) {
			t->patch_count = (int32_t)Rd32(c + 1);
			have_count = true;
		}
	}
	if (n_seg != 2 || n_bseg != 2 || n_buf != 2 || n_addr != 2 || !have_version || !have_count ||
	        t->patch_count <= 0 || t->patch_count > 4096)
		return false;

	// The parameter_buffer's ReadFile length: `push imm32; push <parameter_buffer>`.
	uint8_t push_buf[5] = { 0x68 };
	memcpy(push_buf + 1, &buffer[1], 4);
	const uint8_t *pb = FindIn(fn, len, push_buf, sizeof(push_buf));
	if (!pb || pb - fn < 5 || pb[-5] != 0x68)
		return false;
	t->parameter_size = Rd32(pb - 4);

	for (int32_t h = 0; h < 2; h++) {
		t->address_segment[h] = seg_count[h] - 4;
		t->buffer_segment[h] = buf_seg[h];
		t->address[h] = addrs[h];
	}
	t->data_buffer = buffer[0];
	return true;
}

// `count` records of `stride` bytes at `va`, wholly inside the DLL's .rdata.
static const uint8_t *RdataTable(const PE_MAP *dll, uint32_t va, uint32_t count, uint32_t stride) {
	const uint64_t end = (uint64_t)va + (uint64_t)count * stride;
	if (va < dll->rdata_lo || end > dll->rdata_hi)
		return NULL;
	return dll->img + (va - dll->base);
}

static bool ApplyFpd(NG_FLEP_IMAGE *image) {
	size_t fpd_size = 0, exe_size = 0, dll_size = 0;
	uint8_t *fpd = LoadGameFile("patches.fpd", &fpd_size);
	if (!fpd)
		return false;
	uint8_t *exe = LoadGameFile("tomb4.exe", &exe_size);
	uint8_t *dll = LoadGameFile("Plugin_FlexiblePatcher.dll", &dll_size);

	bool ok = false;
	PE_MAP dll_map = {}, exe_map = {};
	FPD_TABLES t = {};
	const char *why = NULL;
	do {
		if (!exe || !dll) {
			why = !exe ? "no tomb4.exe beside it" : "no Plugin_FlexiblePatcher.dll beside it";
			break;
		}
		if (!MapPE(dll, dll_size, 0, &dll_map) || !FindFpdTables(&dll_map, &t)) {
			why = "Plugin_FlexiblePatcher.dll's ApplyPatches has an unknown shape";
			break;
		}
		const uint16_t fpd_version = fpd_size >= 2 ? Rd16(fpd) : 0;
		if (fpd_version != t.version) {
			// The plugin refuses to start the game here; we keep stock.
			why = "its version does not match Plugin_FlexiblePatcher.dll's";
			break;
		}
		if (fpd_size < 2 + (size_t)t.patch_count) {
			why = "it is shorter than its patch map";
			break;
		}
		const uint8_t *selected = fpd + 2;
		// ReadFile leaves the rest of the static buffer zero when the file is short.
		uint8_t *params = (uint8_t *)SYSTEM_MALLOC(t.parameter_size ? t.parameter_size : 1);
		memset(params, 0, t.parameter_size);
		const size_t have = fpd_size - 2 - t.patch_count;
		memcpy(params, fpd + 2 + t.patch_count, have < t.parameter_size ? have : t.parameter_size);

		const uint8_t *aseg[2], *bseg[2], *addr[2];
		uint32_t entries[2] = { 0, 0 };
		bool tables_ok = true;
		for (int32_t h = 0; h < 2 && tables_ok; h++) {
			aseg[h] = RdataTable(&dll_map, t.address_segment[h], t.patch_count, 8);
			if (!aseg[h]) {
				tables_ok = false;
				break;
			}
			for (int32_t n = 0; n < t.patch_count; n++) {
				const int32_t s = (int32_t)Rd32(aseg[h] + n * 8), c = (int32_t)Rd32(aseg[h] + n * 8 + 4);
				if (s < 0 || c < 0 || s + c > 0x100000)
					tables_ok = false;
				else if ((uint32_t)(s + c) > entries[h])
					entries[h] = (uint32_t)(s + c);
			}
			bseg[h] = RdataTable(&dll_map, t.buffer_segment[h], entries[h], 8);
			addr[h] = RdataTable(&dll_map, t.address[h], entries[h], 4);
			tables_ok = tables_ok && bseg[h] && addr[h];
		}
		uint32_t code_bytes = 0;
		for (uint32_t i = 0; tables_ok && i < entries[0]; i++) {
			const uint32_t end = Rd32(bseg[0] + i * 8) + Rd32(bseg[0] + i * 8 + 4);
			if (end > code_bytes)
				code_bytes = end;
		}
		const uint8_t *code = tables_ok ? RdataTable(&dll_map, t.data_buffer, code_bytes, 1) : NULL;
		if (!code) {
			SYSTEM_FREE(params);
			why = "its patch tables do not fit Plugin_FlexiblePatcher.dll's .rdata";
			break;
		}

		// The image must reach the highest byte any selected patch writes.
		size_t top = kPatchMapVA - kExeBase + t.patch_count;
		for (int32_t n = 0; n < t.patch_count; n++) {
			if (!selected[n])
				continue;
			for (int32_t h = 0; h < 2; h++) {
				const uint32_t s = Rd32(aseg[h] + n * 8), c = Rd32(aseg[h] + n * 8 + 4);
				for (uint32_t i = s; i < s + c; i++) {
					const uint32_t va = Rd32(addr[h] + i * 4), cnt = Rd32(bseg[h] + i * 8 + 4);
					if (va >= kExeBase && (size_t)(va - kExeBase) + cnt > top)
						top = (size_t)(va - kExeBase) + cnt;
				}
			}
		}
		if (top > 0x1000000 || !MapPE(exe, exe_size, top, &exe_map) || exe_map.base != kExeBase) {
			SYSTEM_FREE(params);
			why = "tomb4.exe is not a 32-bit image based at 0x400000";
			break;
		}

		int32_t on = 0, writes = 0, skipped = 0;
		for (int32_t n = 0; n < t.patch_count; n++) {
			if (!selected[n])
				continue;
			on++;
			for (int32_t h = 0; h < 2; h++) {
				const uint8_t *src = h == 0 ? code : params;
				const uint32_t src_size = h == 0 ? code_bytes : t.parameter_size;
				const uint32_t s = Rd32(aseg[h] + n * 8), c = Rd32(aseg[h] + n * 8 + 4);
				for (uint32_t i = s; i < s + c; i++) {
					const uint32_t va = Rd32(addr[h] + i * 4);
					const uint32_t from = Rd32(bseg[h] + i * 8), cnt = Rd32(bseg[h] + i * 8 + 4);
					if (va < kExeBase || (size_t)(va - kExeBase) + cnt > exe_map.size ||
					        (uint64_t)from + cnt > src_size) {
						skipped++;
						continue;
					}
					memcpy(exe_map.img + (va - kExeBase), src + from, cnt);
					writes++;
				}
			}
		}
		memcpy(exe_map.img + (kPatchMapVA - kExeBase), selected, t.patch_count);

		image->source = NG_FLEP_IMAGE_FPD;
		image->data = exe_map.img;
		image->size = exe_map.size;
		image->fpd_version = t.version;
		image->fpd_patch_count = t.patch_count;
		image->fpd_selected = (uint8_t *)SYSTEM_MALLOC(t.patch_count);
		memcpy(image->fpd_selected, selected, t.patch_count);
		exe_map.img = NULL;
		SYSTEM_FREE(params);
		NGLog(NG_LOG_TYPE_PRINT, "FLEP: patches.fpd v%u - %d of %d FlexiblePatcher patches on, %d writes%s",
		      t.version, on, t.patch_count, writes, skipped ? " (some out of range, skipped)" : "");
		if (skipped)
			NGLog(NG_LOG_TYPE_POSSIBLE_INACCURACY, "FLEP: patches.fpd - %d writes fell outside the image", skipped);
		ok = true;
	} while (0);

	if (!ok)
		NGLog(NG_LOG_TYPE_ERROR, "FLEP: patches.fpd ignored - %s; every FLEP feature stays stock", why);

	if (exe_map.img)
		SYSTEM_FREE(exe_map.img);
	if (dll_map.img)
		SYSTEM_FREE(dll_map.img);
	if (dll)
		SYSTEM_FREE(dll);
	if (exe)
		SYSTEM_FREE(exe);
	SYSTEM_FREE(fpd);

	const char *dump = T4P_GETENV("T4P_DEBUG_FLEP_IMAGE_DUMP");
	if (ok && dump && *dump) {
		FILE *f = fopen(dump, "wb");
		if (f) {
			fwrite(image->data, 1, image->size, f);
			fclose(f);
		}
	}
	return ok;
}

bool NGReadPluginFloatStore(const char *dll_name, uint32_t exe_va, float *out) {
	size_t size = 0;
	uint8_t *file = LoadGameFile(dll_name, &size);
	if (!file)
		return false;
	PE_MAP dll = {};
	bool found = false;
	if (MapPE(file, size, 0, &dll)) {
		uint8_t store[6] = { 0xD9, 0x1D };   // fstp dword [exe_va]
		memcpy(store + 2, &exe_va, 4);
		for (size_t i = 6; !found && i + 6 <= dll.size; i++) {
			if (memcmp(dll.img + i, store, sizeof(store)) != 0 || dll.img[i - 6] != 0xD9 || dll.img[i - 5] != 0x05)
				continue;
			const uint32_t k = Rd32(dll.img + i - 4);   // fld dword [k]
			if (k >= dll.base && (size_t)(k - dll.base) + 4 <= dll.size) {
				memcpy(out, dll.img + (k - dll.base), 4);
				found = true;
			}
		}
		SYSTEM_FREE(dll.img);
	}
	SYSTEM_FREE(file);
	return found;
}

bool NGReadTrngTimerTextPointers(uint32_t *global_va, uint32_t *local_va) {
	size_t size = 0;
	uint8_t *file = LoadGameFile("Tomb_NextGeneration.dll", &size);
	if (!file)
		return false;
	PE_MAP dll = {};
	bool found = false;
	if (MapPE(file, size, 0, &dll)) {
		// cmp ecx,33h / jne +0Ch / mov edx,[ebp-8] / mov dword [edx+8],<local> /
		// jmp +0Ah / mov eax,[ebp-8] / mov dword [eax+8],<global>
		static const uint8_t head[] = { 0x83, 0xF9, 0x33, 0x75, 0x0C, 0x8B, 0x55, 0xF8, 0xC7, 0x42, 0x08 };
		static const uint8_t mid[] = { 0xEB, 0x0A, 0x8B, 0x45, 0xF8, 0xC7, 0x40, 0x08 };
		const size_t total = sizeof(head) + 4 + sizeof(mid) + 4;
		for (size_t i = 0; !found && i + total <= dll.size; i++) {
			const uint8_t *c = dll.img + i;
			if (memcmp(c, head, sizeof(head)) != 0 || memcmp(c + sizeof(head) + 4, mid, sizeof(mid)) != 0)
				continue;
			const uint32_t local = Rd32(c + sizeof(head));
			const uint32_t global = Rd32(c + sizeof(head) + 4 + sizeof(mid));
			// Both operands must be the placeholder texts they are in every
			// build seen - that is what makes this the right routine.
			if (local < dll.base || global < dll.base ||
			        (size_t)(local - dll.base) + 6 > dll.size || (size_t)(global - dll.base) + 6 > dll.size)
				continue;
			if (memcmp(dll.img + (local - dll.base), "#0033", 6) != 0 ||
			        memcmp(dll.img + (global - dll.base), "#0073", 6) != 0)
				continue;
			*local_va = local;
			*global_va = global;
			found = true;
		}
		SYSTEM_FREE(dll.img);
	}
	SYSTEM_FREE(file);
	return found;
}

// `flep_only`: accept the file only when FLEP patched it in place (it then has
// a `.flep` section).
static bool LoadExeImage(const char *exe_name, NG_FLEP_IMAGE *image, bool quiet = false, bool flep_only = false) {
	size_t size = 0;
	uint8_t *file = LoadGameFile(exe_name, &size);
	if (!file) {
		if (!quiet)
			Log(1, "NGLoadFlepImage: flep_exe_file %s not found", exe_name);
		return false;
	}
	PE_MAP pe;
	const bool mapped = MapPE(file, size, 0, &pe) && pe.base == kExeBase;
	SYSTEM_FREE(file);
	if (!mapped || (flep_only && !pe.has_flep)) {
		if (pe.img)
			SYSTEM_FREE(pe.img);
		if (!quiet)
			Log(1, "NGLoadFlepImage: flep_exe_file %s is not a 32-bit image based at 0x400000", exe_name);
		return false;
	}
	image->source = NG_FLEP_IMAGE_EXE;
	image->data = pe.img;
	image->size = pe.size;
	// An exe with TREP's eSSe loader rewrites itself from SCRIPT2.DAT at every
	// level load: give the image what the level being loaded runs with (log 785).
	EssePatchImage(image);
	return true;
}

bool NGLoadGameExeImage(NG_FLEP_IMAGE *image) {
	memset(image, 0, sizeof(*image));
	return LoadExeImage("tomb4.exe", image, true);
}

bool NGLoadFlepImage(NG_FLEP_IMAGE *image) {
	memset(image, 0, sizeof(*image));

	const char *exe_name = get_game_mod_global_info()->flep_exe_file;
	// A manifest with scripted flipeffects was made from a TREP exe. An older one does not say which file that
	// was; tomb4.exe is its name (log 1299).
	if (!exe_name && !ng_script_is_trng && furr_has_flipeffects())
		exe_name = "tomb4.exe";
	// T4P_DEBUG_FLEP_EXE_FILE=<name> opts a game in for one run - the A/B a
	// hand-patched exe gets before its manifest names it (log 785).
	if (const char *dbg = T4P_GETENV("T4P_DEBUG_FLEP_EXE_FILE"))
		exe_name = dbg[0] ? dbg : NULL;
	if (exe_name)
		return LoadExeImage(exe_name, image);

	char *bin = NULL;
	size_t size = T4PLoadFileAtRelativePath("patches.bin", &bin);
	if (bin && size) {
		image->source = NG_FLEP_IMAGE_PATCHES_BIN;
		image->data = (uint8_t *)bin;
		image->size = size;
		return true;
	}
	if (bin)
		SYSTEM_FREE(bin);

	if (ApplyFpd(image))
		return true;

	// The oldest carrier: FLEP wrote its patches into tomb4.exe itself and put
	// the patch code into a section it added, `.flep` at VA 0x814000..0x914000 -
	// the same addresses the patch area has in patches.bin. Such a game ships no
	// patches.bin (TRBiohazard, TR Requiem, Shadow of Darkness; log 738), and
	// the mapped exe reads exactly like one.
	if (T4P_GETENV("T4P_DEBUG_FLEP_NO_EXE_IMAGE"))
		return false;
	if (LoadExeImage("tomb4.exe", image, true, true)) {
		NGLog(NG_LOG_TYPE_PRINT, "FLEP: tomb4.exe carries its own FLEP patches (.flep section) - read as the patch image");
		return true;
	}
	return false;
}

void NGFreeFlepImage(NG_FLEP_IMAGE *image) {
	if (image->data)
		SYSTEM_FREE(image->data);
	if (image->fpd_selected)
		SYSTEM_FREE(image->fpd_selected);
	memset(image, 0, sizeof(*image));
}

// Portions of this file (FLEP's "Quake camera") are transcribed from FLEP's C patches - the source a game's patches.dll
// carries, published as Plugin_FlexiblePatcher/source/plugin_patcher/patches.cpp
// in https://github.com/FlexiblePatcher/FlexiblePatcher under the GNU General
// Public License version 3 (Plugin_FlexiblePatcher/source/LICENSE.txt).
// Adapted for Tomb4Plus in 2026 (logs 991 / 992).

#include "../../tomb4/pch.h"
#include "trng_flep_patches.h"
#include "trng_flep_image.h"
#include "../control.h"
#include "../lara.h"
#include "../../specific/file.h"
#include "../../specific/function_stubs.h"
#include "../gameflow.h"
#include "../effects.h"
#include "../draw.h"
#include "../camera.h"
#include "../../specific/lighting.h"
#include "../items.h"
#include "trng_extra_state.h"
#include "trng.h"
#include "../larafire.h"
#include "../trep/trep_extras.h"
#include "trng_triggergroup.h"

// See trng_flep_patches.h. Every site below was verified against BOTH games'
// patches.bin (2026-08-17): ABC carries every patch, MatM carries every stock
// byte. Sites are exe VIRTUAL ADDRESSES, read through NG_FLEP_IMAGE::At - the
// image is a game's patches.bin or the one synthesised from its patches.fpd
// (trng_flep_image.h), so every detector serves both carriers.

static NG_FLEP_EXE_PATCHES flep_patches;
NG_FLEP_VS_SUBJECT ng_flep_vs;

// patches.fpd's patch map, kept after the image is freed (see NGFlepFpdPatchOn).
static uint8_t flep_fpd_selected[1024];
static int32_t flep_fpd_patch_count;

bool NGFlepIsCrawlPickupFrame(int32_t frame_number) {
	NG_FLEP_EXE_PATCHES *p = NGFlepExePatches();
	if (p->crawl_pickup_anim <= 0 || p->crawl_pickup_anim >= num_anims)
		return false;
	for (int32_t i = 0; i < p->crawl_pickup_frame_count; i++) {
		if (frame_number == anims[p->crawl_pickup_anim].frame_base + p->crawl_pickup_frames[i])
			return true;
	}
	return false;
}

bool NGFlepFpdPatchOn(int32_t number) {
	NGFlepExePatches();
	return number >= 0 && number < flep_fpd_patch_count && flep_fpd_selected[number] != 0;
}

// tomb4.exe's stock `VetColoriFont` (VA 0x4ADEE8), ten {main, border} pairs in
// 0x00BBGGRR. Shared by the patch detector and NGFlepAdjustFontColor below.
static const uint32_t kStockFontColorsTable[20] = {
	0x808080, 0x808080, 0x808080, 0x808080, 0x808080, 0x808080,
	0x000080, 0x000040, 0xA00000, 0x500000,
	0x808080, 0x101010,   // inventory item
	0x4080C0, 0x001040,   // options title
	0x101010, 0x808080,
	0x00C0E0, 0x002040,   // inventory title
	0x000080, 0x000040,
};

const uint32_t *NGStockFontColors() {
	return kStockFontColorsTable;
}

uint32_t NGFlepAdjustFontColor(int32_t shade_index, uint32_t stock_rgb) {
	NG_FLEP_EXE_PATCHES *p = NGFlepExePatches();
	if (!p->font_colors_patched || shade_index < 0 || shade_index > 9) {
		return stock_rgb;
	}

	const uint32_t level_entry = p->font_colors[shade_index * 2];
	const uint32_t stock_entry = kStockFontColorsTable[shade_index * 2];
	if (level_entry == stock_entry) {
		return stock_rgb;
	}

	uint32_t out = 0;
	for (int32_t ch = 0; ch < 3; ch++) {
		// The exe dword is 0x00BBGGRR, so channel 0 is RED there; `stock_rgb`
		// is 0x00RRGGBB, so red is its TOP byte. Walk both from red down.
		const int32_t level_ch = (int32_t)((level_entry >> (ch * 8)) & 0xff);
		const int32_t stock_ch = (int32_t)((stock_entry >> (ch * 8)) & 0xff);
		const int32_t tuned_ch = (int32_t)((stock_rgb >> (16 - ch * 8)) & 0xff);

		int32_t v;
		if (stock_ch > 0) {
			v = tuned_ch * level_ch / stock_ch;
		} else {
			// Nothing to scale against - fall back to what the classic font
			// itself would paint, which is the shade value DOUBLED
			// (CalcColorSplit: `r = CLRR(s) << 1` for anything at or below 128,
			// the excess going to specular above it).
			v = level_ch * 2;
		}
		if (v > 255) v = 255;
		out |= (uint32_t)v << (16 - ch * 8);
	}
	return out;
}


// Reads a little-endian imm16 of a `mov word ptr [esi+disp8], imm16`
// (66 C7 46 dd ii ii) after verifying the opcode bytes and the displacement -
// a foreign exe build fails the check and keeps the stock default.
static bool ReadMovWordImm(const NG_FLEP_IMAGE &img, uint32_t va, uint8_t disp, uint16_t *out) {
	const uint8_t *p = img.At(va, 6);
	if (!p || p[0] != 0x66 || p[1] != 0xC7 || p[2] != 0x46 || p[3] != disp)
		return false;
	*out = (uint16_t)(p[4] | (p[5] << 8));
	return true;
}

// True when the `n` bytes at `va` are exactly `bytes`.
static bool BytesAt(const NG_FLEP_IMAGE &img, uint32_t va, const uint8_t *bytes, size_t n) {
	const uint8_t *p = img.At(va, n);
	return p && memcmp(p, bytes, n) == 0;
}

static const uint8_t kNop5[5] = { 0x90, 0x90, 0x90, 0x90, 0x90 };
static const uint8_t kNop6[6] = { 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 };

// The target VA of an `E9 rel32` at `va` when it lands in the FLEP patch area
// (0x800000..0x914000), else 0.
static uint32_t PatchAreaJump(const NG_FLEP_IMAGE &img, uint32_t va) {
	const uint8_t *p = img.At(va, 5);
	if (!p || p[0] != 0xE9)
		return 0;
	int32_t rel;
	memcpy(&rel, p + 1, 4);
	const uint32_t target = va + 5 + (uint32_t)rel;
	if (target >= 0x800000 && target < 0x914000)
		return target;
	// A patched exe keeps its caves in a section of its own, wherever that is.
	return (img.source == NG_FLEP_IMAGE_EXE && target >= 0x800000) ? target : 0;
}

// "Smooth shadows" (the header has the layout; logs 815, 964): every operand
// of FLEP's routine or of TREP's copy, each behind its own opcode. False when
// one of them differs - the routine is then neither, and the defaults stay.
static bool NGReadSmoothShadow(const NG_FLEP_IMAGE &img, uint32_t stub) {
	flep_patches.shadow_smooth_sprite = 14;
	flep_patches.shadow_smooth_elevation = -16;
	flep_patches.shadow_smooth_darkness = 200;
	flep_patches.shadow_smooth_joint = 7;
	flep_patches.shadow_smooth_value_in_rgb = true;
	flep_patches.shadow_smooth_dying_base = 200;
	flep_patches.shadow_smooth_drawtype = 5;
	flep_patches.shadow_smooth_double_sided = 1;
	flep_patches.shadow_smooth_size_magic = 0;
	flep_patches.shadow_smooth_size_shift = 0;
	flep_patches.shadow_smooth_rgb = 0;

	// mov eax, magic (+0x34) .. sar edx, n (+0x43); the same pair for z (+0x6C / +0x73).
	const uint8_t *size = img.At(stub + 0x34, 0x42);
	const uint8_t *joint = img.At(stub + 0xE8, 2);
	const uint8_t *elevation = img.At(stub + 0x159, 8);
	const uint8_t *sprite = img.At(stub + 0x338, 3);
	const uint8_t *colour = img.At(stub + 0x350, 5);
	if (!size || !joint || !elevation || !sprite || !colour)
		return false;
	if (size[0] != 0xB8 || size[0x0F] != 0xC1 || size[0x10] != 0xFA || size[0x38] != 0xB8 || size[0x3F] != 0xC1 ||
	    size[0x40] != 0xFA || memcmp(size + 1, size + 0x39, 4) != 0 || size[0x11] != size[0x41] || size[0x11] > 31)
		return false;
	if (joint[0] != 0x6A || elevation[0] != 0x83 || elevation[1] != 0xC0 || elevation[3] != 0xE9 || sprite[0] != 0x83 ||
	    sprite[1] != 0xC0 || colour[0] != 0xBF)
		return false;
	uint32_t colour_va;
	memcpy(&colour_va, colour + 1, 4);
	if (colour_va != 0x4B1B38)
		return false;

	// The tail: `mov ecx, darkness` at +0x18, the value stored into the colour
	// dword's top byte at +0x37.
	int32_t rel;
	memcpy(&rel, elevation + 4, 4);
	const uint32_t tail = stub + 0x15C + 5 + (uint32_t)rel;
	static const uint8_t store[6] = { 0x88, 0x0D, 0x3B, 0x1B, 0x4B, 0x00 };
	const uint8_t *darkness = img.At(tail + 0x18, 5);
	if (!darkness || darkness[0] != 0xB9 || !BytesAt(img, tail + 0x37, store, sizeof(store)))
		return false;
	uint32_t dark;
	memcpy(&dark, darkness + 1, 4);
	if (dark > 255)
		dark = 255;    // the store is a byte

	// The per-quad colour. FLEP: `mov ebp, [tail+0x19]; sub ebp, eax; mov
	// eax, ebp` (a dying item's RGB from the darkness); TREP: `and edx,
	// 0FFFFFFh` .. `movsx ebp, ax; shl ebp, 18h; mov eax, imm32` (its alpha).
	const uint32_t dark_va = tail + 0x19;
	const uint8_t flep_quad[10] = { 0x8B, 0x2D, (uint8_t)dark_va, (uint8_t)(dark_va >> 8), (uint8_t)(dark_va >> 16),
	                                (uint8_t)(dark_va >> 24), 0x29, 0xC5, 0x89, 0xE8 };
	static const uint8_t trep_and[6] = { 0x81, 0xE2, 0xFF, 0xFF, 0xFF, 0x00 };
	static const uint8_t trep_base[7] = { 0x0F, 0xBF, 0xE8, 0xC1, 0xE5, 0x18, 0xB8 };
	bool value_in_rgb;
	int32_t dying_base;
	if (BytesAt(img, stub + 0x41D, flep_quad, sizeof(flep_quad))) {
		value_in_rgb = true;
		dying_base = (int32_t)dark;
	} else if (BytesAt(img, stub + 0x424, trep_and, sizeof(trep_and)) && BytesAt(img, stub + 0x451, trep_base, sizeof(trep_base)) &&
	           img.At(stub + 0x458, 4)) {
		uint32_t base;
		memcpy(&base, img.At(stub + 0x458, 4), 4);
		value_in_rgb = false;
		dying_base = (int32_t)(base >> 24);
	} else
		return false;

	// The texture's draw type (`mov word [esp+44h], imm16`) and AddQuadSorted's
	// last argument (`mov cx, [ebx]; push imm8`), wherever the colour code ends.
	const uint8_t *quad = img.At(stub + 0x460, 0xA0);
	int32_t drawtype = -1, double_sided = -1;
	for (int32_t i = 0; quad && i + 7 <= 0xA0; i++) {
		if (drawtype < 0 && quad[i] == 0x66 && quad[i + 1] == 0xC7 && quad[i + 2] == 0x44 && quad[i + 3] == 0x24 &&
		    quad[i + 4] == 0x44 && quad[i + 6] == 0x00)
			drawtype = quad[i + 5];
		if (double_sided < 0 && quad[i] == 0x66 && quad[i + 1] == 0x8B && quad[i + 2] == 0x0B && quad[i + 3] == 0x6A)
			double_sided = quad[i + 4];
	}
	if (drawtype < 0 || double_sided < 0)
		return false;

	uint32_t magic;
	memcpy(&magic, size + 1, 4);
	flep_patches.shadow_smooth_size_magic = magic;
	flep_patches.shadow_smooth_size_shift = size[0x11];
	flep_patches.shadow_smooth_joint = joint[1];
	flep_patches.shadow_smooth_elevation = (int8_t)elevation[2];
	flep_patches.shadow_smooth_sprite = (int8_t)sprite[2];
	flep_patches.shadow_smooth_darkness = (int32_t)dark;
	flep_patches.shadow_smooth_value_in_rgb = value_in_rgb;
	flep_patches.shadow_smooth_dying_base = dying_base;
	flep_patches.shadow_smooth_drawtype = drawtype;
	flep_patches.shadow_smooth_double_sided = double_sided;
	uint32_t rgb = 0;
	if (const uint8_t *c = img.At(0x4B1B38, 4))
		memcpy(&rgb, c, 4);
	flep_patches.shadow_smooth_rgb = rgb & 0xFFFFFF;
	return true;
}

// Byte-search: the two BAT stubs below live in the patch SECTION, which is
// addressed differently depending on the carrier (patches.bin is a memory
// image at VA - 0x750000, a synthesised .fpd image at VA - 0x400000;
// TRBiohazard has no patches.bin at all and carries
// the same patch in its tomb4.exe's .flep section, where neither that rule nor
// `VA - 0x400000` applies because a real PE needs its section table). The
// stubs are byte-identical in every carrier, displacements included, so
// searching for the bytes sidesteps the addressing question entirely - and a
// hit is self-verifying, since each stub contains the `cmp word [esi+0x2c], 0`
// on the bat's own OCB that gives it its meaning.
static bool FindBytes(const uint8_t *hay, size_t hay_size, const uint8_t *needle, size_t needle_size) {
	if (hay_size < needle_size)
		return false;
	for (size_t i = 0; i + needle_size <= hay_size; i++) {
		if (memcmp(hay + i, needle, needle_size) == 0)
			return true;
	}
	return false;
}

// InitialiseBat 0x402a1c -> 0x818a50. OCB != 0 -> anim_index + 0, state 1
// (flying); OCB == 0 -> the vanilla anim_index + 5, state 6 (roosting).
//   83 c4 04              add esp, 4
//   66 83 7e 2c 00        cmp word ptr [esi+0x2c], 0     ; item->trigger_flags
//   74 0a                 je  +0x0a                      ; OCB == 0 -> vanilla
//   b9 00 00 01 00        mov ecx, 0x10000               ; state/goal = 1
//   e9 bf 9f be ff        jmp 0x402a23
//   66 05 05 00           add ax, 5                      ; anim_index + 5
//   b9 00 00 06 00        mov ecx, 0x60000               ; state/goal = 6
//   e9 b1 9f be ff        jmp 0x402a23
static const uint8_t kBatInitStub[] = {
	0x83, 0xC4, 0x04, 0x66, 0x83, 0x7E, 0x2C, 0x00, 0x74, 0x0A,
	0xB9, 0x00, 0x00, 0x01, 0x00, 0xE9, 0xBF, 0x9F, 0xBE, 0xFF,
	0x66, 0x05, 0x05, 0x00, 0xB9, 0x00, 0x00, 0x06, 0x00, 0xE9,
	0xB1, 0x9F, 0xBE, 0xFF
};

// BatControl 0x402bf4 -> 0x818a72. The stock `push 0` feeding GetCreatureMood
// (and, via ebp, CreatureMood) becomes `push (OCB != 0)` - the violent flag.
//   8d 44 e4 20           lea  eax, [esp+0x20]
//   31 d2                 xor  edx, edx
//   66 83 7e 2c 00        cmp  word ptr [esi+0x2c], 0
//   0f 95 c2              setne dl
//   89 d5                 mov  ebp, edx
//   55                    push ebp
//   e9 72 a1 be ff        jmp  0x402bfa
static const uint8_t kBatMoodStub[] = {
	0x8D, 0x44, 0xE4, 0x20, 0x31, 0xD2, 0x66, 0x83, 0x7E, 0x2C, 0x00,
	0x0F, 0x95, 0xC2, 0x89, 0xD5, 0x55, 0xE9, 0x72, 0xA1, 0xBE, 0xFF
};

static void NGDetectBatPatches(const uint8_t *img, size_t size) {
	if (FindBytes(img, size, kBatInitStub, sizeof(kBatInitStub)))
		flep_patches.bat_ocb_flying_start = true;
	if (FindBytes(img, size, kBatMoodStub, sizeof(kBatMoodStub)))
		flep_patches.bat_ocb_violent_mood = true;
}

static uint16_t Rd16Le(const uint8_t *p) {
	return (uint16_t)(p[0] | (p[1] << 8));
}

// FLEP's extra blending modes (see the header): every limit, factor and type
// list is read from the image's own instructions.
static void NGDetectBlendModes(const NG_FLEP_IMAGE &img) {
	const uint8_t *p, *q;
	// The four face loops: `cmp ecx|eax, imm8 / jg skip`.
	if ((p = img.At(0x470BE3, 4)) && (q = img.At(0x470C6B, 4))
	        && p[0] == 0x83 && p[1] == 0xF9 && p[3] == 0x7F
	        && q[0] == 0x83 && q[1] == 0xF9 && q[3] == 0x7F && p[2] == q[2])
		flep_patches.blend_room_max_type = p[2];
	if ((p = img.At(0x47BF7B, 4)) && (q = img.At(0x47C5EB, 4))
	        && p[0] == 0x83 && p[1] == 0xF8 && p[3] == 0x7F
	        && q[0] == 0x83 && q[1] == 0xF8 && q[3] == 0x7F && p[2] == q[2])
		flep_patches.blend_mesh_max_type = p[2];

	// HWR_DrawSortList: cmp eax,N / push edi / ja default / jmp [eax*4+table].
	// A table entry in the patch area that is the two-poke stub gives a
	// type its factors.
	if ((p = img.At(0x47F175, 17)) && p[0] == 0x83 && p[1] == 0xF8 && p[3] == 0x57
	        && p[4] == 0x0F && p[5] == 0x87 && p[10] == 0xFF && p[11] == 0x24 && p[12] == 0x85) {
		const int32_t last = p[2] < 15 ? p[2] : 15;
		uint32_t table;
		memcpy(&table, p + 13, 4);
		for (int32_t t = 0; t <= last; t++) {
			const uint8_t *e = img.At(table + 4 * t, 4);
			if (!e)
				break;
			uint32_t entry;
			memcpy(&entry, e, 4);
			static const uint8_t poke_src[6] = { 0xC6, 0x05, 0x17, 0xF3, 0x47, 0x00 };
			static const uint8_t poke_dst[6] = { 0xC6, 0x05, 0x26, 0xF3, 0x47, 0x00 };
			const uint8_t *stub = entry >= 0x800000 ? img.At(entry, 14) : NULL;
			if (stub && memcmp(stub, poke_src, 6) == 0 && memcmp(stub + 7, poke_dst, 6) == 0) {
				flep_patches.blend_stub_mask |= (uint16_t)(1 << t);
				flep_patches.blend_src[t] = stub[6];
				flep_patches.blend_dst[t] = stub[13];
			}
		}
	}

	// A chain of `cmp <type operand>, imm / je take` in a patch-area stub,
	// closed by a jmp: the types one site admits. `head` is the compare's
	// opcode bytes, the immediate is `imm_size` bytes wide.
	auto chain = [&img](uint32_t site, const uint8_t *head, size_t head_size, size_t imm_size) -> uint16_t {
		const uint32_t target = PatchAreaJump(img, site);
		const size_t step = head_size + imm_size + 2;
		uint16_t mask = 0;
		for (int32_t i = 0; target && i < 16; i++) {
			const uint8_t *c = img.At(target + (uint32_t)(i * step), step);
			if (!c || memcmp(c, head, head_size) != 0 || c[head_size + imm_size] != 0x74)
				break;
			if (c[head_size] < 16)
				mask |= (uint16_t)(1 << c[head_size]);
		}
		return mask;
	};
	static const uint8_t cmp_ax[2] = { 0x66, 0x3D };              // cmp ax, imm16
	static const uint8_t cmp_at_eax[3] = { 0x66, 0x83, 0x38 };    // cmp word [eax], imm8
	static const uint8_t cmp_at_edi[3] = { 0x66, 0x83, 0x3F };    // cmp word [edi], imm8
	flep_patches.blend_pass2_mask = chain(0x47EF8C, cmp_ax, 2, 2) & chain(0x47EFD5, cmp_ax, 2, 2);
	flep_patches.blend_nofog_mask = chain(0x481D16, cmp_at_eax, 3, 1) & chain(0x4823D1, cmp_at_edi, 3, 1);
}

// FLEP's vertex shader patch and the static lighting built on it (see the
// header). The table address is the operand of the first instruction of the
// room hook, its end the operand of the loop's compare - read, not assumed.
static void NGDetectVertexShader(const NG_FLEP_IMAGE &img) {
	const uint32_t room_hook = PatchAreaJump(img, 0x470B13);
	const uint8_t *p = room_hook ? img.At(room_hook, 5) : NULL;
	if (p && p[0] == 0xB9) {   // mov ecx, <table>
		uint32_t table;
		memcpy(&table, p + 1, 4);
		const uint8_t *recs = img.At(table, 64 * 20);
		if (recs) {
			flep_patches.vertex_shader_base = true;
			for (int32_t i = 0; i < 64; i++) {
				const uint8_t *r = recs + i * 20;
				NG_FLEP_VS_RULE *rule = &flep_patches.vertex_shader_rules[i];
				rule->condition = (int16_t)(r[0] | (r[1] << 8));
				rule->level = (int8_t)r[2];
				rule->desc1 = (int16_t)(r[4] | (r[5] << 8));
				rule->desc2 = (int16_t)(r[6] | (r[7] << 8));
				rule->type = r[8];
				rule->blend1 = (int8_t)r[9];
				rule->blend2 = (int8_t)r[10];
				rule->op = (int8_t)r[11];
				memcpy(rule->colour1, r + 12, 4);
				memcpy(rule->colour2, r + 16, 4);
				if (rule->type && rule->condition != -1)
					flep_patches.vertex_shader_conditions = true;
			}
		}
	}

	// The per-vertex stub of the static lighting: mov ebx,eax / emms / mov
	// eax,ebp / shl eax,5 - the stock colour kept, the vertex index scaled.
	static const uint8_t static_stub[9] = { 0x89, 0xC3, 0x0F, 0x77, 0x89, 0xE8, 0xC1, 0xE0, 0x05 };
	const uint32_t static_hook = PatchAreaJump(img, 0x47BB0C);
	if (static_hook && PatchAreaJump(img, 0x47B9F0) && BytesAt(img, static_hook, static_stub, sizeof(static_stub)))
		flep_patches.static_dynamic_lighting = true;
}

// A rule belongs to a level when it is used and names that level or none.
static bool VertexShaderRuleOfLevel(const NG_FLEP_VS_RULE *rule) {
	return rule->type && (rule->level == -1 || rule->level == gfCurrentLevel);
}

// A rule's CONDITION is a TriggerGroup (log 1322). The patch keeps one "in
// force" byte a rule (+3) and renews all 64, in the table's order, at the head
// of every game cycle (0x448B5C -> 0x816270, behind TRNG's own cycle start at
// 0x448B55 and before the keys are read): off in another level, on without a
// condition, else what TRNG's service 15 (SRV_F_PerformTriggerGroup: thunk
// 0x10002441, 0x10031793 -> 0x1007624e) answers. The group is PERFORMED: an
// action in it runs too, every cycle. At the end of a level and of the title
// (0x451C92, 0x45202C) every rule with a condition goes off until the next
// cycle asks again. Nothing of it is saved; the next cycle knows.
static bool vs_condition_holds[64];

void NGFlepVertexShaderCycle() {
	const NG_FLEP_EXE_PATCHES *fp = NGFlepExePatches();
	if (!fp->vertex_shader_conditions)
		return;

	for (int32_t i = 0; i < 64; i++) {
		const NG_FLEP_VS_RULE *rule = &fp->vertex_shader_rules[i];
		if (rule->condition == -1 || !rule->type)
			continue;
		const bool held = vs_condition_holds[i];
		vs_condition_holds[i] = VertexShaderRuleOfLevel(rule) &&
		                        NGTriggerGroupFunction((uint32_t)rule->condition, TRIGGER_GROUP_EXECUTION_MULTIPLE);
		if (held != vs_condition_holds[i] && T4P_GETENV("T4P_DEBUG_FLEP_VS_CONDITION")) {
			fprintf(stderr, "FLEP_VS_CONDITION: gc=%u rule %d group %d -> %s\n", (uint32_t)GlobalCounter, i + 1, rule->condition, vs_condition_holds[i] ? "on" : "off");
			fflush(stderr);
		}
	}
}

void NGFlepVertexShaderLevelEnd() {
	memset(vs_condition_holds, 0, sizeof(vs_condition_holds));
}

const NG_FLEP_VS_RULE *NGFlepVertexShaderRule(int32_t type, int32_t desc1_value, int32_t desc2_value) {
	const NG_FLEP_EXE_PATCHES *fp = NGFlepExePatches();
	if (!fp->vertex_shader_base)
		return NULL;

	// The rules that belong to the level (their conditions are asked below):
	// most games have none, and this is asked for every room and every static
	// of every frame.
	static int32_t cached_level = -1;
	static uint8_t in_force[64];
	static int32_t in_force_count = 0;
	if (cached_level != gfCurrentLevel) {
		cached_level = gfCurrentLevel;
		in_force_count = 0;
		for (int32_t i = 0; i < 64; i++) {
			const NG_FLEP_VS_RULE *rule = &fp->vertex_shader_rules[i];
			if (!VertexShaderRuleOfLevel(rule))
				continue;
			if (rule->type > 5) {
				// No match routine of the patch tests for it: inert there too.
				NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "FLEP vertex shader rule %d: subject type %d (desc %d / %d) is not a type the patch knows", i + 1, rule->type, rule->desc1, rule->desc2);
				continue;
			}
			in_force[in_force_count++] = (uint8_t)i;
		}
	}

	for (int32_t n = 0; n < in_force_count; n++) {
		const NG_FLEP_VS_RULE *rule = &fp->vertex_shader_rules[in_force[n]];
		if (rule->type != type)
			continue;
		if (rule->condition != -1 && !vs_condition_holds[in_force[n]])
			continue;
		if (type == 1 || type == 2) {
			// 0x8169F1 / 0x816B01: desc2 against the room number first, then
			// desc1 as a `test` against the room's flags.
			if (rule->desc2 != -1 && rule->desc2 != (int16_t)desc2_value)
				continue;
			if (rule->desc1 != -1 && !((uint16_t)rule->desc1 & (uint16_t)desc1_value))
				continue;
		} else if (type == 3) {
			// 0x816B7E: desc2 against the mesh number first, then desc1
			// against the slot - both for equality.
			if (rule->desc2 != -1 && rule->desc2 != (int16_t)desc2_value)
				continue;
			if (rule->desc1 != -1 && rule->desc1 != (int16_t)desc1_value)
				continue;
		} else if (rule->desc1 != -1 && rule->desc1 != (int16_t)desc1_value) {
			continue;   // types 4 (0x816C32) and 5 (0x84C7D7): the slot only
		}
		return rule;
	}
	return NULL;
}

const NG_FLEP_VS_RULE *NGFlepVertexShaderMeshRule(int32_t type) {
	if (!ng_flep_vs.from_exe)
		return NULL;
	return NGFlepVertexShaderRule(type, ng_flep_vs.desc1, ng_flep_vs.desc2);
}

const NG_FLEP_VS_RULE *NGFlepVertexShaderStampRule(int16_t stamp) {
	const int32_t slot = (int16_t)(uint16_t)((uint16_t)stamp << 6) >> 6;
	const int32_t mesh = stamp >> 10;
	// 0x816DEF: a mesh of -1 looks for type 4 only, any other for type 3 only.
	return mesh == -1 ? NGFlepVertexShaderRule(4, slot, 0) : NGFlepVertexShaderRule(3, slot, mesh);
}

// One blend of the table at 0x8161A4 on a channel (16-bit lanes in the patch,
// values 0..255 here).
static int32_t VertexShaderBlendChannel(int32_t mode, int32_t a, int32_t b) {
	switch (mode) {
		case 1: return (a * b) >> 8;                // 0x8161D0 multiply
		case 2: return a + b - ((a * b) >> 8);      // 0x8161E0 screen
		case 3: return b > a ? a : b;               // 0x816200 darken
		case 4: return a > b ? a : b;               // 0x816210 lighten
		case 5: return a > b ? a - b : b - a;       // 0x816220 difference
	}
	return a;                                       // -1, 0: 0x8161C0 is a bare ret
}

void NGFlepVertexShaderBlend(const NG_FLEP_VS_RULE *rule, int32_t bgr[3]) {
	for (int32_t c = 0; c < 3; c++) {
		bgr[c] = VertexShaderBlendChannel(rule->blend1, bgr[c], rule->colour1[c]);
		bgr[c] = VertexShaderBlendChannel(rule->blend2, bgr[c], rule->colour2[c]);
	}
}

int32_t NGFlepVertexShaderOp(const NG_FLEP_VS_RULE *rule, int32_t a, int32_t b) {
	switch (rule->op) {                             // table 0x816234
		case 1: return (a + b) >> 1;                // 0x816250
		case 2: return (a - b) >> 1;                // 0x816260
	}
	return a >> 1;                                  // -1, 0: 0x816240
}

// FLEP's black smoke patch (see the header).
static void NGDetectSparkBlend(const NG_FLEP_IMAGE &img) {
	static const uint8_t drawer[6] = { 0x66, 0x0F, 0xBE, 0xD3, 0x90, 0x90 };   // movsx dx, bl
	if (BytesAt(img, 0x4861E0, drawer, sizeof(drawer)))
		flep_patches.spark_transtype_is_drawtype = true;

	// mov byte [esi+0x2E /*TransType*/], imm8
	const struct { uint32_t va; uint8_t *out; } sites[3] = {
		{ 0x4361FA, &flep_patches.smoke_black_transtype },
		{ 0x434AA4, &flep_patches.explosion_smoke_transtype },
		{ 0x4348F8, &flep_patches.explosion_smoke_end_transtype },
	};
	for (int32_t i = 0; i < 3; i++) {
		const uint8_t *p = img.At(sites[i].va, 4);
		if (p && p[0] == 0xC6 && p[1] == 0x46 && p[2] == 0x2E)
			*sites[i].out = p[3];
	}
}

// FLEP "Extended steam / smoke emitter OCBs": the parts of its stub the manifest
// does not carry (log 1025). 0x436142 -> the mask half (0x8153E0), 0x4361BE ->
// the parameter half (0x8154C0); the layout is the patch database's own.
static uint32_t JumpTarget(const NG_FLEP_IMAGE &img, uint32_t va);

static void NGDetectEmitterBlocks(const NG_FLEP_IMAGE &img) {
	const uint32_t mask_half = JumpTarget(img, 0x436142);
	const uint32_t param_half = JumpTarget(img, 0x4361BE);
	if (!mask_half || !param_half)
		return;

	// the blocks for "any other OCB": white 0x8157CB / 0x815443, black 0x815AF0 / 0x815493
	static const struct { uint32_t block, mask; } where[2] = { { 0x30B, 0x63 }, { 0x630, 0xB3 } };
	for (int32_t i = 0; i < 2; i++) {
		const uint8_t *p = img.At(param_half + where[i].block, 0x27);
		const uint8_t *m = img.At(mask_half + where[i].mask, 4);
		NG_FLEP_EMITTER_BLOCK *b = &flep_patches.emitter_ocb15[i];
		// push imm32 x2, push imm8 x6, push imm32, push imm8 x2, push imm32, push imm8
		if (!p || !m || m[0] != 0x6A || m[2] != 0xEB || p[0] != 0x68 || p[5] != 0x68 || p[0x0A] != 0x6A || p[0x0C] != 0x6A ||
		        p[0x0E] != 0x6A || p[0x10] != 0x6A || p[0x12] != 0x6A || p[0x14] != 0x6A || p[0x16] != 0x68 || p[0x1B] != 0x6A ||
		        p[0x1D] != 0x6A || p[0x1F] != 0x68 || p[0x24] != 0x6A)
			continue;
		b->present = true;
		b->mask = m[1];
		memcpy(b->start, p + 1, 4);
		memcpy(b->end, p + 6, 4);
		b->blend = p[0x0B];
		b->life = p[0x0D];
		b->size_low = p[0x0F];
		b->size_high = p[0x11];
		b->scalar = p[0x13];
		b->rotation = p[0x15];
		memcpy(&b->flags, p + 0x17, 2);
		b->sprite = p[0x1A];
		b->horizontal_speed = int8_t(p[0x1C]);
		b->friction = p[0x1E];
		memcpy(&b->gravity, p + 0x20, 4);
		b->max_yvel = int8_t(p[0x25]);
	}

	// 0x815BBF: cmp word [edi+2Ch],17Dh - the OCB, where FlexiblePatcher's copy has +0Ch, the slot
	static const uint8_t wrong_field[6] = { 0x66, 0x81, 0x7F, 0x2C, 0x7D, 0x01 };
	flep_patches.emitter_black_blend_dead = BytesAt(img, param_half + 0x6FF, wrong_field, sizeof(wrong_field));
}

// FLEP "Enable DOT3 bump mapping": three operands of the bump pass, each at two
// places (DrawBucket 0x470E00, DrawBuckets 0x471030) - the first pass's colour
// op (stock 2 SELECTARG1, patched 24 DOTPRODUCT3) and the second pass's two
// factors (stock 9 / 3 DESTCOLOR / SRCCOLOR, patched 5 / 3 SRCALPHA /
// SRCCOLOR). The shader has these two forms and no other (log 1322).
static void NGDetectBumpPass(const NG_FLEP_IMAGE &img) {
	static const uint32_t sites[3][2] = { { 0x470E89, 0x471099 }, { 0x470F4C, 0x471191 }, { 0x470F5B, 0x4711A0 } };
	static const uint8_t stock[3] = { 2, 9, 3 }, dot3[3] = { 24, 5, 3 };
	uint8_t v[3];
	for (int32_t i = 0; i < 3; i++) {
		const uint8_t *a = img.At(sites[i][0], 2), *b = img.At(sites[i][1], 2);
		if (!a || !b || a[0] != 0x6A || b[0] != 0x6A || a[1] != b[1])
			return;
		v[i] = a[1];
	}
	if (memcmp(v, dot3, 3) == 0)
		flep_patches.bump_dot3 = true;
	else if (memcmp(v, stock, 3) != 0)
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "bump mapping: the exe's passes use colour op %d and blend factors %d / %d - drawn as the stock ones", v[0], v[1], v[2]);
}

// FLEP "Sample rate": the wave format of every sound buffer (0x52A96C, set at
// 0x4719D2) gets the parameter, and DSAdjustPitch multiplies by that word
// (0x4717ED: `fimul [0x52A96C]`) where the stock exe has its constant 22050.
static void NGDetectSampleRate(const NG_FLEP_IMAGE &img) {
	static const uint8_t pitch[6] = { 0xDA, 0x0D, 0x6C, 0xA9, 0x52, 0x00 };
	const uint8_t *p = img.At(0x4719D2, 10);
	int32_t rate;
	if (!BytesAt(img, 0x4717ED, pitch, sizeof(pitch)) || !p || p[0] != 0xC7 || p[1] != 0x05)
		return;
	memcpy(&rate, p + 6, 4);
	if (rate >= 4000 && rate <= 192000)
		flep_patches.sample_rate = rate;
}

// FLEP "Remap regenerating pickups array": its stub from RegeneratePickups'
// "is it gone?" (0x456AFF -> 0x84D120) asks for slot 0x160, UZI_AMMO_ITEM, too.
static void NGDetectRegeneratingPickups(const NG_FLEP_IMAGE &img) {
	static const uint8_t head[3] = { 0x80, 0xFA, 0x06 }, uzi[5] = { 0x66, 0x81, 0xFA, 0x60, 0x01 };
	const uint32_t stub = PatchAreaJump(img, 0x456AFF);
	if (stub && BytesAt(img, stub, head, sizeof(head)) && BytesAt(img, stub + 0x0C, uzi, sizeof(uzi)))
		flep_patches.regenerating_uzi_ammo = true;
}

// A D3DBLEND value this port can reproduce (0 is none).
static bool BlendFactorUsable(uint8_t f) {
	return f >= 1 && f <= 11;
}

// The two factors as Direct3D reads them: the obsolete BOTHSRCALPHA (12) and
// BOTHINVSRCALPHA (13), valid for the SOURCE factor only, name both of them.
static void BlendPair(uint8_t *src, uint8_t *dst) {
	if (*src == 12) {
		*src = 5;    // SRCALPHA
		*dst = 6;    // INVSRCALPHA
	} else if (*src == 13) {
		*src = 6;
		*dst = 5;
	}
}

bool NGFlepBlendFactors(int32_t drawtype, uint8_t *src, uint8_t *dst) {
	const NG_FLEP_EXE_PATCHES *fp = NGFlepExePatches();
	if (drawtype < 0 || drawtype > 15 || !(fp->blend_stub_mask & (1 << drawtype)))
		return false;
	uint8_t s = fp->blend_src[drawtype], d = fp->blend_dst[drawtype];
	BlendPair(&s, &d);
	if (!BlendFactorUsable(s) || !BlendFactorUsable(d))
		return false;
	*src = s;
	*dst = d;
	return true;
}

// A face of one of the author's own types (11..13) whose two values were never
// set, or are none of Direct3D's: what Windows shows is the graphics driver's
// affair, here it is not drawn - and the log says so, once a type (log 1322;
// until then it was dropped without a word).
void NGFlepReportUndrawnType(int32_t drawtype) {
	static uint32_t reported;
	const NG_FLEP_EXE_PATCHES *fp = NGFlepExePatches();
	if (drawtype < 0 || drawtype > 15 || !(fp->blend_stub_mask & (1 << drawtype)) || (reported & (1u << drawtype)))
		return;
	reported |= 1u << drawtype;
	NGLog(NG_LOG_TYPE_ERROR, "FLEP blending mode %d is used, but the game sets its operations to %d / %d, which are none of Direct3D's (1 to 11) - such faces are not drawn", drawtype, fp->blend_src[drawtype], fp->blend_dst[drawtype]);
}

bool NGFlepDrawtypeIsAdditiveClass(int32_t drawtype) {
	if (drawtype == 2)
		return true;
	uint8_t src, dst;
	return NGFlepBlendFactors(drawtype, &src, &dst);
}

// lara_col_hang's two patches. Read from every image, also a hand-patched exe:
// AoD Redux and Himalayan Mysteries carry both and have no FLEP image (log 739).
static void NGDetectHangPatches(const NG_FLEP_IMAGE &img) {
	// --- lara_col_hang: the two FLEP hang patches ---
	// 0x425e9f: stock 0F 85 5A 01 00 00 (jnz "not on the grab anim's frame
	// 21" -> skip the climb-up half). Patched: six NOPs = climb up from any
	// hang frame.
	if (BytesAt(img, 0x425e9f, kNop6, sizeof(kNop6)))
		flep_patches.hang_climb_any_frame = true;
	// 0x425ed9: stock 2B 6F 10 3B E8 (sub ebp,[edi+0x10]; cmp ebp,eax -
	// front_floor - front_ceiling vs the duck tolerance). Patched: E9 rel32
	// into a trampoline that re-runs the test and, when it fails, compares
	// against a WIDER constant, forces the duck flag and jumps past the
	// side-ceiling checks. Follow the jump, verify every branch target,
	// extract the constant.
	do {
		const uint32_t target = PatchAreaJump(img, 0x425ed9);   // trampoline VA
		const uint8_t *body = target ? img.At(target, 34) : NULL;
		if (!body)
			break;
		// sub ebp,[edi+0x10]; cmp ebp,eax; jge ..; cmp ebp,imm32; jl ..;
		// or edx,0x20000000 (the duck input bit); jmp ..
		static const uint8_t head[5] = { 0x2B, 0x6F, 0x10, 0x3B, 0xE8 };
		static const uint8_t or_duck[6] = { 0x81, 0xCA, 0x00, 0x00, 0x00, 0x20 };
		if (memcmp(body, head, sizeof(head)) != 0 ||
		        body[5] != 0x0F || body[6] != 0x8D ||
		        body[11] != 0x81 || body[12] != 0xFD ||
		        body[17] != 0x0F || body[18] != 0x8C ||
		        memcmp(body + 23, or_duck, sizeof(or_duck)) != 0 ||
		        body[29] != 0xE9)
			break;
		int32_t rel_pass, rel_fail, rel_skip, gap;
		memcpy(&rel_pass, body + 7, 4);
		memcpy(&gap, body + 13, 4);
		memcpy(&rel_fail, body + 19, 4);
		memcpy(&rel_skip, body + 30, 4);
		if (target + 11 + (uint32_t)rel_pass != 0x425ee0 ||    // jge -> the left_ceiling2 check
		        target + 23 + (uint32_t)rel_fail != 0x425f40 ||  // jl  -> the fail path
		        target + 34 + (uint32_t)rel_skip != 0x425ef0 ||  // jmp -> the abs(l2-r2) compare
		        gap >= 0)
			break;
		flep_patches.hang_pullup_min_gap = gap;
	} while (0);
}

// The patches of log 739: behaviour the port used to have in every game
// (upstream Tomb4Plus "fixes") and that the original has only with a FLEP
// patch. All are read by address: plain byte changes in .text / .data, or a
// jump into the patch area whose stub starts with known bytes. Safe on any
// image, also a hand-patched exe.
static void NGDetectFormerlyAlwaysOn(const NG_FLEP_IMAGE &img) {
	const uint8_t *p;

	NGDetectHangPatches(img);

	// 0x475F44: stock `jle skip; push 2; push 0; push 74h`, patched `push 2;
	// push 0; push 74h; jle +4`.
	static const uint8_t medi[8] = { 0x6A, 0x02, 0x6A, 0x00, 0x6A, 0x74, 0x7E, 0x04 };
	flep_patches.medipack_hotkey_always = BytesAt(img, 0x475F44, medi, sizeof(medi));

	// 0x43008E: 7D (jge) -> 7F (jg) behind `cmp edi,100h` at 0x43007F.
	if ((p = img.At(0x43007F, 16)) && p[0] == 0x81 && p[1] == 0xFF && p[2] == 0x00 && p[3] == 0x01)
		flep_patches.wade_exit_at_one_click = p[15] == 0x7F;

	// 0x4ACC78: CrowbarDoorPos {-412, 0, z}.
	if ((p = img.At(0x4ACC78, 12))) {
		int32_t pos[3];
		memcpy(pos, p, sizeof(pos));
		if (pos[0] == -412 && pos[1] == 0 && pos[2] > 0 && pos[2] < 1024)
			flep_patches.crowbar_door_z = pos[2];
	}

	// 0x43BD24: C1 E0 ib (shl eax,ib).
	if ((p = img.At(0x43BD24, 3)) && p[0] == 0xC1 && p[1] == 0xE0 && (p[2] == 0x18 || p[2] == 0x19))
		flep_patches.inventory_mesh_alpha_shift = p[2];

	// 0x4553A1 / 0x4553C3: F7 D8 (neg eax) -> F7 D0 (not eax).
	static const uint8_t not_eax[2] = { 0xF7, 0xD0 };
	flep_patches.bridge_offset_not_x = BytesAt(img, 0x4553A1, not_eax, 2);
	flep_patches.bridge_offset_not_z = BytesAt(img, 0x4553C3, not_eax, 2);

	// 0x4269EF: `je <drop>` behind `test cl,40h` NOPed.
	flep_patches.corner_shimmy_no_action = BytesAt(img, 0x4269EF, kNop6, sizeof(kNop6));

	// 0x476FBC -> `mov eax,ebx; sar eax,1Fh; not eax; and ebx,eax`.
	{
		static const uint8_t clamp[9] = { 0x89, 0xD8, 0xC1, 0xF8, 0x1F, 0xF7, 0xD0, 0x21, 0xC3 };
		const uint32_t stub = PatchAreaJump(img, 0x476FBC);
		flep_patches.shadow_bulb_clamp = stub && BytesAt(img, stub, clamp, sizeof(clamp));
	}

	// 0x44BD1A -> `mov dword [esi+edx+15CEh /*il.room_number*/],0FFh`.
	{
		static const uint8_t reset[11] = { 0xC7, 0x84, 0x16, 0xCE, 0x15, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x00 };
		const uint32_t stub = PatchAreaJump(img, 0x44BD1A);
		flep_patches.flipmap_light_reset = stub && BytesAt(img, stub, reset, sizeof(reset));
	}

	// 0x423F50: `and ecx,0FFFFh` -> `movsx ecx,cx` + 3 NOPs.
	static const uint8_t movsx_cx[3] = { 0x0F, 0xBF, 0xC9 };
	flep_patches.rope_velocity_signed = BytesAt(img, 0x423F50, movsx_cx, sizeof(movsx_cx));

	// 0x48796F: `call phd_TranslateAbs` -> jmp to `call phd_TranslateAbs; movzx
	// eax,byte [esi+22h]; shl eax,8; push eax; call phd_RotY ...`.
	{
		const uint32_t stub = PatchAreaJump(img, 0x48796F);
		static const uint8_t yrot[7] = { 0x0F, 0xB6, 0x46, 0x22, 0xC1, 0xE0, 0x08 };
		flep_patches.debris_rotates = stub && (p = img.At(stub, 12)) && p[0] == 0xE8 && memcmp(p + 5, yrot, sizeof(yrot)) == 0;
	}

	// Hair. The switch table at 0x420680 holds five code addresses; entry 4
	// (LW_WADE) is 0x420479 (the water case) in stock, 0x42044F (the above-water
	// case) with "Fix hair while wading".
	if ((p = img.At(0x420690, 4))) {
		uint32_t target;
		memcpy(&target, p, 4);
		flep_patches.hair_wade_as_above_water = target == 0x42044F;
	}
	{
		// 0x420474 -> `mov [esi+8],ecx; mov ecx,[esp+14h]; sub ebp,ecx; cmp ebp,100h`.
		static const uint8_t snap[15] = { 0x89, 0x4E, 0x08, 0x8B, 0x4C, 0xE4, 0x14, 0x29, 0xCD, 0x81, 0xFD, 0x00, 0x01, 0x00, 0x00 };
		const uint32_t stub = PatchAreaJump(img, 0x420474);
		flep_patches.hair_floor_snap = stub && BytesAt(img, stub, snap, sizeof(snap));
		// 0x42043C -> `mov eax,[esp+20h]; cmp eax,NO_HEIGHT`.
		static const uint8_t node[9] = { 0x8B, 0x44, 0xE4, 0x20, 0x3D, 0x00, 0x81, 0xFF, 0xFF };
		const uint32_t stub2 = PatchAreaJump(img, 0x42043C);
		flep_patches.hair_per_node_water = stub2 && BytesAt(img, stub2, node, sizeof(node));
	}

	// Wade step-down: both hooks land on `add esp,8; test eax,eax; jne ..; cmp
	// word [lara.water_status],4`.
	{
		static const uint8_t head[5] = { 0x83, 0xC4, 0x08, 0x85, 0xC0 };
		static const uint8_t wade[8] = { 0x66, 0x83, 0x3D, 0xCC, 0xDE, 0x80, 0x00, 0x04 };
		const uint32_t sites[2] = { 0x42801F, 0x428103 };
		bool *flags[2] = { &flep_patches.wade_step_down_back, &flep_patches.wade_step_down_side };
		for (int32_t i = 0; i < 2; i++) {
			const uint32_t stub = PatchAreaJump(img, sites[i]);
			*flags[i] = stub && BytesAt(img, stub, head, sizeof(head)) && BytesAt(img, stub + 11, wade, sizeof(wade));
		}
	}

	// 0x427FD9: `addr16 push esi; call <lara_col_back_fix>; add esp,4` over the
	// stock frame test; its two parameters are bytes in the patch area.
	if ((p = img.At(0x427FD9, 10)) && p[0] == 0x67 && p[1] == 0x56 && p[2] == 0xE8 &&
	        p[7] == 0x83 && p[8] == 0xC4 && p[9] == 0x04) {
		const uint8_t *q = img.At(0x84D3A0, 2);
		if (q) {
			flep_patches.backstep_frames_patched = true;
			flep_patches.backstep_start_frame = q[0];
			flep_patches.backstep_end_frame = q[1];
		}
	}

	// 0x457D8E -> `movsx ecx,word [ebp+14h]` (the sarcophagus's animation), and
	// 0x457D95 reads the frame from ebp instead of edi (0F BF 45 16).
	{
		static const uint8_t own[4] = { 0x0F, 0xBF, 0x4D, 0x14 };
		const uint32_t stub = PatchAreaJump(img, 0x457D8E);
		flep_patches.sarcophagus_own_frame = stub && BytesAt(img, stub, own, sizeof(own)) &&
			(p = img.At(0x457D95, 4)) && p[2] == 0x45;
	}

	// GetFloor's first compare, 0x449920, jumps into the patch area; so do the
	// other twelve sites of "Fix sector boundaries". One flag for all: the
	// patch is all or nothing in every image seen.
	flep_patches.sector_boundary_fix = PatchAreaJump(img, 0x449920) != 0 && PatchAreaJump(img, 0x4499C0) != 0 &&
		PatchAreaJump(img, 0x449B4D) != 0 && PatchAreaJump(img, 0x432802) != 0;

	// Shadows. 0x485480 (S_PrintShadow's entry) -> the sprite shadow; 0x485499
	// -> `mov esi,[esp+1BCh]; push divisor; push outer; push inner; ...; call
	// S_PrintCircleShadow`.
	{
		// `sub esp,1B0h; movsx eax,word [esp+1B4h]` - the same routine in FLEP's
		// stub and in TREP's (AoD Redux, Himalayan Mysteries).
		static const uint8_t head[14] = { 0x81, 0xEC, 0xB0, 0x01, 0x00, 0x00, 0x0F, 0xBF, 0x84, 0x24, 0xB4, 0x01, 0x00, 0x00 };
		const uint32_t stub = PatchAreaJump(img, 0x485480);
		flep_patches.shadow_smooth = stub && BytesAt(img, stub, head, sizeof(head));
		flep_patches.shadow_smooth_read = flep_patches.shadow_smooth && NGReadSmoothShadow(img, stub);
	}
	{
		const uint32_t stub = PatchAreaJump(img, 0x485499);
		if (stub && (p = img.At(stub, 22)) && p[0] == 0x8B && p[1] == 0xB4 && p[7] == 0x68 && p[12] == 0x68 && p[17] == 0x68) {
			uint32_t divisor;
			memcpy(&divisor, p + 8, 4);
			memcpy(&flep_patches.shadow_circle_outer, p + 13, 4);
			memcpy(&flep_patches.shadow_circle_inner, p + 18, 4);
			if (divisor > 0 && divisor < 256) {
				flep_patches.shadow_circle = true;
				flep_patches.shadow_circle_divisor = (uint8_t)divisor;
			}
		}
	}
}

// The target of an `E9 rel32` at `va`, wherever it lands (TREP-era patches keep
// their stubs in the exe's .data, FLEP's in the patch area), or 0.
static uint32_t JumpTarget(const NG_FLEP_IMAGE &img, uint32_t va) {
	const uint8_t *p = img.At(va, 5);
	if (!p || p[0] != 0xE9)
		return 0;
	int32_t rel;
	memcpy(&rel, p + 1, 4);
	const uint32_t target = va + 5 + (uint32_t)rel;
	return img.At(target, 1) ? target : 0;
}

static bool IsNops(const NG_FLEP_IMAGE &img, uint32_t va, size_t n) {
	const uint8_t *p = img.At(va, n);
	if (!p)
		return false;
	for (size_t i = 0; i < n; i++) {
		if (p[i] != 0x90)
			return false;
	}
	return true;
}

// The patches of log 741: effects the port did not have in any game (the NEVER
// list of docs/flep-patch-census.md). Read by address like the 739 set; safe on
// any image, also a hand-patched exe.
static void NGDetectMissingEffects(const NG_FLEP_IMAGE &img) {
	const uint8_t *p;

	// 0x43B3EB / 0x43B418: `movsx ecx,ax; mov eax,2AAAAAABh; imul ecx ...` ->
	// `mov edx,eax` + NOPs.
	static const uint8_t raw_shells[4] = { 0x8B, 0xD0, 0x90, 0x90 };
	flep_patches.inv_shotgun_no_divider = BytesAt(img, 0x43B3EB, raw_shells, 4) && BytesAt(img, 0x43B418, raw_shells, 4);

	// SetGunFlash: 0x439568 `add esp,8` -> `jmp 0x439501`, which jumps to
	// `cmp eax,2; jne ..; mov word [esp+2],y; mov word [esp+4],z; ...`.
	{
		static const uint8_t back[2] = { 0xEB, 0x97 };
		static const uint8_t head[10] = { 0x83, 0xF8, 0x02, 0x75, 0x20, 0x66, 0xC7, 0x44, 0x24, 0x02 };
		static const uint8_t mid[5] = { 0x66, 0xC7, 0x44, 0x24, 0x04 };
		const uint32_t stub = BytesAt(img, 0x439568, back, 2) ? JumpTarget(img, 0x439501) : 0;
		if (stub && (p = img.At(stub, 19)) && memcmp(p, head, sizeof(head)) == 0 && memcmp(p + 12, mid, sizeof(mid)) == 0) {
			flep_patches.shotgun_gunflash = true;
			flep_patches.shotgun_gunflash_y = (int16_t)(p[10] | (p[11] << 8));
			flep_patches.shotgun_gunflash_z = (int16_t)(p[17] | (p[18] << 8));
		}
	}

	// S_DrawHealthBar 0x47B590 -> `push eax; mov eax,[lara_item]; cmp word
	// [eax+22h],0; pop eax; jg ..; cmp esi,1; jne ..; ...; movsx eax,word
	// [ecx+disp32]` (the string's offset in the script's index table).
	{
		static const uint8_t head[13] = { 0x50, 0xA1, 0x1C, 0xE0, 0x80, 0x00, 0x66, 0x83, 0x78, 0x22, 0x00, 0x58, 0x7F };
		const uint32_t stub = JumpTarget(img, 0x47B590);
		if (stub && (p = img.At(stub, 0x2A)) && memcmp(p, head, sizeof(head)) == 0 &&
		        p[0x22] == 0x0F && p[0x23] == 0xBF && p[0x24] == 0x81) {
			int32_t disp;
			memcpy(&disp, p + 0x25, 4);
			if (disp > 0 && disp < 0x2000 && !(disp & 1))
				flep_patches.game_over_string = disp / 2;
		}
	}

	flep_patches.no_shot_thump_shotgun = IsNops(img, 0x4290E0, 5);
	flep_patches.no_shot_thump_right = IsNops(img, 0x42BCFE, 5);
	flep_patches.no_shot_thump_left = IsNops(img, 0x42BF14, 5);

	// 0x4160EA: `cmp eax,32h; jge <no impale>` - the jge NOPed.
	if ((p = img.At(0x4160EA, 5)) && p[0] == 0x83 && p[1] == 0xF8 && p[2] == 0x32)
		flep_patches.spikes_impale_any_height = p[3] == 0x90 && p[4] == 0x90;

	// Medipacks. Small: `add word [reg+22h],imm16` in place. Large: stock adds a
	// register holding 1000; the patch jumps to a stub with its own immediate.
	if ((p = img.At(0x43E2E8, 6)) && p[0] == 0x66 && p[1] == 0x81 && p[2] == 0x41 && p[3] == 0x22)
		flep_patches.medi_small_inv_heal = (int16_t)(p[4] | (p[5] << 8));
	if ((p = img.At(0x475F35, 6)) && p[0] == 0x66 && p[1] == 0x81 && p[2] == 0x47 && p[3] == 0x22)
		flep_patches.medi_small_hotkey_heal = (int16_t)(p[4] | (p[5] << 8));
	{
		// -> `mov [lara.dpoisoned],bx; add word [ecx+22h],imm16`.
		static const uint8_t head[11] = { 0x66, 0x89, 0x1D, 0xF2, 0xDE, 0x80, 0x00, 0x66, 0x81, 0x41, 0x22 };
		uint32_t stub = JumpTarget(img, 0x43E329);
		if (stub && (p = img.At(stub, 13)) && memcmp(p, head, sizeof(head)) == 0)
			flep_patches.medi_large_inv_heal = (int16_t)(p[11] | (p[12] << 8));
		// -> `add word [edi+22h],imm16`.
		stub = JumpTarget(img, 0x475FCC);
		if (stub && (p = img.At(stub, 6)) && p[0] == 0x66 && p[1] == 0x81 && p[2] == 0x47 && p[3] == 0x22)
			flep_patches.medi_large_hotkey_heal = (int16_t)(p[4] | (p[5] << 8));
	}

	// 0x43917B: `cmp edx,28h` (stock form, TREP changes the byte) or `cmp
	// dl,0C8h` (FLEP).
	if ((p = img.At(0x43917B, 3)) && p[1] == 0xFA && (p[0] == 0x83 || p[0] == 0x80) && p[2] >= 40)
		flep_patches.max_bubbles = p[2];

	flep_patches.stats_kills_global = IsNops(img, 0x451D25, 5);

	// The cog switch: the four stores of the forced stand NOPed (the first is
	// the animation number, six bytes at 0x46256E), and both hooks present.
	{
		static const uint8_t regrab[5] = { 0x66, 0x83, 0x7E, 0x10, 0x00 };   // cmp word [esi+10h],0
		const uint32_t stub = JumpTarget(img, 0x4624F6);
		flep_patches.cog_release_anim = IsNops(img, 0x46256E, 6) && IsNops(img, 0x46259F, 4) &&
			stub && BytesAt(img, stub, regrab, sizeof(regrab)) && JumpTarget(img, 0x46275C) != 0;
	}

	// 0x424900: `je` (74) -> `jmp` (EB) behind `test ax,ax` at 0x4248FD.
	if ((p = img.At(0x4248FD, 4)) && p[0] == 0x66 && p[1] == 0x85 && p[2] == 0xC0)
		flep_patches.crouch_with_any_weapon = p[3] == 0xEB;

	// ---- log 742 ----
	flep_patches.no_poison_wobble = IsNops(img, 0x48DCE7, 5);

	// 0x45EA0C: `xor ebx,ebx; mov bl,[eax+3]` -> `movzx ebx,byte [eax+3]; inc ebx`.
	static const uint8_t radius1[5] = { 0x0F, 0xB6, 0x58, 0x03, 0x43 };
	flep_patches.sound_radius_fix = BytesAt(img, 0x45EA0C, radius1, sizeof(radius1));

	// 0x425A75: `mov dword [jump_ok 0x4AB7F4], imm32`.
	if ((p = img.At(0x425A75, 7)) && p[0] == 0xC7 && p[1] == 0x05 && p[2] == 0xF4 && p[3] == 0xB7 && p[4] == 0x4A)
		flep_patches.run_jump_no_delay = p[6] == 0x01;

	flep_patches.forwardjump_no_land_animate = IsNops(img, 0x425405, 5);

	// 0x422C2A: `mov [lara.torso_y_rot],ecx; je <camera>` - the test inverted.
	static const uint8_t hang_cam[8] = { 0x89, 0x0D, 0x6C, 0xDF, 0x80, 0x00, 0x74, 0x12 };
	flep_patches.hang2_camera_fix = BytesAt(img, 0x422C2A, hang_cam, sizeof(hang_cam));

	// 0x431677 -> `mov al,[edi+84h]; and al,0D0h; or al,10h`.
	{
		static const uint8_t push_on[10] = { 0x8A, 0x87, 0x84, 0x00, 0x00, 0x00, 0x24, 0xD0, 0x0C, 0x10 };
		const uint32_t stub = JumpTarget(img, 0x431677);
		flep_patches.surf_baddie_push = stub && BytesAt(img, stub, push_on, sizeof(push_on));
	}
	flep_patches.push_no_room_update_item = IsNops(img, 0x447225, 5);
	flep_patches.push_no_room_update_static = IsNops(img, 0x447655, 5);

	// 0x45702A -> `cmp dx,imm16; jl +4; mov dx,imm16; mov [PlinthPickUpBounds+6],dx`.
	{
		const uint32_t stub = JumpTarget(img, 0x45702A);
		if (stub && (p = img.At(stub, 11)) && p[0] == 0x66 && p[1] == 0x81 && p[2] == 0xFA && p[5] == 0x7C &&
		        p[7] == 0x66 && p[8] == 0xBA && p[3] == p[9] && p[4] == p[10])
			flep_patches.plinth_reach_cap = (int16_t)(p[3] | (p[4] << 8));
	}

	// 0x422494: `cmp eax,-1920` -> `jmp <the climb stance branch>`.
	static const uint8_t no_upjump[5] = { 0xE9, 0x00, 0x01, 0x00, 0x00 };
	flep_patches.no_ladder_upjump = BytesAt(img, 0x422494, no_upjump, sizeof(no_upjump));

	flep_patches.ahmet_no_heavy_trigger = IsNops(img, 0x4016D3, 5);

	// 0x453E36 -> `mov word [ecx+22h],4210h; mov dword [ecx+24h],0`.
	{
		static const uint8_t clear[13] = { 0x66, 0xC7, 0x41, 0x22, 0x10, 0x42, 0xC7, 0x41, 0x24, 0x00, 0x00, 0x00, 0x00 };
		const uint32_t stub = JumpTarget(img, 0x453E36);
		flep_patches.effect_flags_cleared = stub && BytesAt(img, stub, clear, sizeof(clear));
	}

	// 0x476E49: `test eax,eax; je` -> `nop; jmp`. 0x476F28: `test ecx,ecx; je` -> `jmp`.
	if ((p = img.At(0x476E49, 4)) && p[0] == 0x85 && p[1] == 0xC0)
		flep_patches.no_slot_point_ambient = p[2] == 0x90 && p[3] == 0xE9;
	if ((p = img.At(0x476F28, 3)) && p[0] == 0x85 && p[1] == 0xC9)
		flep_patches.no_slot_spot_attenuation = p[2] == 0xEB;

	// 0x476F3E: `mov edx,[esi+28h]; mov [edi+48h],edx` -> `mov edx,[esi+24h]` (log 1046).
	if ((p = img.At(0x476F3E, 6)) && p[0] == 0x8B && p[1] == 0x56 && p[3] == 0x89 && p[4] == 0x57 && p[5] == 0x48)
		flep_patches.spot_inner_angle = p[2] == 0x24;

	flep_patches.no_crowbar_sayno_door = IsNops(img, 0x44D97E, 5);
	if ((p = img.At(0x4621A3, 1)))
		flep_patches.no_crowbar_sayno_switch = p[0] == 0xC3;

	// 0x482B98: `add esp,3Ch; mov byte [App.Filtering 0x753940],ib`.
	{
		static const uint8_t force[9] = { 0x83, 0xC4, 0x3C, 0xC6, 0x05, 0x40, 0x39, 0x75, 0x00 };
		if (BytesAt(img, 0x482B98, force, sizeof(force)) && (p = img.At(0x482BA1, 1)))
			flep_patches.force_filtering = p[0] ? 1 : 0;
	}

	// 0x42F323: `call DoFlareInHand; jmp <stub tail>`, the stub opening `push
	// ebx; movsx ebx,word [lara.gun_status]`.
	{
		static const uint8_t wrap[6] = { 0xE8, 0x48, 0xFF, 0xFF, 0xFF, 0xE9 };
		static const uint8_t head[8] = { 0x53, 0x0F, 0xBF, 0x1D, 0xC2, 0xDE, 0x80, 0x00 };
		if (BytesAt(img, 0x42F323, wrap, sizeof(wrap))) {
			const uint32_t tail = JumpTarget(img, 0x42F328);
			flep_patches.safe_flare_throw = tail && BytesAt(img, tail - 0x12, head, sizeof(head));
		}
	}

	// ---- log 743 ----
	// 0x43F1E1: `test eax,eax; jne` -> `test eax,eax; xor eax,eax`.
	if ((p = img.At(0x43F1E1, 4)) && p[0] == 0x85 && p[1] == 0xC0)
		flep_patches.sentry_ignores_puzzle_item = p[2] == 0x31 && p[3] == 0xC0;

	flep_patches.mummy_no_stop_walk = IsNops(img, 0x40ABEC, 12);
	flep_patches.mummy_no_stop_run = IsNops(img, 0x40AC3F, 6);

	// 0x40B780: `cmp byte [gfCurrentLevel],5; je` - the je NOPed. 0x40B7C6: `cmp
	// ax,171h; je` - the je NOPed.
	if ((p = img.At(0x40B780, 9)) && p[0] == 0x80 && p[1] == 0x3D && p[6] == 0x05)
		flep_patches.baddy_pickups_any_level = p[7] == 0x90 && p[8] == 0x90;
	if ((p = img.At(0x40B7C6, 6)) && p[0] == 0x66 && p[1] == 0x3D && p[2] == 0x71 && p[3] == 0x01)
		flep_patches.baddy_ignores_small_medipack = p[4] == 0x90 && p[5] == 0x90;

	// 0x40B32E: `movsx ecx,word [esi+0Ch]`; 0x40B563: `mov ax,[esi+0Ch]`;
	// 0x45BC30: `je` -> `jmp` over the anim_index copy.
	{
		static const uint8_t init[4] = { 0x0F, 0xBF, 0x4E, 0x0C };
		static const uint8_t ctrl[4] = { 0x66, 0x8B, 0x46, 0x0C };
		flep_patches.baddy_own_animations = BytesAt(img, 0x40B32E, init, 4) && BytesAt(img, 0x40B563, ctrl, 4) &&
			(p = img.At(0x45BC30, 1)) && p[0] == 0xEB;
	}

	// 0x4465D8 -> `xor eax,eax; cmp [ecx+10h],eax; jne ..; cmp [ecx+14h],eax`.
	{
		static const uint8_t head[8] = { 0x31, 0xC0, 0x39, 0x41, 0x10, 0x75, 0x0E, 0x39 };
		const uint32_t stub = JumpTarget(img, 0x4465D8);
		flep_patches.skip_null_static_bounds = stub && BytesAt(img, stub, head, sizeof(head));
	}

	// 0x43F6D2 -> `cmp word [esi+0Ch],18Eh; jl ..; cmp word [esi+0Ch],195h`.
	{
		static const uint8_t head[6] = { 0x66, 0x81, 0x7E, 0x0C, 0x8E, 0x01 };
		const uint32_t stub = JumpTarget(img, 0x43F6D2);
		flep_patches.ai_object_no_x_angle = stub && BytesAt(img, stub, head, sizeof(head));
	}

	// 0x45B7BA: `mov [objects[VON_CROY].control],419490h; je` -> `jmp`.
	if ((p = img.At(0x45B7BA, 11)) && p[0] == 0xC7 && p[1] == 0x05 && p[6] == 0x90 && p[7] == 0x94 && p[8] == 0x41)
		flep_patches.voncroy_angkor_all_levels = p[10] == 0xEB;

	// 0x45B804: the hit points' immediate; 0x45B81F: the meshbits store.
	if ((p = img.At(0x45B804, 2)))
		flep_patches.voncroy_untargetable = p[0] == 0x00 && p[1] == 0xC0;
	flep_patches.voncroy_no_explodable_head = IsNops(img, 0x45B81F, 10);
	{
		// -> `mov [ebp+15EAh],eax; and byte [ebx+0Ch],0EFh`.
		static const uint8_t head[10] = { 0x89, 0x85, 0xEA, 0x15, 0x00, 0x00, 0x80, 0x63, 0x0C, 0xEF };
		const uint32_t stub = JumpTarget(img, 0x419631);
		flep_patches.voncroy_never_hurt = stub && BytesAt(img, stub, head, sizeof(head)) && JumpTarget(img, 0x41AF2E) != 0;
	}

	// 0x4AB348: CeilingTrapDoorBounds {-256, 256, ymin, 900, ...}.
	if ((p = img.At(0x4AB348, 8)) && p[0] == 0x00 && p[1] == 0xFF && p[2] == 0x00 && p[3] == 0x01 && p[6] == 0x84 && p[7] == 0x03)
		flep_patches.ceiling_trapdoor_min_y = (int16_t)(p[4] | (p[5] << 8));

	// 0x4137EA: `mov byte [UseForcedFixedCamera],0`; 0x413995: the same store's
	// immediate.
	{
		static const uint8_t store[6] = { 0xC6, 0x05, 0xA0, 0xE7, 0x7F, 0x00 };
		flep_patches.floor_trapdoor_no_camera = BytesAt(img, 0x4137EA, store, 6) && (p = img.At(0x4137F0, 1)) && p[0] == 0;
		flep_patches.ceiling_trapdoor_no_camera = BytesAt(img, 0x413995, store, 6) && (p = img.At(0x41399B, 1)) && p[0] == 0;
	}

	// "Change floor trapdoor fixed camera" / "Change ceiling trapdoor fixed
	// camera" (log 913). Each replaces the routine's last store of the camera's
	// room by a jump to a stub that stores LARA's room instead (0x413863 /
	// 0x4139F6: `mov ax,[ebp+18h]` / `mov cx,[edi+18h]`), sets item_flags[0] = 1
	// and calls patches.dll's AdjustForcedFixedCamera (0x91007D) with the
	// trapdoor's position; and replaces "the trapdoor is open -> camera off" by
	// "item_flags[0] == 1 and Lara has left state 93 / 94 -> camera off,
	// item_flags[0] = 0". The floor patch also jumps over the clamp to the
	// room's highest ceiling (0x413858 `jge` -> `jmp`). The height is the
	// immediate of the stock `sub eax,800h` (0x413841) / `add eax,400h` (0x4139C5).
	{
		static const uint8_t floor_store[4] = { 0x66, 0x8B, 0x45, 0x18 };
		static const uint8_t floor_stub[17] = { 0x66, 0xA3, 0x7C, 0xE7, 0x7F, 0x00, 0x66, 0xC7, 0x46, 0x34, 0x01, 0x00, 0x83, 0xC6, 0x40, 0x50, 0x56 };
		static const uint8_t floor_test[6] = { 0x66, 0x83, 0x7D, 0x0E, 0x5D, 0x74 };
		static const uint8_t floor_off[19] = { 0x66, 0x83, 0x7E, 0x34, 0x01, 0x75, 0x0C, 0x88, 0x1D, 0xA0, 0xE7, 0x7F, 0x00, 0x66, 0xC7, 0x46, 0x34, 0x00, 0x00 };
		static const uint8_t ceiling_store[4] = { 0x66, 0x8B, 0x4F, 0x18 };
		static const uint8_t ceiling_stub[18] = { 0x66, 0x89, 0x0D, 0x7C, 0xE7, 0x7F, 0x00, 0x66, 0xC7, 0x46, 0x34, 0x01, 0x00, 0x83, 0xC6, 0x40, 0x51, 0x56 };
		static const uint8_t ceiling_test[5] = { 0x66, 0x83, 0x7E, 0x34, 0x01 };
		static const uint8_t ceiling_off[23] = { 0x8B, 0x7C, 0xE4, 0x18, 0x66, 0x83, 0x7F, 0x0E, 0x5E, 0x74, 0x0C, 0x88, 0x1D, 0xA0, 0xE7, 0x7F, 0x00, 0x66, 0xC7, 0x46, 0x34, 0x00, 0x00 };
		// the stub's `call` goes to AdjustForcedFixedCamera
		auto calls_adjust = [&img](uint32_t va) {
			const uint8_t *q = img.At(va, 5);
			if (!q || q[0] != 0xE8)
				return false;
			int32_t rel;
			memcpy(&rel, q + 1, 4);
			return va + 5 + (uint32_t)rel == 0x91007D;
		};

		uint32_t stub = JumpTarget(img, 0x413866);
		uint32_t off = JumpTarget(img, 0x413882);
		if (stub && off && (p = img.At(0x413858, 1)) && p[0] == 0xEB && BytesAt(img, 0x413861, floor_store, sizeof(floor_store)) &&
		        BytesAt(img, stub, floor_stub, sizeof(floor_stub)) && calls_adjust(stub + sizeof(floor_stub)) &&
		        BytesAt(img, 0x41387B, floor_test, sizeof(floor_test)) && BytesAt(img, off, floor_off, sizeof(floor_off)) &&
		        (p = img.At(0x413841, 5)) && p[0] == 0x2D) {
			flep_patches.floor_trapdoor_camera_fix = true;
			memcpy(&flep_patches.floor_trapdoor_camera_height, p + 1, 4);
		}

		stub = JumpTarget(img, 0x4139F8);
		off = JumpTarget(img, 0x413A0A);
		if (stub && off && (p = img.At(0x4139AB, 1)) && p[0] == 0x90 && BytesAt(img, 0x4139F4, ceiling_store, sizeof(ceiling_store)) &&
		        BytesAt(img, stub, ceiling_stub, sizeof(ceiling_stub)) && calls_adjust(stub + sizeof(ceiling_stub)) &&
		        BytesAt(img, 0x413A03, ceiling_test, sizeof(ceiling_test)) && BytesAt(img, off, ceiling_off, sizeof(ceiling_off)) &&
		        (p = img.At(0x4139C5, 5)) && p[0] == 0x05) {
			flep_patches.ceiling_trapdoor_camera_fix = true;
			memcpy(&flep_patches.ceiling_trapdoor_camera_height, p + 1, 4);
		}
	}

	// ---- log 914: "Enable extra smoke emitter flags" ----
	// 0x433C69 (UpdateSparks, `test bx,bx / mov [esi-7],dl`) -> a stub that
	// stores the size, then tests flag 0x800 and flag 0x1000 of the particle
	// against Lara's bounds (the stock DeadlyBounds test, twice).
	{
		static const uint8_t head[16] = { 0x88, 0x56, 0xF9, 0x60, 0x66, 0x8B, 0x7E, 0xF5, 0x8B, 0xDF, 0x81, 0xE7, 0x00, 0x08, 0x00, 0x00 };
		static const uint8_t sar16[3] = { 0x66, 0xC1, 0xF9 };
		static const uint8_t clear_h[6] = { 0x66, 0x81, 0x66, 0xF5, 0xFF, 0xF7 };
		static const uint8_t test_v[6] = { 0x81, 0xE7, 0x00, 0x10, 0x00, 0x00 };
		static const uint8_t sar8[2] = { 0xC0, 0xFB };
		static const uint8_t clear_v[6] = { 0x66, 0x81, 0x66, 0xF5, 0xFF, 0xEF };
		uint32_t stub = JumpTarget(img, 0x433C69);

		flep_patches.image_loaded = true;
		flep_patches.extended_emitters = JumpTarget(img, 0x436142) != 0;
		if (flep_patches.extended_emitters)
			NGDetectEmitterBlocks(img);

		if (stub && BytesAt(img, stub, head, sizeof(head)) && BytesAt(img, stub + 0x8F, sar16, sizeof(sar16)) &&
		        BytesAt(img, stub + 0xBF, sar16, sizeof(sar16)) && BytesAt(img, stub + 0xE6, clear_h, sizeof(clear_h)) &&
		        BytesAt(img, stub + 0xF4, test_v, sizeof(test_v)) && BytesAt(img, stub + 0x16B, sar8, sizeof(sar8)) &&
		        BytesAt(img, stub + 0x18B, sar8, sizeof(sar8)) && BytesAt(img, stub + 0x1A6, clear_v, sizeof(clear_v)) &&
		        (p = img.At(stub + 0x92, 0xFC))) {
			flep_patches.spark_lara_bounce = true;
			flep_patches.spark_bounce_shift[0] = p[0];
			flep_patches.spark_bounce_shift[1] = p[0x30];
			flep_patches.spark_bounce_shift[2] = p[0xDB];
			flep_patches.spark_bounce_shift[3] = p[0xFB];
		}
	}

	// 0x43DE17 + 0x10 * n: `mov byte [0x80DFE1 + n],1` -> `add byte [..],1`
	// ("Fix PuzzleCombiner"). Each of the eight routines has its own byte.
	{
		flep_patches.puzzle_combine_adds = 0;
		for (uint32_t n = 0; n < 8; n++) {
			const uint32_t field = 0x80DFE1 + n;
			const uint8_t add[7] = { 0x80, 0x05, (uint8_t)field, (uint8_t)(field >> 8), (uint8_t)(field >> 16), (uint8_t)(field >> 24), 0x01 };
			if (BytesAt(img, 0x43DE17 + 0x10 * n, add, sizeof(add)))
				flep_patches.puzzle_combine_adds |= (uint8_t)(1 << n);
		}
	}

	// 0x415BF4: `add edx,80h / cmp eax,edx / jge` -> `add edx,-80h / .. / jl`,
	// and 0x415C14: `add eax,4` -> `add eax,-4` ("Objects Customizer - Inverse
	// 2-Block Plat. (OCB 0)"). Those three writes are the half of the patch
	// that landed where it was meant to; the other two decide only whether
	// the image is the one FLEP's database produces (0x415C2E: 7F, a `jle`
	// displacement, and 0x415C4F: 04) or a corrected one (0x415C2D: 7F `jg`,
	// 0x415C47: 04).
	{
		static const uint8_t on_half[9] = { 0x81, 0xC2, 0x80, 0xFF, 0xFF, 0xFF, 0x3B, 0xC2, 0x7C };
		static const uint8_t on_step[3] = { 0x83, 0xC0, 0xFC };
		static const uint8_t off_meant[2] = { 0x7F, 0x1F };
		static const uint8_t off_step_meant[3] = { 0x83, 0xC0, 0x04 };
		flep_patches.twoblock_ocb0_inverse = 0;
		if (BytesAt(img, 0x415BF4, on_half, sizeof(on_half)) && BytesAt(img, 0x415C14, on_step, sizeof(on_step))) {
			flep_patches.twoblock_ocb0_inverse = 1;
			if (BytesAt(img, 0x415C2D, off_meant, sizeof(off_meant)) && BytesAt(img, 0x415C45, off_step_meant, sizeof(off_step_meant)))
				flep_patches.twoblock_ocb0_inverse = 2;
		}
	}

	// 0x4171FB: `cmp word [esi+34h],3Ch / jge` (66 83 7E 34 3C / 7D) ->
	// `cmp word [esi+34h],imm16 / jge` (66 81 7E 34 ii ii / 7D): "Objects
	// Customizer - Squishy Block 2 Inc. Timer". 0x41721B: five NOPs,
	// "... No Tremble" - over `mov [EarthQuake],eax` in the stock routine,
	// one byte early in the routine "Inc. Timer" moved (see the header).
	{
		static const uint8_t wide_cmp[4] = { 0x66, 0x81, 0x7E, 0x34 };
		flep_patches.squishy2_timer_patched = 0;
		flep_patches.squishy2_wait_is_flep_default = 0;
		flep_patches.squishy2_wait_frames = 60;
		const uint8_t *p = img.At(0x4171FF, 3);
		if (BytesAt(img, 0x4171FB, wide_cmp, sizeof(wide_cmp)) && p && p[2] == 0x7D) {
			const uint16_t wait = (uint16_t)(p[0] | (p[1] << 8));
			flep_patches.squishy2_timer_patched = 1;
			if (wait == 0x7D3C)
				flep_patches.squishy2_wait_is_flep_default = 1;
			else
				flep_patches.squishy2_wait_frames = (int16_t)wait;
		}
		flep_patches.squishy2_no_tremble = BytesAt(img, 0x41721B, kNop5, sizeof(kNop5)) ? 1 : 0;
	}

	// 0x40F1A8: `cmp byte [7FD170h],3 / jbe +9 / add word [80DEF2h],200h`
	// (80 3D 70 D1 7F 00 nn / 76 09 / 66 81 05 F2 DE 80 00 ii ii): "Remove
	// Small Scorpion poison hack" writes the level number nn and has the
	// strength ii ii as its parameter.
	{
		static const uint8_t cmp_level[6] = { 0x80, 0x3D, 0x70, 0xD1, 0x7F, 0x00 };
		static const uint8_t jbe_add[9] = { 0x76, 0x09, 0x66, 0x81, 0x05, 0xF2, 0xDE, 0x80, 0x00 };
		flep_patches.small_scorpion_poison_patched = 0;
		flep_patches.small_scorpion_poison_above_level = 3;
		flep_patches.small_scorpion_poison_strength = 512;
		const uint8_t *level = img.At(0x40F1AE, 1);
		const uint8_t *strength = img.At(0x40F1B8, 2);
		if (level && strength && BytesAt(img, 0x40F1A8, cmp_level, sizeof(cmp_level)) &&
		    BytesAt(img, 0x40F1AF, jbe_add, sizeof(jbe_add))) {
			const uint16_t value = (uint16_t)(strength[0] | (strength[1] << 8));
			if (level[0] != 3 || value != 512) {
				flep_patches.small_scorpion_poison_patched = 1;
				flep_patches.small_scorpion_poison_above_level = level[0];
				flep_patches.small_scorpion_poison_strength = value;
			}
		}
	}

	// "Title logo fade in": `jmp 84D69Fh / nop` over the logo routine's
	// `sub esp,0B4h` (0x488ED0), `jmp 84D6FEh` over `or ebx,-1 / add eax,ecx`
	// (0x488F96), drawtype 7 for both quads, and the counting routine itself
	// (`movzx eax,word [84D714h] / cmp word [84D718h],ax`). Its two
	// parameters are words behind the code.
	{
		static const uint8_t entry_jmp[6] = { 0xE9, 0xCA, 0x47, 0x3C, 0x00, 0x90 };
		static const uint8_t colour_jmp[5] = { 0xE9, 0x63, 0x47, 0x3C, 0x00 };
		static const uint8_t counting[14] = { 0x0F, 0xB7, 0x05, 0x14, 0xD7, 0x84, 0x00,
		                                      0x66, 0x39, 0x05, 0x18, 0xD7, 0x84, 0x00 };
		flep_patches.title_logo_fade_patched = 0;
		flep_patches.title_logo_wait_frames = 0;
		flep_patches.title_logo_fade_frames = 0;
		const uint8_t *type_a = img.At(0x489051, 1);
		const uint8_t *type_b = img.At(0x4891B6, 1);
		const uint8_t *params = img.At(0x84D718, 4);
		if (type_a && type_b && params && type_a[0] == 7 && type_b[0] == 7 &&
		    BytesAt(img, 0x488ED0, entry_jmp, sizeof(entry_jmp)) &&
		    BytesAt(img, 0x488F96, colour_jmp, sizeof(colour_jmp)) &&
		    BytesAt(img, 0x84D69F, counting, sizeof(counting))) {
			flep_patches.title_logo_fade_patched = 1;
			flep_patches.title_logo_wait_frames = (uint16_t)(params[0] | (params[1] << 8));
			flep_patches.title_logo_fade_frames = (uint16_t)(params[2] | (params[3] << 8));
		}
	}

	// 0x44EB98: `movsx eax,word [esi+30h]; cmp eax,1`.
	{
		static const uint8_t fade[7] = { 0x0F, 0xBF, 0x46, 0x30, 0x83, 0xF8, 0x01 };
		flep_patches.keep_dead_enemies = BytesAt(img, 0x44EB98, fade, sizeof(fade));
		// 0x44088D `or byte [edi+29h],80h` (explode branch) and 0x4408CB
		// `or word [edi+28h],0100h`.
		static const uint8_t in_branch[4] = { 0x80, 0x4F, 0x29, 0x80 };
		static const uint8_t common[6] = { 0x66, 0x81, 0x4F, 0x28, 0x00, 0x01 };
		flep_patches.creature_die_no_clearbody =
		    BytesAt(img, 0x44088D, in_branch, sizeof(in_branch)) && BytesAt(img, 0x4408CB, common, sizeof(common));
	}

	// ---- log 744: the title menu ----
	// 0x4518B2 -> a stub whose code starts at +4 (two data words, 640 and 480,
	// come first): `mov ax,[left]; mul word [width]; div word [640]`.
	{
		const uint32_t stub = JumpTarget(img, 0x4518B2);
		static const uint8_t head[2] = { 0x66, 0xA1 };
		if (stub && (p = img.At(stub, 6)) && memcmp(p, head, 2) == 0) {
			uint32_t left_va, bottom_va;
			memcpy(&left_va, p + 2, 4);
			const uint8_t *q = img.At(stub + 0x21, 6);   // mov ax,[bottom]
			const uint8_t *l = img.At(left_va, 2);
			if (q && q[0] == 0x66 && q[1] == 0xA1 && l) {
				memcpy(&bottom_va, q + 2, 4);
				const uint8_t *b = img.At(bottom_va, 2);
				if (b) {
					flep_patches.title_menu_patched = true;
					flep_patches.title_menu_left = (int16_t)(l[0] | (l[1] << 8));
					flep_patches.title_menu_bottom = (int16_t)(b[0] | (b[1] << 8));
				}
			}
		}
	}
	// 0x4518C2 -> `sub esi,ecx; call ..`; 0x4519FA -> `call PrintString; add
	// esp,14h; mov edi,[font_height]; lea edx,[esi+edi*4]; sar edi,1; add
	// edx,edi; push 8000h; push <text>; push <colour>`.
	{
		static const uint8_t up[3] = { 0x2B, 0xF1, 0xE8 };
		const uint32_t stub1 = JumpTarget(img, 0x4518C2);
		const uint32_t stub2 = JumpTarget(img, 0x4519FA);
		if (stub1 && stub2 && BytesAt(img, stub1, up, sizeof(up)) && (p = img.At(stub2, 0x21)) &&
		        p[0] == 0xE8 && p[0x15] == 0x68 && p[0x1A] == 0x68 && p[0x1F] == 0x6A) {
			uint32_t text_va;
			memcpy(&text_va, p + 0x1B, 4);
			flep_patches.title_copyright_colour = p[0x20];
			for (size_t i = 0; i + 1 < sizeof(flep_patches.title_copyright); i++) {
				const uint8_t *c = img.At(text_va + (uint32_t)i, 1);
				if (!c || !*c)
					break;
				flep_patches.title_copyright[i] = (char)*c;
			}
		}
	}
}

// One operand of an instruction: when the `n` opcode bytes at `va` are `pre`,
// the `size` bytes behind them (little endian) go to *out. A foreign build or
// a hooked site fails the check and the stock default stays.
static bool Operand(const NG_FLEP_IMAGE &img, uint32_t va, const uint8_t *pre, size_t n, size_t size, uint32_t *out) {
	const uint8_t *p = img.At(va, n + size);
	if (!p || memcmp(p, pre, n) != 0)
		return false;
	uint32_t v = 0;
	for (size_t i = 0; i < size; i++)
		v |= (uint32_t)p[n + i] << (8 * i);
	*out = v;
	return true;
}
#define OPERAND8(va, field, ...) do { static const uint8_t pre[] = { __VA_ARGS__ }; uint32_t v; \
	if (Operand(img, va, pre, sizeof(pre), 1, &v)) flep_patches.field = (uint8_t)v; } while (0)

// TREP's music engine (Tomb Raider Redux, Himalayan Mysteries; logs 837, 968).
// The hooks lead to stubs in `.yiff` that drive bass.dll through two handles,
// looped 0xD8C090 and one-shot 0xD8C094; the fades are the stubs' own push
// operands, and the two installed exes do not have the same ones. Offsets are
// from each stub's start; every one is checked against the bytes in front of
// it, and a stub of another shape keeps the defaults (AoD's, what log 837 used).
static void NGDetectTrepMusic(const NG_FLEP_IMAGE &img) {
	NG_FLEP_EXE_PATCHES &f = flep_patches;

	f.trep_music_looped_out_ms = 1000;
	f.trep_music_looped_in_first_ms = 250;
	f.trep_music_looped_in_ms = 1000;
	f.trep_music_oneshot_out_ms = 250;
	f.trep_music_duck = 50;
	f.trep_music_duck_ms = 250;
	f.trep_music_unduck_ms = 300;
	f.trep_music_load_fade_ms[0] = f.trep_music_load_fade_ms[1] = 250;
	f.trep_music_death_ms = 500;
	f.trep_music_death_hz = 100;

	// The death hook (0x4303D6 -> 0xC48E20): `mov eax,[Lara]`, `pushad`,
	// `cmp dword [looped handle], 0`; the play hook (0x46C58E) and the load
	// hook (0x47E5A6) are jumps as well.
	const uint32_t death = JumpTarget(img, 0x4303D6);
	static const uint8_t death_head[8] = { 0xA1, 0x1C, 0xE0, 0x80, 0x00, 0x60, 0x83, 0x3D };
	const uint32_t play = JumpTarget(img, 0x46C58E);
	const uint32_t load = JumpTarget(img, 0x47E5A6);

	f.trep_music = death && BytesAt(img, death, death_head, sizeof(death_head)) && play && load;

	if (!f.trep_music)
		return;

	// The target of an `E8 rel32` at `va`, or 0.
	auto call_target = [&img](uint32_t va) -> uint32_t {
		const uint8_t *p = img.At(va, 5);
		if (!p || p[0] != 0xE8)
			return 0;
		int32_t rel;
		memcpy(&rel, p + 1, 4);
		return img.At(va + 5 + (uint32_t)rel, 1) ? va + 5 + (uint32_t)rel : 0;
	};
	// `push imm32` (a slide's milliseconds) at `va`, if the routine's bytes
	// at `check` are `want`.
	static const uint8_t push32[1] = { 0x68 };
	auto ms_at = [&img](uint32_t va, uint16_t *out) {
		uint32_t v;
		if (Operand(img, va, push32, 1, 4, &v) && v >= 1 && v <= 60000)
			*out = (uint16_t)v;
	};
	// A stub that opens with `pushad; cmp dword [handle], 0; je`.
	static const uint8_t handle_test[3] = { 0x60, 0x83, 0x3D };
	auto handle_stub = [&img](uint32_t va, uint8_t je) {
		const uint8_t *p = img.At(va, 10);
		return p && memcmp(p, handle_test, 3) == 0 && p[7] == 0x00 && p[8] == 0x74 && p[9] == je;
	};

	// The play stub: `call; cmp byte [loop flag], 1; jne +7; call <looped>;
	// jmp +5; call <one-shot>`.
	const uint8_t *p = img.At(play, 0x1A);
	const uint32_t looped = p && p[5] == 0x80 && p[0x0C] == 0x75 && p[0x13] == 0xEB ? call_target(play + 0x0E) : 0;
	const uint32_t oneshot = looped ? call_target(play + 0x15) : 0;

	if (looped && handle_stub(looped, 0x21)) {
		ms_at(looped + 0x0A, &f.trep_music_looped_out_ms);
		// `mov byte [first flag], 1; push <first>; jmp +5; push <else>`
		if ((p = img.At(looped + 0xA3, 0x0F)) && p[0] == 0xC6 && p[0x0C] == 0xEB) {
			ms_at(looped + 0xAA, &f.trep_music_looped_in_first_ms);
			ms_at(looped + 0xB1, &f.trep_music_looped_in_ms);
		}
	}

	uint32_t duck_va = 0;

	if (oneshot && handle_stub(oneshot, 0x21)) {
		ms_at(oneshot + 0x0A, &f.trep_music_oneshot_out_ms);
		// `mov eax, [music volume]; sub eax, <duck>; cmp eax, 0; jg; xor eax,
		// eax; push <ms>`
		static const uint8_t sub8[2] = { 0x83, 0xE8 };
		uint32_t v;
		if ((p = img.At(oneshot + 0xA7, 0x0F)) && p[0] == 0xA1 && p[8] == 0x83 && p[9] == 0xF8 &&
		    Operand(img, oneshot + 0xAC, sub8, 2, 1, &v) && v <= 100) {
			f.trep_music_duck = (uint8_t)v;
			duck_va = oneshot + 0xAE;
			ms_at(oneshot + 0xB6, &f.trep_music_duck_ms);
		}
	}

	// The looped stub takes the same duck when it starts under a one-shot -
	// by reading that byte (`mov bl, [<the sub's operand>]`).
	uint32_t bl_from = 0;
	static const uint8_t mov_bl[2] = { 0x8A, 0x1D };
	const bool duck_shared = looped && duck_va && Operand(img, looped + 0xCF, mov_bl, 2, 4, &bl_from) && bl_from == duck_va;

	// The sync proc on a freed handle, pushed by the looped stub: `cmp
	// [user], 1; jne; ret 10h; cmp [looped handle], 0; je; push <ms>`.
	uint32_t sync = 0;
	if (looped && Operand(img, looped + 0x60, push32, 1, 4, &sync) && (p = img.At(sync, 0x14)) && p[0] == 0x3E &&
	    p[1] == 0x83 && p[8] == 0xC2 && p[0x0B] == 0x83 && p[0x12] == 0x74)
		ms_at(sync + 0x14, &f.trep_music_unduck_ms);

	// The load stub: `mov eax, [..]; call <fade>`; the fade: both handles.
	const uint32_t fade = (p = img.At(load, 10)) && p[0] == 0xA1 ? call_target(load + 5) : 0;
	if (fade && handle_stub(fade, 0x17) && (p = img.At(fade + 0x20, 0x0A)) && p[1] == 0x83 && p[8] == 0x74) {
		ms_at(fade + 0x0A, &f.trep_music_load_fade_ms[0]);
		ms_at(fade + 0x2A, &f.trep_music_load_fade_ms[1]);
	}

	// The death stub: `push <ms>; push 0; push -2; push <Hz>`.
	if ((p = img.At(death + 0x0D, 0x0D)) && p[0] == 0x74 && p[7] == 0x6A && p[9] == 0x6A && p[10] == 0xFE && p[11] == 0x6A &&
	    (int8_t)p[12] >= 1) {
		ms_at(death + 0x0F, &f.trep_music_death_ms);
		f.trep_music_death_hz = p[12];
	}

	// The volume hook: `call [ecx+3Ch]` (DirectSound SetVolume), `pushad`,
	// `push 0`, `push [music volume]`.
	static const uint8_t volume_stub[8] = { 0xFF, 0x51, 0x3C, 0x60, 0x6A, 0x00, 0xFF, 0x35 };
	const uint32_t volume = JumpTarget(img, 0x46BEF9);
	f.trep_music_volume_set = volume && BytesAt(img, volume, volume_stub, sizeof(volume_stub));

	if (T4P_GETENV("T4P_DEBUG_FLEP_PATCHES")) {
		fprintf(stderr, "FLEP_PATCHES: TREP music operands (968): looped out %u, in %u / %u, one-shot out %u, duck %u over %u%s, "
		        "back %u, load fade %u / %u, death %u Hz over %u; volume set %d (stubs looped %X one-shot %X sync %X fade %X)\n",
		        f.trep_music_looped_out_ms, f.trep_music_looped_in_first_ms, f.trep_music_looped_in_ms, f.trep_music_oneshot_out_ms,
		        f.trep_music_duck, f.trep_music_duck_ms, duck_shared ? "" : " (looped stub reads another byte)", f.trep_music_unduck_ms,
		        f.trep_music_load_fade_ms[0], f.trep_music_load_fade_ms[1], f.trep_music_death_hz, f.trep_music_death_ms,
		        (int32_t)f.trep_music_volume_set, looped, oneshot, sync, fade);
	}
}

// "Monkeyswing: 180 degree turn (stop)" / "(move)" (log 746). Both stubs test
// ROLL, compare lara_item->anim_number with the turn animation and set it; the
// animation number is the compare's own immediate.
static void NGDetectMonkeyTurn(const NG_FLEP_IMAGE &img) {
	const uint8_t *p;

	// 0x422DFE: `je <stub + 14h>; jmp <stub>` over the stock `je; mov goal,53h`.
	if ((p = img.At(0x422DFE, 6)) && p[0] == 0x0F && p[1] == 0x84) {
		int32_t rel;
		memcpy(&rel, p + 2, 4);
		const uint32_t stub = 0x422DFE + 6 + (uint32_t)rel;
		// test bh,10h; je ..; push eax; mov eax,[lara_item]; cmp word [eax+14h],imm16
		static const uint8_t roll[3] = { 0xF6, 0xC7, 0x10 };
		static const uint8_t cmp_anim[9] = { 0xA1, 0x1C, 0xE0, 0x80, 0x00, 0x66, 0x81, 0x78, 0x14 };
		const uint8_t *q = img.At(stub, 17);
		if (q && memcmp(q, roll, 3) == 0 && memcmp(q + 6, cmp_anim, sizeof(cmp_anim)) == 0)
			flep_patches.monkey_turn_stop_anim = (int16_t)(q[15] | (q[16] << 8));
	}

	// 0x423731 -> `mov al,[input + 1]; test al,10h; je ..; push eax; mov
	// eax,[lara_item]; cmp word [eax+14h],imm16`.
	{
		static const uint8_t head[7] = { 0xA0, 0xD9, 0x55, 0x53, 0x00, 0xA8, 0x10 };
		static const uint8_t cmp_anim[9] = { 0xA1, 0x1C, 0xE0, 0x80, 0x00, 0x66, 0x81, 0x78, 0x14 };
		const uint32_t stub = JumpTarget(img, 0x423731);
		if (stub && (p = img.At(stub, 21)) && memcmp(p, head, sizeof(head)) == 0 && memcmp(p + 10, cmp_anim, sizeof(cmp_anim)) == 0)
			flep_patches.monkey_turn_move_anim = (int16_t)(p[19] | (p[20] << 8));
	}
}

// The ripple patches (log 747).
static void NGDetectWibble(const NG_FLEP_IMAGE &img) {
	// "Wibble rooms": 0x470B2A -> `movzx ebp,byte [edi+4Eh]; and ebp,1; or eax,ebp;
	// mov [wibble flag],eax`; 0x4706E7 -> the per-vertex call of its C routine.
	{
		static const uint8_t room_or[9] = { 0x0F, 0xB6, 0x6F, 0x4E, 0x83, 0xE5, 0x01, 0x09, 0xE8 };
		static const uint8_t vertex[10] = { 0x8B, 0x44, 0xE4, 0x20, 0x03, 0x85, 0x84, 0x00, 0x00, 0x00 };
		uint32_t stub = JumpTarget(img, 0x470B2A);
		if (stub && BytesAt(img, stub, room_or, sizeof(room_or))) {
			flep_patches.wibble_water_rooms = true;
			stub = JumpTarget(img, 0x4706E7);
			flep_patches.wibble_room_portal_test = stub && BytesAt(img, stub, vertex, sizeof(vertex));
		}
	}
	// TREP's room hook: 0x470B13 -> `mov cl,[edi+4Eh]; mov eax,1; test al,cl`.
	{
		static const uint8_t head[10] = { 0x8A, 0x4F, 0x4E, 0xB8, 0x01, 0x00, 0x00, 0x00, 0x84, 0xC8 };
		const uint32_t stub = JumpTarget(img, 0x470B13);
		if (stub && BytesAt(img, stub, head, sizeof(head)))
			flep_patches.wibble_water_rooms = true;
	}
	// Objects, 0x47BC71: -> `mov [wibble flag],ecx; mov ecx,[current_item]`
	// (underwater waves), or -> `cmp byte [flag],1; jne ..; imul esi,[CurrentRoom],94h`.
	{
		static const uint8_t waves[12] = { 0x89, 0x0D, 0x0C, 0xA9, 0x52, 0x00, 0x8B, 0x0D, 0x78, 0x73, 0x5B, 0x00 };
		static const uint8_t objects[8] = { 0x69, 0x35, 0x4C, 0xDE, 0x7F, 0x00, 0x94, 0x00 };
		const uint32_t stub = JumpTarget(img, 0x47BC71);
		const uint8_t *p;
		if (stub && BytesAt(img, stub, waves, sizeof(waves)))
			flep_patches.wibble_water_objects = 1;
		else if (stub && (p = img.At(stub, 17)) && p[0] == 0x80 && p[1] == 0x3D && p[6] == 0x01 && memcmp(p + 9, objects, sizeof(objects)) == 0)
			flep_patches.wibble_water_objects = 2;
	}
}

// "Quake camera" (log 748): all three hooks open with a call into the patch's
// C code (E8 rel32) and then repeat the instruction they replaced.
// "TR2Main widescreen" (log 1120): AlterFOV's `mov ecx,eax` at 0x48D67D becomes `jmp 0x48D68C`, which jumps to the
// body (height * 320 / <divisor>), and 0x48D6DB loads 1.0 as the aspect correction. The divisor is FLEP's parameter.
static void NGDetectTr2MainWidescreen(const NG_FLEP_IMAGE &img) {
	static const uint8_t jump[2] = { 0xEB, 0x0D };
	static const uint8_t body[16] = { 0x89, 0xC6, 0x8B, 0x0D, 0xB0, 0x3B, 0x75, 0x00, 0xC1, 0xE1, 0x06,
	                                  0x8D, 0x04, 0x89, 0x99, 0xB9 };
	static const uint8_t one[2] = { 0xD9, 0xE8 };
	const uint32_t target = JumpTarget(img, 0x48D68C);
	const uint8_t *p;
	if (!BytesAt(img, 0x48D67D, jump, sizeof(jump)) || !target || !BytesAt(img, target, body, sizeof(body)) ||
	    !BytesAt(img, 0x48D6DB, one, sizeof(one)) || !(p = img.At(target + 16, 4)))
		return;
	int32_t divisor;
	memcpy(&divisor, p, 4);
	flep_patches.tr2main_widescreen = true;
	flep_patches.tr2main_widescreen_divisor = divisor;
	if (divisor != 240)
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "FLEP TR2Main widescreen: AlterFOV measures against height * 320 / %d - "
		      "the port's AlterFOV uses 240", divisor);
}

// What the triggers of FLEP's plugins need of the image (log 1311). "Electric Lara": DrawLara's `mov ecx,[0x75403C]` becomes a jump
// to `call <DrawElectricDeath>; mov ecx,[0x75403C]; jmp back`, LaraControl's first instruction one to `call <ControlElectricDeath>;
// mov al,[0x80DF04]; jmp back`. The headlight: the four stores of the lamp's blue (0x477444, 0x47781A) and range (0x477517, 0x4778AB)
// become `lea eax,[eax+edx+0Ch / 34h]; push eax; call`.
static void NGDetectPluginTriggers(const NG_FLEP_IMAGE &img) {
	static const uint8_t draw[6] = { 0x8B, 0x0D, 0x3C, 0x40, 0x75, 0x00 };
	static const uint8_t control[5] = { 0xA0, 0x04, 0xDF, 0x80, 0x00 };
	static const uint8_t blue[6] = { 0x8D, 0x44, 0x10, 0x0C, 0x50, 0xE8 };
	static const uint8_t range[6] = { 0x8D, 0x44, 0x10, 0x34, 0x50, 0xE8 };
	const uint32_t d = JumpTarget(img, 0x41D033);
	const uint32_t c = JumpTarget(img, 0x42FDD0);
	const uint8_t *p;
	flep_patches.electric_lara = d && c && (p = img.At(d, 5)) && p[0] == 0xE8 && BytesAt(img, d + 5, draw, sizeof(draw)) &&
		(p = img.At(c, 5)) && p[0] == 0xE8 && BytesAt(img, c + 5, control, sizeof(control));
	flep_patches.headlight_records = BytesAt(img, 0x477444, blue, sizeof(blue)) && BytesAt(img, 0x47781A, blue, sizeof(blue)) &&
		BytesAt(img, 0x477517, range, sizeof(range)) && BytesAt(img, 0x4778AB, range, sizeof(range));
	flep_patches.flep_number = (p = img.At(0x84C750, 1)) ? p[0] : 0;
}

static void NGDetectQuakeCamera(const NG_FLEP_IMAGE &img) {
	static const uint8_t lara[5] = { 0xA1, 0x1C, 0xE0, 0x80, 0x00 };   // mov eax,[lara_item]
	const uint32_t move = JumpTarget(img, 0x442721);
	const uint32_t spot = JumpTarget(img, 0x460297);
	const uint8_t *p;
	flep_patches.quake_camera = move && spot && (p = img.At(move, 10)) && p[0] == 0xE8 && memcmp(p + 5, lara, 5) == 0 &&
		(p = img.At(spot, 5)) && p[0] == 0xE8;
}

// "Ladder to crawlspace" (log 749): the test's `jle <return 0>` goes to `cmp
// edx,200h; jl <return 0>; ...; mov eax,-2`, and both collision routines jump
// to `cmp reg,-2; je ..; cmp eax,-2; je ..`.
static void NGDetectLadderToCrawlspace(const NG_FLEP_IMAGE &img) {
	const uint8_t *p = img.At(0x42C7E3, 6);
	if (!p || p[0] != 0x0F || p[1] != 0x8E)
		return;
	int32_t rel;
	memcpy(&rel, p + 2, 4);
	const uint32_t test = 0x42C7E3 + 6 + (uint32_t)rel;
	static const uint8_t gap[8] = { 0x81, 0xFA, 0x00, 0x02, 0x00, 0x00, 0x0F, 0x8C };
	static const uint8_t stnc[8] = { 0x83, 0xFB, 0xFE, 0x74, 0x10, 0x83, 0xF8, 0xFE };
	static const uint8_t climb[8] = { 0x83, 0xFF, 0xFE, 0x74, 0x10, 0x83, 0xF8, 0xFE };
	const uint32_t a = JumpTarget(img, 0x42C499);
	const uint32_t b = JumpTarget(img, 0x42D197);
	// The older build: `cmp reg,-1; jne <crawl>; cmp eax,-1; jne <crawl>`.
	static const uint8_t stnc_old[8] = { 0x83, 0xFB, 0xFF, 0x75, 0x10, 0x83, 0xF8, 0xFF };
	static const uint8_t climb_old[8] = { 0x83, 0xFF, 0xFF, 0x75, 0x10, 0x83, 0xF8, 0xFF };
	if (test == 0x42C739 || !BytesAt(img, test, gap, sizeof(gap)) || !a || !b)
		return;
	if (BytesAt(img, a, stnc, sizeof(stnc)) && BytesAt(img, b, climb, sizeof(climb)))
		flep_patches.ladder_to_crawlspace = 1;
	else if (BytesAt(img, a, stnc_old, sizeof(stnc_old)) && BytesAt(img, b, climb_old, sizeof(climb_old)))
		flep_patches.ladder_to_crawlspace = 2;
}

// TREP's ladder exits (log 793). Crawlspace stub: `jg <-1 path>; cmp
// [esp+18h],42C415h; jne; cmp edx,<min>; jl; push..; mov ebp,[lara_item]; mov
// eax,<anim>`. Monkey stub: `pop ebx; add esp,8; cmp [esp],42C415h; jne; cmp
// dl,0; je; test byte [lara+..],40h; je; push..; mov ebp,[lara_item]; mov
// eax,<anim>`.
static void NGDetectTrepLadderExits(const NG_FLEP_IMAGE &img) {
	const uint8_t *p;
	uint32_t stub = JumpTarget(img, 0x42C7E3);
	static const uint8_t crawl[9] = { 0x3E, 0x81, 0x7C, 0x24, 0x18, 0x15, 0xC4, 0x42, 0x00 };
	if (stub && (p = img.At(stub, 0x28)) && p[0] == 0x0F && p[1] == 0x8F && memcmp(p + 6, crawl, sizeof(crawl)) == 0 &&
	        p[0x11] == 0x81 && p[0x12] == 0xFA && p[0x23] == 0xB8) {
		flep_patches.trep_ladder_crawl_min = (int16_t)(p[0x13] | (p[0x14] << 8));
		flep_patches.trep_ladder_crawl_anim = (int16_t)(p[0x24] | (p[0x25] << 8));
	}
	stub = JumpTarget(img, 0x42C73E);
	static const uint8_t monkey[22] = { 0x5B, 0x83, 0xC4, 0x08, 0x3E, 0x81, 0x3C, 0x24, 0x15, 0xC4, 0x42, 0x00, 0x75, 0x37,
		                                0x80, 0xFA, 0x00, 0x74, 0x32, 0xF6, 0x05, 0x04 };
	if (stub && (p = img.At(stub, 0x2B)) && memcmp(p, monkey, sizeof(monkey)) == 0 && p[0x19] == 0x40 && p[0x26] == 0xB8)
		flep_patches.trep_ladder_monkey_anim = (int16_t)(p[0x27] | (p[0x28] << 8));
}

// "Enable gliding camera" (log 750): FixedCamera's `push 1` becomes a jump to
// `movsx edx,word [camera.speed]; push edx`, and the chase camera's store of
// the speed a call to `movsx eax,word [camera.last]; cmp eax,-1`.
static void NGDetectGlidingCamera(const NG_FLEP_IMAGE &img) {
	static const uint8_t speed[7] = { 0x0F, 0xBF, 0x15, 0x52, 0xE7, 0x7F, 0x00 };
	static const uint8_t last[7] = { 0x0F, 0xBF, 0x05, 0x4E, 0xE7, 0x7F, 0x00 };
	const uint32_t fixed = JumpTarget(img, 0x444009);
	const uint8_t *p = img.At(0x4431DB, 5);
	if (!fixed || !BytesAt(img, fixed, speed, sizeof(speed)) || !p || p[0] != 0xE8)
		return;
	int32_t rel;
	memcpy(&rel, p + 1, 4);
	flep_patches.gliding_camera = BytesAt(img, 0x4431DB + 5 + (uint32_t)rel, last, sizeof(last)) &&
		JumpTarget(img, 0x44A174) != 0 && JumpTarget(img, 0x44A1C5) != 0;
}

// The newer patcher's options (log 1323, see the header). Each by the bytes that make it what it is.
static void NGDetectNewerPatches(const NG_FLEP_IMAGE &img) {
	static const uint8_t flare_jump[5] = { 0xE9, 0x34, 0x00, 0x00, 0x00 }, ret_nop[2] = { 0xC3, 0x90 }, shake[3] = { 0xC1, 0xE2, 0x04 };
	static const uint8_t smoke_flag[4] = { 0x80, 0x4E, 0x10, 0x01 }, smoke_test[4] = { 0xF6, 0x47, 0x10, 0x01 };
	static const uint8_t turn_switch[2] = { 0x0C, 0x68 }, hydra[6] = { 0x66, 0x81, 0x7E, 0x0C, 0xE4, 0x01 };
	flep_patches.flare_arm_reset = BytesAt(img, 0x42D88C, flare_jump, sizeof(flare_jump));
	flep_patches.camera_time_kept = BytesAt(img, 0x44A1D3, ret_nop, sizeof(ret_nop));
	flep_patches.doors_keep_targets = BytesAt(img, 0x44D62D, ret_nop, sizeof(ret_nop)) && BytesAt(img, 0x44D67D, ret_nop, sizeof(ret_nop));
	const uint32_t flag = JumpTarget(img, 0x437CB0), draw = JumpTarget(img, 0x484F92), dead = JumpTarget(img, 0x44937F);
	flep_patches.fire_smoke_dark = flag && draw && BytesAt(img, flag, smoke_flag, sizeof(smoke_flag)) && BytesAt(img, draw, smoke_test, sizeof(smoke_test));
	flep_patches.hk_sight_shake_shift = flep_patches.hk_gun && BytesAt(img, 0x444D45, shake, sizeof(shake)) ? shake[2] : 0;
	flep_patches.dead_hydra_goes = dead && BytesAt(img, dead + 11, hydra, sizeof(hydra));
	flep_patches.turn_switch_saves_position = BytesAt(img, 0x45D5B7, turn_switch, sizeof(turn_switch));
}

// "Save ropes" (log 751): `je <skip>` -> `xor eax,eax`, and the size pushed
// becomes 1C84h (five ropes), in the writer and in the reader.
static void NGDetectSaveRopes(const NG_FLEP_IMAGE &img) {
	static const uint8_t all[10] = { 0x31, 0xC0, 0x8D, 0x14, 0xC0, 0x68, 0x84, 0x1C, 0x00, 0x00 };
	static const uint8_t all_r[10] = { 0x31, 0xC0, 0x8D, 0x0C, 0xC0, 0x68, 0x84, 0x1C, 0x00, 0x00 };
	flep_patches.save_all_ropes = BytesAt(img, 0x45A363, all, sizeof(all)) && BytesAt(img, 0x45B104, all_r, sizeof(all_r));
}

// "Stylish static bars" (log 752): DoBar's entry is a jump to the replacement
// routine; its parameters are operands of that routine's own instructions, and
// the border size a float the routine names by address. All of it has to read,
// or the game keeps the stock bar.
static void NGDetectStylishBars(const NG_FLEP_IMAGE &img) {
	static const uint8_t head[12] = { 0x81, 0xEC, 0xC8, 0x00, 0x00, 0x00, 0x53, 0x55, 0x56, 0x57, 0x31, 0xED };
	const uint32_t fn = JumpTarget(img, 0x47AF60);
	if (!fn || !BytesAt(img, fn, head, sizeof(head)))
		return;

	static const uint8_t type_b0[8] = { 0x66, 0xC7, 0x84, 0xE4, 0xB0, 0x00, 0x00, 0x00 };   // mov word [esp+B0h],iw
	static const uint8_t type_bc[8] = { 0x66, 0xC7, 0x84, 0xE4, 0xBC, 0x00, 0x00, 0x00 };
	static const uint8_t fsub_m[2] = { 0xD8, 0x25 };                                         // fsub dword [addr]
	struct TINT { uint32_t off; uint8_t pre[7]; uint8_t n; };
	static const TINT bg[4] = {
		{ 0x1AF, { 0xC7, 0x44, 0xE4, 0x5C }, 4 },                     // mov dword [esp+5Ch],id   v0
		{ 0x1B7, { 0xC7, 0x44, 0xE4, 0x7C }, 4 },                     // v1
		{ 0x1BF, { 0xC7, 0x84, 0xE4, 0x9C, 0x00, 0x00, 0x00 }, 7 },   // v2
		{ 0x1CA, { 0xC7, 0x84, 0xE4, 0xBC, 0x00, 0x00, 0x00 }, 7 },   // v3
	};
	static const TINT border[4] = {
		{ 0x28C, { 0xC7, 0x44, 0xE4, 0x4C }, 4 },
		{ 0x294, { 0xC7, 0x44, 0xE4, 0x6C }, 4 },
		{ 0x29C, { 0xC7, 0x84, 0xE4, 0x8C, 0x00, 0x00, 0x00 }, 7 },
		{ 0x2A7, { 0xC7, 0x84, 0xE4, 0xAC, 0x00, 0x00, 0x00 }, 7 },
	};

	uint32_t bg_type, border_type, active_type, size_va, bg_tint[4], border_tint[4];
	if (!Operand(img, fn + 0xD5, type_b0, sizeof(type_b0), 2, &bg_type) ||
	    !Operand(img, fn + 0x2B2, type_bc, sizeof(type_bc), 2, &border_type) ||
	    !Operand(img, fn + 0x315, type_b0, sizeof(type_b0), 2, &active_type) ||
	    !Operand(img, fn + 0x1DF, fsub_m, sizeof(fsub_m), 4, &size_va))
		return;
	for (int32_t i = 0; i < 4; i++) {
		if (!Operand(img, fn + bg[i].off, bg[i].pre, bg[i].n, 4, &bg_tint[i]) ||
		    !Operand(img, fn + border[i].off, border[i].pre, border[i].n, 4, &border_tint[i]))
			return;
	}
	const uint8_t *p = img.At(size_va, 4);
	if (!p)
		return;
	float size;
	memcpy(&size, p, 4);
	if (!(size >= 0.0F && size <= 64.0F))
		return;

	flep_patches.stylish_bars = true;
	flep_patches.bar_border_size = size;
	flep_patches.bar_background_type = (uint16_t)bg_type;
	flep_patches.bar_border_type = (uint16_t)border_type;
	flep_patches.bar_active_type = (uint16_t)active_type;
	for (int32_t i = 0; i < 4; i++) {
		flep_patches.bar_background_tint[i] = bg_tint[i];
		flep_patches.bar_border_tint[i] = border_tint[i];
	}
}

// "HK Gun" (log 753): AnimateShotgun's state switch jumps to `push eax; call
// reset_hk`, the smoke position has its own stub, the crossbow's ammo pointer
// lost its test and the laser sight's fire is hooked.
static void NGDetectHKGun(const NG_FLEP_IMAGE &img) {
	static const uint8_t reset[2] = { 0x50, 0xE8 };
	static const uint8_t menu_string[7] = { 0x66, 0xC7, 0x05, 0xAA, 0xCA, 0x4A, 0x00 };   // mov word [4ACAAAh],iw
	const uint32_t states = JumpTarget(img, 0x42AE03);
	flep_patches.hk_choose_mode_string = 41;
	flep_patches.hk_gun = states && BytesAt(img, states, reset, sizeof(reset)) && JumpTarget(img, 0x42AD80) != 0 &&
		IsNops(img, 0x42F06A, 2) && IsNops(img, 0x44D3FB, 2) && JumpTarget(img, 0x444FA8) != 0 && JumpTarget(img, 0x448B61) != 0;
	if (!flep_patches.hk_gun)
		return;
	// `test bl,80h; je <default>` and then the store of the game's own id.
	const uint32_t menu = JumpTarget(img, 0x43CFA6);
	uint32_t v;
	if (menu && Operand(img, menu + 5, menu_string, sizeof(menu_string), 2, &v))
		flep_patches.hk_choose_mode_string = (uint16_t)v;
}

// "Rope drop" (log 754): three jumps, and the first stub opens with `lea
// eax,[edx*4 + RopeList]; xor ecx,ecx; cmp word [esi+2Ch],-1`.
static void NGDetectRopeDrop(const NG_FLEP_IMAGE &img) {
	static const uint8_t head[14] = { 0x8D, 0x04, 0x95, 0xA0, 0xB3, 0x7F, 0x00, 0x31, 0xC9, 0x66, 0x83, 0x7E, 0x2C, 0xFF };
	const uint32_t init = JumpTarget(img, 0x4535F7);
	flep_patches.rope_drop = init && BytesAt(img, init, head, sizeof(head)) &&
		JumpTarget(img, 0x453542) != 0 && JumpTarget(img, 0x458C82) != 0;
}

// "Motorbike and Jeep explosion in water" (log 788). Both stubs are
// `movsx eax,[ebx+18h]; push eax; mov edx,[ebx+48h]; mov ecx,[ebx+44h];
// mov eax,[ebx+40h]; push edx; push ecx; push eax; call GetWaterDepth;
// add esp,10h; cmp eax,imm32; jle <no explosion>`; the jeep's starts with
// `mov ebx,ecx`. The depth limit is the compare's immediate.
static void NGDetectVehicleWaterDepth(const NG_FLEP_IMAGE &img) {
	static const uint8_t head[18] = { 0x0F, 0xBF, 0x43, 0x18, 0x50, 0x8B, 0x53, 0x48, 0x8B, 0x4B, 0x44, 0x8B, 0x43, 0x40, 0x52, 0x51, 0x50, 0xE8 };
	static const uint8_t cmp_eax[4] = { 0x83, 0xC4, 0x10, 0x3D };
	static const uint8_t mov_ebx_ecx[2] = { 0x89, 0xCB };
	const uint32_t bike = JumpTarget(img, 0x465B0B);
	const uint32_t jeep = JumpTarget(img, 0x4687B8);
	uint32_t bike_depth, jeep_depth;

	if (!bike || !jeep || !BytesAt(img, bike, head, sizeof(head)) || !BytesAt(img, jeep, mov_ebx_ecx, 2) ||
	    !BytesAt(img, jeep + 2, head, sizeof(head)))
		return;
	if (!Operand(img, bike + 22, cmp_eax, sizeof(cmp_eax), 4, &bike_depth) ||
	    !Operand(img, jeep + 24, cmp_eax, sizeof(cmp_eax), 4, &jeep_depth))
		return;
	flep_patches.vehicle_water_depth = true;
	flep_patches.bike_water_depth = (int32_t)bike_depth;
	flep_patches.jeep_water_depth = (int32_t)jeep_depth;
}

// "Fix rainbow bug" (log 755): the colour build's `and eax,0FFFFh` is a jump to
// `mov eax,[esp+14h]; mov bx,[eax+ebp*4+2]`, and the three copy loops are hooked.
static void NGDetectRainbowFix(const NG_FLEP_IMAGE &img) {
	static const uint8_t head[9] = { 0x8B, 0x44, 0xE4, 0x14, 0x66, 0x8B, 0x5C, 0xA8, 0x02 };
	const uint32_t build = JumpTarget(img, 0x46FDB1);
	flep_patches.rainbow_fix = build && BytesAt(img, build, head, sizeof(head)) && JumpTarget(img, 0x46F945) != 0 &&
		JumpTarget(img, 0x46F9C1) != 0 && JumpTarget(img, 0x46FA84) != 0 && JumpTarget(img, 0x46FB59) != 0;
}

// The read of the setup dialog's "Volumetric" (log 905). Stock 0x482BBD:
// `push 1; push 0x753941; push "Volumetric"; call 0x482A00` (the registry
// reader). The TRNG and TREP exes turn the call into a jump to a stub that
// makes the same call; The Quest of Gold's Gold.exe NOPs it.
static void NGDetectVolumetricSetting(const NG_FLEP_IMAGE &img) {
	static const uint8_t no_read[17] = { 0x6A, 0x01, 0x68, 0x41, 0x39, 0x75, 0x00, 0x68, 0xD8, 0x18, 0x4B, 0x00,
	                                     0x90, 0x90, 0x90, 0x90, 0x90 };
	flep_patches.volumetric_setting_not_read = BytesAt(img, 0x482BBD, no_read, sizeof(no_read));
}

// The exe's two far values (log 965, see the header). The `push zfar` is taken
// only when both InitWindow calls push the same number.
static void NGDetectFarPlane(const NG_FLEP_IMAGE &img) {
	const uint8_t *p;
	if ((p = img.At(0x4B249C, 4))) {
		float f;
		memcpy(&f, p, 4);
		if (f >= 1024.0f && f <= 1048576.0f)
			flep_patches.far_world = f;
	}
	static const uint8_t push[1] = { 0x68 };
	uint32_t a, b;
	if (Operand(img, 0x475106, push, 1, 4, &a) && Operand(img, 0x48CE32, push, 1, 4, &b) && a == b &&
	        a >= 1024 && a <= 131071)   // phd_zfar is the value << 14 in an int32
		flep_patches.window_zfar = (int32_t)a;
	// The near plane, `push imm8` (sign-extended) - log 967.
	static const uint8_t push8[1] = { 0x6A };
	if (Operand(img, 0x47510B, push8, 1, 1, &a) && Operand(img, 0x48CE37, push8, 1, 1, &b) && a == b &&
	        (int8_t)a >= 1)
		flep_patches.window_znear = (int8_t)a;
}

// "Reverb base" (log 756). All eleven hooks must be there; the table and the
// parameter sets are found through the operands of the start stub
// (`movsx eax, byte [edx + table]`, `add eax, sets`), not at fixed addresses.
static void NGDetectReverb(const NG_FLEP_IMAGE &img) {
	static const uint32_t sites[11] = { 0x47194E, 0x49F266, 0x47184F, 0x47186C, 0x471B4A, 0x471C4D,
	                                    0x471CB0, 0x471E0F, 0x471F50, 0x471FAB, 0x471FC9 };
	static const uint8_t movsx_table[3] = { 0x0F, 0xBE, 0x82 };
	static const uint8_t add_eax[1] = { 0x05 };
	for (int32_t i = 0; i < 11; i++) {
		if (!JumpTarget(img, sites[i]))
			return;
	}
	const uint32_t start = JumpTarget(img, 0x471E0F);
	uint32_t table, sets;
	if (!Operand(img, start + 0x23C, movsx_table, 3, 4, &table) || !Operand(img, start + 0x255, add_eax, 1, 4, &sets))
		return;
	const uint8_t *t = img.At(table, sizeof(flep_patches.reverb_table));
	const uint8_t *s = img.At(sets, sizeof(flep_patches.reverb_sets));
	if (!t || !s)
		return;
	memcpy(flep_patches.reverb_table, t, sizeof(flep_patches.reverb_table));
	memcpy(flep_patches.reverb_sets, s, sizeof(flep_patches.reverb_sets));
	flep_patches.reverb = true;
}

// The Customizer parameters of log 745 (trng_flep_patches.h).
// tomb4.exe's weapon table (0x4AB830): nine WEAPON_INFO records of 38 bytes -
// lock / left / right angles (12 words), aim speed, shot accuracy, gun height,
// target distance, then damage, recoil frame, flash time, draw frame (bytes)
// and the sample number. A hand-patched exe changes single fields of it
// (log 784: Quest of Gold the pistols' recoil frame, the revolver's and the
// crossbow's target distance and the shotgun's damage; Himalayan Mysteries
// and AoD Redux the revolver, shotgun and crossbow damage).
#define FLEP_WEAPON_RECORD 38
static const uint8_t stock_weapon_table[9 * FLEP_WEAPON_RECORD] = {
		0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
		0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
		0x58, 0xD5, 0xA8, 0x2A, 0x58, 0xD5, 0xA8, 0x2A, 0x24, 0x87, 0xA8, 0x2A, 0x20, 0xC7, 0xE0, 0x38, 0x58, 0xD5, 0xDC,
		0x78, 0x20, 0xC7, 0xE0, 0x38, 0x1C, 0x07, 0xB0, 0x05, 0x8A, 0x02, 0x00, 0x20, 0x01, 0x09, 0x03, 0x00, 0x08, 0x00,
		0x58, 0xD5, 0xA8, 0x2A, 0x58, 0xD5, 0xA8, 0x2A, 0xE4, 0xF8, 0x1C, 0x07, 0x20, 0xC7, 0xE0, 0x38, 0x00, 0x00, 0x00,
		0x00, 0x00, 0x00, 0x00, 0x00, 0x1C, 0x07, 0xD8, 0x02, 0x8A, 0x02, 0x00, 0x20, 0x15, 0x10, 0x03, 0x00, 0x79, 0x00,
		0x58, 0xD5, 0xA8, 0x2A, 0x58, 0xD5, 0xA8, 0x2A, 0x24, 0x87, 0xA8, 0x2A, 0x20, 0xC7, 0xE0, 0x38, 0x58, 0xD5, 0xDC,
		0x78, 0x20, 0xC7, 0xE0, 0x38, 0x1C, 0x07, 0xB0, 0x05, 0x8A, 0x02, 0x00, 0x20, 0x01, 0x03, 0x03, 0x00, 0x2B, 0x00,
		0x58, 0xD5, 0xA8, 0x2A, 0xE6, 0xD8, 0x1A, 0x27, 0x20, 0xC7, 0xE0, 0x38, 0xCA, 0xD1, 0x36, 0x2E, 0x20, 0xC7, 0xE0,
		0x38, 0xCA, 0xD1, 0x36, 0x2E, 0x1C, 0x07, 0x00, 0x00, 0xF4, 0x01, 0x00, 0x20, 0x03, 0x09, 0x03, 0x0A, 0x2D, 0x00,
		0x58, 0xD5, 0xA8, 0x2A, 0xE6, 0xD8, 0x1A, 0x27, 0x20, 0xC7, 0xE0, 0x38, 0xCA, 0xD1, 0x36, 0x2E, 0x20, 0xC7, 0xE0,
		0x38, 0xCA, 0xD1, 0x36, 0x2E, 0x1C, 0x07, 0xB0, 0x05, 0xF4, 0x01, 0x00, 0x20, 0x14, 0x00, 0x02, 0x0A, 0x00, 0x00,
		0x58, 0xD5, 0xA8, 0x2A, 0xE6, 0xD8, 0x1A, 0x27, 0x20, 0xC7, 0xE0, 0x38, 0xCA, 0xD1, 0x36, 0x2E, 0x20, 0xC7, 0xE0,
		0x38, 0xCA, 0xD1, 0x36, 0x2E, 0x1C, 0x07, 0xB0, 0x05, 0xF4, 0x01, 0x00, 0x20, 0x05, 0x00, 0x02, 0x0A, 0x00, 0x00,
		0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
		0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
		0xAC, 0xEA, 0x54, 0x15, 0xE6, 0xD8, 0x1A, 0x27, 0xAC, 0xEA, 0x54, 0x15, 0xE6, 0xD8, 0x1A, 0x27, 0xAC, 0xEA, 0x54,
		0x15, 0xE6, 0xD8, 0x1A, 0x27, 0x1C, 0x07, 0xB0, 0x05, 0x90, 0x01, 0x00, 0x20, 0x03, 0x00, 0x02, 0x00, 0x2B, 0x00,
};

static void NGDetectCustomizerConstants(const NG_FLEP_IMAGE &img) {
	const uint8_t *p;
	uint32_t v;

	// The bars' colour pairs (log 752): `add eax,id` for the health bar's main
	// colour (eax holds the poison term), `push id` for the other seven.
	{
		static const uint8_t add_eax[1] = { 0x05 };
		static const uint8_t push_id[1] = { 0x68 };
		const struct { uint32_t va; const uint8_t *pre; uint32_t *out; } colours[8] = {
			{ 0x47B5AF, add_eax, &flep_patches.bar_colour_health[1] }, { 0x47B5B9, push_id, &flep_patches.bar_colour_health[0] },
			{ 0x47B522, push_id, &flep_patches.bar_colour_dash[1] },   { 0x47B527, push_id, &flep_patches.bar_colour_dash[0] },
			{ 0x47B564, push_id, &flep_patches.bar_colour_air[1] },    { 0x47B56C, push_id, &flep_patches.bar_colour_air[0] },
			{ 0x47B659, push_id, &flep_patches.bar_colour_load[1] },   { 0x47B65E, push_id, &flep_patches.bar_colour_load[0] },
		};
		for (int32_t i = 0; i < 8; i++) {
			if (Operand(img, colours[i].va, colours[i].pre, 1, 4, &v))
				*colours[i].out = v;
		}
		static const uint8_t and_eax[1] = { 0x25 };
		static const uint8_t mov_ecx[1] = { 0xB9 };
		if (Operand(img, 0x47B5AA, and_eax, 1, 4, &v))
			flep_patches.bar_poison_add = v;
		if (Operand(img, 0x47B316, mov_ecx, 1, 4, &v))
			flep_patches.bar_frame_colour = v;
	}

	// mov dword [SmokeCountR 0x804D4C / SmokeCountL 0x804D48], imm32
	OPERAND8(0x42BCCD, gun_smoke_right, 0xC7, 0x05, 0x4C, 0x4D, 0x80, 0x00);
	OPERAND8(0x42BEB7, gun_smoke_revolver, 0xC7, 0x05, 0x4C, 0x4D, 0x80, 0x00);
	OPERAND8(0x42BED7, gun_smoke_left, 0xC7, 0x05, 0x48, 0x4D, 0x80, 0x00);
	OPERAND8(0x438A16, blood_size, 0x83, 0xC0);                  // add eax,ib
	OPERAND8(0x43891B, blood_intensity, 0x04);                   // add al,ib
	OPERAND8(0x434077, ricochet_sprite_size, 0x80, 0xC3);        // add bl,ib
	OPERAND8(0x4885F2, uw_dust_amount, 0x83, 0xFB);              // cmp ebx,ib
	OPERAND8(0x4886AC, uw_dust_life, 0x04);                      // add al,ib
	OPERAND8(0x48891C, uw_dust_max_size, 0xB8);                  // mov eax,imm32
	OPERAND8(0x45F78F, flyby_bars_height[0], 0x6A);              // push ib
	OPERAND8(0x460479, flyby_bars_height[1], 0x6A);
	OPERAND8(0x43573A, mist_colour_core[0], 0xC6, 0x46, 0x21);   // mov byte [esi+21h],ib
	OPERAND8(0x43573E, mist_colour_core[1], 0xC6, 0x46, 0x22);
	OPERAND8(0x435742, mist_colour_core[2], 0xC6, 0x46, 0x23);
	OPERAND8(0x435746, mist_colour_main[0], 0xC6, 0x46, 0x24);
	OPERAND8(0x43574A, mist_colour_main[1], 0xC6, 0x46, 0x25);
	OPERAND8(0x43574E, mist_colour_main[2], 0xC6, 0x46, 0x26);
	OPERAND8(0x435859, mist_size, 0x83, 0xC0);                   // add eax,ib
	OPERAND8(0x435867, mist_amount, 0x83, 0xFB);                 // cmp ebx,ib
	OPERAND8(0x42BA4F, pistols_flash_light, 0x6A);
	OPERAND8(0x428EED, revolver_flash_light, 0x6A);
	OPERAND8(0x428D77, shotgun_flash_light, 0x6A);
	OPERAND8(0x414480, flame_emitter_light, 0xB9);               // mov ecx,imm32
	{
		static const uint8_t push32[1] = { 0x68 };
		if (Operand(img, 0x47A365, push32, 1, 4, &v))
			flep_patches.slider_colour_music = v;
		if (Operand(img, 0x47A39C, push32, 1, 4, &v))
			flep_patches.slider_colour_sfx = v;
		// The sliders' other colour, the argument pushed right after (log 820:
		// Himalayan Mysteries has 0xFF051E46 for both).
		if (Operand(img, 0x47A36F, push32, 1, 4, &v))
			flep_patches.slider_colour_back_music = v;
		if (Operand(img, 0x47A3A1, push32, 1, 4, &v))
			flep_patches.slider_colour_back_sfx = v;
	}
	OPERAND8(0x40B028, lara_hit_sfx, 0x6A);
	OPERAND8(0x4663FD, inside_jeep_track, 0x6A);
	OPERAND8(0x466EBE, outside_jeep_track, 0xC6, 0x05, 0xFC, 0xE0, 0x7F, 0x00);   // mov byte [atmosphere track],ib
	OPERAND8(0x44AACB, secret_track, 0x6A);
	OPERAND8(0x45159C, credits_track, 0x6A);
	OPERAND8(0x43A7AB, shockwave_damage_shift, 0x80, 0xC1);      // add cl,ib
	{
		static const uint8_t drain[4] = { 0x66, 0x83, 0x46, 0x22 };   // add word [esi+22h],ib
		if (Operand(img, 0x430450, drain, 4, 1, &v) && (int8_t)v < 0)
			flep_patches.no_air_drain = (uint8_t)(-(int8_t)v);
		static const uint8_t spin_item[5] = { 0x66, 0x81, 0x44, 0x06, 0x02 };
		if (Operand(img, 0x43CA9E, spin_item, 5, 2, &v))
			flep_patches.inv_item_spin = (uint16_t)v;
		static const uint8_t spin_ammo[3] = { 0x66, 0x81, 0x06 };
		if (Operand(img, 0x43D89B, spin_ammo, 3, 2, &v))
			flep_patches.inv_ammo_spin = (uint16_t)v;
		static const uint8_t sar_edx[2] = { 0xC1, 0xFA };
		if (Operand(img, 0x422A49, sar_edx, 2, 1, &v) && v >= 1 && v <= 16)
			flep_patches.fall_damage_shift = (uint8_t)v;
	}
	OPERAND8(0x45651C, conductor_mask, 0xA8);                    // test al,ib

	// The fog colour table: 28 dwords 0x00RRGGBB at 0x4ABE10, the layout of
	// FogTableColor itself. Taken when every entry has a clear top byte.
	if ((p = img.At(0x4ABE10, FOG_TABLE_SIZE * 4))) {
		int32_t table[FOG_TABLE_SIZE];
		memcpy(table, p, sizeof(table));
		bool sane = true, differs = false;
		for (int32_t i = 0; i < FOG_TABLE_SIZE; i++) {
			sane = sane && !(table[i] & 0xFF000000);
			differs = differs || table[i] != FogTableColor[i];
		}
		if (sane && differs) {
			memcpy(FogTableColor, table, sizeof(table));
			flep_patches.fog_table_patched = true;
		}
	}

	// Two BITE_INFO records {x, y, z, mesh}, taken when x is 0 and the mesh
	// number is a plausible one.
	if ((p = img.At(0x4ACCE8, 16))) {
		int32_t b[4];
		memcpy(b, p, sizeof(b));
		if (b[0] == 0 && b[3] >= 0 && b[3] < 32)
			memcpy(flep_patches.enemy_bite0, b, sizeof(b));
	}
	if ((p = img.At(0x4AB220, 16))) {
		int32_t b[4];
		memcpy(b, p, sizeof(b));
		if (b[0] == 0 && b[3] >= 0 && b[3] < 32)
			memcpy(flep_patches.sas_grenade_bite, b, sizeof(b));
	}

	// ---- log 784: the rest of The Quest of Gold's exe ----

	// DoFlareLight: `call GetRandomControl` NOPed, and four colour operands.
	flep_patches.flare_light_no_random = IsNops(img, 0x42F0BC, 5);
	{
		static const uint8_t add_edx[2] = { 0x83, 0xC2 };
		if (Operand(img, 0x42F108, add_edx, 2, 1, &v))
			flep_patches.flare_start_r_add = (int16_t)v;
		static const uint8_t add_esi[2] = { 0x81, 0xC6 };
		if (Operand(img, 0x42F1BA, add_esi, 2, 4, &v) && v < 256)
			flep_patches.flare_r_base = (uint8_t)v;
	}
	OPERAND8(0x42F1F5, flare_dim_r_mask, 0x83, 0xE0);            // and eax,ib
	OPERAND8(0x42F24A, flare_end_r_base, 0x83, 0xC0);            // add eax,ib

	// BikeExplode: `push 1; push 0; call CreatureDie` where the stock exe
	// cleans its stack.
	if ((p = img.At(0x466DF7, 9)) && p[0] == 0x6A && p[1] == 0x01 && p[2] == 0x6A && p[3] == 0x00 &&
	        p[4] == 0xE8) {
		int32_t rel;
		memcpy(&rel, p + 5, 4);
		if (0x466DFB + 5 + (uint32_t)rel == 0x440840)
			flep_patches.bike_explode_kills_item0 = true;
	}

	// The inventory compass.
	{
		static const uint8_t xor_edx[2] = { 0x81, 0xF2 };
		if (Operand(img, 0x43BAE0, xor_edx, 2, 4, &v)) {
			flep_patches.compass_needle_xor_on = true;
			flep_patches.compass_needle_xor = (uint16_t)v;
		}
		if ((p = img.At(0x43BAFD, 1)) && p[0] == 0xE9)
			flep_patches.compass_cheat_off = true;
	}

	// The title level: `push esi; call InitialiseSpotCam` ahead of the credits
	// test instead of behind it.
	if ((p = img.At(0x45154A, 2)) && p[0] == 0x56 && p[1] == 0xE8)
		flep_patches.credits_title_flyby = true;

	// DrawLara's fade on LOOK: `mov eax,[input]; test ah,2` (IN_LOOK) and the `je` over the fade
	// (0x41D0C0) became `jmp` - Lara never fades while LOOK is held (The Quest of Gold, Himalayan
	// Mysteries). Logs 784 / 820 took the branch for "the mirror image is off": the mirrors are
	// drawn from DrawRooms (stock 0x44E7D7), which neither game's byte touches - Quest of Gold 5's
	// Mirror= (room 10) lost Lara's reflection to that reading until log 1086. Himalayan draws
	// its mirrors from TREP's hook at 0x44E7C4 (-> 0xC47E10: the eSSe tables, the same entries as
	// the manifest's `mirror_customization`); the engine's own list draws them here.
	if ((p = img.At(0x41D0BD, 5)) && p[0] == 0xF6 && p[1] == 0xC4 && p[2] == 0x02 && p[3] == 0xEB)
		flep_patches.look_fade_off = true;

	// The mirrored hair nodes: `mov edx,N` at the routine's top, `mov ecx,N`
	// where it puts them back. Both must agree.
	flep_patches.mirror_hair_nodes = 6;
	if ((p = img.At(0x454CB6, 5)) && p[0] == 0xBA && p[2] == 0 && p[3] == 0 && p[4] == 0 && p[1] >= 1 && p[1] <= 14) {
		const uint8_t *q = img.At(0x454F6C, 5);
		if (q && q[0] == 0xB9 && q[1] == p[1])
			flep_patches.mirror_hair_nodes = p[1];
	}

	// The crossbow bolt's flame trail.
	flep_patches.bolt_flame_trail = false;
	{
		const uint32_t stub = JumpTarget(img, 0x42A5DF);
		const uint8_t *b = stub ? img.At(stub, 46) : NULL;
		static const uint8_t head[5] = { 0x53, 0x33, 0xDB, 0x83, 0xC3 };
		if (b && memcmp(b, head, 5) == 0 && b[6] == 0x6A && b[8] == 0x6A && b[17] == 0xE8 && b[32] == 0x83 && b[33] == 0xFB &&
		        b[38] == 0x6A && b[40] == 0x6A && b[42] == 0x6A && b[44] == 0x6A && b[5] != 0) {
			flep_patches.bolt_flame_trail = true;
			flep_patches.bolt_flame_step = b[5];
			flep_patches.bolt_flame_limit = b[34];
			flep_patches.bolt_light_b = b[39];
			flep_patches.bolt_light_g = b[41];
			flep_patches.bolt_light_r = b[43];
			flep_patches.bolt_light_falloff = b[45];
		}
	}

	// Enemy flag words.
	{
		static const struct { uint32_t va; int32_t slot; bool mov_ah; } sites[4] = {
			{ 0x45BEE7, SCORPION, false }, { 0x45C26F, HAMMERHEAD, true }, { 0x45C31F, CROCODILE, true }, { 0x45C7D1, HARPY, false },
		};

		for (int32_t i = 0; i < 4; i++) {
			flep_patches.enemy_flag_slot[i] = sites[i].slot;
			flep_patches.enemy_flag_bits[i] = -1;
			p = img.At(sites[i].va, 6);

			if (!p)
				continue;

			if (!sites[i].mov_ah) {
				// `or edi,imm32`, stock 0x400.
				if (p[0] == 0x81 && p[1] == 0xCF && !(p[2] == 0x00 && p[3] == 0x04) && p[4] == 0 && p[5] == 0)
					flep_patches.enemy_flag_bits[i] = (p[2] | (p[3] << 8)) & 0x1C00;
			} else {
				// `or ah,4` became `mov ah,imm8`: the word's high byte.
				if (p[0] == 0xB4 && p[2] == 0x90)
					flep_patches.enemy_flag_bits[i] = (p[1] << 8) & 0x1C00;
			}
		}
	}

	// undraw_pistol_mesh_left: the revolver's early exit goes to new code that
	// sets its holster.
	if ((p = img.At(0x42B7D5, 5)) && p[0] == 0x83 && p[1] == 0xFE && p[2] == 0x02 && p[3] == 0x74 && p[4] == 0xE7)
		flep_patches.holster_fix = true;

	// FLAME_EMITTER3's arcs.
	{
		static const uint8_t add_edi[2] = { 0x81, 0xC7 };
		if (Operand(img, 0x4147AD, add_edi, 2, 4, &v) && v < 256)
			flep_patches.flame3_green_base = (uint8_t)v;
		static const uint8_t or_edx[2] = { 0x81, 0xCA };
		if (Operand(img, 0x414922, or_edx, 2, 4, &v) && !(v & 0xFF00FFFF))
			flep_patches.flame3_joint_life_b = (uint8_t)(v >> 16);
		static const uint8_t or_eax[1] = { 0x0D };
		if (Operand(img, 0x41494C, or_eax, 1, 4, &v) && !(v & 0xFF00FFFF))
			flep_patches.flame3_joint_life_a = (uint8_t)(v >> 16);
	}
	OPERAND8(0x414919, flame3_joint_size, 0x6A);
	OPERAND8(0x41493E, flame3_joint_var_b, 0x04);                // add al,ib
	OPERAND8(0x434795, explosion_spark_size, 0x83, 0xC0);        // add eax,ib
	OPERAND8(0x435765, mist_life, 0x04);                         // add al,ib
	{
		static const uint8_t add_eax[2] = { 0x83, 0xC0 };
		if (Operand(img, 0x4558BA, add_eax, 2, 1, &v))
			flep_patches.waterfall_scroll = (int8_t)v;
		static const uint8_t sub_eax[2] = { 0x83, 0xE8 };
		if (Operand(img, 0x47E16C, sub_eax, 2, 1, &v) && v >= 1 && v <= 5)
			flep_patches.anim_texture_step = (uint8_t)v;
		static const uint8_t mov_edi[1] = { 0xBF };
		if (Operand(img, 0x47A5AB, mov_edi, 1, 4, &v))
			flep_patches.slider_colour_idle = v;
		if (Operand(img, 0x488563, mov_edi, 1, 4, &v))
			flep_patches.drip_specular = v;
		static const uint8_t mov_eax[1] = { 0xB8 };
		if (Operand(img, 0x48BC55, mov_eax, 1, 4, &v))
			flep_patches.spark_line_specular = v;
	}
	OPERAND8(0x42E539, ricochet_sparks_hit, 0x6A);
	OPERAND8(0x436BB8, ricochet_sparks_effect, 0x6A);
	OPERAND8(0x44D078, ricochet_sparks_los, 0x6A);

	// Two float constants of .rdata: the fog bulbs' range (squared) and the
	// 1/255 of the lights' colours.
	if ((p = img.At(0x4A7374, 4))) {
		float f;
		memcpy(&f, p, 4);
		if (f >= 1048576.0f && f <= 1.0e12f)
			flep_patches.fog_bulb_max_distance_sq = f;
	}
	if ((p = img.At(0x4A72F8, 4))) {
		float f;
		memcpy(&f, p, 4);
		if (f >= 0.0005f && f <= 0.05f)
			flep_patches.object_light_scale = f * 255.0f;
	}
	{
		// mov dword ptr [eax+reg+34h], <range> (0x47751D, 0x4778B1; log 1043)
		static const uint8_t mov_range[4] = { 0xC7, 0x44, 0x08, 0x34 };
		uint32_t v;
		float f;
		if (Operand(img, 0x47751D, mov_range, sizeof(mov_range), 4, &v)) {
			memcpy(&f, &v, 4);
			if (f >= 0.0f && f <= 1.0e6f)
				flep_patches.torch_range_rooms = f;
		}
		if (Operand(img, 0x4778B1, mov_range, sizeof(mov_range), 4, &v)) {
			memcpy(&f, &v, 4);
			if (f >= 0.0f && f <= 1.0e6f)
				flep_patches.torch_range_objects = f;
		}
	}

	// The weapon table: taken when the unarmed and the flare record are still
	// empty (so this is the table) and anything else differs from stock.
	if ((p = img.At(0x4AB830, sizeof(stock_weapon_table)))) {
		bool sane = true;
		for (int32_t i = 0; i < FLEP_WEAPON_RECORD; i++)
			sane = sane && p[i] == 0 && p[7 * FLEP_WEAPON_RECORD + i] == 0;
		if (sane && memcmp(p, stock_weapon_table, sizeof(stock_weapon_table)) != 0) {
			memcpy(flep_patches.weapon_table, p, sizeof(stock_weapon_table));
			flep_patches.weapon_table_patched = true;
		}
	}

	// ---- log 785: AoD Redux' gameplay patches ----
	{
		static const uint8_t add_hp_eax[4] = { 0x66, 0x83, 0x40, 0x22 };   // add word [eax+22h],ib
		static const uint8_t add_hp_ecx[4] = { 0x66, 0x83, 0x41, 0x22 };   // add word [ecx+22h],ib
		uint32_t v;
		if (Operand(img, 0x414D64, add_hp_eax, 4, 1, &v) && (int8_t)v < 0)
			flep_patches.lara_burn_damage = (int16_t) - (int8_t)v;
		if (Operand(img, 0x41572C, add_hp_eax, 4, 1, &v) && (int8_t)v < 0)
			flep_patches.joby_spike_damage = (int16_t) - (int8_t)v;
		if (Operand(img, 0x433CF3, add_hp_eax, 4, 1, &v) && (int8_t)v < 0)
			flep_patches.damage_spark_damage = (int16_t) - (int8_t)v;
		if (Operand(img, 0x415F79, add_hp_ecx, 4, 1, &v) && (int8_t)v < 0 && (int8_t)v != -8)
			flep_patches.teeth_spike_damage = (int16_t) - (int8_t)v;

		// `cmp word ss:[ecx+1Eh],ib / jge` - Lara's speed - opens the two
		// teeth-spike stubs (hit points given back / no blood below it).
		static const uint8_t speed_test[5] = { 0x66, 0x36, 0x83, 0x79, 0x1E };
		uint32_t stub = JumpTarget(img, 0x415F7E);
		if (stub && BytesAt(img, stub, speed_test, sizeof(speed_test)) && (p = img.At(stub + 5, 1)))
			flep_patches.teeth_spike_min_speed = (int8_t)p[0];
		// `push eax / movsx eax,[esi+2Ch] / and eax,10h / cmp al,10h`
		static const uint8_t ocb16[10] = { 0x50, 0x0F, 0xBF, 0x46, 0x2C, 0x83, 0xE0, 0x10, 0x3C, 0x10 };
		stub = JumpTarget(img, 0x415ED0);
		flep_patches.teeth_spike_ocb16_silent = stub && BytesAt(img, stub, ocb16, sizeof(ocb16));

		static const uint8_t request_gun[7] = { 0x66, 0xC7, 0x05, 0xC6, 0xDE, 0x80, 0x00 };   // mov word [lara.request_gun_type],iw
		if (Operand(img, 0x42D81C, request_gun, 7, 2, &v))
			flep_patches.empty_weapon_holsters = v == 0;

		static const uint8_t sub_hp_ebp[4] = { 0x66, 0x83, 0x6D, 0x22 };   // sub word [ebp+22h],ib
		if (Operand(img, 0x43F423, sub_hp_ebp, 4, 1, &v) && v >= 1 && v < 128)
			flep_patches.creature_poison_damage = (uint8_t)v;

		// `call 0xC49892` where the running flipeffect's routine is called: `cmp ax,2Fh / jl`, then the one-shot
		// flag (`mov ecx,57CFD1h / add ecx,[4002A4h]`), log 1299.
		static const uint8_t t4l_call[5] = { 0xE8, 0x0E, 0x2D, 0x81, 0x00 };
		static const uint8_t t4l_body[11] = { 0x66, 0x83, 0xF8, 0x2F, 0x7C, 0x48, 0xB9, 0xD1, 0xCF, 0x57, 0x00 };
		flep_patches.trep_t4l_dispatch = BytesAt(img, 0x436B7F, t4l_call, sizeof(t4l_call)) && BytesAt(img, 0xC49892, t4l_body, sizeof(t4l_body));
		flep_patches.trep_t4l_animation_guard = TrepT4LAnimationGuard(img);
		// `mov dx,[ebp] / add ebp,2`
		static const uint8_t two_words[7] = { 0x66, 0x8B, 0x55, 0x00, 0x83, 0xC5, 0x02 };
		stub = JumpTarget(img, 0x44AA76);
		flep_patches.trep_flipeffect_two_words = stub && BytesAt(img, stub, two_words, sizeof(two_words));
		// `sub esp,0A0h / push esi / mov eax,[5339DCh]`, and `pushad / push 0 / call 0xC43840`
		static const uint8_t bink[12] = { 0x81, 0xEC, 0xA0, 0x00, 0x00, 0x00, 0x56, 0xA1, 0xDC, 0x39, 0x53, 0x00 };
		static const uint8_t bink_boot[8] = { 0x60, 0x6A, 0x00, 0xE8, 0x98, 0xFA, 0xFF, 0xFF };
		flep_patches.trep_bink_player = BytesAt(img, 0xC43840, bink, sizeof(bink));
		stub = JumpTarget(img, 0x450DB0);
		flep_patches.trep_boot_video = flep_patches.trep_bink_player && stub == 0xC43DA0 && BytesAt(img, stub, bink_boot, sizeof(bink_boot));
		// `sub ecx,[esi+4] / cmp ecx,200h / jge`
		static const uint8_t test_drop[11] = { 0x2B, 0x4E, 0x04, 0x81, 0xF9, 0x00, 0x02, 0x00, 0x00, 0x7D, 0x05 };
		stub = JumpTarget(img, 0x466FCC);
		flep_patches.trep_test_height_drop = stub && BytesAt(img, stub + 7, test_drop, sizeof(test_drop));

		static const uint8_t dead_already[6] = { 0x66, 0x81, 0x7F, 0x22, 0x00, 0xC0 };   // cmp word [edi+22h],0C000h
		stub = JumpTarget(img, 0x44086C);
		flep_patches.creature_die_once = stub && BytesAt(img, stub, dead_already, sizeof(dead_already));

		flep_patches.collided_without_draw_routine = IsNops(img, 0x4487B1, 6);

		static const uint8_t pushable_lo[6] = { 0x66, 0x81, 0x7E, 0x0C, 0x9C, 0x00 };    // cmp word [esi+0Ch],9Ch
		stub = JumpTarget(img, 0x4487BC);
		flep_patches.collided_skip_standing_pushables = stub && BytesAt(img, stub + 6, pushable_lo, sizeof(pushable_lo));

		// `push eax / mov ax,[esi+12h] / cmp ax,<first> / jl +8 / pop eax / push <sfx>`
		static const uint8_t static_number[7] = { 0x50, 0x66, 0x8B, 0x46, 0x12, 0x66, 0x3D };
		stub = JumpTarget(img, 0x44D063);
		if (stub && BytesAt(img, stub, static_number, sizeof(static_number)) && (p = img.At(stub, 18)) &&
		        p[9] == 0x7C && p[11] == 0x58 && p[12] == 0x68) {
			flep_patches.shot_shatter_alt_first = p[7];
			flep_patches.shot_shatter_alt_sfx = (int16_t)(p[13] | (p[14] << 8));
		}

		// `cmp word [esi+22h],0 / jg` ... four `cmp eax,ib` over the slot.
		static const uint8_t still_alive[6] = { 0x66, 0x83, 0x7E, 0x22, 0x00, 0x7F };
		stub = JumpTarget(img, 0x42E5E1);
		if (stub && BytesAt(img, stub, still_alive, sizeof(still_alive)) && (p = img.At(stub, 0x5C)) &&
		        p[0x14] == 0x83 && p[0x15] == 0xF8 && p[0x19] == 0x83 && p[0x1E] == 0x83 && p[0x23] == 0x83 && p[0x5A] == 0x6A) {
			flep_patches.shot_dead_explode_slots[0] = p[0x16];
			flep_patches.shot_dead_explode_slots[1] = p[0x1B];
			flep_patches.shot_dead_explode_slots[2] = p[0x20];
			flep_patches.shot_dead_explode_slots[3] = p[0x25];
			flep_patches.shot_dead_explode_sfx = p[0x5B];
		}

		static const uint8_t cmp_ecx[2] = { 0x83, 0xF9 };
		if (Operand(img, 0x437F52, cmp_ecx, 2, 1, &v) && v >= 32 && v <= 127)
			flep_patches.max_fires = (uint8_t)v;
	}
	{
		static const uint8_t dash[7] = { 0x66, 0xC7, 0x05, 0x1A, 0xE0, 0x80, 0x00 };   // mov word [DashTimer],iw
		uint32_t v;
		if (Operand(img, 0x45B48C, dash, 7, 2, &v) && v >= 1 && v < 0x8000)
			flep_patches.dash_timer_start = (int16_t)v;

		// The title menu's extra entry: `cmp ecx,1 / jne / jmp / cmp ecx,2 / jne
		// / mov byte [gfLevelComplete],<level>` in the select stub, `add edx,
		// [edx + 4 * string]` in the print stub.
		uint32_t stub = JumpTarget(img, 0x451B99);
		const uint8_t *b = stub ? img.At(stub, 0x18) : NULL;
		uint32_t print = JumpTarget(img, 0x451911);
		const uint8_t *q = print ? img.At(print, 0x28) : NULL;
		if (b && q && b[0] == 0x83 && b[1] == 0xF9 && b[2] == 0x01 && b[0x0F] == 0xC6 && b[0x10] == 0x05 &&
		        b[0x11] == 0x90 && b[0x12] == 0xD1 && b[0x13] == 0x7F && q[0x21] == 0x03 && q[0x22] == 0x92) {
			uint32_t disp;
			memcpy(&disp, q + 0x23, 4);
			flep_patches.title_extra_level = b[0x15];
			flep_patches.title_extra_string = (int16_t)(disp / 4);
		}
	}
	// The flare's green: `add eax,0C0h` (05 id) turned into `add eax,ib` (83 C0 ib).
	OPERAND8(0x42F1B4, flare_g_base, 0x83, 0xC0);
	OPERAND8(0x42F1EA, flare_dim_g_base, 0x83, 0xC0);
	OPERAND8(0x42F22F, flare_end_g_base, 0x83, 0xC0);
	if ((p = img.At(0x42F171, 1)))
		flep_patches.flare_mid_green_is_red_term = p[0] == 0x52;   // push edx for push eax
	{
		static const uint8_t reordered[11] = { 0x51, 0x8B, 0x44, 0x24, 0x18, 0x50, 0x8B, 0x4C, 0x24, 0x20, 0x51 };
		flep_patches.flare_start_reordered = BytesAt(img, 0x42F13A, reordered, sizeof(reordered));
	}
	// The caption's lift: `jmp <stub>` over `sub cx,[font_height]`, the stub
	// testing DestFadeScreenHeight first (`66 83 3D 5A F2 4B 00 00`).
	{
		static const uint8_t dest_test[7] = { 0x66, 0x83, 0x3D, 0x5A, 0xF2, 0x4B, 0x00 };
		const uint32_t stub = JumpTarget(img, 0x451F58);
		const uint8_t *b = stub ? img.At(stub, 0x20) : NULL;
		for (int32_t i = 0; b && i + 7 <= 0x20 && !flep_patches.legend_above_bars; i++)
			flep_patches.legend_above_bars = memcmp(b + i, dest_test, 7) == 0;
	}
	OPERAND8(0x43E3C4, pickup_uzi_ammo, 0x66, 0x83, 0x05, 0x01, 0xE0, 0x80, 0x00);
	OPERAND8(0x43E43E, pickup_revolver_ammo, 0x66, 0x83, 0x05, 0x03, 0xE0, 0x80, 0x00);
	OPERAND8(0x43E498, pickup_grenade_gun, 0x66, 0x83, 0x05, 0x09, 0xE0, 0x80, 0x00);
	OPERAND8(0x43E4F9, pickup_grenade_ammo2, 0x66, 0x83, 0x05, 0x0B, 0xE0, 0x80, 0x00);
	OPERAND8(0x43E516, pickup_grenade_ammo3, 0x66, 0x83, 0x05, 0x0D, 0xE0, 0x80, 0x00);

	// Log 785. The fog bulbs' distance test switched off (AoD Redux).
	if ((p = img.At(0x47FA40, 1)) && p[0] == 0xEB) {
		flep_patches.fog_bulb_no_distance_test = true;
		flep_patches.fog_bulb_max_distance_sq = 3.0e38f;
	}

	// The live, tinted inventory backdrop (AoD Redux, Himalayan Mysteries):
	// S_DisplayMonoScreen jumps to a stub that opens with a call to its tint
	// ramp, 0xF0 bytes on; the three targets sit right in front of the ramp.
	{
		const uint32_t stub = JumpTarget(img, 0x4786C0);
		const uint8_t *b = stub ? img.At(stub, 0x148) : NULL;
		static const uint8_t ramp_call[5] = { 0xE8, 0xEB, 0x00, 0x00, 0x00 };
		if (b && memcmp(b, ramp_call, 5) == 0 && b[0x105] == 0x83 && b[0x106] == 0xC0 &&
		        b[0x123] == 0x83 && b[0x124] == 0xC0 && b[0x141] == 0x83 && b[0x142] == 0xC0) {
			flep_patches.mono_live_scene = true;
			memcpy(flep_patches.mono_tint_target, b + 0xEA, 3);
			flep_patches.mono_tint_step[0] = b[0x107];
			flep_patches.mono_tint_step[1] = b[0x125];
			flep_patches.mono_tint_step[2] = b[0x143];
		}
	}

	// The credits text (log 785): `mov edi,<table>; mov ebp,<rows>` at
	// 0x4520D3 and `add edi,<stride>` at 0x45215F.
	{
		const uint8_t *head = img.At(0x4520D3, 10);
		const uint8_t *step = img.At(0x45215F, 3);
		if (head && step && head[0] == 0xBF && head[5] == 0xBD && step[0] == 0x83 && step[1] == 0xC7) {
			uint32_t table, rows;
			memcpy(&table, head + 1, 4);
			memcpy(&rows, head + 6, 4);
			const uint32_t stride = step[2];
			const uint8_t *text = (rows >= 1 && rows <= NG_FLEP_CREDIT_ROWS && stride >= 4 && stride < NG_FLEP_CREDIT_CHARS)
			                      ? img.At(table, rows * stride) : NULL;
			if (text) {
				for (uint32_t r = 0; r < rows; r++) {
					memcpy(flep_patches.credits_text[r], text + r * stride, stride);
					flep_patches.credits_text[r][stride] = 0;
				}
				flep_patches.credits_rows = (int32_t)rows;
			}
		}
	}
}

// Puts the fields a game's weapon table changes into the engine's (log 784).
// Only fields that differ from the stock table are written - the engine's own
// table is the stock one, and some of its fields change while a game runs
// (the crossbow's accuracy when Lara fires on the run, its target distance by
// a TRNG script). Damage is kept per ammunition and per level here as well as
// in the table (which the revolver's sighted shot still reads): a level value
// that is still the stock one takes the table's.
void NGFlepApplyWeaponTable(int32_t level) {
	const NG_FLEP_EXE_PATCHES *fp = NGFlepExePatches();
	if (!fp->weapon_table_patched)
		return;

	static_assert(sizeof(WEAPON_INFO) == FLEP_WEAPON_RECORD, "WEAPON_INFO is tomb4's 38-byte record");
	static const struct { uint8_t offset, size; } fields[] = {
		{ 0, 2 }, { 2, 2 }, { 4, 2 }, { 6, 2 }, { 8, 2 }, { 10, 2 }, { 12, 2 }, { 14, 2 }, { 16, 2 }, { 18, 2 }, { 20, 2 }, { 22, 2 },
		{ 24, 2 }, { 26, 2 }, { 28, 2 }, { 30, 2 }, { 32, 1 }, { 33, 1 }, { 34, 1 }, { 35, 1 }, { 36, 2 },
	};
	MOD_LEVEL_WEAPON_INFO *wi = get_game_mod_level_weapon_info(level);
	MOD_LEVEL_AMMO_INFO *ammo[9][3] = {
		{ NULL, NULL, NULL },
		{ &wi->pistol_ammo_info, NULL, NULL },
		{ &wi->six_shooter_ammo_info, NULL, NULL },
		{ &wi->uzi_ammo_info, NULL, NULL },
		{ &wi->shotgun_1_ammo_info, &wi->shotgun_2_ammo_info, NULL },
		{ &wi->grenade_1_ammo_info, &wi->grenade_2_ammo_info, &wi->grenade_3_ammo_info },
		{ &wi->crossbow_1_ammo_info, &wi->crossbow_2_ammo_info, &wi->crossbow_3_ammo_info },
		{ NULL, NULL, NULL },
		{ NULL, NULL, NULL },
	};

	for (int32_t w = 1; w < 9; w++) {
		const uint8_t *game = fp->weapon_table + w * FLEP_WEAPON_RECORD;
		const uint8_t *stock = stock_weapon_table + w * FLEP_WEAPON_RECORD;
		for (size_t f = 0; f < sizeof(fields) / sizeof(fields[0]); f++) {
			if (memcmp(game + fields[f].offset, stock + fields[f].offset, fields[f].size) != 0)
				memcpy((uint8_t *)&weapons[w] + fields[f].offset, game + fields[f].offset, fields[f].size);
		}
		if (game[32] != stock[32]) {
			for (int32_t a = 0; a < 3; a++) {
				if (ammo[w][a] && ammo[w][a]->damage == (int8_t)stock[32])
					ammo[w][a]->damage = (int8_t)game[32];
			}
		}
	}

	if (T4P_GETENV("T4P_DEBUG_FLEP_PATCHES")) {
		fprintf(stderr, "FLEP_PATCHES: weapon table applied to level %d: recoil frame pistols %d revolver %d | target distance revolver %d crossbow %d | damage pistols %d revolver %d shotgun %d/%d crossbow %d/%d/%d\n",
		        level, weapons[WEAPON_PISTOLS].recoil_frame, weapons[WEAPON_REVOLVER].recoil_frame,
		        weapons[WEAPON_REVOLVER].target_dist, weapons[WEAPON_CROSSBOW].target_dist,
		        wi->pistol_ammo_info.damage, wi->six_shooter_ammo_info.damage, wi->shotgun_1_ammo_info.damage,
		        wi->shotgun_2_ammo_info.damage, wi->crossbow_1_ammo_info.damage, wi->crossbow_2_ammo_info.damage,
		        wi->crossbow_3_ammo_info.damage);
		fflush(stderr);
	}
}

// Throws the detected state away so the next NGFlepExePatches() call reads
// the game's image again - for a game whose exe values change per level
// (eSSe, game/trep/esse.cpp, log 785).
void NGFlepRedetect() {
	memset(&flep_patches, 0, sizeof(flep_patches));
	NGFlepExePatches();
}

NG_FLEP_EXE_PATCHES *NGFlepExePatches() {
	if (flep_patches.checked)
		return &flep_patches;
	flep_patches.checked = true;

	// Stock defaults - what an unpatched tomb4.exe does.
	flep_patches.grenade_ammo2_type = 2;
	flep_patches.grenade_ammo3_type = 3;
	flep_patches.grenade_fuse = 120;
	flep_patches.sas_grenade_fuse = 120;
	flep_patches.crossbow_ammo1_type = 1;
	flep_patches.hang_pullup_min_gap = -256;
	flep_patches.sprinkler_sparks = 3;
	flep_patches.sprinkler_spark_r = 0x70;
	flep_patches.sprinkler_spark_g_base = 0x80;
	flep_patches.sprinkler_spark_b_base = 0x80;
	flep_patches.sprinkler_spark_yvel = -32;
	flep_patches.sprinkler_spark_friction = 4;
	flep_patches.sprinkler_spark_gravity = 0x40;
	flep_patches.ricochet_sparks = 8;
	flep_patches.dive_jump_frames = 10;
	flep_patches.lara_air_max = DEFAULT_LARA_MAX_OXYGEN;
	flep_patches.lara_air_start = DEFAULT_LARA_MAX_OXYGEN;
	flep_patches.lara_air_refill = 10;
	flep_patches.flare_lifetime = 900;
	flep_patches.explosive_damage = 30;
	flep_patches.flare_pickup_amount = 12;
	flep_patches.grenade_speed = 128;
	flep_patches.ricochet_spark_sfx = -1;
	flep_patches.blend_room_max_type = 2;
	flep_patches.smoke_black_transtype = 3;
	flep_patches.explosion_smoke_transtype = 3;
	flep_patches.explosion_smoke_end_transtype = 3;
	flep_patches.blend_mesh_max_type = 2;
	flep_patches.crowbar_door_z = 256;
	flep_patches.inventory_mesh_alpha_shift = 25;
	flep_patches.medi_small_inv_heal = 500;
	flep_patches.medi_large_inv_heal = 1000;
	flep_patches.medi_small_hotkey_heal = 500;
	flep_patches.medi_large_hotkey_heal = 1000;
	flep_patches.max_bubbles = 40;
	flep_patches.force_filtering = -1;
	flep_patches.gun_smoke_right = flep_patches.gun_smoke_revolver = flep_patches.gun_smoke_left = 28;
	flep_patches.blood_size = 8;
	flep_patches.blood_intensity = 48;
	flep_patches.ricochet_sprite_size = 8;
	flep_patches.uw_dust_amount = 16;
	flep_patches.uw_dust_life = 16;
	flep_patches.uw_dust_max_size = 12;
	flep_patches.flyby_bars_height[0] = flep_patches.flyby_bars_height[1] = 16;
	flep_patches.bar_colour_health[0] = flep_patches.bar_colour_dash[0] = 0xFF000000;
	flep_patches.bar_colour_air[0] = flep_patches.bar_colour_load[0] = 0xFF000000;
	flep_patches.bar_colour_health[1] = 0xFFFF0000;
	flep_patches.bar_colour_dash[1] = 0xFF00FF00;
	flep_patches.bar_colour_air[1] = 0xFF0000FF;
	flep_patches.bar_colour_load[1] = 0xFF9F1F80;
	flep_patches.bar_poison_add = 0xFF00;
	flep_patches.bar_frame_colour = 0xFFFFFFFF;
	memset(flep_patches.mist_colour_core, 128, 3);
	memset(flep_patches.mist_colour_main, 192, 3);
	flep_patches.mist_size = 12;
	flep_patches.mist_amount = 4;
	flep_patches.pistols_flash_light = 10;
	flep_patches.revolver_flash_light = 12;
	flep_patches.shotgun_flash_light = 12;
	flep_patches.flame_emitter_light = 16;
	flep_patches.slider_colour_music = flep_patches.slider_colour_sfx = 0xFF3F3FFF;
	flep_patches.slider_colour_back_music = flep_patches.slider_colour_back_sfx = 0xFF1F1F1F;
	flep_patches.lara_hit_sfx = 50;
	flep_patches.inside_jeep_track = 98;
	flep_patches.outside_jeep_track = 110;
	flep_patches.credits_track = 98;
	flep_patches.lara_burn_damage = 7;
	flep_patches.joby_spike_damage = 8;
	flep_patches.damage_spark_damage = 2;
	flep_patches.teeth_spike_damage = -1;
	flep_patches.creature_poison_damage = 1;
	flep_patches.shot_dead_explode_slots[0] = -1;
	flep_patches.max_fires = 32;
	flep_patches.pickup_uzi_ammo = 30;
	flep_patches.pickup_revolver_ammo = 6;
	flep_patches.pickup_grenade_gun = 10;
	flep_patches.pickup_grenade_ammo2 = 4;
	flep_patches.pickup_grenade_ammo3 = 4;
	flep_patches.dash_timer_start = 120;
	flep_patches.flare_g_base = flep_patches.flare_dim_g_base = flep_patches.flare_end_g_base = 192;
	flep_patches.secret_track = 5;
	flep_patches.shockwave_damage_shift = 2;
	flep_patches.no_air_drain = 5;
	flep_patches.inv_item_spin = flep_patches.inv_ammo_spin = 1022;
	flep_patches.fall_damage_shift = 6;
	flep_patches.conductor_mask = 0x3F;
	flep_patches.flare_start_r_add = -1;
	flep_patches.flare_r_base = 128;
	flep_patches.flare_dim_r_mask = 0x3F;
	flep_patches.flare_end_r_base = 64;
	flep_patches.flame3_green_base = 192;
	flep_patches.flame3_joint_size = 32;
	flep_patches.flame3_joint_life_a = 24;
	flep_patches.flame3_joint_life_b = 32;
	flep_patches.flame3_joint_var_b = 96;
	flep_patches.explosion_spark_size = 40;
	flep_patches.mist_life = 6;
	flep_patches.waterfall_scroll = -7;
	flep_patches.anim_texture_step = 5;
	flep_patches.fog_bulb_max_distance_sq = 419430400.0f;
	flep_patches.slider_colour_idle = 0xFF3F3F3F;
	flep_patches.drip_specular = 0xFF000000;
	flep_patches.spark_line_specular = 0xFF000000;
	flep_patches.object_light_scale = 1.0f;
	flep_patches.torch_range_rooms = 20480.0f;	// log 1043
	flep_patches.torch_range_objects = 20480.0f;
	flep_patches.far_world = 20480.0f;   // log 965
	flep_patches.window_zfar = 0x5000;
	flep_patches.window_znear = 20;      // log 967
	flep_patches.ricochet_sparks_hit = flep_patches.ricochet_sparks_effect = flep_patches.ricochet_sparks_los = 3;
	flep_patches.mirror_hair_nodes = 6;	// log 820
	flep_patches.own_explosion_death_anim = -1;	// log 988
	for (int32_t i = 0; i < 4; i++) {
		flep_patches.enemy_flag_slot[i] = -1;
		flep_patches.enemy_flag_bits[i] = -1;
	}
	{
		static const int32_t bite0[4] = { 0, -40, 272, 7 }, sas[4] = { 0, 300, 64, 7 };
		memcpy(flep_patches.enemy_bite0, bite0, sizeof(bite0));
		memcpy(flep_patches.sas_grenade_bite, sas, sizeof(sas));
	}

	NG_FLEP_IMAGE img;
	const bool have_image = NGLoadFlepImage(&img);
	if (have_image) {
		uint16_t v;

		TrepExtrasDetect(img);   // T4Larson's TREP games (log 1300)

		if (img.source == NG_FLEP_IMAGE_FPD) {
			flep_fpd_patch_count = img.fpd_patch_count < (int32_t)sizeof(flep_fpd_selected)
				? img.fpd_patch_count : (int32_t)sizeof(flep_fpd_selected);
			memcpy(flep_fpd_selected, img.fpd_selected, flep_fpd_patch_count);
		}

		// --- HUD ammo counter + flare timer (DrawGameInfo hook 0x45223d) ---
		do {
			const uint32_t target = PatchAreaJump(img, 0x45223d);   // trampoline VA
			const uint8_t *body = target ? img.At(target, 0x27a) : NULL;
			if (!body)
				break;
			// The older build (Quest of Gold, AoD Redux): `cmp word ptr [0x80dec2
			// /*lara.gun_status*/], 4` with `jne <flare half>`, which opens with the
			// test below. Same behaviour, so only the entry differs.
			static const uint8_t old_sig[10] = { 0x66, 0x83, 0x3D, 0xC2, 0xDE, 0x80, 0x00, 0x04, 0x0F, 0x85 };
			if (memcmp(body, old_sig, sizeof(old_sig)) == 0) {
				static const uint8_t flare_half[8] = { 0x66, 0x83, 0x3D, 0xC4, 0xDE, 0x80, 0x00, 0x07 };
				int32_t rel;
				memcpy(&rel, body + 10, 4);
				flep_patches.hud_ammo_counter = true;
				flep_patches.hud_flare_timer = BytesAt(img, target + 14 + (uint32_t)rel, flare_half, sizeof(flare_half));
				break;
			}
			// Entry signature: `cmp word ptr [0x80dec4 /*lara.gun_type*/], 7` -
			// pins the exact patch build the offsets belong to.
			static const uint8_t sig[8] = { 0x66, 0x83, 0x3D, 0xC4, 0xDE, 0x80, 0x00, 0x07 };
			if (memcmp(body, sig, sizeof(sig)) != 0)
				break;
			flep_patches.hud_ammo_counter = true;
			// The patch's own flare-half enable byte (entry + 0x279).
			flep_patches.hud_flare_timer = body[0x279] != 0;
		} while (0);

		// Its colours and its limit, the same instructions in both builds (Cleopatra's newer
		// one at 0x84b48d and 0x84b57b): `cmp word ptr [esp+0x10], limit; jg +4; push low;
		// jmp +2; push main; sar ecx, 6`, and `push 0; push edx; push flare; sar ecx, 6`.
		flep_patches.hud_ammo_color = 6;
		flep_patches.hud_ammo_low_color = 9;
		flep_patches.hud_ammo_low_limit = 30;
		flep_patches.hud_flare_color = 6;
		if (flep_patches.hud_ammo_counter) {
			const uint8_t *body = img.At(PatchAreaJump(img, 0x45223d), 0x27a);
			for (int32_t i = 0; body && i + 17 <= 0x27a; i++) {
				const uint8_t *b = body + i;
				if (b[0] == 0x66 && b[1] == 0x83 && b[2] == 0x7C && b[3] == 0x24 && b[4] == 0x10 && b[6] == 0x7F && b[7] == 0x04 &&
				    b[8] == 0x6A && b[10] == 0xEB && b[11] == 0x02 && b[12] == 0x6A && b[14] == 0xC1 && b[15] == 0xF9 && b[16] == 0x06) {
					flep_patches.hud_ammo_low_limit = (int8_t)b[5];
					flep_patches.hud_ammo_low_color = b[9];
					flep_patches.hud_ammo_color = b[13];
				}
				if (b[0] == 0x6A && b[1] == 0x00 && b[2] == 0x52 && b[3] == 0x6A && b[5] == 0xC1 && b[6] == 0xF9 && b[7] == 0x06)
					flep_patches.hud_flare_color = b[4];
			}
		}

		// --- FireGrenade: per-ammo item_flags[0] and the fuse ---
		// 0x429337: mov word [esi+0x22 /*hit_points*/], 120  (fuse; ABC 0)
		if (ReadMovWordImm(img, 0x429337, 0x22, &v))
			flep_patches.grenade_fuse = v;
		// 0x40DBDB: SasFireGrenade's own `mov word [esi+0x22], 120`. FLEP's
		// "Common - Grenade Timer" parameter writes it together with the one
		// above (ABC: 0 at both); eSSe's record byte 62 goes to both too.
		if (ReadMovWordImm(img, 0x40DBDB, 0x22, &v))
			flep_patches.sas_grenade_fuse = v;
		// 0x42937c: mov word [esi+0x34 /*item_flags[0]*/], 2  (AMMO2; ABC 4)
		if (ReadMovWordImm(img, 0x42937c, 0x34, &v))
			flep_patches.grenade_ammo2_type = v;
		// 0x429395: mov word [esi+0x34], 3  (AMMO3; ABC 5)
		if (ReadMovWordImm(img, 0x429395, 0x34, &v))
			flep_patches.grenade_ammo3_type = v;
		// 0x42a0a5: FireCrossbow's mov word [esi+0x34], 1 for W_AMMO1
		// (ABC 3 = explosive bolts).
		if (ReadMovWordImm(img, 0x42a0a5, 0x34, &v))
			flep_patches.crossbow_ammo1_type = v;

		// --- ControlGrenade: gravity + the all-types contact-explosion gate ---
		// Stock 0x42966e: 66 8B 47 1E (mov ax,[edi+0x1e /*speed*/])
		//                 66 83 47 20 03 (add word [edi+0x20 /*fallspeed*/], 3).
		// ABC wipes the load and zeroes the add's immediate ("Grenade Weight"
		// 0). Key on the add.
		static const uint8_t no_gravity[4] = { 0x83, 0x47, 0x20, 0x00 };
		if (BytesAt(img, 0x429673, no_gravity, sizeof(no_gravity)))
			flep_patches.grenade_no_gravity = true;
		// The load itself as FLEP's "Disable Grenade Rotation" writes it: 66 B8
		// 00 00 (mov ax,0). ABC's wiped load (66 00 00 00) is something else.
		static const uint8_t no_rotation[4] = { 0x66, 0xB8, 0x00, 0x00 };
		if (BytesAt(img, 0x42966e, no_rotation, sizeof(no_rotation)))
			flep_patches.grenade_no_rotation = true;
		// Stock 0x429796: 75 xx (jne past the type-4 floor/ceiling check).
		// ABC NOPs it so every type takes the check (and skips the normal
		// DoProperDetection bounce path).
		if (BytesAt(img, 0x429796, kNop5, 2))
			flep_patches.grenade_contact_explode_all = true;

		// --- VetColoriFont: the classic font's ten {main,border} colour pairs ---
		// VA 0x4ADEE8. Only flagged when the table actually differs from stock,
		// so an image that leaves the palette alone keeps our own defaults.
		{
			const uint32_t *kStockFontColors = NGStockFontColors();
			const uint8_t *table = img.At(0x4ADEE8, sizeof(flep_patches.font_colors));
			if (table) {
				memcpy(flep_patches.font_colors, table, sizeof(flep_patches.font_colors));
				flep_patches.font_colors_patched =
					memcmp(flep_patches.font_colors, kStockFontColors, sizeof(flep_patches.font_colors)) != 0;
			}
		}

		// --- the flare holding-state table (log 659) ---
		// int16 words at VA 0x4AB988, -1 terminated. Read up to the terminator;
		// a table that runs past 23 entries or the image is ignored.
		{
			const int16_t *stock = NGStockHoldStates();
			int32_t n = 0;
			bool terminated = false;
			const uint8_t *w;
			while (n < 23 && (w = img.At(0x4AB988 + n * 2, 2)) != NULL) {
				int16_t v = (int16_t)(w[0] | (w[1] << 8));
				flep_patches.hold_states[n++] = v;
				if (v < 0) {
					terminated = true;
					break;
				}
			}
			if (terminated) {
				int32_t stock_n = 0;
				while (stock[stock_n] >= 0)
					stock_n++;
				stock_n++;   // include the terminator
				bool differs = (n != stock_n);
				for (int32_t i = 0; i < n && !differs; i++) {
					if (flep_patches.hold_states[i] != stock[i])
						differs = true;
				}
				flep_patches.hold_states_patched = differs;
			}
		}

		// --- AhmetControl: the eternal burning-corpse pair ---
		// Stock 0x4010e7: 74 42 (state==7 -> the last-frame re-hold at
		// 0x40112b). ABC: 74 3d - jump straight to the AnimateItem tail at
		// 0x401126, so the death anim finishes instead of freezing.
		static const uint8_t ahmet_freeze[2] = { 0x74, 0x3d };
		if (BytesAt(img, 0x4010e7, ahmet_freeze, sizeof(ahmet_freeze)))
			flep_patches.ahmet_no_death_freeze = true;
		// Stock 0x40111e: E8 FD 05 00 00 (call ExplodeAhmet 0x401720). ABC
		// NOPs all five bytes - no death flames.
		static const uint8_t ahmet_flames[6] = { 0x56, 0x90, 0x90, 0x90, 0x90, 0x90 };
		if (BytesAt(img, 0x40111d, ahmet_flames, sizeof(ahmet_flames)))
			flep_patches.ahmet_no_death_flames = true;

		// (lara_col_hang's two patches are read in NGDetectFormerlyAlwaysOn.)

		// --- Jeep: keyless entry + suppressed radio-track switches ---
		// GetOnJeep 0x466470: stock A8 40 75 0C 39 1D 64 C0 4A 00 / 0F 85
		// (test al,40h; jnz; cmp [GLOBAL_inventoryitemchosen],ebx; jnz fail).
		// Patched: 83 CB FF (or ebx,-1) A8 40 90x5 / 0F 84 (jz fail).
		static const uint8_t keyless[12] = { 0x83, 0xCB, 0xFF, 0xA8, 0x40,
		                                     0x90, 0x90, 0x90, 0x90, 0x90, 0x0F, 0x84 };
		if (BytesAt(img, 0x466470, keyless, sizeof(keyless)))
			flep_patches.jeep_no_key = true;
		// Mount tail 0x466418: stock E8 03 59 00 00 (call S_CDPlay). NOPed.
		if (BytesAt(img, 0x466418, kNop5, sizeof(kNop5)))
			flep_patches.jeep_no_mount_track = true;
		// Dismount 0x466ecc: stock E8 4F 4E 00 00 (call S_CDPlay). NOPed.
		if (BytesAt(img, 0x466ecc, kNop5, sizeof(kNop5)))
			flep_patches.jeep_no_dismount_track = true;

		// --- ControlSprinkler / ricochet: FLEP's effect parameters ---
		// Each immediate is read only where its instruction is intact, so a
		// foreign exe build keeps the stock value.
		{
			static const uint8_t cmp_1200[4] = { 0x66, 0x3D, 0xB0, 0x04 };   // cmp ax,4B0h
			const uint8_t *p;
			if (BytesAt(img, 0x417EB4, cmp_1200, sizeof(cmp_1200)) && (p = img.At(0x417EBE, 1)) && p[0] == 0x90)
				flep_patches.sprinkler_runs_forever = true;
			if ((p = img.At(0x417FAA, 8)) && p[0] == 0xC7 && p[1] == 0x44 && p[2] == 0x24 && p[3] == 0x14 &&
			        p[4] && !p[5] && !p[6] && !p[7])
				flep_patches.sprinkler_sparks = p[4];   // mov dword [esp+14h],count
			if ((p = img.At(0x417FC8, 4)) && p[0] == 0xC6 && p[1] == 0x46 && p[2] == 0x21)
				flep_patches.sprinkler_spark_r = p[3];   // mov byte [esi+21h /*sR*/],ib
			if ((p = img.At(0x417FD1, 4)) && p[0] == 0x24 && p[1] == 0x1F && p[2] == 0x04)
				flep_patches.sprinkler_spark_g_base = p[3];   // and al,1Fh; add al,ib
			if ((p = img.At(0x417FE9, 2)) && p[0] == 0x04)
				flep_patches.sprinkler_spark_b_base = p[1];   // add al,ib
			if ((p = img.At(0x41803F, 5)) && p[0] == 0xBA)
				memcpy(&flep_patches.sprinkler_spark_yvel, p + 1, 4);   // mov edx,id
			if ((p = img.At(0x4180B7, 4)) && p[0] == 0xC6 && p[1] == 0x46 && p[2] == 0x1B)
				flep_patches.sprinkler_spark_friction = p[3];   // mov byte [esi+1Bh /*Friction*/],ib
			if ((p = img.At(0x4180CF, 6)) && p[0] == 0x83 && p[1] == 0xE0 && p[2] == 0x3F && p[3] == 0x83 && p[4] == 0xC0)
				flep_patches.sprinkler_spark_gravity = (int8_t)p[5];   // and eax,3Fh; add eax,ib (sign-extended)
			if ((p = img.At(0x44D449, 4)) && p[0] == 0x6A && p[1] == 0x00 && p[2] == 0x6A)
				flep_patches.ricochet_sparks = p[3];   // push 0; push count
		}

		// --- Crawl pickup (FlexiblePatcher 216 / 34) ---
		// 0x457101 (stock 66 C7 47 10 47 00: goal = AS_DUCK) jumps into the patch
		// area. Either patch's stub tests FLARE_ITEM (0x174) and BURNING_TORCH_ITEM
		// (0xF7), then `push edi; push esi; push PickUpPosition (0x4ADB20); call
		// <align>; add esp,0Ch; mov word [edi+14h /*anim_number*/],anim`.
		do {
			const uint32_t stub = PatchAreaJump(img, 0x457101);
			// A match at offset i reads up to p[i + 20] (the anim word behind
			// the 7-byte set_anim pattern at i + 12). The loop used to run to
			// i = 0x30 on a 0x40-byte window, i.e. five bytes past what At()
			// had checked. Ask for those five bytes too, so the same offsets
			// are still searched; a stub that close to the end of the image
			// gets the short window and a loop that stays inside it.
			size_t window = 0x45;
			const uint8_t *p = stub ? img.At(stub, window) : NULL;
			if (stub && !p) {
				window = 0x40;
				p = img.At(stub, window);
			}
			if (!p)
				break;
			static const uint8_t flare[6] = { 0x66, 0x81, 0x7E, 0x0C, 0x74, 0x01 };
			static const uint8_t torch[6] = { 0x66, 0x81, 0x7E, 0x0C, 0xF7, 0x00 };
			static const uint8_t align[8] = { 0x57, 0x56, 0x68, 0x20, 0xDB, 0x4A, 0x00, 0xE8 };
			static const uint8_t set_anim[7] = { 0x83, 0xC4, 0x0C, 0x66, 0xC7, 0x47, 0x14 };
			bool has_flare = false, has_torch = false;
			for (size_t i = 0; i + 21 <= window; i++) {
				has_flare |= memcmp(p + i, flare, sizeof(flare)) == 0;
				has_torch |= memcmp(p + i, torch, sizeof(torch)) == 0;
				if (memcmp(p + i, align, sizeof(align)) == 0 && memcmp(p + i + 12, set_anim, sizeof(set_anim)) == 0) {
					// The older build opens directly with the align call, and that
					// call is the stock AlignLaraPosition, not the plugin's thunk.
					if (i == 0)
						flep_patches.crawl_pickup_all_items = true;
					else if (!has_flare || !has_torch)
						continue;
					flep_patches.crawl_pickup_anim = (int16_t)(p[i + 19] | (p[i + 20] << 8));
				}
			}
		} while (0);
		// The pickup-moment tests: the jump at 0x4571D3 (216) or 0x4571E1 (34)
		// runs `movsx reg,[ecx + anims_disp]; add reg,ib; cmp eax,reg` pairs, where
		// anims_disp = 0x18 (frame_base) + 0x28 * anim.
		if (flep_patches.crawl_pickup_anim > 0) {
			const uint32_t disp = 0x18 + 0x28 * (uint32_t)flep_patches.crawl_pickup_anim;
			const uint32_t sites[2] = { 0x4571D3, 0x4571E1 };
			for (int32_t s = 0; s < 2; s++) {
				const uint32_t blob = PatchAreaJump(img, sites[s]);
				const uint8_t *p = blob ? img.At(blob, 0x30) : NULL;
				for (int32_t i = 0; p && i + 10 <= 0x30; i++) {
					// 0F BF 91|99 <disp32> 83 C2|C3 ib  (movsx edx|ebx ...; add edx|ebx,ib)
					if (p[i] == 0x0F && p[i + 1] == 0xBF && (p[i + 2] == 0x91 || p[i + 2] == 0x99) &&
					        (uint32_t)(p[i + 3] | (p[i + 4] << 8) | (p[i + 5] << 16) | ((uint32_t)p[i + 6] << 24)) == disp &&
					        p[i + 7] == 0x83 && (p[i + 8] == 0xC2 || p[i + 8] == 0xC3) &&
					        flep_patches.crawl_pickup_frame_count < 4)
						flep_patches.crawl_pickup_frames[flep_patches.crawl_pickup_frame_count++] = p[i + 9];
				}
			}
		}
		// ACMD_FREEHANDS 0x4307D4: stock `mov word [lara.gun_status],0` jumps to
		// `cmp word [esi+10h /*goal_anim_state*/],50h /*AS_ALL4S*/; je skip`.
		{
			const uint32_t blob = PatchAreaJump(img, 0x4307D4);
			static const uint8_t keep[5] = { 0x66, 0x83, 0x7E, 0x10, 0x50 };
			if (blob && BytesAt(img, blob, keep, sizeof(keep)))
				flep_patches.freehands_keep_in_crawl = true;
		}
		// lara_default_col 0x4287C6: stock TAIL-jumps to GetLaraCollisionInfo
		// (E9 B5 99 FF FF). Any other target is the plugin's tilting wrapper.
		{
			const uint8_t *p = img.At(0x4287C6, 5);
			static const uint8_t stock_jmp[5] = { 0xE9, 0xB5, 0x99, 0xFF, 0xFF };
			if (p && p[0] == 0xE9 && memcmp(p, stock_jmp, sizeof(stock_jmp)) != 0)
				flep_patches.crawl_pickup_tilt = flep_patches.crawl_pickup_anim > 0;
		}
		// PickUpBounds, 12 int16 at 0x4ADB08 (stock -256,256,-200,200,-256,256,
		// -1820,1820,0,0,0,0).
		{
			static const int16_t stock_bounds[12] = { -256, 256, -200, 200, -256, 256, -1820, 1820, 0, 0, 0, 0 };
			const uint8_t *p = img.At(0x4ADB08, sizeof(flep_patches.pickup_bounds));
			if (p) {
				memcpy(flep_patches.pickup_bounds, p, sizeof(flep_patches.pickup_bounds));
				flep_patches.pickup_bounds_patched =
					memcmp(flep_patches.pickup_bounds, stock_bounds, sizeof(stock_bounds)) != 0;
			}
		}

		// --- Stack pickup (FlexiblePatcher 228) ---
		// 0x45727C: stock `call AddDisplayPickup` (0x452530). Patched, it calls a
		// patch-area routine that itself starts by calling AddDisplayPickup, and
		// whose `mov ebx,radius` (BB id) sits at +0x7C.
		do {
			const uint8_t *c = img.At(0x45727C, 5);
			if (!c || c[0] != 0xE8)
				break;
			int32_t rel;
			memcpy(&rel, c + 1, 4);
			const uint32_t target = 0x45727C + 5 + (uint32_t)rel;
			if (target < 0x800000 || target >= 0x914000)
				break;
			const uint8_t *p = img.At(target, 0x81);
			if (!p || p[0x26] != 0xE8 || p[0x7C] != 0xBB)
				break;
			memcpy(&rel, p + 0x27, 4);
			if (target + 0x2B + (uint32_t)rel != 0x452530)   // AddDisplayPickup
				break;
			memcpy(&flep_patches.stack_pickup_radius, p + 0x7D, 4);
		} while (0);

		// --- The small patches (log 681) ---
		{
			static const uint8_t test7_nop[4] = { 0xA8, 0x07, 0x90, 0x90 };   // test al,7 ; jnz -> NOP NOP
			flep_patches.torch_flame_every_frame_held = BytesAt(img, 0x41F8E8, test7_nop, sizeof(test7_nop));
			flep_patches.torch_flame_every_frame_floor = BytesAt(img, 0x41FBFD, test7_nop, sizeof(test7_nop));

			static const int8_t stock_steps[16] = { 0, 5, 3, 2, 1, 9, 9, 4, 6, 5, 3, 9, 4, 6, 0, 0 };
			const uint8_t *p = img.At(0x4ABF3C, 16);
			if (p) {
				memcpy(flep_patches.footstep_table, p, 16);
				flep_patches.footstep_table_patched = memcmp(p, stock_steps, 16) != 0;
			}
			static const uint8_t and_f[3] = { 0x83, 0xE1, 0x0F };   // and ecx,0Fh, then 18 NOPs
			if (BytesAt(img, 0x4377F7, and_f, sizeof(and_f)) && BytesAt(img, 0x4377FA, kNop6, 6) &&
			        BytesAt(img, 0x437800, kNop6, 6) && BytesAt(img, 0x437806, kNop6, 6))
				flep_patches.footstep_sound_all_materials = true;

			if ((p = img.At(0x4319DB, 6)) && p[0] == 0x66 && p[1] == 0x41 && p[2] == 0x66 && p[3] == 0x83 && p[4] == 0xF9)
				flep_patches.dive_jump_frames = (int8_t)p[5];   // inc cx ; cmp cx,ib

			static const uint8_t breath_push[2] = { 0x6A, 0x24 };   // push 36 (SFX_LARA_BREATH)
			if (BytesAt(img, 0x430318, breath_push, sizeof(breath_push)) && BytesAt(img, 0x43031A, kNop5, sizeof(kNop5)))
				flep_patches.no_surfacing_breath = true;

			// DoFlareLight: `jge` at 0x42F0F6 -> jmp short; 0x42F148 `cmp edi,ib; jge;
			// call GetRandomControl`; 0x42F198's jle retargeted (7E B3) to that call.
			if ((p = img.At(0x42F0F6, 1)) && p[0] == 0xEB) {
				const uint8_t *q = img.At(0x42F148, 6);
				const uint8_t *r = img.At(0x42F198, 2);
				if (q && r && q[0] == 0x83 && q[1] == 0xFF && q[3] == 0x7D && q[5] == 0xE8 && r[0] == 0x7E && r[1] == 0xB3)
					flep_patches.flare_flicker_age = q[2];
			}

			// MoveCamera: 0x44273F `jmp` to the jne target the stock cache test uses.
			do {
				const uint8_t *j = img.At(0x44273F, 5);
				const uint8_t *n = img.At(0x442746, 6);
				if (!j || !n || j[0] != 0xE9 || n[0] != 0x0F || n[1] != 0x85)
					break;
				int32_t rj, rn;
				memcpy(&rj, j + 1, 4);
				memcpy(&rn, n + 2, 4);
				if (0x44273F + 5 + (uint32_t)rj == 0x442746 + 6 + (uint32_t)rn)
					flep_patches.camera_never_cached = true;
			} while (0);

			// lara_as_all4s -> patch area. The replacement's operands at fixed
			// offsets: +0x52 `cmp di,iw` (pit), +0x138 `cmp eax,id` (near floor),
			// +0x145 `mov ebx,id` (anim), +0x161 `mov eax,id` (state).
			do {
				const uint32_t blob = PatchAreaJump(img, 0x421040);
				const uint8_t *b = blob ? img.At(blob, 0x166) : NULL;
				if (!b || b[0x52] != 0x66 || b[0x53] != 0x81 || b[0x54] != 0xFF || b[0x138] != 0x3D ||
				        b[0x145] != 0xBB || b[0x161] != 0xB8)
					break;
				int32_t v32;
				flep_patches.crawl_jump_min_pit = (int16_t)(b[0x55] | (b[0x56] << 8));
				memcpy(&v32, b + 0x139, 4);
				flep_patches.crawl_jump_min_near = v32;
				memcpy(&v32, b + 0x146, 4);
				flep_patches.crawl_jump_anim = (int16_t)v32;
				memcpy(&v32, b + 0x162, 4);
				flep_patches.crawl_jump_state = (int16_t)v32;
			} while (0);

			// WaterFall control 0x436FAA -> `push esi; call TriggerActive (0x44ACB0)`.
			do {
				const uint32_t blob = PatchAreaJump(img, 0x436FAA);
				const uint8_t *b = blob ? img.At(blob, 6) : NULL;
				if (!b || b[0] != 0x56 || b[1] != 0xE8)
					break;
				int32_t rel;
				memcpy(&rel, b + 2, 4);
				if (blob + 6 + (uint32_t)rel == 0x44ACB0)
					flep_patches.waterfall_mist_needs_trigger = true;
			} while (0);
		}

		// --- Bat: OCB-driven flying start + violent mood ---
		NGDetectBatPatches(img.data, img.size);

		// --- Air, flares, grenade speed: each constant is read only where the
		// instruction it belongs to is intact.
		{
			const uint8_t *p;
			// LaraControl, LW_SURFACE: add ax,imm16 / cmp ax,imm16
			if ((p = img.At(0x43046F, 8)) && p[0] == 0x66 && p[1] == 0x05 && p[4] == 0x66 && p[5] == 0x3D) {
				flep_patches.lara_air_refill = (int16_t)Rd16Le(p + 2);
				flep_patches.lara_air_max = (int16_t)Rd16Le(p + 6);
			}
			// InitialiseLara: mov word ptr [lara.air],imm16
			if ((p = img.At(0x45B3D1, 9)) && p[0] == 0x66 && p[1] == 0xC7 && p[2] == 0x05)
				flep_patches.lara_air_start = (int16_t)Rd16Le(p + 7);
			// DoFlareLight: cmp edi,imm32
			if ((p = img.At(0x42F0A8, 6)) && p[0] == 0x81 && p[1] == 0xFF) {
				int32_t lifetime;
				memcpy(&lifetime, p + 2, 4);
				if (lifetime > 0)
					flep_patches.flare_lifetime = lifetime;
			}
			// The inventory pickup: add word ptr [lara.num_flares],imm8
			if ((p = img.At(0x43E58B, 8)) && p[0] == 0x66 && p[1] == 0x83 && p[2] == 0x05)
				flep_patches.flare_pickup_amount = p[7];
			// FireGrenade: mov word ptr [esi+0x1E /*speed*/],imm16
			if ((p = img.At(0x429301, 6)) && p[0] == 0x66 && p[1] == 0xC7 && p[2] == 0x46 && p[3] == 0x1E)
				flep_patches.grenade_speed = (int16_t)Rd16Le(p + 4);
			// LaraControl, LW_UNDERWATER: the air decrement jumps to `push eax; movsx
			// eax,byte ptr [gfLevelFlags]; and eax,mask; cmp eax,mask; pop eax; je skip`.
			static const uint8_t exempt_head[8] = { 0x50, 0x0F, 0xBE, 0x05, 0x40, 0xD1, 0x7F, 0x00 };
			const uint32_t cave = PatchAreaJump(img, 0x430440);
			if (cave && (p = img.At(cave, 15)) && memcmp(p, exempt_head, sizeof(exempt_head)) == 0 &&
			        p[8] == 0x83 && p[9] == 0xE0 && p[11] == 0x83 && p[12] == 0xF8 && p[10] == p[13] && p[14] == 0x58)
				flep_patches.lara_air_exempt_level_flag = p[10];
		}

		// --- Exe-carried hooks decoded in log 702 (docs/quest-of-gold-patches.md) ---
		{
			// The absolute target of an `E8 rel32` at `va`.
			auto call_target = [](uint32_t va, const uint8_t *e8) -> uint32_t {
				int32_t rel;
				memcpy(&rel, e8 + 1, 4);
				return va + 5 + (uint32_t)rel;
			};
			const uint8_t *b;
			uint32_t blob;

			// lara_as_duck: the crouch roll. Searched, not addressed: the probe loop is
			//   mov ebp,start / L: movsx ecx,[esi+4E] / push ebp,ecx,esi / call
			//   LaraFloorFront / add esp,8 / pop ebp / cmp eax,-range / jl / cmp eax,
			//   range / jg / add ebp,step / cmp ebp,limit / jle L / mov ebp,[Ptr_Lara] /
			//   mov eax,anim, and it sits behind `shr ecx,10h; test ch,40h` (IN_SPRINT).
			if ((blob = PatchAreaJump(img, 0x420E70)) && (b = img.At(blob, 0x180))) {
				static const uint8_t sprint_gate[6] = { 0xC1, 0xE9, 0x10, 0xF6, 0xC5, 0x40 };
				bool gate = false;
				for (int32_t i = 0; i + 6 <= 0x180 && !gate; i++)
					gate = memcmp(b + i, sprint_gate, sizeof(sprint_gate)) == 0;
				for (int32_t i = 0; gate && i + 60 <= 0x180; i++) {
					const uint8_t *q = b + i;
					if (q[0] != 0xBD || q[5] != 0x0F || q[6] != 0xBF || q[7] != 0x4E || q[8] != 0x4E ||
					        q[9] != 0x55 || q[10] != 0x51 || q[11] != 0x56 || q[12] != 0xE8 ||
					        call_target(blob + i + 12, q + 12) != 0x421450 /*LaraFloorFront*/ ||
					        q[21] != 0x3D || q[26] != 0x7C || q[28] != 0x3D || q[33] != 0x7F ||
					        q[35] != 0x81 || q[36] != 0xC5 || q[41] != 0x81 || q[42] != 0xFD || q[47] != 0x7E ||
					        q[55] != 0xB8)
						continue;
					int32_t lo, hi, v;
					memcpy(&lo, q + 22, 4);
					memcpy(&hi, q + 29, 4);
					if (lo != -hi || hi <= 0)
						break;
					memcpy(&v, q + 1, 4);
					flep_patches.crouch_roll_probe_start = v;
					memcpy(&v, q + 37, 4);
					flep_patches.crouch_roll_probe_step = v;
					memcpy(&v, q + 43, 4);
					flep_patches.crouch_roll_probe_limit = v;
					flep_patches.crouch_roll_probe_range = hi;
					memcpy(&v, q + 56, 4);
					if (flep_patches.crouch_roll_probe_step > 0)
						flep_patches.crouch_roll_anim = (int16_t)v;
					break;
				}
			}

			// TriggerRicochetSpark: `push 0; push esi; push sfx; call SoundEffect`.
			if ((blob = PatchAreaJump(img, 0x433FC6)) && (b = img.At(blob, 10)) &&
			        b[0] == 0x6A && b[1] == 0x00 && b[2] == 0x56 && b[3] == 0x6A && b[5] == 0xE8 &&
			        call_target(blob + 5, b + 5) == 0x45E440 /*SoundEffect*/)
				flep_patches.ricochet_spark_sfx = b[4];

			// The inventory count line: `mov edi,[..]; pushad; call FlashIt; ... mov byte
			// [lara.gun_status],4 ... call DrawHealthBar`.
			if ((blob = PatchAreaJump(img, 0x43C9E7)) && (b = img.At(blob, 0x30)) && b[6] == 0x60 &&
			        b[7] == 0xE8 && call_target(blob + 7, b + 7) == 0x452190 /*FlashIt*/) {
				for (int32_t i = 12; i + 5 <= 0x30; i++) {
					if (b[i] == 0xE8 && call_target(blob + i, b + i) == 0x4522D0 /*DrawHealthBar*/) {
						flep_patches.inv_medipack_health_bar = true;
						break;
					}
				}
			}

			// S_UpdateInput: `push eax; mov eax,[FadeScreen]; test eax,eax; pop eax;
			// jne <the key-0 block>`.
			static const uint8_t fade_gate[11] = { 0x50, 0xA1, 0xC0, 0xF5, 0x4B, 0x00, 0x85, 0xC0, 0x58, 0x0F, 0x85 };
			if ((blob = PatchAreaJump(img, 0x475DD3)) && (b = img.At(blob, 15)) &&
			        memcmp(b, fade_gate, sizeof(fade_gate)) == 0) {
				int32_t rel;
				memcpy(&rel, b + 11, 4);
				if (blob + 15 + (uint32_t)rel == 0x475ED3)
					flep_patches.weapon_hotkeys_need_control = true;
			}

			// DoStatScreen: `mov eax,[AmmoUsed]; push eax; push fmt` where the stock
			// push before the hook already holds [AmmoHits] (0x7F773E).
			static const uint8_t hits_load[5] = { 0xA1, 0x3E, 0x77, 0x7F, 0x00 };
			if ((blob = PatchAreaJump(img, 0x47AAB7)) && (b = img.At(blob, 11)) && BytesAt(img, 0x47AAAD, hits_load, 5) &&
			        b[0] == 0xA1 && b[5] == 0x50 && b[6] == 0x68) {
				uint32_t fmt;
				memcpy(&fmt, b + 7, 4);
				const uint8_t *s = img.At(fmt, 13);
				if (s && memcmp(s, "%d (%d hits)", 13) == 0)
					flep_patches.stats_ammo_hits = true;
			}

			// DoStatScreen's last PrintString -> `call PrintString; add esp,14h;
			// movsx eax,word [Level.Kills 0x7F7756]; ...; push 0; push label`.
			static const uint8_t kills_load[7] = { 0x0F, 0xBF, 0x05, 0x56, 0x77, 0x7F, 0x00 };
			if ((blob = PatchAreaJump(img, 0x47AB6D)) && (b = img.At(blob, 0x60)) && b[0] == 0xE8 &&
			        call_target(blob, b) == 0x462D00 /*PrintString*/ && memcmp(b + 8, kills_load, sizeof(kills_load)) == 0) {
				for (int32_t i = 0x30; i + 7 <= 0x60; i++) {
					if (b[i] != 0x6A || b[i + 1] != 0x00 || b[i + 2] != 0x68)
						continue;
					uint32_t label;
					memcpy(&label, b + i + 3, 4);
					const uint8_t *s = img.At(label, sizeof(flep_patches.stats_kills_label));
					size_t n = 0;
					while (s && n + 1 < sizeof(flep_patches.stats_kills_label) && s[n] >= 0x20 && s[n] < 0x7F)
						n++;
					if (s && n && s[n] == 0) {
						memcpy(flep_patches.stats_kills_label, s, n);
						flep_patches.stats_kills_label[n] = 0;
					}
					break;
				}
			}
		}

		NGDetectBlendModes(img);
		NGDetectBumpPass(img);
		NGDetectSampleRate(img);
		NGDetectRegeneratingPickups(img);
		NGDetectVertexShader(img);
		NGDetectSparkBlend(img);
		NGDetectFormerlyAlwaysOn(img);
		NGDetectMissingEffects(img);
		NGDetectCustomizerConstants(img);
		NGDetectMonkeyTurn(img);
		NGDetectWibble(img);
		NGDetectQuakeCamera(img);
		NGDetectPluginTriggers(img);
		NGDetectTr2MainWidescreen(img);
		NGDetectLadderToCrawlspace(img);
		NGDetectTrepLadderExits(img);
		{
			const uint8_t *q;
			uint32_t stub = JumpTarget(img, 0x42BF09);
			static const uint8_t shell[11] = { 0x60, 0x6A, 0x01, 0x68, 0x82, 0x01, 0x00, 0x00, 0x6A, 0x01, 0xE8 };
			flep_patches.trep_extra_gun_shell = stub && BytesAt(img, stub, shell, sizeof(shell));

			static const uint8_t zero_hp[7] = { 0x33, 0xC0, 0x90, 0x66, 0x89, 0x41, 0x22 };
			flep_patches.own_explosion_kills_lara = BytesAt(img, 0x42B27A, zero_hp, sizeof(zero_hp));

			// 0x42B2B2 -> stub `push eax; push ebx; push ecx; mov eax,<anim>;
			// mov ss:[esi+14h],ax` (log 988).
			stub = JumpTarget(img, 0x42B2B2);
			static const uint8_t burn_anim_head[4] = { 0x50, 0x53, 0x51, 0xB8 };
			static const uint8_t burn_anim_store[5] = { 0x66, 0x36, 0x89, 0x46, 0x14 };
			if (stub && BytesAt(img, stub, burn_anim_head, sizeof(burn_anim_head)) &&
			    BytesAt(img, stub + 8, burn_anim_store, sizeof(burn_anim_store)) && (q = img.At(stub + 4, 4))) {
				const uint32_t anim = (uint32_t)q[0] | ((uint32_t)q[1] << 8) | ((uint32_t)q[2] << 16) | ((uint32_t)q[3] << 24);
				if (anim < 0x8000)
					flep_patches.own_explosion_death_anim = (int16_t)anim;
			}

			stub = JumpTarget(img, 0x44918F);
			static const uint8_t puff[11] = { 0x56, 0x8B, 0x35, 0x1C, 0xE0, 0x80, 0x00, 0x8D, 0x46, 0x40, 0xB9 };
			flep_patches.trep_cold_breath = stub && (q = img.At(stub, 16)) && q[0] == 0xE8 && q[5] == 0xE8 && q[15] == 0x60 &&
			                                BytesAt(img, 0xC48550, puff, sizeof(puff));

			NGDetectTrepMusic(img);

			stub = JumpTarget(img, 0x42F270);
			static const uint8_t hand[14] = { 0x83, 0xEC, 0x0C, 0x8D, 0x44, 0x24, 0x00, 0x6A, 0x0E, 0x50, 0xC7, 0x44, 0x24, 0x08 };
			if (stub && (q = img.At(stub, 0x22)) && memcmp(q, hand, sizeof(hand)) == 0) {
				flep_patches.trep_flare = true;
				flep_patches.trep_flare_hand[0] = (int16_t)Rd16Le(q + 0x0E);
				flep_patches.trep_flare_hand[1] = (int16_t)Rd16Le(q + 0x16);
				flep_patches.trep_flare_hand[2] = (int16_t)Rd16Le(q + 0x1E);
				flep_patches.trep_flare_sample = 344;
				if ((q = img.At(0x42FC69, 5)) && q[0] == 0x68)
					flep_patches.trep_flare_sample = (int16_t)Rd16Le(q + 1);
			}

			// 0x42F330: `cmp byte [4BF2A0h],1; jne <draw>; ret`, the draw opening
			// with GetFrames' arguments (log 988).
			static const uint8_t air_gate[9] = { 0x80, 0x3D, 0xA0, 0xF2, 0x4B, 0x00, 0x01, 0x0F, 0x85 };
			static const uint8_t air_head[12] = { 0x83, 0xEC, 0x08, 0x8D, 0x44, 0x24, 0x0C, 0x8D, 0x4C, 0x24, 0x00, 0x56 };
			flep_patches.trep_flare_air_draw = false;
			if (BytesAt(img, 0x42F330, air_gate, sizeof(air_gate)) && (q = img.At(0x42F339, 5)) && q[4] == 0xC3) {
				int32_t rel;
				memcpy(&rel, q, 4);
				const uint32_t draw = 0x42F33D + (uint32_t)rel;
				flep_patches.trep_flare_air_draw = BytesAt(img, draw, air_head, sizeof(air_head));
			}
		}
		{
			// Both stubs open with `cmp word [esi+2Ch],0`.
			static const uint8_t ocb[5] = { 0x66, 0x83, 0x7E, 0x2C, 0x00 };
			const uint32_t window = JumpTarget(img, 0x40A0CE), ready = JumpTarget(img, 0x40A16E);
			flep_patches.trep_pushable_rules = window && ready && BytesAt(img, window, ocb, sizeof(ocb)) &&
			                                   BytesAt(img, ready, ocb, sizeof(ocb));
		}
		{
			// 0x42B2F9: `push 1; push <damage>; push 0; push esi; call HitTarget`.
			const uint8_t *q = img.At(0x42B2F9, 8);
			if (q && q[0] == 0x6A && q[1] == 0x01 && q[2] == 0x6A && q[4] == 0x6A && q[5] == 0x00 && q[7] == 0xE8)
				flep_patches.explosive_damage = (int8_t)q[3];
		}
		NGDetectGlidingCamera(img);
		NGDetectSaveRopes(img);
		NGDetectStylishBars(img);
		NGDetectHKGun(img);
		NGDetectNewerPatches(img);
		NGDetectRopeDrop(img);
		NGDetectVehicleWaterDepth(img);
		NGDetectRainbowFix(img);
		NGDetectReverb(img);
		NGDetectVolumetricSetting(img);
		NGDetectFarPlane(img);

		NGFreeFlepImage(&img);
	}

	// A game with NO FLEP image at all - no patches.bin, no patches.fpd, no
	// `.flep` section in its exe (those three are loaded above; an exe FLEP
	// patched in place has been one of them since log 738) - can still run a
	// hand-patched exe: the TREP games with their `.yiff` section. Their
	// manifests were made from that exe by the feature extractor, patch by
	// patch, so reading it with EVERY detector here would apply some things
	// twice; only the few patches below, which no manifest entry stands for,
	// are looked for. (The Quest of Gold was checked patch by patch and opts in
	// to the full read with the manifest's `flep_exe_file`.)
	//
	// Gate this on there being NO image, not merely on "we found nothing".
	// When a game ships an image, that IS what runs, and an unpatched site
	// there means the feature is off however the on-disk exe looks.
	if (!have_image) {
		char *exe = NULL;
		size_t exe_size = T4PLoadFileAtRelativePath("tomb4.exe", &exe);
		if (exe && exe_size) {
			NGDetectBatPatches((const uint8_t *)exe, exe_size);
			SYSTEM_FREE(exe);
		}
		// The renderer patches too: their sites are in .text and their stubs
		// are reached through the pointers the instructions themselves hold,
		// so a mapped exe reads exactly like patches.bin.
		NG_FLEP_IMAGE exe_img;
		if (NGLoadGameExeImage(&exe_img)) {
			NGDetectBlendModes(exe_img);
			NGDetectBumpPass(exe_img);
			NGDetectSampleRate(exe_img);
			NGDetectRegeneratingPickups(exe_img);
			NGDetectVertexShader(exe_img);
			NGDetectSparkBlend(exe_img);
			NGDetectFormerlyAlwaysOn(exe_img);
			NGDetectMissingEffects(exe_img);
			NGDetectCustomizerConstants(exe_img);
			NGDetectMonkeyTurn(exe_img);
			NGDetectWibble(exe_img);
			NGDetectVolumetricSetting(exe_img);
			NGDetectFarPlane(exe_img);
			NGFreeFlepImage(&exe_img);
		}
	}

	// T4P_DEBUG_FLEP_BLEND="11=5/2;12=12/0;.." gives types their two operations,
	// T4P_DEBUG_FLEP_DOT3=0|1 switches the DOT3 bump pass (log 1322).
	if (const char *dbg = T4P_GETENV("T4P_DEBUG_FLEP_BLEND")) {
		int32_t t, s, d, n;
		while (sscanf(dbg, "%d=%d/%d%n", &t, &s, &d, &n) == 3 && t >= 0 && t < 16) {
			flep_patches.blend_stub_mask |= (uint16_t)(1 << t);
			flep_patches.blend_src[t] = (uint8_t)s;
			flep_patches.blend_dst[t] = (uint8_t)d;
			if (dbg[n] != ';')
				break;
			dbg += n + 1;
		}
	}
	if (const char *dbg = T4P_GETENV("T4P_DEBUG_FLEP_DOT3"))
		flep_patches.bump_dot3 = atoi(dbg) != 0;

	// T4P_DEBUG_FLEP_VS_RULE="type,desc1,desc2,blend1,BBGGRR,blend2,BBGGRR,op[,condition]"
	// puts a rule into the first free record (and switches the base patch on),
	// T4P_DEBUG_FLEP_STATIC_LIGHT=1 switches the static lighting patch on - to
	// see a rule type at work in a game that does not ship it.
	if (const char *dbg = T4P_GETENV("T4P_DEBUG_FLEP_VS_RULE")) {
		int32_t type, d1, d2, b1, b2, op;
		uint32_t c1, c2;
		int32_t condition = -1;
		if (sscanf(dbg, "%d,%d,%d,%d,%x,%d,%x,%d,%d", &type, &d1, &d2, &b1, &c1, &b2, &c2, &op, &condition) >= 8) {
			for (int32_t i = 0; i < 64; i++) {
				NG_FLEP_VS_RULE *rule = &flep_patches.vertex_shader_rules[i];
				if (rule->type)
					continue;
				rule->condition = (int16_t)condition;
				if (condition != -1)
					flep_patches.vertex_shader_conditions = true;
				rule->level = -1;
				rule->type = (uint8_t)type;
				rule->desc1 = (int16_t)d1;
				rule->desc2 = (int16_t)d2;
				rule->blend1 = (int8_t)b1;
				rule->blend2 = (int8_t)b2;
				rule->op = (int8_t)op;
				rule->colour1[0] = (uint8_t)(c1 >> 16); rule->colour1[1] = (uint8_t)(c1 >> 8); rule->colour1[2] = (uint8_t)c1;
				rule->colour2[0] = (uint8_t)(c2 >> 16); rule->colour2[1] = (uint8_t)(c2 >> 8); rule->colour2[2] = (uint8_t)c2;
				flep_patches.vertex_shader_base = true;
				fprintf(stderr, "T4P_DEBUG_FLEP_VS_RULE: rule %d injected\n", i + 1);
				break;
			}
		}
	}
	if (T4P_GETENV("T4P_DEBUG_FLEP_STATIC_LIGHT"))
		flep_patches.static_dynamic_lighting = true;

	// ---- Repairs of the original's errors, on in every game ----
	// Log 739 made 22 upstream "fixes" follow each game's own patches. By
	// the port's ruling an ERROR of the original engine is
	// corrected here, not reproduced: these fifteen (each is a FLEP
	// "Fix ..." patch some games carry; the detectors above still say which).
	// The six that are an author's CHOICE stay per game - ledge climb delay,
	// quick crawlspace climb, crawlspace jump, corner shimmy without ACTION, the
	// two shadows - and so does "Fix sector boundaries", which changes every
	// floor query. T4P_DEBUG_STOCK_ERRORS=1 leaves a game as its exe has it.
	flep_patches.sector_boundary_detected = flep_patches.sector_boundary_fix;
	if (!T4P_GETENV("T4P_DEBUG_STOCK_ERRORS")) {
		flep_patches.medipack_hotkey_always = true;      // Fix Medipack Hotkeys bug
		flep_patches.wade_exit_at_one_click = true;      // Fix hysteresis in one click deep water
		flep_patches.wade_step_down_back = true;         // Fix wade snap
		flep_patches.wade_step_down_side = true;
		if (!flep_patches.backstep_frames_patched) {     // Fix Lara's backstep down animation
			flep_patches.backstep_frames_patched = true;
			flep_patches.backstep_start_frame = 27;      // the patch's own parameters (ABC, Cleopatra)
			flep_patches.backstep_end_frame = 56;
		}
		flep_patches.crowbar_door_z = 140;               // Fix Lara's crowbar door positioning
		flep_patches.bridge_offset_not_x = true;         // Fix bridge bug
		flep_patches.bridge_offset_not_z = true;
		flep_patches.rope_velocity_signed = true;        // Fix rope glitch
		flep_patches.sarcophagus_own_frame = true;       // Fix Sarcophagus pickups
		flep_patches.flipmap_light_reset = true;         // Fix flipmap lighting
		flep_patches.shadow_bulb_clamp = true;           // Fix flashes
		flep_patches.inventory_mesh_alpha_shift = 24;    // Fix multi-mesh inventory item drawing
		flep_patches.debris_rotates = true;              // Rotate debris
		flep_patches.hair_wade_as_above_water = true;    // Fix hair while wading
		flep_patches.hair_floor_snap = true;             // Hair collision with floor
		flep_patches.hair_per_node_water = true;         // Accurate hair mesh collision
	}
	// T4P_DEBUG_SECTOR_BOUNDARY_FIX=0|1: the A/B for the one fix left per game.
	if (const char *dbg = T4P_GETENV("T4P_DEBUG_SECTOR_BOUNDARY_FIX"))
		flep_patches.sector_boundary_fix = atoi(dbg) != 0;

	if (T4P_GETENV("T4P_DEBUG_FLEP_PATCHES") || T4P_GETENV("T4P_DEBUG_FLEP_HUD")) {
		int32_t fpd_on = 0;
		for (int32_t i = 0; i < flep_fpd_patch_count; i++)
			fpd_on += flep_fpd_selected[i] != 0;
		if (flep_fpd_patch_count)
			fprintf(stderr, "FLEP_PATCHES: source patches.fpd, %d of %d FlexiblePatcher patches on\n",
			        fpd_on, flep_fpd_patch_count);
		fprintf(stderr,
		        "FLEP_PATCHES: hud_ammo_counter=%d flare_timer=%d (colours %u, %u at %d or less, flare %u) | grenade ammo2_type=%u ammo3_type=%u fuse=%u sas_fuse=%u no_gravity=%d no_rotation=%d contact_explode_all=%d | crossbow ammo1_type=%u | ahmet no_death_freeze=%d no_death_flames=%d | hang any_frame=%d pullup_min_gap=%d | jeep no_key=%d no_mount_track=%d no_dismount_track=%d | bat ocb_flying_start=%d ocb_violent_mood=%d\n",
		        (int32_t)flep_patches.hud_ammo_counter, (int32_t)flep_patches.hud_flare_timer,
		        (uint32_t)flep_patches.hud_ammo_color, (uint32_t)flep_patches.hud_ammo_low_color, (int32_t)flep_patches.hud_ammo_low_limit,
		        (uint32_t)flep_patches.hud_flare_color,
		        flep_patches.grenade_ammo2_type, flep_patches.grenade_ammo3_type,
		        flep_patches.grenade_fuse, flep_patches.sas_grenade_fuse, (int32_t)flep_patches.grenade_no_gravity,
		        (int32_t)flep_patches.grenade_no_rotation,
		        (int32_t)flep_patches.grenade_contact_explode_all,
		        flep_patches.crossbow_ammo1_type,
		        (int32_t)flep_patches.ahmet_no_death_freeze,
		        (int32_t)flep_patches.ahmet_no_death_flames,
		        (int32_t)flep_patches.hang_climb_any_frame,
		        flep_patches.hang_pullup_min_gap,
		        (int32_t)flep_patches.jeep_no_key,
		        (int32_t)flep_patches.jeep_no_mount_track,
		        (int32_t)flep_patches.jeep_no_dismount_track,
		        (int32_t)flep_patches.bat_ocb_flying_start,
		        (int32_t)flep_patches.bat_ocb_violent_mood);
		fprintf(stderr, "FLEP_PATCHES: sprinkler forever=%d sparks=%u rgb=%u/%u+/%u+ yvel=%d friction=%u gravity=%d | ricochet sparks=%u\n",
		        (int32_t)flep_patches.sprinkler_runs_forever, flep_patches.sprinkler_sparks,
		        flep_patches.sprinkler_spark_r, flep_patches.sprinkler_spark_g_base, flep_patches.sprinkler_spark_b_base,
		        flep_patches.sprinkler_spark_yvel, flep_patches.sprinkler_spark_friction,
		        flep_patches.sprinkler_spark_gravity, flep_patches.ricochet_sparks);
		fprintf(stderr, "FLEP_PATCHES: air max=%d start=%d refill=%d exempt_flag=%#x | flare lifetime=%d pickup=%d | grenade speed=%d | crawl pickup all_items=%d\n",
		        flep_patches.lara_air_max, flep_patches.lara_air_start, flep_patches.lara_air_refill,
		        flep_patches.lara_air_exempt_level_flag, flep_patches.flare_lifetime,
		        flep_patches.flare_pickup_amount, flep_patches.grenade_speed,
		        (int32_t)flep_patches.crawl_pickup_all_items);
		fprintf(stderr, "FLEP_PATCHES: crawl pickup anim=%d frames=",
		        flep_patches.crawl_pickup_anim);
		for (int32_t i = 0; i < flep_patches.crawl_pickup_frame_count; i++)
			fprintf(stderr, "%s+%u", i ? "," : "", flep_patches.crawl_pickup_frames[i]);
		fprintf(stderr, " freehands_keep=%d tilt=%d | pickup bounds %s xrot=%d..%d zrot=%d..%d | stack pickup radius=%d\n",
		        (int32_t)flep_patches.freehands_keep_in_crawl, (int32_t)flep_patches.crawl_pickup_tilt,
		        flep_patches.pickup_bounds_patched ? "PATCHED" : "stock",
		        flep_patches.pickup_bounds[6], flep_patches.pickup_bounds[7],
		        flep_patches.pickup_bounds[10], flep_patches.pickup_bounds[11],
		        flep_patches.stack_pickup_radius);
		fprintf(stderr, "FLEP_PATCHES: torch every frame held=%d floor=%d | footsteps table=%s all_materials=%d | dive frames=%d | no breath=%d | flare flicker age=%d | camera never cached=%d | crawl jump anim=%d state=%d pit=%d near=%d | waterfall mist trigger=%d\n",
		        (int32_t)flep_patches.torch_flame_every_frame_held, (int32_t)flep_patches.torch_flame_every_frame_floor,
		        flep_patches.footstep_table_patched ? "PATCHED" : "stock", (int32_t)flep_patches.footstep_sound_all_materials,
		        flep_patches.dive_jump_frames, (int32_t)flep_patches.no_surfacing_breath, flep_patches.flare_flicker_age,
		        (int32_t)flep_patches.camera_never_cached, flep_patches.crawl_jump_anim, flep_patches.crawl_jump_state,
		        flep_patches.crawl_jump_min_pit, flep_patches.crawl_jump_min_near,
		        (int32_t)flep_patches.waterfall_mist_needs_trigger);
		fprintf(stderr, "FLEP_PATCHES: crouch roll anim=%d probe=%d..%d step %d range %d | ricochet sfx=%d | inv medi bar=%d | hotkeys need control=%d | stats hits=%d kills='%s'\n",
		        flep_patches.crouch_roll_anim, flep_patches.crouch_roll_probe_start,
		        flep_patches.crouch_roll_probe_limit, flep_patches.crouch_roll_probe_step,
		        flep_patches.crouch_roll_probe_range, flep_patches.ricochet_spark_sfx,
		        (int32_t)flep_patches.inv_medipack_health_bar, (int32_t)flep_patches.weapon_hotkeys_need_control,
		        (int32_t)flep_patches.stats_ammo_hits, flep_patches.stats_kills_label);
		fprintf(stderr, "FLEP_PATCHES: blend modes: room faces up to type %d, mesh faces up to %d, blended pass +%#x, no volumetric fog %#x |",
		        flep_patches.blend_room_max_type, flep_patches.blend_mesh_max_type,
		        flep_patches.blend_pass2_mask, flep_patches.blend_nofog_mask);
		for (int32_t t = 0; t < 16; t++) {
			if (flep_patches.blend_stub_mask & (1 << t))
				fprintf(stderr, " %d=%d/%d", t, flep_patches.blend_src[t], flep_patches.blend_dst[t]);
		}
		fprintf(stderr, "%s | bump pass %s | sample rate %d%s\n", flep_patches.blend_stub_mask ? " (type=SRCBLEND/DESTBLEND)" : " stock",
		        flep_patches.bump_dot3 ? "DOT3" : "stock", flep_patches.sample_rate ? flep_patches.sample_rate : 22050,
		        flep_patches.regenerating_uzi_ammo ? " | regenerating Uzi ammo" : "");
		fprintf(stderr, "FLEP_PATCHES: sparks: TransType is the draw type=%d | TransType of black smoke=%d explosion smoke=%d its end=%d (stock 3)\n",
		        (int32_t)flep_patches.spark_transtype_is_drawtype, flep_patches.smoke_black_transtype,
		        flep_patches.explosion_smoke_transtype, flep_patches.explosion_smoke_end_transtype);
		fprintf(stderr, "FLEP_PATCHES: repairs on in every game since 2026-11-17 (the next two lines show them in force): %s | sector boundaries stay per game: this game's image %d, in force %d\n",
		        T4P_GETENV("T4P_DEBUG_STOCK_ERRORS") ? "OFF (T4P_DEBUG_STOCK_ERRORS)" : "on",
		        (int32_t)flep_patches.sector_boundary_detected, (int32_t)flep_patches.sector_boundary_fix);
		fprintf(stderr, "FLEP_PATCHES: per-game since 739: medipack hotkey always=%d | wade exit at 256=%d | crowbar door z=%d | inventory alpha shift=%d | bridge NOT x=%d z=%d | corner shimmy no action=%d | shadow bulb clamp=%d | flipmap light reset=%d | rope signed=%d | debris rotates=%d\n",
		        (int32_t)flep_patches.medipack_hotkey_always, (int32_t)flep_patches.wade_exit_at_one_click,
		        flep_patches.crowbar_door_z, flep_patches.inventory_mesh_alpha_shift,
		        (int32_t)flep_patches.bridge_offset_not_x, (int32_t)flep_patches.bridge_offset_not_z,
		        (int32_t)flep_patches.corner_shimmy_no_action, (int32_t)flep_patches.shadow_bulb_clamp,
		        (int32_t)flep_patches.flipmap_light_reset, (int32_t)flep_patches.rope_velocity_signed,
		        (int32_t)flep_patches.debris_rotates);
		fprintf(stderr, "FLEP_PATCHES: per-game since 739: hair wade=%d floor snap=%d per node=%d | wade step down back=%d side=%d | backstep frames=%d (%u..%u) | sarcophagus own frame=%d | sector boundaries=%d | shadow smooth=%d circle=%d (divisor %u inner %08X outer %08X)\n",
		        (int32_t)flep_patches.hair_wade_as_above_water, (int32_t)flep_patches.hair_floor_snap,
		        (int32_t)flep_patches.hair_per_node_water, (int32_t)flep_patches.wade_step_down_back,
		        (int32_t)flep_patches.wade_step_down_side, (int32_t)flep_patches.backstep_frames_patched,
		        flep_patches.backstep_start_frame, flep_patches.backstep_end_frame,
		        (int32_t)flep_patches.sarcophagus_own_frame, (int32_t)flep_patches.sector_boundary_fix,
		        (int32_t)flep_patches.shadow_smooth, (int32_t)flep_patches.shadow_circle,
		        flep_patches.shadow_circle_divisor, flep_patches.shadow_circle_inner, flep_patches.shadow_circle_outer);
		fprintf(stderr, "FLEP_PATCHES: smooth shadow (815, 964): routine read=%d sprite=%d elevation=%d darkness=%d size magic=%08X>>%d joint=%d value in %s dying base=%d drawtype=%d double-sided=%d rgb=%06X\n",
		        (int32_t)flep_patches.shadow_smooth_read, flep_patches.shadow_smooth_sprite,
		        flep_patches.shadow_smooth_elevation, flep_patches.shadow_smooth_darkness,
		        flep_patches.shadow_smooth_size_magic, flep_patches.shadow_smooth_size_shift,
		        flep_patches.shadow_smooth_joint, flep_patches.shadow_smooth_value_in_rgb ? "rgb" : "alpha",
		        flep_patches.shadow_smooth_dying_base, flep_patches.shadow_smooth_drawtype,
		        flep_patches.shadow_smooth_double_sided, flep_patches.shadow_smooth_rgb);
		fprintf(stderr, "FLEP_PATCHES: far values (965): far world %.0f window zfar %d\n",
		        (double)flep_patches.far_world, flep_patches.window_zfar);
		fprintf(stderr, "FLEP_PATCHES: near plane push (967): %d\n", flep_patches.window_znear);
		fprintf(stderr, "FLEP_PATCHES: since 741: shotgun no divider=%d | shotgun flash=%d (y %d z %d) | game over string=%d | no shot thump shotgun=%d right=%d left=%d | spikes impale any height=%d | medipack small %d/%d large %d/%d (inventory/hotkey) | bubbles=%d | global kills=%d | cog release anim=%d | crouch any weapon=%d\n",
		        (int32_t)flep_patches.inv_shotgun_no_divider, (int32_t)flep_patches.shotgun_gunflash,
		        flep_patches.shotgun_gunflash_y, flep_patches.shotgun_gunflash_z, flep_patches.game_over_string,
		        (int32_t)flep_patches.no_shot_thump_shotgun, (int32_t)flep_patches.no_shot_thump_right,
		        (int32_t)flep_patches.no_shot_thump_left, (int32_t)flep_patches.spikes_impale_any_height,
		        flep_patches.medi_small_inv_heal, flep_patches.medi_small_hotkey_heal,
		        flep_patches.medi_large_inv_heal, flep_patches.medi_large_hotkey_heal, flep_patches.max_bubbles,
		        (int32_t)flep_patches.stats_kills_global, (int32_t)flep_patches.cog_release_anim,
		        (int32_t)flep_patches.crouch_with_any_weapon);
		fprintf(stderr, "FLEP_PATCHES: since 742: no poison wobble=%d | sound radius fix=%d | run jump no delay=%d | no land animate=%d | hang2 camera fix=%d | surf baddie push=%d push no room update item=%d static=%d | plinth cap=%d | no ladder upjump=%d | ahmet no heavy=%d | effect flags cleared=%d | slot lighting off point=%d spot=%d, soft spots=%d | no crowbar no door=%d switch=%d | force filtering=%d | safe flare throw=%d\n",
		        (int32_t)flep_patches.no_poison_wobble, (int32_t)flep_patches.sound_radius_fix,
		        (int32_t)flep_patches.run_jump_no_delay, (int32_t)flep_patches.forwardjump_no_land_animate,
		        (int32_t)flep_patches.hang2_camera_fix, (int32_t)flep_patches.surf_baddie_push,
		        (int32_t)flep_patches.push_no_room_update_item, (int32_t)flep_patches.push_no_room_update_static,
		        flep_patches.plinth_reach_cap, (int32_t)flep_patches.no_ladder_upjump,
		        (int32_t)flep_patches.ahmet_no_heavy_trigger, (int32_t)flep_patches.effect_flags_cleared,
		        (int32_t)flep_patches.no_slot_point_ambient, (int32_t)flep_patches.no_slot_spot_attenuation, (int32_t)flep_patches.spot_inner_angle,
		        (int32_t)flep_patches.no_crowbar_sayno_door, (int32_t)flep_patches.no_crowbar_sayno_switch,
		        flep_patches.force_filtering, (int32_t)flep_patches.safe_flare_throw);
		fprintf(stderr, "FLEP_PATCHES: since 743: sentry ignores item=%d | mummy no stop walk=%d run=%d | baddy pickups any level=%d no small medi=%d own anims=%d | skip null static bounds=%d | AI object no x angle=%d | von croy angkor=%d untargetable=%d no head=%d never hurt=%d | ceiling trapdoor min y=%d | trapdoor no camera floor=%d ceiling=%d | keep dead enemies=%d\n",
		        (int32_t)flep_patches.sentry_ignores_puzzle_item, (int32_t)flep_patches.mummy_no_stop_walk,
		        (int32_t)flep_patches.mummy_no_stop_run, (int32_t)flep_patches.baddy_pickups_any_level,
		        (int32_t)flep_patches.baddy_ignores_small_medipack, (int32_t)flep_patches.baddy_own_animations,
		        (int32_t)flep_patches.skip_null_static_bounds, (int32_t)flep_patches.ai_object_no_x_angle,
		        (int32_t)flep_patches.voncroy_angkor_all_levels, (int32_t)flep_patches.voncroy_untargetable,
		        (int32_t)flep_patches.voncroy_no_explodable_head, (int32_t)flep_patches.voncroy_never_hurt,
		        flep_patches.ceiling_trapdoor_min_y, (int32_t)flep_patches.floor_trapdoor_no_camera,
		        (int32_t)flep_patches.ceiling_trapdoor_no_camera, (int32_t)flep_patches.keep_dead_enemies);
		fprintf(stderr, "FLEP_PATCHES: since 792: creature die no clear-body=%d\n",
		        (int32_t)flep_patches.creature_die_no_clearbody);
		fprintf(stderr, "FLEP_PATCHES: since 793: TREP ladder to crawlspace anim=%d min=%d | to monkey swing anim=%d\n",
		        (int32_t)flep_patches.trep_ladder_crawl_anim, (int32_t)flep_patches.trep_ladder_crawl_min,
		        (int32_t)flep_patches.trep_ladder_monkey_anim);
		fprintf(stderr, "FLEP_PATCHES: since 793: explosive damage=%d\n", flep_patches.explosive_damage);
		fprintf(stderr, "FLEP_PATCHES: since 794: TREP pushable rules=%d\n", (int32_t)flep_patches.trep_pushable_rules);
		fprintf(stderr, "FLEP_PATCHES: since 795: own explosion kills Lara=%d | since 988: its death animation=%d\n",
		        (int32_t)flep_patches.own_explosion_kills_lara, (int32_t)flep_patches.own_explosion_death_anim);
		fprintf(stderr, "FLEP_PATCHES: since 820: mirror hair nodes=%d | bolt flame trail=%d (step %d to %d, light %d rgb %d,%d,%d) | enemy flags scorpion %#x hammerhead %#x crocodile %#x harpy %#x (-1 = stock) | slider back %08X/%08X\n",
		        flep_patches.mirror_hair_nodes, (int32_t)flep_patches.bolt_flame_trail, flep_patches.bolt_flame_step,
		        flep_patches.bolt_flame_limit, flep_patches.bolt_light_falloff, flep_patches.bolt_light_r, flep_patches.bolt_light_g,
		        flep_patches.bolt_light_b, flep_patches.enemy_flag_bits[0], flep_patches.enemy_flag_bits[1],
		        flep_patches.enemy_flag_bits[2], flep_patches.enemy_flag_bits[3], flep_patches.slider_colour_back_music,
		        flep_patches.slider_colour_back_sfx);
		fprintf(stderr, "FLEP_PATCHES: since 837: TREP music engine=%d\n", (int32_t)flep_patches.trep_music);
		fprintf(stderr, "FLEP_PATCHES: since 795: TREP extra gun shell=%d | cold breath=%d | flare=%d hand=%d,%d,%d sample=%d\n",
		        (int32_t)flep_patches.trep_extra_gun_shell, (int32_t)flep_patches.trep_cold_breath, (int32_t)flep_patches.trep_flare,
		        (int32_t)flep_patches.trep_flare_hand[0], (int32_t)flep_patches.trep_flare_hand[1],
		        (int32_t)flep_patches.trep_flare_hand[2], (int32_t)flep_patches.trep_flare_sample);
		fprintf(stderr, "FLEP_PATCHES: since 988: TREP thrown flare drawn lit=%d\n", (int32_t)flep_patches.trep_flare_air_draw);
		fprintf(stderr, "FLEP_PATCHES: since 744: title menu patched=%d left=%d/640 bottom=%d/480 | title line colour %u '%s'\n",
		        (int32_t)flep_patches.title_menu_patched, flep_patches.title_menu_left, flep_patches.title_menu_bottom,
		        flep_patches.title_copyright_colour, flep_patches.title_copyright);
		fprintf(stderr, "FLEP_PATCHES: constants (745): gun smoke %u/%u/%u | blood size %u intensity %u | ricochet size %u | dust amount %u life %u max size %u | flyby bars %u/%u | mist core %u,%u,%u main %u,%u,%u size %u amount %u | flash light pistols %u revolver %u shotgun %u | flame light %u | sliders %08X/%08X\n",
		        flep_patches.gun_smoke_right, flep_patches.gun_smoke_revolver, flep_patches.gun_smoke_left,
		        flep_patches.blood_size, flep_patches.blood_intensity, flep_patches.ricochet_sprite_size,
		        flep_patches.uw_dust_amount, flep_patches.uw_dust_life, flep_patches.uw_dust_max_size,
		        flep_patches.flyby_bars_height[0], flep_patches.flyby_bars_height[1],
		        flep_patches.mist_colour_core[0], flep_patches.mist_colour_core[1], flep_patches.mist_colour_core[2],
		        flep_patches.mist_colour_main[0], flep_patches.mist_colour_main[1], flep_patches.mist_colour_main[2],
		        flep_patches.mist_size, flep_patches.mist_amount, flep_patches.pistols_flash_light,
		        flep_patches.revolver_flash_light, flep_patches.shotgun_flash_light, flep_patches.flame_emitter_light,
		        flep_patches.slider_colour_music, flep_patches.slider_colour_sfx);
		fprintf(stderr, "FLEP_PATCHES: constants (745): lara hit sfx %u | jeep tracks %u/%u secret %u | shockwave shift %u | no air drain %u | inventory spin %u/%u | fall damage shift %u | conductor mask %#x | fog table %s | bite0 %d,%d,%d,%d | sas grenade %d,%d,%d,%d\n",
		        flep_patches.lara_hit_sfx, flep_patches.inside_jeep_track, flep_patches.outside_jeep_track,
		        flep_patches.secret_track, flep_patches.shockwave_damage_shift, flep_patches.no_air_drain,
		        flep_patches.inv_item_spin, flep_patches.inv_ammo_spin, flep_patches.fall_damage_shift,
		        flep_patches.conductor_mask, flep_patches.fog_table_patched ? "PATCHED" : "stock",
		        flep_patches.enemy_bite0[0], flep_patches.enemy_bite0[1], flep_patches.enemy_bite0[2], flep_patches.enemy_bite0[3],
		        flep_patches.sas_grenade_bite[0], flep_patches.sas_grenade_bite[1], flep_patches.sas_grenade_bite[2], flep_patches.sas_grenade_bite[3]);
		fprintf(stderr, "FLEP_PATCHES: since 784: flare light no random=%d start red add=%d red base=%u dim mask=%#x end base=%u | bike explosion kills item 0=%d | compass xor=%d (%#x) cheat off=%d | credits flyby=%d | LOOK fade off=%d | holster fix=%d\n",
		        (int32_t)flep_patches.flare_light_no_random, flep_patches.flare_start_r_add, flep_patches.flare_r_base,
		        flep_patches.flare_dim_r_mask, flep_patches.flare_end_r_base, (int32_t)flep_patches.bike_explode_kills_item0,
		        (int32_t)flep_patches.compass_needle_xor_on, flep_patches.compass_needle_xor,
		        (int32_t)flep_patches.compass_cheat_off, (int32_t)flep_patches.credits_title_flyby,
		        (int32_t)flep_patches.look_fade_off, (int32_t)flep_patches.holster_fix);
		fprintf(stderr, "FLEP_PATCHES: since 784: arcs green %u size %u life %u/%u variation %u | explosion spark size %u | mist life %u | waterfall scroll %d | texture step %u | fog bulbs to %.0f | slider idle %08X | drip specular %08X | line spark specular %08X | light scale %.3f | lamp range rooms %.0f objects %.0f | ricochets hit %u effect %u los %u\n",
		        flep_patches.flame3_green_base, flep_patches.flame3_joint_size, flep_patches.flame3_joint_life_a,
		        flep_patches.flame3_joint_life_b, flep_patches.flame3_joint_var_b, flep_patches.explosion_spark_size,
		        flep_patches.mist_life, (int32_t)flep_patches.waterfall_scroll, flep_patches.anim_texture_step,
		        (double)sqrtf(flep_patches.fog_bulb_max_distance_sq), flep_patches.slider_colour_idle,
		        flep_patches.drip_specular, flep_patches.spark_line_specular, (double)flep_patches.object_light_scale,
		        (double)flep_patches.torch_range_rooms, (double)flep_patches.torch_range_objects,
		        flep_patches.ricochet_sparks_hit, flep_patches.ricochet_sparks_effect, flep_patches.ricochet_sparks_los);
		if (flep_patches.weapon_table_patched) {
			static const char *names[9] = { "", "pistols", "revolver", "uzi", "shotgun", "grenade", "crossbow", "", "torch" };
			fprintf(stderr, "FLEP_PATCHES: since 784: weapon table PATCHED:");
			for (int32_t w = 1; w < 9; w++) {
				const uint8_t *g = flep_patches.weapon_table + w * FLEP_WEAPON_RECORD;
				const uint8_t *s = stock_weapon_table + w * FLEP_WEAPON_RECORD;
				if (memcmp(g, s, FLEP_WEAPON_RECORD) != 0)
					fprintf(stderr, " %s damage %d (%d) recoil %d (%d) distance %d (%d)%s", names[w], (int8_t)g[32], (int8_t)s[32],
					        (int8_t)g[33], (int8_t)s[33], g[30] | (g[31] << 8), s[30] | (s[31] << 8),
					        memcmp(g, s, 30) != 0 || memcmp(g + 34, s + 34, 4) != 0 ? " +other fields" : "");
			}
			fprintf(stderr, "\n");
		} else {
			fprintf(stderr, "FLEP_PATCHES: since 784: weapon table stock\n");
		}
		fprintf(stderr, "FLEP_PATCHES: since 785: damage burn %d joby %d spark %d teeth %d (min speed %d, ocb16 silent %d) poison %d | empty weapon holsters=%d | die once=%d | collided skips standing pushables=%d, takes undrawn objects=%d\n",
		        flep_patches.lara_burn_damage, flep_patches.joby_spike_damage, flep_patches.damage_spark_damage,
		        flep_patches.teeth_spike_damage, flep_patches.teeth_spike_min_speed, (int32_t)flep_patches.teeth_spike_ocb16_silent,
		        flep_patches.creature_poison_damage, (int32_t)flep_patches.empty_weapon_holsters,
		        (int32_t)flep_patches.creature_die_once, (int32_t)flep_patches.collided_skip_standing_pushables,
		        (int32_t)flep_patches.collided_without_draw_routine);
		fprintf(stderr, "FLEP_PATCHES: since 785: shot shatter from static %d sfx %d | shot dead explode slots %d,%d,%d,%d sfx %d | fires %d | pickups uzi %d revolver %d grenade gun %d ammo2 %d ammo3 %d\n",
		        flep_patches.shot_shatter_alt_first, flep_patches.shot_shatter_alt_sfx, flep_patches.shot_dead_explode_slots[0],
		        flep_patches.shot_dead_explode_slots[1], flep_patches.shot_dead_explode_slots[2], flep_patches.shot_dead_explode_slots[3],
		        flep_patches.shot_dead_explode_sfx, flep_patches.max_fires, flep_patches.pickup_uzi_ammo,
		        flep_patches.pickup_revolver_ammo, flep_patches.pickup_grenade_gun, flep_patches.pickup_grenade_ammo2,
		        flep_patches.pickup_grenade_ammo3);
		fprintf(stderr, "FLEP_PATCHES: since 785: flare green base %d dim %d end %d mid=red term %d start reordered %d | caption above bars=%d\n",
		        flep_patches.flare_g_base, flep_patches.flare_dim_g_base, flep_patches.flare_end_g_base,
		        (int32_t)flep_patches.flare_mid_green_is_red_term, (int32_t)flep_patches.flare_start_reordered,
		        (int32_t)flep_patches.legend_above_bars);
		fprintf(stderr, "FLEP_PATCHES: since 785: sprint counter starts at %d | title extra entry: level %d, STRINGS2 string %d\n",
		        flep_patches.dash_timer_start, flep_patches.title_extra_level, flep_patches.title_extra_string);
		fprintf(stderr, "FLEP_PATCHES: since 785: backdrop live scene=%d tint BGR %d,%d,%d step %d,%d,%d | fog bulbs no distance test=%d\n",
		        (int32_t)flep_patches.mono_live_scene, flep_patches.mono_tint_target[0], flep_patches.mono_tint_target[1],
		        flep_patches.mono_tint_target[2], flep_patches.mono_tint_step[0], flep_patches.mono_tint_step[1],
		        flep_patches.mono_tint_step[2], (int32_t)flep_patches.fog_bulb_no_distance_test);
		fprintf(stderr, "FLEP_PATCHES: since 785: credits rows=%d track=%d first name '%s'\n", flep_patches.credits_rows, flep_patches.credits_track,
		        flep_patches.credits_rows > 1 ? flep_patches.credits_text[1] : "");
		fprintf(stderr, "FLEP_PATCHES: since 746: monkey bar 180 turn with ROLL: stop anim=%d move anim=%d\n",
		        flep_patches.monkey_turn_stop_anim, flep_patches.monkey_turn_move_anim);
		fprintf(stderr, "FLEP_PATCHES: since 747: ripple from above: water rooms=%d portal test=%d | objects=%u (1 underwater waves, 2 wibble objects)\n",
		        (int32_t)flep_patches.wibble_water_rooms, (int32_t)flep_patches.wibble_room_portal_test,
		        flep_patches.wibble_water_objects);
		fprintf(stderr, "FLEP_PATCHES: since 748: quake camera=%d\n", (int32_t)flep_patches.quake_camera);
		fprintf(stderr, "FLEP_PATCHES: since 1311: FLEP number=%u, electric Lara=%d, headlight records=%d\n",
		        (uint32_t)flep_patches.flep_number, (int32_t)flep_patches.electric_lara, (int32_t)flep_patches.headlight_records);
		fprintf(stderr, "FLEP_PATCHES: since 1120: TR2Main widescreen=%d (height * 320 / %d)\n",
		        (int32_t)flep_patches.tr2main_widescreen, flep_patches.tr2main_widescreen_divisor);
		fprintf(stderr, "FLEP_PATCHES: since 749: ladder to crawlspace=%d\n", (int32_t)flep_patches.ladder_to_crawlspace);
		fprintf(stderr, "FLEP_PATCHES: since 750: gliding camera=%d\n", (int32_t)flep_patches.gliding_camera);
		fprintf(stderr, "FLEP_PATCHES: since 751: save all ropes=%d\n", (int32_t)flep_patches.save_all_ropes);
		fprintf(stderr, "FLEP_PATCHES: since 752: bar colours health %08x/%08x sprint %08x/%08x air %08x/%08x loading %08x/%08x | poison add %08x | stock frame %08x\n",
		        flep_patches.bar_colour_health[0], flep_patches.bar_colour_health[1], flep_patches.bar_colour_dash[0], flep_patches.bar_colour_dash[1],
		        flep_patches.bar_colour_air[0], flep_patches.bar_colour_air[1], flep_patches.bar_colour_load[0], flep_patches.bar_colour_load[1],
		        flep_patches.bar_poison_add, flep_patches.bar_frame_colour);
		fprintf(stderr, "FLEP_PATCHES: since 755: rainbow fix (32-bit room lighting)=%d\n", (int32_t)flep_patches.rainbow_fix);
		fprintf(stderr, "FLEP_PATCHES: since 756: reverb=%d table", (int32_t)flep_patches.reverb);
		for (int32_t i = 0; i < 47 && flep_patches.reverb; i++)
			fprintf(stderr, " %d", (int32_t)flep_patches.reverb_table[i]);
		fprintf(stderr, "\n");
		fprintf(stderr, "FLEP_PATCHES: since 754: rope drop=%d\n", (int32_t)flep_patches.rope_drop);
		fprintf(stderr, "FLEP_PATCHES: since 788: vehicle water depth limit=%d (bike %d, jeep %d)\n",
		        (int32_t)flep_patches.vehicle_water_depth, flep_patches.bike_water_depth, flep_patches.jeep_water_depth);
		fprintf(stderr, "FLEP_PATCHES: since 753: HK gun=%d (choose-mode string %u)\n",
		        (int32_t)flep_patches.hk_gun, flep_patches.hk_choose_mode_string);
		fprintf(stderr, "FLEP_PATCHES: since 752: stylish bars=%d border %.1f px type %u tints %08x %08x %08x %08x | background type %u tints %08x %08x %08x %08x | fill type %u\n",
		        (int32_t)flep_patches.stylish_bars, (double)flep_patches.bar_border_size, flep_patches.bar_border_type,
		        flep_patches.bar_border_tint[0], flep_patches.bar_border_tint[1], flep_patches.bar_border_tint[2], flep_patches.bar_border_tint[3],
		        flep_patches.bar_background_type,
		        flep_patches.bar_background_tint[0], flep_patches.bar_background_tint[1], flep_patches.bar_background_tint[2], flep_patches.bar_background_tint[3],
		        flep_patches.bar_active_type);
		fprintf(stderr, "FLEP_PATCHES: since 913: trapdoor fixed camera changed: floor=%d height %d | ceiling=%d height %d\n",
		        (int32_t)flep_patches.floor_trapdoor_camera_fix, flep_patches.floor_trapdoor_camera_height,
		        (int32_t)flep_patches.ceiling_trapdoor_camera_fix, flep_patches.ceiling_trapdoor_camera_height);
		fprintf(stderr, "FLEP_PATCHES: since 914: particles bounce off Lara (flags 0x800 / 0x1000)=%d shifts x %u z %u maxyvel %u gravity %u | image=%d extended emitters=%d\n",
		        (int32_t)flep_patches.spark_lara_bounce, flep_patches.spark_bounce_shift[0], flep_patches.spark_bounce_shift[1],
		        flep_patches.spark_bounce_shift[2], flep_patches.spark_bounce_shift[3], (int32_t)flep_patches.image_loaded,
		        (int32_t)flep_patches.extended_emitters);
		fprintf(stderr, "FLEP_PATCHES: since 1025: emitter OCB 15 blocks: white=%d (life %u blend %u flags 0x%X sprite %u mask 0x%X) black=%d (mask 0x%X) | black blend store dead=%d\n",
		        (int32_t)flep_patches.emitter_ocb15[0].present, flep_patches.emitter_ocb15[0].life, flep_patches.emitter_ocb15[0].blend,
		        flep_patches.emitter_ocb15[0].flags, flep_patches.emitter_ocb15[0].sprite, flep_patches.emitter_ocb15[0].mask,
		        (int32_t)flep_patches.emitter_ocb15[1].present, flep_patches.emitter_ocb15[1].mask,
		        (int32_t)flep_patches.emitter_black_blend_dead);
		fprintf(stderr, "FLEP_PATCHES: since 915: combined puzzle item is added, not set to 1 (stock inventory), routines mask=0x%02X\n",
		        (uint32_t)flep_patches.puzzle_combine_adds);
		fprintf(stderr, "FLEP_PATCHES: since 1323: flare arm reset=%d | timed camera kept=%d | doors keep creatures' targets=%d | dark fire smoke=%d | HK sight shake << %d | dead hydra goes=%d | turn switch's place saved=%d\n",
		        (int32_t)flep_patches.flare_arm_reset, (int32_t)flep_patches.camera_time_kept, (int32_t)flep_patches.doors_keep_targets,
		        (int32_t)flep_patches.fire_smoke_dark, (int32_t)flep_patches.hk_sight_shake_shift, (int32_t)flep_patches.dead_hydra_goes,
		        (int32_t)flep_patches.turn_switch_saves_position);
		fprintf(stderr, "FLEP_PATCHES: since 916: OCB 0 two-block platform rises under Lara=%u (1 = as FLEP writes it, 2 = corrected sites)\n",
		        (uint32_t)flep_patches.twoblock_ocb0_inverse);
		fprintf(stderr, "FLEP_PATCHES: since 919: falling squishy block: 16-bit wait=%u (%d frames, FLEP's default 32060 read as 60=%u), no shaking while it waits=%u\n",
		        (uint32_t)flep_patches.squishy2_timer_patched, (int32_t)flep_patches.squishy2_wait_frames,
		        (uint32_t)flep_patches.squishy2_wait_is_flep_default, (uint32_t)flep_patches.squishy2_no_tremble);
		fprintf(stderr, "FLEP_PATCHES: since 920: small scorpion's sting: patched=%u, poisons above level %u, strength %u\n",
		        (uint32_t)flep_patches.small_scorpion_poison_patched, (uint32_t)flep_patches.small_scorpion_poison_above_level,
		        (uint32_t)flep_patches.small_scorpion_poison_strength);
		fprintf(stderr, "FLEP_PATCHES: since 921: title logo fade in: patched=%u, waits %u frames, fades over %u frames\n",
		        (uint32_t)flep_patches.title_logo_fade_patched, (uint32_t)flep_patches.title_logo_wait_frames,
		        (uint32_t)flep_patches.title_logo_fade_frames);
		fprintf(stderr, "FLEP_PATCHES: vertex shader base=%d, dynamic light on statics=%d\n",
		        (int32_t)flep_patches.vertex_shader_base, (int32_t)flep_patches.static_dynamic_lighting);
		for (int32_t i = 0; i < 64; i++) {
			const NG_FLEP_VS_RULE *rule = &flep_patches.vertex_shader_rules[i];
			if (rule->type)
				fprintf(stderr, "FLEP_PATCHES:   rule %d: type %d desc %d / %d level %d condition %d | blend %d %02x%02x%02x, blend %d %02x%02x%02x, op %d\n",
				        i + 1, rule->type, rule->desc1, rule->desc2, rule->level, rule->condition,
				        rule->blend1, rule->colour1[0], rule->colour1[1], rule->colour1[2],
				        rule->blend2, rule->colour2[0], rule->colour2[1], rule->colour2[2], rule->op);
		}
		if (flep_patches.hold_states_patched) {
			fprintf(stderr, "FLEP_PATCHES: flare HoldStates PATCHED:");
			for (int32_t i = 0; i < 24; i++) {
				fprintf(stderr, " %d", flep_patches.hold_states[i]);
				if (flep_patches.hold_states[i] < 0)
					break;
			}
			fprintf(stderr, "\n");
		}
		if (flep_patches.font_colors_patched) {
			fprintf(stderr, "FLEP_PATCHES: VetColoriFont PATCHED:");
			for (int32_t i = 0; i < 10; i++) {
				fprintf(stderr, " shade%d=%06X/%06X", i,
				        flep_patches.font_colors[i * 2], flep_patches.font_colors[i * 2 + 1]);
			}
			fprintf(stderr, "\n");
		} else {
			fprintf(stderr, "FLEP_PATCHES: VetColoriFont stock\n");
		}
		fflush(stderr);
	}

	return &flep_patches;
}

static bool flep_printing_objects;

void NGFlepSetPrintingObjects(bool on) {
	flep_printing_objects = on;
}

bool NGFlepUnderwaterTint() {
	return camera.underwater && !NGFlepExePatches()->vertex_shader_base;
}

bool NGFlepObjectWibble() {
	if (camera.underwater)
		return true;

	switch (NGFlepExePatches()->wibble_water_objects) {
	case 1:
		// The stub reads the item the lighting was set up for (exe 0x5B7378).
		return current_item && current_item->room_number >= 0 && current_item->room_number < number_rooms &&
			(room[current_item->room_number].flags & ROOM_UNDERWATER);
	case 2:
		return flep_printing_objects && current_room >= 0 && current_room < number_rooms &&
			(room[current_room].flags & ROOM_UNDERWATER);
	}
	return false;
}

// ---- FLEP "Quake camera" (log 748) ----
// camera_bounce_strength / _item_number / _status of the patch's source; the
// values a level starts with are its own (-66, no item, off).
static int32_t flep_bounce_strength = -66;
static int16_t flep_bounce_item = -1;
static int32_t flep_bounce_status;
// patch_secret_counter_status (log 1108): the switch of FLEP's "Level secrets
// counter" patch - on in no installed game, so nothing reads it here; kept for
// the plugin's saved data (trng_flep_savedata.h). 0 until the title loads.
static int32_t flep_secret_counter_status;

void NGFlepQuakeReset() {
	flep_bounce_strength = -66;
	flep_bounce_item = -1;
	flep_bounce_status = 0;
	// cbInitLoadNewLevel: `if (!gfCurrentLevel) patch_secret_counter_status = 1;`
	if (gfCurrentLevel == 0)
		flep_secret_counter_status = 1;

	// T4P_DEBUG_FLEP_QUAKE=<strength>: every level starts with a running
	// earthquake of that strength (as flipeffects 2 and 4 would start it), and
	// the camera's bounce is printed once a second.
	if (const char *dbg = T4P_GETENV("T4P_DEBUG_FLEP_QUAKE")) {
		flep_bounce_strength = -atoi(dbg);
		flep_bounce_status = 1;
	}
}

void NGFlepQuakeGetState(int32_t *strength, int16_t *item_number, int32_t *status) {
	*strength = flep_bounce_strength;
	*item_number = flep_bounce_item;
	*status = flep_bounce_status;
}

void NGFlepQuakeSetState(int32_t strength, int16_t item_number, int32_t status) {
	flep_bounce_strength = strength;
	flep_bounce_item = item_number;
	flep_bounce_status = status;
}

int32_t NGFlepSecretCounterStatus() {
	return flep_secret_counter_status;
}

void NGFlepSetSecretCounterStatus(int32_t status) {
	flep_secret_counter_status = status;
}

bool NGFlepQuakeFlipEffect(int32_t flip_number, int32_t timer) {
	switch (flip_number) {
	case 1:   // set_patch_secret_counter_status(Timer) (log 1108)
		flep_secret_counter_status = (int32_t)(uint16_t)timer;
		return true;
	case 2:
		flep_bounce_strength = -(int32_t)(uint16_t)timer;
		return true;
	case 3:
		flep_bounce_strength = -(int32_t)(uint16_t)ng_current_value;
		return true;
	case 4:
		flep_bounce_status = 1;
		flep_bounce_item = -1;
		return true;
	case 5:
		flep_bounce_status = 1;
		flep_bounce_item = (int16_t)ng_selected_item_index;
		return true;
	case 6:
		flep_bounce_status = 0;
		return true;
	}
	return false;
}

void NGFlepSetBounce() {
	// T4P_DEBUG_FLEP_SAVEDATA_FORCE="<gc>:<strength>" (log 1108): once per run, at that
	// GlobalCounter of a level, flipeffects 2 (strength) and 4 (start) - for the save /
	// load / hub tests of FLEP's chunk 0x8046. With T4P_DEBUG_FLEP_SAVEDATA the running
	// quake is printed once a second below.
	if (const char *dbg = T4P_GETENV("T4P_DEBUG_FLEP_SAVEDATA_FORCE")) {
		static bool forced = false;
		int32_t gc = 0, strength = 0;
		if (!forced && sscanf(dbg, "%d:%d", &gc, &strength) == 2 && (int32_t)GlobalCounter >= gc) {
			forced = true;
			NGFlepQuakeFlipEffect(2, strength);
			NGFlepQuakeFlipEffect(4, 0);
			fprintf(stderr, "FLEP_SAVEDATA_FORCE: gc=%d level %d: quake strength %d started\n", (int32_t)GlobalCounter,
			        (int32_t)gfCurrentLevel, flep_bounce_strength);
			fflush(stderr);
		}
	}
	if (!flep_bounce_status || !NGFlepExePatches()->quake_camera)
		return;

	if (flep_bounce_item != -1) {
		if (flep_bounce_item < 0 || flep_bounce_item >= level_items)
			return;

		const ITEM_INFO *item = &items[flep_bounce_item];
		const int32_t dx = item->pos.x_pos - camera.pos.x;
		const int32_t dy = item->pos.y_pos - camera.pos.y;
		const int32_t dz = item->pos.z_pos - camera.pos.z;

		if (abs(dx) < 16384 && abs(dy) < 16384 && abs(dz) < 16384) {
			const int32_t distance = SQUARE(dx) + SQUARE(dy) + SQUARE(dz);

			if (distance <= 268435456)
				camera.bounce = flep_bounce_strength * (1048576 - distance / 256) / 1048576;
		}
	} else
		camera.bounce = flep_bounce_strength;

	if ((T4P_GETENV("T4P_DEBUG_FLEP_QUAKE") || T4P_GETENV("T4P_DEBUG_FLEP_SAVEDATA")) && (GlobalCounter % 30) == 0)
		fprintf(stderr, "FLEP_QUAKE: gc=%d camera.bounce=%d (strength %d, item %d)\n", (int32_t)GlobalCounter,
		        camera.bounce, flep_bounce_strength, flep_bounce_item);
}

void NGFlepSpotcamBounce() {
	if (!NGFlepExePatches()->quake_camera)
		return;

	NGFlepSetBounce();

	if (camera.bounce) {
		if (camera.bounce <= 0) {
			const int32_t rndval = -camera.bounce;
			const int32_t shake = rndval >> 1;
			camera.target.x += GetRandomControl() % rndval - shake;
			camera.target.y += GetRandomControl() % rndval - shake;
			camera.target.z += GetRandomControl() % rndval - shake;
			camera.bounce += 5;
		} else {
			camera.pos.y += camera.bounce;
			camera.target.y += camera.bounce;
			camera.bounce = 0;
		}
	}
}

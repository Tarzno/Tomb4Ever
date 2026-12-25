#include "../../tomb4/pch.h"

#include "trep_extras.h"
#include "esse.h"
#include "furr.h"
#include "../trng/trng_flep_patches.h"
#include "../trng/trng_script_parser.h"
#include "../collide.h"
#include "../camera.h"
#include "../control.h"
#include "../draw.h"
#include "../gameflow.h"
#include "../health.h"
#include "../items.h"
#include "../lara.h"
#include "../lara_states.h"
#include "../newinv.h"
#include "../objects.h"
#include "../pickup.h"
#include "../sound.h"
#include "../text.h"
#include "../tomb4fx.h"
#include "../../specific/3dmath.h"
#include "../../specific/audio.h"
#include "../../specific/drawbars.h"
#include "../../specific/dxshell.h"
#include "../../specific/function_stubs.h"
#include "../../specific/gamemain.h"
#include "../../specific/input.h"
#include "../../specific/LoadSave.h"
#include "../../specific/output.h"

// See trep_extras.h. Log 1300; the two exes' code from 0xC41930 (the diary), 0xC451C0 .. 0xC45B01 (the keypad),
// 0xC49510 .. 0xC49968 and 0xC49B00 .. 0xC4A2AD (T4Larson's own).

TREP_EXTRAS trep_extras = TrepExtrasOff();

// STRINGS2.DAT as these games ship it: 525 strings of the TREP package, the last few T4Larson's.
#define TREP_STRING_UPDATE 0
#define TREP_STRING_NEXT 1
#define TREP_STRING_PREVIOUS 2
#define TREP_STRING_ENTER_CODE 511
#define TREP_STRING_CODE_WRONG 512
#define TREP_STRING_CODE_RIGHT 513

static const int32_t creature_flag_slots[7] = { HORSEMAN, MUTANT, WILD_BOAR, DOG, BABOON_NORMAL, HARPY, CROCODILE };

static bool Bytes(const NG_FLEP_IMAGE &img, uint32_t va, const uint8_t *bytes, size_t n) {
	const uint8_t *p = va ? img.At(va, n) : NULL;
	return p && memcmp(p, bytes, n) == 0;
}

static bool Nops(const NG_FLEP_IMAGE &img, uint32_t va, size_t n) {
	const uint8_t *p = img.At(va, n);
	if (!p)
		return false;
	for (size_t i = 0; i < n; i++)
		if (p[i] != 0x90)
			return false;
	return true;
}

// Where the `jmp rel32` / `call rel32` at va goes, 0 when there is none.
static uint32_t Goes(const NG_FLEP_IMAGE &img, uint32_t va, uint8_t opcode) {
	const uint8_t *p = img.At(va, 5);
	if (!p || p[0] != opcode)
		return 0;
	int32_t rel;
	memcpy(&rel, p + 1, 4);
	const uint32_t target = va + 5 + (uint32_t)rel;
	return img.At(target, 1) ? target : 0;
}

static uint32_t Value(const NG_FLEP_IMAGE &img, uint32_t va, size_t size, uint32_t otherwise = 0) {
	const uint8_t *p = va ? img.At(va, size) : NULL;
	if (!p)
		return otherwise;
	uint32_t v = 0;
	memcpy(&v, p, size);
	return v;
}

static void TailOff(TREP_EXTRAS &x) {
	for (int32_t i = 0; i < 16; i++) {
		x.rope_sprite[i] = 16;
		x.rope_sound[i] = SFX_LARA_ROPE_CREAK;
	}
	x.wraith_straight = false;
	x.jeep_no_heavy = false;
	x.jeep_silent = false;
	x.jeep_hits_balls = true;
	x.jeep_hits_spikes = true;
}

TREP_EXTRAS TrepExtrasOff() {
	TREP_EXTRAS x;
	memset(&x, 0, sizeof(x));
	x.diary_label = -1;
	x.jeep_spares_slot = -1;
	x.small_font_factor = 0.75F;
	for (int32_t i = 0; i < 7; i++)
		x.creature_flags[i] = -1;
	TailOff(x);
	return x;
}

// The two calls of an animation command's flipeffect (0x4308DC Lara's, 0x449563 an item's) go to one routine of T4Larson's:
// `cmp dx,2Fh / jl (jle)`, then the one-shot flag (`mov ecx,57CFD1h`). 0xC498EF, in the earlier exe 0xC496E1.
bool TrepT4LAnimationGuard(const NG_FLEP_IMAGE &img) {
	static const uint8_t scripted[4] = { 0x66, 0x83, 0xFA, 0x2F }, flag[5] = { 0xB9, 0xD1, 0xCF, 0x57, 0x00 };
	const uint32_t routine = Goes(img, 0x4308DC, 0xE8);

	return routine && routine == Goes(img, 0x449563, 0xE8) && Bytes(img, routine, scripted, sizeof(scripted)) &&
	       Bytes(img, routine + 6, flag, sizeof(flag));
}

void TrepExtrasDetect(const NG_FLEP_IMAGE &img) {
	TREP_EXTRAS &x = trep_extras;
	x = TrepExtrasOff();

	if (img.source != NG_FLEP_IMAGE_EXE || ng_script_is_trng)
		return;

	// `cmp ax,2Fh / jl`: T4Larson's dispatcher (log 1299). All that follows was read in exes that have it - or, log 1326, in
	// the earlier one of Wessely's Last Will (December 2010), which has only its half for the animation commands.
	static const uint8_t t4l[6] = { 0x66, 0x83, 0xF8, 0x2F, 0x7C, 0x48 };
	if (!Bytes(img, 0xC49892, t4l, sizeof(t4l)) && !TrepT4LAnimationGuard(img))
		return;

	// ---- the inventory ----
	x.no_save_item = Nops(img, 0x43C3BA, 5);

	static const uint8_t diary[5] = { 0x66, 0x83, 0xF9, 0x19, 0x74 };                      // cmp cx,19h / je
	x.diary_screen = Bytes(img, Goes(img, 0x43EC91, 0xE9), diary, sizeof(diary));

	static const uint8_t label[4] = { 0x50, 0x83, 0xF8, 0x02 };                            // push eax / cmp eax,2
	uint32_t stub = Goes(img, 0x43D20B, 0xE9);
	if (Bytes(img, stub, label, sizeof(label)) && Value(img, stub + 0x2C, 2) == 0x818B)    // mov eax,[ecx+imm32]
		x.diary_label = (int32_t)(Value(img, stub + 0x2E, 4) / 4);

	static const uint8_t tab[7] = { 0x80, 0x3D, 0x6F, 0x42, 0x75, 0x00, 0x00 };            // cmp byte [keys + 0Fh],0
	x.diary_key = Bytes(img, Goes(img, 0x448BEF, 0xE9), tab, sizeof(tab));

	static const uint8_t update[9] = { 0x66, 0x81, 0x3D, 0x02, 0xD1, 0x7F, 0x00, 0x79, 0x01 };   // cmp word [7FD102h],179h
	stub = Goes(img, 0x47D981, 0xE9);
	x.pickup_text = stub && Bytes(img, stub + 10, update, sizeof(update));

	// INV_EXAMINE1: push zrot / push yrot / push xrot, mov word [esi+4],scale
	{
		const int32_t z = (int32_t)Value(img, 0x43EA75, 4), y = (int32_t)Value(img, 0x43EA81, 4),
		              rx = (int32_t)Value(img, 0x43EA86, 4), scale = (int32_t)Value(img, 0x43EA8F, 2);
		if (scale > 0 && scale < 0x4000 && (z != 0x4000 || y != 0x4000 || rx != 0x8000 || scale != 300)) {
			x.examine1_own = true;
			x.examine1_scale = (int16_t)scale;
			x.examine1_xrot = (int16_t)rx;
			x.examine1_yrot = (int16_t)y;
			x.examine1_zrot = (int16_t)z;
		}
	}

	static const uint8_t count_pistols[7] = { 0x66, 0x83, 0x05, 0xFF, 0xDF, 0x80, 0x00 };  // add word [num_pistols_ammo],ib
	if (Bytes(img, 0x43E3E3, count_pistols, sizeof(count_pistols))) {
		x.pistols_counted = true;
		x.pistols_pickup = (int8_t)Value(img, 0x43E3EA, 1);
	}

	static const uint8_t have_pistols[7] = { 0xF6, 0x05, 0xD2, 0xDF, 0x80, 0x00, 0x01 };   // test byte [pistols_type_carried],1
	x.empty_gun_asks_pistols = Bytes(img, Goes(img, 0x42D81C, 0xE8), have_pistols, sizeof(have_pistols));

	const uint8_t *rows = img.At(0x4AC068, 119 * 20), *options = img.At(0x4AC9B8, 119 * 2);
	if (rows && options)
		TrepApplyInventoryTables(rows, options);

	// ---- the level ----
	static const uint8_t keypad[10] = { 0x0F, 0xBF, 0x5F, 0x0C, 0x81, 0xFB, 0x02, 0x01, 0x00, 0x00 };   // movsx ebx,[edi+0Ch] / cmp ebx,102h
	x.keypad = Bytes(img, Goes(img, 0x457575, 0xE9), keypad, sizeof(keypad));

	static const uint8_t no_count[6] = { 0x66, 0xC7, 0x46, 0x30, 0x00, 0x00 };             // mov word [esi+30h],0
	x.corpses_stay = Bytes(img, 0x449386, no_count, 6) && Bytes(img, 0x44183D, no_count, 6);

	static const uint8_t save_place[3] = { 0x80, 0x08, 0x68 };                             // or byte [eax],68h
	x.holes_position_saved = Bytes(img, 0x45D8F6, save_place, 3) && Bytes(img, 0x45D913, save_place, 3);
	x.scenery_position_saved = Bytes(img, 0x45D949, save_place, 3);

	static const uint8_t pulse[4] = { 0x89, 0xC1, 0x50, 0x53 };                            // mov ecx,eax / push eax / push ebx
	x.pulse_light_ocb = Bytes(img, Goes(img, 0x456878, 0xE9), pulse, sizeof(pulse));

	x.baboon_stays_dead = Nops(img, 0x401F12, 5);
	x.guide_from_swap3 = Value(img, 0x45BA10, 4) == 0x531FE2;                              // stock 531FA2h, one slot lower
	x.beetle_plain = Value(img, 0x44548F, 2) == 0xD231 && Nops(img, 0x4454C6, 4) && Nops(img, 0x445518, 4) && Nops(img, 0x445527, 6);

	// The setup's flag words: `or di,iw`, `or edi,imm32`, `or eax,imm32`, or `mov ah,ib / nop` for the high byte.
	{
		static const struct { uint32_t va; uint8_t head[2]; uint8_t n, size; } words[6] = {
			{ 0x45C1F6, { 0x81, 0xCF }, 2, 2 }, { 0x45C5D2, { 0xB4, 0 }, 1, 1 }, { 0x45C83B, { 0xB4, 0 }, 1, 1 },
			{ 0x45C8EA, { 0xB4, 0 }, 1, 1 }, { 0x45C9E7, { 0x0D, 0 }, 1, 4 }, { 0x45C7D1, { 0x81, 0xCF }, 2, 4 },
		};
		static const int32_t stock[6] = { 0x3C00, -1, -1, -1, 0x0400, 0x0400 };
		for (int32_t i = 0; i < 6; i++) {
			const uint32_t va = words[i].va + (i == 0 ? 1 : 0);   // the first has an operand-size prefix
			const uint8_t *p = img.At(va, words[i].n + words[i].size);
			if (!p || memcmp(p, words[i].head, words[i].n) != 0)
				continue;
			int32_t bits = (int32_t)Value(img, va + words[i].n, words[i].size);
			if (words[i].size == 1)
				bits <<= 8;
			bits &= 0x3C00;
			if (bits != stock[i])
				x.creature_flags[i] = bits;
		}
	}

	// ---- the view ----
	x.far_rooms_drawn = Value(img, 0x44F018, 1) == 0xEB;
	x.far_objects_hidden = Nops(img, 0x47DD22, 2);
	x.credits_left = Value(img, 0x4520FD, 2) == 0x006A && Value(img, 0x452143, 2) == 0x006A;   // push 0

	// ---- the jeep ----
	x.jeep_no_lean = Nops(img, 0x466927, 4);
	static const uint8_t slot_test[3] = { 0x66, 0x81, 0xFF };                              // cmp di,iw
	stub = Goes(img, 0x467C51, 0xE9);
	if (Bytes(img, stub, slot_test, sizeof(slot_test)))
		x.jeep_spares_slot = (int32_t)Value(img, stub + 3, 2);

	// ---- the title ----
	static const uint8_t logo_off[8] = { 0xC6, 0x05, 0x3F, 0x14, 0x45, 0x00, 0x00, 0xC3 };   // mov byte [45143Fh],0 / ret
	x.title_logo_on_call = Bytes(img, Goes(img, 0x45153D, 0xE8), logo_off, sizeof(logo_off));
	static const uint8_t small[4] = { 0x66, 0xA1, 0xEC, 0x3B };
	x.title_menu_small = Bytes(img, Goes(img, 0x4518B9, 0xE8), small, sizeof(small));
	{
		float f;
		const uint32_t v = Value(img, 0x4A7294, 4, 0x3F400000);
		memcpy(&f, &v, 4);
		if (f > 0.1F && f <= 1.0F)
			x.small_font_factor = f;
	}

	// ---- between the levels ----
	static const uint8_t keep[11] = { 0xA1, 0x1C, 0xE0, 0x80, 0x00, 0x66, 0x8B, 0x40, 0x22, 0x66, 0xA3 };
	static const uint8_t least[2] = { 0x66, 0xB9 };                                        // mov cx,iw
	stub = Goes(img, 0x451E17, 0xE9);
	if (Bytes(img, Goes(img, 0x45120E, 0xE8), keep, sizeof(keep)) && stub && Bytes(img, stub + 0x15, least, sizeof(least))) {
		x.health_carried = true;
		x.health_least = (int16_t)Value(img, stub + 0x17, 2);
	}

	// `push esi / push edi / push ebx / mov al,10h / mov ecx,10h`: the reader of a level's tail.
	static const uint8_t tail[10] = { 0x56, 0x57, 0x53, 0xB0, 0x10, 0xB9, 0x10, 0x00, 0x00, 0x00 };
	x.esse_tail = Bytes(img, Goes(img, 0x451D76, 0xE8), tail, sizeof(tail));

	if (T4P_GETENV("T4P_DEBUG_FLEP_PATCHES")) {
		fprintf(stderr, "TREP_EXTRAS: no save item=%d diary=%d label=%d key=%d text=%d examine1=%d (%d: %d,%d,%d) pistols counted=%d +%d "
		        "empty gun=%d | keypad=%d corpses=%d scenery place=%d holes=%d pulse light=%d baboon=%d guide=%d beetle=%d flags %x %x %x %x %x %x\n",
		        x.no_save_item, x.diary_screen, x.diary_label, x.diary_key, x.pickup_text, x.examine1_own, x.examine1_scale, x.examine1_xrot,
		        x.examine1_yrot, x.examine1_zrot, x.pistols_counted, x.pistols_pickup, x.empty_gun_asks_pistols, x.keypad, x.corpses_stay,
		        x.scenery_position_saved, x.holes_position_saved, x.pulse_light_ocb, x.baboon_stays_dead, x.guide_from_swap3, x.beetle_plain, x.creature_flags[0],
		        x.creature_flags[1], x.creature_flags[2], x.creature_flags[3], x.creature_flags[4], x.creature_flags[5]);
		fprintf(stderr, "TREP_EXTRAS: far rooms=%d far objects=%d credits left=%d | jeep no lean=%d spares slot %d | logo on call=%d menu small=%d "
		        "(%.2f) | health carried=%d, at least %d | eSSe tail=%d\n", x.far_rooms_drawn, x.far_objects_hidden, x.credits_left,
		        x.jeep_no_lean, x.jeep_spares_slot, x.title_logo_on_call, x.title_menu_small, x.small_font_factor, x.health_carried,
		        x.health_least, x.esse_tail);
		fflush(stderr);
	}
}

// 0xC49600: what follows the first 2791 bytes of a level's eSSe record. The exe asks for a record of 3392 bytes.
// Not followed: +0xD39 .. +0xD3C, the camera's sway of 0x42029C, where every record of both games has the stock
// numbers (told in the log if one does not), and three texts at +0xB19 .. that the exe itself skips.
void TrepExtrasEsseTail(const uint8_t *record, size_t size) {
	TailOff(trep_extras);

	if (!trep_extras.esse_tail || !record || size < 3392)
		return;

	memcpy(trep_extras.rope_sprite, record + 0xAE7, 16);
	memcpy(trep_extras.rope_sound, record + 0xAF7, 32);
	trep_extras.wraith_straight = record[0xB17] != 0;
	trep_extras.jeep_no_heavy = record[0xB18] != 0;
	trep_extras.jeep_silent = record[0xD38] != 0;
	trep_extras.jeep_hits_balls = record[0xD3E] != 0;
	trep_extras.jeep_hits_spikes = record[0xD3F] != 0;

	if (record[0xD39] != 3 || record[0xD3A] != 0xFE || record[0xD3C] != 9)
		Log(1, "eSSe: this level changes the camera's sway (%d, %d, %d) - not followed", record[0xD39], (int8_t)record[0xD3A], (int8_t)record[0xD3C]);

	if (T4P_GETENV("T4P_DEBUG_ESSE")) {
		fprintf(stderr, "ESSE: tail: rope sprites %d %d %d %d.. sounds %d %d %d %d.. | wraith straight %d | jeep no heavy %d silent %d balls %d spikes %d\n",
		        trep_extras.rope_sprite[0], trep_extras.rope_sprite[1], trep_extras.rope_sprite[2], trep_extras.rope_sprite[3],
		        trep_extras.rope_sound[0], trep_extras.rope_sound[1], trep_extras.rope_sound[2], trep_extras.rope_sound[3],
		        trep_extras.wraith_straight, trep_extras.jeep_no_heavy, trep_extras.jeep_silent, trep_extras.jeep_hits_balls, trep_extras.jeep_hits_spikes);
		fflush(stderr);
	}
}

void TrepExtrasObjectFlags() {
	const TREP_EXTRAS &x = trep_extras;

	for (int32_t i = 0; i < 6; i++) {
		if (x.creature_flags[i] < 0)
			continue;
		// The baboon's word is the one of three slots (`edi` steps through them at 0x45C9D7).
		const int32_t last = creature_flag_slots[i] == BABOON_NORMAL ? BABOON_SILENT : creature_flag_slots[i];
		for (int32_t slot = creature_flag_slots[i]; slot <= last; slot += 2) {
			OBJECT_INFO *obj = &objects[slot];
			if (!obj->loaded)
				continue;
			obj->HitEffect = (x.creature_flags[i] >> 10) & 3;
			obj->undead = (x.creature_flags[i] >> 12) & 1;
			if (x.creature_flags[i] & 0x2000)
				obj->save_mesh = 1;
		}
	}

	if (x.holes_position_saved) {
		for (int32_t i = PUZZLE_HOLE1; i <= PUZZLE_DONE12; i++)
			objects[i].save_position = 1;
	}
	if (x.scenery_position_saved) {
		for (int32_t i = ANIMATING1; i <= ANIMATING12; i++)
			objects[i].save_position = 1;
	}

	if (x.keypad) {
		// The pickups' loop ends two slots early (0x45D7C4), so these two have no routine but the keypad's collision.
		for (int32_t i = MAP; i <= SECRET_MAP; i++) {
			objects[i].initialise = 0;
			objects[i].control = 0;
			objects[i].collision = 0;
			objects[i].save_position = 0;
			objects[i].save_flags = 0;
		}
		objects[MAP].collision = TrepKeypadCollision;
		objects[MAP].save_flags = 1;
	}
}

// ---- The diary ------------------------------------------------------------------------------------------------------
// 0xC41940, drawn by the examine view on the LOAD GAME item: a black panel, the picture of the SAVE GAME item below it,
// "Next" and "Previous" at the lower right (up / down choose, select turns the page), "n / m", and the entry's text.
// The list is ADD_DIARY's (furr.cpp), saved in TREP's block; an entry n is string n - 1 of STRINGS2.DAT.
void TrepDrawDiary(int32_t shade) {
	static int32_t button;   // 0xD8C010: 0 Next, 1 Previous
	const int32_t w = phd_winwidth, h = phd_winheight;

	DrawPlainPanel(9.0F, (float)(h >> 5), 622.0F, 339.0F);
	TrepDrawDiaryPicture(shade);

	for (int32_t i = 1; i <= 2; i++) {
		static const int32_t up[3] = { 0, 40, 23 };   // 0xC41B90
		const char *text = TrepExtraString(i == 1 ? TREP_STRING_NEXT : TREP_STRING_PREVIOUS);
		if (text)
			PrintString(w - (w >> 3), h - (int32_t)((float)h / 256.0F * (float)up[i]), button + 1 == i ? 0 : 6, text, FF_CENTER);
	}

	if (dbinput & IN_FORWARD) {
		button = 0;
		SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);
	} else if (dbinput & IN_BACK) {
		button = 1;
		SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);
	}

	const int32_t count = TrepDiaryCount();
	if (dbinput & (IN_SELECT | IN_ACTION)) {
		const int32_t page = TrepDiaryPage();
		if (button == 0 ? page == count : page <= 1)
			SayNo();
		else {
			TrepDiarySetPage(page + (button == 0 ? 1 : -1));
			SoundEffect(SFX_MENU_CHOOSE, 0, SFX_ALWAYS);
		}
	}

	const int32_t page = TrepDiaryPage();
	char number[32];
	snprintf(number, sizeof(number), "%d / %d", page, count);
	PrintString(w >> 1, h - (h >> 3), 6, number, FF_CENTER);

	if (page > 0) {
		if (const char *text = TrepExtraString(TrepDiaryEntry(page) - 1))
			PrintString(w >> 5, (h >> 6) + font_height, 6, text, 0);
	}
}

// 0xC4A000: TAB while no cinema bars are on asks for the inventory, open on the LOAD GAME item and in its diary.
bool TrepDiaryKeyPressed() {
	return trep_extras.diary_key && IsKeyPressed(T4P_KEY_TAB) && !keymap[SDL_SCANCODE_LGUI] && !keymap[SDL_SCANCODE_RGUI] && !FadeScreenHeight;
}

// ---- The keypad -----------------------------------------------------------------------------------------------------
// Slot 258, MAP in the original: a panel on the wall. Lara walks up to it as to a keyhole, then a screen of its own
// (0xC451C0) takes up to four digits with the arrow keys and Select; the item's OCB is the code. The right one sets the
// item active, and the KEY trigger on its square opens the door as a key does.
static void KeypadDraw(int32_t cursor, int32_t digits, int32_t value, int32_t result, int32_t shown) {
	const int32_t w = phd_winwidth, h = phd_winheight;

	for (int32_t col = 0; col < 3; col++)
		for (int32_t row = 0; row < 4; row++)
			DrawPlainPanel(380.0F + 60.0F * (float)col, (float)((h >> 3) * (2 + row)), 48.0F, 48.0F);

	static const struct { const char *text; int8_t key, col, row, down, colour; } keys[12] = {
		{ "1", 1, 0, 0, 0, 5 }, { "4", 4, 0, 1, 0, 5 }, { "7", 7, 0, 2, 2, 5 }, { "c", 10, 0, 3, 7, 8 },
		{ "2", 2, 1, 0, 0, 5 }, { "5", 5, 1, 1, 0, 5 }, { "8", 8, 1, 2, 4, 5 }, { "0", 0, 1, 3, 8, 5 },
		{ "3", 3, 2, 0, 0, 5 }, { "6", 6, 2, 1, 2, 5 }, { "9", 9, 2, 2, 2, 5 }, { ">", 11, 2, 3, 7, 9 },
	};
	const int32_t step = h >> 5;
	for (int32_t i = 0; i < 12; i++) {
		static const int32_t across[3] = { 4, 7, 10 };
		PrintString((w >> 1) + across[keys[i].col] * (w >> 5), (h >> 2) + 2 * step + 4 * step * keys[i].row + keys[i].down,
		            cursor == keys[i].key ? 1 : keys[i].colour, keys[i].text, 0);
	}

	if (const char *text = TrepExtraString(TREP_STRING_ENTER_CODE))
		PrintString(w >> 4, (h >> 2) + (h >> 3), 6, text, 0);

	if (digits > 0) {
		char number[16];
		snprintf(number, sizeof(number), "%0*d", digits, value);
		PrintString((w >> 1) + 7 * (w >> 5), (h >> 1) + 5 * (h >> 4), 3, number, FF_CENTER);
	}

	if (shown > 0) {
		if (const char *text = TrepExtraString(result == 1 ? TREP_STRING_CODE_RIGHT : TREP_STRING_CODE_WRONG))
			PrintString(w >> 4, (h >> 2) + (h >> 2), 4, text, 0);
	}
}

// One frame's key: 0xC4568B. Keys 1 .. 9 stand in three rows, 10 (clear), 0 and 11 (enter) in the fourth.
static int32_t KeypadMove(int32_t cursor, int32_t keys) {
	static const int8_t grid[4][3] = { { 1, 2, 3 }, { 4, 5, 6 }, { 7, 8, 9 }, { 10, 0, 11 } };
	int32_t row = 0, col = 0;
	for (int32_t r = 0; r < 4; r++)
		for (int32_t c = 0; c < 3; c++)
			if (grid[r][c] == cursor) {
				row = r;
				col = c;
			}
	// Right, then down, up, left: the exe's order.
	if (keys & IN_RIGHT) col++;
	else if (keys & IN_BACK) row++;
	else if (keys & IN_FORWARD) row--;
	else if (keys & IN_LEFT) col--;
	return row < 0 || row > 3 || col < 0 || col > 2 ? -1 : grid[row][col];
}

static bool KeypadAsk(int32_t code) {
	int32_t cursor = 1, digits = 0, value = 0, result = 0, shown = 0;
	const bool trace = T4P_GETENV("T4P_DEBUG_KEYPAD") != nullptr;

	CreateMonoScreen();
	InventoryActive = 1;
	S_PauseAudio();
	if (trace)
		fprintf(stderr, "TREP_KEYPAD: gc=%u opened, code %d\n", (uint32_t)GlobalCounter, code);

	for (int32_t frame = 0; !reset_flag && !MainThread.ended; frame++) {
		S_InitialisePolyList();
		SetDebounce = true;
		S_UpdateInput();
		input = inputBusy;
		TrepDebugKeys(frame);
		NGCaptureGameSceneToMonoFB();
		S_DisplayMonoScreen();
		KeypadDraw(cursor, digits, value, result, shown);
		UpdatePulseColour();

		if (dbinput & (IN_RIGHT | IN_BACK | IN_FORWARD | IN_LEFT)) {
			const int32_t to = KeypadMove(cursor, dbinput);
			if (to < 0)
				SayNo();
			else {
				cursor = to;
				SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);
			}
		} else if (dbinput & (IN_SELECT | IN_ACTION)) {
			if (cursor == 11) {
				// Sixteen bits, as the OCB.
				result = (int16_t)value == (int16_t)code ? 1 : 2;
				shown = 32;
				if (trace)
					fprintf(stderr, "TREP_KEYPAD: frame %d entered %d: %s\n", frame, value, result == 1 ? "right" : "wrong");
			} else if (cursor == 10) {
				digits = value = 0;
				SoundEffect(SFX_MENU_CHOOSE, 0, SFX_ALWAYS);
			} else if (digits == 4) {
				cursor = 11;   // a fifth digit is not taken: on to "enter"
				SoundEffect(SFX_MENU_SELECT, 0, SFX_ALWAYS);
			} else {
				digits++;
				value = value * 10 + cursor;
				SoundEffect(SFX_MENU_CHOOSE, 0, SFX_ALWAYS);
			}
		}

		S_OutputPolyList();
		S_DumpScreen();
		S_AudioUpdate();

		if (shown > 0)
			shown--;
		// The inventory key leaves at once; an answer leaves when its text has been read.
		if (dbinput & IN_OPTION || result && !shown)
			break;
	}

	FreeMonoScreen();
	InventoryActive = 0;
	S_UnpauseAudio();
	if (trace) {
		fprintf(stderr, "TREP_KEYPAD: gc=%u closed, %s\n", (uint32_t)GlobalCounter, result == 1 ? "opens" : "stays shut");
		fflush(stderr);
	}
	return result == 1;
}

void TrepKeypadCollision(int16_t item_number, ITEM_INFO *l, COLL_INFO *coll) {
	ITEM_INFO *item = &items[item_number];
	const bool walking = lara.IsMoving && lara.GeneralPtr == item_number;

	if ((input & IN_ACTION || walking) && T4P_GETENV("T4P_DEBUG_KEYPAD"))
		fprintf(stderr, "TREP_KEYPAD: gc=%u item %d asked: guns %d state %d anim %d binoculars %d reached %d at %d,%d,%d rot %d\n", (uint32_t)GlobalCounter, item_number,
		        lara.gun_status, l->current_anim_state, l->anim_number, BinocularRange, KeyHoleReached(item, l), l->pos.x_pos, l->pos.y_pos, l->pos.z_pos, l->pos.y_rot);

	if (!((input & IN_ACTION || GLOBAL_inventoryitemchosen != NO_ITEM) && !BinocularRange && lara.gun_status == LG_NO_ARMS &&
	        l->current_anim_state == AS_STOP && l->anim_number == LARA_ANIM_BREATH) && !walking)
		return;

	if (!KeyHoleReached(item, l)) {
		// 0x457678 leaves a walk that has left the panel's reach to run out by itself (90 frames); a keyhole ends it,
		// and so does this.
		if (walking) {
			lara.IsMoving = 0;
			lara.gun_status = LG_NO_ARMS;
		}
		lara.GeneralPtr = item_number;
		GLOBAL_inventoryitemchosen = NO_ITEM;
		return;
	}

	if (KeyHoleWalkTo(item, l)) {
		const bool open = KeypadAsk(item->trigger_flags);
		l->anim_number = LARA_ANIM_STOP;
		l->frame_number = anims[LARA_ANIM_STOP].frame_base;
		lara.IsMoving = 0;
		lara.gun_status = LG_NO_ARMS;
		if (open)
			item->status = ITEM_ACTIVE;
	} else
		lara.GeneralPtr = item_number;

	GLOBAL_inventoryitemchosen = NO_ITEM;
}

// ---- Lara's health from level to level --------------------------------------------------------------------------------
// 0xC49F00 keeps it where the level's state is stored for the hub, 0xC49F14 puts it back where the next level's is
// restored - not in a new game - with 300 at least.
static int16_t trep_health_kept;

void TrepHealthKeep() {
	if (!trep_extras.health_carried || !lara_item)
		return;
	trep_health_kept = lara_item->hit_points;
	if (T4P_GETENV("T4P_DEBUG_FURR"))
		fprintf(stderr, "TREP_HEALTH: level %d ends with %d\n", gfCurrentLevel, trep_health_kept);
}

void TrepHealthPutBack() {
	if (!trep_extras.health_carried || !lara_item)
		return;
	lara_item->hit_points = trep_health_kept < trep_extras.health_least ? trep_extras.health_least : trep_health_kept;
	if (T4P_GETENV("T4P_DEBUG_FURR")) {
		fprintf(stderr, "TREP_HEALTH: level %d begins with %d (kept %d)\n", gfCurrentLevel, lara_item->hit_points, trep_health_kept);
		fflush(stderr);
	}
}

// ---- The title ----------------------------------------------------------------------------------------------------------
// The byte at 0x45143F: 0 when the title is loaded, 1 by SHOW_TITLE_LOGO, then one more each frame, the logo's alpha.
void TrepTitleReset() {
	trep_title_logo = 0;
}

int32_t TrepTitleLogoAlpha() {
	if (trep_title_logo && trep_title_logo < 0xFF)
		trep_title_logo++;
	return trep_title_logo;
}

// ---- Tests --------------------------------------------------------------------------------------------------------------
void TrepDebugKeys(int32_t frame) {
	const char *spec = T4P_GETENV("T4P_DEBUG_TREP_KEYS");
	while (spec && *spec) {
		const int32_t at = atoi(spec);
		const char *name = strchr(spec, ':');
		if (!name)
			return;
		name++;
		if (at == frame) {
			int32_t bit = 0;
			if (!strncmp(name, "up", 2)) bit = IN_FORWARD;
			else if (!strncmp(name, "down", 4)) bit = IN_BACK;
			else if (!strncmp(name, "left", 4)) bit = IN_LEFT;
			else if (!strncmp(name, "right", 5)) bit = IN_RIGHT;
			else if (!strncmp(name, "select", 6)) bit = IN_SELECT;
			else if (!strncmp(name, "deselect", 8)) bit = IN_DESELECT;
			else if (!strncmp(name, "option", 6)) bit = IN_OPTION;
			input |= bit;
			dbinput |= bit;
			fprintf(stderr, "T4P_DEBUG_TREP_KEYS: frame %d %.8s\n", frame, name);
		}
		spec = strchr(name, ';');
		if (spec)
			spec++;
	}
}

#include "../tomb4/pch.h"
#include "health.h"
#include "trep/furr.h"
#include "../specific/drawbars.h"
#include "text.h"
#include "newinv.h"
#include "spotcam.h"
#include "control.h"
#include "../specific/3dmath.h"
#include "objects.h"
#include "larafire.h"
#include "camera.h"
#include "../specific/input.h"
#include "lara.h"
#include "deltapak.h"
#include "objects/general/parallel_bars.h"
#include "objects/vehicles/submarine.h"
#include "trng/trng.h"
#include "trng/trng_script_parser.h"
#include "trng/trng_classic_inventory.h"
#include "savegame.h"
#include "gameflow.h"
#include "../specific/output.h"
#include "trng/trng_flep_patches.h"
#include "../tomb4/tomb4.h"
#include "../tomb4/tomb4plus/t4plus_inventory.h"
#include "../tomb4/tomb4plus/t4plus_environment.h"
#include "../tomb4/mod_config.h"
#include "../tomb4/tomb4plus/t4plus_objects.h"
#include "../specific/trng_background.h"
#include "trng/trng_meditation.h"
#include "trng/trng_akyvmix.h"
#include "trng/trng_akyvmix03_tools.h"
#include "trng/trng_show_sprite.h"
#include "trng/trng_vscroll.h"
#include "trng/trng_diary.h"
#include "trng/trng_custom_bar.h"
#include "trng/trng_font.h"
#include "trng/trng_extra_state.h"
#include "trng/trng_arithmetic.h"
#include "tomb4fx.h"

DISPLAYPU pickups[MAX_PICKUP_DISPLAYABLE_COUNT];
int32_t PickupX;
int16_t CurrentPickup;

int32_t health_bar_timer = 0;

static int32_t FullPickupX;
static int16_t PickupVel;

int32_t FlashIt() {
	static int32_t flash_state = 0;
	static int32_t flash_count = 0;

	if (flash_count)
		flash_count--;
	else {
		flash_state ^= 1;
		flash_count = 5;
	}

	return flash_state;
}

// The inventory item whose NAME belongs to the ammo `get_current_ammo_pointer`
// returns. Deliberately mirrors that function case for case: both have to agree
// about WHICH ammo of a multi-ammo weapon is current, and both read it from the
// same `*_type_carried` bits. Keep them in step.
static int32_t GetCurrentAmmoInvItem(int32_t weapon_type) {
	switch (weapon_type) {
		case WEAPON_REVOLVER:
			return INV_REVOLVER_AMMO_ITEM;
		case WEAPON_UZI:
			return INV_UZI_AMMO_ITEM;
		case WEAPON_SHOTGUN:
			return (lara.shotgun_type_carried & W_AMMO1) ? INV_SHOTGUN_AMMO1_ITEM : INV_SHOTGUN_AMMO2_ITEM;
		case WEAPON_GRENADE:
			if (lara.grenade_type_carried & W_AMMO1) return INV_GRENADEGUN_AMMO1_ITEM;
			if (lara.grenade_type_carried & W_AMMO2) return INV_GRENADEGUN_AMMO2_ITEM;
			return INV_GRENADEGUN_AMMO3_ITEM;
		case WEAPON_CROSSBOW:
			if (lara.crossbow_type_carried & W_AMMO1) return INV_CROSSBOW_AMMO1_ITEM;
			if (lara.crossbow_type_carried & W_AMMO2) return INV_CROSSBOW_AMMO2_ITEM;
			return INV_CROSSBOW_AMMO3_ITEM;
		default:
			return INV_PISTOLS_AMMO_ITEM;
	}
}

// The characters of the level's font that stand for an ammunition and for a weapon
// (SHOWC_USE_GRAPHIC_AMMO / _WEAPON): TRNG's own two sets, 1.3.0.7 0x100b8c42, the same in
// the 1.2.2.6 and 2015 builds. The manual lists the first. An author paints them
// in NG Center's font editor (a FONT_GRAPHICS font); in tomb4's own font TRNG's string
// conversion turns them into the five free symbol cells 0x14 and 0x1C..0x1F (127, 129, 141,
// 143, 144), the letters S, E, Z, s (138, 140, 142, 154) and blanks (156, 157). Weapon and
// ammunition share some numbers - 141 is the wide shot and the uzis - so a font serves one
// of the two flags.
static uint8_t NGAmmoPictureCharacter(int32_t weapon_type) {
	switch (weapon_type) {
		case WEAPON_REVOLVER:
			return 129;
		case WEAPON_UZI:
			return 138;
		case WEAPON_SHOTGUN:
			return (lara.shotgun_type_carried & W_AMMO1) ? 140 : 141;
		case WEAPON_GRENADE:
			if (lara.grenade_type_carried & W_AMMO1) return 142;
			return (lara.grenade_type_carried & W_AMMO2) ? 143 : 144;
		case WEAPON_CROSSBOW:
			if (lara.crossbow_type_carried & W_AMMO1) return 154;
			return (lara.crossbow_type_carried & W_AMMO2) ? 156 : 157;
		default:
			return 127;
	}
}

static uint8_t NGWeaponPictureCharacter(int32_t weapon_type) {
	switch (weapon_type) {
		case WEAPON_REVOLVER:
			return 129;
		case WEAPON_UZI:
			return 141;
		case WEAPON_SHOTGUN:
			return 143;
		case WEAPON_GRENADE:
			return 157;
		case WEAPON_CROSSBOW:
			return 144;
		default:
			return 127;
	}
}

// " <picture> <value>", TRNG's " %c %s". A level font that has no picture for the character
// shows nothing in its place, as in TRNG (its character map says -1, 0x100d7432); without
// the test the text drawer would fall back to an accented letter of tomb4's font page.
static void NGAmmoPictureText(char *out, size_t out_size, uint8_t picture, const char *value) {
	if (ng_font_loaded) {
		const int32_t drawn = NGFontCharacter(picture);
		if (drawn == NG_FONT_DRAW_NOTHING || (drawn != ' ' && !NGFontGlyph(drawn))) {
			snprintf(out, out_size, "  %s", value);
			return;
		}
	}
	snprintf(out, out_size, " %c %s", (char)picture, value);
}

// The text, TRNG's builder to the letter (1.3.0.7 0x100b8ef3..0x100b903d):
//
//     value = (ammo == -1) ? chop2(localised "Unlimited %s")   // "Unlimited "
//                          : sprintf("%d", ammo)
//     if (showc & 1)      sprintf(dest, " %s", value)             // value only
//     if (showc & 2)      sprintf(dest, " %c %s", ammunition's picture, value)
//     if (showc & 4)      sprintf(dest, " %c %s", weapon's picture, value)
//     if (dest[0] == 0)   sprintf(dest, "%s %s", name, value)     // NAME first
//
// so the weapon's picture wins over the ammunition's and either over "no name". The
// unlimited word is the level's own localised "Unlimited %s" with its last TWO
// characters removed (`buf[strlen(buf) - 2] = 0` at 0x100b8f49), and it is why the
// original shows "Pistol Ammo Unlimited", not "Unlimited Pistol Ammo".
//
// The spaces count: they are part of where the counter stands (see the position
// below). Until log 1230 both were trimmed here, because the corner margins had been
// measured off a frame whose text ended in one.
//
// One difference: TRNG divides the shotgun's number by the six pellets before it
// tests for -1, so a shotgun with unlimited ammunition counts "0" there (0x100b8d5b:
// -1 / 6 = 0). An error; here it says "Unlimited" like every other weapon.
static void NGAmmoCounterText(char *out, size_t out_size, int32_t gun_type, int16_t ammo, uint16_t showc) {
	char value[64];
	if (ammo == -1) {
		const char *fmt = GetFixedStringForTextID(TXT_Unlimited_s);
		snprintf(value, sizeof(value), "%s", fmt ? fmt : "Unlimited %s");
		size_t vlen = strlen(value);
		if (vlen >= 2) {
			value[vlen - 2] = '\0';   // drop the trailing "%s"
		}
	} else {
		if (gun_type == WEAPON_SHOTGUN) {
			ammo /= 6; // shells per shot, same conversion the stock counter does
		}
		snprintf(value, sizeof(value), "%d", ammo);
	}

	if (showc & NG_SHOWC_USE_GRAPHIC_WEAPON) {
		NGAmmoPictureText(out, out_size, NGWeaponPictureCharacter(gun_type), value);
	} else if (showc & NG_SHOWC_USE_GRAPHIC_AMMO) {
		NGAmmoPictureText(out, out_size, NGAmmoPictureCharacter(gun_type), value);
	} else if (showc & NG_SHOWC_OMIT_AMMO_NAME) {
		snprintf(out, out_size, " %s", value);
	} else {
		const char *name = GetFixedStringForTextID(inventry_objects_list[GetCurrentAmmoInvItem(gun_type)].objname);
		snprintf(out, out_size, "%s %s", name ? name : "", value);
	}
}

// Where the counter stands, and its PrintString flags - see DrawNGAmmoCounter.
static void NGAmmoCounterPlace(const char *text, uint16_t ft, uint8_t size_bits, int32_t *x, int32_t *y, uint16_t *print_flags);

// T4P_DEBUG_AMMO_COUNTER=table: every weapon x ammunition x SHOWC_ x amount as the counter
// would show it, and every position, once - for tools/dll_twin/ammocounter_dll.py.
static void NGDebugAmmoCounterTable() {
	static bool done = false;
	if (done)
		return;
	done = true;
	const uint8_t shotgun = lara.shotgun_type_carried, grenade = lara.grenade_type_carried, crossbow = lara.crossbow_type_carried;
	static const int16_t amounts[] = { -1, 0, 5, 6, 47, 300, 32767 };
	char buf[256];
	for (int32_t gun = WEAPON_PISTOLS; gun <= WEAPON_CROSSBOW; gun++) {
		for (int32_t type = 0; type < 3; type++) {
			const uint8_t bits = (uint8_t)(1 | (W_AMMO1 << type));
			lara.shotgun_type_carried = lara.grenade_type_carried = lara.crossbow_type_carried = bits;
			for (uint16_t showc = 0; showc < 8; showc++) {
				for (int16_t amount : amounts) {
					NGAmmoCounterText(buf, sizeof(buf), gun, amount, showc);
					fprintf(stderr, "AMMO_TABLE: %d %02x %d %d ", gun, bits, showc, amount);
					for (const char *c = buf; *c; c++)
						fprintf(stderr, "%02x", (uint32_t)(uint8_t)*c);
					fprintf(stderr, "\n");
				}
			}
		}
	}
	lara.shotgun_type_carried = shotgun;
	lara.grenade_type_carried = grenade;
	lara.crossbow_type_carried = crossbow;
	for (uint16_t ft = 0; ft < 16; ft++) {
		for (int32_t half = 0; half < 2; half++) {
			int32_t x, y;
			uint16_t flags;
			NGAmmoCounterPlace(" 12", (uint16_t)(ft | 0x3000), half ? 2 : 0, &x, &y, &flags);
			fprintf(stderr, "AMMO_PLACE: ft=%u size=%d row=%d win=%dx%d x=%d y=%d flags=%04x\n", ft, half ? 2 : 0, font_height, phd_winxmax, phd_winymax,
			        x, y, flags);
		}
	}
	fflush(stderr);
}

// Where it stands: the positioner of every TRNG screen text (NGTextPresetPlace; the
// counter's builder calls it at 0x100b9053 with the record's `FT & 0xf`). x is 4 pixels
// from the screen's edge, y - a BASELINE - the row height for the top positions, 20
// pixels above the bottom for the bottom ones. A number that is no position (0, 12..15:
// the 14 of Beyond the Basics' kit, the Monastery and TRBiohazard) keeps the routine's
// start values, which are the top left ones: that is the place under the health bar.
//
// Until log 1230 this had margins of its own, measured off two frames of the original
// (logs 417 and the first version of 2026-08-02): 15 units from the side and 18 from the
// top for a corner, "the bar's bottom + 5" for the 14. They met the rule in those two
// games' letters - 18 + the letters' 18 units is the row height's 36 - and missed it in
// others, and the bottom corners were a guess.
static void NGAmmoCounterPlace(const char *text, uint16_t ft, uint8_t size_bits, int32_t *x, int32_t *y, uint16_t *print_flags) {
	const int32_t position = ft & FT_ALIGNMENT_MASK;
	int32_t lines = 1;
	for (const char *c = text; *c; c++) {
		lines += (*c == '\n');
	}
	// The band the letterbox bars take, for a counter CUST_TEXT_ON_FLY_SCREEN lets on while
	// they retreat. While they have a target TRNG's rule puts a text off the screen, an
	// error the port does not repeat (NGPrintLetterboxHeight).
	int32_t band = 0;
	if (const int16_t bars = NGPrintLetterboxHeight()) {
		band = (int32_t)(((double)phd_winheight - 1.0) * (double)bars / 256.0) + 1;
	}
	uint16_t align;
	NGTextPresetPlace(position, lines, band, size_bits != 0, x, y, &align);

	// The FT word's 0x1000 / 0x2000 reach PrintString as its own FF_SMALL /
	// FF_BLINK: the counter's record keeps `FT & 0xf000` (0x100b90b8), and the
	// placement routine (0x1007bee1) keeps 0x3000 of it beside the centre /
	// right-justify bit it sets. No installed game sets either bit (log 901).
	*print_flags = (uint16_t)((ft & (FF_SMALL | FF_BLINK)) | align);
}

// Customize=CUST_SHOW_AMMO_COUNTER, Color, FormatFlags (FT_), BlinkTime,
// SizeCharacter (SC_), ShowCounterFlags (SHOWC_).
//
// The current weapon's ammo, shown while Lara holds a weapon - the manual is
// explicit that it "will only show when Lara holds a weapon". This is NOT the
// stock `tomb4.ammo_counter` readout, which is off by default, draws at the
// bottom-RIGHT, and skips the unlimited case entirely, so it could never have
// produced this.
static void DrawNGAmmoCounter() {
	// T4P_DEBUG_AMMO_COUNTER=1 traces the draw decision; =force also bypasses
	// the "Lara is holding a weapon" gate so the counter can be seen without
	// arming her. It changes no game state - it only skips this function's own
	// early-out. "force" takes test values for the record (log 1230):
	//     force,gun=<1..6>,showc=<hex>,ft=<hex>,sc=<n>,cl=<n>,ammo=<n>
	// gun, showc, ft, sc and cl stand in for the weapon and the record's fields (the
	// counter then shows in a level without one too), ammo for the number.
	const char *dbg = T4P_GETENV("T4P_DEBUG_AMMO_COUNTER");
	const bool dbg_force = dbg && strncmp(dbg, "force", 5) == 0;
	NG_AMMO_COUNTER_SETTINGS counter = ng_ammo_counter;
	if (dbg && strcmp(dbg, "table") == 0)
		NGDebugAmmoCounterTable();
	int32_t gun_type = lara.gun_type;
	int32_t dbg_ammo = INT32_MIN;

	if (dbg) {
		static int32_t traced = 0;
		if ((traced++ % 60) == 0) {
			fprintf(stderr, "AMMO_COUNTER: enabled=%d gun_status=%d gun_type=%d color_cl=%u size_sc=%u showc=%#06x\n",
			        (int32_t)ng_ammo_counter.enabled, (int32_t)lara.gun_status, (int32_t)lara.gun_type,
			        ng_ammo_counter.color_cl, ng_ammo_counter.size_sc, ng_ammo_counter.showc_flags);
			fflush(stderr);
		}
		if (dbg_force && dbg[5] == ',') {
			if (!counter.enabled) {
				counter.enabled = true;
				counter.color_cl = CL_WHITE;
				counter.flags_ft = FT_BOTTOM_CENTER;
				counter.size_sc = 0;
			}
			const char *v;
			if ((v = strstr(dbg, "gun="))) gun_type = atoi(v + 4);
			if ((v = strstr(dbg, "showc="))) counter.showc_flags = (uint16_t)strtoul(v + 6, NULL, 16);
			if ((v = strstr(dbg, "ft="))) counter.flags_ft = (uint16_t)strtoul(v + 3, NULL, 16);
			if ((v = strstr(dbg, "sc="))) counter.size_sc = (uint16_t)atoi(v + 3);
			if ((v = strstr(dbg, "cl="))) counter.color_cl = (uint16_t)atoi(v + 3);
			if ((v = strstr(dbg, "ammo="))) dbg_ammo = atoi(v + 5);
		}
	}

	if (!counter.enabled) {
		return;
	}
	if (!dbg_force && lara.gun_status != LG_READY) {
		return;
	}
	// The torch is not a weapon: it rides gun_type like one, but it has no
	// ammo, and the counter read "Unlimited" while Lara carried it (the
	// default ammo lookup falls through to the pistols' -1). The vanilla HUD
	// makes the same exclusion - see the health bar's `gun_type != 8` gate.
	if (!dbg_force && (gun_type == WEAPON_NONE || gun_type == WEAPON_FLARE || gun_type == WEAPON_TORCH)) {
		return;
	}
	// The counter is the last print of TRNG's pass over its records; unlike them it is never
	// over a fly-by, whatever the level's CUST_TEXT_ON_FLY_SCREEN says (0x100beff8).
	if (!NGTextPassRuns() || bUseSpotCam) {
		return;
	}

	int16_t ammo = dbg_ammo != INT32_MIN ? (int16_t)dbg_ammo : *get_current_ammo_pointer(gun_type);
	char buf[256];

	NGAmmoCounterText(buf, sizeof(buf), gun_type, ammo, counter.showc_flags);
	// TRNG runs the text through its placeholder replacement (0x100bf053), so an ammunition
	// renamed to "... #00C0#" shows a variable.
	const char *text = NGSubstituteVariablePlaceholders(buf);
	if (!text) {
		text = buf;
	}

	// Start from the engine's own glyph scale, not from 1.0. PrintString()
	// derives its scale as DEFAULT_GLYPH_SCALE_/custom_glyph_scale_, and the
	// FT_ factors below are multipliers ON that, not a replacement for it.
	// CharDef is already resolution-proportional (InitFont scales it by
	// phd_winymax/240), so no additional render-surface factor belongs here.
	float scale_w = (float)DEFAULT_GLYPH_SCALE_WIDTH / (float)custom_glyph_scale_width;
	float scale_h = (float)DEFAULT_GLYPH_SCALE_HEIGHT / (float)custom_glyph_scale_height;

	// Size comes from the record's OWN SizeCharacter (SC_) field, not from the
	// FormatFlags word.
	//
	// DECODED 2026-09-07. Log 418 read the DLL's two glyph transforms
	// correctly - its replaced PrintString runs every glyph width through
	// 0x100cd224 and every height through 0x100cd337, both keyed on a flags
	// BYTE at 0x1054d37a, where 0x01 halves the width, 0x04 doubles it, 0x02
	// halves the height, 0x08 doubles it (and 0x10/0x20/0x80 instead multiply
	// by runtime ratio globals). What it got wrong was where that byte comes
	// from: this code fed it the raw FT word. The byte is produced by a
	// 10-entry lookup table at 0x10168818 indexed by the SC_ enum
	// (0x1009e34b: `cl = [eax + 0x10168818]`, stored to 0x1037b657), and the
	// table is exactly the manual's SC_ list:
	//
	//     SC_NORMAL 0 -> 0x00   SC_DOUBLE_WIDTH  4 -> 0x04
	//     SC_HALF_WIDTH  1 -> 0x01   SC_DOUBLE_HEIGHT 5 -> 0x08
	//     SC_HALF_HEIGHT 2 -> 0x02   SC_DOUBLE_SIZE   6 -> 0x0c
	//     SC_HALF_SIZE   3 -> 0x03   (7/8/9 are undocumented: 0x43/0x10/0x80)
	//
	// The FT word's low nibble is the documented POSITION enum (1-11), which
	// is why reading it as size bits was nonsense: Kitten's FT_TOP_RIGHT (5)
	// came out as "halve the width, then double it", and Mists of Avalon's
	// FT_BOTTOM_LEFT (6) as "double the width, halve the height" - the latter
	// drew its "Unlimited Pistol Ammo" four times too wide.
	//
	// Blast radius, swept over every installed script (the games that author
	// CUST_SHOW_AMMO_COUNTER, with the SC_ they ask for):
	//
	//   Kitten Adventure, Louvre   SC_NORMAL      unchanged - bit-identical
	//   OverRaider                 SC_NORMAL      height was halved by FT bit 0x02
	//   Mists of Avalon            SC_HALF_SIZE   width /4  (the report)
	//   Cowboy, Coyote Creek 2     SC_HALF_SIZE   halved in both axes
	//   Monastery, TRBiohazard     SC_HALF_HEIGHT width /2, height /2
	//
	// Three independent width measurements agree with this and one does not.
	// FOR: Mists of Avalon's own reference frame (text width / health-bar
	// width 0.99 there vs 3.76 here - this predicts a 4.0x reduction);
	// TRBiohazard's matched crops (0.456 vs 0.855 - this predicts 2.0x
	// and gives 1.875x); and Kitten, confirmed correct in play and untouched
	// by this. AGAINST: the Monastery frame the retired factors were FITTED to
	// (347x36 measured against a raw 164x34) - closed by log 591: its font is
	// drawn at W/1024 by H/540, and with that the rule gives 345x34.
	//
	// The FT word's own FT_SIZE_* bits (0x0010..0x0800) are deliberately NOT
	// applied here: this record has a dedicated size field, and Mists of
	// Avalon's FT carries FT_SIZE_ATOMIC_CHAR ($0800) on top of SC_HALF_SIZE -
	// applying both would land ~1.7x under its reference, where SC_ alone
	// lands within 6%. `NGSubtitleClassicScale` remains the FT_ path, for text
	// that has no SC_ field of its own.
	//
	// Log 901: the record's size byte is not the table's but the switch of the
	// reader that parsed it (0x1006c19b / 0x1006c2bd - TextFormat='s menu size
	// goes the same way): SC_ 0..6 as above, every other value normal size. The
	// two agree for 0..6, which is all an installed game asks for; SC_ 7 (0x43,
	// "no borders") and 8 / 9 (the ratio globals) can never reach the counter.
	// The parser has already turned an IGNORE into TRNG's fixed values (FT 1,
	// SC 0), so these fields are never IGNORE here.
	const uint16_t counter_ft = counter.flags_ft;
	const uint8_t size_bits = NGSizeByteForTextFormatSC(counter.size_sc);
	if (size_bits & 0x01) scale_w *= 0.5F;
	if (size_bits & 0x04) scale_w *= 2.0F;
	if (size_bits & 0x02) scale_h *= 0.5F;
	if (size_bits & 0x08) scale_h *= 2.0F;

	int32_t x, y;
	uint16_t print_flags;
	NGAmmoCounterPlace(text, counter_ft, size_bits, &x, &y, &print_flags);

	if (dbg) {
		static int32_t placed = 0;
		if ((placed++ % 60) == 0) {
			int32_t text_top = 0, text_bottom = 0;
			const int32_t text_width = GetStringLengthScaled(text, &text_top, &text_bottom, scale_w, scale_h);
			fprintf(stderr, "AMMO_COUNTER: ft=%#06x position=%d flags=%#06x scale=%.4f,%.4f width=%d top=%d bottom=%d row=%d win=%dx%d -> x=%d baseline=%d occupies %d..%d \"",
			        counter_ft, counter_ft & FT_ALIGNMENT_MASK, print_flags, (double)scale_w, (double)scale_h, text_width, text_top, text_bottom,
			        font_height, phd_winxmax, phd_winymax, x, y, y + text_top, y + text_bottom);
			for (const char *c = text; *c; c++) {
				if ((uint8_t)*c >= 0x20 && (uint8_t)*c < 0x7F)
					fputc(*c, stderr);
				else
					fprintf(stderr, "<%u>", (uint32_t)(uint8_t)*c);
			}
			fprintf(stderr, "\"\n");
			fflush(stderr);
		}
	}

	// Colour: TRNG prints the counter with the exe's own PrintString (0x462D00,
	// called at 0x100bf07c) and hands it the record's Color word AS the colour
	// index - a CL_ value is one of tomb4's font shades, as this game paints
	// them (its FLEP palette, game_mod_config.json), and CL_BLINKING_WHITE is
	// shade 1's pulse. An IGNORE is 2 by now, the game's main text colour (log
	// 901; until then this drew shade 0 for it, and an explicit CL_ through slot
	// 9 with NGResolveClColor's approximate RGB). Beyond 8: 9 is this port's
	// subtitle slot, not the exe's dark red, and 10 and up index past the exe's
	// table - those keep the approximation.
	const uint16_t cl = counter.color_cl;
	if (cl <= 8) {
		PrintStringScaled(x, y, (uint8_t)cl, text, print_flags, scale_w, scale_h);
	} else {
		SetNGSubtitleFontColor(NGResolveClColor(cl));
		PrintStringScaled(x, y, 9, text, print_flags, scale_w, scale_h);
	}

	// BlinkTime: TRNG never uses it here. The record's blink byte (+8 of the
	// block at +0x498) is not copied into the text record the counter prints
	// (0x100b9079), and nothing else reads it (log 901).
}

// ===== The FLEP exe-patch HUD counter (AnotherBloodyChristmas) ===============
//
// ABC shows a bare ammo number under the health bar - gold, turning red at low
// ammo - and a MM:SS burn countdown while Lara holds a lit flare. That readout
// is NOT TRNG's CUST_SHOW_AMMO_COUNTER (ABC's script never authors it) and not
// a plugin DLL either: it is a FLEP binary patch baked into the level's
// patches.bin, hooked over DrawGameInfo's GF_TIMER flags load (exe site
// 0x45223d -> trampoline 0x84b320; trampoline bodies live in patches.bin at
// VA - 0x750000). Decoded 2026-08-17 from ABC's patches.bin - the full
// disassembly is in the engineering log.
//
// The patch's rules, mirrored exactly:
//  * weapon in hand (gun_status == LG_READY, not flare/torch): "%d" of the
//    current ammo (same *_type_carried selection as get_current_ammo_pointer;
//    shotgun divided by 6 shells-per-box), and NOTHING when unlimited (-1).
//    Colour index 6 when ammo > 30, colour index 9 (stock red) at <= 30 - FLEP's
//    defaults; both and the limit are the patch's own operands (log 1230:
//    Cleopatra's number is colour 2, white, and was drawn gold here).
//  * lit flare in hand (gun_type == WEAPON_FLARE, flare_age > 0), when the
//    patch's flare half is enabled: "%02d:%02d" of the remaining burn,
//    (lifetime - flare_age + 21) / 30 seconds, always colour 6. The flare
//    path is checked BEFORE the gun_status gate, like the patch does.
//  * position: x = width >> 6, y = height >> 3 - fixed screen fractions, NOT
//    anchored to the health bar (unlike the TRNG counter above).
//
// Detection is general, not level-keyed: the game's own patches.bin is read
// once and checked for this exact hook + trampoline signature, so any game
// shipping the same FLEP patch build gets the counter, and every other game
// is untouched (MatM keeps the stock bytes at the site - verified offline).
// The detection itself lives with the other FLEP exe-patch checks in
// trng_flep_patches.cpp.
static void DrawFLEPHudCounter() {
	NG_FLEP_EXE_PATCHES *flep = NGFlepExePatches();
	if (!flep->hud_ammo_counter)
		return;

	char buf[16];
	uint8_t color = flep->hud_ammo_color;

	if (lara.gun_type == WEAPON_FLARE) {
		// Checked before the gun_status gate, exactly like the patch: the
		// countdown shows whenever the lit flare is the hand item.
		if (!flep->hud_flare_timer || lara.flare_age <= 0)
			return;
		// The patch reads the engine's own lifetime constant out of the exe
		// (900 in ABC); ours lives in the per-level flare config.
		int32_t lifetime = get_game_mod_level_flare_info(gfCurrentLevel)->flare_lifetime_in_ticks;
		int32_t remaining = lifetime - lara.flare_age + 21;
		if (remaining < 0)
			remaining = 0;   // the patch wraps modulo a day here; clamp instead
		int32_t seconds = remaining / 30;
		snprintf(buf, sizeof(buf), "%02d:%02d", seconds / 60, seconds % 60);
		color = flep->hud_flare_color;
	} else {
		if (lara.gun_type == WEAPON_NONE || lara.gun_type == WEAPON_TORCH)
			return;
		if (lara.gun_status != LG_READY)
			return;
		int16_t ammo = *get_current_ammo_pointer(lara.gun_type);
		if (ammo == -1)
			return;   // unlimited: the patch draws nothing at all
		if (lara.gun_type == WEAPON_SHOTGUN)
			ammo /= 6;
		snprintf(buf, sizeof(buf), "%d", ammo);
		if (ammo <= flep->hud_ammo_low_limit)
			color = flep->hud_ammo_low_color;
	}
	// The patch's colour 9 has the STOCK gradient {128,0,0}->{64,0,0}, a red. Our
	// slot 9 is repurposed for the NG subtitle colour override (see text.cpp), but
	// slot 3 carries that identical stock red, so use it.
	if (color >= 9)
		color = 3;

	// Engine base scale only - no hud_scale here, unlike DrawNGAmmoCounter.
	// That counter matched a reference drawn by TRNG's own text module; this
	// one goes through the STOCK PrintString, whose glyphs the original
	// renders visibly smaller (the reference frames' digits measure
	// ~2.5-3.0% of the window height; our base lands at 2.2% and the 2.25x
	// hud_scale overshoots to 5.1%). The remaining factor is measured below.
	float scale_w = (float)DEFAULT_GLYPH_SCALE_WIDTH / (float)custom_glyph_scale_width;
	float scale_h = (float)DEFAULT_GLYPH_SCALE_HEIGHT / (float)custom_glyph_scale_height;
	// Measured against the two reference frames (digit height / window height:
	// 28/1110 and 33/1090, averaging ~2.8%) vs our unscaled base (~2.2%).
	const float flep_counter_scale = 1.25F;
	scale_w *= flep_counter_scale;
	scale_h *= flep_counter_scale;

	PrintStringScaled(phd_winwidth >> 6, phd_winymax >> 3, color, buf, 0, scale_w, scale_h);
}

void DrawGameInfo(int32_t timed) {
	int32_t flash_state, seconds, length, btm;
	int16_t ammo;
	char buf[80];

	if (const char* dbg = T4P_GETENV("T4P_DEBUG_CUST_BAR")) {
		static uint32_t dbg_calls = 0;
		if ((dbg_calls++ % 60) == 0) {
			fprintf(stderr, "DrawGameInfo: gc=%u camera_frozen=%d playing_cutseq=%d disable_lara_control=%d use_spotcam=%d gamemode=%d gfCurrentLevel=%d\n",
			        (uint32_t)GlobalCounter, camera_frozen, GLOBAL_playing_cutseq, bDisableLaraControl, bUseSpotCam, gfGameMode, gfCurrentLevel);
			fflush(stderr);
		}
	}

	// T4P_DEBUG_PRINT_TEST_STRING="<x>:<y>:<text>" - draw one string with
	// PrintString every frame, x / y in thousandths of the window, centred.
	// "%XX" in the text is the byte XX, so "caf%E9 %93x%94 %83" tests what a
	// game's font and TRNG's string conversion make of a character (log 760).
	if (const char* test = T4P_GETENV("T4P_DEBUG_PRINT_TEST_STRING")) {
		int32_t tx = 500, ty = 500, consumed = 0;
		if (sscanf(test, "%d:%d:%n", &tx, &ty, &consumed) >= 2 && consumed > 0) {
			char text[256];
			size_t n = 0;
			for (const char* c = test + consumed; *c && n < sizeof(text) - 1; c++) {
				unsigned value = 0;
				if (*c == '%' && sscanf(c + 1, "%2x", &value) == 1 && c[1] && c[2]) {
					text[n++] = (char)value;
					c += 2;
				} else
					text[n++] = *c;
			}
			text[n] = 0;
			// T4P_DEBUG_PRINT_TEST_SIZE_BYTE=<hex> - TRNG's text-size byte for
			// this string: 01 / 02 half width / height, 04 / 08 double, 40 no
			// accent marks (43 = SC_ 7). Unset, the plain menu print.
			if (const char* size = T4P_GETENV("T4P_DEBUG_PRINT_TEST_SIZE_BYTE")) {
				const uint32_t bits = (uint32_t)strtoul(size, NULL, 16);
				float sw = (float)DEFAULT_GLYPH_SCALE_WIDTH / (float)custom_glyph_scale_width;
				float sh = (float)DEFAULT_GLYPH_SCALE_HEIGHT / (float)custom_glyph_scale_height;
				if (bits & 0x01) sw *= 0.5F;
				if (bits & 0x04) sw *= 2.0F;
				if (bits & 0x02) sh *= 0.5F;
				if (bits & 0x08) sh *= 2.0F;
				PrintNoAccentMarksScope no_marks((bits & NG_TEXT_SIZE_NO_BORDERS) != 0);
				PrintStringScaled(phd_winwidth * tx / 1000, (phd_winymax + 1) * ty / 1000, 0, text, FF_CENTER, sw, sh);
			} else
				PrintString(phd_winwidth * tx / 1000, (phd_winymax + 1) * ty / 1000, 0, text, FF_CENTER);
			// Once: the string's size as the engine measures it (log 980), to
			// set against a screenshot or a prediction - plain print only.
			static bool test_string_measured = false;
			if (!test_string_measured && !T4P_GETENV("T4P_DEBUG_PRINT_TEST_SIZE_BYTE")) {
				test_string_measured = true;
				int32_t top = 0, bottom = 0;
				const int32_t width = GetStringLength(text, &top, &bottom);
				fprintf(stderr, "PRINT_TEST_STRING: window %dx%d, width %d px, top %d, bottom %d (height %d px)\n",
				        phd_winwidth, phd_winheight, width, top, bottom, bottom - top);
				fflush(stderr);
			}
		}
	}

	if (camera_frozen)
		return;

	// TRNG vertical scrolling text (flipeffects 201/205) and its "wait Escape"
	// prompt - in-game notes and the end-of-adventure credits roll. See
	// trng_vscroll.h.
	//
	// OUTSIDE the HUD gate below: a scroll rests and goes with TRNG's other texts. A
	// credits roll is read over a fly-by that takes the controls (TRBiohazard, The Cursed
	// Conundrum, Another Bloody Christmas), and each of those levels says so with
	// CUST_TEXT_ON_FLY_SCREEN.
	if (NGTextPassRuns())
		NGDrawVerticalScroll();
	NGDrawWaitEscapePrompt();

	// TRNG's pop-up image, outside the HUD gate too (log 1014): TRNG draws it from
	// its own overlay pass with its own tests - hidden under a fixed camera unless
	// IF_OVER_FIXED_CAMERA, in a flyby unless IF_OVER_FLYBY, behind the inventory,
	// pause, Load / Save list and diary, and nothing else. Inside the gate it was
	// hidden in every flyby (Movement At The Monastery's four IF_OVER_FLYBY
	// pictures included) and whenever a flyby took Lara's control, while its time
	// ran on.
	NGDrawPopupImage();

	// An open diary is a full-screen page and TRNG's runs a frame loop of its own (1.3.0.7
	// 0x100245d0): no bar, counter or pickup lies on it. Requiem's Windows frame and walkthrough
	// show a bare page; here the bars went with log 626, texts and sprites with 672, the rest - dash and
	// enemy bar, the ammo counters, the timer - with log 1227. Drawn in a fly-by too, as there.
	if (gfGameMode != GF_GAME_MODE_TITLE)
		NGDiaryDraw();
	// AkyVMix02's three rest too, the port's ruling (log 1256): in the original they lie on the page, drawn
	// once per page (its diary calls S_OutputPolyList, and the plugin's draw routine hangs on that without a
	// test) and standing still. Their fades and drops count where they are drawn: they go on afterwards.
	if (NGDiaryIsOpen())
		return;

	// The exe's HUD and TRNG's records (custom bars, sprites) rest by tests of their own -
	// NGHudRests here, NGRecordRuns in the records' own drawing: behind a fly-by, as long
	// as the letterbox bars draw back, the health bar is there again and the records wait.
	const bool hud = !NGHudRests();

	if (hud) {
		flash_state = FlashIt();
		DrawHealthBar(flash_state);
		TrepBarFrame();   // TREP's extra bar (exe 0x4521F3 in AoD Redux, log 785)
		DrawAirBar(flash_state);
		// TRNG's own bars rest while Lara burns, and while a script makes her invulnerable -
		// the same flag (1.3.0.7 0x100bf604).
		if (!lara.burn) {
			DrawNGColdBar(flash_state);
			DrawNGDamageBar(flash_state);
			NGCustomBarDrawBoatFuel();
		}
	}

	// TRNG's four script-driven bars (BAR_CUSTOM1..4), and a plugin's beside them. Drawn
	// with the engine's own bars rather than with the other TRNG HUD pieces below, because
	// that is what they are - MatM's boss health bar is one.
	NGCustomBarDraw();

	if (hud) {
		// Plugin_AkyVMix03's texts and pictures beside its enemy bars (log 896).
		NGAkyVMix03DrawEnemyBarExtras();
		DrawPickups();
		if (!T4P_GETENV("T4P_DEBUG_DISABLE_MEDITATION_CARD")) {
			NGDrawCardImage();
			NGDrawMeditationLevelCard();
		}

		// AkyVMix02's on-screen text panels (its flipeffect 591) - this level's
		// "Bells n/9" counter and objective banners. See trng_akyvmix.h. Hidden in
		// any fly-by: the port's choice, ruled (logs 53, 1032).
		if (!bUseSpotCam) {
			NGAkyVMix02DrawPanels();
			NGAkyVMix02DrawSpriteOverlays();
			NGAkyVMix02DrawLensDrops();
		}
	}

	NGDrawShowSprites();

	if (hud) {
		{
			// FBAR_DRAW_ALWAYS on the dash bar: a full bar is drawn as 119.
			int32_t dash = DashTimer;

			if (dash >= 120 && NGBarDrawAlways(BAR_DASH))
				dash = 119;

			if (dash < 120)
				S_DrawDashBar(100 * dash / 120);
		}

		if (lara.target) {
			if (tomb4.enemy_bars && lara.target->hit_points > 0) {
				if (lara.target->object_number == T4PlusGetLaraDoubleSlotID())
					S_DrawEnemyBar(lara_item->hit_points / 10);
				else if (lara.target->object_number == SKELETON)
					S_DrawEnemyBar(100);
				else if (lara.target->object_number == HORSEMAN) {
					if (lara.target->dynamic_light)
						S_DrawEnemyBar(100 * lara.target->hit_points / 100);
					else
						S_DrawEnemyBar(100 * lara.target->hit_points / objects[lara.target->object_number].hit_points);
				} else
					S_DrawEnemyBar(100 * lara.target->hit_points / objects[lara.target->object_number].hit_points);
			}
		}

		if (gfLevelFlags & GF_TIMER && savegame.Level.Timer && savegame.Level.Timer < 108000) {
			seconds = savegame.Level.Timer / 30;
			sprintf(buf, "%.2d:%.2d:%.2d", seconds / 60, seconds % 60, (334 * (savegame.Level.Timer % 30)) / 100);
			PrintString(phd_winwidth >> 1, font_height, 0, buf, FF_CENTER);
		}

		// TRNG's Customize=CUST_SHOW_AMMO_COUNTER readout. Independent of the
		// stock counter below: different feature, different placement, and this
		// one also covers the unlimited case.
		DrawNGAmmoCounter();

		// The parallel bars' charge bar and turn counter (CUST_PARALLEL_BARS).
		NGParallelBarsDrawHud();

		// The FLEP exe-patch counter (ammo number + flare burn countdown),
		// for games whose patches.bin ships that patch - see its decode above.
		DrawFLEPHudCounter();

		if (tomb4.ammo_counter) {
			if (lara.gun_status == LG_READY) {
				ammo = *get_current_ammo_pointer(lara.gun_type);

				if (ammo != -1) {
					if (lara.gun_type == WEAPON_SHOTGUN)
						ammo /= 6;

					sprintf(buf, "%i", ammo);
					length = GetStringLength(buf, 0, &btm);
					PrintString(LaserSight ? phd_centerx + 30 : (phd_winxmax - length - 80), phd_winymax - btm - 70, 0, buf, 0);
				}
			}
		}

		// The ammunition the weapon key has changed to (specific/input.cpp): a second and
		// a half of the game's time. It counted drawn frames, several to a game frame
		// here, so it was gone before it could be read (log 1042).
		if (ammo_change_until > GlobalCounter && ammo_change_until <= GlobalCounter + 45)
			PrintString(phd_winwidth >> 1, font_height, 5, ammo_change_buf, FF_CENTER);
	}
}

void DrawHealthBar(int32_t flash_state) {
	static int32_t old_hitpoints;
	int32_t hitpoints;

	hitpoints = lara_item->hit_points;

	if (hitpoints < 0)
		hitpoints = 0;
	else if (hitpoints > 1000)
		hitpoints = 1000;

	if (old_hitpoints != hitpoints) {
		old_hitpoints = hitpoints;
		health_bar_timer = 40;
	}

	if (health_bar_timer < 0)
		health_bar_timer = 0;

	// Customize=CUST_BAR with FBAR_DRAW_ALWAYS on the health bar (Kitten
	// Adventure): TRNG keeps this counter at 2, so the bar never goes away.
	if (NGBarDrawAlways(BAR_HEALTH) && health_bar_timer < 2)
		health_bar_timer = 2;

	// FLEP "Enable GAME OVER" (log 741): the patch sits at the entry of
	// S_DrawHealthBar (0x47B590) and prints the label whenever that is called
	// with Lara dead and the flash phase on - a dead Lara has 0 hit points, so
	// the bar is drawn every frame and the label blinks with it.
	if (NGFlepExePatches()->game_over_string && lara_item->hit_points <= 0 && flash_state == 1)
		PrintString(phd_winwidth >> 1, phd_winymax >> 1, 3, GetCustomStringForTextID(NGFlepExePatches()->game_over_string), FF_CENTER);

	if (hitpoints <= 250) {
		if (flash_state)
			S_DrawHealthBar(hitpoints / 10);
		else
			S_DrawHealthBar(0);
	} else if (health_bar_timer > 0 || lara.gun_status == LG_READY && lara.gun_type != 8 || lara.poisoned >= 256)
		S_DrawHealthBar(hitpoints / 10);

	if (PoisonFlag)
		PoisonFlag--;
}

// TRNG damage-room bar (script Damage= command). Its name is a screen text of its own
// (NGShowRoomBarName, gameflow.cpp).
//
// TRNG draws the bar while its state says "shown", or always under the CUST_BAR
// flag FBAR_DRAW_ALWAYS, at the percentage the record holds; in the second half
// of a blink the COLOUR is inverted (DLL 1.3.0.7 0x100bf688 .. 0x100bf6ee). Until
// log 912 the port blanked the bar in the rhythm of the health bar's flash.
void DrawNGDamageBar(int32_t flash_state) {
	(void)flash_state;

	if (!(ng_damage_bar.state & NG_RBS_SHOWN) && !NGBarDrawAlways(BAR_DAMAGE))
		return;

	NG_DAMAGE_SETUP *setup = &current_damage_room_setup;
	int32_t pos = NGRoomBarPercent(&ng_damage_bar, setup);
	uint32_t rgb = setup->bar_color;

	if (ng_damage_bar.state & NG_RBS_BLINK_PHASE)
		rgb ^= 0x00ffffff;

	// A CUST_BAR's own colour 1 takes the place of either (0x100bf1db, log 1049).
	if (setup->has_bar_rgb1)
		rgb = setup->bar_rgb1;

	uint32_t rgb2 = setup->bar_rgb2;
	NGAkyVMix03BarFill(7, &rgb);   // AkyVMix03's flipeffect 605 (log 1309)
	NGAkyVMix03BarBack(7, &rgb2);
	S_DrawNGDamageBar(pos, rgb, rgb2, setup->org_x, setup->org_y, setup->size_x, setup->size_y,
	                  setup->slider ? &setup->slider_mask : nullptr);
}

// TRNG cold-water freeze bar, stacked under the oxygen bar (script Damage=
// DMG_COLD_WATER command, or the pink 10s default for any cold water room).
// Drawn as DrawNGDamageBar.
void DrawNGColdBar(int32_t flash_state) {
	(void)flash_state;

	if (!(ng_cold_bar.state & NG_RBS_SHOWN) && !NGBarDrawAlways(BAR_COLD))
		return;

	NG_DAMAGE_SETUP *setup = &current_cold_water_setup;
	int32_t pos = NGRoomBarPercent(&ng_cold_bar, setup);
	uint32_t rgb = setup->bar_color;

	if (ng_cold_bar.state & NG_RBS_BLINK_PHASE)
		rgb ^= 0x00ffffff;

	if (setup->has_bar_rgb1)
		rgb = setup->bar_rgb1;

	uint32_t rgb2 = setup->bar_rgb2;
	NGAkyVMix03BarFill(8, &rgb);
	NGAkyVMix03BarBack(8, &rgb2);
	S_DrawNGColdBar(pos, rgb, rgb2, setup->org_x, setup->org_y, setup->size_x, setup->size_y,
	                setup->slider ? &setup->slider_mask : nullptr);
}

void DrawAirBar(int32_t flash_state) {
	int32_t air;
	const NG_FLEP_EXE_PATCHES *flep = NGFlepExePatches();

	if (gfLevelFlags & flep->lara_air_exempt_level_flag)
		return;

	// TRNG's patch 0x16 (DLL 0x100d3ec9): FBAR_DRAW_ALWAYS first - on a vehicle
	// too; then no bar on a vehicle; under water or on the surface; or in a
	// swamp deeper than 710, which is where patch 0x22 starts taking air (the
	// port asked "air below full", the same moment). Log 836.
	bool show;

	if (NGBarDrawAlways(BAR_AIR))
		show = true;
	else if (lara.vehicle != NO_ITEM && !IsOnSubmarine())   // FLEP's DrawAirBarSub, 0x4521F9: her air counts there
		show = false;
	else if (lara.water_status == LW_UNDERWATER || lara.water_status == LW_SURFACE)
		show = true;
	else if (ng_script_is_trng)
		show = lara.water_surface_dist < -710 && T4PlusIsRoomSwamp(&room[lara_item->room_number]);
	else
		show = T4PlusIsRoomSwamp(&room[lara_item->room_number]) && lara.air < DEFAULT_LARA_MAX_OXYGEN;

	if (show) {
		air = lara.air;

		if (air < 0)
			air = 0;
		else if (air > flep->lara_air_max)
			air = flep->lara_air_max;

		if (air <= 450) {
			if (flash_state)
				S_DrawAirBar(100 * air / flep->lara_air_max);
			else
				S_DrawAirBar(0);
		} else
			S_DrawAirBar(100 * air / flep->lara_air_max);
	}
}

void InitialisePickUpDisplay() {
	for (int32_t i = 0; i < 8; i++) {
		pickups[i].life = -1;
	}

	PickupX = GetFixedScale(128);
	FullPickupX = PickupX;
	PickupVel = 0;
	CurrentPickup = 0;
	NGCinvPickupReset();
}

void DrawPickups() {
	DISPLAYPU* pu;
	int32_t lp;

	// ClassicInventory presents pickups itself (NGCinvDrawPickups, fed from
	// this same queue) — the stock slide-in animation and life countdown must
	// not consume the entries meanwhile.
	if (NGCinvActive())
		return;

	pu = &pickups[CurrentPickup];

	if (pu->life > 0) {
		if (PickupX > 0)
			PickupX += -PickupX >> 3;
		else
			pu->life--;
	} else if (!pu->life) {
		if (PickupX < FullPickupX) {
			if (PickupVel < FullPickupX >> 3)
				PickupVel++;

			PickupX += PickupVel;
		} else {
			pu->life = -1;
			PickupVel = 0;
		}
	} else {
		for (lp = 0; lp < 8; lp++) {
			if (pickups[CurrentPickup].life > 0)
				break;

			CurrentPickup++;
			CurrentPickup &= 7;
		}

		if (lp == 8)
			CurrentPickup = 0;
	}
}

void AddDisplayPickup(int16_t object_number) {
	T4ShowObjectPickup(object_number, MAX_PICKUP_DISPLAYABLE_LIFETIME); // TRLE
	DEL_picked_up_object(object_number);
}

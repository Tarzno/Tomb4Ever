#include "../../tomb4/pch.h"

#include "trng_savegame_panel.h"
#include "trng.h"
#include "trng_script_parser.h"
#include "trng_savegame_shot.h"
#include "trng_savegame.h"
#include "trng_default_font.h"
#include "trng_diary.h"

#include "../control.h"
#include "../gameflow.h"
#include "../text.h"
#include "../sound.h"
#include "../../specific/LoadSave.h"
#include "../../specific/input.h"
#include "../../specific/3dmath.h"
#include "../../specific/trng_background.h"
#include "../../specific/trng_ttf_font.h"

#include <ctime>

// TRNG `SavegamePanel=` - a level's own load/save screen.
//
// WHERE THE NUMBERS COME FROM. Everything below that is not a judgement call is
// transcribed from `Tomb_NextGeneration.dll` (Mists of Avalon's copy), reached
// from two anchors: the error string "ERROR in SavegamePanel: unvalid SPL_
// value" at 0x1015fde8, referenced by the setup routine at 0x100531ac, and the
// eleven ()-placeholder literals at 0x1015fe1c.., referenced one per handler by
// the info-frame formatter at 0x100538fa...0x10053d6c.
//
// The setup routine validates the layout (0x10053175: `> 7` or `== 0` is the
// error above, so a bad SPL_ leaves the classic screen), then copies three
// 16-byte rows out of three 8-row tables indexed by it, and hands each to the
// SAME per-mille converter the diary uses (0x100221f1, via the thunk at
// 0x1000244b - see trng_diary.cpp, which decoded it first). It then turns each
// {x, y, w, h} into {x, y, x2, y2} by adding x to w and y to h (0x100532c4).

namespace {

// The three frame tables, transcribed from 0x1015cc38 / 0x1015ccb8 / 0x1015cd38
// (they are contiguous, 0x80 bytes apart, and the weapon-name id table at
// 0x1015cdb8 immediately follows the third - which is how we know there is no
// fourth frame, i.e. the panel TITLE is not frame-driven; see DrawTitle below).
//
// Which table is which comes from the CONSUMER cross-checked against the
// manual's prose for all seven layouts, not from their order in memory - the
// diary's three tables sit 16 bytes apart and picking the wrong one made every
// layout look mirrored (log 534). All seven read exactly as documented:
//
//   1 SPL_LEFT_IMAGE_RIGHT_INFO    image top-left, info right of it, list below
//   2 SPL_LEFT_IMAGE_BOTTTOM_INFO  image top-left, info under it, list at right
//   3 SPL_LEFT_IMAGE_NO_INFO       image top-left, no info, list bottom half
//   4 SPL_RIGHT_IMAGE_LEFT_INFO    image top-right, info left of it, list below
//   5 SPL_RIGHT_IMAGE_BOTTOM_INFO  image top-right, info under it, list at left
//   6 SPL_RIGHT_IMAGE_NO_INFO      image top-right, no info, list bottom half
//   7 SPL_CENTRAL_IMAGE            image centred top, no info, list bottom half
//
// Row 0 is the invalid layout and is never reached. Units are per-mille of the
// screen: x/w scale by its WIDTH, y/h by its HEIGHT.
const int32_t NG_SPL_FRAME_IMAGE[8][4] = {
	{  -1,  -1,  -1,  -1},
	{  40, 100, 380, 423},
	{  34, 105, 455, 454},
	{  40, 100, 437, 423},
	{ 581, 102, 382, 421},
	{ 514, 105, 453, 453},
	{ 526, 103, 434, 415},
	{ 249,  85, 506, 479},
};
const int32_t NG_SPL_FRAME_INFO[8][4] = {
	{  -1,  -1,  -1,  -1},
	{ 451, 113, 494, 391},
	{  39, 597, 444, 366},
	{  -1,  -1,  -1,  -1},   // SPL_LEFT_IMAGE_NO_INFO
	{  49, 103, 506, 415},
	{ 518, 597, 447, 369},
	{  -1,  -1,  -1,  -1},   // SPL_RIGHT_IMAGE_NO_INFO
	{  -1,  -1,  -1,  -1},   // SPL_CENTRAL_IMAGE
};
const int32_t NG_SPL_FRAME_LIST[8][4] = {
	{  -1,  -1,  -1,  -1},
	{  45, 568, 902, 390},
	{ 525, 113, 438, 850},
	{  46, 567, 904, 390},
	{  50, 567, 903, 397},
	{  36, 117, 441, 846},
	{  51, 570, 902, 393},
	{  51, 612, 902, 356},
};

// The list is built as ONE string, its rows joined with "\r\n" (0x1015ff74)
// (0x100541a1) - but it is NOT drawn as one block, which is where an earlier
// reading of this went wrong. The DRAW routine (0x1005350a) splits it again and
// gives each row a rect of its own, and that rect is where the pitch comes from:
//
//     pitch = (list_frame_y2 - list_frame_y1) / NumberOfVisibleSave  (0x1005353b)
//     the block starts 2/3 of a pitch ABOVE the frame                (0x10053562)
//     row i is drawn into [top + (i+1)*pitch, + pitch]               (0x10053609)
//
// so the rows are spread over the WHOLE frame whatever the font size, and the
// selected row's inverted bar is exactly one pitch tall. Each row is a
// DrawTextA into that rect with flags 0xa50 = DT_NOPREFIX|DT_EXTERNALLEADING|
// DT_EXPANDTABS|DT_WORDBREAK (built at 0x100236b5) - no DT_VCENTER, so the text
// is TOP-aligned in its rect. This is what the manual's warning about picking
// NumberOfVisibleSave to fit is really about.
//
// The row itself is "%03d %-34s" when the list frame is at least 900 per-mille
// wide and "%03d %-23s" otherwise (0x100540ba compares the frame width against
// 0x384 = 900), and unless SPF_NO_TIME_IN_LIST is set the game time is appended
// as " %d %s %02d:%02d:%02d" - days, the word from string id 190, h:m:s
// (0x10054105/0x10054166).
#define NG_SPL_WIDE_LIST_PERMILLE 900

int32_t ng_panel_selection = 0;
int32_t ng_panel_scroll_top = 0;

const NG_WINDOWS_FONT *PanelFont(uint16_t font_id) {
	if (font_id >= MAX_NG_WINDOWS_FONTS) {
		return nullptr;
	}
	const NG_WINDOWS_FONT *font = &current_windows_fonts[font_id];
	return font->size_font ? font : nullptr;
}

// Sizes are authored against TRNG's 1024x768 reference screen, the same
// convention every other WindowsFont consumer here uses.
int32_t PanelFontPixelSize(const NG_WINDOWS_FONT *font, int32_t fallback) {
	if (!font) {
		return fallback;
	}
	int32_t size = (int32_t)((int64_t)font->size_font * phd_winheight / 768);
	return size < 8 ? 8 : size;
}

// A WindowsFont's colour is a ColorRGB= record id, NOT a CL_ palette index -
// those are two different script namespaces, and only the latter is repainted
// per game by FLEP (see docs/text-rendering.md).
uint32_t PanelFontColor(const NG_WINDOWS_FONT *font, uint32_t fallback) {
	return font ? font->text_rgb : fallback;
}

// Arms the one-shot TrueType style/face for the next NGPrintTrueTypeString from
// a WindowsFont record, and reports the FF_ alignment it asks for. The record's
// name need not resolve - an Office face the machine lacks - which is exactly
// the case NGSetTrueTypeWindowsFontFace's fixed-pitch fallback exists for.
uint16_t ArmFont(const NG_WINDOWS_FONT *font) {
	const char *face = nullptr;
	uint16_t wff = 0;
	uint16_t align = 0;

	if (font) {
		wff = font->windows_font_flags;
		if (font->window_font_name != 0xffff) {
			face = NGGetString((int16_t)font->window_font_name);
		}
		if (wff & NG_WFF_CENTER_ALIGN) {
			align = FF_CENTER;
		} else if (wff & NG_WFF_RIGHT_ALIGN) {
			align = FF_RJUSTIFY;
		}
	}

	NGNoteUprightTurnedFont(font, "the savegame panel");
	NGSetTrueTypeStyle(NGWindowsFontBold(wff), (wff & NG_WFF_ITALIC) != 0, false, false, 0.0F);
	NGSetTrueTypeWindowsFontFace(face, wff);
	return align;
}

// The x a string with this alignment should be printed at, inside a frame.
int32_t AlignedX(int32_t frame_x, int32_t frame_w, uint16_t align) {
	if (align & FF_CENTER) {
		return frame_x + frame_w / 2;
	}
	if (align & FF_RJUSTIFY) {
		return frame_x + frame_w;
	}
	return frame_x;
}

void PrintPanelString(int32_t x, int32_t y, uint32_t color, int32_t size,
                      const NG_WINDOWS_FONT *font, const char *raw_text, uint16_t align) {
	const std::string shown = NGWindowsFontRecordText(font, raw_text);
	const char *text = shown.c_str();
	ArmFont(font);
	if (!NGPrintTrueTypeString(x, y, color, size, text, align)) {
		// The TrueType path refuses any byte outside the baked ASCII range, and
		// a level's own level names reach it easily. Falling back to the classic
		// font keeps the row readable rather than dropping it.
		PrintString(x, y, 6, text, align);
	}
}

// Tabs are how the manual's own worked example aligns the information frame
// ("Found Secrets<TAB>(SECRETS)"), and Mists of Avalon's format string uses
// them throughout. Neither text renderer here understands one, so expand to the
// next 8-column stop - which is what the fixed-pitch font the manual recommends
// for this frame (and which MoA's info font actually requests, WFF flags 0x0480
// = FORCE_FIXED_PITCH + LEFT_ALIGN) makes line up.
void AppendExpandingTabs(char *out, size_t out_size, size_t *len, const char *src, size_t src_len) {
	size_t column = 0;
	// Count back to the start of the current line so the stops are per-line.
	for (size_t i = *len; i > 0 && out[i - 1] != '\n'; i--) {
		column++;
	}

	for (size_t i = 0; i < src_len && *len + 1 < out_size; i++) {
		char c = src[i];
		if (c == '\r') {
			continue;
		}
		if (c == '\t') {
			size_t stop = (column / 8 + 1) * 8;
			while (column < stop && *len + 1 < out_size) {
				out[(*len)++] = ' ';
				column++;
			}
			continue;
		}
		out[(*len)++] = c;
		column = (c == '\n') ? 0 : column + 1;
	}
	out[*len] = 0;
}

void AppendText(char *out, size_t out_size, size_t *len, const char *text) {
	AppendExpandingTabs(out, out_size, len, text, strlen(text));
}

// tomb4's own metres conversion, as the statistics screen uses it.
#define NG_UNITS_PER_METRE 419

// The six `*_type_carried` bytes TRNG walks for (WEAPONS), and the string each
// resolves to. The DLL reads its ids out of a word table at 0x1015cdb8
// (54, 53, 55, 58, 60, 56); those are language-file indices whose names line up
// exactly with these TXT_ ids, and it joins the present ones with ", "
// (0x1015fe80) testing only bit 0 of each byte (0x10053ae4).
const int32_t NG_PANEL_WEAPON_TEXT[6] = {
	TXT_Pistols, TXT_Uzi, TXT_Shotgun, TXT_Crossbow, TXT_Grenade_Gun, TXT_Revolver,
};

void AppendWeaponList(char *out, size_t out_size, size_t *len, const LEGACY_SAVEFILE_INFO *save) {
	bool first = true;
	for (int32_t i = 0; i < 6; i++) {
		if (!(save->weapons_carried[i] & 1)) {
			continue;
		}
		if (!first) {
			AppendText(out, out_size, len, ", ");
		}
		AppendText(out, out_size, len, GetFixedStringForTextID(NG_PANEL_WEAPON_TEXT[i]));
		first = false;
	}
}

struct NGPanelPlaceholder {
	const char *name;
	int32_t id;
};

enum {
	PH_LEVEL_NAME, PH_SAVE_NUMBER, PH_SECRETS, PH_L_PACKS, PH_S_PACKS, PH_FLARES,
	PH_WEAPONS, PH_GAME_TIME, PH_DATE_TIME, PH_KM_DISTANCE, PH_METERS_DISTANCE,
};

// Longest name first is not required - the scan matches the whole "(NAME)".
const NGPanelPlaceholder NG_PANEL_PLACEHOLDERS[] = {
	{"(LEVEL-NAME)",      PH_LEVEL_NAME},
	{"(SAVE-NUMBER)",     PH_SAVE_NUMBER},
	{"(SECRETS)",         PH_SECRETS},
	{"(L-PACKS)",         PH_L_PACKS},
	{"(S-PACKS)",         PH_S_PACKS},
	{"(FLARES)",          PH_FLARES},
	{"(WEAPONS)",         PH_WEAPONS},
	{"(GAME-TIME)",       PH_GAME_TIME},
	{"(DATE-TIME)",       PH_DATE_TIME},
	{"(KM-DISTANCE)",     PH_KM_DISTANCE},
	{"(METERS-DISTANCE)", PH_METERS_DISTANCE},
};

void AppendPlaceholder(char *out, size_t out_size, size_t *len, int32_t id,
                       const LEGACY_SAVEFILE_INFO *save) {
	char num[128];
	uint32_t metres = save->distance / NG_UNITS_PER_METRE;

	switch (id) {
	case PH_LEVEL_NAME:
		AppendText(out, out_size, len, save->name);
		break;
	case PH_SAVE_NUMBER:
		snprintf(num, sizeof(num), "%d", save->num);
		AppendText(out, out_size, len, num);
		break;
	case PH_SECRETS:
		snprintf(num, sizeof(num), "%d", (int32_t)save->secrets);
		AppendText(out, out_size, len, num);
		break;
	case PH_L_PACKS:
		snprintf(num, sizeof(num), "%d", (int32_t)save->num_large_medipack);
		AppendText(out, out_size, len, num);
		break;
	case PH_S_PACKS:
		snprintf(num, sizeof(num), "%d", (int32_t)save->num_small_medipack);
		AppendText(out, out_size, len, num);
		break;
	case PH_FLARES:
		snprintf(num, sizeof(num), "%d", (int32_t)save->num_flares);
		AppendText(out, out_size, len, num);
		break;
	case PH_WEAPONS:
		AppendWeaponList(out, out_size, len, save);
		break;
	case PH_GAME_TIME:
		// The same " %d %s %02d:%02d:%02d" the list rows use (0x1015fe90).
		snprintf(num, sizeof(num), "%d %s %02d:%02d:%02d", save->days,
		         GetFixedStringForTextID(TXT_days), save->hours, save->minutes, save->seconds);
		AppendText(out, out_size, len, num);
		break;
	case PH_DATE_TIME: {
		// "%02d/%02d/%04d (%02d:%02d:%02d)" at 0x1015feb4 - the manual's own
		// DD/MM/YYYY. The value is the slot FILE's modification time; TRNG
		// stores it in the save, but the file's own timestamp is the same fact
		// and needs no format change.
		if (save->modified_time) {
			time_t t = (time_t)save->modified_time;
			struct tm lt;
			localtime_r(&t, &lt);
			snprintf(num, sizeof(num), "%02d/%02d/%04d (%02d:%02d:%02d)",
			         lt.tm_mday, lt.tm_mon + 1, lt.tm_year + 1900,
			         lt.tm_hour, lt.tm_min, lt.tm_sec);
		} else {
			num[0] = 0;
		}
		AppendText(out, out_size, len, num);
		break;
	}
	case PH_KM_DISTANCE:
		snprintf(num, sizeof(num), "%u", metres / 1000);
		AppendText(out, out_size, len, num);
		break;
	case PH_METERS_DISTANCE:
		snprintf(num, sizeof(num), "%u", metres % 1000);
		AppendText(out, out_size, len, num);
		break;
	default:
		break;
	}
}

// Expand the InfoFormatString NG string for one slot. An unrecognised "(...)"
// is copied through verbatim, which is what the DLL does too - it only ever
// searches for the eleven names it knows.
void BuildInfoText(const char *format, const LEGACY_SAVEFILE_INFO *save, char *out, size_t out_size) {
	size_t len = 0;
	out[0] = 0;

	for (const char *p = format; *p && len + 1 < out_size; ) {
		if (*p != '(') {
			AppendExpandingTabs(out, out_size, &len, p, 1);
			p++;
			continue;
		}

		bool matched = false;
		for (size_t i = 0; i < sizeof(NG_PANEL_PLACEHOLDERS) / sizeof(NG_PANEL_PLACEHOLDERS[0]); i++) {
			const char *name = NG_PANEL_PLACEHOLDERS[i].name;
			size_t name_len = strlen(name);
			if (strncmp(p, name, name_len) == 0) {
				AppendPlaceholder(out, out_size, &len, NG_PANEL_PLACEHOLDERS[i].id, save);
				p += name_len;
				matched = true;
				break;
			}
		}

		if (!matched) {
			AppendExpandingTabs(out, out_size, &len, p, 1);
			p++;
		}
	}
}

// One list row, in the DLL's own two formats.
void BuildListRow(const LEGACY_SAVEFILE_INFO *save, int32_t slot, bool wide_list, bool show_time,
                  char *out, size_t out_size) {
	if (!save->valid) {
		// An empty slot gets its own format, "%s %02d" (0x1015ff38 at
		// 0x10053fe0): the localised empty-slot text - `name` already is it -
		// followed by the SLOT number. It is then CENTRED (0x10054003) by
		// padding with (row_width_in_chars - length) / 2 leading spaces, where
		// the row width is counted as 4 for the "%03d " prefix plus the level
		// name field plus 17 for the appended time (0x10053e71..0x10053ed5).
		// That is a crude centring under a proportional font, and it is the
		// original's - it lands left of true centre, exactly as the real engine
		// draws it.
		char label[80];
		snprintf(label, sizeof(label), "%s %02d", save->name, slot);

		int32_t row_chars = 4 + (wide_list ? 34 : 23) + (show_time ? 17 : 0);
		int32_t pad = (row_chars - (int32_t)strlen(label)) / 2;
		if (pad < 0) {
			pad = 0;
		}
		snprintf(out, out_size, "%*s%s", pad, "", label);
		return;
	}

	if (wide_list) {
		snprintf(out, out_size, "%03d %-34s", save->num, save->name);
	} else {
		snprintf(out, out_size, "%03d %-23s", save->num, save->name);
	}

	if (show_time) {
		size_t len = strlen(out);
		snprintf(out + len, out_size - len, " %d %s %02d:%02d:%02d", save->days,
		         GetFixedStringForTextID(TXT_days), save->hours, save->minutes, save->seconds);
	}
}

void FrameToPixels(const int32_t frame[4], int32_t *x, int32_t *y, int32_t *w, int32_t *h) {
	*x = phd_winwidth * frame[0] / 1000;
	*y = phd_winheight * frame[1] / 1000;
	*w = phd_winwidth * frame[2] / 1000;
	*h = phd_winheight * frame[3] / 1000;
}

} // namespace

bool NGSavegamePanelActive() {
	return NGGetSavegamePanel() != nullptr;
}

int32_t NGSavegamePanelSlotCount() {
	const NG_SAVEGAME_PANEL *panel = NGGetSavegamePanel();
	if (!panel) {
		return MAX_SAVEGAMES;
	}

	int32_t count = (int32_t)panel->number_of_saves;
	if (count > MAX_SAVEGAMES) {
		// TRNG allows up to 100 slots; this engine has MAX_SAVEGAMES. Say so
		// rather than silently listing fewer than the level asked for - a level
		// wanting more than 32 would need the savegame slot array widened.
		NGLog(NG_LOG_TYPE_PRINT,
		      "SavegamePanel: level asks for %d save slots, this engine has %d - listing %d",
		      count, MAX_SAVEGAMES, MAX_SAVEGAMES);
		count = MAX_SAVEGAMES;
	}
	return count < 1 ? 1 : count;
}

void NGSavegamePanelReset() {
	ng_panel_selection = 0;
	ng_panel_scroll_top = 0;
}

int32_t NGSavegamePanelDo(int32_t load_or_save) {
	const NG_SAVEGAME_PANEL *panel = NGGetSavegamePanel();
	if (!panel) {
		return -1;
	}

	const int32_t layout = panel->layout & 7;
	const int32_t slot_count = NGSavegamePanelSlotCount();

	int32_t visible = (int32_t)panel->number_of_visible_saves;
	if (visible > slot_count) {
		visible = slot_count;
	}
	if (visible < 1) {
		visible = 1;
	}

	// ---- input ---------------------------------------------------------
	// Done before drawing so the highlight and the information frame agree
	// with what the player just pressed, rather than lagging a frame.
	if (dbinput & IN_FORWARD) {
		ng_panel_selection--;
		SoundEffect(NGCustSfx(NG_TS_SAVEGAME_PANEL_SELECTED), 0, SFX_ALWAYS);
	}
	if (dbinput & IN_BACK) {
		ng_panel_selection++;
		SoundEffect(NGCustSfx(NG_TS_SAVEGAME_PANEL_SELECTED), 0, SFX_ALWAYS);
	}

	if (ng_panel_selection < 0) {
		ng_panel_selection = 0;
	} else if (ng_panel_selection >= slot_count) {
		ng_panel_selection = slot_count - 1;
	}

	// SPF_SCROLL_PAGE turns the list over a page at a time; without it the
	// window follows the selection one row at a time ("otherwise it will slowly
	// scroll through the list" - manual).
	if (panel->flags & SPF_SCROLL_PAGE) {
		ng_panel_scroll_top = (ng_panel_selection / visible) * visible;
	} else {
		if (ng_panel_selection < ng_panel_scroll_top) {
			ng_panel_scroll_top = ng_panel_selection;
		} else if (ng_panel_selection >= ng_panel_scroll_top + visible) {
			ng_panel_scroll_top = ng_panel_selection - visible + 1;
		}
	}
	if (ng_panel_scroll_top > slot_count - visible) {
		ng_panel_scroll_top = slot_count - visible;
	}
	if (ng_panel_scroll_top < 0) {
		ng_panel_scroll_top = 0;
	}

	// ---- fonts ---------------------------------------------------------
	const NG_WINDOWS_FONT *list_font  = PanelFont(panel->list_font_id);
	const NG_WINDOWS_FONT *info_font  = PanelFont(panel->info_font_id);
	const NG_WINDOWS_FONT *title_font = PanelFont(panel->title_font_id);

	const int32_t list_size  = PanelFontPixelSize(list_font, phd_winheight / 28);
	const int32_t info_size  = PanelFontPixelSize(info_font, phd_winheight / 30);
	const int32_t title_size = PanelFontPixelSize(title_font, phd_winheight / 18);

	const uint32_t list_color  = PanelFontColor(list_font, 0x00E0E0E0);
	const uint32_t info_color  = PanelFontColor(info_font, list_color);
	const uint32_t title_color = PanelFontColor(title_font, list_color);

	// ---- background ----------------------------------------------------
	// SPF_PRELOAD_BKG_IMAGE only decides WHEN the original loads the bitmap
	// (level load vs. first use, to hide a disk delay); the image cache behind
	// NGDrawFullScreenImageFile already makes that distinction invisible here.
	NGDrawFullScreenImageFile(panel->background_image, 255);

	// ---- the picture stored inside the selected save --------------------
	// Customize=CUST_INNER_SCREENSHOT. A slot saved before the level asked for
	// one - or by a build older than it - simply has none, and the frame stays
	// empty, which is what the background bitmap's own border reads as.
	//
	// **This must be drawn BEFORE any text on this screen**, and not merely
	// because it belongs behind it. Measured: an identical textured quad issued
	// AFTER the rows and the information frame never reaches the screen at all -
	// at any depth, with a real texture page, and even with a known-good
	// IMAGEn.bmp in the same rect. Something in the text pass makes a later
	// sorted quad disappear. Moving the call ahead of the text is the whole
	// difference between an empty frame and a picture, so do not reorder it.
	if (NG_SPL_FRAME_IMAGE[layout][0] != -1 && NGSelectInnerScreenshot(ng_panel_selection)) {
		int32_t img_x, img_y, img_w, img_h;
		FrameToPixels(NG_SPL_FRAME_IMAGE[layout], &img_x, &img_y, &img_w, &img_h);

		// The frames are per-mille of the screen, so on the 4:3 screen they
		// were authored for this frame IS 4:3 (455 x 454 per-mille of 1024x768
		// is 466x348) and the picture fills it exactly. On a wider screen the
		// same per-mille rect is wider than the picture, so fit inside and
		// centre rather than stretching Lara sideways.
		int32_t shot_w = 0, shot_h = 0;
		if (NGInnerScreenshotSize(&shot_w, &shot_h) && shot_w > 0 && shot_h > 0) {
			int32_t fit_w = img_w;
			int32_t fit_h = (int32_t)(((int64_t)img_w * shot_h + shot_w / 2) / shot_w);
			if (fit_h > img_h) {
				fit_h = img_h;
				fit_w = (int32_t)(((int64_t)img_h * shot_w + shot_h / 2) / shot_h);
			}
			img_x += (img_w - fit_w) / 2;
			img_y += (img_h - fit_h) / 2;
			img_w = fit_w;
			img_h = fit_h;
		}

		NGDrawInnerScreenshot(img_x, img_y, img_w, img_h, NG_DIARY_PAGE_Z);

	}
	//
	// ---- title ---------------------------------------------------------
	// There is no fourth frame TABLE in the DLL, but there IS a frame: the draw
	// routine builds one inline at 0x1005339a as the per-mille rect
	// {x=0, y=10, w=1000, h=1000} and runs it through the same converter the
	// three tables use, so the title is a full-width DrawText whose rect starts
	// at 10 per-mille of the screen height. Top-aligned like every row in the
	// list (flags 0xa50 carry no DT_VCENTER), and centred because MoA's title
	// font asks for WFF_CENTER_ALIGN - which is what becomes DT_CENTER at
	// 0x100236f5.
	//
	// This was a guessed 25 per-mille until 2026-09-06, which drew the title
	// visibly low inside the background bitmap's own title box.
	if (!(panel->flags & SPF_NO_PANEL_TITLE)) {
		const char *title = GetFixedStringForTextID((load_or_save & IN_SAVE) ? TXT_Save_Game : TXT_Load_Game);
		PrintPanelString(phd_centerx, phd_winheight * 10 / 1000, title_color, title_size,
		                 title_font, title, FF_CENTER);
	}

	// ---- the save list -------------------------------------------------
	int32_t list_x, list_y, list_w, list_h;
	FrameToPixels(NG_SPL_FRAME_LIST[layout], &list_x, &list_y, &list_w, &list_h);

	const bool wide_list = NG_SPL_FRAME_LIST[layout][2] >= NG_SPL_WIDE_LIST_PERMILLE;
	const bool show_time = !(panel->flags & SPF_NO_TIME_IN_LIST);

	// The pitch is the FRAME's, not the font's (see the note at the top of this
	// file): the original divides the list frame's height by the record's own
	// NumberOfVisibleSave. Use that raw count rather than `visible`, which is
	// clamped to how many slots exist - the original does not clamp it, and a
	// level asking to show more saves than it has would otherwise draw its rows
	// at a pitch the real engine never uses.
	int32_t pitch_divisor = (int32_t)panel->number_of_visible_saves;
	if (pitch_divisor < 1) {
		pitch_divisor = 1;
	}
	int32_t row_pitch = list_h / pitch_divisor;
	if (row_pitch < 1) {
		row_pitch = 1;
	}
	// ...and the block is lifted 2/3 of a pitch, so row i's rect starts at
	// list_y + (i + 1/3) * pitch.
	const int32_t row_top = list_y - row_pitch * 2 / 3;

	const uint16_t list_align = ArmFont(list_font);
	const int32_t row_x = AlignedX(list_x, list_w, list_align);

	for (int32_t row = 0; row < visible; row++) {
		const int32_t slot = ng_panel_scroll_top + row;
		if (slot >= slot_count) {
			break;
		}

		char text[128];
		BuildListRow(&SaveGames[slot], slot, wide_list, show_time, text, sizeof(text));

		const int32_t row_y = row_top + (row + 1) * row_pitch;
		uint32_t color = list_color;

		if (slot == ng_panel_selection) {
			// "the selected save game in the list will be highlighted with a
			// constant inversion of colors" (manual); SPF_BLINK_SELECTED makes
			// that highlight blink instead of staying on.
			bool highlight = true;
			if (panel->flags & SPF_BLINK_SELECTED) {
				highlight = ((GlobalCounter / 8) & 1) != 0;
			}
			if (highlight) {
				NGDrawFlatRect(list_x, row_y, list_w, row_pitch, list_color, 255,
				               NG_DIARY_HUD_FILL_Z);
				color = ~list_color & 0x00FFFFFF;
			}
		}

		PrintPanelString(row_x, row_y, color, list_size, list_font, text, list_align);
	}

	// ---- the information frame -----------------------------------------
	// A save this game refuses (Settings= SET_BLIND_SAVEGAMES and a tamper copy
	// that disagrees - log 953, the port's own message: TRNG crashes on it)
	// says why in place of its information while it is selected; a layout
	// without the frame gets the two lines near the bottom of the screen.
	const bool refused_selected = !(load_or_save & IN_SAVE) &&
	                              SaveGames[ng_panel_selection].valid && SaveGames[ng_panel_selection].refused;
	bool refusal_shown = false;
	if (NG_SPL_FRAME_INFO[layout][0] != -1 && panel->info_format_string != 0xffff) {
		const char *format = NGGetString((int16_t)panel->info_format_string);
		if (format && *format) {
			int32_t info_x, info_y, info_w, info_h;
			FrameToPixels(NG_SPL_FRAME_INFO[layout], &info_x, &info_y, &info_w, &info_h);

			char info[1024];
			if (refused_selected) {
				snprintf(info, sizeof(info), "%s", NGSavegameRefusedText());
				refusal_shown = true;
			} else {
				BuildInfoText(format, &SaveGames[ng_panel_selection], info, sizeof(info));
			}

			const uint16_t info_align = ArmFont(info_font);
			PrintPanelString(AlignedX(info_x, info_w, info_align), info_y, info_color,
			                 info_size, info_font, info, info_align);
		}
	}
	if (refused_selected && !refusal_shown) {
		PrintPanelString(phd_centerx, phd_winheight * 900 / 1000, info_color, info_size, info_font,
		                 NGSavegameRefusedText(), FF_CENTER);
	}

	// T4P_DEBUG_SAVEGAME_PANEL_FRAMES prints all three resolved frames once per
	// layout - the quickest way to check a layout against the manual's prose,
	// and where the thumbnail work above will draw.
	if (T4P_GETENV("T4P_DEBUG_SAVEGAME_PANEL_FRAMES")) {
		static int32_t reported_layout = -1;
		if (reported_layout != layout) {
			reported_layout = layout;
			int32_t ix, iy, iw, ih;
			FrameToPixels(NG_SPL_FRAME_IMAGE[layout], &ix, &iy, &iw, &ih);
			int32_t fx, fy, fw, fh;
			FrameToPixels(NG_SPL_FRAME_INFO[layout], &fx, &fy, &fw, &fh);
			fprintf(stderr, "SAVEGAMEPANEL: SPL_%d on %dx%d - image=%d,%d,%d,%d info=%d,%d,%d,%d "
			        "list=%d,%d,%d,%d (wide=%d) visible=%d of %d\n",
			        layout, phd_winwidth, phd_winheight, ix, iy, iw, ih, fx, fy, fw, fh,
			        list_x, list_y, list_w, list_h, wide_list ? 1 : 0, visible, slot_count);
			fflush(stderr);
		}
	}

	// ---- selection -----------------------------------------------------
	if (dbinput & IN_SELECT) {
		if ((SaveGames[ng_panel_selection].valid && !SaveGames[ng_panel_selection].refused) ||
		        load_or_save == IN_SAVE) {
			return ng_panel_selection;
		}
		SoundEffect(SFX_LARA_NO, 0, SFX_ALWAYS);
	}

	return -1;
}

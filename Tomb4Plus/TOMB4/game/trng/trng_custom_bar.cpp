#include "../../tomb4/pch.h"

#include "trng.h"
#include "trng_akyvmix03_tools.h"
#include "trng_progressive_action.h"
#include "trng_arithmetic.h"
#include "trng_custom_bar.h"
#include "trng_extra_state.h"   // NGRecordRuns
#include "trng_script_parser.h"

#include "trng_font.h"
#include "../gameflow.h"
#include "../lara.h"
#include "../objects/vehicles/boat.h"
#include "../control.h"   // items
#include "../text.h"
#include "../../specific/3dmath.h"
#include "../../specific/drawbars.h"
#include "../../specific/output.h"
#include "../../tomb4/tomb4.h"

// See trng_custom_bar.h for where all of this comes from.

// Genuine custom bars only (BAR_CUSTOM1..4) - BAR_DAMAGE/BAR_COLD (8/9) are
// geometry-only customizations of the damage/cold bars, published straight
// into NG_DAMAGE_SETUP by NGApplyCustBars, and never reach this array.
#define NG_CUSTOM_BAR_COUNT (BAR_DAMAGE - BAR_CUSTOM1)
#define NG_CUSTOM_BAR_FOREVER (-1)

// NG string index of BAR_CUSTOM1's name; the others follow it (the DLL computes
// bar_type + 0x129, and bar_type is 4 for BAR_CUSTOM1: 4 + 297 = 301).
#define NG_CUSTOM_BAR_NAME_STRING_BASE 301

struct NG_CUSTOM_BAR_STATE {
	bool visible;
	bool by_flyby;         // NGFlybyPutsUp when it was shown
	int32_t frames_left;   // NG_CUSTOM_BAR_FOREVER = until hidden
};

static NG_CUSTOM_BAR_STATE ng_custom_bars[NG_CUSTOM_BAR_COUNT];

static bool NGCustomBarIndex(int32_t bar_type, int32_t *out_index) {
	if (bar_type < BAR_CUSTOM1 || bar_type >= BAR_DAMAGE) {
		NGLog(NG_LOG_TYPE_ERROR, "NGCustomBar: %d is not a custom bar (BAR_CUSTOM1..4 are %d..%d)",
		      bar_type, (int32_t)BAR_CUSTOM1, (int32_t)BAR_DAMAGE - 1);
		return false;
	}
	*out_index = bar_type - BAR_CUSTOM1;
	return true;
}

// TRNG's bar table has more records than the script can name: a plugin writes
// the 25-byte record of a bar above BAR_COLD itself (position, size, the two
// colours, the variable that holds the value) and shows it with flipeffect
// 331. Plugin_AkyVMix03's enemy health bars use bars 11..23 that way (log
// 783). Here the plugin hands over the finished numbers; the bar is drawn by
// the same routine as a script-made one and stays until it is hidden.
// NG_PLUGIN_BAR_FIRST / _COUNT: see the header.

struct NG_PLUGIN_BAR {
	bool visible;
	int16_t x, y, width, height;
	uint32_t first_rgb, second_rgb;
	int32_t percent;
};

static NG_PLUGIN_BAR ng_plugin_bars[NG_PLUGIN_BAR_COUNT];

void NGCustomBarPluginShow(int32_t bar_id, int32_t x, int32_t y, int32_t width, int32_t height,
                           uint32_t first_rgb, uint32_t second_rgb, int32_t percent) {
	if (bar_id < NG_PLUGIN_BAR_FIRST || bar_id >= NG_PLUGIN_BAR_FIRST + NG_PLUGIN_BAR_COUNT) {
		return;
	}

	NG_PLUGIN_BAR &bar = ng_plugin_bars[bar_id - NG_PLUGIN_BAR_FIRST];
	bar.visible = true;
	bar.x = (int16_t)x;
	bar.y = (int16_t)y;
	bar.width = (int16_t)width;
	bar.height = (int16_t)(height & 0xff);   // one byte in TRNG's record
	bar.first_rgb = first_rgb & 0xffffff;
	bar.second_rgb = second_rgb & 0xffffff;
	bar.percent = percent;
}

void NGCustomBarPluginHide(int32_t bar_id) {
	if (bar_id < 0) {
		for (int32_t i = 0; i < NG_PLUGIN_BAR_COUNT; i++) {
			ng_plugin_bars[i].visible = false;
		}
	} else if (bar_id >= NG_PLUGIN_BAR_FIRST && bar_id < NG_PLUGIN_BAR_FIRST + NG_PLUGIN_BAR_COUNT) {
		ng_plugin_bars[bar_id - NG_PLUGIN_BAR_FIRST].visible = false;
	}
}

void NGCustomBarReset() {
	for (int32_t i = 0; i < NG_CUSTOM_BAR_COUNT; i++) {
		ng_custom_bars[i].visible = false;
		ng_custom_bars[i].frames_left = 0;
	}
	NGCustomBarPluginHide(-1);
}

void NGCustomBarShow(int32_t bar_type, int32_t seconds) {
	int32_t index;
	if (!NGCustomBarIndex(bar_type, &index)) {
		return;
	}

	ng_custom_bars[index].visible = true;
	ng_custom_bars[index].by_flyby = NGFlybyPutsUp();
	// (E)=0 is "no duration" - the DLL stores 0xffff for the timer in that
	// case, i.e. show it until flipeffect 332 takes it away.
	ng_custom_bars[index].frames_left = (seconds > 0) ? seconds * 30 : NG_CUSTOM_BAR_FOREVER;

	if (T4P_GETENV("T4P_DEBUG_CUST_BAR")) {
		fprintf(stderr, "CUST_BAR show: bar=%d seconds=%d frames=%d\n",
		        bar_type, seconds, ng_custom_bars[index].frames_left);
		fflush(stderr);
	}
}

// TRNG's record of a custom bar, AZ_SHOW_CUSTOM_BAR 50: +2 the BAR_ number, +4
// frames left (0xffff none). Saved by it alone - until log 1053 the port did not save
// a bar that was up, and a load took it off the screen.
int32_t NGSynthesizeCustomBarRecords(NGProgressiveAction *out, int32_t max_out) {
	int32_t n = 0;
	for (int32_t i = 0; i < NG_CUSTOM_BAR_COUNT && n < max_out; i++) {
		if (!ng_custom_bars[i].visible)
			continue;
		NGProgressiveAction *r = &out[n++];
		memset(r, 0, sizeof(*r));
		r->type = AZ_SHOW_CUSTOM_BAR;
		r->item_index = (int16_t)(BAR_CUSTOM1 + i);
		r->duration = ng_custom_bars[i].frames_left == NG_CUSTOM_BAR_FOREVER ? 0xffff : (uint16_t)ng_custom_bars[i].frames_left;
	}
	return n;
}

bool NGRestoreCustomBarRecord(const NGProgressiveAction *r) {
	int32_t index;
	if (r->type != AZ_SHOW_CUSTOM_BAR)
		return false;
	// (A plugin's bar is the plugin's own state.)
	if (r->item_index >= BAR_CUSTOM1 && r->item_index < BAR_DAMAGE && NGCustomBarIndex(r->item_index, &index)) {
		ng_custom_bars[index].visible = true;
		ng_custom_bars[index].by_flyby = false;
		ng_custom_bars[index].frames_left = r->duration == 0xffff ? NG_CUSTOM_BAR_FOREVER : r->duration;
	}
	return true;
}

void NGCustomBarHide(int32_t bar_type) {
	int32_t index;
	if (!NGCustomBarIndex(bar_type, &index)) {
		return;
	}

	if (T4P_GETENV("T4P_DEBUG_CUST_BAR") && ng_custom_bars[index].visible) {
		fprintf(stderr, "CUST_BAR hide: bar=%d\n", bar_type);
		fflush(stderr);
	}

	ng_custom_bars[index].visible = false;
	ng_custom_bars[index].frames_left = 0;
}

void NGCustomBarOutlivesFlyby() {
	for (int32_t i = 0; i < NG_CUSTOM_BAR_COUNT; i++)
		ng_custom_bars[i].by_flyby = false;
}

void NGCustomBarUpdate() {
	for (int32_t i = 0; i < NG_CUSTOM_BAR_COUNT; i++) {
		if (!ng_custom_bars[i].visible || ng_custom_bars[i].frames_left == NG_CUSTOM_BAR_FOREVER ||
		    !NGRecordRuns(ng_custom_bars[i].by_flyby)) {
			continue;
		}
		if (--ng_custom_bars[i].frames_left <= 0) {
			ng_custom_bars[i].visible = false;
			ng_custom_bars[i].frames_left = 0;
		}
	}
}

// One bar as TRNG's routine draws it (1.3.0.7 0x100bf279, 1.2.2.7 0x100acd77, 1.2.2.6
// 0x10093d38): the value, the bar or the slider, the name.
static void NGDrawOneCustomBar(int32_t index) {
	if (gfCurrentLevel >= MAX_NG_LEVELS) {
		return;
	}

	const int32_t bar_type = BAR_CUSTOM1 + index;
	const NG_CUST_BAR &bar = ng_cust_bars_per_level[gfCurrentLevel][bar_type];
	if (!bar.set) {
		// Shown, but the level has no record for it: TRNG has an empty frame of 150 x 12 in
		// the upper left corner. Said once and not drawn.
		static bool reported[NG_CUSTOM_BAR_COUNT] = {};
		if (!reported[index]) {
			reported[index] = true;
			NGLog(NG_LOG_TYPE_ERROR,
			      "NGCustomBarDraw: BAR_CUSTOM%d was shown but the level has no Customize=CUST_BAR for it", index + 1);
		}
		return;
	}

	// 1.2.2.6 tests one flag here, the name's.
	const bool from_1227 = is_mod_trng_version_equal_or_greater_than_target(1, 2, 2, 7);

	// The value is a percentage, clamped - not scaled - into 0..100: the variable Extra
	// names. An IGNORE there has bit 0x200 among its ones, which the reader tests first
	// (0x10021182): the last typed number.
	int32_t pos;
	if (from_1227 && (bar.flags & NG_FBAR_USED_FOR_BOAT_FUEL)) {
		// The boat's tank, Local Long Delta, against its size; a fuller one is cut to it.
		// (TRNG divides by a size of 0.)
		const int32_t size = (int32_t)bar.extra_long;
		int32_t fuel = NGNumericGetVariable(0x72);
		if (fuel > size) {
			fuel = size;
			NGNumericOperation(NG_SET, 0x72, (uint32_t)fuel);
		}
		pos = size > 0 ? fuel * 100 / size : 0;
	} else {
		pos = NGNumericGetVariable(bar.extra != 0xffff ? bar.extra : 0x200);
	}
	if (pos > 100) {
		pos = 100;
	} else if (pos < 0) {
		pos = 0;
	}

	uint32_t main_rgb = 0x0000FF;   // the custom bars' factory colours (0x100b938b)
	uint32_t back_rgb = 0x000000;
	NGCustBarColor(bar, 1, &main_rgb);
	NGCustBarColor(bar, 2, &back_rgb);
	NGAkyVMix03BarBack(3 + index, &main_rgb);   // AkyVMix03's flipeffect 605 writes over the record (log 1309)
	NGAkyVMix03BarFill(3 + index, &back_rgb);

	// TRNG offsets a custom bar's origin by +2 on both axes before it
	// calls DoBar (0x100bf317: `movsx edx,[ecx]; add edx,2` and
	// 0x100bf323: `movsx ecx,[eax+2]; add ecx,2`), so an authored X=17
	// draws at 19. With the health bar at `font_height >> 2` (log 574)
	// that leaves the two ONE unit apart at 1080 lines, not three.
	const int32_t x = bar.org_x + 2;
	const int32_t y = bar.org_y + 2;
	const int32_t w = (bar.size_x >= 0) ? bar.size_x : 150;
	const int32_t h = (bar.size_y >= 0) ? bar.size_y & 0xff : 12;   // one byte in TRNG's record
	const bool slider = from_1227 && (bar.flags & NG_FBAR_SOUND_BAR_ANIM);

	if (T4P_GETENV("T4P_DEBUG_CUST_BAR")) {
		static uint32_t dbg_calls = 0;
		if ((dbg_calls++ % 60) == 0) {
			fprintf(stderr, "CUST_BAR draw: bar=%d flags=%#x extra=%u pos=%d rect=(%d,%d,%d,%d) main_rgb=%#08x back_rgb=%#08x%s\n",
			        bar_type, bar.flags, bar.extra, pos, x, y, w, h, main_rgb, back_rgb, slider ? " slider" : "");
			fflush(stderr);
		}
	}

	S_DrawNGCustomBar(x, y, w, h, pos, main_rgb, back_rgb, slider ? &bar.extra_long : nullptr);

	if (!(bar.flags & NG_FBAR_SHOW_BAR_NAME)) {
		return;
	}

	char *name = NGGetString((int16_t)((NG_CUSTOM_BAR_NAME_STRING_BASE + index) | 0x8000));
	if (!name || !name[0]) {
		return;
	}

	// Substituted, not printed raw: a bar name is very often a bare
	// placeholder. MatM's is literally "#0020", i.e. "print text
	// variable 1", which is how the name follows whichever enemy
	// Lara is aiming at.
	const char *text = NGSubstituteVariablePlaceholders(name);

	// TRNG draws the name in its smallest letters (size byte 0x80, ATOMIC: 0.6 of the LITTLE
	// width, the LITTLE height), white, from one pixel right of the bar's XOrigin, its
	// baseline 0.7 of a text line below the YOrigin (0x100bf3d5 .. 0x100bf490; 1.2.2.6: a
	// whole line, 0x10093e31) - below the bar's TOP: the routine takes the lower edge first
	// and overwrites it. Until log 1232 the port drew the level's full-size letters and stood
	// them 2/3 of a line below the lower edge, a place fitted to one frame (log 378) in which
	// the larger letters reached up as far as TRNG's small ones.
	//
	// The port's larger interface (GUI_Scale) makes the bar taller, not the text line: the
	// name moves down with the lower edge.
	const float letter_w = (float)DEFAULT_GLYPH_SCALE_WIDTH / (float)custom_glyph_scale_width * NGFontLittleWidth() * 0.6F;
	const float letter_h = (float)DEFAULT_GLYPH_SCALE_HEIGHT / (float)custom_glyph_scale_height * NGFontLittleHeight();
	int32_t text_y = GetRenderScaleHeight(bar.org_y) + (from_1227 ? int32_t((float)font_height * 0.7F) : font_height);
	if (tomb4.GUI_Scale > 1.0F) {
		text_y += GetRenderScaleHeight(h + 2) - (h + 2) * phd_winheight / 480;
	}
	PrintStringScaled(GetRenderScaleWidth(bar.org_x) + 1, text_y, CL_WHITE, text, 0, letter_w, letter_h);
}

void NGCustomBarDrawBoatFuel() {
	if (lara.vehicle != NO_ITEM && BoatShowsFuelBar(&items[lara.vehicle])) {
		NGDrawOneCustomBar(BAR_CUSTOM4 - BAR_CUSTOM1);
	}
}

void NGCustomBarDraw() {
	if (T4P_GETENV("T4P_DEBUG_CUST_BAR")) {
		static uint32_t dbg_calls = 0;
		if ((dbg_calls++ % 60) == 0) {
			fprintf(stderr, "NGCustomBarDraw: call #%u gfCurrentLevel=%d visible[0..3]=%d,%d,%d,%d\n",
			        dbg_calls, gfCurrentLevel,
			        ng_custom_bars[0].visible, ng_custom_bars[1].visible,
			        ng_custom_bars[2].visible, ng_custom_bars[3].visible);
			fflush(stderr);
		}
	}

	// A plugin's own bars: the value is a percentage, clamped like any other,
	// and the origin gets the same +2 as a script-made bar (0x100bf317).
	const bool plugin_bars_run = NGRecordRuns(false);
	for (int32_t i = 0; i < NG_PLUGIN_BAR_COUNT && plugin_bars_run; i++) {
		const NG_PLUGIN_BAR &bar = ng_plugin_bars[i];
		if (!bar.visible) {
			continue;
		}

		int32_t pos = bar.percent;
		if (pos > 100) {
			pos = 100;
		} else if (pos < 0) {
			pos = 0;
		}

		S_DrawNGCustomBar(bar.x + 2, bar.y + 2, bar.width, bar.height, pos, bar.first_rgb, bar.second_rgb);
	}

	for (int32_t i = 0; i < NG_CUSTOM_BAR_COUNT; i++) {
		if (ng_custom_bars[i].visible && NGRecordRuns(ng_custom_bars[i].by_flyby)) {
			NGDrawOneCustomBar(i);
		}
	}
}

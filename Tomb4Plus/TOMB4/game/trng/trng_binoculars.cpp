#include "../../tomb4/pch.h"

#include <cmath>
#include <string>
#include <vector>

#include "trng_binoculars.h"
#include "trng.h"
#include "trng_diary.h"
#include "trng_extra_state.h"
#include "trng_input_box.h"
#include "trng_script_parser.h"
#include "../camera.h"
#include "../control.h"
#include "../effects.h"
#include "../gameflow.h"
#include "../lara.h"
#include "../sound.h"
#include "../../specific/3dmath.h"
#include "../../specific/bgfx.h"
#include "../../specific/function_table.h"
#include "../../specific/input.h"
#include "../../specific/texture.h"
#include "../../specific/trng_background.h"

namespace {

enum {
	BINF_COMPASS = 0x0001,
	BINF_SEXTANT = 0x0002,
	BINF_LIGHTNESS = 0x0004,
	BINF_ZOOM = 0x0008,
	BINF_LIGHT_SWITCH = 0x0080,
	BINF_SOUND_ON_LIGHT = 0x0100,
	BINF_NOTATION_EXTENDED = 0x0200,
	BINF_SWING_COMPASS = 0x0400,
	BINF_SWING_SEXTANT = 0x0800,
	BINF_SUPER_ZOOM = 0x1000,
	BINF_PROGRESSIVE_ZOOM = 0x2000,
	BINF_SOUND_ON_ZOOM = 0x4000,

	// in the rectangle's word
	BINT_MASK_ID = 0x03FF,
	BINT_ROUND = 0x0800,
	BINT_PATTERN_BAR = 0x1000,
	BINT_NUMERIC = 0x2000,
	BINT_BAR = 0x4000,
	BINT_STRIP = 0x8000,
};

const int32_t PICTURE_W = 1024, PICTURE_H = 768;
const int32_t ZOOM_STEP = 64;            // the exe's
const int32_t COMPASS_TURN = 720;        // the compass scale: two pixels a degree, and the turn twice over
const int32_t LAMP_KEYS = IN_ACTION | IN_SELECT;
const int32_t ZOOM_KEYS = IN_SPRINT | IN_DUCK;

struct BinocularRecord {
	bool is_set = false;
	uint16_t flags = 0;
	uint16_t compass_image = 0xffff;
	uint16_t compass = 0xffff;
	uint16_t sextant_image = 0xffff;
	uint16_t sextant = 0xffff;
	uint16_t light = 0xffff;
	uint16_t zoom = 0xffff;
	uint16_t lamp = 0xffff;
	int16_t font = -1;
};

struct Pixels {
	int32_t w = 0, h = 0;
	std::vector<uint8_t> bgra;
};

// TRNG's GlobBinoculars (0x103de617). Its -1 for "no place yet" is a place of a swinging scale too.
struct View {
	int32_t compass_x = 0, compass_step = 0, compass_swing = 4;
	bool compass_placed = false;
	int32_t sextant_y = 0, sextant_step = 0, sextant_swing = 4;
	bool sextant_placed = false;
	float zoom_step = 1.0F;
	int32_t old_keys = 0;
	uint32_t frame = 0;
	bool has_frame = false;
};

// What is on the picture now.
struct Dials {
	bool lamp = false;
	int32_t light = -1;                  // 0..255; -1: not measured yet
	int32_t compass_degrees = 0, compass_x = 0;
	int32_t sextant_degrees = 0, sextant_y = 0;

	bool operator==(const Dials &o) const {
		return lamp == o.lamp && light == o.light && compass_x == o.compass_x && sextant_y == o.sextant_y;
	}
};

BinocularRecord records[MAX_NG_LEVELS];
View view;
Dials dials;

// The level's pictures and the page the finished one is drawn from.
struct {
	int32_t level = -1;
	int32_t generation = -1;
	bool ok = false;
	Pixels picture, compass, sextant, shown;
	Dials drawn;
	bool is_drawn = false;
	NGPixelPage page;
} loaded;

const BinocularRecord *Record() {
	if (!ng_script_is_trng || gfCurrentLevel <= 0 || gfCurrentLevel >= MAX_NG_LEVELS || !records[gfCurrentLevel].is_set)
		return nullptr;
	return &records[gfCurrentLevel];
}

bool Trace() {
	static const bool on = T4P_GETENV("T4P_DEBUG_BINOCULARS") != nullptr;
	return on;
}

const NG_WINDOWS_FONT *RecordFont(const BinocularRecord &r) {
	if (r.font < 0 || r.font >= MAX_NG_WINDOWS_FONTS || !current_windows_fonts[r.font].size_font)
		return nullptr;
	return &current_windows_fonts[r.font];
}

// GetColoreId (0x1006c3e9): `fallback` without the ColorRGB= command.
uint32_t RectColor(int16_t color, uint32_t fallback) {
	if (color < 0 || color >= MAX_NG_COLOR_RGB || !current_color_rgbs[color].defined)
		return fallback;
	const NG_COLOR_RGB &c = current_color_rgbs[color];
	return ((uint32_t)c.r << 16) | ((uint32_t)c.g << 8) | c.b;
}

// A pure magenta pixel is a hole in the finished picture, whatever painted it.
void PutPixel(Pixels &p, int32_t x, int32_t y, uint32_t rgb) {
	if (x < 0 || y < 0 || x >= p.w || y >= p.h)
		return;
	uint8_t *d = &p.bgra[((size_t)y * p.w + x) * 4];
	const bool hole = rgb == 0x00FF00FF;
	d[0] = hole ? 0 : (uint8_t)rgb;
	d[1] = hole ? 0 : (uint8_t)(rgb >> 8);
	d[2] = hole ? 0 : (uint8_t)(rgb >> 16);
	d[3] = hole ? 0 : 0xFF;
}

// GDI's FillRect: without the right and the bottom edge.
void Fill(Pixels &p, int32_t left, int32_t top, int32_t right, int32_t bottom, uint32_t rgb) {
	left = left < 0 ? 0 : left;
	top = top < 0 ? 0 : top;
	right = right > p.w ? p.w : right;
	bottom = bottom > p.h ? p.h : bottom;
	for (int32_t y = top; y < bottom; y++) {
		for (int32_t x = left; x < right; x++)
			PutPixel(p, x, y, rgb);
	}
}

void FillEllipse(Pixels &p, int32_t left, int32_t top, int32_t w, int32_t h, uint32_t rgb) {
	for (int32_t y = 0; y < h; y++) {
		for (int32_t x = 0; x < w; x++) {
			const float dx = (2.0F * (float)x + 1.0F - (float)w) / (float)w;
			const float dy = (2.0F * (float)y + 1.0F - (float)h) / (float)h;
			if (dx * dx + dy * dy <= 1.0F)
				PutPixel(p, left + x, top + y, rgb);
		}
	}
}

// GDI's BitBlt: holes are copied too, and what lies outside the source leaves the picture as it is.
void Copy(Pixels &to, int32_t left, int32_t top, int32_t w, int32_t h, const Pixels &from, int32_t from_x, int32_t from_y) {
	for (int32_t y = 0; y < h; y++) {
		const int32_t sy = from_y + y, dy = top + y;
		if (sy < 0 || sy >= from.h || dy < 0 || dy >= to.h)
			continue;
		for (int32_t x = 0; x < w; x++) {
			const int32_t sx = from_x + x, dx = left + x;
			if (sx < 0 || sx >= from.w || dx < 0 || dx >= to.w)
				continue;
			memcpy(&to.bgra[((size_t)dy * to.w + dx) * 4], &from.bgra[((size_t)sy * from.w + sx) * 4], 4);
		}
	}
}

// TrovaIngrandimento (0x100c857f): measured by its author, piece by piece.
double Magnification(int32_t zoom) {
	const double x = (double)zoom;
	if (zoom <= 704)
		return 2.771727767e-1 * pow(x, 2.647286522e-1);
	if (zoom <= 1152)
		return 2.736295032e-3 * pow(x, 0.969007197);
	if (zoom <= 1600)
		return 6.147881426e-6 * pow(x, 1.83532162);
	if (zoom <= 1728)
		return 3.244757016e-12 * pow(x, 3.801628656);
	if (zoom <= 1761)
		return 5.513763488e-13 * pow(x, 4.038477068);
	if (zoom <= 1827)
		return 1.177037445e-21 * pow(x, 6.711207021);
	if (zoom <= 1920)
		return 1.972052942e-30 * pow(x, 9.40176132);
	if (zoom <= 2008)
		return 7.235072992e-56 * pow(x, 17.15129663);
	if (zoom == 2048)
		return 40.0;
	return 1.655314115e-21 * pow(x, 6.759851615);
}

std::string CompassText(int32_t degrees, bool extended) {
	char text[16];
	if (extended)
		snprintf(text, sizeof(text), "%c %d\xB0", "NESW"[degrees / 90], degrees % 90);
	else
		snprintf(text, sizeof(text), "%d\xB0", degrees);
	return text;
}

// The keys still turn the view: at its end the scales do not swing on. TRNG names the two end
// angles of the widest zoom, and every other zoom stops elsewhere.
bool TurnsSideways(int32_t keys, int32_t head_y) {
	return ((keys & IN_LEFT) && head_y > -DEGREES_TO_ROTATION(44)) || ((keys & IN_RIGHT) && head_y < DEGREES_TO_ROTATION(44));
}

bool TurnsUpDown(int32_t keys, int32_t head_x) {
	return ((keys & IN_FORWARD) && head_x > -DEGREES_TO_ROTATION(35)) || ((keys & IN_BACK) && head_x < DEGREES_TO_ROTATION(30));
}

void AddSwing(int32_t *swing, int32_t sideways, int32_t up_down, int32_t keys, int32_t head_x, int32_t head_y) {
	if (TurnsSideways(keys, head_y))
		*swing += sideways;
	if (TurnsUpDown(keys, head_x))
		*swing += up_down;
	if (*swing > 20)
		*swing = 20;
}

// The end of one swing: back, and half as far.
void Turn(int32_t *step, int32_t *swing) {
	*step = -*step;
	const int32_t less = *swing >> 1;
	*swing -= less ? less : 1;
	if (*swing < 0)
		*swing = 0;
}

void StepCompassStrip(int32_t place, bool swings) {
	if (place < 0)
		place += COMPASS_TURN;

	if (swings && view.compass_placed) {
		// The short way. TRNG brings the scale over only when Lara turns left past the
		// seam; to the right it runs back through the whole turn.
		if (view.compass_x - place > COMPASS_TURN / 2)
			view.compass_x -= COMPASS_TURN;
		else if (place - view.compass_x > COMPASS_TURN / 2)
			view.compass_x += COMPASS_TURN;

		const int32_t last = view.compass_x;
		const int32_t limit = view.compass_step < 0 ? place - view.compass_swing : place + view.compass_swing;
		int32_t step = 0;
		if (last != limit) {
			step = (limit - last) / 4;
			step = step > 3 ? 3 : step < -3 ? -3 : step;
			if (abs(last - place) <= view.compass_swing)
				step = step < 0 ? -1 : 1;
		}
		view.compass_step = step;
		place = last + step;
		if (step > 0 ? place >= limit : place <= limit)
			Turn(&view.compass_step, &view.compass_swing);
	}

	view.compass_x = place;
	view.compass_placed = true;
}

void StepSextantStrip(int32_t place, bool swings) {
	if (view.sextant_placed) {
		const int32_t last = view.sextant_y;
		if (swings) {
			const int32_t limit = view.sextant_step < 0 ? place - view.sextant_swing : place + view.sextant_swing;
			int32_t step = 0;
			if (last != limit) {
				step = (limit - last) >> 3;
				if (!step)
					step = last > limit ? -1 : 1;
			}
			view.sextant_step = step;
			place = last + step;
			if (step > 0 ? place >= limit : place <= limit)
				Turn(&view.sextant_step, &view.sextant_swing);
		} else if (last != place) {
			const int32_t step = (place - last) / 4;
			place = last + (step ? step : last < place ? 1 : -1);
		}
	}

	view.sextant_y = place;
	view.sextant_placed = true;
}

// The gradual zoom: slow at first, faster while its key is held; the tables by zoom / 128.
void StepZoom(int32_t keys, int32_t zoom) {
	static const float fastest[16] = { 64, 60, 58, 56, 54, 50, 46, 42, 38, 30, 20, 15, 10, 8, 6, 4 };
	static const float faster[16] = { 4.0F, 3.8F, 3.4F, 3.0F, 2.5F, 2.0F, 1.8F, 1.6F, 1.4F, 1.2F, 1.0F, 0.8F, 0.6F, 0.4F, 0.2F, 0.1F };
	int32_t i = (zoom >> 7) - 1;
	i = i < 0 ? 0 : i > 15 ? 15 : i;

	for (const int32_t key : { (int32_t)IN_DUCK, (int32_t)IN_SPRINT }) {
		if (!(view.old_keys & key))
			continue;
		if (keys & key) {
			view.zoom_step += faster[i];
			if (view.zoom_step > fastest[i])
				view.zoom_step = fastest[i];
		} else {
			view.zoom_step = 1.0F;
		}
	}
}

// One drawn frame of the instruments.
void Step(const BinocularRecord &r, const NGScreenRect *compass, const NGScreenRect *sextant,
          int32_t keys, int32_t zoom, int32_t head_x, int32_t head_y, int32_t facing) {
	if (r.flags & BINF_PROGRESSIVE_ZOOM)
		StepZoom(keys, zoom);

	dials.lamp = (keys & LAMP_KEYS) != 0;

	// 182 a degree leaves the last sixteen steps of the circle over: TRNG's 360.
	dials.compass_degrees = ((head_y + facing) & 0xffff) / 182 % 360;
	if (compass) {
		if (r.flags & BINF_SWING_COMPASS)
			AddSwing(&view.compass_swing, 2, 1, keys, head_x, head_y);
		StepCompassStrip(20 + dials.compass_degrees * 2 - compass->w / 2, (r.flags & BINF_SWING_COMPASS) != 0);
	}
	dials.compass_x = view.compass_x;

	// The view's angle, as BinocularCamera has it: twice the head's, to 75 degrees. TRNG reads
	// the head's, half of what the player sees.
	int32_t pitch = head_x * 2;
	const int32_t steepest = DEGREES_TO_ROTATION(75);
	pitch = pitch > steepest ? steepest : pitch < -steepest ? -steepest : pitch;
	dials.sextant_degrees = pitch / 182;
	if (sextant) {
		if (r.flags & BINF_SWING_SEXTANT)
			AddSwing(&view.sextant_swing, 1, 2, keys, head_x, head_y);
		StepSextantStrip(758 - dials.sextant_degrees * 10 - sextant->h / 2, (r.flags & BINF_SWING_SEXTANT) != 0);
	}
	dials.sextant_y = view.sextant_y;

	view.old_keys = keys;
}

const NGScreenRect *InstrumentRect(const BinocularRecord &r, uint16_t flag, uint16_t word, uint16_t types) {
	return (r.flags & flag) && (word & types) ? NGFindScreenRect(word & BINT_MASK_ID) : nullptr;
}

void Compose(const BinocularRecord &r) {
	Pixels &p = loaded.shown;
	p = loaded.picture;

	if (const NGScreenRect *q = (r.flags & BINF_LIGHT_SWITCH) ? NGFindScreenRect(r.lamp & BINT_MASK_ID) : nullptr) {
		const uint32_t rgb = RectColor(dials.lamp ? q->text_color : q->back_color, 0);
		if (r.lamp & BINT_ROUND)
			FillEllipse(p, q->x, q->y, q->w, q->h, rgb);
		else
			Fill(p, q->x, q->y, q->x + q->w + 1, q->y + q->h + 1, rgb);
	}

	if (const NGScreenRect *q = InstrumentRect(r, BINF_LIGHTNESS, r.light, BINT_PATTERN_BAR | BINT_BAR)) {
		const int32_t right = q->x + q->w + 1, bottom = q->y + q->h + 1;
		const int32_t end = q->x + (((dials.light < 0 ? 0 : dials.light) * q->w) >> 8) + 1;
		if (r.light & BINT_PATTERN_BAR)
			Fill(p, end, q->y, right, bottom, RectColor(q->back_color, 0));
		if (r.light & BINT_BAR) {
			Fill(p, q->x, q->y, right, bottom, RectColor(q->back_color, 0));
			Fill(p, q->x, q->y, end, bottom, RectColor(q->text_color, 0x00FFFFFF));
		}
	}

	if (const NGScreenRect *q = InstrumentRect(r, BINF_COMPASS, r.compass, BINT_STRIP))
		Copy(p, q->x, q->y, q->w, q->h, loaded.compass, dials.compass_x < 0 ? dials.compass_x + COMPASS_TURN : dials.compass_x, 0);

	if (const NGScreenRect *q = InstrumentRect(r, BINF_SEXTANT, r.sextant, BINT_STRIP))
		Copy(p, q->x, q->y, q->w, q->h, loaded.sextant, 0, dials.sextant_y);
}

// StampaTestoBinocular (0x100c83d5): letters a quarter higher than the rectangle, in its width
// and twice its height. The size is for this text only - TRNG writes it into the font's record.
void PrintValue(const BinocularRecord &r, uint16_t word, const std::string &text) {
	const NGScreenRect *q = NGFindScreenRect(word & BINT_MASK_ID);
	const NG_WINDOWS_FONT *font = RecordFont(r);
	if (!q || !font)
		return;

	const int32_t x = q->x * phd_winwidth / PICTURE_W, y = q->y * phd_winheight / PICTURE_H;
	const int32_t w = (int32_t)q->w * phd_winwidth / PICTURE_W, h = (int32_t)q->h * 2 * phd_winheight / PICTURE_H;
	const int32_t size = ((int32_t)q->h + (q->h >> 2)) * phd_winheight / PICTURE_H;
	if (size < 1)
		return;
	NGPrintWindowsFontText(font, x, y, w, h, size, text.c_str());
}

void PrintValues(const BinocularRecord &r) {
	char text[16];
	if ((r.flags & BINF_LIGHTNESS) && (r.light & BINT_NUMERIC) && dials.light >= 0) {
		snprintf(text, sizeof(text), "%d\xB0", dials.light * 40 >> 8);
		PrintValue(r, r.light, text);
	}
	if ((r.flags & BINF_COMPASS) && (r.compass & BINT_NUMERIC))
		PrintValue(r, r.compass, CompassText(dials.compass_degrees, (r.flags & BINF_NOTATION_EXTENDED) != 0));
	if ((r.flags & BINF_ZOOM) && (r.zoom & BINT_NUMERIC)) {
		snprintf(text, sizeof(text), "%0.1f", Magnification(BinocularRange));
		PrintValue(r, r.zoom, text);
	}
	if ((r.flags & BINF_SEXTANT) && (r.sextant & BINT_NUMERIC)) {
		snprintf(text, sizeof(text), "%d\xB0", dials.sextant_degrees);
		PrintValue(r, r.sextant, text);
	}
}

void PlayInstrumentSound(int32_t type) {
	const int32_t sound = NGCustSfx(type);
	if (sound >= 0 && sound < sample_lut_size)
		SoundEffect(sound, NULL, SFX_ALWAYS);
}

// The points of the light meter (BGFXRequestLightMeter) that the picture covers.
uint64_t CoveredPoints() {
	uint64_t covered = 0;
	for (int32_t x = 0; x < 8; x++) {
		for (int32_t y = 0; y < 8; y++) {
			const int32_t px = PICTURE_W * 3 / 8 + x * PICTURE_W / 32, py = PICTURE_H * 3 / 8 + y * PICTURE_H / 32;
			if (loaded.shown.bgra[((size_t)py * PICTURE_W + px) * 4 + 3])
				covered |= (uint64_t)1 << (x * 8 + y);
		}
	}
	return covered;
}

bool LoadPixels(uint16_t image_file, Pixels *out, const char *what) {
	if (NGReadImageFilePixels(image_file, &out->w, &out->h, &out->bgra))
		return true;
	NGLog(NG_LOG_TYPE_ERROR, "Customize=CUST_BINOCULARS: image%d.bmp for the %s cannot be read - no picture for the binoculars", (int32_t)(int16_t)image_file, what);
	return false;
}

bool Load(const BinocularRecord &r, uint16_t picture_file) {
	const struct {
		uint16_t flag, word, types;
		const char *what;
	} instruments[] = {
		{ BINF_LIGHT_SWITCH, r.lamp, 0xffff, "lamp" },
		{ BINF_LIGHTNESS, r.light, BINT_NUMERIC | BINT_PATTERN_BAR | BINT_BAR, "light meter" },
		{ BINF_COMPASS, r.compass, BINT_NUMERIC | BINT_STRIP, "compass" },
		{ BINF_ZOOM, r.zoom, BINT_NUMERIC, "zoom" },
		{ BINF_SEXTANT, r.sextant, BINT_NUMERIC | BINT_STRIP, "sextant" },
	};
	for (const auto &i : instruments) {
		if (!(r.flags & i.flag) || (i.types != 0xffff && !(i.word & i.types)))
			continue;
		if (!NGFindScreenRect(i.word & BINT_MASK_ID)) {
			NGLog(NG_LOG_TYPE_ERROR, "Customize=CUST_BINOCULARS: no Parameters=PARAM_RECT %d in this level for the %s - no picture for the binoculars, as TRNG",
			      i.word & BINT_MASK_ID, i.what);
			return false;
		}
		if (i.types != 0xffff && (i.word & BINT_NUMERIC) && !RecordFont(r)) {
			NGLog(NG_LOG_TYPE_ERROR, "Customize=CUST_BINOCULARS: no WindowsFont= %d in this level for the %s - no picture for the binoculars, as TRNG",
			      (int32_t)r.font, i.what);
			return false;
		}
	}

	const auto check_color = [](uint16_t word, int16_t NGScreenRect::*color, const char *what) {
		const int16_t id = NGFindScreenRect(word & BINT_MASK_ID)->*color;
		if (id < 0 || id >= MAX_NG_COLOR_RGB || !current_color_rgbs[id].defined)
			NGLog(NG_LOG_TYPE_ERROR, "Parameters=PARAM_RECT %d: its %s names ColorRGB= %d, which this level does not have", word & BINT_MASK_ID, what, (int32_t)id);
	};
	if (r.flags & BINF_LIGHT_SWITCH) {
		check_color(r.lamp, &NGScreenRect::text_color, "foreground");
		check_color(r.lamp, &NGScreenRect::back_color, "background");
	}
	if ((r.flags & BINF_LIGHTNESS) && (r.light & (BINT_PATTERN_BAR | BINT_BAR)))
		check_color(r.light, &NGScreenRect::back_color, "background");
	if ((r.flags & BINF_LIGHTNESS) && (r.light & BINT_BAR))
		check_color(r.light, &NGScreenRect::text_color, "foreground");

	Pixels file;
	if (!LoadPixels(picture_file, &file, "background"))
		return false;
	if ((r.flags & BINF_COMPASS) && (r.compass & BINT_STRIP) && !LoadPixels(r.compass_image, &loaded.compass, "compass"))
		return false;
	if ((r.flags & BINF_SEXTANT) && (r.sextant & BINT_STRIP) && !LoadPixels(r.sextant_image, &loaded.sextant, "sextant"))
		return false;

	if (file.w != PICTURE_W || file.h != PICTURE_H)
		NGLog(NG_LOG_TYPE_ERROR, "Customize=CUST_BINOCULARS: the binoculars' picture is %d x %d, not 1024 x 768 - cut or filled with black, as TRNG", file.w, file.h);

	loaded.picture.w = PICTURE_W;
	loaded.picture.h = PICTURE_H;
	loaded.picture.bgra.resize((size_t)PICTURE_W * PICTURE_H * 4);
	Fill(loaded.picture, 0, 0, PICTURE_W, PICTURE_H, 0);
	Copy(loaded.picture, 0, 0, PICTURE_W, PICTURE_H, file, 0, 0);
	return true;
}

}   // namespace

void NGResetBinocularRecords() {
	for (BinocularRecord &r : records)
		r = BinocularRecord();
	loaded.level = -1;
}

void NGRegisterBinoculars(int32_t level, const uint16_t *words, uint32_t word_count) {
	if (level < 0 || level >= MAX_NG_LEVELS)
		return;
	const auto word = [&](uint32_t i) { return i < word_count ? words[i] : (uint16_t)0xffff; };
	BinocularRecord r;
	r.is_set = true;
	// TRNG keeps an IGNORE here as it is: every flag on, rectangles and font missing, and the
	// level loses its picture.
	r.flags = word(0) == 0xffff ? 0 : word(0);
	r.compass_image = word(2);
	r.compass = word(3);
	r.sextant_image = word(4);
	r.sextant = word(5);
	r.light = word(6);
	r.zoom = word(7);
	r.lamp = word(8);
	r.font = (int16_t)word(9);
	for (int32_t l = level; l < (level == 0 ? MAX_NG_LEVELS : level + 1); l++)
		records[l] = r;
}

bool NGBinocularSuperZoom() {
	const BinocularRecord *r = Record();
	return r && (r->flags & BINF_SUPER_ZOOM);
}

int32_t NGBinocularZoomStep(bool walk) {
	int32_t step = ZOOM_STEP;
	// TRNG leaves the gradual step to the laser sight too, where nothing moves it on, and takes
	// Walk's 32 off whatever the step is: below 32 the zoom ran backwards.
	if (!LaserSight && loaded.ok && loaded.level == gfCurrentLevel) {
		const BinocularRecord *r = Record();
		if (r && (r->flags & BINF_PROGRESSIVE_ZOOM))
			step = (int32_t)view.zoom_step;
	}
	if (walk)
		step = step > 1 ? step / 2 : 1;
	return step;
}

bool NGBinocularInstrumentsReady(uint16_t picture_file) {
	const BinocularRecord *r = Record();
	if (!r)
		return true;

	if (loaded.level != gfCurrentLevel || loaded.generation != g_texture_pool_generation) {
		loaded.level = gfCurrentLevel;
		loaded.generation = g_texture_pool_generation;
		loaded.is_drawn = false;
		loaded.page = NGPixelPage();
		loaded.ok = Load(*r, picture_file);
		if (loaded.ok) {
			loaded.shown = loaded.picture;
			loaded.ok = NGSetPixelPage(&loaded.page, loaded.shown.bgra, PICTURE_W, PICTURE_H) >= 0;
		}
		if (Trace()) {
			fprintf(stderr, "INSTRUMENTS: level %d flags %#x compass %d %#x sextant %d %#x light %#x zoom %#x lamp %#x font %d: %s\n",
			        (int32_t)gfCurrentLevel, r->flags, (int32_t)(int16_t)r->compass_image, r->compass, (int32_t)(int16_t)r->sextant_image, r->sextant,
			        r->light, r->zoom, r->lamp, (int32_t)r->font, loaded.ok ? "ready" : "OFF");
			fflush(stderr);
		}
	}
	return loaded.ok;
}

bool NGDrawBinocularInstruments() {
	const BinocularRecord *r = Record();
	if (!r || !loaded.ok || loaded.level != gfCurrentLevel || loaded.generation != g_texture_pool_generation)
		return false;

	if (!view.has_frame || view.frame != (uint32_t)GlobalCounter) {
		view.has_frame = true;
		view.frame = (uint32_t)GlobalCounter;
		const int32_t keys = inputBusy;
		// One click for each press: TRNG remembers the last frame's keys only with the gradual zoom.
		const bool lamp_pressed = (keys & LAMP_KEYS) && !(view.old_keys & LAMP_KEYS);

		if ((r->flags & BINF_SOUND_ON_ZOOM) && (keys & ZOOM_KEYS) && BinocularRange != 128 && BinocularRange != NGBinocularMaxRange())
			PlayInstrumentSound(NG_TS_BINOCULAR_ZOOM);
		if ((r->flags & BINF_SOUND_ON_LIGHT) && lamp_pressed)
			PlayInstrumentSound(NG_TS_BINOCULAR_LIGHT);

		Step(*r, InstrumentRect(*r, BINF_COMPASS, r->compass, BINT_STRIP), InstrumentRect(*r, BINF_SEXTANT, r->sextant, BINT_STRIP),
		     keys, BinocularRange, lara.head_x_rot, lara.head_y_rot, lara_item->pos.y_rot);
		dials.light = (r->flags & BINF_LIGHTNESS) ? BGFXLightMeterValue() : -1;

		if (Trace()) {
			fprintf(stderr, "INSTRUMENTS: gc=%u keys %#x lamp %d%s light %d compass %d x %d swing %d sextant %d y %d swing %d zoom %0.1f step %d\n",
			        (uint32_t)GlobalCounter, (uint32_t)keys, (int32_t)dials.lamp, lamp_pressed ? " pressed" : "", dials.light, dials.compass_degrees, dials.compass_x, view.compass_swing,
			        dials.sextant_degrees, dials.sextant_y, view.sextant_swing, Magnification(BinocularRange), NGBinocularZoomStep(false));
			fflush(stderr);
		}
	}

	if (!loaded.is_drawn || !(loaded.drawn == dials)) {
		Compose(*r);
		NGSetPixelPage(&loaded.page, loaded.shown.bgra, PICTURE_W, PICTURE_H);
		loaded.drawn = dials;
		loaded.is_drawn = true;
	}

	NGDrawTexturedRect(loaded.page.page, phd_winxmin, phd_winymin, phd_winxmax + 1 - phd_winxmin, phd_winymax + 1 - phd_winymin,
	                   255, NG_DIARY_BACKGROUND_Z, true);
	PrintValues(*r);

	if (r->flags & BINF_LIGHTNESS)
		BGFXRequestLightMeter(CoveredPoints());
	return true;
}

void NGResetBinocularView() {
	view = View();
	BGFXResetLightMeter();
}

// T4P_DEBUG_BINOCULARS_TWIN=<file> - tools/dll_twin/binoculars_cmp.sh: what the routine makes of
// the file's frames, into <file>.port, for the comparison with the DLL's.
//   R <flags> <compass rect width> <sextant rect height>       the binoculars are taken up
//   F <keys> <zoom> <head x> <head y> <Lara's facing>          one frame
void NGDebugBinocularsTwin() {
	static bool done = false;
	const char *path = T4P_GETENV("T4P_DEBUG_BINOCULARS_TWIN");
	if (done || !path)
		return;
	done = true;
	FILE *in = fopen(path, "r");
	FILE *out = in ? fopen((std::string(path) + ".port").c_str(), "w") : NULL;
	if (!out) {
		if (in)
			fclose(in);
		return;
	}
	const View view_before = view;
	const Dials dials_before = dials;
	BinocularRecord r;
	NGScreenRect compass = {}, sextant = {};
	char line[256];
	while (fgets(line, sizeof(line), in)) {
		uint32_t a = 0, b = 0, c = 0;
		int32_t zoom = 0, x = 0, y = 0, facing = 0;
		if (sscanf(line, "R %x %u %u", &a, &b, &c) == 3) {
			r.flags = (uint16_t)a;
			compass.w = (uint16_t)b;
			sextant.h = (uint16_t)c;
			view = View();
			fprintf(out, "R\n");
		} else if (sscanf(line, "F %x %d %d %d %d", &a, &zoom, &x, &y, &facing) == 5) {
			Step(r, &compass, &sextant, (int32_t)a, zoom, x, y, facing);
			fprintf(out, "F %d %d %d %s %d %d %0.1f %d\n", dials.compass_x, dials.sextant_y, dials.lamp ? 1 : 0,
			        CompassText(dials.compass_degrees, (r.flags & BINF_NOTATION_EXTENDED) != 0).c_str(), dials.compass_degrees,
			        dials.sextant_degrees, Magnification(zoom), (int32_t)view.zoom_step);
		}
	}
	fclose(in);
	fclose(out);
	view = view_before;
	dials = dials_before;
	fprintf(stderr, "BINOCULARS_TWIN: done\n");
	fflush(stderr);
}

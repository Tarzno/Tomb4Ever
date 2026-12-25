#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>

// Plugin_AkyVMix03's flipeffects 602 (ambience), 605 (colours of TRNG's bars), 606 (Lara's grip), 607 (walking mode), 608 (clips) and
// 609 (room properties), and condition 108, as rules that know nothing of the engine (log 1309). They ask and act through `Host`:
// trng_akyvmix03_tools.cpp is the engine's; tools/by_log/s1309/ compiles the same file into a library and runs it beside the plugin's own
// code (one build, md5 200217aa).
//
// AKY03_FAULT(n) is an error of the plugin that is CORRECTED here (docs/deliberate-deviations.md,
// log 1309). In the engine it is `false`; the test switches each one on to compare with the plugin as it ships.

#ifdef AKY03_TEST
extern uint32_t aky03_faults;
#define AKY03_FAULT(n) ((aky03_faults >> (n) & 1) != 0)
#else
#define AKY03_FAULT(n) false
#endif

namespace aky03 {

enum FaultNumber {
	FAULT_WATER_OUTSIDE,    // 602: a camera in a water room that is "outside" too has no ambience of its own
	FAULT_NO_TRACK,         // 602: a track left out (IGNORE) asks for track 255
	FAULT_BAR_LOADING,      // 605: bar 3, the loading bar, colours custom bar 1
	FAULT_LOCAL_LONG,       // 605: Local Long Alfa .. Gamma read the Global ones
	FAULT_GRIP_GROUPS,      // 606: one of the three words left out (IGNORE) means everything, and its strength counts
	FAULT_GRIP_KEY_LOST,    // 606: the action key stays off for good, or comes back early
	FAULT_GRIP_SOUND,       // 606: given again while its sound plays, that sound never ends
	FAULT_SCANCODE,         // 606: the keys above 127 (arrows, right Ctrl ..) are never heard
	FAULT_LINE_DISTANCE,    // 606: the text's second and third line stand in pixels of a window 480 high
	FAULT_WALK_MENUS,       // 607: the walk key switches the mode in the menus too
	FAULT_WALK_SPEED,       // 607: the side steps' speed is 9 afterwards, whatever the level's Lara has
	FAULT_CLIP_READY,       // 608: a gun put away comes back
	FAULT_CLIP_KIND,        // 608: flash grenades count as ordinary ones
	FAULT_CLIP_PLACE,       // 608: the grenade gun shares a byte with the pistols
	FAULT_CLIP_UNLIMITED,   // 608: unlimited ammunition is 65535 rounds, the shotgun's none
	FAULT_ROOM_KEEP,        // 609: without a place to keep it, a strength goes to another room
	FAULT_ROOM_PATHS,       // 609: at once three properties are left out, on leaving a room two others
	FAULT_CLIP_WEAPON,      // 608: a record of no weapon changes the last one's clip
	FAULT_CLIP_NO_RECORD,   // 608: without any record sound 0, a footstep, is heard whenever another ammunition is loaded
};

static const uint16_t NONE = 0xffff;

enum Key { KEY_WALK = 7, KEY_INVENTORY = 14 };   // TRNG's commands (flipeffect 53)

struct RoomView {
	uint16_t flags;
	int8_t effect;        // the strength of its water / mist, room + 0x36
	int16_t flip_room;    // -1 none
	uint8_t flip_number;
};

struct Text {
	int32_t x, y;
	uint8_t size;         // 1 little, 2 half, 3 normal, 4 double
	uint8_t colour;       // 1 .. 8
	char text[160];
};

struct Host {
	virtual ~Host() {}
	// Lara
	virtual int32_t LaraAnim() = 0;                  // counted from her first animation
	virtual int32_t LaraState() = 0;
	virtual int32_t LaraFrameInAnim(int32_t anim) = 0;   // her frame counted from the first one of that animation
	virtual bool LaraDoes(int32_t action) = 0;       // TRNG's condition 5
	virtual void LaraForce(int32_t anim, int32_t next_state) = 0;   // the SDK's ForceAnimationForLara: nothing when she is in it; -1 = the animation's state
	virtual void LaraForceByFlip(int32_t anim, int32_t extra) = 0;  // TRNG's flipeffects 77 / 80
	virtual void LaraSpeedNotNegative() = 0;
	virtual int32_t AnimSpeed(int32_t anim) = 0;     // 16.16
	virtual void SetAnimSpeed(int32_t anim, int32_t speed) = 0;
	virtual void SetGunStatus(int32_t status) = 0;   // 0 hands free, 4 ready
	virtual int32_t Weapon() = 0;                    // savegame memory 7: 1 pistols, 2 revolver, 3 uzi, 4 shotgun, 5 grenade gun, 6 crossbow
	virtual bool HoldsWeapon(int32_t weapon) = 0;    // TRNG's condition 35
	virtual int32_t WeaponFlags(int32_t weapon) = 0; // 4, 5, 6: 8 / 0x10 / 0x20 the ammunition that is loaded
	virtual int32_t Ammo(int32_t kind) = 0;          // savegame memory 61 .. 71: pistols, uzi, revolver, shotgun 2 x, grenades 3 x, bolts 3 x; -1 unlimited
	virtual int32_t ArmFrame() = 0;                  // savegame memory 90, 91
	virtual int32_t ArmAnim() = 0;
	virtual int32_t WeaponFirstAnim(int32_t index) = 0;   // of the gun's animation slot, by clip index
	virtual int32_t PuzzleItems(int32_t number) = 0;      // 1 .. 12
	virtual void SetPuzzleItems(int32_t number, int32_t count) = 0;
	virtual int32_t Health(int32_t bar) = 0;         // 0 health (1000), 1 dash (120), 2 air (1800), 7 damage, 8 cold (10000)
	// Keys
	virtual bool KeyDown(int32_t scancode) = 0;
	virtual bool WalkKey() = 0;                      // the key itself, not a simulated one
	virtual bool SideStepKey() = 0;
	virtual void Press(Key key) = 0;                 // flipeffect 53, once
	virtual void ActionKey(bool on) = 0;             // flipeffects 51 / 52, command 9
	// The level
	virtual int32_t CameraRoom() = 0;
	virtual int32_t LaraRoom() = 0;
	virtual int32_t ItemRoom(int32_t ngle_item) = 0;
	virtual int32_t NgleRoom(int32_t ngle_room) = 0;
	virtual bool Room(int32_t room, RoomView *out) = 0;
	virtual void SetRoom(int32_t room, const RoomView &view) = 0;
	virtual void Weather(int32_t room, int32_t strength) = 0;   // flipeffect 117, 1 .. 4
	virtual bool FlipMapOn(int32_t number) = 0;
	virtual bool GroupIsTrue(int32_t group) = 0;     // TRNG's condition 15
	virtual int32_t Variable(int32_t code) = 0;
	virtual void SetVariable(int32_t code, int32_t value) = 0;
	virtual void PlayTrack(int32_t channel, int32_t track) = 0;   // looped
	virtual void StopTrack(int32_t channel) = 0;
	virtual bool SoundPlays(int32_t sound) = 0;      // TRNG's condition 85
	virtual void PlaySound(int32_t sound, bool once) = 0;   // flipeffects 70 / 71, (E) 31 or 0 "until stopped"
	virtual void StopSound(int32_t sound) = 0;
	// The screen
	virtual bool Menu() = 0;                         // the pause, the inventory ..: the picture stands
	virtual bool Texts() = 0;                        // no menu, and the level is not being left (flipeffects 592 / 594)
	virtual int32_t ScreenWidth() = 0;
	virtual int32_t ScreenHeight() = 0;
	virtual bool Colour(int32_t id, uint32_t *rgb) = 0;
	virtual const char *String(int32_t id) = 0;      // an NG string
	virtual void BarColours(int32_t bar, const uint32_t *fill, const uint32_t *back) = 0;   // NULL = as it is
	virtual void GripBar(int32_t x, int32_t y, int32_t width, int32_t height, const uint32_t *fill, const uint32_t *back, int32_t percent) = 0;
	virtual void HideGripBar() = 0;
	virtual void Print(const Text &text) = 0;
	virtual void WalkSign(const uint16_t *rect, int32_t slot, int32_t sprite, int32_t opacity) = 0;
};

static inline int32_t Byte(uint16_t word) { return (int8_t)(word & 0xff); }

// An NG string as printf's format with one or two numbers. A conversion too many, or another one than a number, is printed as written.
static inline void Format(char *out, size_t size, const char *format, int32_t count, int32_t a, int32_t b, int32_t c = 0) {
	const int32_t value[3] = {a, b, c};
	size_t n = 0;
	int32_t used = 0;
	for (const char *p = format ? format : ""; *p && n + 1 < size; p++) {
		if (*p != '%') {
			out[n++] = *p;
			continue;
		}
		if (p[1] == '%') {
			out[n++] = '%';
			p++;
			continue;
		}
		const char *e = p + 1;
		while ((*e >= '0' && *e <= '9') || *e == '-' || *e == ' ' || *e == '+')
			e++;
		if ((*e != 'd' && *e != 'i' && *e != 'u') || used >= count || e - p > 8) {
			out[n++] = *p;
			continue;
		}
		char one[12] = {}, number[24];
		memcpy(one, p, (size_t)(e - p + 1));
		snprintf(number, sizeof(number), one, value[used++]);
		for (const char *q = number; *q && n + 1 < size; q++)
			out[n++] = *q;
		p = e;
	}
	out[n] = 0;
}

// ---------------------------------------------------------------------------
// Colours by value: 605 for TRNG's bars, 606 for the grip bar
// ---------------------------------------------------------------------------

struct Turn {        // of a pulse or a blink
	int16_t count;
	uint8_t back;
};

// One frame of a turn: true = towards the second colour, at `*at` of `period`. The frame that ends one half shows the other's first
// step, so a whole turn is 2 * period - 1 frames.
static inline bool TurnFrame(Turn &t, int32_t period, int32_t *at) {
	bool away = true;
	*at = 0;
	if (period <= 0)      // the plugin divides by it
		return true;
	if (!t.back) {
		*at = t.count;
		if (t.count < period)
			t.count++;
		if (t.count == period) {
			t.count = 0;
			t.back = 1;
		}
	}
	if (t.back) {
		away = false;
		*at = t.count;
		if (t.count < period)
			t.count++;
		if (t.count == period) {
			t.count = 0;
			t.back = 0;
		}
	}
	return away;
}

static inline uint32_t Between(uint32_t from, uint32_t to, int32_t at, int32_t of) {   // each channel cut towards `from`
	uint32_t out = 0;
	for (int32_t shift = 0; shift <= 16; shift += 8) {
		const int32_t a = from >> shift & 0xff, b = to >> shift & 0xff;
		out |= (uint32_t)(a + (b - a) * at / of) << shift;
	}
	return out;
}

struct Shade {       // what one of a bar's two colours becomes; NULL-like when nothing is to change
	bool set;
	uint32_t rgb;
};

static inline Shade Take(Host &h, uint16_t id) {
	Shade s = {false, 0};
	s.set = id != NONE && h.Colour((int16_t)id, &s.rgb);
	return s;
}

// value of `full` in the hundredths the plugin counts in: 0 .. 99, 100 = full, -1 = outside
static inline int32_t Hundredth(int32_t value, int32_t full) {
	if (value >= full)
		return 100;
	if (value <= 0)
		return 0;
	int32_t k = value * 100 / full;
	while (k < 99 && (k + 1) * full / 100 <= value)
		k++;
	return k;
}

static inline Shade Gradient(Host &h, uint16_t at_full, uint16_t at_none, int32_t hundredth) {
	Shade a = Take(h, at_full), c = Take(h, at_none);
	if (a.set && c.set && hundredth < 100)
		a.rgb = Between(c.rgb, a.rgb, hundredth, 100);
	return a;
}

static inline Shade Pulse(Host &h, uint16_t first, uint16_t second, Turn &turn, int32_t period) {
	Shade a = Take(h, first), c = Take(h, second);
	int32_t at;
	const bool away = TurnFrame(turn, period, &at);
	if (!a.set || !c.set || period <= 0)
		return a;
	a.rgb = away ? Between(a.rgb, c.rgb, at, period) : Between(c.rgb, a.rgb, at, period);
	return a;
}

static inline Shade Blink(Host &h, uint16_t first, uint16_t second, Turn &turn, int32_t period) {
	int32_t at;
	return Take(h, TurnFrame(turn, period, &at) ? first : second);
}

// Which of four: the first at or above the first of three thresholds in percent, .. the last below all of them. A threshold left out
// (IGNORE) ends the list: what is below the one before it has its colour. (The plugin wrote whatever stood on its stack.)
static inline int32_t Step(int64_t value, int64_t full, const uint8_t *threshold) {
	for (int32_t i = 0; i < 3; i++) {
		if (threshold[i] == 0xff || value * 100 >= full * (int8_t)threshold[i])
			return i;
	}
	return 3;
}

// ---------------------------------------------------------------------------
// 602: a track for inside, one for outside and one for under water, by the camera's room
// ---------------------------------------------------------------------------
//
// Parameters= category 1: id, channel (1, 2), when it begins (0 at once, 1 when the camera's surroundings change; for "stop" also 2: at once
// and without another track), the three tracks, the track to end with (IGNORE = silence). (E) 0 on, 1 off.

struct Ambience {
	uint8_t channel, begin;
	uint16_t track[3], last;
	uint8_t on;           // 1 on, 2 waiting for its end
	uint8_t step;         // 0 not begun, 2 plays
	uint8_t end_step;
	uint8_t first, now, next, end_now, end_first;   // 1 inside, 2 outside, 3 under water
};

static inline void Surroundings(Host &h, uint8_t *what) {
	RoomView r;
	if (!h.Room(h.CameraRoom(), &r))
		return;
	const bool water = (r.flags & 5) != 0, outside = (r.flags & 0x20) != 0;
	if (water && outside && AKY03_FAULT(FAULT_WATER_OUTSIDE))
		return;   // what it was
	*what = water ? 3 : outside ? 2 : 1;
}

static inline void AmbienceTrack(Ambience &a, Host &h, uint16_t track) {
	if (a.channel != 1 && a.channel != 2)
		return;
	if (track == NONE && !AKY03_FAULT(FAULT_NO_TRACK))
		return;
	h.PlayTrack(a.channel, (int16_t)track);
}

static inline void AmbienceFlip(Ambience &a, Host &h, const uint16_t *w, int32_t extra) {
	a.channel = (uint8_t)w[1];
	a.begin = (uint8_t)w[2];
	for (int32_t i = 0; i < 3; i++)
		a.track[i] = w[3 + i];
	a.last = w[6];
	a.on = 0;
	if (extra == 0) {
		a.on = 1;
		a.step = 0;
		a.now = 0;
		Surroundings(h, &a.first);
	} else if (extra == 1 && a.begin != 2) {
		a.on = 2;
		a.end_step = 0;
		a.end_now = 0;
		Surroundings(h, &a.end_first);
	}
}

static inline void AmbienceFrame(Ambience &a, Host &h) {
	if (a.on == 1) {
		if (a.step == 0) {
			if (a.begin == 0) {
				a.now = a.first;
				a.step = 1;
			} else {
				Surroundings(h, &a.now);
				if (a.now != a.first)
					a.step = 1;
			}
		}
		if (a.step == 1) {
			if (a.now >= 1 && a.now <= 3)
				AmbienceTrack(a, h, a.track[a.now - 1]);
			a.step = 2;
		}
		if (a.step == 2) {
			Surroundings(h, &a.next);
			if (a.next != a.now)
				a.step = 3;
		}
		if (a.step == 3) {
			if (a.next >= 1 && a.next <= 3)
				AmbienceTrack(a, h, a.track[a.next - 1]);
			a.step = 2;
			a.now = a.next;
		}
	}
	if (a.on == 2) {
		if (a.end_step == 0) {
			if (a.begin == 0) {
				a.end_step = 1;
				a.end_now = a.end_first;
			} else {
				Surroundings(h, &a.end_now);
				if (a.end_now == a.end_first)
					return;
				a.end_step = 1;
			}
		}
		if (a.last != NONE)
			AmbienceTrack(a, h, a.last);
		else if (a.channel == 1 || a.channel == 2)
			h.StopTrack(a.channel);
		a.on = 0;
	}
}

// ---------------------------------------------------------------------------
// 605: other colours for TRNG's bars
// ---------------------------------------------------------------------------
//
// Parameters= category 10: id, the bar (BAR_: 0 health, 1 dash, 2 air, 4 .. 7 custom 1 .. 4, 8 damage, 9 cold), the mode, three thresholds in
// percent, four colours of the bar, four of its background, the variable a custom bar shows. Modes: 0 the second colour; 1 one of the four by
// the thresholds; 2 from the first (full) to the third (empty); 3 a pulse between the first and the third, the fourth being the frames; 4 the
// first, below the first threshold a blink of the second and the third; 5 the first, once: "as it was". (E) 0 on, 1 off (the bar keeps the
// colours it has).

static const int32_t BARS = 9;

struct BarColour {
	uint8_t mode, threshold[3];
	uint16_t fill[4], back[4];
	uint16_t variable;
	uint8_t on;
	Turn fill_turn, back_turn;
};

struct BarSet {
	BarColour bar[BARS];
	uint8_t last;      // the bar named last
};

static inline int32_t BarValue(Host &h, int32_t bar, const BarColour &b, int32_t *full) {
	static const int32_t fulls[BARS] = {1000, 120, 1800, 100, 100, 100, 100, 10000, 10000};
	*full = fulls[bar];
	if (bar < 3 || bar > 6)
		return h.Health(bar);
	int32_t code = b.variable;
	if (AKY03_FAULT(FAULT_LOCAL_LONG) && code >= 0x70 && code <= 0x72)
		code -= 0x40;
	return h.Variable(code);
}

static inline void BarFlip(BarSet &s, Host &h, const uint16_t *w, int32_t extra) {
	int32_t bar = (uint8_t)w[1];
	if (bar == 3 && !AKY03_FAULT(FAULT_BAR_LOADING))
		return;
	if (bar > 3)
		bar--;
	if (bar >= BARS)
		return;
	s.last = (uint8_t)bar;
	BarColour &b = s.bar[bar];
	b.mode = (uint8_t)w[2];
	for (int32_t i = 0; i < 3; i++)
		b.threshold[i] = (uint8_t)w[3 + i];
	for (int32_t i = 0; i < 4; i++) {
		b.fill[i] = w[6 + i];
		b.back[i] = w[10 + i];
	}
	b.variable = w[14];
	b.fill_turn = b.back_turn = {0, 0};
	if (b.mode != 5) {
		if (extra == 0)
			b.on = 1;
		else if (extra == 1)
			b.on = 0;
		return;
	}
	if (extra != 0)
		return;
	b.on = 0;
	const Shade fill = Take(h, b.fill[0]), back = Take(h, b.back[0]);
	h.BarColours(bar, fill.set ? &fill.rgb : NULL, back.set ? &back.rgb : NULL);
}

static inline void BarFrame(BarSet &s, Host &h) {
	for (int32_t i = 0; i < BARS; i++) {
		BarColour &b = s.bar[i];
		if (b.on != 1)
			continue;
		int32_t full;
		const int32_t value = BarValue(h, i, b, &full);
		Shade fill = {false, 0}, back = {false, 0};
		switch (b.mode) {
			case 0:
				fill = Take(h, b.fill[1]);
				back = Take(h, b.back[1]);
				break;
			case 1: {
				const int32_t k = Step(value, full, b.threshold);
				fill = Take(h, b.fill[k]);
				back = Take(h, b.back[k]);
				break;
			}
			case 2: {
				const int32_t k = Hundredth(value, full);
				fill = Gradient(h, b.fill[0], b.fill[2], k);
				back = Gradient(h, b.back[0], b.back[2], k);
				break;
			}
			case 3:
				fill = Pulse(h, b.fill[0], b.fill[2], b.fill_turn, (int16_t)b.fill[3]);
				back = Pulse(h, b.back[0], b.back[2], b.back_turn, (int16_t)b.back[3]);
				break;
			case 4:
				if ((int64_t)value * 100 >= (int64_t)full * (int8_t)b.threshold[0]) {
					fill = Take(h, b.fill[0]);
					back = Take(h, b.back[0]);
				} else {
					fill = Blink(h, b.fill[1], b.fill[2], b.fill_turn, (int16_t)b.fill[3]);
					back = Blink(h, b.back[1], b.back[2], b.back_turn, (int16_t)b.back[3]);
				}
				break;
			default:
				break;
		}
		if (fill.set || back.set)
			h.BarColours(i, fill.set ? &fill.rgb : NULL, back.set ? &back.rgb : NULL);
	}
}

// ---------------------------------------------------------------------------
// 606: the strength of Lara's hands. Condition 108 asks how much is left
// ---------------------------------------------------------------------------
//
// Parameters= category 11: id, three words of what costs strength (HANGS_*; IGNORE = nothing) and for each how many percent a second (4 .. 6), how many percent a
// second come back (7; IGNORE = all at once), how many frames the full bar stays (8; IGNORE none, 0 for ever), a puzzle item that gives
// strength (9), how much (10), its key (11), its sound (12), the bar's place and size in thousandths (13 .. 16), its colour and its
// background's (17, 18), the mode (19: IGNORE = these two, 1 .. 4 as in 605), thresholds (20 .. 22), more colours (23 .. 28), periods (29, 30),
// a sound below the first threshold in mode 4 (31; negative: only while she holds on), the text's distance from the bar (32, 33), size (34),
// colour (35), kind (36), distance of its lines (37) and strings (38 .. 40). A kind has a digit per line: 1 the string, 2 with the percent, 3
// with the number of items, 4 with both, 5 the other way round. (E) 0 on, 1 off.

enum {
	HANGS_LEDGE = 0x001, HANGS_MONKEY = 0x002, HANGS_ROPE = 0x004, HANGS_ZIP_LINE = 0x008, HANGS_PARALLEL_BAR = 0x010, HANGS_POLE = 0x020,
	HANGS_ROPE_MOVES = 0x040, HANGS_POLE_MOVES = 0x080, HANGS_WALL = 0x100,
};

struct Grip {
	uint16_t w[41];
	uint8_t on;
	int8_t percent;
	int32_t strength, second;      // thousandths of a percent: now, and when this second began
	uint8_t up, down;              // frames of this second
	int8_t rate;                   // percent a second
	uint8_t rate_changed;
	uint8_t let_go;                // her strength is gone: the action key is off for a second
	uint8_t rest;                  // [port] how much of that second is over
	uint16_t full;                 // frames the full bar has stood
	uint8_t eaten;                 // 1 a strength item is being used, 2 until the key is up
	uint8_t holds;                 // she holds on to something
	uint8_t texts;
	uint8_t sounds;
	Turn fill_turn, back_turn;
};

static const int32_t FULL_STRENGTH = 100000;

static inline void GripSound(Grip &g, Host &h) {
	const int16_t sound = (int16_t)g.w[31];
	if (g.sounds != 1)
		return;
	if (sound != -1)
		h.StopSound(sound < 0 ? -sound : sound);
	g.sounds = 0;
}

static inline void GripFlip(Grip &g, Host &h, const uint16_t *w, int32_t extra) {
	if (g.let_go && !AKY03_FAULT(FAULT_GRIP_KEY_LOST))
		h.ActionKey(true);
	if (!AKY03_FAULT(FAULT_GRIP_SOUND))
		GripSound(g, h);
	memcpy(g.w, w, sizeof(g.w));
	g.fill_turn = g.back_turn = {0, 0};
	g.sounds = 0;
	g.strength = g.second = FULL_STRENGTH;
	g.percent = 100;
	g.full = 0;
	g.rate = 0;
	g.eaten = 0;
	g.holds = 0;
	g.rate_changed = 0;
	g.up = g.down = g.let_go = g.rest = 0;
	if (extra == 0) {
		g.on = 1;
		g.texts = w[32] != NONE && w[33] != NONE && (w[34] & 0xff) != 0xff && (w[35] & 0xff) != 0xff && w[36] != NONE && w[38] != NONE;
	} else if (extra == 1) {
		g.on = 0;
		g.texts = 0;
		h.HideGripBar();
		if (AKY03_FAULT(FAULT_GRIP_SOUND)) {   // the new record's sound, playing or not
			g.sounds = 1;
			GripSound(g, h);
		}
	}
}

static inline bool GripHolds(Host &h, int32_t what) {
	const int32_t anim = h.LaraAnim();
	switch (what) {
		case HANGS_LEDGE: return (h.LaraDoes(18) && anim != 271 && anim != 272) || (anim >= 355 && anim <= 362);
		case HANGS_MONKEY: return h.LaraDoes(12);
		case HANGS_ROPE: return anim == 373 || anim == 384 || anim == 394;
		case HANGS_ZIP_LINE: return anim == 215;
		case HANGS_PARALLEL_BAR: return anim == 462;
		case HANGS_POLE: return anim == 331 || anim == 337;
		case HANGS_ROPE_MOVES: return anim == 374 || anim == 375 || anim == 376 || anim == 385 || anim == 387 || anim == 392 || anim == 393;
		case HANGS_POLE_MOVES: return (h.LaraState() >= 100 && h.LaraState() <= 103) || anim == 327 || anim == 328;
		case HANGS_WALL: return h.LaraDoes(0) || (anim >= 363 && anim <= 370);
		default: return false;
	}
}

static inline bool GripNames(const Grip &g, int32_t k, int32_t what) {
	return (g.w[k] & what) && (g.w[k] != NONE || AKY03_FAULT(FAULT_GRIP_GROUPS));
}

static inline void GripFull(Grip &g) {
	g.strength = g.second = FULL_STRENGTH;
	g.percent = 100;
}

static inline void GripBarAndText(Grip &g, Host &h);

static inline void GripFrame(Grip &g, Host &h) {
	if (g.on != 1)
		return;
	const uint8_t back = (uint8_t)g.w[7];
	const bool menu = h.Menu(), as_plugin = AKY03_FAULT(FAULT_GRIP_KEY_LOST);
	bool show = false;
	int8_t rate_before = 0;
	g.holds = 0;

	if (g.let_go && as_plugin) {
		if (g.up == 0) {
			if (h.LaraAnim() == 376)
				h.LaraForceByFlip(256 + 0x76, 0);
			h.ActionKey(false);
		}
		if (back == 0xff && g.up < 29)
			g.up++;
		if (g.up == 29) {
			h.ActionKey(true);
			if (back == 0xff)
				g.up = 0;
			g.let_go = 0;
		}
	} else if (g.let_go && menu) {
		h.ActionKey(true);   // for the menu
	} else if (g.let_go) {
		if (g.rest == 0 && h.LaraAnim() == 376)
			h.LaraForceByFlip(256 + 0x76, 0);
		if (g.rest == (back == 0xff ? 28 : 29)) {
			h.ActionKey(true);
			g.let_go = g.rest = 0;
		} else {
			h.ActionKey(false);
			g.rest++;
		}
	}
	if (!g.let_go) {
		rate_before = g.rate;
		for (int32_t what = HANGS_LEDGE; what <= HANGS_WALL; what <<= 1) {
			bool asked = false;
			for (int32_t k = 1; k <= 3; k++)
				asked = asked || GripNames(g, k, what);
			if (!asked || !GripHolds(h, what))
				continue;
			g.holds = 1;
			for (int32_t k = 1; k <= 3; k++) {
				if (GripNames(g, k, what))
					g.rate = (int8_t)g.w[3 + k];
			}
		}
	}

	const int32_t loss = g.rate * 1000 / 30, gain = (int8_t)back * 1000 / 30;
	if (menu) {
		if (as_plugin)
			h.ActionKey(true);
	} else if (!g.holds) {
		g.down = 0;
		if (g.strength < FULL_STRENGTH) {
			show = true;
			g.full = 0;
			if (back == 0xff) {
				g.strength = FULL_STRENGTH;
				g.percent = 100;
			} else {
				if (g.up < 30) {
					if (g.up == 0)
						g.second = g.strength;
					g.up++;
					g.strength += gain;
					if (g.strength > FULL_STRENGTH)
						GripFull(g);
					else
						g.percent = (int8_t)(g.strength / 1000);
				}
				if (g.up == 30) {
					g.up = 0;
					if (g.strength + gain > FULL_STRENGTH) {
						GripFull(g);
					} else {
						g.second += (int8_t)back * 1000;
						g.strength = g.second;
						g.percent = (int8_t)(g.strength / 1000);
					}
				}
			}
		} else {
			const int16_t stays = (int16_t)g.w[8];
			if (stays == 0) {
				show = true;
			} else if (stays > 0 && (int16_t)g.full < stays) {
				g.full++;
				show = (int16_t)g.full != stays;
			}
			if (!show) {
				h.HideGripBar();
				GripSound(g, h);
			}
		}
	} else {
		g.up = 0;
		show = true;
		g.full = 0;
		if (g.strength <= 0) {
			g.let_go = 1;
			g.rest = 0;
		} else {
			if (g.down < 30) {
				if (g.down == 0)
					g.second = g.strength;
				else if (rate_before != g.rate)
					g.rate_changed = 1;
				g.down++;
				g.strength -= loss;
				if (g.strength < 0)
					g.strength = g.second = 0;
				g.percent = (int8_t)(g.strength / 1000);
			}
			if (g.down == 30) {
				g.down = 0;
				if (g.strength - loss < 0) {
					g.strength = g.second = 0;
					g.percent = 0;
				} else if (!g.rate_changed) {
					g.second -= g.rate * 1000;
					g.strength = g.second;
				} else {
					g.rate_changed = 0;
					g.second = g.strength;
				}
			}
		}
	}

	// The strength item: by its key, or by a trigger that puts 1 into Local Byte Beta4 (0x47)
	const uint8_t key = (uint8_t)g.w[11];
	const int32_t scancode = AKY03_FAULT(FAULT_SCANCODE) && key > 127 ? -1 : key;
	const bool key_down = key != 0xff && scancode >= 0 && h.KeyDown(scancode);
	if ((key_down || h.Variable(0x47) == 1) && g.eaten == 0 && g.percent < 100 && g.w[9] >= 175 && g.w[9] <= 186) {
		const int32_t number = g.w[9] - 174, count = h.PuzzleItems(number);
		if (count > 0) {
			h.SetPuzzleItems(number, count - 1);
			g.eaten = 1;
			h.SetVariable(0x47, 0);
		}
	}
	if (g.eaten == 1) {
		if (g.w[12] != NONE && !h.SoundPlays((int16_t)g.w[12]))
			h.PlaySound((int16_t)g.w[12], true);
		const int32_t more = (int8_t)g.w[10];
		g.down = g.up = 0;
		if (g.percent + more > 100) {
			GripFull(g);
		} else {
			g.strength += more * 1000;
			g.percent = (int8_t)(g.strength / 1000);
			g.second = as_plugin ? g.percent : g.strength;   // (read again only after it was set anew)
		}
		if (menu)
			h.Press(KEY_INVENTORY);
		g.eaten = 2;
	}
	if (g.eaten == 2 && !(key != 0xff && scancode >= 0 && h.KeyDown(scancode)) && h.Variable(0x47) == 0)
		g.eaten = 0;

	if (show)
		GripBarAndText(g, h);
	if (menu)
		GripSound(g, h);
}

// The lines of a kind: at most one with the percent and one with the count, 0 = no such kind.
static inline int32_t GripLines(int32_t kind, uint8_t *line) {
	int32_t count = 0, percents = 0, items = 0;
	uint8_t digit[3];
	for (; kind > 0; kind /= 10) {
		if (count == 3 || kind % 10 < 1 || kind % 10 > 5)
			return 0;
		digit[count++] = (uint8_t)(kind % 10);
	}
	for (int32_t i = 0; i < count; i++) {
		line[i] = digit[count - 1 - i];
		percents += line[i] == 2 || line[i] >= 4;
		items += line[i] >= 3;
	}
	return percents > 1 || items > 1 ? 0 : count;
}

static inline void GripBarAndText(Grip &g, Host &h) {
	const uint16_t *w = g.w;
	const uint8_t threshold[3] = {(uint8_t)w[20], (uint8_t)w[21], (uint8_t)w[22]};
	Shade fill = {false, 0}, back = {false, 0};
	switch ((uint8_t)w[19]) {
		case 0xff:
			fill = Take(h, w[17]);
			back = Take(h, w[18]);
			break;
		case 1: {
			const int32_t k = Step(g.percent, 100, threshold);
			fill = Take(h, k ? w[22 + k] : w[17]);
			back = Take(h, k ? w[25 + k] : w[18]);
			break;
		}
		case 2:
			fill = Gradient(h, w[17], w[23], g.percent);
			back = Gradient(h, w[18], w[26], g.percent);
			break;
		case 3:
			fill = Pulse(h, w[17], w[23], g.fill_turn, (int16_t)w[29]);
			back = Pulse(h, w[18], w[26], g.back_turn, (int16_t)w[30]);
			break;
		case 4:
			if (g.percent >= (int8_t)threshold[0]) {
				fill = Take(h, w[17]);
				back = Take(h, w[18]);
				GripSound(g, h);
			} else {
				const int16_t sound = (int16_t)w[31];
				if (sound >= 0) {
					if (!h.SoundPlays(sound)) {
						g.sounds = 1;
						h.PlaySound(sound, false);
					}
				} else if (sound < -1) {
					if (!g.holds) {
						h.StopSound(-sound);
					} else if (!h.SoundPlays(-sound)) {
						g.sounds = 1;
						h.PlaySound(-sound, false);
					}
				}
				fill = Blink(h, w[23], w[24], g.fill_turn, (int16_t)w[29]);
				back = Blink(h, w[26], w[27], g.back_turn, (int16_t)w[30]);
			}
			break;
		default:
			break;
	}
	const int32_t x = w[13] * 640 / 1000, y = w[14] * 480 / 1000;
	h.GripBar(x, y, w[15] * 640 / 1000, w[16] * 480 / 1000 & 0xff, fill.set ? &fill.rgb : NULL, back.set ? &back.rgb : NULL, g.percent);

	if (!g.texts || !h.Texts())
		return;
	uint8_t line[3];
	const int32_t lines = GripLines((int16_t)w[36], line), height = h.ScreenHeight();
	const int32_t items = w[9] >= 175 && w[9] <= 186 ? (int16_t)h.PuzzleItems(w[9] - 174) : 0;
	Text t;
	t.x = x * h.ScreenWidth() / 640 + (int16_t)w[32] * h.ScreenWidth() / 1000;
	t.y = y * height / 480 + (int16_t)w[33] * height / 1000;
	t.size = (uint8_t)w[34];
	t.colour = (uint8_t)w[35];
	for (int32_t i = 0; i < lines; i++) {
		const int32_t a = line[i] == 2 || line[i] == 4 ? g.percent : items, b = line[i] == 5 ? g.percent : items;
		Format(t.text, sizeof(t.text), h.String((int16_t)w[38 + i]), line[i] == 1 ? 0 : line[i] >= 4 ? 2 : 1, a, b);
		h.Print(t);
		t.y += (int16_t)w[37] * (AKY03_FAULT(FAULT_LINE_DISTANCE) ? 480 : height) / 1000;
	}
}

// (E) 0 less than <#> percent, 1 exactly, 2 more; 3 .. 5 the same and she holds on, 6 .. 8 and she does not
static inline bool GripCondition(const Grip &g, int32_t number, int32_t extra) {
	if (g.on != 1 || extra < 0 || extra > 8)
		return false;
	if ((extra >= 3 && extra <= 5 && !g.holds) || (extra >= 6 && g.holds))
		return false;
	switch (extra % 3) {
		case 0: return g.percent < number;
		case 1: return g.percent == number;
		default: return g.percent > number;
	}
}

// ---------------------------------------------------------------------------
// 607: a key press switches walking on and off
// ---------------------------------------------------------------------------
//
// Parameters= category 12: id, what Lara may do without ending the mode (WALK_IN_*: she walks, WALK_NOT_*: she moves as ever; IGNORE =
// anything), a TriggerGroup that lets her run while it is true (needs word 1), when the sign is shown (SIGN_*; IGNORE = always), how many frames a longer press takes (IGNORE = no mode, only the sign), the sign's
// sprite slot, sprite, rectangle and 1 solid / 0 additive. A short press of the walk key switches the mode; holding it is the walk key as ever.

enum {
	WALK_IN_RUN = 0x001, WALK_IN_STEP = 0x002, WALK_IN_BACK = 0x004, WALK_IN_STILL = 0x008, WALK_IN_STILL_ONCE = 0x010,
	WALK_IN_STILL_AFTER = 0x020, WALK_NOT_RUN = 0x040, WALK_NOT_STEP = 0x080, WALK_NOT_BACK = 0x100,
	SIGN_MOVES = 1, SIGN_MODE = 2, SIGN_WALKS = 4,
	ANIM_STEP_LEFT = 65, ANIM_STEP_RIGHT = 67, ANIM_STILL = 103,
};

struct Walk {
	uint16_t w[12];
	uint16_t lasts, sign_when;
	uint8_t on, sprite;
	int32_t held;           // frames the walk key is down
	uint8_t mode;           // 0 off, 1 on; +1 while the key is down, +2 when it is down long
	uint8_t key;            // 0x1002126f
	uint8_t side_key;
	uint16_t back_speed;    // word 2 lies between them in the plugin
	uint8_t moved_still, still_again, why, stepped, ran, walks_off, sign, active, pressed, moves, others;   // 0x10021273 .. 0x1002127d
	// [port] the side steps' own speeds
	uint8_t speeds_known;
	int32_t speed[2];
};

static inline bool OneOf(int32_t v, const int16_t *list) {
	for (; *list >= 0; list++) {
		if (*list == v)
			return true;
	}
	return false;
}

static inline void WalkStepSpeed(Walk &k, Host &h, int32_t which, bool still) {
	const int32_t anim = which ? ANIM_STEP_RIGHT : ANIM_STEP_LEFT;
	if (!(k.speeds_known >> which & 1)) {
		k.speed[which] = h.AnimSpeed(anim);
		k.speeds_known |= (uint8_t)(1 << which);
	}
	h.SetAnimSpeed(anim, still ? 0 : AKY03_FAULT(FAULT_WALK_SPEED) ? 0x90000 : k.speed[which]);
}

static inline void WalkFlip(Walk &k, Host &h, const uint16_t *w, int32_t extra) {
	memcpy(k.w, w, sizeof(k.w));
	k.lasts = w[1] == NONE ? 0 : w[1];
	k.sign_when = w[3] == NONE ? 0 : w[3];
	k.held = 0;
	k.mode = k.key = k.side_key = 0;
	k.moved_still = k.still_again = k.why = k.stepped = k.ran = k.walks_off = k.sign = k.active = k.pressed = k.moves = k.others = 0;
	if (extra == 0) {
		k.on = 1;
		k.sprite = 1;
		for (int32_t i = 5; i <= 11; i++) {
			if (w[i] == NONE)
				k.sprite = 0;
		}
	} else if (extra == 1) {
		k.on = 0;
		k.sprite = 0;
		WalkStepSpeed(k, h, 0, false);
		WalkStepSpeed(k, h, 1, false);
	}
}

// The branch of a mode that is on, with the reason of this frame.
static inline void WalkActs(Walk &k, Host &h) {
	k.active = 1;
	const uint8_t why = k.why;
	if (why == 1 || why == 13)
		return;
	if (why != 0x67 && why != 0x69 && why != 0x6b) {
		if (k.ran == 1 && h.LaraAnim() == 6)
			h.LaraForce(20, -1);
		h.Press(KEY_WALK);
		k.pressed = 1;
	}
	if (why == 0x67) {
		if (h.LaraAnim() == 20 && h.LaraFrameInAnim(20) == 0)
			h.LaraForce(6, 1);
		if (k.walks_off == 1 && (h.LaraAnim() == 8 || h.LaraAnim() == 10)) {
			h.Press(KEY_WALK);
			k.pressed = 1;
		}
		return;
	}
	if (why == 0x69 && k.stepped == 0) {
		WalkStepSpeed(k, h, 0, true);
		if (h.LaraAnim() == ANIM_STEP_LEFT)
			h.LaraForce(13, 7);
		WalkStepSpeed(k, h, 1, true);
		if (h.LaraAnim() == ANIM_STEP_RIGHT)
			h.LaraForce(12, 6);
	}
	if (why == 0x6b && h.LaraAnim() == 41 && h.LaraFrameInAnim(41) == 0)
		h.LaraForce(88, 5);
	if (h.LaraAnim() == 4 || h.LaraAnim() == 5)
		h.LaraForce(1, -1);
}

static inline void WalkFrame(Walk &k, Host &h) {
	static const int16_t pushes[] = {125, 126, 127, 128, 293, 294, 295, 296, 297, 298, 299, 300, -1};
	static const int16_t runs[] = {82, 42, 50, 51, 55, 56, -1};
	static const int16_t steps[] = {13, 69, 65, 66, 12, 44, 67, 68, -1};
	static const int16_t backs[] = {88, 89, 90, 38, 39, 40, 61, 62, 41, -1};
	if (k.on != 1)
		return;
	if (h.Menu() && !AKY03_FAULT(FAULT_WALK_MENUS))
		return;

	if (h.LaraAnim() == ANIM_STEP_LEFT || h.LaraAnim() == ANIM_STEP_RIGHT) {
		if (AKY03_FAULT(FAULT_WALK_SPEED) || k.speeds_known) {
			WalkStepSpeed(k, h, 0, false);
			WalkStepSpeed(k, h, 1, false);
		}
	}
	h.LaraSpeedNotNegative();
	k.side_key = h.SideStepKey();
	if (k.side_key && (h.LaraAnim() == ANIM_STEP_LEFT || h.LaraAnim() == ANIM_STEP_RIGHT))
		k.stepped = 1;
	const int16_t longer = (int16_t)k.w[4];
	const bool walk_key = h.WalkKey(), always = k.w[1] == NONE;
	if (longer == -1)
		k.key = walk_key;
	k.sign = k.active = k.pressed = k.others = 0;

	if (longer > 0) {
		const int32_t anim = h.LaraAnim();
		if ((k.lasts & WALK_IN_STILL_ONCE) && !k.moved_still && anim != ANIM_STILL)
			k.moved_still = 1;
		if ((k.lasts & WALK_IN_STILL_AFTER) && !k.still_again && anim != ANIM_STILL)
			k.still_again = 1;
		k.why = always ? 1 : 0;
		const bool pushing = OneOf(anim, pushes);
		if (!pushing && (h.LaraDoes(8) || h.LaraDoes(9) || (anim == 77 && h.LaraFrameInAnim(77) > 20) || OneOf(anim, runs))) {
			k.moves = 1;
			if (always)
				k.why = 2;
			if (k.lasts & WALK_IN_RUN)
				k.why = 3;
			if (k.lasts & WALK_NOT_RUN)
				k.why = 0x67;
		} else {
			k.others |= 1;
		}
		if (OneOf(anim, steps)) {
			k.moves = 1;
			if (always)
				k.why = 4;
			if (k.lasts & WALK_IN_STEP)
				k.why = 5;
			if (k.lasts & WALK_NOT_STEP)
				k.why = 0x69;
		} else {
			k.others |= 2;
		}
		if (OneOf(anim, backs)) {
			k.moves = 1;
			if (always)
				k.why = 6;
			if (k.lasts & WALK_IN_BACK)
				k.why = 7;
			if (k.lasts & WALK_NOT_BACK)
				k.why = 0x6b;
		} else {
			k.others |= 4;
		}
		if (anim == ANIM_STILL) {
			k.moves = 1;
			if (always)
				k.why = 8;
			if (k.lasts & WALK_IN_STILL)
				k.why = 9;
			if ((k.lasts & WALK_IN_STILL_ONCE) && !k.moved_still)
				k.why = 10;
			if ((k.lasts & WALK_IN_STILL_AFTER) && k.still_again == 1)
				k.why = 11;
		} else {
			k.others |= 8;
		}
		if (anim == 11)
			k.why = 12;
		else
			k.others |= 0x10;
		if (!always && k.w[2] != NONE && h.GroupIsTrue((int16_t)k.w[2]))
			k.why = 13;
		if (k.others == 0x1f)
			k.moves = 0;

		if (k.why == 0) {
			if ((k.lasts & WALK_IN_STILL_ONCE) && anim == ANIM_STILL && k.moved_still == 1)
				k.moved_still = 0;
			k.key = walk_key;
			if (!walk_key && k.mode == 1 && (k.lasts & (WALK_IN_STILL | WALK_IN_STILL_ONCE | WALK_IN_STILL_AFTER))) {
				if (h.LaraAnim() == 20)
					h.LaraForce(6, 1);
				if (h.LaraAnim() == 41)
					h.LaraForce(88, 5);
				if (h.LaraAnim() == ANIM_STEP_LEFT)
					h.LaraForce(13, 7);
				if (h.LaraAnim() == ANIM_STEP_RIGHT)
					h.LaraForce(12, 6);
			}
			k.held = 0;
			k.mode = 0;
		} else if (always || !pushing) {
			if (walk_key) {
				k.held++;
				k.key = 1;
				if (anim == ANIM_STEP_LEFT || anim == ANIM_STEP_RIGHT)
					k.stepped = 1;
				if (k.held == 1)
					k.mode++;
				if (k.held == longer + 1)
					k.mode += 2;
			} else {
				k.held = 0;
				if (anim == 66 || anim == 68)
					k.stepped = 0;
				if (anim == 12 || anim == 13)
					k.ran = 1;
				if (anim == 44 || anim == 69 || anim == 0 || anim == 1 || anim == ANIM_STILL)
					k.ran = 0;
				if (anim == 0 || anim == 6)
					k.walks_off = 1;
				if (anim == ANIM_STEP_LEFT || anim == ANIM_STEP_RIGHT || anim == ANIM_STILL)
					k.walks_off = 0;
				if (k.mode == 1 && k.why != 1 && k.why != 13 && k.why != 0x67 && k.why != 0x69 && k.why != 0x6b) {
					h.Press(KEY_WALK);
					k.pressed = 1;
				}
				bool acts = true;
				if (k.mode == 0) {
					k.key = 0;
					acts = (k.lasts & WALK_IN_STILL_AFTER) != 0;
					if (acts && anim == ANIM_STILL && k.still_again == 1)
						k.still_again = 0;
				}
				if (acts) {
					if (k.mode == 4)
						k.mode = 1;
					if (k.mode == 1)
						WalkActs(k, h);
					// (the plugin leaves here at once for reasons 1 and 13: the mode is 1 then)
					if (k.mode == 2 || k.mode == 3) {
						k.key = 0;
						k.mode = 0;
					}
				}
			}
		}
	}

	const int32_t anim = h.LaraAnim();
	if (k.w[3] == NONE)
		k.sign = 1;
	if ((k.sign_when & SIGN_MOVES) && (k.held > 0 || k.side_key == 1) && k.why != 1 && k.why != 13 && k.moves == 1)
		k.sign = 1;
	if ((k.sign_when & SIGN_MODE) && (k.active == 1 || k.mode == 2 || k.mode == 4))
		k.sign = 1;
	if (k.sign_when & SIGN_WALKS) {
		if (k.held == 0 && k.pressed == 1 && anim != ANIM_STILL && anim != 11)
			k.sign = 1;
		if (k.held > 0 && (k.why == 3 || k.why == 5 || k.why == 7) && (k.mode == 2 || k.mode == 4))
			k.sign = 1;
	}
	if (k.sprite && k.sign == 1 && (k.key == 1 || k.side_key == 1)) {
		if (k.w[11] == 1)
			k.w[11] = 0xff;
		else if (k.w[11] == 0)
			k.w[11] = 0xfe;
		if (h.Texts())
			h.WalkSign(&k.w[7], (int16_t)k.w[5], (int16_t)k.w[6], (uint8_t)k.w[11]);
	}
}

// ---------------------------------------------------------------------------
// 608: guns with clips
// ---------------------------------------------------------------------------
//
// Parameters= category 13: id, the gun's item slot, the rounds of a clip, the scan code that reloads, the text's place in thousandths, size and
// colour, a sound (negative: not when another ammunition is loaded), 1 = the first clip is full, three pairs of Lara's animation while she
// holds the gun and her reload animation. (E) 0 on, 1 off. How full the clip is follows from the rounds that are left; while it is empty the
// action key is off. The rounds in the clip are in Local Byte Beta3 (0x46).

static const int32_t CLIPS = 6;   // pistols, uzi, shotgun, crossbow, revolver, grenade gun

struct Clip {
	uint16_t size, key;
	uint16_t x, y;
	uint8_t text_size, text_colour;
	uint16_t sound;
	uint8_t sound_not_new;       // the sound was negative
	uint8_t first_full;
	uint16_t pose[3], reload[3];
	uint8_t on, texts;
	uint16_t rounds;
	uint8_t begun;               // some of this clip are fired: when it comes out even it is empty, not new
	uint8_t locked;              // the action key is off
	uint8_t reloading;
};

struct ClipSet {
	Clip clip[CLIPS];
	uint8_t kind[CLIPS];         // which ammunition is loaded: 2, 3 and 5
	uint8_t last;                // the gun named last, and its slot
	uint16_t slot;
};

static inline int32_t ClipOfSlot(int32_t slot) {
	switch (slot) {
		case 349: return 0;
		case 351: return 1;
		case 353: return 2;
		case 356: return 3;
		case 366: return 4;
		case 361: return 5;
		default: return -1;
	}
}

static inline uint8_t &Begun(ClipSet &s, int32_t i) {
	return i == 5 && AKY03_FAULT(FAULT_CLIP_PLACE) ? s.clip[0].locked : s.clip[i].begun;
}

static inline int32_t KindOfFlags(int32_t flags) {
	return flags & 0x20 ? 2 : flags & 0x10 ? 1 : flags & 8 ? 0 : -1;
}

static inline void ClipFlip(ClipSet &s, Host &h, const uint16_t *w, int32_t extra) {
	int32_t i = ClipOfSlot(w[1]);
	if (i < 0) {
		if (!AKY03_FAULT(FAULT_CLIP_WEAPON))
			return;
		i = s.last;
	}
	s.slot = w[1];
	s.last = (uint8_t)i;
	Clip &c = s.clip[i];
	if (c.locked && !AKY03_FAULT(FAULT_CLIP_READY)) {   // the next frame locks it again if it has to
		h.ActionKey(true);
		c.locked = 0;
	}
	c.size = w[2];
	c.key = w[3];
	c.x = w[4];
	c.y = w[5];
	c.text_size = (uint8_t)w[6];
	c.text_colour = (uint8_t)w[7];
	c.sound = w[8];
	c.first_full = (uint8_t)w[9];
	for (int32_t k = 0; k < 3; k++) {
		c.pose[k] = w[10 + 2 * k];
		c.reload[k] = w[11 + 2 * k];
	}
	c.rounds = 0;
	c.reloading = 0;
	c.texts = w[4] != NONE && w[5] != NONE && c.text_size != 0xff && c.text_colour != 0xff;
	c.sound_not_new = (int16_t)w[8] < -1;
	if (c.sound_not_new)
		c.sound = (uint16_t)-(int16_t)w[8];
	if (extra == 1)
		c.on = 0;
	if (extra != 0)
		return;
	c.on = 1;
	if (c.first_full == 1)
		Begun(s, i) = 0;
	if (i == 2 || i == 3 || i == 5) {
		const int32_t kind = KindOfFlags(h.WeaponFlags(i == 2 ? 4 : i == 3 ? 6 : 5));
		if (kind >= 0 && !(i == 2 && kind == 2))
			s.kind[i] = (uint8_t)kind;
	}
}

static inline void ClipReloadSound(const Clip &c, Host &h) {
	if (c.sound != NONE && !h.SoundPlays((int16_t)c.sound))
		h.PlaySound((int16_t)c.sound, true);
}

static inline bool ClipReloads(const Clip &c, Host &h) {   // Lara is in one of the reload animations
	const int32_t anim = h.LaraAnim();
	return (c.reload[0] != NONE && anim == c.reload[0]) || (c.reload[1] != NONE && anim == c.reload[1]) || (c.reload[2] != NONE && anim == c.reload[2]);
}

static inline void ClipFrame(ClipSet &s, Host &h) {
	static const uint8_t weapons[CLIPS] = {1, 3, 4, 6, 2, 5};
	const bool menu = h.Menu(), as_plugin = AKY03_FAULT(FAULT_CLIP_READY);
	int32_t left[CLIPS];
	left[0] = h.Ammo(0);
	left[1] = h.Ammo(1);
	left[4] = h.Ammo(2);
	left[2] = left[3] = left[5] = 0;
	// Another ammunition is loaded: a new clip.
	static const uint8_t kinds[3][3] = {{2, 4, 3}, {3, 6, 8}, {5, 5, 5}};   // clip, weapon, its first ammunition
	for (int32_t n = 0; n < 3; n++) {
		const int32_t i = kinds[n][0], kind = KindOfFlags(h.WeaponFlags(kinds[n][1]));
		Clip &c = s.clip[i];
		if (kind < 0 || (i == 2 && kind == 2))
			continue;
		int32_t ammo = h.Ammo(kinds[n][2] + kind);
		if (i == 2)
			ammo = ammo < 0 && !AKY03_FAULT(FAULT_CLIP_UNLIMITED) ? -1 : ammo / 6;
		left[i] = ammo;
		const bool flash_fault = i == 5 && kind == 2 && AKY03_FAULT(FAULT_CLIP_KIND);
		if (s.kind[i] != (flash_fault ? 0 : kind) && !menu) {
			if (ammo != 0)
				Begun(s, i) = 0;
			if (c.sound != NONE && !c.sound_not_new && (c.on || AKY03_FAULT(FAULT_CLIP_NO_RECORD)) && !(i == 2 && h.SoundPlays((int16_t)c.sound)))
				h.PlaySound((int16_t)c.sound, true);
		}
		s.kind[i] = flash_fault ? 0 : (uint8_t)kind;
	}

	for (int32_t i = 0; i < CLIPS; i++) {
		Clip &c = s.clip[i];
		uint8_t &begun = Begun(s, i);
		if (menu && c.locked == 1) {
			h.ActionKey(true);
			c.locked = 0;
		}
		const bool held = h.Weapon() == weapons[i] && h.HoldsWeapon(weapons[i]);
		const bool animated = c.reload[0] != NONE || c.reload[1] != NONE || c.reload[2] != NONE;
		if (held && c.on == 1 && c.size != 0) {
			const bool unlimited = left[i] < 0;
			if (unlimited && !AKY03_FAULT(FAULT_CLIP_UNLIMITED)) {
				if (c.locked) {
					h.ActionKey(true);
					c.locked = 0;
				}
				continue;
			}
			const int32_t total = left[i] & 0xffff;
			int32_t clips = total / c.size;
			if (total % c.size) {
				c.rounds = (uint16_t)(total % c.size);
				begun = 1;
			} else {
				if (begun == 1) {
					c.rounds = 0;
					if (total == 0)
						begun = 0;
				}
				if (begun == 0 && total != 0) {
					c.rounds = c.size;
					clips--;
				}
			}
			h.SetVariable(0x46, c.rounds & 0xff);
			if (c.texts && h.Texts()) {
				Text t;
				t.x = (int16_t)c.x * h.ScreenWidth() / 1000;
				t.y = (int16_t)c.y * h.ScreenHeight() / 1000;
				t.size = c.text_size;
				t.colour = c.text_colour;
				snprintf(t.text, sizeof(t.text), "%d/%d (%d)", c.rounds, c.size, clips);
				h.Print(t);
			}
			if (total == 0 || menu)
				continue;
			if (c.rounds != 0) {
				if (c.locked == 1) {
					h.ActionKey(true);
					c.locked = 0;
				}
				continue;
			}
			h.ActionKey(false);
			c.locked = 1;
			if (!h.KeyDown(c.key))
				continue;
			if (!animated) {
				begun = 0;
				ClipReloadSound(c, h);
				continue;
			}
			for (int32_t k = 0; k < 3; k++) {
				if (h.ArmFrame() != 0 || c.pose[k] == NONE || h.LaraAnim() != c.pose[k] || c.reload[k] == NONE || h.LaraAnim() == c.reload[k])
					continue;
				if (h.ArmAnim() == h.WeaponFirstAnim(i) + (i == 5)) {
					h.SetGunStatus(0);
					h.LaraForceByFlip(c.reload[k], 31);
					if (!as_plugin)
						c.reloading = 1;
				}
				begun = 0;
			}
			continue;
		}

		// Not in her hands: put away, or the reload animation runs. When that is over the gun is ready again.
		const bool reloads = ClipReloads(c, h);
		if (!as_plugin) {
			if (c.reloading && !reloads) {
				h.SetGunStatus(4);
				c.reloading = 0;
			}
			if (c.locked && !reloads) {
				h.ActionKey(true);
				c.locked = 0;
			}
			continue;
		}
		if (c.locked == 1) {
			if (!animated) {
				h.ActionKey(true);
				c.locked = 0;
			} else {
				if (!reloads) {
					h.SetGunStatus(4);
					h.ActionKey(true);
					c.locked = 0;
				} else {
					c.reloading = 1;
				}
			}
		} else if (!reloads && c.reloading == 1) {
			h.SetGunStatus(4);
			c.reloading = 0;
		}
	}
}

// ---------------------------------------------------------------------------
// 609: a room's properties
// ---------------------------------------------------------------------------
//
// Parameters= category 14: id, whose room (1 Lara's, 2 an object's, 4 a room by its number in NGLE, 8 the camera's), the object or the room, the
// properties (below), a condition on its flipmap (IGNORE none, 1111 it has none, 2222 / 3333 it is off / on, 4000 + n / 5000 + n: number n and
// off / on), a strength 1 .. 4, when (IGNORE at once; 1 .. 5: when Lara, the object or the camera leaves the room, for the room that was left;
// 6 .. 10: for the one that is entered), and a place 1 .. 5 that keeps the strength and "no lens flare" in savegames, which TRNG does not.

enum {
	ROOM_COLD_WATER = 0x001, ROOM_DAMAGES = 0x002, ROOM_STRENGTH = 0x004, ROOM_WIND = 0x008, ROOM_QUICKSAND = 0x010, ROOM_RAINS = 0x020,
	ROOM_SNOWS = 0x080, ROOM_WATER = 0x100, ROOM_NO_FLARE = 0x200, ROOM_SKY = 0x400, ROOM_TAKE_AWAY = 0x800,
};

static const int32_t ROOM_WAITS = 10, ROOM_KEEPS = 5;

struct RoomWait {
	uint8_t on, whose;
	uint16_t object, what, flipmap, room;
	uint8_t strength;
	uint8_t keep;            // [port] not in the plugin's savegame block
};

struct RoomKeep {
	uint16_t strength_room, flags_room, flags;
	uint8_t strength;
	uint8_t flags_set;       // [port]
};

struct RoomSet {
	RoomWait wait[ROOM_WAITS];
	RoomKeep keep[ROOM_KEEPS];
	RoomWait last;           // the record given last
	uint8_t last_place, last_keep;
};

static inline bool RoomFlipmap(Host &h, const RoomView &r, uint16_t wanted) {
	if (wanted == NONE)
		return true;
	const bool has = r.flip_room != -1, on = has && h.FlipMapOn(r.flip_number);
	if (wanted == 1111 && !has)
		return true;
	return has && (wanted == 2222 ? !on : wanted == 3333 ? on : wanted == 4000 + r.flip_number ? !on : wanted == 5000 + r.flip_number ? on : false);
}

static inline void RoomApply(RoomSet &s, Host &h, int32_t room, RoomView r, uint16_t what, uint8_t strength, uint8_t keep, bool waited) {
	static const struct { uint16_t bit, flag; } bits[] = {
		{ROOM_COLD_WATER, 0x1000}, {ROOM_DAMAGES, 0x10}, {ROOM_WIND, 0x20}, {ROOM_QUICKSAND, 4}, {ROOM_RAINS, 0x800}, {ROOM_SNOWS, 0x400},
		{ROOM_WATER, 1}, {ROOM_NO_FLARE, 0x80}, {ROOM_SKY, 8}};
	const bool away = (what & ROOM_TAKE_AWAY) != 0, paths = AKY03_FAULT(FAULT_ROOM_PATHS);
	RoomKeep *k = keep >= 1 && keep <= ROOM_KEEPS ? &s.keep[keep - 1] : NULL;
	if ((what & ROOM_STRENGTH) && !away && strength >= 1 && strength <= 4 && !(paths && waited)) {
		if (k) {
			k->strength_room = (uint16_t)room;
			k->strength = strength;
		}
		if (!k && AKY03_FAULT(FAULT_ROOM_KEEP)) {   // what stands before the first place: the ninth wait
			RoomView other;
			const int32_t wrong = s.wait[8].room;
			s.wait[8].strength = strength;
			if (wrong == room) {
				r.effect = (int8_t)strength;
			} else if (h.Room(wrong, &other)) {
				other.effect = (int8_t)strength;
				h.SetRoom(wrong, other);
			}
		} else {
			r.effect = (int8_t)strength;
		}
	}
	for (const auto &b : bits) {
		if (!(what & b.bit))
			continue;
		if (paths && ((b.bit == ROOM_NO_FLARE && waited) || (b.bit == ROOM_SKY && !waited)))
			continue;
		if (away)
			r.flags &= (uint16_t)~b.flag;
		else
			r.flags |= b.flag;
		if (b.bit == ROOM_NO_FLARE && k) {
			k->flags_room = (uint16_t)room;
			k->flags = r.flags;
			k->flags_set = 1;
		}
		if (b.bit == ROOM_NO_FLARE && !k && AKY03_FAULT(FAULT_ROOM_KEEP))
			s.keep[3].flags_room = r.flags;
	}
	h.SetRoom(room, r);
	if (away)
		return;
	for (int32_t bit : {(int32_t)ROOM_RAINS, (int32_t)ROOM_SNOWS}) {
		if (what & bit)
			h.Weather(room, strength);
	}
}

static inline int32_t RoomNow(Host &h, uint8_t whose, uint16_t object) {
	switch (whose) {
		case 1: return h.LaraRoom();
		case 2: return h.ItemRoom((int16_t)object);
		case 4: return h.NgleRoom((int16_t)object);
		case 8: return h.CameraRoom();
		default: return -1;
	}
}

static inline void RoomFlip(RoomSet &s, Host &h, const uint16_t *w) {
	s.last = {0, (uint8_t)w[1], w[2], w[3], w[4], 0, (uint8_t)w[5], (uint8_t)w[7]};
	s.last_place = (uint8_t)w[6];
	s.last_keep = (uint8_t)w[7];
	const int32_t room = RoomNow(h, s.last.whose, s.last.object);
	RoomView r;
	if (s.last_place != 0xff) {
		if (s.last_place < 1 || s.last_place > ROOM_WAITS || room < 0 || s.last.whose == 4)
			return;
		RoomWait &wait = s.wait[s.last_place - 1];
		const uint16_t object = s.last.whose == 2 ? s.last.object : wait.object;
		wait = s.last;
		wait.object = object;
		wait.on = 1;
		wait.room = (uint16_t)room;
		return;
	}
	if (AKY03_FAULT(FAULT_ROOM_KEEP) && s.last_keep >= 1 && s.last_keep <= ROOM_KEEPS) {   // though nothing may come of it
		if (s.last.what & ROOM_STRENGTH)
			s.keep[s.last_keep - 1].strength_room = (uint16_t)room;
		if (s.last.what & ROOM_NO_FLARE)
			s.keep[s.last_keep - 1].flags_room = (uint16_t)room;
	}
	if (room < 0 || !h.Room(room, &r) || !RoomFlipmap(h, r, s.last.flipmap))
		return;
	RoomApply(s, h, room, r, s.last.what, s.last.strength, s.last_keep, false);
}

static inline void RoomFrame(RoomSet &s, Host &h) {
	for (int32_t i = 0; i < ROOM_WAITS; i++) {
		RoomWait &wait = s.wait[i];
		if (wait.on != 1)
			continue;
		const int32_t now = RoomNow(h, wait.whose, wait.object);
		if (now < 0 || now == wait.room)
			continue;
		const int32_t room = i < 5 ? wait.room : now;
		RoomView r;
		wait.on = 0;
		if (h.Room(room, &r) && RoomFlipmap(h, r, wait.flipmap))
			RoomApply(s, h, room, r, wait.what, wait.strength, wait.keep, true);
	}
}

// cbLoadMyData: what the places keep. The plugin puts the whole flags word back and forgets one that is 0; here "no lens flare" alone.
static inline void RoomLoaded(RoomSet &s, Host &h) {
	RoomView r;
	for (RoomKeep &k : s.keep) {
		if (k.strength && h.Room(k.strength_room, &r)) {
			r.effect = (int8_t)k.strength;
			h.SetRoom(k.strength_room, r);
		}
		if (k.flags_set && h.Room(k.flags_room, &r)) {
			r.flags = (uint16_t)((r.flags & ~0x80) | (k.flags & 0x80));
			h.SetRoom(k.flags_room, r);
		}
	}
}

struct State {
	Ambience ambience;
	BarSet bars;
	Grip grip;
	Walk walk;
	ClipSet clips;
	RoomSet rooms;
};

} // namespace aky03

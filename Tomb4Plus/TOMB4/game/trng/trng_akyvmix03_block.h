#pragma once
#include "trng_akyvmix03_rules.h"

// Plugin_AkyVMix03's savegame blocks, the parts of flipeffects 602 and 605 .. 609 (log 1309; docs/trng_savegame_format.md). Compiled into the
// test library as well: tools/by_log/s1309/walk10.py compares what is written here with the plugin's own memory, byte by byte.

namespace aky03 {

// One walk over LOCAL for both ways: each field at its address in the DLL minus 0x10020559. (GLOBAL + 0x197: which clips are begun, five; + 0x19c:
// which guns hold the action key, five. The sixth gun's two lie one byte behind each array: at the first of the second, and at LOCAL + 0,
// which is flipeffect 593's place.)

struct Block {
	uint8_t *out;
	const uint8_t *in;
	void b(int32_t at, uint8_t &v) { if (out) out[at] = v; else v = in[at]; }
	void b(int32_t at, int8_t &v) { if (out) out[at] = (uint8_t)v; else v = (int8_t)in[at]; }
	void w(int32_t at, uint16_t &v) {
		if (out) {
			out[at] = (uint8_t)v;
			out[at + 1] = (uint8_t)(v >> 8);
		} else {
			v = (uint16_t)(in[at] | in[at + 1] << 8);
		}
	}
	void w(int32_t at, int16_t &v) {
		uint16_t u = (uint16_t)v;
		w(at, u);
		v = (int16_t)u;
	}
	void d(int32_t at, int32_t &v) {
		uint16_t lo = (uint16_t)v, hi = (uint16_t)((uint32_t)v >> 16);
		w(at, lo);
		w(at + 2, hi);
		v = (int32_t)((uint32_t)hi << 16 | lo);
	}
	void low(int32_t at, uint16_t &v) {   // a record's word the plugin keeps as a byte: 0xff is IGNORE
		uint8_t u = (uint8_t)v;
		b(at, u);
		if (!out)
			v = u == 0xff ? 0xffff : u;
	}
};

static inline void WalkLocal(State &state, Host &host, Block f) {
	Ambience &a = state.ambience;
	f.b(0x051, a.channel);
	f.b(0x052, a.begin);
	for (int32_t i = 0; i < 3; i++)
		f.w(0x053 + 2 * i, a.track[i]);
	f.w(0x059, a.last);
	f.b(0x05b, a.on);
	f.b(0x05c, a.step);
	f.b(0x05d, a.end_step);
	f.b(0x05e, a.first);
	f.b(0x05f, a.now);
	f.b(0x060, a.next);
	f.b(0x061, a.end_now);
	f.b(0x062, a.end_first);

	f.b(0xb92, state.bars.last);
	for (int32_t i = 0; i < BARS; i++) {
		BarColour &c = state.bars.bar[i];
		f.b(0xb93 + i, c.mode);
		for (int32_t k = 0; k < 3; k++)
			f.b(0xb9c + 9 * k + i, c.threshold[k]);
		for (int32_t k = 0; k < 4; k++) {
			f.w(0xbb7 + 18 * k + 2 * i, c.fill[k]);
			f.w(0xbff + 18 * k + 2 * i, c.back[k]);
		}
		f.b(0xc47 + i, c.on);
		f.w(0xc50 + 2 * i, c.fill_turn.count);
		f.w(0xc62 + 2 * i, c.back_turn.count);
		f.b(0xc74 + i, c.fill_turn.back);
		f.b(0xc7d + i, c.back_turn.back);
		f.w(0xc86 + 2 * i, c.variable);
	}

	Grip &g = state.grip;
	static const uint16_t grip_at[41] = {0, 0xc98, 0xc9a, 0xc9c, 0xc9e, 0xc9f, 0xca0, 0xca1, 0xcf0, 0xca2, 0xca4, 0xca5, 0xca6, 0xca8, 0xcaa, 0xcac, 0xcae, 0xcb0, 0xcb2,
	                                     0xcb4, 0xcb5, 0xcb6, 0xcb7, 0xcb8, 0xcba, 0xcbc, 0xcbe, 0xcc0, 0xcc2, 0xcc4, 0xcc6, 0xcc8, 0xcca, 0xccc, 0xcce, 0xccf, 0xcd0, 0xcd2,
	                                     0xcd4, 0xcd6, 0xcd8};
	for (int32_t k = 1; k <= 40; k++) {
		const bool byte = (k >= 4 && k <= 7) || k == 10 || k == 11 || (k >= 19 && k <= 22) || k == 34 || k == 35;
		byte ? f.low(grip_at[k], g.w[k]) : f.w(grip_at[k], g.w[k]);
	}
	f.w(0xcda, g.fill_turn.count);
	f.w(0xcdc, g.back_turn.count);
	f.b(0xcde, g.fill_turn.back);
	f.b(0xcdf, g.back_turn.back);
	f.b(0xce0, g.sounds);
	f.b(0xce1, g.on);
	f.b(0xce2, g.percent);
	f.d(0xce3, g.strength);
	f.d(0xce7, g.second);
	f.b(0xceb, g.rate);
	f.b(0xcec, g.rate_changed);
	if (f.out && g.let_go && !AKY03_FAULT(FAULT_GRIP_KEY_LOST))
		f.b(0xced, g.rest);   // the plugin counts her second in "up"
	else
		f.b(0xced, g.up);
	f.b(0xcee, g.down);
	f.b(0xcef, g.let_go);
	f.w(0xcf2, g.full);
	f.b(0xcf4, g.eaten);
	f.b(0xcf5, g.texts);
	f.b(0xcf6, g.holds);
	if (!f.out)
		g.rest = g.let_go ? (g.up < 28 ? g.up : 28) : 0;

	Walk &k = state.walk;
	static const uint16_t walk_at[12] = {0, 0xcf7, 0xd18, 0xcf9, 0xcff, 0xd01, 0xd03, 0xd05, 0xd07, 0xd09, 0xd0b, 0xd0d};
	for (int32_t i = 1; i <= 11; i++)
		f.w(walk_at[i], k.w[i]);
	f.w(0xcfb, k.lasts);
	f.w(0xcfd, k.sign_when);
	f.b(0xd0f, k.on);
	f.b(0xd10, k.sprite);
	f.d(0xd11, k.held);
	f.b(0xd15, k.mode);
	f.b(0xd16, k.key);
	f.b(0xd17, k.side_key);
	uint8_t *const flags[11] = {&k.moved_still, &k.still_again, &k.why, &k.stepped, &k.ran, &k.walks_off, &k.sign, &k.active, &k.pressed, &k.moves, &k.others};
	for (int32_t i = 0; i < 11; i++)
		f.b(0xd1a + i, *flags[i]);
	if (!f.out)
		k.speeds_known = 0;   // the level's Lara has just been read

	f.w(0xd25, state.clips.slot);
	f.b(0xd27, state.clips.last);
	for (int32_t i = 0; i < CLIPS; i++) {
		Clip &c = state.clips.clip[i];
		f.w(0xd28 + 2 * i, c.size);
		f.w(0xd34 + 2 * i, c.key);
		f.w(0xd40 + 2 * i, c.x);
		f.w(0xd4c + 2 * i, c.y);
		f.b(0xd58 + i, c.text_size);
		f.b(0xd5e + i, c.text_colour);
		for (int32_t n = 0; n < 3; n++) {
			f.w(0xd64 + 12 * n + 2 * i, c.reload[n]);
			f.w(0xd88 + 12 * n + 2 * i, c.pose[n]);
		}
		f.b(0xdac + i, c.on);
		f.w(0xdb2 + 2 * i, c.rounds);
		f.b(0xdbe + i, c.texts);
		f.w(0xdc4 + 2 * i, c.sound);
		f.b(0xdd0 + i, c.first_full);
		f.b(0xdd9 + i, c.reloading);
		f.b(0xddf + i, c.sound_not_new);
	}
	f.b(0xdd6, state.clips.kind[2]);
	f.b(0xdd7, state.clips.kind[3]);
	f.b(0xdd8, state.clips.kind[5]);

	RoomSet &r = state.rooms;
	for (int32_t i = 0; i <= ROOM_WAITS; i++) {
		RoomWait &wait = i ? r.wait[i - 1] : r.last;
		f.b(0xde5 + i, wait.whose);
		f.w(0xdf0 + 2 * i, wait.object);
		f.w(0xe06 + 2 * i, wait.what);
		f.w(0xe1c + 2 * i, wait.flipmap);
		f.b(0xe32 + i, wait.strength);
		if (i) {
			f.b(0xe41 + i, wait.on);
			f.w(0xe4a + 2 * i, wait.room);
		}
	}
	for (int32_t i = 0; i < ROOM_KEEPS; i++) {
		RoomKeep &keep = r.keep[i];
		RoomView now;
		if (f.out && keep.flags_set && !AKY03_FAULT(FAULT_ROOM_KEEP) && host.Room(keep.flags_room, &now))
			keep.flags = now.flags;   // the plugin puts the whole word back
		f.b(0xe3d + i, keep.strength);
		f.w(0xe60 + 2 * i, keep.strength_room);
		f.w(0xe6a + 2 * i, keep.flags_room);
		f.w(0xe74 + 2 * i, keep.flags);
		if (!f.out)
			keep.flags_set = keep.flags != 0;
	}
	f.b(0xe7e, r.last_place);
	f.b(0xe7f, r.last_keep);

	// 593's place may stand here: then the action key is given back once, for nothing.
	Clip &sixth = state.clips.clip[5];
	if (!f.out)
		sixth.locked = sixth.on && f.in[0] == 1;
	else if (sixth.locked)
		f.out[0] = 1;
}

static inline void WriteGlobal(State &state, uint8_t *block) {
	for (int32_t i = 0; i < 5; i++) {
		block[0x197 + i] = state.clips.clip[i].begun;
		block[0x19c + i] = state.clips.clip[i].locked;
	}
	if (state.clips.clip[5].on && state.clips.clip[5].begun)
		block[0x19c] = 1;
}

static inline void ReadGlobal(State &state, const uint8_t *block) {
	Clip *c = state.clips.clip;
	for (int32_t i = 0; i < 5; i++) {
		c[i].begun = block[0x197 + i];
		c[i].locked = block[0x19c + i];
	}
	c[5].begun = c[5].on ? block[0x19c] : 0;
	if (c[5].on && !c[0].on)
		c[0].locked = 0;   // it was the sixth gun's
}

} // namespace aky03

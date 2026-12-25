#include "../../tomb4/pch.h"
#include "trng_akyvmix03_tools.h"
#include <cstdio>
#include <cstring>
#include <vector>
#include "trng.h"
#include "trng_akyvmix.h"
#include "trng_akyvmix02_tools.h"
#include "trng_akyvmix03_rules.h"
#include "trng_akyvmix03_block.h"
#include "trng_arithmetic.h"
#include "trng_condition.h"
#include "trng_custom_bar.h"
#include "trng_extra_state.h"
#include "trng_flipeffect.h"
#include "trng_script_parser.h"
#include "../objects.h"
#include "../../tomb4/tomb4plus/t4plus_weather.h"
#include "../camera.h"
#include "../control.h"
#include "../gameflow.h"
#include "../lara.h"
#include "../../specific/3dmath.h"
#include "../../specific/file.h"
#include "../../specific/function_stubs.h"
#include "../../specific/input.h"

// Log 1309. Plugin_AkyVMix03 (one build, md5 200217aa): the handlers from 0x1000180d on, cbCycleBegin 0x100046a0 (602) and the draw routine
// 0x100055e0 (from 0x1000de00 on). No installed game uses one of them, and the plugin's help file was not to be had: names and meanings are
// from its code and its author's release note. The rules, and what is CORRECTED in them, are in trng_akyvmix03_rules.h; this file is
// the engine they ask.

static bool Trace() {
	return T4P_GETENV("T4P_DEBUG_AKYVMIX") != NULL;
}

struct ToolsRecord {
	uint32_t level, category;
	uint16_t words[48];
};
static std::vector<ToolsRecord> records;

static const uint16_t *FindRecord(uint32_t category, uint16_t id, int32_t trigger) {
	for (const ToolsRecord &r : records) {
		if (r.level == (uint32_t)gfCurrentLevel && r.category == category && r.words[0] == id)
			return r.words;
	}
	static int32_t reported = -1;
	if (reported != (trigger << 16 | id)) {
		reported = trigger << 16 | id;
		NGLog(NG_LOG_TYPE_ERROR, "AkyVMix03 flipeffect %d: this level has no Parameters record %u of category %u for it - nothing done", trigger, (uint32_t)id, category);
	}
	return NULL;
}

bool NGAkyVMix03ToolsRecord(uint32_t level, uint32_t category, const uint16_t *words, uint32_t count) {
	if ((category != 1 && category != 4 && (category < 10 || category > 14)) || count < 2)
		return false;
	ToolsRecord *record = NULL;
	for (ToolsRecord &r : records) {
		if (r.level == level && r.category == category && r.words[0] == words[0])
			record = &r;   // read again
	}
	if (!record) {
		records.push_back({});
		record = &records.back();
	}
	record->level = level;
	record->category = category;
	for (uint32_t i = 0; i < 48; i++)
		record->words[i] = i < count ? words[i] : 0xffff;
	return category != 4;   // the enemy bars' as well: the plugin has given one number to both
}

static aky03::State state;
static uint32_t bar_colour[aky03::BARS][2];
static bool bar_coloured[aky03::BARS][2];
static uint32_t grip_colour[2];

// ---------------------------------------------------------------------------
// The engine
// ---------------------------------------------------------------------------

static bool Asks(uint16_t condition, int32_t item, uint8_t extra) {
	bool restore = false, skip = false;
	int32_t repeat = 0;
	return NGRunCondition(0, condition, (uint16_t)item, extra, &restore, &skip, &repeat, SCANF_SCRIPT_TRIGGER) != 0;
}

static int32_t Memory(uint16_t selector) {   // TRNG's memories by the numbers of the text panels
	bool decimal = false;
	int32_t value = 0;
	double real = 0.0;
	NGAkyVMix02ReadSelector(selector, &decimal, &value, &real);
	return value;
}

struct EngineHost : aky03::Host {
	bool menu = false;

	int32_t LaraAnim() override { return lara_item->anim_number - objects[LARA].anim_index; }
	int32_t LaraState() override { return lara_item->current_anim_state; }
	int32_t LaraFrameInAnim(int32_t anim) override {
		const int32_t a = objects[LARA].anim_index + anim;
		return a < num_anims ? lara_item->frame_number - anims[a].frame_base : -1;
	}
	bool LaraDoes(int32_t action) override { return Asks(LARA_IS_PERFORMING_X_ACTION, action, 0); }
	void LaraForce(int32_t anim, int32_t next_state) override {
		const int32_t a = objects[LARA].anim_index + anim;
		if (a >= num_anims || lara_item->anim_number == a)
			return;
		if (Trace())
			fprintf(stderr, "AKYVMIX03_LARA: gc=%u animation %d -> %d, state %d\n", (uint32_t)GlobalCounter, LaraAnim(), anim, next_state);
		lara_item->anim_number = (int16_t)a;
		lara_item->frame_number = anims[a].frame_base;
		lara_item->current_anim_state = anims[a].current_anim_state;
		lara_item->goal_anim_state = next_state < 0 ? anims[a].current_anim_state : (int16_t)next_state;
	}
	void LaraForceByFlip(int32_t anim, int32_t extra) override {
		NGPerformTRNGFlipEffect(anim < 256 ? FORCE_LARA_ANIMATION_0_255_OF_SLOT_ANIMATION : FORCE_LARA_ANIMATION_256_512_OF_SLOT_ANIMATION,
		                        (int16_t)(extra << 8 | (anim & 0xff)), 0);
	}
	void LaraSpeedNotNegative() override {
		if (lara_item->speed < 0)
			lara_item->speed = 0;
	}
	int32_t AnimSpeed(int32_t anim) override { return anims[objects[LARA].anim_index + anim].velocity; }
	void SetAnimSpeed(int32_t anim, int32_t speed) override { anims[objects[LARA].anim_index + anim].velocity = speed; }
	void SetGunStatus(int32_t status) override { lara.gun_status = (int16_t)status; }
	int32_t Weapon() override { return Memory(97); }
	bool HoldsWeapon(int32_t weapon) override { return Asks(LARA_IS_HOLDING_OR_DRIVING_ITEMS, weapon, 0); }
	int32_t WeaponFlags(int32_t weapon) override {
		return weapon == 4 ? lara.shotgun_type_carried : weapon == 5 ? lara.grenade_type_carried : lara.crossbow_type_carried;
	}
	int32_t Ammo(int32_t kind) override {
		const int16_t left[] = {lara.num_pistols_ammo, lara.num_uzi_ammo, lara.num_revolver_ammo, lara.num_shotgun_ammo1, lara.num_shotgun_ammo2,
		                        lara.num_grenade_ammo1, lara.num_grenade_ammo2, lara.num_grenade_ammo3, lara.num_crossbow_ammo1, lara.num_crossbow_ammo2,
		                        lara.num_crossbow_ammo3};
		return left[kind];
	}
	int32_t ArmFrame() override { return Memory(180); }
	int32_t ArmAnim() override { return Memory(181); }
	int32_t WeaponFirstAnim(int32_t index) override {
		static const int16_t slots[] = {PISTOLS_ANIM, UZI_ANIM, SHOTGUN_ANIM, CROSSBOW_ANIM, SIXSHOOTER_ANIM, GRENADE_GUN_ANIM};
		return objects[slots[index]].anim_index;
	}
	int32_t PuzzleItems(int32_t number) override { return lara.puzzleitems[number - 1]; }
	void SetPuzzleItems(int32_t number, int32_t count) override { lara.puzzleitems[number - 1] = (int8_t)count; }
	int32_t Health(int32_t bar) override {
		switch (bar) {
			case 0: return lara_item->hit_points;
			case 1: return DashTimer;
			case 2: return lara.air;
			case 7: return ng_damage_bar.value;
			case 8: return ng_cold_bar.value;
			default: {   // what the custom bar itself shows
				const NG_CUST_BAR *own = gfCurrentLevel < MAX_NG_LEVELS ? &ng_cust_bars_per_level[gfCurrentLevel][BAR_CUSTOM1 + bar - 3] : NULL;
				return own && own->set ? NGNumericGetVariable(own->extra != 0xffff ? own->extra : 0x200) : 0;
			}
		}
	}

	bool KeyDown(int32_t scancode) override { return Asks(KEYBOARD_SCANCODE_IS_CURRENTLY, scancode, 1); }
	bool WalkKey() override {
		return IsActionPressed(INPUT_ACTION_WALK) || IsKeyPressed(keyboard_layout[1][INPUT_ACTION_WALK]) || IsKeyPressed(T4P_KEY_LSHIFT) ||
		       IsKeyPressed(T4P_KEY_RSHIFT);
	}
	bool SideStepKey() override {
		return IsActionPressed(INPUT_ACTION_SIDESTEP_LEFT) || IsActionPressed(INPUT_ACTION_SIDESTEP_RIGHT) ||
		       IsKeyPressed(keyboard_layout[1][INPUT_ACTION_SIDESTEP_LEFT]) || IsKeyPressed(keyboard_layout[1][INPUT_ACTION_SIDESTEP_RIGHT]);
	}
	void Press(aky03::Key key) override { NGPerformTRNGFlipEffect(KEYBOARD_SIMULATE_RECEIVEMENT_OF_KEYBOARD_COMMAND, (int16_t)key, 0); }
	void ActionKey(bool on) override {
		NGPerformTRNGFlipEffect(on ? KEYBOARD_ENABLE_INPUT : KEYBOARD_DISABLE_INPUT_FOR_TIME, 9, 0);
		if (Trace()) {
			static bool last = true;
			if (last != on)
				fprintf(stderr, "AKYVMIX03_ACTION_KEY: gc=%u %s\n", (uint32_t)GlobalCounter, on ? "on" : "off");
			last = on;
		}
	}

	int32_t CameraRoom() override { return camera.pos.room_number; }
	int32_t LaraRoom() override { return lara_item->room_number; }
	int32_t ItemRoom(int32_t ngle_item) override {
		const int32_t item = NGScriptItemIndex((int16_t)ngle_item);
		return item >= 0 && item < level_items ? items[item].room_number : -1;
	}
	int32_t NgleRoom(int32_t ngle_room) override {
		return ngle_room >= 0 && ngle_room < NG_ROOM_REMAP_TABLE_SIZE ? ng_room_remap_table[ngle_room].room_index : -1;
	}
	bool Room(int32_t number, aky03::RoomView *out) override {
		if (number < 0 || number >= number_rooms)
			return false;
		const ROOM_INFO &r = room[number];
		*out = {r.flags, r.MeshEffect, r.flipped_room, r.FlipNumber};
		return true;
	}
	void SetRoom(int32_t number, const aky03::RoomView &view) override {
		ROOM_INFO &r = room[number];
		if (Trace() && (r.flags != view.flags || r.MeshEffect != view.effect))
			fprintf(stderr, "AKYVMIX03_ROOM: gc=%u room %d flags %#x -> %#x, strength %d -> %d\n", (uint32_t)GlobalCounter, number, (uint32_t)r.flags,
			        (uint32_t)view.flags, (int32_t)r.MeshEffect, (int32_t)view.effect);
		r.flags = view.flags;
		r.MeshEffect = view.effect;
	}
	void Weather(int32_t number, int32_t strength) override {
		if (strength >= 1 && strength <= 4)   // left out: the strength it has
			NGWeatherSetRoomIntensity(number, strength - 1);
	}
	bool FlipMapOn(int32_t number) override { return number < 255 && flip_stats[number] != 0; }
	bool GroupIsTrue(int32_t group) override { return Asks(MULTIPLE_CONDITION_OF_X_TRIGGERGROUP_SCRIPT_COMMAND, group, 0); }
	int32_t Variable(int32_t code) override { return NGNumericGetVariable((uint32_t)code); }
	void SetVariable(int32_t code, int32_t value) override { NGNumericOperation(NG_SET, (uint32_t)code, (uint32_t)value); }
	void PlayTrack(int32_t channel, int32_t track) override {
		if (Trace())
			fprintf(stderr, "AKYVMIX03_AMBIENCE: gc=%u channel %d track %d\n", (uint32_t)GlobalCounter, channel, track);
		NGPerformTRNGFlipEffect(channel == 1 ? PLAY_CD_TRACK_ON_CHANNEL_1 : SOUND_PLAY_CD_TRACK_ON_CHANNEL_2, (int16_t)(0x100 | (track & 0xff)), 0);
	}
	void StopTrack(int32_t channel) override {
		if (Trace())
			fprintf(stderr, "AKYVMIX03_AMBIENCE: gc=%u channel %d silent\n", (uint32_t)GlobalCounter, channel);
		NGPerformTRNGFlipEffect(SOUND_STOP_CD_TRACK_ON_CHANNEL, (int16_t)(channel - 1), 0);
	}
	bool SoundPlays(int32_t sound) override { return sound >= 0 && SoundEffectIsPlaying(sound); }
	void PlaySound(int32_t sound, bool once) override {
		if (sound < 0 || sound >= 0x200)
			return;
		if (Trace())
			fprintf(stderr, "AKYVMIX03_SOUND: gc=%u play %d\n", (uint32_t)GlobalCounter, sound);
		NGPerformTRNGFlipEffect(sound < 0x100 ? PLAY_SOUND_FROM_FIRST_GROUP : PLAY_SOUND_FROM_SECOND_GROUP, (int16_t)((once ? 0x1f00 : 0) | (sound & 0xff)), 0);
	}
	void StopSound(int32_t sound) override {
		if (sound < 0 || sound >= 0x200)
			return;
		if (Trace())
			fprintf(stderr, "AKYVMIX03_SOUND: gc=%u stop %d\n", (uint32_t)GlobalCounter, sound);
		NGPerformTRNGFlipEffect(sound < 0x100 ? STOP_SOUND_FROM_FIRST_GROUP : STOP_SOUND_FROM_SECOND_GROUP, (int16_t)(sound & 0xff), 0);
	}

	bool Menu() override { return menu; }
	bool Texts() override { return !menu && !NGAkyVMix03TextsStopped(); }
	int32_t ScreenWidth() override { return phd_winwidth; }
	int32_t ScreenHeight() override { return phd_winheight; }
	bool Colour(int32_t id, uint32_t *rgb) override {
		if (id < 0 || id >= MAX_NG_COLOR_RGB)
			return false;
		const NG_COLOR_RGB &c = current_color_rgbs[id];
		*rgb = (uint32_t)c.r << 16 | (uint32_t)c.g << 8 | (uint32_t)c.b;
		return true;
	}
	const char *String(int32_t id) override { return id >= 0 ? NGGetString((int16_t)(id | 0x8000)) : NULL; }
	void BarColours(int32_t bar, const uint32_t *fill, const uint32_t *back) override {
		for (int32_t k = 0; k < 2; k++) {
			if (const uint32_t *rgb = k ? back : fill) {
				bar_colour[bar][k] = *rgb;
				bar_coloured[bar][k] = true;
			}
		}
	}
	void GripBar(int32_t x, int32_t y, int32_t width, int32_t height, const uint32_t *fill, const uint32_t *back, int32_t percent) override {
		if (fill)
			grip_colour[0] = *fill;
		if (back)
			grip_colour[1] = *back;
		NGCustomBarPluginShow(23, x, y, width, height, grip_colour[1], grip_colour[0], percent);
	}
	void HideGripBar() override { NGCustomBarPluginHide(23); }
	void Print(const aky03::Text &t) override {
		static const uint8_t sizes[5] = {0x00, 0x10, 0x03, 0x00, 0x0c};
		NGAkyVMix03AddText(t.x, t.y, sizes[t.size <= 4 ? t.size : 0], t.colour <= 8 ? t.colour : 0, t.text);
	}
	void WalkSign(const uint16_t *r, int32_t slot, int32_t sprite, int32_t opacity) override {
		NGAkyVMix03AddPicture((int16_t)r[0] * phd_winwidth / 1000, (int16_t)r[1] * phd_winheight / 1000, (int16_t)r[2] * phd_winwidth / 1000,
		                      (int16_t)r[3] * phd_winheight / 1000, slot, sprite, (uint8_t)opacity);
	}
};
static EngineHost engine;

// ---------------------------------------------------------------------------
// The triggers, the frame, the level
// ---------------------------------------------------------------------------

bool NGAkyVMix03ToolsHasFlipEffect(int32_t number) {
	return number == 593 || number == 602 || (number >= 605 && number <= 609);
}

bool NGAkyVMix03ToolsFlipEffect(uint16_t number, uint16_t timer, uint16_t extra) {
	if (!NGAkyVMix03ToolsHasFlipEffect(number))
		return false;
	const uint16_t whole = (uint16_t)(extra << 8 | (timer & 0xff));
	const uint32_t category = number == 593 ? 4 : number == 602 ? 1 : number + 10 - 605;
	const uint16_t id = number == 593 || number == 609 ? whole : timer;
	const uint16_t *w = FindRecord(category, id, number);
	if (!w || !lara_item)
		return true;
	if (Trace()) {
		fprintf(stderr, "AKYVMIX03_FLIP%u: gc=%u record %u (E) %u:", (uint32_t)number, (uint32_t)GlobalCounter, (uint32_t)id, (uint32_t)extra);
		for (int32_t i = 1; i < 41; i++)
			fprintf(stderr, " %d", (int32_t)(int16_t)w[i]);
		fprintf(stderr, "\n");
		fflush(stderr);
	}
	engine.menu = false;
	switch (number) {
		case 593: NGAkyVMixMenuFlip(1, id, w); break;
		case 602: aky03::AmbienceFlip(state.ambience, engine, w, extra); break;
		case 605: aky03::BarFlip(state.bars, engine, w, extra); break;
		case 606: aky03::GripFlip(state.grip, engine, w, extra); break;
		case 607: aky03::WalkFlip(state.walk, engine, w, extra); break;
		case 608: aky03::ClipFlip(state.clips, engine, w, extra); break;
		default: aky03::RoomFlip(state.rooms, engine, w); break;
	}
	return true;
}

bool NGAkyVMix03ToolsCondition(int32_t object, uint16_t extra) {
	const bool result = aky03::GripCondition(state.grip, object, extra);
	if (Trace()) {
		static int32_t lasts[9] = {-1, -1, -1, -1, -1, -1, -1, -1, -1};
		int32_t &last = lasts[extra % 9];
		const int32_t now = object << 1 | (result ? 1 : 0);
		if (now != last)
			fprintf(stderr, "AKYVMIX03_COND: gc=%u condition 108 of %d (E) %u: %d (%d %%)\n", (uint32_t)GlobalCounter, object, (uint32_t)extra, result ? 1 : 0,
			        (int32_t)state.grip.percent);
		last = now;
	}
	return result;
}

static void TraceFrame() {
	static aky03::State last;
	const aky03::State &s = state;
	if (s.grip.on && (s.grip.percent != last.grip.percent || s.grip.holds != last.grip.holds || s.grip.let_go != last.grip.let_go))
		fprintf(stderr, "AKYVMIX03_GRIP: gc=%u %d %% (%d) %s%s, %d a second\n", (uint32_t)GlobalCounter, (int32_t)s.grip.percent, s.grip.strength,
		        s.grip.holds ? "holds on" : "free", s.grip.let_go ? ", let go" : "", (int32_t)s.grip.rate);
	if (s.walk.on && (s.walk.mode != last.walk.mode || s.walk.why != last.walk.why || s.walk.sign != last.walk.sign))
		fprintf(stderr, "AKYVMIX03_WALK: gc=%u mode %u, reason %u, sign %u, key held %d frames, animation %d speed %d\n", (uint32_t)GlobalCounter, (uint32_t)s.walk.mode,
		        (uint32_t)s.walk.why, (uint32_t)s.walk.sign, s.walk.held, engine.LaraAnim(), (int32_t)lara_item->speed);
	for (int32_t i = 0; i < aky03::CLIPS; i++) {
		const aky03::Clip &c = s.clips.clip[i], &b = last.clips.clip[i];
		if (c.on && (c.rounds != b.rounds || c.locked != b.locked || c.reloading != b.reloading || c.begun != b.begun))
			fprintf(stderr, "AKYVMIX03_CLIP: gc=%u gun %d: %u of %u%s%s%s, gun status %d\n", (uint32_t)GlobalCounter, i, (uint32_t)c.rounds, (uint32_t)c.size,
			        c.begun ? ", begun" : "", c.locked ? ", locked" : "", c.reloading ? ", reloading" : "", (int32_t)lara.gun_status);
	}
	for (int32_t i = 0; i < aky03::BARS; i++) {
		static uint32_t shown[aky03::BARS][2];
		if (s.bars.bar[i].on && memcmp(shown[i], bar_colour[i], sizeof(shown[i])))
			fprintf(stderr, "AKYVMIX03_BAR: gc=%u bar %d fill %06x back %06x\n", (uint32_t)GlobalCounter, i, bar_colour[i][0], bar_colour[i][1]);
		memcpy(shown[i], bar_colour[i], sizeof(shown[i]));
	}
	last = state;
	fflush(stderr);
}

void NGAkyVMix03ToolsFrame() {
	if (!lara_item || gfCurrentLevel < 0 || gfCurrentLevel >= MAX_NG_LEVELS)
		return;
	engine.menu = false;
	aky03::AmbienceFrame(state.ambience, engine);
	aky03::BarFrame(state.bars, engine);
	aky03::GripFrame(state.grip, engine);
	aky03::WalkFrame(state.walk, engine);
	aky03::ClipFrame(state.clips, engine);
	aky03::RoomFrame(state.rooms, engine);
	if (Trace())
		TraceFrame();
}

// The picture stands: the action key belongs to the menu, and what sounds is silent. (The plugin's draw routine runs here as well.)
void NGAkyVMix03ToolsMenuFrame() {
	if (!lara_item)
		return;
	engine.menu = true;
	aky03::GripFrame(state.grip, engine);
	aky03::ClipFrame(state.clips, engine);
	engine.menu = false;
}

void NGAkyVMix03ToolsLevelStart() {
	uint8_t begun[aky03::CLIPS];
	for (int32_t i = 0; i < aky03::CLIPS; i++)
		begun[i] = state.clips.clip[i].begun;
	memset(&state, 0, sizeof(state));
	for (int32_t i = 0; i < aky03::CLIPS; i++)
		state.clips.clip[i].begun = begun[i];   // GAME data
	memset(bar_coloured, 0, sizeof(bar_coloured));
	memset(grip_colour, 0, sizeof(grip_colour));
}

void NGAkyVMix03ToolsGameStart() {
	memset(&state, 0, sizeof(state));
	memset(bar_coloured, 0, sizeof(bar_coloured));
}

bool NGAkyVMix03BarFill(int32_t bar, uint32_t *rgb) {
	if (bar_coloured[bar][0])
		*rgb = bar_colour[bar][0];
	return bar_coloured[bar][0];
}

bool NGAkyVMix03BarBack(int32_t bar, uint32_t *rgb) {
	if (bar_coloured[bar][1])
		*rgb = bar_colour[bar][1];
	return bar_coloured[bar][1];
}

// ---------------------------------------------------------------------------
// The plugin's savegame blocks
// ---------------------------------------------------------------------------
//
// Their fields: trng_akyvmix03_block.h.

void NGAkyVMix03ToolsWriteLocal(uint8_t *block) {
	NGAkyVMixMenuWrite(1, block);   // + 0x000 .. 0x050
	aky03::WalkLocal(state, engine, {block, NULL});
}

void NGAkyVMix03ToolsReadLocal(const uint8_t *block) {
	NGAkyVMixMenuRead(1, block);
	aky03::WalkLocal(state, engine, {NULL, block});
	aky03::RoomLoaded(state.rooms, engine);
	if (Trace()) {
		fprintf(stderr, "AKYVMIX03_TOOLS: read ambience %u, grip %u (%d %%), walk %u mode %u, clips on %u%u%u%u%u%u\n", (uint32_t)state.ambience.on,
		        (uint32_t)state.grip.on, (int32_t)state.grip.percent, (uint32_t)state.walk.on, (uint32_t)state.walk.mode, (uint32_t)state.clips.clip[0].on,
		        (uint32_t)state.clips.clip[1].on, (uint32_t)state.clips.clip[2].on, (uint32_t)state.clips.clip[3].on, (uint32_t)state.clips.clip[4].on,
		        (uint32_t)state.clips.clip[5].on);
		fflush(stderr);
	}
}

void NGAkyVMix03ToolsWriteGlobal(uint8_t *block) {
	aky03::WriteGlobal(state, block);
}

void NGAkyVMix03ToolsReadGlobal(const uint8_t *block) {
	aky03::ReadGlobal(state, block);
}

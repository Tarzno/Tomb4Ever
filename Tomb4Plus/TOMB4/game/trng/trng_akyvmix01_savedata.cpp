#include "../../tomb4/pch.h"
#include "trng_akyvmix01_savedata.h"
#include <cstdio>
#include <cstring>
#include <vector>
#include "trng.h"                      // NGLog
#include "trng_script_parser.h"        // ng_script_is_trng
#include "trng_cinv_savedata.h"        // NGTrngPluginNumber, the token helpers
#include "trng_akyvmix.h"
#include "../camera.h"
#include "../control.h"
#include "../lara.h"
#include "../../tomb4/mod_config.h"   // the flare's lifetime (log 1302)
#include "../gameflow.h"
#include "../savegame.h"               // savegame.Level.Timer (log 1303)

// Log 1106. The layout is in the header and in docs/trng_savegame_format.md ("0x8046").

static const char *const AKY01_DLL = "Plugin_AkyVMix01.dll";
static const int32_t AKY01_LOCAL_SIZE = 0x275;    // 629 - a token of 630 bytes
static const int32_t AKY01_LOCAL_TOKEN = 0x276;
static const int32_t AKY01_GLOBAL_SIZE = 0x58;    // 88
static const int32_t AKY01_PROGR_SIZE = 0x20;     // the SDK's StrProgressiveAction
static const int32_t AKY01_PROGR_MAX = 100;       // the plugin's array (0x1001ce9f)
static const uint16_t AXN_FLARE = 1;              // 0x100184f9, flipeffect 510 (log 1302)
static const uint16_t AXN_SHOWN = 2;              // 0x100185b7, 513 (log 1303)
static const uint16_t AXN_COUNTDOWN = 3;          // 0x100185ef, 512
static const uint16_t AXN_AIR = 4;                // 0x10018643, 515
static const uint16_t AXN_TANK = 5;               // 0x100188c1, 516
static const uint16_t AXN_SUN_AXIS = 6;           // 0x1001893d, flipeffect 524 (log 1266)
static const uint16_t AXN_SUN_FADE = 7;           // 0x10018a74, flipeffect 525 (log 1267)
static const uint16_t AXN_SUN_PULSE = 8;          // 0x10018b7c, 526
static const uint16_t AXN_SUN = 9;                // 0x10018d6f
static const uint16_t AXN_LAYER1_PULSE = 10;      // 0x10018dc6, 527
static const uint16_t AXN_LAYER2_PULSE = 11;      // 0x10018fb9, 530
static const uint16_t AXN_QUAKE = 12;             // 0x100191ac

// GLOBAL (0x100223b8 +)
enum {
	G_TANK_AIR = 0x00,        // word: the tank flipeffect 516 keeps (log 1302), 10 less than the air it gives back
	G_TANK_SAVED = 0x02,      // word: way 3's, 0 = none
	G_TANK_STATE = 0x04,      // byte: 0 off, 1 on - she is under water -, 2 to be stopped, 3 held out of it
	G_TANK_BACK = 0x05,       // byte: at the next dive the tank's air goes into Lara's
	G_FLARE_COUNTER = 0x06,   // dword: 510's frames since
	G_TIMER_SHOWN = 0x0a,     // dword: 513's time on the screen (log 1303)
	G_TIMER_RUNNING = 0x0e,   // dword: the timer meanwhile, 0 = none
	G_TIMER_PARTIAL = 0x12,   // byte: 513's second way is on
	G_TIMER_DOWN = 0x13,      // byte: 512 counts down
	G_TIMER_KEPT = 0x14,      // dword: 517's time
	G_TIMER_KEPT_DOWN = 0x18, // byte: it was a countdown
	G_TIMER_KEEP = 0x19,      // byte: 517's second way is on
	G_ENDLESS_DASH = 0x1a,    // byte: 518
	G_STATS_STARTED = 0x21,   // byte: set by cbInitLevel at a new game, cleared by cbCycleBegin at the title
	G_PACKS = 0x1b,           // 3 words: the game's medipacks, big, small, "special" (log 1305)
	G_PHASE_PACKS = 0x22,     // 3 words: 578's phase
	G_PHASE = 0x28,           // distance (dword), secrets (byte), ammunition, time (dwords): the phase
	G_STATS = 0x35,           // the same four of the game, mirrored every frame by cbCycleBegin
	G_PHASE_ON = 0x42,        // 7 bytes: the three packs, the four
	G_PHASE_START = 0x49,     // the four at the phase's start - to 0x56
	G_SCARAB_ENDLESS = 0x56,  // word: 580's "for ever" (log 1304)
};

// LOCAL (0x10022410 +)
enum {
	L_FLARE = 0x000,          // dword x, y, z: the exe's LensFlare_Org (gfLensFlare), written by cbSave
	L_FLARE_COLOUR = 0x00c,   // dword 0x00RRGGBB: LensFlare_Colore (gfLensFlareColour)
	L_AXIS_ACTIVE = 0x010,    // byte: flipeffect 524's "a move is on" (the sun along one axis)
	L_SUN_ACTIVE = 0x011,     // byte: flipeffect 531's "a move is on"
	L_AXIS_SPEED = 0x012,     // word: 524's speed, 0 once the move is over
	L_AXIS_DIRECTION = 0x014, // byte: 1..6, never cleared
	L_AXIS_TARGET = 0x015,    // dword
	L_LOADCAM_ROOM = 0x019,   // byte: LoadCamera_Room (gfLoadRoom), written by cbSave
	L_LOADCAM = 0x01a,        // dword source x, y, z, target x, y, z (gfLoadCam, gfLoadTarget)
	L_ALL_WALLS = 0x032,      // byte: flipeffect 529
	L_FADE_FLAG = 0x03f,      // byte: flipeffect 525, whose colours are the sun's pulse's (below)
	L_FADE_FRAMES = 0x040,    // word
	L_SUN_SPEED_X = 0x071,    // word: 531's speeds; the action adds X to x, the next to z, the last to y
	L_SUN_SPEED_Z = 0x073,
	L_SUN_SPEED_Y = 0x075,
	L_VEHICLE = 0x0a1,        // flipeffect 532: 2 bytes of the sudden exit (the vehicle is held still: not kept here),
	                          // byte she is getting off, word slot, byte side - to 0x0a7 (log 1310)
	L_QUAKE_ACTIVE = 0x0e3,   // byte: 538's "keep shaking"
	L_QUAKE_BOUNCE = 0x0e4,   // dword: EarthQuake at the save, written back by cbCycleBegin after a load
	L_QUAKE_STOP = 0x0e8,     // byte: stop the sound once the shaking is over
	L_QUAKE_SOUND = 0x0e9,    // word
	L_QUAKE_SECONDS = 0x0eb,  // word: the record's
	L_QUAKE_ENDED = 0x0ed,    // byte
	L_QUAKE_INTENSITY = 0x0ee,// word
	L_INVULN_ON = 0x0f3,      // byte: flipeffect 542
	L_INVULN_ITEM = 0x0f4,    // word: the item (index)
	L_SLOTS = 0x0a7,          // flipeffect 534 with a set (log 1302): 5 x {word item, byte on, word slot}
	L_COUNTS = 0x0c0,         // 536: 5 x {word item, byte animation on, byte off}
	L_COUNTS_ON = 0x0d4,      // 5 bytes
	L_COUNTS_N = 0x0d9,       // 5 words, to 0x0e3
	L_NO_TOUCH = 0x0f0,       // 540: byte on, word item
	L_BADDY_ITEM = 0x104,     // word: flipeffect 548
	L_BADDY_ON = 0x106,       // byte
	L_RAGE_ITEM = 0x142,      // word: flipeffect 554
	L_RAGE_MODE = 0x144,      // byte
	L_RAGE_TIME = 0x145,      // word
	L_RAGE_COUNTER = 0x147,   // dword
	L_BALL_ON = 0x150,        // flipeffect 558 (log 1298): 5 bytes
	L_BALL_X = 0x155,         // 5 words, -1 = as it is
	L_BALL_Z = 0x15f,
	L_BALL_ITEM = 0x169,
	L_SPIKES = 0x174,         // flipeffect 559: 5 x {byte on, word item, word ticks, byte done}
	L_JOBY_SPEED = 0x192,     // flipeffect 560: word, 0 = none held; its item
	L_JOBY_SPEED_ITEM = 0x194,
	L_JOBY_LENGTH = 0x196,    // flipeffect 561, the same
	L_JOBY_LENGTH_ITEM = 0x198,
	L_SQUISHY_ON = 0x19a,     // flipeffect 563: byte, then words
	L_SQUISHY_COUNTER = 0x19b,
	L_SQUISHY_SECONDS = 0x19d,
	L_SQUISHY_ITEM = 0x19f,   // to 0x1a1
	L_JEEP_SPEED = 0x0f6,     // flipeffect 544 (log 1301): byte on, word item, word value
	L_JEEP_PAUSE = 0x0fb,     // 545: byte on, word item, word seconds, byte armed
	L_JEEP_FRIEND = 0x101,    // 547: byte on, word item
	L_FIRE_WRAITH = 0x107,    // 549: word item, byte on, word value
	L_ICE_WRAITH = 0x10c,     // 550: word item, byte on
	L_WRAITH_WAY = 0x10f,     // 551: word value, word item, byte on
	L_BEETLES = 0x114,        // 552: word value, word item, byte on
	L_FISH_PAUSE = 0x119,     // 553: word seconds, word item, byte on, byte armed - to 0x11f
	L_LASER_HEAD = 0x14b,     // 557: word item, byte on (1 status, 2 charge), word value - to 0x150
	L_BLOCK = 0x11f,          // flipeffect 555 (log 1271): 5 x {word seconds (-1 for ever), word item}
	L_BLOCK_ON = 0x133,       // 5 words
	L_BLOCK_ARMED = 0x13d,    // 5 bytes
	L_PLATFORM_ON = 0x23e,    // byte: flipeffect 570's platform is on its way
	L_PLATFORM = 0x23f,       // word: its item, kept after the arrival
	L_SLOT = 0x24d,           // word: the slot flipeffect 576 named last (0 = none)
	L_SPRINKLER_ON = 0x1a2,   // flipeffect 564 (log 1306): 5 bytes, then four times 5 words
	L_SPRINKLER_SHOWER = 0x1a7,
	L_SPRINKLER_DRIP = 0x1b1,
	L_SPRINKLER = 0x1bb,
	L_SPRINKLER_COUNTER = 0x1c5,   // to 0x1cf
	L_ROPE_ON = 0x1f2,        // flipeffect 566: byte, then words item, item that burns for ever, seconds, byte state
	L_ROPE = 0x1f3,
	L_ROPE_ENDLESS = 0x1f5,
	L_ROPE_SECONDS = 0x1f7,
	L_ROPE_STATE = 0x1f9,
	L_FLOOR = 0x1fa,          // flipeffect 567: byte on, word item
	L_FLAMES = 0x1fd,         // flipeffect 568: 5 x {byte on, byte pause, byte blow, word length, word item}
	L_STEAMS = 0x220,         // flipeffect 569: 5 x {byte on, byte pause, word length, word item} - to 0x23e
	L_MINE_ON = 0x241,        // flipeffect 571: byte, words counter, seconds, item
	L_MINE_COUNTER = 0x242,
	L_MINE_SECONDS = 0x244,
	L_MINE = 0x246,
	L_GRENADE = 0x24a,        // flipeffect 572: byte on, word item (the one that explodes for ever)
	L_PULSE = 0x1cf,          // flipeffect 565: 5 x {byte on, word item, dword colour}
	L_ITEMFLAG = 0x248,       // byte: (item named by flipeffect 571, 0 when none)->item_flags[0], by cbSave
	L_ITEMFLAG_SET = 0x249,   // byte 1: put it back after a load (the plugin when 571 is next used, here only a mine that is on)
	L_SLOTFIELD = 0x24f,      // dword: (slot L_SLOT) + 0x38, its shatterable meshes, by cbSave
	L_SLOTFIELD_SET = 0x253,  // byte 1: put it back after a load (always)
	L_PACKS = 0x254,          // 3 words: the level's medipacks (log 1305)
	L_STATS = 0x25a,          // the level's four, mirrored every frame, each with the game's at the level's start: distance
	                          //   (2 dwords), secrets (2 bytes), ammunition, time (2 dwords each) - to 0x274
	L_LOOK = 0x274,           // byte: flipeffect 583's look camera is on (log 1307)
};

static const int32_t PULSES = 5;

// What the flipeffects on enemies hold (log 1301), in NGAkyVMix01GetEnemyHolds's order; -1: no such field.
static const struct {
	int32_t on, item, value, armed;
} ENEMY_HOLDS[AKYVMIX01_ENEMY_HOLDS] = {
	{L_JEEP_SPEED, L_JEEP_SPEED + 1, L_JEEP_SPEED + 3, -1},
	{L_JEEP_PAUSE, L_JEEP_PAUSE + 1, L_JEEP_PAUSE + 3, L_JEEP_PAUSE + 5},
	{L_JEEP_FRIEND, L_JEEP_FRIEND + 1, -1, -1},
	{L_FIRE_WRAITH + 2, L_FIRE_WRAITH, L_FIRE_WRAITH + 3, -1},
	{L_ICE_WRAITH + 2, L_ICE_WRAITH, -1, -1},
	{L_WRAITH_WAY + 4, L_WRAITH_WAY + 2, L_WRAITH_WAY, -1},
	{L_BEETLES + 4, L_BEETLES + 2, L_BEETLES, -1},
	{L_FISH_PAUSE + 4, L_FISH_PAUSE + 2, L_FISH_PAUSE, L_FISH_PAUSE + 5},
	{L_LASER_HEAD + 2, L_LASER_HEAD, L_LASER_HEAD + 3, -1},
	{L_NO_TOUCH, L_NO_TOUCH + 1, -1, -1},
};

// The three colour pulses (log 1267): the sun's block 0x10022443, the first sky layer's 0x10022465, the
// second's 0x1002248e - the same fields in three orders. `delta` is to - from, a word a channel; `packed`
// the colour of the moment as a dword, which nothing reads (the sun has the lens flare's above).
struct CycleOffsets {
	int32_t flag, mode, from, to, delta, now, total, speed, colour_id, step, phase, packed;
	uint16_t action;
};
static const CycleOffsets CYCLES[AKYVMIX01_COLOUR_CYCLES] = {
	{0x054, 0x053, 0x036, 0x033, 0x039, 0x042, 0x048, 0x04a, 0x04c, 0x050, 0x052, -1, AXN_SUN_PULSE},
	{0x056, 0x055, 0x057, 0x062, 0x065, 0x06b, 0x060, 0x05a, 0x05c, 0x077, 0x079, 0x07a, AXN_LAYER1_PULSE},
	{0x07f, 0x07e, 0x080, 0x08b, 0x08e, 0x094, 0x089, 0x083, 0x085, 0x09a, 0x09c, 0x09d, AXN_LAYER2_PULSE},
};

static int32_t aky01_layout = -1;   // -1 unread, 0 none, 1 the known build
static uint8_t aky01_game_started = 0;   // GLOBAL +0x21

void NGAky01LevelSetup() {
	if (gfCurrentLevel == 0)
		aky01_game_started = 0;
	else if (gfInitialiseGame && gfGameMode != GF_GAME_MODE_SAVEGAME)
		aky01_game_started = 1;
	// (The plugin also sets it at a level jump with Reset-Hub while it is 0 - after a savegame
	// that had 0: one of ours from before log 1106 - and clears the game's statistics then; they are kept here.)
}

int32_t NGAky01PluginNumber() {
	return NGTrngPluginNumber(AKY01_DLL);
}

bool NGAky01PluginDataWritable() {
	if (aky01_layout >= 0)
		return aky01_layout == 1;
	aky01_layout = 0;
	if (!ng_script_is_trng || NGAky01PluginNumber() <= 0)
		return false;
	std::vector<uint8_t> dll;
	if (!NGPluginReadDll(AKY01_DLL, dll))
		return false;
	int32_t nl = 0, ng = 0;
	const int32_t local = NGPluginTokenSizePush(dll, 2, &nl);
	const int32_t global = NGPluginTokenSizePush(dll, 3, &ng);
	if (local == AKY01_LOCAL_SIZE && global == AKY01_GLOBAL_SIZE) {
		aky01_layout = 1;
		NGLog(NG_LOG_TYPE_PRINT, "AkyVMix01: savegame data in TRNG's chunk 0x8046 as plugin %d (LOCAL %d, GLOBAL %d bytes)",
		      NGAky01PluginNumber(), local, global);
	} else {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
		      "AkyVMix01: this build's savegame data (LOCAL %d bytes, GLOBAL %d bytes) is in no layout the port knows - its "
		      "chunk 0x8046 is neither written nor read; the port's own chunks carry the state", local, global);
	}
	return aky01_layout == 1;
}

static void put16(std::vector<uint8_t> &b, int32_t at, uint32_t v) {
	b[at] = (uint8_t)v;
	b[at + 1] = (uint8_t)(v >> 8);
}

static void put32(std::vector<uint8_t> &b, int32_t at, uint32_t v) {
	put16(b, at, v & 0xffff);
	put16(b, at + 2, v >> 16);
}

static uint16_t get16(const uint8_t *p, int32_t at) {
	return (uint16_t)(p[at] | (p[at + 1] << 8));
}

static uint32_t get32(const uint8_t *p, int32_t at) {
	return (uint32_t)get16(p, at) | ((uint32_t)get16(p, at + 2) << 16);
}

// ---------------------------------------------------------------------------
// Writing
// ---------------------------------------------------------------------------

// The plugin reads the exe's ammunition as a signed word: from 32768 shots on its counts are 65536 less than they are. It
// goes on counting from such a start only if it is written the same way, and back from one it wrote it has to be put right.
static uint32_t aky01_shots_out(int32_t v) {
	return (uint32_t)(v >= 0 && v <= 0xffff ? (int32_t)(int16_t)v : v);
}
static int32_t aky01_shots_in(uint32_t v) {
	return (int32_t)v < 0 && (int32_t)v >= -0x8000 ? (int32_t)v + 0x10000 : (int32_t)v;
}

static void aky01_local_block(std::vector<uint8_t> &b, const AkyVMix01PluginState &s) {
	b.assign(AKY01_LOCAL_TOKEN, 0);

	// What cbSave copies in from the exe first.
	put32(b, L_FLARE, (uint32_t)gfLensFlare.x);
	put32(b, L_FLARE + 4, (uint32_t)gfLensFlare.y);
	put32(b, L_FLARE + 8, (uint32_t)gfLensFlare.z);
	put32(b, L_FLARE_COLOUR, (uint32_t)(uint8_t)gfLensFlareColour.b | ((uint32_t)(uint8_t)gfLensFlareColour.g << 8) |
	                         ((uint32_t)(uint8_t)gfLensFlareColour.r << 16));
	b[L_LOADCAM_ROOM] = gfLoadRoom;
	put32(b, L_LOADCAM, (uint32_t)gfLoadCam.x);
	put32(b, L_LOADCAM + 4, (uint32_t)gfLoadCam.y);
	put32(b, L_LOADCAM + 8, (uint32_t)gfLoadCam.z);
	put32(b, L_LOADCAM + 12, (uint32_t)gfLoadTarget.x);
	put32(b, L_LOADCAM + 16, (uint32_t)gfLoadTarget.y);
	put32(b, L_LOADCAM + 20, (uint32_t)gfLoadTarget.z);
	put32(b, L_QUAKE_BOUNCE, (uint32_t)camera.bounce);
	// The count of the mine flipeffect 571 named last, or item 0's; the slot 576 named last
	// (log 1271), or slot 0, whose field +0x38 is 0 in every Windows save at hand (five games) - the
	// plugin writes it back after a load whatever it is.
	AkyVMix01EffectState effects;   // log 1306
	NGAkyVMix01GetEffects(&effects);
	if (level_items > 0)
		b[L_ITEMFLAG] = effects.mine.flag;
	b[L_ITEMFLAG_SET] = 1;
	const int16_t slot = NGAkyVMix01GetShatterSlot();
	put16(b, L_SLOT, (uint16_t)slot);
	put32(b, L_SLOTFIELD, objects[slot].explodable_meshbits);
	b[L_SLOTFIELD_SET] = 1;

	// Flipeffects 555 and 570 (log 1271).
	AkyVMix01BlockPlace places[AKYVMIX01_BLOCK_PLACES];
	NGAkyVMix01GetBlockPlaces(places);
	for (int32_t i = 0; i < AKYVMIX01_BLOCK_PLACES; i++) {
		put16(b, L_BLOCK + 4 * i, (uint16_t)places[i].seconds);
		put16(b, L_BLOCK + 4 * i + 2, (uint16_t)places[i].item);
		put16(b, L_BLOCK_ON + 2 * i, places[i].on);
		b[L_BLOCK_ARMED + i] = places[i].armed;
	}
	bool platform_running = false;
	put16(b, L_PLATFORM, (uint16_t)NGAkyVMix01GetPlatform(&platform_running));
	b[L_PLATFORM_ON] = platform_running ? 1 : 0;

	// Flipeffects 558 - 563 (log 1298).
	AkyVMix01TrapState traps;
	NGAkyVMix01GetTraps(&traps);
	for (int32_t i = 0; i < AKYVMIX01_TRAP_PLACES; i++) {
		const AkyVMix01BallPlace &ball = traps.balls[i];
		b[L_BALL_ON + i] = ball.on;
		put16(b, L_BALL_X + 2 * i, (uint16_t)ball.x);
		put16(b, L_BALL_Z + 2 * i, (uint16_t)ball.z);
		put16(b, L_BALL_ITEM + 2 * i, (uint16_t)ball.item);
		const AkyVMix01SpikePlace &spikes = traps.spikes[i];
		b[L_SPIKES + 6 * i] = spikes.on;
		put16(b, L_SPIKES + 6 * i + 1, (uint16_t)spikes.item);
		put16(b, L_SPIKES + 6 * i + 3, (uint16_t)spikes.ticks);
		b[L_SPIKES + 6 * i + 5] = spikes.done;
	}
	put16(b, L_JOBY_SPEED, (uint16_t)traps.joby_speed);
	put16(b, L_JOBY_SPEED_ITEM, (uint16_t)traps.joby_speed_item);
	put16(b, L_JOBY_LENGTH, (uint16_t)traps.joby_length);
	put16(b, L_JOBY_LENGTH_ITEM, (uint16_t)traps.joby_length_item);
	b[L_SQUISHY_ON] = traps.squishy.on;
	put16(b, L_SQUISHY_COUNTER, (uint16_t)traps.squishy.counter);
	put16(b, L_SQUISHY_SECONDS, (uint16_t)traps.squishy.seconds);
	put16(b, L_SQUISHY_ITEM, (uint16_t)traps.squishy.item);

	// Flipeffects 564, 566 - 569, 571 and 572 (log 1306).
	for (int32_t i = 0; i < AKYVMIX01_EFFECT_PLACES; i++) {
		const AkyVMix01SprinklerPlace &p = effects.sprinklers[i];
		b[L_SPRINKLER_ON + i] = p.on;
		put16(b, L_SPRINKLER_SHOWER + 2 * i, (uint16_t)p.shower);
		put16(b, L_SPRINKLER_DRIP + 2 * i, (uint16_t)p.drip);
		put16(b, L_SPRINKLER + 2 * i, (uint16_t)p.item);
		put16(b, L_SPRINKLER_COUNTER + 2 * i, (uint32_t)p.counter & 0xffff);
		const AkyVMix01EmitterPlace &f = effects.flames[i];
		const int32_t at = L_FLAMES + 7 * i, at2 = L_STEAMS + 6 * i;
		b[at] = f.on;
		b[at + 1] = f.pause;
		b[at + 2] = f.blow;
		put16(b, at + 3, (uint16_t)f.size);
		put16(b, at + 5, (uint16_t)f.item);
		const AkyVMix01EmitterPlace &s2 = effects.steams[i];
		b[at2] = s2.on;
		b[at2 + 1] = s2.pause;
		put16(b, at2 + 2, (uint16_t)s2.size);
		put16(b, at2 + 4, (uint16_t)s2.item);
	}
	b[L_ROPE_ON] = effects.rope.on;
	put16(b, L_ROPE, (uint16_t)effects.rope.item);
	put16(b, L_ROPE_ENDLESS, (uint16_t)(effects.rope.state == 2 ? effects.rope.item : 0));
	put16(b, L_ROPE_SECONDS, (uint16_t)effects.rope.seconds);
	b[L_ROPE_STATE] = effects.rope.state;
	b[L_FLOOR] = effects.floor_on;
	put16(b, L_FLOOR + 1, (uint16_t)effects.floor_item);
	b[L_MINE_ON] = effects.mine.on;
	put16(b, L_MINE_COUNTER, (uint32_t)effects.mine.counter & 0xffff);
	put16(b, L_MINE_SECONDS, (uint16_t)effects.mine.seconds);
	put16(b, L_MINE, (uint16_t)effects.mine.item);
	b[L_GRENADE] = effects.grenade.endless;
	put16(b, L_GRENADE + 1, (uint16_t)effects.grenade.item);

	// Flipeffects 544 - 557 on enemies (log 1301).
	AkyVMix01EnemyHold holds[AKYVMIX01_ENEMY_HOLDS];
	NGAkyVMix01GetEnemyHolds(holds);
	for (int32_t i = 0; i < AKYVMIX01_ENEMY_HOLDS; i++) {
		if (!holds[i].on)
			continue;
		b[ENEMY_HOLDS[i].on] = holds[i].on;
		put16(b, ENEMY_HOLDS[i].item, (uint16_t)holds[i].item);
		if (ENEMY_HOLDS[i].value >= 0)
			put16(b, ENEMY_HOLDS[i].value, (uint16_t)holds[i].value);
		if (ENEMY_HOLDS[i].armed >= 0)
			b[ENEMY_HOLDS[i].armed] = holds[i].armed;
	}

	// Flipeffects 534 and 536 (log 1302).
	AkyVMix01LaraState lara_state;
	AkyVMix01SwitchCount counts[AKYVMIX01_LARA_SETS];
	AkyVMix01SlotChange slots[AKYVMIX01_LARA_SETS];
	NGAkyVMix01GetLaraEffects(&lara_state, counts, slots);
	for (int32_t i = 0; i < AKYVMIX01_LARA_SETS; i++) {
		if (slots[i].on) {
			put16(b, L_SLOTS + 5 * i, (uint16_t)slots[i].item);
			b[L_SLOTS + 5 * i + 2] = 1;
			put16(b, L_SLOTS + 5 * i + 3, (uint16_t)slots[i].slot);
		}
		if (counts[i].on) {
			put16(b, L_COUNTS + 4 * i, (uint16_t)counts[i].item);
			b[L_COUNTS + 4 * i + 2] = counts[i].anim_on;
			b[L_COUNTS + 4 * i + 3] = counts[i].anim_off;
			b[L_COUNTS_ON + i] = 1;
			put16(b, L_COUNTS_N + 2 * i, (uint16_t)counts[i].count);
		}
	}

	b[L_ALL_WALLS] = s.all_walls_climbable ? 1 : 0;

	b[L_AXIS_ACTIVE] = s.axis_active ? 1 : 0;
	put16(b, L_AXIS_SPEED, s.axis_speed);
	b[L_AXIS_DIRECTION] = s.axis_direction;
	put32(b, L_AXIS_TARGET, (uint32_t)s.axis_target);
	b[L_SUN_ACTIVE] = s.sun_active ? 1 : 0;
	if (s.sun_running) {   // the action clears the speeds when it ends
		put16(b, L_SUN_SPEED_X, (uint16_t)s.sun_dx);
		put16(b, L_SUN_SPEED_Z, (uint16_t)s.sun_dz);
		put16(b, L_SUN_SPEED_Y, (uint16_t)s.sun_dy);
	}

	b[L_FADE_FLAG] = s.fade.flag;
	put16(b, L_FADE_FRAMES, s.fade.frames);
	for (int32_t k = 0; k < AKYVMIX01_COLOUR_CYCLES; k++) {
		const CycleOffsets &o = CYCLES[k];
		const AkyVMix01ColourCycle &c = s.cycles[k];
		if (!c.flag && !(k == 0 && s.fade.flag))
			continue;   // a cleared block
		b[o.flag] = c.flag;
		b[o.mode] = c.mode;
		for (int32_t i = 0; i < 3; i++) {
			b[o.from + i] = c.from[i];
			b[o.to + i] = c.to[i];
			put16(b, o.delta + 2 * i, (uint16_t)(c.to[i] - c.from[i]));
			put16(b, o.now + 2 * i, (uint16_t)c.now[i]);
		}
		put16(b, o.total, c.total);
		put16(b, o.speed, (uint16_t)c.speed);
		put32(b, o.colour_id, (uint32_t)(int32_t)c.colour_id);
		put16(b, o.step, c.step);
		b[o.phase] = c.phase;
		if (o.packed >= 0) {
			const CVECTOR &v = k == 1 ? gfLayer1Col : gfLayer2Col;
			put32(b, o.packed, (uint32_t)(uint8_t)v.b | ((uint32_t)(uint8_t)v.g << 8) | ((uint32_t)(uint8_t)v.r << 16));
		}
	}

	b[L_QUAKE_ACTIVE] = s.quake_active ? 1 : 0;
	b[L_QUAKE_STOP] = s.quake_stop_sound ? 1 : 0;
	put16(b, L_QUAKE_SOUND, s.quake_sound_word);
	put16(b, L_QUAKE_SECONDS, s.quake_duration);
	b[L_QUAKE_ENDED] = s.quake_ended ? 1 : 0;
	put16(b, L_QUAKE_INTENSITY, (uint16_t)s.quake_intensity);

	if (s.invulnerable_item >= 0) {
		b[L_INVULN_ON] = 1;
		put16(b, L_INVULN_ITEM, (uint16_t)s.invulnerable_item);
	}
	if (s.infinite_ammo_item >= 0) {
		put16(b, L_BADDY_ITEM, (uint16_t)s.infinite_ammo_item);
		b[L_BADDY_ON] = 1;
	}
	if (s.rage_mode)
		put16(b, L_RAGE_ITEM, (uint16_t)s.rage_item);
	b[L_RAGE_MODE] = (uint8_t)s.rage_mode;
	put16(b, L_RAGE_TIME, (uint16_t)s.rage_time);
	put32(b, L_RAGE_COUNTER, (uint32_t)s.rage_counter);

	for (int32_t i = 0; i < PULSES; i++) {
		b[L_PULSE + 7 * i] = s.pulse_active[i] ? 1 : 0;
		put16(b, L_PULSE + 7 * i + 1, (uint16_t)s.pulse_item[i]);
		put32(b, L_PULSE + 7 * i + 3, s.pulse_colour[i]);
	}
	// The level's statistics (log 1305); until then 0.
	AkyVMix01Statistics st;
	NGAkyVMix01GetStatistics(&st);
	for (int32_t i = 0; i < 3; i++)
		put16(b, L_PACKS + 2 * i, (uint16_t)st.level_packs[i]);
	put32(b, L_STATS, (uint32_t)st.level[0]);
	put32(b, L_STATS + 4, (uint32_t)st.level_start[0]);
	b[L_STATS + 8] = (uint8_t)st.level[1];
	b[L_STATS + 9] = (uint8_t)st.level_start[1];
	put32(b, L_STATS + 10, aky01_shots_out(st.level[2]));
	put32(b, L_STATS + 14, aky01_shots_out(st.level_start[2]));
	put32(b, L_STATS + 18, (uint32_t)st.level[3]);
	put32(b, L_STATS + 22, (uint32_t)st.level_start[3]);
	b[L_LOOK] = NGAkyVMix01GetLookForced() ? 1 : 0;
	const AkyVMix01VehicleExit &leaving = NGAkyVMix01GetVehicleExit();
	b[L_VEHICLE + 2] = leaving.leaving;
	put16(b, L_VEHICLE + 3, (uint16_t)leaving.slot);
	b[L_VEHICLE + 5] = leaving.side;
}

// Distance (dword), secrets (byte), ammunition, time (dwords): three times in GLOBAL.
static void aky01_put_four(std::vector<uint8_t> &b, int32_t at, const int32_t *v) {
	put32(b, at, (uint32_t)v[0]);
	b[at + 4] = (uint8_t)v[1];
	put32(b, at + 5, aky01_shots_out(v[2]));
	put32(b, at + 9, (uint32_t)v[3]);
}

static void aky01_get_four(const uint8_t *p, int32_t at, int32_t *v) {
	v[0] = (int32_t)get32(p, at);
	v[1] = p[at + 4];
	v[2] = aky01_shots_in(get32(p, at + 5));
	v[3] = (int32_t)get32(p, at + 9);
}

static int32_t aky01_flare_lifetime() {
	const int32_t lifetime = get_game_mod_level_flare_info(gfCurrentLevel)->flare_lifetime_in_ticks;
	return lifetime == 0xffff ? 900 : lifetime;
}

static void aky01_progressive_actions(std::vector<uint16_t> &w, const AkyVMix01PluginState &s, bool file) {
	std::vector<uint8_t> recs;
	uint16_t n = 0;
	auto add = [&](uint16_t type, uint16_t arg1, int16_t v0, int16_t v1, int16_t v2) {
		const size_t at = recs.size();
		recs.resize(at + AKY01_PROGR_SIZE, 0);
		recs[at] = (uint8_t)type;
		recs[at + 4] = (uint8_t)arg1;
		recs[at + 5] = (uint8_t)(arg1 >> 8);
		const int16_t v[3] = {v0, v1, v2};
		for (int32_t k = 0; k < 3; k++) {
			recs[at + 8 + 2 * k] = (uint8_t)v[k];
			recs[at + 9 + 2 * k] = (uint8_t)((uint16_t)v[k] >> 8);
		}
		n++;
	};
	// The three on Lara (log 1302): 510's counts the whole time asked for down (Arg2 1), 515's Arg2 is the
	// step - the rhythm of a length above a minute is in no savegame of the plugin's -, 516's runs out of the water.
	AkyVMix01LaraState lara_state;
	AkyVMix01SwitchCount counts[AKYVMIX01_LARA_SETS];
	AkyVMix01SlotChange slots[AKYVMIX01_LARA_SETS];
	NGAkyVMix01GetLaraEffects(&lara_state, counts, slots);
	auto arg2 = [&](int16_t v) {
		recs[recs.size() - AKY01_PROGR_SIZE + 6] = (uint8_t)v;
		recs[recs.size() - AKY01_PROGR_SIZE + 7] = (uint8_t)((uint16_t)v >> 8);
	};
	if (lara_state.flare_wait) {
		add(AXN_FLARE, (uint16_t)(lara_state.flare_wait + aky01_flare_lifetime() - 30), 0, 0, 0);
		arg2(1);
	}
	// The screen timer's two (log 1303) end with their level: not in a hub's block. The countdown's own frames are a
	// word there; the plugin's "no end" stops at 0 like any other, so a longer one goes right on Windows too.
	AkyVMix01TimerState timer;
	NGAkyVMix01GetTimer(&timer);
	if (file && timer.mode == 2) {
		add(AXN_SHOWN, 0xffff, 0, 0, 0);
		arg2(1);
	}
	if (file && timer.mode == 1) {
		add(AXN_COUNTDOWN, (int32_t)savegame.Level.Timer < 0xffff ? (uint16_t)savegame.Level.Timer : 0xffff, 0, 0, 0);
		arg2(2);
	}
	if (lara_state.air_running) {
		add(AXN_AIR, 0xffff, 0, 0, 0);
		arg2(NGAkyVMix01AirStep(lara_state.air_now));
	}
	if (lara_state.tank_held)
		add(AXN_TANK, 0xffff, 0, 0, 0);
	if (s.axis_running) {
		add(AXN_SUN_AXIS, 0xffff, 0, 0, 0);
		recs[recs.size() - AKY01_PROGR_SIZE + 6] = (uint8_t)s.axis_step;   // Arg2, the speed
		recs[recs.size() - AKY01_PROGR_SIZE + 7] = (uint8_t)(s.axis_step >> 8);
	}
	// The colours' actions carry their steps too, worked out anew on every tick.
	auto add_colour = [&](uint16_t type, uint16_t arg1, uint16_t arg2, const AkyVMix01ColourCycle &c, int32_t frames) {
		int16_t v[3] = {0, 0, 0};
		for (int32_t i = 0; i < 3 && frames > 0; i++)
			v[i] = (int16_t)((c.to[i] - c.from[i]) * 100 / frames);
		add(type, arg1, v[0], v[1], v[2]);
		recs[recs.size() - AKY01_PROGR_SIZE + 6] = (uint8_t)arg2;
	};
	if (s.fade.running)
		add_colour(AXN_SUN_FADE, s.fade.counter, 0, s.cycles[0], s.fade.frames);
	for (int32_t k = 0; k < AKYVMIX01_COLOUR_CYCLES; k++) {
		if (s.cycles[k].running)
			add_colour(CYCLES[k].action, s.cycles[k].counter, 1, s.cycles[k], s.cycles[k].speed);
	}
	if (s.sun_running)
		add(AXN_SUN, s.sun_frames, s.sun_dx, s.sun_dz, s.sun_dy);   // +8 to x, +0xa to z, +0xc to y
	if (s.quake_running)
		add(AXN_QUAKE, s.quake_frames_left < 0 ? 0xffff : (uint16_t)s.quake_frames_left, 0, 0, 0);
	// AddNGToken with an array: size words, the tag, the count, the records.
	w.push_back((uint16_t)(3 + recs.size() / 2));
	w.push_back(1);
	w.push_back(n);
	for (size_t i = 0; i < recs.size(); i += 2)
		w.push_back((uint16_t)(recs[i] | (recs[i + 1] << 8)));
}

static void aky01_global_block(std::vector<uint8_t> &b) {
	b.assign(AKY01_GLOBAL_SIZE, 0);
	AkyVMix01Statistics st;   // log 1305
	NGAkyVMix01GetStatistics(&st);
	for (int32_t i = 0; i < 3; i++) {
		put16(b, G_PACKS + 2 * i, (uint16_t)st.game_packs[i]);
		put16(b, G_PHASE_PACKS + 2 * i, (uint16_t)st.phase_packs[i]);
		b[G_PHASE_ON + i] = st.packs_on[i];
	}
	for (int32_t i = 0; i < 4; i++)
		b[G_PHASE_ON + 3 + i] = st.phase_on[i];
	aky01_put_four(b, G_STATS, st.game);
	aky01_put_four(b, G_PHASE, st.phase);
	aky01_put_four(b, G_PHASE_START, st.phase_start);
	AkyVMix01LaraState s;   // log 1302
	AkyVMix01SwitchCount counts[AKYVMIX01_LARA_SETS];
	AkyVMix01SlotChange slots[AKYVMIX01_LARA_SETS];
	NGAkyVMix01GetLaraEffects(&s, counts, slots);
	if (s.tank_on) {
		b[G_TANK_STATE] = s.tank_held ? 3 : 1;
		b[G_TANK_BACK] = s.tank_held ? 1 : 0;
		put16(b, G_TANK_AIR, (uint16_t)(s.tank_air - 10));
		put16(b, G_TANK_SAVED, (uint16_t)(s.tank_saved_set ? s.tank_saved : 0));
	}
	b[G_ENDLESS_DASH] = s.endless_dash ? 1 : 0;
	b[G_SCARAB_ENDLESS] = NGAkyVMix01GetScarabEndless() ? 1 : 0;
	AkyVMix01TimerState timer;   // log 1303
	NGAkyVMix01GetTimer(&timer);
	b[G_TIMER_DOWN] = timer.mode == 1 ? 1 : 0;
	if (timer.mode == 2) {
		put32(b, G_TIMER_SHOWN, (uint32_t)timer.shown);
		put32(b, G_TIMER_RUNNING, (uint32_t)timer.running);
		b[G_TIMER_PARTIAL] = 1;
	}
	put32(b, G_TIMER_KEPT, (uint32_t)timer.kept);
	b[G_TIMER_KEPT_DOWN] = timer.kept_down ? 1 : 0;
	b[G_TIMER_KEEP] = timer.keep ? 1 : 0;
	b[G_STATS_STARTED] = aky01_game_started;
}

int32_t NGAky01PluginDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global) {
	if (!NGAky01PluginDataWritable())
		return 0;
	AkyVMix01PluginState s;
	NGAkyVMix01GetPluginState(&s);
	std::vector<uint16_t> w;
	std::vector<uint8_t> block;
	w.push_back((uint16_t)NGAky01PluginNumber());
	if (with_local) {
		aky01_local_block(block, s);
		NGPluginAppendToken(w, 2, block);
		aky01_progressive_actions(w, s, with_global);
	}
	if (with_global) {
		aky01_global_block(block);
		NGPluginAppendToken(w, 3, block);
	}
	w.push_back(0);
	w.push_back(0);
	if ((int32_t)w.size() > max_words)
		return 0;
	memcpy(out, w.data(), w.size() * sizeof(uint16_t));
	if (T4P_GETENV("T4P_DEBUG_AKY01_SAVEDATA")) {
		fprintf(stderr, "AKY01_SAVEDATA: write plugin %u%s%s, %d words; 524 %s%s direction %u step %u target %d; sun %s%s, quake %s%s, flare (%d, %d, %d)\n",
		        (uint32_t)w[0], with_local ? " LOCAL" : "", with_global ? " GLOBAL" : "", (int32_t)w.size(),
		        s.axis_active ? "on" : "off", s.axis_running ? " running" : "", (uint32_t)s.axis_direction,
		        (uint32_t)s.axis_step, s.axis_target,
		        s.sun_active ? "on" : "off", s.sun_running ? " running" : "", s.quake_active ? "on" : "off",
		        s.quake_running ? " running" : "", gfLensFlare.x, gfLensFlare.y, gfLensFlare.z);
		fflush(stderr);
	}
	return (int32_t)w.size();
}

// ---------------------------------------------------------------------------
// Reading
// ---------------------------------------------------------------------------

static bool aky01_any(const uint8_t *p, int32_t from, int32_t to) {
	for (int32_t i = from; i < to; i++) {
		if (p[i])
			return true;
	}
	return false;
}

static int32_t aky01_item(uint16_t v) {
	return (int32_t)v < level_items ? (int32_t)v : -1;
}

// The parts of LOCAL that belong to flipeffects the port does not implement (no installed game
// performs them): [from, to).
static const int32_t AKY01_LOCAL_UNKNOWN[][2] = {
	{0x1a1, 0x1a2},
};

static void aky01_read_local(const uint8_t *p, const uint16_t *progr, int32_t progr_words, AkyVMix01PluginState &s) {
	// cbLoadMyData: the lens flare and the load camera go back into the exe, each only when not 0.
	// CORRECTED for the lens flare (the port's ruling, log 1267): cbSave fills the four words from the
	// exe every time, so a 0 is one - a sun faded to black came back in the script's colour.
	gfLensFlare.x = (int32_t)get32(p, L_FLARE);
	gfLensFlare.y = (int32_t)get32(p, L_FLARE + 4);
	gfLensFlare.z = (int32_t)get32(p, L_FLARE + 8);
	const uint32_t colour = get32(p, L_FLARE_COLOUR);
	gfLensFlareColour.b = (int8_t)(colour & 0xff);
	gfLensFlareColour.g = (int8_t)((colour >> 8) & 0xff);
	gfLensFlareColour.r = (int8_t)((colour >> 16) & 0xff);
	// The load camera's seven are filled the same way (CORRECTED, log 1307: a coordinate or a room 0 that
	// flipeffect 528 had set was the script's again).
	gfLoadRoom = p[L_LOADCAM_ROOM];
	gfLoadCam.x = (int32_t)get32(p, L_LOADCAM);
	gfLoadCam.y = (int32_t)get32(p, L_LOADCAM + 4);
	gfLoadCam.z = (int32_t)get32(p, L_LOADCAM + 8);
	gfLoadTarget.x = (int32_t)get32(p, L_LOADCAM + 12);
	gfLoadTarget.y = (int32_t)get32(p, L_LOADCAM + 16);
	gfLoadTarget.z = (int32_t)get32(p, L_LOADCAM + 20);
	// cbCycleBegin's first frame writes the saved EarthQuake back (0x10016554).
	const int32_t bounce = (int32_t)get32(p, L_QUAKE_BOUNCE);
	if (bounce)
		camera.bounce = bounce;

	memset(&s, 0, sizeof(s));
	s.all_walls_climbable = p[L_ALL_WALLS] != 0;

	s.fade.flag = p[L_FADE_FLAG];
	s.fade.frames = get16(p, L_FADE_FRAMES);
	for (int32_t k = 0; k < AKYVMIX01_COLOUR_CYCLES; k++) {
		const CycleOffsets &o = CYCLES[k];
		AkyVMix01ColourCycle &c = s.cycles[k];
		c.flag = p[o.flag];
		c.mode = p[o.mode];
		for (int32_t i = 0; i < 3; i++) {
			c.from[i] = p[o.from + i];
			c.to[i] = p[o.to + i];
			c.now[i] = (int16_t)get16(p, o.now + 2 * i);
		}
		c.total = get16(p, o.total);
		c.speed = (int16_t)get16(p, o.speed);
		c.colour_id = (int16_t)get16(p, o.colour_id);
		c.step = get16(p, o.step);
		c.phase = p[o.phase];
	}

	// The progressive actions: the plugin's own records, of which the port runs seven kinds.
	bool sun_action = false;
	const int32_t n = progr_words >= 1 ? progr[0] : 0;
	int32_t other = 0;
	for (int32_t i = 0; i < n && i < AKY01_PROGR_MAX && 1 + (i + 1) * (AKY01_PROGR_SIZE / 2) <= progr_words; i++) {
		const uint16_t *r = progr + 1 + i * (AKY01_PROGR_SIZE / 2);
		if (r[0] == AXN_SUN_AXIS) {
			s.axis_running = true;   // of two (see NGAkyVMix01MoveSunAxis) the later one
			s.axis_step = r[3];
		} else if (r[0] == AXN_SUN && !sun_action) {
			sun_action = true;
			s.sun_running = true;
			s.sun_frames = r[2];
			s.sun_dx = (int16_t)r[4];
			s.sun_dz = (int16_t)r[5];
			s.sun_dy = (int16_t)r[6];
		} else if (r[0] == AXN_SUN_FADE) {
			s.fade.running = true;
			s.fade.counter = r[2];
		} else if (r[0] == AXN_SUN_PULSE || r[0] == AXN_LAYER1_PULSE || r[0] == AXN_LAYER2_PULSE) {
			AkyVMix01ColourCycle &c = s.cycles[r[0] == AXN_SUN_PULSE ? 0 : r[0] == AXN_LAYER1_PULSE ? 1 : 2];
			c.running = true;
			c.counter = r[2];
		} else if (r[0] == AXN_QUAKE && !s.quake_running) {
			s.quake_running = true;
			s.quake_frames_left = r[2] == 0xffff ? -1 : (int32_t)r[2];
		} else if (r[0] != 0 && r[0] != AXN_FLARE && r[0] != AXN_AIR && r[0] != AXN_TANK) {   // (those: NGReadAky01PluginData)
			other++;
		}
	}
	if (other) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
		      "AkyVMix01: the savegame holds %d progressive action(s) of flipeffects the port does not implement - not read", other);
	}
	s.axis_active = p[L_AXIS_ACTIVE] != 0 && s.axis_running;
	s.axis_speed = get16(p, L_AXIS_SPEED);
	s.axis_direction = p[L_AXIS_DIRECTION];
	s.axis_target = (int32_t)get32(p, L_AXIS_TARGET);
	// CORRECTED as in play (log 926): the plugin leaves 531's flag set when a move has run out, so
	// that every later 531 of the level is refused; a flag without its action is taken as off.
	s.sun_active = p[L_SUN_ACTIVE] != 0 && s.sun_running;

	s.quake_active = p[L_QUAKE_ACTIVE] != 0;
	s.quake_stop_sound = p[L_QUAKE_STOP] != 0;
	s.quake_sound_word = get16(p, L_QUAKE_SOUND);
	s.quake_duration = get16(p, L_QUAKE_SECONDS);
	s.quake_ended = p[L_QUAKE_ENDED] != 0;
	s.quake_intensity = (int16_t)get16(p, L_QUAKE_INTENSITY);

	s.invulnerable_item = p[L_INVULN_ON] ? aky01_item(get16(p, L_INVULN_ITEM)) : -1;
	s.infinite_ammo_item = p[L_BADDY_ON] ? aky01_item(get16(p, L_BADDY_ITEM)) : -1;
	s.rage_mode = (p[L_RAGE_MODE] == 1 || p[L_RAGE_MODE] == 2) ? p[L_RAGE_MODE] : 0;
	s.rage_item = s.rage_mode ? aky01_item(get16(p, L_RAGE_ITEM)) : -1;
	if (s.rage_item < 0)
		s.rage_mode = 0;
	s.rage_time = (int16_t)get16(p, L_RAGE_TIME);
	s.rage_counter = (int32_t)get32(p, L_RAGE_COUNTER);
	for (int32_t i = 0; i < PULSES; i++) {
		s.pulse_active[i] = p[L_PULSE + 7 * i] != 0;
		s.pulse_item[i] = (int16_t)get16(p, L_PULSE + 7 * i + 1);
		s.pulse_colour[i] = get32(p, L_PULSE + 7 * i + 3) & 0xffffff;
	}
	NGAkyVMix01SetPluginState(&s);

	// Flipeffects 555, 570 and 576 (log 1271). The port's own chunk 0x847B, where the save has it,
	// carries the same and more.
	AkyVMix01BlockPlace places[AKYVMIX01_BLOCK_PLACES];
	for (int32_t i = 0; i < AKYVMIX01_BLOCK_PLACES; i++) {
		places[i].seconds = (int16_t)get16(p, L_BLOCK + 4 * i);
		places[i].item = (int16_t)get16(p, L_BLOCK + 4 * i + 2);
		places[i].on = get16(p, L_BLOCK_ON + 2 * i);
		places[i].armed = p[L_BLOCK_ARMED + i];
	}
	NGAkyVMix01SetBlockPlaces(places);
	NGAkyVMix01SetPlatform((int16_t)get16(p, L_PLATFORM), p[L_PLATFORM_ON] == 1);
	// Flipeffects 558 - 563 (log 1298).
	AkyVMix01TrapState traps;
	memset(&traps, 0, sizeof(traps));
	for (int32_t i = 0; i < AKYVMIX01_TRAP_PLACES; i++) {
		traps.balls[i].on = p[L_BALL_ON + i];
		traps.balls[i].x = (int16_t)get16(p, L_BALL_X + 2 * i);
		traps.balls[i].z = (int16_t)get16(p, L_BALL_Z + 2 * i);
		traps.balls[i].item = (int16_t)get16(p, L_BALL_ITEM + 2 * i);
		traps.spikes[i].on = p[L_SPIKES + 6 * i];
		traps.spikes[i].item = (int16_t)get16(p, L_SPIKES + 6 * i + 1);
		traps.spikes[i].ticks = (int16_t)get16(p, L_SPIKES + 6 * i + 3);
		traps.spikes[i].done = p[L_SPIKES + 6 * i + 5];
	}
	traps.joby_speed = (int16_t)get16(p, L_JOBY_SPEED);
	traps.joby_speed_item = (int16_t)get16(p, L_JOBY_SPEED_ITEM);
	traps.joby_length = (int16_t)get16(p, L_JOBY_LENGTH);
	traps.joby_length_item = (int16_t)get16(p, L_JOBY_LENGTH_ITEM);
	traps.squishy.on = p[L_SQUISHY_ON];
	traps.squishy.counter = (int16_t)get16(p, L_SQUISHY_COUNTER);
	traps.squishy.seconds = (int16_t)get16(p, L_SQUISHY_SECONDS);
	traps.squishy.item = (int16_t)get16(p, L_SQUISHY_ITEM);
	NGAkyVMix01SetTraps(&traps);
	// Flipeffects 564, 566 - 569, 571 and 572 (log 1306). The counters are words the plugin reads with their sign; here without.
	AkyVMix01EffectState effects;
	memset(&effects, 0, sizeof(effects));
	for (int32_t i = 0; i < AKYVMIX01_EFFECT_PLACES; i++) {
		AkyVMix01SprinklerPlace &sp = effects.sprinklers[i];
		sp.on = p[L_SPRINKLER_ON + i];
		sp.shower = (int16_t)get16(p, L_SPRINKLER_SHOWER + 2 * i);
		sp.drip = (int16_t)get16(p, L_SPRINKLER_DRIP + 2 * i);
		sp.item = (int16_t)get16(p, L_SPRINKLER + 2 * i);
		sp.counter = get16(p, L_SPRINKLER_COUNTER + 2 * i);
		AkyVMix01EmitterPlace &f = effects.flames[i];
		const int32_t at = L_FLAMES + 7 * i, at2 = L_STEAMS + 6 * i;
		f.on = p[at];
		f.pause = p[at + 1];
		f.blow = p[at + 2];
		f.size = (int16_t)get16(p, at + 3);
		f.item = (int16_t)get16(p, at + 5);
		AkyVMix01EmitterPlace &s2 = effects.steams[i];
		s2.on = p[at2];
		s2.pause = p[at2 + 1];
		s2.size = (int16_t)get16(p, at2 + 2);
		s2.item = (int16_t)get16(p, at2 + 4);
	}
	effects.rope.on = p[L_ROPE_ON];
	effects.rope.item = (int16_t)get16(p, L_ROPE);
	effects.rope.seconds = (int16_t)get16(p, L_ROPE_SECONDS);
	effects.rope.state = p[L_ROPE_STATE];
	effects.floor_on = p[L_FLOOR];
	effects.floor_item = (int16_t)get16(p, L_FLOOR + 1);
	effects.mine.on = p[L_MINE_ON];
	effects.mine.counter = get16(p, L_MINE_COUNTER);
	effects.mine.seconds = (int16_t)get16(p, L_MINE_SECONDS);
	effects.mine.item = (int16_t)get16(p, L_MINE);
	effects.mine.flag = p[L_ITEMFLAG];
	effects.grenade.endless = p[L_GRENADE];
	effects.grenade.item = (int16_t)get16(p, L_GRENADE + 1);
	NGAkyVMix01SetEffects(&effects);
	// Flipeffects 544 - 557 on enemies (log 1301).
	AkyVMix01EnemyHold holds[AKYVMIX01_ENEMY_HOLDS];
	memset(holds, 0, sizeof(holds));
	for (int32_t i = 0; i < AKYVMIX01_ENEMY_HOLDS; i++) {
		holds[i].on = p[ENEMY_HOLDS[i].on];
		holds[i].item = (int16_t)get16(p, ENEMY_HOLDS[i].item);
		holds[i].value = ENEMY_HOLDS[i].value >= 0 ? (int16_t)get16(p, ENEMY_HOLDS[i].value) : 1;
		holds[i].armed = ENEMY_HOLDS[i].armed >= 0 ? p[ENEMY_HOLDS[i].armed] : 0;
	}
	NGAkyVMix01SetEnemyHolds(holds);
	// Flipeffects 534 and 536 (log 1302).
	AkyVMix01SwitchCount counts[AKYVMIX01_LARA_SETS] = {};
	AkyVMix01SlotChange slots[AKYVMIX01_LARA_SETS] = {};
	for (int32_t i = 0; i < AKYVMIX01_LARA_SETS; i++) {
		slots[i].item = (int16_t)get16(p, L_SLOTS + 5 * i);
		slots[i].on = p[L_SLOTS + 5 * i + 2];
		slots[i].slot = (int16_t)get16(p, L_SLOTS + 5 * i + 3);
		counts[i].item = (int16_t)get16(p, L_COUNTS + 4 * i);
		counts[i].anim_on = p[L_COUNTS + 4 * i + 2];
		counts[i].anim_off = p[L_COUNTS + 4 * i + 3];
		counts[i].on = p[L_COUNTS_ON + i];
		counts[i].count = (int16_t)get16(p, L_COUNTS_N + 2 * i);
		counts[i].at_end = true;   // at most one use is not counted that ends in the frame of the save
	}
	NGAkyVMix01SetLaraLevelState(counts, slots);
	if (p[L_SLOTFIELD_SET] == 1)
		NGAkyVMix01SetShatterSlot((int16_t)get16(p, L_SLOT), get32(p, L_SLOTFIELD));

	// The level's statistics (log 1305).
	AkyVMix01Statistics st = {};
	for (int32_t i = 0; i < 3; i++)
		st.level_packs[i] = (int16_t)get16(p, L_PACKS + 2 * i);
	st.level[0] = (int32_t)get32(p, L_STATS);
	st.level_start[0] = (int32_t)get32(p, L_STATS + 4);
	st.level[1] = p[L_STATS + 8];
	st.level_start[1] = p[L_STATS + 9];
	st.level[2] = aky01_shots_in(get32(p, L_STATS + 10));
	st.level_start[2] = aky01_shots_in(get32(p, L_STATS + 14));
	st.level[3] = (int32_t)get32(p, L_STATS + 18);
	st.level_start[3] = (int32_t)get32(p, L_STATS + 22);
	NGAkyVMix01SetLevelStatistics(&st);
	NGAkyVMix01SetLookForced(p[L_LOOK] == 1);

	NGAkyVMix01SetVehicleExit({p[L_VEHICLE + 2], (int16_t)get16(p, L_VEHICLE + 3), p[L_VEHICLE + 5]});
	bool unknown = false;
	for (const auto &r : AKY01_LOCAL_UNKNOWN)
		unknown = unknown || aky01_any(p, r[0], r[1]);
	if (unknown) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
		      "AkyVMix01: the savegame holds level state of flipeffects the port does not implement - not read");
	}
}

static void aky01_read_global(const uint8_t *p) {
	aky01_game_started = p[G_STATS_STARTED];
	AkyVMix01Statistics st = {};   // log 1305
	for (int32_t i = 0; i < 3; i++) {
		st.game_packs[i] = (int16_t)get16(p, G_PACKS + 2 * i);
		st.phase_packs[i] = (int16_t)get16(p, G_PHASE_PACKS + 2 * i);
		st.packs_on[i] = p[G_PHASE_ON + i] == 1;
	}
	for (int32_t i = 0; i < 4; i++)
		st.phase_on[i] = p[G_PHASE_ON + 3 + i] == 1;
	aky01_get_four(p, G_STATS, st.game);
	aky01_get_four(p, G_PHASE, st.phase);
	aky01_get_four(p, G_PHASE_START, st.phase_start);
	NGAkyVMix01SetGameStatistics(&st);
}

// Flipeffects 510, 515, 516 and 518 (log 1302) from the plugin's GLOBAL block and its actions; the port's own
// chunk 0x847B, where the save has it, says more. `global` NULL: a level's block, which has 515 alone.
static void aky01_read_lara(const uint8_t *global, const uint16_t *progr, int32_t progr_words) {
	AkyVMix01LaraState s;
	AkyVMix01SwitchCount counts[AKYVMIX01_LARA_SETS];
	AkyVMix01SlotChange slots[AKYVMIX01_LARA_SETS];
	NGAkyVMix01GetLaraEffects(&s, counts, slots);
	if (global) {
		const uint8_t state = global[G_TANK_STATE];
		s.tank_on = state == 1 || state == 3;
		s.tank_held = state == 3;
		s.tank_air = s.tank_held ? (int16_t)(get16(global, G_TANK_AIR) + 10) : lara.air;
		s.tank_saved = (int16_t)get16(global, G_TANK_SAVED);
		s.tank_saved_set = s.tank_on && s.tank_saved != 0;
		s.endless_dash = global[G_ENDLESS_DASH] == 1;
		s.flare_wait = 0;
	}
	const int32_t n = progr_words >= 1 ? progr[0] : 0;
	bool shown = false, countdown = false;
	for (int32_t i = 0; i < n && i < AKY01_PROGR_MAX && 1 + (i + 1) * (AKY01_PROGR_SIZE / 2) <= progr_words; i++) {
		const uint16_t *r = progr + 1 + i * (AKY01_PROGR_SIZE / 2);
		shown = shown || r[0] == AXN_SHOWN;
		countdown = countdown || r[0] == AXN_COUNTDOWN;
		if (r[0] == AXN_FLARE && global) {
			const int32_t wait = (int32_t)r[2] - (aky01_flare_lifetime() - 30);
			s.flare_wait = (int16_t)(wait > 0 && wait < 32768 ? wait : 0);
		} else if (r[0] == AXN_AIR) {
			const int16_t step = (int16_t)r[3];
			uint8_t way = 0;
			for (uint8_t w = 1; w <= 17 && !way; w++) {   // the first of its step: -1 half a minute, 1 a minute and a half
				if (NGAkyVMix01AirStep(w) == step)
					way = w;
			}
			if (way) {
				s.air_wanted = s.air_now = way;
				s.air_running = true;
				s.air_tick = 0;
				if (step == 1 || step == -1)
					NGLog(NG_LOG_TYPE_PRINT, "AkyVMix01: the savegame says that flipeffect 515 changed how long Lara's air lasts, not to what - %s",
					      step == 1 ? "a minute and a half" : "half a minute");
			}
		}
	}
	NGAkyVMix01SetLaraGameState(&s);
	if (global) {
		// The screen timer (log 1303). A flag without its action is one the plugin forgot: nothing runs.
		AkyVMix01TimerState t = {};
		if (shown && global[G_TIMER_PARTIAL] == 1) {
			t.mode = 2;
			t.shown = (int32_t)get32(global, G_TIMER_SHOWN);
			t.running = (int32_t)get32(global, G_TIMER_RUNNING);
		} else if (countdown) {
			t.mode = 1;
		}
		t.keep = global[G_TIMER_KEEP] == 1;
		t.kept = (int32_t)get32(global, G_TIMER_KEPT);
		t.kept_down = global[G_TIMER_KEPT_DOWN] == 1;
		NGAkyVMix01SetTimer(&t);
		NGAkyVMix01SetScarabEndless(get16(global, G_SCARAB_ENDLESS) == 1);
	}
}

bool NGReadAky01PluginData(const uint16_t *words, int32_t count, bool hub_block) {
	if (!NGAky01PluginDataWritable() || count < 1)
		return false;
	std::vector<NGPluginTokenRef> toks;
	if (!NGPluginParseTokens(words, count, toks))
		return false;
	bool ours = false;
	for (const NGPluginTokenRef &t : toks) {
		if (t.tag == 2 && t.bytes != AKY01_LOCAL_TOKEN)
			return false;
		if (t.tag == 3 && t.bytes != AKY01_GLOBAL_SIZE)
			return false;
		if (t.tag == 2 || t.tag == 3)
			ours = true;
	}
	if (!ours)
		return false;

	const uint16_t *progr = NULL;
	int32_t progr_words = 0;
	for (const NGPluginTokenRef &t : toks) {
		if (t.tag == 1) {
			progr = t.data;
			progr_words = t.bytes / 2;
		}
	}
	AkyVMix01PluginState s;
	memset(&s, 0, sizeof(s));
	bool local = false;
	const uint8_t *global = NULL;
	for (const NGPluginTokenRef &t : toks) {
		const uint8_t *p = (const uint8_t *)t.data;
		if (t.tag == 2) {
			aky01_read_local(p, progr, progr_words, s);
			local = true;
		} else if (t.tag == 3) {
			aky01_read_global(p);
			global = p;
		}
	}
	if (local || global)
		aky01_read_lara(global, progr, progr_words);
	const int32_t here = NGAky01PluginNumber();
	if (words[0] != here || T4P_GETENV("T4P_DEBUG_AKY01_SAVEDATA")) {
		NGLog(NG_LOG_TYPE_PRINT, "AkyVMix01: its data read from chunk 0x8046%s, plugin %u in the save (%d here)",
		      hub_block ? " of a hub block" : "", (uint32_t)words[0], here);
	}
	if (local && T4P_GETENV("T4P_DEBUG_AKY01_SAVEDATA")) {
		fprintf(stderr, "AKY01_SAVEDATA: read plugin %u%s; flare (%d, %d, %d) colour %02x%02x%02x, load camera room %u "
		        "(%d, %d, %d) -> (%d, %d, %d), bounce %d; walls %d; 524 %s%s direction %u speed %u step %u target %d; sun %s%s frames %u speed (%d, %d, %d); quake %s%s "
		        "frames %d intensity %d sound %04x stop %d ended %d; 542 item %d, 548 item %d, 554 mode %d item %d time %d "
		        "counter %d; places",
		        (uint32_t)words[0], hub_block ? " (hub block)" : "", gfLensFlare.x, gfLensFlare.y, gfLensFlare.z,
		        (uint8_t)gfLensFlareColour.r, (uint8_t)gfLensFlareColour.g, (uint8_t)gfLensFlareColour.b,
		        (uint32_t)gfLoadRoom, gfLoadCam.x, gfLoadCam.y, gfLoadCam.z, gfLoadTarget.x, gfLoadTarget.y,
		        gfLoadTarget.z, (int32_t)camera.bounce, s.all_walls_climbable ? 1 : 0, s.axis_active ? "on" : "off",
		        s.axis_running ? " running" : "", (uint32_t)s.axis_direction, (uint32_t)s.axis_speed, (uint32_t)s.axis_step,
		        s.axis_target, s.sun_active ? "on" : "off",
		        s.sun_running ? " running" : "", (uint32_t)s.sun_frames, s.sun_dx, s.sun_dy, s.sun_dz,
		        s.quake_active ? "on" : "off", s.quake_running ? " running" : "", s.quake_frames_left, s.quake_intensity,
		        (uint32_t)s.quake_sound_word, s.quake_stop_sound ? 1 : 0, s.quake_ended ? 1 : 0, s.invulnerable_item,
		        s.infinite_ammo_item, s.rage_mode, s.rage_item, (int32_t)s.rage_time, s.rage_counter);
		for (int32_t i = 0; i < PULSES; i++)
			fprintf(stderr, " %d:%s item %d %06x", i + 1, s.pulse_active[i] ? "ON" : "off", (int32_t)s.pulse_item[i],
			        s.pulse_colour[i]);
		fprintf(stderr, "\n");
		fflush(stderr);
	}
	return true;
}

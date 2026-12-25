#include "../../tomb4/pch.h"
#include "trng_standby.h"
#include "trng.h"
#include "trng_script_parser.h"
#include "trng_extra_state.h"
#include "../control.h"
#include "../camera.h"
#include "../gameflow.h"
#include "../effect2.h"
#include "../lara.h"
#include "../../specific/audio.h"
#include "../../specific/input.h"
#include "../../specific/3dmath.h"
#include "../../specific/function_stubs.h"
#include "../savegame.h"
#include "trng_triggergroup.h"

// See trng_standby.h. Routines of Tomb_NextGeneration.dll 1.3.0.7: parse
// 0x1006EB36, load 0x1005E62D, start 0x1005DA36, run 0x1005E0F8, stop
// 0x1005E734, idle tick 0x1005FC80, cramped test 0x1005D871, flip 346
// 0x100A5DA8. Nothing of it is saved in a savegame: TRNG ends a running
// stand-by just before it writes one (0x100CA62E), and so does the port.
//
// Log 1224 read all of them again and ran every path (only the plain matrix of
// Easter Gardens had ever run). Where TRNG is followed in something odd, the
// line says so; two errors of TRNG are corrected (the VAngle default and
// FLIP_SPEED with a negative speed - the port's rulings).
//
// WHEN: the start and the stop are decided at the end of a frame (FineCiclo);
// the step itself runs at TRNG's patch 0xC9 inside CalculateCamera
// (0x100CD65D, exe 0x444088). So a frame without that routine - a fly-by - or
// with the binoculars up does not step: the text, the frozen clocks and
// flipeffect 346's seconds all wait.

#define FSB_DISABLE_ON_CRAMPED_SPACE 0x0001
#define FSB_DISABLE_ON_COMBAT        0x0002
#define FSB_EXIT_ON_ATTACK           0x0004
#define FSB_FLIP_DISTANCE            0x0008
#define FSB_FLIP_V_ANGLE             0x0010
#define FSB_FLIP_H_ORIENT            0x0020
#define FSB_FLIP_SPEED               0x0040
#define FSB_FREEZE_ENEMIES           0x0080
#define FSB_FREEZE_LARA              0x0100
#define FSB_OVERLAP_AUDIO            0x0200
#define FSB_IMMEDIATE                0x0400

#define TSB_NO_CHANGE_CAMERA 0
#define TSB_MATRIX           1
#define TSB_PORTRAIT         2
#define TSB_PANORAMA         3

#define NG_MAX_STANDBY_RECORDS 50

struct NG_STANDBY_RECORD {
	bool set;
	int32_t id;
	int32_t type;
	int32_t wait_frames;
	int32_t flags;
	int32_t text;        // NG string id (0x8000-flagged), or -1
	int32_t num_texts;   // 0 = no text
	int32_t track;       // -1 = none
	int32_t v_angle;
	int32_t speed;
	int32_t distance;
	int32_t tg_begin;    // -1 = none
	int32_t tg_end;
};

static NG_STANDBY_RECORD ng_sb_records[MAX_NG_LEVELS][NG_MAX_STANDBY_RECORDS];

static struct {
	bool armed, running, forced;
	uint32_t frames;         // wait time, or the remaining duration when forced
	NG_STANDBY_RECORD rec;
	int32_t idle;
	int32_t last_hp;

	// camera (TRNG's shorts: the sums wrap where its do)
	int16_t dist, v, h, cam_speed;
	int16_t dmin, dmax, dstep, vmin, vmax, vstep;
	uint16_t hmin, hmax;     // TSB_PORTRAIT only
	int16_t speed, smin, smax, sstep;
	bool first_frame;

	// saved / frozen
	uint32_t saved_disabled_input;
	bool freeze_enemies;
	int16_t frozen_flare_age;
	int16_t frozen_air;
	uint32_t frozen_game_timer;
	int32_t frozen_level_timer;
	int32_t frozen_global_counter;

	// audio: channel 0 saved for the restore (TRNG's audio-state push/pop)
	NGSuspendedMusic audio;

	// text
	int32_t text_index;
	uint32_t text_since;     // the game counter when this string came
	int32_t text_made;       // the string this frame's step printed, -1 none
	int32_t text_shown;      // ... and what the frame draws
} sb;

static bool SB_Trace() {
	return T4P_GETENV("T4P_DEBUG_STANDBY") != nullptr;
}

static int32_t SB_Word(uint16_t w) {
	return (int16_t)w;
}

void NGStandbyRegister(int32_t level, const uint16_t *words) {
	if (level < 0 || level >= MAX_NG_LEVELS)
		return;
	for (int32_t i = 0; i < NG_MAX_STANDBY_RECORDS; i++) {
		NG_STANDBY_RECORD &r = ng_sb_records[level][i];
		if (r.set && r.id != words[0])
			continue;
		r.set = true;
		r.id = words[0];
		r.type = words[1];
		r.wait_frames = words[2] * 30;
		r.flags = words[3] == 0xffff ? 0 : words[3];
		r.text = words[4] == 0xffff ? -1 : words[4];
		r.num_texts = r.text == -1 ? 0 : words[5];   // IGNORE stays 65535, as in TRNG: the strings after Text follow
		r.track = SB_Word(words[6]);
		// The default of TRNG's source, 15 degrees above Lara. TRNG itself never
		// sets it: 0x1006ECEE compares the word zero-extended with -1, so IGNORE
		// stays -1, level with her. Corrected (the port's ruling, log 1224).
		r.v_angle = words[7] == 0xffff ? -2730 : SB_Word(words[7]);
		r.speed = SB_Word(words[8]);       // no default in TRNG: IGNORE stays 0xFFFF
		r.distance = SB_Word(words[9]);
		r.tg_begin = SB_Word(words[10]);
		r.tg_end = SB_Word(words[11]);
		NGLog(NG_LOG_TYPE_PRINT, "StandBy=%d (level %d): type %d after %d s, flags 0x%04x, text 0x%x x%d, track %d, V %d, speed %d, distance %d",
		      r.id, level, r.type, words[2], r.flags, r.text, r.num_texts, r.track, r.v_angle, r.speed, r.distance);
		return;
	}
}

static const NG_STANDBY_RECORD *SB_Find(int32_t id) {
	if (gfCurrentLevel >= MAX_NG_LEVELS)
		return nullptr;
	for (int32_t i = 0; i < NG_MAX_STANDBY_RECORDS; i++) {
		const NG_STANDBY_RECORD &r = ng_sb_records[gfCurrentLevel][i];
		if (r.set && r.id == id)
			return &r;
	}
	return nullptr;
}

// Load record `id` into the runtime state and arm it (0x1005E62D).
static bool SB_Load(int32_t id) {
	const NG_STANDBY_RECORD *r = SB_Find(id);
	if (!r)
		return false;
	sb.rec = *r;
	sb.frames = r->wait_frames;
	sb.forced = false;
	sb.armed = true;
	return true;
}

// 0x1005D871: is Lara somewhere the camera cannot circle? Eight directions 45
// degrees apart, probed at 1024 (and 2048 for a distance over 1600): a floor
// more than 512 above Lara's own (a wall reads NO_HEIGHT) or a ceiling lower
// than 2048 above it.
static bool SB_Cramped() {
	const int32_t passes = sb.rec.distance > 1600 ? 2 : 1;
	for (int32_t i = 0; i < 8; i++) {
		const int16_t ang = (int16_t)(i * 0x2000);
		const int32_t dx = (BLOCK_SIZE * phd_sin(ang)) >> W2V_SHIFT;
		const int32_t dz = (BLOCK_SIZE * phd_cos(ang)) >> W2V_SHIFT;
		for (int32_t p = 1; p <= passes; p++) {
			const int32_t x = lara_item->pos.x_pos + dx * p;
			const int32_t z = lara_item->pos.z_pos + dz * p;
			const int32_t y = lara_item->pos.y_pos;
			int16_t room = lara_item->room_number;
			FLOOR_INFO *floor = GetFloor(x, y, z, &room);
			const int32_t h = GetHeight(floor, x, y, z);
			const int32_t c = GetCeiling(floor, x, y, z);
			if (h == NO_HEIGHT || h < lara_item->floor - 512 || c > lara_item->floor - 2048) {
				if (SB_Trace() && sb.idle % 30 == 0) {
					fprintf(stderr, "STANDBY: gc=%u cramped: direction %d, %d sector(s) away: floor %d, ceiling %d, Lara's floor %d\n",
					        (uint32_t)GlobalCounter, i, p, h, c, (int32_t)lara_item->floor);
					fflush(stderr);
				}
				return true;
			}
		}
	}
	return false;
}

// The record's music. TRNG's push 0x1002238F and pop 0x10022470, the diary's: every
// channel and every sound effect stops, the track loops on the first channel, and what
// played there comes back where it was (log 940); with FSB_OVERLAP_AUDIO the track takes
// the second channel and the rest plays on. Either way TRNG loses what the second channel
// played; here it goes on too (the port's ruling, log 1235), and so does a
// track that the level itself starts during the stand-by.
static void SB_AudioStart(const NG_STANDBY_RECORD &r) {
	if (r.flags & FSB_OVERLAP_AUDIO) {
		S_NGMusicSuspend(&sb.audio, NG_MUSIC_SECOND_CHANNEL);
		S_CDPlayExt((uint8_t)r.track, 1, true, false);
	} else {
		S_NGMusicSuspend(&sb.audio, NG_MUSIC_BOTH_CHANNELS);
		S_CDPlay(r.track, 1);
	}
}

static void SB_AudioStop(const NG_STANDBY_RECORD &r) {
	S_NGMusicResume(&sb.audio, (r.flags & FSB_OVERLAP_AUDIO) ? 1 : 0, r.track);
}

// 0x1005DA36. False = refused (it is retried every frame by the idle tick).
static bool SB_Start() {
	const NG_STANDBY_RECORD &r = sb.rec;
	// The exe's ModeCameraNow (0x7FE724), the type the last frame's camera used:
	// camera.type is back at CHASE_CAMERA at the end of every frame, and tested
	// here until log 1224 - so drawn weapons never held a stand-by off.
	if ((r.flags & FSB_DISABLE_ON_COMBAT) && camera.old_type == COMBAT_CAMERA) {
		if (SB_Trace() && sb.idle % 30 == 0) {
			fprintf(stderr, "STANDBY: gc=%u not while the combat camera is on\n", (uint32_t)GlobalCounter);
			fflush(stderr);
		}
		return false;
	}
	if ((r.flags & FSB_DISABLE_ON_CRAMPED_SPACE) && SB_Cramped())
		return false;

	sb.saved_disabled_input = NGGetDisabledInput();
	sb.frozen_flare_age = lara.flare_age;             // 0x80DEE6
	sb.frozen_air = lara.air;                         // 0x80DED6
	sb.frozen_game_timer = GameTimer;                 // 0x7FD138
	sb.frozen_level_timer = savegame.Level.Timer;     // 0x7F7746
	sb.frozen_global_counter = GlobalCounter;         // 0x4BF2D2

	if (r.type != TSB_NO_CHANGE_CAMERA) {
		int32_t flags = r.flags;
		const int32_t D = r.distance, V = r.v_angle, S = r.speed;

		sb.dist = (int16_t)NGGetChaseCameraDistance();
		sb.v = (int16_t)NGGetChaseCameraVerticalOrientation();
		sb.h = (int16_t)NGGetChaseCameraHorizontalOrientation();
		sb.cam_speed = (int16_t)NGGetCameraSpeed();

		if (r.type == TSB_PANORAMA)
			flags |= FSB_FLIP_DISTANCE | FSB_FLIP_V_ANGLE | FSB_FLIP_SPEED;
		sb.rec.flags = flags;

		if (r.type == TSB_PANORAMA) {
			sb.dmax = (int16_t)D; sb.dmin = 400;
			sb.vmax = (int16_t)V; sb.vmin = -10000;
		} else {
			sb.dmax = (int16_t)((flags & FSB_FLIP_DISTANCE) ? D + (D >> 1) : D);
			sb.dmin = (int16_t)((flags & FSB_FLIP_DISTANCE) ? D - (D >> 1) : D);
			sb.vmax = (int16_t)((flags & FSB_FLIP_V_ANGLE) ? V + 0x2000 : V);
			sb.vmin = (int16_t)((flags & FSB_FLIP_V_ANGLE) ? V - 0x2000 : V);
		}
		sb.hmax = (flags & FSB_FLIP_H_ORIENT) ? 0xB000 : 0x7FFF;
		sb.hmin = (flags & FSB_FLIP_H_ORIENT) ? 0x5000 : 0x7FFF;
		const int32_t s1 = r.type == TSB_PORTRAIT ? 0 : S - (S >> 1);
		const int32_t s2 = r.type == TSB_PORTRAIT ? S : S + (S >> 1);
		// TRNG takes s1 as the lower limit whatever the sign of S, so with a
		// negative speed the two are the wrong way round and the speed sticks at
		// s1. Corrected (the port's ruling, log 1224); S above 0 is TRNG's.
		sb.smin = (int16_t)(s1 < s2 ? s1 : s2);
		sb.smax = (int16_t)(s1 < s2 ? s2 : s1);
		sb.speed = (int16_t)S;
		sb.sstep = r.type == TSB_PANORAMA ? (int16_t)((GetRandomControl() & 0xF) - 7) : 4;
		sb.dstep = D > sb.dist ? 4 : -4;   // equal: -4 (0x1005DE71), so FLIP_DISTANCE starts inwards
		sb.vstep = V > sb.v ? 0x40 : (V < sb.v ? -0x40 : 0);

		if (flags & FSB_IMMEDIATE) {
			sb.cam_speed = 1;
			sb.dist = (int16_t)D;
			sb.v = (int16_t)V;
			if (r.type == TSB_PORTRAIT)
				sb.h = 0x7FFF;
		}
	}

	sb.freeze_enemies = (r.flags & FSB_FREEZE_ENEMIES) != 0;
	if (r.flags & FSB_FREEZE_LARA)
		NGSetDisabledInput((uint32_t)IN_ALL);

	if (r.track != -1)
		SB_AudioStart(r);

	sb.text_index = 0;
	sb.text_since = (uint32_t)ng_game_counter;
	sb.first_frame = true;
	sb.running = true;

	NGLog(NG_LOG_TYPE_PRINT, "StandBy %d started (type %d)", r.id, r.type);
	if (SB_Trace()) {
		fprintf(stderr, "STANDBY: start id=%d type=%d flags=%#x from dist=%d v=%d h=%d camspeed=%d turn=%d(%+d) gc=%u timers=%d/%u air=%d game=%u\n",
		        r.id, r.type, (uint32_t)r.flags, sb.dist, sb.v, sb.h, sb.cam_speed, sb.speed, sb.sstep, (uint32_t)GlobalCounter,
		        (int32_t)savegame.Level.Timer, (uint32_t)GameTimer, (int32_t)lara.air, (uint32_t)ng_game_counter);
		fflush(stderr);
	}
	if (r.tg_begin >= 0)
		NGTriggerGroupFunction((uint32_t)r.tg_begin, TRIGGER_GROUP_EXECUTION_MULTIPLE);
	return true;
}

// 0x1005E734.
static void SB_Stop() {
	if (!sb.running)
		return;
	const NG_STANDBY_RECORD r = sb.rec;
	sb.running = false;
	sb.freeze_enemies = false;
	NGSetDisabledInput(sb.saved_disabled_input);
	sb.idle = 0;

	if (r.track != -1)
		SB_AudioStop(r);

	NGLog(NG_LOG_TYPE_PRINT, "StandBy %d stopped", r.id);
	if (r.tg_end >= 0)
		NGTriggerGroupFunction((uint32_t)r.tg_end, TRIGGER_GROUP_EXECUTION_MULTIPLE);

	// The end group may have started another one with flipeffect 346. (TRNG loads
	// record 1 over it then and leaves its key lock and its freeze for good.)
	if (sb.running)
		return;

	// A flipeffect-346 stand-by gives way to the level's automatic one again.
	if (r.id != 1 && !SB_Load(1))
		sb.armed = false;
}

// 0x1005E0F8, once a frame while running, at patch 0xC9 in CalculateCamera.
static void SB_Run() {
	const NG_STANDBY_RECORD &r = sb.rec;

	if (r.type != TSB_NO_CHANGE_CAMERA) {
		if (r.type == TSB_PORTRAIT) {
			// Only the end the camera moves towards is tested, unsigned: from
			// behind Lara (0) it glides round to her face (0x7FFF) and stays, or
			// with FLIP_H_ORIENT swings between the two limits.
			uint16_t h = (uint16_t)(sb.h + sb.speed);
			bool reached = false;
			if (sb.speed > 0) {
				if (h > sb.hmax) {
					h = sb.hmax;
					reached = true;
				}
			} else if (h < sb.hmin) {
				h = sb.hmin;
				reached = true;
			}
			sb.h = (int16_t)h;
			if (reached && (r.flags & FSB_FLIP_H_ORIENT))
				sb.speed = -sb.speed;
		} else {
			sb.h = (int16_t)(sb.h + sb.speed);
		}

		if (r.type == TSB_PANORAMA) {
			const int16_t vmag = (int16_t)(abs(sb.v) >> 6 < 0x40 ? 0x40 : abs(sb.v) >> 6);
			const int16_t dmag = (int16_t)(abs(sb.dist) >> 7 < 6 ? 6 : abs(sb.dist) >> 7);
			sb.vstep = sb.vstep < 0 ? -vmag : vmag;
			sb.dstep = sb.dstep < 0 ? -dmag : dmag;
		}

		if (sb.vstep != 0) {
			sb.v = (int16_t)(sb.v + sb.vstep);
			if (sb.v > sb.vmax) {
				sb.vstep = -sb.vstep;
				sb.v = sb.vmax;
			}
			if (sb.v < sb.vmin) {
				sb.vstep = -sb.vstep;
				sb.v = sb.vmin;
			}
		}

		sb.dist = (int16_t)(sb.dist + sb.dstep);
		bool reached = false;
		if (sb.dist > sb.dmax) {
			sb.dist = sb.dmax;
			reached = true;
		}
		if (sb.dist < sb.dmin) {
			sb.dist = sb.dmin;
			reached = true;
		}
		if (reached)
			sb.dstep = -sb.dstep;

		// FSB_IMMEDIATE's speed 1 - the camera jumps - lasts one frame.
		if (!sb.first_frame && sb.cam_speed == 1)
			sb.cam_speed = 10;

		// Not clamped: past a limit only the step turns.
		if (r.flags & FSB_FLIP_SPEED) {
			sb.speed = (int16_t)(sb.speed + sb.sstep);
			if (sb.speed >= sb.smax)
				sb.sstep = -4;
			if (sb.speed <= sb.smin)
				sb.sstep = 4;
		}
	}

	// What the stand-by freezes is written back every frame: the level's screen
	// timer, the air, the flare's age, the game's time and - until log 1224 the
	// port held `wibble` in its place - the frame counter 0x4BF2D2 (GlobalCounter),
	// which the frame's head counts up by one again.
	savegame.Level.Timer = sb.frozen_level_timer;
	lara.air = sb.frozen_air;
	lara.flare_age = sb.frozen_flare_age;
	GameTimer = sb.frozen_game_timer;
	GlobalCounter = sb.frozen_global_counter;

	if (r.num_texts > 0) {
		if ((uint32_t)ng_game_counter - sb.text_since > 120) {
			sb.text_since = (uint32_t)ng_game_counter;
			if (++sb.text_index >= r.num_texts)
				sb.text_index = 0;
		}
		sb.text_made = (((r.text & 0x7FFF) + sb.text_index) & 0x7FFF) | 0x8000;
	}

	if (SB_Trace()) {
		static int32_t dbg_steps = 0;
		dbg_steps = sb.first_frame ? 0 : dbg_steps + 1;
		if (dbg_steps < 4 || dbg_steps % 15 == 0 || atoi(T4P_GETENV("T4P_DEBUG_STANDBY")) >= 2) {
			fprintf(stderr, "STANDBY: step %d game=%u gc=%u id=%d dist=%d(%+d) v=%d(%+d) h=%u turn=%d(%+d) camspeed=%d air=%d timer=%u/%u flare=%d text=%#x left=%d keys=%#x\n",
			        dbg_steps, (uint32_t)ng_game_counter, (uint32_t)GlobalCounter, r.id, sb.dist, sb.dstep, sb.v, sb.vstep, (uint32_t)(uint16_t)sb.h,
			        sb.speed, sb.sstep, sb.cam_speed, (int32_t)lara.air, (uint32_t)savegame.Level.Timer, (uint32_t)GameTimer, (int32_t)lara.flare_age,
			        r.num_texts > 0 ? (uint32_t)sb.text_made : 0u, sb.forced ? (int32_t)sb.frames : -1, NGGetDisabledInput());
			fflush(stderr);
		}
	}

	sb.first_frame = false;

	// (E) = 0 starts the count at 0: it wraps and never ends (0x1005E5FA).
	if (sb.forced && --sb.frames == 0)
		SB_Stop();
}

void NGStandbyCameraFrame() {
	if (sb.running)
		SB_Run();
}

// A level's start, also behind a savegame: TRNG's script reader simply forgets
// the old state - no end group, no music, no key lock put back (those belong to
// the level that is gone). Until log 1224 the port stopped the old level's
// stand-by here, in the new level.
void NGStandbyLevelStart() {
	memset(&sb, 0, sizeof(sb));
	sb.text_made = -1;
	sb.text_shown = -1;
	SB_Load(1);
	sb.last_hp = lara_item ? lara_item->hit_points : 0;
}

// Before a savegame is written (TRNG's PrimaSalvaSaveGame, 0x100CA62E): the save
// must not hold the stand-by's music, key lock or freeze.
void NGStandbyBeforeSave() {
	SB_Stop();
}

// Lara leaves the level. The key mask is one of the things TRNG lets her take
// along (KeysToStop in DatiVarLara, UnisciDatiVariabili), so there - by the
// source - a stand-by with FSB_FREEZE_LARA running at that moment locks every
// key in the NEXT level for good. An error; the lock comes off first here.
void NGStandbyLeaveLevel() {
	if (!sb.running)
		return;
	NGSetDisabledInput(sb.saved_disabled_input);
	sb.running = false;
	sb.freeze_enemies = false;
	sb.armed = false;
}

void NGStandbyUpdate() {
	if (!lara_item)
		return;

	// A string printed by this frame's step stays for this frame's picture.
	sb.text_shown = sb.text_made;
	sb.text_made = -1;

	// 0x1005FC80: the idle clock restarts on any game command (after the level's
	// key masking; a full key lock counts as activity), on any movement of
	// Lara, and - with FSB_EXIT_ON_ATTACK - on a change of her hit points. So an
	// AUTOMATIC stand-by with FSB_FREEZE_LARA ends on its second frame and waits
	// again; the manual keeps that flag for flipeffect 346.
	const uint32_t disabled = NGGetBlockedInputNow();
	bool activity = NGValidateAgainstBlockedInput(raw_input_this_frame) != 0 || disabled == (uint32_t)IN_ALL ||
	                lara_item->speed != 0 || lara_item->fallspeed != 0;
	if (sb.armed && (sb.rec.flags & FSB_EXIT_ON_ATTACK) && lara_item->hit_points != sb.last_hp)
		activity = true;
	sb.last_hp = lara_item->hit_points;

	sb.idle = activity ? 0 : sb.idle + 1;

	if (sb.armed) {
		if ((uint32_t)sb.idle >= sb.frames) {
			if (!sb.running)
				SB_Start();
		} else if (sb.running && !sb.forced) {
			SB_Stop();
		}
	}
}

// TRNG prints the string as any text with the current settings (0x100754C4:
// colour, position, size, and the blink bit of the print block as they are now).
void NGStandbyDraw() {
	if (sb.text_shown < 0)
		return;
	const char *text = NGGetString((int16_t)sb.text_shown);
	if (!text || !*text)
		return;
	const NG_PRINT_STYLE style = NGCurrentPrintStyle();
	if (!NGTextBlinkHidden(NULL, style.blink))
		NGDrawPrintStringText(text, style);
}

void NGStandbyFlipEffect(int32_t id, int32_t seconds) {
	if (sb.running && sb.rec.id == id)
		return;
	if (sb.running)
		SB_Stop();
	if (!SB_Find(id)) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 346: missing StandBy= with ID=%d", id);
		return;
	}
	SB_Load(id);
	// The DLL starts first and sets the forced duration after; a refused start
	// leaves the record armed with the duration as its wait.
	SB_Start();
	sb.forced = true;
	sb.frames = (uint32_t)seconds * 30;
}

bool NGStandbyCameraActive() {
	return sb.running && sb.rec.type != TSB_NO_CHANGE_CAMERA;
}

int32_t NGStandbyCameraDistance() { return sb.dist; }
int32_t NGStandbyCameraVOrient() { return sb.v; }
int32_t NGStandbyCameraHOrient() { return sb.h; }
int32_t NGStandbyCameraSpeed() { return sb.cam_speed; }

uint32_t NGStandbyIdleFrames() {
	return (uint32_t)sb.idle;
}

// 0x100CCDCA, the first thing TRNG's patch 0xB0 does in every CalculateSpotCams:
// `last game command = now` (0x10057F55, Paolone's ImpostaTempoUltimoComando -
// "... or when a fly-by has just ended"). In every shipped build (log 1020).
// So the time of a fly-by never counts as idle: a StandBy= starts its whole
// wait after it, and ENV_PLAYER_IS_SLEEPING is false from its second frame on -
// an idle fly-by's own group runs ONCE, not on every frame of the flight.
void NGStandbyFlybyFrame() {
	sb.idle = 0;
}

bool NGStandbyFreezesEnemies() {
	return sb.running && sb.freeze_enemies;
}

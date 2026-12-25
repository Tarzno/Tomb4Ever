#include "../../tomb4/pch.h"

#include "trng.h"
#include "trng_progressive_action.h"
#include "trng_anim_texture.h"   // AZ_TEXTURE_SEQUENCE, log 1193

#include "../../specific/function_stubs.h"
#include "../../specific/file.h"
#include "../../tomb4/mod_config.h"
#include "../../tomb4/tomb4plus/t4plus_items.h"
#include "trng_extra_state.h"
#include "../../specific/3dmath.h"   // LevelFogStart / LevelFogEnd - AZ_CHANGE_FOG_DENSITY
#include "trng_weather.h"            // NGSetFogStart - the same
#include "../../specific/polyinsert.h" // IsVolumetric - the record dies under fog bulbs
#include "../control.h"
#include "trng_action.h"
#include "trng_vehicle_collision.h"   // NGPushAwayTick
#include "trng_triggergroup.h"
#include "trng_scale_item.h"   // AZ_SCALE_MOV_ITEM
#include "trng_transform.h"    // AZ_TRANSFORM_ITEM
#include "trng_script_parser.h"   // NGGetString - AZ_CHAIN_TEXTS
#include "../objects/creatures/harpy.h"
#include "../sound.h"   // AZ_SOUND_SAMPLE
#include "../../specific/audio.h"   // AZ_PLAY_CD_RESTORE
#include "../../specific/trng_background.h"   // AZ_CROSS_FADE_IMAGE
#include "../lara.h"
#include "../laraflar.h"   // DoFlareLight - AZ_SHOW_FLARE_LIGHT
#include "../gameflow.h"   // gfCurrentLevel - the hide-screen trace
#include "../savegame.h"   // savegame.Level.Timer - AZ_FREEZE_ALL
#include "../objects.h"
#include "../camera.h"   // AZ_CAMERA_AXIS; number_cameras is file.h's
#include "../tomb4fx.h"   // FadeScreenHeight - AZ_CURTAIN_FADE_EFFECT
#include "trng_demo.h"
#include "trng_fmv.h"
#include "../../specific/LoadSave.h"   // MonoScreenOn
#include "../../tomb4/tomb4plus/t4plus_mirror.h"   // AZ_BLINK_MIRROR

NGProgressiveAction progressive_actions[NG_MAX_PROGRESSIVE_ACTIONS];
int32_t progressive_action_count = 0;

// The record handed out is always zeroed. A slot is "free" when its type is
// AZ_NONE and nothing else about it is reset when it is freed, so a recycled
// slot - and a first-time one after a level change, since only the count is
// reset - used to come back with the previous user's item, duration and
// arguments; callers that fill in only the fields they need then ran on the
// rest (seen in a real save, log 709: a free record still naming an item).
NGProgressiveAction *NGCreateProgressiveAction() {
	NGProgressiveAction *record = nullptr;
	for (int32_t i = 0; i < progressive_action_count; i++) {
		if (progressive_actions[i].type == AZ_NONE) {
			record = &progressive_actions[i];
			break;
		}
	}
	if (!record) {
		if (progressive_action_count >= NG_MAX_PROGRESSIVE_ACTIONS) {
			NGLog(NG_LOG_TYPE_ERROR, "Progressive action count has overflown");
			return nullptr;
		}
		record = &progressive_actions[progressive_action_count++];
	}

	*record = NGProgressiveAction();
	record->type = AZ_NONE;
	return record;
}


// The chain of texts (log 1249; TRNG 1.3.1.0 only: flipeffects 432 / 433 at 0x100af89d, the
// tick at 0x1004ef9f, the same in Paolone's source). Its record: +2 the next string, +4 the
// frames until it is due, +6 the frames each letter is worth - the (E) of the trigger.
// Nothing stops a chain, and started again it runs a second time beside itself, as there.
void NGChainTextsStart(uint16_t first_string, uint8_t frames_per_letter) {
	NGProgressiveAction *record = NGCreateProgressiveAction();
	if (!record)
		return;
	record->type = AZ_CHAIN_TEXTS;
	record->item_index = (int16_t)first_string;
	record->duration = 1;
	record->argument1_u16 = frames_per_letter;
}

// The turned camera (log 1250; TRNG 1.3.1.0 only: 426 - 428 at 0x100af4be, 429 at 0x100af670, 430 / 431 at
// 0x100af787, the ticks at 0x1004f1f2 and 0x1004f2fe, the same in Paolone's source). One record at a time: a
// new trigger takes the place of the turn or the sway that runs.
//   67, a turn:  +4 the frames left, +8 the step a frame, +10 the angle at the end
//   68, a sway:  +4 the flipeffect (431 shakes), +8 the step with its sign, +10 / +12 the two limits
// Corrected by the port's ruling, errors of TRNG: 429 counter-clockwise steps by -1 (its i = -1 was to be
// -i), so the circle is not seen; 426 / 428 keep the whole turn in 16 bits, so more than half a turn went the
// short way the other way round and 360 degrees nowhere; a turn or reset in under 2 frames left the running
// record alone, which went on turning the camera.
static int16_t ng_camera_turn = 0;
static int32_t dbg_camera_shake_random = -1;
static bool dbg_camera_sway_held = false;

int16_t NGGetCameraTurn() {
	return ng_camera_turn;
}

void NGSetCameraTurn(int16_t angle) {
	ng_camera_turn = angle;
}

static NGProgressiveAction *NGFindCameraTurnRecord() {
	for (int32_t i = 0; i < progressive_action_count; i++) {
		if (progressive_actions[i].type == AZ_TURN_CAMERA || progressive_actions[i].type == AZ_RIPPLING_CAMERA)
			return &progressive_actions[i];
	}
	return nullptr;
}

void NGCameraTurnFlipeffect(int32_t number, uint8_t amount, uint8_t e) {
	const bool sway = number == 430 || number == 431;
	if ((sway && e == 0) || (number == 429 && amount == 0)) {
		// TRNG divides by it.
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect %d: a time of 0 frames", number);
		return;
	}

	int32_t frames = e, whole = 0, end = ng_camera_turn, limit = 0;
	switch (number) {
		case 426: whole = amount * 2 * 182; end += whole; break;
		case 428: whole = -(amount * 2 * 182); end += whole; break;
		case 427: whole = -ng_camera_turn; end = 0; frames = amount; break;
		case 429: whole = e == 1 ? -65536 : 65536; frames = amount; break;
		default:
			// Half a turn to each side is all a 16-bit angle holds.
			limit = amount * 182;
			if (limit > 32767)
				limit = 32767;
			break;
	}

	NGProgressiveAction *record = NGFindCameraTurnRecord();
	if (!sway && number != 429 && frames < 2) {
		if (record)
			record->type = AZ_NONE;
		ng_camera_turn = (int16_t)end;
		return;
	}

	if (!record)
		record = NGCreateProgressiveAction();
	if (!record)
		return;
	*record = NGProgressiveAction();
	if (sway) {
		record->type = AZ_RIPPLING_CAMERA;
		record->duration = (uint16_t)number;
		record->argument2_s16[0] = (int16_t)(limit / e);
		record->argument2_s16[1] = (int16_t)-limit;
		record->argument2_s16[2] = (int16_t)limit;
	} else {
		record->type = AZ_TURN_CAMERA;
		record->duration = (uint16_t)frames;
		record->argument2_s16[0] = (int16_t)(whole / frames);
		record->argument2_s16[1] = (int16_t)end;
	}
}

static void NGCameraTurnTick(NGProgressiveAction *record) {
	ng_camera_turn = (int16_t)(ng_camera_turn + record->argument2_s16[0]);
	if (record->duration <= 1) {
		ng_camera_turn = record->argument2_s16[1];
		record->type = AZ_NONE;
		return;
	}
	record->duration--;
}

static void NGCameraSwayTick(NGProgressiveAction *record) {
	const int32_t pace = record->argument2_s16[0];
	int32_t step = pace;
	if (record->duration == 431 && pace != 0) {
		const int32_t change = rand() % abs(pace);
		step += (change & 1) ? change : -change;
		dbg_camera_shake_random = change;
	}
	// TRNG lets the angle run over past half a turn; a wide, fast sway then went round and round.
	int32_t angle = ng_camera_turn + step;
	dbg_camera_sway_held = angle < -32768 || angle > 32767;
	if (angle < -32768)
		angle = -32768;
	if (angle > 32767)
		angle = 32767;
	ng_camera_turn = (int16_t)angle;
	if (pace > 0 ? angle >= record->argument2_s16[2] : angle <= record->argument2_s16[1])
		record->argument2_s16[0] = (int16_t)-pace;
}

// T4P_DEBUG_CAMERA_TURN=1: the angle and its record after every frame's step.
static void NGDebugCameraTurn() {
	static const bool trace = T4P_GETENV("T4P_DEBUG_CAMERA_TURN") != NULL;
	if (!trace)
		return;
	const NGProgressiveAction *r = NGFindCameraTurnRecord();
	fprintf(stderr, "CAMTURN: gc=%u angle=%d random=%d held=%d", (uint32_t)GlobalCounter, (int32_t)ng_camera_turn,
	        dbg_camera_shake_random, dbg_camera_sway_held ? 1 : 0);
	if (r)
		fprintf(stderr, " record=%d,%u,%d,%d,%d", (int32_t)r->type, (uint32_t)r->duration, (int32_t)r->argument2_s16[0],
		        (int32_t)r->argument2_s16[1], r->type == AZ_RIPPLING_CAMERA ? (int32_t)r->argument2_s16[2] : 0);
	fprintf(stderr, "\n");
	fflush(stderr);
	dbg_camera_shake_random = -1;
	dbg_camera_sway_held = false;
}

static void NGChainTextsTick(NGProgressiveAction *record) {
	// The port's ruling (log 1249): while texts are not drawn - a fly-by without
	// CUST_TEXT_ON_FLY_SCREEN - the chain waits as its texts do. TRNG's goes on counting, and
	// every text that fell due meanwhile stands on the others when the fly-by is over.
	if (!NGTextPassRuns())
		return;
	if (record->duration && --record->duration)
		return;

	const uint16_t string_id = (uint16_t)record->item_index & 0x7fff;
	record->item_index++;

	// What counts is the text without its place in front and without the spaces at its ends.
	NG_PRINT_STYLE place;
	const char *text = string_id < MAX_NG_STRINGS ? NGGetString((int16_t)(string_id | 0x8000)) : NULL;
	size_t length = 0;
	if (text) {
		if (NGReadTextFormatter(string_id, &place))
			text = NGTextAfterFormatter(text, place);
		while (*text == ' ')
			text++;
		length = strlen(text);
		while (length && text[length - 1] == ' ')
			length--;
	}
	const bool trace = T4P_GETENV("T4P_DEBUG_TEXT_DRAW") != NULL;
	if (!length || (length == 3 && strncasecmp(text, "END", 3) == 0)) {
		record->type = AZ_NONE;
		if (trace) {
			fprintf(stderr, "TEXT_DRAW: gc=%u chain ends at string %u (%s)\n", (uint32_t)GlobalCounter, (uint32_t)string_id,
			        !text ? "there is none" : length ? "END" : "empty");
			fflush(stderr);
		}
		return;
	}

	// TRNG's word wraps above 65535 (more than 515 letters at the slowest pace), and 65535
	// itself is its "for ever": held below both.
	size_t frames = length * record->argument1_u16;
	if (frames < 3)
		frames = 10;
	if (frames > 0xfffe)
		frames = 0xfffe;
	record->duration = (uint16_t)frames;
	if (trace) {
		fprintf(stderr, "TEXT_DRAW: gc=%u chain string %u, %u letters x %u = %u frames\n", (uint32_t)GlobalCounter,
		        (uint32_t)string_id, (uint32_t)length, (uint32_t)record->argument1_u16, (uint32_t)frames);
		fflush(stderr);
	}
	NGPrintChainText(string_id, (int32_t)frames);
}

void NGCircularOffset(uint16_t angle, int32_t distance, int32_t *dx, int32_t *dz) {
	// Transcribed from Tomb_NextGeneration.dll 0x1005731f. The table is
	// tomb4.exe's `MatriceOrientamento` (0x4B34D0) - interleaved (sin, cos)
	// pairs scaled to 4096 - which is our own `rcossin_tbl`. The DLL takes the
	// raw entry, arithmetic-shifts it right by 2 (16-bit table value * 4096 /
	// 16384), and then scales by `distance / 1024.0` in floating point,
	// truncating on the way back to an integer.
	if (distance == 0) {
		*dx = 0;
		*dz = 0;
		return;
	}

	const int32_t index = (angle >> 3) & 0x1FFE;
	const int32_t sin_term = (int32_t)rcossin_tbl[index] >> 2;
	const int32_t cos_term = (int32_t)rcossin_tbl[index + 1] >> 2;

	*dx = (int32_t)(((int64_t)sin_term * distance) / 1024);
	*dz = (int32_t)(((int64_t)cos_term * distance) / 1024);
}

// Flipeffect 193, "play <&> CD track on (E) channel with final restore of old track"
// (1.3.0.7 0x100a1ec1; log 1053). Nothing on the channel: the track is played once, and
// that is all. Else a record AZ_PLAY_CD_RESTORE 37 remembers what plays there now - and
// when one is there already, the trigger does NOTHING, the track is not played.
//   +2 the track played, +4 the old one, +6 the channel (byte), +7 whether the old one
//   loops (byte), +8 where it was (bytes of 16-bit stereo), +0xC frames before the first look.
// Its tick (0x1004e7ab) waits for the channel to fall silent and puts the old track back,
// looping or not, where it was.
void NGPlayCdWithRestore(uint8_t track, uint8_t channel) {
	if (!S_CDGetChannelIsActive(channel)) {
		S_CDPlayExt(track, channel, false, false);
		return;
	}
	for (int32_t i = 0; i < progressive_action_count; i++) {
		if (progressive_actions[i].type == AZ_PLAY_CD_RESTORE)
			return;
	}
	NGProgressiveAction *record = NGCreateProgressiveAction();
	if (record) {
		record->type = AZ_PLAY_CD_RESTORE;
		record->item_index = track;
		record->duration = (uint16_t)S_CDGetTrackID(channel);
		record->argument1_u8[0] = channel;
		record->argument1_u8[1] = S_CDGetChannelIsLooping(channel) ? 1 : 0;
		record->argument2_u32[0] = (uint32_t)(S_CDGetChannelPosition(channel) * sizeof(int32_t));
		record->argument2_u16[2] = 15;
	}
	if (T4P_GETENV("T4P_DEBUG_AUDIO_TRACE")) {
		fprintf(stderr, "AUDIO_193: gc=%u track %u on channel %u, afterwards track %u%s from byte %u\n",
		        (uint32_t)GlobalCounter, track, channel, record ? record->duration : 0,
		        record && record->argument1_u8[1] ? " (looping)" : "", record ? record->argument2_u32[0] : 0);
		fflush(stderr);
	}
	S_CDPlayExt(track, channel, false, false);
}

// ---------------------------------------------------------------------------
// Flipeffects 347 / 348, "Enemy. Freeze all enemies for <&> seconds in (E) way"
// and its cancel (log 909), read in Tomb_NextGeneration.dll 1.3.0.7.
//
// 347 (0x100a5e76): if a record of type AZ_FREEZE_ALL (0x36) exists, nothing.
// Otherwise a new one: +2 = (E), +4 = <&> x 30 frames (0xffff = for ever when
// <&> is 0), +6 = the exe's GlobalCounter (0x4BF2D2), and for (E) != 0 +8 = the
// level's screen timer (savegame.Level.Timer, GlobAddress.pTimerScreen) and
// +0xc = GameTimer (0x7FD138). Those offsets ARE this struct's item_index /
// duration / argument1 / argument2[0..1], so chunk 0x8007 saves the record in
// TRNG's own form.
//
// Its tick (0x1004d84e): count down unless for ever; at 0 clear the freeze byte
// 0x10237A12 and end; otherwise set the byte, write the saved GlobalCounter
// back and, for (E) != 0, the two saved timers ("stop enemies and time
// counters").
//
// 348 (0x100a5f96): the record's time becomes 1, so its next tick ends it.
//
// What the byte does: TRNG's hook before every item's control routine
// (0x100bfc9c) answers "do not run it" for every slot except 142-148 (FLAME,
// FLAME_EMITTER 1-3, ROPE, FIREROPE, POLEROPE) and 380-382 (the two smoke
// emitters and the steam emitter) - EVERY item, not only creatures: doors,
// traps, switches and animatings stop too. Two exe routines return at once
// (patches at 0x403850 and 0x40E2F0 - the two swarm updates ControlPhase calls
// at 0x4491C1 / 0x4491C6, TRNG's fish among them). Lara, the effects list and
// the sparks go on. The level-load reset is 0x100b3f67.
// ---------------------------------------------------------------------------
static bool ng_freeze_all = false;

bool NGFreezeAllActive() {
	return ng_freeze_all;
}

// Its second mode: GameTimer and the screen timer stand still too (log 1303).
bool NGFreezeAllStopsClocks() {
	for (int32_t i = 0; i < progressive_action_count; i++) {
		if (progressive_actions[i].type == AZ_FREEZE_ALL && progressive_actions[i].item_index != 0)
			return ng_freeze_all;
	}
	return false;
}

void NGFreezeAllReset() {
	ng_freeze_all = false;
}

bool NGFreezeAllSkipsSlot(int32_t object_number) {
	return !((object_number >= FLAME && object_number <= POLEROPE) ||
	         (object_number >= SMOKE_EMITTER_WHITE && object_number <= STEAM_EMITTER));
}

void NGFreezeAllStart(uint8_t seconds, uint8_t mode) {
	for (int32_t i = 0; i < progressive_action_count; i++) {
		if (progressive_actions[i].type == AZ_FREEZE_ALL)
			return;
	}

	NGProgressiveAction *record = NGCreateProgressiveAction();
	if (!record)
		return;

	record->type = AZ_FREEZE_ALL;
	record->item_index = (int16_t)mode;
	record->duration = seconds ? (uint16_t)(seconds * 30) : 0xffff;
	record->argument1_u16 = GlobalCounter;
	if (mode) {
		record->argument2_u32[0] = (uint32_t)savegame.Level.Timer;
		record->argument2_u32[1] = GameTimer;
	}

	if (T4P_GETENV("T4P_DEBUG_FREEZE_ALL")) {
		fprintf(stderr, "FREEZE_ALL: gc=%u flipeffect 347: %u frames, mode %d (%s; GameTimer %u, level timer %u)\n",
		        (uint32_t)GlobalCounter, (uint32_t)record->duration, (int32_t)mode,
		        mode ? "enemies and time counters" : "enemies only", (uint32_t)GameTimer, (uint32_t)savegame.Level.Timer);
		fflush(stderr);
	}
}

void NGFreezeAllStop() {
	for (int32_t i = 0; i < progressive_action_count; i++) {
		if (progressive_actions[i].type == AZ_FREEZE_ALL) {
			progressive_actions[i].duration = 1;
			break;
		}
	}
}

// The axis camera (flipeffects 119 / 120, log 922), from Tomb_NextGeneration.dll
// of Gardens of Ash (md5 da4285a5).
//
// 119 (0x1009fa1d): every AZ_CAMERA_AXIS (0x18) or AZ_CAMERA_EFFECT (0x19)
// record is looked at in turn - one with the same <&> and (E) ends the search
// and nothing is made; any other is removed. Otherwise a record is made:
//   +2 (item_index)      -1: the CAMERA is not known yet
//   +4 (duration)        <&>, the axis rule 0..10
//   +6 (argument1_u16)   (E): 0 forever, 1 while the target stays in its room,
//                        2 the CAMERA's own time
//   +8 (argument2_i32[0]) 10, the frames it waits for a CAMERA to be on
//   +0x14 (argument2_i32[3]) Lara's room
// The fields are TRNG's own, so chunk 0x8007 saves the record as TRNG does.
//
// The tick is 0x100507f3, in NGExecuteProgressiveAction below - read whole in
// log 1160 (0x100507f3..0x10050d65, jump table 0x10052b56, tail 0x10051060)
// and the same statement for statement: the 10-frame wait, the found frame
// (which tests no camera type: a 119 fired while no fixed camera is on but
// camera.last is known moves that CAMERA once and ends the next frame - so
// does the DLL), (E) 1's room test, the TARGET object (camera.last_item).
//
// 120 (0x1009fb83): the records of types 0x17, 0x18 and 0x19 are removed, the
// camera's timer is set to 1 - the fixed camera runs out in its next frame,
// exactly as a timed one does - and the routine 0x1004a541 takes the LOOK and
// combat-camera bits out of the disabled-skills word.
static_assert(AZ_CAMERA_TARGET == 0x17 && AZ_CAMERA_AXIS == 0x18 && AZ_CAMERA_EFFECT == 0x19,
              "TRNG's numbers of the three camera records");

static void NGCameraAxisTrace(const char *what, const NGProgressiveAction *r) {
	if (!T4P_GETENV("T4P_DEBUG_CAMERA_AXIS"))
		return;
	fprintf(stderr, "CAMERA_AXIS: gc=%u %s (axis %u, until %u, camera %d; camera.last %d, old type %d, timer %d)\n",
	        (uint32_t)GlobalCounter, what, (uint32_t)r->duration, (uint32_t)r->argument1_u16, (int32_t)r->item_index,
	        (int32_t)camera.last, (int32_t)camera.old_type, (int32_t)camera.timer);
	fflush(stderr);
}

void NGCameraAxisStart(uint16_t axis, uint16_t until) {
	for (int32_t i = 0; i < progressive_action_count; i++) {
		NGProgressiveAction *r = &progressive_actions[i];
		if (r->type != AZ_CAMERA_AXIS && r->type != AZ_CAMERA_EFFECT)
			continue;
		if (r->duration == axis && r->argument1_u16 == until)
			return;   // the same camera rule is running already
		r->type = AZ_NONE;
	}
	NGProgressiveAction *record = NGCreateProgressiveAction();
	if (!record)
		return;
	record->type = AZ_CAMERA_AXIS;
	record->item_index = -1;
	record->duration = axis;
	record->argument1_u16 = until;
	record->argument2_i32[0] = 10;
	record->argument2_i32[3] = lara_item->room_number;
	NGCameraAxisTrace("flipeffect 119 made the record", record);
}

// The effect camera (flipeffect 123, log 923), DLL handler 0x1009fc91.
//
// The search is 119's own, word for word: a record of type 0x18 or 0x19 whose
// +4 equals <&> and whose +6 equals (E) ends it, any other is removed. But an
// effect record keeps (E + 1) * 256 in +6, never (E), so this flipeffect never
// finds its own record again: each time it fires the record is made anew
// (and it stops short only at an AXIS record that happens to carry the same two
// numbers). Made anew, a turning camera starts from the bearing it has, so the
// picture does not jump; its count of frames starts again.
//   +2 (item_index)       -1: the CAMERA is not known yet
//   +4 (duration)         <&>, the effect 0..15
//   +6 (argument1_u16)    the distance from the target: (E + 1) clicks, in units
//   +8 (argument2_i32[0]) 10, the frames it waits for a CAMERA to be on; then
//                         +8 / +0xc / +0x10 the distances found, +0x14 the room
//   +0x18 (argument2_u16[8]) effects 0..3: the angle of the turn
//   +0x1a (argument2_u16[9]) effects 0..3: the frames left of one whole turn
void NGCameraEffectStart(uint16_t effect, uint16_t distance_index) {
	for (int32_t i = 0; i < progressive_action_count; i++) {
		NGProgressiveAction *r = &progressive_actions[i];
		if (r->type != AZ_CAMERA_AXIS && r->type != AZ_CAMERA_EFFECT)
			continue;
		if (r->duration == effect && r->argument1_u16 == distance_index)
			return;
		r->type = AZ_NONE;
	}
	NGProgressiveAction *record = NGCreateProgressiveAction();
	if (!record)
		return;
	record->type = AZ_CAMERA_EFFECT;
	record->item_index = -1;
	record->duration = effect;
	record->argument1_u16 = (uint16_t)((distance_index + 1) << 8);
	record->argument2_i32[0] = 10;
	NGCameraAxisTrace("flipeffect 123 made the record", record);
}

// The camera of a TriggerGroup (actions 41 / 42, log 923) - TRNG's
// AZ_CAMERA_TARGET record, made by the group performer's first pass
// (0x10075fa3, see NGTriggerGroupCameraRecord in trng_triggergroup.cpp):
//   +2 (item_index)        the CAMERA of the group's last action 41, or -1
//   +4 (duration)          1 when that CAMERA has flag 1 ("cannot be broken"):
//                          LOOK and the combat camera are then switched off
//   +8.. (argument2_s16[0..7]) the trigger list
//   +0x18 (argument2_i32[4]) the item of the group's last action 42, or -1
// Action 41 itself only starts a FIXED camera, which lasts one frame; this
// record is what keeps it on. Each frame (0x10050701) it hands its list to the
// exe's RefreshCamera, as TestTriggers does for the sector Lara stands on - so
// the camera behaves as if she stood on a CAMERA trigger until its time is up.
//
// TRNG makes one record each time such a group is performed and never looks
// for one it has already; its table holds 100, and a full one is answered with
// record 0. A second record with the same content changes nothing a frame
// does, so the port does not make it.
void NGCameraTargetRecordMake(const int16_t *words, int32_t count, int16_t camera_number, int32_t target_item) {
	NGProgressiveAction made = NGProgressiveAction();
	made.type = AZ_CAMERA_TARGET;
	made.item_index = camera_number;
	made.duration = 0;
	if (camera_number >= 0 && camera_number < number_cameras && camera.fixed && (camera.fixed[camera_number].flags & 1)) {
		made.duration = 1;
		ng_disabled_skills |= NG_SKILL_LOOK | NG_SKILL_COMBAT_CAMERA;
	}
	made.argument2_i32[4] = target_item;
	for (int32_t i = 0; i < count && i < NG_CAMERA_TARGET_RECORD_WORDS; i++)
		made.argument2_s16[i] = words[i];
	for (int32_t i = 0; i < progressive_action_count; i++) {
		if (memcmp(&progressive_actions[i], &made, sizeof(made)) == 0)
			return;
	}
	NGProgressiveAction *record = NGCreateProgressiveAction();
	if (!record)
		return;
	*record = made;
	if (T4P_GETENV("T4P_DEBUG_CAMERA_AXIS")) {
		fprintf(stderr, "CAMERA_TARGET: gc=%u a TriggerGroup made the record: CAMERA %d%s, target item %d, %d word(s)",
		        (uint32_t)GlobalCounter, (int32_t)camera_number, made.duration ? " (cannot be broken: LOOK and combat camera off)" : "",
		        target_item, count);
		for (int32_t i = 0; i < count && i < NG_CAMERA_TARGET_RECORD_WORDS; i++)
			fprintf(stderr, " %04x", (uint32_t)(uint16_t)words[i]);
		fprintf(stderr, "\n");
		fflush(stderr);
	}
}

// A CORRECTION of the original (log 923). In TRNG the camera of a TriggerGroup
// is an ordinary fixed camera, so the exe's TestTriggers goes on handing the
// triggers of the sector Lara stands on to RefreshCamera (0x44A357) while it
// runs. When that sector has a CAMERA trigger of its own, RefreshCamera does
// two things nobody meant: a CAMERA there that is not the one now on makes it
// drop the target (0x44A18C, 0x44A1BB) - the group's camera turns to Lara -
// and one that was the last camera before the group ran is switched back on in
// its place (0x44A143). Read from the exe and the DLL, not seen on Windows.
// Until this log the port made a HEAVY camera here, which TestTriggers leaves
// alone; the record's camera gets the same.
static bool NGCameraTargetRecordNames(const NGProgressiveAction *r, int32_t camera_number) {
	if (camera_number < 0)
		return false;
	for (int32_t w = 0; w < NG_CAMERA_TARGET_RECORD_WORDS;) {
		const uint16_t word = (uint16_t)r->argument2_s16[w];
		const int32_t kind = (word >> 10) & 0xF;
		if (kind == TO_CAMERA) {
			if ((word & 0x3FF) == camera_number)
				return true;
			w += 2;
		} else if (kind == TO_TARGET) {
			w += 1;
		} else {
			break;
		}
		if (word & 0x8000)
			break;
	}
	return false;
}

bool NGTriggerGroupCameraHolds() {
	if (camera.type != FIXED_CAMERA)
		return false;
	for (int32_t i = 0; i < progressive_action_count; i++) {
		const NGProgressiveAction *r = &progressive_actions[i];
		if (r->type == AZ_CAMERA_TARGET && NGCameraTargetRecordNames(r, camera.number))
			return true;
	}
	return false;
}

// Where a running axis or effect record puts its CAMERA: the second half of the
// tick 0x100507f3. The index has been tested.
// The turning ("Matrix") effects, table 0x1015cc1c: the angle a frame adds.
static const uint16_t ng_camera_matrix_step[4] = { 256, 768, 1280, 1792 };

static void NGCameraRecordPlace(const NGProgressiveAction *r, bool effect_record, const ITEM_INFO *target, uint16_t matrix_angle) {
	OBJECT_VECTOR *cam = &camera.fixed[r->item_index];
	const int32_t dx = r->argument2_i32[0], dy = r->argument2_i32[1], dz = r->argument2_i32[2];
	int32_t ox = 0, oz = 0;
	if (effect_record) {
		// 0x10050d6a, jump table 0x10052b82. +6 is the distance.
		const int32_t effect = r->duration;
		if (effect <= 3) {
			// Matrix: round the target, at the height the CAMERA had.
			NGCircularOffset(matrix_angle, r->argument1_u16, &ox, &oz);
			cam->x = target->pos.x_pos - ox;
			cam->z = target->pos.z_pos - oz;
			cam->y = target->pos.y_pos - dy;
		} else if (effect <= 15) {
			// Portrait (even: in front of the target) and "enemy" (odd:
			// behind it, as the chase camera stands behind Lara). Height:
			// 4 / 5 the distance found, 6 / 7 the target's own, then one
			// click more above it for each further pair.
			//
			// In the DLL effect 5 runs on into effect 7's line (0x10050fb8
			// sets the distance found, 0x10050fc7 right behind it sets 0 -
			// a `break` is missing), so there 5 is the same as 7. Effect 4,
			// its twin, and the editor's text ("preserve Up/Down distance")
			// say what was meant; the port does that.
			const bool behind = (effect & 1) != 0;
			// `(effect - 6) << 7` for the even ones, `(effect - 7) << 7` for the odd.
			const int32_t pair = (effect - 4) >> 1;   // 0 kept, 1 same height, 2.. clicks above
			const int32_t up = pair == 0 ? dy : pair == 1 ? 0 : (pair - 1) << 8;
			cam->y = target->pos.y_pos - up;
			NGCircularOffset((uint16_t)target->pos.y_rot, r->argument1_u16, &ox, &oz);
			if (behind) {
				cam->x = target->pos.x_pos - ox;
				cam->z = target->pos.z_pos - oz;
			} else {
				cam->x = target->pos.x_pos + ox;
				cam->z = target->pos.z_pos + oz;
			}
		}
	} else {
		switch (r->duration) {   // jump table 0x10052b56; X is north-south, Z east-west
			case 0: cam->x = target->pos.x_pos; break;
			case 1: cam->z = target->pos.z_pos; break;
			case 2: cam->y = target->pos.y_pos; break;
			case 3:
			case 8:
				NGCircularOffset((uint16_t)target->pos.y_rot, 0x100, &ox, &oz);
				cam->x = target->pos.x_pos - ox;
				cam->z = target->pos.z_pos - oz;
				if (r->duration == 8)
					cam->y = target->pos.y_pos - dy;
				break;
			case 4: cam->x = target->pos.x_pos; cam->z = target->pos.z_pos - dz; break;
			case 5: cam->z = target->pos.z_pos; cam->x = target->pos.x_pos - dx; break;
			case 6: cam->y = target->pos.y_pos; cam->x = target->pos.x_pos - dx; break;
			case 7: cam->y = target->pos.y_pos; cam->z = target->pos.z_pos - dz; break;
			case 9: cam->x = target->pos.x_pos; cam->y = target->pos.y_pos - dy; break;
			case 10: cam->z = target->pos.z_pos; cam->y = target->pos.y_pos - dy; break;
			default: break;
		}
	}
	int16_t cam_room = cam->data;
	GetFloor(cam->x, cam->y, cam->z, &cam_room);
	cam->data = cam_room;
}

// A CORRECTION of the original (log 1035). A savegame holds a running axis or
// effect record (chunk 0x8007), but neither the exe (0x459A45: a CAMERA's flags,
// two bytes) nor TRNG saves where the record has moved its CAMERA - so on the
// original a loaded game starts with the CAMERA at its place in the level file
// and, with FLEP's gliding camera, the view slides to Lara for a second and a
// half (Gardens of Ash's bridge, three sectors). The record and Lara's place
// say where the CAMERA stood: it is put there before the first frame. Nothing
// is added to the savegame. A CAMERA with a TARGET object is the exception:
// the target is not in a save, so it starts from Lara (no installed level has
// one with such a record).
// Only for a loaded file: after a hub's re-entry Lara stands somewhere else and
// the record ends in its first tick.
void NGCameraRecordsAfterLoad() {
	for (int32_t i = 0; i < progressive_action_count; i++) {
		const NGProgressiveAction *r = &progressive_actions[i];
		const bool effect_record = r->type == AZ_CAMERA_EFFECT;
		if (r->type != AZ_CAMERA_AXIS && !effect_record)
			continue;
		if (r->item_index < 0 || r->item_index >= number_cameras || !camera.fixed)
			continue;   // not known yet, or not a CAMERA of this level (the tick ends it)
		uint16_t angle = 0;
		if (effect_record && r->duration <= 3)   // the record holds the NEXT frame's angle
			angle = (uint16_t)(r->argument2_u16[8] - ng_camera_matrix_step[r->duration]);
		NGCameraRecordPlace(r, effect_record, lara_item, angle);
		NGCameraAxisTrace("a loaded game's record: its CAMERA is put where the record had it", r);
	}
}

void NGCameraRecordsStop() {
	for (int32_t i = 0; i < progressive_action_count; i++) {
		NGProgressiveAction *r = &progressive_actions[i];
		if (r->type == AZ_CAMERA_TARGET || r->type == AZ_CAMERA_AXIS || r->type == AZ_CAMERA_EFFECT) {
			NGCameraAxisTrace("flipeffect 120 removed the record", r);
			r->type = AZ_NONE;
		}
	}
	camera.timer = 1;
	ng_disabled_skills &= (uint16_t)~(NG_SKILL_LOOK | NG_SKILL_COMBAT_CAMERA);
}

// ---------------------------------------------------------------------------
// The black screen and the cinema bars (flipeffects 367 / 368 / 369, log 927).
//
// TRNG keeps both as ONE kind of record, AZ_CURTAIN_FADE_EFFECT (0x41): type at
// +0, the bar HEIGHT in the item word at +2, the frames left at +4 (0xffff = no
// end). Flipeffect 367 with no time makes one of height 150 (DLL 0x100a6fb2),
// 369 one of 10..90 (0x100a71ab); 368 removes the 150s (0x100a6ffa) and 369
// with type 0 the others (0x100a70a8). Nothing is done when a record goes: the
// exe's own UpdateFadeClip then walks the bars back to 0, one step a frame -
// that is the "curtain". The records are written raw by chunk 0x8007, so a
// black screen or bars survive a save in TRNG's own form.
// ---------------------------------------------------------------------------
static_assert(AZ_CURTAIN_FADE_EFFECT == 0x41, "TRNG's number of the curtain record");

static int32_t ng_curtain_inventory_block = 0;

static void NGCurtainTrace(const char *what, const NGProgressiveAction *r) {
	if (!T4P_GETENV("T4P_DEBUG_CURTAIN"))
		return;
	fprintf(stderr, "CURTAIN: gc=%u %s", (uint32_t)GlobalCounter, what);
	if (r)
		fprintf(stderr, " (height %d, frames %u)", (int32_t)r->item_index, (uint32_t)r->duration);
	fprintf(stderr, " - FadeScreenHeight %d, target %d, step %d\n",
	        (int32_t)FadeScreenHeight, (int32_t)DestFadeScreenHeight, (int32_t)FadeClipSpeed);
	fflush(stderr);
}

void NGCurtainReset() {
	ng_curtain_inventory_block = 0;
}

bool NGCurtainRefusesInventory() {
	return ng_curtain_inventory_block > 0;
}

void NGCurtainStart(int16_t height, uint16_t frames) {
	NGProgressiveAction *r = NGCreateProgressiveAction();
	if (!r)
		return;
	r->type = AZ_CURTAIN_FADE_EFFECT;
	r->item_index = height;
	r->duration = frames;
	NGCurtainTrace("record made", r);
}

void NGCurtainStop(bool black) {
	for (int32_t i = 0; i < progressive_action_count; i++) {
		NGProgressiveAction *r = &progressive_actions[i];
		if (r->type != AZ_CURTAIN_FADE_EFFECT)
			continue;
		if ((r->item_index == NG_CURTAIN_BLACK_HEIGHT) != black)
			continue;
		NGCurtainTrace(black ? "black screen removed" : "cinema bars removed", r);
		r->type = AZ_NONE;
	}
}

static_assert(AZ_CROSS_FADE_IMAGE == 0x40, "TRNG's number of the cross fade record");

void NGCrossFadeImageStart(int16_t image_command_id, uint16_t seconds) {
	for (int32_t i = 0; i < progressive_action_count; i++) {
		const NGProgressiveAction &r = progressive_actions[i];
		if (r.type == AZ_CROSS_FADE_IMAGE && r.item_index == image_command_id)
			return;
	}
	NGProgressiveAction *r = NGCreateProgressiveAction();
	if (!r)
		return;
	r->type = AZ_CROSS_FADE_IMAGE;
	r->item_index = image_command_id;
	r->duration = seconds;
	r->argument1_u16 = 1;   // ET_CROSS_FADE_SHOW_IMAGE, the only kind there is
	SetScreenFadeOut(8, 1);
	if (T4P_GETENV("T4P_DEBUG_POPUP_IMAGE_TRACE")) {
		fprintf(stderr, "CROSS_FADE: gc=%u the screen darkens for image %d (%u)\n", (uint32_t)GlobalCounter, (int32_t)image_command_id, seconds);
		fflush(stderr);
	}
}

bool NGCrossFadeHoldsKeys() {
	for (int32_t i = 0; i < progressive_action_count; i++) {
		if (progressive_actions[i].type == AZ_CROSS_FADE_IMAGE)
			return true;
	}
	return false;
}

static NGProgressiveAction *NGFindMirrorFlicker(int32_t hidden_room) {
	for (int32_t i = 0; i < progressive_action_count; i++) {
		if (progressive_actions[i].type == AZ_BLINK_MIRROR && progressive_actions[i].duration == hidden_room)
			return &progressive_actions[i];
	}
	return nullptr;
}

void NGSwitchMirror(int32_t hidden_room, int32_t how) {
	NGProgressiveAction *flicker = NGFindMirrorFlicker(hidden_room);

	if (how == 0 || how == 1) {
		// CORRECTED (the port's ruling, log 1242): TRNG lets a flicker that runs go on, and it ends with the
		// mirror on - whatever was ordered meanwhile.
		if (flicker)
			flicker->type = AZ_NONE;
		T4PSwitchHiddenRoom(hidden_room, how == 1);
	} else if (how == 2 && !flicker && T4PHiddenRoomIsOff(hidden_room)) {
		if (NGProgressiveAction *r = NGCreateProgressiveAction()) {
			r->type = AZ_BLINK_MIRROR;
			r->item_index = 1;           // frames until the next change
			r->duration = (uint16_t)hidden_room;
			r->argument1_u16 = 60;       // frames in all
			r->argument2_u32[0] = 1;     // the next change: on
			r->argument2_u32[1] = 1;     // the length of the stretch, to 6
		}
	}
}

void NGProgressiveActionComplete(NGProgressiveAction* progressive_action) {

}

void NGExecuteProgressiveAction(NGProgressiveAction* progressive_action) {
	NGProgressiveAction original_action = *progressive_action;

	switch (progressive_action->type) {
		case AZ_ROTATE_ITEM_HORIZONTAL: {
			ITEM_INFO* item_info = T4PlusGetItemInfoForID(progressive_action->item_index);
			if (!item_info) {
				// A record whose item was never set, or was left over from the
				// slot's previous user: drop it rather than turn a wild pointer.
				progressive_action->type = AZ_NONE;
				break;
			}
			if (progressive_action->argument2_i32[0] > 0) {
				item_info->pos.y_rot += progressive_action->argument1_u16;
			} else {
				item_info->pos.y_rot -= progressive_action->argument1_u16;
			}

			if (progressive_action->duration != 0xffff) {
				progressive_action->duration--;
			}

			if (progressive_action->duration == 0) {
				progressive_action->type = AZ_NONE;
			}

			break;
		}
		case AZ_ROTATE_ITEM_VERTICAL: {
			ITEM_INFO* item_info = T4PlusGetItemInfoForID(progressive_action->item_index);
			if (!item_info) {
				// A record whose item was never set, or was left over from the
				// slot's previous user: drop it rather than turn a wild pointer.
				progressive_action->type = AZ_NONE;
				break;
			}
			if (progressive_action->argument2_i32[0] > 0) {
				item_info->pos.x_rot += progressive_action->argument1_u16;
			} else {
				item_info->pos.x_rot -= progressive_action->argument1_u16;
			}

			if (progressive_action->duration != 0xffff) {
				progressive_action->duration--;
			}

			if (progressive_action->duration == 0) {
				progressive_action->type = AZ_NONE;
			}

			break;
		}
		// Actions 18-25's "turn until a facing" (log 1195): TRNG 1.3.0.7 0x1004e99b
		// (type 9, y_rot) / 0x1004ea56 (type 10, x_rot). +4 the facing, +6 the
		// step, +8 the way. Faced: the record ends; else one step, and the record
		// ends when that step reaches the facing. CORRECTED (the port's ruling,
		// 1195), in two places where TRNG turns for ever: it compares the angle
		// SIGN-extended with the facing ZERO-extended, so a facing of 0x8000 and
		// above is never reached - the port compares 16-bit angles; and a turn
		// that started off the step grid (after actions 1-5's 160 / 352 steps)
		// never meets its facing - the port's last step lands on it. Wherever
		// TRNG ends a turn, it does so on the same frame at the same angle.
		case AZ_TURN_FACING_HORIZONTAL:
		case AZ_TURN_FACING_VERTICAL: {
			ITEM_INFO* item_info = T4PlusGetItemInfoForID(progressive_action->item_index);
			if (!item_info) {
				progressive_action->type = AZ_NONE;
				break;
			}
			const bool vertical = progressive_action->type == AZ_TURN_FACING_VERTICAL;
			int16_t &angle = vertical ? item_info->pos.x_rot : item_info->pos.y_rot;
			const uint16_t facing = progressive_action->duration;
			const uint16_t step = progressive_action->argument1_u16;
			const bool plus = progressive_action->argument2_i32[0] > 0;
			if ((uint16_t)angle == facing) {
				progressive_action->type = AZ_NONE;
			} else {
				const uint16_t left = plus ? (uint16_t)(facing - (uint16_t)angle) : (uint16_t)((uint16_t)angle - facing);
				if (left <= step) {
					angle = (int16_t)facing;
					progressive_action->type = AZ_NONE;
				} else {
					angle = (int16_t)(plus ? (uint16_t)angle + step : (uint16_t)angle - step);
				}
			}
			if (T4P_GETENV("T4P_DEBUG_TURN_FACING")) {
				fprintf(stderr, "TURNFACING: gc=%u item=%d %s=0x%04x facing=0x%04x%s\n", (uint32_t)GlobalCounter,
				        progressive_action->item_index, vertical ? "x_rot" : "y_rot", (uint16_t)angle, facing,
				        progressive_action->type == AZ_NONE ? " reached" : "");
			}
			break;
		}
		case AZ_RESET_DISABLED_INPUT: {
			progressive_action->duration--;
			if (progressive_action->duration == 0) {
				NGTimedInputBlockEnds((uint32_t)progressive_action->argument2_i32[0]);
				progressive_action->type = AZ_NONE;
			}
			break;
		}
		case AZ_RESET_SIMULATED_INPUT: {
			progressive_action->duration--;
			if (progressive_action->duration == 0) {
				int32_t mask = progressive_action->argument2_i32[0] ^ -1;
				ng_input_to_simulate &= mask;
				progressive_action->type = AZ_NONE;
			}
			break;
		}
		case AZ_H_CIRCULAR_ROTATE: {
			// NG action 80, "Turn <#>Animating around the centre at North (E)
			// Distance in circular way". Transcribed from the progressive-action
			// tick's own case, Tomb_NextGeneration.dll 0x1004d6e6 (dispatcher
			// 0x1004c717, table 0x10052a4e indexed by `type - 1`).
			//
			// `duration` is the record's word at +4: 0xFFFE means PAUSED (nothing
			// happens at all, not even the countdown), 0xFFFF means endless.
			if (progressive_action->duration == 0xfffe) {
				break;
			}

			if (progressive_action->duration != 0xffff) {
				progressive_action->duration--;
			}

			if (progressive_action->duration == 0) {
				progressive_action->type = AZ_NONE;
				break;
			}

			uint16_t *angle = &progressive_action->argument2_u16[6];
			uint16_t *speed = &progressive_action->argument2_u16[7];
			const uint16_t distance = progressive_action->argument2_u16[8];
			const uint16_t stop_mode = progressive_action->argument2_u16[9];

			// The last move of a countdown (action 81 modes 3-7) ends ON the
			// compass point it reaches - the port's ruling of log 1196 (see the
			// action's comment in trng_action.cpp): the step is shortened to the
			// next multiple of 0x4000 when that lies within it. At speeds up to
			// 0x2000 the only such multiple a last move can reach is the
			// action's target; a countdown TRNG wrote (a Windows save) ends
			// short of it, so it is left as it is. TRNG always moves a whole step.
			uint16_t step = *speed;
			if (progressive_action->duration == 1 && step <= NG_CIRCLE_EXACT_STOP_MAX_SPEED) {
				const uint32_t to_point = 0x4000u - ((uint32_t)*angle & 0x3fffu);
				if (to_point < step) {
					step = (uint16_t)to_point;
				}
			}

			*angle = (uint16_t)(*angle + step);

			int32_t dx = 0;
			int32_t dz = 0;
			NGCircularOffset(*angle, distance, &dx, &dz);

			ITEM_INFO *item_info = T4PlusGetItemInfoForID(progressive_action->item_index);
			if (item_info) {
				// Only X and Z are written. The stored centre Y (argument2_i32[1])
				// is never applied, and neither the item's room nor its floor is
				// re-derived - the DLL does neither, so an animating circling
				// across a room boundary keeps its authored room.
				item_info->pos.x_pos = progressive_action->argument2_i32[0] + dx;
				item_info->pos.z_pos = progressive_action->argument2_i32[2] + dz;
				item_info->pos.y_rot = (int16_t)(item_info->pos.y_rot + (int16_t)step);
			}

			if (T4P_GETENV("T4P_DEBUG_CIRCULAR_TURN") && item_info) {
				fprintf(stderr, "CIRCLE: gc=%u item=%d angle=%#06x speed=%u dist=%u pos=(%d,%d,%d) room=%d yrot=%d\n",
				        (uint32_t)GlobalCounter, (int32_t)progressive_action->item_index, *angle, *speed, distance,
				        item_info->pos.x_pos, item_info->pos.y_pos, item_info->pos.z_pos,
				        (int32_t)item_info->room_number, (int32_t)item_info->pos.y_rot);
				fflush(stderr);
			}

			// Stop mode 2 ("slow down until stopping", set by action 81) bleeds
			// two units of speed off every frame and ends the record when it
			// would go below 2.
			if (stop_mode == 2) {
				if (*speed < 2) {
					progressive_action->type = AZ_NONE;
				} else {
					*speed = (uint16_t)(*speed - 2);
				}
			}

			break;
		}
		case AZ_CHANGE_FOG_DENSITY: {
			// Flipeffects 228/229's record (TRNG type 0x2e), kept in TRNG's own
			// byte layout so chunk 0x8007 carries it unchanged: +2 duration
			// (our item_index field, 0xffff = until stopped), +4 frames per
			// amplitude (our duration), +6 pulse flag, +7 which limit (1 end,
			// 2 start), +8 min, +0xc max, +0x10 step, all f32 in world units.
			// Tick transcribed from 0x1004e11b: dies if fog bulbs are on;
			// counts the duration down; a positive step reverses past max, a
			// negative one past min; at a reversal a PULSE just flips the
			// step while a RANDOM run flips it on a coin toss and draws a new
			// duration of rand(frames/2) + 15; then the limit moves one step.
			if (IsVolumetric()) {
				progressive_action->type = AZ_NONE;
				break;
			}
			const bool pulse = (progressive_action->argument1_u16 & 0xff) != 0;
			const uint8_t which = (uint8_t)(progressive_action->argument1_u16 >> 8);
			float *limit = (which == 1) ? &LevelFogEnd : (which == 2) ? &LevelFogStart : NULL;
			if (!limit) {
				progressive_action->type = AZ_NONE;
				break;
			}
			const float fog_min = progressive_action->argument2_f32[0];
			const float fog_max = progressive_action->argument2_f32[1];
			float step = progressive_action->argument2_f32[2];
			const uint16_t frames = progressive_action->duration;
			float value = *limit;

			bool reverse = false;
			if (progressive_action->item_index != (int16_t)0xffff) {
				progressive_action->item_index--;
			}
			if (progressive_action->item_index == 0) {
				reverse = true;
			}
			if (!reverse) {
				if (step > 0.0f) {
					if (value > fog_max) reverse = true;
				} else {
					if (value < fog_min) reverse = true;
				}
			}
			if (reverse) {
				if (pulse) {
					step = -step;
				} else {
					if (rand() % 2) step = -step;
					progressive_action->item_index = (int16_t)(rand() % (frames / 2 > 0 ? frames / 2 : 1) + 15);
				}
				progressive_action->argument2_f32[2] = step;
			}
			value += step;
			if (which == 2)
				NGSetFogStart(value);
			else
				*limit = value;
			if (T4P_GETENV("T4P_DEBUG_FOG") && (GlobalCounter % 30) == 0) {
				fprintf(stderr, "FOGLIMIT: gc=%u %s limit %.0f (min %.0f max %.0f step %.1f %s, %d frames left)\n",
				        (uint32_t)GlobalCounter, which == 1 ? "END" : "START", value, fog_min, fog_max, step,
				        pulse ? "pulse" : "random", (int32_t)progressive_action->item_index);
				fflush(stderr);
			}
			break;
		}
		case AZ_SHOW_FLARE_LIGHT: {
			// Type 44 (tick 0x1004e381; log 897): the duration word counts down unless it is
			// 0xffff; at 0 the record ends. Otherwise the exe's DoFlareLight (0x42F0A0) lights
			// the item's position 400 units up with a flare age of 100, every frame. The typed
			// cheat STAR adds one on Lara. The exe's third value (eax, the vector's address)
			// matters only under The Quest of Gold's steady-flare hand patch, no TRNG game.
			if (progressive_action->duration != 0xffff)
				progressive_action->duration--;
			if (progressive_action->duration == 0) {
				progressive_action->type = AZ_NONE;
				break;
			}
			ITEM_INFO* item_info = T4PlusGetItemInfoForID(progressive_action->item_index);
			if (!item_info) {
				progressive_action->type = AZ_NONE;
				break;
			}
			PHD_VECTOR pos;
			pos.x = item_info->pos.x_pos;
			pos.y = item_info->pos.y_pos - 400;
			pos.z = item_info->pos.z_pos;
			const int32_t lit = DoFlareLight(&pos, 100, 0);
			if (T4P_GETENV("T4P_DEBUG_TRNG_CHEATS") && (GlobalCounter % 30) == 0) {
				fprintf(stderr, "AZ_SHOW_FLARE_LIGHT: gc=%u item=%d at (%d,%d,%d) lit=%d duration=%u\n",
				        (uint32_t)GlobalCounter, (int32_t)progressive_action->item_index, pos.x, pos.y, pos.z,
				        lit, (uint32_t)progressive_action->duration);
				fflush(stderr);
			}
			break;
		}
		case AZ_BLINK_MIRROR: {   // flipeffect 88 with (E) = 2 (0x1004f6db, log 1242)
			NGProgressiveAction *r = progressive_action;
			if (--r->argument1_u16 == 0) {
				T4PSwitchHiddenRoom(r->duration, true);
				r->type = AZ_NONE;
				break;
			}
			if (--r->item_index == 0) {
				T4PSwitchHiddenRoom(r->duration, r->argument2_u32[0] != 0);
				r->argument2_u32[0] = r->argument2_u32[0] ? 0 : 1;
				if (r->argument2_u32[1] < 6)
					r->argument2_u32[1]++;
				r->item_index = (int16_t)r->argument2_u32[1];
			}
			break;
		}
		case AZ_TEXTURE_SEQUENCE: {   // flipeffect 94 (log 1193)
			NGTextureSequenceStep(progressive_action);
			break;
		}
		case AZ_CHANGE_LAYER_COLOR: {   // flipeffects 154 / 155 (log 1194)
			NGSkyLayerFadeStep(progressive_action);
			break;
		}
		case AZ_LIGHTNING: {
			NGTickLightning(progressive_action);
			break;
		}
		case AZ_PUSH_AWAY: {
			// The motorbike pushed it (TRNG's patch 0x12D, log 1067); the tick is
			// in trng_vehicle_collision.cpp.
			NGPushAwayTick(progressive_action);
			break;
		}
		// Action 82 E2 (DLL tick 0x1004d419): on the first tick action 58 E2
		// (freeze for 2 s), then the item's after_death follows the timer from
		// 126 down to 0 in steps of 2 - TRNG's fade.
		case AZ_ENABLE_FREEZE_TRASP: {
			ITEM_INFO *item = T4PlusGetItemInfoForID(progressive_action->item_index);
			if (progressive_action->duration == 0x7e)
				NGPerformTRNGAction((2 << 8) | FREEZE_ENEMY_FOR_SECONDS, (uint16_t)progressive_action->item_index, SCANF_DIRECT_CALL);
			if (item)
				item->after_death = (int16_t)progressive_action->duration;
			if (progressive_action->duration == 0)
				progressive_action->type = AZ_NONE;
			else
				progressive_action->duration -= 2;
			break;
		}
		// Action 82 E3 (DLL tick 0x1004d4ad): 59 frames of the exe's
		// DoHarpyEffects with item_flags[0] borrowed as its clock.
		case AZ_HARPY_LOADING_EFFECT: {
			progressive_action->duration++;
			if (progressive_action->duration >= 60) {
				progressive_action->type = AZ_NONE;
				break;
			}
			ITEM_INFO *item = T4PlusGetItemInfoForID(progressive_action->item_index);
			if (item) {
				const int16_t saved = item->item_flags[0];
				item->item_flags[0] = (int16_t)progressive_action->duration;
				DoHarpyEffects(item, progressive_action->item_index);
				item->item_flags[0] = saved;
			}
			break;
		}
		case AZ_SOUND_SAMPLE: {
			// Flipeffects 70/71's looped sample - DLL tick 0x1004ecc6, in its
			// order: count down first (0xffff = endless, never counted), stop
			// the sample when the count reaches zero, otherwise request it
			// again at Lara. A looped sample dies the frame it is not
			// requested, which is why this has to run every frame.
			const int32_t sample = progressive_action->item_index;
			if (progressive_action->duration != 0xffff) {
				progressive_action->duration--;
			}
			const bool known = sample_lut && sample >= 0 && sample < sample_lut_size && sample_lut[sample] >= 0;
			if (progressive_action->duration == 0 || !known) {
				progressive_action->type = AZ_NONE;
				if (known) {
					// TRNG's own stop, not the exe's (the call at 1.3.0.7 0x1004ed18, CC2 0x1003d43d,
					// Requiem 0x100463de): the first voice of this sound only (log 1159).
					const int32_t voice = NGStopSoundEffect(sample);
					if (T4P_GETENV("T4P_DEBUG_AUDIO_TRACE")) {
						fprintf(stderr, "AZ_SOUND_SAMPLE: gc %d: sound %d ran out, voice %d stopped\n", (int32_t)GlobalCounter, sample, voice);
					}
				}
			} else {
				SoundEffect(sample, &lara_item->pos, SFX_ALWAYS);
			}
			break;
		}
		case AZ_PLAY_CD_RESTORE: {   // NGPlayCdWithRestore
			if (progressive_action->argument2_u16[2]) {
				progressive_action->argument2_u16[2]--;
				break;
			}
			const uint8_t channel = progressive_action->argument1_u8[0];
			if (channel > 1) {
				progressive_action->type = AZ_NONE;
				break;
			}
			// A track that a stand-by's music has put aside is not over (log 1235).
			if (S_CDGetChannelIsActive(channel) || S_NGMusicIsSuspended(channel))
				break;
			S_CDPlayExt((uint8_t)progressive_action->duration, channel, progressive_action->argument1_u8[1] != 0, false);
			S_CDSeek(channel, progressive_action->argument2_u32[0] / sizeof(int32_t));
			progressive_action->type = AZ_NONE;
			if (T4P_GETENV("T4P_DEBUG_AUDIO_TRACE")) {
				fprintf(stderr, "AUDIO_193: gc=%u track %u is back on channel %u\n",
				        (uint32_t)GlobalCounter, progressive_action->duration, channel);
				fflush(stderr);
			}
			break;
		}
		case AZ_WAIT_KILL: {
			// The "TriggerGroup at the end" of a CUST_AMMO record (log 781),
			// DLL tick 0x1004e876: nothing while the projectile is an active
			// item; the frame it is not, it becomes the found item, the
			// record is freed and the group is performed.
			const ITEM_INFO* item = T4PlusGetItemInfoForID(progressive_action->item_index);
			if (item && item->active) {
				break;
			}
			const uint16_t group = progressive_action->duration;
			NGStoreItemIndexConditional(progressive_action->item_index);
			progressive_action->type = AZ_NONE;
			if (T4P_GETENV("T4P_DEBUG_AMMO_FLIGHT")) {
				fprintf(stderr, "T4P_DEBUG_AMMO_FLIGHT: item %d is gone: TriggerGroup %u\n", (int32_t)progressive_action->item_index,
				        (uint32_t)group);
			}
			NGTriggerGroupFunction(group, TRIGGER_GROUP_EXECUTION_MULTIPLE);
			break;
		}
		case AZ_CAMERA_TARGET: {
			// 0x10050701, the camera of a TriggerGroup (log 923).
			NGProgressiveAction *r = progressive_action;
			const bool trace = T4P_GETENV("T4P_DEBUG_CAMERA_AXIS") != NULL;
			if (camera.timer == -1) {
				if (trace) {
					fprintf(stderr, "CAMERA_TARGET: gc=%u the camera's time is up, the record ends\n", (uint32_t)GlobalCounter);
					fflush(stderr);
				}
				r->type = AZ_NONE;
				ng_disabled_skills &= (uint16_t)~(NG_SKILL_LOOK | NG_SKILL_COMBAT_CAMERA);
				break;
			}
			if (camera.old_type == LOOK_CAMERA || camera.old_type == COMBAT_CAMERA) {
				if (trace) {
					fprintf(stderr, "CAMERA_TARGET: gc=%u the %s camera broke it, the record ends\n", (uint32_t)GlobalCounter,
					        camera.old_type == LOOK_CAMERA ? "LOOK" : "combat");
					fflush(stderr);
				}
				r->type = AZ_NONE;
				camera.timer = 1;
				ng_disabled_skills &= (uint16_t)~(NG_SKILL_LOOK | NG_SKILL_COMBAT_CAMERA);
				break;
			}
			// The list is the file's when the record comes out of a savegame: it
			// must end inside the record, and name things the level has.
			bool ends = false, sound = true;
			for (int32_t i = 0; i < NG_CAMERA_TARGET_RECORD_WORDS && sound;) {
				const uint16_t word = (uint16_t)r->argument2_s16[i];
				const int32_t kind = (word >> 10) & 0xF, value = word & 0x3FF;
				if (kind == TO_CAMERA) {
					sound = value < number_cameras && camera.fixed && i + 1 < NG_CAMERA_TARGET_RECORD_WORDS;
					i += 2;
				} else if (kind == TO_TARGET) {
					sound = value < level_items;
					i += 1;
				} else {
					sound = false;
				}
				if (sound && (word & 0x8000)) {
					ends = true;
					break;
				}
			}
			const int32_t target = r->argument2_i32[4];
			if (!ends || !sound || target < -1 || target >= level_items) {
				NGLog(NG_LOG_TYPE_ERROR, "AZ_CAMERA_TARGET: the record's trigger list is not usable, the record ends");
				r->type = AZ_NONE;
				ng_disabled_skills &= (uint16_t)~(NG_SKILL_LOOK | NG_SKILL_COMBAT_CAMERA);
				break;
			}
			RefreshCamera(0, &r->argument2_s16[0]);
			if (target != -1) {
				camera.item = &items[target];
				camera.last_item = &items[target];
			}
			// A CORRECTION of the original (log 923). TRNG keeps a record whose
			// camera is not on - action 41 refused it or was never reached,
			// another camera took its place, the record came out of a savegame -
			// until some camera's time runs out or the player looks around. Such
			// a record cannot bring its camera back (RefreshCamera only keeps the
			// camera of the last frame), but it goes on holding LOOK and the
			// combat camera off when its CAMERA is one that cannot be broken. The
			// port ends it. (During a flyby no camera is worked out and
			// camera.number stays what action 41 set, so the record waits.)
			if (!NGCameraTargetRecordNames(r, camera.number)) {
				if (trace) {
					fprintf(stderr, "CAMERA_TARGET: gc=%u its camera is not on (camera.number %d, last %d), the record ends\n",
					        (uint32_t)GlobalCounter, (int32_t)camera.number, (int32_t)camera.last);
					fflush(stderr);
				}
				r->type = AZ_NONE;
				ng_disabled_skills &= (uint16_t)~(NG_SKILL_LOOK | NG_SKILL_COMBAT_CAMERA);
				break;
			}
			if (trace) {
				fprintf(stderr, "CAMERA_TARGET: gc=%u kept: camera.number %d (last %d), type %d, timer %d, target item %d\n",
				        (uint32_t)GlobalCounter, (int32_t)camera.number, (int32_t)camera.last, (int32_t)camera.type,
				        (int32_t)camera.timer, target);
				fflush(stderr);
			}
			break;
		}
		case AZ_CAMERA_AXIS:
		case AZ_CAMERA_EFFECT: {
			// 0x100507f3, one routine for both. TRNG runs its records at the end of ControlPhase
			// (after SoundEffects, exe 0x436B30), so this sees what the
			// frame's CalculateCamera left: camera.last = the CAMERA it used,
			// camera.old_type = the kind of camera it was.
			NGProgressiveAction *r = progressive_action;
			bool found_now = false;
			if (r->item_index == -1) {
				if (camera.last < 0) {
					r->argument2_i32[0]--;
					if (r->argument2_i32[0] == 0) {
						// the DLL logs "ERROR: AZ_CAMERA_AXIS: I cann't find enabled Camera, elapsed 10 frames"
						NGLog(NG_LOG_TYPE_ERROR, "AZ_CAMERA_AXIS / EFFECT: no enabled CAMERA found in 10 frames");
						NGCameraAxisTrace("no CAMERA came on in 10 frames, the record ends", r);
						r->type = AZ_NONE;
						ng_disabled_skills &= (uint16_t)~(NG_SKILL_LOOK | NG_SKILL_COMBAT_CAMERA);
					}
					break;
				}
				found_now = true;
				r->item_index = camera.last;
			} else if (camera.old_type != FIXED_CAMERA) {
				// The fixed camera is over - its own time ran out, or Lara left
				// its trigger sectors. This is how a record with (E) 2 ends.
				NGCameraAxisTrace("the fixed camera is over, the record ends", r);
				ng_disabled_skills &= (uint16_t)~(NG_SKILL_LOOK | NG_SKILL_COMBAT_CAMERA);
				r->type = AZ_NONE;
				break;
			}
			// The index is the file's when the record comes out of a savegame.
			if (r->item_index < 0 || r->item_index >= number_cameras || !camera.fixed) {
				NGLog(NG_LOG_TYPE_ERROR, "AZ_CAMERA_AXIS / EFFECT: CAMERA %d does not exist (the level has %d)", (int32_t)r->item_index,
				      (int32_t)number_cameras);
				r->type = AZ_NONE;
				break;
			}
			OBJECT_VECTOR *cam = &camera.fixed[r->item_index];
			// what the camera looks at: its TARGET object, or Lara
			const ITEM_INFO *target = camera.last_item ? camera.last_item : lara_item;
			if (found_now) {
				r->argument2_i32[0] = target->pos.x_pos - cam->x;
				r->argument2_i32[1] = target->pos.y_pos - cam->y;
				r->argument2_i32[2] = target->pos.z_pos - cam->z;
				r->argument2_i32[3] = target->room_number;
				if (T4P_GETENV("T4P_DEBUG_CAMERA_AXIS")) {
					fprintf(stderr, "CAMERA_AXIS: gc=%u CAMERA %d found at (%d,%d,%d) room %d, the target is %s, distances kept (%d,%d,%d)\n",
					        (uint32_t)GlobalCounter, (int32_t)r->item_index, cam->x, cam->y, cam->z, (int32_t)cam->data,
					        camera.last_item ? "the camera's TARGET object" : "Lara", r->argument2_i32[0], r->argument2_i32[1],
					        r->argument2_i32[2]);
					fflush(stderr);
				}
			}
			const bool effect_record = r->type == AZ_CAMERA_EFFECT;
			uint16_t matrix_angle = 0;
			if (found_now && effect_record && r->duration <= 3) {
				// 0x100509ca: the turn starts where the CAMERA stands, and one whole
				// turn takes 65536 / step frames (256, 85, 51, 36).
				r->argument2_u16[8] = (uint16_t)(NGAngleTowardPoint(cam->x, cam->z, target) - 0x8000);
				r->argument2_u16[9] = (uint16_t)(0x10000 / ng_camera_matrix_step[r->duration]);
			}
			// MoveCamera then takes the CAMERA's new place even when Lara
			// stands still, and the chase camera that follows does not snap.
			camera.old_type = CHASE_CAMERA;
			if (effect_record) {
				const int32_t effect = r->duration;
				matrix_angle = r->argument2_u16[8];
				if (effect <= 3) {
					// Matrix: the record keeps the camera on for one whole turn;
					// after that it lasts as long as the CAMERA's own trigger
					// keeps it.
					r->argument2_u16[8] = (uint16_t)(r->argument2_u16[8] + ng_camera_matrix_step[effect]);
					if (r->argument2_u16[9] > 0) {
						if (camera.timer < 2)
							camera.timer = 2;
						r->argument2_u16[9]--;
					}
				}
			} else if (r->argument1_u16 == 0) {
				camera.timer = 2;
			} else if (r->argument1_u16 == 1) {
				if (target->room_number != r->argument2_i32[3]) {
					camera.timer = 1;
					r->type = AZ_NONE;
					r->argument1_u16 = 2;
				} else {
					camera.timer = 2;
				}
			}
			NGCameraRecordPlace(r, effect_record, target, matrix_angle);
			if (effect_record)   // 0x100510bf: 16 bytes of the CAMERA to the exe's 0x7FE790
				CameraSetLastIdeal(cam->x, cam->y, cam->z, cam->data, cam->flags);
			if (T4P_GETENV("T4P_DEBUG_CAMERA_AXIS")) {
				fprintf(stderr, "CAMERA_AXIS: gc=%u%s camera %d at (%d,%d,%d) room %d, target at (%d,%d,%d) room %d, timer %d%s\n",
				        (uint32_t)GlobalCounter, found_now ? " FOUND" : "", (int32_t)r->item_index, cam->x, cam->y, cam->z,
				        (int32_t)cam->data, target->pos.x_pos, target->pos.y_pos, target->pos.z_pos, (int32_t)target->room_number,
				        (int32_t)camera.timer, r->type == AZ_NONE ? " - the target left its room, the record ends" : "");
				fflush(stderr);
			}
			break;
		}
		case AZ_FREEZE_ALL: {
			if (progressive_action->duration != 0xffff)
				progressive_action->duration--;
			static int32_t dbg_frames = 0;
			if (progressive_action->duration == 0) {
				ng_freeze_all = false;
				progressive_action->type = AZ_NONE;
				if (T4P_GETENV("T4P_DEBUG_FREEZE_ALL")) {
					fprintf(stderr, "FREEZE_ALL: gc=%u the freeze is over after %d frozen frames (GameTimer %u, level timer %u)\n",
					        (uint32_t)GlobalCounter, dbg_frames, (uint32_t)GameTimer, (uint32_t)savegame.Level.Timer);
					fflush(stderr);
				}
				dbg_frames = 0;
				break;
			}
			dbg_frames++;
			ng_freeze_all = true;
			GlobalCounter = progressive_action->argument1_u16;
			if (progressive_action->item_index != 0) {
				savegame.Level.Timer = progressive_action->argument2_u32[0];
				GameTimer = progressive_action->argument2_u32[1];
			}
			break;
		}
		case AZ_TURN_CAMERA: {
			NGCameraTurnTick(progressive_action);
			break;
		}
		case AZ_RIPPLING_CAMERA: {
			NGCameraSwayTick(progressive_action);
			break;
		}
		case AZ_CHAIN_TEXTS: {
			NGChainTextsTick(progressive_action);
			break;
		}
		case AZ_SCALE_MOV_ITEM: {
			NGSlotScaleTick(progressive_action);
			break;
		}
		case AZ_TRANSFORM_ITEM: {
			NGTransformTick(progressive_action);
			break;
		}
		case AZ_CROSS_FADE_IMAGE: {
			// Until the screen is dark - or no fade runs (one of the game's own was on when
			// this record was made, and SetScreenFadeOut takes no second).
			if (ScreenFading && !ScreenFadedOut)
				break;
			const int16_t image_command_id = progressive_action->item_index;
			const uint16_t seconds = progressive_action->duration;
			progressive_action->type = AZ_NONE;
			if (T4P_GETENV("T4P_DEBUG_POPUP_IMAGE_TRACE")) {
				fprintf(stderr, "CROSS_FADE: gc=%u the screen is dark, image %d opens\n", (uint32_t)GlobalCounter, (int32_t)image_command_id);
				fflush(stderr);
			}
			if (seconds == NG_CROSS_FADE_INPUT_BOX)
				NGShowInputBoxImage(image_command_id);
			else
				NGShowBlockingImage(image_command_id, seconds);
			break;
		}
		case AZ_CURTAIN_FADE_EFFECT: {
			// DLL 0x1004c7e5.
			if (progressive_action->duration != 0xffff)
				progressive_action->duration--;
			if (progressive_action->duration == 0) {
				progressive_action->type = AZ_NONE;
				NGCurtainTrace("the record's time is up", progressive_action);
				break;
			}
			// The inventory stays shut: the DLL stamps the frame here and its
			// patch 0xCC refuses the inventory up to twelve frames later.
			// Not under a demo (0x1004c831, log 1236): its recorded keys may open it.
			if (!NGDemoIsPlaying())
				ng_curtain_inventory_block = 12;
			// Both words in one 32-bit write (`mov [ValoreFadeClip], height`):
			// the height the bars HAVE, and 0 for the height they walk to. Under
			// the inventory's grey screen the bars are taken away.
			FadeScreenHeight = MonoScreenOn ? 0 : progressive_action->item_index;
			DestFadeScreenHeight = 0;
			// In the exe the records run INSIDE the frame (DLL 0x100c431d, between
			// two effect updates) and UpdateFadeClip is the frame's last call
			// (0x44921E), so what is drawn is one step below the record's height.
			// Here the records run after it: take the step now.
			UpdateFadeClip();
			if (T4P_GETENV("T4P_DEBUG_CURTAIN") && (GlobalCounter % 30) == 0)
				NGCurtainTrace("record runs", progressive_action);
			break;
		}
		case AZ_PREPARE_MOVIE: {
			// The video itself starts outside the frame (trng_fmv.cpp, log 1268).
			if (--progressive_action->duration == 0) {
				if (!NGFmvMayStart()) {
					progressive_action->duration = 1;
					break;
				}
				progressive_action->type = AZ_NONE;
				NGFmvSetDue(progressive_action->item_index);
			}
			break;
		}
		case AZ_HIDE_SCREEN: {
			progressive_action->duration--;
			if (progressive_action->duration == 0) {
				// Not in front of a video: TRNG shows the old scene for a moment there, between two
				// videos with a black restart (the port's ruling, log 1269). Its end shows the screen.
				if (!NGFmvOnItsWay())
					ng_drawing_state = NG_DRAW_STATE_ACTIVE;
				progressive_action->type = AZ_NONE;
				if (T4P_GETENV("T4P_DEBUG_HIDE_SCREEN")) {
					fprintf(stderr, "HIDE_SCREEN: gc=%u level %d: flipeffect 54's time is up, the screen is shown\n",
					        (uint32_t)GlobalCounter, (int32_t)gfCurrentLevel);
					fflush(stderr);
				}
			}
			break;
		}
	}

	if (progressive_action->type == AZ_NONE) {
		NGProgressiveActionComplete(&original_action);
	}
}

void NGExecuteProgressiveActions() {
	if (ng_curtain_inventory_block > 0)
		ng_curtain_inventory_block--;

	// T4P_DEBUG_CURTAIN_FRAMES: the bar height the frame's draw is about to use,
	// each frame there are bars (the records below still write it).
	static int16_t dbg_curtain_last = 0;
	const int16_t dbg_curtain_before = FadeScreenHeight;

	for (int32_t i = 0; i < progressive_action_count; i++) {
		if (progressive_actions[i].type != AZ_NONE) {
			NGExecuteProgressiveAction(&progressive_actions[i]);
		}
	}

	NGDebugPrintSteps();
	NGDebugCameraTurn();
	NGDebugSlotScales();
	NGDebugTransforms();
	if ((FadeScreenHeight || dbg_curtain_last) && T4P_GETENV("T4P_DEBUG_CURTAIN_FRAMES")) {
		fprintf(stderr, "CURTAIN_FRAME: gc=%u bars %d (before the records %d), target %d\n", (uint32_t)GlobalCounter,
		        (int32_t)FadeScreenHeight, (int32_t)dbg_curtain_before, (int32_t)DestFadeScreenHeight);
		fflush(stderr);
	}
	dbg_curtain_last = FadeScreenHeight;
}
#include "../../tomb4/pch.h"
#include <cmath>
#include "trng_add_effect.h"
#include "trng_script_parser.h"
#include "trng_progressive_action.h"
#include "trng.h"
#include "../control.h"
#include "../items.h"      // RoomHoldingItem
#include "../savegame.h"   // sgSavedItemNumber
#include "../effects.h"
#include "../camera.h"
#include "../effect2.h"
#include "../../specific/3dmath.h"
#include "../tomb4fx.h"
#include "../objects/vehicles/bike.h"
#include "../sphere.h"
#include "../lara.h"
#include "../laraflar.h"   // NGFlareBlinkLight
#include "../../tomb4/tomb4plus/t4plus_objects.h"
#include "../../specific/file.h"
#include "../../specific/function_stubs.h"

// FADD_ flags that matter here. FADD_IGNORE_STATUS is set on every light record
// in Movement At The Monastery, which is load-bearing: without honouring it the
// effect would only run for an active/triggered enemy, and these are attached to
// ordinary props.
#define FADD_IGNORE_STATUS 0x0002
#define FADD_FIRE_STRIP 0x0004
#define FADD_CONTINUE_EMIT 0x0100
#define FADD_DURATE_STATEID 0x0200
#define FADD_DURATE_SINGLE_FRAME 0x1000
#define FADD_DURATE_ANIMATION 0x8000

// A script "IGNORE" in a displacement field.
#define NG_ADD_EFFECT_DISP_IGNORE (-1)

#define MAX_NG_ACTIVE_ADD_EFFECTS 256

// One effect on one object - what TRNG keeps in its progressive-action record
// AZ_ADD_EFFECT (12) beside the script's own values (log 1053; tick 1.3.0.7 0x1004eddb).
struct NG_ACTIVE_ADD_EFFECT {
	int16_t item_number = -1;      // -1 = free slot
	uint8_t effect_id = 0;
	uint16_t frames_left = 0xffff; // 0xffff = until it is removed
	uint8_t pausing = 0;           // the DurateEmit / DuratePause cycle: in the pause
	uint8_t cycle_count = 0;       // frames into this part of it - a byte, as TRNG's
	int16_t start_anim = 0;        // FADD_DURATE_ANIMATION / _STATEID: what the object was doing
	int16_t start_state = 0;
	bool reported = false;         // T4P_DEBUG_ADD_EFFECT has named it
	// TRNG's own effects carry their values in the record and name no script record
	// (effect id 0xffff): the blood of a lift's crush, CreaSangueLara (log 1157). Saved
	// in that form in chunk 0x8007, not in the port's 0x843A (log 1163).
	bool own_record = false;
	// On a STATIC (actions 83 / 84, log 1203): `item_number` is then the static's NGLE
	// index, resolved each frame - TRNG's negative item number.
	bool is_static = false;
	NG_ADD_EFFECT record;
};

// The object_number of the stand-in a static's effect runs on - TRNG's SLOT_STATIC (1000)
// in OttieneStatic's fake item; nothing reads objects[] through it.
#define NG_ADD_EFFECT_STATIC_STAND_IN (-1)

static NG_ACTIVE_ADD_EFFECT ng_active_add_effects[MAX_NG_ACTIVE_ADD_EFFECTS];

void NGResetAddEffects() {
	for (int32_t i = 0; i < MAX_NG_ACTIVE_ADD_EFFECTS; i++) {
		ng_active_add_effects[i] = NG_ACTIVE_ADD_EFFECT();
	}
}

bool NGAddEffectToItem(int16_t item_number, uint8_t effect_id, uint16_t frames) {
	// The whole array, not level_items: RUNTIME-SPAWNED items sit above
	// level_items by definition, and attaching to them is a real authored case
	// (ABC's GT 150 hangs the burning-coal flame+mist on every fired bolt).
	if (item_number < 0 || item_number >= ITEM_COUNT) {
		NGLog(NG_LOG_TYPE_ERROR, "AddEffect: item %d is out of range", item_number);
		return false;
	}
	if (effect_id >= MAX_NG_ADD_EFFECTS || current_add_effects[effect_id].effect_type == 0) {
		NGLog(NG_LOG_TYPE_ERROR, "AddEffect: no AddEffect record with id %u in this level", effect_id);
		return false;
	}

	// Already attached? TRNG's own add is idempotent in effect, and this level
	// re-fires the same attach from several trigger groups (item 1044 gets its
	// effects added and removed dozens of times), so silently keep one entry.
	for (int32_t i = 0; i < MAX_NG_ACTIVE_ADD_EFFECTS; i++) {
		if (ng_active_add_effects[i].item_number == item_number && !ng_active_add_effects[i].own_record &&
		        !ng_active_add_effects[i].is_static && ng_active_add_effects[i].effect_id == effect_id) {
			return true;
		}
	}

	for (int32_t i = 0; i < MAX_NG_ACTIVE_ADD_EFFECTS; i++) {
		if (ng_active_add_effects[i].item_number == -1) {
			ng_active_add_effects[i] = NG_ACTIVE_ADD_EFFECT();
			ng_active_add_effects[i].item_number = item_number;
			ng_active_add_effects[i].effect_id = effect_id;
			ng_active_add_effects[i].frames_left = frames;
			ng_active_add_effects[i].start_anim = items[item_number].anim_number;
			ng_active_add_effects[i].start_state = items[item_number].current_anim_state;
			if (T4P_GETENV("T4P_DEBUG_ADD_EFFECT")) {
				const NG_ADD_EFFECT *rec = &current_add_effects[effect_id];
				fprintf(stderr, "ADDEFFECT: GlobalCounter=%u attach effect %u (type %u, intensity %u, colour %u) to item %d\n",
				        (uint32_t)GlobalCounter, effect_id, rec->effect_type, rec->light_intensity, rec->light_color, item_number);
				fflush(stderr);
			}
			return true;
		}
	}

	NGLog(NG_LOG_TYPE_ERROR, "AddEffect: reached max number of active effects (%d)", MAX_NG_ACTIVE_ADD_EFFECTS);
	return false;
}

// Action 83: AddScriptAddEffect(-static) (1.3.0.7 0x10004903 from 0x10040b8d). No record
// with that id: TRNG logs it and does nothing. Already on that static (the same id): nothing.
// TRNG does not look for the static here - its tick does, and drops the record with an
// error when the level has no such static; so does NGUpdateAddEffects. Static 0 is the
// static (the port's ruling, log 1203): TRNG's "-0" is moveable item 0.
bool NGAddEffectToStatic(int32_t static_id, uint8_t effect_id, uint16_t frames) {
	if (static_id < 0 || static_id >= NG_STATIC_ID_TABLE_SIZE) {
		NGLog(NG_LOG_TYPE_ERROR, "AddEffect: static %d is out of range", static_id);
		return false;
	}
	if (effect_id >= MAX_NG_ADD_EFFECTS || current_add_effects[effect_id].effect_type == 0) {
		NGLog(NG_LOG_TYPE_ERROR, "AddEffect: no AddEffect record with id %u in this level", effect_id);
		return false;
	}
	for (int32_t i = 0; i < MAX_NG_ACTIVE_ADD_EFFECTS; i++) {
		const NG_ACTIVE_ADD_EFFECT &a = ng_active_add_effects[i];
		if (a.item_number == static_id && a.is_static && a.effect_id == effect_id)
			return true;
	}
	for (int32_t i = 0; i < MAX_NG_ACTIVE_ADD_EFFECTS; i++) {
		NG_ACTIVE_ADD_EFFECT &a = ng_active_add_effects[i];
		if (a.item_number != -1)
			continue;
		a = NG_ACTIVE_ADD_EFFECT();
		a.item_number = (int16_t)static_id;
		a.is_static = true;
		a.effect_id = effect_id;
		a.frames_left = frames;
		if (T4P_GETENV("T4P_DEBUG_ADD_EFFECT")) {
			const NG_ADD_EFFECT *rec = &current_add_effects[effect_id];
			fprintf(stderr, "ADDEFFECT: GlobalCounter=%u attach effect %u (type %u) to STATIC %d\n",
			        (uint32_t)GlobalCounter, effect_id, rec->effect_type, static_id);
			fflush(stderr);
		}
		return true;
	}
	NGLog(NG_LOG_TYPE_ERROR, "AddEffect: reached max number of active effects (%d)", MAX_NG_ACTIVE_ADD_EFFECTS);
	return false;
}

// Action 84 (1.3.0.7 0x10040b9a): every record of the static with that id - TRNG's loop
// does not stop at the first - after an error line when the level has no record of the id.
bool NGRemoveEffectFromStatic(int32_t static_id, uint8_t effect_id) {
	if (effect_id >= MAX_NG_ADD_EFFECTS || current_add_effects[effect_id].effect_type == 0) {
		NGLog(NG_LOG_TYPE_ERROR, "AddEffect: no AddEffect record with id %u in this level", effect_id);
		return false;
	}
	for (int32_t i = 0; i < MAX_NG_ACTIVE_ADD_EFFECTS; i++) {
		NG_ACTIVE_ADD_EFFECT &a = ng_active_add_effects[i];
		if (a.item_number == static_id && a.is_static && a.effect_id == effect_id) {
			a = NG_ACTIVE_ADD_EFFECT();
			if (T4P_GETENV("T4P_DEBUG_ADD_EFFECT")) {
				fprintf(stderr, "ADDEFFECT: GlobalCounter=%u detach effect %u from STATIC %d\n", (uint32_t)GlobalCounter, effect_id, static_id);
				fflush(stderr);
			}
		}
	}
	return true;
}

// TRNG's CreaSangueLara (Paolone's trng_elevator.cpp; 1.3.0.7 0x10095eb6, the same in
// 89e32926 and Coyote Creek 2's 0x1004e460): a progressive record AZ_ADD_EFFECT of its
// own, ADD_BLOOD on one joint of Lara, displaced, no FADD_ flags, `frames` long, emitting
// `emit` frames and pausing `pause` - effect id 0xffff, so no script record is read. A new
// record each call, as TRNG's (log 1157).
static NG_ACTIVE_ADD_EFFECT *NGAddOwnBloodEntry(int16_t item_number, uint8_t joint, int16_t dx, int16_t dy, int16_t dz,
                                                uint16_t frames, int16_t emit, int16_t pause) {
	if (item_number < 0 || item_number >= ITEM_COUNT)
		return NULL;
	for (int32_t i = 0; i < MAX_NG_ACTIVE_ADD_EFFECTS; i++) {
		NG_ACTIVE_ADD_EFFECT &a = ng_active_add_effects[i];
		if (a.item_number != -1)
			continue;
		a = NG_ACTIVE_ADD_EFFECT();
		a.item_number = item_number;
		a.effect_id = 0xff;
		a.frames_left = frames;
		a.start_anim = items[item_number].anim_number;
		a.start_state = items[item_number].current_anim_state;
		a.own_record = true;
		a.record.effect_type = NG_ADD_BLOOD;
		a.record.joint_type = joint;
		a.record.disp_x = dx;
		a.record.disp_y = dy;
		a.record.disp_z = dz;
		a.record.flags_fadd = 0;
		a.record.durate_emit = (uint16_t)emit;
		a.record.durate_pause = (uint16_t)pause;
		if (T4P_GETENV("T4P_DEBUG_ADD_EFFECT")) {
			fprintf(stderr, "ADDEFFECT: GlobalCounter=%u blood of its own on item %d, joint %u (%d,%d,%d), %u frames\n",
			        (uint32_t)GlobalCounter, item_number, joint, dx, dy, dz, frames);
			fflush(stderr);
		}
		return &a;
	}
	NGLog(NG_LOG_TYPE_ERROR, "AddEffect: reached max number of active effects (%d)", MAX_NG_ACTIVE_ADD_EFFECTS);
	return NULL;
}

bool NGAddOwnBloodEffect(int16_t item_number, uint8_t joint, int16_t dx, int16_t dy, int16_t dz,
                         uint16_t frames, int16_t emit, int16_t pause) {
	return NGAddOwnBloodEntry(item_number, joint, dx, dy, dz, frames, emit, pause) != NULL;
}

void NGRemoveAllEffectsFromItem(int16_t item_number) {
	for (int32_t i = 0; i < MAX_NG_ACTIVE_ADD_EFFECTS; i++) {
		if (ng_active_add_effects[i].item_number == item_number && !ng_active_add_effects[i].is_static) {
			if (T4P_GETENV("T4P_DEBUG_ADD_EFFECT")) {
				fprintf(stderr, "ADDEFFECT: GlobalCounter=%u killed item %d - detach effect %u\n",
				        (uint32_t)GlobalCounter, item_number, ng_active_add_effects[i].effect_id);
				fflush(stderr);
			}
			ng_active_add_effects[i] = NG_ACTIVE_ADD_EFFECT();
		}
	}
}

bool NGRemoveEffectFromItem(int16_t item_number, uint8_t effect_id) {
	for (int32_t i = 0; i < MAX_NG_ACTIVE_ADD_EFFECTS; i++) {
		if (ng_active_add_effects[i].item_number == item_number && !ng_active_add_effects[i].own_record &&
		        !ng_active_add_effects[i].is_static && ng_active_add_effects[i].effect_id == effect_id) {
			ng_active_add_effects[i] = NG_ACTIVE_ADD_EFFECT();
			if (T4P_GETENV("T4P_DEBUG_ADD_EFFECT")) {
				fprintf(stderr, "ADDEFFECT: GlobalCounter=%u detach effect %u from item %d\n", (uint32_t)GlobalCounter, effect_id, item_number);
				fflush(stderr);
			}
			return true;
		}
	}
	// Not an error worth shouting about: this level removes effects that were
	// never added (defensive scripting - group 726 detaches eight ids at once).
	return true;
}

// An effect with its own record (a lift's blood, log 1157) is left out: it names no
// script record, so chunk 0x843A cannot carry it - 0x8007 does (log 1163). So is one on
// a static: chunk 0x8476 has those (log 1203).
int32_t NGGetActiveAddEffectCount() {
	int32_t n = 0;
	for (int32_t i = 0; i < MAX_NG_ACTIVE_ADD_EFFECTS; i++) {
		if (ng_active_add_effects[i].item_number >= 0 && !ng_active_add_effects[i].own_record && !ng_active_add_effects[i].is_static)
			n++;
	}
	return n;
}

int32_t NGGetActiveStaticAddEffectCount() {
	int32_t n = 0;
	for (int32_t i = 0; i < MAX_NG_ACTIVE_ADD_EFFECTS; i++) {
		if (ng_active_add_effects[i].item_number >= 0 && ng_active_add_effects[i].is_static)
			n++;
	}
	return n;
}

bool NGGetActiveStaticAddEffect(int32_t index, int32_t *out_static, uint8_t *out_effect_id, uint16_t *out_frames,
                                uint8_t *out_pausing, uint8_t *out_count) {
	int32_t n = 0;
	for (int32_t i = 0; i < MAX_NG_ACTIVE_ADD_EFFECTS; i++) {
		const NG_ACTIVE_ADD_EFFECT &a = ng_active_add_effects[i];
		if (a.item_number < 0 || !a.is_static)
			continue;
		if (n == index) {
			*out_static = a.item_number;
			*out_effect_id = a.effect_id;
			*out_frames = a.frames_left;
			*out_pausing = a.pausing;
			*out_count = a.cycle_count;
			return true;
		}
		n++;
	}
	return false;
}

bool NGRestoreStaticAddEffect(int32_t static_id, uint8_t effect_id, uint16_t frames, uint8_t pausing, uint8_t count) {
	if (!NGAddEffectToStatic(static_id, effect_id, frames))
		return false;
	for (int32_t i = 0; i < MAX_NG_ACTIVE_ADD_EFFECTS; i++) {
		NG_ACTIVE_ADD_EFFECT &a = ng_active_add_effects[i];
		if (a.item_number == static_id && a.is_static && a.effect_id == effect_id) {
			a.pausing = pausing ? 1 : 0;
			a.cycle_count = count;
			return true;
		}
	}
	return false;
}

// Enumerates the used slots compactly (index 0..count-1), so the savegame writer
// does not have to know about the free-slot representation.
bool NGGetActiveAddEffect(int32_t index, int16_t *out_item, uint8_t *out_effect_id, uint16_t *out_frames) {
	int32_t n = 0;
	for (int32_t i = 0; i < MAX_NG_ACTIVE_ADD_EFFECTS; i++) {
		if (ng_active_add_effects[i].item_number < 0 || ng_active_add_effects[i].own_record || ng_active_add_effects[i].is_static)
			continue;
		if (n == index) {
			*out_item = ng_active_add_effects[i].item_number;
			*out_effect_id = ng_active_add_effects[i].effect_id;
			if (out_frames)
				*out_frames = ng_active_add_effects[i].frames_left;
			return true;
		}
		n++;
	}
	return false;
}

// The light colour index is NOT an RGB triple: TRNG reads it through its own
// 4-byte table at 0x1015ce04 (1.3.0.7; the same bytes in every installed DLL),
// {B, G, R, pad} per entry, for all four light types (0x10060f86). 0 white,
// 1 red, 2 green, 3 blue, 4 yellow, 5 cyan, 6 magenta - the MIST_COL_ order.
//
// The index is not bounded (log 944). The record builder (0x1007cb5b, types
// 5..8) keeps the LOW BYTE of Extra3, IGNORE giving 0, and the light routine
// indexes the table with it as it stands, so a number past 6 reads the bytes
// that follow: 7 and 8 are a byte table (0x1015ce20), 9..15 the mist colours
// (0x1015ce28, half strength), 16..31 more of TRNG's constant tables
// (0x1015ce44, 0x1015ce58, 0x1015ce60 - read, never written, in the kit DLL
// da4285a5). The Beyond the Basics kit's three halos use 8, 29 and 30 in 15
// of its 16 games, and Challenge of the Highpriest's explosive bolt and its
// AddEffect 6 use 16, a burnt orange - the colours those authors saw. Past 31
// the DLL reaches its variables; nothing installed goes there, white stands
// in and the log says so.
static const uint8_t ng_add_effect_light_colors[32][3] = {
	// {R, G, B}, from the DLL's {B, G, R, pad}
	{255, 255, 255}, {255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {255, 255, 0}, {0, 255, 255}, {255, 0, 255},
	{254, 195, 233}, {0, 144, 255}, {128, 128, 128}, {128, 0, 0}, {0, 128, 0}, {0, 0, 128}, {128, 128, 0},
	{0, 128, 128}, {128, 0, 128}, {167, 66, 19}, {92, 14, 94}, {8, 86, 69}, {87, 3, 179}, {0, 247, 94},
	{147, 48, 103}, {0, 0, 56}, {74, 192, 88}, {74, 212, 57}, {75, 36, 152}, {75, 241, 196}, {75, 250, 216},
	{82, 162, 16}, {83, 57, 32}, {83, 84, 132}, {91, 115, 88},
};

static void NGResolveAddEffectColor(uint16_t color, int32_t *r, int32_t *g, int32_t *b) {
	const uint32_t index = (color == 0xffff) ? 0 : (color & 0xff);
	if (index >= 32) {
		static bool reported = false;
		if (!reported) {
			reported = true;
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "AddEffect light colour %u reads TRNG data past the tables the port carries - white", index);
		}
		*r = 255; *g = 255; *b = 255;
		return;
	}
	*r = ng_add_effect_light_colors[index][0];
	*g = ng_add_effect_light_colors[index][1];
	*b = ng_add_effect_light_colors[index][2];
}

// TRNG's RuotaPunto (1.3.0.7 0x10037e40; Paolone's Tomb_NextGeneration.cpp): (px, pz)
// turned about (cx, cz) by whole DEGREES, in floats - the angle of the point from +z
// towards +x, as a TR facing turns.
static void NGRotatePointDegrees(float cx, float cz, float *px, float *pz, int32_t degrees) {
	if (cx == *px && cz == *pz)
		return;
	if (degrees == 0)
		return;
	const float ax = cx - *px;
	const float az = cz - *pz;
	const float radius = (float)sqrt((double)(ax * ax + az * az));
	const float num = *px - cx;
	const float den = *pz - cz;
	float angle = 0.0f;
	bool compute = true;
	if (num == 0) {
		compute = false;
		angle = den < 0 ? 180.0f : 0.0f;
	}
	if (den == 0) {
		compute = false;
		angle = num > 0 ? 90.0f : 270.0f;
	}
	if (compute) {
		angle = (float)atan((double)(num / den));
		angle = (float)(angle * 180 / 3.14159265358979);
		if (num != 0 && den < 0)
			angle = 180 + angle;
		if (num < 0 && den > 0)
			angle = 360 + angle;
	}
	angle = angle + (float)degrees;
	const float radians = (float)(angle * 3.14159265358979 / 180);
	*px = cx + radius * (float)sin((double)radians);
	*pz = cz + radius * (float)cos((double)radians);
}

// Where an effect on a STATIC hangs (log 1203): TRNG's GetJointAbsPositionStatic (1.3.0.7
// 0x1003812a, reached through 0x10060aff when the stand-in's slot is SLOT_STATIC). No
// joint and no pitch: the displacement is added to the static's place and (x, z) is turned
// about it by the static's facing in WHOLE degrees (y_rot / 182, truncated), coordinates
// as unsigned 32-bit numbers in floats, the result truncated. `ahead` moves the point that
// far along the static's z first - the spot light's far point (TRNG took that with the
// moveables' routine, which reads past the exe's object table; corrected by the port's
// ruling).
static void NGResolveStaticEffectPosition(const ITEM_INFO *stand_in, const NG_ADD_EFFECT *rec, PHD_VECTOR *out, int32_t ahead) {
	const int32_t dx = (rec->disp_x == NG_ADD_EFFECT_DISP_IGNORE) ? 0 : rec->disp_x;
	const int32_t dy = (rec->disp_y == NG_ADD_EFFECT_DISP_IGNORE) ? 0 : rec->disp_y;
	const int32_t dz = ((rec->disp_z == NG_ADD_EFFECT_DISP_IGNORE) ? 0 : rec->disp_z) + ahead;
	float px = (float)(uint32_t)(stand_in->pos.x_pos + dx);
	float pz = (float)(uint32_t)(stand_in->pos.z_pos + dz);
	const int32_t degrees = (int32_t)stand_in->pos.y_rot / 182;
	NGRotatePointDegrees((float)(uint32_t)stand_in->pos.x_pos, (float)(uint32_t)stand_in->pos.z_pos, &px, &pz, degrees);
	out->x = (int32_t)(int64_t)px;
	out->y = stand_in->pos.y_pos + dy;
	out->z = (int32_t)(int64_t)pz;
}

// Where the effect hangs: the item's position, offset by DispX/Y/Z from the
// chosen JOINT_. GetJointAbsPosition does the joint+displacement transform, but
// it hard-fails on invalid animation data, so it is only used when a joint or a
// displacement is actually requested and the item's animation is sane.
static bool NGResolveAddEffectPosition(ITEM_INFO *item, const NG_ADD_EFFECT *rec, PHD_VECTOR *out, int32_t ahead = 0) {
	if (item->object_number == NG_ADD_EFFECT_STATIC_STAND_IN) {
		NGResolveStaticEffectPosition(item, rec, out, ahead);
		return true;
	}

	int32_t dx = (rec->disp_x == NG_ADD_EFFECT_DISP_IGNORE) ? 0 : rec->disp_x;
	int32_t dy = (rec->disp_y == NG_ADD_EFFECT_DISP_IGNORE) ? 0 : rec->disp_y;
	int32_t dz = (rec->disp_z == NG_ADD_EFFECT_DISP_IGNORE) ? 0 : rec->disp_z;

	// No shortcut for "joint 0, no displacement" (log 808): TRNG's workers
	// always ask the engine for the joint's position (0x10060aff ->
	// GetJointAbsPosition through the pointer at 0x101598f8), and mesh 0 is
	// NOT the item's origin when the animation frame carries an offset -
	// Another Bloody Christmas's arrows (ANIMATING4, level 2) fly inside their
	// animation, and their mist trail stayed at the launcher.

	if (item->anim_number < 0 || item->anim_number >= num_anims) {
		// Would trip GetJointAbsPosition's fatal error. Fall back to the origin
		// rather than take the game down for a decoration.
		out->x = item->pos.x_pos;
		out->y = item->pos.y_pos;
		out->z = item->pos.z_pos;
		return true;
	}

	out->x = dx;
	out->y = dy;
	out->z = dz + ahead;
	GetJointAbsPosition(item, out, (int32_t)rec->joint_type);
	return true;
}

// The smoke and the blood worker (1.3.0.7 0x10061ba4, 0x10095a00) turn the
// item's X rotation while the joint's position is computed and put it back:
// FADD flag 8 adds 0x4000, 0x10 adds 0x7fff (so written), 0x20 takes 0x4000
// away - each tested by itself, so they add up (log 834).
static void NGResolveAddEffectPositionPitched(ITEM_INFO *item, const NG_ADD_EFFECT *rec, PHD_VECTOR *out) {
	const int16_t x_rot = item->pos.x_rot;

	// A flags word of 0xffff is NG_Center's "ignore", and TRNG reads it raw -
	// its record builder (0x1007c869) copies the word unchanged - so every
	// flag is on and the three add up to half a turn: the joint is mirrored
	// through the item's origin, for an upright item under the floor. Kitten
	// Adventure's blood record (level 2, effect 1) is such a word. DEVIATION,
	// by the port's ruling (an error of the original, log 834):
	// that one word is not pitched, the blood stays at the joint where it was
	// when the game was played.
	if (rec->flags_fadd == 0xffff) {
		NGResolveAddEffectPosition(item, rec, out);
		return;
	}

	if (rec->flags_fadd & 0x08) item->pos.x_rot += 0x4000;
	if (rec->flags_fadd & 0x10) item->pos.x_rot += 0x7fff;
	if (rec->flags_fadd & 0x20) item->pos.x_rot -= 0x4000;

	NGResolveAddEffectPosition(item, rec, out);
	item->pos.x_rot = x_rot;
}

// The facing both workers hand on: the item's, turned by FADD_ROTATE_90
// (0x2000), _180 (0x4000), _270 (0x800).
static int16_t NGAddEffectFacing(const ITEM_INFO *item, const NG_ADD_EFFECT *rec) {
	int16_t angle = item->pos.y_rot;

	if (rec->flags_fadd & 0x2000) angle += 0x4000;
	if (rec->flags_fadd & 0x4000) angle += (int16_t)0x8000;
	if (rec->flags_fadd & 0x800) angle += (int16_t)0xC000;

	return angle;
}

// T4P_DEBUG_FORCE_ADD_EFFECT="<effect id>[,<item number>]"
// Attaches an AddEffect record without reaching its trigger. Item defaults to
// Lara. This is the only way to see a given record's light in isolation - the
// level's own attaches sit behind trigger groups that need their own invokers.
static void NGDebugForceAddEffect() {
	const char *spec = T4P_GETENV("T4P_DEBUG_FORCE_ADD_EFFECT");
	if (!spec) {
		return;
	}
	static bool forced = false;
	static int32_t delay = 0;
	if (forced || ++delay < 30) {
		return;
	}
	forced = true;

	// A semicolon-separated list, so a whole CLUSTER of records can be attached
	// at once - the level's halo-shaped effects (ids 0x46-0x4c) only read as a
	// halo when all seven are present, and attaching them one at a time just
	// shows seven unrelated blobs.
	for (const char *cursor = spec; cursor && *cursor; ) {
		int32_t effect_id = 0, item_number = -1;
		if (sscanf(cursor, "%d,%d", &effect_id, &item_number) < 1) {
			break;
		}
		if (item_number < 0) {
			item_number = lara.item_number;
		}
		const NG_ADD_EFFECT *rec = (effect_id >= 0 && effect_id < MAX_NG_ADD_EFFECTS) ? &current_add_effects[effect_id] : NULL;
		fprintf(stderr, "T4P_DEBUG_FORCE_ADD_EFFECT: effect %d -> item %d (type=%u intensity=%u colour=%u joint=%u disp=(%d,%d,%d))\n",
		        effect_id, item_number,
		        rec ? rec->effect_type : 0, rec ? rec->light_intensity : 0, rec ? rec->light_color : 0,
		        rec ? rec->joint_type : 0, rec ? rec->disp_x : 0, rec ? rec->disp_y : 0, rec ? rec->disp_z : 0);
		fflush(stderr);
		NGAddEffectToItem((int16_t)item_number, (uint8_t)effect_id);

		const char *next = strchr(cursor, ';');
		cursor = next ? next + 1 : NULL;
	}
}

static void NGRunAddEffect(ITEM_INFO *item, int16_t item_number, uint8_t effect_id, const NG_ADD_EFFECT *rec);

// Whether an effect ends this frame: its object is gone, has left the animation
// or state it was bound to, or its time is up.
//
// "Gone", unless FADD_IGNORE_STATUS: an object whose slot saves its animation
// (Lara, enemies, ANIMATINGs, doors, traps ...) when it is removed or dead - NOT
// when it has not been switched on, so a lamp hung on an ANIMATING nothing ever
// triggers burns; any other (pickups, projectiles) when it is not an active item.
// Until log 1053 the port asked every object to be active or triggered, and only
// waited while it was not: a mist on an ANIMATING of Coyote Creek 2 was never seen.
//
// A STATIC (log 1203) is gone when its mesh flag 1 is clear (shattered or removed; TRNG's
// test of the stand-in's OCB, which OttieneStatic fills from the mesh's flags). It has
// no animation or state: a record bound to them lasts while the static stands - TRNG
// compares memory read before its item table there (the port's ruling).
static bool NGAddEffectHasEnded(NG_ACTIVE_ADD_EFFECT *active, const ITEM_INFO *item, const NG_ADD_EFFECT *rec,
                                bool static_present = true) {
	if (!(rec->flags_fadd & FADD_IGNORE_STATUS)) {
		const bool gone = active->is_static ? !static_present
		                  : objects[item->object_number].save_anim ? (item->flags & IFL_CLEARBODY) != 0 : !item->active;
		if (gone)
			return true;
	}
	bool timeless = (rec->flags_fadd & FADD_DURATE_SINGLE_FRAME) != 0;
	if (rec->flags_fadd & FADD_DURATE_ANIMATION) {
		if (!active->is_static && active->start_anim != item->anim_number)
			return true;
		timeless = true;
	}
	if (rec->flags_fadd & FADD_DURATE_STATEID) {
		if (!active->is_static && active->start_state != item->current_anim_state)
			return true;
		timeless = true;
	}
	if (timeless)
		return false;
	if (active->frames_left != 0xffff)
		active->frames_left--;
	return active->frames_left == 0;
}

// DurateEmit / DuratePause. The count is a byte, the two durations are SIGNED
// words, and the frame that ends one part already belongs to the other: 10 / 10
// is eleven frames on and eleven off, and a record that leaves both IGNORE (-1)
// and does not say CONTINUE_EMIT gives its smoke or flame every second frame -
// every frame, twice as much, until log 1053.
static bool NGAddEffectEmitsNow(NG_ACTIVE_ADD_EFFECT *active, const NG_ADD_EFFECT *rec) {
	if (rec->flags_fadd & FADD_CONTINUE_EMIT)
		return true;
	const int16_t part = (int16_t)(active->pausing ? rec->durate_pause : rec->durate_emit);
	if ((int16_t)active->cycle_count >= part) {
		active->cycle_count = 0;
		active->pausing = !active->pausing;
		return !active->pausing;
	}
	active->cycle_count++;
	return !active->pausing;
}

void NGUpdateAddEffects() {
	NGDebugForceAddEffect();

	for (int32_t i = 0; i < MAX_NG_ACTIVE_ADD_EFFECTS; i++) {
		NG_ACTIVE_ADD_EFFECT *active = &ng_active_add_effects[i];
		if (active->item_number < 0) {
			continue;
		}
		if (active->item_number >= ITEM_COUNT) {
			active->item_number = -1;
			continue;
		}

		const NG_ADD_EFFECT *rec = active->own_record ? &active->record : &current_add_effects[active->effect_id];
		ITEM_INFO *item = &items[active->item_number];

		// A static's effect runs on a stand-in made from its mesh each frame, as TRNG's
		// OttieneStatic (1.3.0.7 0x1003801a) makes one: place, facing, room, no tilt. A
		// static the level does not have: the record goes, with TRNG's error line.
		static ITEM_INFO static_stand_in;
		bool static_present = true;
		if (active->is_static) {
			int32_t static_room = -1;
			const MESH_INFO *mesh = NGResolveStaticMesh((uint32_t)active->item_number, &static_room);
			if (!mesh) {
				NGLog(NG_LOG_TYPE_ERROR, "AddEffect: cannot locate static with NGLE index %d - effect %u removed",
				      active->item_number, active->effect_id);
				*active = NG_ACTIVE_ADD_EFFECT();
				continue;
			}
			memset(&static_stand_in, 0, sizeof(static_stand_in));
			static_stand_in.pos.x_pos = mesh->x;
			static_stand_in.pos.y_pos = mesh->y;
			static_stand_in.pos.z_pos = mesh->z;
			static_stand_in.pos.y_rot = mesh->y_rot;
			static_stand_in.room_number = (int16_t)static_room;
			static_stand_in.object_number = NG_ADD_EFFECT_STATIC_STAND_IN;
			static_present = (mesh->Flags & 1) != 0;
			item = &static_stand_in;
		}

		// TRNG's own order of tests (0x1004eddb on; log 1053). What ends an effect
		// ends it for good - nothing waits here for an object to be switched on.
		if (NGAddEffectHasEnded(active, item, rec, static_present)) {
			if (T4P_GETENV("T4P_DEBUG_ADD_EFFECT")) {
				fprintf(stderr, "ADDEFFECT: GlobalCounter=%u effect %u on item %d (slot %d) is over\n",
				        (uint32_t)GlobalCounter, active->effect_id, active->item_number, item->object_number);
				fflush(stderr);
			}
			*active = NG_ACTIVE_ADD_EFFECT();
			continue;
		}
		if (!NGAddEffectEmitsNow(active, rec)) {
			continue;
		}

		if (T4P_GETENV("T4P_DEBUG_ADD_EFFECT")) {
			// One line per attachment the first time it emits - with its object's
			// state, since an object need not be switched on (NGAddEffectHasEnded).
			if (!active->reported) {
				active->reported = true;
				PHD_VECTOR dbg;
				NGResolveAddEffectPosition(item, rec, &dbg);
				fprintf(stderr, "ADDEFFECT/APPLY: type %u effect %u item %d (slot %d active %d status %d flags %#x) at (%d,%d,%d) joint %u emit=%u pause=%u\n",
				        rec->effect_type, active->effect_id, active->item_number, item->object_number, (int32_t)item->active,
				        (int32_t)item->status, (uint32_t)(uint16_t)item->flags, dbg.x, dbg.y, dbg.z,
				        rec->joint_type, rec->durate_emit, rec->durate_pause);
				fflush(stderr);
			}
		}

		NGRunAddEffect(item, active->item_number, active->effect_id, rec);
	}
}

// TRNG's AddEffect executor (1.3.0.7 0x1004b3b9): the type switch alone - no emit / pause
// cycle and no status gate, which are NGUpdateAddEffects' (the attachment's). A dart with
// DRT_ADD_EFFECT runs it once a frame in flight (log 882).
static void NGRunAddEffect(ITEM_INFO *item, int16_t item_number, uint8_t effect_id, const NG_ADD_EFFECT *rec) {
	static bool reported_type[16] = {};

	switch (rec->effect_type) {
		case NG_ADD_LIGHT_FLAT:
		case NG_ADD_LIGHT_BLINK: {
			PHD_VECTOR pos;
			NGResolveAddEffectPosition(item, rec, &pos);

			int32_t r, g, b;
			NGResolveAddEffectColor(rec->light_color, &r, &g, &b);

			// The script's Intensity lands in exactly TriggerDynamic's own
			// falloff range: this level uses 5-20 and the engine's own calls
			// use 10-31, which it clamps at 31.
			int32_t falloff = (int32_t)rec->light_intensity;
			if (falloff < 1) falloff = 1;
			if (falloff > 31) falloff = 31;

			// The manual: "the same as a flare light" - it is one: the light that
			// moves about its place (log 1056; until then one that stood still and
			// changed its brightness).
			if (rec->effect_type == NG_ADD_LIGHT_BLINK)
				NGFlareBlinkLight(&pos, falloff, r, g, b);
			else
				TriggerDynamic(pos.x, pos.y, pos.z, falloff, r, g, b);
			break;
		}
		case NG_ADD_LIGHT_GLOVE: {
			// "This light has the shape of a sphere ... like the yellow halo
			// around the lights in a fogged night." TRNG's case 8 (0x10061091)
			// is one call to the exe's TriggerLightningGlow (0x43ACC0) with
			// B | G<<8 | R<<16 | Intensity<<24 - a camera-facing glow sprite of
			// Size = Intensity + (rand & 3) at Scalar 3, culled 16 sectors from
			// Lara. No dynamic light: the halo lights nothing around it. Easter
			// Gardens' eggs use Intensity 40; MatM's title boulder 1000, of which
			// the byte shift keeps 232.
			PHD_VECTOR pos;
			NGResolveAddEffectPosition(item, rec, &pos);

			int32_t r, g, b;
			NGResolveAddEffectColor(rec->light_color, &r, &g, &b);

			TriggerLightningGlow(pos.x, pos.y, pos.z, RGBA(r, g, b, rec->light_intensity & 0xff));

			if (T4P_GETENV("T4P_DEBUG_ADD_EFFECT")) {
				static int32_t glove_log = 0;
				if (++glove_log < 4) {
					fprintf(stderr, "ADDEFFECT/GLOVE: item %d pos=(%d,%d,%d) size=%d rgb=(%d,%d,%d)\n",
					        item_number, pos.x, pos.y, pos.z, rec->light_intensity & 0xff, r, g, b);
					fflush(stderr);
				}
			}
			break;
		}
		case NG_ADD_LIGHT_SPOT: {
			// "A cone of light following a given direction like the headlight of
			// the SIDECAR" - and that very lamp: TRNG's helper (1.3.0.7
			// 0x10060f86, case 7) takes a second point MaxDistance sectors
			// further along the joint's z axis and calls the exe's LaraTorch
			// with the Intensity as its brightness (both a byte in TRNG's
			// record; the lamp's colour and its reach are the exe's). Until log
			// 1043 a round dynamic light pushed ahead of the item. No installed
			// script has a record of this type.
			PHD_VECTOR from, to;
			NGResolveAddEffectPositionPitched(item, rec, &from);
			NGResolveAddEffectPosition(item, rec, &to, (int32_t)(rec->light_max_spot_distance & 0xff) << 10);
			LaraTorch(&from, &to, NGAddEffectFacing(item, rec), rec->light_intensity & 0xff);
			break;
		}
		case NG_ADD_FLAME: {
			PHD_VECTOR pos;
			NGResolveAddEffectPosition(item, rec, &pos);
			// body_part -1 = "at this world position" (as lara1gun.cpp uses it);
			// type 2 is the variant the FLAME_EMITTER object itself uses, which
			// is the closest analogue to attaching a standing flame to a prop.
			TriggerFireFlame(pos.x, pos.y, pos.z, -1, 2);
			break;
		}
		case NG_ADD_SMOKE: {
			// TRNG's smoke worker (1.3.0.7 0x10061ba4, executor case 0x1004b435)
			// takes the item, the joint, the displacement and the FADD_ flags -
			// NO Extra value. Without FADD_SMOKE_EXHAUST (0x400) it calls the
			// exe's TriggerGunSmoke(x, y, z, 0, 0, 0, 0, 1, 16); with it,
			// TriggerExhaustSmoke(x, y, z, angle, 20, 1) - the motorbike's - where
			// the angle is the item's facing turned by FADD_ROTATE_90 / _180 /
			// _270. Until log 804 this was TriggerRocketSmoke, a guess.
			// Flags 8 / 0x10 / 0x20 pitch the item while the position is
			// computed (since log 834; no installed record sets one).
			PHD_VECTOR pos;
			NGResolveAddEffectPositionPitched(item, rec, &pos);
			if (rec->flags_fadd & 0x400) {
				T4PlusTriggerBikeExhaustSmoke(pos.x, pos.y, pos.z, NGAddEffectFacing(item, rec), 20, 1);
			} else {
				TriggerGunSmoke(pos.x, pos.y, pos.z, 0, 0, 0, 0, 1, 16);
			}
			break;
		}
		case NG_ADD_BLOOD: {
			// TRNG's blood worker (1.3.0.7 0x10095a00, executor case
			// 0x1004b403; log 834): the exe's DoBloodSplat(x, y, z,
			// (GetRandomControl() & 3) + 3, facing, the item's room) - three to
			// six drops a frame along the item's facing (turned by the
			// ROTATE flags), the underwater blood in a water room. Like the
			// smoke it gets no Extra value. Until then this was one drop of
			// TriggerBlood, in air and water alike.
			PHD_VECTOR pos;
			NGResolveAddEffectPositionPitched(item, rec, &pos);
			const int16_t speed = (int16_t)((GetRandomControl() & 3) + 3);
			DoBloodSplat(pos.x, pos.y, pos.z, speed, NGAddEffectFacing(item, rec), item->room_number);
			if (T4P_GETENV("T4P_DEBUG_ADD_EFFECT")) {
				static int32_t blood_log = 0;
				if (++blood_log < 6) {
					fprintf(stderr, "ADDEFFECT/BLOOD: effect %u item %d drops=%d facing=%d room=%d water=%d pos=(%d,%d,%d)\n",
					        effect_id, item_number, speed, NGAddEffectFacing(item, rec), item->room_number,
					        (room[item->room_number].flags & ROOM_UNDERWATER) != 0, pos.x, pos.y, pos.z);
					fflush(stderr);
				}
			}
			break;
		}
					case NG_ADD_MIST: {
			// TRNG ADD_MIST, faithful to Tomb_NextGeneration.dll (executor
			// @0x1004B4B3, worker @0x10060771): it spawns `Number Of Mist Balls`
			// sparks TOTAL - one per ball, at fixed per-count offsets - coloured
			// from the MIST_COL table, sized from `Size Of Mist Ball`, lived from
			// `Persistence Of Mist`, every 30Hz tick (NGUpdateAddEffects runs at the
			// same rate as TRNG's executor - no throttle). See TriggerAddMist.
			//
			// This used to call TriggerWaterfallMist (a fixed 4-spark, size-12, WHITE
			// ring) once PER ball, wrong three ways: a balls=1 record still drew 4
			// spread puffs (the reported "4 sources"), the mist was white not the
			// record colour (ABC's pickup is MIST_COL_AZURE=5, blue-green), and the
			// fixed size 12 ignored the record's small Size. A wibble throttle was
			// then bolted on to fight the over-spawn; the correct 1-spark-per-ball
			// emitter makes it neither needed nor faithful, so it is gone.
			PHD_VECTOR pos;
			NGResolveAddEffectPosition(item, rec, &pos);
			// 0xFFFF IGNORE defaults, from the DLL setup @0x100619FC: count->1,
			// size->5; persistence's manual default is 6.
			int32_t count = (rec->mist_ball_count == 0xFFFF) ? 1 : (int32_t)rec->mist_ball_count;
			int32_t size = (rec->mist_size == 0xFFFF) ? 5 : (int32_t)rec->mist_size;
			int32_t persistence = (rec->mist_persistence == 0xFFFF || rec->mist_persistence == 0) ? 6 : (int32_t)rec->mist_persistence;
			if (T4P_GETENV("T4P_DEBUG_ADD_EFFECT")) {
				static int32_t mist_log = 0;
				if (++mist_log < 6) {
					fprintf(stderr, "ADDEFFECT/MIST: effect %u item %d count=%d size=%d color=%u persistence=%d pos=(%d,%d,%d)\n",
					        effect_id, item_number, count, size, rec->mist_color,
					        persistence, pos.x, pos.y, pos.z);
					fflush(stderr);
				}
			}
			TriggerAddMist(pos.x, pos.y, pos.z, item->pos.y_rot >> 4, count, size, (int32_t)rec->mist_color, persistence);
			break;
		}
		default: {
			uint16_t t = rec->effect_type;
			if (t < 16 && !reported_type[t]) {
				reported_type[t] = true;
				NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
				      "AddEffect type %u is not a known ADD_ type (1-8 are implemented); effect id %u on item %d does nothing",
				      t, effect_id, item_number);
			}
			break;
		}
	}
}

// The attachments as TRNG's own records, type 12 (AZ_ADD_EFFECT; the builder is
// Paolone's PreparaAzioneAddEffect, 1.3.0.7 0x1007c869): +2 item, +4 frames left,
// +6 type (byte), +7 joint (byte), +8 displacement x / y / z, +0xE FADD_ flags,
// +0x10 effect id, +0x12 pausing (byte), +0x13 count (byte), +0x14 DurateEmit,
// +0x16 animation, +0x18 DuratePause, +0x1A state, +0x1C..+0x1F the Extra fields.
// Level items only, as chunk 0x843A.
//
// A lift's blood (own record) is written as CreaSangueLara builds it (1.3.0.7
// 0x10095eb6, log 1163): Lara, its frames left, ADD_BLOOD, the joint and displacement,
// flags 0, effect id 0xffff, DurateEmit / DuratePause, Extras 0. TRNG's tick reads its
// id through VetID[-1] - the high word of the effect count before that table, 0 - and
// so runs the record on its own values. TRNG leaves +0x12 / +0x13 as the slot's last
// record had them (CreaNuovaAzioneProgressiva clears nothing); the port starts at 0.
//
// An effect on a STATIC (actions 83 / 84, log 1203) is written as TRNG writes it: the
// static's NGLE index negated in +2; the animation / state words 0 (TRNG copies them from
// memory before its item table). Static 0 is left out - "-0" names moveable item 0 to
// TRNG; the port's chunk 0x8476 carries it, so Windows loading our save lacks only that one.
int32_t NGSynthesizeAddEffectRecords(NGProgressiveAction *out, int32_t max_out) {
	int32_t n = 0;
	for (int32_t i = 0; i < MAX_NG_ACTIVE_ADD_EFFECTS && n < max_out; i++) {
		const NG_ACTIVE_ADD_EFFECT *active = &ng_active_add_effects[i];
		if (active->item_number < 0)
			continue;
		// (One on a thing made during play goes in when the save holds that thing: log 1252.)
		if (active->is_static ? active->item_number == 0 : sgSavedItemNumber(active->item_number) < 0)
			continue;
		const NG_ADD_EFFECT *rec = active->own_record ? &active->record : &current_add_effects[active->effect_id];
		NGProgressiveAction *r = &out[n++];
		memset(r, 0, sizeof(*r));
		r->type = AZ_ADD_EFFECT;
		r->item_index = active->is_static ? (int16_t)-active->item_number : active->item_number;
		r->duration = active->frames_left;
		r->argument1_u8[0] = (uint8_t)rec->effect_type;
		r->argument1_u8[1] = (uint8_t)rec->joint_type;
		r->argument2_s16[0] = rec->disp_x;
		r->argument2_s16[1] = rec->disp_y;
		r->argument2_s16[2] = rec->disp_z;
		r->argument2_u16[3] = rec->flags_fadd;
		r->argument2_s16[4] = active->own_record ? (int16_t)-1 : (int16_t)active->effect_id;
		r->argument2_u8[10] = active->pausing;
		r->argument2_u8[11] = active->cycle_count;
		r->argument2_u16[6] = rec->durate_emit;
		r->argument2_u16[8] = rec->durate_pause;
		if (!active->is_static && (rec->flags_fadd & (FADD_DURATE_ANIMATION | FADD_DURATE_STATEID))) {
			r->argument2_s16[7] = active->start_anim;
			r->argument2_s16[9] = active->start_state;
		}
		// An Extra the script leaves out or sets to IGNORE: TRNG's defaults.
		switch (rec->effect_type) {
			case NG_ADD_MIST:
				r->argument2_u8[20] = rec->mist_ball_count == 0xffff ? 1 : (uint8_t)rec->mist_ball_count;
				r->argument2_u8[21] = rec->mist_size == 0xffff ? 12 : (uint8_t)rec->mist_size;
				r->argument2_u8[22] = rec->mist_color == 0xffff ? 0 : (uint8_t)rec->mist_color;
				r->argument2_u8[23] = (rec->mist_persistence == 0xffff || !rec->mist_persistence) ? 6 : (uint8_t)rec->mist_persistence;
				break;
			case NG_ADD_FLAME:
				r->argument2_s16[10] = (rec->flame_intensity && rec->flame_intensity != 0xffff) ? (int16_t)rec->flame_intensity
				                       : (rec->flags_fadd & FADD_FIRE_STRIP) ? -4000 : 1;
				r->argument2_u8[22] = rec->flame_burn_lara == 0xffff ? 0 : (uint8_t)rec->flame_burn_lara;
				r->argument2_u8[23] = rec->flame_direction == 0xffff ? 0 : (uint8_t)rec->flame_direction;
				break;
			case NG_ADD_LIGHT_FLAT:
			case NG_ADD_LIGHT_BLINK:
			case NG_ADD_LIGHT_SPOT:
			case NG_ADD_LIGHT_GLOVE:
				r->argument2_u8[21] = (rec->light_intensity && rec->light_intensity != 0xffff) ? (uint8_t)rec->light_intensity : 16;
				r->argument2_u8[22] = (rec->light_max_spot_distance && rec->light_max_spot_distance != 0xffff) ? (uint8_t)rec->light_max_spot_distance : 12;
				r->argument2_u8[23] = rec->light_color == 0xffff ? 0 : (uint8_t)rec->light_color;
				break;
		}
	}
	return n;
}

// The same record out of a save the Windows original wrote. It names the script's
// record by its id, so the values it repeats are the level's own again. A negative item
// is a static's (actions 83 / 84, log 1203): -item is its NGLE index. An item of 0 is
// moveable item 0, as TRNG reads it.
//
// Id 0xffff is TRNG's own record, which only CreaSangueLara builds: a lift's blood on
// Lara, from our saves and Windows's alike (log 1163). Its values are the record's.
bool NGRestoreAddEffectRecord(const NGProgressiveAction *r) {
	const int32_t effect_id = r->argument2_s16[4];
	if (effect_id == -1) {
		if (r->item_index < 0 || r->item_index >= level_items)
			return false;
		if (r->argument1_u8[0] != NG_ADD_BLOOD) {
			NGLog(NG_LOG_TYPE_ERROR, "AddEffect: a saved effect of TRNG's own, type %u on item %d, is not a lift's blood - dropped",
			      r->argument1_u8[0], r->item_index);
			return false;
		}
		NG_ACTIVE_ADD_EFFECT *active = NGAddOwnBloodEntry(r->item_index, r->argument1_u8[1], r->argument2_s16[0],
		                                                  r->argument2_s16[1], r->argument2_s16[2], r->duration,
		                                                  r->argument2_s16[6], r->argument2_s16[8]);
		if (!active)
			return false;
		active->record.flags_fadd = r->argument2_u16[3];
		active->pausing = r->argument2_u8[10] ? 1 : 0;
		active->cycle_count = r->argument2_u8[11];
		active->start_anim = r->argument2_s16[7];
		active->start_state = r->argument2_s16[9];
		return true;
	}
	if (r->item_index < 0) {
		if (effect_id < 0 || effect_id >= MAX_NG_ADD_EFFECTS)
			return false;
		return NGRestoreStaticAddEffect(-(int32_t)r->item_index, (uint8_t)effect_id, r->duration, r->argument2_u8[10],
		                                r->argument2_u8[11]);
	}
	if ((r->item_index >= level_items && RoomHoldingItem(r->item_index) < 0) || effect_id < 0 || effect_id >= MAX_NG_ADD_EFFECTS)
		return false;
	if (!NGAddEffectToItem(r->item_index, (uint8_t)effect_id, r->duration))
		return false;
	for (int32_t i = 0; i < MAX_NG_ACTIVE_ADD_EFFECTS; i++) {
		NG_ACTIVE_ADD_EFFECT *active = &ng_active_add_effects[i];
		if (active->item_number != r->item_index || active->own_record || active->is_static || active->effect_id != effect_id)
			continue;
		active->pausing = r->argument2_u8[10] ? 1 : 0;
		active->cycle_count = r->argument2_u8[11];
		active->start_anim = r->argument2_s16[7];
		active->start_state = r->argument2_s16[9];
		return true;
	}
	return false;
}

void NGEmitAddEffectOnce(int16_t item_number, int32_t effect_id) {
	if (item_number < 0 || item_number >= ITEM_COUNT || effect_id < 0 || effect_id >= MAX_NG_ADD_EFFECTS)
		return;
	const NG_ADD_EFFECT *rec = &current_add_effects[effect_id];
	if (rec->effect_type == 0)   // 0x1007c869: no record with that id - nothing
		return;
	NGRunAddEffect(&items[item_number], item_number, (uint8_t)effect_id, rec);
}

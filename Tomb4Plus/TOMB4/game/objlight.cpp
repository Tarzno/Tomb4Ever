#include "../tomb4/pch.h"
#include "objlight.h"
#include "trng/trng_script_parser.h"
#include "trng/trng.h"
#include "control.h"
#include "effect2.h"
#include "sound.h"
#include "../specific/function_stubs.h"
#include "sphere.h"
#include "../specific/3dmath.h"
#include "camera.h"
#include "tomb4fx.h"
#include "gameflow.h"
#include "lara.h"
#include "items.h"
#include "trep/trep_extras.h"

// Customize=CUST_LIGHT_OBJECT (log 782): SlotLight, Red, Green, Blue,
// Intensity, Time for AMBER_LIGHT, WHITE_LIGHT and BLINKING_LIGHT.
//
// TRNG keeps five dwords a light (cust block +0x6bd / +0x6d1 / +0x6e5;
// defaults 0x100ba617: amber 0, 0, 0, 18, -2048 - white 0, 0, 0, 16, 160 -
// blinking 255, 192, 16, 16, 30); its reader (0x1006b702) leaves a field the
// script says IGNORE. At every level load (0x100b9ffa) it writes into tomb4's
// three control routines: the BLINKING light's blue, green, red and falloff
// (one byte each - the blue and the falloff are `push imm8`, so 128 and up are
// negative) and its period; the amber light's step; the white light's
// threshold.
//
// The amber and the white light's own colour and intensity are not among
// those writes: TRNG's numeric patches 0xE2 (amber, body 0x100d8860 in
// 1.3.0.7) and 0xE3 (white, 0x100d8893) replace each routine's closing
// TriggerDynamic call (exe 0x45688B / 0x4569A8, NumericalTrngPatchesCode.txt
// Patch_E2 / Patch_E3) and read the fixed BaseCustomize struct every frame:
// red, green and blue are the routine's own values OR the record's (`or eax,
// [AmberLight.Blue]` ...), the falloff is the record's Intensity. The
// defaults (0, 0, 0 and 18 / 16) leave the stock light. An OR, not a
// replacement: a record colour of 255 holds that channel at full whatever
// the flicker, and with the white light's OCB 0 (no colour of its own) the
// light shines the record's colour steadily. A value above 255 keeps its low
// byte (TriggerDynamic stores bytes) - Peak Pyramid's green 468 is 212.
// Shadow of Darkness makes its blinking lights pure red; Peak Pyramid's six
// white lights are (6, 468, 255), intensity 15, Time 20.
static NG_LIGHT_OBJECT ng_light_objects[MAX_NG_LEVELS][3];
static bool ng_light_objects_ready = false;

static void NGResetLightObjects() {
	const NG_LIGHT_OBJECT defaults[3] = { { 0, 0, 0, 18, -2048 }, { 0, 0, 0, 16, 160 }, { 255, 192, 16, 16, 30 } };
	for (int32_t i = 0; i < MAX_NG_LEVELS; i++) {
		memcpy(ng_light_objects[i], defaults, sizeof(defaults));
	}
	ng_light_objects_ready = true;
}

static int32_t NGLightObjectIndex(int32_t slot) {
	return slot == AMBER_LIGHT ? 0 : slot == WHITE_LIGHT ? 1 : slot == BLINKING_LIGHT ? 2 : -1;
}

void NGSetLightObject(int32_t level, int32_t slot, const uint16_t* words) {
	if (!ng_light_objects_ready) {
		NGResetLightObjects();
	}
	const int32_t index = NGLightObjectIndex(slot);
	if (index < 0 || level < 0 || level >= MAX_NG_LEVELS) {
		NGLog(NG_LOG_TYPE_ERROR, "CUST_LIGHT_OBJECT: slot %d is not AMBER_LIGHT, WHITE_LIGHT or BLINKING_LIGHT (level %d)", slot, level);
		return;
	}
	// A [Title] record (level 0) is every level's: the case copies the light's five
	// dwords into the default block each level starts from (0x1006b82d, log 900), and
	// a level's own record then changes only the fields it does not leave IGNORE.
	const int32_t last = level == 0 ? MAX_NG_LEVELS : level + 1;
	for (int32_t lvl = level; lvl < last; lvl++) {
		NG_LIGHT_OBJECT* target = &ng_light_objects[lvl][index];
		if (words[0] != 0xffff) target->r = (int16_t)words[0];
		if (words[1] != 0xffff) target->g = (int16_t)words[1];
		if (words[2] != 0xffff) target->b = (int16_t)words[2];
		if (words[3] != 0xffff) target->intensity = (int16_t)words[3];
		if (words[4] != 0xffff) target->time = (int16_t)words[4];
	}
	const NG_LIGHT_OBJECT* light = &ng_light_objects[level][index];
	if (T4P_GETENV("T4P_DEBUG_LIGHT_OBJECT")) {
		fprintf(stderr, "T4P_DEBUG_LIGHT_OBJECT: level %d slot %d: colour %d %d %d, intensity %d, time %d\n", level, slot, light->r, light->g,
		        light->b, light->intensity, light->time);
	}
}

const NG_LIGHT_OBJECT* NGLightObject(int32_t slot) {
	if (!ng_light_objects_ready) {
		NGResetLightObjects();
	}
	const int32_t level = (ng_script_is_trng && gfCurrentLevel >= 0 && gfCurrentLevel < MAX_NG_LEVELS) ? gfCurrentLevel : -1;
	static const NG_LIGHT_OBJECT stock[3] = { { 0, 0, 0, 18, -2048 }, { 0, 0, 0, 16, 160 }, { 255, 192, 16, 16, 30 } };
	const int32_t index = NGLightObjectIndex(slot);
	return level < 0 ? &stock[index] : &ng_light_objects[level][index];
}

// T4P_DEBUG_LIGHT_OBJECT: the light an amber or white light hands TriggerDynamic,
// as the bytes it keeps, once a second per item.
static void NGDebugLightObject(int16_t item_number, int32_t slot, int32_t falloff, int32_t r, int32_t g, int32_t b) {
	if (!T4P_GETENV("T4P_DEBUG_LIGHT_OBJECT") || GlobalCounter % 30) {
		return;
	}
	fprintf(stderr, "T4P_DEBUG_LIGHT_OBJECT: gc=%d item %d slot %d ocb %d: falloff %d, colour %d %d %d\n", (int32_t)GlobalCounter, item_number, slot,
	        items[item_number].trigger_flags, falloff, r & 0xff, g & 0xff, b & 0xff);
}

void ControlPulseLight(int16_t item_number) {
	ITEM_INFO* item;
	int32_t sin, r, g, b;

	item = &items[item_number];

	if (!TriggerActive(item))
		return;

	if (!flip_stats[4] && gfLevelFlags & GF_PULSE)
		return;

	if (item->trigger_flags == 1) {
		item->trigger_flags = 0;
		FlashFadeR = 128;
		FlashFadeG = 255;
		FlashFadeB = 255;
		FlashFader = 32;
		camera.bounce = -128;
		SoundEffect(SFX_BOULDER_FALL, 0, 0);
		SoundEffect(SFX_EXPLOSION2, 0, 0);
	} else if (item->trigger_flags == 2) {
		SoundEffect(SFX_MAPPER_PYRAMID_OPEN, &item->pos, 0);

		if (room[camera.pos.room_number].flags & ROOM_NOT_INSIDE) {
			FlashFadeR = 64;
			FlashFadeG = 128;
			FlashFadeB = 128;
			FlashFader = 32;
		}
	}

	// 0xC49510 (log 1300): OCB hundreds = speed, tens = size, ones = colour. The exe writes the speed into the `add` the
	// light before it has passed, so there each light has its neighbour's; here its own.
	const int32_t ocb = item->trigger_flags;
	const bool by_ocb = trep_extras.pulse_light_ocb;
	item->item_flags[0] += by_ocb ? (int16_t)-((ocb / 100) << 7) : (int16_t)NGLightObject(AMBER_LIGHT)->time;   // -2048; TRNG writes the operand at 0x45683C
	sin = abs(phd_sin(item->item_flags[0] + ((item->pos.y_pos & 0x3FFF) << 2)) >> 6);

	if (sin > 255)
		sin = 255;

	r = (sin * 64) >> 9;
	g = (sin * 255) >> 9;
	b = (sin * 255) >> 9;
	if (by_ocb) {
		static const uint8_t strong[7] = { 6, 2, 4, 5, 3, 1, 7 };   // bit 0 red, 1 green, 2 blue: cyan, green, blue, magenta, yellow, red, white
		const int32_t colour = strong[ocb % 10 > 6 ? 0 : ocb % 10], full = (sin * 255) >> 9, dim = (sin * 64) >> 9;
		NGDebugLightObject(item_number, AMBER_LIGHT, (ocb % 100 / 10 + 1) << 3, colour & 1 ? full : dim, colour & 2 ? full : dim, colour & 4 ? full : dim);
		TriggerDynamic(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, (ocb % 100 / 10 + 1) << 3,
		               colour & 1 ? full : dim, colour & 2 ? full : dim, colour & 4 ? full : dim);
		return;
	}

	// TRNG's patch 0xE2 (header above): 18 and the colour come from the record.
	const NG_LIGHT_OBJECT* light = NGLightObject(AMBER_LIGHT);
	NGDebugLightObject(item_number, AMBER_LIGHT, light->intensity, r | light->r, g | light->g, b | light->b);
	TriggerDynamic(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, light->intensity, r | light->r, g | light->g, b | light->b);
}

void ControlElectricalLight(int16_t item_number) {
	ITEM_INFO* item;
	int32_t shade, r, g, b;

	item = &items[item_number];

	if (!TriggerActive(item)) {
		item->item_flags[0] = 0;
		return;
	}

	if (item->item_flags[0] < 16) {
		shade = (GetRandomControl() & 0x3F) << 2;
		item->item_flags[0]++;
	} else {
		if (item->item_flags[0] >= 96) {
			if (item->item_flags[0] >= (int16_t)NGLightObject(WHITE_LIGHT)->time)   // 160; operand at 0x45693C
				shade = 255 - (GetRandomControl() & 0x1F);
			else {
				shade = 96 - (GetRandomControl() & 0x1F);

				if (!(GetRandomControl() & 0x1F) && item->item_flags[0] > 128)
					item->item_flags[0] = 160;
				else
					item->item_flags[0]++;
			}
		} else {
			if (wibble & 0x3F && GetRandomControl() & 7)
				shade = GetRandomControl() & 0x3F;
			else
				shade = 192 - (GetRandomControl() & 0x3F);

			item->item_flags[0]++;
		}
	}

	r = ((shade * (item->trigger_flags & 0x1F)) << 3) >> 8;
	g = (shade * ((item->trigger_flags >> 2) & 0xF8)) >> 8;
	b = (shade * ((item->trigger_flags >> 7) & 0xF8)) >> 8;
	// TRNG's patch 0xE3 (header above): 16 and the colour come from the record.
	const NG_LIGHT_OBJECT* light = NGLightObject(WHITE_LIGHT);
	NGDebugLightObject(item_number, WHITE_LIGHT, light->intensity, r | light->r, g | light->g, b | light->b);
	TriggerDynamic(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, light->intensity, r | light->r, g | light->g, b | light->b);
}

void ControlBlinker(int16_t item_number) {
	ITEM_INFO* item;
	PHD_VECTOR pos;

	item = &items[item_number];

	if (!TriggerActive(item))
		return;

	item->trigger_flags--;

	if (item->trigger_flags >= 3)
		item->mesh_bits = 1;
	else {
		pos.z = 0;
		pos.y = 0;
		pos.x = 0;
		GetJointAbsPosition(item, &pos, 0);
		// 16, 255, 192, 16 and 30 in tomb4: five operands TRNG fills from the
		// level's CUST_LIGHT_OBJECT record (0x456A3B .. 0x456A65).
		const NG_LIGHT_OBJECT* light = NGLightObject(BLINKING_LIGHT);
		TriggerDynamic(pos.x, pos.y, pos.z, (int8_t)light->intensity, (uint8_t)light->r, (uint8_t)light->g, (int8_t)light->b);
		item->mesh_bits = 2;

		if (item->trigger_flags < 0)
			item->trigger_flags = (int16_t)light->time;
	}
}

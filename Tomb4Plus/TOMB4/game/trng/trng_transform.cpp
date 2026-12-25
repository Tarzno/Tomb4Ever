#include "../../tomb4/pch.h"
#include "trng_transform.h"

#include "trng.h"
#include "trng_action.h"
#include "trng_extra_state.h"
#include "trng_progressive_action.h"
#include "trng_scale_item.h"
#include "trng_script_table.h"
#include "trng_triggergroup.h"
#include "../control.h"
#include "../gameflow.h"
#include "../items.h"
#include "../lara.h"
#include "../lot.h"
#include "../objects.h"
#include "../../specific/file.h"   // num_anims
#include "../../specific/function_stubs.h"
#include "../../tomb4/tomb4plus/t4plus_items.h"
#include "../../tomb4/tomb4plus/t4plus_objects.h"

// TRNG 1.3.1.0: the action at 0x10042a4d, the new object's maker at 0x1004ecfb (with CreateNewMoveable 0x1003020d), the
// tick at 0x100501a0. Paolone's source and the DLL agree. The record is TRNG's, so a save holds it in chunk 0x8007:
//   +2 the PARAM_TRANSFORMER id, +4 / +6 the last animation and frame of the old object, later the size (percent x 16) or
//   the transparency (x 256) and its step; [0] the old object, [1] the new one's slot and then its number, [2] the flags,
//   [3] Extra1, [4] Extra2 and then the frames of the size change left, [5] the phase and what has been done.
//
// Corrected by the port's ruling, errors of TRNG:
//  - without the cross fade, and with only the old object changing its size, the new one was never made;
//  - the old object was only put at x = 0 and lived on there (a second trigger made a second, unseen new one): it is removed;
//  - one record served one object at a time: the second of two guards was passed over;
//  - the new object was lost on the way out of the level, and a creature came back from a save without its AI data, which
//    the exe's creature routines use unchecked (savegame.cpp, sgSpawnDroppedLight).
// What follows from them or would crash: a size change is the object's own here, not its whole slot's - except the new
// object's change to a lasting size, which is the slot's as there (98 - 101, 437); it ends at the very size (TRNG's 30
// steps of a whole number end at 98 percent); Extra1 of 0 divides by zero there; the new object is in its animation's own
// state, and in the list of the room it is in; IGNORE for an animation or a frame = any.
enum {
	TAZ_WAIT_LAST_ANIM = 0,
	TAZ_WAIT_END_CROSS_FADE = 1,
	TAZ_COMPLETED = 2,
	TAZ_WAIT_END_SCALING = 3,
	TAZ_START_CROSS_FADE = 4,
	TAZ_START_SCALING = 5,
	TAZ_MASK_PHASE = 0x0fff,
	TAZ_FLAG_CREATE_TARGET = 0x1000,
	TAZ_FLAG_FROZEN_TARGET = 0x2000,
	TAZ_FLAG_FROZEN_SOURCE = 0x4000,
	TAZ_MASK_FLAGS = 0xf000,
};

#define NG_TRANSFORM_SCALE_FRAMES 30
#define NG_TRANSFORM_FULL_FADE 126

struct NGTransformRecord {
	uint32_t level;
	uint16_t record_id;
	int16_t trigger_group_source;
	uint16_t source_anim;
	uint16_t source_frame;
	uint16_t target_slot;
	int16_t trigger_group_target;
	uint16_t target_anim;
	uint16_t target_frame;
	uint16_t flags;
	int16_t extra1;
	int16_t extra2;
};

static NGScriptTable<NGTransformRecord> ng_transform_records;

bool NGRegisterTransformRecord(uint32_t level, const uint16_t* words, uint32_t word_count) {
	if (word_count < 11)
		return false;
	NGTransformRecord* record = &ng_transform_records.Add();
	record->level = level;
	record->record_id = words[0];
	record->trigger_group_source = (int16_t)words[1];
	record->source_anim = words[2];
	record->source_frame = words[3];
	record->target_slot = words[4];
	record->trigger_group_target = (int16_t)words[5];
	record->target_anim = words[6];
	record->target_frame = words[7];
	record->flags = words[8] == 0xffff ? 0 : words[8];
	record->extra1 = (int16_t)words[9];
	record->extra2 = (int16_t)words[10];
	return true;
}

// The last one with the id, as TRNG's table of ids keeps it - of this level: TRNG never empties that table.
static const NGTransformRecord* NGFindTransformRecord(uint16_t record_id) {
	for (int32_t i = ng_transform_records.Count() - 1; i >= 0; i--) {
		if (ng_transform_records[i].record_id == record_id && ng_transform_records[i].level == (uint32_t)gfCurrentLevel)
			return &ng_transform_records[i];
	}
	return NULL;
}

bool NGSlotIsTransformTarget(int32_t slot) {
	for (int32_t i = 0; i < ng_transform_records.Count(); i++) {
		if (ng_transform_records[i].target_slot == slot && ng_transform_records[i].level == (uint32_t)gfCurrentLevel)
			return true;
	}
	return false;
}

static int16_t* NGTransformWords(NGProgressiveAction* r) {
	return r->argument2_s16;
}

static int32_t NGTransformPhase(const NGProgressiveAction* r) {
	return (uint16_t)r->argument2_s16[5] & TAZ_MASK_PHASE;
}

static void NGTransformSetPhase(NGProgressiveAction* r, int32_t phase) {
	r->argument2_s16[5] = (int16_t)(((uint16_t)r->argument2_s16[5] & TAZ_MASK_FLAGS) | phase);
}

static bool NGTransformHas(const NGProgressiveAction* r, int32_t flag) {
	return ((uint16_t)r->argument2_s16[5] & flag) != 0;
}

static void NGTransformMark(NGProgressiveAction* r, int32_t flag) {
	r->argument2_s16[5] = (int16_t)((uint16_t)r->argument2_s16[5] | flag);
}

static void NGTransformFreeze(int32_t item_number) {   // action 58 with (E) 0
	if (!NGIsItemFrozen(item_number))
		NGSetItemFreezeTimer(item_number, 0xffff);
}

// The record keeps percent x 16 in 16 bits. 0 percent is shown as 1 (TRNG: "not scaled", the full size - log 1251).
static int32_t NGTransformLimitSize(int32_t percent) {
	return percent < 0 ? 0 : percent > 4095 ? 4095 : percent;
}

// The other end of the change is the size as built, whatever 98 - 101 or 437 have given the slot - as in TRNG.
static int32_t NGTransformEndSize(const NGTransformRecord* record, int32_t flags) {
	return NGTransformLimitSize((flags & TRANF_SCALE_TO) && record && record->extra2 != -1 ? record->extra2 : 100);
}

static bool NGTransformScalesSlot(int32_t flags) {
	return (flags & TRANF_SCALE_TARGET) && (flags & TRANF_SCALE_TO);
}

void NGTransformStart(int16_t item_number, uint16_t record_id) {
	const NGTransformRecord* record = NGFindTransformRecord(record_id);
	if (!record) {
		NGLog(NG_LOG_TYPE_ERROR, "NGAction 102: no PARAM_TRANSFORMER record with id %u", (uint32_t)record_id);
		return;
	}
	ITEM_INFO* item = T4PlusGetItemInfoForID(item_number);
	if (!item)
		return;
	// TRNG does both: Lara would be left at x = 0, and a second Lara becomes the player's.
	if (item == lara_item || record->target_slot == T4PlusGetLaraSlotID()) {
		NGLog(NG_LOG_TYPE_ERROR, "NGAction 102: Lara cannot be transformed or be the new object (record %u)", (uint32_t)record_id);
		return;
	}
	if (record->target_slot >= NUMBER_OBJECTS || !objects[record->target_slot].loaded) {
		NGLog(NG_LOG_TYPE_ERROR, "NGAction 102: the level has no object %u (record %u)", (uint32_t)record->target_slot, (uint32_t)record_id);
		return;
	}
	if (RoomHoldingItem(item_number) < 0)   // gone, or transformed already
		return;

	for (int32_t i = 0; i < progressive_action_count; i++) {
		const NGProgressiveAction* r = &progressive_actions[i];
		if (r->type == AZ_TRANSFORM_ITEM && r->argument2_s16[0] == item_number && (uint16_t)r->item_index == record_id)
			return;   // "already in progress"
	}

	NGProgressiveAction* r = NGCreateProgressiveAction();
	if (!r)
		return;
	r->type = AZ_TRANSFORM_ITEM;
	r->item_index = (int16_t)record_id;
	r->duration = record->source_anim;
	r->argument1_u16 = record->source_frame;
	int16_t* w = NGTransformWords(r);
	w[0] = item_number;
	w[1] = (int16_t)record->target_slot;
	w[2] = (int16_t)record->flags;
	w[3] = record->extra1;
	w[4] = record->extra2;
	w[5] = TAZ_WAIT_LAST_ANIM;

	NGStoreItemIndexConditional(item_number);
	if (record->trigger_group_source != -1)
		NGTriggerGroupFunction((uint16_t)record->trigger_group_source, 0);
}

// A creature without a place among the active ones is not drawn, and held still it cannot ask for one.
static void NGTransformShowCreature(int16_t item_number, ITEM_INFO* source) {
	ITEM_INFO* item = &items[item_number];
	if (!objects[item->object_number].intelligent || item->status != ITEM_INVISIBLE)
		return;
	const uint32_t source_status = source ? source->status : 0;
	if (EnableBaddieAI(item_number, 1))
		item->status = ITEM_ACTIVE;
	if (source)   // it may have lost its place to the new one
		source->status = source_status;
}

// The new object in the old one's place. False: it cannot be made, and the old one stays.
static bool NGTransformMakeTarget(NGProgressiveAction* r, int16_t source_number, bool freeze) {
	int16_t* w = NGTransformWords(r);
	if (NGTransformHas(r, TAZ_FLAG_CREATE_TARGET)) {
		if (freeze && !NGTransformHas(r, TAZ_FLAG_FROZEN_TARGET)) {
			NGTransformFreeze(w[1]);
			NGTransformMark(r, TAZ_FLAG_FROZEN_TARGET);
		}
		return true;
	}

	ITEM_INFO* source = &items[source_number];
	const int16_t slot = w[1];
	if (slot < 0 || slot >= NUMBER_OBJECTS || !objects[slot].loaded) {
		NGLog(NG_LOG_TYPE_ERROR, "NGAction 102: the level has no object %d", (int32_t)slot);
		return false;
	}
	const int16_t item_number = NGCreateNewMoveable(slot, source->pos.x_pos, source->pos.y_pos, source->pos.z_pos, source->room_number);
	if (item_number == NO_ITEM) {
		NGLog(NG_LOG_TYPE_ERROR, "NGAction 102: no free item for object %d", (int32_t)slot);
		return false;
	}
	w[1] = item_number;
	NGTransformMark(r, TAZ_FLAG_CREATE_TARGET);

	ITEM_INFO* item = &items[item_number];
	if (objects[slot].control)
		objects[slot].control(item_number);   // a creature takes its AI data here
	if (freeze) {
		NGTransformFreeze(item_number);
		NGTransformMark(r, TAZ_FLAG_FROZEN_TARGET);
	}

	const NGTransformRecord* record = NGFindTransformRecord((uint16_t)r->item_index);
	if (record && record->target_anim != 0xffff) {
		const int32_t anim = objects[slot].anim_index + record->target_anim;
		if (anim < num_anims) {
			const ANIM_STRUCT* a = &anims[anim];
			int32_t frame = a->frame_base + (record->target_frame == 0xffff ? 0 : record->target_frame);
			if (frame > a->frame_end)
				frame = a->frame_end;
			item->anim_number = (int16_t)anim;
			item->frame_number = (int16_t)frame;
			item->current_anim_state = a->current_anim_state;
			item->goal_anim_state = a->current_anim_state;
			item->required_anim_state = 0;
		} else {
			NGLog(NG_LOG_TYPE_ERROR, "NGAction 102: object %d has no animation %u", (int32_t)slot, (uint32_t)record->target_anim);
		}
	}
	item->pos = source->pos;
	item->shade = (int16_t)0xC210;
	if (item->room_number != source->room_number)
		ItemNewRoom(item_number, source->room_number);
	NGTransformShowCreature(item_number, source);
	return true;
}

// T4P_DEBUG_TRANSFORM=1: after every frame's step each running record - id, its eight words - and how its two objects
// look, and the end of each. frozen: held still; fade, size: NGTransformLook; slot's: the size of the whole slot.
static void NGTransformNote(const char* what, const NGProgressiveAction* r) {
	static const bool trace = T4P_GETENV("T4P_DEBUG_TRANSFORM") != NULL;
	if (!trace)
		return;
	const int16_t* w = r->argument2_s16;
	fprintf(stderr, "TRANSFORM: gc=%u %s id=%u %u %u %d %d %u %d %d %04x", (uint32_t)GlobalCounter, what, (uint32_t)(uint16_t)r->item_index,
	        (uint32_t)r->duration, (uint32_t)r->argument1_u16, (int32_t)w[0], (int32_t)w[1], (uint32_t)(uint16_t)w[2], (int32_t)w[3],
	        (int32_t)w[4], (uint32_t)(uint16_t)w[5]);
	for (int32_t k = 0; k < (NGTransformHas(r, TAZ_FLAG_CREATE_TARGET) ? 2 : 1); k++) {
		const ITEM_INFO* item = &items[w[k]];
		int16_t fade = 0;
		int32_t percent = 0, y_offset = 0;
		NGTransformLook(item, &fade, &percent);
		fprintf(stderr, " | item %d slot %d anim %d frame %d state %d status %d frozen %d pos (%d,%d,%d) %d room %d fade %d size %d slot's %d",
		        (int32_t)w[k], (int32_t)item->object_number, (int32_t)item->anim_number - objects[item->object_number].anim_index,
		        (int32_t)item->frame_number - anims[item->anim_number].frame_base, (int32_t)item->current_anim_state, (int32_t)item->status,
		        (int32_t)NGIsItemFrozen(w[k]), item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, (int32_t)item->pos.y_rot,
		        (int32_t)item->room_number, (int32_t)fade, percent, NGGetSlotScale(item->object_number, &y_offset));
	}
	fprintf(stderr, "\n");
	fflush(stderr);
}

static void NGTransformGiveUp(NGProgressiveAction* r, int16_t source_number) {
	if (NGTransformHas(r, TAZ_FLAG_FROZEN_SOURCE) && source_number >= 0 && source_number < ITEM_COUNT)
		NGSetItemFreezeTimer(source_number, 0);
	r->type = AZ_NONE;
}

static void NGTransformRemoveSource(int16_t item_number) {
	ITEM_INFO* item = &items[item_number];
	if (RoomHoldingItem(item_number) < 0)
		return;
	if (objects[item->object_number].intelligent && item->data)
		DisableBaddieAI(item_number);
	if (item_number < level_items)
		NGMarkSlotScriptKilled(item->object_number);
	const int32_t other_room = RoomHoldingItem(item_number);
	if (other_room != item->room_number) {   // KillItem looks in the room the item names
		const int16_t named_room = item->room_number;
		item->room_number = (int16_t)other_room;
		KillItem(item_number);
		item->room_number = named_room;
		return;
	}
	KillItem(item_number);
}

void NGTransformTick(NGProgressiveAction* r) {
	int16_t* w = NGTransformWords(r);
	const int16_t source_number = w[0];
	const int32_t flags = (uint16_t)w[2];
	ITEM_INFO* source = T4PlusGetItemInfoForID(source_number);
	const NGTransformRecord* record = NGFindTransformRecord((uint16_t)r->item_index);
	if (!source || !record) {   // (from a save of another version of the script)
		NGTransformGiveUp(r, source_number);
		return;
	}

	if (NGTransformPhase(r) == TAZ_WAIT_LAST_ANIM) {
		bool taken = RoomHoldingItem(source_number) < 0;
		for (int32_t i = 0; i < progressive_action_count && !taken; i++) {   // by another record
			const NGProgressiveAction* other = &progressive_actions[i];
			taken = other != r && other->type == AZ_TRANSFORM_ITEM && other->argument2_s16[0] == source_number &&
			        NGTransformPhase(other) != TAZ_WAIT_LAST_ANIM;
		}
		if (taken) {
			NGTransformNote("ended, its object is gone", r);
			r->type = AZ_NONE;
			return;
		}
		// It is still the new object of another: first that one ends (TRNG goes on at once, and hides it while it fades in).
		for (int32_t i = 0; i < progressive_action_count; i++) {
			const NGProgressiveAction* other = &progressive_actions[i];
			if (other->type == AZ_TRANSFORM_ITEM && NGTransformHas(other, TAZ_FLAG_CREATE_TARGET) && other->argument2_s16[1] == source_number)
				return;
		}
		if (r->duration != 0xffff && source->anim_number - objects[source->object_number].anim_index != r->duration)
			return;
		if (r->argument1_u16 != 0xffff && source->frame_number - anims[source->anim_number].frame_base != r->argument1_u16)
			return;
		if (flags & (TRANF_CROSS_FADE | TRANF_SCALE_FROM | TRANF_SCALE_TO)) {
			NGTransformFreeze(source_number);
			NGTransformMark(r, TAZ_FLAG_FROZEN_SOURCE);
		}
		NGTransformSetPhase(r, (flags & (TRANF_SCALE_FROM | TRANF_SCALE_TO)) ? TAZ_START_SCALING :
		                       (flags & TRANF_CROSS_FADE) ? TAZ_START_CROSS_FADE : TAZ_COMPLETED);
	}

	if (NGTransformPhase(r) == TAZ_START_SCALING) {
		if ((flags & TRANF_SCALE_TARGET) && !NGTransformMakeTarget(r, source_number, true)) {
			NGTransformGiveUp(r, source_number);
			return;
		}
		const int32_t slot = (flags & TRANF_SCALE_TARGET) ? record->target_slot : source->object_number;
		const int32_t begin = NGTransformLimitSize((flags & TRANF_SCALE_FROM) && w[4] != -1 ? w[4] : 100);
		const int32_t end = NGTransformEndSize(record, flags);
		r->duration = (uint16_t)(begin << 4);
		r->argument1_u16 = (uint16_t)(((end << 4) - (begin << 4)) / NG_TRANSFORM_SCALE_FRAMES);
		w[4] = NG_TRANSFORM_SCALE_FRAMES;
		if (flags & TRANF_SCALE_TARGET)
			NGEndSlotScaleRecord(slot);   // the newest change of a slot counts (log 1251)
		NGTransformSetPhase(r, TAZ_WAIT_END_SCALING);
	}

	if (NGTransformPhase(r) == TAZ_WAIT_END_SCALING) {
		const int32_t slot = (flags & TRANF_SCALE_TARGET) ? record->target_slot : source->object_number;
		r->duration = (uint16_t)(r->duration + r->argument1_u16);
		if (--w[4] <= 0) {
			w[4] = 0;
			r->duration = (uint16_t)(NGTransformEndSize(record, flags) << 4);
			if ((flags & TRANF_SCALE_TARGET) && !NGTransformScalesSlot(flags) && !NGSlotScaleRecordRuns(slot))
				NGSetSlotScale(slot, 0, 0);   // TRNG's end: the whole kind as built
			NGTransformSetPhase(r, (flags & TRANF_CROSS_FADE) ? TAZ_START_CROSS_FADE : TAZ_COMPLETED);
		}
		if (NGTransformScalesSlot(flags) && !NGSlotScaleRecordRuns(slot)) {
			const int32_t percent = r->duration >> 4;
			NGSetSlotScale(slot, (uint16_t)(percent < 1 ? 1 : percent), 0);
		}
	}

	if (NGTransformPhase(r) == TAZ_START_CROSS_FADE) {
		if (!NGTransformMakeTarget(r, source_number, true)) {
			NGTransformGiveUp(r, source_number);
			return;
		}
		const int32_t frames = w[3] > 0 ? w[3] : 1;
		const int32_t step = (NG_TRANSFORM_FULL_FADE << 8) / frames;
		r->duration = 0;
		r->argument1_u16 = (uint16_t)(step ? step : 1);
		NGTransformSetPhase(r, TAZ_WAIT_END_CROSS_FADE);
	}

	if (NGTransformPhase(r) == TAZ_WAIT_END_CROSS_FADE) {
		r->duration = (uint16_t)(r->duration + r->argument1_u16);
		const int32_t left = NG_TRANSFORM_FULL_FADE - (r->duration >> 8);
		source->after_death = (int16_t)(left > 0 ? NG_TRANSFORM_FULL_FADE - left : NG_TRANSFORM_FULL_FADE);
		items[w[1]].after_death = (int16_t)(left > 0 ? left : 0);
		if (left <= 0)
			NGTransformSetPhase(r, TAZ_COMPLETED);
		return;
	}

	if (NGTransformPhase(r) == TAZ_COMPLETED) {
		if (!NGTransformMakeTarget(r, source_number, false)) {
			NGTransformGiveUp(r, source_number);
			return;
		}
		const int16_t target_number = w[1];
		const int16_t trigger_group = record->trigger_group_target;
		if (NGTransformHas(r, TAZ_FLAG_FROZEN_TARGET))
			NGSetItemFreezeTimer(target_number, 0);
		if (NGTransformHas(r, TAZ_FLAG_FROZEN_SOURCE))
			NGSetItemFreezeTimer(source_number, 0);
		NGTransformNote("done", r);
		NGTransformRemoveSource(source_number);
		NGStoreItemIndexConditional(target_number);
		r->type = AZ_NONE;   // first, so that the group may transform something in its turn
		if (trigger_group != -1)
			NGTriggerGroupFunction((uint16_t)trigger_group, 0);
	}
}

bool NGTransformLook(const ITEM_INFO* item, int16_t* fade, int32_t* percent) {
	const int32_t number = (int32_t)(item - items);
	for (int32_t i = 0; i < progressive_action_count; i++) {
		const NGProgressiveAction* r = &progressive_actions[i];
		if (r->type != AZ_TRANSFORM_ITEM)
			continue;
		const int32_t phase = NGTransformPhase(r);
		const bool is_target = NGTransformHas(r, TAZ_FLAG_CREATE_TARGET) && r->argument2_s16[1] == number;
		if (phase == TAZ_WAIT_LAST_ANIM || (!is_target && r->argument2_s16[0] != number))
			continue;
		*fade = 0;
		*percent = 0;
		const bool fades = (r->argument2_s16[2] & TRANF_CROSS_FADE) && phase != TAZ_WAIT_END_SCALING && phase != TAZ_START_CROSS_FADE;
		if (fades) {
			const int32_t gone = r->duration >> 8 < NG_TRANSFORM_FULL_FADE ? r->duration >> 8 : NG_TRANSFORM_FULL_FADE;
			*fade = (int16_t)(is_target ? NG_TRANSFORM_FULL_FADE - gone : gone);
		}
		const int32_t flags = (uint16_t)r->argument2_s16[2];
		if ((flags & (TRANF_SCALE_FROM | TRANF_SCALE_TO)) && is_target == ((flags & TRANF_SCALE_TARGET) != 0) && !NGTransformScalesSlot(flags)) {
			*percent = fades ? NGTransformEndSize(NGFindTransformRecord((uint16_t)r->item_index), flags) : r->duration >> 4;
			if (*percent < 1)
				*percent = 1;
		}
		return true;
	}
	return false;
}

// The new object stands where the old one does as long as the record runs. Its number: the port writes the one it gets
// when the save is read (sgSavedItemNumber); TRNG writes the one it had, which is another's after a load if a flare or
// another thing made before it was gone.
void NGTransformAfterLoad(bool ports) {
	for (int32_t i = 0; i < progressive_action_count; i++) {
		NGProgressiveAction* r = &progressive_actions[i];
		if (r->type != AZ_TRANSFORM_ITEM)
			continue;
		int16_t* w = NGTransformWords(r);
		const NGTransformRecord* record = NGFindTransformRecord((uint16_t)r->item_index);
		if (!record || w[0] < 0 || w[0] >= ITEM_COUNT || RoomHoldingItem(w[0]) < 0) {
			NGLog(NG_LOG_TYPE_ERROR, "savegame: a transformation (record %u) without its object or its script record - it ends here",
			      (uint32_t)(uint16_t)r->item_index);
			NGTransformGiveUp(r, w[0]);
			if (NGTransformHas(r, TAZ_FLAG_FROZEN_TARGET) && w[1] >= 0 && w[1] < ITEM_COUNT)
				NGSetItemFreezeTimer(w[1], 0);
			continue;
		}
		ITEM_INFO* source = &items[w[0]];
		if (NGTransformHas(r, TAZ_FLAG_CREATE_TARGET)) {
			auto fits = [&](int32_t n) {
				return n >= level_items && n < ITEM_COUNT && n != w[0] && items[n].object_number == record->target_slot &&
				       RoomHoldingItem((int16_t)n) >= 0 && items[n].pos.x_pos == source->pos.x_pos && items[n].pos.z_pos == source->pos.z_pos;
			};
			int32_t target = w[1];
			if (!fits(target)) {
				for (target = level_items; target < ITEM_COUNT && !fits(target); target++) {}
			}
			if (target < ITEM_COUNT) {
				w[1] = (int16_t)target;
				if (NGTransformHas(r, TAZ_FLAG_FROZEN_TARGET))
					NGTransformFreeze(target);
				NGTransformShowCreature((int16_t)target, source);
			} else {   // made again
				w[1] = (int16_t)record->target_slot;
				w[5] = (int16_t)((uint16_t)w[5] & ~(TAZ_FLAG_CREATE_TARGET | TAZ_FLAG_FROZEN_TARGET));
				if (NGTransformPhase(r) == TAZ_WAIT_END_CROSS_FADE || (w[2] & TRANF_SCALE_TARGET)) {
					if (!NGTransformMakeTarget(r, w[0], true)) {
						r->type = AZ_NONE;
						continue;
					}
				}
			}
		}
		if (NGTransformHas(r, TAZ_FLAG_FROZEN_SOURCE)) {
			NGTransformFreeze(w[0]);
			// The picture between two levels hides the creatures at work (RenderLoadPic), and the level is stored after
			// it: back here they show again with their next step, which one held still does not take.
			if (source->active)
				NGTransformShowCreature(w[0], NULL);
		}
		// TRNG has the size in its table of slots, for every object of the kind.
		const int32_t phase = NGTransformPhase(r);
		if (!ports && phase != TAZ_WAIT_LAST_ANIM && (w[2] & (TRANF_SCALE_FROM | TRANF_SCALE_TO)) && !NGTransformScalesSlot(w[2]))
			NGSetSlotScale((w[2] & TRANF_SCALE_TARGET) ? record->target_slot : source->object_number, 0, 0);
	}
}

void NGDebugTransforms() {
	for (int32_t i = 0; i < progressive_action_count; i++) {
		if (progressive_actions[i].type == AZ_TRANSFORM_ITEM)
			NGTransformNote("runs", &progressive_actions[i]);
	}
}

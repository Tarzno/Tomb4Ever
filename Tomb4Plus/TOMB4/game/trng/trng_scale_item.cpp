#include "../../tomb4/pch.h"
#include "trng_scale_item.h"
#include "trng_script_table.h"

#include "trng.h"
#include "trng_progressive_action.h"
#include "trng_script_parser.h"
#include "../gameflow.h"
#include "../control.h"
#include "../objects.h"   // NUMBER_OBJECTS
#include "trng_globaltrigger.h"   // GT_COMPLETED_SCALING_ON_ITEM (log 1199)

// One PARAM_SCALE_ITEM record as the script authored it.
struct NGScaleItemRecord {
	uint32_t level;
	uint16_t record_id;
	uint16_t item_index;   // NGLE static id
	uint16_t flags;        // FSCA_
	int16_t begin_percent;
	int16_t final_percent;
	int16_t speed;         // tenths of a percent per frame - see the header
	bool used;
};

// An in-flight scaling. `size` is the live percentage; TRNG keeps it as a
// float and steps it by speed/10, so the tenths are kept here too rather than
// rounding every frame (rounding only at the point the value is written into
// the Flags word, which is what the DLL's ftol does).
struct NGScaleItemState {
	uint16_t record_id;
	int32_t size_tenths;
	int32_t step_tenths;
	int32_t low_tenths;
	int32_t high_tenths;
	bool active;
};

static NGScriptTable<NGScaleItemRecord> ng_scale_item_records;
static NGScaleItemState ng_scale_item_states[MAX_NG_SCALE_ITEMS];

bool NGRegisterScaleItemRecord(uint32_t level, const uint16_t* words, uint32_t word_count) {
	if (word_count < 6) {
		return false;
	}

	NGScaleItemRecord* record = &ng_scale_item_records.Add();
	record->level = level;
	// SCRIPT order, which is the documented one and is NOT the DLL's internal
	// 14-byte record (that one has the id at +0 and the item at +4, with a gap
	// between - reading the script with those offsets shifts every field, which
	// is exactly what happened first time round):
	//   0 IdScaling, 1 ItemIndex, 2 Flags, 3 Begin, 4 Final, 5 Speed
	record->record_id = words[0];
	record->item_index = words[1];
	// 0xffff is NGLE's IGNORE, not a real value - normalise at parse time, or
	// every later test sees a huge number (the standing "0xffff is IGNORE" trap).
	record->flags = (words[2] == 0xffff) ? 0 : words[2];
	record->begin_percent = (words[3] == 0xffff) ? 0 : (int16_t)words[3];
	record->final_percent = (words[4] == 0xffff) ? 0 : (int16_t)words[4];
	record->speed = (words[5] != 0xffff) ? (int16_t)words[5] : 0;
	record->used = true;

	if (T4P_GETENV("T4P_DEBUG_SCALE_ITEM")) {
		fprintf(stderr, "SCALE_ITEM_PARSE: level=%u id=%u static=%u flags=%#x begin=%d final=%d speed=%d\n",
		        level, record->record_id, record->item_index, record->flags,
		        (int32_t)record->begin_percent, (int32_t)record->final_percent, (int32_t)record->speed);
		fflush(stderr);
	}
	return true;
}

static const NGScaleItemRecord* NGFindScaleItemRecord(uint16_t record_id) {
	for (int32_t i = 0; i < ng_scale_item_records.Count(); i++) {
		const NGScaleItemRecord* record = &ng_scale_item_records[i];
		if (!record->used || record->record_id != record_id) {
			continue;
		}
		if (record->level == 0 || record->level == (uint32_t)gfCurrentLevel) {
			return record;
		}
	}
	return NULL;
}

// Write a percentage into the static's own Flags word, exactly as the DLL does
// at 0x1007e2d4. See the header for why the OR is left unmasked.
static void NGApplyScaleToStatic(uint16_t static_id, int32_t size_percent) {
	if (static_id >= NG_STATIC_ID_TABLE_SIZE) {
		NGLog(NG_LOG_TYPE_ERROR, "flipeffect 352: static id %u out of range", static_id);
		return;
	}
	const NGStaticTableEntry* entry = &ng_static_id_table[static_id];
	int32_t room_number = ng_room_remap_table[entry->remapped_room_index].room_index;
	if (room_number < 0 || room_number >= number_rooms || entry->mesh_id < 0 ||
	        entry->mesh_id >= room[room_number].num_meshes) {
		// Same refusal AkyVMix01's condition 216 makes: the real plugin would
		// read through a bad pointer here.
		NGLog(NG_LOG_TYPE_ERROR, "flipeffect 352: static id %u maps to invalid room/mesh (%d/%d, room has %d meshes, %d rooms)",
		      static_id, room_number, (int32_t)entry->mesh_id,
		      (room_number >= 0 && room_number < number_rooms) ? (int32_t)room[room_number].num_meshes : -1,
		      (int32_t)number_rooms);
		return;
	}

	if (size_percent < 0) {
		size_percent = 0;
	}

	MESH_INFO* mesh = &room[room_number].mesh[entry->mesh_id];
	uint16_t flags = (uint16_t)mesh->Flags;
	flags &= 0xe003;
	flags |= NG_STATIC_OCB_SCALE;
	flags |= (uint16_t)(size_percent << 2);
	flags |= 0x0002;
	mesh->Flags = (int16_t)flags;

	if (T4P_GETENV("T4P_DEBUG_SCALE_ITEM")) {
		static int32_t last_reported[NG_STATIC_ID_TABLE_SIZE] = {};
		if (last_reported[static_id] != size_percent) {
			last_reported[static_id] = size_percent;
			fprintf(stderr, "SCALE_ITEM: gc=%u static=%u room=%d mesh=%d size=%d%% flags=%#06x\n",
			        (uint32_t)GlobalCounter, static_id, room_number, (int32_t)entry->mesh_id,
			        size_percent, (uint32_t)(uint16_t)mesh->Flags);
			fflush(stderr);
		}
	}
}

bool NGScaleItem(uint16_t record_id) {
	// T4P_DEBUG_SCALE_ITEM_FLAGS="id:flags[:speed]" (log 1199): give the current level's
	// PARAM_SCALE_ITEM record other flags (and speed, tenths of a percent a frame) before it
	// starts - no installed record is a scaling that ends, which GT_COMPLETED_SCALING_ON_ITEM
	// needs.
	if (const char *dbg = T4P_GETENV("T4P_DEBUG_SCALE_ITEM_FLAGS")) {
		long dbg_id = -1, dbg_flags = 0, dbg_speed = -1;
		if (sscanf(dbg, "%li:%li:%li", &dbg_id, &dbg_flags, &dbg_speed) >= 2) {
			for (int32_t i = 0; i < ng_scale_item_records.Count(); i++) {
				if (ng_scale_item_records[i].record_id == (uint16_t)dbg_id && ng_scale_item_records[i].level == (uint32_t)gfCurrentLevel) {
					ng_scale_item_records[i].flags = (uint16_t)dbg_flags;
					if (dbg_speed >= 0)
						ng_scale_item_records[i].speed = (int16_t)dbg_speed;
				}
			}
		}
	}
	const NGScaleItemRecord* record = NGFindScaleItemRecord(record_id);
	if (!record) {
		NGLog(NG_LOG_TYPE_ERROR, "flipeffect 352: no PARAM_SCALE_ITEM record with id %u", record_id);
		return false;
	}

	if (record->flags & FSCA_ITEMGROUP_INDEX) {
		// No installed level uses this; the record's ItemIndex would be an
		// ItemGroup id rather than a static. Refuse rather than scale whatever
		// static happens to carry that number.
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
		      "flipeffect 352: FSCA_ITEMGROUP_INDEX is unimplemented (record %u)", record_id);
		return false;
	}

	if (record->flags & FSCA_IMMEDIATE) {
		NGApplyScaleToStatic(record->item_index, record->final_percent);
		return true;
	}

	// Dynamic. The DLL replaces any scaling already running for this record
	// (0x100a61e9 zeroes the matching progressive-action slot before it
	// registers a new one), so re-firing the trigger restarts the effect.
	NGScaleItemState* state = NULL;
	for (int32_t i = 0; i < MAX_NG_SCALE_ITEMS; i++) {
		if (ng_scale_item_states[i].active && ng_scale_item_states[i].record_id == record_id) {
			state = &ng_scale_item_states[i];
			break;
		}
	}
	if (!state) {
		for (int32_t i = 0; i < MAX_NG_SCALE_ITEMS; i++) {
			if (!ng_scale_item_states[i].active) {
				state = &ng_scale_item_states[i];
				break;
			}
		}
	}
	if (!state) {
		NGLog(NG_LOG_TYPE_ERROR, "flipeffect 352: no free scaling slot for record %u", record_id);
		return false;
	}

	int32_t begin_tenths = (int32_t)record->begin_percent * 10;
	int32_t final_tenths = (int32_t)record->final_percent * 10;

	state->record_id = record_id;
	state->size_tenths = begin_tenths;
	state->step_tenths = record->speed; // speed is ALREADY in tenths of a percent
	state->active = true;
	if (begin_tenths < final_tenths) {
		state->low_tenths = begin_tenths;
		state->high_tenths = final_tenths;
	} else {
		state->low_tenths = final_tenths;
		state->high_tenths = begin_tenths;
		state->step_tenths = -state->step_tenths;
	}

	NGApplyScaleToStatic(record->item_index, state->size_tenths / 10);
	return true;
}

bool NGStopScaleItem(uint16_t record_id) {
	bool stopped = false;
	for (int32_t i = 0; i < MAX_NG_SCALE_ITEMS; i++) {
		if (ng_scale_item_states[i].active && ng_scale_item_states[i].record_id == record_id) {
			ng_scale_item_states[i].active = false;
			stopped = true;
		}
	}
	return stopped;
}

void NGStepScaleItems() {
	for (int32_t i = 0; i < MAX_NG_SCALE_ITEMS; i++) {
		NGScaleItemState* state = &ng_scale_item_states[i];
		if (!state->active) {
			continue;
		}
		const NGScaleItemRecord* record = NGFindScaleItemRecord(state->record_id);
		if (!record) {
			state->active = false;
			continue;
		}

		bool finished = false;
		state->size_tenths += state->step_tenths;
		if (state->step_tenths > 0) {
			if (state->size_tenths >= state->high_tenths) {
				state->size_tenths = state->high_tenths;
				finished = true;
			}
		} else {
			if (state->size_tenths <= state->low_tenths) {
				state->size_tenths = state->low_tenths;
				finished = true;
			}
		}

		NGApplyScaleToStatic(record->item_index, state->size_tenths / 10);

		if (finished) {
			if (record->flags & FSCA_ENDLESS) {
				// The manual's "continuous inflating/deflating, forever": the way
				// back is the same steps the other way (1.3.0.7 0x1004d69e). Until
				// log 1053 it snapped back to the start - Kitten Adventure's fifth
				// level has two of these.
				state->step_tenths = -state->step_tenths;
			} else {
				state->active = false;
				// GT_COMPLETED_SCALING_ON_ITEM (type 38, log 1199): TRNG 1.3.0.7
				// 0x1004d6bf fires it with the record's static (+4 of the
				// PARAM_SCALE_ITEM record) when a scaling without FSCA_ENDLESS ends.
				// TRNG fires BEFORE it clears the record (0x1004d6dc), through its own
				// pointer - so a group that starts the same scaling again, which reuses
				// that slot unless a lower one is free, sees the restart cleared at once.
				// The port clears first, so the restart runs (the port's ruling, log
				// 1199: correct the original's error).
				NGDetectedGlobalTriggerEvent(GT_COMPLETED_SCALING_ON_ITEM, record->item_index, false);
			}
		}
	}
}

void NGResetScaleItems() {
	for (int32_t i = 0; i < MAX_NG_SCALE_ITEMS; i++) {
		ng_scale_item_states[i].active = false;
	}
}

int32_t NGGetActiveScaleItemCount() {
	int32_t count = 0;
	for (int32_t i = 0; i < MAX_NG_SCALE_ITEMS; i++) {
		if (ng_scale_item_states[i].active) {
			count++;
		}
	}
	return count;
}

bool NGGetActiveScaleItem(int32_t index, uint16_t* out_record, int16_t* out_size) {
	int32_t seen = 0;
	for (int32_t i = 0; i < MAX_NG_SCALE_ITEMS; i++) {
		if (!ng_scale_item_states[i].active) {
			continue;
		}
		if (seen++ != index) {
			continue;
		}
		*out_record = ng_scale_item_states[i].record_id;
		*out_size = (int16_t)ng_scale_item_states[i].size_tenths;
		return true;
	}
	return false;
}

void NGRestoreActiveScaleItem(uint16_t record_id, int16_t size_tenths) {
	// Re-arm the effect from the script record, then overwrite the live size
	// with the saved one. Doing it this way means the bounds and direction are
	// always the script's, whatever the save happens to hold.
	if (!NGScaleItem(record_id)) {
		return;
	}
	for (int32_t i = 0; i < MAX_NG_SCALE_ITEMS; i++) {
		if (ng_scale_item_states[i].active && ng_scale_item_states[i].record_id == record_id) {
			ng_scale_item_states[i].size_tenths = size_tenths;
			const NGScaleItemRecord* record = NGFindScaleItemRecord(record_id);
			if (record) {
				NGApplyScaleToStatic(record->item_index, size_tenths / 10);
			}
			return;
		}
	}
}

// TRNG's record of a scaling under way, AZ_SCALE_STATIC 56 (log 1053; its starter is
// 1.3.0.7 0x100a60be): +2 the PARAM_SCALE_ITEM id, +4 no end, +6 the record's flags,
// +8 four floats - the size now, the step, the least and the greatest size, in percent.
int32_t NGSynthesizeScaleRecords(NGProgressiveAction* out, int32_t max_out) {
	int32_t n = 0;
	for (int32_t i = 0; i < MAX_NG_SCALE_ITEMS && n < max_out; i++) {
		const NGScaleItemState* state = &ng_scale_item_states[i];
		const NGScaleItemRecord* record = state->active ? NGFindScaleItemRecord(state->record_id) : NULL;
		if (!record)
			continue;
		NGProgressiveAction* r = &out[n++];
		memset(r, 0, sizeof(*r));
		r->type = AZ_SCALE_STATIC;
		r->item_index = (int16_t)state->record_id;
		r->duration = 0xffff;
		r->argument1_u16 = record->flags;
		r->argument2_f32[0] = (float)state->size_tenths / 10.0F;
		r->argument2_f32[1] = (float)state->step_tenths / 10.0F;
		r->argument2_f32[2] = (float)state->low_tenths / 10.0F;
		r->argument2_f32[3] = (float)state->high_tenths / 10.0F;
	}
	return n;
}

bool NGRestoreScaleRecord(const NGProgressiveAction* r) {
	if (r->type != AZ_SCALE_STATIC)
		return false;
	NGRestoreActiveScaleItem((uint16_t)r->item_index, (int16_t)(r->argument2_f32[0] * 10.0F));
	for (int32_t i = 0; i < MAX_NG_SCALE_ITEMS; i++) {
		NGScaleItemState* state = &ng_scale_item_states[i];
		if (state->active && state->record_id == (uint16_t)r->item_index &&
		        (r->argument2_f32[1] < 0.0F) != (state->step_tenths < 0))
			state->step_tenths = -state->step_tenths;
	}
	return true;
}

// The scaled moveables of TRNG 1.3.1.0 (log 1251): actions 98 - 101 at 0x1004295e, flipeffect 437 at 0x100afb9c,
// the tick of type 70 at 0x10050a9e, and three patches in DrawAnimatingItem - 0x16E the shadow
// (exe 0x44F640), 0x16F the height (0x44F654), 0x16D the matrix and the bounds (0x44F6E4). Source and DLL agree.
// The size of each slot goes into chunk 0x8051, a running record into 0x8007; a level starts without any.
//
// Corrected by the port's ruling, errors of TRNG:
//  - a size of 0 on the way means "not scaled" there, so a thing shrunk to nothing ended at its full size and one
//    grown from nothing began with it: 1 percent is the least here;
//  - 437 fired again while its record ran removed the record ("already in progress") and left the size where it was:
//    the record finishes here, as 352's does in the same DLL;
//  - two records of one slot both wrote its size every frame, and wrote over 98 - 101: the newest counts here;
//  - the size was applied twice to the shadow and to the bounds test (DrawAnimatingItem).
// And 437 looked its record up by the low byte of the id, though the ids go to 999.
struct NGSlotScaleRecord {
	uint32_t level;
	uint16_t record_id;
	uint16_t slot;
	uint16_t frames;
	uint16_t start_size;
	int16_t start_y;
	uint16_t end_size;
	int16_t end_y;
};

struct NGSlotScale {
	uint16_t percent;
	int16_t y_offset;
};

static NGScriptTable<NGSlotScaleRecord> ng_slot_scale_records;
static NGSlotScale ng_slot_scales[NUMBER_OBJECTS];

bool NGRegisterSlotScaleRecord(uint32_t level, const uint16_t* words, uint32_t word_count) {
	if (word_count < 7)
		return false;
	NGSlotScaleRecord* record = &ng_slot_scale_records.Add();
	record->level = level;
	record->record_id = words[0];
	record->slot = words[1];
	record->frames = words[2];
	record->start_size = words[3];
	record->start_y = words[4] == 0xffff ? 0 : (int16_t)words[4];
	record->end_size = words[5];
	record->end_y = words[6] == 0xffff ? 0 : (int16_t)words[6];
	return true;
}

int32_t NGGetSlotScale(int32_t slot, int32_t* y_offset) {
	if (slot < 0 || slot >= NUMBER_OBJECTS || !ng_slot_scales[slot].percent) {
		*y_offset = 0;
		return 0;
	}
	*y_offset = ng_slot_scales[slot].y_offset;
	return ng_slot_scales[slot].percent;
}

void NGSetSlotScale(int32_t slot, uint16_t percent, int16_t y_offset) {
	if (slot < 0 || slot >= NUMBER_OBJECTS)
		return;
	ng_slot_scales[slot].percent = percent;
	ng_slot_scales[slot].y_offset = y_offset;
}

void NGResetSlotScales() {
	memset(ng_slot_scales, 0, sizeof(ng_slot_scales));
}

static NGProgressiveAction* NGFindSlotScaleAction(int32_t slot) {
	for (int32_t i = 0; i < progressive_action_count; i++) {
		if (progressive_actions[i].type == AZ_SCALE_MOV_ITEM && (uint16_t)progressive_actions[i].item_index == slot)
			return &progressive_actions[i];
	}
	return NULL;
}

bool NGSlotScaleRecordRuns(int32_t slot) {
	return NGFindSlotScaleAction(slot) != NULL;
}

void NGEndSlotScaleRecord(int32_t slot) {
	if (NGProgressiveAction* running = NGFindSlotScaleAction(slot))
		running->type = AZ_NONE;
}

void NGSlotScaleAction(int32_t action, int32_t slot, uint8_t e) {
	static const uint16_t bigger[] = { 120, 140, 160, 180, 200, 250, 300, 350, 400, 450, 500 };   // 0x10167cc0
	if (slot < 0 || slot >= NUMBER_OBJECTS) {
		NGLog(NG_LOG_TYPE_ERROR, "NGAction %d: there is no slot %d", action, slot);
		return;
	}
	if (action == 99 && e >= sizeof(bigger) / sizeof(bigger[0])) {
		NGLog(NG_LOG_TYPE_ERROR, "NGAction 99: size %u is not one of TRNG's eleven (0-10)", (uint32_t)e);
		return;
	}
	NGProgressiveAction* running = NGFindSlotScaleAction(slot);
	if (action == 98 || action == 99) {
		const uint16_t percent = action == 98 ? (uint16_t)(e * 10) : bigger[e];
		if (running)
			running->type = AZ_NONE;
		NGSetSlotScale(slot, percent == 100 ? 0 : percent, 0);
		return;
	}
	const int16_t offset = (int16_t)(action == 100 ? -(e * 32) : e * 32);
	ng_slot_scales[slot].y_offset = offset;
	if (running) {   // it goes on with the size and leaves the height
		running->argument2_f32[3] = offset;
		running->argument2_f32[4] = 0.0F;
		running->argument2_f32[5] = offset;
	}
}

void NGSlotScaleStart(uint16_t record_id) {
	const NGSlotScaleRecord* record = NULL;
	for (int32_t i = 0; i < ng_slot_scale_records.Count(); i++) {
		// The last one with the id, as TRNG's table of ids keeps it.
		if (ng_slot_scale_records[i].record_id == record_id && ng_slot_scale_records[i].level == (uint32_t)gfCurrentLevel)
			record = &ng_slot_scale_records[i];
	}
	if (!record) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 437: no PARAM_SCALE_MOV_ITEM record with id %u", (uint32_t)record_id);
		return;
	}
	if (record->slot >= NUMBER_OBJECTS) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 437: there is no slot %u (record %u)", (uint32_t)record->slot, (uint32_t)record_id);
		return;
	}

	NGProgressiveAction* r = NGFindSlotScaleAction(record->slot);
	if (r && r->argument1_u16 == record_id)
		return;
	if (!r)
		r = NGCreateProgressiveAction();
	if (!r)
		return;

	// IGNORE for a size: TRNG takes it as 65535 percent. The size it has, and as built.
	const uint16_t now = ng_slot_scales[record->slot].percent;
	const uint16_t start = record->start_size != 0xffff ? record->start_size : now ? now : 100;
	const uint16_t end = record->end_size != 0xffff ? record->end_size : 100;
	const float frames = (float)record->frames;
	*r = NGProgressiveAction();
	r->type = AZ_SCALE_MOV_ITEM;
	r->item_index = (int16_t)record->slot;
	r->duration = record->frames;
	r->argument1_u16 = record_id;
	r->argument2_f32[0] = start;
	r->argument2_f32[2] = end;
	r->argument2_f32[3] = record->start_y;
	r->argument2_f32[5] = record->end_y;
	if (record->frames) {
		r->argument2_f32[1] = (r->argument2_f32[2] - r->argument2_f32[0]) / frames;
		r->argument2_f32[4] = (r->argument2_f32[5] - r->argument2_f32[3]) / frames;
	}
}

void NGSlotScaleTick(NGProgressiveAction* r) {
	const int32_t at = r->duration == 0 ? 2 : 0;   // the last frame: the end values
	int32_t percent = (int32_t)r->argument2_f32[at];
	if (percent < 1)
		percent = 1;
	if (percent > 65535)
		percent = 65535;
	NGSetSlotScale((uint16_t)r->item_index, (uint16_t)percent, (int16_t)(int32_t)r->argument2_f32[at + 3]);
	if (r->duration == 0) {
		r->type = AZ_NONE;
		return;
	}
	r->duration--;
	r->argument2_f32[0] += r->argument2_f32[1];
	r->argument2_f32[3] += r->argument2_f32[4];
}

// T4P_DEBUG_SLOT_SCALE=1: after every frame's step the scaled slots (slot:percent:offset) and the running records.
void NGDebugSlotScales() {
	static const bool trace = T4P_GETENV("T4P_DEBUG_SLOT_SCALE") != NULL;
	if (!trace)
		return;
	fprintf(stderr, "SLOTSCALE: gc=%u slots=", (uint32_t)GlobalCounter);
	for (int32_t i = 0; i < NUMBER_OBJECTS; i++) {
		if (ng_slot_scales[i].percent)
			fprintf(stderr, "%d:%u:%d,", i, (uint32_t)ng_slot_scales[i].percent, (int32_t)ng_slot_scales[i].y_offset);
	}
	fprintf(stderr, " records=");
	for (int32_t i = 0; i < progressive_action_count; i++) {
		const NGProgressiveAction* r = &progressive_actions[i];
		if (r->type == AZ_SCALE_MOV_ITEM)
			fprintf(stderr, "%d:%u:%u:%08x:%08x:%08x:%08x:%08x:%08x,", (int32_t)r->item_index, (uint32_t)r->duration, (uint32_t)r->argument1_u16,
			        r->argument2_u32[0], r->argument2_u32[1], r->argument2_u32[2], r->argument2_u32[3], r->argument2_u32[4], r->argument2_u32[5]);
	}
	fprintf(stderr, "\n");
	fflush(stderr);
}

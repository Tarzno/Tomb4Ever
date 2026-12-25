#pragma once

enum TriggerGroupExecutionType {
	TRIGGER_GROUP_EXECUTION_MULTIPLE = 0,
	TRIGGER_GROUP_EXECUTION_SINGLE,
	TRIGGER_GROUP_EXECUTION_CONTINUOUS
};

extern bool NGTriggerGroupFunction(uint32_t trigger_group_id, uint8_t execution_type);
extern void NGProcessTriggerGroups();

// TEMP DEBUG (Movement At The Monastery Yeshe-stage repro): id of the
// trigger group currently being executed, -1 when none (e.g. a flipeffect
// fired straight from floordata). Lets low-volume traces attribute a state
// write to its script source without full NG tracing.
extern int32_t ng_debug_executing_trigger_group;
// Savegame carry-over for TGROUP_SINGLE_SHOT, in TRNG's own form (chunk 0x803F).
// TRNG stores one WORD per TriggerGroup RECORD, in the level's record order:
// the record's first command's flags word, whose TGROUP_DISABLED bit is the
// "already performed" state. See docs/trng_savegame_format.md.
#define NG_TRIGGER_GROUP_SAVE_MASK (TGROUP_SINGLE_SHOT_RESUMED | TGROUP_DISABLED | TGROUP_SINGLE_SHOT) // 0x608

extern int32_t NGGetTriggerGroupRecordCount();
extern uint16_t NGGetTriggerGroupSaveWord(int32_t record_index);
extern void NGRestoreTriggerGroupSaveWord(int32_t record_index, uint16_t saved);

// Switch= records (script block 0x25) and flipeffect 289, which performs one
// (log 1189).
extern void NGSwitchRegister(int32_t level, const uint16_t *words, int32_t word_count);
extern void NGSwitchPerform(uint32_t switch_id);

#pragma once

#include <cstdint>

// TRNG's AddEffect= system: a per-object effect (light, flame, smoke, mist,
// blood) attached to a moveable by a trigger.
//
//   AddEffect=Id, EffectType (ADD_), FlagsEffect (FADD_), JointType (JOINT_),
//             DispX, DispY, DispZ, DurateEmit, DuratePause, <per-type extras>
//
// The records live in NG block 0x0e and are stored as current_add_effects[]
// (see NG_ADD_EFFECT in trng_script_parser.h). They are attached by **ACTION
// 48** and removed by **ACTION 49** - note those are ACTIONS, not flipeffects.
// The manual's trigger lists both contain a "48" and the flipeffect one is
// unrelated; the giveaway is `<#>`, which marks an item (action) rather than
// `<&>`, which marks the timer parameter.
//
// Movement At The Monastery defines 65 records and performs 256 attach/detach
// operations, so this is a level-wide system rather than a decoration.
//
// The four light types (5-8) are one TRNG routine, 0x10060f86: FLAT and BLINK
// are dynamic point lights, GLOVE (8) is the exe's TriggerLightningGlow sprite
// (log 691). See trng_add_effect.cpp for what each of the other types does.

// Level start.
void NGResetAddEffects();

// ACTION 48 / 49. `item_number` is an engine item index (already resolved from
// the NGLE index by the action dispatcher).
// `frames` (flipeffect 87, a savegame): how long it stays, 0xffff = until removed.
bool NGAddEffectToItem(int16_t item_number, uint8_t effect_id, uint16_t frames = 0xffff);
bool NGRemoveEffectFromItem(int16_t item_number, uint8_t effect_id);
// ACTIONS 83 / 84: the same on a STATIC, named by its NGLE index (log 1203). Kept apart
// from the moveables' - a static's number is not an item's.
bool NGAddEffectToStatic(int32_t static_id, uint8_t effect_id, uint16_t frames = 0xffff);
bool NGRemoveEffectFromStatic(int32_t static_id, uint8_t effect_id);
// TRNG's blood of its own (no script record): a lift's crush, log 1157. Not saved.
bool NGAddOwnBloodEffect(int16_t item_number, uint8_t joint, int16_t dx, int16_t dy, int16_t dz,
                         uint16_t frames, int16_t emit, int16_t pause);

// KillItem calls this for RECYCLED (spawned, >= level_items) items: their slot
// goes back on the free list, and a surviving attachment would keep emitting at
// the corpse's frozen position (KillItem never touches `status`) and then hop
// onto whatever unrelated item reuses the slot. Since log 515 a killed LEVEL
// item loses its effects as well.
void NGRemoveAllEffectsFromItem(int16_t item_number);

// Savegame support. Attachments are set by triggers the player may already have
// passed, so without persisting them a save/load silently loses every effect.
int32_t NGGetActiveAddEffectCount();
bool NGGetActiveAddEffect(int32_t index, int16_t *out_item, uint8_t *out_effect_id, uint16_t *out_frames = nullptr);
// The effects on statics, for the port's chunk 0x8476 (log 1203): everything the tick
// carries, since the port's own saves restore them from there.
int32_t NGGetActiveStaticAddEffectCount();
bool NGGetActiveStaticAddEffect(int32_t index, int32_t *out_static, uint8_t *out_effect_id, uint16_t *out_frames,
                                uint8_t *out_pausing, uint8_t *out_count);
bool NGRestoreStaticAddEffect(int32_t static_id, uint8_t effect_id, uint16_t frames, uint8_t pausing, uint8_t count);
// The same as TRNG's records (chunk 0x8007, type 12), for the Windows original.
struct NGProgressiveAction;
int32_t NGSynthesizeAddEffectRecords(NGProgressiveAction *out, int32_t max_out);
bool NGRestoreAddEffectRecord(const NGProgressiveAction *record);

// Once per game frame, AFTER ClearDynamics() and before the room is drawn -
// dynamic lights only survive the frame they are added in.
void NGUpdateAddEffects();

// One emission of AddEffect `effect_id` on an item, now, with no attachment - TRNG's
// 0x100ce1b7, a CUST_DARTS dart's DRT_ADD_EFFECT (log 882). An id with no record does nothing.
void NGEmitAddEffectOnce(int16_t item_number, int32_t effect_id);

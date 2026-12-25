#pragma once

#include <cstdint>

struct ITEM_INFO;
struct NGProgressiveAction;

// Action 102 of TRNG 1.3.1.0 (log 1252): an object is turned into another, as the level's
// `Parameters=PARAM_TRANSFORMER, Id, TriggerGroupSource, SourceLastAnim, SourceLastFrame, TargetSlot,
//  TriggerGroupTarget, TargetFirstAnim, TargetFirstFrame, Flags (TRANF_...), Extra1, Extra2` says.
// It waits until the object shows that frame of that animation, plays the effects and leaves the new object in its place.
#define TRANF_CROSS_FADE   0x0001   // the old one fades away while the new one fades in, in Extra1 frames
#define TRANF_SCALE_FROM   0x0002   // a second of growing or shrinking: from Extra2 percent
#define TRANF_SCALE_TO     0x0004   // ... to Extra2 percent
#define TRANF_SCALE_TARGET 0x0008   // of the new object, not the old one

bool NGRegisterTransformRecord(uint32_t level, const uint16_t* words, uint32_t word_count);
// Action 102: object `item_number`, record `record_id` (the trigger's (E)).
void NGTransformStart(int16_t item_number, uint16_t record_id);
// The tick of its AZ_TRANSFORM_ITEM record.
void NGTransformTick(NGProgressiveAction* record);
// Is there a record in this level that makes objects of this slot?
bool NGSlotIsTransformTarget(int32_t slot);

// How an object looks while it is the old or the new one of a transformation: false = as ever. `fade` is the
// transparency (0 = solid, 126 = all but gone), `percent` the size (0 = the slot's own).
bool NGTransformLook(const ITEM_INFO* item, int16_t* fade, int32_t* percent);

// After a savegame or a hub block is read: the records find their objects again. `ports` = the port wrote it.
void NGTransformAfterLoad(bool ports);
void NGDebugTransforms();

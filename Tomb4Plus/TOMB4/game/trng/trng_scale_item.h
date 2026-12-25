#pragma once

#include <cstdint>

// TRNG's static-scaling system - flipeffect 352:
//
//   352: Statics. Scale a static item using the data in <&>Parameters command
//
// The data is a `Parameters=PARAM_SCALE_ITEM` record, NG block 0x1b with param
// category **8** and plugin_id 0:
//
//   Parameters=PARAM_SCALE_ITEM, IdScaling, ItemIndex, Flags (FSCA_...),
//             BeginSizePercentage, FinalSizePercentage, PercentageSpeed
//
// Kitten Adventure level 5 uses two of these for the blue dome that expands out
// of the arena floor once the doppelganger is beaten (statics 552 and 554,
// 0% -> 2500% and 0% -> 2000%). Before this the records were dropped at parse
// and the flipeffect was a stub, so both shells sat at their authored size and
// the dome never grew.
//
// HOW THE SIZE REACHES THE RENDERER. TRNG does not keep a scale of its own: it
// writes the percentage into the room's own MESH_INFO.Flags word, which is
// where NGLE's editor-set static scaling already lives and which this engine
// already honours in DrawRoom (NG_STATIC_OCB_SCALE / _MASK / _IDENTITY). The
// DLL's apply step (0x1007e2d4) is, exactly:
//
//     flags &= 0xE003;            // clear the scale field, keep 0/1 and 13..15
//     flags |= 0x1000;            // NG_STATIC_OCB_SCALE - "this one is scaled"
//     flags |= (size << 2);       // the percentage, unmasked - see below
//     flags |= 0x0002;
//
// The OR is deliberately reproduced unmasked. TRNG does not clamp, so a size
// past 1023 spills out of the field and into the preserved high bits; that
// overflow is part of what the original shows and is not ours to "fix".
//
// A NOTE ON FIELD ORDER. The DLL's own 14-byte record is not laid out like the
// script command - it puts IdScaling at +0 and ItemIndex at +4, with a gap
// between. Parse the SCRIPT in the documented order and do not borrow the
// DLL's offsets, or every field after the id shifts by one.
//
// THE SPEED UNIT. The script manual says PercentageSpeed is in thousandths.
// **It is not** - the DLL divides it by 10.0 (the float constant at
// 0x1014a008, loaded at 0x100a6299), so Kitten's speed of 240 is 24% per
// frame and its 0->2500% dome takes about 104 frames, i.e. three and a half
// seconds. Taking the manual at its word would have produced a dome that grew
// for six minutes. Re-derive a documented constant when the result looks
// implausible.

// FSCA_ constants.
#define FSCA_IMMEDIATE       0x0001 // no dynamic effect; jump straight to Final
#define FSCA_ENDLESS         0x0002 // on reaching Final, restart from Begin, forever
#define FSCA_ITEMGROUP_INDEX 0x0004 // ItemIndex is an ItemGroup id (unimplemented)

// TRNG's own record-id ceiling for this category is 1000 (the parser at
// 0x1007057c refuses anything higher). Ours is the number of scalings that run
// at once; the records themselves have no limit (NGScriptTable).
#define MAX_NG_SCALE_ITEMS 32

// Called by the script parser for each category-8 record.
bool NGRegisterScaleItemRecord(uint32_t level, const uint16_t* words, uint32_t word_count);

// Flipeffect 352.
bool NGScaleItem(uint16_t record_id);

// Flipeffect 353 - stop an FSCA_ENDLESS pulse started by 352. The static keeps
// whatever size it had reached, which is what the DLL leaves behind.
bool NGStopScaleItem(uint16_t record_id);

// Per-frame advance. Call once per game frame, before the world is drawn.
void NGStepScaleItems();

// Clears every in-flight scaling. Call on level setup, before the savegame
// restore.
void NGResetScaleItems();

// Savegame support (T4Plus chunk 0x845B). A dome that has finished expanding
// must still be expanded after a reload, and one caught mid-growth must resume
// - the static's Flags word is rebuilt from the level file on load, so nothing
// carries the size on its own.
int32_t NGGetActiveScaleItemCount();
bool NGGetActiveScaleItem(int32_t index, uint16_t* out_record, int16_t* out_size);
void NGRestoreActiveScaleItem(uint16_t record, int16_t size);

// A scaling under way as TRNG's progressive-action record (log 1053).
struct NGProgressiveAction;
int32_t NGSynthesizeScaleRecords(NGProgressiveAction* out, int32_t max_out);
bool NGRestoreScaleRecord(const NGProgressiveAction* record);

// The scaled MOVEABLES of TRNG 1.3.1.0 (log 1251): actions 98 - 101 and flipeffect 437 with
// `Parameters=PARAM_SCALE_MOV_ITEM, Id, Slot, Frames, StartSize, StartYOffset, EndSize, EndYOffset`.
// A size belongs to a SLOT: every object of that kind is drawn at it. It changes what is seen - the object,
// its shadow, whether it is on the screen - and nothing else: boxes, reach and places of effects stay.
bool NGRegisterSlotScaleRecord(uint32_t level, const uint16_t* words, uint32_t word_count);
// 98 smaller, 99 bigger, 100 up, 101 down; `e` is the trigger's (E).
void NGSlotScaleAction(int32_t action, int32_t slot, uint8_t e);
// Flipeffect 437, and the tick of its AZ_SCALE_MOV_ITEM record.
void NGSlotScaleStart(uint16_t record_id);
void NGSlotScaleTick(NGProgressiveAction* record);
// The size of a slot in percent - 0 = as built - and how far its objects are drawn below their place. The
// offset counts only while there is a size, as in TRNG (100 percent by 437 is one).
int32_t NGGetSlotScale(int32_t slot, int32_t* y_offset);
void NGSetSlotScale(int32_t slot, uint16_t percent, int16_t y_offset);
void NGResetSlotScales();
// A record of 437 for this slot: does one run, and end it (action 102, log 1252).
bool NGSlotScaleRecordRuns(int32_t slot);
void NGEndSlotScaleRecord(int32_t slot);
void NGDebugSlotScales();

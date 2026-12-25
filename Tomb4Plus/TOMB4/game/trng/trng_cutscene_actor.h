#pragma once

#include <cstdint>

struct ITEM_INFO;

// TRNG's cutscene actors, the part beside the camera (logs 1237, 1238): action 86, an enemy turned into an
// actor and back; action 88, the "basic collision" of an actor; conditions 88-91, the leading actor's distance
// from the floor and the ceiling; and the heavy triggers an actor sets off as it walks. Who the leading and the
// extra actor are (action 87) is kept by trng_cutscene_camera.cpp. Read in Tomb_NextGeneration.dll 1.3.0.7
// beside Paolone's source; the collision list is StrBaseCutscene +0x48b (count) / +0x48f (item indices, 16 bits
// each), the actors' +1 (count) / +5 (slot, its control routine, item).

// The list's length in TRNG (0x10040e73: `cmp i, 0x64`).
#define NG_MAX_BASIC_COLLISIONS 100

// ... and of the actors action 86 made (0x1003bb05 keeps no such test: 100 slots of 10 bytes).
#define NG_MAX_ACTORS 100

// A new level (0x1006cb81; the actors: InizializzaStartLivello) or a load: no actor, no basic collision.
void NGResetCutsceneActors();

// Action 86 (0x10040cf1), "Transform <#>Moveable in (E)actor/reset enemy". An actor is an object that only
// plays its animations, as an ANIMATING does: the AI's control routine does not run for it. `mode`:
//   0  activate the enemy and make it an actor, on its standing animation (0x1003b634, then 0x1003bb05)
//   1  an enemy again (0x1003bc73) and at once taken out of the level, without a death (0x1003bdc2)
//   2  a living enemy becomes an actor, on its standing animation
//   3  an actor becomes a common enemy again
//   4  a living enemy becomes an actor and its present animation goes on
//   5  an enemy taken out with 1 comes back (0x1003be23), as an actor on its standing animation
// Anything else does nothing. The first actor without a role becomes the leading one, the next the extra.
void NGTransformEnemyInActor(int16_t item_number, int32_t mode);

// Is this item an actor of action 86? ControlAnimatingSlots runs for it in place of its slot's control.
bool NGIsCutsceneActor(int16_t item_number);

// The item loop's question: was this enemy taken out of the level (mode 1) by an item that ran before it in
// the same pass? Its control would bring it back.
bool NGCutsceneEnemyTakenOut(int16_t item_number);

// Flipeffect 394's first half (0x100a7bc4): every actor of action 86 is what it was before.
void NGFreeCutsceneActors();

// Action 88 (0x10040e04): `mode` 0 gives the moveable a basic collision, 1 takes it away; TRNG has no
// case for anything else and does nothing.
void NGSetActorBasicCollision(int16_t item_number, int32_t mode);

// The head of TRNG's routine in front of every active item's control (0x100bfc9c): an actor with a basic
// collision falls, stands on the floor, stays under the ceiling and stops at a wall. Runs for a frozen
// item too, as there.
void NGActorBasicCollision(int16_t item_number);

// The tail of the same routine, for an item that is not frozen: a slot with Enemy= NEF_EASY_HEAVY_ENABLING
// or the leading actor sets off the heavy trigger it stands on, before its control moves it. Returns false
// when the trigger took the item off the active list - its control must not run any more.
bool NGActorHeavyTriggers(int16_t item_number);

// Conditions 88 / 89 (0x10079efc: above the floor by at least / at most) and 90 / 91 (0x1007a040: its top
// below the ceiling by at least / at most); `distance` is the PARAM_BIG_NUMBERS value, 16 bits unsigned.
int32_t NGLeadingActorDistanceCondition(uint16_t condition_number, int32_t distance);

// ---------------------------------------------------------------------------
// Flipeffect 393 (0x100a7ad2, log 1241), "Swap animations set in data of <&>Parameter command for (E)Actor":
// the script record Parameters=PARAM_SWAP_ANIMATIONS, Id, FirstSourceAnim, FirstTargetAnim, Number names two
// rows of animations, counted from the first of the actor's slot, and they change places in the animation
// table (0x1007e814) - for every object of the slot. The same order again undoes it, and so does 394 with
// <&> = 0 (0x1007e942). The list of what is exchanged is saved as TRNG's own chunk 0x8044.
// ---------------------------------------------------------------------------

#define NG_MAX_ANIM_SWAP_RECORDS 100   // in one level section (0x10071768); the ids go to 999 (0x100717e1)
#define NG_MAX_ANIM_SWAPS 100          // StrBaseMemSwapAnim's room; TRNG does not test it

// The script's records: forget all (a new script), take one ("words": the id first).
void NGResetAnimSwapParams();
bool NGRegisterAnimSwapParam(int32_t level, const uint16_t* words, uint32_t word_count);

// 393: `who` 0 = Lara, 1 = the leading actor, 2 = the extra one.
void NGSwapActorAnimations(int32_t param_id, int32_t who);
// 394 with <&> = 0: every exchange taken back, the last one first.
void NGUndoAnimSwaps();
// Grows with every exchange. A trigger in an animation's own commands can exchange the very animation that is
// being run: its data is then another row of anims[], and item->anim_number has followed it.
uint32_t NGAnimSwapSerial();
// The item has just followed a link (an animation's own next one, or a change of state) to item->anim_number /
// frame_number. The link names a frame of the animation that stood there when the level was built; if another
// one stands there now, the frame becomes the same place in that one, or its first when it is not that long.
void NGFitLinkedFrame(ITEM_INFO* item);

// Chunk 0x8044: an entry is the record's id and the slot. Reading one makes the exchange.
int32_t NGAnimSwapCount();
void NGGetAnimSwap(int32_t index, uint16_t out[2]);
void NGRestoreAnimSwap(uint16_t param_id, uint16_t slot);

// Flipeffect 397 (0x100a7e01), "Swap VonCroy <&>mesh with same mesh of (E)slot": (E) 0-2 = MESHSWAP1-3, from 3
// on ANIMATING1 and the slots behind it. Both of the mesh's entries change places (0x1009d0e9).
void NGSwapVonCroyMesh(int32_t mesh, int32_t list_index);

// Flipeffect 398 (0x100a7e5a), "Set Von Croy <&>Data with (E)Value": 0 = lara.location, 1 = highest_location,
// 2 = locationPad (the three bytes from 0x80E017), 3 = his control routine (0 = Angkor Wat, else the Iris
// race), 4 = his right hand while the knife is put away (0 = empty, else with the knife).
void NGSetVonCroyData(int32_t what, int32_t value);

// The port's chunk 0x8478: the words after the size and the id, or 0 when there is nothing to keep.
#define NG_MAX_VON_CROY_CHANGES 64
#define NG_CUTSCENE_ACTOR_SAVE_MAX_WORDS (3 + NG_MAX_BASIC_COLLISIONS * 2 + 1 + NG_MAX_ACTORS + 2 + NG_MAX_VON_CROY_CHANGES * 2)
uint32_t NGCutsceneActorsWriteSave(uint16_t* words);
void NGCutsceneActorsReadSave(const uint16_t* words, uint32_t count);

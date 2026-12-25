#pragma once
#include "../global/types.h"

// How many creatures may hold AI (a CREATURE_INFO slot with its LOT) at once.
//
// TWO numbers, and the difference is the whole story (log 491, correcting 482).
//
// The SHIPPED tomb4.exe of a stock TRLE game allocates the array in
// InitialiseLOTarray at 0x4546eb as
//     push 0x6f5e        ; = 5 * 0x1646 (sizeof CREATURE_INFO)
//     call malloc
// and every loop over it is bounded by a literal 5. That is what the file on
// disk says - and it is NOT what runs.
//
// **TRNG rewrites the number to 32 at startup.** It is not a hook, which is
// why an audit that searched for hooks found nothing: `Tomb_NextGeneration.dll`
// carries a table of the NINETEEN exe addresses that hold this constant
// (0x10008a2e builds it; 0x10033322 applies it) and rewrites each one from 5
// to 32, scaling any site that stores a multiple - the malloc size becomes
// 32 * 0x1646. So on any TRNG level, which is every level this port runs, the
// live pool is 32.
//
// That also explains the SDK's `Tomb4Sources/Tomb4PatchedCode.txt`, which
// shows these sites as 0x20. It is not "a different build", as this comment
// used to claim: it is a listing of the exe AFTER TRNG has patched it, which
// is precisely the state the game runs in. The file name says so.
//
// The count is load-bearing, not a memory budget: once the pool is full,
// EnableBaddieAI evicts the creature farthest from the CAMERA and marks it
// ITEM_INVISIBLE, and a creature that cannot get a slot when its trigger
// fires is simply not in the level until one frees up. Too FEW slots and
// enemies vanish or never appear (TRBiohazard's two horseman guards, log 491);
// too MANY and nothing is ever evicted, so every creature Lara has triggered
// keeps its AI for the rest of the level (the hovering bat, log 481/482).
//
// The compile-time capacity of baddie_slots[] - big enough for the largest
// value any shipped exe asks for AFTER TRNG's rewrite (an exe already patched
// to 20 scales to 128). The LIVE bound is num_baddie_slots.
#define MAX_BADDIE_SLOTS 160

// TRNG's rewrite: every site holding the stock count is changed from 5 to 32.
#define TRNG_ENEMY_AI_SLOTS 32
#define TRNG_ENEMY_AI_SLOTS_STOCK 5

// How many of those slots this game actually uses (NGExeEnemyAiSlots in
// lot.cpp): read from its own tomb4.exe, then put through TRNG's 5 -> 32
// rewrite when the game ships Tomb_NextGeneration.dll. 32 for a stock TRLE
// exe; the two installed games whose exe is already patched to 20 scale to
// 128.
extern int32_t num_baddie_slots;
#define MAXIMUM_BADDIES num_baddie_slots

void InitialiseLOTarray(bool allocmem);
void DisableBaddieAI(int16_t item_number);
void ClearLOT(LOT_INFO* lot);
void CreateZone(ITEM_INFO* item);
void InitialiseSlot(int16_t item_number, int32_t slot);
int32_t EnableBaddieAI(int16_t item_number, int32_t Always);

extern CREATURE_INFO* baddie_slots;

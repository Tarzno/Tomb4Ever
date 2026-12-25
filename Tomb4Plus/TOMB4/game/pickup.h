#pragma once
#include "../global/types.h"

void SarcophagusCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll);
void KeyHoleCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll);
int32_t KeyHoleReached(ITEM_INFO* item, ITEM_INFO* l);
int32_t KeyHoleWalkTo(ITEM_INFO* item, ITEM_INFO* l);
void PuzzleDoneCollision(int16_t item_num, ITEM_INFO* l, COLL_INFO* coll);
void PuzzleDone(ITEM_INFO* item, int16_t item_number);
void AnimatingPickUp(int16_t item_number);
int16_t* FindPlinth(ITEM_INFO* item);
int32_t KeyTrigger(int16_t item_num);
int32_t PickupTrigger(int16_t item_num);
void RegeneratePickups();
void PickUpCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll);
void PuzzleHoleCollision(int16_t item_num, ITEM_INFO* l, COLL_INFO* coll);

// The pickups that come back when Lara has none of their ammunition left (OCB bit 128). The exe keeps 16 of them, in bytes: an
// item above 255 is another one there, a 17th overwrites what follows. FLEP's "Remap regenerating pickups array" (the 16
// Beyond the Basics games) has 256 words, and so has every game here (log 1322).
#define MAX_RPICKUPS 256
extern int32_t NumRPickups;
extern int16_t RPickups[MAX_RPICKUPS];
extern int8_t KeyTriggerActive;

#pragma once
#include "../global/types.h"

void InitialiseItemArray(int16_t num);
void KillItem(int16_t item_num);
int16_t CreateItem();
// Marks every slot CreateItem can still hand out (never used, or freed by KillItem): is_free[ITEM_COUNT].
void GetFreeItemSlots(uint8_t* is_free);
void InitialiseItem(int16_t item_num);
// The room whose list the item is in - not always the one it names: a door can stand in its neighbour's (log 1252).
// -1: in none, i.e. killed, or a slot nobody uses.
int32_t RoomHoldingItem(int16_t item_num);
void RemoveActiveItem(int16_t item_num);
void RemoveDrawnItem(int16_t item_num);
void AddActiveItem(int16_t item_num);
void ItemNewRoom(int16_t item_num, int16_t room_num);
void InitialiseFXArray(bool allocmem);
int16_t CreateEffect(int16_t room_num);
void KillEffect(int16_t fx_num);
void EffectNewRoom(int16_t fx_num, int16_t room_num);

extern int16_t next_fx_active;
extern int16_t next_item_active;

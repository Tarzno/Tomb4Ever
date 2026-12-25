#pragma once
#include "../../../global/types.h"

#define MAX_LOCUSTS 64

int32_t GetFreeLocust();
void TriggerLocust(ITEM_INFO* item);
void InitialiseLocustEmitter(int16_t item_number);
void ControlLocustEmitter(int16_t item_number);
void DrawLocusts();
void UpdateLocusts();

extern LOCUST_STRUCT Locusts[MAX_LOCUSTS];

// Savegame: TRNG's chunk 0x803B (Customize=CUST_SAVE_LOCUST, log 938). A
// record is the exe's locust record as it stands in memory, 30 bytes.
#define LOCUST_SAVE_RECORD_SIZE 30
int32_t LocustsWriteSaveRecords(uint8_t* out, int32_t max_records);
void LocustsRestoreSaveRecords(const uint8_t* in, int32_t count);

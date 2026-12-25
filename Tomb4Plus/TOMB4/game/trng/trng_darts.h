#pragma once

#include <cstdint>

struct ITEM_INFO;
struct NG_CUST_DARTS;

// What TRNG does to the dart emitters and their darts (log 882): Customize=CUST_DARTS
// and the changes TRNG makes whether a level has such a record or not. The map of the
// DLL is at the top of trng_darts.cpp. Every entry here is for a TRNG game only.

// Once per level start, when the items exist (NGCustLevelItemsCheck): the test hooks
// T4P_DEBUG_DART_RECORD / T4P_DEBUG_DART_OCB and the T4P_DEBUG_DARTS listing.
void NGCustDartsLevelStart(int32_t level);

// 0x100ce11c: the record the OCB of item `item_number` asks for, or NULL (OCB 0 = none).
const NG_CUST_DARTS *NGCustDartsForEmitter(int32_t item_number);

// A dart's record: TRNG keeps the index of the emitter that fired it in the dart's OCB
// (-1 for a dart without a record) and looks the record up again through it.
const NG_CUST_DARTS *NGCustDartsForDart(const ITEM_INFO *dart);

// Patch 0xF3, after the exe's damage: the TriggerGroup and the poison of a dart that
// hit Lara.
void NGCustDartsHitLara(ITEM_INFO *dart);

// Patch 0x143 (installed from TRNG 1.2.2.7; not by Coyote Creek 2's 1.2.2.6): TRNG's own
// step of a flying dart. False = the exe's step is to be made instead.
bool NGCustDartsStep(ITEM_INFO *dart);

// T4P_DEBUG_DARTS=1
bool NGCustDartsTrace();

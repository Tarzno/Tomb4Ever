#pragma once
#include "../../../tomb4/legacy_saves.h"
#include "../../../global/types.h"

// TR3-derived kayak, supplied by TRNG (slots KAYAK / KAYAK_LARA). See kayak.cpp.
struct KAYAK_INFO {
	int32_t turn_rot;          // paddle-driven yaw impulse, 16.16 of a rotation unit
	int32_t velocity;          // 16.16 of item->speed
	int32_t front_fallspeed;
	int32_t left_fallspeed;
	int32_t right_fallspeed;
	int32_t water;             // water surface the hull rides on (or the floor)
	PHD_VECTOR old_pos;
	int16_t stroke_count;      // paddle strokes taken in the current sweep
	int8_t frame2_latched;     // one-shot latch for the stroke counter
	int8_t turn;               // paddling to turn on the spot
	int8_t forward;            // paddling forward rather than turning
	int8_t true_water;         // riding real water rather than a dry floor
	int8_t paddle_equipped;    // the oar is in Lara's right hand and her legs are hidden
	int8_t mist_counter;
};

// Lara's origin while she rides: so far below the hull's own.
#define KAYAK_RIDER_BELOW 32

// -1 when this level has no kayak.
int16_t NGKayakSlot();
int16_t NGKayakLaraSlot();

void InitialiseKayak(int16_t item_number);
void KayakCollision(int16_t item_number, ITEM_INFO* l, COLL_INFO* coll);
void KayakControl();
void DrawKayak(ITEM_INFO* item);
void KayakStart(ITEM_INFO* item, ITEM_INFO* l);

// TRNG's wall shift for its TR3 water craft (kayak 0x1001a02e, boats 0x10016daf).
int32_t KayakDoShift(ITEM_INFO* item, PHD_VECTOR* newPos, PHD_VECTOR* oldPos);

// Mid-ride save/restore (NG savegame chunk 0x8462). The hull has no save_* flags
// (see the box in kayak.cpp), so the paddling state has to travel separately.
int32_t NGKayakGetRideState(int16_t* item_index, KAYAK_INFO* out);
void NGKayakSetRestoreState(int16_t item_index, const KAYAK_INFO* in);
void NGKayakDiscardRestoreState(); // per level: a state no KayakStart took is dropped
#if T4P_LEGACY_SAVES
bool NGKayakHasPre1099Question(int32_t level_items); // a level with a kayak, the slot's save bits set
void NGKayakSlotUsesPre1099Bits(bool old);         // off for a save written before log 1099
#endif
bool NGKayakAsWindows();          // T4P_DEBUG_KAYAK_AS_WINDOWS: the DLL's kayak, a diagnostic (log 1098)
bool NGKayakRestoreAsWindows(ITEM_INFO* item); // that switch's load: no re-seat, 0x8041 into the hull

// TRNG's own chunk 0x8041 (log 1097): the hull's data block as TRNG keeps it
// (TR3's KAYAKINFO, 0x2E bytes; the layout is in kayak.cpp). Write: 1 and the
// record while Lara rides a kayak, else 0. Read: hands the ride to KayakStart.
#define NG_KAYAK_TRNG_RECORD_SIZE 0x2E
int32_t NGKayakWriteTRNGRecord(uint8_t* out);
void NGKayakReadTRNGRecord(const uint8_t* in);

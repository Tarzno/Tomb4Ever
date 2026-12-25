#pragma once
#include "../../../global/types.h"
#include <cstdint>

// The submarine of TR3 (its UPV, or a diving suit), up to sixteen kinds of them in a level (an object of FLEP's plugins; see
// submarine.cpp). A script names them with Customize= records of categories 14 (the slots, the speeds), 15 (wake and mist), 16 (lamp,
// gun, wings, fans), 17 (getting on and off), 18 (breath and knocks) and 19 (bubbles, engine sounds).

bool SubmarineCustomize(int32_t level, const char* plugin, int32_t category, const int16_t* words, int32_t count);
void SubmarineSetup();                                      // from InitialiseObjects, after the stock object setup
void SubmarineLevelStart();                                 // the plugin's cbInitLoadNewLevel

bool IsSubmarine(const ITEM_INFO* item);
bool IsOnSubmarine();                                       // Lara
bool IsOnSubmarineNumber(int32_t number);                   // 0 - 15, as condition 5 has it
bool SubmarineControl();                                    // from LaraUnderWater and LaraSurface while she is on one; false: she goes on without it
void SubmarineGetOnNow(int16_t item_number);                // action 1
void SubmarineGetOffNow(int16_t ocb);                       // action 6: to the LARA_START_POS with that OCB
void SubmarineStopLoopingSounds();                          // when the menu opens

// What the plugin keeps of it in a savegame beside the item's own record.
struct SUBMARINE_STATE {
	int32_t max_speed;
	int16_t wake_item;                                      // whose wake is drawn, -1 none
	uint8_t breath;                                         // how hard she breathes
};
void SubmarineGetState(SUBMARINE_STATE* state);
void SubmarineSetState(const SUBMARINE_STATE* state);

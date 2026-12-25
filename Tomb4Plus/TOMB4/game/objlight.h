#pragma once
#include "../global/types.h"

void ControlPulseLight(int16_t item_number);
void ControlElectricalLight(int16_t item_number);
void ControlBlinker(int16_t item_number);

// Customize=CUST_LIGHT_OBJECT (log 782).
struct NG_LIGHT_OBJECT {
	int32_t r, g, b, intensity, time;
};
// `words`: Red, Green, Blue, Intensity, Time as the script has them (0xffff = IGNORE).
void NGSetLightObject(int32_t level, int32_t slot, const uint16_t* words);
const NG_LIGHT_OBJECT* NGLightObject(int32_t slot);


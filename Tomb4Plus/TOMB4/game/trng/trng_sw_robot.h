#pragma once

#include <stdint.h>

struct ITEM_INFO;
struct OBJECT_INFO;

// Plugin_SW_Robot (Paolone's SDK, resources/PLUGIN_SDK_STORE/Plugin/plugin_SW_Robot_vc2010_sources), log 1320: a robot that patrols
// on its own, looks round, and raises the alarm or shoots lightning when it sees Lara. What it is and what the port corrects: the
// .cpp. It has no trigger and nothing of its own in a savegame (trng_plugin_template_data.h).

bool NGIsSwRobotPluginName(const char *plugin);   // this plugin, and the level loads it
void NGSwRobotSetupObjects();                     // cbInitObjects: slot 499

// What the tutorial's other robot asks as well (trng_cleaner_robot.cpp, log 1321): the same routines in both plugins' sources.
// CheckFloor. For a wall everything else is as in the SDK's cleared structure: a flat square.
struct SWR_FLOOR {
	bool wall, gray;
	int32_t floor, ceiling, slope_type, slope_clicks, slope_facing;
	int16_t room_number;
};
SWR_FLOOR SwrCheckFloor(int32_t x, int32_t y, int32_t z, int16_t room_number);
// IsFreeWay: can it go on in this direction, by what lies `ahead` units from it, with a ceiling `height` above its floor?
bool SwrIsFreeWay(int16_t item_number, int16_t direction, int32_t ahead, int32_t height, SWR_FLOOR *next = nullptr);
bool SwrIsActive(const ITEM_INFO *item);          // TriggerActive without its side effect
bool SwrIsKilled(const ITEM_INFO *item);          // killed in this frame, though the items' loop has not taken it out yet
void SwrSetupObject(OBJECT_INFO *obj);            // both plugins' flag word 0x1368 and what TRNG gives a new slot

// Customize=CUST_STAR_WARS_ROBOT (1), <robot's NGLE index or ANY_SW_ROBOT>, <SWR_ flags>, <not read>, <TriggerGroup>. False: not one of its lines.
bool NGSwRobotCustomize(int32_t level, int32_t category, const int16_t *words, int32_t count);

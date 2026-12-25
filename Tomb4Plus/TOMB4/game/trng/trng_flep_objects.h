#pragma once
#include <cstdint>

// The objects of FLEP's two plugins (Plugin_FLEP, which compiles the C source in the game's patches.dll, and
// Plugin_FlexiblePatcher, which has the same source built in - GPL-3, by ChocolateFan, LoreRaider and Krys). A script gives them
// to a slot of the level with AssignSlot=<slot>,<type>:
//
//     1, 2, 3   OBJ_FLEP_BRIDGE_FLAT / _TILT1 / _TILT2: tomb4's own bridges, without TRNG's rules                  log 1313
//     4, 5      OBJ_FLEP_LIFT_DOORS1 / 2: the lift doors of TR5 (Customize 2: their sound)               log 1312
//     6 - 21    OBJ_FLEP_SPRITE1 .. 16: turns to the camera, one mesh a frame                              log 1314
//     22 - 37   OBJ_FLEP_ROLLINGBALL1 .. 16: the boulder of TR1 - 3 (traps.cpp)                           log 319 and on
//     38 - 53   OBJ_FLEP_TRAPDOOR1 .. 16: the trapdoors of TR1 - 3 and the drawbridges of TR2                     log 1313
//     54 - 69   OBJ_FLEP_TRAIN1 .. 16: the train of TR3 that runs Lara over (Customize 7)                 log 1316
//     70 - 85   OBJ_FLEP_SPRINGBOARD1 .. 16: the springboard of TR2 (Customize 9: how high it throws)     log 1312
//     86 - 101  OBJ_FLEP_SPINNING_BLADE1 .. 16: the spinning blade of TR2 and 3 (Customize 13)            log 1314
//
// and Customize 8 makes the bats of TR3 of an emitter's slot and a slot of bat poses (log 1314), 4 and 5 the minecart
// (objects/vehicles/minecart.cpp), 10 to 12 the quad bikes (objects/vehicles/quadbike.cpp, log 1315), 14 to 19 the submarines
// (objects/vehicles/submarine.cpp, log 1317).
//
// Which types a game's Plugin_FLEP knows is read from the C source it ships: the `case <n>:` lines of its cbAssignSlotMine. The
// Beyond the Basics games' has no springboard and no trapdoor, Kitten's has no object at all.

// Gives `slot` what the plugin's cbInitObjects gives an object of that type. False: the port does not have the type.
bool NGFlepInstallObject(const char *plugin, int32_t slot, int32_t obj_type);
// A Customize= record of categories 2 (lift doors), 7 (train), 8 (bats), 9 (springboard) and 13 (spinning blade): the words after the plugin's
// number.
bool NGFlepObjectsCustomize(int32_t level, const char *plugin, int32_t category, const int16_t *words, int32_t count);
// Every level's start, before the slots are given out.
void NGFlepObjectsLevelStart();
// The bat emitters, which no AssignSlot= names: after the slots, as in the plugin's cbInitObjects.
void NGFlepInstallBats();

// A lift door asks TriggerActive as DOOR_TYPE1 - 8 do, but its animation never changes: its width is item_flags[0], 0 when open.
bool NGFlepIsLiftDoor(int16_t object_number);
void LiftDoorsControl(int16_t item_number);
void SpringBoardControl(int16_t item_number);
// The old-style trapdoor: a floor over two squares while its animation state is 0. TR4's own are TrapDoorControl (traps.cpp).
void OldTrapDoorControl(int16_t item_number);

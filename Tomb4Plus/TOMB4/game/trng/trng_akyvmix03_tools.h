#pragma once
#include <cstdint>

// Plugin_AkyVMix03's triggers of log 1309 (trng_akyvmix03_tools.cpp; the rules in trng_akyvmix03_rules.h): flipeffects 593 (triggers in the
// menus, AkyVMix02's once more), 602 (ambience by the camera's room), 605 (colours of TRNG's bars), 606 (the strength of Lara's hands) with
// condition 108, 607 (walking mode), 608 (guns with clips), 609 (room properties).

bool NGAkyVMix03ToolsRecord(uint32_t level, uint32_t category, const uint16_t *words, uint32_t count);
bool NGAkyVMix03ToolsHasFlipEffect(int32_t number);
bool NGAkyVMix03ToolsFlipEffect(uint16_t number, uint16_t timer, uint16_t extra);
bool NGAkyVMix03ToolsCondition(int32_t object, uint16_t extra);   // 108

void NGAkyVMix03ToolsLevelStart();   // cbInitLoadNewLevel
void NGAkyVMix03ToolsGameStart();    // cbInitGame: which clips are begun
void NGAkyVMix03ToolsFrame();        // a frame of the level, after NGAkyVMix03UpdateEnemyBars
void NGAkyVMix03ToolsMenuFrame();    // a drawn frame of the pause, the inventory, a list

// Other colours for a bar of TRNG's (0 health, 1 dash, 2 air, 3 .. 6 custom 1 .. 4, 7 damage, 8 cold), 0xRRGGBB; false: as it is.
bool NGAkyVMix03BarFill(int32_t bar, uint32_t *rgb);
bool NGAkyVMix03BarBack(int32_t bar, uint32_t *rgb);

// The parts of the plugin's savegame blocks (trng_akyvmix03_savedata.cpp), at the plugin's own offsets.
void NGAkyVMix03ToolsWriteLocal(uint8_t *block);
void NGAkyVMix03ToolsReadLocal(const uint8_t *block);
void NGAkyVMix03ToolsWriteGlobal(uint8_t *block);
void NGAkyVMix03ToolsReadGlobal(const uint8_t *block);

// Of trng_akyvmix.cpp: this frame's texts and pictures beside the enemy bars, and whether they rest (flipeffects 592 / 594).
void NGAkyVMix03AddText(int32_t x, int32_t y, uint8_t size, uint8_t colour, const char *text);
void NGAkyVMix03AddPicture(int32_t x, int32_t y, int32_t width, int32_t height, int32_t slot, int32_t sprite, uint8_t opacity);
bool NGAkyVMix03TextsStopped();

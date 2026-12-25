#pragma once
#include <cstdint>

// Plugin_AkyVMix02's triggers of log 1308 (trng_akyvmix02_tools.cpp): a slot's shadow (flipeffects 585 / 586, condition 115),
// the diagnostic screen and log (588 - 590), triggers in the menus (593), switch sequences (600 / 601, condition 110) and the
// level before (condition 113).

// Which screen is up, the plugin's byte 0x1003ed9f and what stands beside it. LEVEL is everything that is no menu.
enum AkyVMix02Screen : uint8_t {
	AKY02_SCREEN_LEVEL,
	AKY02_SCREEN_TITLE,          // the title's main menu
	AKY02_SCREEN_TITLE_LEVELS,   // its level select
	AKY02_SCREEN_TITLE_LOAD,     // its load list
	AKY02_SCREEN_TITLE_OPTIONS,
	AKY02_SCREEN_TITLE_KEYS,     // the page of the keys
	AKY02_SCREEN_PAUSE,
	AKY02_SCREEN_STATISTICS,
	AKY02_SCREEN_OPTIONS,
	AKY02_SCREEN_KEYS,
	AKY02_SCREEN_INVENTORY,
	AKY02_SCREEN_EXAMINE,
	AKY02_SCREEN_INVENTORY_SAVE, // the lists opened from the inventory
	AKY02_SCREEN_INVENTORY_LOAD,
	AKY02_SCREEN_SAVE,           // and by their keys
	AKY02_SCREEN_LOAD,
};

// Once for every frame that is drawn, before its polygons go out: the triggers of flipeffect 593 and the diagnostic screen.
// leaving: the player has chosen what ends this screen for good (a savegame, a level, "Exit to Title"), it only fades out.
void NGAkyVMix02ScreenFrame(AkyVMix02Screen screen, bool leaving);
void NGAkyVMix02LevelFrame();   // the same for a level's and the title's frames
void NGAkyVMix02LoadingFrame(); // and for the loading picture's, while it is faded in

// AkyVMix03's flipeffect 593 is AkyVMix02's, instruction for instruction (log 1309): plugin 0 / 1, each with five places of its own. The
// record's words with its id, and the 0x51 bytes both plugins save for it.
void NGAkyVMixMenuFlip(int32_t plugin, uint16_t id, const uint16_t *words);
void NGAkyVMixMenuWrite(int32_t plugin, uint8_t *at);
void NGAkyVMixMenuRead(int32_t plugin, const uint8_t *at);

bool NGAkyVMix02ToolsRecord(uint32_t level, uint32_t category, const uint16_t *words, uint32_t count);
bool NGAkyVMix02ToolsFlipEffect(uint16_t number, uint16_t timer, uint16_t extra);
bool NGAkyVMix02ToolsCondition(uint16_t number, int32_t object, uint16_t extra);
bool NGAkyVMix02ToolsHasFlipEffect(int32_t number);
bool NGAkyVMix02ToolsHasCondition(int32_t number);

void NGAkyVMix02ToolsLevelStart();                       // cbInitLoadNewLevel: the LEVEL's state is empty
void NGAkyVMix02ToolsGameStart();                        // the GAME's (the diagnostic screen)
void NGAkyVMix02ToolsCycleBegin(int32_t backup_tick, int32_t door_tick, int32_t door_level);

// The parts of the plugin's savegame blocks (trng_akyvmix02_savedata.cpp), at the plugin's own offsets.
void NGAkyVMix02ToolsWriteLocal(uint8_t *block);
void NGAkyVMix02ToolsReadLocal(const uint8_t *block);
void NGAkyVMix02ToolsWriteGlobal(uint8_t *block);
void NGAkyVMix02ToolsReadGlobal(const uint8_t *block);

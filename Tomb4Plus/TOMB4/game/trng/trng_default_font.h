#pragma once
#include "../../global/types.h"
#include <string>

struct NG_WINDOWS_FONT;

// A text for a WindowsFont= record: as it is, or marked UTF-8 when the record's character
// set, its flags or the text itself ask for another script (specific/trng_unicode_text.h).
// Every text drawn with such a record goes through here first.
std::string NGWindowsFontRecordText(const NG_WINDOWS_FONT *font, const char *text);

// ---- DefaultWindowsFont= (log 1324) ----------------------------------------------------
//
//   DefaultWindowsFont= IdWindowsFont, DWF_ flags (none exist), LineSpacing, then eleven
//                       distances in y: MainMenuOffsets, NewGameTitle, LoadGameTitle,
//                       NewGameList, LoadGameList, OptionSettings, OptionCmdList,
//                       PauseScreen, StatList, InventoryItemName, ExamineText
//
// in the script's [Title] section: every text tomb4's PrintString draws - menus, save list,
// inventory, statistics, narration, counters - is printed with that Windows font instead of
// the game's letters. It is how a game speaks Russian or Greek; Paolone's own example is
// "204:Arial". IsWindowsText in Paolone's zPatchesTomb4.cpp, 1.3.0.7 0x100d2e3a, the same
// range table and colours in 1.2.2.7. No installed game has it.

// Which of the eleven screens a print belongs to. TRNG knows it by the print's return
// address (table 0x1015c5f0); here the screen says so.
enum NG_TEXT_SITE {
	NG_TEXT_SITE_NONE = -1,
	NG_TEXT_SITE_MAIN_MENU,
	NG_TEXT_SITE_NEW_GAME_TITLE,
	NG_TEXT_SITE_LOAD_GAME_TITLE,
	NG_TEXT_SITE_NEW_GAME_LIST,
	NG_TEXT_SITE_LOAD_GAME_LIST,
	NG_TEXT_SITE_OPTION_SETTINGS,
	NG_TEXT_SITE_OPTION_KEYS,
	NG_TEXT_SITE_PAUSE,
	NG_TEXT_SITE_STATISTICS,
	NG_TEXT_SITE_ITEM_NAME,
	NG_TEXT_SITE_EXAMINE,
	NG_TEXT_SITE_COUNT,
	NG_TEXT_SITE_NARRATION   // no screen of tomb4's and no distance: a text of the level's
};
extern int32_t ng_text_site;
struct NGTextSite {
	int32_t saved;
	explicit NGTextSite(int32_t site) : saved(ng_text_site) { ng_text_site = site; }
	~NGTextSite() { ng_text_site = saved; }
};

// The script's record: `words` behind the block's header, `font` the WindowsFont= it names
// as this level section has defined it so far, NULL = not (yet) defined.
void NGRegisterDefaultWindowsFont(int32_t level, const uint16_t *words, uint32_t word_count, const NG_WINDOWS_FONT *font);
// A level begins: takes its record, or the title's, and never gives the font up again.
void NGDefaultWindowsFontLevelStart(int32_t level);
bool NGDefaultWindowsFontActive();

// PrintString's work: `y` is the baseline tomb4 would write on. False = not active.
bool NGDefaultWindowsFontPrint(int32_t x, int32_t y, uint8_t col, const char *string, uint16_t flags);
// GetStringLength's: the first line's width, the first line's top above and bottom below `y`.
int32_t NGDefaultWindowsFontLength(const char *string, int32_t *top, int32_t *bottom);
// What the row height of tomb4's screens is multiplied by.
float NGDefaultWindowsFontRowFactor();
// The selected row's grey goes up and down between white and black, once per frame.
void NGDefaultWindowsFontPulse();

// The code page this game's language file is written in: the default font's, else 1252. For
// what leaves the game - the game manager's list, the window's title, a screenshot's name.
int32_t NGGameTextCodePage();
std::string NGGameTextUTF8(const char *text);
// platform_json_string for a text of the game: the same for a 1252 game, real letters
// (\u0413...) for any other.
std::string NGGameTextJson(const char *text);

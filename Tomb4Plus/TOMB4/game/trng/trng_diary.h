#pragma once

#include <cstdint>
#include <string>
#include <vector>

// TRNG's Lara's Diary - a browsable log of NG-extra strings the level appends to
// as the adventure progresses.
//
//   219: Diary. Add <&>Extra NG String to (E)Diary
//   220: Diary. Clear all strings in <&>Diary
//   221: Diary. Remove last string from <&>Diary
//   222: Diary. Show <&>Diary at (E)page
//
// The diary itself is configured by the `Diary=` script command (NG block 0x21,
// parsed in trng_script_parser.cpp into NG_DIARY): an inventory item slot, a
// background IMAGEn.bmp, a page layout, the NG string used as the opening page,
// and two `WindowsFont=` ids for the title and the body text.
//
// **Note the parameter order of 219 is the reverse of the others**: there `<&>`
// is the STRING and `(E)` is the diary; in 220/221/222 `<&>` is the diary. That
// is what the manual's own names say, and getting it backwards silently files
// every entry under the wrong diary.

// The manual allows ten diaries per level; this is the page count per diary.
// TRNG documents "an unlimited number of pages"; the levels that use one add at
// most a couple of dozen strings, so this is generous rather than a real limit.
#define MAX_NG_DIARY_ENTRIES 64

bool NGDiaryAddString(uint16_t diary_id, uint16_t string_id);   // 219
int32_t NGDiaryLastString(uint16_t diary_id);                   // its newest entry, or -1
bool NGDiaryClear(uint16_t diary_id);                           // 220
bool NGDiaryRemoveLast(uint16_t diary_id);                      // 221
bool NGDiaryShow(uint16_t diary_id, uint16_t page);             // 222; page is the (E) value: 0 = last, N = page N
void NGDiaryOpenAtIndex(uint16_t diary_id, int32_t index);      // 0-based; inventory + debug entry points

// The inventory entry point: the Diary= record names an inventory item slot
// (a QUEST item), and using that item opens the diary "like it was an Examine
// object" (manual). Returns the diary id for an object slot, or -1.
int32_t NGDiaryForInventorySlot(int16_t object_slot);

// Called from the inventory when that item is used. The diary cannot open while
// the inventory still owns the screen, so this only records the request;
// NGDiaryProcess() opens it on the next game frame.
void NGDiaryRequestOpen(int32_t diary_id);

// True while the diary viewer owns the screen. Gameplay and the normal HUD are
// suspended for as long as this is set.
bool NGDiaryIsOpen();

// True while the game stands still for a reader: a diary is open or asked for, or the message of
// flipeffects 148 / 149 waits for Escape. ControlPhase then begins no cycle (log 1256).
bool NGCycleWaits();

// One step of that wait: opens a diary requested from the inventory, then handles page navigation and
// closing: Left / Right turn, Escape / Look close.
void NGDiaryProcess();

// A text in the WindowsFont armed on the TrueType renderer, broken into lines at `width_px`.
std::vector<std::string> NGWrapWindowsFontText(const char *text, int32_t width_px, int32_t pixel_size);

struct NG_WINDOWS_FONT;
// A text as GDI's DrawText puts it into a rectangle: the font's own face, style, shadow, colour
// and alignment, lines broken at the width. A line that begins below the rectangle is left out.
// A TURNED font (WFF_ROTATE_90 / _INV_90) is TextOut's instead: the text alone, turned a quarter
// about the rectangle's top-left corner, unwrapped and unaligned (log 1218).
// One block of lines as they are, at a place and in a colour of the caller's, with the record's face, style and shadow.
void NGPrintWindowsFontBlock(const NG_WINDOWS_FONT *font, int32_t x, int32_t y, uint32_t rgb, int32_t size, const char *text, uint16_t align);
void NGPrintWindowsFontText(const NG_WINDOWS_FONT *font, int32_t x, int32_t y, int32_t w, int32_t h, int32_t size, const char *text);

// A turned font where TRNG's own turned print makes no usable page (the port's ruling, log 1218):
// the diary and the savegame panel turn every block or line about its own corner, so the lines
// fall into one column over each other (and the diary's body lands at an undefined height); the
// input box prints with DrawText, which cannot turn. The port draws upright there and says so,
// once per font and place. Does nothing for an upright font.
void NGNoteUprightTurnedFont(const NG_WINDOWS_FONT *font, const char *where);

// Draw the open diary. Call from the 2D/HUD pass.
void NGDiaryDraw();

// LDF_ZOOM_START (log 1227): the page grows over the screen as it was when the diary opened.
// Once per drawn frame, when everything 2D is in the sort list (`screen_first` = its first entry):
// without a diary it keeps a copy of those entries, while a page grows it takes the page out of
// the list for a flush of its own. NGDiaryAddKeptScreen puts the copy back for that flush.
void NGDiaryFinishFrame(int32_t screen_first);
void NGDiaryAddKeptScreen();
// A texture page was inserted at this index: the copy's pages from there on have moved up one.
void NGDiaryTexturePageInserted(int32_t page);

// Call on level setup, before the savegame restore.
void NGResetDiaries();

// Savegame support (TRNG's chunk 0x8043 since log 1011; the port's 0x8442
// before, still read). Which strings a diary holds is gameplay progress - a page
// added by a trigger the player has already passed must still be there after a
// reload. The open/closed state deliberately is NOT saved: a savegame is never
// written while the viewer owns the screen.
int32_t NGGetDiaryEntryCount(int32_t diary_index);
uint16_t NGGetDiaryEntry(int32_t diary_index, int32_t entry);
void NGRestoreDiaryEntry(uint16_t diary_id, uint16_t string_id);
// The opening page: the Diary= record's FirstString unless a save or the hub's
// Lara block brought another (TRNG keeps it as the first entry of its list).
// 0xffff = none.
uint16_t NGGetDiaryFirstWord(int32_t diary_index);
void NGRestoreDiaryFirstWord(uint16_t diary_id, uint16_t word);

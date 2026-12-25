#pragma once

#include "../../global/types.h"

// TRNG's InputBox (log 1212): flipeffect 409, "Images. Perform <&>InputBox parameters and wait
// for player input", its script record Parameters=PARAM_INPUT_BOX (18), and the rectangle
// record Parameters=PARAM_RECT (15) that places the text above the typed one. A picture covers
// the screen, the game stands still, and the player types a text or a number until Enter or
// Escape. What was typed is TRNG's LastInputText and LastInputNumber, which the variable
// conditions and flipeffects read. No installed game uses it.
//
// Read in Paolone's source (Tomb_NextGeneration.cpp 14845 and 43173, trng_flipeffects.cpp 2577,
// zPatchesTomb4.cpp 9038) and in the shipped 1.3.0.7, the same routine for routine: the
// flipeffect 0x100a83b9, the start 0x1009d21e, the picture 0x1007cfdc, the keys 0x1004ab51, the
// records 0x100718c7 / 0x10071ae8. The keys were compared with the DLL run in Unicorn
// (tools/dll_twin/inputbox_*.py).
//
// Corrected (the port's rulings, docs/deliberate-deviations.md): TRNG reads a key by its place
// on an American keyboard and takes no key while another is down; its text does not grow with
// the window as its picture does.

#define NG_MAX_INPUT_BOXES 100      // per level (TRNG's MAX_INPUT_BOX); ids 0..999
#define NG_MAX_SCREEN_RECTS 300     // per level (MAX_MY_RECT); ids 0..2999
#define NG_MAX_EXTRA_KEYS 64        // TRNG's room for string 666

void NGResetInputBoxParams();
// id, Image= id, WindowsFont= id, characters, sound, RIB_ flags, extra parameter
bool NGRegisterInputBoxParam(int32_t level, const uint16_t *words, uint32_t word_count);
// id, x, y, width, height (thousandths of the screen), text colour, background colour
bool NGRegisterRectParam(int32_t level, const uint16_t *words, uint32_t word_count);

struct NGScreenRect {
	int16_t x, y;
	uint16_t w, h;
	int16_t text_color;      // ForeColor
	int16_t back_color;
};
// The level's rectangle of that id, or null. The binoculars' instruments have theirs in pixels
// of a 1024 x 768 picture (trng_binoculars.h).
const NGScreenRect *NGFindScreenRect(int32_t id);

// Flipeffect 409.
void NGPerformInputBox(uint16_t id);

// The box inside the modal picture's loop (NGShowInputBoxImage, specific/trng_background.cpp).
// Open: false when the box cannot be shown (the reason is logged). Frame: the keys since the
// last one, then the texts, in the picture's rectangle in pixels; 0 = go on, 1 = Enter,
// -1 = Escape. Close: waits until every key is up, so that the Enter of the box (or a digit:
// the weapon and medipack keys) does nothing in the game.
bool NGInputBoxOpen();
int32_t NGInputBoxFrame(int32_t x, int32_t y, int32_t w, int32_t h);
void NGInputBoxClose();

// True while the keyboard belongs to the box: the game's own readers see no key.
bool NGInputBoxOwnsKeyboard();

void NGDebugInputBoxTwin();   // T4P_DEBUG_INPUT_BOX_TWIN, see the definition

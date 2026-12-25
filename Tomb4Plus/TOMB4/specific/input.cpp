#include "../tomb4/pch.h"
#include "input.h"

#include <deque>
#include <mutex>

#include "dxshell.h"
#include "../game/sound.h"
#include "../game/newinv.h"
#include "../game/lara_states.h"
#include "../game/control.h"
#include "../game/camera.h"
#include "LoadSave.h"
#include "winmain.h"
#include "../game/lara.h"
#include "../game/larafire.h"
#include "../game/trng/trng_harpoon.h"
#include "../game/savegame.h"
#include "../game/gameflow.h"
#include "../game/spotcam.h"
#include "../tomb4/tomb4.h"
#include "../tomb4/ask.h"

#include "../game/trng/trng.h"
#include "../game/trng/trng_extra_state.h"
#include "../game/trng/trng_input_box.h"
#include "../game/trng/trng_demo.h"
#include "../game/trng/trng_keypad.h"
#include "../game/trng/trng_globaltrigger.h"
#include "../game/trng/trng_flep_patches.h"
#include "../game/trng/trng_script_parser.h"
#include "../game/trng/trng_diary.h"
#include "../game/trng/trng_chocolatefan.h"   // the save crystals' F5 (log 1265)
#include "../game/trng/trng_classic_inventory.h"

#include "function_stubs.h"

int32_t convert_sdl_scancode_to_tomb_keycode(int32_t scancode) {
	switch (scancode) {
		case SDL_SCANCODE_UNKNOWN:
			return 0x00; //
		case SDL_SCANCODE_A:
			return T4P_KEY_A;
		case SDL_SCANCODE_B:
			return T4P_KEY_B;
		case SDL_SCANCODE_C:
			return T4P_KEY_C;
		case SDL_SCANCODE_D:
			return T4P_KEY_D;
		case SDL_SCANCODE_E:
			return T4P_KEY_E;
		case SDL_SCANCODE_F:
			return T4P_KEY_F;
		case SDL_SCANCODE_G:
			return T4P_KEY_G;
		case SDL_SCANCODE_H:
			return T4P_KEY_H;
		case SDL_SCANCODE_I:
			return T4P_KEY_I;
		case SDL_SCANCODE_J:
			return T4P_KEY_J;
		case SDL_SCANCODE_K:
			return T4P_KEY_K;
		case SDL_SCANCODE_L:
			return T4P_KEY_L;
		case SDL_SCANCODE_M:
			return T4P_KEY_M;
		case SDL_SCANCODE_N:
			return T4P_KEY_N;
		case SDL_SCANCODE_O:
			return T4P_KEY_O;
		case SDL_SCANCODE_P:
			return T4P_KEY_P;
		case SDL_SCANCODE_Q:
			return T4P_KEY_Q;
		case SDL_SCANCODE_R:
			return T4P_KEY_R;
		case SDL_SCANCODE_S:
			return T4P_KEY_S;
		case SDL_SCANCODE_T:
			return T4P_KEY_T;
		case SDL_SCANCODE_U:
			return T4P_KEY_U;
		case SDL_SCANCODE_V:
			return T4P_KEY_V;
		case SDL_SCANCODE_W:
			return T4P_KEY_W;
		case SDL_SCANCODE_X:
			return T4P_KEY_X;
		case SDL_SCANCODE_Y:
			return T4P_KEY_Y;
		case SDL_SCANCODE_Z:
			return T4P_KEY_Z;

		case SDL_SCANCODE_1:
			return T4P_KEY_1;
		case SDL_SCANCODE_2:
			return T4P_KEY_2;
		case SDL_SCANCODE_3:
			return T4P_KEY_3;
		case SDL_SCANCODE_4:
			return T4P_KEY_4;
		case SDL_SCANCODE_5:
			return T4P_KEY_5;
		case SDL_SCANCODE_6:
			return T4P_KEY_6;
		case SDL_SCANCODE_7:
			return T4P_KEY_7;
		case SDL_SCANCODE_8:
			return T4P_KEY_8;
		case SDL_SCANCODE_9:
			return T4P_KEY_9;
		case SDL_SCANCODE_0:
			return T4P_KEY_0;

		case SDL_SCANCODE_RETURN:
			return T4P_KEY_RETURN;
		case SDL_SCANCODE_ESCAPE:
			return T4P_KEY_ESCAPE;
		case SDL_SCANCODE_BACKSPACE:
			return T4P_KEY_BACK;
		case SDL_SCANCODE_TAB:
			return T4P_KEY_TAB;
		case SDL_SCANCODE_SPACE:
			return T4P_KEY_SPACE;

		case SDL_SCANCODE_RIGHT:
			return T4P_KEY_RIGHT;
		case SDL_SCANCODE_LEFT:
			return T4P_KEY_LEFT;
		case SDL_SCANCODE_DOWN:
			return T4P_KEY_DOWN;
		case SDL_SCANCODE_UP:
			return T4P_KEY_UP;

		case SDL_SCANCODE_MINUS:
			return T4P_KEY_MINUS;
		case SDL_SCANCODE_EQUALS:
			return T4P_KEY_EQUALS;
		case SDL_SCANCODE_LEFTBRACKET:
			return T4P_KEY_LBRACKET;
		case SDL_SCANCODE_RIGHTBRACKET:
			return T4P_KEY_RBRACKET;
		case SDL_SCANCODE_BACKSLASH:
			return T4P_KEY_BACKSLASH;

		case SDL_SCANCODE_LCTRL:
			return T4P_KEY_LCONTROL;
		case SDL_SCANCODE_LSHIFT:
			return T4P_KEY_LSHIFT;
		case SDL_SCANCODE_LALT:
			return T4P_KEY_LALT;
		case SDL_SCANCODE_LGUI:
			return T4P_KEY_LWIN;
		case SDL_SCANCODE_RCTRL:
			return T4P_KEY_RCONTROL;
		case SDL_SCANCODE_RSHIFT:
			return T4P_KEY_RSHIFT;
		case SDL_SCANCODE_RALT:
			return T4P_KEY_RALT;
		case SDL_SCANCODE_RGUI:
			return T4P_KEY_RWIN;

		case SDL_SCANCODE_COMMA:
			return T4P_KEY_COMMA;
		case SDL_SCANCODE_PERIOD:
			return T4P_KEY_PERIOD;


		case SDL_SCANCODE_KP_1:
			return T4P_KEY_NUMPAD1;
		case SDL_SCANCODE_KP_2:
			return T4P_KEY_NUMPAD2;
		case SDL_SCANCODE_KP_3:
			return T4P_KEY_NUMPAD3;
		case SDL_SCANCODE_KP_4:
			return T4P_KEY_NUMPAD4;
		case SDL_SCANCODE_KP_5:
			return T4P_KEY_NUMPAD5;
		case SDL_SCANCODE_KP_6:
			return T4P_KEY_NUMPAD6;
		case SDL_SCANCODE_KP_7:
			return T4P_KEY_NUMPAD7;
		case SDL_SCANCODE_KP_8:
			return T4P_KEY_NUMPAD8;
		case SDL_SCANCODE_KP_9:
			return T4P_KEY_NUMPAD9;
		case SDL_SCANCODE_KP_0:
			return T4P_KEY_NUMPAD0;
		case SDL_SCANCODE_KP_PERIOD:
			return T4P_KEY_NUMPADPERIOD;
		case SDL_SCANCODE_KP_PLUS:
			return T4P_KEY_ADD;
		case SDL_SCANCODE_KP_MINUS:
			return T4P_KEY_MINUS;
		case SDL_SCANCODE_KP_DIVIDE:
			return T4P_KEY_DIVIDE;
		case SDL_SCANCODE_KP_MULTIPLY:
			return T4P_KEY_MULTIPLY;
		case SDL_SCANCODE_KP_ENTER:
			return T4P_KEY_NUMPADENTER;

		case SDL_SCANCODE_CAPSLOCK:
			return T4P_KEY_CAPS_LOCK;

		case SDL_SCANCODE_INSERT:
			return T4P_KEY_INSERT;
		case SDL_SCANCODE_HOME:
			return T4P_KEY_HOME;
		case SDL_SCANCODE_PAGEUP:
			return T4P_KEY_PAGE_UP;
		case SDL_SCANCODE_DELETE:
			return T4P_KEY_DELETE;
		case SDL_SCANCODE_END:
			return T4P_KEY_END;
		case SDL_SCANCODE_PAGEDOWN:
			return T4P_KEY_PAGE_DOWN;

		case SDL_SCANCODE_SEMICOLON:
			return T4P_KEY_SEMICOLON;
		case SDL_SCANCODE_SLASH:
			return T4P_KEY_SLASH;
		case SDL_SCANCODE_APOSTROPHE:
			return T4P_KEY_APOSTROPHE;
		case SDL_SCANCODE_GRAVE:
			return T4P_KEY_GRAVE;

		case SDL_SCANCODE_NONUSBACKSLASH:
			return T4P_KEY_OEM_102; // This might have issues with different keyboard layouts.

		default:
			return 0x00;
	}
};

int32_t convert_tomb_keycode_to_sdl_scancode(int32_t tomb_keycode) {
	switch (tomb_keycode) {
		case T4P_KEY_A:
			return SDL_SCANCODE_A;
		case T4P_KEY_B:
			return SDL_SCANCODE_B;
		case T4P_KEY_C:
			return SDL_SCANCODE_C;
		case T4P_KEY_D:
			return SDL_SCANCODE_D;
		case T4P_KEY_E:
			return SDL_SCANCODE_E;
		case T4P_KEY_F:
			return SDL_SCANCODE_F;
		case T4P_KEY_G:
			return SDL_SCANCODE_G;
		case T4P_KEY_H:
			return SDL_SCANCODE_H;
		case T4P_KEY_I:
			return SDL_SCANCODE_I;
		case T4P_KEY_J:
			return SDL_SCANCODE_J;
		case T4P_KEY_K:
			return SDL_SCANCODE_K;
		case T4P_KEY_L:
			return SDL_SCANCODE_L;
		case T4P_KEY_M:
			return SDL_SCANCODE_M;
		case T4P_KEY_N:
			return SDL_SCANCODE_N;
		case T4P_KEY_O:
			return SDL_SCANCODE_O;
		case T4P_KEY_P:
			return SDL_SCANCODE_P;
		case T4P_KEY_Q:
			return SDL_SCANCODE_Q;
		case T4P_KEY_R:
			return SDL_SCANCODE_R;
		case T4P_KEY_S:
			return SDL_SCANCODE_S;
		case T4P_KEY_T:
			return SDL_SCANCODE_T;
		case T4P_KEY_U:
			return SDL_SCANCODE_U;
		case T4P_KEY_V:
			return SDL_SCANCODE_V;
		case T4P_KEY_W:
			return SDL_SCANCODE_W;
		case T4P_KEY_X:
			return SDL_SCANCODE_X;
		case T4P_KEY_Y:
			return SDL_SCANCODE_Y;
		case T4P_KEY_Z:
			return SDL_SCANCODE_Z;

		case T4P_KEY_1:
			return SDL_SCANCODE_1;
		case T4P_KEY_2:
			return SDL_SCANCODE_2;
		case T4P_KEY_3:
			return SDL_SCANCODE_3;
		case T4P_KEY_4:
			return SDL_SCANCODE_4;
		case T4P_KEY_5:
			return SDL_SCANCODE_5;
		case T4P_KEY_6:
			return SDL_SCANCODE_6;
		case T4P_KEY_7:
			return SDL_SCANCODE_7;
		case T4P_KEY_8:
			return SDL_SCANCODE_8;
		case T4P_KEY_9:
			return SDL_SCANCODE_9;
		case T4P_KEY_0:
			return SDL_SCANCODE_0;

		case T4P_KEY_RETURN:
			return SDL_SCANCODE_RETURN;
		case T4P_KEY_ESCAPE:
			return SDL_SCANCODE_ESCAPE;
		case T4P_KEY_BACK:
			return SDL_SCANCODE_BACKSPACE;
		case T4P_KEY_TAB:
			return SDL_SCANCODE_TAB;
		case T4P_KEY_SPACE:
			return SDL_SCANCODE_SPACE;

		case T4P_KEY_RIGHT:
			return SDL_SCANCODE_RIGHT;
		case T4P_KEY_LEFT:
			return SDL_SCANCODE_LEFT;
		case T4P_KEY_DOWN:
			return SDL_SCANCODE_DOWN;
		case T4P_KEY_UP:
			return SDL_SCANCODE_UP;

		case T4P_KEY_MINUS:
			return SDL_SCANCODE_MINUS;
		case T4P_KEY_EQUALS:
			return SDL_SCANCODE_EQUALS;
		case T4P_KEY_LBRACKET:
			return SDL_SCANCODE_LEFTBRACKET;
		case T4P_KEY_RBRACKET:
			return SDL_SCANCODE_RIGHTBRACKET;
		case T4P_KEY_BACKSLASH:
			return SDL_SCANCODE_BACKSLASH;

		case T4P_KEY_LCONTROL:
			return SDL_SCANCODE_LCTRL;
		case T4P_KEY_LSHIFT:
			return SDL_SCANCODE_LSHIFT;
		case T4P_KEY_LALT:
			return SDL_SCANCODE_LALT;
		case T4P_KEY_LWIN:
			return SDL_SCANCODE_LGUI;
		case T4P_KEY_RCONTROL:
			return SDL_SCANCODE_RCTRL;
		case T4P_KEY_RSHIFT:
			return SDL_SCANCODE_RSHIFT;
		case T4P_KEY_RALT:
			return SDL_SCANCODE_RALT;
		case T4P_KEY_RWIN:
			return SDL_SCANCODE_RGUI;

		case T4P_KEY_COMMA:
			return SDL_SCANCODE_COMMA;
		case T4P_KEY_PERIOD:
			return SDL_SCANCODE_PERIOD;

		case T4P_KEY_NUMPAD1:
			return SDL_SCANCODE_KP_1;
		case T4P_KEY_NUMPAD2:
			return SDL_SCANCODE_KP_2;
		case T4P_KEY_NUMPAD3:
			return SDL_SCANCODE_KP_3;
		case T4P_KEY_NUMPAD4:
			return SDL_SCANCODE_KP_4;
		case T4P_KEY_NUMPAD5:
			return SDL_SCANCODE_KP_5;
		case T4P_KEY_NUMPAD6:
			return SDL_SCANCODE_KP_6;
		case T4P_KEY_NUMPAD7:
			return SDL_SCANCODE_KP_7;
		case T4P_KEY_NUMPAD8:
			return SDL_SCANCODE_KP_8;
		case T4P_KEY_NUMPAD9:
			return SDL_SCANCODE_KP_9;
		case T4P_KEY_NUMPAD0:
			return SDL_SCANCODE_KP_0;
		case T4P_KEY_NUMPADPERIOD:
			return SDL_SCANCODE_KP_PERIOD;
		case T4P_KEY_ADD:
			return SDL_SCANCODE_KP_PLUS;
		case T4P_KEY_SUBTRACT:
			return SDL_SCANCODE_KP_MINUS;
		case T4P_KEY_DIVIDE:
			return SDL_SCANCODE_KP_DIVIDE;
		case T4P_KEY_MULTIPLY:
			return SDL_SCANCODE_KP_MULTIPLY;
		case T4P_KEY_NUMPADENTER:
			return SDL_SCANCODE_KP_ENTER;

		case T4P_KEY_CAPS_LOCK:
			return SDL_SCANCODE_CAPSLOCK;

		case T4P_KEY_INSERT:
			return SDL_SCANCODE_INSERT;
		case T4P_KEY_HOME:
			return SDL_SCANCODE_HOME;
		case T4P_KEY_PAGE_UP:
			return SDL_SCANCODE_PAGEUP;
		case T4P_KEY_DELETE:
			return SDL_SCANCODE_DELETE;
		case T4P_KEY_END:
			return SDL_SCANCODE_END;
		case T4P_KEY_PAGE_DOWN:
			return SDL_SCANCODE_PAGEDOWN;

		case T4P_KEY_SEMICOLON:
			return SDL_SCANCODE_SEMICOLON;
		case T4P_KEY_SLASH:
			return SDL_SCANCODE_SLASH;
		case T4P_KEY_APOSTROPHE:
			return SDL_SCANCODE_APOSTROPHE;
		case T4P_KEY_GRAVE:
			return SDL_SCANCODE_GRAVE;

		case T4P_KEY_F1:
			return SDL_SCANCODE_F1;
		case T4P_KEY_F2:
			return SDL_SCANCODE_F2;
		case T4P_KEY_F3:
			return SDL_SCANCODE_F3;
		case T4P_KEY_F4:
			return SDL_SCANCODE_F4;
		case T4P_KEY_F5:
			return SDL_SCANCODE_F5;
		case T4P_KEY_F6:
			return SDL_SCANCODE_F6;
		case T4P_KEY_F7:
			return SDL_SCANCODE_F7;
		case T4P_KEY_F8:
			return SDL_SCANCODE_F8;
		case T4P_KEY_F9:
			return SDL_SCANCODE_F9;
		case T4P_KEY_F10:
			return SDL_SCANCODE_F10;
		case T4P_KEY_F11:
			return SDL_SCANCODE_F11;
		case T4P_KEY_F12:
			return SDL_SCANCODE_F12;

		case T4P_KEY_OEM_102: // This might have issues with different keyboard layouts.
			return SDL_SCANCODE_NONUSBACKSLASH;

		default:
			return SDL_SCANCODE_UNKNOWN;
	}
}

void UpdateGamepad() {
	if (controller) {
		if (SDL_GameControllerGetAttached(controller)) {
			return;
		} else {
			SDL_GameControllerClose(controller);
			Log(2, "Gamepad %s disconnected.", controller_name);
			controller = nullptr;
		}
	}

	if (!controller) {
		int32_t controller_count = SDL_NumJoysticks();
		for (int32_t i = 0; i < controller_count; i++) {
			controller_name = SDL_GameControllerNameForIndex(i);
			controller_type = SDL_GameControllerTypeForIndex(i);
			if (SDL_IsGameController(i)) {
				controller = SDL_GameControllerOpen(i);
				if (SDL_GameControllerGetAttached(controller)) {
					Log(2, "Gamepad %s connected.", controller_name);
				} else {
					SDL_GameControllerClose(controller);
					controller = nullptr;
				}
			}
		}
	}
};

void InputInit() {
	UpdateGamepad();
}

void InputShutdown() {
	if (controller) {
		if (SDL_GameControllerGetAttached(controller)) {
			return;
		} else {
			SDL_GameControllerClose(controller);
			controller = nullptr;
		}
	}
};

const char* KeyboardButtons[272] = {
	0,
	"Esc", "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "-", "+", "Bksp",
	"Tab", "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "<", ">", "Return",
	"Ctrl", "a", "s", "d", "f", "g", "h", "j", "k", "l", ";", "'", "`",
	"Shift", "#", "z", "x", "c", "v", "b", "n", "m", ",", ".", "/", "Shift",
	"Padx", "Alt", "Space", "Caps", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	"Nmlk", 0,
	"Pad7", "Pad8", "Pad9", "Pad-",
	"Pad4", "Pad5", "Pad6", "Pad+",
	"Pad1", "Pad2", "Pad3",
	"Pad0", "Pad.", 0, 0, "\\", 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	"Enter", "Ctrl", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	"Shift", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	"Pad/", 0, 0, "Alt", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	"Home", "Up", "PgUp", 0, "Left", 0, "Right", 0, "End", "Down", "PgDn", "Ins", "Del",
	// 219/220 = DIK_LWIN/DIK_RWIN (Cmd on macOS keyboards)
	0, 0, 0, 0, 0, 0, 0, "Cmd", "Cmd", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	"Joy 1", "Joy 2", "Joy 3", "Joy 4", "Joy 5", "Joy 6", "Joy 7", "Joy 8",
	"Joy 9", "Joy 10", "Joy 11", "Joy 12", "Joy 13", "Joy 14", "Joy 15", "Joy 16"
};

const char* GermanKeyboard[272] = {
	0,
	"Esc", "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "=", "`", "Entf",
	"Tab", "Q", "W", "E", "R", "T", "Z", "U", "I", "O", "P", "~u", "x", "Enter",
	"Strg", "A", "S", "D", "F", "G", "H", "J", "K", "L", "~o", "~a", "( ",
	"Shift", "#", "Y", "X", "C", "V", "B", "N", "M", ",", ".", "-", "Shift",
	"Num x", "Alt", "Leert.", "Caps", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	"Nmlk", 0,
	"Num7", "Num8", "Num9", "Num-",
	"Num4", "Num5", "Num6", "Num+",
	"Num1", "Num2", "Num3",
	"Num0", "Num.", 0, 0, ">", 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	"Enter", "Strg", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	"Shift", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	"Num/", 0, 0, "Alt", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	"Pos1", "Hoch", "BdAuf", 0, "Links", 0, "Rechts", 0, "Ende", "Runter", "BdAb", "Einfg", "Entf",
	// 219/220 = DIK_LWIN/DIK_RWIN (Cmd on macOS keyboards)
	0, 0, 0, 0, 0, 0, 0, "Cmd", "Cmd", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	"Joy 1", "Joy 2", "Joy 3", "Joy 4", "Joy 5", "Joy 6", "Joy 7", "Joy 8",
	"Joy 9", "Joy 10", "Joy 11", "Joy 12", "Joy 13", "Joy 14", "Joy 15", "Joy 16"
};

bool use_gamepad = true;
int16_t keyboard_layout[INPUT_LAYOUT_COUNT][INPUT_ACTION_COUNT] = {
	{
		T4P_KEY_UP, T4P_KEY_DOWN, T4P_KEY_LEFT, T4P_KEY_RIGHT, T4P_KEY_PERIOD, T4P_KEY_SLASH, T4P_KEY_RSHIFT, T4P_KEY_RALT, T4P_KEY_RCONTROL,
		T4P_KEY_SPACE, T4P_KEY_COMMA, T4P_KEY_NUMPAD0, T4P_KEY_END, T4P_KEY_ESCAPE, T4P_KEY_DELETE, T4P_KEY_PAGE_DOWN, T4P_KEY_P, T4P_KEY_RETURN,
		T4P_KEY_ESCAPE
	},

	{
		T4P_KEY_UP, T4P_KEY_DOWN, T4P_KEY_LEFT, T4P_KEY_RIGHT, T4P_KEY_PERIOD, T4P_KEY_SLASH, T4P_KEY_RSHIFT, T4P_KEY_RALT, T4P_KEY_RCONTROL,
		T4P_KEY_SPACE, T4P_KEY_COMMA, T4P_KEY_NUMPAD0, T4P_KEY_END, T4P_KEY_ESCAPE, T4P_KEY_DELETE, T4P_KEY_PAGE_DOWN, T4P_KEY_P, T4P_KEY_RETURN,
		T4P_KEY_ESCAPE
	}
};

int32_t conflict[INPUT_ACTION_COUNT];
int32_t input;
int32_t linput;
int32_t dbinput;
int32_t inputBusy;
// Raw per-frame input activity, snapshotted before any gameplay-purpose
// reinterpretation (gun/torch look-vs-target-lock debounce, flare debounce,
// cutscene/Busy stripping, ...). Systems that only care "did the player do
// anything this frame" (e.g. the NG standby/idle-flyby timer) should read
// this instead of `input`, since those debounce passes can legitimately
// zero out `input` for several frames while a button is held.
int32_t raw_input_this_frame;
int32_t keys_held_this_frame;
int32_t ammo_change_until = 0;
char ammo_change_buf[128];

// T4P_DEBUG_KEYPAD_TYPE's injection point: one key the debug auto-typer
// pretends is held this frame. Deliberately checked AFTER the stolen-keyboard
// gate below, so the headless keypad test exercises the exact accessor path a
// real key takes - a gate bug (the pad going deaf to its own snapshot,
// 2026-08-08) then fails the test instead of being masked.
int32_t t4p_debug_fake_key = -1;
// T4P_DEBUG_INPUT "ESCAPE" ranges assert the raw Escape key through
// IsKeyPressed() as well as IN_DESELECT - the freezing wait-Escape prompt
// (flipeffects 148/149) reads the raw key, TRNG-style, and would otherwise be
// unreachable from injected input.
static bool t4p_debug_raw_escape_down = false;
// T4P_DEBUG_INPUT "DIK_<hex>" tokens (log 945): a raw key held through
// IsKeyPressed() only, by its DirectInput code - what a TRNG plugin reads as a
// scan code (ClassicInventory's debug view: DIK_4D is the numpad 6).
static bool t4p_debug_raw_keys_down[256];

// Typed text - see input.h.
static std::mutex typed_keys_mutex;
static std::deque<TypedKey> typed_keys;

static void PushTypedKey(int32_t scancode, int32_t keycode, bool shift, bool caps_lock) {
	std::lock_guard<std::mutex> lock(typed_keys_mutex);
	if (typed_keys.size() < 64)
		typed_keys.push_back({ scancode, keycode, shift, caps_lock });
}

void InputNoteKeyDown(int32_t scancode, int32_t keycode, uint16_t modifiers) {
	if (NGInputBoxOwnsKeyboard())
		PushTypedKey(scancode, keycode, (modifiers & KMOD_SHIFT) != 0, (modifiers & KMOD_CAPS) != 0);
}

bool InputTakeTypedKey(TypedKey *out) {
	std::lock_guard<std::mutex> lock(typed_keys_mutex);
	if (typed_keys.empty())
		return false;
	*out = typed_keys.front();
	typed_keys.pop_front();
	return true;
}

void InputClearTypedKeys() {
	std::lock_guard<std::mutex> lock(typed_keys_mutex);
	typed_keys.clear();
}

bool InputRawKeyDown(int32_t t4p_key) {
	if (t4p_key >= 0 && t4p_key < 256 && t4p_debug_raw_keys_down[t4p_key])
		return true;
	const int32_t scancode = convert_tomb_keycode_to_sdl_scancode(t4p_key);
	return keymap && scancode != SDL_SCANCODE_UNKNOWN && scancode < keymap_count && keymap[scancode];
}

// Caps Lock is left out: it is a state, not a key somebody holds.
bool InputAnyRawKeyDown() {
	for (int32_t key = 1; key < 256; key++) {
		if (key != T4P_KEY_CAPS_LOCK && InputRawKeyDown(key))
			return true;
	}
	return false;
}

// The DIK_ keys of T4P_DEBUG_INPUT as key-down events, for a box: the layout is this Mac's, or
// the American one with T4P_DEBUG_KEY_LAYOUT=us. T4P_DEBUG_KEY_EVENTS=1 sends them through
// SDL's event queue and the window's event loop, the way a real key comes in.
static void NoteDebugKeysDown(const bool *before) {
	if (!NGInputBoxOwnsKeyboard())
		return;
	static const bool american = T4P_GETENV("T4P_DEBUG_KEY_LAYOUT") && !strcmp(T4P_GETENV("T4P_DEBUG_KEY_LAYOUT"), "us");
	for (int32_t key = 1; key < 256; key++) {
		if (!t4p_debug_raw_keys_down[key] || before[key])
			continue;
		const int32_t scancode = convert_tomb_keycode_to_sdl_scancode(key);
		int32_t keycode = SDL_GetKeyFromScancode((SDL_Scancode)scancode);
		if (american && scancode >= SDL_SCANCODE_A && scancode <= SDL_SCANCODE_Z)
			keycode = 'a' + (scancode - SDL_SCANCODE_A);
		const bool shift = t4p_debug_raw_keys_down[T4P_KEY_LSHIFT] || t4p_debug_raw_keys_down[T4P_KEY_RSHIFT];
		const bool caps_lock = t4p_debug_raw_keys_down[T4P_KEY_CAPS_LOCK];
		if (T4P_GETENV("T4P_DEBUG_KEY_EVENTS")) {
			SDL_Event event = {};
			event.type = SDL_KEYDOWN;
			event.key.state = SDL_PRESSED;
			event.key.keysym.scancode = (SDL_Scancode)scancode;
			event.key.keysym.sym = keycode;
			event.key.keysym.mod = (uint16_t)((shift ? KMOD_LSHIFT : 0) | (caps_lock ? KMOD_CAPS : 0));
			SDL_PushEvent(&event);
			continue;
		}
		PushTypedKey(scancode, keycode, shift, caps_lock);
	}
}

bool IsGamepadActionPressed(InputAction current_action);

bool InputEscapeDown() {
	return t4p_debug_raw_escape_down || InputRawKeyDown(T4P_KEY_ESCAPE) ||
	       (use_gamepad && IsGamepadActionPressed(INPUT_ACTION_UNSELECT));
}

bool IsKeyPressed(int32_t t4p_key) {
	// A demo plays (trng_demo.cpp, log 1236): TRNG empties the key array and fills in the number
	// keys of the recording.
	if (NGDemoOwnsKeyboard())
		return NGDemoKeyDown(t4p_key) && !ng_keypad_keyboard_stolen && !NGKeyBlankedByTRNG(t4p_key);
	if (t4p_key == T4P_KEY_ESCAPE && NGDemoSwallowsEscape())
		return false;
	// TRNG keypad: a stolen keyboard reads as dead (see trng_keypad.h).
	if (ng_keypad_keyboard_stolen)
		return false;
	if (t4p_key == t4p_debug_fake_key)
		return true;
	if (t4p_key == T4P_KEY_ESCAPE && t4p_debug_raw_escape_down)
		return true;
	// A key byte TRNG's input filter zeroed in the exe's key array (log 887).
	if (NGKeyBlankedByTRNG(t4p_key))
		return false;
	if (t4p_key >= 0 && t4p_key < 256 && t4p_debug_raw_keys_down[t4p_key])
		return true;
	int32_t sdl_scancode = convert_tomb_keycode_to_sdl_scancode(t4p_key);
	if (sdl_scancode < keymap_count) {
		return keymap[sdl_scancode];
	}
	return false;
}

// The key of the gun that is selected already: draw it. The exe does so wherever Lara
// is - in deep water, or a big gun while she crouches - an error, for its own LaraGun
// allows neither and puts the gun away again. Here by LaraGun's rules (log 1041).
static void WeaponKeyDraw(int32_t weapon) {
	const int16_t state = lara_item->current_anim_state;
	const bool big = weapon == WEAPON_SHOTGUN || weapon == WEAPON_CROSSBOW || weapon == WEAPON_GRENADE;

	if (big && (state == AS_DUCK || state == AS_DUCKROTL || state == AS_DUCKROTR))
		return;

	if (lara.vehicle != NO_ITEM || lara.water_status != LW_ABOVE_WATER && !(weapon == WEAPON_CROSSBOW && NGHarpoonEnabled()) &&
	        (lara.water_status != LW_WADE || lara.water_surface_dist <= -weapons[weapon].gun_height))
		return;

	lara.gun_status = LG_DRAW_GUNS;
}

// The weapon keys 1-6. The exe (0x475DC6) asks one thing before them: not the young
// Lara. Where she is and what she does is LaraGun's business - it selects the gun
// without drawing it in deep water, draws a harpoon gun there, refuses the big guns
// while she crouches. Upstream let no key through in water, crouching or crawling (log
// 1041). Kept of its checks: none of them while a fly-by holds Lara - the exe draws the
// gun in the middle of it, and a hand-patched game takes that out
// (weapon_hotkeys_need_control).
//
// The key of the gun in her hands, pressed again, changes its ammunition - an extra of
// upstream's, kept as a deliberate deviation (log 1042; T4PSelectNextAmmo, and the
// option "ammotype hotkeys"). It takes a NEW press: upstream's looked at the key only,
// so the press that drew the gun went on to change the ammunition when it lasted a
// little longer than the drawing, and again every second.
static void DoWeaponHotkey() {
	static const int32_t weapon_of_key[6] = { WEAPON_PISTOLS, WEAPON_SHOTGUN, WEAPON_UZI, WEAPON_REVOLVER, WEAPON_GRENADE, WEAPON_CROSSBOW };
	static const int32_t keys[6] = { T4P_KEY_1, T4P_KEY_2, T4P_KEY_3, T4P_KEY_4, T4P_KEY_5, T4P_KEY_6 };
	static int32_t held = -1;   // the weapon key down in the last frame

	int32_t key = -1;
	for (int32_t i = 0; i < 6 && key < 0; i++)
		if (IsKeyPressed(keys[i])) key = i;

	const bool fresh = key != held;
	held = key;

	if (key < 0 || !lara_item || (gfLevelFlags & GF_YOUNGLARA) || bDisableLaraControl)
		return;

	const int32_t weapon = weapon_of_key[key];
	int32_t carried = 0;

	switch (weapon) {
		case WEAPON_PISTOLS: carried = lara.pistols_type_carried; break;
		case WEAPON_SHOTGUN: carried = lara.shotgun_type_carried; break;
		case WEAPON_UZI: carried = lara.uzis_type_carried; break;
		case WEAPON_REVOLVER: carried = lara.sixshooter_type_carried; break;
		case WEAPON_GRENADE: carried = lara.grenade_type_carried; break;
		case WEAPON_CROSSBOW: carried = lara.crossbow_type_carried; break;
	}

	if (!(carried & W_PRESENT))
		return;

	lara.request_gun_type = weapon;

	if (lara.gun_type != weapon)
		return;

	if (lara.gun_status == LG_NO_ARMS)
		WeaponKeyDraw(weapon);
	else if (lara.gun_status == LG_READY && fresh && tomb4.ammotype_hotkeys) {
		if (const char* name = T4PSelectNextAmmo(weapon)) {
			snprintf(ammo_change_buf, sizeof(ammo_change_buf), "%s", name);
			ammo_change_until = GlobalCounter + 45;
		}
	}
}

#define DEFAULT_AXIS_BUTTON_DEAD_ZONE (0x7fff / 2)

enum GamepadBindingType {
	TYPE_NONE,
	TYPE_BUTTON,
	TYPE_AXIS_BUTTON_POSITIVE,
	TYPE_AXIS_BUTTON_NEGATIVE
};

struct GamepadButtonBinding {
	GamepadBindingType binding_type;
	int32_t value;
};

#define MAX_GAMEPAD_BINDINGS_PER_GROUP 2

struct GamepadButtonGroup {
	GamepadButtonBinding bindings[MAX_GAMEPAD_BINDINGS_PER_GROUP];
};

GamepadButtonGroup default_controller_binding[INPUT_ACTION_COUNT] = {
	{TYPE_BUTTON, SDL_CONTROLLER_BUTTON_DPAD_UP, TYPE_AXIS_BUTTON_NEGATIVE, SDL_CONTROLLER_AXIS_LEFTY}, // FORWARD
	{TYPE_BUTTON, SDL_CONTROLLER_BUTTON_DPAD_DOWN, TYPE_AXIS_BUTTON_POSITIVE, SDL_CONTROLLER_AXIS_LEFTY}, // BACKWARDS
	{TYPE_BUTTON, SDL_CONTROLLER_BUTTON_DPAD_LEFT, TYPE_AXIS_BUTTON_NEGATIVE, SDL_CONTROLLER_AXIS_LEFTX}, // LEFT
	{TYPE_BUTTON, SDL_CONTROLLER_BUTTON_DPAD_RIGHT, TYPE_AXIS_BUTTON_POSITIVE, SDL_CONTROLLER_AXIS_LEFTX}, // RIGHT
	{TYPE_AXIS_BUTTON_POSITIVE, SDL_CONTROLLER_AXIS_TRIGGERLEFT, TYPE_NONE, 0}, // DUCK
	{TYPE_AXIS_BUTTON_POSITIVE, SDL_CONTROLLER_AXIS_TRIGGERRIGHT, TYPE_NONE, 0}, // SPRINT
	{TYPE_BUTTON, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, TYPE_NONE, 0}, // WALK
	{TYPE_BUTTON, SDL_CONTROLLER_BUTTON_X, TYPE_NONE, 0}, // JUMP
	{TYPE_BUTTON, SDL_CONTROLLER_BUTTON_A, TYPE_NONE, 0}, // INTERACT
	{TYPE_BUTTON, SDL_CONTROLLER_BUTTON_Y, TYPE_NONE, 0}, // DRAW
	{TYPE_BUTTON, SDL_CONTROLLER_BUTTON_RIGHTSTICK, TYPE_NONE, 0}, // FLARE
	{TYPE_BUTTON, SDL_CONTROLLER_BUTTON_LEFTSHOULDER, TYPE_NONE, 0}, // LOOK
	{TYPE_BUTTON, SDL_CONTROLLER_BUTTON_B, TYPE_NONE, 0}, // ROLL
	{TYPE_BUTTON, SDL_CONTROLLER_BUTTON_START, TYPE_NONE, 0}, // OPTION,
	{TYPE_BUTTON, SDL_CONTROLLER_BUTTON_INVALID, TYPE_NONE, 0}, // SIDESTEP_LEFT,
	{TYPE_BUTTON, SDL_CONTROLLER_BUTTON_INVALID, TYPE_NONE, 0}, // SIDESTEP_RIGHT,
	{TYPE_BUTTON, SDL_CONTROLLER_BUTTON_BACK, TYPE_NONE, 0}, // PAUSE,
	{TYPE_BUTTON, SDL_CONTROLLER_BUTTON_A, TYPE_NONE, 0}, // SELECT,
	{TYPE_BUTTON, SDL_CONTROLLER_BUTTON_START, TYPE_NONE, 0}, // UNSELECT,
};

bool IsGamepadButtonPressed(SDL_GameControllerButton button) {
	if (button >= SDL_CONTROLLER_BUTTON_MAX || button <= SDL_CONTROLLER_BUTTON_INVALID) {
		return false;
	}

	return SDL_GameControllerGetButton(controller, button);
}

bool IsGamepadActionPressed(InputAction current_action) {
	if (current_action >= INPUT_ACTION_COUNT || current_action < 0) {
		return false;
	}

	GamepadButtonGroup* binding_group = &default_controller_binding[current_action];

	for (int32_t i = 0; i < MAX_GAMEPAD_BINDINGS_PER_GROUP; i++) {
		GamepadButtonBinding* binding = &binding_group->bindings[i];

		if (binding->binding_type == TYPE_BUTTON) {
			if (IsGamepadButtonPressed((SDL_GameControllerButton)binding->value)) {
				return true;
			}
		} else if (binding->binding_type == TYPE_AXIS_BUTTON_POSITIVE || binding->binding_type == TYPE_AXIS_BUTTON_NEGATIVE) {
			Sint16 axis = SDL_GameControllerGetAxis(controller, (SDL_GameControllerAxis)binding->value);

			if (binding->binding_type == TYPE_AXIS_BUTTON_POSITIVE) {
				if (axis >= DEFAULT_AXIS_BUTTON_DEAD_ZONE) {
					return true;
				}
			} else {
				if (axis <= -DEFAULT_AXIS_BUTTON_DEAD_ZONE) {
					return true;
				}
			}
		}
	}

	return false;
}

bool IsActionPressed(InputAction current_action) {
	int16_t key;

	if (current_action >= INPUT_ACTION_COUNT || current_action < 0) {
		return false;
	}

	// TRNG keypad: a stolen keyboard (and pad) reads as dead (trng_keypad.h).
	if (ng_keypad_keyboard_stolen || NGDemoOwnsKeyboard())
		return false;

	if (use_gamepad) {
		if (IsGamepadActionPressed(current_action))
			return true;
	}

	if (!keymap)
		return false;

	key = convert_tomb_keycode_to_sdl_scancode(keyboard_layout[1][current_action]);

	if (key < keymap_count) {
		if (keymap[key])
			return true;

		switch (key) {
			case SDL_SCANCODE_RCTRL:
				return keymap[SDL_SCANCODE_LCTRL];

			case SDL_SCANCODE_LCTRL:
				return keymap[SDL_SCANCODE_RCTRL];

			case SDL_SCANCODE_RSHIFT:
				return keymap[SDL_SCANCODE_LSHIFT];

			case SDL_SCANCODE_LSHIFT:
				return keymap[SDL_SCANCODE_RSHIFT];

			case SDL_SCANCODE_RALT:
				return keymap[SDL_SCANCODE_LALT];

			case SDL_SCANCODE_LALT:
				return keymap[SDL_SCANCODE_RALT];
		}
	}

	if (conflict[current_action])
		return false;

	// The layout stores tomb (DIK) keycodes, so the default-layout fallback
	// must convert to an SDL scancode just like the user-layout path above.
	// Indexing keymap with the raw DIK code aliases unrelated keys (e.g.
	// DIK_NUMPAD0 == 82 == SDL_SCANCODE_UP, making Up trigger Look).
	key = convert_tomb_keycode_to_sdl_scancode(keyboard_layout[0][current_action]);

	if (key >= keymap_count)
		return false;

	if (keymap[key])
		return true;

	switch (key) {
		case SDL_SCANCODE_RCTRL:
			return keymap[SDL_SCANCODE_LCTRL];

		case SDL_SCANCODE_LCTRL:
			return keymap[SDL_SCANCODE_RCTRL];

		case SDL_SCANCODE_RSHIFT:
			return keymap[SDL_SCANCODE_LSHIFT];

		case SDL_SCANCODE_LSHIFT:
			return keymap[SDL_SCANCODE_RSHIFT];

		case SDL_SCANCODE_RALT:
			return keymap[SDL_SCANCODE_LALT];

		case SDL_SCANCODE_LALT:
			return keymap[SDL_SCANCODE_RALT];
	}

	return false;
}

int32_t S_UpdateInput() {
	static int32_t LookCnt;
	static int32_t med_hotkey_timer;
	int16_t state;
	static bool flare_no_db = 0;
	bool debounce;

	debounce = SetDebounce;

	keymap = SDLReadKeyboard(keymap);
	if (!keymap) {
		return 0;
	}

	// TRNG keypad: while it is shown the keyboard belongs to it. Snapshot
	// what the keypad needs, then IsKeyPressed()/IsActionPressed() report a
	// dead keyboard to everything below - including the digit-key weapon
	// hotkeys, which the real engine suppresses by blanking its key array
	// (Tomb_NextGeneration.dll 0x10081111). See trng_keypad.h.
	// A demo's frame first: everything below then reads the recording's keys (log 1236).
	int32_t demo_word = 0;
	const bool demo_input = ng_script_is_trng && NGDemoReadInput(&demo_word);

	NGKeypadStealKeyboard();
	// TRNG's InputBox reads the keyboard in a loop of its own (log 1212): the same dead keyboard.
	if (NGInputBoxOwnsKeyboard())
		ng_keypad_keyboard_stolen = true;

	linput = 0;


	if (IsActionPressed(INPUT_ACTION_FORWARD))
		linput |= IN_FORWARD;

	if (IsActionPressed(INPUT_ACTION_BACK))
		linput |= IN_BACK;

	if (IsActionPressed(INPUT_ACTION_LEFT))
		linput |= IN_LEFT;

	if (IsActionPressed(INPUT_ACTION_RIGHT))
		linput |= IN_RIGHT;

	if (IsActionPressed(INPUT_ACTION_DUCK))
		linput |= IN_DUCK;

	if (IsActionPressed(INPUT_ACTION_SPRINT))
		linput |= IN_SPRINT;

	if (IsActionPressed(INPUT_ACTION_WALK))
		linput |= IN_WALK;

	if (IsActionPressed(INPUT_ACTION_JUMP))
		linput |= IN_JUMP;

	if (IsActionPressed(INPUT_ACTION_INTERACT))
		linput |= IN_SELECT | IN_ACTION;

	if (IsActionPressed(INPUT_ACTION_DRAW))
		linput |= IN_DRAW;

	if (IsActionPressed(INPUT_ACTION_FLARE))
		linput |= IN_FLARE;

	if (IsActionPressed(INPUT_ACTION_LOOK))
		linput |= IN_LOOK;

	if (IsActionPressed(INPUT_ACTION_ROLL))
		linput |= IN_ROLL;

	if (IsActionPressed(INPUT_ACTION_OPTION))
		linput |= IN_OPTION;

	if (IsActionPressed(INPUT_ACTION_SIDESTEP_LEFT))
		linput |= IN_WALK | IN_LEFT;

	if (IsActionPressed(INPUT_ACTION_SIDESTEP_RIGHT))
		linput |= IN_WALK | IN_RIGHT;

	if (IsActionPressed(INPUT_ACTION_PAUSE))
		linput |= IN_PAUSE;

	if (IsActionPressed(INPUT_ACTION_SELECT))
		linput |= IN_SELECT;

	if (IsActionPressed(INPUT_ACTION_UNSELECT))
		linput |= IN_DESELECT;

	// TEMP DEBUG (headless repro): inject scripted input, since macOS permissions
	// block real key injection. T4P_DEBUG_INPUT="30-90:UP+ACTION;91-200:UP"
	// (frame ranges counted while in-level only). Placed here, right after the
	// keys are read, so injected input flows through everything a real
	// keypress does - TRNG's input filter, its disabled input, the debounce,
	// the gun/torch look debounce, walk/roll compositing (until log 887 it was
	// ORed in after TRNG's disable / simulate step, so an injected key escaped
	// what a real one does not).
	if (const char* dbg_input = T4P_GETENV("T4P_DEBUG_INPUT")) {
		static struct { int32_t start, end; int32_t mask; bool raw_escape; uint8_t raw_keys[6]; int32_t raw_key_count; } dbg_ranges[16];
		static int32_t dbg_range_count = -1;
		static int32_t dbg_frame = 0;

		if (dbg_range_count < 0) {
			dbg_range_count = 0;
			char spec[512];
			strncpy(spec, dbg_input, sizeof(spec) - 1);
			spec[sizeof(spec) - 1] = 0;
			for (char* range = strtok(spec, ";"); range && dbg_range_count < 16; range = strtok(NULL, ";")) {
				int32_t start = 0, end = 0;
				char keys[128] = "";
				if (sscanf(range, "%d-%d:%127s", &start, &end, keys) == 3) {
					int32_t mask = 0;
					// DIK_<hex>: raw keys (log 945), read first and blanked so their
					// letters cannot match a token below.
					dbg_ranges[dbg_range_count].raw_key_count = 0;
					for (char* d = strstr(keys, "DIK_"); d; d = strstr(keys, "DIK_")) {
						char* hex_end = nullptr;
						const long code = strtol(d + 4, &hex_end, 16);
						if (code > 0 && code < 256 && dbg_ranges[dbg_range_count].raw_key_count < 6)
							dbg_ranges[dbg_range_count].raw_keys[dbg_ranges[dbg_range_count].raw_key_count++] = (uint8_t)code;
						for (char* p = d; p < (hex_end ? hex_end : d + 4); p++) *p = '.';
					}
					if (strstr(keys, "UP")) mask |= IN_FORWARD;
					if (strstr(keys, "DOWN")) mask |= IN_BACK;
					if (strstr(keys, "LEFT")) mask |= IN_LEFT;
					if (strstr(keys, "RIGHT")) mask |= IN_RIGHT;
					if (strstr(keys, "JUMP")) mask |= IN_JUMP;
					if (strstr(keys, "DRAW")) mask |= IN_DRAW;
					if (strstr(keys, "FLARE")) mask |= IN_FLARE;
					if (strstr(keys, "ACTION")) mask |= IN_ACTION;
					if (strstr(keys, "WALK")) mask |= IN_WALK;
					// Sidesteps. Needed by the kayak, whose dismount is
					// WALK + LSTEP/RSTEP (log 599); "LSTEP" contains neither
					// "LEFT" nor "RIGHT", so the pairs do not alias.
					if (strstr(keys, "LSTEP")) mask |= IN_LSTEP;
					if (strstr(keys, "RSTEP")) mask |= IN_RSTEP;
					if (strstr(keys, "LOOK")) mask |= IN_LOOK;
					if (strstr(keys, "LOADPANEL")) mask |= IN_LOAD;   // F6: opens the load list (log 590)
					if (strstr(keys, "ROLL")) mask |= IN_ROLL;
					if (strstr(keys, "DUCK")) mask |= IN_DUCK;
					if (strstr(keys, "SPRINT")) mask |= IN_SPRINT;
					if (strstr(keys, "OPTION")) mask |= IN_OPTION;   // ESC / inventory
					// PAUSE opens the pause menu, whose third entry is the
					// statistics screen - the only headless way to look at it.
					if (strstr(keys, "PAUSE")) mask |= IN_PAUSE;
					bool raw_escape = false;
					// RAWESC: the raw Escape key ONLY, no IN_DESELECT - this is
					// exactly what a live keypress looks like while flipeffect
					// 51 has the command word disabled, so it is the spec to
					// use when verifying the freezing prompt's raw-key path.
					if (strstr(keys, "RAWESC"))
						raw_escape = true;
					if (strstr(keys, "ESCAPE")) {
						mask |= IN_DESELECT; // the real Escape key, which flipeffects 148/149 wait for
						// The freezing wait-Escape prompt (148/149) reads the
						// RAW key via IsKeyPressed(), the way TRNG polls
						// GetAsyncKeyState - assert that layer too, so an
						// injected ESCAPE exercises the same path a live
						// keypress does even while flip 51 has the command
						// word disabled.
						raw_escape = true;
					}
					// Menu-only keys. The pause/statistics/options loops call
					// S_UpdateInput() themselves, so injected ranges keep
					// advancing inside those nested modal loops and can drive
					// them. dbinput is a rising edge, so a range spanning many
					// frames still acts exactly once.
					// Matched DESELECT-first and then blanked, because "SELECT"
					// is a substring of "DESELECT" and a plain strstr pair
					// would set both bits for a DESELECT-only spec.
					for (char* d = strstr(keys, "DESELECT"); d; d = strstr(keys, "DESELECT")) {
						mask |= IN_DESELECT;                          // menu back/close
						memset(d, '.', sizeof("DESELECT") - 1);
					}
					if (strstr(keys, "SELECT")) mask |= IN_SELECT;   // menu confirm
					// The quick-load / quick-save keys, i.e. the only headless
					// way to open the load/save screen - which is what a level's
					// TRNG SavegamePanel= replaces. LOADPANEL is the safe one:
					// it only opens the list. SAVEPANEL opens the SAVE list, and
					// confirming a row there WRITES A SLOT, so never combine it
					// with SELECT unless that is the point of the run.
					if (strstr(keys, "LOADPANEL")) mask |= IN_LOAD;
					if (strstr(keys, "SAVEPANEL")) mask |= IN_SAVE;
					dbg_ranges[dbg_range_count].start = start;
					dbg_ranges[dbg_range_count].end = end;
					dbg_ranges[dbg_range_count].mask = mask;
					dbg_ranges[dbg_range_count].raw_escape = raw_escape;
					dbg_range_count++;
				}
			}
			fprintf(stderr, "T4P_DEBUG_INPUT: %d ranges parsed\n", dbg_range_count);
		}

		if (gfGameMode == GF_GAME_MODE_LEVEL) {
			dbg_frame++;
			t4p_debug_raw_escape_down = false;
			bool raw_keys_before[256];
			memcpy(raw_keys_before, t4p_debug_raw_keys_down, sizeof(raw_keys_before));
			memset(t4p_debug_raw_keys_down, 0, sizeof(t4p_debug_raw_keys_down));
			for (int32_t i = 0; i < dbg_range_count; i++) {
				if (dbg_frame >= dbg_ranges[i].start && dbg_frame <= dbg_ranges[i].end) {
					linput |= dbg_ranges[i].mask;
					if (dbg_ranges[i].raw_escape)
						t4p_debug_raw_escape_down = true;
					for (int32_t k = 0; k < dbg_ranges[i].raw_key_count; k++)
						t4p_debug_raw_keys_down[dbg_ranges[i].raw_keys[k]] = true;
				}
			}
			NoteDebugKeysDown(raw_keys_before);
		}
	}

	keys_held_this_frame = linput;
	// While a diary or a held message is read the game takes no key: neither the medipack and weapon keys
	// nor a key a flipeffect simulates, which waits for the next cycle (TRNG's loops there do not come here).
	const bool reading = NGCycleWaits();
	const bool game_cycle = ng_key_global_triggers_armed;   // the game's own read; NGProcessKeyGlobalTriggers below takes it

	if (demo_input)
		linput = demo_word;
	else if (NGDemoSwallowsEscape())
		linput &= ~(IN_OPTION | IN_DESELECT);
	NGDemoDebugRecord(linput);

	// TRNG's input filter (exe 0x475D27 "PatchLeggiInput1" -> DLL 0x10080879):
	// the keys have been read, the debounce below has not run yet. Its blocks
	// before the disable / simulate block: the keys that are dead in the
	// present view (log 1214), flipeffect 330's ACTION drop, the harpoon's
	// no-swim JUMP drop (log 887), the "dummy false" forward block (log 950).
	// At its head stand the GlobalTriggers about the player's keys (log 1037).
	if (ng_script_is_trng) {
		linput = NGProcessKeyGlobalTriggers(linput);
		linput = NGFilterReadInput(linput);
	}

	linput = NGValidateAgainstBlockedInput(linput);
	int32_t draw_before_sim = linput;
	if (!reading)
		linput = NGApplySimulatedInput(linput);

	// T4P_DEBUG_DRAW_SOURCE=1 - when IN_DRAW ends up set, say WHERE it came from:
	// a real/keypad key, TRNG persistent simulated input (ng_input_to_simulate),
	// or a single-frame simulated press (ng_single_input_to_simulate). Any input
	// asserted every frame drives Lara's weapon draw/holster state machine in a
	// loop (it toggles on held IN_DRAW), so "who is holding this input?" is the
	// question this answers. Paired with the SIMINPUT trace in trng_extra_state
	// it names the flipeffect that requested a simulated key. (It was a stuck
	// ng_input_to_simulate that made ABC's bartender scene loop.)
	if (T4P_GETENV("T4P_DEBUG_DRAW_SOURCE") && (linput & IN_DRAW)) {
		fprintf(stderr, "DRAWSRC: gc=%u real_key=%d before_sim=%d sim_persist=%d sim_single=%d kbd_stolen=%d\n",
		        (uint32_t)GlobalCounter,
		        IsActionPressed(INPUT_ACTION_DRAW) ? 1 : 0,
		        (draw_before_sim & IN_DRAW) ? 1 : 0,
		        (ng_input_to_simulate & IN_DRAW) ? 1 : 0,
		        (ng_single_input_to_simulate & IN_DRAW) ? 1 : 0,
		        ng_keypad_keyboard_stolen ? 1 : 0);
		fflush(stderr);
	}

	// TRNG keypad, stage 2: blank the composed word (T4P_DEBUG_INPUT bits
	// injected above go to the keypad, never to the game).
	linput = NGKeypadFilterCookedInput(linput);

	raw_input_this_frame = linput;

	if (linput & IN_FLARE) {
		linput &= ~IN_FLARE;

		if (!flare_no_db) {
			state = lara_item->current_anim_state;

			if (state == AS_ALL4S || state == AS_CRAWL || state == AS_ALL4TURNL ||
			        state == AS_ALL4TURNR || state == AS_CRAWLBACK || state == AS_CRAWL2HANG) {
				SoundEffect(SFX_LARA_NO, 0, SFX_ALWAYS);
				flare_no_db = 1;
			} else {
				linput |= IN_FLARE;
				flare_no_db = 0;
			}
		}
	} else {
		flare_no_db = 0;
	}

	if (lara.gun_status == LG_READY) {
		savegame.AutoTarget = (uint8_t)App.AutoTarget;

		if (linput & IN_LOOK) {
			if (LookCnt >= 6)
				LookCnt = 100;
			else {
				linput &= ~IN_LOOK;
				LookCnt++;
			}
		} else {
			if (LookCnt && LookCnt != 100)
				linput |= IN_TARGET;

			LookCnt = 0;
		}
	}

	// An exe-carried patch (Quest of Gold, log 702) skips weapon keys 1-6
	// while Lara is not under player control (the exe's `FadeScreen` global is
	// bDisableLaraControl); the medipack keys below still work.
	if (!reading && NGValidateInputWeaponHotkeys() && !(NGFlepExePatches()->weapon_hotkeys_need_control && bDisableLaraControl))
		DoWeaponHotkey();

	// The medipack keys do nothing while a fly-by holds Lara's hit points: the
	// original spends the pack and undoes the healing (log 1020).
	const bool medipack_live = !reading && NGValidateInputMedipackHotkeys();
	// With ClassicInventory's ring the plugin takes both keys from the exe's table and
	// uses the medipacks itself, once a game cycle: not in the pause menu (log 1259).
	const bool ring_keys = NGCinvActive() && !T4P_GETENV("T4P_DEBUG_CINV_OFF");
	if (ring_keys && game_cycle)
		NGCinvMedipackKeys(medipack_live && IsKeyPressed(T4P_KEY_9), medipack_live && IsKeyPressed(T4P_KEY_0));
	const bool medipack_keys = medipack_live && !ring_keys;
	if (medipack_keys && IsKeyPressed(T4P_KEY_0)) {
		if (!med_hotkey_timer && !SpotCamHoldsLaraHealth()) {
			if (lara_item->hit_points > 0 && lara_item->hit_points < 1000 || lara.poisoned) {
				if (lara.num_small_medipack) {
					if (lara.num_small_medipack != -1)
						lara.num_small_medipack--;

					lara.dpoisoned = 0;
					lara_item->hit_points += NGFlepExePatches()->medi_small_hotkey_heal;   // 500; FLEP "Change healing system" (log 741)
					// The exe (0x475F3B) plays the sound and counts the pack only
					// when the heal overshoots 1000 - a small medipack at 500 hit
					// points or less is silent and uncounted. FLEP's "Fix Medipack
					// Hotkeys bug" makes both unconditional (log 739; the large
					// medipack always overshoots, so it is unaffected).
					if (NGFlepExePatches()->medipack_hotkey_always || lara_item->hit_points > 1000) {
						SoundEffect(SFX_MENU_MEDI, 0, SFX_ALWAYS);
						savegame.Game.HealthUsed++;
					}
					NGSetUsedSmallMedipack();

					if (lara_item->hit_points > 1000)
						lara_item->hit_points = 1000;

					SpotCamKeepMedipack();

					if (InventoryActive && !lara.num_small_medipack) {
						construct_object_list();

						if (lara.num_large_medipack)
							setup_objectlist_startposition(INV_BIGMEDI_ITEM);
						else
							setup_objectlist_startposition(INV_MEMCARD_LOAD_ITEM);
					}

					med_hotkey_timer = 15;
				}
			}
		}
	}

	if (medipack_keys && IsKeyPressed(T4P_KEY_9)) {
		if (!med_hotkey_timer && !SpotCamHoldsLaraHealth()) {
			if (lara_item->hit_points > 0 && lara_item->hit_points < 1000 || lara.poisoned) {
				if (lara.num_large_medipack) {
					if (lara.num_large_medipack != -1)
						lara.num_large_medipack--;

					lara.dpoisoned = 0;
					// The exe adds 1000 (0x475FCC) and joins the small medipack's tail at
					// 0x475F3B: sound and count when the result overshoots 1000, then the
					// clamp - always so with 1000. FLEP's "Change healing system" puts its
					// own amount here (log 741).
					lara_item->hit_points += NGFlepExePatches()->medi_large_hotkey_heal;
					if (NGFlepExePatches()->medipack_hotkey_always || lara_item->hit_points > 1000) {
						SoundEffect(SFX_MENU_MEDI, 0, SFX_ALWAYS);
						savegame.Game.HealthUsed++;
					}
					if (lara_item->hit_points > 1000)
						lara_item->hit_points = 1000;
					SpotCamKeepMedipack();
					NGSetUsedLargeMedipack();

					med_hotkey_timer = 15;

					if (InventoryActive && !lara.num_large_medipack) {
						construct_object_list();

						if (lara.num_small_medipack)
							setup_objectlist_startposition(INV_SMALLMEDI_ITEM);
						else
							setup_objectlist_startposition(INV_MEMCARD_LOAD_ITEM);
					}
				}
			}
		}
	} else if (med_hotkey_timer)
		med_hotkey_timer--;

	if (linput & IN_WALK && !(linput & (IN_FORWARD | IN_BACK))) {
		if (linput & IN_LEFT)
			linput = (linput & ~IN_LEFT) | IN_LSTEP;
		else if (linput & IN_RIGHT)
			linput = (linput & ~IN_RIGHT) | IN_RSTEP;
	}

	if (linput & IN_FORWARD && linput & IN_BACK)
		linput |= IN_ROLL;

	if (linput & IN_ROLL && BinocularRange)
		linput &= ~IN_ROLL;

	if ((linput & (IN_RIGHT | IN_LEFT)) == (IN_RIGHT | IN_LEFT))
		linput -= IN_RIGHT | IN_LEFT;

	if (debounce)
		dbinput = inputBusy;

	// The player's screenshot key (log 1286): F12, one picture per press, wherever the game reads its keys.
	{
		extern void BGFXRequestPlayerScreenshot();   // bgfx.cpp; bgfx.h brings all of bgfx with it
		static bool f12_was_down = false;
		const bool f12 = IsKeyPressed(T4P_KEY_F12);
		if (f12 && !f12_was_down)
			BGFXRequestPlayerScreenshot();
		f12_was_down = f12;
	}

	// F4: the player asks Claude (log 1297) - on the game's own read, not on that of a menu.
	T4PAskNoteKey(IsKeyPressed(T4P_KEY_F4), game_cycle);

	if (gfGameMode == GF_GAME_MODE_LEVEL && Gameflow->LoadSaveEnabled) {
		// Plugin_AODfanChocolateFanTR1's save crystals press the key and bar it, on the game's own read (log 1265).
		const bool f5 = game_cycle ? NGTR1CrystalsSaveKey(IsKeyPressed(T4P_KEY_F5)) : IsKeyPressed(T4P_KEY_F5);
		if (f5) {
			if (NGValidateInputSavegame()) {
				linput |= IN_SAVE;
			}
		}

		if (NGIsSimulatingInputSavegame()) {
			linput |= IN_SAVE;
		}

		if (IsKeyPressed(T4P_KEY_F6)) {
			if (NGValidateInputLoadgame()) {
				linput |= IN_LOAD;
			}
		}

		if (NGIsSimulatingInputLoadgame()) {
			linput |= IN_LOAD;
		}
	}


#if 0
	if (IsKeyPressed(T4P_KEY_APOSTROPHE))
		DXSaveScreen(App.dx.lpBackBuffer, "Tomb");
#endif

	inputBusy = linput;

	if (lara.Busy) {
		linput &= IN_PAUSE | IN_LOOK | IN_OPTION | IN_RIGHT | IN_LEFT | IN_BACK | IN_FORWARD;

		if (linput & IN_FORWARD && linput & IN_BACK)
			linput ^= IN_BACK;
	}

	if (debounce)
		dbinput = inputBusy & (dbinput ^ inputBusy);

	if (!reading)
		NGClearSimulatedSingleInputForFrame();

	input = NGApplyDisabledSkillsToInput(linput);   // flipeffect 121 skill 0 (LOOK)
	return 1;
}
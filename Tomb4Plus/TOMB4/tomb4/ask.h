#pragma once
#include <atomic>
#include <cstdint>
#include <string>

// The player asks Claude from inside the running game (log 1297, phase 10 of the game manager). F4 holds the game
// between two frames and opens a window over it; the game manager, which started the engine with ASK=stdin, puts the
// question to Claude Code and sends the answer back. Without that argument the key does nothing. See ask.cpp.

// Reads the argument's value ("stdin"); false = nobody listens there.
bool T4PAskParse(const char* value);
// S_UpdateInput: the key's state on a read; only the game's own read counts, not that of a menu.
void T4PAskNoteKey(bool down, bool game_read);
// DoLevel, a frame drawn and the next one not begun: holds the game here while the window is open.
void T4PAskOutGame();
// The game is held for the window: the level stays silent, whatever the window's focus does. Any thread.
bool T4PAskHoldsGame();

// What the window's side (specific/ask_panel.mm, the main thread) is handed when the game is held.
struct T4PAskPause {
	int32_t level = 0;
	std::string facts;             // T4PFactsNow(), one JSON object in ASCII
	const uint8_t* pixels = nullptr;   // the frame on screen, BGRA; nullptr = none could be had
	int32_t width = 0, height = 0;
};
enum T4PAskState { T4P_ASK_CLOSED, T4P_ASK_WANTED, T4P_ASK_OPEN };
extern std::atomic<int32_t> t4p_ask_state;   // WANTED by the game's thread, OPEN and CLOSED by the main one
extern T4PAskPause t4p_ask_pause;            // the game's thread writes it before WANTED and leaves it alone until CLOSED
extern int32_t t4p_ask_socket;               // -1: nobody listens

#ifdef __APPLE__
// SDLProcessEvents, on each of its rounds: opens the window when it is wanted, reads what the manager says.
void T4PAskPanelEvents();
// A key pressed while the game's own window has the keyboard: Esc and F4 close the question window from there as well.
void T4PAskPanelNoteGameKey(int32_t sdl_scancode, uint32_t sdl_window);
#endif

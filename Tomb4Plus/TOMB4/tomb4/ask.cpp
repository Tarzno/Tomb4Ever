#include "../tomb4/pch.h"
#include "ask.h"
#include "level_facts.h"
#include "../specific/audio.h"
#include "../specific/bgfx.h"
#include "../specific/dxsound.h"
#include "../specific/function_stubs.h"
#include "../specific/function_table.h"
#include "../specific/gamemain.h"
#include "../specific/input.h"
#include "../specific/platform.h"
#include "../specific/time.h"
#include "../specific/winmain.h"
#include "../game/control.h"
#include "../game/gameflow.h"
#include "../game/lara.h"
#include "../game/trng/trng_demo.h"
#include "../game/trng/trng_extra_state.h"
#include <SDL.h>
#ifndef _WIN32
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

// ASK=stdin (log 1297). The two ends:
//
//   the game    stops between two frames (T4PAskOutGame), says how the level stands (T4PFactsNow) and shows the window
//               in which the player asks (specific/ask_panel.mm);
//   the manager knows the walkthrough, words the question and runs Claude Code
//               (manager/Sources/T4PCore/AskLink.swift, GameAnswers.swift).
//
// They talk over one socket, which the engine finds as its standard input: a JSON object a line, UTF-8.
//
//   game -> manager   {"open":1,"level":3,"facts":{...},"picture":"<JPEG, base64>"}   the game is held
//                     {"ask":7,"question":"..."}      {"stop":7}      {"fetch":1}: get the walkthrough      {"close":1}
//   manager -> game   {"state":1,"note":"...","fetch":true,"problem":"..."}   what the window says before a question
//                     {"answer":7,"text":"<inline Markdown>","foot":"...","paragraphs":{"12":"..."}}
//                     {"problem":7,"text":"..."}      {"stopped":7}
//
// Nothing of it is written to a file. The game's thread waits as it waits for a window that has lost its focus
// (App.dx.WaitAtBeginScene) - which is what opening another window does to it, so the wait answers that call too.

std::atomic<int32_t> t4p_ask_state(T4P_ASK_CLOSED);
T4PAskPause t4p_ask_pause;
int32_t t4p_ask_socket = -1;

static bool ask_wanted = false;                    // the game's thread alone
static std::atomic<bool> ask_holds_game(false);

static bool Trace() {
	return T4P_GETENV("T4P_DEBUG_ASK_AT") != nullptr;
}

bool T4PAskParse(const char* value) {
#ifdef _WIN32
	(void)value;
	return false;
#else
	int kind = 0;
	socklen_t size = sizeof(kind);
	if (platform_strcicmp(value, "stdin") || getsockopt(STDIN_FILENO, SOL_SOCKET, SO_TYPE, &kind, &size) != 0 || kind != SOCK_STREAM)
		return false;
	// A number of its own, closed in the programs the engine starts (FFmpeg); the standard input is nobody's again.
	const int own = fcntl(STDIN_FILENO, F_DUPFD_CLOEXEC, 3);
	const int nothing = open("/dev/null", O_RDONLY);
	if (own < 0 || nothing < 0)
		return false;
	dup2(nothing, STDIN_FILENO);
	close(nothing);
#ifdef SO_NOSIGPIPE
	const int on = 1;
	setsockopt(own, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#endif
	const struct timeval patience = { 3, 0 };      // a manager that hangs must not hang the window
	setsockopt(own, SOL_SOCKET, SO_SNDTIMEO, &patience, sizeof(patience));
	t4p_ask_socket = own;
	return true;
#endif
}

bool T4PAskHoldsGame() {
	return ask_holds_game.load();
}

void T4PAskNoteKey(bool down, bool game_read) {
	static bool was_down = false;
	const bool pressed = down && !was_down;
	was_down = down;

	// T4P_DEBUG_ASK_AT=<GlobalCounter>[,<GlobalCounter>]: the key, pressed at that moment (and at a second one). What is asked then:
	// T4P_DEBUG_ASK (ask_panel.mm), which also sends it as a key event with T4P_DEBUG_ASK_KEYS=1.
	bool at_last = false;
	if (const char* at = T4P_GETENV("T4P_DEBUG_ASK_AT")) {
		static int32_t step = T4P_GETENV("T4P_DEBUG_ASK_KEYS") ? 2 : 0;
		const char* second = strchr(at, ',');
		const int32_t due = step == 0 ? atoi(at) : step == 1 && second ? atoi(second + 1) : -1;
		if (due >= 0 && game_read && GlobalCounter >= (uint32_t)due) {
			at_last = true;
			step++;
		}
	}

	if (!(pressed || at_last) || !game_read || t4p_ask_socket < 0 || ask_wanted)
		return;
	if (gfGameMode != GF_GAME_MODE_LEVEL || !lara_item || lara_item->hit_points <= 0 || NGDemoIsPlaying())
		return;
	ask_wanted = true;
	// The picture is of the frame that is drawn now, before the window stands in front of it. A frame that is kept
	// frozen is not drawn (log 884): no picture then.
	if (NGGetDrawState() != NG_DRAW_STATE_FROZEN)
		BGFXRequestBackbufferGrab();
}

void T4PAskOutGame() {
#ifdef __APPLE__
	if (!ask_wanted)
		return;
	ask_wanted = false;
	if (gfLevelComplete)   // the level is over with this very frame
		return;

	if (App.dx.InScene)
		_EndScene();
	const uint32_t began = SDL_GetTicks();
	t4p_ask_pause = T4PAskPause();
	t4p_ask_pause.level = gfCurrentLevel;
	t4p_ask_pause.facts = T4PFactsNow();
	const uint32_t described = SDL_GetTicks();
	while (BGFXBackbufferGrabPending() && SDL_GetTicks() - described < 500 && !MainThread.ended)
		SDL_Delay(2);
	if (!BGFXBackbufferGrabPending() && NGGetDrawState() != NG_DRAW_STATE_FROZEN)
		t4p_ask_pause.pixels = BGFXBackbufferGrabPixels(&t4p_ask_pause.width, &t4p_ask_pause.height);
	if (Trace()) {
		fprintf(stderr, "ASK: held at gc=%u, level %d; facts %zu bytes in %u ms; picture %dx%d after %u ms\n", (uint32_t)GlobalCounter,
		        (int32_t)gfCurrentLevel, t4p_ask_pause.facts.size(), described - began, t4p_ask_pause.width, t4p_ask_pause.height,
		        SDL_GetTicks() - described);
		fflush(stderr);
	}

	ask_holds_game.store(true);
	S_PauseAudio();
	S_SoundPauseSamples();
	t4p_ask_state.store(T4P_ASK_WANTED);
	while (t4p_ask_state.load() != T4P_ASK_CLOSED && !MainThread.ended) {
		// The game's window has lost the focus to the question window (or to another program) and the main thread wants
		// to see the game stand still (SDLProcessEvents): it does, until the focus is back.
		if (App.dx.WaitAtBeginScene) {
			App.dx.InScene = 1;
			while (App.dx.WaitAtBeginScene && !MainThread.ended)
				SDL_Delay(5);
			App.dx.InScene = 0;
		}
		SDL_Delay(5);
	}
	t4p_ask_pause = T4PAskPause();

	// The key that closed the window is not the game's.
	const uint32_t closed = SDL_GetTicks();
	while (!MainThread.ended && SDL_GetTicks() - closed < 1000 &&
	       (InputEscapeDown() || InputRawKeyDown(T4P_KEY_RETURN) || InputRawKeyDown(T4P_KEY_F4)))
		SDL_Delay(5);
	ask_holds_game.store(false);
	if (!App.dx.WaitAtBeginScene) {
		S_SoundUnpauseSamples();
		S_UnpauseAudio();
	}
	SetDebounce = true;
	TIME_Reset();   // the talk is no game time
	if (Trace()) {
		fprintf(stderr, "ASK: the game goes on at gc=%u, held for %u ms\n", (uint32_t)GlobalCounter, SDL_GetTicks() - began);
		fflush(stderr);
	}
#endif
}

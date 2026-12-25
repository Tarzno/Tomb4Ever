#include "../tomb4/pch.h"
#include "winmain.h"
#include "function_stubs.h"
#include "cmdline.h"
#include "registry.h"
#include "dxshell.h"
#include "../game/text.h"
#include "lighting.h"
#include "function_table.h"
#include "d3dmatrix.h"
#include "3dmath.h"
#include "audio.h"
#include "output.h"
#include "file.h"
#include "../game/gameflow.h"
#include "dxsound.h"
#include "gamemain.h"
#include "fmv.h"
#include "audio.h"
#include "platform.h"

#include "../tomb4/mod_config.h"
#include "../tomb4/tomb4.h"
#include "../tomb4/save_edit.h"
#include "../tomb4/save_convert.h"
#include "../tomb4/level_facts.h"
#include "../tomb4/ask.h"

static COMMANDLINES commandlines[] = {
	{ "NOFMV", 0, &CLNoFMV },
	{ "PATH", 1, &CLPath }
};

WINAPP App;
char* cutseqpakPtr;
int32_t resChangeCounter;
bool appIsUnfocused = false;

#include <SDL.h>

SDL_Window* sdl_window = NULL;
#ifdef __APPLE__
SDL_MetalView sdl_metal_view = NULL;
#endif
#ifdef _WIN32
WNDPROC originalWndProc;
#endif

#if BX_PLATFORM_LINUX || BX_PLATFORM_BSD
#	if ENTRY_CONFIG_USE_WAYLAND
#		include <wayland-egl.h>
#	endif
#elif BX_PLATFORM_WINDOWS
#	define SDL_MAIN_HANDLED

#include <bx/os.h>

BX_PRAGMA_DIAGNOSTIC_PUSH()
BX_PRAGMA_DIAGNOSTIC_IGNORED_CLANG("-Wextern-c-compat")
#include <SDL_syswm.h>
BX_PRAGMA_DIAGNOSTIC_POP()

#elif BX_PLATFORM_OSX

BX_PRAGMA_DIAGNOSTIC_PUSH()
BX_PRAGMA_DIAGNOSTIC_IGNORED_CLANG("-Wextern-c-compat")
#include <SDL_syswm.h>
BX_PRAGMA_DIAGNOSTIC_POP()

#endif
#include "input.h"
#ifdef __APPLE__
#include "setup_dialog.h"
#include "video_player.h"
#include "../game/trng/trng_fmv.h"
#endif

void SDLProcessCommandLine(int32_t argc, char* argv[]) {
	COMMANDLINES* command;
	char* pCommand;
	char* p;
	char* last;
	size_t l;
	int32_t num;
	char parameter[PARAMETER_MAX_LENGTH];

	GlobalLog("SDLProcessCommandLine");

	num = sizeof(commandlines) / sizeof(commandlines[0]);

	for (int32_t i = 0; i < num; i++) {
		command = &commandlines[i];
		command->code((char*)"_INIT");
	}

	// Env-var fallback for PATH=, for launchers that can't reliably pass a
	// single argv token containing spaces (e.g. Xcode's "Arguments Passed
	// On Launch" tokenizes on whitespace with no quoting support, silently
	// truncating any path with a space in it - environment variables don't
	// have that problem). Takes effect before the normal argv scan below,
	// which still wins if it also finds a (correctly quoted) PATH= arg.
	if (const char* env_path = T4P_GETENV("T4P_LEVEL_PATH")) {
		CLPath((char*)env_path);
	}

	for (int32_t cur_arg = 1; cur_arg < argc; cur_arg++) {
		for (int32_t i = 0; (uint32_t)i < strlen(argv[cur_arg]); i++) {
			if (argv[cur_arg][i] == '=') {
				break;
			}

			if (toupper(argv[cur_arg][i]))
				argv[cur_arg][i] = toupper(argv[cur_arg][i]);
		}
	}

	for (int32_t i = 0; i < num; i++) {
		command = &commandlines[i];
		memset(parameter, 0, sizeof(parameter));

		pCommand = NULL;
		for (int32_t cur_arg = 1; cur_arg < argc; cur_arg++) {
			pCommand = strstr(argv[cur_arg], command->command);
			if (pCommand != NULL) {
				break;
			}
		}

		if (pCommand) {
			if (command->needs_parameter) {
				p = 0;
				l = strlen(pCommand);

				for (int32_t j = 0; (uint32_t)j < l; j++, pCommand++) {
					if (*pCommand != '=')
						continue;

					p = pCommand + 1;
					l = strlen(p);

					for (j = 0; (uint32_t)j < l; j++, p++) {
						if (*p != ' ')
							break;
					}

					last = p;
					l = strlen(last);

					if (l > (PARAMETER_MAX_LENGTH - 8))
						l = (PARAMETER_MAX_LENGTH - 8);

					strncpy(parameter, p, l);
					break;
				}

				command->code(parameter);
			} else
				command->code(0);
		}
	}
}

float SDLFrameRate() {
	double t;
	static float fps;
	static Uint64 time, time_now, counter;
	static Uint8 first_time;

	if (!(first_time & 1)) {
		first_time |= 1;
		time = SDL_GetTicks64();
	}

	counter++;

	if (counter == 10) {
		time_now = SDL_GetTicks64();
		t = (double)(time_now - time) / (double)1000;
		time = (int32_t)time_now;
		fps = float(counter / t);
		counter = 0;
	}

	App.fps = fps;
	return fps;
}

#ifdef _WIN32
LRESULT CALLBACK WinMainWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
	static int32_t mouseX, mouseY, mouseB;
	static bool closing;

	switch (uMsg) {
		case WM_MOVE:
			Log(6, "WM_MOVE");
			break;
	}

	LRESULT result = CallWindowProc(originalWndProc, hwnd, uMsg, wParam, lParam);

	return result;
}
#endif

void* SDLGetNativeWindowHandle(SDL_Window *window) {
	SDL_SysWMinfo wmi;
	SDL_VERSION(&wmi.version);
	if (!SDL_GetWindowWMInfo(window, &wmi)) {
		return NULL;
	}

#if BX_PLATFORM_LINUX || BX_PLATFORM_BSD
#if ENTRY_CONFIG_USE_WAYLAND
	wl_egl_window* win_impl = (wl_egl_window*)SDL_GetWindowData(_window, "wl_egl_window");
	if (!win_impl) {
		int32_t width, height;
		SDL_GetWindowSize(_window, &width, &height);
		struct wl_surface* surface = wmi.info.wl.surface;
		if (!surface)
			return nullptr;
		win_impl = wl_egl_window_create(surface, width, height);
		SDL_SetWindowData(_window, "wl_egl_window", win_impl);
	}
	return (void*)(uintptr_t)win_impl;
#else
	return (void*)wmi.info.x11.window;
#endif
#elif BX_PLATFORM_OSX || BX_PLATFORM_IOS
	// Hand bgfx the CAMetalLayer of the SDL Metal view (created in
	// SDLCreateWindow); bgfx uses a CAMetalLayer nwh as-is.
	if (sdl_metal_view) {
		void* layer = SDL_Metal_GetLayer(sdl_metal_view);
		if (layer) {
			return layer;
		}
	}
	return wmi.info.cocoa.window;
#elif BX_PLATFORM_WINDOWS
	return wmi.info.win.window;
#elif BX_PLATFORM_ANDROID
	return wmi.info.android.window;
#else
#error "Unsupported platform!"
#endif // BX_PLATFORM_
}


void* SDLGetNativeDisplayHandle(SDL_Window *window) {
	SDL_SysWMinfo wmi;
	SDL_VERSION(&wmi.version);
	if (!SDL_GetWindowWMInfo(window, &wmi)) {
		return NULL;
	}

#if BX_PLATFORM_LINUX || BX_PLATFORM_BSD
#if ENTRY_CONFIG_USE_WAYLAND
	return wmi.info.wl.display;
#else
	return wmi.info.x11.display;
#endif // ENTRY_CONFIG_USE_WAYLAND
#else
	return NULL;
#endif // BX_PLATFORM_*
}

void SDLDisplayString(int32_t x, int32_t y, char* string, ...) {
	va_list list;
	char buf[4096];

	va_start(list, string);
	vsprintf(buf, string, list);
	PrintString(x, y, 6, buf, 0);
}

void ClearSurfaces() {
}

bool SDLCreateWindow() {
	Uint32 sdl_window_flags = SDL_WINDOW_HIDDEN | SDL_WINDOW_ALLOW_HIGHDPI;

#if INTPTR_MAX == INT64_MAX
	sdl_window = SDL_CreateWindow("Tomb4Ever (64-bit)", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, WINDOW_DEFAULT_WIDTH, WINDOW_DEFAULT_HEIGHT, sdl_window_flags);
#elif INTPTR_MAX == INT32_MAX
	sdl_window = SDL_CreateWindow("Tomb4Ever (32-bit)", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, WINDOW_DEFAULT_WIDTH, WINDOW_DEFAULT_HEIGHT, sdl_window_flags);
#else
#error Unknown pointer size or missing size macros!
#endif
	if (!sdl_window) {
		return false;
	}

#ifdef __APPLE__
	// Create SDL's Metal view now (must happen on the main thread) so bgfx
	// can render into its CAMetalLayer. Attaching bgfx to the NSWindow
	// directly leaves the window invisible.
	sdl_metal_view = SDL_Metal_CreateView(sdl_window);
	if (!sdl_metal_view) {
		Log(1, "SDL_Metal_CreateView failed: %s", SDL_GetError());
	}
#endif
#ifdef _WIN32
	SDL_SysWMinfo wmInfo = {};
	SDL_VERSION(&wmInfo.version);
	SDL_GetWindowWMInfo(sdl_window, &wmInfo);
	App.hWnd = wmInfo.info.win.window;
	App.hInstance = wmInfo.info.win.hinstance;

	// Subclass the window procedure to intercept WM_MOVE messages
	originalWndProc = (WNDPROC)GetWindowLongPtr(App.hWnd, GWLP_WNDPROC);
	SetWindowLongPtr(App.hWnd, GWLP_WNDPROC, (LONG_PTR)WinMainWndProc);

	if (!App.hWnd) {
		return false;
	}
#endif


	return true;
}

void SDLSetStyle(bool fullscreen, uint32_t& set) {
#ifdef _WIN32
	uint32_t style;

	style = GetWindowLong(App.hWnd, GWL_STYLE);

	if (fullscreen)
		style = (style & ~WS_OVERLAPPEDWINDOW) | WS_POPUP;
	else
		style = (style & ~WS_POPUP) | WS_OVERLAPPEDWINDOW;

	style &= ~(WS_THICKFRAME | WS_MAXIMIZEBOX | WS_SYSMENU);
#endif

	if (fullscreen)
		SDL_SetWindowFullscreen(sdl_window, SDL_WINDOW_FULLSCREEN_DESKTOP);
	else
		SDL_SetWindowFullscreen(sdl_window, 0);

#if _WIN32
	if (set)
		set = style;
#endif
}

static char pending_window_title[256];
static volatile bool pending_window_title_set = false;

void SDLRequestWindowTitle(const char *title) {
	if (title && *title) {
		snprintf(pending_window_title, sizeof(pending_window_title), "%s", title);
	} else {
		snprintf(pending_window_title, sizeof(pending_window_title), "%s", sizeof(void*) == 8 ? "Tomb4Ever (64-bit)" : "Tomb4Ever (32-bit)");
	}
	pending_window_title_set = true;
}

void SDLProcessEvents() {
	SDL_bool quit = SDL_FALSE;
	SDL_bool is_dragging = SDL_FALSE;

	while (!quit) {
		SDL_Event event;

#ifdef __APPLE__
		// On macOS the main thread is bgfx's render thread (Metal drawables
		// must be presented from the main thread), so execute pending render
		// commands here. Returns after one frame or 4ms, whichever is first.
		bgfx::renderFrame(4);
		T4PAskPanelEvents();   // the window in which the player asks Claude (log 1297)
#endif

		// Headless-testing aid: keep the window frontmost so a scripted OS
		// screencapture photographs the game rather than whatever window the
		// launcher terminal happens to hold. Live measurement (the only
		// trusted colour oracle - see docs) depends on this.
		if (T4P_GETENV("T4P_DEBUG_RAISE_WINDOW")) {
			static uint32_t raise_counter = 0;
			if ((raise_counter++ % 120) == 0) {
				SDL_RaiseWindow(sdl_window);
			}
		}

		// T4P_DEBUG_FOCUS_LOST="<from>,<to>" (seconds since the start, whole or not): the window loses the
		// focus and gets it back, for a run that never had it (log 1268).
		if (const char *dbg = T4P_GETENV("T4P_DEBUG_FOCUS_LOST")) {
			static int32_t step = 0;
			double at[2] = {};
			if (step < 2 && App.SetupComplete && sscanf(dbg, "%lf,%lf", &at[0], &at[1]) == 2 && SDL_GetTicks() >= at[step] * 1000.0) {
				SDL_Event focus = {};
				focus.type = SDL_WINDOWEVENT;
				focus.window.event = step == 0 ? SDL_WINDOWEVENT_FOCUS_LOST : SDL_WINDOWEVENT_FOCUS_GAINED;
				SDL_PushEvent(&focus);
				fprintf(stderr, "FOCUS_LOST: %.2f s: the focus is %s\n", SDL_GetTicks() / 1000.0, step == 0 ? "lost" : "back");
				fflush(stderr);
				step++;
			}
		}

		if (pending_window_title_set) {
			pending_window_title_set = false;
			SDL_SetWindowTitle(sdl_window, pending_window_title);
		}

		while (SDL_PollEvent(&event)) {
			switch (event.type) {
				case SDL_QUIT: {
					quit = SDL_TRUE;
					break;
				}
				case SDL_WINDOWEVENT: {
					switch (event.window.event) {
						case SDL_WINDOWEVENT_FOCUS_LOST: {
							if (App.SetupComplete) {
								appIsUnfocused = true;
								if (tomb4.hang_game_thread) {
									Log(5, "Change Video Mode");
									Log(5, "HangGameThread");
									S_PauseAudio();
									S_SoundPauseSamples();

									while (App.dx.InScene) {};
									App.dx.WaitAtBeginScene = 1;
									while (!App.dx.InScene) {};

									Log(5, "Game Thread Suspended");
								}
							}
							break;
						}
						case SDL_WINDOWEVENT_FOCUS_GAINED: {
							if (App.SetupComplete) {
								appIsUnfocused = false;
								if (tomb4.hang_game_thread) {
									App.dx.WaitAtBeginScene = 0;
									Log(5, "Game Thread Resumed");
									// A click on the game while its question window is open: it stays silent (log 1297).
									if (!T4PAskHoldsGame()) {
										S_SoundUnpauseSamples();
										S_UnpauseAudio();
									}
								}
							}

							break;
						}
						case SDL_WINDOWEVENT_MOVED: {
							break;
						}
					}
					break;
				}
				case SDL_KEYDOWN: {
#ifdef __APPLE__
					T4PAskPanelNoteGameKey(event.key.keysym.scancode, event.key.windowID);
#endif
					if (!event.key.repeat)
						InputNoteKeyDown(event.key.keysym.scancode, event.key.keysym.sym, event.key.keysym.mod);
					break;
				}
				case SDL_CONTROLLERDEVICEADDED: {
					UpdateGamepad();
					break;
				}
				case SDL_CONTROLLERDEVICEREMOVED: {
					UpdateGamepad();
					break;
				}
				default: {
					break;
				}
			}
		}
	}
}

void SDLClose() {
	Log(2, "SDLClose");
	InputShutdown();
	SaveSettings();

#ifdef _WIN32
	CloseHandle(App.mutex);
#endif

	DXFreeInfo(&App.DXInfo);
#if 0
	DXClose();
#endif
	FreeBinkStuff();

	if (!G_dxptr)
		return;

	DXDSClose();

	system_report_stray_allocation();

	SDL_DestroyWindow(sdl_window);

	SDL_Quit();
}

int32_t main(int32_t argc, char* argv[]) {
	char* buf;
	size_t size;

	// Line-buffer stdout so log output is visible promptly when redirected.
	setvbuf(stdout, NULL, _IOLBF, 0);

	App.SetupComplete = false;
	App.TextureSize = 256;
	App.BumpMapSize = 256;
	App.BumpMapping = true;	// tomb4.exe 0x482b87; LoadSettings reads the player's choice
	// tomb4.exe defaults bilinear filtering ON: its registry read is
	// REG_ReadBool("Filter", &flag, 1) at 0x482ba7 (the siblings in that block
	// carry a mix of 0 and 1 defaults, so the 1 is a real default, not padding).
	// The port had it off, which is not just a taste difference - a horizon
	// mesh's sky is built from tiny texture patches stretched across the whole
	// screen, and it is the FILTERING of those that becomes the soft sky
	// gradient and the round glow around a moon. Point-sampled they collapse
	// into hard-edged polygons. See docs/port-changes.md.
	App.Filtering = true;
	App.Volumetric = true;
	App.SoundDisabled = false;
	App.AutoTarget = false;
	App.VideoWidth = WINDOW_DEFAULT_WIDTH;
	App.VideoHeight = WINDOW_DEFAULT_HEIGHT;

	// INFO=json (log 1276): a whole argument, not a table entry - the table finds its commands with
	// strstr, and "INFO" inside a game's path would be one.
	for (int32_t i = 1; i < argc; i++) {
		if (!platform_strcicmp(argv[i], "INFO=json"))
			platform_info_mode = true;
		// SAVE=info, SAVE=edit (log 1291): the game manager's savegame editor (tomb4/save_edit.cpp). Like
		// INFO=json they answer on stdout and end before a window or a folder is made; the files they
		// work on are named in the environment.
		if (!platform_strcicmp(argv[i], "SAVE=info") || !platform_strcicmp(argv[i], "SAVE=edit")) {
			platform_info_mode = true;
			platform_save_mode = !platform_strcicmp(argv[i], "SAVE=edit") ? 2 : 1;
		}
		// LOAD=<slot> and SETUP (log 1282): whole arguments too. LOAD=7 starts the game from
		// savegame.7 (the title loads it in its first frame); SETUP opens the settings window first.
		// Until then both existed only as the environment names T4P_DEBUG_LOAD_SLOT and T4P_SETUP;
		// a run started with LOAD= is a PLAYED one (its progress journal is written, tomb4/progress.cpp).
		if ((argv[i][0] == 'L' || argv[i][0] == 'l') && (argv[i][1] == 'O' || argv[i][1] == 'o') &&
		    (argv[i][2] == 'A' || argv[i][2] == 'a') && (argv[i][3] == 'D' || argv[i][3] == 'd') && argv[i][4] == '=') {
			const char* digits = argv[i] + 5;
			size_t count = 0;
			while (digits[count] >= '0' && digits[count] <= '9')
				count++;
			if (count >= 1 && count <= 4 && digits[count] == 0)
				platform_load_slot = atoi(digits);
			else
				Log(1, "LOAD=: '%s' is not a slot number - the game starts at its title", digits);
		}
		if (!platform_strcicmp(argv[i], "SETUP"))
			platform_setup_requested = true;
		// CONVERT=<slot> (log 1292): a whole argument as well. The savegame is read and written again
		// in today's format as "savegame.<slot>.converted" (tomb4/save_convert.cpp); the window stays
		// hidden, no sound, no progress journal.
		if (!strncmp(argv[i], "CONVERT=", 8)) {
			const char* digits = argv[i] + 8;
			size_t count = 0;
			while (digits[count] >= '0' && digits[count] <= '9')
				count++;
			if (count >= 1 && count <= 4 && digits[count] == 0)
				platform_convert_slot = atoi(digits);
			else
				Log(1, "CONVERT=: '%s' is not a slot number - the game starts at its title", digits);
		}
		// FACTS=<slot>, FACTS=<slot>:<level>, FACTS=:<level> (log 1294): the facts of a level, for the game
		// manager's hints (tomb4/level_facts.cpp). As quiet as a conversion.
		if (!strncmp(argv[i], "FACTS=", 6) && !T4PFactsParse(argv[i] + 6)) {
			printf("T4P_FACTS: {\"facts\":1,\"error\":\"FACTS= takes a slot, a slot and a level (7:3), or a level alone (:3).\"}\n");
			return 1;
		}
		// ASK=stdin (log 1297): the game manager listens at the other end of the standard input, a socket, and
		// answers what the player asks in the game (tomb4/ask.cpp).
		if (!strncmp(argv[i], "ASK=", 4) && !T4PAskParse(argv[i] + 4))
			Log(1, "ASK=: nobody listens - F4 does nothing");
		// INFO=ffmpeg, INFO=ffmpeg:<program or its folder> (log 1278): which FFmpeg the videos would be
		// played with - for the game manager's settings, which must not answer that a second way.
		// No game, no window; config.ini is read, not written.
		if (!strncmp(argv[i], "INFO=ffmpeg", 11) && (argv[i][11] == 0 || argv[i][11] == ':')) {
			platform_info_mode = true;
			const std::string automatic = T4PFFmpegAutomatic();
			const std::string setting = REG_PeekString("tomb4", "ffmpeg_path");
			const std::string setting_program = setting.empty() ? "" : T4PFFmpegNamedBy(setting);
			std::string out = "T4P_INFO_JSON: {\"info\":1,\"ffmpeg\":{";
			out += "\"automatic\":" + platform_json_string(automatic.c_str());
			out += ",\"automatic_version\":" + platform_json_string(automatic.empty() ? "" : T4PFFmpegVersion(automatic).c_str());
			out += ",\"setting\":" + platform_json_string(setting.c_str());
			out += ",\"setting_program\":" + platform_json_string(setting_program.c_str());
			out += ",\"setting_version\":" + platform_json_string(setting_program.empty() ? "" : T4PFFmpegVersion(setting_program).c_str());
			if (argv[i][11] == ':') {
				const std::string candidate = argv[i] + 12;
				const std::string program = T4PFFmpegNamedBy(candidate);
				out += ",\"candidate\":" + platform_json_string(candidate.c_str());
				out += ",\"candidate_program\":" + platform_json_string(program.c_str());
				out += ",\"candidate_version\":" + platform_json_string(program.empty() ? "" : T4PFFmpegVersion(program).c_str());
			}
			out += "}}";
			printf("%s\n", out.c_str());
			fflush(stdout);
			return 0;
		}
	}

	SDLProcessCommandLine(argc, argv);

	// Tomb4Plus
	T4PlusInit();
	//

	// Tomb4Plus
	if (!LoadGameModConfigFirstPass()) {
		return -1;
	}
	//

	LoadGameflow();

	// Tomb4Plus
	LoadGameModConfigSecondPass();
	//

	if (platform_save_mode)
		return T4PSaveEditRun();

	if (platform_info_mode) {
		GFPrintGameInfo();
		return 0;
	}

	SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");

	// A run that shows nothing (CONVERT=, FACTS=) is no program in the Dock either, and takes nobody's keyboard.
	if (T4PConvertRuns())
		SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");

	SDL_Init(SDL_INIT_EVENTS | SDL_INIT_GAMECONTROLLER);

#ifdef __APPLE__
	// The setup window (log 907): Ctrl held at launch, or T4P_SETUP=1. It
	// writes config.ini, which LoadSettings reads below.
	if (!T4PConvertRuns() && !T4PSetupDialogIfRequested(WINDOW_DEFAULT_WIDTH, WINDOW_DEFAULT_HEIGHT,
	                               game_mod_config.global_info.game_user_dir_name))
		return 0;
#endif

	InputInit();

	if (!SDLCreateWindow()) {
		Log(1, "Unable To Create Window");
		return -1;
	}

#ifdef _WIN32
	DXGetInfo(&App.DXInfo, App.hWnd);
#else
	DXGetInfo(&App.DXInfo);
#endif

	LoadSettings();

	// Videos are played by the FFmpeg the player has installed (log 1268). A game that has some on a Mac
	// that has none says so once, before it starts.
	if (!T4PConvertRuns() && !fmvs_disabled && NGFmvGameHasVideos() && T4PFFmpegPath().empty()) {
		Log(1, "This game has videos, and no FFmpeg was found to play them: they are skipped (README.txt)");
#ifdef __APPLE__
		if (!T4PVideosWithoutFFmpeg())
			return 0;
#endif
	}

	App.dx.WaitAtBeginScene = 0;
	App.dx.InScene = 0;
	App.fmv = 0;

	int32_t window_width;
	int32_t window_height;
	int32_t window_bpp;
	window_width = App.VideoWidth;
	window_height = App.VideoHeight;
	window_bpp = 32;

	// T4P_DEBUG_WINDOW_SIZE="1440x1080": the window of THIS run. App.VideoWidth /
	// VideoHeight - what the settings file holds and gets written back - are
	// left alone, so a test at another shape does not change the player's
	// window (log 787: The Cursed Conundrum's diary at 4:3 and at 16:9).
	if (const char* dbg = T4P_GETENV("T4P_DEBUG_WINDOW_SIZE")) {
		int32_t w = 0, h = 0;
		if (sscanf(dbg, "%dx%d", &w, &h) == 2 && w >= 320 && h >= 240 && w <= 16384 && h <= 16384) {
			window_width = w;
			window_height = h;
		}
	}

	int32_t rendererWidth = 0;
	int32_t rendererHeight = 0;

	SDL_SetWindowSize(sdl_window, window_width, window_height);
	uint32_t window_flags = 0;
	if (App.StartFlags & DXF_FULLSCREEN) {
		window_flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
		SDL_DisplayMode sdl_dm;
		SDL_GetCurrentDisplayMode(SDL_GetWindowDisplayIndex(sdl_window), &sdl_dm);
		rendererWidth = sdl_dm.w;
		rendererHeight = sdl_dm.h;
	} else {
		rendererWidth = window_width;
		rendererHeight = window_height;
		SDL_SetWindowPosition(sdl_window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
	}

	SDL_SetWindowFullscreen(sdl_window, window_flags);

#ifdef _WIN32
	if (!DXCreate(rendererWidth, rendererHeight, window_bpp, App.StartFlags, &App.dx, App.hWnd, WS_OVERLAPPEDWINDOW)) {
#else
	if (!DXCreate(rendererWidth, rendererHeight, window_bpp, App.StartFlags, &App.dx)) {
#endif
		platform_fatal_error(GetFixedStringForTextID(TXT_Failed_To_Setup_DirectX));
		return -1;
	}

	if (!T4PConvertRuns())   // a conversion draws nothing (log 1292)
		SDL_ShowWindow(sdl_window);

	if (!App.SoundDisabled) {
		DXDSCreate();
		ACMInit();
	}

	cutseqpakPtr = 0;
	buf = 0;
	size = T4PLoadFileAtRelativePath("data/cutseq.pak", &buf);

	if (size && size < UINT32_MAX) {
		cutseqpakPtr = (char*)SYSTEM_MALLOC(*(int32_t*)buf);
		Decompress(cutseqpakPtr, buf + 4, uint32_t(size_t(size - 4) & 0xffffffff), *(int32_t*)buf);
		SYSTEM_FREE(buf);
	}

	MainThread.active = 1;
	MainThread.ended = 0;

#ifdef __APPLE__
	// Claim the main thread as bgfx's render thread before the game thread
	// calls bgfx::init: Metal rendering must happen on the main thread.
	bgfx::renderFrame();
#endif

	MainThread.handle = SDL_CreateThread(GameMain, "GameMain", (void*)NULL);
	if (MainThread.handle == NULL) {
		printf("SDL_CreateThread failed: %s\n", SDL_GetError());
	}

	SDLProcessEvents();

	MainThread.ended = 1;
#ifdef __APPLE__
	// Keep executing render commands so the game thread can finish its final
	// frames and bgfx::shutdown (called from the game thread) can complete.
	while (MainThread.active) {
		bgfx::renderFrame(4);
	}
	while (bgfx::RenderFrame::NoContext != bgfx::renderFrame(4)) {};
#else
	while (MainThread.active) {};
#endif

	if (cutseqpakPtr) {
		SYSTEM_FREE(cutseqpakPtr);
	}

#ifdef _WIN32
	SetWindowLongPtr(App.hWnd, GWLP_WNDPROC, (LONG_PTR)originalWndProc);
#endif

	SDLClose();

	return 0;
}
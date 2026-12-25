#include "../tomb4/pch.h"
#include "../tomb4/legacy_saves.h"
#include "../tomb4/progress.h"
#include "gamemain.h"
#include "audio.h"
#include "file.h"
#include "function_stubs.h"
#include "function_table.h"
#include "3dmath.h"
#include "../game/trng/trng_demo.h"
#include "../game/text.h"
#include "time.h"
#include "winmain.h"
#include "../game/sound.h"
#include "../game/gameflow.h"
#include "dxshell.h"
#include "../game/savegame.h"
#include "../tomb4/tomb4.h"
#include "platform.h"

#include "specificfx.h"

#include "../game/trep/trepsave.h"

#include "../tomb4/tomb4plus/t4plus_weather.h"
#include "../tomb4/mod_config.h"

#include "../game/trng/trng_savegame.h"

#include "bgfx.h"

WATERTAB WaterTable[WATER_TABLE_COUNT][WATER_TABLE_SIZE];
THREAD MainThread;
int16_t* clipflags;
float vert_wibble_table[WIBBLE_TABLE_SIZE];
int32_t SaveCounter;

static float unused_vert_wibble_table[UNUSED_WIBBLE_TABLE_SIZE];
static uint8_t water_abs[4] = { 4, 8, 12, 16 };
static int16_t water_shimmer[4] = { 31, 63, 95, 127 };
static int16_t water_choppy[4] = { 16, 53, 90, 127 };

void GameClose() {
	Log(2, "GameClose");
	ACMClose();
	FreeLevel();

	T4PlusCleanup();

	SYSTEM_FREE(clipflags);

	if (wav_file_buffer)
		SYSTEM_FREE(wav_file_buffer);

	if (ADPCMBuffer)
		SYSTEM_FREE(ADPCMBuffer);

	if (logF)
		fclose(logF);

	SYSTEM_FREE(malloc_buffer);
	SYSTEM_FREE(gfScriptFile);
	SYSTEM_FREE(gfLanguageFile);

	SYSTEM_FREE(mesh_mapping_table);

	ShutdownBGFX();
}

int32_t GameMain(void* ptr) {
	Log(2, "GameMain");

	if (GameInitialise()) {
		InitialiseFunctionTable();
		HWInitialise();
		InitWindow(0, 0, App.dx.dwRenderWidth, App.dx.dwRenderHeight, 20, (BLOCK_SIZE * 20), DEFAULT_FOV, App.dx.dwRenderWidth, App.dx.dwRenderHeight);
		// T4Plus - Moved init fonts to a per-level basis
		TIME_Init();
		App.SetupComplete = 1;
		S_CDStop();
		ClearSurfaces();

		if (!App.SoundDisabled)
			SOUND_Init();

		RPC_Init();
		init_tomb4_stuff();
		T4PProgressSession(GFLastLevelWithFile());   // the progress journal (log 1280)
		DoGameflow();
		T4PProgressQuit();
		GameClose();
		S_CDStopNow();

		RPC_close();
#ifdef _WIN32
		PostMessage(App.hWnd, WM_CLOSE, 0, 0);
#else
		// Signal the main thread's event loop to quit; without this the
		// process hangs in SDLProcessEvents after exiting from the menu.
		SDL_Event quit_event = {};
		quit_event.type = SDL_QUIT;
		SDL_PushEvent(&quit_event);
#endif
		MainThread.active = 0;

#ifdef _WIN32
		_endthreadex(1);
#else
		SDL_DetachThread(MainThread.handle);
#endif
	}

	return 1;
}

uint16_t GetRandom(WATERTAB* wt, int32_t lp) {
	int32_t loop;
	uint16_t ret;

	do {
		ret = rand() & 0xFC;

		for (loop = 0; loop < lp; loop++)
			if (wt[loop].random == ret)
				break;

	} while (loop != lp);

	return ret;
}

void init_water_table() {
	float fSin;
	int32_t lSin;
	int16_t sSin, angle;

	srand(121197);

	for (int i = 0; i < WATER_TABLE_SIZE; i++) {
		sSin = rcossin_tbl[i << 7];
		WaterTable[0][i].shimmer = (63 * sSin) >> 15;
		WaterTable[0][i].choppy = (16 * sSin) >> 12;
		WaterTable[0][i].random = (uint8_t)GetRandom(&WaterTable[0][0], i);
		WaterTable[0][i].abs = 0;

		WaterTable[1][i].shimmer = (32 * sSin) >> 15;
		WaterTable[1][i].choppy = 0;
		WaterTable[1][i].random = (uint8_t)GetRandom(&WaterTable[1][0], i);
		WaterTable[1][i].abs = -3;

		WaterTable[2][i].shimmer = (64 * sSin) >> 15;
		WaterTable[2][i].choppy = 0;
		WaterTable[2][i].random = (uint8_t)GetRandom(&WaterTable[2][0], i);
		WaterTable[2][i].abs = 0;

		WaterTable[3][i].shimmer = (96 * sSin) >> 15;
		WaterTable[3][i].choppy = 0;
		WaterTable[3][i].random = (uint8_t)GetRandom(&WaterTable[3][0], i);
		WaterTable[3][i].abs = 4;

		WaterTable[4][i].shimmer = (127 * sSin) >> 15;
		WaterTable[4][i].choppy = 0;
		WaterTable[4][i].random = (uint8_t)GetRandom(&WaterTable[4][0], i);
		WaterTable[4][i].abs = 8;

		for (int32_t j = 0, k = 5; j < 4; j++, k += 4) {
			for (int32_t m = 0; m < 4; m++) {
				WaterTable[k + m][i].shimmer = -((sSin * water_shimmer[m]) >> 15);
				WaterTable[k + m][i].choppy = sSin * water_choppy[j] >> 12;
				WaterTable[k + m][i].random = (uint8_t)GetRandom(&WaterTable[k + m][0], i);
				WaterTable[k + m][i].abs = water_abs[m];
			}
		}
	}

	for (int32_t i = 0; i < WIBBLE_TABLE_SIZE; i++) {
		fSin = sinf(float(i * (M_PI / 16.0F)));
		vert_wibble_table[i] = fSin + fSin;
	}

	for (int32_t i = 0; i < UNUSED_WIBBLE_TABLE_SIZE; i++) {
		angle = 0x10000 * i / 256;
		lSin = phd_sin(angle);
		unused_vert_wibble_table[i] = float(lSin >> (W2V_SHIFT - 5));
	}
}

bool GameInitialise() {
	init_game_malloc();
	reset_virtual_game_malloc_offset();
	clipflags = (int16_t*)SYSTEM_MALLOC(0x4000);
	init_water_table();
	InitWeatherFX(); // TRLE
	return 1;
}

int32_t S_SaveGame(int32_t slot_num, const char* file_name) {
	// A demo plays (trng_demo.cpp, log 1236): its recorded keys, in an inventory they opened, must not
	// write over a save of the player. A level's own backup file has a name.
	if (!file_name && NGDemoIsPlaying()) {
		Log(1, "A demo's recorded keys asked for a save in slot %d - refused", slot_num);
		return 0;
	}

	int32_t days, hours, minutes, seconds;
	char buffer[80], counter[16];

	memset(buffer, 0, sizeof(buffer));
	// file_name addresses a file outside the numbered-slot namespace - TRNG's
	// backup files (flipeffects 97/98). They live in the same directory rather
	// than the game folder's Data/ that TRNG uses, because this port keeps
	// everything it writes under the per-game save directory.
	if (file_name) {
		strncpy(buffer, file_name, sizeof(buffer) - 1);
	} else {
		sprintf(buffer, "savegame.%d", slot_num);
	}

	std::string full_path = savegame_dir_path + buffer;

	// The file is written beside its slot and RENAMED over it once it is
	// complete and closed (2026-11-13, log 707). It used to be opened "wb" in
	// place, which empties the slot first: a crash, a kill or a full disk
	// between that moment and the last byte destroyed the save that was there
	// and left a short or zero-length file in its place - and no write was
	// checked. Now the slot holds either the old save or the whole new one.
	std::string temp_path = full_path + ".tmp";
	FILE* file = fopen(temp_path.c_str(), "wb");

	if (file) {
		memset(buffer, 0, sizeof(buffer));
		sprintf(buffer, "%s", GetCustomStringForTextID(gfLevelNames[gfCurrentLevel]));

		bool written = fwrite(buffer, sizeof(char), 75, file) == 75;
		written = written && fwrite(&SaveCounter, sizeof(int32_t), 1, file) == 1;
		days = savegame.Game.Timer / 30 / 86400;
		hours = savegame.Game.Timer / 30 % 86400 / 3600;
		minutes = savegame.Game.Timer / 30 / 60 % 60;
		seconds = savegame.Game.Timer / 30 % 60;

		written = written && fwrite(&days, sizeof(int16_t), 1, file) == 1;
		written = written && fwrite(&hours, sizeof(int16_t), 1, file) == 1;
		written = written && fwrite(&minutes, sizeof(int16_t), 1, file) == 1;
		written = written && fwrite(&seconds, sizeof(int16_t), 1, file) == 1;
		T4PlusTomoWeatherStamp(&savegame, sgBufferBytesUsed());   // log 784
		if (NGSavegameWritesBlind()) {
			// Settings= SET_BLIND_SAVEGAMES (Mists of Avalon): TRNG writes the
			// classic area in its scrambled order and reads every save of the
			// game back that way (log 953). `savegame` itself stays as it is -
			// the hub and the next save read it.
			static LEGACY_SAVEGAME_INFO blind;
			memcpy(&blind, &savegame, sizeof(blind));
			NGBlindSavegameOrder((uint8_t*)&blind, sizeof(blind), true);
			written = written && fwrite(&blind, sizeof(LEGACY_SAVEGAME_INFO), 1, file) == 1;
		} else {
			written = written && fwrite(&savegame, sizeof(LEGACY_SAVEGAME_INFO), 1, file) == 1;
		}

		// NOTE on the classic-area size: ours is the stock TR4 one (a savegame
		// totalling 15954 bytes) while TRNG writes 32768. That difference is NOT
		// load-bearing - the real engine locates the NG block from the footer at
		// the end of the file, and a TRNG save truncated back to 15954 still
		// loads there (verified). See docs/trng_savegame_format.md.

		NGWriteNGSavegameBuffer(file);

		written = written && !ferror(file);
		written = (fclose(file) == 0) && written;

#ifdef _WIN32
		// rename() does not replace an existing file there.
		if (written)
			remove(full_path.c_str());
#endif
		if (!written || rename(temp_path.c_str(), full_path.c_str()) != 0) {
			Log(0, "S_SaveGame: could not write %s (%s) - the slot keeps what it held before",
			    full_path.c_str(), written ? "rename failed" : "write failed");
			remove(temp_path.c_str());
			return 0;
		}

		sprintf(counter, "%d", SaveCounter);
		SaveCounter++;

		MOD_GLOBAL_INFO* mod_global_info = get_game_mod_global_info();
		if (mod_global_info->trep_using_extended_saves && !file_name) {
			S_TREPSavegame(slot_num);   // slot-keyed, so it has no meaning for a named backup
		}

		return 1;
	}

	return 0;
}

int32_t S_LoadGame(int32_t slot_num, const char* file_name) {
	int32_t value;
	char buffer[80];

	if (file_name) {
		strncpy(buffer, file_name, sizeof(buffer) - 1);
		buffer[sizeof(buffer) - 1] = 0;
	} else {
		sprintf(buffer, "savegame.%d", slot_num);
	}

	std::string full_path = savegame_dir_path + buffer;

	FILE* file = platform_fopen(full_path.c_str(), "rb");

	if (file) {
		if (fread(buffer, sizeof(char), 75, file) == 0) {
			fclose(file);
			return 0;
		}
		if (fread(&value, sizeof(int32_t), 1, file) == 0) {
			fclose(file);
			return 0;
		}
		if (fread(&value, sizeof(int32_t), 1, file) == 0) {
			fclose(file);
			return 0;
		}
		if (fread(&value, sizeof(int32_t), 1, file) == 0) {
			fclose(file);
			return 0;
		}
		// Size-tolerant: a save written before the buffer was enlarged carries a
		// smaller struct, and a fixed-size fread would reject every one of them.
		//
		// Read aside first. A load that FAILS leaves the game running - TRNG's
		// flipeffect 98 names a backup file that may not exist, and the load
		// panel can meet a truncated one - and until log 775 it had by then
		// reset the weather and the FURR one-shot buffer (the reset stood ahead
		// of the `if (file)`) and zeroed or half-filled `savegame`, which the
		// next save and every hub transition read.
		static LEGACY_SAVEGAME_INFO incoming;
		if (!ReadLegacySavegameStruct(file, &incoming)) {
			fclose(file);
			return 0;
		}
		// Settings= SET_BLIND_SAVEGAMES and a TRNG tamper copy that disagrees:
		// refused before anything is reset (log 953, the port's decision). The load
		// panels never offer such a slot; this covers every other way in
		// (T4P_DEBUG_LOAD_SLOT, TRNG's backup flipeffect 98).
		if (NGSavegameFileRefused(file, &incoming)) {
			Log(0, "S_LoadGame: %s refused - %s", full_path.c_str(), NGSavegameRefusedLine());
			fclose(file);
			return 0;
		}
		T4POldSaveFormsReset();
		T4PlusLevelReset();
		memcpy(&savegame, &incoming, sizeof(savegame));
		T4PlusTomoWeatherRead(&incoming, LastLegacySavegameStructSize());   // log 784

		// NGLE
		NGReadNGSavegameBuffer(file);

		fclose(file);

		MOD_GLOBAL_INFO *mod_global_info = get_game_mod_global_info();
		if (mod_global_info->trep_using_extended_saves && !file_name) {
			S_TREPLoadgame(slot_num);
		}

		return 1;
	}

	return 0;
}

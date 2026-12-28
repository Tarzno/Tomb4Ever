#include "../tomb4/pch.h"
#include "registry.h"
#include "LoadSave.h"
#include "cmdline.h"
#include "input.h"
#include "winmain.h"
#include <string>

#include <SDL_filesystem.h>

#include <filesystem>
#include <algorithm>
#include <cerrno>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

#include "SimpleIni.h"
#include "platform.h"
#include "function_stubs.h"   // Log
#include "../tomb4/save_convert.h"
#include "../game/trng/trng_arithmetic.h"   // NGPlayersVolume

CSimpleIniA ini;

std::string config_file_path = "";

const char *current_section = "";
bool section_just_created = false;

static bool REG_Setup;

// config.ini has several writers: this engine, another one started beside it, and the game manager. So (log 1352)
//   * it is read afresh each time, not laid over what an earlier reading left in memory: a key that was taken out of
//     the file in the meantime stays out;
//   * it is written only when something changed. An ordinary start changes nothing;
//   * it is written beside the file and renamed over it, as a savegame is (log 707): whoever reads finds the old file
//     or the whole new one. It used to be opened in place, which empties it first - an engine that read it then found no
//     settings and wrote the defaults over the player's;
//   * a file that is there but cannot be read is left alone.
static std::string config_file_bytes;     // the file as it was last read or written; empty: there is none
static bool config_file_unreadable;

static bool ReadConfigFile(std::string *bytes) {
	bytes->clear();
	FILE *file = fopen(config_file_path.c_str(), "rb");
	if (!file)
		return errno == ENOENT;   // none yet: a new installation
	char part[4096];
	size_t count;
	while ((count = fread(part, 1, sizeof(part), file)) > 0)
		bytes->append(part, count);
	const bool whole = !ferror(file);
	fclose(file);
	return whole;
}

static bool WriteConfigFile(const std::string &bytes) {
	std::error_code error;
	std::filesystem::path target(config_file_path);
	if (std::filesystem::is_symlink(target, error)) {   // the link stays, what it points to is replaced
		const std::filesystem::path real = std::filesystem::canonical(target, error);
		if (!error)
			target = real;
	}
	// A name of this process's own: two engines may be writing at this moment.
#ifdef _WIN32
	const int32_t process = _getpid();
#else
	const int32_t process = getpid();
#endif
	const std::string temp = target.string() + "." + std::to_string(process) + ".tmp";
	FILE *file = fopen(temp.c_str(), "wb");
	if (!file)
		return false;
	bool written = fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size() && !ferror(file);
	written = (fclose(file) == 0) && written;
	if (written) {
		std::filesystem::rename(temp, target, error);   // replaces an existing file on every system
		written = !error;
	}
	if (!written)
		remove(temp.c_str());
	return written;
}

bool OpenRegistry(const char *section_key) {
	config_file_path = platform_get_userdata_path() + "config.ini";

	ini.Reset();
	ini.SetUnicode();

	config_file_unreadable = !ReadConfigFile(&config_file_bytes) ||
	                         ini.LoadData(config_file_bytes.data(), config_file_bytes.size()) < 0;
	if (config_file_unreadable) {
		static bool said = false;
		if (!said)
			Log(1, "%s cannot be read - the settings are the standard ones and will not be saved", config_file_path.c_str());
		said = true;
	}
	section_just_created = !config_file_unreadable && !ini.SectionExists(section_key);

	current_section = section_key;

	return true;
}

// One game's own settings (log 963): config.ini section "[game:<game_user_dir_name>]", the
// folder name its saves live under in game_data/. The prefix keeps a game called "System"
// or "tomb4" from sharing a section with the engine's. current_section keeps the pointer,
// so the name lives here.
bool OpenGameRegistry(const char *game_dir_name) {
	static std::string game_section;
	game_section = std::string("game:") + (game_dir_name ? game_dir_name : "");
	return OpenRegistry(game_section.c_str());
}

void CloseRegistry() {
	// A run without a window (CONVERT=, FACTS=) only reads the settings: it may stand beside a game that is
	// being played or started, and two engines writing config.ini at once spoil it (logs 1293, 1294).
	if (T4PConvertRuns() || config_file_unreadable)
		return;

	std::string bytes;
	if (ini.Save(bytes, true) < 0 || bytes == config_file_bytes)
		return;
	if (WriteConfigFile(bytes)) {
		config_file_bytes = bytes;
		return;
	}
	static bool said = false;
	if (!said)
		Log(1, "%s cannot be written - the settings are as they were", config_file_path.c_str());
	said = true;
}

void REG_WriteLong(char* SubKeyName, uint32_t value) {
	ini.SetLongValue(current_section, SubKeyName, value);
}

void REG_WriteBool(char* SubKeyName, bool value) {
	ini.SetBoolValue(current_section, SubKeyName, value);
}

void REG_WriteString(char* SubKeyName, char* string, int32_t length) {
	if (string) {
		ini.SetValue(current_section, SubKeyName, string);
	} else {
		ini.Delete(current_section, SubKeyName);
	}
}

void REG_WriteFloat(char* SubKeyName, float value) {
	ini.SetDoubleValue(current_section, SubKeyName, value);
}

// Removes the key, and its section once that is empty.
void REG_DeleteKey(char* SubKeyName) {
	ini.Delete(current_section, SubKeyName, true);
}

bool REG_ReadLong(char* SubKeyName, uint32_t& value, uint32_t defaultValue) {
	value = ini.GetLongValue(current_section, SubKeyName, defaultValue);
	return true;
}

bool REG_ReadBool(char* SubKeyName, bool& value, bool defaultValue) {
	value = ini.GetBoolValue(current_section, SubKeyName, defaultValue);
	return true;
}

bool REG_ReadString(char* SubKeyName, char* value, int32_t length, char* defaultValue) {
	const char* loaded_string = ini.GetValue(current_section, SubKeyName, defaultValue);
	if (loaded_string) {
		size_t loaded_str_length = strlen(loaded_string);
		if (loaded_str_length <= size_t(length)) {
			memcpy(value, loaded_string, loaded_str_length);
		}
	}

	return false;
}

bool REG_ReadFloat(char* SubKeyName, float& value, float defaultValue) {
	value = (float)ini.GetDoubleValue(current_section, SubKeyName, defaultValue);
	return true;
}

bool LoadSettings() {
	uint32_t key;
	bool val;

	if (!OpenRegistry("System"))
		return false;

	App.TextureSize = 256;
	App.BumpMapSize = 256;
	App.StartFlags = DXF_FPUSETUP;

	REG_ReadLong((char*)"VideoWidth", (uint32_t&)App.VideoWidth, WINDOW_DEFAULT_WIDTH);
	REG_ReadLong((char*)"VideoHeight", (uint32_t&)App.VideoHeight, WINDOW_DEFAULT_HEIGHT);
	REG_ReadLong((char*)"DS", (uint32_t&)App.DXInfo.nDS, 0);
	// tomb4.exe 0x482b87 defaults bump mapping ON. The key is "BumpMapping",
	// not the exe's "BumpMap": this port wrote "BumpMap = false" into every
	// config while it drew no bump pass, and that value must not survive.
	REG_ReadBool((char*)"BumpMapping", App.BumpMapping, true);
	REG_ReadBool((char*)"Filter", App.Filtering, true);	// tomb4.exe 0x482ba7 defaults this to 1
	REG_ReadBool((char*)"DisableSound", App.SoundDisabled, false);
	REG_ReadBool((char*)"Volumetric", App.Volumetric, true);
	REG_ReadBool((char*)"NoFMV", fmvs_disabled, false);

	REG_ReadBool((char*)"TextLow", val, false);

	if (val) {
		App.TextureSize = 128;
	}

	REG_ReadBool((char*)"BumpLow", val, false);

	if (val)
		App.BumpMapSize = 128;

	// tomb4.exe 0x482C2B reads "HardWare" with default 1 and ORs 0x90 (Z buffer + hardware
	// device). In the exe it chooses Direct3D on the card over the exe's own software renderer
	// (0x4926E0) and steers device plumbing (clears 0x47B707 / 0x48C640, texture memory 0x48C0ED);
	// TRNG reads the bit for its rain / snow pools (0x100add5f). This port has one renderer, the
	// card's: every such test takes the hardware branch unconditionally (output.cpp 0x7538C9,
	// t4plus_weather.cpp). The bit's ONE reader left is S_LoadBar's title-load branch (0x47B609),
	// which never presents here - the title's bar is NGShowLoadBmpScreen's (log 1034). A hand-set
	// "HardWare = true" only adds "Already In Scene" log lines while the title loads (log 1154);
	// the port never writes the key.
	REG_ReadBool((char*)"HardWare", val, false);

	if (val)
		App.StartFlags |= DXF_ZBUFFER | DXF_HWR;

	REG_ReadBool((char*)"Window", val, true);

	if (val) {
		App.StartFlags |= DXF_WINDOWED;
	} else {
		App.StartFlags |= DXF_FULLSCREEN;
	}

	CloseRegistry();

	OpenRegistry("Game");

	REG_ReadLong((char*)"Key0", key, keyboard_layout[0][0]);
	keyboard_layout[1][0] = (int16_t)key;

	REG_ReadLong((char*)"Key1", key, keyboard_layout[0][1]);
	keyboard_layout[1][1] = (int16_t)key;

	REG_ReadLong((char*)"Key2", key, keyboard_layout[0][2]);
	keyboard_layout[1][2] = (int16_t)key;

	REG_ReadLong((char*)"Key3", key, keyboard_layout[0][3]);
	keyboard_layout[1][3] = (int16_t)key;

	REG_ReadLong((char*)"Key4", key, keyboard_layout[0][4]);
	keyboard_layout[1][4] = (int16_t)key;

	REG_ReadLong((char*)"Key5", key, keyboard_layout[0][5]);
	keyboard_layout[1][5] = (int16_t)key;

	REG_ReadLong((char*)"Key6", key, keyboard_layout[0][6]);
	keyboard_layout[1][6] = (int16_t)key;

	REG_ReadLong((char*)"Key7", key, keyboard_layout[0][7]);
	keyboard_layout[1][7] = (int16_t)key;

	REG_ReadLong((char*)"Key8", key, keyboard_layout[0][8]);
	keyboard_layout[1][8] = (int16_t)key;

	REG_ReadLong((char*)"Key9", key, keyboard_layout[0][9]);
	keyboard_layout[1][9] = (int16_t)key;

	REG_ReadLong((char*)"Key10", key, keyboard_layout[0][10]);
	keyboard_layout[1][10] = (int16_t)key;

	REG_ReadLong((char*)"Key11", key, keyboard_layout[0][11]);
	keyboard_layout[1][11] = (int16_t)key;

	REG_ReadLong((char*)"Key12", key, keyboard_layout[0][12]);
	keyboard_layout[1][12] = (int16_t)key;

	REG_ReadLong((char*)"Key13", key, keyboard_layout[0][13]);
	keyboard_layout[1][13] = (int16_t)key;

	REG_ReadLong((char*)"Key14", key, keyboard_layout[0][14]);
	keyboard_layout[1][14] = (int16_t)key;

	REG_ReadLong((char*)"Key15", key, keyboard_layout[0][15]);
	keyboard_layout[1][15] = (int16_t)key;

	REG_ReadLong((char*)"Key16", key, keyboard_layout[0][16]);
	keyboard_layout[1][16] = (int16_t)key;

	REG_ReadLong((char*)"Key17", key, keyboard_layout[0][17]);
	keyboard_layout[1][17] = (int16_t)key;

	REG_ReadBool((char*)"UseGamepad", use_gamepad, true);

	REG_ReadLong((char*)"MusicVolume", (uint32_t&)MusicVolume, 80);
	REG_ReadLong((char*)"SFXVolume", (uint32_t&)SFXVolume, 90);
	REG_ReadLong((char*)"ControlMethod", (uint32_t&)ControlMethod, 0);
	REG_ReadLong((char*)"SoundQuality", (uint32_t&)SoundQuality, 1);
	REG_ReadLong((char*)"AutoTarget", (uint32_t&)App.AutoTarget, 1);

	CloseRegistry();
	CheckKeyConflicts();
	fprintf(stderr, "LoadSettings: user layout:");
	for (int32_t dbg_i = 0; dbg_i < 18; dbg_i++)
		fprintf(stderr, " %d", keyboard_layout[1][dbg_i]);
	fprintf(stderr, "\n");
	fflush(stderr);
	return REG_Setup;
}

void SaveSettings() {
	OpenRegistry("Game");
	REG_WriteLong((char*)"Key0", keyboard_layout[1][0]);
	REG_WriteLong((char*)"Key1", keyboard_layout[1][1]);
	REG_WriteLong((char*)"Key2", keyboard_layout[1][2]);
	REG_WriteLong((char*)"Key3", keyboard_layout[1][3]);
	REG_WriteLong((char*)"Key4", keyboard_layout[1][4]);
	REG_WriteLong((char*)"Key5", keyboard_layout[1][5]);
	REG_WriteLong((char*)"Key6", keyboard_layout[1][6]);
	REG_WriteLong((char*)"Key7", keyboard_layout[1][7]);
	REG_WriteLong((char*)"Key8", keyboard_layout[1][8]);
	REG_WriteLong((char*)"Key9", keyboard_layout[1][9]);
	REG_WriteLong((char*)"Key10", keyboard_layout[1][10]);
	REG_WriteLong((char*)"Key11", keyboard_layout[1][11]);
	REG_WriteLong((char*)"Key12", keyboard_layout[1][12]);
	REG_WriteLong((char*)"Key13", keyboard_layout[1][13]);
	REG_WriteLong((char*)"Key14", keyboard_layout[1][14]);
	REG_WriteLong((char*)"Key15", keyboard_layout[1][15]);
	REG_WriteLong((char*)"Key16", keyboard_layout[1][16]);
	REG_WriteLong((char*)"Key17", keyboard_layout[1][17]);
	REG_WriteBool((char*)"UseGamepad", use_gamepad);
	REG_WriteLong((char*)"ControlMethod", ControlMethod);
	REG_WriteLong((char*)"MusicVolume", NGPlayersVolume(0));   // not a level's (log 1307)
	REG_WriteLong((char*)"SFXVolume", NGPlayersVolume(1));
	REG_WriteLong((char*)"SoundQuality", SoundQuality);
	REG_WriteLong((char*)"AutoTarget", App.AutoTarget);
	CloseRegistry();

	OpenRegistry("System");
	REG_WriteLong((char*)"VideoWidth", App.VideoWidth);
	REG_WriteLong((char*)"VideoHeight", App.VideoHeight);
	REG_WriteBool((char*)"Window", (App.dx.Flags & DXF_WINDOWED) != 0);
	REG_WriteBool((char*)"BumpMapping", App.BumpMapping);
	REG_WriteString((char*)"BumpMap", NULL, 0);	// the dead key of older builds: remove the line
	REG_WriteBool((char*)"Filter", App.Filtering);
	CloseRegistry();
}

std::string REG_PeekString(const char* section, const char* key) {
	CSimpleIniA peek;
	peek.SetUnicode();
	if (peek.LoadFile((platform_get_userdata_path() + "config.ini").c_str()) < 0)
		return "";
	const char* value = peek.GetValue(section, key, "");
	return value ? value : "";
}

bool REG_KeyWasCreated() {
	return section_just_created;
}


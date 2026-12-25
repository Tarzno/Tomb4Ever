#include <string>
#include <stdio.h>

extern std::string working_dir_path;

extern std::string game_user_dir_path;
extern std::string savegame_dir_path;
extern std::string screenshots_dir_path;

#ifdef _WIN32
#include <direct.h>
#define PATH_SEPARATOR "\\"
#else
#include <sys/stat.h>
#define PATH_SEPARATOR "/"
#endif

int32_t platform_strcicmp(char const* a, char const* b);
FILE *platform_fopen(const char* filename, const char* mode);
void platform_find_file_with_substring(const char* dir_path, const char* substring, char* found_filename);
int32_t platform_string_ends_with(const char* str, const char* suffix);
void platform_fatal_error(const char* s, ...);
// INFO=json (log 1276): the program only reports what a game folder holds - one line on stdout - and
// ends. No window, no message box, no folder made. Set from the command line before anything is read.
extern bool platform_info_mode;
// LOAD=<slot> (log 1282): the savegame the game starts from - the game manager's "Play from this save".
// -1 = none. The title loads it in its first frame, once; a slot that cannot be loaded leaves the title.
extern int32_t platform_load_slot;
// SETUP (log 1282): the settings window is asked for before the game, as Ctrl held at launch or
// T4P_SETUP=1 ask for it.
extern bool platform_setup_requested;
// `text` as a JSON string, quotes included. Bytes above 0x7F are the game's own (Windows-1252 as
// Latin-1) and are written as \u00XX, so the line is ASCII whatever the script holds.
std::string platform_json_string(const char* text);
void platform_message_box(const char* s, ...);
bool platform_create_directory(const char* path);
std::string platform_get_userdata_path();
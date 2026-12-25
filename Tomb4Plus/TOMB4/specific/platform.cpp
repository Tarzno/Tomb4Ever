#if defined(__APPLE__) || defined(__linux__)
#include <execinfo.h>
#endif
#include "../tomb4/pch.h"
#include "platform.h"
#include "../tomb4/level_facts.h"

#include <string.h>

#ifdef _WIN32
#include <windows.h>
#elif defined(__linux__) || defined(__unix__) || defined(__APPLE__) || defined(_POSIX_VERSION)
#include <dirent.h>
#ifdef __APPLE__
#include <pthread.h>
#endif
#else
#error "Platform not supported"
#endif
#include "cmdline.h"
#include "function_stubs.h"
#include "winmain.h"

std::string userdata_path_dir = "";

std::string working_dir_path;
std::string game_user_dir_path;
std::string savegame_dir_path;
std::string screenshots_dir_path;

size_t count_matching_characters(const char* s1, const char* s2) {
	int32_t count = 0;
	while (*s1 && *s2) {
		// If the first byte is 110xxxxx or 1110xxxx or 11110xxx, it's a multi-byte character
		size_t len = (*s1 & 0xE0) == 0xC0 ? 2 : (*s1 & 0xF0) == 0xE0 ? 3 : (*s1 & 0xF8) == 0xF0 ? 4 : 1;

		if (strncmp(s1, s2, len) == 0) {
			count++;
			s1 += len;
			s2 += len;
		} else {
			break;
		}
	}
	return count;
}

int32_t platform_strcicmp(const char* a, const char* b) {
	for (;; a++, b++) {
		int32_t d = tolower((uint8_t)*a) - tolower((uint8_t)*b);
		if (d != 0 || !*a)
			return d;
	}
}

FILE *platform_fopen(const char *filename, const char *mode) {
#if defined(_WIN32) && defined(UNICODE)
	int32_t len = MultiByteToWideChar(CP_UTF8, 0, filename, -1, NULL, 0);
	wchar_t* wpath = (wchar_t*)SYSTEM_MALLOC(len * sizeof(wchar_t));
	MultiByteToWideChar(CP_UTF8, 0, filename, -1, wpath, len);

	len = MultiByteToWideChar(CP_UTF8, 0, mode, -1, NULL, 0);
	wchar_t* wmode = (wchar_t*)SYSTEM_MALLOC(len * sizeof(wchar_t));
	MultiByteToWideChar(CP_UTF8, 0, mode, -1, wmode, len);

	FILE* file = _wfopen(wpath, wmode);

	SYSTEM_FREE(wpath);
	SYSTEM_FREE(wmode);
#else
	FILE* file = fopen(filename, mode);
#endif

	return file;
}

void platform_find_file_with_substring(const char* dir_path, const char* substring, char* found_filename) {
#ifdef _WIN32
#ifdef UNICODE
	wchar_t wide_substring[128];
	wchar_t wide_dir_path[MAX_PATH];
	MultiByteToWideChar(CP_UTF8, 0, substring, -1, wide_substring, sizeof(wide_substring) / sizeof(wchar_t));
	MultiByteToWideChar(CP_UTF8, 0, dir_path, -1, wide_dir_path, sizeof(wide_substring) / sizeof(wchar_t));

	wchar_t win32_path[MAX_PATH];
	swprintf(win32_path, MAX_PATH, L"%s\\*", wide_dir_path);
	WIN32_FIND_DATAW find_file_data;
#else
	char win32_path[MAX_PATH];
	sprintf(win32_path, "%s\\*", dir_path);
	WIN32_FIND_DATAA find_file_data;
#endif

	HANDLE hFind = FindFirstFile(win32_path, &find_file_data);

	if (hFind == INVALID_HANDLE_VALUE) {
		perror("Error finding file");
		return;
	}

	do {
		if (find_file_data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
			continue; // Skip directories
		}

#ifdef UNICODE
		char cFileName[MAX_PATH];
		WideCharToMultiByte(CP_UTF8, 0, find_file_data.cFileName, -1, cFileName, sizeof(cFileName), NULL, NULL);
#else
		char* cFileName = find_file_data.cFileName;
#endif

		size_t cmp_count = count_matching_characters(substring, cFileName);
		size_t str_len = strlen(substring);

		if (cmp_count >= str_len) {
			size_t filename_length = strlen(cFileName);

			if (filename_length < 256) {
				strcpy(found_filename, cFileName);
				found_filename[filename_length] = '\0';
				break;
			} else {
				Log(1, "Filename %s too long!", cFileName);
				return;
			}
		}
	} while (FindNextFile(hFind, &find_file_data));
	FindClose(hFind);
#elif defined(_POSIX_VERSION)
	DIR* dirp = opendir(dir_path);
	if (dirp == NULL) {
		perror("Error opening directory");
		return;
	}

	struct dirent* dp;
	while ((dp = readdir(dirp)) != NULL) {
		if (dp->d_type == DT_DIR) {
			continue; // Skip directories
		}

		size_t cmp_count = count_matching_characters(substring, dp->d_name);
		size_t str_len = strlen(substring);

		if (cmp_count >= str_len) {
			int32_t filename_length = strlen(dp->d_name);

			if (filename_length < 256) {
				strcpy(found_filename, dp->d_name);
				found_filename[filename_length] = '\0';
				break;
			} else {
				Log(1, "Filename %s too long!", dp->d_name);
				closedir(dirp);
				return;
			}
		}
	}

	closedir(dirp);
#endif
}

int32_t platform_string_ends_with(const char* str, const char* suffix) {
	if (!str || !suffix)
		return 0;
	size_t len_str = strlen(str);
	size_t len_suffix = strlen(suffix);
	if (len_suffix > len_str)
		return 0;
	return strncmp(str + len_str - len_suffix, suffix, len_suffix) == 0;
}

bool platform_info_mode = false;
int32_t platform_load_slot = -1;
int32_t platform_convert_slot = -1;   // CONVERT=<slot>, tomb4/save_convert.h
bool platform_setup_requested = false;

std::string platform_json_string(const char* text) {
	std::string out = "\"";
	for (const uint8_t* p = (const uint8_t*)(text ? text : ""); *p; p++) {
		char esc[8];
		if (*p == '"' || *p == '\\') {
			out += '\\';
			out += (char)*p;
		} else if (*p < 0x20 || *p >= 0x7F) {
			snprintf(esc, sizeof(esc), "\\u%04x", (unsigned)*p);
			out += esc;
		} else {
			out += (char)*p;
		}
	}
	out += '"';
	return out;
}

void platform_fatal_error(const char* s, ...) {
	va_list list;
	char buf[4096];

	va_start(list, s);
	vsnprintf(buf, sizeof(buf) - 2, s, list);
	va_end(list);

	if (platform_info_mode) {
		// The caller is a program reading stdout: the reason as data, and no box.
		printf("T4P_INFO_JSON: {\"info\":1,\"error\":%s}\n", platform_json_string(buf).c_str());
		fflush(stdout);
		exit(1);
	}

	if (T4PFactsRuns()) {   // FACTS= (log 1294): as INFO=json - the reason as data, and no box
		printf("T4P_FACTS: {\"facts\":1,\"error\":%s}\n", platform_json_string(buf).c_str());
		fflush(stdout);
		exit(1);
	}

	strcat(buf, "\n");

	Log(0, "Fatal Error: %s", buf);

	// Also print to stderr so the error is visible when launched from a terminal.
	fprintf(stderr, "Fatal Error: %s", buf);

#if defined(__APPLE__) || defined(__linux__)
	// Name the caller (log 647): a fatal error with no backtrace cost a whole investigation.
	{
		void* frames[32];
		int n = backtrace(frames, 32);
		char** syms = backtrace_symbols(frames, n);
		if (syms) {
			for (int i = 0; i < n; i++) {
				Log(0, "  bt[%d] %s", i, syms[i]);
				fprintf(stderr, "  bt[%d] %s\n", i, syms[i]);
			}
			free(syms);
		}
	}
#endif
	fflush(stderr);

#ifdef __APPLE__
	// AppKit aborts (SIGTRAP) if a window is ordered front off the main
	// thread, and fatal errors are raised from the game thread; the message
	// is already on stderr and in the log, so skip the box there.
	if (pthread_main_np())
#endif
	SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,
	                         "Tomb4Main",
	                         buf,
	                         NULL);

	exit(-1);
}

void platform_message_box(const char* s, ...) {
	va_list list;
	char buf[4096];

	va_start(list, s);
	vsprintf(buf, s, list);
	strcat(buf, "\n");
	va_end(list);

	SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,
	                         "Tomb4Main",
	                         buf,
	                         NULL);
}

bool platform_create_directory(const char* path) {
#if defined(UNICODE) && defined(_WIN32)
	wchar_t tmp[MAX_PATH];
	wchar_t* p = NULL;
	size_t len;

	swprintf(tmp, sizeof(tmp) / sizeof(wchar_t), L"%S", path);
	len = wcslen(tmp);
	if (tmp[len - 1] == *PATH_SEPARATOR) {
		tmp[len - 1] = 0;
	}
	for (p = tmp + 1; *p; p++) {
		if (*p == *PATH_SEPARATOR) {
			*p = 0;
			DWORD attr = GetFileAttributes(tmp);
			if (attr == INVALID_FILE_ATTRIBUTES) {
				int32_t res = _wmkdir(tmp);
				int32_t er = errno;

				if (res != 0 && er != EEXIST) {
					return false;
				}
			}

			if (!(attr & FILE_ATTRIBUTE_DIRECTORY)) {
				int32_t res = _wmkdir(tmp);
				int32_t er = errno;

				if (res != 0 && er != EEXIST) {
					return false;
				}
			}
			*p = *PATH_SEPARATOR;
		}
	}
	if (_wmkdir(tmp) != 0 && errno != EEXIST) {
		return false;
	}
#else
	// 256 bytes until log 1278: a longer path was cut and the cut one made - a savegame folder the
	// player chose ([paths] game_data) can be long.
	char tmp[4096];
	char* p = NULL;
	size_t len;

	if (!path || !path[0] || strlen(path) >= sizeof(tmp))
		return false;
	snprintf(tmp, sizeof(tmp), "%s", path);
	len = strlen(tmp);
	if (tmp[len - 1] == *PATH_SEPARATOR) {
		tmp[len - 1] = 0;
	}
	for (p = tmp + 1; *p; p++) {
		if (*p == *PATH_SEPARATOR) {
			*p = 0;
#ifdef _WIN32
			DWORD attr = GetFileAttributesA(tmp);
			if (attr == INVALID_FILE_ATTRIBUTES) {
				int32_t res = _mkdir(tmp);
				int32_t er = errno;

				if (res != 0 && er != EEXIST) {
					return false;
				}
			}

			if (!(attr & FILE_ATTRIBUTE_DIRECTORY)) {
				int32_t res = _mkdir(tmp);
				int32_t er = errno;

				if (res != 0 && er != EEXIST) {
					return false;
				}
			}
#else
			struct stat st;
			if (stat(tmp, &st) != 0) {
				if (mkdir(tmp, S_IRWXU) != 0 && errno != EEXIST) {
					return false;
				}
			} else if (!S_ISDIR(st.st_mode)) {
				if (mkdir(tmp, S_IRWXU) != 0 && errno != EEXIST) {
					return false;
				}
			}
#endif
			*p = *PATH_SEPARATOR;
		}
	}
#ifdef _WIN32
	if (_mkdir(tmp) != 0 && errno != EEXIST) {
		return false;
	}
#else
	if (mkdir(tmp, S_IRWXU) != 0 && errno != EEXIST) {
		return false;
	}
#endif
#endif
	return true;
}

std::string platform_get_userdata_path() {
	if (userdata_path_dir.empty()) {
		FILE *portable_file = fopen("portable.txt", "r");
		if (portable_file) {
			fclose(portable_file);
			userdata_path_dir = ".";
			userdata_path_dir += PATH_SEPARATOR;
		} else {
			userdata_path_dir = SDL_GetPrefPath("", "Tomb4Ever");
		}
	}

	return userdata_path_dir;
}
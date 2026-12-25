#include "../../tomb4/pch.h"
#include "../../specific/platform.h"

#include "trepsave.h"
#include "furr.h"
#include "../../tomb4/tomb4plus/t4plus_weather.h"

// Two forms of trepsave.N, told apart by their size:
//  * the exe's own: TREP's block as it stands in memory, 0x3000 bytes, the one-shot flag of flipeffect n at byte
//    n - 47 (0xC41850 writes it, 0xC418D0 reads it). Read for every TREP game - a Windows file is one -, written
//    for T4Larson's games (log 1299), whose scripts keep weapons and counters in it;
//  * the port's first one, which Tomb Raider Redux and Himalayan Mysteries keep: 16 bytes short, the flags by
//    flipeffect number, of the rest only the bar and the weather.
#define TREPSAVE_BUFFER_SIZE 0x2ff0
#define TREPSAVE_EXE_SIZE 0x3000
#define TREPSAVE_FLAGS 512   // the first form's

void S_TREPLoadgame(int32_t slot_num) {
	size_t bytes_read = 0;

	char buffer[TREPSAVE_EXE_SIZE];
	memset(buffer, 0x00, sizeof(buffer));

	sprintf(buffer, "trepsave.%d", slot_num);

	std::string full_path = savegame_dir_path + buffer;

	FILE* file = platform_fopen(full_path.c_str(), "rb");

	furr_clear_oneshot_buffer();
	TrepBlockRawFromSave(nullptr, 0);
	t4p_rain_type = T4P_WEATHER_DISABLED;
	t4p_snow_type = T4P_WEATHER_DISABLED;
	trep_weather = 0;
	trep_bar_value = TREP_BAR_FULL;
	trep_bar_on = 0;

	if (file) {
		memset(buffer, 0x00, sizeof(buffer));
		bytes_read = fread(buffer, 1, TREPSAVE_EXE_SIZE, file);
		if (bytes_read == TREPSAVE_BUFFER_SIZE || bytes_read == TREPSAVE_EXE_SIZE) {
			if (bytes_read == TREPSAVE_EXE_SIZE)
				memcpy(furr_oneshot_buffer + FIRST_FURR_FLIPEFFECT, buffer, FURR_ONESHOT_END - FIRST_FURR_FLIPEFFECT);
			else
				memcpy(furr_oneshot_buffer, buffer, TREPSAVE_FLAGS);
			TrepBlockRawFromSave((const uint8_t *)buffer, bytes_read);

			// The bar (log 785): value at +0x210, on flag at +0x214 - the exe's
			// own offsets. A file written before that holds zeros there, and
			// "0, off" would be an empty bar: such a file gets a full one.
			int32_t bar = 0;
			memcpy(&bar, buffer + 0x210, sizeof(int32_t));
			trep_bar_on = buffer[0x214] == 1;
			trep_bar_value = ((bar > 0 && bar <= TREP_BAR_FULL) || trep_bar_on) ? bar : TREP_BAR_FULL;

			int8_t weather = 0;
			memcpy(&weather, buffer + 0x270, sizeof(int8_t));
			trep_weather = (weather >= 1 && weather <= 3) ? (uint8_t)weather : 0;
			switch (weather) {
				case 1:
					t4p_rain_type = T4P_WEATHER_ENABLED_ALL_OUTSIDE;
					t4p_snow_type = T4P_WEATHER_DISABLED;
					break;
				case 2:
					t4p_rain_type = T4P_WEATHER_DISABLED;
					t4p_snow_type = T4P_WEATHER_ENABLED_ALL_OUTSIDE;
					break;
				case 3:
					t4p_rain_type = T4P_WEATHER_ENABLED_ALL_OUTSIDE;
					t4p_snow_type = T4P_WEATHER_ENABLED_ALL_OUTSIDE;
					break;
				default:
					t4p_rain_type = T4P_WEATHER_DISABLED;
					t4p_snow_type = T4P_WEATHER_DISABLED;
					break;
			}
		}
		fclose(file);

		return;
	}
}

void S_TREPSavegame(int32_t slot_num) {
	char name[32];

	snprintf(name, sizeof(name), "trepsave.%d", slot_num);
	S_TREPSavegameAs(name);
}

void S_TREPSavegameAs(const char* name) {
	size_t bytes_written = 0;

	char buffer[TREPSAVE_EXE_SIZE];
	memset(buffer, 0x00, sizeof(buffer));

	std::string full_path = savegame_dir_path + name;

	FILE* file = platform_fopen(full_path.c_str(), "wb");
	if (file && furr_saves_exe_layout()) {
		TrepBlockToSave((uint8_t *)buffer, TREPSAVE_EXE_SIZE);
		fwrite(buffer, 1, TREPSAVE_EXE_SIZE, file);
		fclose(file);
		return;
	}
	if (file) {
		memcpy(buffer, furr_oneshot_buffer, TREPSAVE_FLAGS);

		int8_t weather = 0;
		if (t4p_rain_type == T4P_WEATHER_ENABLED_ALL_OUTSIDE) {
			weather += 1;
		}
		if (t4p_snow_type == T4P_WEATHER_ENABLED_ALL_OUTSIDE) {
			weather += 2;
		}

		memcpy(buffer + 0x270, &weather, sizeof(int8_t));
		memcpy(buffer + 0x210, &trep_bar_value, sizeof(int32_t));
		buffer[0x214] = (char)trep_bar_on;

		bytes_written = fwrite(buffer, 1, TREPSAVE_BUFFER_SIZE, file);

		fclose(file);
	}
}
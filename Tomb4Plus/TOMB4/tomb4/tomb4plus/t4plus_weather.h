#pragma once

enum T4POverrideFogMode {
	T4P_FOG_DEFAULT,
	T4P_FOG_FORCE_VOLUMETRIC,
	T4P_FOG_FORCE_DISTANT
};

extern T4POverrideFogMode t4_override_fog_mode;

enum T4PWeatherType {
	T4P_WEATHER_DISABLED,
	T4P_WEATHER_ENABLED_IN_SPECIFIC_ROOMS,
	T4P_WEATHER_ENABLED_ALL_OUTSIDE
};

extern T4PWeatherType t4p_rain_type; // TRLE
extern T4PWeatherType t4p_snow_type; // TRLE

extern int32_t rain_outside; // TRLE
extern int32_t snow_outside; // TRLE

// TRLE - Weather effects
extern void InitWeatherFX();
bool NGRainWetsLara(int32_t room_number);   // Customize=CUST_RAIN, FR_ADD_DRIPS_TO_LARA (log 800)
// TRNG's weather (log 838): flipeffect 117 / savegame chunk 0x801D, flipeffect
// 361, and the snow's own "a horizon room is behind a door" (set in draw.cpp).
bool NGWeatherSetRoomIntensity(int32_t room_number, int32_t intensity);
void NGWeatherRoomIntensityChanged();
bool NGWeatherPresetFromRoom(int32_t room_number);
extern int32_t ng_snow_horizon_seen;
extern void ClearWeatherFX();
extern void DoWeather();

// The weather of a game with the "tomo" weather flipeffect in its effects.bin
// (the manifest's `tomo_enable_weather_flipeffect`; The Quest of Gold) - log 784.
// The original keeps ONE byte (0xC92F08): 0 nothing yet, 1 rain, 2 snow, 3 off.
// It is set by the flipeffect, survives a level change, is cleared at the title
// and travels in the savegame: the exe writes 0xF0 bytes from 0xC92F00 behind
// the 15954 classic ones, the weather at +8.
bool T4PlusTomoWeatherActive();
void T4PlusTomoWeatherSet(int32_t value);      // the flipeffect: 1, 2 or 3; anything else is ignored
void T4PlusTomoWeatherClear();                 // the title
void T4PlusTomoWeatherApply();                 // the byte -> rain / snow type; after every weather reset
int32_t T4PlusTomoWeatherGet();
// The save file. `stamp` puts the byte into the unused tail of the savegame
// buffer (ours is larger than tomb4's and the original never reads that far);
// `read` takes it from there, or from where the Windows exe wrote it when the
// file has exactly the original's size.
struct LEGACY_SAVEGAME_INFO;
void T4PlusTomoWeatherStamp(LEGACY_SAVEGAME_INFO *save, int32_t buffer_bytes_used);
void T4PlusTomoWeatherRead(const LEGACY_SAVEGAME_INFO *save, long classic_struct_size);
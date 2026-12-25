#include "../../tomb4/pch.h"

#include "../../global/types.h"
#include "../../game/control.h"
#include "../../game/lara.h"
#include "../../game/camera.h"
#include "../../specific/file.h"
#include "../../game/objects.h"
#include "../../game/effect2.h"
#include "../../game/tomb4fx.h"
#include "../../specific/function_table.h"
#include "../../specific/function_stubs.h"
#include "../../specific/gamemain.h"
#include "../../specific/3dmath.h"
#include "../../specific/output.h"

#include "t4plus_weather.h"
#include "../../game/trng/trng_script_parser.h"
#include "../../game/trng/trng.h"
#include "../../game/trng/trng_flep_patches.h"
#include "../../game/trep/furr.h"
#include "../mod_config.h"
#include "../../game/control.h"
#include "../../game/gameflow.h"
#include "t4plus_objects.h"
#include "../../game/draw.h"       // outside
#include "../../game/sound.h"
#include "../../specific/dxsound.h"

// T4Plus - weather effects

T4POverrideFogMode t4_override_fog_mode = T4P_FOG_DEFAULT;

T4PWeatherType t4p_rain_type = T4P_WEATHER_DISABLED;
T4PWeatherType t4p_snow_type = T4P_WEATHER_DISABLED;

int32_t rain_outside = 0;
int32_t snow_outside = 0;

#define PERCIPITATION_ARRAY_SIZE 0x1a00   // TRNG's largest pool (6656, the cap at 0x100adec2); TREP runs 2500 (log 785)

static RAINDROPS Rain[PERCIPITATION_ARRAY_SIZE];
static SNOWFLAKE Snow[PERCIPITATION_ARRAY_SIZE];
static int16_t rain_count = 0;
static int16_t snow_count = 0;
static int16_t max_rain = 0;
static int16_t max_snow = 0;

// ---- TRNG's rain numbers (log 800) ----
// TRNG's rain is this same TR5 routine with its constants turned into
// variables (DLL 1.3.0.7, 0x100ae2a4): the size of the drop pool (Max_Rain,
// 0x800 on a hardware device), the new drops a frame (Min_Rain, 0x80), the
// splashes per drop, the clip margin (Float4), the three brightness factors
// (Float1 / Float8 / Float16) and the drop's WIDTH in pixels (Float2) - TRNG
// draws a drop as a quad that wide, not as a line (0x100ae079).
// Customize=CUST_RAIN sets the level's block; entering a ROOM_RAIN room with
// another intensity (level chunk 0x8009) recomputes the live numbers, and
// only a value still at its default follows the room (0x100addbc).
struct NGRainBlock {
	int32_t max, min, splash;
	float f1, f2, f4, f8, f16;
};
static NGRainBlock ng_rain;            // the level's block (TRNG: 0x10377d46)
static bool ng_rain_dirty = true;      // level start: build the block and the live numbers
static int32_t ng_rain_last_room = -1;
static int32_t ng_rain_last_intensity = -1;
// The SNOW's block (TRNG: 0x10377d72): the flake pool and the new flakes a
// frame as the level started with them (0x800 / 0x80 on a hardware device),
// and the camera's last snow room and its intensity. In a ROOM_SNOW room the
// live numbers become a quarter of the block's times (intensity + 1)
// (0x100adf82) - 512 / 32 for intensity 0, the full 2048 / 128 for 3; until the
// camera's target has been in such a room the level snows with the full pool.
static int32_t ng_snow_block_max = 0x800, ng_snow_block_min = 0x80;
static int32_t ng_snow_last_room = -1;
static int32_t ng_snow_last_intensity = -1;
// TRNG's own "a room with the horizon is behind one of the doors that were
// looked at" (TestOrizzonteVisibile 0x103df417: numeric patch 0x0A clears it
// where DrawRooms starts, 0x0B sets it in GetRoomBounds' door loop). It is the
// only thing new flakes ask for; the rain asks tomb4's `outside` instead.
int32_t ng_snow_horizon_seen = 0;
static uint16_t ng_rain_flags = 0;     // CUST_RAIN's FR_ word (block +0x20; 0 without a record)
static int32_t ng_rain_sound = -1;     // CUST_RAIN's last word (block +0x22)
static int32_t rain_splash = 1;
static float rain_width = 0.0F;        // 0 = the stock line (every game that is not TRNG)
static float rain_margin = 4.0F;
static float rain_f1 = 1.0F, rain_f8 = 8.0F, rain_f16 = 16.0F;

// FR_ADD_DRIPS_TO_LARA: TRNG treats a part of Lara that is in an open-air room
// where it rains as under water, for the wetness only (hooks at 0x100d8b40 and
// 0x100d8bfb of 1.3.0.7): she is soaked there and drips once she is out of it.
bool NGRainWetsLara(int32_t room_number) {
	if (!ng_script_is_trng || t4p_rain_type == T4P_WEATHER_DISABLED || room_number < 0 || room_number >= number_rooms)
		return false;
	const int16_t *c = NGCustRain(gfCurrentLevel);
	if (!c || c[0] == -1 || !(c[0] & 2) || !(room[room_number].flags & ROOM_NOT_INSIDE))
		return false;
	return t4p_rain_type == T4P_WEATHER_ENABLED_ALL_OUTSIDE || (room[room_number].flags & ROOM_RAIN);
}

static void NGRainSetPool(int32_t max, int32_t min) {
	max = (int16_t)max;   // TRNG keeps both as signed words; a negative pool draws nothing
	min = (int16_t)min;
	if (max > 0x1a00)
		max = 0x1a00;
	if (max > PERCIPITATION_ARRAY_SIZE) {
		Log(1, "NGRain: a pool of %d drops is cut to this engine's %d", max, PERCIPITATION_ARRAY_SIZE);
		max = PERCIPITATION_ARRAY_SIZE;
	}
	rain_count = (int16_t)(max < 0 ? 0 : max);
	max_rain = (int16_t)(min < 0 ? 0 : min);
}

static void NGSnowSetPool(int32_t max, int32_t min) {
	max = (int16_t)max;   // signed words in TRNG, as the rain's
	min = (int16_t)min;
	if (max > 0x1a00)
		max = 0x1a00;
	if (max > PERCIPITATION_ARRAY_SIZE) {
		Log(1, "NGSnow: a pool of %d flakes is cut to this engine's %d", max, PERCIPITATION_ARRAY_SIZE);
		max = PERCIPITATION_ARRAY_SIZE;
	}
	snow_count = (int16_t)(max < 0 ? 0 : max);
	max_snow = (int16_t)(min < 0 ? 0 : min);
}

// TRNG's weather, as opposed to the "tomo" and the TREP one.
static bool NGWeather() {
	return ng_script_is_trng && !T4PlusTomoWeatherActive();
}

// The weather of the hand-patched exes (log 839): The Quest of Gold's ("tomo",
// effects.bin +0x2C00 rain, +0x3A00 snow) and TREP's (Tomb Raider Redux and
// Himalayan Mysteries, exe 0xC43F70 / 0xC44B60) are one routine - TR5's - in two
// copies that differ in three bytes. Against the routine this engine inherited:
// new drops and flakes ask tomb4's `outside` alone; a drop falls 24..27 units
// an eighth-frame whatever the window's size; its tail is offset by twice the
// wind; it is a quad 1.875 pixels wide (the float at exe 0x4A731C); both ends
// take the brightness factor 8, the head with red | 0x14 (TREP adds 12 first);
// a drop on water makes the routine's own grey splash, not a ripple; TREP's
// snow flake is white (255) where TR5's and the Quest's is 130.
enum { WEATHER_UPSTREAM, WEATHER_TRNG, WEATHER_TOMO, WEATHER_TREP };
static int32_t WeatherKind() {
	if (T4PlusTomoWeatherActive())
		return WEATHER_TOMO;
	if (ng_script_is_trng)
		return WEATHER_TRNG;
	if (get_game_mod_global_info()->trep_using_extended_saves)
		return WEATHER_TREP;
	return WEATHER_UPSTREAM;
}

// The splash of those two copies (effects.bin +0x33C0, exe 0xC44730): tomb4's
// TriggerSmallSplash with a fixed grey, a slightly stronger kick, and in TREP's
// copy a life of 30 instead of 24.
static void PatchedExeRainSplash(int32_t x, int32_t y, int32_t z, int32_t num, int32_t life) {
	while (num > 0) {
		SPARKS *sptr = &spark[GetFreeSpark()];
		sptr->On = 1;
		sptr->sR = sptr->sG = sptr->sB = 64;
		sptr->dR = sptr->dG = sptr->dB = 32;
		sptr->ColFadeSpeed = 4;
		sptr->FadeToBlack = 8;
		sptr->sLife = 24;
		sptr->Life = (uint8_t)life;
		sptr->TransType = 2;
		const int32_t ang = GetRandomControl() & 0xFFF;
		sptr->Zvel = rcossin_tbl[(ang << 1) + 1] >> 5;
		sptr->Yvel = (int16_t)(-656 - (GetRandomControl() & 0xFF));
		sptr->Xvel = -rcossin_tbl[ang << 1] >> 5;
		sptr->x = x + (sptr->Xvel >> 3);
		sptr->Friction = 5;
		sptr->Flags = SF_NONE;
		sptr->y = y - (sptr->Yvel >> 5);
		sptr->z = z + (sptr->Zvel >> 3);
		sptr->MaxYvel = 0;
		sptr->Gravity = (GetRandomControl() & 0xF) + 64;
		num--;
	}
}

static void NGRainTrace(const char *what) {
	if (T4P_GETENV("T4P_DEBUG_RAIN")) {
		fprintf(stderr, "RAIN: %s level=%d room=%d intensity=%d pool=%d new/frame=%d splash=%d width=%g margin=%g f1=%g f8=%g f16=%g flags=%#x sound=%d\n", what,
		        (int)gfCurrentLevel, ng_rain_last_room, ng_rain_last_intensity, rain_count, max_rain, rain_splash, rain_width, rain_margin, rain_f1, rain_f8,
		        rain_f16, ng_rain_flags, ng_rain_sound);
		fflush(stderr);
	}
}

static void NGSnowTrace(const char *what) {
	if (T4P_GETENV("T4P_DEBUG_SNOW")) {
		fprintf(stderr, "SNOW: %s level=%d room=%d intensity=%d pool=%d new/frame=%d\n", what, (int)gfCurrentLevel, ng_snow_last_room,
		        ng_snow_last_intensity, snow_count, max_snow);
		fflush(stderr);
	}
}

static void NGRainLevelStart() {
	ng_rain = { 0x800, 0x80, 1, 1.0F, 2.0F, 4.0F, 8.0F, 16.0F };
	ng_rain_flags = 0;
	ng_rain_sound = -1;
	if (const int16_t *c = NGCustRain(gfCurrentLevel)) {
		if (c[0] != -1) ng_rain_flags = (uint16_t)c[0];
		// The sound is taken only with FR_PLAY_SFX (case 37 at 0x1006bf24).
		if ((ng_rain_flags & 1) && c[9] != -1) ng_rain_sound = (uint16_t)c[9];
		if (c[1] != -1) ng_rain.f2 = (float)c[1];
		if (c[2] != -1) ng_rain.splash = c[2];
		if (c[3] != -1) ng_rain.max = (uint16_t)c[3];
		if (c[4] != -1) ng_rain.min = (uint16_t)c[4];
		if (c[5] != -1) ng_rain.f1 = (float)c[5];
		if (c[6] != -1) ng_rain.f4 = (float)c[6];
		if (c[7] != -1) ng_rain.f8 = (float)c[7];
		if (c[8] != -1) ng_rain.f16 = (float)c[8];
	}
	// T4P_DEBUG_RAIN_SFX=<sound id>: as if the level's CUST_RAIN had FR_PLAY_SFX with that sound.
	if (const char *sfx = T4P_GETENV("T4P_DEBUG_RAIN_SFX")) {
		ng_rain_flags |= 1;
		ng_rain_sound = atoi(sfx);
	}
	NGRainSetPool(ng_rain.max, ng_rain.min);
	rain_splash = ng_rain.splash;
	rain_width = ng_rain.f2;
	rain_margin = ng_rain.f4;
	rain_f1 = ng_rain.f1;
	rain_f8 = ng_rain.f8;
	rain_f16 = ng_rain.f16;
	ng_rain_last_room = ng_rain_last_intensity = -1;
	NGRainTrace("level start");

	// The snow (0x100add5f, 0x100adc93): the full pool, no room seen yet.
	ng_snow_block_max = 0x800;
	ng_snow_block_min = 0x80;
	ng_snow_last_room = ng_snow_last_intensity = -1;
	NGSnowSetPool(ng_snow_block_max, ng_snow_block_min);
	NGSnowTrace("level start");
}

// 0x100adf82: the camera's target is in a ROOM_SNOW room that is not a rain room.
static void NGSnowRoomUpdate(int32_t rn) {
	if (rn == ng_snow_last_room)
		return;
	ng_snow_last_room = rn;
	const int32_t intensity = rn < NG_ROOM_WATER_INTENSITY_SIZE ? ng_room_water_intensity[rn] : 0;
	if (intensity == ng_snow_last_intensity)
		return;
	ng_snow_last_intensity = intensity;
	NGSnowSetPool((ng_snow_block_max / 4) * (intensity + 1), (ng_snow_block_min / 4) * (intensity + 1));
	NGSnowTrace("room");
}

// 0x100addbc, once a frame with the camera's target room while it rains or
// snows - and from flipeffect 361 with the room the trigger names.
static void NGRainRoomUpdate(int32_t rn) {
	static const float width_by_intensity[4] = { 1.5F, 2.5F, 3.5F, 5.0F };   // DLL 0x10169e80
	if (rn < 0 || rn >= number_rooms)
		return;
	if (!(room[rn].flags & ROOM_RAIN)) {
		if (room[rn].flags & ROOM_SNOW)
			NGSnowRoomUpdate(rn);
		return;
	}
	if (rn == ng_rain_last_room)
		return;
	ng_rain_last_room = rn;
	const int32_t intensity = rn < NG_ROOM_WATER_INTENSITY_SIZE ? ng_room_water_intensity[rn] : 0;
	if (intensity == ng_rain_last_intensity)
		return;
	ng_rain_last_intensity = intensity;
	NGRainSetPool(ng_rain.max == 0x800 ? (0x800 / 4) * (intensity + 2) : ng_rain.max, ng_rain.min == 0x80 ? (0x80 / 4) * (intensity + 2) : ng_rain.min);
	rain_splash = ng_rain.splash;   // the DLL's table for a default of 1 is 1, 1, 1, 1
	rain_width = ng_rain.f2 == 2.0F ? width_by_intensity[intensity & 3] : ng_rain.f2;
	NGRainTrace("room");
}

static void NGWeatherLevelStartIfDue() {
	if (ng_rain_dirty) {
		ng_rain_dirty = false;
		NGRainLevelStart();
	}
}

// Flipeffect 117 (0x1009f96a): the room's intensity byte, and both "last room"
// marks cleared so that the camera's room is looked at again on the next frame.
// Savegame chunk 0x801D restores the bytes and clears the marks the same way.
void NGWeatherRoomIntensityChanged() {
	ng_rain_last_room = -1;
	ng_snow_last_room = -1;
}

bool NGWeatherSetRoomIntensity(int32_t room_number, int32_t intensity) {
	if (room_number < 0 || room_number >= number_rooms || room_number >= NG_ROOM_WATER_INTENSITY_SIZE)
		return false;
	ng_room_water_intensity[room_number] = (uint8_t)intensity;
	NGWeatherRoomIntensityChanged();
	if (T4P_GETENV("T4P_DEBUG_RAIN") || T4P_GETENV("T4P_DEBUG_SNOW")) {
		fprintf(stderr, "WEATHER: room %d intensity <- %d (flipeffect 117)\n", room_number, intensity);
		fflush(stderr);
	}
	return true;
}

// Flipeffect 361 (0x100a6c62): the frame's room test, run once as if the
// camera's target were in the named room.
bool NGWeatherPresetFromRoom(int32_t room_number) {
	if (!NGWeather() || room_number < 0 || room_number >= number_rooms)
		return false;
	NGWeatherLevelStartIfDue();
	NGRainRoomUpdate(room_number);
	return true;
}

// ---- The "tomo" weather byte (log 784; see the header) ----
static uint8_t tomo_weather;

bool T4PlusTomoWeatherActive() {
	return game_mod_config.global_info.tomo_enable_weather_flipeffect;
}

int32_t T4PlusTomoWeatherGet() {
	return tomo_weather;
}

void T4PlusTomoWeatherApply() {
	if (!T4PlusTomoWeatherActive())
		return;
	t4p_rain_type = tomo_weather == 1 ? T4P_WEATHER_ENABLED_ALL_OUTSIDE : T4P_WEATHER_DISABLED;
	t4p_snow_type = tomo_weather == 2 ? T4P_WEATHER_ENABLED_ALL_OUTSIDE : T4P_WEATHER_DISABLED;
}

void T4PlusTomoWeatherSet(int32_t value) {
	if (value < 1 || value > 3)
		return;
	if (T4P_GETENV("T4P_DEBUG_TOMO_WEATHER") && tomo_weather != value) {
		fprintf(stderr, "TOMO_WEATHER: gc=%u level=%d %d -> %d (1 rain, 2 snow, 3 off)\n", (uint32_t)GlobalCounter, gfCurrentLevel,
		        (int32_t)tomo_weather, value);
		fflush(stderr);
	}
	tomo_weather = (uint8_t)value;
	T4PlusTomoWeatherApply();
}

void T4PlusTomoWeatherClear() {
	tomo_weather = 0;
	T4PlusTomoWeatherApply();
}

// Eight bytes at the very end of the savegame buffer.
#define TOMO_WEATHER_TAG_SIZE 8
static const char tomo_weather_tag[4] = { 'T', '4', 'P', 'w' };
// tomb4's savegame struct is 0x3DFB bytes; the original's weather block follows it.
#define STOCK_SAVEGAME_STRUCT_SIZE 0x3DFB
#define TOMO_WEATHER_BLOCK_SIZE 0xF0
#define TOMO_WEATHER_BLOCK_OFFSET 8

void T4PlusTomoWeatherStamp(LEGACY_SAVEGAME_INFO *save, int32_t buffer_bytes_used) {
	if (!T4PlusTomoWeatherActive() || buffer_bytes_used > SAVEGAME_BUFFER_SIZE - TOMO_WEATHER_TAG_SIZE)
		return;
	char *tag = save->buffer + SAVEGAME_BUFFER_SIZE - TOMO_WEATHER_TAG_SIZE;
	memset(tag, 0, TOMO_WEATHER_TAG_SIZE);
	memcpy(tag, tomo_weather_tag, sizeof(tomo_weather_tag));
	tag[4] = (char)tomo_weather;
}

void T4PlusTomoWeatherRead(const LEGACY_SAVEGAME_INFO *save, long classic_struct_size) {
	if (!T4PlusTomoWeatherActive())
		return;

	int32_t value = 0;
	const char *source = "none in the file";
	const char *tag = save->buffer + SAVEGAME_BUFFER_SIZE - TOMO_WEATHER_TAG_SIZE;
	if (memcmp(tag, tomo_weather_tag, sizeof(tomo_weather_tag)) == 0) {
		value = (uint8_t)tag[4];
		source = "this engine's tag";
	} else if (classic_struct_size == STOCK_SAVEGAME_STRUCT_SIZE + TOMO_WEATHER_BLOCK_SIZE) {
		// A save written by the game's own exe: the block sits right behind
		// tomb4's struct, which is inside our larger buffer.
		value = ((const uint8_t *)save)[STOCK_SAVEGAME_STRUCT_SIZE + TOMO_WEATHER_BLOCK_OFFSET];
		source = "the original's block";
	}
	tomo_weather = value >= 1 && value <= 3 ? (uint8_t)value : 0;
	T4PlusTomoWeatherApply();
	if (T4P_GETENV("T4P_DEBUG_TOMO_WEATHER")) {
		fprintf(stderr, "TOMO_WEATHER: loaded %d from %s (classic struct %ld bytes)\n", (int32_t)tomo_weather, source, classic_struct_size);
		fflush(stderr);
	}
}

void InitWeatherFX() {
	t4p_rain_type = T4P_WEATHER_DISABLED;
	t4p_snow_type = T4P_WEATHER_DISABLED;

	rain_outside = 0;
	snow_outside = 0;

	// The "tomo" weather is TR5's routine with TR5's numbers for a hardware
	// renderer (effects.bin +0x3979: 2048 flakes or drops, 128 new ones a
	// frame); the rest keep what this port has always used.
	if (T4PlusTomoWeatherActive()) {
		snow_count = rain_count = 2048;
		max_snow = max_rain = 128;
	} else if (!ng_script_is_trng && get_game_mod_global_info()->trep_using_extended_saves) {
		// TREP's weather (AoD Redux, Himalayan Mysteries; exe 0x4752C7 ->
		// 0xC43ED0 on a hardware device, log 785): 2500 and 160 new a frame.
		snow_count = rain_count = 2500;
		max_snow = max_rain = 160;
	} else {
		// A TRNG game's RAIN numbers are set when the rain first runs (NGRainLevelStart).
		ng_rain_dirty = true;
		rain_width = 0.0F;
		rain_splash = 1;
		rain_margin = 4.0F;
		rain_f1 = 1.0F;
		rain_f8 = 8.0F;
		rain_f16 = 16.0F;
		snow_count = rain_count = 1024;
		max_snow = max_rain = 64;
	}

	// ...and its state is not a level's: this reset runs at every level start
	// and load, the byte decides what the weather is afterwards.
	T4PlusTomoWeatherApply();
	TrepWeatherApply();   // the same for TREP's weather byte (log 785)
}

void ClearWeatherFX() {
	for (int32_t i = 0; i < PERCIPITATION_ARRAY_SIZE; i++) {
		Rain[i].x = 0;
		Snow[i].x = 0;
	}
}

void DoRain() {
	RAINDROPS* rptr;
	ROOM_INFO* r;
	FLOOR_INFO* floor;
	GFXTLVERTEX v[2];
	TEXTURESTRUCT tex;
	int16_t* clip;
	float ctop, cbottom, cright, cleft, zv, fx, fy, fz, mx, my, mz;
	int32_t num_alive, rad, angle, rnd, x, z, x_size, y_size, c;
	int16_t room_number, clipFlag;

	num_alive = 0;

	// TRNG's routine (0x100ae2a4) runs whenever the level's rain is on and makes
	// new drops while tomb4's `outside` is set, i.e. while a room with the
	// horizon is among the drawn ones; which rooms it rains in is asked per drop.
	const int32_t kind = WeatherKind();
	const bool ngw = kind == WEATHER_TRNG;
	const bool exe = kind == WEATHER_TOMO || kind == WEATHER_TREP;   // the hand-patched exes' copy
	const bool make_drops = (ngw || exe) ? outside != 0 : rain_outside != 0;

	for (int32_t i = 0; i < rain_count; i++) {
		rptr = &Rain[i];

		if (make_drops && !rptr->x && num_alive < max_rain) {
			num_alive++;
			rad = GetRandomDraw() & DEGREES_TO_ROTATION(45) + 1;
			angle = GetRandomDraw() & DEGREES_TO_ROTATION(45);
			rptr->x = camera.pos.x + (rad * rcossin_tbl[angle] >> (W2V_SHIFT - 2));
			rptr->y = camera.pos.y + -BLOCK_SIZE - (GetRandomDraw() & 0x7FF);
			rptr->z = camera.pos.z + (rad * rcossin_tbl[angle + 1] >> (W2V_SHIFT - 2));

			if (t4p_rain_type == T4P_WEATHER_DISABLED) {
				rptr->x = 0;
				continue;
			}

			if (ngw) {
				// 0x100ae361: only "which room is this point in" is taken from
				// IsRoomOutside (a point in a wall of the room's box counts);
				// the room must be open-air and not water.
				IsRoomOutsideNo = -1;
				IsRoomOutside(rptr->x, rptr->y, rptr->z);
				if (IsRoomOutsideNo == -1 || (room[IsRoomOutsideNo].flags & ROOM_UNDERWATER) || !(room[IsRoomOutsideNo].flags & ROOM_NOT_INSIDE)) {
					rptr->x = 0;
					continue;
				}
			} else {
				if (IsRoomOutside(rptr->x, rptr->y, rptr->z) < 0) {
					rptr->x = 0;
					continue;
				}

				if (room[IsRoomOutsideNo].flags & ROOM_UNDERWATER) {
					rptr->x = 0;
					continue;
				}
			}

			if (!(room[IsRoomOutsideNo].flags & ROOM_RAIN) && t4p_rain_type == T4P_WEATHER_ENABLED_IN_SPECIFIC_ROOMS) {
				rptr->x = 0;
				continue;
			}

			rptr->xv = (GetRandomDraw() & 7) - 4;
			// TRNG: 24..27 world units an eighth of a frame, whatever the window's size.
			rptr->yv = uint8_t((GetRandomDraw() & 3) + ((ngw || exe) ? 24 : GetFixedScale(8)));
			rptr->zv = (GetRandomDraw() & 7) - 4;
			rptr->room_number = IsRoomOutsideNo;
			rptr->life = 64 - rptr->yv;
		}

		if (rptr->x) {
			if (rptr->life > 240 || abs(CamPos.x - rptr->x) > 6000 || abs(CamPos.z - rptr->z) > 6000) {
				rptr->x = 0;
				continue;
			}

			rptr->x += rptr->xv + 4 * SmokeWindX;
			rptr->y += rptr->yv << 3;
			rptr->z += rptr->zv + (ngw ? 2 : 4) * SmokeWindZ;   // TRNG: twice the wind along z, four times along x (0x100ae496)
			r = &room[rptr->room_number];
			x = r->x + BLOCK_SIZE;
			z = r->z + BLOCK_SIZE;
			x_size = r->x_size - 1;
			y_size = r->y_size - 1;

			if (rptr->y <= r->maxceiling || rptr->y >= r->minfloor || rptr->z <= z ||
			        rptr->z >= r->z + (x_size << 10) || rptr->x <= x || rptr->x >= r->x + (y_size << 10)) {
				room_number = rptr->room_number;
				floor = GetFloor(rptr->x, rptr->y, rptr->z, &room_number);

				if (ngw) {
					// 0x100ae50a. The drop left its room's box. Still the same room: it
					// has landed. Another room: it goes on only into an open-air room
					// that is not water and where it rains; otherwise it ends here.
					const bool landed = room_number == rptr->room_number;
					const int32_t new_flags = room[room_number].flags;
					if (!landed && !(new_flags & ROOM_UNDERWATER) && (new_flags & ROOM_NOT_INSIDE) &&
					        (t4p_rain_type == T4P_WEATHER_ENABLED_ALL_OUTSIDE || (new_flags & ROOM_RAIN))) {
						rptr->room_number = room_number;
					} else {
						int32_t splash_y = rptr->y;
						if (landed) {
							// TRNG puts the splash at the drop's own height, which is under the
							// ground wherever the floor is higher than the room's lowest point;
							// its FR_CORRECT_SPRINKLERS asks the floor instead (0x100ae04f). The
							// manual calls the first a bug, so this engine always asks the floor.
							splash_y = GetHeight(floor, rptr->x, r->minfloor, rptr->z);
						}
						TriggerSmallSplash(rptr->x, splash_y, rptr->z, rain_splash);

						// FR_PLAY_SFX: the sound at a drop that landed, while sound channel 0 is free.
						if (landed && (ng_rain_flags & 1) && ng_rain_sound >= 0 && !S_SoundSampleIsPlayingOnChannel(0)) {
							PHD_3DPOS at;
							at.x_pos = rptr->x;
							at.y_pos = rptr->y;
							at.z_pos = rptr->z;
							at.x_rot = at.y_rot = at.z_rot = 0;
							SoundEffect(ng_rain_sound, &at, 0);
							static int32_t traced = 0;
							if (traced < 5 && T4P_GETENV("T4P_DEBUG_RAIN")) {
								traced++;
								fprintf(stderr, "RAIN: sound %d at a drop that landed (%d,%d,%d), gc=%u\n", ng_rain_sound, rptr->x, rptr->y, rptr->z, (uint32_t)GlobalCounter);
								fflush(stderr);
							}
						}

						rptr->x = 0;
						continue;
					}
				} else if (exe && (room_number == rptr->room_number || (room[room_number].flags & ROOM_UNDERWATER))) {
					// effects.bin +0x2E27 / exe 0xC44195: landed, or into water - the
					// routine's own splash and the drop ends; any other room, it goes on.
					// The copies splash at the drop's own height; a drop that LANDED
					// gets the floor's here, as in the TRNG branch above.
					int32_t splash_y = rptr->y;
					if (room_number == rptr->room_number)
						splash_y = GetHeight(floor, rptr->x, r->minfloor, rptr->z);
					PatchedExeRainSplash(rptr->x, splash_y, rptr->z, 1, kind == WEATHER_TREP ? 30 : 24);
					rptr->x = 0;
					continue;
				} else if (room_number == rptr->room_number || room[room_number].flags & ROOM_UNDERWATER) {
					if (room[room_number].flags & ROOM_UNDERWATER) {
						// T4Plus - fixes splashes appearing underwater and increased ripple frequency
						SetupRipple(rptr->x, GetWaterHeight(rptr->x, rptr->y, rptr->z, room_number), rptr->z, 3, 0);
					} else {
						TriggerSmallSplash(rptr->x, GetHeight(floor, rptr->x, rptr->y, rptr->z), rptr->z, rain_splash);
					}

					rptr->x = 0;
					continue;
				} else {
					rptr->room_number = room_number;
				}
			}

			rnd = GetRandomDraw();

			if ((rnd & 3) != 3) {
				rptr->xv += (rnd & 3) - 1;

				if (rptr->xv < -4)
					rptr->xv = -4;
				else if (rptr->xv > 4)
					rptr->xv = 4;
			}

			rnd = (rnd >> 2) & 3;

			if (rnd != 3) {
				rptr->zv += (int8_t)(rnd - 1);

				if (rptr->zv < -4)
					rptr->zv = -4;
				else if (rptr->zv > 4)
					rptr->zv = 4;
			}

			rptr->life -= 2;

			if (rptr->life > 240)
				rptr->x = 0;
		}
	}

	// The far values the drop's two vertices are measured against (log 965).
	// TRNG's own routine: 20480.0 (0x1064a572) for the far test, the exe's
	// f_mzfar for the brightness. The hand-patched exes' copy: their own
	// FarWorld float for the test (The Quest of Gold 35000, TREP per level from
	// SCRIPT2.DAT) and their own f_mzfar - InitWindow's patched `push zfar`,
	// 81920 / 28160 / 26000 - for the brightness (effects.bin +0x30DC / +0x3076,
	// TREP 0xC4444A / 0xC443E2). Stock: f_mzfar for both.
	const NG_FLEP_EXE_PATCHES *exe_far = exe ? NGFlepExePatches() : NULL;
	const float far_test = ngw ? 20480.0F : exe_far ? exe_far->far_world : f_mzfar;
	const float far_shade = exe_far ? float(exe_far->window_zfar) : f_mzfar;
	// T4P_DEBUG_RAIN: the deepest drop vertex, a line every 150 frames.
	static float depth_max;
	const bool depth_trace = T4P_GETENV("T4P_DEBUG_RAIN") != NULL;

	tex.drawtype = 2;
	tex.tpage = 0;
	tex.flag = 0;
	ctop = f_top;
	cleft = f_left + rain_margin;
	cbottom = f_bottom;
	cright = f_right - rain_margin;
	phd_PushMatrix();
	phd_TranslateAbs(lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos);

	for (int32_t i = 0; i < rain_count; i++) {
		rptr = &Rain[i];

		if (rptr->x) {
			clipFlag = 0;
			clip = clipflags;
			// The drop's tail: one frame's fall back, and TRNG takes twice the wind (0x100ae769).
			fx = float(rptr->x - lara_item->pos.x_pos - (SmokeWindX << ((ngw || exe) ? 1 : 2)));
			fy = float(rptr->y - (rptr->yv << 3) - lara_item->pos.y_pos);
			fz = float(rptr->z - lara_item->pos.z_pos - (SmokeWindZ << ((ngw || exe) ? 1 : 2)));
			mx = mMXPtr[M00] * fx + mMXPtr[M01] * fy + mMXPtr[M02] * fz + mMXPtr[M03];
			my = mMXPtr[M10] * fx + mMXPtr[M11] * fy + mMXPtr[M12] * fz + mMXPtr[M13];
			mz = mMXPtr[M20] * fx + mMXPtr[M21] * fy + mMXPtr[M22] * fz + mMXPtr[M23];
			if (depth_trace && mz > depth_max)
				depth_max = mz;

			c = int32_t((rain_f1 - (far_shade - mz) * (rain_f1 / far_shade)) * rain_f8 + rain_f8);
			v[0].specular = 0xFF000000;
			v[0].color = RGBA(c, c, c, 128);
			v[0].tu = mx;
			v[0].tv = my;

			if (mz < f_mznear)
				clipFlag = -128;
			else {
				if (mz > far_test) {
					mz = f_zfar;
					clipFlag = 16;
				}

				zv = f_mpersp / mz;
				v[0].sx = zv * mx + f_centerx;
				v[0].sy = zv * my + f_centery;
				v[0].rhw = f_moneopersp * zv;

				if (v[0].sx < cleft)
					clipFlag++;
				else if (v[0].sx > cright)
					clipFlag += 2;

				if (v[0].sy < ctop)
					clipFlag += 4;
				else if (v[0].sy > cbottom)
					clipFlag += 8;
			}

			v[0].sz = mz;
			*clip++ = clipFlag;
			clipFlag = 0;

			fx = float(rptr->x - lara_item->pos.x_pos);
			fy = float(rptr->y - lara_item->pos.y_pos);
			fz = float(rptr->z - lara_item->pos.z_pos);
			mx = mMXPtr[M00] * fx + mMXPtr[M01] * fy + mMXPtr[M02] * fz + mMXPtr[M03];
			my = mMXPtr[M10] * fx + mMXPtr[M11] * fy + mMXPtr[M12] * fz + mMXPtr[M13];
			mz = mMXPtr[M20] * fx + mMXPtr[M21] * fy + mMXPtr[M22] * fz + mMXPtr[M23];
			if (depth_trace && mz > depth_max)
				depth_max = mz;

			c = int32_t((rain_f1 - (far_shade - mz) * (rain_f1 / far_shade)) * rain_f16 + rain_f16);
			if (exe) {
				// The head takes the tail's factor (8), TREP adds 12, red is OR-ed with 0x14.
				c = int32_t((rain_f1 - (far_shade - mz) * (rain_f1 / far_shade)) * 8.0F + 8.0F);
				if (kind == WEATHER_TREP)
					c += 12;
			} else if (!ngw) {
				c <<= 1;   // TRNG does not double the head's brightness and gives it the tail's alpha
			}
			v[1].specular = 0xFF000000;
			v[1].color = exe ? RGBA((c | 0x14) & 0xFF, c & 0xFF, c & 0xFF, 0) : RGBA(c, c, c, ngw ? 128 : 0xFF);
			v[1].tu = mx;
			v[1].tv = my;

			if (mz < f_mznear)
				clipFlag = -128;
			else {
				if (mz > far_test) {
					mz = f_zfar;
					clipFlag = 16;
				}

				zv = f_mpersp / mz;
				v[1].sx = zv * mx + f_centerx;
				v[1].sy = zv * my + f_centery;
				v[1].rhw = f_moneopersp * zv;

				if (v[1].sx < cleft)
					clipFlag++;
				else if (v[1].sx > cright)
					clipFlag += 2;

				if (v[1].sy < ctop)
					clipFlag += 4;
				else if (v[1].sy > cbottom)
					clipFlag += 8;
			}

			v[1].sz = mz;
			*clip-- = clipFlag;

			if (!clip[0] && !clip[1]) {
				if (rain_width > 0.0F || exe) {
					// TRNG's drop (0x100ae079): the line widened by Float2 pixels across its
					// longer screen axis, as one quad.
					GFXTLVERTEX q[4] = { v[0], v[1], v[1], v[0] };
					const float width = exe ? 1.875F : rain_width;
					if (fabsf(v[1].sy - v[0].sy) >= fabsf(v[1].sx - v[0].sx)) {
						q[2].sx += width;
						q[3].sx += width;
					} else {
						q[2].sy += width;
						q[3].sy += width;
					}
					const int32_t poly_type = nPolyType;
					nPolyType = 6;
					clipflags[0] = clipflags[1] = clipflags[2] = clipflags[3] = 0;
					AddQuadSorted(q, 0, 1, 2, 3, &tex, 1);
					nPolyType = poly_type;
				} else {
					AddLineSorted(v, &v[1], 6);
				}
			}
		}
	}

	phd_PopMatrix();

	static uint32_t depth_slot;
	if (depth_trace && GlobalCounter / 150 != depth_slot) {
		depth_slot = GlobalCounter / 150;
		fprintf(stderr, "RAIN: gc=%u deepest drop vertex %.0f | far test %.0f, brightness over %.0f (log 965)\n", (uint32_t)GlobalCounter,
		        (double)depth_max, (double)far_test, (double)far_shade);
		fflush(stderr);
		depth_max = 0.0F;
	}
}

void DoSnow() {
	SNOWFLAKE* snow;
	ROOM_INFO* r;
	SPRITESTRUCT* sprite;
	GFXTLVERTEX v[4];
	TEXTURESTRUCT tex;
	float* pSize;
	float x, y, z, xv, yv, zv, vx, vy, xSize, ySize;
	int32_t num_alive, rad, angle, ox, oy, oz, col;
	int16_t room_number, clipFlag;

	num_alive = 0;

	// TRNG (0x100aebea): new flakes while a horizon room was seen behind a door.
	const int32_t kind = WeatherKind();
	const bool make_flakes = kind == WEATHER_TRNG   ? ng_snow_horizon_seen != 0
	                         : kind != WEATHER_UPSTREAM ? outside != 0   // effects.bin +0x3A28 / exe 0xC44B94
	                                                    : snow_outside != 0;

	for (int32_t i = 0; i < snow_count; i++) {
		snow = &Snow[i];

		if (!snow->x) {
			if (!make_flakes || num_alive >= max_snow)
				continue;

			num_alive++;
			rad = GetRandomDraw() & 0x1FFF;
			angle = (GetRandomDraw() & 0xFFF) << 1;
			snow->x = camera.pos.x + (rad * rcossin_tbl[angle] >> (W2V_SHIFT - 2));
			snow->y = camera.pos.y - BLOCK_SIZE - (GetRandomDraw() & 0x7FF);
			snow->z = camera.pos.z + (rad * rcossin_tbl[angle + 1] >> (W2V_SHIFT - 2));

			if (t4p_snow_type == T4P_WEATHER_DISABLED) {
				snow->x = 0;
				continue;
			}

			if (IsRoomOutside(snow->x, snow->y, snow->z) < 0) {
				snow->x = 0;
				continue;
			}

			if (room[IsRoomOutsideNo].flags & ROOM_UNDERWATER) {
				snow->x = 0;
				continue;
			}

			if (!(room[IsRoomOutsideNo].flags & ROOM_SNOW) && t4p_snow_type == T4P_WEATHER_ENABLED_IN_SPECIFIC_ROOMS) {
				snow->x = 0;
				continue;
			}

			snow->stopped = 0;
			snow->xv = (GetRandomDraw() & 7) - 4;
			snow->yv = ((GetRandomDraw() & 0xF) + 8) << 3;
			snow->zv = (GetRandomDraw() & 7) - 4;
			snow->room_number = IsRoomOutsideNo;
			snow->life = 112 - (snow->yv >> 2);
		}

		ox = snow->x;
		oy = snow->y;
		oz = snow->z;

		if (!snow->stopped) {
			snow->x += snow->xv;
			snow->y += (snow->yv >> 1) & 0xFC;
			snow->z += snow->zv;
			r = &room[snow->room_number];

			if (snow->y <= r->maxceiling || snow->y >= r->minfloor ||
			        snow->z <= r->z + BLOCK_SIZE || snow->z >= (r->x_size << 10) + r->z - BLOCK_SIZE ||
			        snow->x <= r->x + BLOCK_SIZE || snow->x >= (r->y_size << 10) + r->x - BLOCK_SIZE) {
				room_number = snow->room_number;
				GetFloor(snow->x, snow->y, snow->z, &room_number);

				if (room_number == snow->room_number) {
					snow->x = 0;
					continue;
				}

				if (room[room_number].flags & ROOM_UNDERWATER) {
					snow->stopped = 1;
					snow->x = ox;
					snow->y = oy;
					snow->z = oz;

					if (snow->life > 16)
						snow->life = 16;
				} else
					snow->room_number = room_number;
			}
		}

		if (!snow->life) {
			snow->x = 0;
			continue;
		}

		if ((abs(CamPos.x - snow->x) > 6000 || abs(CamPos.z - snow->z) > 6000) && snow->life > 16)
			snow->life = 16;

		if (snow->xv < SmokeWindX << 2)
			snow->xv += 2;
		else if (snow->xv > SmokeWindX << 2)
			snow->xv -= 2;

		if (snow->zv < SmokeWindZ << 2)
			snow->zv += 2;
		else if (snow->zv > SmokeWindZ << 2)
			snow->zv -= 2;

		snow->life -= 2;

		if ((snow->yv & 7) != 7)
			snow->yv++;
	}

	sprite = &spriteinfo[objects[T4PlusGetDefaultSpritesSlotID()].mesh_index + 10];
	tex.tpage = sprite->tpage;
	tex.drawtype = 2;
	tex.flag = 0;
	tex.u1 = sprite->x2;
	tex.v1 = sprite->y1;
	tex.u2 = sprite->x2;
	tex.v2 = sprite->y2;
	tex.v3 = sprite->y2;
	tex.u3 = sprite->x1;
	tex.u4 = sprite->x1;
	tex.v4 = sprite->y2;

	phd_PushMatrix();
	phd_TranslateAbs(camera.pos.x, camera.pos.y, camera.pos.z);
	//aSetViewMatrix();

	clipflags[0] = 0;
	clipflags[1] = 0;
	clipflags[2] = 0;
	clipflags[3] = 0;

	for (int32_t i = 0; i < snow_count; i++) {
		snow = &Snow[i];

		if (!snow->x)
			continue;

		x = float(snow->x - camera.pos.x);
		y = float(snow->y - camera.pos.y);
		z = float(snow->z - camera.pos.z);
		zv = mMXPtr[M20] * x + mMXPtr[M21] * y + mMXPtr[M22] * z + mMXPtr[M23];

		if (zv < f_mznear)
			continue;

		col = 0;

		if ((snow->yv & 7) != 7)
			col = (snow->yv & 7) << 4;
		else if (snow->life > 32)
			col = kind == WEATHER_TREP ? 255 : 130;   // exe 0xC44FE6
		else
			col = snow->life << 3;

		col = RGBA(col, col, col, 0xFF);
		pSize = &SnowSizes[snow->yv & 24];
		xv = mMXPtr[M00] * x + mMXPtr[M01] * y + mMXPtr[M02] * z + mMXPtr[M03];
		yv = mMXPtr[M10] * x + mMXPtr[M11] * y + mMXPtr[M12] * z + mMXPtr[M13];

		zv = f_mpersp / zv;

		for (int32_t j = 0; j < 4; j++) {
			xSize = pSize[0] * zv;
			ySize = pSize[1] * zv;
			pSize += 2;

			vx = xv * zv + xSize + f_centerx;
			vy = yv * zv + ySize + f_centery;
			clipFlag = 0;

			if (vx < f_left)
				clipFlag++;
			else if (vx > f_right)
				clipFlag += 2;

			if (vy < f_top)
				clipFlag += 4;
			else if (vy > f_bottom)
				clipFlag += 8;

			clipflags[j] = clipFlag;
			v[j].sx = vx;
			v[j].sy = vy;
			v[j].rhw = zv * f_moneopersp;
			v[j].tu = 0;
			v[j].tv = 0;
			v[j].color = col;
			v[j].specular = 0xFF000000;
		}

		AddTriSorted(v, 2, 0, 1, &tex, 1);
	}

	phd_PopMatrix();
}

void DoWeather() {
	if (NGWeather()) {
		// TRNG's frame routine (0x100af2bd): while the level's rain or snow is on,
		// the camera's room is asked for its intensity, and each routine runs
		// whether or not anything new may fall - what is in the air goes on falling.
		const bool rain = t4p_rain_type != T4P_WEATHER_DISABLED;
		const bool snow = t4p_snow_type != T4P_WEATHER_DISABLED;
		if (rain || snow) {
			NGWeatherLevelStartIfDue();
			NGRainRoomUpdate(camera.target.room_number);
		}
		if (rain)
			DoRain();
		if (snow)
			DoSnow();
		return;
	}

	if (WeatherKind() != WEATHER_UPSTREAM) {
		// The hand-patched exes' dispatcher (exe 0xC43F40) calls a routine whenever
		// its weather is on; what is in the air goes on falling when no sky is in view.
		if (t4p_rain_type != T4P_WEATHER_DISABLED)
			DoRain();
		if (t4p_snow_type != T4P_WEATHER_DISABLED)
			DoSnow();
		return;
	}

	if (rain_outside)
		DoRain();

	if (snow_outside)
		DoSnow();
}
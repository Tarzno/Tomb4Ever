#include "../../tomb4/pch.h"

#include "trng_weather.h"
#include "trng.h"
#include "trng_script_parser.h"   // ColorRGB= records, for flipeffect 152
#include "trng_progressive_action.h" // AZ_CHANGE_LAYER_COLOR, flipeffects 154 / 155 (log 1194)
#include "../draw.h"                 // LightningRGB / LightningRGBs, the same

#include "../gameflow.h"
#include "../control.h"   // GlobalCounter, for the debug trace only
#include "../../tomb4/tomb4plus/t4plus_weather.h"
#include "../../tomb4/mod_config.h"   // level environment info, for flipeffect 197
#include "../../specific/3dmath.h"    // LevelFogStart
#include "../../specific/polyinsert.h"      // IsVolumetric
#include "../../specific/function_table.h"  // UpdateDistanceFogColor

namespace {

// The gfLevelFlags bits these triggers own. Kept together so the savegame
// chunk cannot drift from the setters.
const uint16_t NG_WEATHER_SKY_FLAGS = GF_LAYER1 | GF_LAYER2 | GF_LIGHTNING;

// The largest start distance the fog triggers can express. Flipeffect 194 is
// "120 minus <&> blocks", so 120 is the value that pushes fog out of sight -
// also in a level whose fog ends nearer: a start past the end is no fog
// (bgfx.cpp, log 1029).
const float NG_FOG_MAX_DISTANCE_BLOCKS = 120.0F;

// TRNG's BaseFog, the two fields the engine's own do not hold (log 1030).
bool ng_fog_start_kept = false;      // flipeffect 61 ran: the start 62 brings back...
int16_t ng_fog_start_blocks = 0;     // ...in blocks
bool ng_fog_bulb_range_set = false;  // flipeffect 226
int32_t ng_fog_bulb_range = 0;

// A colour change of a sky layer carried the lightning colour along (the rulings
// of logs 1194 and 1267): the savegame holds it (log 1267).
bool ng_lightning_colour_moved = false;

// T4P_DEBUG_WEATHER_TRACE=1 - report each change. The rendering these drive is
// stock T4Plus code; what is worth watching is that the trigger's <&>/(E) land
// on the right state, and that a reload puts them back.
void WeatherTrace(const char *what, int32_t value) {
	static bool checked = false;
	static bool enabled = false;
	if (!checked) {
		checked = true;
		enabled = T4P_GETENV("T4P_DEBUG_WEATHER_TRACE") != nullptr;
	}
	if (!enabled)
		return;

	fprintf(stderr, "WEATHER: %s -> %d  (gfLevelFlags=%#06x rain=%d snow=%d) frame %u\n",
	        what, value, (uint32_t)gfLevelFlags, (int32_t)t4p_rain_type, (int32_t)t4p_snow_type,
	        (uint32_t)GlobalCounter);
	fflush(stderr);
}

void SetLevelFlag(uint16_t flag, bool on) {
	if (on) {
		gfLevelFlags |= flag;
	} else {
		gfLevelFlags &= ~flag;
	}
}

bool SetWeatherType(T4PWeatherType *target, uint8_t state, const char *who) {
	if (state > T4P_WEATHER_ENABLED_ALL_OUTSIDE) {
		// The manual documents exactly three states. Refuse anything else
		// rather than cast it in - a bad value here would otherwise show up as
		// weather that never falls, with nothing in the log to say why.
		NGLog(NG_LOG_TYPE_ERROR, "%s: state %u is not a documented weather state (0-2)", who, state);
		return false;
	}

	*target = (T4PWeatherType)state;
	WeatherTrace(who, state);
	return true;
}

} // namespace

bool NGSetSkyLayerEnabled(uint8_t enable, uint8_t layer) {
	// (E) picks the layer. Only two exist; the horizon itself (GF_HORIZON) is
	// a separate flag this trigger does not touch.
	if (layer > 1) {
		NGLog(NG_LOG_TYPE_ERROR, "NGSetSkyLayerEnabled: layer %u does not exist (0 or 1)", layer);
		return false;
	}

	SetLevelFlag(layer == 0 ? GF_LAYER1 : GF_LAYER2, enable != 0);
	WeatherTrace(layer == 0 ? "sky layer1" : "sky layer2", enable != 0);
	return true;
}

// Flipeffect 152, "Weather. Sky, Set new <&>Colour for (E)Layer1/2". <&> is a
// ColorRGB= id, (E) 0 = layer 1, 1 = layer 2. The DLL (1.3.0.7, 0x100a07c9)
// copies the record's bytes straight over tomb4's gfLayerNCol and leaves the
// lightning colour alone.
bool NGSetSkyLayerColor(uint8_t color_rgb_id, uint8_t layer) {
	if (layer > 1) {
		NGLog(NG_LOG_TYPE_ERROR, "NGSetSkyLayerColor: layer %u does not exist (0 or 1)", layer);
		return false;
	}
	if (color_rgb_id >= MAX_NG_COLOR_RGB) {
		NGLog(NG_LOG_TYPE_ERROR, "NGSetSkyLayerColor: ColorRGB id %u out of range", color_rgb_id);
		return false;
	}
	const NG_COLOR_RGB &c = current_color_rgbs[color_rgb_id];
	if (!c.defined)
		return true;   // `if (i == -1) break`, 0x100a07e7: the sky keeps its colour (until log 1049: black)
	CVECTOR &col = layer == 0 ? gfLayer1Col : gfLayer2Col;
	col.r = c.r;
	col.g = c.g;
	col.b = c.b;
	if (T4P_GETENV("T4P_DEBUG_WEATHER_TRACE")) {
		fprintf(stderr, "WEATHER: gc=%u sky layer%d colour <- ColorRGB %u = (%u,%u,%u)\n",
		        (uint32_t)GlobalCounter, layer + 1, color_rgb_id, c.r, c.g, c.b);
		fflush(stderr);
	}
	return true;
}

// Flipeffect 153, "Weather. Sky, Set new <&>Speed for (E)Layer1/2". <&> is the
// Layer= command's own speed byte (signed: the direction is its sign), written
// over gfLayerNVel (DLL 0x100a0840: one byte store, no other side effect).
bool NGSetSkyLayerSpeed(uint8_t speed, uint8_t layer) {
	if (layer > 1) {
		NGLog(NG_LOG_TYPE_ERROR, "NGSetSkyLayerSpeed: layer %u does not exist (0 or 1)", layer);
		return false;
	}
	if (layer == 0) {
		gfLayer1Vel = (int8_t)speed;
	} else {
		gfLayer2Vel = (int8_t)speed;
	}
	if (T4P_GETENV("T4P_DEBUG_WEATHER_TRACE")) {
		fprintf(stderr, "WEATHER: gc=%u sky layer%d speed <- %d\n", (uint32_t)GlobalCounter, layer + 1, (int32_t)(int8_t)speed);
		fflush(stderr);
	}
	return true;
}

// Flipeffects 154 / 155, "Weather. Sky, change slowly the color of Layer1 / Layer2
// to <#>color in (E)seconds" (log 1194). TRNG's AZ_CHANGE_LAYER_COLOR record (type
// 26), transcribed from Tomb_NextGeneration.dll 1.3.0.7 - the start at 0x100a087c,
// the per-frame step at 0x100510dc; Paolone's source (trng_flipeffects.cpp case
// 154, Tomb_NextGeneration.cpp case AZ_CHANGE_LAYER_COLOR) agrees:
//   item_index           the layer: 0 = Layer1; the step takes anything else as Layer2
//   duration             frames left, (E) * 30; a step that finds 0 ends the record
//   argument2_f32[0..2]  the colour now, as floats, in the layer's byte order
//   argument2_f32[3..5]  the change per frame, in the same order
// The layer's bytes are tomb4's own: blue, green, red (Layer1_Color 0x7FD144 is
// blue, 0x7FD146 red - the exe's Layer1= parser at 0x450E34). A ColorRGB record is
// stored the same way (TRNG's parser: Colore = Blu | Verde << 8 | Rosso << 16,
// whatever its structure's field names say), so the target is (b, g, r) too.
// One record per layer: a second fade of the same layer takes the running one over
// from the colour the sky has at that moment. An undefined ColorRGB id does nothing
// - a running fade goes on. (E) 0 makes a record that ends at its first step and
// changes nothing, so it cancels a running fade of that layer; NG_Center offers 1 -
// 127 seconds only. TRNG divides by the 0 frames there; its increments are never
// used, and the port leaves them 0.
//
// The lightning colour (the port's ruling, log 1194). With lightning on, layer 1 is
// drawn in the lightning colour (draw.cpp), which the exe's Layer1= / Layer2=
// commands set from the layer. TRNG copies the faded colour into it only on the
// last frame and index for index - the layer's blue into the lightning's red slot
// (Lampi_Rosso 0x7FD1D8) and its red into the blue one. On Windows a lightning level
// shows nothing for the whole fade and then jumps to the colour with red and blue
// exchanged. The port corrects both: the lightning colour follows the fading layer
// on every frame, red to red; a strike in flight still brightens it (draw.cpp's
// UpdateSkyLightning recomputes LightningRGB from LightningRGBs). That TRNG takes
// the lightning colour from whichever layer it fades, as the exe's Layer2= does, is
// the design and is kept.
namespace {

uint8_t *SkyLayerBytes(int32_t layer) {
	static_assert(offsetof(CVECTOR, b) == 0 && offsetof(CVECTOR, g) == 1 && offsetof(CVECTOR, r) == 2,
	              "tomb4's layer colour is blue, green, red");
	return reinterpret_cast<uint8_t *>(layer == 0 ? &gfLayer1Col : &gfLayer2Col);
}

bool SkyFadeTraceOn() {
	static int32_t on = -1;
	if (on < 0)
		on = T4P_GETENV("T4P_DEBUG_WEATHER_TRACE") != nullptr ? 1 : 0;
	return on == 1;
}

} // namespace

bool NGStartSkyLayerFade(uint8_t color_rgb_id, uint8_t layer, uint8_t seconds) {
	static_assert(MAX_NG_COLOR_RGB > 255, "every <&> byte is a ColorRGB id the table holds");
	const NG_COLOR_RGB &c = current_color_rgbs[color_rgb_id];
	if (!c.defined)
		return true;   // `if (i == -1) break`, 0x100a08a4
	const int16_t which = (int16_t)(layer & 1);

	NGProgressiveAction *record = nullptr;
	for (int32_t i = 0; i < progressive_action_count; i++) {
		if (progressive_actions[i].type == AZ_CHANGE_LAYER_COLOR && progressive_actions[i].item_index == which) {
			record = &progressive_actions[i];
			break;
		}
	}
	if (!record)
		record = NGCreateProgressiveAction();
	if (!record)
		return false;   // the table is full; NGCreateProgressiveAction said so

	record->type = AZ_CHANGE_LAYER_COLOR;
	record->item_index = which;
	record->duration = (uint16_t)(seconds * 30);

	const uint8_t *now = SkyLayerBytes(which);
	const uint8_t target[3] = {c.b, c.g, c.r};
	for (int32_t i = 0; i < 3; i++)
		record->argument2_f32[i] = (float)now[i];
	for (int32_t i = 0; i < 3; i++) {
		// float throughout, as the DLL stores each value as a dword float
		record->argument2_f32[i + 3] =
		    record->duration ? ((float)target[i] - record->argument2_f32[i]) / (float)record->duration : 0.0F;
	}

	if (SkyFadeTraceOn()) {
		fprintf(stderr, "SKYFADE: gc=%u layer%d start ColorRGB %u = (r%u,g%u,b%u) in %u frames from (r%u,g%u,b%u), step (b%.4f,g%.4f,r%.4f)\n",
		        (uint32_t)GlobalCounter, which + 1, color_rgb_id, c.r, c.g, c.b, (uint32_t)record->duration,
		        now[2], now[1], now[0], record->argument2_f32[3], record->argument2_f32[4], record->argument2_f32[5]);
		fflush(stderr);
	}
	return true;
}

void NGSkyLayerFadeStep(NGProgressiveAction *record) {
	if (record->duration == 0) {
		record->type = AZ_NONE;
		return;
	}
	const int32_t layer = record->item_index != 0 ? 1 : 0;
	uint8_t *bytes = SkyLayerBytes(layer);
	record->duration--;
	for (int32_t i = 0; i < 3; i++) {
		float &value = record->argument2_f32[i];
		value += record->argument2_f32[i + 3];
		if (!(value >= 0.0F))
			value = 0.0F;    // `fcomp 0.0; test ah, 1` - below 0, and a NaN, become 0
		if (value > 255.0F)
			value = 255.0F;
		bytes[i] = (uint8_t)(int32_t)value;   // _ftol: truncated
	}
	// The correction (see above): red to red, every frame.
	NGSetLightningColour(bytes[2], bytes[1], bytes[0]);

	if (SkyFadeTraceOn()) {
		fprintf(stderr, "SKYFADE: gc=%u layer%d (r%u,g%u,b%u) %u frames left%s; lightning (r%u,g%u,b%u) flags %#06x\n",
		        (uint32_t)GlobalCounter, layer + 1, bytes[2], bytes[1], bytes[0], (uint32_t)record->duration,
		        record->duration ? "" : " - done", LightningRGBs[0], LightningRGBs[1], LightningRGBs[2], (uint32_t)gfLevelFlags);
		fflush(stderr);
	}
}

void NGSetLightningColour(uint8_t r, uint8_t g, uint8_t b) {
	LightningRGB[0] = LightningRGBs[0] = r;
	LightningRGB[1] = LightningRGBs[1] = g;
	LightningRGB[2] = LightningRGBs[2] = b;
	ng_lightning_colour_moved = true;
}

bool NGGetLightningColourMoved(uint8_t *r, uint8_t *g, uint8_t *b) {
	*r = (uint8_t)LightningRGBs[0];
	*g = (uint8_t)LightningRGBs[1];
	*b = (uint8_t)LightningRGBs[2];
	return ng_lightning_colour_moved;
}

bool NGSetLightningEnabled(uint8_t enable) {
	// Clearing the flag stops new strikes and returns the sky to its flat
	// colour on the next frame; a strike already in flight simply stops being
	// drawn, which is what "disable" means here.
	SetLevelFlag(GF_LIGHTNING, enable != 0);
	WeatherTrace("lightning", enable != 0);
	return true;
}

bool NGSetSnowState(uint8_t state) {
	return SetWeatherType(&t4p_snow_type, state, "NGSetSnowState");
}

bool NGSetRainState(uint8_t state) {
	return SetWeatherType(&t4p_rain_type, state, "NGSetRainState");
}

void NGFogLevelStart() {
	ng_fog_start_kept = false;
	ng_fog_bulb_range_set = false;
	ng_lightning_colour_moved = false;
}

void NGSetFogStart(float start) {
	LevelFogStart = start;
	ng_fog_start_kept = false;
}

void NGSetVolumetricFX(bool enable) {
	if (IsVolumetric() == enable)
		return;

	const MOD_LEVEL_ENVIRONMENT_INFO *environment_info = get_game_mod_level_environment_info(gfCurrentLevel);

	if (enable) {
		ng_fog_start_blocks = (int16_t)(LevelFogStart / float(BLOCK_SIZE));
		ng_fog_start_kept = true;
		LevelFogStart = float(12 * BLOCK_SIZE);
		LevelFogEnd = (float)environment_info->far_view;
		t4_override_fog_mode = T4P_FOG_FORCE_VOLUMETRIC;
	} else {
		NGSetFogStart(float(NGFogStartBlocksForSave()) * float(BLOCK_SIZE));
		LevelFogEnd = (float)environment_info->fog_end_range;
		t4_override_fog_mode = T4P_FOG_FORCE_DISTANT;
	}

	UpdateDistanceFogColor();
	WeatherTrace(enable ? "Volumetric FX on, fog start" : "Volumetric FX off, fog start", (int32_t)LevelFogStart);
	WeatherTrace("                  fog end", (int32_t)LevelFogEnd);
}

bool NGSetAllFogEnabled(uint8_t enable) {
	// <&> 0 = ENABLE, 1 = DISABLE (manual block <START_EFFECT_197_T_H>). Any
	// other value would be an authoring slip; treat non-zero as disable, which
	// is what TRNG's own `test/jne` does.
	const bool disable = (enable != 0);

	if (disable) {
		// The start goes out to 120 blocks, the end stays (log 1029).
		NGSetFogStart(NG_FOG_MAX_DISTANCE_BLOCKS * float(BLOCK_SIZE));
		t4_override_fog_mode = T4P_FOG_FORCE_DISTANT;
		UpdateDistanceFogColor();
	} else {
		NGSetFogStart((float)get_game_mod_level_environment_info(gfCurrentLevel)->fog_start_range);
	}

	WeatherTrace(disable ? "all fog disabled" : "all fog enabled", (int32_t)LevelFogStart);
	return true;
}

void NGSetFogBulbRange(int32_t blocks) {
	ng_fog_bulb_range = blocks;
	ng_fog_bulb_range_set = true;
	WeatherTrace("fog bulbs' reach in blocks", blocks);
}

bool NGGetFogBulbRange(int32_t *blocks) {
	if (ng_fog_bulb_range_set)
		*blocks = ng_fog_bulb_range;
	return ng_fog_bulb_range_set;
}

int16_t NGFogStartBlocksForSave() {
	return ng_fog_start_kept ? ng_fog_start_blocks : (int16_t)(LevelFogStart / float(BLOCK_SIZE));
}

void NGRestoreFogStartBlocks(int16_t blocks) {
	ng_fog_start_kept = blocks != 0;
	ng_fog_start_blocks = blocks;
}

void NGGetWeatherState(uint16_t *out_sky_flags, uint16_t *out_rain, uint16_t *out_snow) {
	*out_sky_flags = (uint16_t)(gfLevelFlags & NG_WEATHER_SKY_FLAGS);
	*out_rain = (uint16_t)t4p_rain_type;
	*out_snow = (uint16_t)t4p_snow_type;
}

uint16_t NGLevelNGFlagsForSave() {
	const MOD_LEVEL_MISC_INFO *misc_info = get_game_mod_level_misc_info(gfCurrentLevel);
	uint16_t flags = 0;
	if (t4p_rain_type != T4P_WEATHER_DISABLED)
		flags |= t4p_rain_type == T4P_WEATHER_ENABLED_ALL_OUTSIDE ? 0x11 : 0x01;
	if (t4p_snow_type != T4P_WEATHER_DISABLED)
		flags |= t4p_snow_type == T4P_WEATHER_ENABLED_ALL_OUTSIDE ? 0x22 : 0x02;
	if (misc_info->override_fog_mode == T4P_FOG_FORCE_VOLUMETRIC)
		flags |= 0x04;
	if (misc_info->override_fog_mode == T4P_FOG_FORCE_DISTANT)
		flags |= 0x08;
	if (misc_info->preserve_inventory)
		flags |= 0x80;
	// CutScene= as long as it holds the keys: TRNG's load blocks them anew when it finds the
	// bit and every key blocked, and drops the bit when one is free (0x100b1c4b, log 1244).
	if (NGCutsceneLevelLocked())
		flags |= 0x40;
	return flags;
}

void NGRestoreLevelFlags(uint16_t level_flags, uint16_t ng_flags) {
	const uint16_t rain = !(ng_flags & 0x01) ? T4P_WEATHER_DISABLED
	                      : (ng_flags & 0x10) ? T4P_WEATHER_ENABLED_ALL_OUTSIDE : T4P_WEATHER_ENABLED_IN_SPECIFIC_ROOMS;
	const uint16_t snow = !(ng_flags & 0x02) ? T4P_WEATHER_DISABLED
	                      : (ng_flags & 0x20) ? T4P_WEATHER_ENABLED_ALL_OUTSIDE : T4P_WEATHER_ENABLED_IN_SPECIFIC_ROOMS;
	NGRestoreWeatherState(level_flags, rain, snow);
	// AkyVMix01's flipeffects 520 .. 522 (log 1267), 511 (1303), 581 and 582 (1307) switch these. The
	// other bits - young Lara, the mirror - are the script's and stay.
	const uint16_t switched = GF_HORIZON | GF_HORIZONCOLADD | GF_LENSFLARE | GF_TIMER | GF_TRAIN | GF_RESETHUB;
	gfLevelFlags = (uint16_t)((gfLevelFlags & ~switched) | (level_flags & switched));
}

void NGRestoreWeatherState(uint16_t sky_flags, uint16_t rain, uint16_t snow) {
	gfLevelFlags = (uint16_t)((gfLevelFlags & ~NG_WEATHER_SKY_FLAGS) | (sky_flags & NG_WEATHER_SKY_FLAGS));

	if (rain <= T4P_WEATHER_ENABLED_ALL_OUTSIDE)
		t4p_rain_type = (T4PWeatherType)rain;

	if (snow <= T4P_WEATHER_ENABLED_ALL_OUTSIDE)
		t4p_snow_type = (T4PWeatherType)snow;

	WeatherTrace("restored from savegame", sky_flags);
}

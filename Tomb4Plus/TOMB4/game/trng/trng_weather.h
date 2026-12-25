#pragma once

#include <cstdint>

// TRNG weather triggers.
//
//   150: Weather. Sky, <&>Enable/Disable the (E)Layer1/2
//   151: Weather. Lightning, <&>Enable/Disable the Lightning
//   156: Weather. Snow. Set <&>new state for Snow in current level
//   157: Weather. Rain. Set <&>new state for Rain in current level
//
// All four turn out to be direct: the sky layers and the storm are read out of
// `gfLevelFlags` (GF_LAYER1 / GF_LAYER2 / GF_LIGHTNING) on every frame that
// draws the horizon, and DoWeather() is driven entirely by `t4p_rain_type` /
// `t4p_snow_type`, which already have exactly the three states TRNG names:
//
//   0 disabled   1 single rooms (the room's own ROOM_RAIN/ROOM_SNOW flag)   2 all outside
//
// so `<&>` maps straight onto T4PWeatherType. Nothing here needs a new
// renderer path; the value of the wrapper is that all four are per-level state
// nothing was saving.

// Flipeffect 150. `enable` is <&> (0 disable / 1 enable), `layer` is (E)
// (0 = Layer1, 1 = Layer2).
bool NGSetSkyLayerEnabled(uint8_t enable, uint8_t layer);

// Flipeffect 151. `enable` is <&> (0 disable / 1 enable).
bool NGSetSkyLayerColor(uint8_t color_rgb_id, uint8_t layer);   // 152
bool NGSetSkyLayerSpeed(uint8_t speed, uint8_t layer);          // 153
// Flipeffects 154 / 155 (log 1194): fade a layer to a ColorRGB colour in
// `seconds`, TRNG's AZ_CHANGE_LAYER_COLOR record; the record's per-frame step.
bool NGStartSkyLayerFade(uint8_t color_rgb_id, uint8_t layer, uint8_t seconds);
struct NGProgressiveAction;
void NGSkyLayerFadeStep(NGProgressiveAction *record);
bool NGSetLightningEnabled(uint8_t enable);

// Flipeffects 156 / 157. `state` is <&>, a T4PWeatherType.
bool NGSetSnowState(uint8_t state);
bool NGSetRainState(uint8_t state);

// ---- TRNG's fog record, BaseFog (log 1030) ------------------------------------
//
// TRNG's volumetric setting is the exe's own byte 0x753941, which every level
// start puts back to the player's value (RipristinaLevelSettings) before the
// level's flags are read. The port's is t4_override_fog_mode, set to the level's
// own in T4PlusLevelSetup; App.Volumetric, the player's option, is never written.
//
// BaseFog also keeps the fog's start a second time, as whole blocks
// (NowStartFog). Every fog trigger writes both; flipeffect 61 alone lets them
// differ, and 62 brings the kept one back.

// A level start: nothing kept, the fog bulbs at the level's own reach.
void NGFogLevelStart();

// Every write of the distance fog's start goes through here (194-198, the 195 /
// 196 ramp, the type-0x2e record): it is the new start for 62 too.
void NGSetFogStart(float start);

// Flipeffects 61 / 62, "VolumetricFX. Enable / Disable Volumetric FX in current
// level" (source case 61 / 62, DLL 0x1009da60 / 0x1009db00). On: the start is
// kept and the fog runs from 12 blocks to the level's far view - the fade to
// black of a level without FogRange=. Off: the kept start and the script's end
// again. Either does nothing when the mode is already that.
void NGSetVolumetricFX(bool enable);

// Flipeffect 197: "Weather. Fog. <&>Enable/Disable all fog (distance fog or
// fog bulbs)". <&> 0 = ENABLE, 1 = DISABLE - it does NOT read as a boolean.
// Disable: Volumetric FX off and the start out at 120 blocks. Enable: the
// LEVEL's own start (not what 194 last set) - and, as in TRNG, the mode stays.
bool NGSetAllFogEnabled(uint8_t enable);

// Flipeffect 226, the fog bulbs' reach, in blocks (it may be negative: the
// engine compares squares). False = not fired, the level's own holds.
void NGSetFogBulbRange(int32_t blocks);
bool NGGetFogBulbRange(int32_t *blocks);

// Savegame chunk 0x800F's FogDistanceNow (+0x58), BaseFog.NowStartFog. TRNG reads
// the field and its writer never fills it (zero in every save of the original),
// so flipeffect 62 after a load puts the fog's start at Lara's feet there. A
// slip; the port writes it, and takes a zero for "as the start saved beside it".
int16_t NGFogStartBlocksForSave();
void NGRestoreFogStartBlocks(int16_t blocks);

// The colour the first sky layer is drawn in while lightning is on. A layer's
// colour change sets it along (flipeffect 154 / 155 since log 1194, AkyVMix01's
// 527 since 1267); a savegame carries it when that has happened.
void NGSetLightningColour(uint8_t r, uint8_t g, uint8_t b);
bool NGGetLightningColourMoved(uint8_t *r, uint8_t *g, uint8_t *b);

// Savegame support (T4Plus chunk 0x843F).
//
// Written unconditionally rather than only-when-changed, which is what the
// other T4Plus chunks do. The "only when changed" test needs the level's
// starting values, and those are set in two different places at level load -
// gfLevelFlags in the gameflow, the weather types in T4PlusEnterLevel - whose
// order relative to NGLevelSetup is not something this should quietly depend
// on. Three words per save is not worth that fragility.
void NGGetWeatherState(uint16_t *out_sky_flags, uint16_t *out_rain, uint16_t *out_snow);
void NGRestoreWeatherState(uint16_t sky_flags, uint16_t rain, uint16_t snow);

// Savegame chunk 0x800F's two flag words (log 1051): +0x16, the exe's level
// flags (0x7FD140 - gfLevelFlags), and +0x24, TRNG's LevelFlags (fngl_: rain 1 /
// 0x10, snow 2 / 0x20, the fog modes 4 / 8, PreserveInventory 0x80). TRNG's load
// stores BOTH as they are (DLL 0x100b1af6 / 0x100b1c20), so the zeros the port
// wrote there until 1051 took sky, horizon, lightning and rain away on Windows.
uint16_t NGLevelNGFlagsForSave();
// The sky, rain and snow a save of the original holds. Not called with a zero
// level word: that is a save of the port from before 1051, or one Windows made
// after loading such a save, and says nothing.
void NGRestoreLevelFlags(uint16_t level_flags, uint16_t ng_flags);

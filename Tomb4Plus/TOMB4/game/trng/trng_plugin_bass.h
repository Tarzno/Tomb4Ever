#pragma once

#include <stdint.h>

// Plugin_BASS (log 1121): the one build five Beyond the Basics games ship (29,184 bytes, no source, no .trg) - six
// music channels of its own beside TRNG's, played through TRNG's bass.dll. Flipeffect 4k+1 plays a track once on
// channel k (0-5), 4k+2 plays it looped, 4k+3 fades the channel out, 4k+4 sets its volume (Timer percent); the track
// is Timer + 256 x Extra, the file audio/NNN_*.ogg|mp3|wav or audio/NNN.ogg|mp3|wav. Each channel follows the music
// volume of the options. A savegame (and a hub's level block) holds what plays - track, loop, position, volume - and
// a load starts it again where it was. Four of the games declare the plugin (script id 11), Dark Secrets of Abydos
// does not (TRNG loads it all the same); no installed level performs one of its flipeffects, so in every installed
// game it plays nothing - built from the DLL for the levels that will (the port's ruling: a general
// engine). Its data is in TRNG's chunk 0x8046 (docs/trng_savegame_format.md, "Plugin_BASS's chunk").

// The game folder ships the DLL, the script does not disable it, and it is the build read here.
bool NGPluginBassPresent();
// True for the script's name of the plugin ("Plugin_BASS", any case, ".dll" or not).
bool NGIsPluginBassName(const char *plugin_string);

void NGPluginBassLevelStart();                                              // cbInitLoadNewLevel (0x10001740)
void NGPluginBassInitLevel();                                               // CB_INIT_LEVEL (0x10001240)
bool NGPluginBassFlipEffect(int32_t flip_number, int32_t timer, int32_t extra); // cbFlipEffectMine (0x100018b0); false: not 1-24
void NGPluginBassOptionsVolume();                                           // the options' music row (0x10001000, at 0x47A61D)

// TRNG's chunk 0x8046.
int32_t NGPluginBassNumber();
bool NGPluginBassDataWritable();
int32_t NGPluginBassDataWords(uint16_t *out, int32_t max_words, bool with_local, bool with_global);
bool NGReadPluginBassData(const uint16_t *words, int32_t count, bool hub_block);

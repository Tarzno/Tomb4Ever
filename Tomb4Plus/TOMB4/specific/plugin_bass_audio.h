#pragma once

#include <stdint.h>

// The streams of Plugin_BASS (log 1121; the plugin is game/trng/trng_plugin_bass.cpp): what the plugin asks of
// bass.dll through TRNG's table of its functions, one call each - a stream is a handle (> 0), as BASS's are, and a
// handle whose stream has stopped is gone (the plugin creates every stream BASS_STREAM_AUTOFREE). Each stream plays
// on a device of its own, so a stream fading out sounds on under the one that replaced it, as in bass.dll. Separate
// from the port's own music (audio.cpp): nothing here is reached unless a game ships the plugin and a level, or a
// savegame, starts one of its tracks.

// BASS_StreamCreateFile(FALSE, path, 0, 0, BASS_STREAM_AUTOFREE): 0 when the file cannot be opened.
uint32_t S_PluginBassCreate(const char *path);
// BASS_ChannelFlags(h, BASS_SAMPLE_LOOP, BASS_SAMPLE_LOOP).
void S_PluginBassSetLooping(uint32_t h);
// BASS_ChannelFlags(h, 0, 0) & BASS_SAMPLE_LOOP.
bool S_PluginBassLooping(uint32_t h);
// BASS_ChannelSetPosition(h, bytes, BASS_POS_BYTE) / BASS_ChannelGetPosition(h, BASS_POS_BYTE): bytes of the stream
// as BASS decodes it without BASS_SAMPLE_FLOAT - 16-bit samples, so frames x channels x 2. False past the end.
bool S_PluginBassSetPosition(uint32_t h, uint64_t bytes);
uint64_t S_PluginBassPosition(uint32_t h);
// BASS_ChannelSetAttribute(h, BASS_ATTRIB_VOL, v): at once (it ends a slide of the volume).
void S_PluginBassSetVolume(uint32_t h, float v);
// BASS_ChannelSlideAttribute(h, BASS_ATTRIB_VOL, v, ms): a straight line from the volume of the moment; v < 0
// slides to silence and then stops the stream (and frees it).
void S_PluginBassSlideVolume(uint32_t h, float v, uint32_t ms);
// BASS_ChannelPlay(h, ...): the stream is new or its position just set, so "restart" changes nothing.
bool S_PluginBassPlay(uint32_t h);
// BASS_ChannelIsActive(h) == BASS_ACTIVE_PLAYING: false for 0, a stream that ended, or one a slide stopped.
bool S_PluginBassIsPlaying(uint32_t h);
// BASS_Pause / BASS_Start - TRNG's, when the game thread is suspended (the window lost its focus) and resumed; the port
// also while the inventory is open (S_PauseAudio, the port's decision for the music).
void S_PluginBassPauseAll(bool pause);
// Every stream stopped and freed (the game closes).
void S_PluginBassFreeAll();

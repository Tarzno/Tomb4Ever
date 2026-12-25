#pragma once
#include "../global/types.h"

void ACMSetVolume();
// T4P_DEBUG_MUTE=1: a test run makes no sound (log 1194) - every output device's
// master volume is held at 0; what the engine decides, and its traces, are unchanged.
bool T4PAudioMuted();
bool ACMInit();
void ACMClose();
void S_CDPlay(int32_t track, int32_t mode);
void S_CDPlayExt(uint8_t track_id, uint8_t channel_id, bool looping, bool restore_old_track);
int32_t S_CDGetTrackID(uint8_t channel_id);
bool S_CDGetChannelIsActive(uint8_t channel_id);
bool S_CDGetChannelIsLooping(uint8_t channel_id);
uint64_t S_CDGetChannelPosition(uint8_t channel_id);
void S_CDStop();
void S_CDStopNow();
void S_TrepMusicLoadFade();
void S_TrepMusicDeathSlide();
void S_TrepMusicDampLooped(int32_t less, uint32_t ms);   // FURR DAMP_LOOPED (log 889)
void S_NGMusicOptionsVolume();                            // TRNG: the options' music row, a script's write of it (log 1168)
void S_TrepMusicOptionsVolume();                          // the options' music row (log 968)
void S_CDStopExt(uint8_t channel_id);
// The player's music volume - or 0 while a demo with DEMF_MUTE_TRACK plays (log 1236).
int32_t S_MusicVolumeNow();
void S_StartSyncedAudio(int32_t track);

void S_CDSetChannelVolume(uint8_t volume, uint8_t channel_id);

void S_AudioUpdate();
void S_PauseAudio();
void S_UnpauseAudio();

void S_Reset();

void S_CDSeek(int32_t channel_id, int64_t frame);

void SetUsingNewAudioSystem(bool enabled);
void SetUsingOldTriggerMode(bool enabled);

// TRNG's new sound engine fades (log 940). `S_NGMusicStop(-1)` is TRNG's stop of
// both channels (0x100c7c3c): with the fades on, the long fade-out; without,
// an immediate stop as S_CDStopNow.
void SetNGMusicFades(bool on, uint16_t long_ms, uint16_t short_ms);
bool S_NGMusicFades();
void S_NGMusicStop(int32_t channel_id);

// TRNG's SospendiAudio / RiprendiAudio (1.3.0.7 0x1002238f / 0x10022470; log 1212): the level's
// music is stopped and remembered - with both channels the sound effects stop too, at both ends -
// and afterwards each track goes on from its place, on its own channel whether it loops or not.
// Without the new sound engine (no bass.dll) the first channel's starts anew. For a diary, a
// picture with IF_PLAY_AUDIO_TRACK and a StandBy= with a track.
// TRNG remembers the first channel's track only, so a speech or one-time track on the second is
// lost; corrected by the port's rulings (log 1235), and with it the track's own
// loudness (flipeffect 133) and what was to follow it are kept.
#define NG_MUSIC_FIRST_CHANNEL  1u
#define NG_MUSIC_SECOND_CHANNEL 2u
#define NG_MUSIC_BOTH_CHANNELS  3u
struct NGSuspendedMusic {
	struct Channel {
		int32_t track;           // -1 = nothing played there
		int32_t mode;            // StreamMode
		uint64_t position;
		int32_t volume;
		bool volume_fixed;
		int32_t restore_track;   // the track S_CDPlayExt was to bring back after this one
		int32_t restore_mode;
	} channel[2];
	uint32_t channels;           // NG_MUSIC_*: which of them are suspended
};
// A channel suspended already is left alone, so a second call can add the other one.
void S_NGMusicSuspend(NGSuspendedMusic *music, uint32_t channels);
// `own_channel` / `own_track`: the track the caller played meanwhile (-1 = none), which ends
// here. A track the LEVEL has started on a suspended channel since then is newer than the
// remembered one and plays on. Does nothing for a record that holds nothing.
void S_NGMusicResume(NGSuspendedMusic *music, int32_t own_channel, int32_t own_track);
// Is the level's music on this channel waiting? (Its channel is free, its track is not over.)
bool S_NGMusicIsSuspended(int32_t channel_id);

// The inventory background's own music (an Image= with IF_PLAY_AUDIO_TRACK behind the
// inventory, pause and Load / Save screens; log 1216): the level's two channels are HELD and
// the track plays on a third one, as TRNG's does (its channel 2). TRNG stops the level's music
// instead and starts only the first channel's track again; the port's ruling: all
// of it goes on where it was, and a save made meanwhile holds it as it was. Effects are cut at
// both ends, as TRNG's StopAllSounds does. Without the new sound engine no track plays.
void S_NGBackgroundMusicStart(int32_t track, bool looping);
void S_NGBackgroundMusicEnd();
bool S_NGBackgroundMusicOn();
// Once a frame while it is on: the held channels stand still when they have faded out.
void S_NGBackgroundMusicTick();

bool IsUsingNewAudioSystem();
bool IsUsingOldCDTriggerMode();

#if !defined(MA_AUDIO_SAMPLES) || !defined(MA_AUDIO_ENGINE)
extern HACMDRIVER hACMDriver;
#endif

extern uint8_t* wav_file_buffer;
extern uint8_t* ADPCMBuffer;
extern bool acm_ready;

// Used for Von Croy cutscenes
extern int32_t LegacyTrack;
extern int32_t LegacyTrackFlag;

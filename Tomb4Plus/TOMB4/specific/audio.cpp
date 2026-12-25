#ifdef __APPLE__
#include <execinfo.h>
#endif

#include <stdio.h>
#include <string.h>

#include "../tomb4/pch.h"
#include "../tomb4/save_convert.h"
#include "audio.h"
#include "dxsound.h"
#include "file.h"
#include "function_stubs.h"
#include "dxshell.h"
#include "../game/control.h"
#include "LoadSave.h"
#include "winmain.h"
#include "platform.h"
#include "cmdline.h"
#include "plugin_bass_audio.h"

const char *LastRevelationTrackFileNames[] = {
	"044_attack_part_i.wav",
	"008_voncroy9a.wav",
	"100_attack_part_ii.wav",
	"010_voncroy10.wav",
	"015_voncroy14.wav",
	"073_secret.wav",
	"109_lyre_01.wav",
	"042_action_part_iv.wav",
	"043_action_part_v.wav",
	"030_voncroy30.wav",
	"012_voncroy11b.wav",
	"011_voncroy11a.wav",
	"063_misc_inc_01.wav",
	"014_voncroy13b.wav",
	"111_charmer.wav",
	"025_voncroy24b.wav",
	"023_voncroy23.wav",
	"006_voncroy7.wav",
	"024_voncroy24a.wav",
	"110_lyre_02.wav",
	"020_voncroy19.wav",
	"034_voncroy34.wav",
	"054_general_part_ii.wav",
	"036_voncroy36.wav",
	"004_voncroy5.wav",
	"035_voncroy35.wav",
	"027_voncroy27.wav",
	"053_general_part_i.wav",
	"022_voncroy22b.wav",
	"028_voncroy28_l11.wav",
	"003_voncroy4.wav",
	"001_voncroy2.wav",
	"041_action_part_iii.wav",
	"057_general_part_v.wav",
	"018_voncroy17.wav",
	"064_misc_inc_02.wav",
	"033_voncroy33.wav",
	"031_voncroy31_l12.wav",
	"032_voncroy32_l13.wav",
	"016_voncroy15.wav",
	"065_misc_inc_03.wav",
	"040_action_part_ii.wav",
	"112_gods_part_iv.wav",
	"029_voncroy29.wav",
	"007_voncroy8.wav",
	"013_voncroy12_13a_lara4.wav",
	"009_voncroy9b_lara3.wav",
	"081_dig.wav",
	"085_intro.wav",
	"071_ominous_part_i.wav",
	"095_phildoor.wav",
	"061_in_the_pyramid_part_i.wav",
	"050_underwater_find_part_i.wav",
	"058_gods_part_i.wav",
	"005_voncroy6_lara2.wav",
	"045_authentic_tr.wav",
	"060_gods_part_iii.wav",
	"055_general_part_iii.wav",
	"059_gods_part_ii.wav",
	"068_mystery_part_ii.wav",
	"076_captain2.wav",
	"019_lara6_voncroy18.wav",
	"002_voncroy3.wav",
	"066_misc_inc_04.wav",
	"067_mystery_part_i.wav",
	"038_a_short_01.wav",
	"088_key.wav",
	"017_voncroy16_lara5.wav",
	"026_vc25_l9_vc26_l10.wav",
	"056_general_part_iv.wav",
	"021_vc20_l7_vc21_l8_vc22a.wav",
	"096_sarcoph.wav",
	"087_jeepb.wav",
	"091_minilib1.wav",
	"086_jeepa.wav",
	"051_egyptian_mood_part_i.wav",
	"078_croywon.wav",
	"092_minilib2.wav",
	"083_horus.wav",
	"049_close_to_the_end_part_ii.wav",
	"037_vc37_l15_vc38.wav",
	"097_scorpion.wav",
	"089_larawon.wav",
	"094_minilib4.wav",
	"098_throne.wav",
	"048_close_to_the_end.wav",
	"070_mystery_part_iv.wav",
	"093_minilib3.wav",
	"072_puzzle_part_i.wav",
	"074_backpack.wav",
	"069_mystery_part_iii.wav",
	"052_egyptian_mood_part_ii.wav",
	"084_inscrip.wav",
	"099_whouse.wav",
	"047_boss_02.wav",
	"080_crypt2.wav",
	"090_libend.wav",
	"046_boss_01.wav",
	"062_jeep_thrills_max.wav",
	"079_crypt1.wav",
	"082_finale.wav",
	"075_captain1.wav",
	"105_a5_battle.wav",
	"077_crocgod.wav",
	"039_tr4_title_q10.wav",
	"108_a8_coastal.wav",
	"107_a7_train+.wav",
	"101_a1_in_dark.wav",
	"102_a2_in_drips.wav",
	"104_a4_weird1.wav",
	"106_a6_out_day.wav",
	"103_a3_out_night.wav"
};

// TRLE: track count increased
const char* LevelEditorTrackFileNames[] = {
#ifdef MA_AUDIO_ENGINE
	"000",
	"001",
	"002",
	"003",
	"004",
	"005",
	"006",
	"007",
	"008",
	"009",
	"010",
	"011",
	"012",
	"013",
	"014",
	"015",
	"016",
	"017",
	"018",
	"019",
	"020",
	"021",
	"022",
	"023",
	"024",
	"025",
	"026",
	"027",
	"028",
	"029",
	"030",
	"031",
	"032",
	"033",
	"034",
	"035",
	"036",
	"037",
	"038",
	"039",
	"040",
	"041",
	"042",
	"043",
	"044",
	"045",
	"046",
	"047",
	"048",
	"049",
	"050",
	"051",
	"052",
	"053",
	"054",
	"055",
	"056",
	"057",
	"058",
	"059",
	"060",
	"061",
	"062",
	"063",
	"064",
	"065",
	"066",
	"067",
	"068",
	"069",
	"070",
	"071",
	"072",
	"073",
	"074",
	"075",
	"076",
	"077",
	"078",
	"079",
	"080",
	"081",
	"082",
	"083",
	"084",
	"085",
	"086",
	"087",
	"088",
	"089",
	"090",
	"091",
	"092",
	"093",
	"094",
	"095",
	"096",
	"097",
	"098",
	"099",
	"100",
	"101",
	"102",
	"103",
	"104",
	"105",
	"106",
	"107",
	"108",
	"109",
	"110",
	"111",
	"112",
	"113",
	"114",
	"115",
	"116",
	"117",
	"118",
	"119",
	"120",
	"121",
	"122",
	"123",
	"124",
	"125",
	"126",
	"127",
	"128",
	"129",
	"130",
	"131",
	"132",
	"133",
	"134",
	"135",
	"136",
	"137",
	"138",
	"139",
	"140",
	"141",
	"142",
	"143",
	"144",
	"145",
	"146",
	"147",
	"148",
	"149",
	"150",
	"151",
	"152",
	"153",
	"154",
	"155",
	"156",
	"157",
	"158",
	"159",
	"160",
	"161",
	"162",
	"163",
	"164",
	"165",
	"166",
	"167",
	"168",
	"169",
	"170",
	"171",
	"172",
	"173",
	"174",
	"175",
	"176",
	"177",
	"178",
	"179",
	"180",
	"181",
	"182",
	"183",
	"184",
	"185",
	"186",
	"187",
	"188",
	"189",
	"190",
	"191",
	"192",
	"193",
	"194",
	"195",
	"196",
	"197",
	"198",
	"199",
	"200",
	"201",
	"202",
	"203",
	"204",
	"205",
	"206",
	"207",
	"208",
	"209",
	"210",
	"211",
	"212",
	"213",
	"214",
	"215",
	"216",
	"217",
	"218",
	"219",
	"220",
	"221",
	"222",
	"223",
	"224",
	"225",
	"226",
	"227",
	"228",
	"229",
	"230",
	"231",
	"232",
	"233",
	"234",
	"235",
	"236",
	"237",
	"238",
	"239",
	"240",
	"241",
	"242",
	"243",
	"244",
	"245",
	"246",
	"247",
	"248",
	"249",
	"250",
	"251",
	"252",
	"253",
	"254",
	"255",
	"256"
#else
	"000.wav",
	"001.wav",
	"002.wav",
	"003.wav",
	"004.wav",
	"005.wav",
	"006.wav",
	"007.wav",
	"008.wav",
	"009.wav",
	"010.wav",
	"011.wav",
	"012.wav",
	"013.wav",
	"014.wav",
	"015.wav",
	"016.wav",
	"017.wav",
	"018.wav",
	"019.wav",
	"020.wav",
	"021.wav",
	"022.wav",
	"023.wav",
	"024.wav",
	"025.wav",
	"026.wav",
	"027.wav",
	"028.wav",
	"029.wav",
	"030.wav",
	"031.wav",
	"032.wav",
	"033.wav",
	"034.wav",
	"035.wav",
	"036.wav",
	"037.wav",
	"038.wav",
	"039.wav",
	"040.wav",
	"041.wav",
	"042.wav",
	"043.wav",
	"044.wav",
	"045.wav",
	"046.wav",
	"047.wav",
	"048.wav",
	"049.wav",
	"050.wav",
	"051.wav",
	"052.wav",
	"053.wav",
	"054.wav",
	"055.wav",
	"056.wav",
	"057.wav",
	"058.wav",
	"059.wav",
	"060.wav",
	"061.wav",
	"062.wav",
	"063.wav",
	"064.wav",
	"065.wav",
	"066.wav",
	"067.wav",
	"068.wav",
	"069.wav",
	"070.wav",
	"071.wav",
	"072.wav",
	"073.wav",
	"074.wav",
	"075.wav",
	"076.wav",
	"077.wav",
	"078.wav",
	"079.wav",
	"080.wav",
	"081.wav",
	"082.wav",
	"083.wav",
	"084.wav",
	"085.wav",
	"086.wav",
	"087.wav",
	"088.wav",
	"089.wav",
	"090.wav",
	"091.wav",
	"092.wav",
	"093.wav",
	"094.wav",
	"095.wav",
	"096.wav",
	"097.wav",
	"098.wav",
	"099.wav",
	"100.wav",
	"101.wav",
	"102.wav",
	"103.wav",
	"104.wav",
	"105.wav",
	"106.wav",
	"107.wav",
	"108.wav",
	"109.wav",
	"110.wav",
	"111.wav",
	"112.wav",
	"113.wav",
	"114.wav",
	"115.wav",
	"116.wav",
	"117.wav",
	"118.wav",
	"119.wav",
	"120.wav",
	"121.wav",
	"122.wav",
	"123.wav",
	"124.wav",
	"125.wav",
	"126.wav",
	"127.wav",
	"128.wav",
	"129.wav",
	"130.wav",
	"131.wav",
	"132.wav",
	"133.wav",
	"134.wav",
	"135.wav",
	"136.wav",
	"137.wav",
	"138.wav",
	"139.wav",
	"140.wav",
	"141.wav",
	"142.wav",
	"143.wav",
	"144.wav",
	"145.wav",
	"146.wav",
	"147.wav",
	"148.wav",
	"149.wav",
	"150.wav",
	"151.wav",
	"152.wav",
	"153.wav",
	"154.wav",
	"155.wav",
	"156.wav",
	"157.wav",
	"158.wav",
	"159.wav",
	"160.wav",
	"161.wav",
	"162.wav",
	"163.wav",
	"164.wav",
	"165.wav",
	"166.wav",
	"167.wav",
	"168.wav",
	"169.wav",
	"170.wav",
	"171.wav",
	"172.wav",
	"173.wav",
	"174.wav",
	"175.wav",
	"176.wav",
	"177.wav",
	"178.wav",
	"179.wav",
	"180.wav",
	"181.wav",
	"182.wav",
	"183.wav",
	"184.wav",
	"185.wav",
	"186.wav",
	"187.wav",
	"188.wav",
	"189.wav",
	"190.wav",
	"191.wav",
	"192.wav",
	"193.wav",
	"194.wav",
	"195.wav",
	"196.wav",
	"197.wav",
	"198.wav",
	"199.wav",
	"200.wav",
	"201.wav",
	"202.wav",
	"203.wav",
	"204.wav",
	"205.wav",
	"206.wav",
	"207.wav",
	"208.wav",
	"209.wav",
	"210.wav",
	"211.wav",
	"212.wav",
	"213.wav",
	"214.wav",
	"215.wav",
	"216.wav",
	"217.wav",
	"218.wav",
	"219.wav",
	"220.wav",
	"221.wav",
	"222.wav",
	"223.wav",
	"224.wav",
	"225.wav",
	"226.wav",
	"227.wav",
	"228.wav",
	"229.wav",
	"230.wav",
	"231.wav",
	"232.wav",
	"233.wav",
	"234.wav",
	"235.wav",
	"236.wav",
	"237.wav",
	"238.wav",
	"239.wav",
	"240.wav",
	"241.wav",
	"242.wav",
	"243.wav",
	"244.wav",
	"245.wav",
	"246.wav",
	"247.wav",
	"248.wav",
	"249.wav",
	"250.wav",
	"251.wav",
	"252.wav",
	"253.wav",
	"254.wav",
	"255.wav",
	"256.wav"
#endif
};

#pragma warning(push)
#pragma warning(disable : 4838)
#pragma warning(disable : 4309)
static int8_t source_wav_format[50] = {
	2, 0, 2, 0, 68, (int8_t)172, 0, 0, 71, (int8_t)173, 0, 0, 0, 8, 4, 0, 32, 0, (int8_t)244, 7, 7, 0, 0, 1, 0, 0, 0,
	2, 0, (int8_t)255, 0, 0, 0, 0, (int8_t)192, 0, 64, 0, (int8_t)240, 0, 0, 0, (int8_t)204, 1, 48, (int8_t)255, (int8_t)136, 1, 24, (int8_t)255
};
#pragma warning(pop)

#if !defined(MA_AUDIO_SAMPLES) || !defined(MA_AUDIO_ENGINE)
HACMDRIVER hACMDriver;
#endif

uint8_t* wav_file_buffer = 0;
uint8_t* ADPCMBuffer = 0;
bool acm_ready = 0;

int32_t LegacyTrack = -1;
int32_t LegacyTrackFlag = 7;

#ifndef MA_AUDIO_ENGINE
#error "MA_AUDIO_ENGINE is required."
#else
#define STB_VORBIS_HEADER_ONLY // <-- Exclude stb_vorbis' implementation
#include "extras/stb_vorbis.c"

#include "miniaudio.h"
#include "../tomb4/mod_config.h"
#include "../game/trng/trng_flep_patches.h"
#include "../game/trng/trng_demo.h"
#include <atomic>
#include <chrono>
#include <vector>

bool new_audio_system = false;
bool old_cd_trigger_mode = true;

// Two are TRNG's (and TREP's) music channels; the third is the inventory background's own
// music (S_NGBackgroundMusicStart, log 1216), which no trigger can name.
#define MA_AUDIO_STREAM_COUNT 3
#define MA_AUDIO_BACKGROUND_CHANNEL 2
// TREP's music engine (log 837) lets an outgoing track fade under its
// successor, so a logical channel can have a "tail" still sounding: the
// devices live in a pool of six, and `channels[n]` reaches the slot the
// logical channel n is mapped to. Without TREP's engine the map never changes.
#define MA_AUDIO_POOL_COUNT 6
#define MUSIC_MAX_CHANNELS 8

enum StreamMode {
	STREAM_ONESHOT_AND_RESTORE_ATMOSPHERE,
	STREAM_LOOP,
	STREAM_ONESHOT_AND_SILENCE
};

struct ma_audio_stream_channel {
	ma_uint64 current_stream_length = 0;
	ma_bool32 current_stream_loops = false;
	ma_bool32 current_stream_paused = false;
	bool current_stream_finished = false;
	StreamMode current_stream_mode = StreamMode::STREAM_ONESHOT_AND_RESTORE_ATMOSPHERE;
	bool current_stream_active = false;
	ma_int32 current_track = -1;
	ma_int32 current_volume = 100;

	ma_uint64 position = 0;
	ma_int64 seek_target = -1;

	ma_int32 restore_track = -1;
	StreamMode restore_stream_mode = StreamMode::STREAM_ONESHOT_AND_RESTORE_ATMOSPHERE;

	ma_decoder_config decoder_config = {};
	ma_decoder decoder = {};
	ma_device device = {};
	ma_device_config deviceConfig = {};

	// --- TREP's fades and pitch slide (log 837) ---------------------------
	// A slide is BASS_ChannelSlideAttributes: from the value of the moment to
	// a target in a straight line over so many milliseconds; a volume slide
	// may end in "stop". The game thread files a request, the audio callback
	// takes it at its next block.
	ma_spinlock slide_lock = 0;
	bool slide_pending = false;
	bool slide_has_gain = false, slide_has_rate = false, slide_stop = false;
	float slide_gain = 1.0f;
	double slide_rate = 1.0;       // 1 = the track's own sample rate
	uint32_t slide_ms = 0;
	// BASS_ChannelSetAttributes (TREP's options volume, log 968): gain and rate
	// at once - but bass's slide thread recomputes a running slide from its own
	// start value at every tick, so an attribute that is sliding keeps sliding.
	bool set_pending = false;
	float set_gain = 1.0f;
	float start_gain = 1.0f;       // the gain a newly started track begins with

	// Owned by the audio callback.
	float gain = 1.0f, gain_step = 0.0f, gain_target = 1.0f;
	ma_uint64 gain_frames_left = 0;
	bool stop_at_gain_end = false;
	double rate = 1.0, rate_step = 0.0, rate_target = 1.0;
	ma_uint64 rate_frames_left = 0;
	bool resampling = false;
	double rs_phase = 0.0;
	float rs_cur[MUSIC_MAX_CHANNELS] = {}, rs_next[MUSIC_MAX_CHANNELS] = {};
	std::vector<float> rs_buf;
	ma_uint32 rs_pos = 0, rs_count = 0;
	bool rs_source_ended = false;
	std::atomic<bool> ended{ false }; // the slide said stop: silence, wants releasing

	// Set when the track is loaded, read by the audio callback: the slot plays
	// float samples and takes slides (TREP's engine, or TRNG's fades - log 940).
	std::atomic<bool> slides{ false };

	// Game thread only.
	bool is_tail = false;          // replaced by a newer track, fading out
	bool tail_was_oneshot = false;
	FILE* dump = nullptr;          // T4P_DEBUG_MUSIC_DUMP

	// TRNG's flipeffect 133 (log 940): the volume slides from `volume_from` to
	// `current_volume` over `volume_ms`, applied by ACMSetVolume.
	float volume_from = 100.0f;
	std::chrono::steady_clock::time_point volume_t0{};
	uint32_t volume_ms = 0;
	// TRNG (log 1168): `current_volume` is the track's own loudness, set by
	// flipeffect 133, until the next track on the channel or the options'
	// music row; false = the track plays at the music volume.
	bool volume_fixed = false;
};

struct ma_callback_userdata {
	int32_t channel_id = -1;
};

ma_audio_stream_channel channel_pool[MA_AUDIO_POOL_COUNT];
int32_t channel_map[MA_AUDIO_STREAM_COUNT] = { 0, 1, 2 };
// The logical channel whose slot this is, or -1: a tail or a free slot.
static int32_t MusicChannelOfSlot(int32_t slot) {
	for (int32_t ch = 0; ch < MA_AUDIO_STREAM_COUNT; ch++) {
		if (channel_map[ch] == slot)
			return ch;
	}
	return -1;
}
struct ma_audio_channel_view {
	ma_audio_stream_channel& operator[](int32_t logical) { return channel_pool[channel_map[logical]]; }
};
ma_audio_channel_view channels;
ma_callback_userdata callback_userdata[MA_AUDIO_POOL_COUNT];

// The level's two channels while the inventory background's music plays (log 1216): each keeps
// its slot, loop, loudness and place; with TRNG's fades it is slid to silence first and stands
// still from `music_held_silent_at` on.
#define MUSIC_HELD_CHANNELS 2
struct MusicHeldChannel {
	int32_t slot = -1;         // -1 = nothing played there
	uint64_t position = 0;     // where the track goes on
};
static MusicHeldChannel music_held[MUSIC_HELD_CHANNELS];
static bool music_background_on = false;
static bool music_held_still = false;
static std::chrono::steady_clock::time_point music_held_silent_at{};

// The channel still has the track it had when it was held.
static bool MusicIsHeld(int32_t channel_id) {
	return music_background_on && channel_id < MUSIC_HELD_CHANNELS && music_held[channel_id].slot >= 0 &&
	       channel_map[channel_id] == music_held[channel_id].slot && channel_pool[channel_map[channel_id]].current_stream_active;
}

// The channels whose track a diary, a picture or a stand-by has put aside (S_NGMusicSuspend).
static uint32_t music_suspended = 0;

static void MusicSetPaused(int32_t slot, bool paused) {
	ma_audio_stream_channel& c = channel_pool[slot];

	if (c.device.pContext)
		ma_mutex_lock(&c.device.startStopLock);
	c.current_stream_paused = paused;
	if (c.device.pContext)
		ma_mutex_unlock(&c.device.startStopLock);
}

// ---------------------------------------------------------------------------
// TREP's music engine (Tomb Raider Redux, Himalayan Mysteries; log 837).
// Both exes play their .ogg music through bass.dll with two handles, looped
// (0xD8C090) and one-shot (0xD8C094), hooked into tomb4 at three places:
//   0x46C58E -> 0xC48D70  a track starts (0xC48B30 looped / 0xC48C20 one-shot)
//   0x47E5A6 -> 0xC48CF0  the load screen: both fade out in 250 ms and stop
//   0x4303D6 -> 0xC48E20  every frame Lara is dead: both slide to 100 Hz and
//                         to silence over 500 ms, restarted each frame
// tomb4's own S_CDStop (0x46BDC0) is not hooked and does not reach bass - the
// music plays on through every "stop" of the game.
static bool trep_music_first = true;   // 0xD8C07B: the next looped track fades in fast
static bool trep_music_dying = false;

static bool TrepMusic() {
	return NGFlepExePatches()->trep_music;
}

// The game's own fade lengths and duck, read from its exe (log 968).
static const NG_FLEP_EXE_PATCHES *TrepOps() {
	return NGFlepExePatches();
}

// ---------------------------------------------------------------------------
// TRNG's new sound engine (log 940). With bass.dll running, Tomb_NextGeneration
// plays every track through its own routines (read in the DLL of the Beyond the
// Basics games, md5 da4285a5; the same in 1.3.0.7 and in Requiem's and Coyote
// Creek 2's builds), and they fade:
//   0x100c7858 play (tomb4's S_CDPlay is patch 0x6b to it): the track looping on
//              the channel already - nothing; another track there slides to
//              -0.02 (= stop at the end) over the SHORT length; the new one
//              starts at volume 0.1 and slides to the music volume over the
//              SHORT length.
//   0x100c7c3c stop (flipeffects 69 / 130, a play of track -1, the diary's and
//              the standby's music push / pop): -0.02 over the LONG length.
//   0x1009a111 a channel's volume (flipeffect 133): slides over the LONG length.
//   patch 0x58 at 0x47E5A0 (the load screen, RenderLoadPic) and patch 0x6d at
//              0x4303C8 (Lara's first frame dead): the stop of both channels.
//   tomb4's S_CDStop (0x46BDC0) gets a `ret` (0x1000c4c8): it does nothing.
// The stopped or replaced stream is forgotten at once (its handle is zeroed) and
// fades out by itself - here it is left in its slot as a tail. LONG 1000 ms,
// SHORT 300 ms (0x100ba863), or Customize=CUST_NEW_SOUND_ENGINE's.
static bool ng_music_fades = false;
static uint32_t ng_long_fade_ms = 1000;
static uint32_t ng_short_fade_ms = 300;

static bool NGMusicFades() {
	return ng_music_fades && new_audio_system && !TrepMusic();
}

static void MusicLog(const char* what, int32_t slot, float a, float b, uint32_t ms) {
	if (T4P_GETENV("T4P_DEBUG_MUSIC_FADES")) {
		fprintf(stderr, "[MUSIC] %s slot=%d track=%d gain=%.3f rate=%.4f ms=%u\n", what, slot,
		        (int32_t)channel_pool[slot].current_track, a, b, ms);
		fflush(stderr);
	}
}

// gain < 0 / rate < 0: leave that one alone.
static void MusicSlide(int32_t slot, float gain, double rate, uint32_t ms, bool stop) {
	ma_audio_stream_channel& c = channel_pool[slot];

	if (!c.device.pContext)
		return;

	ma_spinlock_lock(&c.slide_lock);
	c.slide_pending = true;
	c.slide_has_gain = gain >= 0.0f;
	c.slide_has_rate = rate >= 0.0;
	c.slide_gain = gain;
	c.slide_rate = rate;
	c.slide_ms = ms;
	c.slide_stop = stop;
	ma_spinlock_unlock(&c.slide_lock);
	MusicLog(stop ? "slide+stop" : "slide", slot, gain, (float)rate, ms);
}

// BASS_ChannelSetAttributes(h, 0, volume, 0): the gain, and the track's own
// rate, at once - each only where no slide of it runs (log 968).
static void MusicSet(int32_t slot, float gain) {
	ma_audio_stream_channel& c = channel_pool[slot];

	if (!c.device.pContext)
		return;

	ma_spinlock_lock(&c.slide_lock);
	c.set_pending = true;
	c.set_gain = gain;
	ma_spinlock_unlock(&c.slide_lock);
	MusicLog("set", slot, gain, 1.0f, 0);
}

static bool MusicSlotSounding(int32_t slot) {
	ma_audio_stream_channel& c = channel_pool[slot];
	return c.device.pContext && !c.ended.load() && !c.current_stream_finished;
}

// Whether the slot's track loops - asked of the decoder: S_Reset wipes the
// bookkeeping at a level load while TREP's tracks are still fading.
static bool MusicSlotLoops(int32_t slot) {
	ma_audio_stream_channel& c = channel_pool[slot];
	return c.device.pContext && ma_data_source_is_looping(&c.decoder);
}

// The looped track's volume while a one-shot plays: the exe's duck (AoD 50,
// Himalayan 40) of bass's 100 less.
static float TrepDuckGain() {
	const int32_t duck = TrepOps()->trep_music_duck;
	return MusicVolume > duck ? (float)(MusicVolume - duck) / (float)MusicVolume : 0.0f;
}

static void MusicFetchFrame(ma_audio_stream_channel& c, ma_decoder* dec, ma_uint32 nch, float* frame) {
	if (c.rs_pos >= c.rs_count && !c.rs_source_ended) {
		ma_uint64 got = 0;

		if (c.rs_buf.size() < (size_t)1024 * nch)
			c.rs_buf.resize((size_t)1024 * nch);

		ma_data_source_read_pcm_frames(dec, c.rs_buf.data(), 1024, &got);
		c.rs_pos = 0;
		c.rs_count = (ma_uint32)got;

		if (!got)
			c.rs_source_ended = true;
	}

	if (c.rs_pos < c.rs_count) {
		memcpy(frame, &c.rs_buf[(size_t)c.rs_pos * nch], sizeof(float) * nch);
		c.rs_pos++;
	} else
		memset(frame, 0, sizeof(float) * nch);
}

// One block of a channel that has a gain or a rate other than 1. Returns the
// number of frames the SOURCE delivered (0 = it is over).
static ma_uint64 MusicRender(ma_audio_stream_channel& c, ma_decoder* dec, float* out, ma_uint32 frames, ma_uint32 nch, ma_uint32 sample_rate) {
	ma_spinlock_lock(&c.slide_lock);
	if (c.slide_pending) {
		ma_uint64 n = (ma_uint64)c.slide_ms * sample_rate / 1000;

		if (!n)
			n = 1;

		if (c.slide_has_gain) {
			c.gain_target = c.slide_gain;
			c.gain_step = (c.gain_target - c.gain) / (float)n;
			c.gain_frames_left = n;
			c.stop_at_gain_end = c.slide_stop;
		}

		if (c.slide_has_rate) {
			c.rate_target = c.slide_rate;
			c.rate_step = (c.rate_target - c.rate) / (double)n;
			c.rate_frames_left = n;
		}

		c.slide_pending = false;
	}

	if (c.set_pending) {
		if (!c.gain_frames_left)
			c.gain = c.gain_target = c.set_gain;

		if (!c.rate_frames_left)
			c.rate = c.rate_target = 1.0;

		c.set_pending = false;
	}
	ma_spinlock_unlock(&c.slide_lock);

	if (c.ended.load()) {
		memset(out, 0, sizeof(float) * frames * nch);
		return frames;
	}

	ma_uint64 delivered = frames;

	if (!c.resampling && c.rate == 1.0 && !c.rate_frames_left) {
		ma_data_source_read_pcm_frames(dec, out, frames, &delivered);

		if (delivered < frames)
			memset(out + delivered * nch, 0, sizeof(float) * (frames - delivered) * nch);
	} else {
		if (!c.resampling) {
			c.resampling = true;
			c.rs_phase = 0.0;
			c.rs_pos = c.rs_count = 0;
			c.rs_source_ended = false;
			MusicFetchFrame(c, dec, nch, c.rs_cur);
			MusicFetchFrame(c, dec, nch, c.rs_next);
		}

		for (ma_uint32 f = 0; f < frames; f++) {
			while (c.rs_phase >= 1.0) {
				memcpy(c.rs_cur, c.rs_next, sizeof(float) * nch);
				MusicFetchFrame(c, dec, nch, c.rs_next);
				c.rs_phase -= 1.0;
			}

			for (ma_uint32 ch = 0; ch < nch; ch++)
				out[(size_t)f * nch + ch] = c.rs_cur[ch] + (c.rs_next[ch] - c.rs_cur[ch]) * (float)c.rs_phase;

			c.rs_phase += c.rate;

			if (c.rate_frames_left) {
				c.rate += c.rate_step;

				if (!--c.rate_frames_left)
					c.rate = c.rate_target;
			}
		}

		if (c.rs_source_ended && c.rs_pos >= c.rs_count)
			delivered = 0;
	}

	for (ma_uint32 f = 0; f < frames; f++) {
		if (c.gain_frames_left) {
			c.gain += c.gain_step;

			if (!--c.gain_frames_left) {
				c.gain = c.gain_target;

				if (c.stop_at_gain_end) {
					c.ended.store(true);
					memset(out + (size_t)f * nch, 0, sizeof(float) * (frames - f) * nch);
					break;
				}
			}
		}

		for (ma_uint32 ch = 0; ch < nch; ch++)
			out[(size_t)f * nch + ch] *= c.gain;
	}

	return delivered;
}

void data_callback(ma_device* pDevice, void* pOutput, const void* pInput, ma_uint32 frameCount) {
	ma_callback_userdata *userdata = (ma_callback_userdata *)pDevice->pUserData;
	int32_t channel_id = userdata->channel_id;

	// `channel_id` is the POOL slot here (log 837), not the logical channel.
	ma_audio_stream_channel& chan = channel_pool[channel_id];
	ma_decoder* pDecoder = &chan.decoder;
	if (pDecoder == NULL) {
		return;
	}

	if (!chan.current_stream_paused) {
		if (chan.seek_target >= 0) {
			ma_data_source_seek_to_pcm_frame(pDecoder, chan.seek_target);
			chan.position = chan.seek_target;
			chan.seek_target = -1;
		}

		ma_uint64 frames_read;

		// Only a slot loaded for slides (TREP's engine, TRNG's fades) asks
		// for float output, and only it slides.
		if (pDevice->playback.format == ma_format_f32 && pDevice->playback.channels <= MUSIC_MAX_CHANNELS && chan.slides.load()) {
			frames_read = MusicRender(chan, pDecoder, (float*)pOutput, frameCount, pDevice->playback.channels, pDevice->sampleRate);

			if (chan.dump)
				fwrite(pOutput, sizeof(float) * pDevice->playback.channels, frameCount, chan.dump);
		} else
			ma_data_source_read_pcm_frames(pDecoder, pOutput, frameCount, &frames_read);

		chan.position += frames_read;

		// A looped track starts over by itself, and its place with it (BASS's
		// ChannelGetPosition, which TRNG saves and resumes from). Until log 1235 the
		// count ran on past the end, where no seek can go: after the first round a
		// savegame, the diary and the stand-by brought the music back at its start.
		if (chan.current_stream_loops && chan.current_stream_length && chan.position >= chan.current_stream_length)
			chan.position %= chan.current_stream_length;

		chan.current_stream_finished = false;
		if (!chan.current_stream_loops) {
			if (frames_read == 0) {
				chan.current_stream_finished = true;
				chan.position = 0;
			}
		}
	}
}

static void MusicResetSlideState(ma_audio_stream_channel& c) {
	c.slide_pending = false;
	c.gain = c.gain_target = 1.0f;
	c.gain_step = 0.0f;
	c.gain_frames_left = 0;
	c.stop_at_gain_end = false;
	c.rate = c.rate_target = 1.0;
	c.rate_step = 0.0;
	c.rate_frames_left = 0;
	c.resampling = false;
	c.ended.store(false);
	c.slides.store(false);
	c.is_tail = false;
	c.tail_was_oneshot = false;
	c.volume_ms = 0;

	if (c.dump) {
		fclose(c.dump);
		c.dump = nullptr;
	}
}

void stop_track_on_stream_channel(int32_t channel_id) {
	if (channel_id == 0) {
		LegacyTrack = -1;
		LegacyTrackFlag = 7;
	}

	channels[channel_id].current_track = -1;
	channels[channel_id].current_stream_active = false;
	channels[channel_id].position = 0;

	if (channels[channel_id].device.pContext) {
		if (ma_device_stop(&channels[channel_id].device) != MA_SUCCESS) {
			printf("Failed to stop playback device.\n");
		}

		// The device and decoder must be released on every stop, not only on
		// failure: the decoder keeps the track's file handle open, so leaking
		// one per track change exhausts the process file-descriptor limit.
		// ma_device_uninit zeroes the device (making a second stop a no-op),
		// but ma_decoder_uninit leaves stale pointers behind — zero it so a
		// later release attempt (e.g. ACMClose at shutdown) cannot double-free.
		ma_device_uninit(&channels[channel_id].device);
		ma_decoder_uninit(&channels[channel_id].decoder);
		memset(&channels[channel_id].decoder, 0, sizeof(channels[channel_id].decoder));
	}

	MusicResetSlideState(channels[channel_id]);
}

// A tail: the device of a pool slot no logical channel points at any more.
static void MusicReleaseSlot(int32_t slot) {
	ma_audio_stream_channel& c = channel_pool[slot];

	if (c.device.pContext) {
		ma_device_stop(&c.device);
		ma_device_uninit(&c.device);
		ma_decoder_uninit(&c.decoder);
		memset(&c.decoder, 0, sizeof(c.decoder));
	}

	c.current_track = -1;
	c.current_stream_active = false;
	c.current_stream_finished = false;
	MusicResetSlideState(c);
}

// The track on a logical channel is about to be replaced: leave it sounding
// in its slot, fading out, and point the channel at a free slot.
static void MusicDetachToTail(int32_t channel_id, uint32_t fade_ms) {
	int32_t old_slot = channel_map[channel_id];
	ma_audio_stream_channel& old = channel_pool[old_slot];

	if (!old.device.pContext)
		return;

	int32_t free_slot = -1;

	for (int32_t i = 0; i < MA_AUDIO_POOL_COUNT && free_slot < 0; i++) {
		if (MusicChannelOfSlot(i) < 0 && !channel_pool[i].device.pContext)
			free_slot = i;
	}

	if (free_slot < 0) {
		// Every spare slot still fades: the first tail goes at once.
		for (int32_t i = 0; i < MA_AUDIO_POOL_COUNT && free_slot < 0; i++) {
			if (MusicChannelOfSlot(i) < 0) {
				MusicReleaseSlot(i);
				free_slot = i;
			}
		}
	}

	old.is_tail = true;
	old.tail_was_oneshot = !MusicSlotLoops(old_slot);
	old.current_stream_active = false;
	MusicSlide(old_slot, 0.0f, -1.0, fade_ms, true);

	// What belongs to the logical channel goes with it.
	ma_audio_stream_channel& fresh = channel_pool[free_slot];
	fresh.current_volume = old.current_volume;
	fresh.volume_fixed = old.volume_fixed;
	fresh.volume_from = old.volume_from;
	fresh.volume_t0 = old.volume_t0;
	fresh.volume_ms = old.volume_ms;
	fresh.current_stream_paused = old.current_stream_paused;
	fresh.restore_track = old.restore_track;
	fresh.restore_stream_mode = old.restore_stream_mode;
	fresh.decoder_config = old.decoder_config;
	channel_map[channel_id] = free_slot;
}

bool load_and_play_track(const char* path, StreamMode mode, int32_t channel_id) {
	stop_track_on_stream_channel(channel_id);

	const bool slides = TrepMusic() || NGMusicFades();

	if (slides) {
		// Float samples, so the callback can fade and bend them.
		channels[channel_id].decoder_config.format = ma_format_f32;
	}

#if defined(_WIN32) && defined(UNICODE)
	wchar_t wide_path[MAX_PATH];
	MultiByteToWideChar(CP_UTF8, 0, path, -1, wide_path, sizeof(wide_path) / sizeof(wchar_t));
	ma_result result = ma_decoder_init_file_w(wide_path, &channels[channel_id].decoder_config, &channels[channel_id].decoder);
#else
	ma_result result = ma_decoder_init_file(path, &channels[channel_id].decoder_config, &channels[channel_id].decoder);
#endif
	if (result != MA_SUCCESS) {
		return false;
	}

	channels[channel_id].current_stream_mode = mode;

	ma_data_source_set_looping(&channels[channel_id].decoder, channels[channel_id].current_stream_mode == STREAM_LOOP ? MA_TRUE : MA_FALSE);

	channels[channel_id].deviceConfig = ma_device_config_init(ma_device_type_playback);
	channels[channel_id].deviceConfig.playback.format = channels[channel_id].decoder.outputFormat;
	channels[channel_id].deviceConfig.playback.channels = channels[channel_id].decoder.outputChannels;
	channels[channel_id].deviceConfig.sampleRate = channels[channel_id].decoder.outputSampleRate;
	channels[channel_id].deviceConfig.dataCallback = data_callback;
	channels[channel_id].deviceConfig.pUserData = &callback_userdata[channel_map[channel_id]];

	result = ma_data_source_get_length_in_pcm_frames(&channels[channel_id].decoder, &channels[channel_id].current_stream_length);
	if (result != MA_SUCCESS) {
		ma_decoder_uninit(&channels[channel_id].decoder);
		return false;
	}

	if (ma_device_init(NULL, &channels[channel_id].deviceConfig, &channels[channel_id].device) != MA_SUCCESS) {
		printf("Failed to open playback device.\n");
		ma_decoder_uninit(&channels[channel_id].decoder);
		return false;
	}
	if (T4PAudioMuted())
		ma_device_set_master_volume(&channels[channel_id].device, 0.0f);

	ma_data_source_get_length_in_pcm_frames(&channels[channel_id].decoder, &channels[channel_id].current_stream_length);
	channels[channel_id].current_stream_loops = ma_data_source_is_looping(&channels[channel_id].decoder);

	channels[channel_id].gain = channels[channel_id].gain_target = channels[channel_id].start_gain;
	channels[channel_id].slides.store(slides && channels[channel_id].decoder.outputFormat == ma_format_f32);

	if (const char* dump_dir = T4P_GETENV("T4P_DEBUG_MUSIC_DUMP")) {
		static int32_t dump_serial = 0;
		char dump_path[1024];

		snprintf(dump_path, sizeof(dump_path), "%s/music_%02d_slot%d.f32", dump_dir, dump_serial++, channel_map[channel_id]);
		channels[channel_id].dump = fopen(dump_path, "wb");
		fprintf(stderr, "[MUSIC] dump %s: %u channels, %u Hz, file '%s'\n", dump_path, channels[channel_id].decoder.outputChannels,
		        channels[channel_id].decoder.outputSampleRate, path);
		fflush(stderr);
	}

	// A conversion (CONVERT=, log 1292) never starts the device: the track stands at the place the savegame gave
	// it (seek_target) and is written back there. Playing - muted or not - it had moved on by the milliseconds
	// between the restore and the write, differently in every run (5 of Coyote Creek 2's 14 saves).
	if (!T4PConvertRuns() && ma_device_start(&channels[channel_id].device) != MA_SUCCESS) {
		printf("Failed to start playback device.\n");
		ma_device_uninit(&channels[channel_id].device);
		ma_decoder_uninit(&channels[channel_id].decoder);
		return false;
	}

	return true;
}

// TRNG: the track on a logical channel is forgotten and fades out by itself over
// `ms` (BASS_ChannelSlideAttribute to -0.02, then BASS_ChannelFlags clears its
// loop flag so it does not start again). A slot not loaded for slides cannot
// fade: it stops at once, as before log 940.
static void NGMusicDetach(int32_t channel_id, uint32_t ms) {
	const int32_t slot = channel_map[channel_id];
	ma_audio_stream_channel& c = channel_pool[slot];

	if (!c.device.pContext)
		return;

	if (!c.slides.load()) {
		stop_track_on_stream_channel(channel_id);
		return;
	}

	MusicDetachToTail(channel_id, ms);
	ma_data_source_set_looping(&c.decoder, MA_FALSE);
}

bool play_track_on_stream_channel(int32_t channel_id, int32_t track, StreamMode mode) {
	// TRNG's play (0x100c7858; log 940): the track looping on this channel
	// already plays on untouched; another one there fades out over the short
	// length while the new one fades in from 0.1 over the same length.
	const bool ng_fades = NGMusicFades();

	if (ng_fades) {
		ma_audio_stream_channel& cur = channels[channel_id];

		if (cur.device.pContext && cur.current_stream_active && cur.current_track == track && cur.current_stream_loops) {
			MusicLog("already looping - not restarted", channel_map[channel_id], cur.gain, 1.0f, 0);
			return true;
		}

		NGMusicDetach(channel_id, ng_short_fade_ms);

		// The new stream's BASS volume is set to 0.1 and slides to the music
		// volume (log 1168): a flipeffect 133 loudness ends with its track.
		// The device's volume is the music volume, the slot's gain the share
		// of it - 0.1 of full loudness is 10 / MusicVolume of it.
		ma_audio_stream_channel& next = channels[channel_id];
		next.volume_fixed = false;
		next.volume_ms = 0;
		next.current_volume = 100;
		next.start_gain = MusicVolume > 0 ? 10.0f / (float)MusicVolume : 0.1f;
	}

	std::string audio_path = working_dir_path + "audio" + PATH_SEPARATOR;

	char name[2048];
	memset(name, 0x00, sizeof(name));

	if (get_game_mod_global_info()->tr_level_editor) {
		platform_find_file_with_substring(audio_path.c_str(), LevelEditorTrackFileNames[track], name);

		// Not sure if we should detect vorbis by filename since ogg is container format.
		// May need to investigate the spec further.
		char *ext = strrchr(name, '.');
		if (ext) {
			ext++;
			if (platform_strcicmp(ext, "wav") == 0) {
				channels[channel_id].decoder_config.encodingFormat = ma_encoding_format_wav;
			} else if (platform_strcicmp(ext, "mp3") == 0) {
				channels[channel_id].decoder_config.encodingFormat = ma_encoding_format_mp3;
			} else if (platform_strcicmp(ext, "flac") == 0) {
				channels[channel_id].decoder_config.encodingFormat = ma_encoding_format_flac;
			} else {
				channels[channel_id].decoder_config.encodingFormat = ma_encoding_format_unknown;
			}
		} else {
			channels[channel_id].decoder_config.encodingFormat = ma_encoding_format_unknown;
		}
	} else {
		memcpy(name, LastRevelationTrackFileNames[track], strlen(LastRevelationTrackFileNames[track]));
		channels[channel_id].decoder_config.encodingFormat = ma_encoding_format_wav;
	}

	if (strlen(name) <= 0) {
		stop_track_on_stream_channel(channel_id);
		return false;
	}

	audio_path += name;

	// TREP (0xC48B30 looped, 0xC48C20 one-shot): the track that is playing on
	// this handle fades out UNDER the new one - 1000 ms a looped track, a
	// one-shot 250 ms (AoD) / 500 ms (Himalayan) - and the new looped track
	// starts silent.
	const bool trep = TrepMusic();
	const bool trep_looped = mode == STREAM_LOOP;

	if (trep) {
		MusicDetachToTail(channel_id, trep_looped ? TrepOps()->trep_music_looped_out_ms : TrepOps()->trep_music_oneshot_out_ms);
		channels[channel_id].start_gain = trep_looped ? 0.0f : 1.0f;
	} else if (!ng_fades)
		channels[channel_id].start_gain = 1.0f;

	bool result = load_and_play_track(audio_path.c_str(), (StreamMode)mode, channel_id);

	if (ng_fades && result)
		MusicSlide(channel_map[channel_id], 1.0f, -1.0, ng_short_fade_ms, false);

	if (trep && result) {
		trep_music_dying = false;

		if (trep_looped) {
			// Fades in over 250 ms when it is the first since the level began
			// or since Lara died, over a second otherwise; to the ducked
			// volume while a one-shot is playing.
			const uint32_t ms = trep_music_first ? TrepOps()->trep_music_looped_in_first_ms : TrepOps()->trep_music_looped_in_ms;
			const int32_t other = channel_id == 0 ? 1 : 0;

			trep_music_first = false;
			MusicSlide(channel_map[channel_id], MusicSlotSounding(channel_map[other]) && !MusicSlotLoops(channel_map[other]) ? TrepDuckGain() : 1.0f,
			           -1.0, ms, false);
		} else {
			// The looped track steps back by the duck - AoD 50 of 100 in 250 ms,
			// Himalayan 40 in 300 ms.
			for (int32_t other = 0; other < MA_AUDIO_STREAM_COUNT; other++) {
				if (other != channel_id && MusicSlotLoops(channel_map[other]) && MusicSlotSounding(channel_map[other]))
					MusicSlide(channel_map[other], TrepDuckGain(), -1.0, TrepOps()->trep_music_duck_ms, false);
			}
		}
	}

	// TEMP DEBUG (audio bring-up): trace every track request and its outcome.
	if (T4P_GETENV("T4P_DEBUG_AUDIO")) {
		fprintf(stderr, "AUDIO: channel=%d track=%d mode=%d file='%s' -> %s\n",
		        channel_id, track, mode, name, result ? "playing" : "FAILED");
		fflush(stderr);
	}

	if (result) {
		channels[channel_id].current_stream_active = true;
		channels[channel_id].current_track = track;
		channels[channel_id].position = 0;
	}

	if (channel_id == 0) {
		LegacyTrack = track;
		LegacyTrackFlag = 6;
	}

	ACMSetVolume();

	return result;
}

// TREP's sync on a freed one-shot (0xC48DE0): the looped track comes back to
// full volume in 300 ms. Not while the death slide runs. bass.dll 2.3 (read in
// log 968, the copy both games ship) keeps one slide per handle and attribute:
// this volume slide replaces the death's, its frequency slide runs on, and the
// next frame's death call replaces the volume slide again - one frame of a few
// volume steps at a pitch near 100 Hz, which nobody hears. When the death's
// last slide ends, the looped handle's stop is already pending (bass marks it
// 10 ms ahead, and a new volume slide does not cancel that mark), so a sync
// from the one-shot's stop cannot keep it playing. Leaving the sync out while
// dying gives the same as bass without the port's two devices racing.
static void TrepOneShotGone() {
	if (trep_music_dying)
		return;

	for (int32_t ch = 0; ch < MA_AUDIO_STREAM_COUNT; ch++) {
		if (MusicSlotLoops(channel_map[ch]) && MusicSlotSounding(channel_map[ch]))
			MusicSlide(channel_map[ch], 1.0f, -1.0, TrepOps()->trep_music_unduck_ms, false);
	}
}

void track_complete_callback(int32_t channel_id) {
	if (TrepMusic()) {
		const bool was_oneshot = !MusicSlotLoops(channel_map[channel_id]);

		if (channels[channel_id].current_stream_active || channels[channel_id].device.pContext)
			stop_track_on_stream_channel(channel_id);

		channels[channel_id].current_stream_finished = false;

		if (was_oneshot)
			TrepOneShotGone();

		return;
	}

	if (channels[channel_id].current_stream_mode == STREAM_ONESHOT_AND_RESTORE_ATMOSPHERE) {
		if (CurrentAtmosphere && !IsAtmospherePlaying) {
			if (channels[channel_id].current_stream_active) {
				S_CDStop();
				S_CDPlay(CurrentAtmosphere, 1);
			}
		}
	} else {
		if (channels[channel_id].current_stream_active) {
			stop_track_on_stream_channel(channel_id);

			if (channels[channel_id].restore_track != -1) {
				int32_t next_track = channels[channel_id].restore_track;
				StreamMode next_stream_mode = channels[channel_id].restore_stream_mode;

				channels[channel_id].restore_track = -1;

				play_track_on_stream_channel(channel_id, next_track, next_stream_mode);
			}
		}
	}

	channels[channel_id].current_stream_finished = false;
}

bool ACMInit() {
	for (int32_t i = 0; i < MA_AUDIO_POOL_COUNT; i++) {
		callback_userdata[i].channel_id = i;
	}

	acm_ready = true;
	return true;
}

void ACMClose() {
	// S_CDStop releases each active channel's device and decoder; a second
	// ma_decoder_uninit here double-freed the decoder backend (abort in
	// malloc on exit).
	S_CDStopNow();
	S_PluginBassFreeAll();   // Plugin_BASS's streams (log 1121)
	acm_ready = false;
}

// A channel's volume as it sounds now: `current_volume`, or on the way there
// while TRNG's flipeffect 133 slides it (log 940). Game thread.
static float MusicAppliedVolume(ma_audio_stream_channel& c) {
	if (c.volume_ms) {
		const double t = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - c.volume_t0).count();

		if (t < (double)c.volume_ms)
			return c.volume_from + ((float)c.current_volume - c.volume_from) * (float)(t / (double)c.volume_ms);

		c.volume_ms = 0;
	}

	return (float)c.current_volume;
}

// The exe's ACMSetVolume (0x46BEB0) gives DirectSound -0.4 dB a step below 100
// (50 = -20 dB) and silence at 0. TRNG's sound engine (patch 0x6c over it,
// 0x10099bf9 SetVolumeBass; 0x100c7802 reads the music volume / 100.0) and
// TREP's music (BASS_ChannelSetAttributes with the music volume) set bass.dll's
// volume attribute instead, which neither changes to BASS's logarithmic curve
// (TRNG never calls BASS_SetConfig; TREP resolves it and never calls it): an
// amplitude factor, 50 = -6 dB (log 1168, read in the DLLs of Goddess of Time,
// TRBiohazard, Requiem and Coyote Creek 2 and in both TREP exes). In TRNG a
// flipeffect 133 loudness replaces the music volume rather than scaling it
// (0x1009a111: <&> / 100.0 - the port's ruling to follow it);
// a music volume of 0 stays silent here, where TRNG's flipeffect 133 and the
// 0.1 a new track starts at would sound.
// T4P_DEBUG_MUSIC_FADES: a channel's device volume, as an amplitude factor,
// each time it changes (log 1168).
static void MusicVolumeLog(int32_t channel, float gain) {
	static float last[MA_AUDIO_STREAM_COUNT] = { -1.0f, -1.0f, -1.0f };

	if (!T4P_GETENV("T4P_DEBUG_MUSIC_FADES") || fabsf(last[channel] - gain) < 0.0005f)
		return;

	last[channel] = gain;
	fprintf(stderr, "[MUSIC] volume channel=%d gain=%.3f (%.1f dB) music=%d fixed=%d track_volume=%d\n", channel, gain,
	        gain > 0.0f ? 20.0f * log10f(gain) : -100.0f, (int32_t)MusicVolume, (int32_t)channels[channel].volume_fixed,
	        (int32_t)channels[channel].current_volume);
	fflush(stderr);
}

// T4P_DEBUG_MUTE=1 (log 1194): headless test runs without a
// sound. Holding every playback device's master volume
// at 0 is the last stage of miniaudio's output (ma_device__on_data_inner applies
// it to what the callback produced), so which sounds play, their volumes, the
// music traces and T4P_DEBUG_MUSIC_DUMP all stay what they would be - only the
// speakers are silent. Never set by the launcher.
bool T4PAudioMuted() {
	static int32_t muted = -1;
	if (muted < 0) {
		muted = T4P_GETENV("T4P_DEBUG_MUTE") != nullptr || T4PConvertRuns() ? 1 : 0;   // a conversion is silent (log 1292)
		if (muted) {
			fprintf(stderr, "T4P_DEBUG_MUTE: sound output muted\n");
			fflush(stderr);
		}
	}
	return muted == 1;
}

int32_t S_MusicVolumeNow() {
	return NGDemoMutesMusic() ? 0 : MusicVolume;
}

void ACMSetVolume() {
	int32_t volume;
	const int32_t music_volume = S_MusicVolumeNow();
	const bool bass_volume = NGMusicFades() || TrepMusic();

	for (int32_t i = 0; i < MA_AUDIO_STREAM_COUNT; i++) {
		const float applied_volume = MusicAppliedVolume(channels[i]);

		if (bass_volume) {
			float gain = 0.0f;

			if (music_volume > 0)
				gain = (channels[i].volume_fixed ? applied_volume : (float)music_volume) / 100.0f;

			gain = gain > 1.0f ? 1.0f : gain < 0.0f ? 0.0f : gain;
			ma_device_set_master_volume(&channels[i].device, T4PAudioMuted() ? 0.0f : gain);
			MusicVolumeLog(i, gain);
			continue;
		}

		float current_volume_float = applied_volume / 100.0f;
		float master_volume_float = (float)(music_volume) / 100.0f;

		if (!music_volume || applied_volume <= 0.0f) {
			volume = -10000;
		} else {
			volume = (int32_t)roundf(- 4000 * (1.0f - (current_volume_float * master_volume_float)));
		}

		if (T4PAudioMuted())
			ma_device_set_master_volume(&channels[i].device, 0.0f);
		else
			ma_device_set_master_volume_db(&channels[i].device, (float)volume * 0.01f);
		MusicVolumeLog(i, volume <= -10000 ? 0.0f : ma_volume_db_to_linear((float)volume * 0.01f));
	}
}

void S_CDPlay(int32_t track, int32_t mode) {
	if (!new_audio_system || old_cd_trigger_mode) {
		play_track_on_stream_channel(0, track, (StreamMode)mode);

		IsAtmospherePlaying = track == CurrentAtmosphere;
	} else {
		if (mode == StreamMode::STREAM_LOOP) {
			play_track_on_stream_channel(0, track, StreamMode::STREAM_LOOP);
		} else {
			play_track_on_stream_channel(1, track, StreamMode::STREAM_ONESHOT_AND_SILENCE);
		}
	}
}

void S_CDPlayExt(uint8_t track_id, uint8_t channel_id, bool looping, bool restore_old_track) {
	// T4P_DEBUG_CDPLAY="<track>" (or "all"): report every CD track start with a
	// native backtrace. "Why did that voice line play?" is otherwise unanswerable
	// - a narration can be started by a trigger group, an organizer, a global
	// trigger or the savegame restore, and only the call path tells them apart.
	if (const char *dbg_cd = T4P_GETENV("T4P_DEBUG_CDPLAY")) {
		if (!strcmp(dbg_cd, "all") || atoi(dbg_cd) == (int32_t)track_id) {
			fprintf(stderr, "CDPLAY: track=%u channel=%u looping=%d restore_old=%d\n",
			        (uint32_t)track_id, (uint32_t)channel_id, (int32_t)looping, (int32_t)restore_old_track);
#ifdef __APPLE__
			void *cd_frames[24];
			int32_t cd_count = backtrace(cd_frames, 24);
			backtrace_symbols_fd(cd_frames, cd_count, fileno(stderr));
#endif
			fflush(stderr);
		}
	}

	if (IsUsingNewAudioSystem()) {
		if (channels[channel_id].current_track != track_id || !looping) {
			if (restore_old_track) {
				// Only a track that is genuinely still playing AND looping is
				// worth putting back afterwards; restoring a one-shot that had
				// already finished would replay a voice line out of nowhere.
				// (The mode assignment used to read from restore_stream_mode
				// instead of current_stream_mode, so a restored background
				// loop came back as a one-shot and fell silent again.)
				if (channels[channel_id].current_stream_active && channels[channel_id].current_stream_loops) {
					channels[channel_id].restore_track = channels[channel_id].current_track;
					channels[channel_id].restore_stream_mode = channels[channel_id].current_stream_mode;
				} else {
					channels[channel_id].restore_track = -1;
				}
			}

			play_track_on_stream_channel(channel_id, track_id, looping ? StreamMode::STREAM_LOOP : StreamMode::STREAM_ONESHOT_AND_SILENCE);
		}
	} else {
		if (looping) {
			if (CurrentAtmosphere != track_id) {
				CurrentAtmosphere = (uint8_t)track_id;

				if (IsAtmospherePlaying)
					S_CDPlay(track_id, true);
			}
		} else {
			S_CDPlay(track_id, false);
		}
	}
}

int32_t S_CDGetTrackID(uint8_t channel_id) {
	if (IsUsingNewAudioSystem()) {
		return channels[channel_id].current_track;
	} else {
		return 0;
	}
}

bool S_CDGetChannelIsActive(uint8_t channel_id) {
	if (IsUsingNewAudioSystem()) {
		return channels[channel_id].current_stream_active;
	} else {
		return 0;
	}
}

bool S_CDGetChannelIsLooping(uint8_t channel_id) {
	if (IsUsingNewAudioSystem()) {
		return channels[channel_id].current_stream_loops;
	} else {
		return 0;
	}
}

uint64_t S_CDGetChannelPosition(uint8_t channel_id) {
	if (IsUsingNewAudioSystem()) {
		if (MusicIsHeld(channel_id))
			return music_held[channel_id].position;
		// A seek the audio thread has not made yet (a save in the very frame a
		// StandBy='s music gives way to the level's, log 1224).
		if (channels[channel_id].seek_target >= 0)
			return (uint64_t)channels[channel_id].seek_target;
		return channels[channel_id].position;
	} else {
		return -1;
	}
}

// Really stop everything, tails included.
void S_CDStopNow() {
	for (int32_t i = 0; i < MA_AUDIO_STREAM_COUNT; i++) {
		channels[i].current_stream_active = false;
		stop_track_on_stream_channel(i);
	}

	for (int32_t i = 0; i < MA_AUDIO_POOL_COUNT; i++) {
		if (MusicChannelOfSlot(i) < 0)
			MusicReleaseSlot(i);
	}
}

void S_CDStop() {
	// TREP's music is not tomb4's: this routine (exe 0x46BDC0) does not reach
	// it, and the music plays on (log 837).
	if (TrepMusic())
		return;

	// Nor TRNG's with its new sound engine: the DLL writes `ret` over it
	// (0x1000c4c8). The level end, the title's end, a cutscene stop the music
	// through it in tomb4 - in TRNG it plays on into the load screen and fades
	// out there (S_NGMusicStop from RenderLoadPic; log 940).
	if (NGMusicFades())
		return;

	S_CDStopNow();
}

void SetNGMusicFades(bool on, uint16_t long_ms, uint16_t short_ms) {
	ng_music_fades = on;
	ng_long_fade_ms = long_ms;
	ng_short_fade_ms = short_ms;
}

bool S_NGMusicFades() {
	return NGMusicFades();
}

// TRNG's stop (0x100c7c3c): channel -1 = both. Each track fades out over the
// long length by itself; the channel is free at once.
void S_NGMusicStop(int32_t channel_id) {
	if (!NGMusicFades()) {
		if (channel_id < 0)
			S_CDStopNow();
		else if (channel_id < MA_AUDIO_STREAM_COUNT)
			stop_track_on_stream_channel(channel_id);
		return;
	}

	const int32_t first = channel_id < 0 ? 0 : channel_id;
	const int32_t last = channel_id < 0 ? MA_AUDIO_STREAM_COUNT - 1 : channel_id;

	for (int32_t ch = first; ch <= last && ch < MA_AUDIO_STREAM_COUNT; ch++) {
		NGMusicDetach(ch, ng_long_fade_ms);
		stop_track_on_stream_channel(ch);
	}
}

bool S_NGMusicIsSuspended(int32_t channel_id) {
	return channel_id >= 0 && channel_id < MUSIC_HELD_CHANNELS && (music_suspended & (1u << channel_id)) != 0;
}

void S_NGMusicSuspend(NGSuspendedMusic *music, uint32_t which) {
	which &= NG_MUSIC_BOTH_CHANNELS & ~music->channels;

	for (int32_t ch = 0; ch < MUSIC_HELD_CHANNELS; ch++) {
		if (!(which & (1u << ch)))
			continue;

		ma_audio_stream_channel &c = channels[ch];
		NGSuspendedMusic::Channel &kept = music->channel[ch];
		// A one-time track that has just run out is over.
		const bool playing = c.current_stream_active && (c.current_stream_loops || !c.current_stream_finished);

		kept.track = playing ? c.current_track : -1;
		kept.mode = c.current_stream_mode;
		kept.position = S_CDGetChannelPosition((uint8_t)ch);
		kept.volume = c.current_volume;
		kept.volume_fixed = c.volume_fixed;
		kept.restore_track = c.current_stream_active ? c.restore_track : -1;
		kept.restore_mode = c.restore_stream_mode;

		if (T4P_GETENV("T4P_DEBUG_MUSIC_FADES")) {
			fprintf(stderr, "[MUSIC] suspended: channel %d track %d%s at %llu\n", ch, kept.track,
			        kept.track >= 0 && c.current_stream_loops ? " looped" : "", (unsigned long long)(kept.track >= 0 ? kept.position : 0));
			fflush(stderr);
		}
	}

	if (which == NG_MUSIC_BOTH_CHANNELS) {
		S_NGMusicStop(-1);
		S_SoundStopAllSamples();
	} else if (which)
		S_NGMusicStop(which == NG_MUSIC_FIRST_CHANNEL ? 0 : 1);

	for (int32_t ch = 0; ch < MUSIC_HELD_CHANNELS; ch++) {
		if (which & (1u << ch))
			channels[ch].restore_track = -1;   // not behind the caller's own track
	}

	music->channels |= which;
	music_suspended |= which;
}

void S_NGMusicResume(NGSuspendedMusic *music, int32_t own_channel, int32_t own_track) {
	const uint32_t which = music->channels;

	if (!which)
		return;

	music->channels = 0;
	music_suspended &= ~which;

	if (which == NG_MUSIC_BOTH_CHANNELS)
		S_SoundStopAllSamples();

	for (int32_t ch = 0; ch < MUSIC_HELD_CHANNELS; ch++) {
		if (!(which & (1u << ch)))
			continue;

		const NGSuspendedMusic::Channel &kept = music->channel[ch];
		const ma_audio_stream_channel &now = channels[ch];
		const bool own = ch == own_channel && now.current_track == own_track;
		const bool newer = new_audio_system && !own && now.current_stream_active && (now.current_stream_loops || !now.current_stream_finished);

		if (T4P_GETENV("T4P_DEBUG_MUSIC_FADES")) {
			fprintf(stderr, "[MUSIC] resumed: channel %d track %d%s at %llu\n", ch, newer ? now.current_track : kept.track,
			        newer ? " (newer, plays on)" : "", (unsigned long long)(newer ? now.position : kept.track >= 0 ? kept.position : 0));
			fflush(stderr);
		}

		if (newer)
			continue;

		S_NGMusicStop(ch);

		if (kept.track < 0)
			continue;

		if (!new_audio_system) {
			if (ch == 0)
				S_CDPlay(kept.track, kept.mode == StreamMode::STREAM_LOOP ? 1 : 0);
			continue;
		}

		if (!play_track_on_stream_channel(ch, kept.track, (StreamMode)kept.mode))
			continue;

		S_CDSeek(ch, (int64_t)kept.position);
		channels[ch].restore_track = kept.restore_track;
		channels[ch].restore_stream_mode = (StreamMode)kept.restore_mode;
		if (kept.volume_fixed) {
			channels[ch].current_volume = kept.volume;
			channels[ch].volume_fixed = true;
			ACMSetVolume();
		}
	}
}

bool S_NGBackgroundMusicOn() {
	return music_background_on;
}

void S_NGBackgroundMusicStart(int32_t track, bool looping) {
	if (music_background_on)
		return;

	for (int32_t ch = 0; ch < MUSIC_HELD_CHANNELS; ch++) {
		ma_audio_stream_channel& c = channels[ch];
		music_held[ch] = MusicHeldChannel{};

		if (!c.device.pContext || !c.current_stream_active)
			continue;

		music_held[ch].slot = channel_map[ch];
		music_held[ch].position = c.seek_target >= 0 ? (uint64_t)c.seek_target : c.position;

		// TRNG's stop fades out over the long length (0x100c7c3c).
		if (NGMusicFades() && c.slides.load() && !c.current_stream_paused)
			MusicSlide(channel_map[ch], 0.0f, -1.0, ng_long_fade_ms, false);
		else
			MusicSetPaused(channel_map[ch], true);
	}

	music_background_on = true;
	music_held_still = false;
	music_held_silent_at = std::chrono::steady_clock::now() + std::chrono::milliseconds(NGMusicFades() ? ng_long_fade_ms + 50 : 0);
	S_SoundStopAllSamples();
	S_NGBackgroundMusicTick();

	if (track >= 0 && new_audio_system)
		S_CDPlayExt((uint8_t)track, MA_AUDIO_BACKGROUND_CHANNEL, looping, false);

	if (T4P_GETENV("T4P_DEBUG_MUSIC_FADES")) {
		fprintf(stderr, "[MUSIC] background music: track %d%s%s; held: track %d at %llu, track %d at %llu\n", track, looping ? " looped" : "",
		        new_audio_system ? "" : " (not played: the old sound engine)",
		        MusicIsHeld(0) ? (int32_t)channels[0].current_track : -1, (unsigned long long)music_held[0].position,
		        MusicIsHeld(1) ? (int32_t)channels[1].current_track : -1, (unsigned long long)music_held[1].position);
		fflush(stderr);
	}
}

void S_NGBackgroundMusicTick() {
	if (!music_background_on || music_held_still || std::chrono::steady_clock::now() < music_held_silent_at)
		return;

	for (int32_t ch = 0; ch < MUSIC_HELD_CHANNELS; ch++) {
		if (MusicIsHeld(ch))
			MusicSetPaused(channel_map[ch], true);
	}
	music_held_still = true;
}

void S_NGBackgroundMusicEnd() {
	if (!music_background_on)
		return;

	S_NGMusicStop(MA_AUDIO_BACKGROUND_CHANNEL);
	S_SoundStopAllSamples();

	for (int32_t ch = 0; ch < MUSIC_HELD_CHANNELS; ch++) {
		ma_audio_stream_channel& c = channels[ch];

		if (MusicIsHeld(ch)) {
			// From silence up over the short length, as a track that TRNG starts.
			if (c.slides.load())
				MusicSlide(channel_map[ch], 1.0f, -1.0, NGMusicFades() ? ng_short_fade_ms : 0, false);
			MusicSetPaused(channel_map[ch], true);
			c.seek_target = (ma_int64)music_held[ch].position;
			c.current_stream_finished = false;
		}
		MusicSetPaused(channel_map[ch], false);

		if (T4P_GETENV("T4P_DEBUG_MUSIC_FADES")) {
			fprintf(stderr, "[MUSIC] background music over: channel %d track %d%s\n", ch, (int32_t)c.current_track,
			        MusicIsHeld(ch) ? " goes on" : "");
			fflush(stderr);
		}
		music_held[ch].slot = -1;
	}

	music_background_on = false;
	music_held_still = false;
}

// TREP, the load screen (exe 0x47E5A6 -> 0xC48CF0 -> 0xC48D00): both handles
// out and stopped - AoD over 250 ms, Himalayan over a second (log 968).
void S_TrepMusicLoadFade() {
	if (!TrepMusic())
		return;

	for (int32_t ch = 0; ch < MA_AUDIO_STREAM_COUNT; ch++) {
		const int32_t slot = channel_map[ch];
		MusicSlide(slot, 0.0f, -1.0, TrepOps()->trep_music_load_fade_ms[MusicSlotLoops(slot) ? 0 : 1], true);
	}

	trep_music_first = true;
}

// TREP, every frame of LaraControl with Lara dead (exe 0x4303D6 -> 0xC48E20):
// bass slides both handles to 100 Hz and to silence over 500 ms, and stops
// them - and the slide starts anew from where it is on the next frame.
// (bass 2.3 computes a slide in whole volume steps of 100 and whole Hz from
// the slide's start value, ticking every 10 ms or slower, so restarted every
// 33 ms it stops falling near volume 15-20 and 115-120 Hz until the dead
// frames end - a 44 kHz track slowed some 380 times, below hearing; the port's
// float slide goes on to silence. Log 968.)
void S_TrepMusicDeathSlide() {
	if (!TrepMusic())
		return;

	for (int32_t ch = 0; ch < MA_AUDIO_STREAM_COUNT; ch++) {
		ma_audio_stream_channel& c = channels[ch];

		if (c.device.pContext && c.device.sampleRate)
			MusicSlide(channel_map[ch], 0.0f, (double)TrepOps()->trep_music_death_hz / (double)c.device.sampleRate,
			           TrepOps()->trep_music_death_ms, true);
	}

	trep_music_first = true;
	trep_music_dying = true;
}

// TREP's FURR DAMP_LOOPED n, ms (log 889): `BASS_ChannelSlideAttributes(<looped
// handle 0xD8C090>, -1, max(music volume - n, 0), 0, ms)` - the looped track
// slides to the music volume less n; the next looped track or a finished
// one-shot (TrepOneShotGone) brings it back. bass's volume is 0..100 like
// MusicVolume, and the port's gain is relative to MusicVolume (TrepDuckGain).
void S_TrepMusicDampLooped(int32_t less, uint32_t ms) {
	if (!TrepMusic() || MusicVolume <= 0)
		return;

	const int32_t volume = MusicVolume - less > 0 ? MusicVolume - less : 0;
	const float gain = (float)volume / (float)MusicVolume;

	for (int32_t ch = 0; ch < MA_AUDIO_STREAM_COUNT; ch++) {
		if (MusicSlotLoops(channel_map[ch]) && MusicSlotSounding(channel_map[ch]))
			MusicSlide(channel_map[ch], gain > 1.0f ? 1.0f : gain, -1.0, ms, false);
	}
}

// TREP, every frame the options' music row is selected (tomb4's ACMSetVolume,
// 0x47A61D -> 0x46BEF9 -> 0xC48DA0): `BASS_ChannelSetAttributes(h, 0, music
// volume, 0)` on the looped and on the one-shot handle - the music volume and
// the track's own rate. A looped track ducked under a one-shot comes up to the
// full volume at once (log 968). The tracks fading out under a successor are
// no longer in those two handles and are not touched; an attribute that is
// sliding goes on sliding (see MusicSet).
void S_TrepMusicOptionsVolume() {
	if (!TrepMusic() || !TrepOps()->trep_music_volume_set)
		return;

	for (int32_t ch = 0; ch < MA_AUDIO_STREAM_COUNT; ch++) {
		if (MusicSlotSounding(channel_map[ch]))
			MusicSet(channel_map[ch], 1.0f);
	}
}

void S_CDStopExt(uint8_t channel_id) {
	if (IsUsingNewAudioSystem()) {
		if (NGMusicFades())
			S_NGMusicStop(channel_id);
		else
			stop_track_on_stream_channel(channel_id);
	} else {
		S_CDStop();
	}
}

void S_StartSyncedAudio(int32_t track) {
	S_CDStop();
	S_CDPlay(track, 2);
}

void S_Reset() {
	new_audio_system = false;
	old_cd_trigger_mode = true;
	music_background_on = false;
	music_held_still = false;
	music_suspended = 0;

	for (int32_t i = 0; i < MA_AUDIO_STREAM_COUNT; i++) {
		channels[i].current_stream_length = 0;
		channels[i].current_stream_loops = false;
		channels[i].current_stream_paused = false;
		channels[i].current_stream_finished = false;
		channels[i].current_stream_mode = StreamMode::STREAM_ONESHOT_AND_RESTORE_ATMOSPHERE;
		channels[i].current_stream_active = false;
		channels[i].current_track = -1;
		channels[i].current_volume = 100;
		channels[i].volume_fixed = false;
		channels[i].volume_ms = 0;
	}

	ACMSetVolume();
}

// TRNG's ACMSetVolume (patch 0x6c: SetVolumeBass(-1), 0x10099bf9), reached from
// the options' music row every frame it is selected and from a script's write
// of the music volume (0x1009bd44): every channel's BASS volume is set to the
// music volume - a flipeffect 133 loudness ends there (log 1168).
void S_NGMusicOptionsVolume() {
	if (!NGMusicFades())
		return;

	for (int32_t i = 0; i < MA_AUDIO_STREAM_COUNT; i++) {
		channels[i].volume_fixed = false;
		channels[i].volume_ms = 0;
		channels[i].current_volume = 100;
	}

	ACMSetVolume();
}

void S_AudioUpdate() {
	// Release what a slide has stopped: tails, and (TREP) the two channels
	// after a load fade or a death.
	const bool trep = TrepMusic();

	for (int32_t slot = 0; slot < MA_AUDIO_POOL_COUNT; slot++) {
		ma_audio_stream_channel& c = channel_pool[slot];

		if (!c.device.pContext || !c.slides.load() || !c.ended.load())
			continue;

		const bool was_oneshot = c.is_tail ? c.tail_was_oneshot : !MusicSlotLoops(slot);

		MusicLog("released", slot, c.gain, (float)c.rate, 0);

		if (MusicChannelOfSlot(slot) >= 0)
			stop_track_on_stream_channel(MusicChannelOfSlot(slot));
		else
			MusicReleaseSlot(slot);

		if (trep && was_oneshot)
			TrepOneShotGone();
	}

	// TRNG's flipeffect 133 slide (log 940).
	for (int32_t i = 0; i < MA_AUDIO_STREAM_COUNT; i++) {
		if (channels[i].volume_ms) {
			ACMSetVolume();
			break;
		}
	}

	for (int32_t i = 0; i < MA_AUDIO_STREAM_COUNT; i++) {
		bool should_callback = false;
		ma_mutex_lock(&channels[i].device.startStopLock);
		{
			if (channels[i].current_stream_finished) {
				should_callback = true;
			}
		}
		ma_mutex_unlock(&channels[i].device.startStopLock);
		if (MusicIsHeld(i))
			continue;   // it goes on from where it was held
		if (should_callback)
			track_complete_callback(i);
	}
}

// Called when the window loses its focus (TRNG's BASS_Pause, Patch_6E) and, by the port's decision, when the
// inventory opens. Plugin_BASS's streams are held with the music (log 1121; on Windows they play on under the inventory).
void S_PauseAudio() {
	S_PluginBassPauseAll(true);
	for (int32_t i = 0; i < MA_AUDIO_POOL_COUNT; i++) {
		if (channel_pool[i].device.pContext) {
			ma_mutex_lock(&channel_pool[i].device.startStopLock);
			{
				channel_pool[i].current_stream_paused = true;
			}
			ma_mutex_unlock(&channel_pool[i].device.startStopLock);
		} else {
			channel_pool[i].current_stream_paused = true;
		}
	}
}

void S_CDSetChannelVolume(uint8_t volume, uint8_t channel) {
	if (IsUsingNewAudioSystem()) {
		ma_audio_stream_channel& c = channels[channel];

		// TRNG 0x1009a111 (flipeffect 133; logs 940, 1168): nothing without a
		// track on the channel; else its BASS volume slides from where it is
		// to <&> / 100 over the long fade-out length - the track's own
		// loudness, in place of the music volume, until the next track there
		// or the options' music row (S_NGMusicOptionsVolume).
		if (NGMusicFades()) {
			if (!c.device.pContext || !c.current_stream_active)
				return;

			c.volume_from = c.volume_fixed ? MusicAppliedVolume(c) : (float)MusicVolume;
			c.volume_t0 = std::chrono::steady_clock::now();
			c.volume_ms = ng_long_fade_ms;
			c.current_volume = volume;
			c.volume_fixed = true;
			MusicLog("volume slide", channel_map[channel], c.volume_from / 100.0f, (float)volume / 100.0f, c.volume_ms);
			ACMSetVolume();
			return;
		}

		c.current_volume = volume;
		ACMSetVolume();
	}
}

void S_UnpauseAudio() {
	S_PluginBassPauseAll(false);
	for (int32_t i = 0; i < MA_AUDIO_POOL_COUNT; i++) {
		// The window's focus comes back in an inventory with its own music.
		if (music_held_still && MusicChannelOfSlot(i) >= 0 && MusicIsHeld(MusicChannelOfSlot(i)))
			continue;

		if (channel_pool[i].device.pContext) {
			ma_mutex_lock(&channel_pool[i].device.startStopLock);
			{
				channel_pool[i].current_stream_paused = false;
			}
			ma_mutex_unlock(&channel_pool[i].device.startStopLock);
		} else {
			channel_pool[i].current_stream_paused = false;
		}
	}
}

void S_CDSeek(int32_t channel_id, int64_t frame) {
	ma_decoder* pDecoder = &channels[channel_id].decoder;
	if (pDecoder == NULL) {
		return;
	}

	// A place past the end of a looped track - the savegames of the builds before
	// log 1235 hold such - is the place in its present round.
	if (frame > 0 && channels[channel_id].current_stream_loops && channels[channel_id].current_stream_length)
		frame %= (int64_t)channels[channel_id].current_stream_length;

	channels[channel_id].seek_target = frame;
}

void SetUsingNewAudioSystem(bool enabled) {
	new_audio_system = enabled;
}

void SetUsingOldTriggerMode(bool enabled) {
	old_cd_trigger_mode = enabled;
}

bool IsUsingNewAudioSystem() {
	return new_audio_system;
}

bool IsUsingOldCDTriggerMode() {
	return old_cd_trigger_mode;
}

void FillADPCMBuffer(char* p, int32_t track) {
	// Dummied out, kept around for now for frontend compatibility.
}

#endif
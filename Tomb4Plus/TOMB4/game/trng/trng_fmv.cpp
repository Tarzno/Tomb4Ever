// TRNG's videos - trng_fmv.h says where this comes from.

#include "../../tomb4/pch.h"
#include "trng_fmv.h"
#include "trng.h"
#include "trng_extra_state.h"
#include "trng_flipeffect.h"
#include "trng_flep_patches.h"
#include "trng_globaltrigger.h"
#include "trng_progressive_action.h"
#include "trng_script_parser.h"
#include "../gameflow.h"
#include "../control.h"
#include "../tomb4fx.h"
#include "../../specific/audio.h"
#include "../../specific/cmdline.h"      // fmvs_disabled
#include "../../specific/dxsound.h"
#include "../../specific/function_stubs.h"
#include "../../specific/function_table.h"
#include "../../specific/gamemain.h"
#include "../../specific/input.h"
#include "../../specific/platform.h"     // working_dir_path
#include "../../specific/time.h"
#include "../../specific/video_player.h"
#include "../../specific/winmain.h"

#include <chrono>
#include <filesystem>
#include <string>
#include <thread>

namespace {

constexpr int32_t FMV_COUNT = 128;       // a number is the low seven bits of the script's byte
constexpr uint8_t FMV_NUMBER = 0x7F;
constexpr uint8_t FMV_ESCAPE = 0x80;

// Customize=CUST_FMV_CUTSCENE's flags. FMV_PRE_CACHE has TRNG read the folder of the videos once at a
// level's start, so Windows has it in its cache; there is nothing to do for it here.
constexpr uint16_t FMV_FADE_OUT = 0x01;
constexpr uint16_t FMV_SHORT_BLACK_RESTART = 0x02;
constexpr uint16_t FMV_LONG_BLACK_RESTART = 0x04;
constexpr uint16_t FMV_NO_AUDIO_RESTART = 0x08;
constexpr uint16_t FMV_OPTIONS = 0x1F;

constexpr uint16_t FADE_OUT_FRAMES = 30; // from the order to the video, when the screen fades out first
constexpr int16_t FADE_SPEED = 30;       // dark, or light again, after nine frames

uint16_t fmv_options[MAX_NG_LEVELS];

// The FMV= lines met so far. TRNG appends each to a list (VetFmv, no bound) and takes the FIRST one with the
// number asked for; a table by number gives the same answer.
bool fmv_known[FMV_COUNT];
uint8_t fmv_value[FMV_COUNT];

bool fmv_shown[FMV_COUNT];               // VetFmvEseguiti: in a savegame, and with Lara from level to level of a hub
int32_t wrong_number = -1, told_shown = -1;   // told once, not in every frame Lara stands on the trigger

int32_t title_video = -1;                // the [Title] record
bool title_every_time = false;
bool title_video_waits = false;          // TitleFmv != -1: this visit of the title still has it to show
bool title_video_shown = false;          // TestFmvTitlePerformed: once in a run of the program

int32_t fmv_due = -1;                    // IndiceFmvAttivato

// From the order to the end of the video.
bool fmv_on_its_way = false;
bool fmv_wants_fade = false;             // the fade-out has not begun
bool fmv_faded_out = false;              // TestFattoFadeOut
NGSuspendedMusic fmv_music{};            // what played at the order
NGSuspendedMusic fmv_newer_music{};      // what the level has started between the order and the video

uint16_t Options() {
	return gfCurrentLevel >= 0 && gfCurrentLevel < MAX_NG_LEVELS ? fmv_options[gfCurrentLevel] : 0;
}

bool Trace() {
	return T4P_GETENV("T4P_DEBUG_FMV") != nullptr;
}

// T4P_DEBUG_FMV: each frame from an order to a second and a half after the video, what is on the screen.
void TraceFrame() {
	static int32_t after = 0;
	if (fmv_on_its_way)
		after = 45;
	else if (after > 0)
		after--;
	if (!after || !Trace())
		return;
	static const char *const SCREEN[] = { "shown", "held", "black" };
	fprintf(stderr, "FMV: gc=%u frame: screen %s, dark %d of 255%s, keys locked %#x\n", (uint32_t)GlobalCounter,
	        SCREEN[ng_drawing_state], (int32_t)ScreenFade, ScreenFading ? ", a fade runs" : "", NGGetBlockedInputNow());
	fflush(stderr);
}

bool SameName(const std::string &a, const std::string &b) {
	return a.size() == b.size() && platform_strcicmp(a.c_str(), b.c_str()) == 0;
}

// The folders in TRNG's order (TrovaFileFMV, 0x10026030).
const char *const FMV_FOLDERS[] = { "FMVs", "", "store" };

// A folder of the game by its name in any case, with a slash behind it; "" = the game's own.
std::string GameFolder(const char *name) {
	if (!name[0])
		return working_dir_path;
	std::error_code ec;
	for (const auto &entry : std::filesystem::directory_iterator(working_dir_path, ec)) {
		const std::string found = entry.path().filename().string();
		if (SameName(found, name) && entry.is_directory(ec))
			return working_dir_path + found + "/";
	}
	return "";
}

// The file of video `number`, or ""; with -1 the first file that could be one.
std::string FindVideo(int32_t number) {
	const std::string extension = GFVideoExtension();
	for (const char *name : FMV_FOLDERS) {
		const std::string folder = GameFolder(name);
		if (folder.empty())
			continue;
		std::error_code ec;
		for (const auto &entry : std::filesystem::directory_iterator(folder, ec)) {
			const std::string file = entry.path().filename().string();
			if (number >= 0) {
				if (!SameName(file, "fmv" + std::to_string(number) + extension))
					continue;
			} else {
				if (file.size() <= 3 + extension.size() || !SameName(file.substr(0, 3), "fmv") ||
				    !SameName(file.substr(file.size() - extension.size()), extension))
					continue;
				const std::string digits = file.substr(3, file.size() - 3 - extension.size());
				if (digits.find_first_not_of("0123456789") != std::string::npos)
					continue;
			}
			if (entry.is_regular_file(ec))
				return folder + file;
		}
	}
	return "";
}

// The fade to black before a video. TRNG asks for it once, at the order, and the engine refuses it while
// another fade runs - the light of a level's start; here it follows that one (the port's ruling, log 1269).
// A screen that is dark already is not lit again for it.
void FadeOutStep() {
	if (!fmv_on_its_way || !fmv_wants_fade || ScreenFading || ng_drawing_state != NG_DRAW_STATE_ACTIVE)
		return;
	if (ScreenFade != 255 || dScreenFade != 255)
		SetScreenFadeOut(FADE_SPEED, 0);
	fmv_wants_fade = false;
	fmv_faded_out = true;
}

// From here on the keys are locked (NGFmvOnItsWay) and the music waits.
void StartOfOrder() {
	if (fmv_on_its_way)
		return;
	fmv_on_its_way = true;
	fmv_faded_out = false;
	fmv_wants_fade = (Options() & FMV_FADE_OUT) != 0 && ng_drawing_state == NG_DRAW_STATE_ACTIVE;
	S_NGMusicSuspend(&fmv_music, NG_MUSIC_BOTH_CHANNELS);
	FadeOutStep();
}

// An order that came with a savegame (flipeffect 97 saves without asking, in any frame) or from the hub: its
// record runs, the rest is done here.
void OrderOfASavegame() {
	if (fmv_on_its_way)
		return;
	StartOfOrder();
	if (Trace()) {
		fprintf(stderr, "FMV: gc=%u level %d: the savegame or the hub brought a video that is on its way\n", (uint32_t)GlobalCounter, (int32_t)gfCurrentLevel);
		fflush(stderr);
	}
}

// What the game changes at the end of a video is to be done before it is seen again.
void BlackRestart() {
	if (!(Options() & (FMV_LONG_BLACK_RESTART | FMV_SHORT_BLACK_RESTART)))
		return;
	// The time of an older one is not this one's.
	for (int32_t i = 0; i < progressive_action_count && i < NG_MAX_PROGRESSIVE_ACTIONS; i++) {
		if (progressive_actions[i].type == AZ_HIDE_SCREEN)
			progressive_actions[i].type = AZ_NONE;
	}
	if (Options() & FMV_LONG_BLACK_RESTART) {
		hide_screen_for_time(1, true);
	} else {
		hide_screen_for_time(0, true);
		if (NGProgressiveAction *action = NGCreateProgressiveAction()) {
			action->type = AZ_HIDE_SCREEN;
			action->duration = 2;
		} else {
			ng_drawing_state = NG_DRAW_STATE_ACTIVE;
		}
	}
}

// The order is over, one way or the other: the keys, the music and the picture are the game's again.
void EndOfVideo(bool game_goes_on) {
	if (!fmv_on_its_way)
		return;
	fmv_on_its_way = false;
	// TestNoUpdate = false, also when flipeffect 54 had hidden the screen before the video (0x10025c84).
	ng_drawing_state = NG_DRAW_STATE_ACTIVE;
	if (!game_goes_on)
		return;
	if (Options() & FMV_NO_AUDIO_RESTART) {
		for (NGSuspendedMusic::Channel &channel : fmv_music.channel)   // silence; a track begun since the order plays on
			channel.track = -1;
	}
	S_NGMusicResume(&fmv_newer_music, -1, -1);   // first: what has a newer track now leaves it its channel
	S_NGMusicResume(&fmv_music, -1, -1);
	if (fmv_faded_out)
		SetScreenFadeIn(FADE_SPEED);
	BlackRestart();
}

} // namespace

void NGFmvScriptRecord(uint8_t value) {
	const int32_t number = value & FMV_NUMBER;
	if (fmv_known[number])
		return;
	fmv_known[number] = true;
	fmv_value[number] = value;
	if (Trace()) {
		fprintf(stderr, "FMV: level %d: the script names video %d%s\n", (int32_t)gfCurrentLevel, number,
		        value & FMV_ESCAPE ? ", Escape ends it" : "");
		fflush(stderr);
	}
}

void NGFmvSetTitleVideo(int32_t number, bool every_time) {
	title_video = number;
	if (every_time)
		title_every_time = true;
}

void NGFmvSetOptions(int32_t level, uint16_t flags) {
	if (flags == 0xFFFF)   // IGNORE, or a record without the word
		return;
	if (flags & ~FMV_OPTIONS)
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "CUST_FMV_CUTSCENE: FMV_ flags %#x are not known (level %d)", flags & ~FMV_OPTIONS, level);
	// [Title]'s are every level's until the level sets its own.
	for (int32_t i = level; i < (level == 0 ? MAX_NG_LEVELS : level + 1); i++)
		fmv_options[i] = flags;
}

bool NGFmvWasShown(int32_t number) {
	return number >= 0 && number < FMV_COUNT && fmv_shown[number];
}

void NGFmvSetShown(int32_t number, bool shown) {
	if (number >= 0 && number < FMV_COUNT)
		fmv_shown[number] = shown;
}

bool NGFmvOnItsWay() {
	return fmv_on_its_way;
}

void NGFmvAfterLoad(bool save_is_ports) {
	if (save_is_ports || NGGetDisabledInput() != 0xFFFFFFFFu)
		return;
	for (int32_t i = 0; i < progressive_action_count && i < NG_MAX_PROGRESSIVE_ACTIONS; i++) {
		if (progressive_actions[i].type == AZ_PREPARE_MOVIE)
			NGSetDisabledInput(0);
	}
}

void NGFmvLevelStart() {
	memset(fmv_shown, 0, sizeof(fmv_shown));   // a savegame's or the hub's are read after this
	wrong_number = told_shown = -1;
	fmv_due = -1;
	if (fmv_on_its_way) {
		// The level ended between the order and the video. TRNG forgets the video too (in a hub it waits with
		// the level, record and all), but leaves the screen hidden for good (1.3.0.7; the newer source shows it
		// again at a level's start).
		fmv_on_its_way = false;
		fmv_music = fmv_newer_music = NGSuspendedMusic{};   // S_Reset has let go of the channels
		ng_drawing_state = NG_DRAW_STATE_ACTIVE;
		if (Trace()) {
			fprintf(stderr, "FMV: level %d starts: the video ordered in the last level is forgotten; keys locked now %#x\n", (int32_t)gfCurrentLevel,
			        NGGetBlockedInputNow());
			fflush(stderr);
		}
	}
	title_video_waits = gfCurrentLevel == 0 && title_video >= 0;
}

void NGFmvTrigger(int32_t number) {
	if (number < 0 || number >= FMV_COUNT) {
		if (wrong_number == number)
			return;
		wrong_number = number;
		NGLog(NG_LOG_TYPE_ERROR, "FMV: there is no video number %d", number);
		return;
	}
	if (fmv_shown[number]) {
		if (Trace() && told_shown != number) {
			told_shown = number;
			fprintf(stderr, "FMV: gc=%u level %d: video %d was shown before\n", (uint32_t)GlobalCounter, (int32_t)gfCurrentLevel, number);
			fflush(stderr);
		}
		return;
	}
	fmv_shown[number] = true;

	if (!fmv_known[number]) {
		NGLog(NG_LOG_TYPE_ERROR, "FMV: no FMV= line in the script names video %d", number);
		return;
	}

	const std::string file = FindVideo(number);
	if (file.empty()) {
		NGLog(NG_LOG_TYPE_ERROR, "FMV: video %d is not in the game's folder: fmv%d%s", number, number, GFVideoExtension());
		return;
	}

	// Nothing to play it with, or the player wants no videos: it counts as seen and finished, so what the
	// level does at its end is done. (TRNG's "no FMVs" setting ignores the order, and a GlobalTrigger that
	// waits for the video's end waits for ever; where Windows has no decoder the video ends at once.) So does
	// what the script asks for after a video: the silence, and the dark while the level changes something.
	if (fmvs_disabled || T4PFFmpegPath().empty()) {
		Log(1, "FMV: video %d is skipped: %s", number, fmvs_disabled ? "the settings say NoFMV" : "no FFmpeg found (README.txt)");
		NGSetLastCompletedFmv(number);
		if (Options() & FMV_NO_AUDIO_RESTART)
			S_NGMusicStop(-1);
		BlackRestart();
		return;
	}

	NGProgressiveAction *action = NGCreateProgressiveAction();
	if (!action)
		return;
	// A hidden screen needs no fade; one that is held black (flipeffect 54) stays black.
	const bool fade_out = (Options() & FMV_FADE_OUT) != 0 && ng_drawing_state == NG_DRAW_STATE_ACTIVE;
	action->type = AZ_PREPARE_MOVIE;
	action->item_index = (int16_t)fmv_value[number];
	action->duration = fade_out ? FADE_OUT_FRAMES : 2;
	if (!fade_out && ng_drawing_state == NG_DRAW_STATE_ACTIVE)
		ng_drawing_state = NG_DRAW_STATE_FROZEN;

	StartOfOrder();

	if (Trace()) {
		fprintf(stderr, "FMV: gc=%u level %d: video %d ordered, options %#x%s: %s\n", (uint32_t)GlobalCounter, (int32_t)gfCurrentLevel, number,
		        Options(), fade_out ? ", fading out" : "", file.c_str());
		fflush(stderr);
	}
}

void NGFmvFrame() {
	TraceFrame();
	if (!fmv_on_its_way) {
		for (int32_t i = 0; i < progressive_action_count && i < NG_MAX_PROGRESSIVE_ACTIONS; i++) {
			if (progressive_actions[i].type == AZ_PREPARE_MOVIE)
				OrderOfASavegame();
		}
	}
	FadeOutStep();

	// FineCiclo's head (0x1005fc00 ff.): the record is used up by one visit of the title, and without
	// TestMultiPlay by the first one.
	if (gfCurrentLevel != 0 || !title_video_waits)
		return;
	title_video_waits = false;
	if (title_video_shown)
		return;
	if (!title_every_time)
		title_video_shown = true;
	NGFmvTrigger(title_video);
}

bool NGFmvMayStart() {
	// 0x1004fa7f: it waits for the end of the fade, and the dark picture is held from then on.
	if (!(Options() & FMV_FADE_OUT) || ng_drawing_state != NG_DRAW_STATE_ACTIVE)
		return true;
	if (fmv_wants_fade || ScreenFading)
		return false;
	ng_drawing_state = NG_DRAW_STATE_FROZEN;
	return true;
}

void NGFmvSetDue(int32_t value) {
	OrderOfASavegame();
	fmv_due = value & (FMV_NUMBER | FMV_ESCAPE);
}

bool NGFmvIsDue() {
	return fmv_due != -1;
}

void NGFmvOutGame() {
	if (fmv_due == -1)
		return;
	const int32_t number = fmv_due & FMV_NUMBER;
	const bool escape_ends_it = (fmv_due & FMV_ESCAPE) != 0;
	fmv_due = -1;
	fmv_shown[number] = true;

	const std::string file = FindVideo(number);
	if (file.empty()) {   // gone since the order
		EndOfVideo(true);
		return;
	}

	if (App.dx.InScene)
		_EndScene();
	// What the level has started since the order waits as well. TRNG stops what plays at the order only, and
	// the rest sounds under the video (the port's ruling, log 1269).
	S_NGMusicSuspend(&fmv_newer_music, NG_MUSIC_BOTH_CHANNELS);
	S_SoundStopAllSamples();

	// A savegame's order may meet the setting "no videos": over at once, as any other then.
	const VideoResult result = fmvs_disabled ? VideoResult::SKIPPED : T4PPlayVideo(file, escape_ends_it);
	Log(2, "FMV: video %d %s", number, fmvs_disabled ? "is skipped: the settings say NoFMV" : T4PVideoResultName(result));
	if (result == VideoResult::QUIT) {
		EndOfVideo(false);
		return;
	}

	// The key that ended the video is not the game's (TerminaDopoFilmato waits for both).
	while (!MainThread.ended && (InputEscapeDown() || InputRawKeyDown(T4P_KEY_SPACE)))
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	SetDebounce = true;

	EndOfVideo(true);
	NGSetLastCompletedFmv(number);   // a video that could not be shown has ended as well, as on Windows
	TIME_Reset();                    // the video is no game time

	if (Trace()) {
		fprintf(stderr, "FMV: gc=%u level %d: video %d is over, the game goes on\n", (uint32_t)GlobalCounter, (int32_t)gfCurrentLevel, number);
		fflush(stderr);
	}
}

static std::string TrepVideoFile(int32_t number);
bool NGFmvGameHasVideos() {
	if (!ng_script_is_trng)
		return NGFlepExePatches()->trep_bink_player && !TrepVideoFile(-1).empty();
	return !FindVideo(-1).empty();
}

// "fmv\\fmv%02d.bik" of the game's folder; -1: any of them.
static std::string TrepVideoFile(int32_t number) {
	const std::string folder = GameFolder("fmv");
	char name[24];
	snprintf(name, sizeof(name), "fmv%02d.bik", number);
	if (folder.empty())
		return "";
	std::error_code ec;
	for (const auto &entry : std::filesystem::directory_iterator(folder, ec)) {
		const std::string file = entry.path().filename().string();
		const bool wanted = number >= 0 ? SameName(file, name)
		                                : file.size() == 9 && SameName(file.substr(0, 3), "fmv") && SameName(file.substr(5), ".bik");
		if (wanted && entry.is_regular_file(ec))
			return folder + file;
	}
	return "";
}

int32_t TrepPlayVideo(int32_t number) {
	if (number < 0 || number > 31)
		return 0;
	if (FmvSceneTriggered & 1u << number)
		return 1;
	FmvSceneTriggered |= 1u << number;
	S_CDStop();
	if (fmvs_disabled) {
		Log(2, "FMV: video %d is skipped: the settings say NoFMV", number);
		return 0;
	}

	const std::string file = TrepVideoFile(number);
	if (file.empty() || T4PFFmpegPath().empty()) {
		Log(1, "FMV: video %d is skipped: %s", number, file.empty() ? "the game's fmv folder has no such file" : "no FFmpeg found (README.txt)");
		return 0;
	}

	if (App.dx.InScene)
		_EndScene();
	S_SoundStopAllSamples();
	const VideoResult result = T4PPlayVideo(file, true);
	Log(2, "FMV: video %d %s", number, T4PVideoResultName(result));
	if (result == VideoResult::QUIT)
		return 0;

	while (!MainThread.ended && (InputEscapeDown() || InputRawKeyDown(T4P_KEY_SPACE)))   // the key was the video's
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	SetDebounce = true;
	TIME_Reset();
	return 0;
}

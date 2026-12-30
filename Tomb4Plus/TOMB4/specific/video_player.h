#pragma once
#include <string>

// The video player (log 1268). It decodes nothing itself: it runs the `ffmpeg` PROGRAM the player has
// installed and takes pictures and sound from it through pipes. FFmpeg is neither linked nor shipped
// (the port's decision) - and as a program of its own it can be upgraded at any time
// without this engine noticing, which its libraries could not.
//
// The game side - which file, when, what follows - is game/trng/trng_fmv.cpp.

// The ffmpeg to run, or "" when there is none. Looked for, in this order: config.ini's [tomb4]
// `ffmpeg_path`, Homebrew's and MacPorts' folders (a program started from the Finder has none of them
// in its PATH), the PATH. Never in the game's folder. Looked up anew while none is found, so an FFmpeg
// installed while a game runs is found too.
const std::string &T4PFFmpegPath();

// For the settings window, which shows and changes `ffmpeg_path` (nothing here is remembered):
std::string T4PFFmpegAutomatic();                          // the one found without the setting, or ""
std::string T4PFFmpegNamedBy(const std::string &setting);  // the program, or the one in that folder; or ""
std::string T4PFFmpegVersion(const std::string &program);  // runs it; "" when it does not answer as FFmpeg does

enum class VideoResult {
	PLAYED,      // to its end
	SKIPPED,     // Escape
	NO_FFMPEG,
	FAILED,      // not one picture came out of the file, or the pictures stopped coming
	QUIT,        // the window was closed meanwhile
	UNSEEN,      // a run without a window (CONVERT=, FACTS=): not played
};

// Plays the file over the whole window and comes back when it is over. Game thread, outside a scene.
VideoResult T4PPlayVideo(const std::string &path, bool escape_skips);
const char *T4PVideoResultName(VideoResult result);

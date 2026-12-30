// The video player (log 1268) - video_player.h says what it is.
//
// Two ffmpeg processes for a video: one sends the pictures as yuv4mpegpipe (a text header with size and
// frame rate, then raw frames - so nothing has to be asked of the file beforehand), one the sound as raw
// 48 kHz stereo. Each has a thread here that empties its pipe into a small store; a full store lets the
// pipe fill up, and ffmpeg waits. The game thread shows the picture whose time has come. The clock is the
// sound device's, carried between its blocks - and after the sound's end - by the system's.

#include "../tomb4/pch.h"
#include "video_player.h"
#include "audio.h"       // T4PAudioMuted
#include "bgfx.h"
#include "dxshell.h"
#include "function_stubs.h"
#include "function_table.h"
#include "gamemain.h"
#include "input.h"
#include "platform.h"
#include "winmain.h"
#include "../tomb4/mod_config.h"
#include "../tomb4/save_convert.h"

#define STB_VORBIS_HEADER_ONLY // the implementation is in dxsound.cpp, with miniaudio's
#include "extras/stb_vorbis.c"
#include "miniaudio.h"

#include <SDL.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cmath>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
#endif

bool OpenRegistry(const char *section_key);
void CloseRegistry();
bool REG_ReadString(char *SubKeyName, char *value, int32_t length, char *defaultValue);

namespace {

constexpr int32_t VIDEO_MAX_WIDTH = 1920;    // larger videos are sent in this size
constexpr int32_t VIDEO_MAX_HEIGHT = 1080;
constexpr size_t VIDEO_FRAMES_AHEAD = 6;
constexpr uint32_t SOUND_RATE = 48000;
constexpr uint32_t SOUND_FRAMES_AHEAD = SOUND_RATE;   // one second
// How long ffmpeg may say nothing before the video is given up: at first macOS may have to check the
// program it has never run, later nothing excuses it.
constexpr double FIRST_PICTURE_TIMEOUT = 20.0;
constexpr double NEXT_PICTURE_TIMEOUT = 10.0;

double SecondsNow() {
	return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool VideoTrace() {
	return T4P_GETENV("T4P_DEBUG_FMV") != nullptr;
}

#ifndef _WIN32

bool IsProgram(const std::string &path) {
	struct stat st;
	return path.size() > 1 && path[0] == '/' && stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode) && access(path.c_str(), X_OK) == 0;
}

std::string FindFFmpeg() {
	// T4P_DEBUG_FFMPEG=<path>: this one and no other; "none" plays the Mac without FFmpeg.
	if (const char *dbg = T4P_GETENV("T4P_DEBUG_FFMPEG"))
		return IsProgram(dbg) ? dbg : "";

	char setting[1024] = {};
	OpenRegistry("tomb4");
	REG_ReadString((char *)"ffmpeg_path", setting, sizeof(setting) - 1, (char *)"");
	CloseRegistry();
	if (setting[0]) {
		const std::string named = T4PFFmpegNamedBy(setting);
		if (!named.empty())
			return named;
		static bool told = false;
		if (!told)
			Log(1, "config.ini: ffmpeg_path = %s is no program - looking in the usual places", setting);
		told = true;
	}
	return T4PFFmpegAutomatic();
}

// One running ffmpeg: what it writes to its standard output comes out of `fd`.
struct Process {
	pid_t pid = -1;
	int fd = -1;

	bool Start(const std::string &program, const std::vector<std::string> &args, int error_fd) {
		int ends[2];
		if (pipe(ends) != 0)
			return false;
		fcntl(ends[0], F_SETFD, FD_CLOEXEC);
		fcntl(ends[1], F_SETFD, FD_CLOEXEC);

		std::vector<char *> argv;
		argv.push_back((char *)program.c_str());
		for (const std::string &a : args)
			argv.push_back((char *)a.c_str());
		argv.push_back(nullptr);

		posix_spawn_file_actions_t files;
		posix_spawn_file_actions_init(&files);
		posix_spawn_file_actions_addopen(&files, 0, "/dev/null", O_RDONLY, 0);
		posix_spawn_file_actions_adddup2(&files, ends[1], 1);
		posix_spawn_file_actions_adddup2(&files, error_fd, 2);

		// Its own signal settings, and none of this program's open files: a pipe's second writer
		// would keep the reader waiting for an end that never comes.
		posix_spawnattr_t attr;
		posix_spawnattr_init(&attr);
		sigset_t none, defaults;
		sigemptyset(&none);
		sigemptyset(&defaults);
		sigaddset(&defaults, SIGPIPE);
		posix_spawnattr_setsigmask(&attr, &none);
		posix_spawnattr_setsigdefault(&attr, &defaults);
		short flags = POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF;
#ifdef __APPLE__
		flags |= POSIX_SPAWN_CLOEXEC_DEFAULT;
#endif
		posix_spawnattr_setflags(&attr, flags);

		const int rc = posix_spawn(&pid, program.c_str(), &files, &attr, argv.data(), environ);
		posix_spawnattr_destroy(&attr);
		posix_spawn_file_actions_destroy(&files);
		close(ends[1]);
		if (rc != 0) {
			Log(1, "Video: %s does not start: %s", program.c_str(), strerror(rc));
			close(ends[0]);
			pid = -1;
			return false;
		}
		fd = ends[0];
		return true;
	}

	// Ends it if it still runs. The thread that reads `fd` sees the end of the stream then.
	void Kill() {
		if (pid > 0)
			kill(pid, SIGKILL);
	}

	void Finish() {
		if (pid > 0) {
			int status = 0;
			while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
			pid = -1;
		}
		if (fd >= 0) {
			close(fd);
			fd = -1;
		}
	}
};

// All of `size` bytes, or false at the end of the stream.
bool ReadWhole(int fd, void *to, size_t size) {
	uint8_t *p = (uint8_t *)to;
	while (size > 0) {
		const ssize_t n = read(fd, p, size);
		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0)
			return false;
		p += n;
		size -= (size_t)n;
	}
	return true;
}

// A line of the stream without its newline; the stream's lines are short.
bool ReadLine(int fd, std::string *line) {
	line->clear();
	for (char c; ReadWhole(fd, &c, 1);) {
		if (c == '\n')
			return true;
		if (line->size() >= 1024)
			return false;
		line->push_back(c);
	}
	return false;
}

// Full-range BT.709, as the filter chain below asks for, to the textures' BGRA.
void YuvToBgra(const uint8_t *y, const uint8_t *u, const uint8_t *v, size_t count, uint8_t *bgra) {
	for (size_t i = 0; i < count; i++) {
		const int32_t luma = ((int32_t)y[i] << 16) + 32768;
		const int32_t cb = (int32_t)u[i] - 128, cr = (int32_t)v[i] - 128;
		const int32_t r = (luma + 103206 * cr) >> 16;
		const int32_t g = (luma - 12276 * cb - 30679 * cr) >> 16;
		const int32_t b = (luma + 121609 * cb) >> 16;
		bgra[i * 4 + 0] = (uint8_t)(b < 0 ? 0 : b > 255 ? 255 : b);
		bgra[i * 4 + 1] = (uint8_t)(g < 0 ? 0 : g > 255 ? 255 : g);
		bgra[i * 4 + 2] = (uint8_t)(r < 0 ? 0 : r > 255 ? 255 : r);
		bgra[i * 4 + 3] = 255;
	}
}

struct Pictures {
	std::mutex mutex;
	std::condition_variable room, news;
	bool header = false;
	int32_t width = 0, height = 0;
	double frame_seconds = 0;
	std::deque<std::vector<uint8_t>> ready;   // BGRA, in their order
	std::vector<std::vector<uint8_t>> spare;
	bool over = false;                        // the stream's end, or its first nonsense
	bool stop = false;
	int64_t received = 0;

	bool ReadHeader(int fd) {
		std::string line;
		if (!ReadLine(fd, &line) || line.compare(0, 10, "YUV4MPEG2 ") != 0)
			return false;
		int32_t w = 0, h = 0, rate = 0, scale = 0;
		bool c444 = false;
		for (size_t at = 10; at < line.size();) {
			size_t end = line.find(' ', at);
			if (end == std::string::npos)
				end = line.size();
			const std::string word = line.substr(at, end - at);
			if (word[0] == 'W')
				w = atoi(word.c_str() + 1);
			else if (word[0] == 'H')
				h = atoi(word.c_str() + 1);
			else if (word[0] == 'F')
				sscanf(word.c_str() + 1, "%d:%d", &rate, &scale);
			else if (word[0] == 'C')
				c444 = word == "C444";
			at = end + 1;
		}
		if (w < 2 || h < 2 || w > VIDEO_MAX_WIDTH || h > VIDEO_MAX_HEIGHT || rate <= 0 || scale <= 0 || !c444) {
			Log(1, "Video: unexpected stream header \"%s\"", line.c_str());
			return false;
		}
		std::lock_guard<std::mutex> lock(mutex);
		width = w;
		height = h;
		frame_seconds = (double)scale / rate;
		header = true;
		return true;
	}

	void Read(int fd) {
		if (ReadHeader(fd)) {
			const size_t plane = (size_t)width * height;
			std::vector<uint8_t> yuv(plane * 3);
			std::string line;
			while (ReadLine(fd, &line) && line.compare(0, 5, "FRAME") == 0 && ReadWhole(fd, yuv.data(), yuv.size())) {
				std::vector<uint8_t> bgra;
				{
					std::unique_lock<std::mutex> lock(mutex);
					room.wait(lock, [&] { return stop || ready.size() < VIDEO_FRAMES_AHEAD; });
					if (stop)
						break;
					if (!spare.empty()) {
						bgra = std::move(spare.back());
						spare.pop_back();
					}
				}
				bgra.resize(plane * 4);
				YuvToBgra(yuv.data(), yuv.data() + plane, yuv.data() + plane * 2, plane, bgra.data());
				std::lock_guard<std::mutex> lock(mutex);
				ready.push_back(std::move(bgra));
				received++;
				news.notify_all();
			}
		}
		std::lock_guard<std::mutex> lock(mutex);
		over = true;
		news.notify_all();
	}

	void Stop() {
		std::lock_guard<std::mutex> lock(mutex);
		stop = true;
		room.notify_all();
	}
};

// One writer (the reading thread), one reader (the device's callback).
struct Sound {
	std::vector<int16_t> store = std::vector<int16_t>((size_t)SOUND_FRAMES_AHEAD * 2);
	std::atomic<uint64_t> written{0}, played{0};   // frames since the video's start
	std::atomic<bool> over{false};                 // the stream's end
	std::atomic<bool> stop{false};
	std::atomic<uint64_t> gaps{0};                 // frames of silence put in because ffmpeg was late

	ma_device device = {};
	bool device_open = false;
	double latency = 0;

	// The sound's place at the last block: video time minus system time.
	std::atomic<double> offset{0};
	std::atomic<bool> offset_known{false};

	void Read(int fd) {
		int16_t block[1024 * 2];
		while (!stop.load() && ReadWhole(fd, block, sizeof(block) / 4)) {   // 1024 bytes = 256 frames
			const uint32_t frames = (uint32_t)(sizeof(block) / 4 / 4);
			uint64_t at = written.load(std::memory_order_relaxed);
			while (!stop.load() && at + frames - played.load(std::memory_order_acquire) > SOUND_FRAMES_AHEAD)
				std::this_thread::sleep_for(std::chrono::milliseconds(5));
			for (uint32_t i = 0; i < frames; i++) {
				const size_t slot = (size_t)((at + i) % SOUND_FRAMES_AHEAD) * 2;
				store[slot] = block[i * 2];
				store[slot + 1] = block[i * 2 + 1];
			}
			written.store(at + frames, std::memory_order_release);
		}
		over.store(true);
	}

	bool Finished() const {
		return over.load() && played.load() >= written.load();
	}

	void Fill(int16_t *out, uint32_t frames) {
		const uint64_t at = played.load(std::memory_order_relaxed);
		const uint64_t there = written.load(std::memory_order_acquire) - at;
		const uint32_t n = there < frames ? (uint32_t)there : frames;
		for (uint32_t i = 0; i < n; i++) {
			const size_t slot = (size_t)((at + i) % SOUND_FRAMES_AHEAD) * 2;
			out[i * 2] = store[slot];
			out[i * 2 + 1] = store[slot + 1];
		}
		memset(out + (size_t)n * 2, 0, (size_t)(frames - n) * 2 * sizeof(int16_t));
		if (n < frames && !over.load())
			gaps.fetch_add(frames - n);
		if (n > 0) {
			// The block begins to sound when the device has played what it holds. Its calls come in
			// bursts, so the clock follows them slowly and jumps only over a real difference.
			const double now_is = (double)at / SOUND_RATE - latency - SecondsNow();
			const double was = offset.load();
			offset.store(!offset_known.load() || std::fabs(now_is - was) > 0.1 ? now_is : was + (now_is - was) * 0.05);
			offset_known.store(true);
		}
		played.store(at + n, std::memory_order_release);
	}
};

void SoundCallback(ma_device *device, void *output, const void *input, ma_uint32 frames) {
	(void)input;
	((Sound *)device->pUserData)->Fill((int16_t *)output, frames);
}

bool OpenSoundDevice(Sound &sound) {
	ma_device_config cfg = ma_device_config_init(ma_device_type_playback);
	cfg.playback.format = ma_format_s16;
	cfg.playback.channels = 2;
	cfg.sampleRate = SOUND_RATE;
	cfg.dataCallback = SoundCallback;
	cfg.pUserData = &sound;
	if (ma_device_init(NULL, &cfg, &sound.device) != MA_SUCCESS) {
		Log(1, "Video: no sound device");
		return false;
	}
	if (T4PAudioMuted())
		ma_device_set_master_volume(&sound.device, 0.0f);
	sound.latency = sound.device.playback.internalSampleRate
		? (double)sound.device.playback.internalPeriodSizeInFrames * sound.device.playback.internalPeriods / sound.device.playback.internalSampleRate
		: 0.0;
	sound.device_open = true;
	return true;
}

// What ffmpeg has to say, in the log: the first lines of it.
void ReadErrors(int fd) {
	std::string line;
	int32_t lines = 0;
	for (char c; ReadWhole(fd, &c, 1);) {
		if (c != '\n') {
			if (line.size() < 400)
				line.push_back(c);
			continue;
		}
		if (++lines <= 5 && !line.empty())
			Log(1, "Video: ffmpeg says: %s", line.c_str());
		line.clear();
	}
	if (lines > 5)
		Log(1, "Video: ffmpeg said %d lines more", lines - 5);
}

// The picture as large as the window allows, in its own proportions, on black.
void ShowPicture(bgfx::TextureHandle texture, int32_t width, int32_t height, const char *shot) {
	const float screen_w = (float)App.dx.dwRenderWidth, screen_h = (float)App.dx.dwRenderHeight;
	const float scale = std::min(screen_w / (float)width, screen_h / (float)height);
	const float w = std::round((float)width * scale), h = std::round((float)height * scale);
	_BeginScene();
	BGFXPresentPicture(texture, std::floor((screen_w - w) * 0.5f), std::floor((screen_h - h) * 0.5f), w, h, shot);
	App.dx.InScene = 0;
	App.dx.DoneBlit = 1;
}

// T4P_DEBUG_FMV_SHOT="<frame>[,<frame>...]:<file without .tga>" - the picture on screen when that frame of
// the video is shown, written as <file>_<frame>.tga.
const char *ShotForFrame(int64_t frame, std::string *name) {
	const char *dbg = T4P_GETENV("T4P_DEBUG_FMV_SHOT");
	const char *colon = dbg ? strchr(dbg, ':') : nullptr;
	if (!colon)
		return nullptr;
	for (const char *p = dbg; p < colon;) {
		if (strtoll(p, nullptr, 10) == frame) {
			*name = std::string(colon + 1) + "_" + std::to_string(frame) + ".tga";
			return name->c_str();
		}
		const char *comma = (const char *)memchr(p, ',', (size_t)(colon - p));
		if (!comma)
			break;
		p = comma + 1;
	}
	return nullptr;
}

#endif // !_WIN32

} // namespace

std::string T4PFFmpegNamedBy(const std::string &setting) {
#ifndef _WIN32
	if (IsProgram(setting))
		return setting;
	if (IsProgram(setting + "/ffmpeg"))   // the folder that holds it will do
		return setting + "/ffmpeg";
#endif
	return "";
}

std::string T4PFFmpegAutomatic() {
#ifndef _WIN32
	if (const char *dbg = T4P_GETENV("T4P_DEBUG_FFMPEG"))
		return IsProgram(dbg) ? dbg : "";

	for (const char *usual : { "/opt/homebrew/bin/ffmpeg", "/usr/local/bin/ffmpeg", "/opt/local/bin/ffmpeg", "/usr/bin/ffmpeg" }) {
		if (IsProgram(usual))
			return usual;
	}

	// The PATH, whole folders only: "." would be the game's folder.
	if (const char *path = getenv("PATH")) {
		const std::string all = path;
		for (size_t at = 0; at <= all.size();) {
			size_t end = all.find(':', at);
			if (end == std::string::npos)
				end = all.size();
			if (end > at && all[at] == '/' && IsProgram(all.substr(at, end - at) + "/ffmpeg"))
				return all.substr(at, end - at) + "/ffmpeg";
			at = end + 1;
		}
	}
#endif
	return "";
}

// `ffmpeg -version` begins with "ffmpeg version 8.0.1 Copyright ...".
std::string T4PFFmpegVersion(const std::string &program) {
	std::string said;
#ifndef _WIN32
	const int silent = open("/dev/null", O_WRONLY | O_CLOEXEC);
	if (silent < 0)
		return "";
	Process process;
	if (process.Start(program, { "-version" }, silent)) {
		const double give_up = SecondsNow() + FIRST_PICTURE_TIMEOUT;
		while (said.size() < 512 && said.find('\n') == std::string::npos) {
			pollfd wait = { process.fd, POLLIN, 0 };
			const double left = give_up - SecondsNow();
			if (left <= 0.0)
				break;
			const int ready = poll(&wait, 1, (int)(left * 1000.0) + 1);
			if (ready < 0 && errno == EINTR)
				continue;
			char some[256];
			const ssize_t n = ready > 0 ? read(process.fd, some, sizeof(some)) : 0;
			if (n <= 0)
				break;
			said.append(some, (size_t)n);
		}
		process.Kill();
		process.Finish();
	}
	close(silent);
#endif
	const std::string begins = "ffmpeg version ";
	if (said.compare(0, begins.size(), begins) != 0)
		return "";
	return said.substr(begins.size(), said.find_first_of(" \r\n", begins.size()) - begins.size());
}

const std::string &T4PFFmpegPath() {
	static std::string found;
#ifndef _WIN32
	if (found.empty()) {
		found = FindFFmpeg();
		if (!found.empty())
			Log(2, "FFmpeg: %s", found.c_str());
	}
#endif
	return found;
}

const char *T4PVideoResultName(VideoResult result) {
	switch (result) {
		case VideoResult::PLAYED: return "played to its end";
		case VideoResult::SKIPPED: return "skipped with Escape";
		case VideoResult::NO_FFMPEG: return "not played: no FFmpeg";
		case VideoResult::FAILED: return "not played: FFmpeg gave no pictures";
		case VideoResult::QUIT: return "cut off: the game ends";
		case VideoResult::UNSEEN: return "not played: this run shows nothing";
	}
	return "";
}

#ifdef _WIN32

VideoResult T4PPlayVideo(const std::string &path, bool escape_skips) {
	(void)path;
	(void)escape_skips;
	return VideoResult::NO_FFMPEG;
}

#else

VideoResult T4PPlayVideo(const std::string &path, bool escape_skips) {
	// CONVERT= and FACTS= have no window: a game's opening video ran there to its end, unseen, before the
	// level was read (log 1360).
	if (T4PConvertRuns())
		return VideoResult::UNSEEN;

	const std::string &ffmpeg = T4PFFmpegPath();
	if (ffmpeg.empty())
		return VideoResult::NO_FFMPEG;

	// The video's own size, but no larger than the window or 1920 x 1080; square pixels; its own frame
	// rate up to 60 (a WMV can claim 1000 pictures a second). Both streams start at the file's zero, so
	// a sound that begins later than the picture, or the other way round, keeps its distance.
	const int32_t box_w = std::max(64, std::min(VIDEO_MAX_WIDTH, (int32_t)App.dx.dwRenderWidth));
	const int32_t box_h = std::max(64, std::min(VIDEO_MAX_HEIGHT, (int32_t)App.dx.dwRenderHeight));
	char filter[1024];
	const std::string shrink = "min(1,min(" + std::to_string(box_w) + "/(iw*sar)," + std::to_string(box_h) + "/ih))";
	snprintf(filter, sizeof(filter),
	         "fps=fps='if(between(source_fps,1,60),source_fps,60)':start_time=0,"
	         "scale=w='max(2,2*trunc(iw*sar*%s/2+0.001))':h='max(2,2*trunc(ih*%s/2+0.001))':out_color_matrix=bt709:out_range=full,"
	         "setsar=1,format=yuv444p", shrink.c_str(), shrink.c_str());

	const std::vector<std::string> common = { "-nostdin", "-hide_banner", "-nostats", "-loglevel", "error",
	                                          "-protocol_whitelist", "file,pipe", "-i", "file:" + path };
	std::vector<std::string> picture_args = common, sound_args = common;
	picture_args.insert(picture_args.end(), { "-map", "0:v:0", "-an", "-sn", "-dn", "-vf", filter,
	                                          "-f", "yuv4mpegpipe", "pipe:1" });
	sound_args.insert(sound_args.end(), { "-map", "0:a:0?", "-vn", "-sn", "-dn", "-af", "aresample=async=1:first_pts=0",
	                                      "-ac", "2", "-ar", std::to_string(SOUND_RATE), "-f", "s16le", "pipe:1" });

	int errors[2];
	if (pipe(errors) != 0)
		return VideoResult::FAILED;
	fcntl(errors[0], F_SETFD, FD_CLOEXEC);
	fcntl(errors[1], F_SETFD, FD_CLOEXEC);

	const double asked = SecondsNow();
	Process picture_process, sound_process;
	Pictures pictures;
	Sound sound;
	if (!picture_process.Start(ffmpeg, picture_args, errors[1])) {
		close(errors[0]);
		close(errors[1]);
		return VideoResult::FAILED;
	}
	// A video without sound: that ffmpeg has nothing to write and says so; its words stay out of the log.
	const bool with_sound = !App.SoundDisabled && OpenSoundDevice(sound);
	const int quiet = open("/dev/null", O_WRONLY | O_CLOEXEC);
	const bool sound_runs = with_sound && sound_process.Start(ffmpeg, sound_args, quiet >= 0 ? quiet : errors[1]);
	if (quiet >= 0)
		close(quiet);
	close(errors[1]);

	std::thread picture_thread([&] { pictures.Read(picture_process.fd); });
	std::thread sound_thread;
	if (sound_runs)
		sound_thread = std::thread([&] { sound.Read(sound_process.fd); });
	else
		sound.over.store(true);
	std::thread error_thread([&] { ReadErrors(errors[0]); });

	const double dbg_skip = T4P_GETENV("T4P_DEBUG_FMV_SKIP_AT") ? atof(T4P_GETENV("T4P_DEBUG_FMV_SKIP_AT")) : -1.0;
	bgfx::TextureHandle texture = BGFX_INVALID_HANDLE;
	VideoResult result = VideoResult::FAILED;
	bool started = false, escape_was_up = false;
	double clock_offset = 0;        // video time minus system time, for a video without sound
	double last_news = asked, last_shown_at = 0;
	int64_t shown = 0, frame = -1;  // pictures shown; the number of the one on screen
	double worst_late = 0, sum_late = 0;

	const auto video_time = [&] {
		return SecondsNow() + (sound.offset_known.load() ? sound.offset.load() : clock_offset);
	};

	// The window has lost the focus and the game is to wait (hang_game_thread): so does the video.
	const auto wait_for_focus = [&] {
		if (!App.dx.WaitAtBeginScene)
			return;
		const double stopped = SecondsNow();
		if (started && sound.device_open)
			ma_device_stop(&sound.device);
		_BeginScene();   // comes back with the focus
		App.dx.InScene = 0;
		const double waited = SecondsNow() - stopped;
		clock_offset -= waited;
		sound.offset.store(sound.offset.load() - waited);
		last_news += waited;
		if (started && sound.device_open)
			ma_device_start(&sound.device);
	};

	while (true) {
		if (MainThread.ended) {
			result = VideoResult::QUIT;
			break;
		}

		wait_for_focus();

		// A key held since before the video does not skip it.
		const bool escape = InputEscapeDown() || (dbg_skip >= 0 && started && video_time() >= dbg_skip);
		if (!escape)
			escape_was_up = true;
		if (escape && escape_skips && escape_was_up) {
			result = VideoResult::SKIPPED;
			break;
		}

		std::vector<uint8_t> next;
		int32_t width = 0, height = 0;
		double frame_seconds = 0;
		bool over = false, empty = false;
		{
			std::unique_lock<std::mutex> lock(pictures.mutex);
			if (!started) {
				// Both stores filled before the clock starts, or the first second stutters.
				const bool sound_there = sound.over.load() || sound.written.load() >= SOUND_FRAMES_AHEAD / 4;
				if (!((pictures.ready.size() >= VIDEO_FRAMES_AHEAD / 2 && sound_there) || (pictures.over && sound_there))) {
					pictures.news.wait_for(lock, std::chrono::milliseconds(5));
					if (SecondsNow() - asked > FIRST_PICTURE_TIMEOUT)
						break;
					continue;
				}
				if (pictures.ready.empty())
					break;   // not a picture in it
			}
			width = pictures.width;
			height = pictures.height;
			frame_seconds = pictures.frame_seconds;

			if (!started) {
				started = true;
				last_news = SecondsNow();
				clock_offset = -SecondsNow();
				if (sound.device_open && !(sound.over.load() && sound.written.load() == 0)) {
					if (ma_device_start(&sound.device) == MA_SUCCESS)
						clock_offset -= sound.latency;
					else
						sound.over.store(true);
				}
			}

			// The newest picture whose time has come; older ones are dropped.
			const double t = video_time();
			while (!pictures.ready.empty() && (frame < 0 || (double)(frame + 1) * frame_seconds <= t)) {
				if (!next.empty())
					pictures.spare.push_back(std::move(next));
				next = std::move(pictures.ready.front());
				pictures.ready.pop_front();
				frame++;
				last_news = SecondsNow();
			}
			over = pictures.over;
			empty = pictures.ready.empty();
			if (!next.empty())
				pictures.room.notify_all();
		}

		if (!next.empty()) {
			if (!bgfx::isValid(texture)) {
				// Without pixels: a texture made with them can never be changed.
				texture = bgfx::createTexture2D((uint16_t)width, (uint16_t)height, false, 1, bgfx::TextureFormat::BGRA8,
				                                BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP, nullptr);
			}
			bgfx::updateTexture2D(texture, 0, 0, 0, 0, (uint16_t)width, (uint16_t)height, bgfx::copy(next.data(), (uint32_t)next.size()));
			std::string shot_name;
			wait_for_focus();
			const double late = shown ? video_time() - (double)frame * frame_seconds : 0;
			ShowPicture(texture, width, height, ShotForFrame(frame, &shot_name));
			shown++;
			last_shown_at = SecondsNow();
			sum_late += late;
			worst_late = std::max(worst_late, late);
			std::lock_guard<std::mutex> lock(pictures.mutex);
			pictures.spare.push_back(std::move(next));
			continue;
		}

		// The end: the last picture has had its time and the sound is out.
		if (over && empty && video_time() >= (double)(frame + 1) * frame_seconds && sound.Finished()) {
			result = VideoResult::PLAYED;
			break;
		}
		if (!over && empty && SecondsNow() - last_news > NEXT_PICTURE_TIMEOUT) {
			Log(1, "Video: no more pictures since %.0f seconds - given up", NEXT_PICTURE_TIMEOUT);
			break;
		}
		// The last picture stays up behind a longer sound; the window may have to be drawn again.
		if (SecondsNow() - last_shown_at > 0.25 && bgfx::isValid(texture)) {
			ShowPicture(texture, width, height, nullptr);
			last_shown_at = SecondsNow();
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}

	const double played_for = started ? video_time() : 0;
	picture_process.Kill();
	sound_process.Kill();
	pictures.Stop();
	sound.stop.store(true);
	picture_thread.join();
	if (sound_thread.joinable())
		sound_thread.join();
	picture_process.Finish();
	sound_process.Finish();
	error_thread.join();
	close(errors[0]);
	if (sound.device_open)
		ma_device_uninit(&sound.device);
	if (bgfx::isValid(texture))
		bgfx::destroy(texture);

	if (VideoTrace()) {
		fprintf(stderr, "FMV: player: %dx%d, %.3f pictures a second; first picture %.2f s after the order; %lld of %lld pictures shown, "
		        "late by mean %.1f ms worst %.1f ms; sound %.2f s (device %s, latency %.0f ms, %llu frames of gaps); ended at %.2f s: %s\n",
		        pictures.width, pictures.height, pictures.frame_seconds > 0 ? 1.0 / pictures.frame_seconds : 0.0,
		        started ? last_shown_at > 0 ? (SecondsNow() - asked) - played_for : 0.0 : 0.0, (long long)shown, (long long)(frame + 1),
		        shown ? sum_late * 1000.0 / (double)shown : 0.0, worst_late * 1000.0, (double)sound.played.load() / SOUND_RATE,
		        sound.device_open ? "on" : "off", sound.latency * 1000.0, (unsigned long long)sound.gaps.load(), played_for,
		        T4PVideoResultName(result));
		fflush(stderr);
	}
	return result;
}

#endif // _WIN32

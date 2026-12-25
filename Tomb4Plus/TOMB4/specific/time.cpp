#include "../tomb4/pch.h"
#include "../specific/time.h"	//there's some other time.h
#include "function_stubs.h"

#include <SDL.h>
#ifndef _WIN32
#include <sys/resource.h>
#include <time.h>
#endif
#ifdef __APPLE__
#include <pthread.h>
#include <pthread/qos.h>
#endif

static Uint64 counter, frequency;

int32_t Sync() {
	Uint64 PerformanceCount;
	int32_t n;

	PerformanceCount = SDL_GetPerformanceCounter();
	Uint64 f = (PerformanceCount - counter) / frequency;
	counter += frequency * f;
	n = (int32_t)f;
	return n;
}

void TIME_Reset() {
	counter = SDL_GetPerformanceCounter();
}

bool TIME_Init() {
	Log(2, "TIME_Init");

	Uint64 pfq = SDL_GetPerformanceFrequency();
	if (!pfq)
		return false;

	frequency = pfq / 60;
	TIME_Reset();
	return true;
}

uint64_t TIME_Now() {
	return SDL_GetPerformanceCounter();
}

// S_DumpScreen holds the game at 30 fps by waiting for 1/60 s ticks, and the
// original does that wait as `while (!Sync());` - a loop that reads the clock
// as fast as it can. Measured on Movement At The Monastery (log 714): 28.4 ms
// of every 33.3 ms frame was that loop, the process at 109 % of a core.
// This sleeps through the wait instead and hands back 2 ms BEFORE the tick, so
// the caller's own `while (!Sync());` still takes the tick at the instant it
// always did: 150 of 150 frames stay on the 33.33 ms grid (worst 33.34), and
// the process drops to 40 %. A wake-up later than the margin costs that frame
// the difference and never a tick - the grid lives in `counter` and is not
// re-based here. T4P_FRAME_PACING_SPIN=1 restores the pure spin.
static double g_sleep_overshoot_sum_ms = 0, g_sleep_overshoot_max_ms = 0;
static int32_t g_sleep_count = 0;

void SyncSleepUntilNextTick() {
	static const bool spin_only = T4P_GETENV("T4P_FRAME_PACING_SPIN") != NULL;
	if (spin_only || !frequency)
		return;

#ifdef __APPLE__
	// Measured (MatM, log 714): at the default thread class macOS delivers a
	// sleep's wake-up 3.3 ms late on average and up to 8.3 ms late - timer
	// coalescing - which no small margin covers; mach_wait_until is no better.
	// As a user-interactive thread the same sleep is 0.83 ms late on average
	// and never more than 1.04 ms. The game thread IS the interactive thread,
	// so say so, once.
	static bool qos_set = false;
	if (!qos_set) {
		pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
		qos_set = true;
	}
#endif

	const Uint64 pfq = SDL_GetPerformanceFrequency();
	const Uint64 margin = pfq / 500;   // 2 ms: twice the worst wake-up measured

	const Uint64 start = SDL_GetPerformanceCounter();
	const Uint64 elapsed = start - counter;
	if (elapsed + margin >= frequency)
		return;

	const Uint64 sleep_counts = frequency - elapsed - margin;
#ifdef _WIN32
	SDL_Delay((Uint32)((sleep_counts * 1000ull) / pfq));
#else
	struct timespec ts;
	ts.tv_sec = (time_t)(sleep_counts / pfq);
	ts.tv_nsec = (long)(((sleep_counts % pfq) * 1000000000ull) / pfq);
	nanosleep(&ts, NULL);
#endif

	const double over = (double)(SDL_GetPerformanceCounter() - start - sleep_counts) * 1000.0 / (double)pfq;
	g_sleep_overshoot_sum_ms += over;
	if (over > g_sleep_overshoot_max_ms)
		g_sleep_overshoot_max_ms = over;
	g_sleep_count++;
}

// T4P_DEBUG_FRAME_STATS=1 - what the pacing actually does, measured where it
// happens. One line per 150 frames (5 s at full speed): the frame interval
// (mean and worst), the work the frame itself needed (control + draw, mean and
// worst), how long the wait took, how many frames
// arrived with their two ticks already used up (late), how many were more than
// 0.25 ms off the 33.33 ms grid, and the CPU time the whole process burned per
// second of wall time over the window (100 % = one core).
void TIME_FrameStats(int32_t ticks_at_entry, uint64_t t_entry, uint64_t t_waited, uint64_t t_presented) {
	static const bool enabled = T4P_GETENV("T4P_DEBUG_FRAME_STATS") != NULL;
	if (!enabled)
		return;

	static uint64_t last_presented = 0, window_start = 0;
	static double sum_interval = 0, max_interval = 0, sum_wait = 0, sum_present = 0, sum_work = 0, max_work = 0;
	static int32_t frames = 0, late = 0, off_grid = 0;
	static double window_cpu = 0;

	const double to_ms = 1000.0 / (double)SDL_GetPerformanceFrequency();
#ifndef _WIN32
	struct rusage ru;
	getrusage(RUSAGE_SELF, &ru);
	const double cpu_now = (double)ru.ru_utime.tv_sec + ru.ru_utime.tv_usec * 1e-6 +
	                       (double)ru.ru_stime.tv_sec + ru.ru_stime.tv_usec * 1e-6;
#else
	const double cpu_now = 0;
#endif

	if (!last_presented) {
		last_presented = t_presented;
		window_start = t_presented;
		window_cpu = cpu_now;
		return;
	}

	const double interval = (double)(t_presented - last_presented) * to_ms;
	last_presented = t_presented;
	sum_interval += interval;
	if (interval > max_interval)
		max_interval = interval;
	sum_wait += (double)(t_waited - t_entry) * to_ms;
	sum_present += (double)(t_presented - t_waited) * to_ms;
	// "work" = what the frame itself needed: from the previous present to this
	// entry, i.e. control + draw submission on the game thread.
	const double work = interval - (double)(t_presented - t_entry) * to_ms;
	sum_work += work;
	if (work > max_work)
		max_work = work;
	if (ticks_at_entry >= 2)
		late++;
	if (interval < 33.08 || interval > 33.58)
		off_grid++;
	frames++;

	if (frames == 150) {
		const double wall = (double)(t_presented - window_start) * to_ms / 1000.0;
		fprintf(stderr, "FRAME_STATS: %d frames in %.2f s | interval mean %.2f ms worst %.2f ms | work mean %.2f ms worst %.2f ms "
		        "| wait %.2f ms | late %d off-grid %d | process CPU %.0f %%\n",
		        frames, wall, sum_interval / frames, max_interval, sum_work / frames, max_work, sum_wait / frames,
		        late, off_grid, wall > 0 ? 100.0 * (cpu_now - window_cpu) / wall : 0.0);
		fprintf(stderr, "FRAME_STATS: sleeps %d | wake-up late by mean %.3f ms worst %.3f ms\n",
		        g_sleep_count, g_sleep_count ? g_sleep_overshoot_sum_ms / g_sleep_count : 0.0, g_sleep_overshoot_max_ms);
		g_sleep_count = 0;
		g_sleep_overshoot_sum_ms = g_sleep_overshoot_max_ms = 0;
		fflush(stderr);
		frames = late = off_grid = 0;
		sum_interval = max_interval = sum_wait = sum_present = sum_work = max_work = 0;
		window_start = t_presented;
		window_cpu = cpu_now;
	}
}


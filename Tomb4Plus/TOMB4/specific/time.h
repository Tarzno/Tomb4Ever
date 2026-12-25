#pragma once
#include "../global/types.h"

int32_t Sync();
void TIME_Reset();
bool TIME_Init();

// Sleep (not spin) until just before the next 1/60 s tick; the caller then
// takes the tick with Sync() exactly as before. See time.cpp.
void SyncSleepUntilNextTick();
// T4P_DEBUG_FRAME_STATS=1: per-frame pacing numbers, printed every 150 frames.
void TIME_FrameStats(int32_t ticks_at_entry, uint64_t t_entry, uint64_t t_waited, uint64_t t_presented);
uint64_t TIME_Now();


// pch.h: This is a precompiled header file.
// Files listed below are compiled only once, improving build performance for future builds.
// This also affects IntelliSense performance, including code completion and many code browsing features.
// However, files listed here are ALL re-compiled if any one of them is updated between builds.
// Do not add files here that you will be updating frequently as this negates the performance advantage.

#ifndef PCH_H
#define PCH_H

#ifndef MA_AUDIO_SAMPLES
#define ENABLE_MINIMUM_DX_FUNCTIONS
#endif

// add headers that you want to pre-compile here
#ifdef _WIN32
#define DIRECTINPUT_VERSION 0x0800
#define _USE_MATH_DEFINES
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#ifdef ENABLE_MINIMUM_DX_FUNCTIONS
#include <d3d.h>
#include <d3dtypes.h>
#endif
#include <cmath>
#include <stdio.h>
#include <process.h>
#if !defined(MA_AUDIO_SAMPLES) || !defined(MA_AUDIO_ENGINE)
#define DIRECTSOUND_VERSION	0x0800
#define XAUDIO2_HELPER_FUNCTIONS
#include <dsound.h>
#include <xaudio2.h>
#include <xaudio2fx.h>
#include <MSAcm.h>
#endif
#endif

#include <bgfx/bgfx.h>
#include <bgfx/platform.h>
#include <bx/bx.h>
#include <bx/allocator.h>
#include <bx/math.h>
#include <bx/platform.h>

#include "../resource.h"

#include <stdlib.h>

// Cached environment lookup for the T4P_DEBUG_* diagnostics.
//
// getenv() takes the environment lock and scans every variable with a string
// compare. The debug hooks called it on every use, and about 330 of the ~780
// call sites sit on per-frame paths - some per sorted polygon, per mesh, per
// glyph (code review 2026-11-13). Each call site now looks its variable up
// ONCE, on first use, and keeps the pointer: nothing in the engine changes the
// environment after start-up, so the answer cannot go stale.
//
// `name` must be a string literal (it is captured by the per-site lambda).
#define T4P_GETENV(name) ([]() -> char* { static char* const t4p_env_value = getenv(name); return t4p_env_value; }())

#endif //PCH_H

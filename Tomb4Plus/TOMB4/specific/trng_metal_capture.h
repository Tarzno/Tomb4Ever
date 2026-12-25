#pragma once
#include <cstdint>

// Programmatic Metal GPU frame capture, sidestepping Xcode's "Capture GPU
// Frame" UI entirely (its exact button/menu location varies across Xcode
// versions and doesn't reliably appear for a process launched outside a
// normal Xcode-built target). Saves directly to a .gputrace document that
// can be opened by just double-clicking it in Finder.
//
// Requires the process to be launched with MTL_CAPTURE_ENABLED=1 in its
// environment (a hard Metal API requirement for capture-to-file, checked
// at Metal's own init time - can't be toggled after launch). Call once per
// frame from the render loop; the first call after
// T4P_DEBUG_GPU_CAPTURE_AT's target frame starts the capture, then it
// self-stops after frame_count frames.
extern "C" void T4PTryCaptureGPUFrames(const char* output_path, int32_t frame_count);

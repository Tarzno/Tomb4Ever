#pragma once
#include <cstdint>

// The back buffer as a PNG file (macOS: ImageIO). False when it could not be written.
bool T4PWritePng(const char* path, uint32_t width, uint32_t height, uint32_t pitch, const void* data, bool yflip);

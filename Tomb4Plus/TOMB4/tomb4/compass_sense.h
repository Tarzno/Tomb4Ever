#pragma once
#include <cstdint>
#include <string>

// How this level's inventory compass is read (log 1351): which way of the level stands behind its N and its E.
// See compass_sense.cpp.

// LoadTextures: the level's 32-bit pages, before they go to the graphics card. Kept until the next call only.
void T4PCompassKeepPages(const uint8_t* bgra, size_t bytes);
// LoadTextureInfos, before AdjustUV: looks for the needle's red end and lets the pages go.
void T4PCompassReadNeedle();
// ["+z","+x"] = north and east of the compass in the level's own axes; empty = the level has no compass that can be read.
std::string T4PCompassJson();

#pragma once

#include <cstdint>
#include <deque>

// The records of one kind out of the WHOLE script, each tagged with its level (log 1225).
//
// TRNG reads a level's block of the script when that level starts (and hands the plugins their records then), so what
// one level defines takes no room from another. The port parses the whole script once, at start-up, and used to put
// such records into fixed arrays shared by all levels - 16 places for AkyVMix01's earthquakes, 32 for the camera modes, 256 for the WText lines. No
// installed game fills one, but a longer script did, and its LAST levels lost their records. This table grows.
//
// A row never moves (std::deque), so a pointer to one stays good while others are added. A new row is all zeroes plus
// its type's defaults, as the static arrays were.
template <typename T>
class NGScriptTable {
	std::deque<T> rows;

public:
	int32_t Count() const { return (int32_t)rows.size(); }
	T &operator[](int32_t index) { return rows[(size_t)index]; }
	const T &operator[](int32_t index) const { return rows[(size_t)index]; }
	T &Add() {
		rows.emplace_back();
		return rows.back();
	}
	void Clear() { rows.clear(); }
};

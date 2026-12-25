#pragma once

enum T4PColdBreath {
	COLD_BREATH_DISABLED,
	COLD_BREATH_ENABLED_IN_COLD_ROOMS,
	COLD_BREATH_ENABLED_OUTSIDE_AND_IN_COLD_ROOMS
};

extern bool T4PlusIsRoomSwamp(ROOM_INFO *r);
// Whether this level can have a swamp room at all: every TRNG level, and a game whose mod config names a flag (log 1058).
extern bool T4PlusLevelHasSwamps();
extern bool T4PlusDoesRoomCauseColdBreath(ROOM_INFO* r);

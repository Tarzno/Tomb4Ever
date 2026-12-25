#pragma once
#include "../../specific/platform.h"
#include "../../global/types.h"

#define MAX_MIRRORS 128

enum T4PlusMirrorDirection {
	T4_MIR_PLANE_X,
	T4_MIR_PLANE_Y,
	T4_MIR_PLANE_Z,
	// TRNG's MIR_INVERSE_WEST (log 1243): no reflection but Tomb Raider 1's double - everything turned by half a
	// circle about the upright line where the z plane crosses the middle (in x) of the room in front.
	T4_MIR_DOUBLE
};

// Must match MAX_NG_MIRROR_ANIMATINGS (checked with a static_assert in the
// .cpp). TRNG's own per-record array is 256 wide; no installed level lists
// more than one animating.
#define MAX_MIRROR_ANIMATINGS 64

// The `mirror_room` of a mirror that is switched off: every loop over the mirrors asks for the room an
// object is in, and no object is in this one.
#define T4P_MIRROR_OFF 0xfffffffeu

struct T4PlusMirrorInfo {
	uint32_t mirror_room;
	uint32_t front_room;   // mirror_room as registered, for switching it on again
	int32_t pivot_point;
	int32_t pivot_x;       // T4_MIR_DOUBLE only: the middle of the room in front
	T4PlusMirrorDirection direction;

	// `MirrorEffect=`'s clone-animating array, resolved to engine item
	// indices. `main` lives in mirror_room (the InFrontRoom), `clone` in
	// hidden_room, and every frame the clone is placed at the main's mirror
	// image. -1 hidden_room / 0 count means "this mirror reflects Lara only",
	// which is every mirror that did not come from a MirrorEffect record with
	// an animating array.
	int32_t hidden_room;
	int32_t animating_count;
	int16_t animating_main[MAX_MIRROR_ANIMATINGS];
	int16_t animating_clone[MAX_MIRROR_ANIMATINGS];
	int32_t animating_adjust_x[MAX_MIRROR_ANIMATINGS];
	int32_t animating_adjust_z[MAX_MIRROR_ANIMATINGS];
	uint16_t animating_flags[MAX_MIRROR_ANIMATINGS]; // FMIR_ bits, 0x7000
};

// FMIR_ constants - flags an author ORs into an animating index in the
// MirrorEffect array. Names and values from the SDK's Tomb_NextGeneration.h.
#define FMIR_MASK_INDEX 0x0fff
#define FMIR_MASK_FLAGS 0x7000
#define FMIR_ALTERNATE_REFLEX 0x1000
#define FMIR_ADJUST_X 0x2000
#define FMIR_ADJUST_Z 0x4000

extern int32_t t4p_mirror_count;
extern T4PlusMirrorInfo t4p_mirror_info[MAX_MIRRORS];

// TRNG's MirrorEffect= mirror types (the script manual's MIR_ constants).
enum T4PlusNGMirrorType {
	T4_MIR_WEST_WALL = 0,
	T4_MIR_FLOOR = 1,
	T4_MIR_CEILING = 2,
	T4_MIR_INVERSE_WEST = 3,
	T4_MIR_EAST_WALL = 4,
	T4_MIR_SOUTH_WALL = 5,
	T4_MIR_NORTH_WALL = 6,
};

extern void T4PResetMirrors();
// The mirror the level's own Mirror= put in the list (-1: none); FURR's
// MOVE_MIRROR moves it (log 889).
extern int32_t t4p_script_mirror_index;
extern void T4PMoveScriptMirror(int32_t room, int32_t pivot_point);

// TRNG's flipeffect 88 (log 1242): a hidden room switched off is not drawn through any doorway (patch 0x4F,
// exe 0x44F175 -> 1.3.0.7 0x10082c50), whether a mirror leads to it or not, and its mirrors show no image
// (CercaRecordMirror 0x100c0391 passes over them). Off until it is switched on or the level is left;
// saved as TRNG's chunk 0x8013.
#define T4P_MAX_ROOMS_OFF 100
extern void T4PSwitchHiddenRoom(int32_t hidden_room, bool on);
extern bool T4PHiddenRoomIsOff(int32_t room_number);
extern int32_t T4PHiddenRoomsOffCount();
extern int32_t T4PHiddenRoomOff(int32_t index);
// Is the level's own Mirror= switched off? (The smoke's image asks for its room, not for the list.)
extern bool T4PScriptMirrorIsOff();

// Register the mirror a `MirrorEffect= InFrontRoom, HiddenRoom, MIR_type`
// record describes. The plane's AXIS comes from the MIR_ type; its POSITION is
// measured from the two rooms themselves, which is both simpler and safer than
// trusting a compass convention. Returns false (and logs) if the pair does not
// actually meet on that axis.
// Returns the index of the mirror it registered, or -1 if the record was
// rejected (the index is what T4PSetupMirrorAnimatings needs).
extern int32_t T4PInsertMirrorForRoomPair(int32_t in_front_room, int32_t hidden_room, int32_t mir_type);

// Resolve a MirrorEffect record's clone-animating array against the loaded
// level and attach it to the mirror. `entries` are the raw script words (an
// NGLE MOVEABLE id plus FMIR_ flags). Call once per level, after the items
// exist. A failure logs and leaves the mirror reflecting Lara only.
extern void T4PSetupMirrorAnimatings(int32_t mirror_index, const uint16_t *entries, int32_t count);

// Place every mirror's clone animatings at the mirror image of their twin.
// Once per game frame, from NGFrameFinish.
extern void T4PUpdateMirrorAnimatings();
extern void T4PInsertMirror(int32_t mirror_room, int32_t pivot_point, T4PlusMirrorDirection direction);
extern PHD_VECTOR T4PMirrorVectorOnPlane(T4PlusMirrorInfo* mirror_info, PHD_VECTOR vec);
extern PHD_3DPOS T4PMirrorUnrotated3DPosOnPlane(T4PlusMirrorInfo* mirror_info, PHD_3DPOS pos);
extern PHD_3DPOS T4PMirrorRotated3DPosOnPlane(T4PlusMirrorInfo* mirror_info, PHD_3DPOS pos);
extern PHD_3DPOS T4PMirrorInverted3DPosOnPlane(T4PlusMirrorInfo* mirror_info, PHD_3DPOS pos);
// The next mirror of `room_number` from index `from` on, -1 if none (TRNG's
// CercaRecordMirror) - log 1063.
extern int32_t T4PNextMirrorOfRoom(int32_t room_number, int32_t from);
// A thrown object's image in a TRNG game: position mirrored, rotation as TRNG
// turns a grenade, bolt or flare (floor mirrors corrected) - log 1063.
extern PHD_3DPOS T4PMirrorObjectOnPlane(T4PlusMirrorInfo* mirror_info, PHD_3DPOS pos);
// Whether such an image is turned: in a TRNG game TRNG's way, elsewhere the
// port's ruling (log 1064; T4P_DEBUG_MIRROR_UNTURNED=1 = the exe's).
extern bool T4PMirrorTurnsObjectImages();
// T4P_DEBUG_MIRROR_FLOOR_TRNG=1: TRNG's own floor-mirror turns for Lara and her braid (log 1086).
extern bool T4PMirrorFloorAsTRNG();
// Around the draw of Lara's double (T4_MIR_DOUBLE; her position is the double's already): the double has a light
// list, a room and joints of its own (log 1243). T4P_DEBUG_MIRROR_DOUBLE_TRNG=1: TRNG's way, which lends it Lara's.
extern void T4PBeginLaraDouble(int32_t mirror_id);
extern void T4PEndLaraDouble(int32_t mirror_id);
// How many braid nodes Draw_Mirror_Lara mirrors: TRNG's MirrorLara 13 (both braids; every
// shipped DLL, `mov edx,0Dh`), otherwise the game's exe (stock 6, Himalayan 13) - log 1086.
extern int32_t T4PMirrorHairNodes();
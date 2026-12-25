#include "../tomb4/pch.h"
#include "../tomb4/legacy_saves.h"
#include "gameflow.h"
#include "moveblok.h"
#include "traps.h"
#include "control.h"
#include "collide.h"
#include "objects.h"
#include "lara_states.h"
#include "sound.h"
#include "delstuff.h"
#include "items.h"
#include "draw.h"
#include "sphere.h"
#include "deltapak.h"
#include "../specific/function_stubs.h"
#include "tomb4fx.h"
#include "../specific/3dmath.h"
#include "../specific/output.h"
#include "box.h"
#include "../specific/input.h"
#include "lara.h"
#include "camera.h"

#include "trng/trng_extra_state.h"
#include "trng/trng_script_parser.h"
#include "trng/trng.h"   // NGStoreItemIndexUsedByLara (log 1206)

#include "../tomb4/mod_config.h"
#include "../specific/file.h"
#include "../tomb4/tomb4plus/t4plus_items.h"
#include "trng/trng_flep_patches.h"

static int16_t MovingBlockBounds[] = {
	0,
	0,
	-CLICK_SIZE,
	0,
	0,
	0,
	-DEGREES_TO_ROTATION(10),
	DEGREES_TO_ROTATION(10),
	-DEGREES_TO_ROTATION(30),
	DEGREES_TO_ROTATION(30),
	-DEGREES_TO_ROTATION(10),
	DEGREES_TO_ROTATION(10)
};

static PHD_VECTOR MovingBlockPos = { 0, 0, 0 };

static void ClearMovableBlockSplitters(int32_t x, int32_t y, int32_t z, int16_t room_number) {
	FLOOR_INFO* floor;
	int16_t room_num, height;

	floor = GetFloor(x, y, z, &room_number);
	boxes[floor->box].overlap_index &= ~BLOCKED; // T4Plus - fix mask.
	height = boxes[floor->box].height;
	room_num = room_number;
	floor = GetFloor(x + BLOCK_SIZE, y, z, &room_number);

	if (floor->box != 0x7FF) {
		if (boxes[floor->box].height == height && boxes[floor->box].overlap_index & BLOCKABLE && boxes[floor->box].overlap_index & BLOCKED) {
			ClearMovableBlockSplitters(x + BLOCK_SIZE, y, z, room_number);
		}
	}

	room_number = room_num;
	floor = GetFloor(x - BLOCK_SIZE, y, z, &room_number);

	if (floor->box != 0x7FF) {
		if (boxes[floor->box].height == height && boxes[floor->box].overlap_index & BLOCKABLE && boxes[floor->box].overlap_index & BLOCKED) {
			ClearMovableBlockSplitters(x - BLOCK_SIZE, y, z, room_number);
		}
	}

	room_number = room_num;
	floor = GetFloor(x, y, z + BLOCK_SIZE, &room_number);

	if (floor->box != 0x7FF) {
		if (boxes[floor->box].height == height && boxes[floor->box].overlap_index & BLOCKABLE && boxes[floor->box].overlap_index & BLOCKED) {
			ClearMovableBlockSplitters(x, y, z + BLOCK_SIZE, room_number);
		}
	}

	room_number = room_num;
	floor = GetFloor(x, y, z - BLOCK_SIZE, &room_number);

	if (floor->box != 0x7FF) {
		if (boxes[floor->box].height == height && boxes[floor->box].overlap_index & BLOCKABLE && boxes[floor->box].overlap_index & BLOCKED) {
			ClearMovableBlockSplitters(x, y, z - BLOCK_SIZE, room_number);
		}
	}
}

// --- the climbable-pushable floor raise, and its EXACT inverse ------------
//
// A climbable pushable (TRNG OCB bit $40, height in the low nibble) raises the
// floor of its own sector to its top so Lara can walk onto it, and lowers it
// again whenever it must stop being solid: she grabs it, it starts moving, or a
// savegame moves it elsewhere.
//
// That pair CANNOT be written as AlterFloorHeight(-h) / AlterFloorHeight(+h).
// When the raise leaves the sector's floor byte equal to the ceiling byte,
// AlterFloorHeight stores the -127 "no floor" sentinel - and the sentinel is
// DESTRUCTIVE. GetFloor only walks upward through a sector while the probe
// point is above its floor (`y < GetMaximumFloor`), and -127 reads as
// NO_HEIGHT, so once the sentinel is written the undo's ceiling probe can no
// longer reach the room the raise measured itself against. It reads the block's
// own room instead and rebuilds the floor at a different height. No choice of
// probe height recovers it: the byte the raise overwrote is simply gone.
//
// TRBiohazard "The Castle - Lowerfloors": the courtyard crate stands on a column
// that is the tall room 107 over a one-click-tall room 108. Raise -> the probe
// two blocks up reached room 107, ceiling byte 58, which equalled the new floor,
// so -127 was stored. Undo -> the probe could no longer leave room 108, read its
// ceiling byte 61 and rebuilt the floor at 65 (16640) instead of 62 (15872). The
// crate dropped three clicks into the ground the instant Lara touched it, and a
// savegame written there reloaded with it buried.
//
// So: remember the byte the raise overwrote, and put it back verbatim. Raise and
// undo always run with the item at the same position, so re-deriving the sector
// the same way the raise did finds the same FLOOR_INFO.
//
// But a verbatim restore is only safe while NOTHING ELSE has touched that
// sector's floor in the meantime, and something else routinely does: a
// RAISING_BLOCK standing under the pushable alters the very same byte with its
// own AlterFloorHeight. TRBiohazard "The Castle - Lowerfloors" builds both
// castle-garden pillars that way - PUSHABLE_OBJECT5 items 27/28 (OCB 73: TRNG
// features + 9 clicks of height) standing on RAISING_BLOCK1 items 34/35 in the
// same sector. Raise at InitialiseMovingBlock captured floor byte 63 (16128);
// the raising block then lifted the sector to 59 and our own raise left it at
// 50; and the verbatim undo on Lara's first ACTION wrote 63 back, DESTROYING
// the raising block's lift. The pillar, correctly resting at 15104 on the
// raised block, was suddenly floating a block above a 16128 floor, so the
// pushable fall check dropped it - it sank into its own plinth, and from the
// walkway Lara now stood 1024 above its origin, outside MovingBlockBounds'
// -256..0 window, so it could never be grabbed again.
//
// So: record what the raise LEFT BEHIND as well. If the byte is still that, the
// raise is the only thing that touched it and the verbatim restore is both safe
// and necessary (it is the only way back from the sentinel). If it is not, some
// other floor-mover has had its say and only the arithmetic undo preserves it.
static int8_t ng_pushable_saved_floor[ITEM_COUNT];
static int8_t ng_pushable_raised_floor[ITEM_COUNT];
static bool ng_pushable_floor_saved[ITEM_COUNT];
// WHICH sector the raise was applied to. The undo must go back to that
// sector, never to "wherever the block is now": anything that moves a
// pushable without going through the push/pull code - a TRNG MoveItem=, an
// organizer, a teleport, a savegame - leaves the raise behind on the old
// sector, and an undo re-derived from the new position then does its
// arithmetic on a sector that was never raised. Mists of Avalon's Dig Site:
// a crate carried by a "transport chain" from room 84 to room 82; on Lara's
// first grab the undo LOWERED the new sector by four clicks (14592 -> 15616)
// and the crate fell into it, out of reach (log 576).
static FLOOR_INFO *ng_pushable_raised_at[ITEM_COUNT];
// The raise's TWIN in the room above, when there is one. A block standing ON a
// floor portal plane (its base == the sector's ceiling, which is how a raising
// block that lifts a crate to the room ceiling leaves it - TR Requiem "Paris",
// block 244 under crate 245, log 639) has its solidity split across two grids:
// the room it is in owns the floor byte GetFloor resolves for anything AT or
// BELOW the plane (y >= floor descends through the portal), the room above owns
// the byte for anything ABOVE it. Raise only the lower one and Lara on the
// crate's top reads the upper room's untouched portal plane and falls into the
// crate; raise only the upper one and Lara at the plane descends past it and
// walks through the crate (its collision lost). So a raise that
// lifts the floor above its own sector's ceiling plane writes the same byte
// into the upper sector too, and the unraise puts that one back as well.
static FLOOR_INFO *ng_pushable_twin_at[ITEM_COUNT];
static int8_t ng_pushable_twin_saved_floor[ITEM_COUNT];

// The pushable Lara is currently engaged with - TRNG's global 0x1025e7b8
// (1.2.2.6: 0x1036b8f0's neighbour, same role). It is the ONLY thing that says
// "this block's floor raise is deliberately off right now".
//
// This used to be encoded as `item->status == ITEM_ACTIVE`, and that was the
// bug behind a lost block in Coyote Creek 2's "Aquatlantis": a climbable pushable has
// no ObjectCollision at all, its solidity IS the floor raise, and the grab
// alignment removed the raise and set ITEM_ACTIVE as a START with no CANCEL. If
// Lara left the alignment before `MoveLaraPosition` completed - the alignment
// takes a few frames - the block stayed unraised and ITEM_ACTIVE forever: Lara
// walked straight through it, it could never be grabbed again (the grab gate
// wants ITEM_INACTIVE), and it could not be repaired by reloading, because both
// re-raise sites (InitialiseMovingBlock and the savegame restore) are gated on
// ITEM_INACTIVE too. `status` is saved, so the wreck was permanent.
//
// TRNG never does this. Its replacement for the whole of
// CollisionSlot_156_PUSHABLE_OBJECT (tomb4.exe 0x409FB0 is `MOV AX,34h; JMP
// [TrngPatcher]`, i.e. numeric patch 0x34 -> DLL 0x100d49e5) leaves `status`
// alone and RE-DERIVES the raise at the top of every frame:
//
//     if (lara.current_anim_state not in {AS_PUSHBLOCK, AS_PULLBLOCK, AS_PPREADY})
//             engaged = NO_ITEM;                      // 0x100d4a54
//     if (climbable) {
//             if (block->y == lara->y && engaged == this)  unraise();  // 0x100d4b1b
//             else                                         raise();    // 0x100d4b00
//     }
//
// with both raise and unraise idempotent. There is no cancel branch in TRNG's
// abort path either (0x100d4d74 clears only lara.IsMoving and gun_status) - it
// does not need one: the next frame Lara is no longer in a push/pull state, the
// engagement is dropped, and the top-of-frame branch makes the block solid
// again. Mirroring that shape is what makes the abort self-healing here too.
static int16_t ng_engaged_pushable = NO_ITEM;

// Lara's states in which an engagement with a pushable is allowed to persist.
static bool NGLaraIsHoldingPushable(ITEM_INFO *laraitem) {
	return laraitem->current_anim_state == AS_PUSHBLOCK ||
	       laraitem->current_anim_state == AS_PULLBLOCK ||
	       laraitem->current_anim_state == AS_PPREADY;
}

// TRNG's per-item state byte 0x1025e096, bit 8: the block is being moved by a
// plugin (services 39 / 40). See NGPushableStartMove.
static bool ng_pushable_moved_by_plugin[ITEM_COUNT];

bool NGPushableMovedByPlugin(int16_t item_number) {
	return item_number >= 0 && item_number < ITEM_COUNT && ng_pushable_moved_by_plugin[item_number];
}

// TRNG service 39 SRV_F_CheckForStartMovePushable (Tomb_NextGeneration.dll
// 0x10030677, 1.3.0.7, read for log 894) - the SDK's StartMoveItem(), called by
// a plugin before it moves a moveable. Only a PUSHABLE_OBJECT1..5 with the NG
// OCB bit (OPU_ENABLE_NG 0x40) is touched: when its floor raise is applied and
// its OCB gives it a height (OCB & 0x1f clicks), the raise is taken back
// (AlterFloorHeight(item, +height), exe 0x4497C0) and the answer is true; in
// either case the block is marked as moved by a plugin, which keeps its
// collision from raising the floor again until service 40 clears the mark.
bool NGPushableStartMove(int16_t item_number) {
	if (item_number < 0 || item_number >= ITEM_COUNT) {
		return false;
	}
	ITEM_INFO *item = &items[item_number];
	if (item->object_number < PUSHABLE_OBJECT1 || item->object_number > PUSHABLE_OBJECT5) {
		return false;
	}
	if (!(item->trigger_flags & 0x40)) {
		return false;
	}
	bool unraised = false;
	const int32_t height = item->trigger_flags & 0x1f;
	if (ng_pushable_floor_saved[item_number] && height != 0) {
		NGClimbablePushableUnraise(item_number, height);
		unraised = true;
	}
	ng_pushable_moved_by_plugin[item_number] = true;
	return unraised;
}

// TRNG service 40 SRV_F_CheckForEndMovePushable (0x1003073d): a pushable slot
// loses the "moved by a plugin" mark - nothing else; its own collision puts the
// raise back where it now stands.
void NGPushableEndMove(int16_t item_number) {
	if (item_number < 0 || item_number >= ITEM_COUNT) {
		return;
	}
	if (items[item_number].object_number < PUSHABLE_OBJECT1 || items[item_number].object_number > PUSHABLE_OBJECT5) {
		return;
	}
	ng_pushable_moved_by_plugin[item_number] = false;
}

void NGResetClimbablePushableRaises(void) {
	ng_engaged_pushable = NO_ITEM;
	for (int32_t i = 0; i < ITEM_COUNT; i++) {
		ng_pushable_moved_by_plugin[i] = false;
		ng_pushable_floor_saved[i] = false;
		ng_pushable_raised_at[i] = NULL;
		ng_pushable_twin_at[i] = NULL;
	}
}

// A climbable pushable's OWN sector: the cell of ITS OWN ROOM at its x/z, with
// no vertical walk at all.
//
// Every probing version of this is unstable, because the raise is its own worst
// enemy: it lifts the sector's floor to the block's TOP, so any `GetFloor` at or
// below the block's BASE afterwards sees `y >= GetMaximumFloor` and DESCENDS
// through the floor portal into the room below. Probing at the base put the
// raise a storey down (log 570); probing a click above the base put it back once
// the raise existed, and made `NGRehomeCarriedPushable` flip the block between
// the two rooms on alternate frames - measured in Mists of Avalon as
// `iroom=2 / iroom=0 / iroom=2 ...` every frame, with Lara's own room following
// it, which is why she could walk straight through a relief block and could not
// grab it.
//
// The block's room is not something to re-derive here: it is `item->room_number`,
// which the move/carry code and NGRehomeCarriedPushable maintain. Index that
// room's grid directly and the raise always lands where the block is.
static FLOOR_INFO *NGClimbablePushableSector(ITEM_INFO *item) {
	if (item->room_number < 0 || item->room_number >= number_rooms) {
		return NULL;
	}

	ROOM_INFO *r = &room[item->room_number];
	// GetFloor indexes `floor[zi + x_size * xi]`, so x_size counts Z cells.
	int32_t xi = (item->pos.x_pos - r->x) >> WALL_SHIFT;
	int32_t zi = (item->pos.z_pos - r->z) >> WALL_SHIFT;

	if (xi < 0 || xi >= r->y_size || zi < 0 || zi >= r->x_size) {
		return NULL;
	}

	return &r->floor[zi + r->x_size * xi];
}

// The sector of the room ABOVE `floor` at the block's column, when `floor`'s
// own floor is a portal plane into it: the sector's `sky_room` if it names one,
// otherwise the room whose sector at this column has `pit_room` == the block's
// room (a level can give the upper room a pit portal without giving the lower
// one a sky portal - Requiem room 160 over 158 at (51,88) does exactly that).
// Flipped-out twins are skipped: nothing is ever in an inactive room.
static FLOOR_INFO *NGClimbablePushableUpperTwin(ITEM_INFO *item, FLOOR_INFO *floor) {
	if (!floor) {
		return NULL;
	}
	for (int32_t rn = 0; rn < number_rooms; rn++) {
		if (rn == item->room_number) {
			continue;
		}
		if (floor->sky_room != 255 && rn != floor->sky_room) {
			continue;
		}
		ROOM_INFO *r = &room[rn];
		int32_t xi = (item->pos.x_pos - r->x) >> WALL_SHIFT;
		int32_t zi = (item->pos.z_pos - r->z) >> WALL_SHIFT;
		if (xi < 0 || xi >= r->y_size || zi < 0 || zi >= r->x_size) {
			continue;
		}
		FLOOR_INFO *f = &r->floor[zi + r->x_size * xi];
		if (floor->sky_room == 255 && f->pit_room != item->room_number) {
			continue;
		}
		if (IsRoomFlippedOut(rn)) {
			continue;
		}
		return f;
	}
	return NULL;
}

// AlterFloorHeight's work, applied to THAT sector instead of one it re-probes.
//
// Its two `-127` branches are deliberately not reproduced: they exist to collapse
// a sector to a wall when the raised floor meets the ceiling *of a sector probed
// a block lower*, and under a standing pushable that comparison is against the
// room below - which is exactly how this family of bugs turns a walkway into an
// invisible wall. The floor under a pushable is a real floor by construction,
// and the unraise restores the exact byte it saved, so the round trip is lossless.
static void NGClimbablePushableAlterFloor(ITEM_INFO *item, int32_t height) {
	FLOOR_INFO *floor = NGClimbablePushableSector(item);
	if (!floor) {
		return;
	}

	floor->floor += int8_t(height >> 8);

	// AlterFloorHeight's other half, unchanged: a negative height blocks the box
	// for path-finding, a positive one clears it.
	if (boxes[floor->box].overlap_index & BLOCKABLE) {
		if (height >= 0) {
			boxes[floor->box].overlap_index &= ~BLOCKED;
		} else {
			boxes[floor->box].overlap_index |= BLOCKED;
		}
	}
}

// T4P_DEBUG_PUSHFLOOR=1 - every climbable-pushable floor raise/unraise: which
// item, which ROOM's grid it landed on, the sector, and the floor byte either
// side. A stale raise (Lara walking on air where a block used to be) is read
// straight off a raise whose matching unraise names a DIFFERENT room or sector.
static void NGTracePushableFloor(const char *what, int16_t item_number, ITEM_INFO *item,
                                 FLOOR_INFO *floor, int32_t before) {
	if (!T4P_GETENV("T4P_DEBUG_PUSHFLOOR")) return;
	fprintf(stderr, "PUSHFLOOR %-8s gc=%u item=%d room=%d pos=(%d,%d,%d) sector=(%d,%d) floor %d -> %d\n",
	        what, (uint32_t)GlobalCounter, item_number, item->room_number,
	        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
	        item->pos.x_pos >> WALL_SHIFT, item->pos.z_pos >> WALL_SHIFT,
	        before * 256, floor ? (int32_t)floor->floor * 256 : -999999);
	fflush(stderr);
}

void NGClimbablePushableRaise(int16_t item_number, int32_t climbable_block_height) {
	ITEM_INFO *item = &items[item_number];

	// IDEMPOTENT, exactly as TRNG's own raise is (DLL 0x100c050d, 1.2.2.6's
	// 0x100949eb): it tests the block's "raise is applied" bit and returns if
	// it is already set. MovableBlockCollision below re-decides the raise on
	// EVERY frame, so this is called repeatedly on a block that is already
	// raised; without the guard each call would drop another `height` clicks
	// out of the floor byte and lose the saved original.
	if (item_number >= 0 && item_number < ITEM_COUNT && ng_pushable_floor_saved[item_number]) {
		return;
	}

	FLOOR_INFO *floor = NGClimbablePushableSector(item);
	bool track = floor && item_number >= 0 && item_number < ITEM_COUNT;
	int8_t before = track ? floor->floor : (int8_t)0;

	NGClimbablePushableAlterFloor(item, -climbable_block_height * CLICK_SIZE);

	if (track) {
		ng_pushable_saved_floor[item_number] = before;
		ng_pushable_raised_floor[item_number] = floor->floor;
		ng_pushable_floor_saved[item_number] = true;
		ng_pushable_raised_at[item_number] = floor;

		// The raised floor now stands ABOVE this sector's own ceiling plane:
		// the block's top is in the room above, whose sector still reads the
		// portal plane. Mirror the byte there (see ng_pushable_twin_at).
		ng_pushable_twin_at[item_number] = NULL;
		if (floor->floor < floor->ceiling) {
			FLOOR_INFO *twin = NGClimbablePushableUpperTwin(item, floor);
			if (twin && twin->floor > floor->floor) {
				ng_pushable_twin_saved_floor[item_number] = twin->floor;
				ng_pushable_twin_at[item_number] = twin;
				int32_t twin_before = twin->floor;
				twin->floor = floor->floor;
				NGTracePushableFloor("RAISE/UP", item_number, item, twin, twin_before);
			}
		}
	}

	NGTracePushableFloor("RAISE", item_number, item, floor, before);
}

// Put the upper-room twin byte of a raise back, if the raise had one.
static void NGClimbablePushableUnraiseTwin(int16_t item_number, ITEM_INFO *item) {
	FLOOR_INFO *twin = ng_pushable_twin_at[item_number];
	if (!twin) {
		return;
	}
	ng_pushable_twin_at[item_number] = NULL;
	if (twin->floor != ng_pushable_raised_floor[item_number]) {
		// Someone else moved the upper byte since - leave it to them.
		return;
	}
	int32_t before = twin->floor;
	twin->floor = ng_pushable_twin_saved_floor[item_number];
	NGTracePushableFloor("UNR/UP", item_number, item, twin, before);
}

// Is this block's floor raise currently applied? A re-home has to carry the
// raise with the block: the raise lives in ONE room's sector grid (since log
// 570 `NGClimbablePushableSector` indexes `item->room_number` directly), so a
// block that changes room while raised leaves a standable sector behind it in
// the old room and takes no collision into the new one.
bool NGClimbablePushableFloorIsRaised(int16_t item_number) {
	return item_number >= 0 && item_number < ITEM_COUNT && ng_pushable_floor_saved[item_number];
}

// ... and is it applied to THIS sector? (The rehome needs the sector's floor
// plane without the block's own top in it.)
bool NGClimbablePushableFloorIsRaisedAt(int16_t item_number, FLOOR_INFO *floor) {
	return NGClimbablePushableFloorIsRaised(item_number) && ng_pushable_raised_at[item_number] == floor;
}

void NGClimbablePushableUnraise(int16_t item_number, int32_t climbable_block_height) {
	ITEM_INFO *item = &items[item_number];

	if (item_number < 0 || item_number >= ITEM_COUNT || !ng_pushable_floor_saved[item_number]) {
		// Nothing to undo. This used to fall back to an arithmetic undo, which
		// was a no-op on every reachable path (the bit is set by the only code
		// that raises) and is now actively wrong: TRNG's unraise (DLL
		// 0x100c04df, 1.2.2.6's 0x100949bd) is guarded by the same applied-bit
		// and simply returns. MovableBlockCollision calls this every frame
		// while Lara is engaged with the block, so an unguarded arithmetic
		// undo would sink the floor a further `height` clicks per frame.
		// Deliberately NOT traced: with the per-frame recompute this is the
		// normal answer on every frame Lara holds the block, and one line per
		// frame buries the raise/unraise events T4P_DEBUG_PUSHFLOOR exists for.
		return;
	}

	// Undo where the raise was APPLIED, not where the block is now.
	FLOOR_INFO *floor = ng_pushable_raised_at[item_number] ? ng_pushable_raised_at[item_number]
	                                                        : NGClimbablePushableSector(item);
	if (!floor) {
		NGTracePushableFloor("UNR/NULL", item_number, item, NULL, 0);
		return;
	}

	ng_pushable_floor_saved[item_number] = false;
	ng_pushable_raised_at[item_number] = NULL;
	NGClimbablePushableUnraiseTwin(item_number, item);

	if (floor->floor != ng_pushable_raised_floor[item_number]) {
		// Someone else (a RAISING_BLOCK under the pushable) moved this floor
		// after the raise. Undo only OUR share of it - on THAT sector.
		int32_t ar_before = floor->floor;
		floor->floor += int8_t(climbable_block_height);
		if (boxes[floor->box].overlap_index & BLOCKABLE) {
			boxes[floor->box].overlap_index &= ~BLOCKED;
		}
		NGTracePushableFloor("UNR/ARITH", item_number, item, floor, ar_before);
		return;
	}

	int32_t un_before = floor->floor;
	floor->floor = ng_pushable_saved_floor[item_number];
	NGTracePushableFloor("UNR/EXACT", item_number, item, floor, un_before);

	// AlterFloorHeight's other half: a positive height clears BLOCKED.
	if (boxes[floor->box].overlap_index & BLOCKABLE) {
		boxes[floor->box].overlap_index &= ~BLOCKED;
	}
}

// Bring a standing block's raise to the sector it is standing on NOW. Anything
// may have moved the block since the raise (see ng_pushable_raised_at); the
// push/pull code pairs its own unraise/raise around a move, so this is a
// no-op there, and it is what repairs every other mover.
void NGClimbablePushableSyncRaise(int16_t item_number, int32_t climbable_block_height) {
	if (item_number < 0 || item_number >= ITEM_COUNT || climbable_block_height <= 0) {
		return;
	}
	if (!ng_pushable_floor_saved[item_number] || !ng_pushable_raised_at[item_number]) {
		return;
	}
	ITEM_INFO *item = &items[item_number];
	FLOOR_INFO *here = NGClimbablePushableSector(item);
	if (!here || here == ng_pushable_raised_at[item_number]) {
		return;
	}
	if (T4P_GETENV("T4P_DEBUG_PUSHFLOOR")) {
		fprintf(stderr, "PUSHFLOOR SYNC     gc=%u item=%d: raise is on another sector than the block - moving it\n",
		        (uint32_t)GlobalCounter, item_number);
	}
	NGClimbablePushableUnraise(item_number, climbable_block_height);
	NGClimbablePushableRaise(item_number, climbable_block_height);
}

// A climbable pushable restored from a savegame BELOW its own sector's floor
// is a save written while log 576's bug had already sunk it: nothing in the
// engine puts a block under the floor it stands on. Put it back on the floor
// - the save is otherwise a dead end, the block being out of reach. Call it
// before the block's raise is applied, while the sector still holds its true
// floor.
void NGClimbablePushableHealSunk(int16_t item_number) {
	if (item_number < 0 || item_number >= ITEM_COUNT) {
		return;
	}
	ITEM_INFO *item = &items[item_number];
	FLOOR_INFO *floor = NGClimbablePushableSector(item);
	if (!floor || floor->floor == -127 || floor->pit_room != 255) {
		return;
	}
	// The sector's TRUE floor: if this block's own raise is applied to this
	// very sector, the byte currently reads the block's top, not the floor.
	int32_t floor_y = (int32_t)floor->floor * 256;
	if (ng_pushable_floor_saved[item_number] && ng_pushable_raised_at[item_number] == floor) {
		floor_y = (int32_t)ng_pushable_saved_floor[item_number] * 256;
	}
	if (item->pos.y_pos > floor_y) {
#if T4P_LEGACY_SAVES
		Log(1, "NGClimbablePushableHealSunk: item %d restored %d units below its sector floor (%d > %d) - lifted back onto it",
		    item_number, item->pos.y_pos - floor_y, item->pos.y_pos, floor_y);
		item->pos.y_pos = floor_y;
#else
		Log(1, "NGClimbablePushableHealSunk: item %d is %d units below its sector floor (%d > %d) - left there, not healed",
		    item_number, item->pos.y_pos - floor_y, item->pos.y_pos, floor_y);
		T4POldSaveForm("a pushable block sunk into its floor (the fault of log 576; not healed)");
#endif
	}
}

// The same for every climbable pushable in the level - run AFTER the NG
// savegame chunks, because chunk 0x8006 (moved-item positions) restores a
// block's position again after the classic stream and would put it back
// under the floor.
void NGClimbablePushableHealSunkAll(void) {
	for (int32_t i = 0; i < level_items; i++) {
		if (objects[items[i].object_number].collision != MovableBlockCollision) {
			continue;
		}
		if (GetMoveableBlockHeight((int16_t)i) <= 0) {
			continue;
		}
		NGClimbablePushableHealSunk((int16_t)i);
	}
}

static void NGLatchPushablePlatform(int16_t item_number, int32_t climbable_block_height);

int32_t GetMoveableBlockHeight(int16_t item_number) {
	MOD_GLOBAL_INFO* global_info = get_game_mod_global_info();
	MOD_LEVEL_MISC_INFO* misc_info = get_game_mod_level_misc_info(gfCurrentLevel);

	ITEM_INFO *item = T4PlusGetItemInfoForID(item_number);

	int32_t climbable_block_height = 0;
	if (global_info->trng_pushable_extended_ocb && item->trigger_flags & 0x40) {
		climbable_block_height = item->trigger_flags & 0x1f;
	} else if (misc_info->enable_standing_pushables) {
		climbable_block_height = (item->trigger_flags & 0xf00) >> 8;
	}

	return climbable_block_height;
}

// A falling pushable's record - see NGTickPushableFall and the comment above NGStartPushableLedgeFall.
struct NGPushableFall {
	uint8_t type = 0;       // 0 none, 0x16 push-off-ledge, 0x15 trapdoor
	uint8_t rot_done = 0;   // 0x16: the landing rate has been computed (rec+6)
	uint16_t frame = 0;     // rec+4
	int32_t target_y = 0;   // 0x16: the floor it lands on (rec+8)
	int32_t fall_dist = 0;  // 0x16: target_y - start y (rec+0xc)
	int32_t rot_rate = 0;   // 0x16: x_rot delta per frame once computed (rec+0x10); 0x15: wobble rate (rec+8)
	bool raise_waits = false;   // 0x15 from FLEP's old-style trapdoor (log 1313): see NGWakePushablesOnTrapdoor
};
static NGPushableFall ng_pushable_fall[ITEM_COUNT];

void InitialiseMovingBlock(int16_t item_number) {
	ITEM_INFO* item;

	item = &items[item_number];
	ClearMovableBlockSplitters(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number);
	ng_pushable_fall[item_number] = NGPushableFall();   // a fall the last level (or a load) cut short is over (log 1313)

	MOD_GLOBAL_INFO *global_info = get_game_mod_global_info();
	MOD_LEVEL_MISC_INFO *misc_info = get_game_mod_level_misc_info(gfCurrentLevel);

	// TRNG
	int32_t climbable_block_height = GetMoveableBlockHeight(item_number);

	if (climbable_block_height) {
		if (item->status == ITEM_INACTIVE) {
			NGClimbablePushableRaise(item_number, climbable_block_height);
		}
		NGLatchPushablePlatform(item_number, climbable_block_height);
	}
}

// TRNG's rule for "is this collided item really in the block's way?".
//
// Both pushable move tests get a numeric patch right after their
// GetCollidedObjects call - 0x35 in TestBlockPush (tomb4.exe 0x409C39) and 0x36
// in the pull test (0x409DE7), landing on Tomb_NextGeneration.dll 0x100d4f11 and
// 0x100d4f6d. They decode to the same rule: if the FIRST item the scan returned
// is an extended pushable (slot PUSHABLE_OBJECT1..5, i.e. 0x9c..0xa0, with a
// non-zero OCB height in bits 0..6) standing at a DIFFERENT y than the block
// being moved, the whole result is discarded - the DLL literally does
// `xor eax, eax; ret` (0x100d4fc2 = 33 c0 c3), so the stock "is it a platform or
// a hammer" loop never runs at all.
//
// Without it a level cannot stack pushables in two storeys, because
// GetCollidedObjects' vertical test carries `rad + HALF_CLICK_SIZE` = 384 units
// of slack and its room list spans every room a portal connects to - so a block
// a whole floor below, in the room underneath and in the same column, reads as
// standing in the way. Mists of Avalon's crypt relief is built exactly like
// that: two relief blocks on the lower floor and two on the upper one, in the
// same columns, and the upper pair could not be moved across the lower pair.
//
// Before this test the patch calls a helper (DLL 0x100d0e67) that walks the
// level's Customize=CUST_SLOT_FLAGS table: when the first collided item's slot
// carries flag 1 the collision is discarded whatever the slot (log 802;
// Movement At The Monastery flags CHAIN and NEW_SLOT6).
// A TREP standing pushable: the game's exe carries TREP's pushable stubs and
// the block has an OCB (the stubs test `word [item+2Ch] != 0`) - log 794.
static bool TrepStandingPushable(ITEM_INFO *item) {
	return NGFlepExePatches()->trep_pushable_rules && item->object_number >= PUSHABLE_OBJECT1 &&
	       item->object_number <= PUSHABLE_OBJECT5 && item->trigger_flags != 0;
}

// TREP (0x40A257 / 0x40A27F -> 0xC40744 / 0xC406C9): a move the tests allowed
// is still refused when another pushable stands exactly on top of the block -
// same x and z, its y at the block's top (y & ~15, less the OCB).
static bool TrepPushableCarriesPushable(ITEM_INFO *item) {
	for (int32_t i = 0; i < level_items; i++) {
		ITEM_INFO *other = &items[i];
		if (other == item || other->object_number < PUSHABLE_OBJECT1 || other->object_number > PUSHABLE_OBJECT5)
			continue;
		if (other->pos.x_pos == item->pos.x_pos && other->pos.z_pos == item->pos.z_pos &&
		        other->pos.y_pos == (item->pos.y_pos & ~0xF) - item->trigger_flags)
			return true;
	}
	return false;
}

// TRNG's numeric patches 0x35 / 0x36 / 0x37 behind the three obstacle scans of the
// move tests (1.3.0.x 0x100d4f11 / 0x100d4f6d / 0x100d4fc5): the FIRST item found is
// no obstacle when its slot is flagged so (0x100d0e67), or when it is an extended
// pushable (OCB & 0x7f) at another height than `block` - the block itself for the
// block's destination, LARA for hers (0x37 compares her y).
static bool NGPushableObstacleIgnored(ITEM_INFO *block, ITEM_INFO *collided) {
	if (NGSlotFlagNoPushableBlock(collided->object_number)) {
		if (T4P_GETENV("T4P_DEBUG_SLOT_FLAGS"))
			fprintf(stderr, "SLOT_FLAGS: pushable %d not blocked by item %d (slot %d)\n", (int)(block - items), (int)(collided - items), collided->object_number);
		return true;
	}

	if (!get_game_mod_global_info()->trng_pushable_extended_ocb) {
		return false;
	}

	if (collided->object_number < PUSHABLE_OBJECT1 || collided->object_number > PUSHABLE_OBJECT5) {
		return false;
	}

	if (!(collided->trigger_flags & 0x7f)) {
		return false;
	}

	return collided->pos.y_pos != block->pos.y_pos;
}

static int32_t TestBlockPush(ITEM_INFO* item, int32_t height, uint16_t quadrant, bool can_push_over_ledges) {
	ITEM_INFO** itemlist;
	ITEM_INFO* collided;
	FLOOR_INFO* floor;
	ROOM_INFO* r;
	int32_t x, y, z, rx, rz;
	int16_t room_number;

	// TRNG
	MOD_GLOBAL_INFO *global_info = get_game_mod_global_info();

	if (global_info->trng_pushable_extended_ocb && item->trigger_flags & 0x40) {
		if (item->trigger_flags & 0x100) { // TRNG: Pushing disabled
			return 0;
		}

		if (quadrant == EAST || quadrant == WEST) {
			if (item->trigger_flags & 0x400) { // TRNG: East and West direction disabled
				return 0;
			}
		} else if (quadrant == NORTH || quadrant == SOUTH) {
			if (item->trigger_flags & 0x200) { // TRNG: North and South direction disabled
				return 0;
			}
		}
	}

	x = item->pos.x_pos;
	y = item->pos.y_pos;
	z = item->pos.z_pos;
	itemlist = (ITEM_INFO**)&tsv_buffer[0];

	switch (quadrant) {
		case NORTH:
			z += BLOCK_SIZE;
			break;

		case EAST:
			x += BLOCK_SIZE;
			break;

		case SOUTH:
			z -= BLOCK_SIZE;
			break;

		case WEST:
			x -= BLOCK_SIZE;
			break;
	}

	room_number = item->room_number;
	floor = GetFloor(x, y - CLICK_SIZE, z, &room_number);
	r = &room[room_number];
	rx = (x - r->x) >> WALL_SHIFT;
	rz = (z - r->z) >> WALL_SHIFT;

	if (r->floor[rx * r->x_size + rz].stopper)
		return 0;

	if (can_push_over_ledges) {
		if (GetHeight(floor, x, y - CLICK_SIZE, z) < y)
			return 0;
	} else {
		if (GetHeight(floor, x, y - CLICK_SIZE, z) != y)
			return 0;
	}

	GetHeight(floor, x, y, z);

	if (height_type != WALL)
		return 0;

	y -= height - 100;
	floor = GetFloor(x, y, z, &room_number);

	if (GetCeiling(floor, x, y, z) > y)
		return 0;

	rx = item->pos.x_pos;
	rz = item->pos.z_pos;
	item->pos.x_pos = x;
	item->pos.z_pos = z;
	// TREP (0x409C20 / 0x409DCA / 0x409F3A): radius -256 for a standing pushable.
	GetCollidedObjects(item, TrepStandingPushable(item) ? -CLICK_SIZE : CLICK_SIZE, 1, itemlist, 0, 0);
	item->pos.x_pos = rx;
	item->pos.z_pos = rz;

	if (itemlist[0] && !NGPushableObstacleIgnored(item, itemlist[0])) {
		for (int32_t i = 0; itemlist[0] != 0; i++, itemlist++) {
			collided = itemlist[0];

			if (collided->object_number == TWOBLOCK_PLATFORM || collided->object_number == HAMMER)
				return 1;
		}

		return 0;
	}

	return 1;
}

// T4P_DEBUG_PUSHBLOCK also names which gate of TestBlockPull refused a pull.
// "She grabs it but nothing happens" has half a dozen possible causes - a
// forbidden direction in the OCB, a stopper sector, a destination floor at a
// different height, a ceiling too low, or something standing in the way - and
// from the outside they are indistinguishable from each other and from the
// grab never having engaged at all.
#define PULL_REFUSE(reason)                                                                   \
	do {                                                                                      \
		if (T4P_GETENV("T4P_DEBUG_PUSHBLOCK")) {                                                  \
			fprintf(stderr, "PULLTEST: block (%d,%d,%d) room=%d quadrant=%u REFUSED: %s\n",   \
			        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,                        \
			        (int32_t)item->room_number, (uint32_t)quadrant, reason);                  \
			fflush(stderr);                                                                   \
		}                                                                                     \
		return 0;                                                                             \
	} while (0)

// The obstacle cases are the ones worth naming: "something is in the way" is
// only actionable once you know WHAT, and a parked _MIP stand-in looks exactly
// like a real creature from here.
#define PULL_REFUSE_ITEM(reason, blocker)                                                     \
	do {                                                                                      \
		if (T4P_GETENV("T4P_DEBUG_PUSHBLOCK")) {                                                  \
			fprintf(stderr, "PULLTEST: block (%d,%d,%d) room=%d quadrant=%u REFUSED: %s "     \
			        "- item %d (obj %d) at (%d,%d,%d) room=%d status=%d\n",                   \
			        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,                        \
			        (int32_t)item->room_number, (uint32_t)quadrant, reason,                   \
			        (int32_t)((blocker) - items), (int32_t)(blocker)->object_number,          \
			        (blocker)->pos.x_pos, (blocker)->pos.y_pos, (blocker)->pos.z_pos,         \
			        (int32_t)(blocker)->room_number, (int32_t)(blocker)->status);             \
			fflush(stderr);                                                                   \
		}                                                                                     \
		return 0;                                                                             \
	} while (0)

static int32_t TestBlockPull(ITEM_INFO* item, int32_t height, uint16_t quadrant) {
	ITEM_INFO** itemlist;
	ITEM_INFO* collided;
	FLOOR_INFO* floor;
	ROOM_INFO* r;
	int32_t x, y, z, destx, destz, rx, rz, ignore;
	int16_t room_number;

	// TRNG
	MOD_GLOBAL_INFO *global_info = get_game_mod_global_info();

	if (global_info->trng_pushable_extended_ocb && item->trigger_flags & 0x40) {
		if (item->trigger_flags & 0x80) { // TRNG: Pulling disabled
			PULL_REFUSE("OCB bit 0x80 forbids pulling");
		}

		if (quadrant == EAST || quadrant == WEST) {
			if (item->trigger_flags & 0x400) { // TRNG: East and West direction disabled
				PULL_REFUSE("OCB bit 0x400 forbids east/west");
			}
		} else if (quadrant == NORTH || quadrant == SOUTH) {
			if (item->trigger_flags & 0x200) { // TRNG: North and South direction disabled
				PULL_REFUSE("OCB bit 0x200 forbids north/south");
			}
		}
	}

	itemlist = (ITEM_INFO**)&tsv_buffer[0];
	destx = 0;
	destz = 0;

	switch (quadrant) {
		case NORTH:
			destz = -BLOCK_SIZE;
			break;

		case EAST:
			destx = -BLOCK_SIZE;
			break;

		case SOUTH:
			destz = BLOCK_SIZE;
			break;

		case WEST:
			destx = BLOCK_SIZE;
			break;
	}

	x = item->pos.x_pos + destx;
	y = item->pos.y_pos;
	z = item->pos.z_pos + destz;
	room_number = item->room_number;
	floor = GetFloor(x, y - CLICK_SIZE, z, &room_number);
	r = &room[room_number];
	rx = (x - r->x) >> WALL_SHIFT;
	rz = (z - r->z) >> WALL_SHIFT;

	if (r->floor[rx * r->x_size + rz].stopper)
		PULL_REFUSE("the BLOCK's destination sector is a stopper");

	if (GetHeight(floor, x, y - CLICK_SIZE, z) != y)
		PULL_REFUSE("the BLOCK's destination floor is not level with it");

	floor = GetFloor(x, y - height, z, &room_number);

	if (floor->ceiling << 8 > y - height)
		PULL_REFUSE("the BLOCK's destination ceiling is too low");

	rx = item->pos.x_pos;
	rz = item->pos.z_pos;
	item->pos.x_pos = x;
	item->pos.z_pos = z;
	// TREP (0x409C20 / 0x409DCA / 0x409F3A): radius -256 for a standing pushable.
	GetCollidedObjects(item, TrepStandingPushable(item) ? -CLICK_SIZE : CLICK_SIZE, 1, itemlist, 0, 0);
	item->pos.x_pos = rx;
	item->pos.z_pos = rz;

	if (itemlist[0] && !NGPushableObstacleIgnored(item, itemlist[0])) {
		ITEM_INFO *first_blocker = itemlist[0];

		ignore = 0;

		for (int32_t i = 0; itemlist[0] != 0; i++, itemlist++) {
			collided = itemlist[0];

			if (collided->object_number == TWOBLOCK_PLATFORM || collided->object_number == HAMMER) {
				ignore = 1;
				break;
			}
		}

		if (!ignore)
			PULL_REFUSE_ITEM("something is standing on the BLOCK's destination sector", first_blocker);
	}

	x += destx;
	z += destz;
	room_number = item->room_number;
	floor = GetFloor(x, y - CLICK_SIZE, z, &room_number);

	if (GetHeight(floor, x, y - CLICK_SIZE, z) != y)
		PULL_REFUSE("LARA's destination floor is not level with her");

	floor = GetFloor(x, y - ((HALF_BLOCK_SIZE + CLICK_SIZE) - 6), z, &room_number);

	if (floor->ceiling << 8 > y - ((HALF_BLOCK_SIZE + CLICK_SIZE) - 6))
		PULL_REFUSE("LARA's destination ceiling is too low");

	x = lara_item->pos.x_pos + destx;
	y = lara_item->pos.y_pos;
	z = lara_item->pos.z_pos + destz;
	room_number = lara_item->room_number;
	GetFloor(x, y, z, &room_number);
	r = &room[room_number];
	rx = (x - r->x) >> WALL_SHIFT;
	rz = (z - r->z) >> WALL_SHIFT;

	if (r->floor[rx * r->x_size + rz].stopper)
		PULL_REFUSE("LARA's destination sector is a stopper");

	// LARA's destination is scanned for objects too (tomb4.exe 0x409F0F-0x409F96,
	// the same in TRNG's listing): GetCollidedObjects on Lara moved there, radius
	// 256, and the pull is refused unless the list holds the block itself, a
	// TWOBLOCK_PLATFORM or a HAMMER. The list goes on from where the first loop
	// stopped, as in the exe. Log 569 took this scan out as one the original
	// does not have: it had counted the calls only up to the early return at
	// 0x409E97, not to the routine's end (log 1068, the twin test).
	//
	// TRNG's numeric patch 0x37 (0x409F52; Mists of Avalon's DLL 0x100d4fc5)
	// discards the list when its FIRST item is one TRNG does not stop on - the
	// rule of 0x35 / 0x36 (NGPushableObstacleIgnored), with LARA's height in
	// place of the block's. That is what keeps the crypt relief of Mists of
	// Avalon pullable (log 569): the lower block one storey down, which this
	// scan finds through its 384 units of vertical slack, is an extended
	// pushable at another height. TREP (0x409F3A -> 0xC407F8) scans with radius
	// -256 for a standing pushable, as at its other two sites.
	rx = lara_item->pos.x_pos;
	rz = lara_item->pos.z_pos;
	lara_item->pos.x_pos = x;
	lara_item->pos.z_pos = z;
	GetCollidedObjects(lara_item, TrepStandingPushable(item) ? -CLICK_SIZE : CLICK_SIZE, 1, itemlist, 0, 0);
	lara_item->pos.x_pos = rx;
	lara_item->pos.z_pos = rz;

	if (itemlist[0] && !NGPushableObstacleIgnored(lara_item, itemlist[0])) {
		ITEM_INFO *first_blocker = itemlist[0];

		for (; itemlist[0] != 0; itemlist++) {
			collided = itemlist[0];

			if (collided == item || collided->object_number == TWOBLOCK_PLATFORM || collided->object_number == HAMMER)
				return 1;
		}

		PULL_REFUSE_ITEM("something is standing on LARA's destination sector", first_blocker);
	}

	return 1;
}

// TRNG "pushables have gravity": a pushable resting on a surface that is later
// removed - a trapdoor opening under it, a raising block lowering away - must fall.
// But MovableBlock's gravity fall only runs while the pushable is ACTIVE, and a
// settled pushable is INACTIVE, so nothing wakes it when its floor disappears (it
// just hovers). Once a frame, wake any inactive pushable that is now clearly
// unsupported so MovableBlock's fall runs; it re-settles + RemoveActiveItem's itself
// on landing. (ABC "Cartin' Around The Christmas Trees": push the stone figure onto
// the hinged red platform, pull the lever -> the platform retracts -> the figure
// drops - it used to keep hovering mid-air.)
// --- a pushable's own PLATFORM ---------------------------------------------
//
// TRBiohazard "The Castle - Lowerfloors" builds each of its two castle-garden
// pillars out of THREE items in one sector: the pushable itself
// (PUSHABLE_OBJECT5, OCB 73 = TRNG features + 9 clicks), a RAISING_BLOCK1 under
// it that lifts it out of its socket, and a BRIDGE_FLAT placed at exactly the
// pushable's top - a flat slab whose four quads all use one alpha-tested
// texture patch that is entirely (0,0,0,0), i.e. an INVISIBLE platform. That
// bridge is the pillar's walkable top: the author needed one that survives the
// raising block, since a raising block and a climbable pushable both rewrite
// the same sector floor byte and fight over it (log 502).
//
// A bridge is a static floor object, so nothing in stock tomb4 moves it. The
// pillar therefore left its own platform behind: after the raising block lifted
// the pillar a block and Lara pulled it two sectors away, the slab still sat at
// the pillar's ORIGINAL top, four clicks below the route the puzzle is built
// on, invisible, in the middle of the jump the player has to make. Measured
// across the row after a pull: the balconies, both repositioned pillar tops and
// the upper rooms all read 12800, and the two vacated sectors read 13824.
//
// So treat that slab as part of the pushable: the platform is held at the
// pushable's top every frame, wherever the pushable goes - carried up by the
// raising block, and carried along by a push or a pull.
//
// INFERRED, and flagged as such. No TRNG documentation describes it and it was
// not found in Tomb_NextGeneration.dll (its pushable hooks at 0x100d4a90 /
// 0x100d4de9 move nothing but the block; the bridge floor / ceiling TRNG puts on
// the six bridge slots - its own, 0x100bc040 in this game's 1.3.0.7, logs 596 and
// 941 - move nothing either). It is here because it is what the
// level's own geometry requires. The pairing rule is deliberately exact - a
// BRIDGE slot, in the pushable's sector, at exactly its OCB top - and across
// every installed game it matches ONLY these two pillars: the other five
// pushable/bridge pairs in the collection all sit at dy 0 or a dy that is not
// the pushable's height, and are left alone. T4P_DEBUG_NO_PUSHABLE_PLATFORM
// switches it off; T4P_DEBUG_PUSHABLE_PLATFORM traces it.
static int16_t ng_pushable_platform[ITEM_COUNT];
// Per-level: a stale pairing carried into the next level would move an
// unrelated bridge. InitialiseMovingBlock only runs for levels that HAVE
// pushables, so the level is what the table is keyed on, not a one-shot flag.
static int32_t ng_pushable_platform_level = -1;

// TRNG's own class test for "a bridge" - numeric patch 0x127 compares the slot
// against 336..338 and 495..497, i.e. exactly these six. Exported (moveblok.h).
bool NGIsBridgeSlot(int32_t object_number) {
	return object_number == BRIDGE_FLAT || object_number == BRIDGE_TILT1 ||
	       object_number == BRIDGE_TILT2 || object_number == BRIDGE_TILT3 ||
	       object_number == BRIDGE_TILT4 || object_number == BRIDGE_CUSTOM;
}

void NGResetPushablePlatforms() {
	for (int32_t i = 0; i < ITEM_COUNT; i++) {
		ng_pushable_platform[i] = NO_ITEM;
	}
	ng_pushable_platform_level = gfCurrentLevel;
}

// Latched once, from the level's PLACED geometry, where the relation still
// holds. Afterwards the platform is kept at the top by NGSyncPushablePlatforms,
// so the relation can never be used to re-derive the pairing.
static void NGLatchPushablePlatform(int16_t item_number, int32_t climbable_block_height) {
	if (ng_pushable_platform_level != gfCurrentLevel) {
		NGResetPushablePlatforms();
	}

	if (item_number < 0 || item_number >= ITEM_COUNT || climbable_block_height <= 0) {
		return;
	}

	ITEM_INFO *item = &items[item_number];
	int32_t top = item->pos.y_pos - climbable_block_height * CLICK_SIZE;

	for (int32_t i = 0; i < level_items; i++) {
		ITEM_INFO *other = &items[i];
		if (i == item_number || !NGIsBridgeSlot(other->object_number)) {
			continue;
		}
		if (other->pos.x_pos == item->pos.x_pos && other->pos.z_pos == item->pos.z_pos &&
		    other->pos.y_pos == top) {
			ng_pushable_platform[item_number] = (int16_t)i;
			if (T4P_GETENV("T4P_DEBUG_PUSHABLE_PLATFORM")) {
				fprintf(stderr, "PUSHPLAT: pushable %d (ocb %#x, %d clicks) owns platform item %d (obj %d) at (%d,%d,%d)\n",
				        (int32_t)item_number, item->trigger_flags, climbable_block_height,
				        i, (int32_t)other->object_number,
				        other->pos.x_pos, other->pos.y_pos, other->pos.z_pos);
				fflush(stderr);
			}
			return;
		}
	}
}

// Hold every latched platform at its pushable's top. Declarative on purpose:
// the pushable is moved from several places (the raising-block carry, the
// push/pull motion, the fall, a savegame restore) and a delta applied at each
// of them would be one missed site away from stranding the slab again.
void NGSyncPushablePlatforms() {
	if (ng_pushable_platform_level != gfCurrentLevel) {
		return;
	}
	static const bool disabled = T4P_GETENV("T4P_DEBUG_NO_PUSHABLE_PLATFORM") != NULL;
	if (disabled) {
		return;
	}

	for (int32_t i = 0; i < level_items && i < ITEM_COUNT; i++) {
		int16_t platform_number = ng_pushable_platform[i];
		if (platform_number == NO_ITEM) {
			continue;
		}

		ITEM_INFO *item = &items[i];
		ITEM_INFO *platform = &items[platform_number];
		int32_t top = item->pos.y_pos - GetMoveableBlockHeight((int16_t)i) * CLICK_SIZE;

		if (platform->pos.x_pos == item->pos.x_pos && platform->pos.z_pos == item->pos.z_pos &&
		    platform->pos.y_pos == top) {
			continue;
		}

		if (T4P_GETENV("T4P_DEBUG_PUSHABLE_PLATFORM")) {
			fprintf(stderr, "PUSHPLAT: gc=%u platform %d follows pushable %d: (%d,%d,%d) -> (%d,%d,%d)\n",
			        (uint32_t)GlobalCounter, (int32_t)platform_number, i,
			        platform->pos.x_pos, platform->pos.y_pos, platform->pos.z_pos,
			        item->pos.x_pos, top, item->pos.z_pos);
			fflush(stderr);
		}

		platform->pos.x_pos = item->pos.x_pos;
		platform->pos.y_pos = top;
		platform->pos.z_pos = item->pos.z_pos;

		int16_t room_number = platform->room_number;
		GetFloor(platform->pos.x_pos, platform->pos.y_pos, platform->pos.z_pos, &room_number);
		if (platform->room_number != room_number) {
			ItemNewRoom(platform_number, room_number);
		}
	}
}

// TRNG's two pushable falls are PROGRESSIVE ACTIONS with a per-fall record,
// and each one animates the block on the way down - the push-off-ledge fall
// TIPS the crate over the edge (Requiem "Paris", the crate pushed into the
// floor opening: the walkthrough shows it pitched ~45 degrees while Lara is
// still pushing, and it turns ~90 degrees in all before it lands), the
// trapdoor fall WOBBLES it. Stock ApplyItemGravity dropped both bolt upright.
// Transcribed from Tomb_NextGeneration.dll 1.3.0.7 (progressive tick table
// 0x10052a4e, index type-1; the records are 32 bytes at 0x10376ea7):
//
//   type 0x16, push-off-ledge - starter 0x100b8138 (called every frame of
//   Lara's PUSHBLOCK state on an OCB-0x20 block, 0x100d4ac7): returns unless
//   the floor under the block is below it and the block is at Lara's height;
//   sets y_rot = Lara's y_rot unless OCB 0x600 locks a direction (the manual's
//   "the engine requires to rotate the facing of the pushable"), fallspeed 0,
//   rec: target = that floor, fall_dist = target - y. Tick 0x1004ff64:
//   fallspeed += 5, capped at 60 (fall_dist <= 512) or 120; y += fallspeed;
//   until the cap is first hit x_rot -= 0x300 a frame, clamped to -0x100 for a
//   one-click fall and -0x200 for two clicks (a nudge, not a tip); on the frame
//   the cap is hit a per-frame rate is computed that brings x_rot back to 0
//   over the frames left (or, for a drop of 2+ sectors, carries it on the
//   other way), and from then on x_rot += rate. A ONE-SECTOR drop is 21
//   frames, never capped: 21 x 0x300 = -0x3f00, 89 degrees - the "90 degree
//   turn". Landing (y >= target): y = target, x_rot = 0, SFX 122, and a camera
//   bounce of -146 for a drop of a sector or more.
//
//   type 0x15, trapdoor - starter 0x100c61e2 (NGWakePushablesOnTrapdoor):
//   rec rate = 0x80, fallspeed 0. Tick 0x1005042c: for the first 30 frames,
//   and after that until x_rot is 0 again, x_rot += rate with the rate
//   flipping sign at +-0x200; fallspeed += 4 capped at 120, but the block
//   only starts DESCENDING on frame 16 - it shakes in place for half a second
//   first. Landing as above.
//
// A save written mid-fall loses the record (TRNG keeps it in chunk 0x8007;
// we do not write these two types): the block finishes its drop through the
// stock gravity fallback below, upright, and the landed branch still zeroes
// x_rot. A few frames of a rare event; not worth a chunk. (The record itself, NGPushableFall, stands above
// InitialiseMovingBlock, which clears it.)

// Log 645: the block's heavy triggers were already fired on the snap frame of
// the push-to-stand animation; the settle must not fire them again.
static bool ng_pushable_heavy_tested_at_snap[ITEM_COUNT];

// DELIBERATE DEVIATION (log 645), in a TRNG game only - the five non-TRNG games
// fire them where their exe does, at the stand-up's last frame (the port's
// ruling, log 1094): fire the destination sector's HEAVY triggers
// on the frame the push/pull LOOP decides it is over - the frame before Lara
// enters the push-to-stand animation (417/418) - instead of on that animation's
// last frame, where stock tomb4 and the TRNG-patched exe (409A4A) have it.
//
// Movement At The Monastery's bell corridor is guarded by a "do not stop along
// the way" penalty: a silent rolling ball in a sealed room polls a condition
// trigger "Lara is performing animation 417" every frame, and its body is a
// catastrophe (bell lifted 8 sectors, quake, snowmobile flung, rooms flooded).
// The finale's own heavy trigger on the destination sector UNTRIGGERS that ball.
// In the original (walkthrough at 4103 s, stepped at 30 fps) the finale plays
// and the penalty never fires, so there the disarm wins the race against the
// poll; here the poll won it by 18 frames. Every decodable link - the ball's
// patch 0x5F, the condition handler, condition 30, the mover, the exe's settle -
// matches ours and the mechanism that orders them in TRNG was NOT found. Firing
// the heavy test on the loop's last frame reproduces the original's outcome
// with the smallest change: the same sector, before any frame of 417 exists
// for the poll to see, whatever the active-item order. The settle still
// deactivates the block; it just does not test the sector a second time.
static void NGFirePushableDestinationTriggers(int16_t item_number, ITEM_INFO *item) {
	item->pos.x_pos = (item->pos.x_pos & -HALF_BLOCK_SIZE) | HALF_BLOCK_SIZE;
	item->pos.z_pos = (item->pos.z_pos & -HALF_BLOCK_SIZE) | HALF_BLOCK_SIZE;

	// Only the probe: GetFloor follows portals from the block's current room,
	// and the room change itself stays with the settle below, so the climbable
	// raise bookkeeping (604/638/639) sees exactly the sequence it always did.
	int16_t room_number = item->room_number;
	GetHeight(GetFloor(item->pos.x_pos, item->pos.y_pos - CLICK_SIZE, item->pos.z_pos, &room_number),
	          item->pos.x_pos, item->pos.y_pos - CLICK_SIZE, item->pos.z_pos);

	if (T4P_GETENV("T4P_DEBUG_TG_BRIEF")) {
		fprintf(stderr, "PUSHBLOCK: gc=%u item=%d obj=%d pos=(%d,%d,%d) room=%d sector=(%d,%d) trigger_index=%p (loop end, log 645)\n",
		        (uint32_t)GlobalCounter, item_number, item->object_number,
		        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number,
		        item->pos.x_pos >> 10, item->pos.z_pos >> 10, (void*)trigger_index);
		fflush(stderr);
	}

	TestTriggers(trigger_index, true, item->flags & IFL_CODEBITS);
	ng_pushable_heavy_tested_at_snap[item_number] = true;
}

static void NGStartPushableLedgeFall(int16_t item_number, ITEM_INFO *item, int32_t floor_height) {
	NGPushableFall &f = ng_pushable_fall[item_number];
	f.type = 0x16;
	f.rot_done = 0;
	f.frame = 0;
	f.target_y = floor_height;
	f.fall_dist = floor_height - item->pos.y_pos;
	f.rot_rate = 0;
	if (!(item->trigger_flags & 0x600))
		item->pos.y_rot = lara_item->pos.y_rot;
	item->fallspeed = 0;
}

static void NGStartPushableTrapdoorFall(int16_t item_number, ITEM_INFO *item) {
	NGPushableFall &f = ng_pushable_fall[item_number];
	f.type = 0x15;
	f.rot_done = 0;
	f.frame = 0;
	f.target_y = 0;
	f.fall_dist = 0;
	f.rot_rate = 0x80;
	f.raise_waits = false;
	item->fallspeed = 0;
}

// One frame of the fall. Returns false when no TRNG record is running, so the
// caller uses the stock gravity instead. `floor_height` is the floor under the
// block this frame (TRNG reads item->floor, which its room update keeps).
static bool NGTickPushableFall(int16_t item_number, ITEM_INFO *item, int32_t floor_height) {
	NGPushableFall &f = ng_pushable_fall[item_number];
	if (f.type == 0x16) {
		f.frame++;
		int32_t fs = item->fallspeed + 5;
		bool capped = false;
		if (f.fall_dist <= 0x200) {
			if (fs > 60) { fs = 60; capped = true; }
		} else if (fs > 120) {
			fs = 120; capped = true;
		}
		item->fallspeed = (int16_t)fs;
		item->pos.y_pos += fs;

		int16_t xrot;
		if (!f.rot_done) {
			xrot = (int16_t)(item->pos.x_rot - 0x300);
			if (f.fall_dist <= 0x100) {
				if (xrot <= -0x100) xrot = -0x100;
			} else if (f.fall_dist <= 0x200) {
				if (xrot <= -0x200) xrot = -0x200;
			}
			if (capped) {
				// TRNG: item->floor - y, i.e. the distance still to fall.
				int32_t remaining = (floor_height != NO_HEIGHT ? floor_height : f.target_y) - item->pos.y_pos;
				f.rot_done = 1;
				f.rot_rate = 0;
				if (remaining > 0) {
					int32_t frames_left = remaining / fs;
					if (frames_left > 0) {
						// The item's x_rot BEFORE this frame's step, as a u16.
						int32_t r = 0x10000 - (int32_t)(uint16_t)item->pos.x_rot;
						f.rot_rate = (remaining >= 0x800) ? -(r / frames_left) : (r / frames_left);
					}
				}
			}
		} else {
			xrot = (int16_t)(item->pos.x_rot + f.rot_rate);
		}
		item->pos.x_rot = xrot;
		if (T4P_GETENV("T4P_DEBUG_PUSHBLOCK")) {
			fprintf(stderr, "PUSHFALL: gc=%u item=%d ledge frame=%u fs=%d y=%d target=%d dist=%d x_rot=%d yrot=%d rot_done=%d rate=%d\n",
			        (uint32_t)GlobalCounter, item_number, f.frame, fs, item->pos.y_pos, f.target_y, f.fall_dist,
			        item->pos.x_rot, item->pos.y_rot, f.rot_done, f.rot_rate);
		}
		return true;
	}
	if (f.type == 0x15) {
		int16_t xrot = item->pos.x_rot;
		int32_t rate = f.rot_rate;
		if (f.frame < 30 || xrot != 0) {
			xrot = (int16_t)(xrot + rate);
			if (rate > 0) {
				if (xrot >= 0x200) rate = -rate;
			} else if (xrot <= -0x200) {
				rate = -rate;
			}
			item->pos.x_rot = xrot;
			f.rot_rate = rate;
		}
		int32_t fs = item->fallspeed + 4;
		if (fs > 120) fs = 120;
		item->fallspeed = (int16_t)fs;
		if (f.frame > 15)
			item->pos.y_pos += fs;
		f.frame++;
		if (T4P_GETENV("T4P_DEBUG_PUSHBLOCK")) {
			fprintf(stderr, "PUSHFALL: gc=%u item=%d trapdoor frame=%u fs=%d y=%d x_rot=%d rate=%d\n",
			        (uint32_t)GlobalCounter, item_number, f.frame, fs, item->pos.y_pos, item->pos.x_rot, f.rot_rate);
		}
		return true;
	}
	return false;
}

static void NGEndPushableFall(int16_t item_number, ITEM_INFO *item) {
	NGPushableFall &f = ng_pushable_fall[item_number];
	// TRNG bounces the camera (-146) when a ledge fall was a sector or more,
	// and always on a trapdoor fall.
	if (f.type == 0x15 || (f.type == 0x16 && f.fall_dist >= 0x400))
		camera.bounce = -146;
	f.type = 0;
	f.raise_waits = false;
	item->pos.x_rot = 0;
}

// TRNG's ONLY "the floor went away" fall for a settled pushable: the hook at
// the head of OpenTrapDoor (tomb4.exe 0x4135F9, numeric patch 0x61 -> DLL
// 0x100c61e2). It walks TRNG's pushable list and, for every block standing at
// the trapdoor's EXACT x/y/z, sets the per-item state byte to 4 ("fall in
// flight") and queues a type-0x15 progressive action that drops it. Nothing
// else in the DLL drops a pushable whose support vanishes: the push-off-ledge
// fall (type 0x16, 0x100b8138) runs only while Lara is pushing at the block's
// own level, and a raising block CARRIES its block (bit 2, 0x1005ac85). A
// block over a hole opened by a FLIPMAP stays where it is until the level's
// script moves it.
//
// This used to be a per-frame scan that woke ANY inactive pushable whose floor
// probe read lower than its base (log 328, written for ABC's christmastrees
// figure on TRAPDOOR1 512 - which this covers: the figure is pushed onto the
// trapdoor's own sector first). Coyote Creek 2 "Battle for Coyote Creek" is
// the case that scan gets wrong: the crate pushed onto the jail-cell grate
// (item 8) is dropped by the level's own MoveItem (60 units/frame, 2040 units,
// exactly -256 -> the cell floor at 1792) once the bars break and the flipmap
// opens the hole. The scan dropped it by gravity first, and the scripted move
// then drove it 2040 units further, four clicks under the cell floor.
void NGWakePushablesOnTrapdoor(ITEM_INFO *trapdoor, bool (*over)(ITEM_INFO *trapdoor, int32_t x, int32_t z)) {
	if (!get_game_mod_global_info()->trng_pushables_have_gravity)
		return;

	for (int32_t i = 0; i < level_items; i++) {
		ITEM_INFO* item = &items[i];
		if (item->object_number < PUSHABLE_OBJECT1 || item->object_number > PUSHABLE_OBJECT5)
			continue;
		if (item->active || item->status == ITEM_INVISIBLE)
			continue;
		if (item->pos.y_pos != trapdoor->pos.y_pos)
			continue;
		if (over ? !over(trapdoor, item->pos.x_pos, item->pos.z_pos)   // FLEP's old-style trapdoor, two squares (log 1313)
		         : item->pos.x_pos != trapdoor->pos.x_pos || item->pos.z_pos != trapdoor->pos.z_pos)
			continue;

		if (T4P_GETENV("T4P_DEBUG_PUSHBLOCK") || T4P_GETENV("T4P_DEBUG_PUSHFLOOR")) {
			fprintf(stderr, "PUSHFALL: gc=%u trapdoor %d opened under pushable %d at (%d,%d,%d) room %d - waking it\n",
			        (uint32_t)GlobalCounter, (int32_t)T4PlusGetIDForItemInfo(trapdoor), i,
			        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number);
			fflush(stderr);
		}

		AddActiveItem((int16_t)i);
		item->status = ITEM_ACTIVE;
		NGStartPushableTrapdoorFall((int16_t)i, item);

		if (over) {
			// FLEP's trapdoor hangs over the floor of its own sector, where TR4's own lies on a way into the room below: a
			// climbable block's raise is on the very floor it falls to and would catch it a block's height too high. It comes off
			// now and goes back on where the block lands.
			const int32_t climbable_block_height = GetMoveableBlockHeight((int16_t)i);
			if (climbable_block_height > 0)
				NGClimbablePushableUnraise((int16_t)i, climbable_block_height);
			ng_pushable_fall[i].raise_waits = true;
		}
	}
}

void MovableBlock(int16_t item_number) {
	ITEM_INFO* item;
	PHD_VECTOR pos;
	int32_t offset;
	uint16_t quadrant;
	int16_t frame, base;
	static int8_t sfx = 0;

	item = &items[item_number];

	MOD_GLOBAL_INFO *global_info = get_game_mod_global_info();
	MOD_LEVEL_MISC_INFO *misc_info = get_game_mod_level_misc_info(gfCurrentLevel);
	// TRNG
	int32_t climbable_block_height = GetMoveableBlockHeight(item_number);

	// TRNG
	if (global_info->trng_pushables_have_gravity) {
		int16_t room_number = item->room_number;
		FLOOR_INFO *floor_info = GetFloor(item->pos.x_pos, item->pos.y_pos - 128, item->pos.z_pos, &room_number);
		int32_t height = GetHeight(floor_info, item->pos.x_pos, item->pos.y_pos - 128, item->pos.z_pos);

		if (item->pos.y_pos < height &&
		    (item->gravity_status || ng_pushable_fall[item_number].type ||
		     (lara_item->current_anim_state == AS_PUSHBLOCK && item->pos.y_pos == lara_item->pos.y_pos &&
		      global_info->trng_pushable_extended_ocb && (item->trigger_flags & 0x60) == 0x60))) {
			// A block above its floor falls only when a fall is already running
			// (a record, or gravity_status restored from a save written mid-fall)
			// or when TRNG's push-off-ledge starter (0x100b8138) would arm one
			// this frame. TRNG has no generic pushable gravity (log 617): a block
			// a script mover LIFTS while it is still active - Movement At The
			// Monastery's stone bell rises 32 clicks the instant Lara's end-of-
			// push animation starts - stays lifted. Falling it here fought the
			// mover frame by frame (lift 4, drop, clamp), gravity_status never
			// cleared, the end-of-push branch below never fired its heavy
			// trigger, and the whole reward chain was lost.
			if (!item->gravity_status && !ng_pushable_fall[item_number].type) {
				NGStartPushableLedgeFall(item_number, item, height);
			}
			item->gravity_status = 1;
			if (!NGTickPushableFall(item_number, item, height))
				ApplyItemGravity(item);

			floor_info = GetFloor(item->pos.x_pos, item->pos.y_pos - 128, item->pos.z_pos, &room_number);
			height = GetHeight(floor_info, item->pos.x_pos, item->pos.y_pos - 128, item->pos.z_pos);
			// Never leave the block BELOW its floor for a frame. A fallspeed of
			// 54 carried Coyote Creek 2's jail-cell crate 14 units past the -256
			// grate; that one frame under the room's minfloor sent
			// NGRehomeCarriedPushable's stranded-room search into the cell's
			// FLIPPED-OUT twin (room 142), and the crate vanished until the push
			// ended. Land on the floor now; the branch below settles it next frame.
			if (height != NO_HEIGHT && item->pos.y_pos > height)
				item->pos.y_pos = height;
			if (item->room_number != room_number)
				ItemNewRoom(item_number, room_number);
		} else if (item->gravity_status) {
			item->gravity_status = 0;
			item->pos.y_pos = height;
			NGEndPushableFall(item_number, item);
			SoundEffect(SFX_BOULDER_FALL, &item->pos, SFX_DEFAULT);

			// If the object has landed and Lara is not performing animations, complete the sequence.
			if (lara_item->anim_number != LARA_ANIM_PULL && lara_item->anim_number != LARA_ANIM_PUSH && lara_item->anim_number != 417 && lara_item->anim_number != 418) {
				floor_info = GetFloor(item->pos.x_pos, item->pos.y_pos - 128, item->pos.z_pos, &room_number);
				height = GetHeight(floor_info, item->pos.x_pos, item->pos.y_pos - 128, item->pos.z_pos);

				TestTriggers(trigger_index, true, item->flags & IFL_CODEBITS);
				RemoveActiveItem(item_number);
				item->status = ITEM_INACTIVE;
				// The move is over, so the engagement ends with it and the raise
				// below is the final word. DELIBERATE deviation: TRNG leaves its
				// 0x1025e7b8 set here and lets the NEXT frame's anim-state check
				// drop it, which costs one frame with the block non-solid.
				// Dropping it now reaches the same steady state a frame earlier
				// and keeps this port's play-validated "solid the instant the
				// push ends".
				ng_engaged_pushable = NO_ITEM;

				if (climbable_block_height > 0) {
					if (item->room_number != room_number)
						ItemNewRoom(item_number, room_number);

					NGClimbablePushableRaise(item_number, climbable_block_height);
				}
			}
		}
	}

	pos.x = 0;
	pos.y = 0;
	pos.z = 0;
	quadrant = uint16_t(lara_item->pos.y_rot + 0x2000) / 0x4000;

	switch (lara_item->anim_number) {
		case LARA_ANIM_PUSH:
			frame = lara_item->frame_number;
			base = anims[LARA_ANIM_PUSH].frame_base;

			// TRNG (patch 0x64 at 0x4096AC, 1.3.0.7 0x100d5ca1): no scraping and no end sound
			// while the block falls off the ledge it was pushed over (log 1060).
			if (ng_script_is_trng && ng_pushable_fall[item_number].type == 0x16) {
			} else if ((frame < base + 30 || frame > base + 67) && (frame < base + 78 || frame > base + 125) && (frame < base + 140 || frame > base + 160)) {
				if (sfx) {
					SoundEffect(SFX_PUSH_BLOCK_END, &item->pos, SFX_ALWAYS);
					sfx = 0;
				}
			} else {
				SoundEffect(SFX_PUSHABLE_SOUND, &item->pos, SFX_ALWAYS);
				sfx = 1;
			}

			GetLaraJointPos(&pos, LMX_HAND_L);

			switch (quadrant) {
				case NORTH:
					offset = pos.z + *(int32_t*)&item->item_flags[2] - *(int32_t*)&lara_item->item_flags[2];

					if (abs(item->pos.z_pos - offset) < HALF_BLOCK_SIZE && item->pos.z_pos < offset)
						item->pos.z_pos = offset;

					break;

				case EAST:
					offset = pos.x + *(int32_t*)item->item_flags - *(int32_t*)lara_item->item_flags;

					if (abs(item->pos.x_pos - offset) < HALF_BLOCK_SIZE && item->pos.x_pos < offset)
						item->pos.x_pos = offset;

					break;

				case SOUTH:
					offset = pos.z + *(int32_t*)&item->item_flags[2] - *(int32_t*)&lara_item->item_flags[2];

					if (abs(item->pos.z_pos - offset) < HALF_BLOCK_SIZE && item->pos.z_pos > offset)
						item->pos.z_pos = offset;

					break;

				case WEST:
					offset = pos.x + *(int32_t*)item->item_flags - *(int32_t*)lara_item->item_flags;

					if (abs(item->pos.x_pos - offset) < HALF_BLOCK_SIZE && item->pos.x_pos > offset)
						item->pos.x_pos = offset;

					break;
			}


			if (lara_item->frame_number == anims[lara_item->anim_number].frame_end - 1) {
				// T4Plus: Update Room
				UpdateItemRoom(item_number, -CLICK_SIZE);

				if (input & IN_ACTION) {
					// TRNG
					MOD_GLOBAL_INFO *global_info = get_game_mod_global_info();
					bool can_push_over_ledges = false;
					if (global_info->trng_pushable_extended_ocb && item->trigger_flags & 0x40) {
						if (!(item->trigger_flags & 0x100)) { // TRNG: Pushing disabled
							can_push_over_ledges = item->trigger_flags & 0x20;
						}
					}

					if (!TestBlockPush(item, BLOCK_SIZE, quadrant, can_push_over_ledges))
						lara_item->goal_anim_state = 2;
				} else {
					lara_item->goal_anim_state = 2;
				}

				if (ng_script_is_trng && lara_item->goal_anim_state == 2 &&
				    (item->gravity_status == 0 || !get_game_mod_global_info()->trng_pushables_have_gravity)) {
					NGFirePushableDestinationTriggers(item_number, item);   // log 645; TRNG games only (log 1094)
				}
			}

			break;

		case LARA_ANIM_PULL:
			frame = lara_item->frame_number;
			base = anims[LARA_ANIM_PULL].frame_base;

			if ((frame < base + 40 || frame > base + 122) && (frame < base + 130 || frame > base + 170)) {
				if (sfx) {
					SoundEffect(SFX_PUSH_BLOCK_END, &item->pos, SFX_ALWAYS);
					sfx = 0;
				}
			} else {
				SoundEffect(SFX_PUSHABLE_SOUND, &item->pos, SFX_ALWAYS);
				sfx = 1;
			}

			GetLaraJointPos(&pos, LMX_HAND_L);

			switch (quadrant) {
				case NORTH:
					offset = pos.z + *(int32_t*)&item->item_flags[2] - *(int32_t*)&lara_item->item_flags[2];

					if (abs(item->pos.z_pos - offset) < HALF_BLOCK_SIZE && item->pos.z_pos > offset)
						item->pos.z_pos = offset;

					break;

				case EAST:
					offset = pos.x + *(int32_t*)item->item_flags - *(int32_t*)lara_item->item_flags;

					if (abs(item->pos.x_pos - offset) < HALF_BLOCK_SIZE && item->pos.x_pos > offset)
						item->pos.x_pos = offset;

					break;

				case SOUTH:
					offset = pos.z + *(int32_t*)&item->item_flags[2] - *(int32_t*)&lara_item->item_flags[2];

					if (abs(item->pos.z_pos - offset) < HALF_BLOCK_SIZE && item->pos.z_pos < offset)
						item->pos.z_pos = offset;

					break;

				case WEST:
					offset = pos.x + *(int32_t*)item->item_flags - *(int32_t*)lara_item->item_flags;

					if (abs(item->pos.x_pos - offset) < HALF_BLOCK_SIZE && item->pos.x_pos < offset)
						item->pos.x_pos = offset;

					break;
			}

			if (lara_item->frame_number == anims[lara_item->anim_number].frame_end - 1) {
				// T4Plus: Update Room
				UpdateItemRoom(item_number, -CLICK_SIZE);

				if (input & IN_ACTION) {
					if (!TestBlockPull(item, BLOCK_SIZE, quadrant))
						lara_item->goal_anim_state = 2;
				} else {
					lara_item->goal_anim_state = 2;
				}

				if (ng_script_is_trng && lara_item->goal_anim_state == 2 &&
				    (item->gravity_status == 0 || !get_game_mod_global_info()->trng_pushables_have_gravity)) {
					NGFirePushableDestinationTriggers(item_number, item);   // log 645; TRNG games only (log 1094)
				}
			}

			break;

		case 417:
		case 418:
			frame = lara_item->frame_number;

			if (frame == anims[417].frame_base || frame == anims[418].frame_base) {
				item->pos.x_pos = (item->pos.x_pos & -HALF_BLOCK_SIZE) | HALF_BLOCK_SIZE;
				item->pos.z_pos = (item->pos.z_pos & -HALF_BLOCK_SIZE) | HALF_BLOCK_SIZE;
			}

			if (frame == anims[lara_item->anim_number].frame_end) {
				if (item->gravity_status == 0 || !global_info->trng_pushables_have_gravity) {
					int16_t room_number = item->room_number;
					GetHeight(GetFloor(item->pos.x_pos, item->pos.y_pos - CLICK_SIZE, item->pos.z_pos, &room_number),
					          item->pos.x_pos, item->pos.y_pos - 256, item->pos.z_pos);
					if (item->room_number != room_number)
						ItemNewRoom(item_number, room_number);

					// TEMP DEBUG (bell-finale repro): which sector's heavy
					// triggers a settled pushable actually fires - the whole
					// post-push chain hangs off this one call.
					if (T4P_GETENV("T4P_DEBUG_TG_BRIEF")) {
						fprintf(stderr, "PUSHBLOCK: gc=%u item=%d obj=%d pos=(%d,%d,%d) room=%d sector=(%d,%d) trigger_index=%p\n",
						        (uint32_t)GlobalCounter, item_number, item->object_number,
						        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number,
						        item->pos.x_pos >> 10, item->pos.z_pos >> 10, (void*)trigger_index);
						fflush(stderr);
					}

					if (ng_pushable_heavy_tested_at_snap[item_number]) {
						ng_pushable_heavy_tested_at_snap[item_number] = false;   // tested at the snap frame (log 645)
					} else {
						TestTriggers(trigger_index, true, item->flags & IFL_CODEBITS);
					}
					RemoveActiveItem(item_number);
					item->status = ITEM_INACTIVE;
					// The move is over, so the engagement ends with it and the raise
					// below is the final word. DELIBERATE deviation: TRNG leaves its
					// 0x1025e7b8 set here and lets the NEXT frame's anim-state check
					// drop it, which costs one frame with the block non-solid.
					// Dropping it now reaches the same steady state a frame earlier
					// and keeps this port's play-validated "solid the instant the
					// push ends".
					ng_engaged_pushable = NO_ITEM;

					if (climbable_block_height > 0) {
						NGClimbablePushableRaise(item_number, climbable_block_height);
					}
				}
			}

			break;
	}
}

void MovableBlockCollision(int16_t item_number, ITEM_INFO* laraitem, COLL_INFO* coll) {
	ITEM_INFO* item;
	PHD_VECTOR pos;
	int16_t* bounds;
	int16_t room_number, yrot, quadrant;

	item = &items[item_number];

	MOD_GLOBAL_INFO *global_info = get_game_mod_global_info();
	MOD_LEVEL_MISC_INFO* misc_info = get_game_mod_level_misc_info(gfCurrentLevel);

	// TRNG
	int32_t climbable_block_height = 0;
	if (global_info->trng_pushable_extended_ocb && item->trigger_flags & 0x40) {
		climbable_block_height = item->trigger_flags & 0x1f;
		// TREP
	} else if (misc_info->enable_standing_pushables) {
		climbable_block_height = (item->trigger_flags & 0xf00) >> 8;
	}

	// TRNG: a FALLING block has no OCB this frame. The head of its collision
	// replacement (DLL 0x100d4a1e) reads the per-item state byte at
	// 0x1025e096 and, while any of bits 0xe is set - 4 is "fall in flight",
	// written by the fall's own progressive action at 0x100b81f5 - substitutes
	// 0 for the OCB word, so the climbable height is 0, the raise/unraise
	// recompute below is skipped and the block collides as a plain object
	// until it has landed. Our fall is MovableBlock's gravity_status.
	//
	// Without this the recompute fires on the first frame of a drop
	// (block y != Lara's y), raises the NEW sector by the block's height, and
	// the gravity code's "landed" branch then snaps the block UP onto that
	// raised floor. Coyote Creek 2 "Battle for Coyote Creek", item 8: pushed
	// from a -512 floor onto the -256 grate over the jail cell, it went to
	// -1280 - three clicks INTO the ceiling, most of it clipped away.
	// Bit 8 of the same byte is "moved by a plugin" (TRNG services 39 / 40,
	// NGPushableStartMove below): a crane carrying the block, the plugin's
	// falling-item action.
	if (item->gravity_status || NGPushableMovedByPlugin(item_number)) {
		climbable_block_height = 0;
	}

	room_number = item->room_number;

	// Vanilla does this as ONE statement:
	//
	//   item->pos.y_pos = GetHeight(GetFloor(x, y - CLICK_SIZE, z, &room_number), x, y, z);
	//   if (item->room_number != room_number) ItemNewRoom(item_number, room_number);
	//
	// so the GetFloor serves two purposes at once - it re-grounds the block
	// AND it tells ItemNewRoom which room the block's sector really belongs
	// to. Both suppressions below want only the FIRST of those, but wrapping
	// the whole statement silently disabled the second, leaving room_number
	// pinned to the block's stored room and ItemNewRoom permanently dead
	// (trng_advanced_block_raising_behaviour is on for every TRNG level, so
	// that was every pushable in every TRNG game).
	//
	// It bites when a climbable pushable stands over a pit portal. Its own
	// AlterFloorHeight raises its sector's floor to its top, so the probe one
	// click above its base now falls THROUGH that portal and resolves to the
	// room below - which is precisely the case ItemNewRoom exists to fix.
	// Without the migration the grab gate a few lines down
	// (`room_number == item->room_number`, probed the same way but from
	// Lara's room) can never agree, and the block is impossible to grab at
	// all. TRBiohazard "The Castle - Lowerfloors": the wooden crate in the
	// courtyard, item 309, stored room 107, sector resolving to room 108.
	//
	// TODO: currently, climable blocks are not compatible with raising blocks.
	FLOOR_INFO *block_floor = GetFloor(item->pos.x_pos, item->pos.y_pos - CLICK_SIZE, item->pos.z_pos, &room_number);

	// The original's first statement sets the block onto the floor under it on
	// every frame Lara is within reach (exe 0x409FF8-0x40A00F). TRNG's
	// replacement makes the same two calls and drops the write (DLL
	// 0x100d4b45-0x100d4b5e): its carries lift the block and its gravity drops
	// it. TREP's stub (0x40A00F -> 0xC40484) keeps the write for all but its
	// standing pushables.
	//
	// A game that is not a TRNG game has the carries (traps.cpp, upstream's
	// trng_advanced_block_raising_behaviour, on by default) but not the
	// gravity, so a block whose floor fell away - a trapdoor, a TWOBLOCK
	// platform going down - stayed in the air. The port's ruling (log 1069):
	// those games keep the original's DROP and the carries' smooth RIDE - the
	// write is made only when the floor is below the block. Upward the
	// original jumps the block to the top of a raising block at once (the
	// raising block alters the floor in one step as it starts); the carry
	// lifts it with the raising block instead.
	// T4P_DEBUG_PUSHABLE_REGROUND_ORIGINAL=1: the original's write both ways.
	if (climbable_block_height == 0) {
		if (!get_game_mod_global_info()->trng_advanced_block_raising_behaviour) {
			item->pos.y_pos = GetHeight(block_floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
		} else if (!ng_script_is_trng && !TrepStandingPushable(item)) {
			const bool both_ways = T4P_GETENV("T4P_DEBUG_PUSHABLE_REGROUND_ORIGINAL") != nullptr;
			int32_t floor_height = GetHeight(block_floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
			if (floor_height > item->pos.y_pos || (both_ways && floor_height != item->pos.y_pos)) {
				if (T4P_GETENV("T4P_DEBUG_PUSHBLOCK")) {
					fprintf(stderr, "PUSHBLK: gc=%u item=%d set onto its floor %d -> %d (%s; log 1069)\n",
					        (uint32_t)GlobalCounter, (int32_t)item_number, item->pos.y_pos, floor_height,
					        floor_height > item->pos.y_pos ? "dropped: the floor under it fell away" : "lifted: the original's rule, by switch");
					fflush(stderr);
				}
				item->pos.y_pos = floor_height;
			}
		}
	}

	// Not a bare `if (item->room_number != room_number) ItemNewRoom(...)` any
	// more: that probe silently fails to cross a sector a RAISING_BLOCK has made
	// solid, so a block lifted into the room above kept the room below and the
	// grab gate below could never agree with it. The helper keeps this the
	// engine's own probe and only adds the ceiling-portal fallback - which is
	// also what REPAIRS a savegame written while a block was stuck that way.
	NGRehomeCarriedPushable(item);
	room_number = item->room_number;

	// TRNG re-decides a climbable pushable's floor raise on EVERY frame rather
	// than toggling it (DLL 0x100d4a54..0x100d4b2a - see ng_engaged_pushable).
	// Drop a stale engagement first: it survives only while Lara is actually
	// holding the block.
	if (!NGLaraIsHoldingPushable(laraitem)) {
		ng_engaged_pushable = NO_ITEM;
	}

	// A standing climbable block whose raise is on some OTHER sector than the
	// one it stands on has been moved by something that is not the push/pull
	// code (a TRNG MoveItem=, an organizer, a teleport). Bring the raise along
	// before any grab logic can undo it in the wrong place.
	if (climbable_block_height > 0 && ng_engaged_pushable != item_number) {
		NGClimbablePushableSyncRaise(item_number, climbable_block_height);
	}

	// The recompute itself. `unraise` while she is holding the block at its own
	// level, `raise` otherwise - both idempotent, so this costs nothing on the
	// frames where the answer has not changed. The important half is the ELSE:
	// it is what puts the block's collision back after an alignment that never
	// completed, which is the whole of the Aquatlantis bug.
	if (climbable_block_height > 0) {
		if (item->pos.y_pos == laraitem->pos.y_pos && ng_engaged_pushable == item_number) {
			NGClimbablePushableUnraise(item_number, climbable_block_height);
		} else if (!ng_pushable_fall[item_number].raise_waits) {
			NGClimbablePushableRaise(item_number, climbable_block_height);
		}
	}

	// T4P_DEBUG_PUSHBLOCK - one line per pushable collision call: every gate of
	// the grab, the MovingBlockBounds verdict, and - the pair that matters when
	// a pushable moves on its own - the block's own floor probe next to its y.
	// "It sank and can no longer be grabbed" is read straight off floorprobe
	// jumping while ipos follows it down (log 502).
	if (T4P_GETENV("T4P_DEBUG_PUSHBLOCK")) {
		int16_t probe_room = laraitem->room_number;
		GetFloor(item->pos.x_pos, item->pos.y_pos - CLICK_SIZE, item->pos.z_pos, &probe_room);
		int16_t floor_room = item->room_number;
		FLOOR_INFO *fall_floor = GetFloor(item->pos.x_pos, item->pos.y_pos - 128, item->pos.z_pos, &floor_room);
		int32_t fall_height = GetHeight(fall_floor, item->pos.x_pos, item->pos.y_pos - 128, item->pos.z_pos);
		int16_t *dbg_bounds = GetBoundsAccurate(item);
		int16_t dbg_mb[12];
		for (int32_t bi = 0; bi < 12; bi++) dbg_mb[bi] = MovingBlockBounds[bi];
		dbg_mb[0] = dbg_bounds[0] - 100;
		dbg_mb[1] = dbg_bounds[1] + 100;
		dbg_mb[4] = dbg_bounds[4] - 200;
		dbg_mb[5] = 0;
		int16_t dbg_yrot = item->pos.y_rot;
		item->pos.y_rot = (laraitem->pos.y_rot + 0x2000) & 0xC000;
		int32_t dbg_tlp = TestLaraPosition(dbg_mb, item, laraitem);
		item->pos.y_rot = dbg_yrot;
		fprintf(stderr, "PUSHBLK: gc=%u item=%d h=%d ocb=%#x status=%d active=%d engaged=%d grav=%d ipos=(%d,%d,%d) iroom=%d "
		        "floorprobe=%d floorbyte=%d proberoom=%d lpos=(%d,%d,%d) lroom=%d lyrot=%d action=%d anim=%d "
		        "state=%d gun=%d ismoving=%d gp=%u tlp=%d bounds=[%d %d %d %d %d %d]\n",
		        (uint32_t)GlobalCounter, (int32_t)item_number, climbable_block_height, item->trigger_flags,
		        item->status, item->active, (int32_t)ng_engaged_pushable, item->gravity_status,
		        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, item->room_number,
		        fall_height, fall_floor ? fall_floor->floor * 256 : -1, probe_room,
		        laraitem->pos.x_pos, laraitem->pos.y_pos, laraitem->pos.z_pos, laraitem->room_number,
		        laraitem->pos.y_rot, (int32_t)((input & IN_ACTION) != 0), laraitem->anim_number,
		        laraitem->current_anim_state, lara.gun_status, lara.IsMoving, lara.GeneralPtr, dbg_tlp,
		        dbg_bounds[0], dbg_bounds[1], dbg_bounds[2], dbg_bounds[3], dbg_bounds[4], dbg_bounds[5]);
		fflush(stderr);
	}

	if (input & IN_ACTION && laraitem->current_anim_state == AS_STOP && laraitem->anim_number == LARA_ANIM_BREATH && !laraitem->gravity_status &&
	        lara.gun_status == LG_NO_ARMS && item->status == ITEM_INACTIVE && item->trigger_flags >= 0 || (lara.IsMoving && lara.GeneralPtr == item_number)) {
		room_number = laraitem->room_number;
		GetFloor(item->pos.x_pos, item->pos.y_pos - CLICK_SIZE, item->pos.z_pos, &room_number);

		if (room_number == item->room_number) {
			// TRNG - disable movement in certain directions
			if (global_info->trng_pushable_extended_ocb && item->trigger_flags & 0x40) {
				quadrant = (uint16_t)(laraitem->pos.y_rot + (BLOCK_SIZE * 8)) >> W2V_SHIFT;
				if (quadrant == EAST || quadrant == WEST) {
					if (item->trigger_flags & 0x400) { // TRNG: East and West direction disabled
						return;
					}
				} else if (quadrant == NORTH || quadrant == SOUTH) {
					if (item->trigger_flags & 0x200) { // TRNG: North and South direction disabled
						return;
					}
				}
			}

			const bool trep_standing = TrepStandingPushable(item);

			bounds = GetBoundsAccurate(item);
			MovingBlockBounds[0] = bounds[0] - 100;
			MovingBlockBounds[1] = bounds[1] + 100;
			if (trep_standing) {
				// TREP (0x40A0CE -> 0xC40810): the window is 100 INSIDE the block's
				// sides for a standing pushable.
				MovingBlockBounds[0] = bounds[0] + 100;
				MovingBlockBounds[1] = bounds[1] - 100;
			}
			MovingBlockBounds[4] = bounds[4] - 200;
			MovingBlockBounds[5] = 0;
			yrot = item->pos.y_rot;
			item->pos.y_rot = (laraitem->pos.y_rot + 0x2000) & 0xC000;

			if (TestLaraPosition(MovingBlockBounds, item, laraitem)) {
				// TRNG's pushable collision (1.3.0.7 0x100d4cb7): once Lara is in place and the
				// OCB lets her push that way, the block is the item she uses (log 1206).
				if (ng_script_is_trng)
					NGStoreItemIndexUsedByLara(item_number);

				if (climbable_block_height != 0) {
					// NGLE: remove the block collision immediately, so Lara can
					// walk into the grab position through the sector the raise
					// would otherwise fill. TRNG does exactly this pair, in this
					// order, at DLL 0x100d4cb0: claim the block, then unraise.
					//
					// It does NOT touch item->status (that write is what wrecked
					// the block in Aquatlantis), and it does NOT restore anything
					// on the way out - the top-of-frame recompute above owns the
					// raise from here on, so every exit from this window, taken
					// or aborted, is already handled.
					ng_engaged_pushable = item_number;
					NGClimbablePushableUnraise(item_number, climbable_block_height);
				}

				// The exe's own stand-off is 35 on either axis; 105 is TRNG's for
				// its climbable blocks. A TREP standing pushable gets the exe's.
				if ((uint16_t(yrot + 0x2000) / 0x4000) + ((uint16_t)item->pos.y_rot / 0x4000) & 1)
					if (climbable_block_height == 0 || trep_standing)
						MovingBlockPos.z = bounds[0] - 35;
					else
						MovingBlockPos.z = bounds[0] - 105;
				else if (climbable_block_height == 0 || trep_standing)
					MovingBlockPos.z = bounds[4] - 35;
				else
					MovingBlockPos.z = bounds[0] - 105;

				// TREP (0x40A16E -> 0xC40624): for a standing pushable the answer
				// of MoveLaraPosition is not waited for - one step towards the
				// place, then animation 120 at once.
				bool arrived = MoveLaraPosition(&MovingBlockPos, item, laraitem) != 0;

				if (trep_standing) {
					// TREP (0x40A1A5 -> 0xC40586): her facing goes onto the axis
					// when it is within 35 degrees of one.
					const int16_t facing = laraitem->pos.y_rot;
					if (facing >= -0x18E2 && facing <= 0x18E2)
						laraitem->pos.y_rot = 0;
					else if (facing >= 0x271E && facing <= 0x58E2)
						laraitem->pos.y_rot = 0x4000;
					else if (facing >= 0x671D || facing <= -0x671D)
						laraitem->pos.y_rot = -0x8000;
					else if (facing >= -0x58E2 && facing <= -0x271E)
						laraitem->pos.y_rot = -0x4000;
					arrived = true;
				}

				if (arrived) {
					laraitem->anim_number = LARA_ANIM_PPREADY;
					laraitem->frame_number = anims[LARA_ANIM_PPREADY].frame_base;
					laraitem->current_anim_state = AS_PPREADY;
					laraitem->goal_anim_state = AS_PPREADY;
					lara.IsMoving = 0;
					lara.gun_status = LG_HANDS_BUSY;
					lara.CornerX = item;

					// Lara is now in AS_PPREADY, so the engagement recorded
					// above survives the next frame's staleness check and the
					// block stays passable while she holds it. TRNG has no
					// re-raise here either (0x100d4d1e sets the animation and
					// nothing else); the raise is the recompute's business.
				} else {
					lara.GeneralPtr = item_number;
				}
			} else if (lara.IsMoving && lara.GeneralPtr == item_number) {
				lara.IsMoving = 0;
				lara.gun_status = LG_NO_ARMS;
			}

			item->pos.y_rot = yrot;
		}
	} else if (laraitem->current_anim_state == AS_PPREADY && laraitem->frame_number == anims[LARA_ANIM_PPREADY].frame_base + 19 && lara.CornerX == item) {
		pos.x = 0;
		pos.y = 0;
		pos.z = 0;
		quadrant = (uint16_t)(laraitem->pos.y_rot + (BLOCK_SIZE * 8)) >> W2V_SHIFT;

		if (input & IN_FORWARD) {
			// TRNG
			MOD_GLOBAL_INFO *global_info = get_game_mod_global_info();
			bool can_push_over_ledges = false;
			if (global_info->trng_pushable_extended_ocb && item->trigger_flags & 0x40) {
				if (!(item->trigger_flags & 0x100)) { // TRNG: Pushing disabled
					can_push_over_ledges = item->trigger_flags & 0x20;
				}
			}

			if (!TestBlockPush(item, BLOCK_SIZE, quadrant, can_push_over_ledges))
				return;

			// TREP (0x40A24C -> 0xC40842, 0x40A257 -> 0xC40744).
			if (TrepStandingPushable(item) && (item->pos.y_pos != laraitem->pos.y_pos || TrepPushableCarriesPushable(item)))
				return;

			laraitem->goal_anim_state = AS_PUSHBLOCK;

			if (climbable_block_height > 0) {
				// NGLE: Reset the floorstate and position back to normal
				NGClimbablePushableUnraise(item_number, climbable_block_height);
			}
		} else if (input & IN_BACK) {
			if (!TestBlockPull(item, BLOCK_SIZE, quadrant))
				return;

			// TREP (0x40A274 -> 0xC4086C, 0x40A27F -> 0xC406C9).
			if (TrepStandingPushable(item) && (item->pos.y_pos != laraitem->pos.y_pos || TrepPushableCarriesPushable(item)))
				return;

			laraitem->goal_anim_state = AS_PULLBLOCK;

			if (climbable_block_height > 0) {
				// NGLE: Reset the floorstate and position back to normal
				NGClimbablePushableUnraise(item_number, climbable_block_height);
			}
		} else {
			return;
		}

		// TRNG re-asserts the engagement at both move starts (DLL 0x100d4e30
		// for the push, 0x100d4e70 for the pull) so the block stays unraised
		// for the whole travel. Here `status`/AddActiveItem are the REAL pair -
		// they are undone together when MovableBlock finishes the move - unlike
		// the alignment window above, which must not touch either.
		ng_engaged_pushable = item_number;

		AddActiveItem(item_number);
		ng_pushable_heavy_tested_at_snap[item_number] = false;   // a new move: log 645's flag is per move
		item->status = ITEM_ACTIVE;
		lara.head_x_rot = 0;
		lara.head_y_rot = 0;
		lara.torso_x_rot = 0;
		lara.torso_y_rot = 0;
		GetLaraJointPos(&pos, LMX_HAND_L);
		*(int32_t*)&laraitem->item_flags[0] = pos.x;
		*(int32_t*)&laraitem->item_flags[2] = pos.z;
		*(int32_t*)&item->item_flags[0] = item->pos.x_pos;
		*(int32_t*)&item->item_flags[2] = item->pos.z_pos;
	} else {
		if (climbable_block_height == 0) {
			ObjectCollision(item_number, laraitem, coll);
		}
	}
}

void InitialisePlanetEffect(int16_t item_number) {
	ITEM_INFO* item;
	ITEM_INFO* item2;
	char* pifl;
	uint8_t others[4];
	int32_t nOthers = 0;

	item = &items[item_number];
	item->mesh_bits = 0;

	for (int32_t i = 0; i < level_items; i++) { //get the pushable we are linked to
		item2 = &items[i];

		if (item2->object_number >= PUSHABLE_OBJECT1 && item2->object_number <= PUSHABLE_OBJECT5 && item2->trigger_flags == item->trigger_flags) {
			item->item_flags[0] = i;
			break;
		}
	}

	if (item->trigger_flags == 1) { //get other planet effects
		// Four at most: the exe counts nothing either, and a level with more than five of them
		// wrote past the array (log 1057).
		for (int32_t i = 0; i < level_items && nOthers < 4; i++) {
			item2 = &items[i];

			if (item2->object_number == PLANET_EFFECT && item_number != i)
				others[nOthers++] = i;
		}

		pifl = (char*)&item->item_flags[2];

		for (int32_t i = 0; i < 4; i++) {
			for (int32_t j = 0; j < nOthers; j++) {
				item2 = &items[others[j]];

				if (item2->trigger_flags == i + 2) {
					*pifl++ = others[j];
					break;
				}
			}
		}
	}
}

void ControlPlanetEffect(int16_t item_number) {
	ITEM_INFO* item;
	ITEM_INFO* item2;
	PHD_VECTOR pos;
	PHD_VECTOR pos2;
	char* pifl;
	int32_t b, g;

	item = &items[item_number];

	if (!TriggerActive(item))
		return;

	if (item->item_flags[0] > 0) {
		// Disable the pushable: a negative OCB. TRNG (from 1.2.2.7, ListTr4Patch's
		// Patch_perBugPlanetEffect at 0x40A46A) writes `xor 0xFFBF` over the exe's
		// `neg`: every bit flips but 64, TRNG's "new pushable" bit. A negated OCB 1..4
		// has bit 64 set, so the block became a climbable one 28-31 clicks tall and
		// raised its sector's floor by as much (Another Bloody Christmas 3, log 1060).
		ITEM_INFO* block = &items[item->item_flags[0]];

		if (ng_script_is_trng && is_mod_trng_version_equal_or_greater_than_target(1, 2, 2, 7))
			block->trigger_flags ^= int16_t(0xFFBF);
		else
			block->trigger_flags = -block->trigger_flags;	//disable pushable :D

		item->item_flags[0] = NO_ITEM;
	}

	item->mesh_bits = 255;
	AnimateItem(item);

	if (item->trigger_flags == 1) {
		if ((items[(item->item_flags[2]) & 0xff].flags & IFL_CODEBITS) == IFL_CODEBITS &&
		        (items[(item->item_flags[2] >> 8) & 0xff].flags & IFL_CODEBITS) == IFL_CODEBITS &&
		        (items[(item->item_flags[3]) & 0xff].flags & IFL_CODEBITS) == IFL_CODEBITS &&
		        (items[(item->item_flags[3] >> 8) & 0xff].flags & IFL_CODEBITS) == IFL_CODEBITS) {
			pos.x = 0;
			pos.y = 0;
			pos.z = 0;
			GetJointAbsPosition(item, &pos, 0);

			item2 = find_an_item_with_object_type(ANIMATING4);
			pos2.x = 0;
			pos2.y = 0;
			pos2.z = 0;
			GetJointAbsPosition(item2, &pos2, 0);

			b = (GetRandomControl() & 0x1F) + 224;
			g = b - (GetRandomControl() & 0x3F);
			TriggerLightningGlow(pos.x, pos.y, pos.z, RGBA(0, g, b, (GetRandomControl() & 0x1F) + (QUARTER_CLICK_SIZE - (QUARTER_CLICK_SIZE / 4))));
			TriggerLightningGlow(pos2.x, pos2.y, pos2.z, RGBA(0, g, b, (GetRandomControl() & 0x1F) + QUARTER_CLICK_SIZE));

			if (!(GlobalCounter & 3))
				TriggerLightning(&pos, &pos2, (GetRandomControl() & 0x1F) + 32, RGBA(0, g, b, 24), 1, 32, 5);

			pifl = (char*)&item->item_flags[2];

			for (int32_t i = 0; i < 4; i++) {
				pos2.x = 0;
				pos2.y = 0;
				pos2.z = 0;
				GetJointAbsPosition(&items[(uint8_t)pifl[i]], &pos2, 0);	// 0..255 (log 1057)

				if (!(GlobalCounter & 3))
					TriggerLightning(&pos2, &pos, (GetRandomControl() & 0x1F) + 32, RGBA(0, g, b, 24), 1, 32, 5);

				TriggerLightningGlow(pos.x, pos.y, pos.z, RGBA(0, g, b, (GetRandomControl() & 0x1F) + 48));
				SoundEffect(SFX_ELEC_ARCING_LOOP, (PHD_3DPOS*)&pos, SFX_DEFAULT);
				pos = pos2;
			}

			TriggerLightningGlow(pos2.x, pos2.y, pos2.z, RGBA(0, g, b, (GetRandomControl() & 0x1F) + 48));
		}
	}
}

void DrawPlanetEffect(ITEM_INFO* item) {
	OBJECT_INFO* obj;
	int16_t** meshpp;
	int32_t* bone;
	int16_t* frm[2];
	int16_t* rot;
	int32_t poppush;

	// T4Plus: Animation safety check
	if (item->anim_number < 0 || item->anim_number >= num_anims) {
		return;
	}

	if (!item->mesh_bits)
		return;

	GetFrames(item, frm, &poppush);

	phd_PushMatrix();
	phd_TranslateAbs(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
	phd_RotYXZ(item->pos.y_rot, item->pos.x_rot, item->pos.z_rot);
	CalculateObjectLighting(item, frm[0]);

	obj = &objects[item->object_number];
	meshpp = &meshes[obj->mesh_index];
	bone = &bones[obj->bone_index];
	phd_TranslateRel(frm[0][6], frm[0][7], frm[0][8]);
	rot = frm[0] + 9;
	gar_RotYXZsuperpack(&rot, 0);
	// FLEP's vertex shader subject (0x40A79B / 0x40A82C, log 898): the slot,
	// mesh 0 here and the count of meshes drawn in the loop.
	NGFlepVSSubject(item->object_number, 0);
	phd_PutPolygons(*meshpp, -1);
	phd_PutPolygons(*meshpp, -1);
	meshpp += 2;

	for (int32_t i = 0; i < obj->nmeshes - 1; i++, bone += 4, meshpp += 2) {
		NGFlepVSSubject(item->object_number, i + 1);
		poppush = bone[0];

		//These look inverted..
		if (poppush & 1)
			phd_PopMatrix();

		if (poppush & 2)
			phd_PushMatrix();

		phd_TranslateRel(bone[1], bone[2], bone[3]);
		gar_RotYXZsuperpack(&rot, 0);
		phd_PutPolygons(*meshpp, -1);
	}

	phd_PopMatrix();
}

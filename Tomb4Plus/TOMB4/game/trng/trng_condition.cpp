#include "../../tomb4/pch.h"

#include <vector>

#include "../../specific/3dmath.h"
#include "../../specific/function_stubs.h"
#include "../../specific/dxshell.h"
#include "../../specific/file.h"

#include "../control.h"
#include "../effects.h"
#include "../objects.h"
#include "../draw.h"
#include "../gameflow.h"
#include "../door.h"
#include "../items.h"
#include "../lot.h"
#include "../sphere.h"
#include "../lara.h"
#include "../lara_states.h"
#include "../newinv.h"
#include "../savegame.h"
#include "../sound.h"

#include "trng.h"
#include "trng_arithmetic.h"
#include "trng_condition.h"
#include "trng_cutscene_actor.h"
#include "trng_demo.h"
#include "trng_env_condition.h"
#include "trng_extra_state.h"
#include "trng_triggergroup.h"
#include "trng_anim_texture.h"
#include "trng_keypad.h"

#include "../../tomb4/tomb4plus/t4plus_inventory.h"
#include "../../tomb4/tomb4plus/t4plus_objects.h"

#include "../../specific/input.h"
#include "../../specific/dxsound.h"
#include "../../tomb4/tomb4plus/t4plus_items.h"
#include "trng_inventory.h"
#include "trng_script_parser.h"   // NGGetString - conditions 93/94 (log 1186)
#include "trng_akyvmix.h"           // the plugins' conditions from floordata (log 1308)
#include "trng_drones.h"
#include "trng_flep_triggers.h"     // FLEP's two plugins' (log 1311)
#include "trng_akyvmix02_tools.h"
#include "trng_classic_inventory.h"

// The item's whole status dword as the exe lays it out at ITEM+0x15EA (our
// bitfields are in the exe's bit order), for condition 14's E0/E1, which TRNG
// tests on the WHOLE dword (0x10077AC4: == 4; 0x10077AE2: & 4 and != 4).
static uint32_t NGItemStatusDword(const ITEM_INFO *item) {
	return (uint32_t)item->active | ((uint32_t)item->status << 1) | ((uint32_t)item->gravity_status << 3) |
	       ((uint32_t)item->hit_status << 4) | ((uint32_t)item->collidable << 5) | ((uint32_t)item->looked_at << 6) |
	       ((uint32_t)item->dynamic_light << 7) | ((uint32_t)item->poisoned << 8) | ((uint32_t)item->ai_bits << 9) |
	       ((uint32_t)item->really_active << 14);
}

// For AkyVMix01's condition 204 (log 1272).
uint32_t NGItemStatusDwordOf(const ITEM_INFO *item) {
	return NGItemStatusDword(item);
}

// T4P_DEBUG_NG_TRACE: condition 14 E0/E1 - our answer beside the DLL formula
// (identical since log 688; a DIFFER line means the two drifted apart).
static void NGTraceCreatureStatusDword(int32_t item_id, int32_t extra, int32_t ours) {
	if (!T4P_GETENV("T4P_DEBUG_NG_TRACE"))
		return;
	const ITEM_INFO *item = T4PlusGetItemInfoForID(item_id);
	if (!item)
		return;
	const uint32_t dw = NGItemStatusDword(item);
	const int32_t trng = extra == 0 ? (dw == 4) : ((dw & 4) && dw != 4);
	fprintf(stderr, "NG_COND14: item=%d E=%d status=%d dword=%#x ours=%d trng=%d%s\n",
	        item_id, extra, (int32_t)item->status, dw, ours, trng, ours != trng ? "  <== DIFFER" : "");
	fflush(stderr);
}

NGOldTrigger old_conditions[NG_MAX_OLD_CONDITIONS];
int32_t old_condition_count;

enum GRID_FRAGMENT_TYPE {
	FRAGMENT_TYPE_SQUARE_FRAGMENT,
	FRAGMENT_TYPE_HORIZONTAL_STRIP_FRAGMENT,
	FRAGMENT_TYPE_VERTICAL_STRIP_FRAGMENT,
	FRAGMENT_TYPE_TWO_CROSSED_STRIPES,
	FRAGMENT_TYPE_DIAGONAL_UPPER_RIGHT_LOWER_LEFT_PASSING_LINE, // DIAGONAL_BOTTOM_UP_PASSING_POINT
	FRAGMENT_TYPE_DIAGONAL_UPPER_LEFT_LOWER_RIGHT_PASSING_LINE, // DIAGONAL_TOP_DOWN_PASSING_POINT
	FRAGMENT_TYPE_TWO_CROSS_DIAGONALS_PASSING_LINE
};

bool NGIsCreatureActive(int16_t item_num) {
	ITEM_INFO *item = T4PlusGetItemInfoForID(item_num);

	if (item->flags & IFL_CLEARBODY) {
		return false;
	}

	if (item->status == ITEM_INVISIBLE) {
		return false;
	}

	return true;
}

// TRNG 0x10076b97: ALL five code bits, `(flags & 0x3e00) == 0x3e00`. Any one
// bit was wrong - Easter Gardens authors a door with one code bit preset, and
// condition 14 "is active" on it started the game's ending at level start.
bool NGIsTriggerActive(ITEM_INFO *item) {
	return (item->flags & IFL_CODEBITS) == IFL_CODEBITS;
}

bool NGGridFragmentCondition(int32_t x_pos, int32_t y_pos, int32_t grid_size, int32_t x_target_coordinate, int32_t y_target_coordinate, GRID_FRAGMENT_TYPE grid_fragment_type, bool inverted) {
	int fragment_size = BLOCK_SIZE / grid_size;
	// Flipped these around to match
	int touching_fragment_x = x_pos / fragment_size;
	int touching_fragment_y = y_pos / fragment_size;

	if (grid_fragment_type == FRAGMENT_TYPE_SQUARE_FRAGMENT) {
		return (touching_fragment_x == x_target_coordinate && touching_fragment_y == y_target_coordinate) != inverted;
	} else if (grid_fragment_type == FRAGMENT_TYPE_VERTICAL_STRIP_FRAGMENT) {
		return (touching_fragment_x == x_target_coordinate) != inverted;
	} else if (grid_fragment_type == FRAGMENT_TYPE_HORIZONTAL_STRIP_FRAGMENT) {
		return (touching_fragment_y == y_target_coordinate) != inverted;
	} else if (grid_fragment_type == FRAGMENT_TYPE_TWO_CROSSED_STRIPES) {
		return (touching_fragment_x == x_target_coordinate || touching_fragment_y == y_target_coordinate) != inverted;
	} else if (grid_fragment_type == FRAGMENT_TYPE_DIAGONAL_UPPER_RIGHT_LOWER_LEFT_PASSING_LINE) {
		return (touching_fragment_x + touching_fragment_y == x_target_coordinate + y_target_coordinate) != inverted;
	} else if (grid_fragment_type == FRAGMENT_TYPE_DIAGONAL_UPPER_LEFT_LOWER_RIGHT_PASSING_LINE) {
		return (touching_fragment_x - touching_fragment_y == x_target_coordinate - y_target_coordinate) != inverted;
	} else if (grid_fragment_type == FRAGMENT_TYPE_TWO_CROSS_DIAGONALS_PASSING_LINE) {
		return ((touching_fragment_x + touching_fragment_y == x_target_coordinate + y_target_coordinate) || (touching_fragment_x - touching_fragment_y == x_target_coordinate - y_target_coordinate)) != inverted;
	} else {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGGridFragmentCondition: grid fragment type unsupported %u!", (uint32_t)grid_fragment_type);
	}

	return false;
}

// Conditions 82 and 83 are a MIRRORED PAIR, and which item's meshes the result
// indexes is the whole difference between them:
//
//   82  "Collision. <#>Moveable is touching Lara with its (E)mesh"
//   83  "Collision. Lara is touching <#>Moveable with her (E)mesh"
//
// **82 indexes LARA's meshes. That is settled by level DATA, and it contradicts a
// reading of the DLL that looked airtight — recorded here so nobody "fixes" it
// again.** Thor2010's *Cleopatra's Tomb* polls condition 82 twenty-four times in
// TriggerGroup 1, on items 223-225 (SQUISHY_BLOCK1) and 226 (FLAME_EMITTER2) with
// (E) = 1..6, to gate crush and flame damage. **Every one of those objects has
// exactly ONE mesh**, so if the bits were the moveable's, only bit 0 could ever be
// set and the level's damage could never fire. Lara's meshes 1..6 are her two
// legs, which is exactly what a crush block and a flame should be testing.
//
// The disassembly appears to say the opposite, and the flaw in it has not been
// found. For the record, so the next attempt starts further along: the condition
// jump table is at 0x1007a46c indexed `n - 1` (dispatch `jmp [ecx*4 + 0x1007a46c]`
// after `sub eax,1` / `cmp eax,0x60`), giving 82 -> 0x10079cd9 and 83 ->
// 0x10079d49. The two handlers push the same pair to `[0x10159a0c]` in opposite
// order and clean 8 bytes (so cdecl, and the LAST push is argument 0): 82 passes
// swap_item as argument 0, 83 passes `*(StrGlob+0)`. Our TestCollision masks over
// argument 0 (`touch_bits |= 1 << i` over arg0's spheres, sphere.cpp:137). Taken
// together that predicts 82 = the moveable's meshes — which the level data
// refutes. The UNVERIFIED links are the identity of `*(StrGlob+0)` and of the
// function behind `[0x10159a0c]`; check those before trusting the chain again.
//
// We do not call TestCollision directly: it writes its SECOND argument's spheres
// into the fixed LaraSpheres[15] buffer, so passing a moveable there overruns for
// any moveable with more than 15 meshes - a latent overrun TRNG's own exe shares.
// The sphere-sphere test is inlined over local buffers instead, which is
// bit-for-bit identical for every real moveable and leaves Lara's touch_bits alone.
static bool NGMeshTouchCondition(uint16_t item_id, uint16_t extra, bool bits_are_lara_meshes) {
	ITEM_INFO* swap_item = T4PlusGetItemInfoForID(item_id);
	if (!swap_item)
		return false;

	SPHERE lara_spheres[34];
	SPHERE move_spheres[34];
	int32_t n_lara = GetSpheres(lara_item, lara_spheres, 1);
	int32_t n_move = GetSpheres(swap_item, move_spheres, 1);

	// The outer loop is whichever item the result is indexed BY.
	const SPHERE* outer = bits_are_lara_meshes ? lara_spheres : move_spheres;
	const SPHERE* inner = bits_are_lara_meshes ? move_spheres : lara_spheres;
	int32_t n_outer = bits_are_lara_meshes ? n_lara : n_move;
	int32_t n_inner = bits_are_lara_meshes ? n_move : n_lara;

	uint32_t touch = 0;
	for (int32_t i = 0; i < n_outer && i < 32; i++) {
		if (outer[i].r <= 0)
			continue;
		for (int32_t j = 0; j < n_inner; j++) {
			if (inner[j].r <= 0)
				continue;
			int32_t dx = outer[i].x - inner[j].x;
			int32_t dy = outer[i].y - inner[j].y;
			int32_t dz = outer[i].z - inner[j].z;
			int32_t r = outer[i].r + inner[j].r;
			if (SQUARE(dx) + SQUARE(dy) + SQUARE(dz) < SQUARE(r)) {
				touch |= 1u << i;
				break;
			}
		}
	}

	bool result = (touch & (1u << (extra & 0x1f))) != 0;

	if (T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
		fprintf(stderr, "NG_TOUCHMESH: gc=%u item=%d mesh=%u bits=%s touch=%#x -> %d\n",
		        (uint32_t)GlobalCounter, (int32_t)item_id, (uint32_t)(extra & 0x1f),
		        bits_are_lara_meshes ? "lara" : "moveable", touch, result ? 1 : 0);
		fflush(stderr);
	}
	return result;
}

// Condition 84: "Creature. <#>Moveable with (E)degrees of view is able to see Lara".
//
// Decoded from Tomb_NextGeneration.dll. The condition jump table is at 0x1007a46c
// indexed by `n - 1` (dispatch `jmp [ecx*4 + 0x1007a46c]` preceded by `sub eax,1`
// / `cmp eax,0x60`), positively identified by the mirrored 82/83 pair above.
// Handler 0x10079db8 calls, through thunk 0x10001edd, the helper at 0x10057f68:
//
//     CanSee(viewer = &items[<#>], target_index = *(u16*)[StrGlob+0x9c] (Lara),
//            h_half = (E) << 11, v_half = 0x2000)
//
// The manual's (E) table is 1 = 22.5 degrees, 2 = 45, 3 = 67.5 ... so (E) counts
// 22.5-degree steps of the FULL cone and `(E) << 11` is its HALF-angle in TR
// units (2048 = 11.25 degrees). Four stages, all of which must pass:
//
//   1. horizontal: the bearing from viewer to target, differenced against the
//      viewer's y_rot, within +/- h_half.
//   2. vertical: pitch within +/- v_half (0x2000 = 45 degrees), where the pitch is
//      built on the DOMINANT horizontal axis - `if (abs(dx) > abs(dz))` use x else
//      use z - exactly as our own CreatureAIInfo does (box.cpp:199). The DLL
//      DOUBLES v_half first when the two are closer than 0x800 (2 sectors), and
//      folds a backwards-facing projection back into range with `+= 0x7fff`.
//   3. distance: fails beyond 0x2800 (10 sectors) measured horizontally.
//   4. sight: LOS between eye points - the viewer's is `y + bounds[2] + 50`, the
//      target's `y + bounds[2] + 100` - and then ObjectOnLOS2, which must hit
//      nothing (999, the same sentinel our ObjectOnLOS2 uses) or the target itself.
//
// The DLL's `+0x4000` after its angle call (exe mGetAngle 0x48D9C0, an angle from +x, clockwise) turns that angle into a
// facing; `phd_atan(dz, dx)` is that facing. Environment condition 71 asks the same routine with its own cone (log 1207).
//
// TWO ERRORS OF TRNG'S are not copied (log 1207, the port's ruling; docs/deliberate-deviations.md):
//   * the vertical cone. TRNG takes the pitch on a SIGNED axis and folds everything past +/-0x1000 by 0x7fff, which is
//     right only for a target towards -x / -z: there the cone is the manual's 45 degrees up and down, towards +x / +z
//     (south, east) anything steeper than 22.5 degrees is folded away and refused, at any distance. Here the pitch is
//     that of the line to the target on the length of that axis, the same in every direction.
//   * the horizontal difference. AbsDiffO (0x10037848) wraps only when the two facings lie beyond -0x4000 and +0x4000;
//     other pairs more than half a turn apart on the number line come out too large, so a cone wider than 180 degrees
//     refused targets inside it. Here the difference wraps.
bool NGItemCanSeeLara(ITEM_INFO* viewer, int32_t h_half) {
	if (!viewer || !lara_item)
		return false;

	ITEM_INFO* target = lara_item;

	int32_t dx = target->pos.x_pos - viewer->pos.x_pos;
	int32_t dy = target->pos.y_pos - viewer->pos.y_pos;
	int32_t dz = target->pos.z_pos - viewer->pos.z_pos;

	// 1. Horizontal cone. A half-angle of 0 disables the test, as in the DLL (`> 0`).
	if (h_half > 0) {
		int16_t delta = (int16_t)(phd_atan(dz, dx) - viewer->pos.y_rot);
		if (abs((int32_t)delta) > h_half)
			return false;
	}

	// 2. Vertical cone, on the dominant horizontal axis; up is positive, as x_rot is.
	int32_t v_half = 0x2000;
	{
		int32_t horizontal = (abs(dx) > abs(dz)) ? abs(dx) : abs(dz);
		if (phd_sqrt(SQUARE(dx) + SQUARE(dy) + SQUARE(dz)) < 0x800)
			v_half <<= 1;
		int16_t pitch = (int16_t)-phd_atan(horizontal, dy);
		int16_t delta = (int16_t)(pitch - viewer->pos.x_rot);
		if (abs((int32_t)delta) > v_half)
			return false;
	}

	// 3. Sight range.
	if (phd_sqrt(SQUARE(dx) + SQUARE(dz)) > 0x2800)
		return false;

	// 4. Line of sight between eye points, then "nothing in the way but Lara".
	GAME_VECTOR src, dest;
	int16_t* bounds = GetBestFrame(viewer);
	src.x = viewer->pos.x_pos;
	src.y = viewer->pos.y_pos + bounds[2] + 50;
	src.z = viewer->pos.z_pos;
	src.room_number = viewer->room_number;

	bounds = GetBestFrame(target);
	dest.x = target->pos.x_pos;
	dest.y = target->pos.y_pos + bounds[2] + 100;
	dest.z = target->pos.z_pos;
	dest.room_number = target->room_number;

	if (!LOS(&src, &dest))
		return false;

	PHD_VECTOR hit_coord;
	MESH_INFO* hit_static = NULL;
	object_on_los_viewer = viewer;   // its own body is not in the way (TRNG's patch 0x144, log 1207)
	int32_t hit = ObjectOnLOS2(&src, &dest, &hit_coord, &hit_static);
	object_on_los_viewer = NULL;

	bool visible = (hit == 999) || (hit == (int32_t)lara.item_number);

	if (T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
		fprintf(stderr, "NG_CANSEE: gc=%u item=%d h_half=%d dist=%d los_hit=%d -> %d\n",
		        (uint32_t)GlobalCounter, (int32_t)(viewer - items), h_half,
		        (int32_t)phd_sqrt(SQUARE(dx) + SQUARE(dz)), hit, visible ? 1 : 0);
		fflush(stderr);
	}
	return visible;
}

// Conditions 69-72: "Fragmented trigger. Check in (E) way if Lara is in the
// <corner> corner triangle with <#>Cathetus Size".
//
// Decoded from Tomb_NextGeneration.dll. Conditions 69..76 all share ONE handler,
// 0x100791d5 (the condition table at 0x1007a46c, index n-1, gives the same address
// for all eight), which re-dispatches on `n - 0x45` through a nested jump table at
// 0x1007a6fb. Each case fills SIX floats - three (a,b) points, the triangle's
// vertices - and hands them to a barycentric point-in-triangle test at 0x10076bb9
// whose edges are INCLUSIVE (it requires s >= 0, t >= 0 and returns false only on a
// zero denominator). Recovered vertices, with `size` = <#> + 1 (the handler does
// `add ax,1` at 0x10079261 before any case runs):
//
//   69  (1024,0)      (1024,size)        (1024-size,0)
//   70  (0,0)         (size,0)           (0,size)
//   71  (1024,1024)   (1024,1024-size)   (1024-size,1024)
//   72  (0,1024)      (0,1024-size)      (size,1024)
//
// THE AXES, which is the part worth getting from the DLL rather than convention:
// the call at 0x1007962e pushes `lara->pos.z_pos & 0x3ff` as the FIRST coordinate
// and `lara->pos.x_pos & 0x3ff` as the second. So the first axis is EAST/WEST and
// runs along world Z (east = 1024), and the second is NORTH/SOUTH along world X
// (north = 0, south = 1024) - which is how 69/71 come out East and 69/70 North.
// TRNG's compass names are swapped from the usual reading of TR's axes (compare
// ENV_DISTANCE_*_WALL, log 497), and this is the same mapping the already
// implemented NGGridFragmentConditionTrigger uses.
//
// Each triangle is right-angled with both legs on the sector edges, so the
// inclusive barycentric region is exactly `|da| + |db| <= size` measured from the
// corner - an identity for this shape, not an approximation.
//
// (E) is the family's standard enum, confirmed against the manual's own
// CONDITION_69_B_H table (0 DEFAULT, 1 PAD, 2 INVERSE, 3 PAD & INVERSE), so bit 0
// is PAD and bit 1 is INVERSE. Note the ORDER the DLL uses: the PAD test is at the
// top of the handler (0x100791e3) and a failure jumps straight to the common exit
// with the result still 0 - so PAD failing yields FALSE even when INVERSE is set,
// and does not become "true because she is outside". Condition 60 above already
// behaves this way.
//
// Conditions 73-76 (log 934): "Fragmented trigger. Check in (E) way if Lara is in
// the South / North / East / West side triangle with <#>Size" - the other four
// cases of the same handler (0x1007944d, 0x100794c7, 0x10079541, 0x100795b9 in the
// DLL of the Beyond the Basics games, md5 da4285a5; the table at 0x1007a46c gives
// 0x100791d5 for all of 69..76). The triangle has its APEX IN THE SECTOR'S CENTRE
// and its base on one side, `size` wide and centred on the side's middle, with
// `size` = <#> + 1 as for the corners and the half taken as a float (no rounding):
//
//   73 south  (512,512)  (512 + size/2, 1024)  (512 - size/2, 1024)
//   74 north  (512,512)  (512 + size/2, 0)     (512 - size/2, 0)
//   75 east   (512,512)  (1024, 512 + size/2)  (1024, 512 - size/2)
//   76 west   (512,512)  (0, 512 + size/2)     (0, 512 - size/2)
//
// (first coordinate east-west = Z, second north-south = X, as above). With
// <#> = 1023 the four are the sector's quarters. These edges are not at 45
// degrees for any other size, so the DLL's own test is transcribed
// (NGPointInTriangle) instead of an identity.

// TRNG's point-in-triangle test, 0x10076bb9 (thunk 0x10002a45 in 1.3.0.7): the
// point's two barycentric weights against the first vertex, both >= 0 and their
// sum <= 1 - the edges belong to the triangle; a triangle without area holds
// nothing. The DLL keeps every intermediate in a 32-bit float and adds the two
// weights on the x87 stack, hence the double in the last line.
static bool NGPointInTriangle(float px, float py, const float *tri) {
	float a = (px - tri[0]) * (tri[5] - tri[1]) - (py - tri[1]) * (tri[4] - tri[0]);
	float b = (tri[0] - px) * (tri[3] - tri[1]) - (tri[1] - py) * (tri[2] - tri[0]);
	float denominator = (tri[2] - tri[0]) * (tri[5] - tri[1]) - (tri[3] - tri[1]) * (tri[4] - tri[0]);

	if (denominator == 0.0f)
		return false;

	float s = a / denominator;
	float t = b / denominator;

	if (s < 0.0f || t < 0.0f)
		return false;

	return ((double)s + (double)t) <= 1.0;
}

static bool NGSideTriangleCondition(uint16_t condition_number, uint16_t main_argument, uint16_t extra) {
	bool pad_trigger = (extra & 0x01) != 0;
	bool inverted = (extra & 0x02) != 0;

	// As for the corners: the PAD test comes first, and failing it is FALSE
	// whatever the INVERSE bit says (0x100791e3).
	if (pad_trigger && lara_item->pos.y_pos != lara_item->floor)
		return false;

	float half = (float)(uint16_t)(main_argument + 1) / 2.0f;
	float east_west = (float)(lara_item->pos.z_pos & 0x3ff);
	float north_south = (float)(lara_item->pos.x_pos & 0x3ff);

	float tri[6] = { 512.0f, 512.0f, 0.0f, 0.0f, 0.0f, 0.0f };
	switch (condition_number) {
	case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_SOUTH_SIDE_TRIANGLE:
		tri[2] = half + 512.0f; tri[3] = 1024.0f; tri[4] = 512.0f - half; tri[5] = 1024.0f; break;
	case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_NORTH_SIDE_TRIANGLE:
		tri[2] = half + 512.0f; tri[3] = 0.0f; tri[4] = 512.0f - half; tri[5] = 0.0f; break;
	case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_EAST_SIDE_TRIANGLE:
		tri[2] = 1024.0f; tri[3] = half + 512.0f; tri[4] = 1024.0f; tri[5] = 512.0f - half; break;
	default:
		tri[2] = 0.0f; tri[3] = half + 512.0f; tri[4] = 0.0f; tri[5] = 512.0f - half; break;
	}

	bool inside = NGPointInTriangle(east_west, north_south, tri);

	if (T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
		fprintf(stderr, "NG_SIDETRI: gc=%u cond=%u size=%u ew=%d ns=%d base=(%g,%g)-(%g,%g) inside=%d inv=%d -> %d\n",
		        (uint32_t)GlobalCounter, (uint32_t)condition_number, (uint32_t)(uint16_t)(main_argument + 1),
		        (int32_t)east_west, (int32_t)north_south, tri[2], tri[3], tri[4], tri[5],
		        inside ? 1 : 0, inverted ? 1 : 0, (inside != inverted) ? 1 : 0);
		fflush(stderr);
	}
	return inside != inverted;
}

// --- Parameters=PARAM_TRIANGLE / PARAM_QUADRILATERAL / PARAM_CIRCLE (log 1205) ---
//
// The shapes conditions 78 / 79 / 80 read. TRNG 1.3.0.7 parses them at
// 0x10070c79 (triangle), 0x100709d4 (quadrilateral) and 0x1007087a (circle),
// and empties all three tables at the start of every
// level (0x1006d669..0x1006d72f: each id table filled with -1, each count 0):
//
//   * at most 256 records of a kind per level ("WARNING: too much
//     Parameters=PARAM_... commands in same level section", record dropped);
//   * the id is a signed word and must be below 2560 ("Too big ID value",
//     record dropped); a later record with the same id replaces the earlier one
//     (the id table is simply overwritten);
//   * TRIANGLE: id, Xa, Ya, Xb, Yb, Xc, Yc - each coordinate an UNSIGNED word
//     made a float (`xor; mov cx, word; fild`), so a "negative" vertex is 65xxx;
//   * QUADRILATERAL: id, A, B, C, D - kept as the two triangles A-B-C and
//     C-D-A (the diagonal A-C), so a quadrilateral "with the vertices in a
//     clockwise order" as the manual asks is covered exactly;
//   * CIRCLE: id, xCenter, yCenter (SIGNED words - the manual: "Negative
//     numbers can be used for the centre"), Radius (an unsigned word).
//
// X is west-east (the world's Z, east high) and Y north-south (the world's X,
// north low), the same axes as every other fragment condition (log 497/934).
// 0xffff is not normalised: TRNG reads it as 65535 (a vertex) or -1 (a centre).
// The 1.2.2.6 DLL (Coyote Creek 2) parses the same fields with records two
// bytes shorter (no `Dynamic` word - a field only plugin-made records use).
struct NGShapeParam {
	int32_t level;
	uint16_t type;      // PARAM_TRIANGLE / PARAM_QUADRILATERAL / PARAM_CIRCLE
	int16_t id;
	float tri1[6];
	float tri2[6];      // a quadrilateral's second triangle
	int16_t centre_x;   // circle, west-east from the sector's north-west corner
	int16_t centre_y;   // circle, north-south
	uint16_t radius;
};
static std::vector<NGShapeParam> ng_shape_params;

void NGResetShapeParams() {
	ng_shape_params.clear();
}

bool NGRegisterShapeParam(int32_t level, uint16_t type, const uint16_t *words, uint32_t word_count) {
	const char *name = type == PARAM_TRIANGLE ? "PARAM_TRIANGLE" : type == PARAM_QUADRILATERAL ? "PARAM_QUADRILATERAL" : "PARAM_CIRCLE";
	const uint32_t needed = type == PARAM_TRIANGLE ? 7 : type == PARAM_QUADRILATERAL ? 9 : 4;
	if (word_count < needed) {
		// The DLL would read the words of whatever follows; the port drops it.
		NGLog(NG_LOG_TYPE_ERROR, "Parameters=%s: the record has %u words, %u needed - dropped (level %d)",
		      name, word_count, needed, level);
		return false;
	}
	int32_t count = 0;
	for (const NGShapeParam &p : ng_shape_params) {
		if (p.level == level && p.type == type)
			count++;
	}
	if (count >= 256) {
		NGLog(NG_LOG_TYPE_ERROR, "Parameters=%s: more than 256 in one level section, id %u dropped (level %d)",
		      name, words[0], level);
		return false;
	}
	const int16_t id = (int16_t)words[0];
	if (id >= 2560) {
		NGLog(NG_LOG_TYPE_ERROR, "Parameters=%s: id %d is too big (TRNG takes ids below 2560) - dropped (level %d)",
		      name, (int32_t)id, level);
		return false;
	}
	if (id < 0) {
		// TRNG's test is signed, so it would write in front of its own id table.
		NGLog(NG_LOG_TYPE_ERROR, "Parameters=%s: id %u is negative to TRNG - dropped (level %d)", name, words[0], level);
		return false;
	}

	NGShapeParam p = {};
	p.level = level;
	p.type = type;
	p.id = id;
	if (type == PARAM_CIRCLE) {
		p.centre_x = (int16_t)words[1];
		p.centre_y = (int16_t)words[2];
		p.radius = words[3];
	} else {
		for (int32_t i = 0; i < 6; i++)
			p.tri1[i] = (float)words[1 + i];
		if (type == PARAM_QUADRILATERAL) {
			// C-D-A
			p.tri2[0] = p.tri1[4]; p.tri2[1] = p.tri1[5];
			p.tri2[2] = (float)words[7]; p.tri2[3] = (float)words[8];
			p.tri2[4] = p.tri1[0]; p.tri2[5] = p.tri1[1];
		}
	}
	ng_shape_params.push_back(p);
	if (T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
		fprintf(stderr, "NG_SHAPEPARAM: level %d %s id %d words", level, name, (int32_t)id);
		for (uint32_t i = 1; i < needed; i++)
			fprintf(stderr, " %d", type == PARAM_CIRCLE && i < 3 ? (int32_t)(int16_t)words[i] : (int32_t)words[i]);
		fprintf(stderr, "\n");
		fflush(stderr);
	}
	return true;
}

// The record the level's id table names: the LAST one of that id in the
// current level, as TRNG's table keeps it. Conditions take <#> as a word, so
// an id at or above 2560 (past TRNG's table) finds nothing here.
static const NGShapeParam *NGFindShapeParam(uint16_t type, uint16_t id) {
	if (id >= 2560)
		return NULL;
	const NGShapeParam *found = NULL;
	for (const NGShapeParam &p : ng_shape_params) {
		if (p.type == type && p.id == (int16_t)id && p.level == (int32_t)gfCurrentLevel)
			found = &p;
	}
	return found;
}

// Conditions 77-80 (log 1205): "Fragmented trigger. Check in (E) way if Lara is
// in the Rhombus with <#>Size / the custom triangle / the quadrilateral / the
// custom Circle defined in the <#>Parameter command". 1.3.0.7: 0x10079683,
// 0x100798d2, 0x100799ed, 0x10079b41 (table 0x1007a46c); 1.2.2.6 (Coyote Creek
// 2) 0x1006174f.., the same code. Paolone's source agrees. Each case:
//
//   * sets only the "restore" flag ([ebp+0x14] = 1), as 60-76 do;
//   * PAD (bit 0 of (E)) first: Lara not on her floor -> FALSE, whatever the
//     INVERSE bit says (the jump goes straight to the common exit);
//   * 78-80: a record the level does not define -> FALSE, again without the
//     INVERSE (`cmp [ebp-0x78],0 / jge / jmp exit`);
//   * otherwise INSIDE, flipped by INVERSE (bit 1).
//
// 77 is two triangles of TRNG's own test (NGPointInTriangle), the rhombus's
// halves above and below the sector's west-east centre line, with half
// diagonals (<#> + 1) / 2 (a word `add dx,1` first, as 69-76 do). 78 and 79
// are that test on the record's triangle(s). 80 is TRNG's distance test
// (DistanzaDaLaraEntro, 0x10081de2) from Lara to the centre placed in HER
// sector - x = (Lara x & ~0x3ff) + yCenter, z = (Lara z & ~0x3ff) + xCenter, y
// = Lara's own - against Radius: the box first, then the distance ROUNDED to
// the nearest unit (NGIsSourcePositionLessThanDistanceToTargetPosition).
//
// After 78-80 TRNG calls DeleteParamCommand(type, id, false, true), which only
// removes a record a PLUGIN made at run time (its `Dynamic` word); a script's
// record stays. The port has no plugin-made shapes, so there is nothing to do.
static int32_t NGParamShapeCondition(uint16_t condition_number, uint16_t main_argument, uint16_t extra) {
	const bool pad_trigger = (extra & 0x01) != 0;
	const bool inverted = (extra & 0x02) != 0;

	if (pad_trigger && lara_item->pos.y_pos != lara_item->floor)
		return 0;

	const float east_west = (float)(lara_item->pos.z_pos & 0x3ff);
	const float north_south = (float)(lara_item->pos.x_pos & 0x3ff);
	bool inside = false;

	switch (condition_number) {
	case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_RHOMBUS: {
		const float half = (float)(uint16_t)(main_argument + 1) / 2.0f;
		const float upper[6] = { 512.0f, 512.0f - half, 512.0f - half, 512.0f, 512.0f + half, 512.0f };
		const float lower[6] = { 512.0f, 512.0f + half, 512.0f - half, 512.0f, 512.0f + half, 512.0f };
		inside = NGPointInTriangle(east_west, north_south, upper) || NGPointInTriangle(east_west, north_south, lower);
		break;
	}
	case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_PARAM_TRIANGLE: {
		const NGShapeParam *p = NGFindShapeParam(PARAM_TRIANGLE, main_argument);
		if (!p)
			return 0;
		inside = NGPointInTriangle(east_west, north_south, p->tri1);
		break;
	}
	case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_PARAM_QUADRILATERAL: {
		const NGShapeParam *p = NGFindShapeParam(PARAM_QUADRILATERAL, main_argument);
		if (!p)
			return 0;
		inside = NGPointInTriangle(east_west, north_south, p->tri1) || NGPointInTriangle(east_west, north_south, p->tri2);
		break;
	}
	default: {
		const NGShapeParam *p = NGFindShapeParam(PARAM_CIRCLE, main_argument);
		if (!p)
			return 0;
		PHD_3DPOS centre = lara_item->pos;
		centre.x_pos = (lara_item->pos.x_pos & ~0x3ff) + p->centre_y;
		centre.z_pos = (lara_item->pos.z_pos & ~0x3ff) + p->centre_x;
		inside = NGIsSourcePositionLessThanDistanceToTargetPosition(&lara_item->pos, &centre, p->radius, false);
		break;
	}
	}

	if (T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
		fprintf(stderr, "NG_PARAMSHAPE: gc=%u cond=%u arg=%u ew=%d ns=%d inside=%d inv=%d -> %d\n",
		        (uint32_t)GlobalCounter, (uint32_t)condition_number, (uint32_t)main_argument,
		        (int32_t)east_west, (int32_t)north_south, inside ? 1 : 0, inverted ? 1 : 0, (inside != inverted) ? 1 : 0);
		fflush(stderr);
	}
	return inside != inverted;
}

// Lara's vertical extent as conditions 9 / 10 / 11 take it (log 951): TRNG does
// not read her bounding box but a height per STATE - 1.3.0.7 0x100777c3, byte
// map 0x1007a664 (state - 13, 0..0x46) into the jump table 0x1007a640; 1.2.2.6
// 0x1005fb40 has the same map. Her bottom is y_pos, moved DOWN for the swimming
// states; her top is the bottom less the height. Swimming underwater the height
// follows her pitch, table 0x1015cfe8 by (x_rot & 0xf000) >> 12.
static void NGVerticalZoneLaraExtent(int32_t *top, int32_t *bottom) {
	static const int32_t swim_height_by_pitch[16] = {
		320, 512, 704, 768, 704, 512, 320, 256,
		320, 512, 704, 768, 704, 512, 320, 256,
	};
	int32_t y = lara_item->pos.y_pos;
	int32_t height;
	switch (lara_item->current_anim_state) {
		case AS_TREAD: case AS_SWIM: case AS_GLIDE:
			height = swim_height_by_pitch[((uint16_t)lara_item->pos.x_rot >> 12) & 0xf];
			y += 192;
			break;
		case AS_UPJUMP:
			height = 832;
			break;
		case AS_SURFTREAD: case AS_SURFSWIM: case AS_SURFBACK: case AS_SURFLEFT: case AS_SURFRIGHT:
			height = 736;
			y += 640;
			break;
		case AS_SWANDIVE:
			height = 256;
			break;
		case AS_CLIMBSTNC: case AS_CLIMBING: case AS_CLIMBLEFT: case AS_CLIMBEND: case AS_CLIMBRIGHT: case AS_CLIMBDOWN:
			height = 624;
			break;
		case AS_DUCK: case AS_DUCKROLL:
			height = 384;
			break;
		case AS_HANG2: case AS_MONKEYSWING: case AS_MONKEYL: case AS_MONKEYR: case AS_MONKEY180:
		case AS_HANGTURNL: case AS_HANGTURNR:
			height = 960;
			break;
		case AS_ALL4S: case AS_CRAWL:
			height = 320;
			break;
		default:
			height = 768;
			break;
	}
	*bottom = y;
	*top = y - height;
}

static bool NGCornerTriangleCondition(uint16_t condition_number, uint16_t main_argument, uint16_t extra) {
	bool pad_trigger = (extra & 0x01) != 0;
	bool inverted = (extra & 0x02) != 0;

	if (pad_trigger && lara_item->pos.y_pos != lara_item->floor)
		return false;

	int32_t size = (int32_t)(uint16_t)(main_argument + 1);

	int32_t east_west = lara_item->pos.z_pos & 0x3ff;
	int32_t north_south = lara_item->pos.x_pos & 0x3ff;

	int32_t corner_ew, corner_ns;
	switch (condition_number) {
	case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_NORTH_EAST_CORNER_TRIANGLE:
		corner_ew = 1024; corner_ns = 0; break;
	case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_NORTH_WEST_CORNER_TRIANGLE:
		corner_ew = 0; corner_ns = 0; break;
	case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_SOUTH_EAST_CORNER_TRIANGLE:
		corner_ew = 1024; corner_ns = 1024; break;
	default:
		corner_ew = 0; corner_ns = 1024; break;
	}

	bool inside = (abs(east_west - corner_ew) + abs(north_south - corner_ns)) <= size;

	if (T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
		fprintf(stderr, "NG_CORNERTRI: gc=%u cond=%u size=%d ew=%d ns=%d corner=(%d,%d) inside=%d inv=%d -> %d\n",
		        (uint32_t)GlobalCounter, (uint32_t)condition_number, size, east_west, north_south,
		        corner_ew, corner_ns, inside ? 1 : 0, inverted ? 1 : 0, (inside != inverted) ? 1 : 0);
		fflush(stderr);
	}
	return inside != inverted;
}

bool NGGridFragmentConditionTrigger(int32_t param, uint32_t extra, int32_t grid_size) {
	int lara_sector_displacement_y = (lara_item->pos.x_pos & 0x3ff);
	int lara_sector_displacement_x = (lara_item->pos.z_pos & 0x3ff);

	bool inverted = extra & 0x02;
	bool pad_trigger = extra & 0x01;

	if (pad_trigger) {
		if (lara_item->pos.y_pos != lara_item->floor)
			return false;
	}

	if (param >= 0 && param < 16) {
		int32_t index = param;
		return NGGridFragmentCondition(lara_sector_displacement_x, lara_sector_displacement_y, grid_size, index / 4, index % 4, FRAGMENT_TYPE_SQUARE_FRAGMENT, inverted);
	} else if (param >= 32 && param < 36) {
		int32_t index = param - 32;
		return NGGridFragmentCondition(lara_sector_displacement_x, lara_sector_displacement_y, grid_size, 0, index, FRAGMENT_TYPE_HORIZONTAL_STRIP_FRAGMENT, inverted);
	} else if (param >= 48 && param < 52) {
		int32_t index = param - 48;
		return NGGridFragmentCondition(lara_sector_displacement_x, lara_sector_displacement_y, grid_size, index, 0, FRAGMENT_TYPE_VERTICAL_STRIP_FRAGMENT, inverted);
	} else if (param >= 96 && param < 112) {
		int32_t index = param - 96;
		return NGGridFragmentCondition(lara_sector_displacement_x, lara_sector_displacement_y, grid_size, index / 4, index % 4, FRAGMENT_TYPE_TWO_CROSSED_STRIPES, inverted);
	} else if (param >= 128 && param < 144) {
		int32_t index = param - 128;
		return NGGridFragmentCondition(lara_sector_displacement_x, lara_sector_displacement_y, grid_size, index / 4, index % 4, FRAGMENT_TYPE_DIAGONAL_UPPER_RIGHT_LOWER_LEFT_PASSING_LINE, inverted);
	} else if (param >= 144 && param < 160) {
		int32_t index = param - 144;
		return NGGridFragmentCondition(lara_sector_displacement_x, lara_sector_displacement_y, grid_size, index / 4, index % 4, FRAGMENT_TYPE_DIAGONAL_UPPER_LEFT_LOWER_RIGHT_PASSING_LINE, inverted);
	} else if (param >= 192 && param < 208) {
		int32_t index = param - 192;
		return NGGridFragmentCondition(lara_sector_displacement_x, lara_sector_displacement_y, grid_size, index / 4, index % 4, FRAGMENT_TYPE_TWO_CROSS_DIAGONALS_PASSING_LINE, inverted);
	} else {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGGridFragmentTrigger: param %u unsupported!", param);
	}

	return false;
}

// Condition 12's key, an Animation= record's with FAN_KEYS_AS_SCANCODE (log 1209) and the two fly-by keys (log 1213): is the key with this DirectInput code
// down?
//
// TRNG 0x100779aa reads one byte of the exe's key array
// (`[[0x1035c9c2] + 0x7c][<#>]`), in which TRNG's input filter may have zeroed
// a byte this frame (log 887). The array has 256 bytes and the handler does not
// test the code; a higher one is refused here.
//
// A code this port's key table has no SDL scancode for (Num Lock, Scroll Lock,
// F13-F15, the Japanese and the media keys - no installed game tests one) is
// named in the log once and reads as "not down": the answer the original gives
// on a keyboard where nobody presses that key. Until log 932 the condition was
// FALSE for both forms of (E) then, so "this key is released" never held.
//
// T4P_DEBUG_HOLD_SCANCODE="<code>:<from frame>:<to frame>" holds one key down
// for a span of GlobalCounter, for these readers only (headless tests).
bool NGScancodeIsDown(uint16_t key) {
	if (const char *spec = T4P_GETENV("T4P_DEBUG_HOLD_SCANCODE")) {
		int32_t held = -1, from = 0, to = 0;
		if (sscanf(spec, "%d:%d:%d", &held, &from, &to) == 3 && held == (int32_t)key &&
		    (int32_t)GlobalCounter >= from && (int32_t)GlobalCounter <= to) {
			return true;
		}
	}
	if (key > 0xff) {
		NGLog(NG_LOG_TYPE_ERROR, "Key code %u (condition 12, an Animation= record, a fly-by key) is beyond the 256 keys", (uint32_t)key);
		return false;
	}
	if (NGKeyBlankedByTRNG(key)) {
		return false;
	}
	const int32_t scancode = convert_tomb_keycode_to_sdl_scancode(key);
	if (scancode == SDL_SCANCODE_UNKNOWN) {
		static uint8_t told[32];
		if (!(told[key >> 3] & (1 << (key & 7)))) {
			told[key >> 3] |= (uint8_t)(1 << (key & 7));
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
			      "Key code %u (condition 12, an Animation= record, a fly-by key) has no key here - read as never pressed", (uint32_t)key);
		}
		return false;
	}
	return InputRawKeyDown(key);   // with T4P_DEBUG_INPUT's DIK_ keys
}

// The floor globals a condition may change by asking GetHeight / GetFloor itself
// (condition 92, the LOS of condition 84, the probes of a MultEnvCondition).
// TRNG's condition routine saves four of them before its switch and puts them back
// after it - SalvaGlobaliFloor / RestoreGlobaliFloor in Paolone's source: the exe's
// trigger_index (0x7FE128), height_type and tiltxoff / tiltyoff (OnObject is not
// among them). 1.3.0.7: save 0x10076cbb (called 0x10076f1c, after the dummy test),
// restore 0x10076d13 (called 0x1007a44a, the switch's one exit); 1.2.2.7 (TR Requiem):
// 0x1006c2e0 / 0x1006c327 (calls 0x1006c3a3 / 0x1006f6e7). 1.2.2.6 (Coyote Creek 2,
// switch 0x1005f2ce) has neither: there a condition leaves what it changed (log 1204).
struct NGConditionFloorGlobals {
	int16_t *trigger_index;
	int32_t height_type;
	int32_t tiltxoff;
	int32_t tiltyoff;
};

static NGConditionFloorGlobals NGSaveConditionFloorGlobals() {
	NGConditionFloorGlobals saved;
	saved.trigger_index = trigger_index;
	saved.height_type = height_type;
	saved.tiltxoff = tiltxoff;
	saved.tiltyoff = tiltyoff;
	return saved;
}

static void NGRestoreConditionFloorGlobals(const NGConditionFloorGlobals &saved, uint16_t condition_number) {
	if (T4P_GETENV("T4P_DEBUG_FLOOR_GLOBALS") &&
	    (trigger_index != saved.trigger_index || height_type != saved.height_type ||
	     tiltxoff != saved.tiltxoff || tiltyoff != saved.tiltyoff)) {
		fprintf(stderr, "FLOORGLOBALS: gc=%u condition %u restored trigger_index %s height_type %d->%d tilt %d,%d->%d,%d\n",
		        (uint32_t)GlobalCounter, (uint32_t)condition_number,
		        trigger_index != saved.trigger_index ? "changed" : "same", height_type, saved.height_type,
		        tiltxoff, tiltyoff, saved.tiltxoff, saved.tiltyoff);
		fflush(stderr);
	}
	trigger_index = saved.trigger_index;
	height_type = saved.height_type;
	tiltxoff = saved.tiltxoff;
	tiltyoff = saved.tiltyoff;
}

// Condition 92, "Creature. PAD trigger. the <#>moveable is touching floor" (1.3.0.7
// 0x1007a18b, table 0x1007a46c entry 91; 1.2.2.7 0x1006f4cb; Paolone's source
// Tomb_NextGeneration.cpp, the condition switch's case 92): the floor under the item -
// GetFloor from its own room (a copy, never the item's room field), GetHeight at its
// x / y / z - against its y, signed: y >= floor. A ROLLINGBALL (slot 130), whose origin
// is its centre, counts from 512 lower: y + 512 >= floor. A sector with no floor
// (NO_HEIGHT, -32512) reads as touching, as in TRNG. While it asks, TRNG raises its
// "inside a condition" counter (0x103dee95, ++ / -- in 1.3.0.7, = 1 / = 0 in 1.2.2.7),
// so a condition the height walk meets on a dummy trigger reads false instead of
// running inside this one (the entry's test, 0x1007a73d - NGRunCondition's here) -
// except, by the port's ruling of log 1204, a shape condition (see NGRunCondition).
static int32_t NGMoveableIsTouchingFloor(uint16_t main_argument) {
	ITEM_INFO *item = T4PlusGetItemInfoForID(main_argument);
	if (!item) {
		NGLog(NG_LOG_TYPE_ERROR, "Condition 92: item %u does not exist", (uint32_t)main_argument);
		return 0;
	}
	// TRNG indexes rooms[] with whatever the item holds; the port refuses a room the
	// level does not have instead of reading past the table.
	if (item->room_number < 0 || item->room_number >= number_rooms) {
		NGLog(NG_LOG_TYPE_ERROR, "Condition 92: item %u is in room %d, which the level does not have",
		      (uint32_t)main_argument, (int32_t)item->room_number);
		return 0;
	}

	NGStoreInsideConditionCount(NGGetInsideConditionCount() + 1);

	int16_t room_number = item->room_number;
	FLOOR_INFO *floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	const int32_t height = GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);

	const bool ball = (item->object_number == ROLLINGBALL);
	const int32_t y = ball ? item->pos.y_pos + 512 : item->pos.y_pos;
	const int32_t result = (y >= height) ? 1 : 0;

	NGStoreInsideConditionCount(NGGetInsideConditionCount() - 1);

	if (T4P_GETENV("T4P_DEBUG_PAD_FLOOR")) {
		fprintf(stderr, "PADFLOOR: gc=%u item %u slot %d room %d y=%d%s floor=%d (its own last floor %d) -> %d\n",
		        (uint32_t)GlobalCounter, (uint32_t)main_argument, (int32_t)item->object_number,
		        (int32_t)item->room_number, item->pos.y_pos, ball ? " (+512, rolling ball)" : "", height,
		        (int32_t)item->floor, result);
		fflush(stderr);
	}
	return result;
}

int32_t NGPerformTRNGCondition(uint16_t condition_number, uint16_t main_argument, uint16_t extra, bool *test_restore, bool *test_skip, int *repeat_type, uint16_t flags) {
	if (NGGetIsInsideDummyTrigger()) {
		if (!NGIsValidConditionForDummy(condition_number, main_argument, true)) {
			*test_restore = false;
			*test_skip = false;
			*repeat_type = 0;
			return 0;
		}
	}

	const bool keep_floor_globals = is_mod_trng_version_equal_or_greater_than_target(1, 2, 2, 7);
	const NGConditionFloorGlobals floor_globals = NGSaveConditionFloorGlobals();

	int32_t result = 0;

	switch (condition_number) {
		case INVENTORY_ITEM_IS_MISSING: {
			// The four inventory conditions read TRNG's inventory routine
			// (DLL 0x10076f59..0x10076ff2: operation 0, the result taken as an
			// unsigned 16-bit number). A weapon counts by its PRESENT bit,
			// shotgun shells by six, unlimited ammunition reads 65535 (log 758).
			if (NGInventoryItemOp(main_argument, NG_INV_OP_GET, 0) == 0) {
				result = 1;
			}
			break;
		}
		case INVENTORY_ITEM_IS_PRESENT: {
			if (NGInventoryItemOp(main_argument, NG_INV_OP_GET, 0) != 0) {
				result = 1;
			}
			break;
		}
		case INVENTORY_JUST_SELECTED_ITEM_IS: {
			// The DLL's handler clears both flags (0x10078fd9: `mov b[skip],0` /
			// `mov b[restore],0`); left unset, a floor trigger kept the caller's
			// default skip = true (log 1185).
			*test_restore = false;
			*test_skip = false;
			// "The just selected item from inventory is <#>Item." TRNG's handler
			// (Tomb_NextGeneration.dll 0x10078fd9) reads the tomb4 exe global
			// OggettoInventarioInMano / ItemChosenFromInventory (0x4ac064) - the
			// SLOT of the item the player chose from the inventory to use in-game,
			// or NO_ITEM if none - and compares it to <#> with no (E) and no test
			// flags. GLOBAL_inventoryitemchosen IS that variable, with the same
			// set-on-choose / clear-after-consumption lifecycle (control.cpp
			// clears it each frame once the use is handled, exactly as the DLL's
			// own per-frame pass does), so this reads across faithfully. It is the
			// condition-trigger sibling of the GT_USED_INVENTORY_ITEM GlobalTrigger.
			if (GLOBAL_inventoryitemchosen != NO_ITEM &&
			    GLOBAL_inventoryitemchosen == (int32_t)main_argument) {
				result = 1;
			}
			break;
		}
		case INVENTORY_ITEM_HAS_AT_LEAST: {
			*test_restore = true;
			if (NGInventoryItemOp(main_argument, NG_INV_OP_GET, 0) >= (int32_t)(extra & 0xFFFF)) {
				result = 1;
			}
			break;
		}
		case INVENTORY_ITEM_HAS_LESS_THAN: {
			*test_restore = true;
			if (NGInventoryItemOp(main_argument, NG_INV_OP_GET, 0) < (int32_t)(extra & 0xFFFF)) {
				result = 1;
			}
			break;
		}
		case LARA_IS_PERFORMING_X_ACTION: {
			*test_restore = true;

			// The state lists are the DLL's (1.3.0.7: handler 0x1007701b, one
			// sub-case per action through the table at 0x1007a5f0), compared
			// one by one for review round 2, entry 13. Two were short here -
			// jumping and dying - and one that looks wrong is TRNG's own:
			// "rolling" tests state 5, the fast hop back.
			bool is_lara_performing = !extra;
			switch (main_argument) {
				case 0: // Climbing
					if ((
					            lara_item->current_anim_state >= AS_CLIMBSTNC &&
					            lara_item->current_anim_state <= AS_CLIMBDOWN) == is_lara_performing) {
						result = 1;
					}
					break;
				case 1: // Swimming underwater
					if ((
					            lara_item->current_anim_state == AS_TREAD ||
					            lara_item->current_anim_state == AS_SWIM ||
					            lara_item->current_anim_state == AS_GLIDE) == is_lara_performing) {
						result = 1;
					}
					break;
				case 2: // Floating on water
					if ((
					            lara_item->current_anim_state == AS_SURFTREAD ||
					            lara_item->current_anim_state == AS_SURFSWIM ||
					            lara_item->current_anim_state == AS_SURFBACK ||
					            lara_item->current_anim_state == AS_SURFLEFT ||
					            lara_item->current_anim_state == AS_SURFRIGHT) == is_lara_performing) {
						result = 1;
					}
					break;
				case 3: // Falling
					if ((lara_item->current_anim_state == AS_FASTFALL ||
					        lara_item->current_anim_state == AS_FALLBACK) == is_lara_performing) {
						result = 1;
					}
					break;
				case 4: // Jumping: states 25..28 and 3 (0x1007715f)
					if ((
					            lara_item->current_anim_state == AS_BACKJUMP ||
					            lara_item->current_anim_state == AS_RIGHTJUMP ||
					            lara_item->current_anim_state == AS_LEFTJUMP ||
					            lara_item->current_anim_state == AS_UPJUMP ||
					            lara_item->current_anim_state == AS_FORWARDJUMP) == is_lara_performing) {
						result = 1;
					}
					break;
				case 5: // Moving on all fours
					if ((
					            lara_item->current_anim_state == AS_ALL4S ||
					            lara_item->current_anim_state == AS_CRAWL ||
					            lara_item->current_anim_state == AS_ALL4TURNL ||
					            lara_item->current_anim_state == AS_ALL4TURNR ||
					            lara_item->current_anim_state == AS_CRAWLBACK ||
					            lara_item->current_anim_state == AS_DUCK ||
					            lara_item->current_anim_state == AS_DUCKROLL ||
					            lara_item->current_anim_state == AS_DUCKROTL ||
					            lara_item->current_anim_state == AS_DUCKROTR) == is_lara_performing) {
						result = 1;
					}
					break;
				case 6: // Sliding
					if ((lara_item->current_anim_state == AS_SLIDE ||
					        lara_item->current_anim_state == AS_SLIDEBACK) == is_lara_performing) {
						result = 1;
					}
					break;
				case 7: // Rolling - the DLL tests state 5 and nothing else (0x10077279)
					if ((lara_item->current_anim_state == AS_FASTBACK) == is_lara_performing) {
						result = 1;
					}
					break;
				case 8: // Running
					if ((lara_item->current_anim_state == AS_RUN) == is_lara_performing) {
						result = 1;
					}
					break;
				case 9: // Walking
					if ((lara_item->current_anim_state == AS_WALK) == is_lara_performing) {
						result = 1;
					}
					break;
				case 10: // Dying: states 8, 70 and 44 (0x100772d7). 44 is the death
					// under water; 70 is the zip line in tomb4's state list -
					// TRNG's choice, kept.
					if ((lara_item->current_anim_state == AS_DEATH ||
					        lara_item->current_anim_state == AS_DEATHSLIDE ||
					        lara_item->current_anim_state == AS_UWDEATH) == is_lara_performing) {
						result = 1;
					}
					break;
				case 11: // Stopping
					if ((lara_item->current_anim_state == AS_STOP) == is_lara_performing) {
						result = 1;
					}
					break;
				case 12: // Monkeying
					if ((
					            lara_item->current_anim_state == AS_HANG2 ||
					            lara_item->current_anim_state == AS_MONKEYSWING ||
					            lara_item->current_anim_state == AS_MONKEYL ||
					            lara_item->current_anim_state == AS_MONKEYR ||
					            lara_item->current_anim_state == AS_MONKEY180 ||
					            lara_item->current_anim_state == AS_HANGTURNL ||
					            lara_item->current_anim_state == AS_HANGTURNR) == is_lara_performing) {
						result = 1;
					}
					break;
				case 13: // Pushing block
					if ((lara_item->current_anim_state == AS_PUSHBLOCK) == is_lara_performing) {
						result = 1;
					}
					break;
				case 14: // Pulling block
					if ((lara_item->current_anim_state == AS_PULLBLOCK) == is_lara_performing) {
						result = 1;
					}
					break;
				case 15: // Pulling or pushing block
					if ((lara_item->current_anim_state == AS_PUSHBLOCK || lara_item->current_anim_state == AS_PULLBLOCK) == is_lara_performing) {
						result = 1;
					}
					break;
				case 16: // Swimming underwater or on water
					if ((
					            lara_item->current_anim_state == AS_TREAD ||
					            lara_item->current_anim_state == AS_SWIM ||
					            lara_item->current_anim_state == AS_SURFTREAD ||
					            lara_item->current_anim_state == AS_SURFSWIM) == is_lara_performing) {
						result = 1;
					}
					break;
				case 17: // Shooting
					if (lara.has_fired == is_lara_performing) {
						result = 1;
					}
					break;
				case 18: // Hanging
					if ((
					            lara_item->current_anim_state == AS_HANG ||
					            lara_item->current_anim_state == AS_HANGLEFT ||
					            lara_item->current_anim_state == AS_HANGRIGHT ||
					            lara_item->current_anim_state == AS_HANGTURNL ||
					            lara_item->current_anim_state == AS_HANGTURNR) == is_lara_performing) {
						result = 1;
					}
					break;
				case 19: { // Dripping
					// The DLL walks SIXTEEN bytes from 0x80DEF4 (0x100774d0): the
					// fifteen drip counters and, in front of them, the byte
					// tomb4 uses for the electric-shock effect - so a shocked
					// Lara counts as dripping too.
					bool is_dripping = lara.electric != 0;
					for (int32_t i = 0; i < WET_COUNT; i++) {
						if (lara.wet[i]) {
							is_dripping = true;
						}
					}
					result = (is_dripping == is_lara_performing);
				}
				break;
				default:
					NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "LARA_IS_PERFORMING_X_ACTION is not currently implemented!");
					break;
			}
			break;
		}
		case FRAGMENTED_TRIGGGER_CHECK_IN_WAY_IF_LARA_IS_IN_FRAGMENT_OF_2X2_SECTOR_GRID: {
			*test_restore = true;
			if (NGGridFragmentConditionTrigger(main_argument, extra, 2)) {
				result = 1;
			}
			break;
		}
		case FRAGMENTED_TRIGGGER_CHECK_IN_WAY_IF_LARA_IS_IN_FRAGMENT_OF_3X3_SECTOR_GRID: {
			*test_restore = true;
			if (NGGridFragmentConditionTrigger(main_argument, extra, 3)) {
				result = 1;
			}
			break;
		}
		case FRAGMENTED_TRIGGGER_CHECK_IN_WAY_IF_LARA_IS_IN_FRAGMENT_OF_4X4_SECTOR_GRID: {
			*test_restore = true;
			if (NGGridFragmentConditionTrigger(main_argument, extra, 4)) {
				result = 1;
			}
			break;
		}
		case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_CIRCLE:
		case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_SECTOR_CENTRE_NORTH_WEST:
		case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_SECTOR_CENTRE_NORTH_EAST:
		case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_SECTOR_CENTRE_SOUTH_EAST:
		case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_SECTOR_CENTRE_SOUTH_WEST:
		case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_SECTOR_CENTRE_MIDDLE_NORTH:
		case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_SECTOR_CENTRE_MIDDLE_SOUTH:
		case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_SECTOR_CENTRE_MIDDLE_EAST:
		case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_SECTOR_CENTRE_MIDDLE_WEST: {
			// "Fragmented trigger. Check in (E) way if Lara is in the <#>circle" (60)
			// and "... in the sector with centre in <corner / side midpoint> and
			// <#>Radius" (61-68): one handler in TRNG (1.3.0.7 0x10079006, its
			// centres by the table at 0x1007a6d7; 1.2.2.6 0x10061138, table
			// 0x10061efb - the same code; Paolone's source agrees). The circle
			// is centred in Lara's sector at
			//
			//   60 (+511, +511)   61 (0, 0)        62 (0, +1023)    63 (+1023, +1023)
			//   64 (+1023, 0)     65 (0, +511)     66 (+1023, +511) 67 (+511, +1024)
			//   68 (+511, 0)
			//
			// as (world x, world z) - TRNG's north-south and west-east (log 497) -
			// so its centres stand one unit short of the sector's middle and far
			// sides (67 alone reaches the east side, 1024). Lara is inside when
			// TRNG's distance test passes (DistanzaDaLaraEntro, 0x10081de2): within
			// <#> on each axis, and her distance ROUNDED to the nearest unit no
			// more than <#>. Until log 1205 the port centred the circles on 512 /
			// 1024 and compared the exact distance - up to a unit and a half off
			// at the rim (Kitten's 60s, Coyote Creek 2's water-tank top). (E): bit
			// 0 PAD (failing it is FALSE whatever bit 1 says), bit 1 INVERSE.
			*test_restore = true;
			int32_t centre_x = lara_item->pos.x_pos & ~0x3ff;
			int32_t centre_z = lara_item->pos.z_pos & ~0x3ff;
			switch (condition_number) {
			case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_CIRCLE:                     centre_x += 511;  centre_z += 511;  break;
			case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_SECTOR_CENTRE_NORTH_WEST:   break;
			case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_SECTOR_CENTRE_NORTH_EAST:   centre_z += 1023; break;
			case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_SECTOR_CENTRE_SOUTH_EAST:   centre_x += 1023; centre_z += 1023; break;
			case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_SECTOR_CENTRE_SOUTH_WEST:   centre_x += 1023; break;
			case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_SECTOR_CENTRE_MIDDLE_NORTH: centre_z += 511;  break;
			case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_SECTOR_CENTRE_MIDDLE_SOUTH: centre_x += 1023; centre_z += 511;  break;
			case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_SECTOR_CENTRE_MIDDLE_EAST:  centre_x += 511;  centre_z += 1024; break;
			default:                                                                        centre_x += 511;  break;
			}
			const bool inverted = extra & 0x02;
			const bool pad_trigger = extra & 0x01;
			if (pad_trigger && lara_item->pos.y_pos != lara_item->floor)
				break;
			PHD_3DPOS centre = lara_item->pos;
			centre.x_pos = centre_x;
			centre.z_pos = centre_z;
			const bool in_circle = NGIsSourcePositionLessThanDistanceToTargetPosition(&lara_item->pos, &centre, main_argument, false);
			if (T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
				fprintf(stderr, "NG_SECTORCIRCLE: gc=%u cond=%u radius=%d centre=(%d,%d) ew=%d ns=%d in=%d inv=%d\n",
				        (uint32_t)GlobalCounter, (uint32_t)condition_number, (int32_t)main_argument,
				        centre_z - (lara_item->pos.z_pos & ~0x3ff), centre_x - (lara_item->pos.x_pos & ~0x3ff),
				        lara_item->pos.z_pos & 0x3ff, lara_item->pos.x_pos & 0x3ff,
				        (int32_t)in_circle, (int32_t)inverted);
			}
			if (in_circle != inverted)
				result = 1;
			break;
		}
		case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_NORTH_EAST_CORNER_TRIANGLE:
		case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_NORTH_WEST_CORNER_TRIANGLE:
		case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_SOUTH_EAST_CORNER_TRIANGLE:
		case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_SOUTH_WEST_CORNER_TRIANGLE: {
			// The DLL's shared handler sets only the [ebp+0x14] flag, which is the
			// same one conditions 6/7/8 and 60 set here.
			*test_restore = true;
			if (NGCornerTriangleCondition(condition_number, main_argument, extra))
				result = 1;
			break;
		}
		case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_SOUTH_SIDE_TRIANGLE:
		case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_NORTH_SIDE_TRIANGLE:
		case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_EAST_SIDE_TRIANGLE:
		case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_WEST_SIDE_TRIANGLE: {
			// The same handler as 69-72, so the same flag (log 934).
			*test_restore = true;
			if (NGSideTriangleCondition(condition_number, main_argument, extra))
				result = 1;
			break;
		}
		case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_RHOMBUS:
		case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_PARAM_TRIANGLE:
		case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_PARAM_QUADRILATERAL:
		case FRAGMENTED_TRIGGER_CHECK_IN_WAY_IF_LARA_IS_IN_PARAM_CIRCLE: {
			// Log 1205 - NGParamShapeCondition. Only the "restore" flag, as 60-76.
			*test_restore = true;
			result = NGParamShapeCondition(condition_number, main_argument, extra);
			break;
		}
		case VERTICAL_TRIGGER_ZONE:
		case VERTICAL_TRIGGER_ZONE_INVERSE:
		case VERTICAL_TRIGGER_ANTI_ZONE: {
			// TRNG's one handler for 9 / 10 / 11 (1.3.0.7 0x100777c3, 1.2.2.6
			// 0x1005fb40 - the same tables). The zone: its bottom <#> * 128 above
			// Lara's `floor`, its height ((E) + 1) * 128 (log 232: 128, not the
			// manual's clicks). Lara: from her y_pos UP by a height her current
			// STATE decides - NGVerticalZoneLaraExtent, log 951; until then the
			// port took her animation's bounding box, which is close standing
			// and far off swimming, where TRNG also moves her bottom down.
			*test_restore = true;
			int32_t lara_top, lara_bottom;
			NGVerticalZoneLaraExtent(&lara_top, &lara_bottom);

			const int32_t zone_bottom = lara_item->floor - (main_argument * 128);
			const int32_t zone_top = zone_bottom - ((extra + 1) * 128);

			if (condition_number == VERTICAL_TRIGGER_ZONE_INVERSE) {
				// 10: not wholly inside (0x77988).
				if (lara_top < zone_top || lara_bottom > zone_bottom)
					result = 1;
			} else {
				// 9: the two ranges touch or overlap, ends included - the DLL's
				// four "a point of one inside the other" tests (0x77913..0x7795f).
				// 11 is exactly its opposite (`xor 1`, 0x77969); the port's own
				// test for 11 was strict and disagreed at the ends.
				const bool overlap = lara_top <= zone_bottom && lara_bottom >= zone_top;
				if (overlap != (condition_number == VERTICAL_TRIGGER_ANTI_ZONE))
					result = 1;
			}
			if (T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
				fprintf(stderr, "NG_VZONE: gc=%u cond %u <#>=%u (E)=%u state %d lara [%d..%d] zone [%d..%d] -> %u\n",
				        (uint32_t)GlobalCounter, (uint32_t)condition_number, (uint32_t)main_argument, (uint32_t)extra,
				        (int32_t)lara_item->current_anim_state, lara_top, lara_bottom, zone_top, zone_bottom, result);
				fflush(stderr);
			}
			break;
		}
		case KEYBOARD_SCANCODE_IS_CURRENTLY: {
			// "The <#> keyboard scancode is currently (E)." TRNG 0x100779aa:
			// result = not_down XOR (E & 1) - an even (E) tests "released", an
			// odd one "pressed".
			//
			// NG_Center's list for (E) (#KEYBOARD_MODE#) has a second half,
			// "multi shot / single shot for positive condition", and scripts
			// carry 2 and 3. NOTHING in the DLL reads that bit (log 932, the DLL
			// of Peak Pyramid and Easter Gardens): not this handler; not the
			// stock condition routine 0x10076ebd around it, which never reads
			// its flags argument and whose repeat-mode output only condition 36
			// writes; not the plugin-aware wrapper 0x1007a71b; and none of the
			// wrapper's four callers (a TriggerGroup entry 0x10075f10, a floor
			// trigger 0x1007ae76, the direct calls 0x10032bda and 0x100ceef3),
			// which hand (E) on whole. So (E) = 3 holds in EVERY frame the key
			// is down, exactly as (E) = 1, and the same goes for condition 13
			// below. What makes a floor condition single shot is the trigger's
			// ONE SHOT button (the old-condition list in NGRunConditionTrigger);
			// what makes a script group single shot is its own flag.
			*test_restore = true;
			const int32_t not_down = NGScancodeIsDown(main_argument) ? 0 : 1;
			result = (not_down ^ (extra & 1)) & 1;
			if (T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
				fprintf(stderr, "NG_KBDKEY: gc=%u key=%u down=%d E=%u result=%d\n",
				        (uint32_t)GlobalCounter, (uint32_t)main_argument, !not_down,
				        (uint32_t)extra, result);
				fflush(stderr);
			}
			break;
		}
		case KEYBOARD_COMMAND_GAME_IS_CURRENTLY: {
			// "The <#> game COMMAND is currently (E)." Unlike condition 12 (a raw
			// keyboard scancode), this tests a game command - so it honours key
			// rebinding and the gamepad. Decoded from Tomb_NextGeneration.dll
			// (handler 0x100779ff): <#> is a 0-based index into a command->input
			// mask table (0x1015d028); the command is active when every bit of its
			// mask is set in the current input word, and the result is
			// not_active XOR (E & 1) - so an even (E) tests INACTIVE, an odd (E)
			// tests ACTIVE. The mask values are the exe's input bits, which this
			// build's IN_* enum matches exactly (global/types.h), so they are used
			// verbatim. Order follows the manual's keyboard-command list
			// (Up/Down/Left/Right/Duck/Dash/Walk/Jump/Action/Draw/Flare/Look/Roll/
			// Inventory/StepLeft/StepRight/Pause/Select/Deselect).
			*test_restore = true;
			static const uint32_t command_input_mask[] = {
				IN_FORWARD, IN_BACK, IN_LEFT, IN_RIGHT, IN_DUCK, IN_SPRINT, IN_WALK,
				IN_JUMP, IN_ACTION | IN_SELECT, IN_DRAW, IN_FLARE, IN_LOOK, IN_ROLL,
				IN_OPTION, IN_LSTEP | IN_WALK, IN_RSTEP | IN_WALK, IN_PAUSE,
				IN_SELECT, IN_DESELECT | IN_OPTION,
			};
			const int32_t command_count =
				(int32_t)(sizeof(command_input_mask) / sizeof(command_input_mask[0]));
			if (main_argument < command_count) {
				uint32_t mask = command_input_mask[main_argument];
				int32_t not_active = ((uint32_t)input & mask) == mask ? 0 : 1;
				result = (not_active ^ (extra & 1)) & 1;
				if (T4P_GETENV("T4P_DEBUG_NG_TRACE")) {
					fprintf(stderr, "NG_KBDCMD: cmd=%u mask=%#x input=%#x active=%d E=%u result=%d\n",
					        (uint32_t)main_argument, mask, (uint32_t)input, !not_active,
					        (uint32_t)extra, result);
					fflush(stderr);
				}
			} else {
				NGLog(NG_LOG_TYPE_ERROR,
				      "KEYBOARD_COMMAND_GAME_IS_CURRENTLY: command %u out of range (0..%d)",
				      (uint32_t)main_argument, command_count - 1);
			}
			break;
		}
		case CREATURE_IS_CURRENTLY: {
			*test_restore = true;
			*test_skip = true;
			// Floordata cannot name a bad item (10 bits), a TriggerGroup entry
			// in the $8000 form can: it passes its object word raw (log 716).
			if (!T4PlusGetItemInfoForID(main_argument)) {
				NGLog(NG_LOG_TYPE_ERROR, "Condition 14: item %u does not exist", main_argument);
				break;
			}
			switch (extra) {
				// Enemy is dead. TRNG 0x10077ac4 tests the WHOLE status dword
				// == 4 (ITEM_DEACTIVATED, every other bit clear). Our bitfields
				// match the exe's bookkeeping (log 686), including its quirk: a
				// cleared body restored from a savegame keeps `collidable`
				// (exe 0x45A8A5), so after a reload it reads "not dead" - in
				// the original too. Strict since log 688; no shipped use
				// depends on the lenient answer (TRBiohazard's The Invasion
				// also summons its boss from a floor trigger in room 59).
				case 0x00: {
					const uint32_t dw = NGItemStatusDword(T4PlusGetItemInfoForID(main_argument));
					result = (dw == 4);
					NGTraceCreatureStatusDword(main_argument, extra, result);
					break;
				}
				// Enemy has not yet been activated. TRNG 0x10077ae2: status
				// bit 0x04 set and the dword not exactly 4 - so an INVISIBLE
				// item, and also a reloaded cleared body (see above).
				case 0x01: {
					const uint32_t dw = NGItemStatusDword(T4PlusGetItemInfoForID(main_argument));
					result = ((dw & 4) && dw != 4);
					NGTraceCreatureStatusDword(main_argument, extra, result);
					break;
				}
				// Enemy is living
				case 0x02: {
					result = NGIsCreatureActive(main_argument);
					break;
				}
				// Enemy is active
				case 0x03: {
					result = (NGIsCreatureActive(main_argument) && NGIsTriggerActive(T4PlusGetItemInfoForID(main_argument)));
					break;
				}
				// Enemy is not active
				case 0x04: {
					result = (!NGIsCreatureActive(main_argument) || !NGIsTriggerActive(T4PlusGetItemInfoForID(main_argument)));
					break;
				}
				default: {
					NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "CREATURE_IS_CURRENTLY %u is not currently implemented!", extra);
					break;
				}
			}
			break;
		}
		case MULTIPLE_CONDITION_OF_X_TRIGGERGROUP_SCRIPT_COMMAND: {
			result = NGTriggerGroupFunction(main_argument, TRIGGER_GROUP_EXECUTION_MULTIPLE);
			break;
		}
		case MULTIPLE_CONDITION_OF_X_MULTIENVCONDITION_SCRIPT_COMMAND: {
			*test_restore = true;
			result = TestMultiEnvCondition(main_argument, extra, -1);
			break;
		}
		case LARA_HAS_FOUND_AT_LEAST_X_SECRETS: {
			result = (savegame.Game.Secrets >= main_argument);
			break;
		}
		case LARA_HAS_FOUND_EXACTLY_X_SECRETS: {
			result = (savegame.Game.Secrets == main_argument);
			break;
		}
		case KEYPAD_LAST_NUMBER_TYPED_IN_KEYPAD_IS_X_VALUE: {
			// The value every keypad close publishes: the typed number on
			// confirm (right or wrong code both count - the manual's own
			// example opens different doors off the "wrong" values), -1
			// after a cancel. TRNG keeps it at [0x101d9802]+0x1e0.
			result = (ng_last_keypad_value == main_argument);
			break;
		}
		case TIMER_TIMER_SCREEN_VALUE_IS_Y_THAN_X_SECONDS: {
			// Condition 20 (log 1198), TRNG 1.3.0.7 0x10077e20 (condition table
			// 0x1007a46c, index n - 1; Paolone's source agrees): the classic screen
			// timer (savegame.Level.Timer, pTimerScreen 0x7F7746) read SIGNED and
			// divided by 30 with idiv - whole seconds, truncated - then (E) 0: seconds
			// > <#>, 1: seconds < <#>, 2: equal; any other (E) is false. *restore = 1.
			// <#> and (E) are 16-bit there, as here. The timer runs only while it is
			// non-zero (control.cpp), so 0 = not started (flipeffect 86 starts it).
			//
			// TRNG 1.2.2.6 and older (Coyote Creek 2's DLL, 0x10060084) compare the
			// other way round - "higher" true while the timer is BELOW <#>, "lower"
			// while above; the manual's 1.2.2.7 notes call that a bug fixed there.
			// Each game gets its own TRNG's meaning (the port's ruling, log 1198):
			// an author on 1.2.2.6 tested the level with the reversed one.
			*test_restore = true;
			const int32_t seconds = (int32_t)savegame.Level.Timer / 30;
			const int32_t limit = (int32_t)main_argument;
			uint16_t mode = extra;
			if (!is_mod_trng_version_equal_or_greater_than_target(1, 2, 2, 7) && mode < 2) {
				mode ^= 1;
			}
			switch (mode) {
				case 0: result = (seconds > limit); break;
				case 1: result = (seconds < limit); break;
				case 2: result = (seconds == limit); break;
				default: result = false; break;
			}
			if (T4P_GETENV("T4P_DEBUG_SCREEN_TIMER_TRACE")) {
				fprintf(stderr, "COND20: gc=%u timer=%d seconds=%d (E)=%u%s <#>=%d -> %d\n",
				        (uint32_t)GlobalCounter, (int32_t)savegame.Level.Timer, seconds, (uint32_t)extra,
				        mode != extra ? " (reversed, TRNG < 1.2.2.7)" : "", limit, (int32_t)result);
			}
			break;
		}
		case CREATURE_CURRENT_ANIMATION_0_31_IS:
		case CREATURE_CURRENT_ANIMATION_32_63_IS:
		case CREATURE_CURRENT_ANIMATION_64_95_IS: {
			*test_restore = true;
			*test_skip = true;
			ITEM_INFO* anim_item = T4PlusGetItemInfoForID(main_argument);
			if (!anim_item) {
				NGLog(NG_LOG_TYPE_ERROR, "Condition %d: no item %d", condition_number, main_argument);
				result = false;
				break;
			}
			// The three variants exist because `extra` only carries an
			// animation number within a 32-wide window; the upper ranges must
			// be offset or they test the wrong animation entirely.
			int32_t range_base = (condition_number == CREATURE_CURRENT_ANIMATION_32_63_IS) ? 32
			                     : (condition_number == CREATURE_CURRENT_ANIMATION_64_95_IS) ? 64
			                     : 0;
			int32_t relative_anim = anim_item->anim_number - objects[anim_item->object_number].anim_index;
			result = (relative_anim == range_base + extra);

			if (T4P_GETENV("T4P_DEBUG_ANIM_COND")) {
				static int32_t dbg_last = -1;
				if (result || dbg_last != relative_anim) {
					dbg_last = relative_anim;
					fprintf(stderr, "ANIMCOND: cond=%d arg=%d item_obj=%d anim=%d rel_anim=%d want=%d -> %d\n",
					        condition_number, main_argument, anim_item->object_number,
					        anim_item->anim_number, relative_anim, range_base + extra, (int32_t)result);
					fflush(stderr);
				}
			}
			break;
		}
		case CREATURE_IS_CURRENTLY_OF_STATE: {
			*test_restore = true;
			*test_skip = true;
			{
				const ITEM_INFO *state_item = T4PlusGetItemInfoForID(main_argument);
				result = state_item && (state_item->current_anim_state == extra);
			}
			break;
		}
		// Lara status is enabled/disabled
		case LARA_STATUS_IS_ENABLED_OR_DISABLED: {
			*test_restore = true;
			switch (main_argument) {
				// Invulnerable: the bit of 0x80DF04 that TRNG's protection sets - and a fire (1.3.0.7, the table 0x1007a6bf; log 1236)
				case 0:
					if ((NGIsLaraInvulnerable() || lara.burn) == (bool)extra)
						result = 1;
					break;
				// Infinite Air
				case 1:
					if (NGLaraHasInfiniteAir() == (bool)extra)
						result = 1;
					break;
				// Poisoned: 0x80DEF2, the counter the poison grows to (0x1007803c). Until log 1236 the port
				// asked the item's bit 0x100, which only a creature hit by poison has: never true.
				case 2:
					if ((lara.dpoisoned != 0) == (bool)extra)
						result = 1;
					break;
				// Transparent: flipeffects 92 / 411 (0x1007805a, log 1236)
				case 3:
					if (NGLaraIsTransparent() == (bool)extra)
						result = 1;
					break;
				// Lara touching floor
				case 4:
					if ((lara_item->pos.y_pos == lara_item->floor) == (bool)extra)
						result = 1;
					break;
				// Demo / cutscene mode: a demo plays, or the level has CutScene= (0x10078095, log 1236)
				case 5:
					if ((NGDemoIsPlaying() || NGLevelHasCutsceneFlag(gfCurrentLevel)) == (bool)extra)
						result = 1;
					break;
				default:
					NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGCondition: Unimplemented NGCondition Lara Status %u!", main_argument);
					break;
			}
			break;
		}
		case LARA_IS_TOUCHING_MOVEABLE_ID: {
			*test_skip = true;
			ITEM_INFO *item = NGIsLaraCollidingWithItem(T4PlusGetItemInfoForID(main_argument), NG_COLLISION_TYPE_PUSH);
			if (item) {
				NGStoreItemIndexConditional(T4PlusGetIDForItemInfo(item));
				result = 1;
			}
			break;
		}
		case LARA_IS_TOUCHING_MOVEABLE_SLOT: {
			ITEM_INFO *item = NGIsLaraCollidingWithMoveableSlot(main_argument, NG_COLLISION_TYPE_PUSH);
			if (item) {
				NGStoreItemIndexConditional(T4PlusGetIDForItemInfo(item));
				result = 1;
			}
			break;
		}
		case LARA_IS_TOUCHING_CREATURE_TYPE: {
			switch (main_argument) {
				// Mortal creatures
				case 0x00: {
					ITEM_INFO *item = NGIsLaraCollidingWithCreature(NG_CREATURE_TYPE_MORTAL, NG_COLLISION_TYPE_PUSH);
					if (item) {
						NGStoreItemIndexConditional(T4PlusGetIDForItemInfo(item));
						result = 1;
					}
					break;
				}
				// Immortal creatures
				case 0x01: {
					ITEM_INFO *item = NGIsLaraCollidingWithCreature(NG_CREATURE_TYPE_IMMORTAL, NG_COLLISION_TYPE_PUSH);
					if (item) {
						NGStoreItemIndexConditional(T4PlusGetIDForItemInfo(item));
						result = 1;
					}
					break;
				}
				// Friends
				case 0x02: {
					ITEM_INFO *item = NGIsLaraCollidingWithCreature(NG_CREATURE_TYPE_FRIEND, NG_COLLISION_TYPE_PUSH);
					if (item) {
						NGStoreItemIndexConditional(T4PlusGetIDForItemInfo(item));
						result = 1;
					}
					break;
				}
				default: {
					NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGCondition: LARA_IS_TOUCHING_CREATURE_TYPE %u unimplemented!", main_argument);
					break;
				}
			}
			break;
		}
		case LARA_IS_VITALITY_IS_X_THAN: {
			*test_restore = true;
			switch (extra) {
				// Equal than
				case 0: {
					result = (lara_item->hit_points == main_argument);
					break;
				}
				// Higher than
				case 1: {
					result = (lara_item->hit_points > main_argument);
					break;
				}
				// Less than
				case 2: {
					result = (lara_item->hit_points < main_argument);
					break;
				}
				default: {
					NGLog(NG_LOG_TYPE_ERROR, "NGCondition: LARA_IS_VITALITY_IS_X_THAN unknown main_argument!");
					break;
				}
			}
			break;
		}
		case LARA_IS_PERFORMING_ANIMATION: {
			int32_t lara_relative_anim = lara_item->anim_number - objects[T4PlusGetLaraSlotID()].anim_index;
			if (lara_relative_anim == main_argument) {
				result = 1;
			}
			// This condition is polled every frame by rolling balls parked in a
			// sealed room, so it is worth being able to see what it compares.
			if (T4P_GETENV("T4P_DEBUG_MOVE_ACTIONS")) {
				static int32_t last_logged = -1;
				if (result || lara_relative_anim != last_logged) {
					last_logged = lara_relative_anim;
					fprintf(stderr, "CONDANIM: gc=%u lara anim=%d (raw %d - base %d) wants=%d extra=%d -> %d\n",
					        (uint32_t)GlobalCounter, lara_relative_anim, (int32_t)lara_item->anim_number,
					        (int32_t)objects[T4PlusGetLaraSlotID()].anim_index, (int32_t)main_argument,
					        (int32_t)extra, result);
					fflush(stderr);
				}
			}
			break;
		}
		case LARA_IS_STATE: {
			if (lara_item->current_anim_state == main_argument) {
				result = 1;
			}
			break;
		}
		case ANIMTEXTURE_THE_X_ANIMRANGE_TEXTURE_IS_ENABLED_OR_DISABLED: {
			*test_restore = true;
			// (E): 0 = Disabled, 1 = Enabled.
			result = NGAnimatedTextureRangeState(main_argument) == (extra != 0 ? 1 : 0);
			break;
		}
		case LARA_IS_TOUCHING_STATIC_SLOT: {
			// <#> is a WAD static SLOT (manual: #STATIC_SLOTS#), not an NGLE
			// static-list id - that is condition 34's argument. MatM's Yeshe
			// movement sequence gates on "touching a slot-20 stone guard head".
			int id = NGIsLaraCollidingWithStaticSlot(main_argument);
			if (id >= 0) {
				result = 1;
			}
			break;
		}
		case LARA_IS_TOUCHING_STATIC_ID: {
			int id = NGIsLaraCollidingWithStaticID(main_argument);
			if (id >= 0) {
				result = 1;
			}
			break;
		}
		case LARA_IS_HOLDING_OR_DRIVING_ITEMS: {
			result = NGIsLaraHolding(main_argument);
			break;
		}
		case CREATURE_THE_X_CREATURE_HAS_THE_TRANSPARENCY_LEVEL: {
			*test_restore = true;
			*test_skip = true;
			// Counterpart of action 53 (SET_ENEMY_TRANSPARENCY_LEVEL), which
			// stores the raw level (a 0-127 opacity scale) in the item's fade
			// override. Levels also use the pair as writable per-item state
			// (Movement At The Monastery gates its meditation mats' repeat
			// behavior on it), so a wrong answer here silently kills whole
			// trigger chains.
			//
			// The two halves of the pair use DIFFERENT (E) scales, so this is
			// an equality test against four times the condition's (E).
			//
			// The manual gives action 53's (E) as "#REPEAT#Transparency
			// Level=#0#126" - a raw 0..126 opacity - but condition 37's as
			// "#TRANSPARENCY32#", a 32-entry list. 32 steps across 0..126 is
			// a step of 4, so condition (E) n means raw level n*4.
			//
			// Movement At The Monastery confirms it twice over. Its trigger
			// group 220 is a four-state machine on one item: the branches test
			// (E) 0/1/2/3 and their own actions write raw 0/4/8/12, and its
			// bell-finale reward tests (E) 4 against a raw 16 written
			// elsewhere. Every pair is exactly four to one.
			//
			// An earlier pass read this as ">= (E)" off the bell-finale data
			// point alone. That satisfied the finale by accident and made
			// every gate whose (E) is 0 permanently true, so group 220 ran all
			// four of its mutually exclusive branches every frame - which,
			// among other things, re-ran "make static visible" on a vase the
			// player had just shot, restoring it one frame after it shattered.
			result = (NGGetFadeOverride(main_argument) == (int16_t)extra * 4);

			// TEMP DEBUG (bell-finale repro): this per-item field doubles as
			// script-writable progress state, and a whole reward chain hangs
			// off one such check, so report every change of the value seen.
			if (T4P_GETENV("T4P_DEBUG_TRANSPARENCY")) {
				static int32_t dbg_last_item = -1;
				static int16_t dbg_last_value = -1;
				int16_t now = NGGetFadeOverride(main_argument);
				if (dbg_last_item != main_argument || dbg_last_value != now) {
					dbg_last_item = main_argument;
					dbg_last_value = now;
					fprintf(stderr, "TRANSPARENCY: gc=%u item=%d level=%d (condition wants %d) -> %d\n",
					        (uint32_t)GlobalCounter, main_argument, now, (int32_t)extra, (int32_t)result);
					fflush(stderr);
				}
			}
			break;
		}
		case VARIABLES_THE_X_NUMERIC_VERIABLE_IS_EQUAL_OR_GREATER_TO_BIG_NUMBER_VALUE: {
			*test_restore = true;
			*test_skip = false;
			if (NGNumericGetVariable(main_argument) >= current_big_numbers[extra].big_number)
				result = 1;
			if (T4P_GETENV("T4P_DEBUG_NG_VARIABLES")) {
				fprintf(stderr, "NGCONDITION VARIABLE>=BIGNUM: variable=%u value=%d threshold=%d result=%d\n",
				        main_argument, NGNumericGetVariable(main_argument), current_big_numbers[extra].big_number, result);
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_THE_X_NUMERIC_VERIABLE_IS_LESS_THAN_BIG_NUMBER_VALUE: {
			*test_restore = true;
			*test_skip = false;
			if (NGNumericGetVariable(main_argument) < current_big_numbers[extra].big_number)
				result = 1;
			if (T4P_GETENV("T4P_DEBUG_NG_VARIABLES")) {
				fprintf(stderr, "NGCONDITION VARIABLE<BIGNUM: variable=%u value=%d threshold=%d result=%d\n",
				        main_argument, NGNumericGetVariable(main_argument), current_big_numbers[extra].big_number, result);
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_THE_X_NUMERIC_VERIABLE_IS_EQUAL_TO_BIG_NUMBER_VALUE: {
			*test_restore = true;
			*test_skip = false;
			if (NGNumericGetVariable(main_argument) == current_big_numbers[extra].big_number)
				result = 1;
			if (T4P_GETENV("T4P_DEBUG_NG_VARIABLES")) {
				fprintf(stderr, "NGCONDITION VARIABLE==BIGNUM: variable=%u value=%d threshold=%d result=%d\n",
				        main_argument, NGNumericGetVariable(main_argument), current_big_numbers[extra].big_number, result);
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_THE_X_NUMERIC_VARIABLE_IS_EQUAL_OR_GREATER_TO: {
			*test_restore = true;
			*test_skip = false;
			if (NGNumericGetVariable(main_argument) >= extra)
				result = 1;
			// TEMP DEBUG (Movement At The Monastery pole-jump gate repro).
			if (T4P_GETENV("T4P_DEBUG_NG_VARIABLES")) {
				fprintf(stderr, "NGCONDITION VARIABLE>=: variable=%u value=%d threshold=%u result=%d\n",
				        main_argument, NGNumericGetVariable(main_argument), extra, result);
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_THE_X_NUMERIC_VARIABLE_IS_LESS_THAN: {
			*test_restore = true;
			*test_skip = false;
			if (NGNumericGetVariable(main_argument) < extra)
				result = 1;
			if (T4P_GETENV("T4P_DEBUG_NG_VARIABLES")) {
				fprintf(stderr, "NGCONDITION VARIABLE<: variable=%u value=%d threshold=%u result=%d\n",
				        main_argument, NGNumericGetVariable(main_argument), extra, result);
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_THE_X_NUMERIC_VARIABLE_IS_EQUAL_TO: {
			*test_restore = true;
			*test_skip = false;
			if (NGNumericGetVariable(main_argument) == extra)
				result = 1;
			if (T4P_GETENV("T4P_DEBUG_NG_VARIABLES")) {
				fprintf(stderr, "NGCONDITION VARIABLE==: variable=%u value=%d threshold=%u result=%d\n",
				        main_argument, NGNumericGetVariable(main_argument), extra, result);
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_THE_X_NUMERIC_VARIABLE_HAS_THE_BIT_SET: {
			*test_restore = true;
			*test_skip = false;
			if (NGNumericGetVariable(main_argument) & (1u << (extra & 31))) // x86 `shl reg,cl`: count modulo 32
				result = 1;
			if (T4P_GETENV("T4P_DEBUG_NG_VARIABLES")) {
				fprintf(stderr, "NGCONDITION VARIABLE_BIT_SET: variable=%u value=%d bit=%u result=%d\n",
				        main_argument, NGNumericGetVariable(main_argument), extra, result);
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_THE_X_NUMERIC_VARIABLE_HAS_THE_BIT_CLEAR: {
			*test_restore = true;
			*test_skip = false;
			if (!(NGNumericGetVariable(main_argument) & (1u << (extra & 31))))
				result = 1;
			if (T4P_GETENV("T4P_DEBUG_NG_VARIABLES")) {
				fprintf(stderr, "NGCONDITION VARIABLE_BIT_CLEAR: variable=%u value=%d bit=%u result=%d\n",
				        main_argument, NGNumericGetVariable(main_argument), extra, result);
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_THE_CURRENT_VALUE_VARIABLE_IS_GREATER_OR_EQUAL_THAN_X_VALUE: {
			// Conditions 46-51 clear BOTH flags in Tomb_NextGeneration.dll 1.3.0.7
			// (0x10078bd8..0x10078d2e: `mov b[restore],0`) and in the 1.3.1.0 source;
			// this said `restore = true` until log 1185. It matters on a FLOOR trigger
			// only (restore = the trigger's own code bits replaced by all five), and no
			// installed level has one of these on the floor.
			*test_restore = false;
			*test_skip = false;
			if (ng_current_value >= main_argument)
				result = 1;
			if (T4P_GETENV("T4P_DEBUG_NG_VARIABLES")) {
				fprintf(stderr, "NGCONDITION CURRENTVALUE>=: current_value=%d threshold=%u result=%d\n",
				        ng_current_value, main_argument, result);
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_THE_CURRENT_VALUE_VARIABLE_IS_LESS_THAN_X_VALUE: {
			// Both flags cleared, as for 46 above (log 1185).
			*test_restore = false;
			*test_skip = false;
			if (ng_current_value < main_argument)
				result = 1;
			if (T4P_GETENV("T4P_DEBUG_NG_VARIABLES")) {
				fprintf(stderr, "NGCONDITION CURRENTVALUE<: current_value=%d threshold=%u result=%d\n",
				        ng_current_value, main_argument, result);
				fflush(stderr);
			}
			break;
		}
		case VARIABLES_THE_CURRENT_VALUE_VARIABLE_IS_EQUAL_THAN_X_VALUE: {
			// Both flags cleared, as for 46 above (log 1185).
			*test_restore = false;
			*test_skip = false;
			if (ng_current_value == main_argument)
				result = 1;
			if (T4P_GETENV("T4P_DEBUG_NG_VARIABLES")) {
				fprintf(stderr, "NGCONDITION CURRENTVALUE==: current_value=%d threshold=%u result=%d\n",
				        ng_current_value, main_argument, result);
				fflush(stderr);
			}
			break;
		}
		// Conditions 49-53: the Code Memory zone (see NGGetCodeMemory) against
		// Current Value, or one of its bits. Decoded from the 1.3.0.7 DLL's
		// condition table (0x1007a46c, anchored on 48 = "CurrentValue == <#>"
		// at 0x10078c55): 49-51 (0x10078c94..) read field <#> through the zone
		// reader with 0x200 OR-ed in and compare it with variable 0x800; 52/53
		// (0x10078d7a..) test `field & (1 << E)`. No installed level uses them;
		// they exist because the zone does and cost five cases.
		case VARIABLES_THE_X_CODE_MEMORY_IS_EQUAL_THAN_CURRENT_VALUE: {
			// Both flags cleared, as for 46 above (log 1185).
			*test_restore = false;
			*test_skip = false;
			result = NGGetCodeMemory(main_argument) == ng_current_value;
			break;
		}
		case VARIABLES_THE_X_CODE_MEMORY_IS_GREATER_OR_EQUAL_THAN_CURRENT_VALUE: {
			// Both flags cleared, as for 46 above (log 1185).
			*test_restore = false;
			*test_skip = false;
			result = NGGetCodeMemory(main_argument) >= ng_current_value;
			break;
		}
		case VARIABLES_THE_X_CODE_MEMORY_IS_LESS_THAN_CURRENT_VALUE: {
			// Both flags cleared, as for 46 above (log 1185).
			*test_restore = false;
			*test_skip = false;
			result = NGGetCodeMemory(main_argument) < ng_current_value;
			break;
		}
		case VARIABLES_THE_X_CODE_MEMORY_HAS_THE_BIT_SET: {
			*test_restore = true;
			*test_skip = false;
			result = (NGGetCodeMemory(main_argument) & (int32_t)(1u << (extra & 31))) != 0;
			break;
		}
		case VARIABLES_THE_X_CODE_MEMORY_HAS_THE_BIT_CLEAR: {
			*test_restore = true;
			*test_skip = false;
			result = (NGGetCodeMemory(main_argument) & (int32_t)(1u << (extra & 31))) == 0;
			break;
		}
		case LARA_IS_LESS_OR_EVEN_CLICKS_DISTANT_TO_MOVEABLE: {
			*test_restore = true;
			*test_skip = true;
			{
				ITEM_INFO *target = T4PlusGetItemInfoForID(main_argument);
				result = target && NGIsSourcePositionLessThanDistanceToTargetPosition(&lara_item->pos, &target->pos, extra * CLICK_SIZE, false);
			}
			break;
		}
		case LARA_IS_LESS_OR_EVEN_UNITS_DISTANT_TO_MOVEABLE: {
			*test_restore = true;
			*test_skip = true;
			{
				// The (E) of conditions 54/55 is NOT a raw distance: the manual's
				// own value list says "Units in Parameters=PARAM_BIG_NUMBERS at
				// index", so it indexes that script list (verified against the
				// DLL, 0x10078e85: `mov dx, word ptr [ecx*2 + 0x101d8677]`).
				int32_t threshold = extra;
				if (extra < MAX_NG_BIG_NUMBERS) {
					threshold = current_big_numbers[extra].big_number;
				}
				ITEM_INFO *target = T4PlusGetItemInfoForID(main_argument);
				if (!target) {
					result = false;
					break;
				}
				result = NGIsSourcePositionLessThanDistanceToTargetPosition(&lara_item->pos, &target->pos, threshold, false);
				if (T4P_GETENV("T4P_DEBUG_COND_DISTANCE")) {
					int32_t dx = target->pos.x_pos - lara_item->pos.x_pos;
					int32_t dy = target->pos.y_pos - lara_item->pos.y_pos;
					int32_t dz = target->pos.z_pos - lara_item->pos.z_pos;
					fprintf(stderr, "COND_DISTANCE: gc=%u cond=55 item=%d extra=%d threshold=%d d=(%d,%d,%d) dist=%d result=%d\n",
					        (uint32_t)GlobalCounter, (int32_t)main_argument, (int32_t)extra, threshold,
					        dx, dy, dz, (int32_t)phd_sqrt(dx * dx + dy * dy + dz * dz), (int32_t)result);
					fflush(stderr);
				}
			}
			break;
		}
		case RANDOM_CONDITION_IS_TRUE_WITH_X_CHANCES_ON_64_IN_WAY: {
			// Condition 36: true with <#> chances in 64. (E) 0 = tested once as Lara
			// enters the sector (repeat type 3); (E) 1 = tested every frame while
			// she is on it (repeat type 1), and then the roll is 1..2048, not 1..64,
			// so the chance per FRAME is <#>/2048. Restore set, skip left to the
			// caller; another (E) tests nothing and is false. Read from
			// Tomb_NextGeneration.dll 1.3.0.7 (handler 0x100787a7, the roll through
			// GetRandomControl 0x48eb50: `and eax,0x3f` / `and eax,0x7ff`, +1, <=)
			// and Paolone's 1.3.1.0 source, which agree; no installed game uses it
			// (log 1185).
			*test_restore = true;
			if (extra == 0) {
				*repeat_type = 3;
				if ((int32_t)(GetRandomControl() & 0x3f) + 1 <= (int32_t)main_argument)
					result = 1;
			} else if (extra == 1) {
				*repeat_type = 1;
				if ((int32_t)(GetRandomControl() & 0x7ff) + 1 <= (int32_t)main_argument)
					result = 1;
			}
			break;
		}
		// Conditions 56-58: CurrentValue against numeric variable <#>, both flags
		// cleared. Read from Tomb_NextGeneration.dll 1.3.0.7 (handlers 0x10078eef,
		// 0x10078f3d, 0x10078f8b: variable 0x800 against ConvertiCodVar(<#>), `jl` /
		// `jne` / `jge` past the true) and Paolone's 1.3.1.0 source, which agree; no
		// installed game uses one (log 1185).
		case VARIABLES_CURRENT_VALUE_IS_GREATER_OR_EQUAL_THAN_X_VARIABLE: {
			*test_restore = false;
			*test_skip = false;
			if (NGNumericGetVariable(0xff) >= NGNumericGetVariable(main_argument))
				result = 1;
			break;
		}
		case VARIABLES_CURRENT_VALUE_IS_EQUAL_TO_X_VARIABLE: {
			*test_restore = false;
			*test_skip = false;
			if (NGNumericGetVariable(0xff) == NGNumericGetVariable(main_argument))
				result = 1;
			break;
		}
		case VARIABLES_CURRENT_VALUE_IS_LESS_THAN_X_VARIABLE: {
			*test_restore = false;
			*test_skip = false;
			if (NGNumericGetVariable(0xff) < NGNumericGetVariable(main_argument))
				result = 1;
			break;
		}
		// Conditions 93-97: TRNG's text variables (log 1186). Read from
		// Tomb_NextGeneration.dll 1.3.0.7 (handlers 0x1007a297 for 93/94,
		// 0x1007a34d for 95/96, 0x1007a3ee for 97) and Paolone's 1.3.1.0 source,
		// which agree: restore set, skip cleared. For 93-96 (E) is an INDEX 0-5
		// into {Big Text, Last Input Text, Text1-4} (0x10076d6a, table
		// 0x1015cfcc; another index logs an error and the condition is false);
		// <#> is an Extra NG string (93/94) or a text variable code (95/96/97).
		// 93/95 compare with strcmp, 94/96 with _stricmp (A-Z only, as MSVC's
		// C locale). No installed game uses one.
		case VARIABLES_THE_E_TEXT_VARIABLE_IS_EQUAL_TO_X_NG_STRING_CASE_SENSITIVE:
		case VARIABLES_THE_E_TEXT_VARIABLE_IS_EQUAL_TO_X_NG_STRING_NOT_CASE_SENSITIVE:
		case VARIABLES_THE_E_TEXT_VARIABLE_IS_EQUAL_TO_X_TEXT_VARIABLE_CASE_SENSITIVE:
		case VARIABLES_THE_E_TEXT_VARIABLE_IS_EQUAL_TO_X_TEXT_VARIABLE_NOT_CASE_SENSITIVE: {
			*test_skip = false;
			*test_restore = true;
			static const uint16_t index_to_code[6] = { 0x1000, 0x400, 0x20, 0x21, 0x22, 0x23 };
			if (extra > 5) {
				NGLog(NG_LOG_TYPE_ERROR, "Condition %u: text variable index %u is not one of TRNG's six (0-5); false",
				      (uint32_t)condition_number, (uint32_t)extra);
				break;
			}
			const char *text = (const char *)NGTextVariable(index_to_code[extra], NULL);
			const bool against_string = condition_number == VARIABLES_THE_E_TEXT_VARIABLE_IS_EQUAL_TO_X_NG_STRING_CASE_SENSITIVE ||
			                            condition_number == VARIABLES_THE_E_TEXT_VARIABLE_IS_EQUAL_TO_X_NG_STRING_NOT_CASE_SENSITIVE;
			const char *other = against_string ? NGGetString((int16_t)(main_argument | 0x8000))
			                                   : (const char *)NGTextVariable(main_argument, NULL);
			if (!text || !other)
				break;
			const bool case_sensitive = condition_number == VARIABLES_THE_E_TEXT_VARIABLE_IS_EQUAL_TO_X_NG_STRING_CASE_SENSITIVE ||
			                            condition_number == VARIABLES_THE_E_TEXT_VARIABLE_IS_EQUAL_TO_X_TEXT_VARIABLE_CASE_SENSITIVE;
			bool equal;
			if (case_sensitive) {
				equal = strcmp(text, other) == 0;
			} else {
				const unsigned char *a = (const unsigned char *)text, *b = (const unsigned char *)other;
				while (*a && (*a >= 'A' && *a <= 'Z' ? *a + 32 : *a) == (*b >= 'A' && *b <= 'Z' ? *b + 32 : *b)) {
					a++;
					b++;
				}
				equal = *a == 0 && *b == 0;
			}
			if (equal)
				result = 1;
			break;
		}
		case VARIABLES_THE_X_TEXT_VARIABLE_IS_AN_E_STRING: {
			// (E) 0: the text variable is empty; any other (E): it is not.
			*test_skip = false;
			*test_restore = true;
			const int8_t *text = NGTextVariable(main_argument, NULL);
			if (text && ((extra == 0) == (text[0] == 0)))
				result = 1;
			break;
		}
		case VARIABLES_CURRENT_VALUE_IS_CLOSE_TO_FACING_E_WITH_TOLERANCE_OF_X_DEGREES: {
			// Condition 98 (log 1245; TRNG 1.3.1.0 only): CurrentValue, taken as a facing (65536
			// to the full circle, so any turn above or below counts as the same one), is within
			// <#> degrees of (E) eighths of a circle, either way round. Restore set, skip cleared.
			// Read from Paolone's source and from the DLL built of it (handler 0x1007ee03), which
			// agree: a degree is 182 units and the difference is cut to a signed word. No
			// installed game uses it.
			*test_skip = false;
			*test_restore = true;
			const int16_t difference = (int16_t)(uint16_t)((uint32_t)NGNumericGetVariable(0xff) - ((uint32_t)extra << 13));
			if (abs((int32_t)difference) <= (int32_t)main_argument * 182)
				result = 1;
			break;
		}
		case LARA_IS_IN_ROOM_TYPE: {
			*test_restore = false;
			*test_skip = false;
			ROOM_INFO* r = &room[lara_item->room_number];
			if (r) {
				int room_flags = r->flags;
				switch (main_argument) {
					case 0: {
						result = room_flags & ROOM_UNDERWATER;
						break;
					}
					case 1: {
						result = room_flags & 0x02;
						break;
					}
					case 2: {
						result = room_flags & ROOM_SWAMP;
						break;
					}
					case 3: {
						result = room_flags & ROOM_OUTSIDE;
						break;
					}
					case 4: {
						result = room_flags & ROOM_DAMAGE;
						break;
					}
					case 5: {
						result = room_flags & ROOM_NOT_INSIDE;
						break;
					}
					case 6: {
						result = room_flags & ROOM_INSIDE;
						break;
					}
					case 7: {
						result = room_flags & ROOM_NO_LENSFLARE;
						break;
					}
					case 8: {
						result = room_flags & ROOM_CAUSTICS;
						break;
					}
					case 9: {
						result = room_flags & ROOM_REFLECTIONS;
						break;
					}
					case 10: {
						result = room_flags & ROOM_SNOW;
						break;
					}
					case 11: {
						result = room_flags & ROOM_RAIN;
						break;
					}
					case 12: {
						result = room_flags & ROOM_COLD;
						break;
					}
					default: {
						NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGCondition: LARA_IS_IN_ROOM_TYPE unsupported room type!");
						break;
					}
				}
				break;
			}
			break;
		}
		case MOVEABLE_IS_TOUCHING_LARA_WITH_MESH_NUMBER: {
			// Bits index LARA's meshes - see NGMeshTouchCondition for why the
			// level data, not the disassembly, decides this.
			*test_restore = true;
			*test_skip = true;
			if (NGMeshTouchCondition(main_argument, extra, true))
				result = 1;
			break;
		}
		case LARA_IS_TOUCHING_MOVEABLE_WITH_MESH_NUMBER: {
			// The mirror: bits index the MOVEABLE's meshes. No installed level
			// uses this one, so it is the reasoned default, not a measured fact.
			*test_restore = true;
			*test_skip = true;
			if (NGMeshTouchCondition(main_argument, extra, false))
				result = 1;
			break;
		}
		case CREATURE_MOVEABLE_WITH_VIEW_IS_ABLE_TO_SEE_LARA: {
			// "Creature. <#>Moveable with (E)degrees of view is able to see Lara."
			*test_restore = true;
			*test_skip = true;
			if (NGItemCanSeeLara(T4PlusGetItemInfoForID(main_argument), (int32_t)extra << 11))
				result = 1;
			break;
		}
		case SOUND_THE_X_SOUND_EFFECT_IS_PLAYING: {
			*test_restore = false;
			*test_skip = false;
			// <#> is a SOUNDMAP id; the mixer tracks raw wave-sample numbers,
			// so the comparison must go through the soundmap (see
			// SoundEffectIsPlaying). Movement At The Monastery's hanging-bowl
			// flyby is gated on this condition hearing its own chant sample.
			result = SoundEffectIsPlaying(main_argument);
			break;
		}
		// 0x10079e7a / 0x10079ecf: the number of the frame that comes next - the game's cycle sees it
		// after the keys of the one before were read (trng_demo.cpp, log 1236).
		case CUTSCENE_CURRENT_DEMO_IS_PLAYING_THE_X_FRAME:
		case CUTSCENE_CURRENT_DEMO_IS_PLAYING_THE_X_FRAME_FROM_BIG_NUMBERS: {
			*test_restore = false;
			*test_skip = false;
			int32_t frame = main_argument;
			if (condition_number == CUTSCENE_CURRENT_DEMO_IS_PLAYING_THE_X_FRAME_FROM_BIG_NUMBERS) {
				if (main_argument >= MAX_NG_BIG_NUMBERS)
					break;
				frame = current_big_numbers[main_argument].big_number;
			}
			if (NGDemoIsPlaying() && NGDemoFrame() == frame)
				result = 1;
			break;
		}
		case CUTSCENE_LEADING_ACTOR_IS_FAR_FROM_FLOOR_OF_X_UNITS_OR_GREATER:
		case CUTSCENE_LEADING_ACTOR_IS_FAR_FROM_FLOOR_OF_X_UNITS_OR_LOWER:
		case CUTSCENE_LEADING_ACTOR_TOP_SIDE_IS_FAR_FROM_CEILING_OF_X_UNITS_OR_GREATER:
		case CUTSCENE_LEADING_ACTOR_TOP_SIDE_IS_FAR_FROM_CEILING_OF_X_UNITS_OR_LOWER: {
			// 0x10079efc / 0x1007a040 (log 1237): the object is an index into Parameters=PARAM_BIG_NUMBERS.
			*test_restore = false;
			*test_skip = false;
			if (main_argument >= MAX_NG_BIG_NUMBERS)
				break;
			result = NGLeadingActorDistanceCondition(condition_number, current_big_numbers[main_argument].big_number);
			break;
		}
		case CREATURE_PAD_TRIGGER_THE_X_MOVEABLE_IS_TOUCHING_FLOOR: {
			// A PAD trigger: the object word is skipped, the trigger's buttons are
			// not forced (TRNG writes skip = 1, restore = 0 first, 0x1007a18b).
			*test_skip = true;
			*test_restore = false;
			result = NGMoveableIsTouchingFloor(main_argument);
			break;
		}
		default:
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NGCondition: %u unimplemented!", condition_number);
			break;
	};

	if (keep_floor_globals)
		NGRestoreConditionFloorGlobals(floor_globals, condition_number);

	if (NGGetIsInsideDummyTrigger())
		*repeat_type = 0;

	return result;
};

// A PLUGIN's condition from FLOORDATA (log 1308). TRNG 1.3.0.7 0x1007a83c calls the plugin's cbConditionMine(number, item, Extra,
// activation flags) and takes its answer apart (0x1007a8c4..): 1 true; 2 "it has an (E)": the trigger's five buttons held it, so they
// count as all pressed; 4 "it is about a moveable"; 8 / 0x10 / 0x20 / 0x40 when to ask again (always / not after a true while Lara
// stays / never after a true / not while she stays). Every condition of the four plugins below answers 0x10, read in the DLLs
// (AkyVMix01's 140 at 0x10014dc0, AkyVMix02's 6 at 0x100125a4, AkyVMix03's 2 at 0x10004070; ClassicInventory's source).
//
// CORRECTED: AkyVMix01's 174 and 218, AkyVMix03's 108 and ClassicInventory's 100, 101, 102 and 105 have an (E) and do not say so - the trigger's
// buttons were then the (E)'s bits, and what it switches on got those alone. A plugin or a number that is not here reads false, as a
// number the plugin does not know does.
static bool NGPluginConditionHasExtra(const char *plugin, uint16_t number) {
	static const uint8_t akyvmix01[] = {123, 124, 125, 126, 127, 128, 130, 131, 132, 133, 134, 137, 140, 141, 143, 145, 146, 148, 150, 151, 159, 163, 164, 168, 169,
	                                    174, 176, 178, 180, 184, 188, 189, 193, 195, 197, 200, 204, 206, 208, 209, 214, 216, 218, 219, 226, 227, 229, 231, 232, 233,
	                                    234, 235, 236, 240, 241, 242, 244, 247, 250, 255};
	if (strstr(plugin, "AkyVMix01")) {
		for (uint8_t n : akyvmix01) {
			if (n == number)
				return true;
		}
		return false;
	}
	if (strstr(plugin, "Plugin_Drones"))
		return NGDronesConditionHasExtra(number);
	if (strstr(plugin, "AkyVMix02"))
		return number == 115;
	if (strstr(plugin, "AkyVMix03"))   // the strength of Lara's hands, with an (E) it does not name either (log 1309)
		return number == 108;
	return strstr(plugin, "ClassicInventory") && (number == 100 || number == 101 || number == 102 || number == 105);
}

static int NGPerformPluginCondition(uint16_t plugin_id, uint16_t number, uint16_t index, uint16_t extra, bool *test_restore, bool *test_skips, int *repeat_type) {
	const char *plugin = NGGetPluginString((int16_t)plugin_id);
	bool known = false, result = false;
	if (plugin && strstr(plugin, "AkyVMix01")) {
		known = NGAkyVMix01IsConditionImplemented(number);
		result = known && NGAkyVMix01Condition(number, index, extra, index);
	} else if (plugin && strstr(plugin, "AkyVMix02")) {
		known = NGAkyVMix02ToolsHasCondition(number) || number == 111 || number == 112 || number == 114;
		result = known && NGAkyVMix02Condition(number, index, extra);
	} else if (plugin && strstr(plugin, "AkyVMix03")) {
		known = NGAkyVMix03IsConditionImplemented(number);
		result = known && NGAkyVMix03Condition(number, index, extra);
	} else if (plugin && strstr(plugin, "ClassicInventory")) {
		result = NGCinvCondition(number, index, extra, &known);
	} else if (NGIsFlepPluginName(plugin)) {
		result = NGFlepCondition(plugin, number, index, &known);   // 0x10 | the answer, no (E) (log 1311)
	} else if (NGIsDronesPluginName(plugin)) {
		known = NGDronesHasTrigger(number, true);   // 0x10 | the answer, 13 and 17 with an (E) (log 1318)
		result = known && NGDronesCondition(number, index, extra);
	}
	*test_restore = known && NGPluginConditionHasExtra(plugin, number);
	*test_skips = true;   // the object's word is always taken off here (control.cpp)
	*repeat_type = 1;
	if (!known) {
		static int32_t reported = -1;
		if (reported != (plugin_id << 16 | number)) {
			reported = plugin_id << 16 | number;
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "Floordata condition %u of plugin %s (id %u) is not known - it reads false", (uint32_t)number,
			      plugin ? plugin : "?", (uint32_t)plugin_id);
		}
	}
	if (T4P_GETENV("T4P_DEBUG_PLUGIN_CONDITION")) {
		fprintf(stderr, "PLUGIN_CONDITION: gc=%u %s %u of %u (E) %u: %d%s\n", (uint32_t)GlobalCounter, plugin ? plugin : "?", (uint32_t)number,
		        (uint32_t)index, (uint32_t)extra, result ? 1 : 0, *test_restore ? ", buttons restored" : "");
		fflush(stderr);
	}
	return result ? 1 : 0;
}

int NGRunCondition(uint16_t plugin_id, uint16_t condition_number, uint16_t index, uint16_t extra_buttons, bool *test_restore, bool *test_skips, int *repeat_type, uint16_t flags) {
	int result = 0;

	// TRNG's entry (1.3.0.7 0x1007a71b, test at 0x1007a73d): while a condition that
	// reads a floor is running (condition 92 here - its counter), every condition asked
	// reads false, so a condition on a dummy trigger met by that floor query cannot start
	// another without end. Corrected (the port's ruling, log 1204): a SHAPE condition
	// asked from that height walk (the dummy flag up; fragments, circles, triangles,
	// NGIsShapeCondition) still runs - it never reads a floor, so it cannot recurse, and
	// blocking it made a floor shaped by one (a bridge cut round, Coyote Creek 2's water-
	// tank top) vanish from condition 92's query: an object standing there read "not
	// touching". TRNG 1.3.0.7 and 1.2.2.7 block it too.
	if (NGGetInsideConditionCount() != 0 &&
	    !(NGGetIsInsideDummyTrigger() && plugin_id == 0 && NGIsShapeCondition(condition_number, index, true))) {
		*repeat_type = 0;
		*test_restore = false;
		*test_skips = false;
		return 0;
	}

	if (NGGetIsInsideDummyTrigger()) {
		if (plugin_id > 0) {
			*repeat_type = 0;
			*test_restore = false;
			*test_skips = false;
			return 0;
		}

		if (!NGIsValidConditionForDummy(condition_number, index, true)) {
			*repeat_type = 0;
			*test_restore = false;
			*test_skips = false;
			return 0;
		}
	}

	if (plugin_id > 0) {
		if (plugin_id > 255) {
			NGLog(NG_LOG_TYPE_ERROR, "Invalid plugin ID for action trigger %d", condition_number);
			*repeat_type = 0;
			*test_restore = false;
			*test_skips = false;
			return 0;
		}

		return NGPerformPluginCondition(plugin_id, condition_number, index, extra_buttons, test_restore, test_skips, repeat_type);
	}

	// TODO: CALLBACK FIRST

	// TODO: CALLBACK REPLACE

	result = NGPerformTRNGCondition(condition_number, index, extra_buttons, test_restore, test_skips, repeat_type, flags);

	// TODO: CALLBACK AFTER

	return result;
}

int NGRunConditionTrigger(uint16_t *current_floor_data) {
	NGStoreTestConditionsFound(true);

	size_t offset_condition = (size_t)current_floor_data;
	size_t offset_now = offset_condition - (size_t)floor_data;

	for (int32_t i = 0; i < old_condition_count; i++) {
		if (old_conditions[i].offset_floor_data == offset_now) {
			return 0;
		}
	}

	uint16_t plugin_id = NGGetPluginIDForFloorData((offset_now >> 1), true);

	bool is_oneshot = false;
	if (NGGetFloorTriggerNow()[1] & IFL_INVISIBLE) {
		is_oneshot = true;
	}

	bool is_heavy = false;
	if (NGGetIsHeavyTesting()) {
		is_heavy = true;
	}

	int repeat_type = 0;

	uint16_t condition = current_floor_data[0] & 0xff;
	uint16_t index = current_floor_data[1] & 0x3ff;
	uint16_t extra = current_floor_data[0] >> 9;
	extra &= 0x1f;

	bool test_restore = false;

	uint16_t flags = SCANF_FLOOR_DATA;
	if (is_oneshot) {
		flags |= SCANF_BUTTON_ONE_SHOT;
	}
	if (is_heavy) {
		flags |= SCANF_HEAVY;
	}

	bool test_skips = true;

	// Run condition
	int32_t result = NGRunCondition(plugin_id, condition, index, extra, &test_restore, &test_skips, &repeat_type, flags);

	if (test_restore) {
		stored_save_trigger_buttons |= IFL_CODEBITS;
		stored_save_trigger_buttons &= (IFL_CODEBITS | IFL_INVISIBLE);
	}

	if (result) {
		if (test_skips) {
			result = 2;
		}
	}

	if (!NGGetIsInsideDummyTrigger() && (result || repeat_type == 3) && (repeat_type != 0 || is_oneshot)) {
		if (repeat_type == 3) {
			repeat_type = 1;
		}

		if (is_oneshot && result) {
			repeat_type = 2;
		}

		// First free slot, else append - the loop variable itself is the slot,
		// as in the action and flipeffect twins and in TRNG (Tomb_NextGeneration
		// .dll 0x1007af2e..0x1007af68: `for (i = 0; i < count; i++) if (!table[i]
		// .offset) break; if (i == count) count++`). This used to copy `i` into
		// the slot variable INSIDE the loop, so with no free slot it ended on
		// count-1, never count: the table could not grow past one record and each
		// new condition overwrote the previous one's "already tested" mark (code
		// review 2026-11-13). TRNG has no capacity check; ours is the array's.
		int32_t last_condition = 0;
		for (last_condition = 0; last_condition < old_condition_count; last_condition++) {
			if (old_conditions[last_condition].offset_floor_data == 0) {
				break;
			}
		}

		if (last_condition >= NG_MAX_OLD_CONDITIONS) {
			NGLog(NG_LOG_TYPE_ERROR, "NGRunConditionTrigger: old-condition table full (%d) - condition not recorded",
			      NG_MAX_OLD_CONDITIONS);
			return result;
		}

		if (last_condition == old_condition_count) {
			old_condition_count++;
		}

		flags = SCANF_FLOOR_DATA;
		if (is_heavy) {
			flags |= SCANF_HEAVY;
		}
		if (repeat_type == 1) {
			flags |= SCANF_TEMP_ONE_SHOT;
		}

		old_conditions[last_condition].flags = flags;
		old_conditions[last_condition].offset_floor_data = offset_now;
	}

	return result;
}

// Which conditions may be tested while a floor or ceiling height is being
// worked out ("dummy" mode). This is the DLL's own routine (1.3.0.7 0x10076dad,
// thunk 0x100013c0), called from TestConDummy and again at the head of the
// condition performer whenever the dummy flag is up:
//
//   valid = 6..8 (the grid fragments) or 60..80 (the circle, the anchored
//           circles, the corner and side triangles; 77..80 are other
//           conditions the list takes with them)
//   15 ("multiple condition of TriggerGroup"), asked from outside: valid when
//           every entry of the group is a non-plugin CONDITION that is itself
//           valid by the rule above (so a nested 15 is not).
//
// Everything else is NOT valid, and "not valid" reads as FALSE - the vertical
// trigger zones (9 / 10 / 11) included. That is the whole answer to "how does
// TRNG evaluate a vertical zone for a floor": it does not (log 771).
//
// The list is younger than the mechanism. 1.2.2.6 (TestConDummy 0x1009ff57)
// and TR Requiem's 1.2.2.7 build (0x100bbc88) have no such test and no plugin
// test: they run WHATEVER condition the trigger names, with Lara moved to the
// query point. The boundary is taken at 1.3.0.0, with the plugin era.
//
// NGIsShapeCondition is the list alone, whatever the TRNG version: the conditions that
// test a point's place in a sector and never read a floor themselves. Since log 1204 it
// is also what NGRunCondition lets through while condition 92 reads a floor.
bool NGIsValidConditionForDummy(int32_t condition_number, int32_t main_argument, bool test_first) {
	if (!is_mod_trng_version_equal_or_greater_than_target(1, 3, 0, 0)) {
		return true;
	}

	return NGIsShapeCondition(condition_number, main_argument, test_first);
}

bool NGIsShapeCondition(int32_t condition_number, int32_t main_argument, bool test_first) {
	if (test_first && condition_number == MULTIPLE_CONDITION_OF_X_TRIGGERGROUP_SCRIPT_COMMAND) {
		NG_TRIGGER_GROUP *group = NGGetTriggerGroup((uint32_t)main_argument);

		if (!group) {
			return false;
		}

		for (int32_t i = 0; i < group->data_size; i++) {
			const NG_TRIGGER_GROUP_DATA *entry = &group->data[i];

			if (entry->plugin_id != 0 || !(entry->flags & 0x8000)) {
				return false;
			}

			if (!NGIsShapeCondition(entry->timer & 0xff, (entry->timer >> 8) & 0xff, false)) {
				return false;
			}
		}

		return true;
	}

	return (condition_number >= 6 && condition_number <= 8) || (condition_number >= 60 && condition_number <= 80);
}

// TestConDummy (1.3.0.7: 0x100cedbb, 1.2.2.6: 0x1009ff57) evaluates the
// condition with LARA'S POSITION REPLACED BY THE HEIGHT QUERY'S (x,y,z) - the
// arguments of GetHeight or GetCeiling, captured by a hook on the entry of each
// (1.3.0.7: 0x100d9ea8 and 0x100d9e7c) - and restores it afterwards. That is
// what makes a fragment condition shape a floor: the probe points around Lara
// test the shape, not Lara's centre. `current_floor_data` is the trigger's
// setup word (the condition number is its low byte), as the DLL takes it.
bool NGAnalyzeDummyConditionAt(uint16_t *current_floor_data, int32_t x, int32_t y, int32_t z) {
	int32_t lx = lara_item->pos.x_pos, ly = lara_item->pos.y_pos, lz = lara_item->pos.z_pos;
	lara_item->pos.x_pos = x;
	lara_item->pos.y_pos = y;
	lara_item->pos.z_pos = z;
	bool valid = NGAnalyzeDummyCondition(current_floor_data);
	lara_item->pos.x_pos = lx;
	lara_item->pos.y_pos = ly;
	lara_item->pos.z_pos = lz;

	return valid;
}

bool NGAnalyzeDummyCondition(uint16_t *current_floor_data) {
	size_t offset_condition = (size_t)current_floor_data;
	size_t offset_now = offset_condition - (size_t)floor_data;

	uint16_t plugin_id = NGGetPluginIDForFloorData((offset_now >> 1), true);
	if (plugin_id > 0) {
		return false;
	}

	uint16_t condition_number = current_floor_data[0] & 0xff;
	uint16_t index = current_floor_data[1] & 0x3ff;
	uint16_t extra = current_floor_data[0] >> 9;
	extra &= 0x1f;

	if (!NGIsValidConditionForDummy(condition_number, index, true)) {
		return false;
	}

	bool test_restore = false;
	bool test_skip = true;
	int32_t repeat_type = 0;
	uint32_t result = 0;

	// What TestConDummy stores and restores around this call is Lara's x / y / z
	// (NGAnalyzeDummyConditionAt above). It also raises byte +0x24 of the block
	// at [0x1037b664] for the call's length (0x100ceeaa / 0x100cef1f; cleared
	// at level start, 0x100462be) - nothing in the DLL reads that byte (log 951:
	// direct and local-copy scans), so the port keeps no counterpart.
	result = NGRunCondition(0, condition_number, index, extra, &test_restore, &test_skip, &repeat_type, SCANF_DIRECT_CALL);

	if (result == 0) {
		NGStoreTestDummyFailed(true);
		return false;
	}

	return true;
}

void NGProcessConditions() {
	if (!NGGetTestConditionsFound()) {
		for (int i = 0; i < old_condition_count; i++) {
			if (old_conditions[i].flags & SCANF_TEMP_ONE_SHOT) {
				old_conditions[i].offset_floor_data = 0;
			}
		}
	}
}
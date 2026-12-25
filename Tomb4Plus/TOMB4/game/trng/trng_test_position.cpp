#include "../../tomb4/pch.h"
#include "trng_script_parser.h"
#include "trng_test_position.h"
#include "../collide.h"
#include "trng.h"
#include "../lara.h"
#include "../../specific/3dmath.h"
#include "../control.h"
#include "trng_progressive_action.h"
#include "../lara_states.h"
#include "../camera.h"
#include "../items.h"
#include "../objects.h"
#include "../../tomb4/tomb4plus/t4plus_items.h"

int32_t NGTestLaraDistance(PHD_VECTOR* target, ITEM_INFO* item, ITEM_INFO* l) {
	PHD_VECTOR pos;

	phd_PushUnitMatrix();
	phd_RotYXZ(item->pos.y_rot, item->pos.x_rot, item->pos.z_rot);
	pos.x = l->pos.x_pos - item->pos.x_pos;
	pos.y = l->pos.y_pos - item->pos.y_pos;
	pos.z = l->pos.z_pos - item->pos.z_pos;
	int32_t x = int32_t(pos.x * mMXPtr[M00] + pos.y * mMXPtr[M10] + pos.z * mMXPtr[M20]);
	int32_t y = int32_t(pos.x * mMXPtr[M01] + pos.y * mMXPtr[M11] + pos.z * mMXPtr[M21]);
	int32_t z = int32_t(pos.x * mMXPtr[M02] + pos.y * mMXPtr[M12] + pos.z * mMXPtr[M22]);
	phd_PopMatrix();

	return x == target->x && y == target->y && z == target->z;
}

void NGStopLaraMovement(bool set_stop_animation_when_goal_reached) {
	if (T4P_GETENV("T4P_DEBUG_NG_ANIMATION_TRACE")) {
		fprintf(stderr, "NGANIM:   NGStopLaraMovement(set_stop=%d) lara anim=%d state=%d water=%d\n",
		        (int32_t)set_stop_animation_when_goal_reached, (int32_t)lara_item->anim_number,
		        (int32_t)lara_item->current_anim_state, (int32_t)lara.water_status);
		fflush(stderr);
	}
	if (set_stop_animation_when_goal_reached) {
		lara.IsMoving = 0;
		// LARA_ANIM_STOP is the standing-on-land idle. Forcing it while Lara
		// is swimming leaves her standing underwater - which is not a state
		// the engine has any way back out of, because every underwater
		// transition starts from a swim animation. Only end the alignment
		// walk with it when she is actually on her feet.
		if (lara.water_status == LW_ABOVE_WATER || lara.water_status == LW_WADE) {
			NGSetItemAnimation(lara.item_number, LARA_ANIM_STOP, true, true, true, false);
		}
	}

	ng_animation_target_item = -1;
	ng_animation_target_test_position = -1;
}

PHD_VECTOR NGCalculatePositionForTestPosition(NG_TEST_POSITION* test_position) {
	PHD_VECTOR TestBoundsPosition = {
		(test_position->x_distance_min + test_position->x_distance_max) / 2,
		(test_position->y_distance_min + test_position->y_distance_max) / 2,
		(test_position->z_distance_min + test_position->z_distance_max) / 2
	};

	if (test_position->flags != 0xffff && (test_position->flags & TPOS_TURN_FACING_90)) {   // 0x10056505
		const int32_t x = TestBoundsPosition.x;
		TestBoundsPosition.x = TestBoundsPosition.z;
		TestBoundsPosition.z = -x;
	}

	return TestBoundsPosition;
}

static int16_t ng_test_position_turn = 0;

// Where the last successful TPOS_ROUND_HORIENT test wants Lara (TRNG's TestPosXIdeal / ZIdeal / OrientIdeal, 0x10241102).
static struct {
	int32_t x, z;
	int16_t facing;
} ng_test_position_round = {};

bool NGTestPositionOwnFacing(const NG_TEST_POSITION *test_position, const ITEM_INFO *item, int16_t *facing) {
	// 0x10056650: Orient = the object's facing + the middle of the record's horizontal range, or + 180 degrees, which wins
	// when both flags are there; TRNG's MoveLaraPosition then takes it for the object's (patch 0x10C).
	if (test_position->flags == 0xffff || !(test_position->flags & (TPOS_OPPOSITE_FACING | TPOS_TURN_FACING_180)))
		return false;
	if (test_position->flags & TPOS_TURN_FACING_180)
		*facing = (int16_t)(item->pos.y_rot + 0x8000);
	else
		*facing = (int16_t)(item->pos.y_rot + (test_position->h_orient_diff_max + test_position->h_orient_diff_min) / 2);
	return true;
}

// TPOS_ROUND_HORIENT (0x10057d50..0x10057eb0): an object that may be used from every side. Its own facing plays no part, nor
// do the other flags: Lara within the Y range of its height, her distance on the ground within the Z range, and the
// direction from her to it within the horizontal range of where she looks. The alignment faces her to it, in the middle of
// the X range from it on the line between the two.
static bool NGTestLaraPositionRound(const NG_TEST_POSITION *test_position, const ITEM_INFO *item, const ITEM_INFO *l) {
	const int32_t dy = l->pos.y_pos - item->pos.y_pos;
	if (dy < test_position->y_distance_min || dy > test_position->y_distance_max)
		return false;

	const double dx = (double)((float)l->pos.x_pos - (float)item->pos.x_pos);
	const double dz = (double)((float)l->pos.z_pos - (float)item->pos.z_pos);
	const int32_t distance = (int32_t)((float)sqrt(dx * dx + dz * dz) + 0.5f);
	if (distance < test_position->z_distance_min || distance > test_position->z_distance_max)
		return false;

	const int16_t towards = (int16_t)(mGetAngle(l->pos.x_pos, l->pos.z_pos, item->pos.x_pos, item->pos.z_pos) + 0x4000);
	int16_t off = (int16_t)(towards - l->pos.y_rot);
	int16_t off_min = test_position->h_orient_diff_min, off_max = test_position->h_orient_diff_max;
	if ((test_position->flags & TPOS_SELF_FIXING) && off_max < off_min) {
		// A range across +-180 degrees (Lara looks away from it). TRNG takes the BOX test for this pair of flags and then
		// places her by whatever round object was found last; here the range is moved as the box test moves it.
		off = (int16_t)(off + 0x7FFF);
		off_min = (int16_t)(off_min + 0x7FFF);
		off_max = (int16_t)(off_max + 0x7FFF);
	}
	if (off < off_min || off > off_max)
		return false;

	int32_t step_x = 0, step_z = 0;
	NGCircularOffset((uint16_t)(towards + 0x7fff), (test_position->x_distance_max + test_position->x_distance_min) >> 1, &step_x, &step_z);
	ng_test_position_round.x = item->pos.x_pos + step_x;
	ng_test_position_round.z = item->pos.z_pos + step_z;
	ng_test_position_round.facing = towards;
	return true;
}

bool NGTestPositionPlaceRound(const NG_TEST_POSITION *test_position, ITEM_INFO *l) {
	if (test_position->flags == 0xffff || !(test_position->flags & TPOS_ROUND_HORIENT))
		return false;
	l->pos.x_pos = ng_test_position_round.x;   // 0x1005642c: no step towards it, and her height stays
	l->pos.z_pos = ng_test_position_round.z;
	l->pos.y_rot = ng_test_position_round.facing;
	return true;
}

bool NGTestLaraPosition(NG_TEST_POSITION *test_position, ITEM_INFO *item, ITEM_INFO *l) {
	int16_t TestBoundsBounds[] = {
		test_position->x_distance_min,
		test_position->x_distance_max,
		test_position->y_distance_min,
		test_position->y_distance_max,
		test_position->z_distance_min,
		test_position->z_distance_max,
		test_position->v_orient_diff_min,
		test_position->v_orient_diff_max,
		test_position->h_orient_diff_min,
		test_position->h_orient_diff_max,
		test_position->r_orient_diff_min,
		test_position->r_orient_diff_max
	};

	uint16_t flags = (test_position->flags == 0xffff) ? 0 : test_position->flags;
	// TRNG 0x10057b53: without TPOS_TEST_ITEM_INDEX the item must be of the
	// record's slot; with it the CALLER picked the item by index, and no slot
	// test is made.
	if ((flags & TPOS_TEST_ITEM_INDEX) || item->object_number == test_position->moveable_slot) {
		// TPOS_FAST_ALIGNMENT only changes how Lara is moved onto the position
		// (handled by the caller); the position test itself is unaffected.
		// So do TPOS_OPPOSITE_FACING and TPOS_TURN_FACING_180.

		if (flags & TPOS_ROUND_HORIENT) {
			ng_test_position_turn = 0;
			return NGTestLaraPositionRound(test_position, item, l);
		}

		// 0x100 with a wrapping horizontal range (max < min, a window across the
		// +-180 degree seam): the item is turned by 0x7FFF and both bounds moved
		// by -0x7FFF, then ONE exe test decides (0x10057bc4..0x10057c45).
		if ((flags & TPOS_SELF_FIXING) && TestBoundsBounds[9] < TestBoundsBounds[8]) {
			int16_t shifted[12];
			memcpy(shifted, TestBoundsBounds, sizeof(shifted));
			shifted[8] = (int16_t)(shifted[8] - 0x7FFF);
			shifted[9] = (int16_t)(shifted[9] - 0x7FFF);
			const int16_t own = item->pos.y_rot;
			item->pos.y_rot = (int16_t)(own + 0x7FFF);
			const bool hit = TestLaraPosition(shifted, item, l) != 0;
			item->pos.y_rot = own;
			ng_test_position_turn = 0;
			return hit;
		}

		// 0x40: the box turned by 90 degrees - x takes the z range, z the negated,
		// swapped x range (0x10057c4a..0x10057ca7).
		if (flags & TPOS_TURN_FACING_90) {
			const int16_t xmin = TestBoundsBounds[0], xmax = TestBoundsBounds[1];
			TestBoundsBounds[0] = TestBoundsBounds[4];
			TestBoundsBounds[1] = TestBoundsBounds[5];
			TestBoundsBounds[4] = (int16_t)-xmax;
			TestBoundsBounds[5] = (int16_t)-xmin;
		}

		// TRNG 0x10057cab..0x10057f1d: a list of item facings - its own, +0x8000
		// for DOUBLE_HORIENT, +0x4000/+0x8000/+0xC000 for FOUR_HORIENT - each
		// tried with the exe's TestLaraPosition; the first match is kept for the
		// alignment, and the item's facing is restored. Easter Gardens' fence
		// hop (TestPosition 97/98, flag 1) is approachable from both sides.
		const int16_t own = item->pos.y_rot;
		int16_t facings[5];
		int32_t count = 0;
		facings[count++] = own;
		if (flags & TPOS_DOUBLE_HORIENT)
			facings[count++] = (int16_t)(own + 0x8000);
		if (flags & TPOS_FOUR_HORIENT) {
			for (int32_t i = 1; i <= 3; i++)
				facings[count++] = (int16_t)(own + 0x4000 * i);
		}
		for (int32_t i = 0; i < count; i++) {
			item->pos.y_rot = facings[i];
			const bool hit = TestLaraPosition(TestBoundsBounds, item, l) != 0;
			item->pos.y_rot = own;
			if (hit) {
				ng_test_position_turn = (int16_t)(facings[i] - own);
				return true;
			}
		}
	}

	return false;
}

int16_t NGTestPositionTurnItem(ITEM_INFO *item) {
	const int16_t own = item->pos.y_rot;
	item->pos.y_rot = (int16_t)(own + ng_test_position_turn);
	return own;
}

bool NGMoveLara(bool set_stop_animation_when_goal_reached) {
	if (ng_animation_target_item >= 0) {
		NG_TEST_POSITION* test_position = &current_test_positions[ng_animation_target_test_position];
		ITEM_INFO *item = T4PlusGetItemInfoForID(ng_animation_target_item);
		if (item) {
			if (NGTestLaraPosition(test_position, item, lara_item)) {
				PHD_VECTOR target_position = NGCalculatePositionForTestPosition(test_position);

				lara.GeneralPtr = 0;

				if (T4P_GETENV("T4P_DEBUG_NG_ANIMATION_TRACE")) {
					fprintf(stderr, "NGANIM:   NGMoveLara target(local)=(%d,%d,%d) item=(%d,%d,%d) lara=(%d,%d,%d)\n",
					        target_position.x, target_position.y, target_position.z,
					        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
					        lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos);
					fflush(stderr);
				}
				const int16_t own_yrot = NGTestPositionTurnItem(item);
				int16_t facing = 0;
				const bool own_facing = NGTestPositionOwnFacing(test_position, item, &facing);
				const int32_t arrived = MoveLaraPosition(&target_position, item, lara_item, own_facing ? &facing : NULL);
				item->pos.y_rot = own_yrot;
				if (arrived) {
					// ARRIVAL. Never end this one with an animation of our
					// own: the animation record that started the alignment is
					// re-tested later in this same frame (NGProcessAnimations
					// calls NGMoveLara before it walks the record table), and
					// its State/Animation-Id condition is checked against
					// Lara's CURRENT animation. Replacing that animation here
					// makes the condition fail on exactly the frame the
					// interaction was supposed to fire, so the alignment
					// completes and the Animation= record never performs.
					//
					// That is what broke TRBiohazard's underwater breakable
					// wall (Castle Grounds): the record is keyed on anim 108
					// (tread water) and this call rewrote it to anim 11 the
					// instant Lara reached the spot, leaving her standing
					// underwater with the wall intact. Only the ABORT path
					// below - Lara left the test position mid-walk - has any
					// business stopping her.
					NGStopLaraMovement(false);

					return true;
				}
			} else {
				NGStopLaraMovement(set_stop_animation_when_goal_reached);

				return true;
			}
		}
	}

	return false;
}

// ---- the Plugin SDK's alignment (no TPOS_ROUND_HORIENT, no FAST_ALIGNMENT) ----
// The object is lara.GeneralPtr meanwhile (the exe's ObjectActive), -1 afterwards.
// Corrected (log 1319): that it runs is a flag of its own in the SDK, TRNG's TestAlignmentInProgress. It outlived the walk - when
// LaraControl's time limit ended one that got nowhere, or she died on the way, the next frame began it anew, for ever -, and a
// savegame made on the way does not hold it. Here it runs while Lara is being moved and the object is the one she is moved to.
bool NGPluginAlignmentRuns(int16_t item_number) {
	if (lara.GeneralPtr != (uint32_t)item_number)
		return false;
	if (lara.IsMoving && lara_item->hit_points > 0)
		return true;
	lara.GeneralPtr = (uint32_t)-1;
	return false;
}

// Lara, her animation and her move angle are saved before each step and put back after the step that ARRIVES (BackupLara /
// RestoreLara), so she ends where the previous step left her. Then lara.IsMoving is over (the SDK's `*pFlagsLara &= ~0x20`, exe
// 0x80DF04; the crane's copy of this lacked it until log 1319 - after 90 frames LaraControl's time limit "freed" her hands).
bool NGPluginAlignLara(NG_TEST_POSITION *test_position, int16_t item_number) {
	ITEM_INFO *item = &items[item_number];
	lara.GeneralPtr = (uint32_t)item_number;

	PHD_VECTOR target = NGCalculatePositionForTestPosition(test_position);
	// The SDK turns the object to the facing the test matched, TRNG's TestPosOrientIdeal - which any other test in between has
	// changed. Neither record has DOUBLE_ or FOUR_HORIENT: it is the object's own.
	int16_t facing;
	const bool own_facing = NGTestPositionOwnFacing(test_position, item, &facing);

	const int16_t saved_move_angle = lara.move_angle;
	const int16_t saved_anim = lara_item->anim_number;
	const int16_t saved_frame = lara_item->frame_number;
	const int16_t saved_current = lara_item->current_anim_state;
	const int16_t saved_goal = lara_item->goal_anim_state;
	const int16_t saved_room = lara_item->room_number;
	const PHD_3DPOS saved_pos = lara_item->pos;
	const int16_t saved_speed = lara_item->speed;
	const int16_t saved_fallspeed = lara_item->fallspeed;

	if (!MoveLaraPosition(&target, item, lara_item, own_facing ? &facing : NULL))
		return false;

	// The room is put back through ItemNewRoom if it differs; the plugins write the field.
	lara.move_angle = saved_move_angle;
	lara_item->anim_number = saved_anim;
	lara_item->frame_number = saved_frame;
	lara_item->current_anim_state = saved_current;
	lara_item->goal_anim_state = saved_goal;
	if (lara_item->room_number != saved_room) {
		ItemNewRoom(lara.item_number, saved_room);
	}
	lara_item->pos.x_pos = saved_pos.x_pos;
	lara_item->pos.y_pos = saved_pos.y_pos;
	lara_item->pos.z_pos = saved_pos.z_pos;
	lara_item->pos.y_rot = saved_pos.y_rot;
	lara_item->speed = saved_speed;
	lara_item->fallspeed = saved_fallspeed;
	lara.IsMoving = 0;
	lara.GeneralPtr = (uint32_t)-1;
	return true;
}

// The parts of it a Lara standing still can fail: a weapon or a torch held, a flare in her hand, a vehicle, the crowbar,
// binoculars or the laser sight. (Rope, pole, climbing, monkey swing and pushing are states she cannot be in there.)
// Corrected (log 1319): the SDK's lets her begin while she draws a weapon or puts it away, with the gun left half way.
bool NGPluginLaraHandsFree() {
	if (lara.gun_status != LG_NO_ARMS || lara.gun_type == WEAPON_FLARE) {
		return false;
	}
	if (lara.vehicle != NO_ITEM) {
		return false;
	}
	if (objects[CROWBAR_ANIM].loaded && meshes[objects[CROWBAR_ANIM].mesh_index + LM_RHAND * 2] == lara.mesh_ptrs[LM_RHAND]) {
		return false;
	}
	return !BinocularRange && !LaserSight;
}

#pragma once
#include "trng_script_parser.h"

enum TestPositionFlags {
	TPOS_DOUBLE_HORIENT = 0x0001,
	TPOS_FOUR_HORIENT = 0x0002,
	TPOS_TEST_ITEM_INDEX = 0x0004,
	TPOS_FAST_ALIGNMENT = 0x0008,
	TPOS_OPPOSITE_FACING = 0x0010,
	TPOS_ROUND_HORIENT = 0x0020,
	TPOS_TURN_FACING_90 = 0x0040,
	TPOS_TURN_FACING_180 = 0x0080,
	TPOS_SELF_FIXING = 0x0100,
};

// Whether the level has a TestPosition= of this number.
bool NGTestPositionDefined(int32_t id);
int32_t NGTestLaraDistance(PHD_VECTOR *target, ITEM_INFO *item, ITEM_INFO *l);
// The middle of the box, where an alignment leads Lara: x and z changed over as the box is for TPOS_TURN_FACING_90.
PHD_VECTOR NGCalculatePositionForTestPosition(NG_TEST_POSITION *test_position);
bool NGTestLaraPosition(NG_TEST_POSITION *test_position, ITEM_INFO *item, ITEM_INFO *l);
// The item orientation the last successful NGTestLaraPosition matched (TPOS_
// DOUBLE/FOUR_HORIENT add turned copies of the item's facing). Turn the item to
// it around an alignment and back, so Lara lines up on the side she is on.
int16_t NGTestPositionTurnItem(ITEM_INFO *item);
// TPOS_OPPOSITE_FACING / TPOS_TURN_FACING_180: the facing Lara takes at the end of an alignment instead of the object's,
// which is turned to the facing the test matched. False when the record has neither.
bool NGTestPositionOwnFacing(const NG_TEST_POSITION *test_position, const ITEM_INFO *item, int16_t *facing);
// TPOS_ROUND_HORIENT: put Lara at once where the last successful test wants her. False for a record without the flag.
bool NGTestPositionPlaceRound(const NG_TEST_POSITION *test_position, ITEM_INFO *l);
bool NGMoveLara(bool set_stop_animation_when_goal_reached);

// The Plugin SDK's AlignLaraAtPosition (Plugin_Cranes' panel, Plugin_MechWarrior's machine): Lara walks to the middle of the box
// NGTestLaraPosition has found her in. Call it each frame while NGPluginAlignmentRuns(the object); true: she has arrived.
bool NGPluginAlignLara(NG_TEST_POSITION *test_position, int16_t item_number);
bool NGPluginAlignmentRuns(int16_t item_number);
// Get(GET_INFO_LARA).TestFreeHands, for a Lara who stands (state 2, animation 103 - what the callers ask first).
bool NGPluginLaraHandsFree();

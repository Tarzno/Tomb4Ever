#include "../../tomb4/pch.h"
#include "trng_env_condition.h"
#include "trng_script_parser.h"
#include "trng.h"
#include "../lara.h"
#include "../control.h"
#include "../gameflow.h"
#include "../laraclmb.h"
#include "../laramisc.h"           // mycoll - Lara's collision record (log 1208)
#include "trng_test_position.h"
#include "trng_standby.h"
#include "trng_triggergroup.h"
#include "trng_condition.h"     // NGItemCanSeeLara (log 1207)
#include "trng_extra_state.h"   // NGIsLaraHolding
#include "../box.h"
#include "../sphere.h"
#include "../../specific/input.h"
#include "../../tomb4/tomb4plus/t4plus_items.h"

int32_t NGAbsDiffO(int16_t first, int16_t second) {
	if (first > second) {
		int16_t swap_value = first;
		first = second;
		second = swap_value;
	}

	if (first < -0x4000 && second > 0x4000) {
		uint16_t word_value = (uint16_t)first;
		return abs(word_value - second);
	}

	return abs(first - second);
}

uint16_t NGGetAlignedOrient(uint16_t orient, bool test_force_horthogonal, int32_t *gap) {
	int32_t min_diff;

	if (!test_force_horthogonal) {
		min_diff = NGAbsDiffO(orient, 0x2000);
		if (min_diff <= 0x1000) {
			*gap = min_diff;
			return 0x2000;
		}

		min_diff = NGAbsDiffO(orient, 0x6000);
		if (min_diff <= 0x1000) {
			*gap = min_diff;
			return 0x6000;
		}


		min_diff = NGAbsDiffO(orient, (int16_t)0xA000);
		if (min_diff <= 0x1000) {
			*gap = min_diff;
			return 0xA000;
		}

		min_diff = NGAbsDiffO(orient, (int16_t)0xE000);
		if (min_diff <= 0x1000) {
			*gap = min_diff;
			return 0xE000;
		}
	}

	// TRNG before 1.3 has a two-argument helper, square only (1.2.2.6 0x10071e9e, Requiem's 1.2.2.7+ 0x10084944): below
	// 0x2000 or above 0xe000 -> 0, up to 0x6000 -> 0x4000, up to 0xa000 -> 0x8000, else 0xc000. It differs from 1.3.0.7's
	// (below) only at the two exact diagonals 0x2000 and 0xe000, which it sends to 0x4000 and 0xc000, not to 0 - found
	// running both DLLs' ControllaENVFlags in Unicorn against ours (log 1145). Coyote Creek 2 and Requiem.
	if (ng_script_is_trng && !is_mod_trng_version_equal_or_greater_than_target(1, 3, 0, 0)) {
		const uint16_t u = orient;
		if (u < 0x2000 || u > 0xe000) {
			*gap = abs((int16_t)u);
			return 0x0000;
		}
		if (u <= 0x6000) {
			*gap = abs(0x4000 - (int32_t)u);
			return 0x4000;
		}
		if (u <= 0xa000) {
			*gap = abs(0x8000 - (int32_t)u);
			return 0x8000;
		}
		*gap = abs(0xc000 - (int32_t)u);
		return 0xc000;
	}

	min_diff = NGAbsDiffO(orient, 0x0000);
	if (min_diff <= 0x2000) {
		*gap = min_diff;
		return 0x0000;
	}

	min_diff = NGAbsDiffO(orient, 0x4000);
	if (min_diff <= 0x2000) {
		*gap = min_diff;
		return 0x4000;
	}

	min_diff = NGAbsDiffO(orient, (int16_t)0x8000);
	if (min_diff <= 0x2000) {
		*gap = min_diff;
		return 0x8000;
	}

	min_diff = NGAbsDiffO(orient, (int16_t)0xc000);
	if (min_diff <= 0x2000) {
		*gap = min_diff;
		return 0xc000;
	}

	NGLog(NG_LOG_TYPE_ERROR, "No aligned orient found for source orient=0x%X", orient);

	*gap = 0x7000;
	return 0x0000;
}

int32_t NGProportionDistance(int32_t increment, int32_t distance) {
	return (int32_t)((float)increment * ((float)distance / float(BLOCK_SIZE)));
}

void NGCalculateIncrement(int16_t orientation, int32_t* inc_x_out, int32_t* inc_z_out, int32_t distance) {
	int32_t inc_x, inc_z;
	int32_t indice;

	if (distance == 0) {
		*inc_x_out = 0;
		*inc_z_out = 0;
		return;
	}

	indice = orientation >> 3;
	indice &= 0x1FFE;

	inc_x = rcossin_tbl[indice] << 12;
	inc_z = rcossin_tbl[indice + 1] << 12;
	inc_x = inc_x >> W2V_SHIFT;
	inc_z = inc_z >> W2V_SHIFT;
	if (distance != BLOCK_SIZE) {
		inc_x = NGProportionDistance(inc_x, distance);
		inc_z = NGProportionDistance(inc_z, distance);
	}

	*inc_x_out = inc_x;
	*inc_z_out = inc_z;
}


// The ENV_POS_STRIP_1 / _3 test. Transcribed from Tomb_NextGeneration.dll
// 0x10057476 (thunk 0x10003706), whose ONLY caller in the whole DLL is the
// condition 8/9 handler below - the strip bits are NOT a general filter on
// every environment condition, which is what this port used to treat them as.
//
// Three things the transcription turns up, none of them obvious from the
// manual:
//   * it applies ONLY while Lara is monkey-swinging. lara_item->current_anim_state
//     outside 75..79 (AS_HANG2, AS_MONKEYSWING, AS_MONKEYL, AS_MONKEYR,
//     AS_MONKEY180) returns TRUE without looking at anything else.
//   * the strip is a fixed 100-unit band at the near or far border of the
//     sector, measured along the FACING axis. STRIP_1 is the far (forward)
//     border, STRIP_3 the near (back) one, and setting both means "either".
//   * ENV_POS_STRIP_2, the middle strip, is not tested at all: the routine's
//     own guard is `& 0xa000`, so a record carrying only that bit passes.
static bool NGTestEnvSectorStrip(int32_t x, int32_t z, uint16_t env_condition, uint16_t orientation) {
	int16_t state = lara_item->current_anim_state;
	if (state < 75 || state > 79) {
		return true;
	}

	if (!(env_condition & (ENV_POS_STRIP_1 | ENV_POS_STRIP_3))) {
		return true;
	}

	int32_t sector_x = x & 0x3ff;
	int32_t sector_z = z & 0x3ff;
	const int32_t strip_width = 100;

	if (env_condition & ENV_POS_STRIP_1) {
		switch (orientation) {
			case 0x0000:
				if (sector_z >= BLOCK_SIZE - strip_width) return true;
				break;
			case 0x4000:
				if (sector_x >= BLOCK_SIZE - strip_width) return true;
				break;
			case 0x8000:
				if (sector_z < strip_width) return true;
				break;
			case 0xc000:
				if (sector_x < strip_width) return true;
				break;
		}
	}

	if (env_condition & ENV_POS_STRIP_3) {
		switch (orientation) {
			case 0x0000:
				if (sector_z < strip_width) return true;
				break;
			case 0x4000:
				if (sector_x < strip_width) return true;
				break;
			case 0x8000:
				if (sector_z >= BLOCK_SIZE - strip_width) return true;
				break;
			case 0xc000:
				if (sector_x >= BLOCK_SIZE - strip_width) return true;
				break;
		}
	}

	return false;
}

NG_ENV_POSITION ng_env_position;

// TRNG's ControllaENVFlags (Tomb_NextGeneration.cpp 21867; 1.3.0.7 0x10056c0c, 1.2.2.6 0x10044340, the same code in
// every build the games ship): the ENV_POS_* flags of ONE environment condition, tested BEFORE the condition itself
// for every condition of an animation record (0x10056255), of condition 16's MultEnvCondition (0x10077c98) and of the
// rolling-ball push (0x100c5e75). False = the condition is false, whatever it says and whatever ENV_NON_TRUE says.
// TRNG reads Lara's position and facing also for a creature's AnimationSlot= record; here it is the object's own (the
// port's ruling, log 1209). On the way it stores in ng_env_position where the
// flags want her: the sector cut in three strips of 342 units across her (aligned) facing, strip 1 the one she
// faces; a strip or corner puts her on its middle line, IN_THE_MIDDLE 128 short of the sector's centre, CENTRAL on
// the centre line along her facing; HORTOGONAL squares her facing (refused beyond 0xa00 off an axis). Flags 0 return
// true and store NOTHING - TRNG keeps the last value. Until log 1145 the port tested HORTOGONAL alone here and refused
// a condition with a corner, CENTRAL or IN_THE_MIDDLE flag as unsupported; log 603's reading that the strip bits gate
// only conditions 8 / 9 was of the OTHER strip test (0x10057476, monkey-swing states), which runs as well.
static bool NGTestEnvPositionFlags(const ITEM_INFO *item, uint16_t env_flags) {
	if (env_flags == 0) {
		return true;
	}

	bool zone = false;
	const uint32_t cord_x = (uint32_t)item->pos.x_pos & 0x3ff;
	const uint32_t cord_z = (uint32_t)item->pos.z_pos & 0x3ff;
	uint32_t ideal_x = cord_x;
	uint32_t ideal_z = cord_z;
	const uint32_t gap_x = cord_x / 342;
	const uint32_t gap_z = cord_z / 342;
	uint32_t strip = 0;

	if (env_flags & ENV_POS_IN_THE_MIDDLE) {
		zone = true;
		if (gap_x != 1 || gap_z != 1) {
			return false;
		}
	}

	int32_t difference;
	const uint16_t orient = NGGetAlignedOrient(item->pos.y_rot, true, &difference);
	if (env_flags & ENV_POS_HORTOGONAL) {
		if (difference > 0xa00) {
			return false;
		}
		ng_env_position.orient = (int16_t)orient;
	} else {
		ng_env_position.orient = item->pos.y_rot;
	}

	const uint16_t strip_type = env_flags & 0xe300;
	if (strip_type) {
		zone = true;
		switch (orient) {
			case 0x0000:
				strip = 2 - gap_z;
				ideal_z = 341 * gap_z + 171;
				if (env_flags & ENV_POS_CENTRAL) {
					if (gap_x != 1) return false;
					ideal_x = 0x200;
				}
				break;
			case 0x8000:
				strip = gap_z;
				ideal_z = 341 * gap_z + 171;
				if (env_flags & ENV_POS_CENTRAL) {
					if (gap_x != 1) return false;
					ideal_x = 0x200;
				}
				break;
			case 0x4000:
				strip = 2 - gap_x;
				ideal_x = 341 * gap_x + 171;
				if (env_flags & ENV_POS_CENTRAL) {
					if (gap_z != 1) return false;
					ideal_z = 0x200;
				}
				break;
			case 0xc000:
				strip = gap_x;
				ideal_x = 341 * gap_x + 171;
				if (env_flags & ENV_POS_CENTRAL) {
					if (gap_z != 1) return false;
					ideal_z = 0x200;
				}
				break;
		}

		// One flag at a time: a word with two of these bits matches no case and passes, as in TRNG.
		switch (strip_type) {
			case ENV_POS_STRIP_1:
				if (strip != 0) return false;
				break;
			case ENV_POS_STRIP_2:
				if (strip != 1) return false;
				break;
			case ENV_POS_STRIP_3:
				if (strip != 2) return false;
				break;
			case ENV_POS_RIGHT_CORNER:
				if (strip) return false;
				switch (orient) {
					case 0x0000: if (cord_x < 0x322) return false; ideal_x = 0x31f; break;   // 0x31f, not 0x322: TRNG's
					case 0x4000: if (cord_z > 0xde) return false; ideal_z = 0xde; break;
					case 0x8000: if (cord_x > 0xde) return false; ideal_x = 0xde; break;
					case 0xc000: if (cord_z < 0x322) return false; ideal_z = 0x322; break;
				}
				break;
			case ENV_POS_LEFT_CORNER:
				if (strip) return false;
				switch (orient) {
					case 0x0000: if (cord_x > 0xde) return false; ideal_x = 0xde; break;
					case 0x4000: if (cord_z < 0x322) return false; ideal_z = 0x322; break;
					case 0x8000: if (cord_x < 0x322) return false; ideal_x = 0x322; break;
					case 0xc000: if (cord_z > 0xde) return false; ideal_z = 0xde; break;
				}
				break;
		}
	}

	if (env_flags & ENV_POS_IN_THE_MIDDLE) {
		zone = true;
		ideal_x = 0x200;
		ideal_z = 0x200;
		switch (orient) {
			case 0x0000: ideal_z -= 0x80; break;
			case 0x8000: ideal_z += 0x80; break;
			case 0x4000: ideal_x -= 0x80; break;
			case 0xc000: ideal_x += 0x80; break;
		}
	}

	if (zone) {
		ng_env_position.x = (int32_t)(((uint32_t)item->pos.x_pos & ~0x3ffu) | ideal_x);
		ng_env_position.y = item->pos.y_pos;   // (y & ~0x3ff) | (y & 0x3ff)
		ng_env_position.z = (int32_t)(((uint32_t)item->pos.z_pos & ~0x3ffu) | ideal_z);
	} else {
		ng_env_position.x = item->pos.x_pos;
		ng_env_position.y = item->pos.y_pos;
		ng_env_position.z = item->pos.z_pos;
	}
	ng_env_position.written = true;
	return true;
}

// ENV_HANG_WITH_FEET, "Lara hangs where the wall below her hands is high enough to put her feet on" (1.3.0.7 0x10059d9b; Paolone's
// source 23598). The feet are <distance> below her left wrist (joint 11, 30 units up the hand), 128 units towards the
// wall - only when she faces a compass point exactly, as she does while she hangs; any other facing probes her own x / z.
// True for a wall there, for a ceiling at or below the feet, and for a floor above the hands that belongs to no other
// room than hers; a floor above the hands in the room below is asked again from that room.
static bool NGTestEnvHangWithFeet(ITEM_INFO *item, int16_t distance) {
	if (item != lara_item && objects[item->object_number].nmeshes <= 11)
		return false;   // no such joint: TRNG reads whatever lies behind the creature's skeleton
	int32_t x = item->pos.x_pos;
	int32_t z = item->pos.z_pos;
	switch ((uint16_t)item->pos.y_rot) {
		case 0x0000: z += 128; break;
		case 0x4000: x += 128; break;
		case 0x8000: z -= 128; break;
		case 0xc000: x -= 128; break;
	}

	PHD_VECTOR wrist = { 0, -30, 0 };
	GetJointAbsPosition(item, &wrist, 11);
	const int32_t hands_y = wrist.y;
	const int32_t feet_y = hands_y + distance;

	int16_t room_number = item->room_number;
	FLOOR_INFO *floor = GetFloor(x, feet_y, z, &room_number);
	int32_t height = GetHeight(floor, x, feet_y, z);
	if (T4P_GETENV("T4P_DEBUG_ENV_ASK")) {
		fprintf(stderr, "ENV_HANG_FEET: hands y %d, feet (%d,%d,%d) in room %d: floor %d%s ceiling %d\n", hands_y, x, feet_y, z,
		        (int32_t)room_number, height, height == NO_HEIGHT ? " (wall)" : "", height == NO_HEIGHT ? 0 : GetCeiling(floor, x, feet_y, z));
		fflush(stderr);
	}
	if (height == NO_HEIGHT)
		return true;
	int32_t ceiling = GetCeiling(floor, x, feet_y, z);

	if (hands_y > height) {
		GetFloor(item->pos.x_pos, feet_y, item->pos.z_pos, &room_number);
		if (room_number == item->room_number)
			return true;
		floor = GetFloor(x, feet_y, z, &room_number);
		height = GetHeight(floor, x, feet_y, z);
		if (item->pos.y_pos > height)
			return true;
		ceiling = GetCeiling(floor, x, feet_y, z);
	}

	return feet_y <= ceiling;
}

// ENV_ITEM_EXTRA_IN_FRONT / _OVER / _UNDER / _AT_LEFT / _AT_RIGHT (1.3.0.7 0x100594c8; Paolone's source 23349): is an object
// of slot <extra> within 128 units, on each axis, of the point <distance> away in that direction - among the objects
// of the item's OWN room? The distance carries DENV_FLAG_FACE2FACE ($8000) / _FACE2BACK ($4000), which compare the two
// facings in steps of 22.5 degrees; IGNORE is 384 face to face. A rolling ball's origin is its centre: 512 off the height
// difference. The object found becomes the script's "found item". Returns its index, -1 for none.
static int32_t NGFindEnvItemExtra(ITEM_INFO *item, uint32_t condition, int16_t distance_for_env, uint16_t slot) {
	const uint16_t distance_word = (distance_for_env == -1) ? (0x180 | 0x8000) : (uint16_t)distance_for_env;
	const uint16_t facing_flags = distance_word & 0xc000;
	const int32_t distance = distance_word & 0x3fff;

	int32_t x = item->pos.x_pos, y = item->pos.y_pos, z = item->pos.z_pos;
	int32_t inc_x = 0, inc_z = 0;
	switch (condition) {
		case ENV_ITEM_EXTRA_IN_FRONT:
			NGCalculateIncrement(item->pos.y_rot, &inc_x, &inc_z, distance);
			break;
		case ENV_ITEM_EXTRA_OVER:
			y -= distance;
			break;
		case ENV_ITEM_EXTRA_UNDER:
			y += distance;
			break;
		case ENV_ITEM_EXTRA_AT_LEFT:
			NGCalculateIncrement((int16_t)(item->pos.y_rot - 0x4000), &inc_x, &inc_z, distance);
			break;
		case ENV_ITEM_EXTRA_AT_RIGHT:
			NGCalculateIncrement((int16_t)(item->pos.y_rot + 0x4000), &inc_x, &inc_z, distance);
			break;
	}
	x += inc_x;
	z += inc_z;

	for (int16_t item_number = room[item->room_number].item_number; item_number != NO_ITEM; item_number = items[item_number].next_item) {
		const ITEM_INFO *other = &items[item_number];
		if ((uint16_t)other->object_number != slot)
			continue;

		if (facing_flags) {
			// TRNG: the plain difference of the two steps, 0..15 - so an object facing step 0 (east) and Lara in step 15,
			// a hair to its left, are "15 apart" and never face to back, where the other three directions accept that
			// neighbour. Counted round the circle here (the port's ruling, log 1207; face to face, 7..9 of 16, is the
			// same either way).
			const int32_t step = (uint16_t)item->pos.y_rot >> 12;
			const int32_t other_step = (uint16_t)other->pos.y_rot >> 12;
			int32_t difference = abs(step - other_step);
			if (difference > 8)
				difference = 16 - difference;

			const bool face_to_face = (facing_flags & 0x8000) && difference >= 7;
			const bool face_to_back = (facing_flags & 0x4000) && difference <= 1;
			if (!face_to_face && !face_to_back)
				continue;
		}

		int32_t difference_y = abs(y - other->pos.y_pos);
		if (other->object_number == ROLLINGBALL)
			difference_y -= 512;

		if (abs(x - other->pos.x_pos) <= 128 && difference_y <= 128 && abs(z - other->pos.z_pos) <= 128)
			return item_number;
	}

	return -1;
}

// Does the sector an object stands in carry the monkey-swing mark? For Lara the engine keeps the answer in lara.CanMonkeySwing.
static bool NGEnvSectorHasMonkeySwing(const ITEM_INFO *item) {
	int16_t room_number = item->room_number;
	FLOOR_INFO *floor = GetFloor(item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, &room_number);
	GetHeight(floor, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos);
	const int16_t *data = trigger_index;
	if (!data)
		return false;
	while ((*data & 0x1F) == LAVA_TYPE || (*data & 0x1F) == CLIMB_TYPE) {
		if (*data & 0x8000)
			return false;
		data++;
	}
	return (*data & 0x1F) == MONKEY_TYPE;
}

// ENV_NO_BOX_* (1.3.0.7 0x100593bb, the box test 0x10037a78): is the sector <distance> away (IGNORE 1024) free of a grey box?
// A sector without a box (a wall) counts as boxed. BACK turns by 0x7fff, not 0x8000 - TRNG's, one step of the sine table.
static bool NGTestEnvNoBox(ITEM_INFO *item, uint32_t condition, int16_t distance_for_env) {
	const int16_t distance = (distance_for_env == -1) ? BLOCK_SIZE : distance_for_env;
	uint16_t orientation = (uint16_t)item->pos.y_rot;
	switch (condition) {
		case ENV_NO_BOX_AT_LEFT: orientation -= 0x4000; break;
		case ENV_NO_BOX_AT_RIGHT: orientation += 0x4000; break;
		case ENV_NO_BOX_BACK: orientation += 0x7fff; break;
	}

	int32_t inc_x, inc_z;
	NGCalculateIncrement((int16_t)orientation, &inc_x, &inc_z, distance);

	int16_t room_number = item->room_number;
	FLOOR_INFO *floor = GetFloor(item->pos.x_pos + inc_x, item->pos.y_pos, item->pos.z_pos + inc_z, &room_number);
	const int32_t box = floor->box;
	if (box == 0x7ff || box >= num_boxes)
		return false;
	return !((uint16_t)boxes[box].overlap_index & 0x8000);
}

// ENV_ROOM_IS (1.3.0.7 0x10058906). The number is the room AS THE AUTHOR BUILT IT - the level's table 0x8037 gives the room it
// became when empty room slots were closed up (-1: not in the level, never true) - or a ROOM_ constant below zero that
// asks for a kind of room. Until log 1207 the port compared the raw number with Lara's room and knew no constant: Magic Amulet
// of Bastet's level 2 asks for its room 215, which is room 136 of 168 there.
static bool NGTestEnvRoomIs(ITEM_INFO *item, int16_t wanted) {
	if (wanted >= 0) {
		if (wanted >= 0x200)
			return false;
		const int32_t room_number = ng_room_remap_count > 0 ? ng_room_remap_table[wanted].room_index : wanted;
		return item->room_number == room_number;
	}

	static const uint16_t kinds[] = {
		0x0001,   // -1 ROOM_WATER
		0x0004,   // -2 ROOM_QUICKSAND
		0x0010,   // -3 ROOM_DAMAGE
		0x1000,   // -4 ROOM_COLD
		0x0800,   // -5 ROOM_RAIN
		0x0400,   // -6 ROOM_SNOW
		0x0020,   // -7 ROOM_OUTSIDE
		0x0200,   // -8 ROOM_REFLEX
		0x0100,   // -9 ROOM_MIST
	};
	const int32_t kind = -wanted - 1;
	return kind < (int32_t)(sizeof(kinds) / sizeof(kinds[0])) && ((uint16_t)room[item->room_number].flags & kinds[kind]) != 0;
}

// The twelve conditions about moving SIDEWAYS while hanging or climbing (log 1208): ENV_HANG_LEFT_SPACE / _RIGHT_SPACE
// and ENV_CLIMB_LEFT_SPACE / _RIGHT_SPACE, "can she go on that way?", and ENV_HANG_ / ENV_CLIMB_ ... _IN_CORNER / _OUT_CORNER,
// "is there a corner that way she can go round?" (1.3.0.7 0x10058c3e .. 0x10059280, the same as Paolone's source 23099 -
// 23265). TRNG asks the routines that move her in play - CanLaraHangSideways, LaraTestClimbPos and the four
// LaraHang... / LaraClimb...CornerTest -, which change her while they look, and then puts her back.

// TRNG's RestoreLara (0x1005775d) puts back her position, facing, room, animation, states, speeds and lara.move_angle. The
// routines also change what it forgets, so that asking alone would empty her hands (gun_status), give a standing Lara the
// "falling" mark (gravity_status), turn her head, move the spot a corner turn on a ladder ends at (CornerX / CornerZ - CornerX
// is also the pushable she is about to grab) and, in the two left-hand ladder corners, leave LEFT and ACTION pressed for the
// rest of the frame. Here a question changes nothing: all of it is kept and put back.
struct NGEnvLaraKeeper {
	const ITEM_INFO item = *lara_item;
	const LARA_INFO info = lara;
	const COLL_INFO coll = mycoll;
	const int32_t keys = input;

	~NGEnvLaraKeeper() {
		*lara_item = item;
		lara = info;
		mycoll = coll;
		input = keys;
	}
};

// TRNG's SommaControllata (0x1005598c): a step along one axis that stops 16 units short of the sector's border.
static void NGEnvStepInSector(int32_t *coord, int32_t step) {
	int32_t inside = (*coord & (BLOCK_SIZE - 1)) + step;
	if (inside < 16)
		inside = 16;
	if (inside > BLOCK_SIZE - 1 - 16)
		inside = BLOCK_SIZE - 1 - 16;
	*coord = (*coord & ~(BLOCK_SIZE - 1)) | inside;
}

// PossibileHangMovimento (0x10057940): can a hanging Lara shuffle on from the point <distance> to her left or right, in her
// own sector? LaraHangTest's "not blocked" is taken for "yes" - and TRNG takes it for that in two cases where she cannot: when
// there is nothing to hold on to, or ACTION is up, and the routine lets her fall; and while she shuffles in a level with
// CUST_DISABLE_FORCING_ANIM_96, where its patch 0x63 makes the exe answer "not blocked" at a wall too (so its corner conditions
// could never be true there). Neither is room here (log 1208).
static bool NGEnvRoomToShuffle(uint16_t aligned_orient, bool right, int16_t distance) {
	const int32_t x = lara_item->pos.x_pos;
	const int32_t z = lara_item->pos.z_pos;
	if (distance) {
		const int32_t step = right ? distance : -distance;
		switch (aligned_orient) {
			case 0x0000: NGEnvStepInSector(&lara_item->pos.x_pos, step); break;
			case 0x4000: NGEnvStepInSector(&lara_item->pos.z_pos, -step); break;
			case 0x8000: NGEnvStepInSector(&lara_item->pos.x_pos, -step); break;
			case 0xc000: NGEnvStepInSector(&lara_item->pos.z_pos, step); break;
		}
	}

	MOD_LEVEL_LARA_INFO *level_lara = get_game_mod_level_lara_info(gfCurrentLevel);
	const bool option_63 = level_lara->disable_forcing_anim_96;
	level_lara->disable_forcing_anim_96 = false;
	lara_item->gravity_status = 0;
	const bool room_there = CanLaraHangSideways(lara_item, &mycoll, right ? 0x4000 : -0x4000) != 0;
	level_lara->disable_forcing_anim_96 = option_63;
	const bool let_go = lara_item->gravity_status;
	if (T4P_GETENV("T4P_DEBUG_ENV_ASK"))
		fprintf(stderr, "ENV_SIDEWAYS: hang %s %d: room %d let go %d\n", right ? "right" : "left", (int32_t)distance, (int32_t)room_there, (int32_t)let_go);

	lara_item->pos.x_pos = x;
	lara_item->pos.z_pos = z;
	return room_there && !let_go;
}

// PuoClimbLaterale (0x1005780a): is there ladder for her hands and feet <distance> beyond her left or right side? Nothing while
// she lets go of it. LaraTestClimbPos answers 1, 0 or -1, "for her hands only" - there the game lets her go on HANGING
// (LaraDoClimbLeftRight), so it is room, and no corner. TRNG takes the -1 for a bool: in an Animation= or MultEnvCondition= record
// it counts as "yes", and with ENV_NON_TRUE as "yes" too.
static bool NGEnvRoomToClimb(bool right, int16_t distance) {
	if (LaraCheckForLetGo(lara_item, &mycoll))
		return false;

	mycoll.old_frame_number = lara_item->frame_number;
	const int32_t side = right ? mycoll.radius + distance : -distance - mycoll.radius;
	lara.move_angle = lara_item->pos.y_rot + (right ? 0x4000 : -0x4000);
	int32_t shift;
	const int32_t ladder = LaraTestClimbPos(lara_item, mycoll.radius, side, -HALF_BLOCK_SIZE, HALF_BLOCK_SIZE, &shift);
	if (T4P_GETENV("T4P_DEBUG_ENV_ASK"))
		fprintf(stderr, "ENV_SIDEWAYS: climb %s %d: ladder %d\n", right ? "right" : "left", (int32_t)distance, ladder);
	return ladder != 0;
}

static bool NGTestEnvSideways(uint32_t condition, uint16_t aligned_orient, int16_t distance_for_env) {
	const bool climbing = condition >= ENV_CLIMB_LEFT_IN_CORNER;
	const bool right = condition == ENV_HANG_RIGHT_IN_CORNER || condition == ENV_HANG_RIGHT_OUT_CORNER ||
	                   condition == ENV_HANG_RIGHT_SPACE || condition == ENV_CLIMB_RIGHT_IN_CORNER ||
	                   condition == ENV_CLIMB_RIGHT_OUT_CORNER || condition == ENV_CLIMB_RIGHT_SPACE;
	const bool space = condition == ENV_HANG_LEFT_SPACE || condition == ENV_HANG_RIGHT_SPACE ||
	                   condition == ENV_CLIMB_LEFT_SPACE || condition == ENV_CLIMB_RIGHT_SPACE;
	const int16_t distance = distance_for_env == -1 ? (climbing ? 140 : 0) : distance_for_env;
	const NGEnvLaraKeeper keeper;

	if (!climbing) {
		const bool room_there = NGEnvRoomToShuffle(aligned_orient, right, distance);
		if (space)
			return room_there;
		if (room_there)
			return false;
		// From where she hangs, not from the point asked. LaraHangTest has put a shuffling Lara into the hanging
		// animation (96) that the two routines insist on.
		const int32_t corner = right ? LaraHangRightCornerTest(lara_item, &mycoll) : LaraHangLeftCornerTest(lara_item, &mycoll);
		return (condition == ENV_HANG_LEFT_IN_CORNER || condition == ENV_HANG_RIGHT_IN_CORNER) ? corner < 0 : corner > 0;
	}

	if (space)
		return NGEnvRoomToClimb(right, distance);

	// The corners are asked as if she climbed that way now: the keys down and the animation the routines insist on.
	input = (int32_t)(((uint32_t)input & 0xffff0000u) | IN_ACTION | (right ? IN_RIGHT : IN_LEFT));
	lara_item->anim_number = right ? 170 : 171;
	if (NGEnvRoomToClimb(right, distance))
		return false;
	const int32_t corner = right ? LaraClimbRightCornerTest(lara_item, &mycoll) : LaraClimbLeftCornerTest(lara_item, &mycoll);
	return (condition == ENV_CLIMB_LEFT_IN_CORNER || condition == ENV_CLIMB_RIGHT_IN_CORNER) ? corner < 0 : corner > 0;
}

TestEnvConditionTripletResult TestEnvConditionTriplet(NG_MULTI_ENV_TRIPLET* triplet, bool set_alignment_variables, int32_t item_index) {
	TestEnvConditionTripletResult result;

	if (triplet->env_condition == 0xffff) {
		result.is_valid = true;
		result.seek_item = -1;
		result.test_position_id = -1;

		return result;
	}

	// The ENV_POS_STRIP_* bits are tested TWICE in TRNG: for every condition by NGTestEnvPositionFlags above (strips of
	// 342 units, any state), and once more inside the condition 8 / 9 handler by NGTestEnvSectorStrip (bands of 100
	// units, monkey-swing states only; log 603). Log 603 found only the second and took the bits for a gate of 8 / 9
	// alone; Coyote Creek 2's "crawl to the lip of a hole and press JUMP" (condition 3 + STRIP_1) is gated by the
	// first: Lara in the third of the sector next to the edge she faces (log 1145).

	ITEM_INFO* current_item = lara_item;
	if (item_index >= 0) {
		current_item = T4PlusGetItemInfoForID(item_index);
		// Not an item, or one in no room (a pickup an enemy carries has room 255): most conditions probe from the room (log 1207).
		if (!current_item || current_item->room_number < 0 || current_item->room_number >= number_rooms) {
			result.is_valid = false;
			return result;
		}
	}

	// The position flags first, as TRNG's callers do (log 1145). A refusal is not inverted by ENV_NON_TRUE.
	if (!NGTestEnvPositionFlags(current_item, triplet->env_condition & 0xff80)) {
		result.is_valid = false;
		return result;
	}

	int32_t difference;
	uint16_t aligned_orient = NGGetAlignedOrient(current_item->pos.y_rot, true, &difference);

	uint16_t orientation = current_item->pos.y_rot;
	uint32_t coord_x = current_item->pos.x_pos;
	uint32_t coord_y = current_item->pos.y_pos;
	uint32_t coord_z = current_item->pos.z_pos;

	uint32_t env_condition_switch_value = triplet->env_condition & 0x7f;
	switch (env_condition_switch_value) {
		case 0: {
			// TRNG has no condition 0: its dispatcher sends it to the default, FALSE (1.3.0.7 0x10058b5b -> 0x1005a997;
			// TestEnvCondition's closing `return false`). A record's WHOLE environment word 0 means "no condition" and
			// is not tested at all - trng_animation.cpp, as TRNG's `if (pAnimazione->Environment)`. Code 0 WITH flags is
			// the position test alone, made "true" by ENV_NON_TRUE: Mists of Avalon level 15's corner moves (MultEnvCondition
			// 13 - 16, `$0180` / `$0280`). This read TRUE until log 1145, which turned those into "never".
			result.is_valid = false;
			break;
		}
		case ENV_NO_BLOCK_IN_FRONT:
		case ENV_NO_BLOCK_AT_RIGHT:
		case ENV_NO_BLOCK_AT_LEFT:
		case ENV_NO_BLOCK_BACK: {
			int16_t distance_test = (HALF_BLOCK_SIZE + CLICK_SIZE);
			if (triplet->distance_for_env != -1) {
				distance_test = triplet->distance_for_env;
			} else {
				distance_test = (HALF_BLOCK_SIZE + CLICK_SIZE);
			}

			int16_t room_num = current_item->room_number;
			FLOOR_INFO *floor_info = GetFloor(coord_x, coord_y, coord_z, &room_num);
			int32_t height = GetHeight(floor_info, coord_x, coord_y, coord_z);

			switch (env_condition_switch_value) {
				case ENV_NO_BLOCK_AT_RIGHT:
					orientation += 0x4000;
					break;
				case ENV_NO_BLOCK_AT_LEFT:
					orientation -= 0x4000;
					break;
				case ENV_NO_BLOCK_BACK:
					orientation += 0x8000;
					break;
			}

			int32_t inc_x;
			int32_t inc_z;
			NGCalculateIncrement(orientation, &inc_x, &inc_z, BLOCK_SIZE);

			coord_x += inc_x;
			coord_z += inc_z;

			floor_info = GetFloor(coord_x, coord_y, coord_z, &room_num);
			height = GetHeight(floor_info, coord_x, coord_y, coord_z);

			if (height == NO_HEIGHT) {
				result.is_valid = false;
				break;
			}

			if ((current_item->pos.y_pos - height) >= distance_test) {
				result.is_valid = false;
				break;
			}

			int32_t ceiling = GetCeiling(floor_info, coord_x, coord_y, coord_z);
			if ((current_item->pos.y_pos - distance_test) < ceiling) {
				result.is_valid = false;
				break;
			}

			result.is_valid = true;
			break;
		}
		case ENV_HOLE_FLOOR_IN_FRONT:
		case ENV_HOLE_FLOOR_AT_RIGHT:
		case ENV_HOLE_FLOOR_AT_LEFT:
		case ENV_HOLE_FLOOR_BACK: {
			int16_t distance_test = (HALF_BLOCK_SIZE + CLICK_SIZE);
			if (triplet->distance_for_env != -1) {
				distance_test = triplet->distance_for_env;
			}

			switch (env_condition_switch_value) {
				case ENV_HOLE_FLOOR_AT_RIGHT:
					orientation += 0x4000;
					break;
				case ENV_HOLE_FLOOR_AT_LEFT:
					orientation -= 0x4000;
					break;
				case ENV_HOLE_FLOOR_BACK:
					orientation += 0x8000;
					break;
			}

			int32_t inc_x;
			int32_t inc_z;
			NGCalculateIncrement(orientation, &inc_x, &inc_z, BLOCK_SIZE);

			coord_x += inc_x;
			coord_z += inc_z;

			int16_t room_num = current_item->room_number;

			FLOOR_INFO* floor_info = GetFloor(coord_x, coord_y, coord_z, &room_num);
			int32_t height = GetHeight(floor_info, coord_x, coord_y, coord_z);

			if (height == NO_HEIGHT) {
				result.is_valid = false;
				break;
			}

			if ((height - current_item->pos.y_pos) < distance_test) {
				result.is_valid = false;
				break;
			}

			int32_t ceiling = GetCeiling(floor_info, coord_x, coord_y, coord_z);
			if ((current_item->pos.y_pos - distance_test) < ceiling) {
				result.is_valid = false;
				break;
			}

			result.is_valid = true;
			break;
		}
		case ENV_CLIMB_WALL_IN_FRONT:
		case ENV_CLIMB_WALL_AT_RIGHT:
		case ENV_CLIMB_WALL_AT_LEFT:
		case ENV_CLIMB_WALL_BACK: {
			// Transcribed from Tomb_NextGeneration.dll 0x1005a72b - the four
			// directions share one body, entered at the offset that applies
			// their orientation shift.
			//
			// TRNG does not read the floordata here: it tests a global word it
			// caches from its own TestTriggers hooks (DLL 0x10081812 zeroes it
			// at the top of the routine, 0x100d5a2d stores the CLIMB trigger
			// word there when the sector has one). TestTriggers runs for Lara
			// every frame - swimming included - so that global is just "the
			// climb trigger of the sector the item is standing in", and
			// reading it live with GetClimbTrigger is the same value.
			int16_t distance_test = BLOCK_SIZE;
			if (triplet->distance_for_env != -1) {
				distance_test = triplet->distance_for_env;
			}

			// Unsigned, for the same reason ENV_SUPPORT_* below is: 0x8000 and
			// 0xC000 never match an int16_t after integral promotion.
			uint16_t orientation = aligned_orient;
			switch (env_condition_switch_value) {
				case ENV_CLIMB_WALL_AT_RIGHT:
					orientation += 0x4000;
					break;
				case ENV_CLIMB_WALL_AT_LEFT:
					orientation -= 0x4000;
					break;
				case ENV_CLIMB_WALL_BACK:
					orientation += 0x8000;
					break;
			}

			int16_t room_num = current_item->room_number;
			int16_t climb_flags = GetClimbTrigger(coord_x, coord_y, coord_z, room_num);

			// The climb bits are the same 0x100 << quadrant the engine's own
			// climb code uses. A non-orthogonal orientation matches none of
			// the four cases and TRNG skips the wall test entirely.
			uint16_t wanted_climb_bit = 0;
			switch (orientation) {
				case 0x0000:
					wanted_climb_bit = 0x100;
					break;
				case 0x4000:
					wanted_climb_bit = 0x200;
					break;
				case 0x8000:
					wanted_climb_bit = 0x400;
					break;
				case 0xc000:
					wanted_climb_bit = 0x800;
					break;
			}

			if (wanted_climb_bit != 0 && !(climb_flags & wanted_climb_bit)) {
				result.is_valid = false;
				break;
			}

			FLOOR_INFO *floor_info = GetFloor(coord_x, coord_y, coord_z, &room_num);
			int32_t height_here = GetHeight(floor_info, coord_x, coord_y, coord_z);

			int32_t inc_x;
			int32_t inc_z;
			NGCalculateIncrement(orientation, &inc_x, &inc_z, BLOCK_SIZE);

			coord_x += inc_x;
			coord_z += inc_z;

			floor_info = GetFloor(coord_x, coord_y, coord_z, &room_num);
			int32_t height_front = GetHeight(floor_info, coord_x, coord_y, coord_z);

			// Solid block in front: the wall is as tall as it gets.
			if (height_front == NO_HEIGHT) {
				result.is_valid = true;
				break;
			}

			// Otherwise the floor in front has to stand at least
			// distance_test above the one the item is on.
			result.is_valid = (height_here - height_front) >= distance_test;
			break;
		}
		case ENV_HOLE_IN_FRONT_CEILING_CLIMB:
		case ENV_HOLE_BACK_CEILING_CLIMB: {
			// "Monkey swinging, and the ceiling in front (8) / behind (9) steps
			// UP onto a climbable wall Lara can transfer to." Transcribed
			// instruction for instruction from Tomb_NextGeneration.dll
			// 0x1005a471 - entry 7 of the byte map at 0x1005aa9b into the dword
			// table at 0x1005aa33 (the map is indexed by condition-1, and both
			// 8 and 9 map to this one handler; the DLL tells them apart by the
			// condition code itself, `cmp eax,9` at 0x1005a544).
			//
			if (current_item == lara_item && !NGTestEnvSectorStrip(coord_x, coord_z, triplet->env_condition, aligned_orient)) {
				result.is_valid = false;
				break;
			}

			// (E) is the MINIMUM STEP UP of the ceiling, in world units.
			// IGNORE means 0x100 - one click.
			int16_t distance_test = 0x100;
			if (triplet->distance_for_env != -1) {
				distance_test = triplet->distance_for_env;
			}

			// Unsigned for the same reason ENV_CLIMB_WALL_* above is: 0x8000
			// and 0xC000 never match an int16_t after integral promotion.
			uint16_t orientation = aligned_orient;
			if (env_condition_switch_value == ENV_HOLE_BACK_CEILING_CLIMB) {
				orientation += 0x8000;
			}

			int16_t room_num = current_item->room_number;
			FLOOR_INFO* floor_info = GetFloor(coord_x, coord_y, coord_z, &room_num);
			GetHeight(floor_info, coord_x, coord_y, coord_z);
			int32_t ceiling_here = GetCeiling(floor_info, coord_x, coord_y, coord_z);

			int32_t inc_x;
			int32_t inc_z;
			NGCalculateIncrement(orientation, &inc_x, &inc_z, BLOCK_SIZE);

			coord_x += inc_x;
			coord_z += inc_z;

			floor_info = GetFloor(coord_x, coord_y, coord_z, &room_num);
			int32_t height_front = GetHeight(floor_info, coord_x, coord_y, coord_z);

			// A solid block in front has no ceiling to transfer onto. Note this
			// is the OPPOSITE of ENV_CLIMB_WALL_*, where a solid block is the
			// best possible answer.
			if (height_front == NO_HEIGHT) {
				result.is_valid = false;
				break;
			}

			int32_t ceiling_front = GetCeiling(floor_info, coord_x, coord_y, coord_z);

			// The ceiling of the sector in front has to stand at least
			// distance_test HIGHER than the one Lara is hanging from - that is
			// the "hole" the condition is named for.
			if ((ceiling_here - ceiling_front) < distance_test) {
				result.is_valid = false;
				break;
			}

			int16_t climb_flags = GetClimbTrigger(coord_x, coord_y, coord_z, room_num);
			if (climb_flags == 0) {
				result.is_valid = false;
				break;
			}

			// Note the quadrant->bit map is rotated by 180 degrees from the one
			// ENV_CLIMB_WALL_IN_FRONT uses, and the DLL tests for EQUALITY
			// after masking, so exactly that one climb bit may be set. The wall
			// wanted is the one on the NEAR side of the sector in front, i.e.
			// the one Lara ends up facing once she has turned around - which is
			// what the move this condition gates actually looks like.
			climb_flags &= 0xf00;
			switch (orientation) {
				case 0x0000:
					result.is_valid = (climb_flags == 0x400);
					break;
				case 0x4000:
					result.is_valid = (climb_flags == 0x800);
					break;
				case 0x8000:
					result.is_valid = (climb_flags == 0x100);
					break;
				case 0xc000:
					result.is_valid = (climb_flags == 0x200);
					break;
				default:
					result.is_valid = false;
					break;
			}
			break;
		}
		case ENV_MONKEY_CEILING: {
			// "There is a monkey ceiling above." Transcribed from
			// Tomb_NextGeneration.dll @0x1005a1d8 (case 3 of the 1..0x46 env
			// dispatcher at 0x10058b6f; the table's base/stride are anchored by
			// conditions 1/10/11/15 all landing on one handler - the four
			// ENV_NO_BLOCK_* - and 3/12/13/14 on another, the four
			// ENV_HOLE_FLOOR_*, exactly as this file groups them).
			//
			// The DLL does two things, and BOTH are needed:
			//   mov  eax,[glob+0x8c] ; cl = byte [eax]; and ecx,0x40 ; je fail
			// which is `lara.CanMonkeySwing` - bit 0x40 of the LARA_INFO
			// bitfield word (see global/types.h, and traps.cpp's rolling-ball
			// save/restore of that same word). TestTriggers sets it for the
			// sector Lara stands on, so it means "the sector overhead is a
			// monkey-swing sector", not "she is hanging from one".
			//
			// Then a DISTANCE BAND, and the (E) field packs BOTH ends into one
			// word as CLICKS: high byte = max, low byte = min, each scaled by
			// 256. IGNORE means 0x704, i.e. 4..7 clicks (1024..1792).
			//   and ecx,0xff00        -> max = param & 0xff00
			//   and edx,0xff; shl 8   -> min = (param & 0xff) << 8
			//   d = y - ceiling ; jl min -> fail ; jg max -> fail
			// Mists of Avalon's chimney climb (level 2, ANIM 446, keys
			// UP+ACTION out of anim 164) passes 1027 = 0x0403 = 3..4 clicks.
			int32_t monkey_param = (triplet->distance_for_env != -1) ? (uint16_t)triplet->distance_for_env : 0x704;
			int32_t monkey_max = monkey_param & 0xff00;
			int32_t monkey_min = (monkey_param & 0xff) << 8;

			// Of a creature: its own sector (TRNG reads Lara's flag there too - log 1209).
			if (current_item == lara_item ? !lara.CanMonkeySwing : !NGEnvSectorHasMonkeySwing(current_item)) {
				result.is_valid = false;
				break;
			}

			int16_t monkey_room = current_item->room_number;
			FLOOR_INFO* monkey_floor = GetFloor(coord_x, coord_y, coord_z, &monkey_room);
			int32_t monkey_ceiling = GetCeiling(monkey_floor, coord_x, coord_y, coord_z);
			int32_t monkey_distance = (int32_t)coord_y - monkey_ceiling;

			result.is_valid = (monkey_distance >= monkey_min && monkey_distance <= monkey_max);
			break;
		}
		case ENV_UNDERWATER: {
			// DLL 0x10058314 / 0x10058334 / 0x10058354: all three read the
			// same engine word and compare it against 1 / 2 / 0, which is
			// lara.water_status (LW_UNDERWATER / LW_SURFACE / LW_ABOVE_WATER).
			result.is_valid = (lara.water_status == LW_UNDERWATER);
			break;
		}
		case ENV_FLOATING: {
			result.is_valid = (lara.water_status == LW_SURFACE);
			break;
		}
		case ENV_ONLAND: {
			result.is_valid = (lara.water_status == LW_ABOVE_WATER);
			break;
		}
		case ENV_MULT_CONDITION: {
			NG_MULTI_ENV_CONDITION* multi_env_cond = &current_multi_env_conditions[triplet->distance_for_env];
			// Not sure if this is correct.
			if (multi_env_cond->env_condition_triplet_count > 0) {
				result.is_valid = true;
			}

			for (int32_t i = 0; i < multi_env_cond->env_condition_triplet_count; i++) {
				TestEnvConditionTripletResult sub_result = TestEnvConditionTriplet(&multi_env_cond->env_condition_triplet_array[i], set_alignment_variables, item_index);

				// T4P_DEBUG_ENV_TRACE=1 - one line per triplet of a
				// MultiEnvCondition with its verdict. A keeper: an Animation=
				// record that refuses to fire reports nothing at all when the
				// gate is a condition that is implemented but FALSE, and the
				// AND loop short-circuits, so the log cannot even tell you how
				// far it got. This names the exact triplet. It found the
				// TriggerGroup leg of TRBiohazard's pool-ladder condition in
				// one run, after the two obvious legs had both been cleared.
				if (T4P_GETENV("T4P_DEBUG_ENV_TRACE")) {
					fprintf(stderr, "ENVTRACE: multi=%d triplet %d/%d env=%#06x dist=%d extra=%#06x -> %d\n",
					        (int32_t)triplet->distance_for_env, i,
					        (int32_t)multi_env_cond->env_condition_triplet_count,
					        (uint32_t)multi_env_cond->env_condition_triplet_array[i].env_condition,
					        (int32_t)multi_env_cond->env_condition_triplet_array[i].distance_for_env,
					        (uint32_t)multi_env_cond->env_condition_triplet_array[i].extra,
					        (int32_t)sub_result.is_valid);
					fflush(stderr);
				}

				if (!sub_result.is_valid) {
					result.is_valid = false;
					break;
				} else {
					if (set_alignment_variables) {
						// This is probably incorrect. Investigate behaviour...
						if (result.seek_item == -1) {
							result.seek_item = sub_result.seek_item;
						}
						if (result.test_position_id == -1) {
							result.test_position_id = sub_result.test_position_id;
						}
					}
				}
			}
			break;
		}
		case ENV_DISTANCE_CEILING: {
			// A LOCAL copy of the room. GetFloor writes the
			// room it resolves through this pointer, and writing it straight
			// into lara_item->room_number re-rooms Lara WITHOUT unlinking her
			// from her old room's item list - the next ItemNewRoom then finds
			// her in neither list, pushes her onto a list she is already on,
			// and PrintObjects walks that cycle forever. Coyote Creek 2's
			// hang -> back-jump (Animation= 475, MultEnvCondition 1) froze the
			// game on exactly this at a hang spot whose position resolves to
			// the room above (log 592).
			const int16_t distance = triplet->distance_for_env != -1 ? triplet->distance_for_env : 0x300;   // 0x10059285
			int16_t room_num = current_item->room_number;
			FLOOR_INFO *floor = GetFloor(coord_x, coord_y, coord_z, &room_num);
			const int32_t ceiling = GetCeiling(floor, coord_x, coord_y, coord_z);
			result.is_valid = (current_item->pos.y_pos - ceiling) >= distance;
			break;
		}
		case ENV_DISTANCE_FLOOR: {
			// 0x1005931f: the item's own floor height (ITEM_INFO.floor, what its collision last found under it), not a new
			// probe, and nothing special for a wall or a pit. The port probed again and called NO_HEIGHT "infinitely far"
			// until log 1207.
			const int16_t distance = triplet->distance_for_env != -1 ? triplet->distance_for_env : 0x100;
			result.is_valid = (current_item->floor - current_item->pos.y_pos) >= distance;
			break;
		}
		case ENV_DISTANCE_NORTH_WALL:
		case ENV_DISTANCE_SOUTH_WALL:
		case ENV_DISTANCE_EAST_WALL:
		case ENV_DISTANCE_WEST_WALL: {
			// Transcribed from Tomb_NextGeneration.dll 0x10059c6f (the four
			// share one body; direction table at 0x1005ab1d).
			//
			// Two things here were wrong before, and the first is what kept
			// TRBiohazard's second pool ladder unusable:
			//
			// 1. A SOLID WALL COUNTS. GetHeight returns NO_HEIGHT for a wall,
			//    and the DLL returns TRUE on it (`cmp eax, 0xffff8100; jne`
			//    -> `mov al, 1`). We returned false, so the one thing the
			//    condition is named after never satisfied it. Only a floor
			//    higher than the item also counts, which is the second test.
			//
			// 2. The AXES ARE NOT THE OBVIOUS ONES. North/south step X,
			//    east/west step Z - the opposite of the usual TR convention.
			//    The manual only ever gives these conditions a compass NAME,
			//    and a name is not evidence; the jump table is. (It makes no
			//    difference to this level, which ORs all four at the same
			//    distance, but a level that uses one direction would land on
			//    the wrong axis.)
			int16_t distance_test = BLOCK_SIZE;
			if (triplet->distance_for_env != -1) {
				distance_test = triplet->distance_for_env;
			}

			int32_t probe_x = coord_x;
			int32_t probe_z = coord_z;

			switch (env_condition_switch_value) {
				case ENV_DISTANCE_NORTH_WALL:
					probe_x -= distance_test;
					break;
				case ENV_DISTANCE_SOUTH_WALL:
					probe_x += distance_test;
					break;
				case ENV_DISTANCE_EAST_WALL:
					probe_z += distance_test;
					break;
				case ENV_DISTANCE_WEST_WALL:
					probe_z -= distance_test;
					break;
			}

			int16_t probe_room = current_item->room_number;
			FLOOR_INFO *floor_info = GetFloor(probe_x, coord_y, probe_z, &probe_room);
			int32_t height = GetHeight(floor_info, probe_x, coord_y, probe_z);

			if (height == NO_HEIGHT) {
				result.is_valid = true;
			} else {
				result.is_valid = (height < (int32_t)coord_y);
			}

			break;
		}
		case ENV_MULT_OR_CONDITION: {
			result.is_valid = false;

			NG_MULTI_ENV_CONDITION* multi_env_cond = &current_multi_env_conditions[triplet->distance_for_env];
			for (int32_t i = 0; i < multi_env_cond->env_condition_triplet_count; i++) {
				TestEnvConditionTripletResult sub_result = TestEnvConditionTriplet(&multi_env_cond->env_condition_triplet_array[i], set_alignment_variables, item_index);

				// The first true one ends the list (1.3.0.7 0x10056304; `if (TestOr==true && Esito==true) break;`): what stands
				// behind it - a TriggerGroup, a search for an object - is not run. Until log 1209 the whole list was, and
				// the place to align to was taken from a condition that had FAILED. No installed record has such a list.
				if (sub_result.is_valid) {
					result.is_valid = true;
					result.seek_item = sub_result.seek_item;
					result.test_position_id = sub_result.test_position_id;
					break;
				}
			}
			break;
		}
		case ENV_FRAME_NUMBER: {
			if ((current_item->frame_number - anims[current_item->anim_number].frame_base) == triplet->distance_for_env) {
				result.is_valid = true;
			} else {
				result.is_valid = false;
			}
			break;
		}
		// Codes 48 and 72, missing until log 1191 - every record that needs one was false, with an "Unimplemented
		// environment condition" line nobody read (log 1179's Gardens of Ash test printed fifteen). 46 records in Shadow
		// of Darkness, Another Bloody Christmas and the Louvre; 62 in thirteen Beyond the Basics games and the Louvre
		// (UP during frames 0..4 of animation 71 starts 246; the Louvre's frames 23..27 of 151). TestEnvCondition, 1.3.0.7
		// dispatcher 0x1005829f; Shadow of Darkness's build has the same bytes; Paolone's source 22897.
		case ENV_ANIM_COMPLETE: {
			// 0x100584c5: the object's frame is its animation's last.
			result.is_valid = current_item->frame_number == anims[current_item->anim_number].frame_end;
			break;
		}
		case ENV_FRAME_RANGE: {
			// 0x10058587: frame within the animation, low byte of the distance <= it <= high byte (unsigned 16 bits).
			const uint16_t frame = (uint16_t)(current_item->frame_number - anims[current_item->anim_number].frame_base);
			const uint16_t min_frame = (uint16_t)(triplet->distance_for_env & 0xff);
			const uint16_t max_frame = (uint16_t)((triplet->distance_for_env >> 8) & 0xff);
			result.is_valid = frame >= min_frame && frame <= max_frame;
			break;
		}
		case ENV_FREE_HANDS: {
			// 0x100582ca: the hand state is 0. A flare in the hand leaves it 0 (the manual's remark); LG_FLARE is only the second
			// in which she picks one up or draws it, and that is "busy" to TRNG (log 1207).
			result.is_valid = lara.gun_status == LG_NO_ARMS;
			break;
		}
		case ENV_PLAYER_IS_SLEEPING: {
			result.is_valid = NGIsPlayerSleeping(triplet->distance_for_env);
			if (T4P_GETENV("T4P_DEBUG_STANDBY_TRACE")) {
				fprintf(stderr, "STANDBY_TRACE: ENV_PLAYER_IS_SLEEPING queried -> %d (idle %u, param %d, keys disabled 0x%x)\n",
				        result.is_valid, NGStandbyIdleFrames(), (int32_t)triplet->distance_for_env, NGGetDisabledInput());
				fflush(stderr);
			}
			break;
		}
		case ENV_PLAYER_WOKE_UP: {
			result.is_valid = NGDidPlayerJustWakeUp();
			if (T4P_GETENV("T4P_DEBUG_STANDBY_TRACE")) {
				fprintf(stderr, "STANDBY_TRACE: ENV_PLAYER_WOKE_UP queried -> %d\n", result.is_valid);
				fflush(stderr);
			}
			break;
		}
		case ENV_ROOM_IS: {
			result.is_valid = NGTestEnvRoomIs(current_item, triplet->distance_for_env);
			break;
		}
		case ENV_SUPPORT_IN_FRONT_WALL:
		case ENV_SUPPORT_IN_RIGHT_WALL:
		case ENV_SUPPORT_IN_LEFT_WALL:
		case ENV_SUPPORT_IN_BACK_WALL:
		case ENV_WALL_HOLE_IN_FRONT: {
			int16_t current_distance;
			if (triplet->distance_for_env != -1) {
				current_distance = triplet->distance_for_env;
			} else {
				current_distance = 0x2174;
			}

			// Orientation must stay unsigned: 0x8000/0xC000 never match an
			// int16_t after integral promotion, which silently disabled this
			// whole condition when facing -Z or -X.
			uint16_t orientation = aligned_orient;
			switch (env_condition_switch_value) {   // the code without its flags: ENV_NON_TRUE used to hide it (log 1207)
				case ENV_SUPPORT_IN_RIGHT_WALL:
					orientation += 0x4000;
					break;
				case ENV_SUPPORT_IN_LEFT_WALL:
					orientation -= 0x4000;
					break;
				case ENV_SUPPORT_IN_BACK_WALL:
					orientation += 0x8000;
					break;
			}

			switch (orientation) {
				case 0x8000:
					coord_z -= BLOCK_SIZE;
					break;
				case 0x0000:
					coord_z += BLOCK_SIZE;
					break;
				case 0xC000:
					coord_x -= BLOCK_SIZE;
					break;
				case 0x4000:
					coord_x += BLOCK_SIZE;
					break;
			}

			int16_t room_num = current_item->room_number;
			int32_t current_lara_y = current_item->pos.y_pos;

			// Distance is nibble-encoded: min/max support height above Lara
			// (in clicks) and required free space above the support.
			int32_t min_height = (current_distance & 0x000f) << 8;
			int32_t max_Height = (current_distance & 0x00f0) << 4;
			int32_t space_height = (current_distance & 0x0f00);
			int32_t space_height_max = (current_distance & 0xf000) >> 4;

			min_height = current_lara_y - min_height;
			max_Height = current_lara_y - max_Height;

			FLOOR_INFO *floor_info = GetFloor(coord_x, min_height, coord_z, &room_num);
			int32_t height = GetHeight(floor_info, coord_x, min_height, coord_z);

			if (height == NO_HEIGHT) {
				result.is_valid = false;
				break;
			}

			if (min_height < (height - 0x80) && room_num == current_item->room_number) {
				// The probed column's floor is well below the support level;
				// the support may be in the room above Lara's ceiling portal.
				room_num = current_item->room_number;
				floor_info = GetFloor(current_item->pos.x_pos, current_item->pos.y_pos, current_item->pos.z_pos, &room_num);

				if (floor_info->sky_room == 255) {
					result.is_valid = false;
					break;
				}

				room_num = floor_info->sky_room;
				floor_info = GetFloor(coord_x, min_height, coord_z, &room_num);
				height = GetHeight(floor_info, coord_x, min_height, coord_z);

				if (height == NO_HEIGHT) {
					result.is_valid = false;
					break;
				}
			}

			// Support too far below the requested band.
			if (height > (min_height + 0xe0)) {
				result.is_valid = false;
				break;
			}

			// Support too far above the requested band. 0xe0 as below, in every build the games ship (1.3.0.7 0x10059b90,
			// Requiem's 0x10050af6, 1.2.2.6 0x10046943); the port had 0x80 (log 1207).
			if (height < (max_Height - 0xe0)) {
				result.is_valid = false;
				break;
			}


			int32_t ceiling = GetCeiling(floor_info, coord_x, min_height, coord_z);
			int32_t current_hole_height = height - ceiling;

			if (env_condition_switch_value == ENV_WALL_HOLE_IN_FRONT) {
				if (current_hole_height < space_height ||
				        current_hole_height > space_height_max) {
					result.is_valid = false;
					break;
				}
			} else {
				if (current_hole_height < space_height) {
					result.is_valid = false;
					break;
				}
			}

			room_num = current_item->room_number;
			floor_info = GetFloor(current_item->pos.x_pos, current_item->pos.y_pos, current_item->pos.z_pos, &room_num);
			ceiling = GetCeiling(floor_info, current_item->pos.x_pos, current_item->pos.y_pos, current_item->pos.z_pos);

			if ((height - ceiling) >= space_height) {
				result.is_valid = true;
			} else {
				result.is_valid = false;
			}

			break;
		}
		case ENV_ITEM_TEST_POSITION: {
			ITEM_INFO *item = NULL;
			int16_t item_number;

			result.is_valid = false;
			{
				// TPOS_TEST_ITEM_INDEX: "Slot Moveable" is an NGLE item index, and
				// that item is tested wherever it is - not only in Lara's room
				// (TRBiohazard's one TestPosition carries it).
				const int32_t test_position_id = triplet->distance_for_env;
				NG_TEST_POSITION &test_position = current_test_positions[test_position_id];
				if (test_position.flags != 0xffff && (test_position.flags & TPOS_TEST_ITEM_INDEX)) {
					item = T4PlusGetItemInfoForID(test_position.moveable_slot);
					if (item && NGTestLaraPosition(&test_position, item, lara_item)) {
						result.is_valid = true;
						result.seek_item = (int16_t)(item - items);
						result.test_position_id = test_position_id;
						NGStoreItemIndexConditional(result.seek_item);   // at once, as below
					}
					break;
				}
			}
			for (item_number = room[lara_item->room_number].item_number; item_number != NO_ITEM; item_number = item->next_item) {
				item = T4PlusGetItemInfoForID(item_number);
				int32_t test_position_id = triplet->distance_for_env;

				NG_TEST_POSITION &test_position = current_test_positions[test_position_id];

				if (NGTestLaraPosition(&test_position, item, lara_item) == true) {
					// The first one found, as TRNG (0x10058762); the port went on to the last until log 1207.
					result.is_valid = true;
					result.seek_item = item_number;
					result.test_position_id = test_position_id;
					// TestPosizione itself notes the object it has found (0x10057f24) - whether or not the record's other
					// conditions hold too, and the last one found stays. Until log 1253 only an animation record that
					// held as a whole did, with its first.
					NGStoreItemIndexConditional(item_number);
					break;
				}
			}
			break;
		}
		case ENV_CONDITION_TRIGGER_GROUP: {
			result.is_valid = NGTriggerGroupFunction(triplet->distance_for_env, TRIGGER_GROUP_EXECUTION_MULTIPLE);

			break;
		}
		case ENV_LARA_IN_MICRO_STRIP: {
			result.is_valid = false;

			int32_t min_distance = triplet->distance_for_env & 0xff;
			int32_t max_distance = triplet->distance_for_env >> 8;
			max_distance &= 0xff;
			coord_x = current_item->pos.x_pos & 0x3ff;
			coord_z = current_item->pos.z_pos & 0x3ff;
			int32_t GapX = coord_x >> 5;
			int32_t GapZ = coord_z >> 5;

			orientation = NGGetAlignedOrient(current_item->pos.y_rot, true, &difference);
			int32_t strip = 0;

			switch (orientation) {
				case 0x0000:
					strip = ((QUARTER_CLICK_SIZE / 2) - 1) - GapZ;
					break;
				case 0x8000:
					strip = GapZ;
					break;
				case 0x4000:
					strip = ((QUARTER_CLICK_SIZE / 2) - 1) - GapX;
					break;
				case 0xC000:
					strip = GapX;
					break;
			}
			if (strip >= min_distance && strip <= max_distance)
				result.is_valid = true;

			break;
		}
		// The nineteen that need no more than the object's own state or a probe or two (log 1207; TestEnvCondition, 1.3.0.7's two
		// dispatchers 0x100582a8 and 0x10058b4b, Paolone's source the same). No installed script uses one.
		case ENV_HANG_WITH_FEET: {
			result.is_valid = NGTestEnvHangWithFeet(current_item, triplet->distance_for_env != -1 ? triplet->distance_for_env : 0x300);
			break;
		}
		case ENV_ITEM_EXTRA_IN_FRONT:
		case ENV_ITEM_EXTRA_OVER:
		case ENV_ITEM_EXTRA_UNDER:
		case ENV_ITEM_EXTRA_AT_LEFT:
		case ENV_ITEM_EXTRA_AT_RIGHT: {
			const int32_t found = NGFindEnvItemExtra(current_item, env_condition_switch_value, triplet->distance_for_env, triplet->extra);
			result.is_valid = found >= 0;
			if (found >= 0)
				NGStoreItemIndexConditional((int16_t)found);   // 0x1036c19a, at once - whatever the record's other conditions say
			break;
		}
		case ENV_VERTICAL_ORIENT: {
			// 0x10058629: the tilt in sixteenths of a turn, low byte of the distance <= it <= high byte, round past 0 when
			// the low byte is the greater.
			const int32_t tilt = ((uint16_t)current_item->pos.x_rot & 0xf000) >> 12;
			const int32_t min_tilt = triplet->distance_for_env & 0xff;
			const int32_t max_tilt = triplet->distance_for_env >> 8;
			if (min_tilt <= max_tilt)
				result.is_valid = tilt >= min_tilt && tilt <= max_tilt;
			else
				result.is_valid = tilt >= min_tilt || tilt <= max_tilt;
			break;
		}
		case ENV_ON_VEHICLE: {
			// 0x100583b3: Lara rides a vehicle of slot <extra>.
			const ITEM_INFO *vehicle = lara.vehicle != NO_ITEM ? T4PlusGetItemInfoForID(lara.vehicle) : NULL;
			result.is_valid = vehicle && (uint16_t)vehicle->object_number == triplet->extra;
			break;
		}
		case ENV_IS_STILL: {
			result.is_valid = current_item->speed == 0 && current_item->fallspeed == 0;   // 0x100582ea
			break;
		}
		case ENV_FLYING_UP: {
			result.is_valid = current_item->gravity_status && current_item->fallspeed < 0;   // 0x10058459
			break;
		}
		case ENV_FLYING_DOWN: {
			result.is_valid = current_item->gravity_status && current_item->fallspeed > 0;   // 0x1005848f
			break;
		}
		case ENV_IN_LEFT_SIDE_SECTOR:
		case ENV_IN_RIGHT_SIDE_SECTOR: {
			// 0x10058b76: the point <distance> (IGNORE 128) to that side lies in another sector. By the raw facing, not the
			// aligned one.
			const int16_t distance = triplet->distance_for_env != -1 ? triplet->distance_for_env : 128;
			const int16_t side = (int16_t)(orientation + (env_condition_switch_value == ENV_IN_LEFT_SIDE_SECTOR ? -0x4000 : 0x4000));
			int32_t inc_x, inc_z;
			NGCalculateIncrement(side, &inc_x, &inc_z, distance);
			const int32_t x = current_item->pos.x_pos, z = current_item->pos.z_pos;
			result.is_valid = ((x + inc_x) & ~0x3ff) != (x & ~0x3ff) || ((z + inc_z) & ~0x3ff) != (z & ~0x3ff);
			break;
		}
		case ENV_HOLD_EXTRA_ITEM_IN_HANDS: {
			result.is_valid = NGIsLaraHolding(triplet->extra);   // 0x10058373, a HOLD_ constant - as condition 35
			break;
		}
		case ENV_NO_BOX_IN_FRONT:
		case ENV_NO_BOX_AT_LEFT:
		case ENV_NO_BOX_AT_RIGHT:
		case ENV_NO_BOX_BACK: {
			result.is_valid = NGTestEnvNoBox(current_item, env_condition_switch_value, triplet->distance_for_env);
			break;
		}
		case ENV_HANG_LEFT_IN_CORNER:
		case ENV_HANG_LEFT_OUT_CORNER:
		case ENV_HANG_RIGHT_IN_CORNER:
		case ENV_HANG_RIGHT_OUT_CORNER:
		case ENV_HANG_LEFT_SPACE:
		case ENV_HANG_RIGHT_SPACE:
		case ENV_CLIMB_LEFT_IN_CORNER:
		case ENV_CLIMB_LEFT_OUT_CORNER:
		case ENV_CLIMB_RIGHT_IN_CORNER:
		case ENV_CLIMB_RIGHT_OUT_CORNER:
		case ENV_CLIMB_LEFT_SPACE:
		case ENV_CLIMB_RIGHT_SPACE: {
			// Asked of an enemy, or of another object, they are false.
			result.is_valid = current_item == lara_item && NGTestEnvSideways(env_condition_switch_value, aligned_orient, triplet->distance_for_env);
			break;
		}
		case ENV_ENEMY_SEE_LARA: {
			// 0x10059363: the view in degrees, 182 units each, halved; 0 looks all round.
			result.is_valid = NGItemCanSeeLara(current_item, (int16_t)((uint16_t)(182 * triplet->distance_for_env) >> 1));
			break;
		}
		default: {
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "TestEnvConditionTriplet: Unimplemented environment condition: %u!", env_condition_switch_value);
			result.is_valid = false;

			break;
		}
	}

	if (triplet->env_condition & ENV_NON_TRUE) {
		result.is_valid = !result.is_valid;
	}

	return result;
}

bool TestMultiEnvCondition(int32_t multi_env_condition_id, bool evaluate_as_or, int32_t item_index) {
	bool is_valid;
	if (evaluate_as_or)
		is_valid = false;
	else
		is_valid = true;

	if (multi_env_condition_id < 0 || multi_env_condition_id >= MAX_NG_MULTI_ENV_CONDITIONS) {
		NGLog(NG_LOG_TYPE_ERROR, "TestMultiEnvCondition: id %d is past the table (%d)", multi_env_condition_id, MAX_NG_MULTI_ENV_CONDITIONS);
		return false;
	}

	NG_MULTI_ENV_CONDITION* multi_env_cond = &current_multi_env_conditions[multi_env_condition_id];
	for (int32_t i = 0; i < multi_env_cond->env_condition_triplet_count; i++) {
		TestEnvConditionTripletResult sub_result = TestEnvConditionTriplet(&multi_env_cond->env_condition_triplet_array[i], false, item_index);

		if (evaluate_as_or) {
			if (sub_result.is_valid) {
				is_valid = true;
				break;
			}
		} else {
			if (!sub_result.is_valid) {
				is_valid = false;
				break;
			}
		}
	}
	return is_valid;
}
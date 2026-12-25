#include "../../tomb4/pch.h"

#include "t4plus_mirror.h"
#include "../../game/control.h"
#include "../../game/delstuff.h"
#include "../../game/draw.h"
#include "../../game/lara.h"
#include "../../game/trng/trng.h"
#include "../../game/trng/trng_script_parser.h"
#include "../../game/trng/trng_flep_patches.h"

static_assert(MAX_MIRROR_ANIMATINGS == MAX_NG_MIRROR_ANIMATINGS,
              "the mirror's animating array must hold everything the parser stores");

int32_t t4p_mirror_count = 0;
T4PlusMirrorInfo t4p_mirror_info[MAX_MIRRORS];

int32_t t4p_script_mirror_index = -1;

static uint16_t rooms_off[T4P_MAX_ROOMS_OFF];
static int32_t rooms_off_count = 0;

// The light of Lara's double in each T4_MIR_DOUBLE mirror, as it stands in lara_item->il while the double is drawn
// (its two list pointers point there). Made at the first draw.
static ITEM_LIGHT* double_light[MAX_MIRRORS];
static ITEM_LIGHT own_light;
static int16_t own_room;

void T4PMoveScriptMirror(int32_t room, int32_t pivot_point) {
	if (t4p_script_mirror_index < 0 || t4p_script_mirror_index >= t4p_mirror_count)
		return;
	t4p_mirror_info[t4p_script_mirror_index].mirror_room = (uint32_t)room;   // -1: matches no room
	t4p_mirror_info[t4p_script_mirror_index].front_room = (uint32_t)room;
	t4p_mirror_info[t4p_script_mirror_index].pivot_point = pivot_point;
}

void T4PResetMirrors() {
	t4p_mirror_count = 0;
	t4p_script_mirror_index = -1;
	rooms_off_count = 0;
	memset(t4p_mirror_info, 0, sizeof(t4p_mirror_info));
	for (int32_t i = 0; i < MAX_MIRRORS; i++) {
		free(double_light[i]);
		double_light[i] = NULL;
	}
}

void T4PInsertMirror(int32_t mirror_room, int32_t pivot_point, T4PlusMirrorDirection direction) {
	if (t4p_mirror_count >= MAX_MIRRORS) {
		platform_fatal_error("MAX_MIRRORS overflow.");
		return;
	}

	t4p_mirror_info[t4p_mirror_count].mirror_room = mirror_room;
	t4p_mirror_info[t4p_mirror_count].front_room = mirror_room;
	t4p_mirror_info[t4p_mirror_count].pivot_point = pivot_point;
	t4p_mirror_info[t4p_mirror_count].direction = direction;
	t4p_mirror_info[t4p_mirror_count].hidden_room = -1;
	t4p_mirror_info[t4p_mirror_count].animating_count = 0;

	t4p_mirror_count++;
}

PHD_VECTOR T4PMirrorVectorOnPlane(T4PlusMirrorInfo* mirror_info, PHD_VECTOR vec) {
	PHD_VECTOR new_vec = vec;

	switch (mirror_info->direction) {
		case T4_MIR_PLANE_X:
			new_vec.x = (mirror_info->pivot_point << 1) - vec.x;
			break;
		case T4_MIR_PLANE_Y:
			new_vec.y = (mirror_info->pivot_point << 1) - vec.y;
			break;
		case T4_MIR_DOUBLE:
			new_vec.x = (mirror_info->pivot_x << 1) - vec.x;   // fallthrough
		case T4_MIR_PLANE_Z:
			new_vec.z = (mirror_info->pivot_point << 1) - vec.z;
			break;
	}

	return new_vec;
}

PHD_3DPOS T4PMirrorUnrotated3DPosOnPlane(T4PlusMirrorInfo* mirror_info, PHD_3DPOS pos) {
	PHD_3DPOS new_pos = pos;

	switch (mirror_info->direction) {
		case T4_MIR_PLANE_X:
			new_pos.x_pos = (mirror_info->pivot_point << 1) - pos.x_pos;
			break;
		case T4_MIR_PLANE_Y:
			new_pos.y_pos = (mirror_info->pivot_point << 1) - pos.y_pos;
			break;
		case T4_MIR_DOUBLE:
			new_pos.x_pos = (mirror_info->pivot_x << 1) - pos.x_pos;   // fallthrough
		case T4_MIR_PLANE_Z:
			new_pos.z_pos = (mirror_info->pivot_point << 1) - pos.z_pos;
			break;
	}

	return new_pos;
}

PHD_3DPOS T4PMirrorRotated3DPosOnPlane(T4PlusMirrorInfo* mirror_info, PHD_3DPOS pos) {
	PHD_3DPOS new_pos = pos;

	switch (mirror_info->direction) {
		// A heading reflects as the exe's own hair mirror has it (0x454CCE: 0x8000 - y_rot across
		// a z plane) and TRNG's CalcolaOrientMirror for its wall mirrors (-y_rot across an x
		// plane). The port turned it by half a circle, right only for a braid along an axis (log 1060).
		case T4_MIR_PLANE_X:
			new_pos.x_pos = (mirror_info->pivot_point << 1) - pos.x_pos;
			new_pos.y_rot = -pos.y_rot;
			break;
		// Across a floor the braid's pitch is reflected, its heading kept - TREP's floor copy of
		// Draw_Mirror_Lara does that (Himalayan 0xC47EED: x_rot = -x_rot), and it is the exact
		// image of the line DrawHair draws (RotY, RotX, no roll). The port had x_rot + 0x8000,
		// which turned the braid's swing round (log 1086); TRNG's MirrorLara (CalcolaOrientMirror,
		// not Lara) has 0x8000 - x_rot, the braid end for end - an error, not followed.
		case T4_MIR_PLANE_Y:
			new_pos.y_pos = (mirror_info->pivot_point << 1) - pos.y_pos;
			new_pos.x_rot = (int16_t)((ng_script_is_trng && T4PMirrorFloorAsTRNG()) ? 0x8000 - pos.x_rot : -pos.x_rot);
			break;
		case T4_MIR_PLANE_Z:
			new_pos.z_pos = (mirror_info->pivot_point << 1) - pos.z_pos;
			new_pos.y_rot = 0x8000 - pos.y_rot;
			break;
		case T4_MIR_DOUBLE:
			new_pos = T4PMirrorObjectOnPlane(mirror_info, pos);
			break;
	}

	return new_pos;
}

// Lara's image. CalcLaraMatrices(2) scales her matrix by -1, so the angles given here must
// make R(angles) * -I the reflection S * R: across a z plane (-x, -y, z + 0x8000) - the exe's
// Draw_Mirror_Lara 0x454D05, TRNG's MirrorLara the same; across an x plane (x + 0x8000, -y, z),
// which is TRNG's (-x, 0x8000 - y, z + 0x8000) - the same rotation; across a floor
// (x, y + 0x8000, z) - TREP's floor copy, Himalayan 0xC47F28. The port had the roll turned
// across an x plane and the pitch and roll across a floor; TRNG turns the pitch across a floor
// (x + 0x8000, y, z + 0x8000 = (-x, y + 0x8000, z): a swimming Lara's image leans the wrong
// way) - an error, not followed (log 1086; checked numerically with this file's rotations).
PHD_3DPOS T4PMirrorInverted3DPosOnPlane(T4PlusMirrorInfo* mirror_info, PHD_3DPOS pos) {
	PHD_3DPOS new_pos = pos;

	switch (mirror_info->direction) {
		case T4_MIR_PLANE_X:
			new_pos.x_pos = (mirror_info->pivot_point << 1) - pos.x_pos;
			new_pos.x_rot += 0x8000;
			new_pos.y_rot = -pos.y_rot;
			break;
		case T4_MIR_PLANE_Y:
			new_pos.y_pos = (mirror_info->pivot_point << 1) - pos.y_pos;
			new_pos.y_rot += 0x8000;
			if (ng_script_is_trng && T4PMirrorFloorAsTRNG())
				new_pos.x_rot = -pos.x_rot;
			break;
		case T4_MIR_PLANE_Z:
			new_pos.z_pos = (mirror_info->pivot_point << 1) - pos.z_pos;
			new_pos.x_rot = -pos.x_rot;
			new_pos.y_rot = -pos.y_rot;
			new_pos.z_rot += 0x8000;
			break;
		case T4_MIR_DOUBLE:   // a turned Lara, no reflected one: her matrices are not scaled by -1 (CalcLaraMatrices(0))
			new_pos = T4PMirrorObjectOnPlane(mirror_info, pos);
			break;
	}

	return new_pos;
}

// Does this mirror show `hidden_room`? A MirrorEffect= names its hidden room. The old Mirror= (and a mirror of
// the manifest) has a plane only: the hidden room is the one the middle of the front room falls into when it
// is mirrored, the hidden room being built as its copy.
static bool MirrorShowsRoom(T4PlusMirrorInfo* mirror, int32_t hidden_room) {
	if (mirror->hidden_room >= 0)
		return mirror->hidden_room == hidden_room;
	if (mirror->front_room >= (uint32_t)number_rooms || hidden_room == (int32_t)mirror->front_room)
		return false;

	const ROOM_INFO* front = &room[mirror->front_room];
	const ROOM_INFO* behind = &room[hidden_room];
	PHD_VECTOR middle;   // x_size counts the sectors along z, y_size those along x
	middle.x = front->x + front->y_size * HALF_BLOCK_SIZE;
	middle.y = (front->minfloor + front->maxceiling) / 2;
	middle.z = front->z + front->x_size * HALF_BLOCK_SIZE;
	middle = T4PMirrorVectorOnPlane(mirror, middle);
	return middle.x >= behind->x && middle.x <= behind->x + behind->y_size * BLOCK_SIZE &&
	       middle.z >= behind->z && middle.z <= behind->z + behind->x_size * BLOCK_SIZE &&
	       middle.y >= behind->maxceiling && middle.y <= behind->minfloor;
}

// CambiaStatusMirror (1.3.0.7 0x1007c122). CORRECTED (the port's ruling, log 1242): TRNG switches the first
// mirror of the list that names the hidden room - a second one onto the same room (Mists of Avalon's rooms 20
// and 79 share 15) keeps Lara's image, in the dark - and an old Mirror= names none, with the same result.
void T4PSwitchHiddenRoom(int32_t hidden_room, bool on) {
	if (hidden_room < 0 || hidden_room >= number_rooms) {
		NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 88: this level has no room %d", hidden_room);
		return;
	}

	int32_t at = 0;
	while (at < rooms_off_count && rooms_off[at] != hidden_room)
		at++;
	if (on && at < rooms_off_count) {
		rooms_off[at] = rooms_off[--rooms_off_count];
	} else if (!on && at == rooms_off_count) {
		if (rooms_off_count >= T4P_MAX_ROOMS_OFF) {   // TRNG writes on behind its list
			NGLog(NG_LOG_TYPE_ERROR, "Flipeffect 88: more than %d rooms switched off - room %d stays on", T4P_MAX_ROOMS_OFF, hidden_room);
			return;
		}
		rooms_off[rooms_off_count++] = (uint16_t)hidden_room;
	}

	int32_t switched = 0;
	for (int32_t i = 0; i < t4p_mirror_count; i++) {
		if (MirrorShowsRoom(&t4p_mirror_info[i], hidden_room)) {
			t4p_mirror_info[i].mirror_room = on ? t4p_mirror_info[i].front_room : T4P_MIRROR_OFF;
			switched++;
		}
	}

	if (T4P_GETENV("T4P_DEBUG_MIRRORS")) {
		fprintf(stderr, "MIRRORS: gc=%u hidden room %d switched %s - %d mirror(s) lead to it, %d room(s) off\n",
		        (uint32_t)GlobalCounter, hidden_room, on ? "on" : "off", switched, rooms_off_count);
		fflush(stderr);
	}
}

bool T4PHiddenRoomIsOff(int32_t room_number) {
	for (int32_t i = 0; i < rooms_off_count; i++) {
		if (rooms_off[i] == room_number)
			return true;
	}
	return false;
}

int32_t T4PHiddenRoomsOffCount() {
	return rooms_off_count;
}

int32_t T4PHiddenRoomOff(int32_t index) {
	return rooms_off[index];
}

bool T4PScriptMirrorIsOff() {
	return t4p_script_mirror_index >= 0 && t4p_mirror_info[t4p_script_mirror_index].mirror_room == T4P_MIRROR_OFF;
}

// The next mirror of a room in the list, from index `from` on (-1: none) - TRNG's
// CercaRecordMirror (1.3.0.7 0x10003724 ->), with which its image loops walk
// every mirror of the room an object is in (log 1063).
int32_t T4PNextMirrorOfRoom(int32_t room_number, int32_t from) {
	for (int32_t i = from < 0 ? 0 : from; i < t4p_mirror_count; i++) {
		if ((int32_t)t4p_mirror_info[i].mirror_room == room_number)
			return i;
	}
	return -1;
}

// The image of a thrown object in a TRNG game - a flying grenade or bolt (patch
// 0x33), a flare in the air (0x30): the position mirrored, and the rotation as
// TRNG's CalcolaOrientMirror turns it for anything that is not Lara (TestLara and
// TestAlternate false; read in 1.2.2.6, Requiem's b28a8a65 at 0x100b1144 and
// 1.3.0.7): across a z plane the heading becomes 0x8000 - y, across an x plane
// -y, pitch and roll kept. Across a FLOOR (or ceiling) TRNG turns the pitch to
// 0x8000 - x, which points the image end for end - an error not followed (log
// 1060): the port gives the reflection itself, pitch -x and roll 0x8000 - z (the
// exact image of a thing that is the same left and right), heading kept (log 1063).
PHD_3DPOS T4PMirrorObjectOnPlane(T4PlusMirrorInfo* mirror_info, PHD_3DPOS pos) {
	PHD_3DPOS new_pos = T4PMirrorUnrotated3DPosOnPlane(mirror_info, pos);

	switch (mirror_info->direction) {
		case T4_MIR_PLANE_X:
			new_pos.y_rot = (int16_t)-pos.y_rot;
			break;
		case T4_MIR_PLANE_Y:
			new_pos.x_rot = (int16_t)-pos.x_rot;
			new_pos.z_rot = (int16_t)(0x8000 - pos.z_rot);
			break;
		case T4_MIR_PLANE_Z:
			new_pos.y_rot = (int16_t)(0x8000 - pos.y_rot);
			break;
		case T4_MIR_DOUBLE:
			new_pos.y_rot = (int16_t)(pos.y_rot + 0x8000);
			break;
	}

	return new_pos;
}

// Whether the image of a grenade, a bolt or a thrown flare is turned as a
// reflection (T4PMirrorObjectOnPlane). In a TRNG game always - TRNG's patches
// 0x30 / 0x33 turn it. Elsewhere the exe draws it with the object's own
// rotation, so an image of a stick pointing into the mirror points out of it
// the same way: turned too - DELIBERATE DEVIATION, the port's ruling (log 1064;
// the four games: Sanctuary, Plain
// of Jars, Quest of Gold, Himalayan). T4P_DEBUG_MIRROR_UNTURNED=1 brings back
// the exe's image there.
bool T4PMirrorTurnsObjectImages() {
	return ng_script_is_trng || !T4P_GETENV("T4P_DEBUG_MIRROR_UNTURNED");
}

// T4P_DEBUG_MIRROR_FLOOR_TRNG=1: in a TRNG game, Lara's and her braid's image in a floor or
// ceiling mirror as TRNG's MirrorLara turns them (her pitch the wrong way, the braid end for
// end) instead of the reflection (log 1086). For comparison only.
bool T4PMirrorFloorAsTRNG() {
	static int32_t on = -1;
	if (on < 0)
		on = T4P_GETENV("T4P_DEBUG_MIRROR_FLOOR_TRNG") ? 1 : 0;
	return on != 0;
}

// TRNG replaces Draw_Mirror_Lara (patch 0x47 -> MirrorLara): its loop mirrors 13 braid nodes
// (1.3.0.7 0x100c3b80 `mov edx,0Dh`; the same in the Requiem and Coyote Creek 2 builds), where
// the stock routine has 6 and leaves young Lara's second braid unmirrored. The port took the
// count from the exe on disk, which TRNG does not run there (log 1086).
int32_t T4PMirrorHairNodes() {
	return ng_script_is_trng ? 13 : NGFlepExePatches()->mirror_hair_nodes;
}

// Lara's double stands in the hidden room and is lit there. CORRECTED (the port's ruling, log 1243): TRNG's MirrorLara
// draws it with DrawLara's argument 0 (1.3.0.7 0x100c3cc4), so the exe reckons Lara's light a second time in the same
// frame, at the double's place and in her ONE light list (0x450340, 0x476910). The double gets the lamps of Lara's
// room, and each lamp near only one of the two is switched on and off in turn: Lara's own light pulses, every 14
// frames (a shadow lamp's every 9). And the exe asks Lara's joints for the middle of the shadow (0x485565), which lie
// the wrong way round for the double (some 10 to 90 units). Here the double has a light list of its own, the hidden
// room's number and turned joints.
static bool DoubleAsTRNG() {
	static int32_t on = -1;
	if (on < 0)
		on = T4P_GETENV("T4P_DEBUG_MIRROR_DOUBLE_TRNG") ? 1 : 0;
	return on != 0;
}

// Half a turn about the upright axis, done twice = undone to the last bit.
static void TurnLaraJoints() {
	for (int32_t i = 0; i < 15; i++) {
		float* joint = &lara_joint_matrices[i * 12];
		for (int32_t column = 0; column < 4; column++) {
			joint[M00 + column] = -joint[M00 + column];
			joint[M20 + column] = -joint[M20 + column];
		}
	}
}

void T4PBeginLaraDouble(int32_t mirror_id) {
	if (DoubleAsTRNG())
		return;

	const int32_t hidden_room = t4p_mirror_info[mirror_id].hidden_room;
	own_light = lara_item->il;
	own_room = lara_item->room_number;
	lara_item->room_number = (int16_t)hidden_room;

	if (double_light[mirror_id])
		lara_item->il = *double_light[mirror_id];
	else {   // as InitialiseItem starts an item's
		lara_item->il.fcnt = -1;
		lara_item->il.room_number = -1;
		lara_item->il.RoomChange = 0;
		lara_item->il.nCurrentLights = 0;
		lara_item->il.nPrevLights = 0;
		lara_item->il.ambient = room[hidden_room].ambient;
		lara_item->il.pCurrentLights = lara_item->il.CurrentLights;
		lara_item->il.pPrevLights = lara_item->il.PrevLights;
		double_light[mirror_id] = (ITEM_LIGHT*)malloc(sizeof(ITEM_LIGHT));
	}

	TurnLaraJoints();
}

void T4PEndLaraDouble(int32_t mirror_id) {
	if (DoubleAsTRNG())
		return;

	TurnLaraJoints();
	if (double_light[mirror_id])
		*double_light[mirror_id] = lara_item->il;
	lara_item->il = own_light;
	lara_item->room_number = own_room;
}

// MirrorEffect= support.
//
// TRNG derives the mirror plane from the level geometry: the HiddenRoom is
// built directly behind the mirror surface of the InFrontRoom, so the two
// rooms meet exactly on it. That is what this measures, and it is why only the
// AXIS has to come from the MIR_ constant - the position never has to be
// guessed, and the east/west, north/south compass pairs cannot be got the
// wrong way round.
//
// The axis mapping was checked against the installed library rather than
// assumed: Mists of Avalon's two MIR_WEST_WALL pairs (rooms 40/41 and 37/5 of
// MoA03) meet in Z, TRBiohazard's MIR_SOUTH_WALL pair (196/161) meets in X,
// and every MIR_FLOOR pair (Kitten5 1/2, 16/17, 59/61; Mists of Avalon 59/19,
// 20/15, 79/15) meets in Y at the InFrontRoom's floor. West/east are Z planes,
// which also agrees with the classic `Mirror=` command - the manual calls
// MIR_WEST_WALL "the setting used for the Old Mirror", and the old mirror is
// the Z plane in gfMirrorZPlane.
//
// A wall pair OVERLAPS by the two rooms' one-sector wall rings rather than
// merely touching, so the plane is the middle of the shared span. A floor pair
// touches exactly, and the same midpoint formula returns the touch point.
int32_t T4PInsertMirrorForRoomPair(int32_t in_front_room, int32_t hidden_room, int32_t mir_type) {
	if (in_front_room < 0 || in_front_room >= number_rooms ||
	    hidden_room < 0 || hidden_room >= number_rooms) {
		NGLog(NG_LOG_TYPE_ERROR, "MirrorEffect: room out of range (in front %d, hidden %d, %d rooms)",
		      in_front_room, hidden_room, (int32_t)number_rooms);
		return -1;
	}

	T4PlusMirrorDirection direction;
	switch (mir_type) {
		case T4_MIR_WEST_WALL:
		case T4_MIR_EAST_WALL:
			direction = T4_MIR_PLANE_Z;
			break;
		case T4_MIR_NORTH_WALL:
		case T4_MIR_SOUTH_WALL:
			direction = T4_MIR_PLANE_X;
			break;
		case T4_MIR_FLOOR:
		case T4_MIR_CEILING:
			direction = T4_MIR_PLANE_Y;
			break;
		case T4_MIR_INVERSE_WEST:
			// MIR_WEST_WALL's plane, and x turned over in the middle of the room in front (0x100b8362 stores
			// its inner walls, CalcolaCordMirror 0x100c36fa takes x from their sum; the four shipped builds) -
			// together half a turn: Tomb Raider 1's double, upright (log 1243).
			direction = T4_MIR_DOUBLE;
			break;
		default:
			NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE,
			      "MirrorEffect: unknown MIR_ type %d (rooms %d/%d)",
			      mir_type, in_front_room, hidden_room);
			return -1;
	}

	const ROOM_INFO *a = &room[in_front_room];
	const ROOM_INFO *b = &room[hidden_room];

	// NOTE the room field names: x_size is the Z sector count and y_size the X
	// one (GetFloor indexes z by x_size), which is easy to get backwards.
	int32_t a_low, a_high, b_low, b_high;
	switch (direction) {
		case T4_MIR_PLANE_X:
			a_low = a->x; a_high = a->x + a->y_size * (1 << WALL_SHIFT);
			b_low = b->x; b_high = b->x + b->y_size * (1 << WALL_SHIFT);
			break;
		case T4_MIR_DOUBLE:
		case T4_MIR_PLANE_Z:
			a_low = a->z; a_high = a->z + a->x_size * (1 << WALL_SHIFT);
			b_low = b->z; b_high = b->z + b->x_size * (1 << WALL_SHIFT);
			break;
		default: // T4_MIR_PLANE_Y
			a_low = a->maxceiling; a_high = a->minfloor;
			b_low = b->maxceiling; b_high = b->minfloor;
			break;
	}

	int32_t shared_low = a_low > b_low ? a_low : b_low;
	int32_t shared_high = a_high < b_high ? a_high : b_high;

	// The rooms must meet on this axis, and meet in a THIN band - a wall ring
	// is two sectors of overlap at most. A wide overlap means the pair is
	// side by side on some other axis and the MIR_ type does not describe it,
	// so refuse rather than invent a plane in the middle of a room.
	int32_t overlap = shared_high - shared_low;
	if (overlap < 0 || overlap > 2 * (1 << WALL_SHIFT)) {
		NGLog(NG_LOG_TYPE_ERROR,
		      "MirrorEffect: rooms %d/%d do not meet on the axis MIR_ type %d implies (overlap %d) - ignored",
		      in_front_room, hidden_room, mir_type, overlap);
		return -1;
	}

	int32_t mirror_index = t4p_mirror_count;
	T4PInsertMirror(in_front_room, (shared_low + shared_high) / 2, direction);
	if (t4p_mirror_count != mirror_index + 1) {
		return -1; // MAX_MIRRORS overflow - T4PInsertMirror already complained
	}
	t4p_mirror_info[mirror_index].hidden_room = hidden_room;
	t4p_mirror_info[mirror_index].pivot_x = a->x + a->y_size * HALF_BLOCK_SIZE;
	return mirror_index;
}

// --- MirrorEffect='s clone animatings --------------------------------------
//
// A TR4 mirror is not a reflection: the hidden room BEHIND the mirror surface
// is a second, hand-built copy of the room in front of it, and the engine only
// ever draws LARA twice. Anything that moves - a pushable the player shoves
// around, an animating a trigger opens - therefore has no reflection at all
// unless something keeps a twin in the hidden room in step with it, which is
// what `MirrorEffect=`'s trailing animating array asks for.
//
// The whole mechanism below is transcribed from Tomb_NextGeneration.dll rather
// than invented: the setup pass at 0x100b8362 (which resolves the NGLE ids,
// finds each clone and computes the plane), the per-cycle update at
// 0x1006038d, and the two helpers it calls - the position mirror at
// 0x100c36fa and the orientation mirror at 0x100c3809, both of which switch on
// the MIR_ type through their own jump tables (0x100c37ed, 0x100c3b54). The
// DLL's own error strings name the rules it enforces:
//
//     "ERROR: mirror effect: animating with ngle index = %d is not present"
//     "ERROR: speculare mirror effect east/west: cann't locate the animating
//      in hidden room with same slot type = %d"
//
// so the clone is found by SLOT, in the hidden room, preferring the one that
// shares the main's coordinate along the axis the mirror does not flip. That
// is exactly the placement rule the script manual gives the builder ("place
// the clone animating in the same sector row as the main animating").
//
// TRNG drops the whole array on any failure (it zeroes the record's count), so
// a level that got one id wrong loses the other reflections too. Mirrored here
// deliberately - a half-updated array would put a clone somewhere the builder
// never saw.

// The orientation transform, per mirror axis. TRNG feeds this the item's three
// rotations and an `alternate` flag (FMIR_ALTERNATE_REFLEX): the manual admits
// outright that there are two ways to fake a reflected orientation and that
// the author should try the other one if the first looks wrong.
static PHD_3DPOS T4PMirrorAnimatingRotation(T4PlusMirrorDirection direction, PHD_3DPOS pos, bool alternate) {
	PHD_3DPOS out = pos;

	switch (direction) {
		case T4_MIR_PLANE_Z: // MIR_WEST_WALL / MIR_EAST_WALL
			if (alternate) {
				out.x_rot = (int16_t)(0x8000 - pos.x_rot);
				out.y_rot = (int16_t)(0x8000 - pos.y_rot);
				out.z_rot = (int16_t)(0x8000 - pos.z_rot);
			} else {
				out.y_rot = (int16_t)(0x8000 - pos.y_rot);
			}
			break;
		case T4_MIR_PLANE_X: // MIR_SOUTH_WALL / MIR_NORTH_WALL
			if (alternate) {
				out.x_rot = (int16_t)(-pos.x_rot);
				out.y_rot = (int16_t)(0x8000 - pos.y_rot);
				out.z_rot = (int16_t)(-pos.z_rot);
			} else {
				out.y_rot = (int16_t)(-pos.y_rot);
			}
			break;
		case T4_MIR_PLANE_Y: // MIR_FLOOR / MIR_CEILING
			if (alternate) {
				out.z_rot = (int16_t)(pos.z_rot + 0x8000);
			} else {
				out.x_rot = (int16_t)(0x8000 - pos.x_rot);
			}
			break;
		case T4_MIR_DOUBLE: // MIR_INVERSE_WEST: exact as it is, there is no second way
			out.y_rot = (int16_t)(pos.y_rot + 0x8000);
			break;
	}

	return out;
}

void T4PSetupMirrorAnimatings(int32_t mirror_index, const uint16_t *entries, int32_t count) {
	if (mirror_index < 0 || mirror_index >= t4p_mirror_count || count <= 0) {
		return;
	}

	T4PlusMirrorInfo *mirror = &t4p_mirror_info[mirror_index];
	mirror->animating_count = 0;

	if (mirror->hidden_room < 0) {
		return;
	}

	for (int32_t i = 0; i < count && i < MAX_MIRROR_ANIMATINGS; i++) {
		uint16_t ngle_id = entries[i] & FMIR_MASK_INDEX;
		uint16_t flags = entries[i] & FMIR_MASK_FLAGS;

		int32_t main_index = ngle_id < NG_SCRIPT_ID_TABLE_SIZE ? ng_script_id_table[ngle_id].script_index : -1;
		if (main_index < 0 || main_index >= level_items) {
			NGLog(NG_LOG_TYPE_ERROR,
			      "MirrorEffect: animating with NGLE index %u is not present in this level (rooms %u/%d) - "
			      "the whole clone-animating array is dropped, this mirror reflects Lara only",
			      ngle_id, mirror->mirror_room, mirror->hidden_room);
			mirror->animating_count = 0;
			return;
		}

		ITEM_INFO *main_item = &items[main_index];

		// The clone: same slot, in the hidden room. When the room holds more
		// than one of that slot, the one that also shares the main's
		// coordinate along the un-mirrored axis wins - otherwise the last
		// match is used, which is what TRNG settles for too.
		int32_t clone_index = -1;
		int32_t opposite_index = -1;
		bool found_row = false;
		for (int32_t j = 0; j < level_items; j++) {
			ITEM_INFO *candidate = &items[j];
			if (candidate->room_number != (int16_t)mirror->hidden_room ||
			    candidate->object_number != main_item->object_number) {
				continue;
			}

			clone_index = j;

			bool same_row;
			switch (mirror->direction) {
				case T4_MIR_DOUBLE:
					if (opposite_index < 0 && candidate->pos.x_pos == (mirror->pivot_x << 1) - main_item->pos.x_pos)
						opposite_index = j;   // fallthrough
				case T4_MIR_PLANE_Z:
					same_row = candidate->pos.x_pos == main_item->pos.x_pos;
					break;
				case T4_MIR_PLANE_X:
					same_row = candidate->pos.z_pos == main_item->pos.z_pos;
					break;
				default: // T4_MIR_PLANE_Y - a floor mirror flips neither axis
					same_row = candidate->pos.z_pos == main_item->pos.z_pos &&
					           candidate->pos.x_pos == main_item->pos.x_pos;
					break;
			}

			if (same_row) {
				found_row = true;
				break;
			}
		}

		// A double's clone stands on the OTHER side in x, where a builder puts it. TRNG looks for the main's own x and
		// else takes the last of the slot: two objects of one kind shared one clone (the port's ruling, log 1243).
		if (!found_row && opposite_index >= 0)
			clone_index = opposite_index;

		if (clone_index < 0) {
			NGLog(NG_LOG_TYPE_ERROR,
			      "MirrorEffect: no item of slot %d in hidden room %d to be the reflection of item %d "
			      "(NGLE index %u, room %d) - the whole clone-animating array is dropped",
			      (int32_t)main_item->object_number, mirror->hidden_room, main_index,
			      ngle_id, (int32_t)main_item->room_number);
			mirror->animating_count = 0;
			return;
		}

		// FMIR_ADJUST_X / _Z: an object whose pivot is not at the centre of
		// its mesh (a door is the manual's example) lands off by the width of
		// its own collision box once mirrored. TRNG measures that box once,
		// here, and adds the offset every frame.
		int32_t adjust_x = 0;
		int32_t adjust_z = 0;
		if (flags & (FMIR_ADJUST_X | FMIR_ADJUST_Z)) {
			int16_t *bounds = GetBoundsAccurate(main_item);
			const int32_t box_x = bounds[0] + bounds[1];
			const int32_t box_z = bounds[4] + bounds[5];
			int32_t level_x = box_x;
			int32_t level_z = box_z;
			// The box as the object stands, in the four headings along an axis (RuotaBox 0x100c1add; left out
			// until log 1243 - the one installed object with the flag, Moonlight Temple's 106, is not turned).
			switch ((uint16_t)main_item->pos.y_rot) {
				case 0x4000: level_x = box_z; level_z = -box_x; break;
				case 0x8000: level_x = -box_x; level_z = -box_z; break;
				case 0xC000: level_x = -box_z; level_z = box_x; break;
			}
			if (flags & FMIR_ADJUST_X) {
				adjust_x = level_x;
			}
			if (flags & FMIR_ADJUST_Z) {
				adjust_z = level_z;
			}
		}

		int32_t slot = mirror->animating_count++;
		mirror->animating_main[slot] = (int16_t)main_index;
		mirror->animating_clone[slot] = (int16_t)clone_index;
		mirror->animating_adjust_x[slot] = adjust_x;
		mirror->animating_adjust_z[slot] = adjust_z;
		mirror->animating_flags[slot] = flags;
	}

	// T4P_DEBUG_MIRRORS also covers the pairing, since "the reflection does
	// not move" and "the wrong item is being moved" look identical on screen.
	if (T4P_GETENV("T4P_DEBUG_MIRRORS")) {
		for (int32_t i = 0; i < mirror->animating_count; i++) {
			ITEM_INFO *main_item = &items[mirror->animating_main[i]];
			ITEM_INFO *clone_item = &items[mirror->animating_clone[i]];
			fprintf(stderr, "MIRRORS:   mirror %d animating %d: item %d (obj %d, room %d) -> clone item %d (room %d) "
			                "flags 0x%04x adjust (%d,%d)\n",
			        mirror_index, i, (int32_t)mirror->animating_main[i], (int32_t)main_item->object_number,
			        (int32_t)main_item->room_number, (int32_t)mirror->animating_clone[i],
			        (int32_t)clone_item->room_number, mirror->animating_flags[i],
			        mirror->animating_adjust_x[i], mirror->animating_adjust_z[i]);
		}
		fflush(stderr);
	}
}

void T4PUpdateMirrorAnimatings() {
	for (int32_t i = 0; i < t4p_mirror_count; i++) {
		T4PlusMirrorInfo *mirror = &t4p_mirror_info[i];

		for (int32_t j = 0; j < mirror->animating_count; j++) {
			ITEM_INFO *main_item = &items[mirror->animating_main[j]];
			ITEM_INFO *clone_item = &items[mirror->animating_clone[j]];

			// TRNG parks the reflection at the world origin once the original
			// has been hit - a shattered animating's twin would otherwise hang
			// in the mirror intact.
			// ... and while the mirror is switched off (0x1006038d's other branch).
			if (main_item->hit_status || mirror->mirror_room == T4P_MIRROR_OFF) {
				clone_item->pos.x_pos = 0;
				continue;
			}

			PHD_3DPOS mirrored = T4PMirrorUnrotated3DPosOnPlane(mirror, main_item->pos);
			PHD_3DPOS rotated = T4PMirrorAnimatingRotation(mirror->direction, main_item->pos,
			                                               (mirror->animating_flags[j] & FMIR_ALTERNATE_REFLEX) != 0);

			clone_item->pos.x_pos = mirrored.x_pos + mirror->animating_adjust_x[j];
			clone_item->pos.y_pos = mirrored.y_pos;
			clone_item->pos.z_pos = mirrored.z_pos + mirror->animating_adjust_z[j];
			clone_item->pos.x_rot = rotated.x_rot;
			clone_item->pos.y_rot = rotated.y_rot;
			clone_item->pos.z_rot = rotated.z_rot;

			// Everything the reflection has to share to look like the same
			// object: what it is doing, how far through it is, and the state
			// the renderer reads. The clone's room_number is deliberately NOT
			// touched - it belongs to the hidden room, which is what puts it
			// on screen at all.
			clone_item->anim_number = main_item->anim_number;
			clone_item->frame_number = main_item->frame_number;
			clone_item->current_anim_state = main_item->current_anim_state;
			clone_item->goal_anim_state = main_item->goal_anim_state;
			clone_item->hit_points = main_item->hit_points;
			clone_item->timer = main_item->timer;
			clone_item->flags = main_item->flags;
			clone_item->after_death = main_item->after_death; // TRNG's transparency override
			clone_item->active = main_item->active;
			clone_item->status = main_item->status;
			clone_item->gravity_status = main_item->gravity_status;
			clone_item->hit_status = main_item->hit_status;
			clone_item->collidable = main_item->collidable;
			clone_item->looked_at = main_item->looked_at;
			clone_item->dynamic_light = main_item->dynamic_light;
			clone_item->poisoned = main_item->poisoned;
			clone_item->ai_bits = main_item->ai_bits;
			clone_item->really_active = main_item->really_active;
		}
	}
}

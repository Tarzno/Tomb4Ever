#include "../../tomb4/pch.h"
#include "trng_cleaner_robot.h"
#include "trng.h"
#include "trng_action.h"
#include "trng_extra_state.h"
#include "trng_flipeffect.h"
#include "trng_progressive_action.h"   // NGCircularOffset - the SDK's GetIncrements
#include "trng_script_parser.h"
#include "trng_sw_robot.h"             // what it has in common with the tutorial's other robot
#include "../collide.h"
#include "../control.h"
#include "../draw.h"
#include "../effect2.h"
#include "../effects.h"
#include "../gameflow.h"
#include "../items.h"
#include "../lara.h"
#include "../objects.h"
#include "../sound.h"
#include "../sphere.h"
#include "../../specific/3dmath.h"
#include "../../specific/file.h"
#include "../../specific/function_stubs.h"
#include "../../tomb4/mod_config.h"

#include <cstdarg>

// ---------------------------------------------------------------------------
// Plugin_Cleaner: the "Cleaner Robot" of Tomb Raider 3, Paolone's exercise 3 of the Plugin SDK. In the author's words: "a very simple
// enemy. It doesn't require any special OCB or customize command. You put it in some side of your level, trigger it and it will start
// to move. This robot moves always following a straight line. When it finds an obstacle it will try to turn by 90 degres. If all
// (forward, right and left) directions are stopped it will explode and this is only way to "kill" it. It will hurt and kill lara when
// touch her from its forward side, while it is not dangerous for Lara touching its back or lateral sides. The robot will kill also
// other enemies [...]. While, if it meets semigod or pushable objects or rollingball, it will consider them like obstacles to avoid."
//
// Left before right, never back: a dead end is its end. It climbs slopes of one click along its way and tilts with them. Its three
// cables (meshes 5, 9 and 13) throw sparks now and then where they touch a wall, the floor or the ceiling. It passes through
// shatterable statics and leaves them whole. It stands while Lara is dead.
//
// Transcribed from the plugin's own source (Plugin_Cleaner.cpp, 2017-01-26); its two DLLs (41,984 bytes of 2016-12-13 in "Plugin Setup
// Files", 42,496 bytes of 2017-01-26 in "Release") have the robot's routines alike, only the SDK's part differs. No installed game
// ships it. Slot 498, one animation; IsFreeWay, CheckFloor and the slot's flags are trng_sw_robot.cpp's, the same text in both plugins.
//
// An ERROR of the original is corrected, its DESIGN followed; each correction is marked [port].
// ---------------------------------------------------------------------------

// item_flags: [0] how far it tilts in a frame, [1] how far it goes, [2] 1 while it turns, [3] how far it turns
enum { CLR_SPEED = 32, CLR_TILT = 0x999, CLR_TURN = 256, CLR_HEIGHT = 1023, CLR_FRONT = 490 };

struct CLR_SPARKS {
	uint16_t frames;       // 0: a free record
	int16_t item_number;
	int32_t x, y, z;
};
enum { CLR_MAX_SPARKS = 100, CLR_SPARK_FRAMES = 30, CLR_AXN_ADD_EFFECT = 1, CLR_EFF_ADD_SPARKS = 1, CLR_RECORD_WORDS = 16 };

static CLR_SPARKS clr_sparks[CLR_MAX_SPARKS];
static int32_t clr_sparks_count, clr_sparks_steal;     // TotProgrActions, LastProgrActionIndex

static bool ClrTrace() {
	return T4P_GETENV("T4P_DEBUG_CLEANER") != NULL;
}

static void ClrLog(const char *format, ...) {
	if (!ClrTrace())
		return;
	va_list args;
	va_start(args, format);
	fprintf(stderr, "CLEANER: gc=%u ", (uint32_t)GlobalCounter);
	vfprintf(stderr, format, args);
	fprintf(stderr, "\n");
	va_end(args);
}

static bool ClrIsFreeWay(int16_t item_number, int16_t direction, SWR_FLOOR *next = nullptr) {
	return SwrIsFreeWay(item_number, direction, items[item_number].item_flags[1] + 511, CLR_HEIGHT, next);
}

static bool ClrIsSquare(const ITEM_INFO *robot) {      // does it stand along the squares?
	return ((uint16_t)robot->pos.y_rot & 0x3fff) == 0;
}

// PerformActionTrigger(NULL, 14, item, how): 2 it explodes, 6 it is put out of the way.
static void ClrKill(int16_t item_number, int32_t how) {
	NGPerformTRNGAction((uint16_t)(how << 8 | KILL_OBJECT), (uint16_t)item_number, 0);
}

// [port] The tilt stops where it should: the original went past it and back, a tremble in every frame on a slope.
static void ClrTilt(ITEM_INFO *robot, const SWR_FLOOR &square) {
	const int32_t wished = square.slope_type == 0 ? 0 : (int16_t)square.slope_facing == robot->pos.y_rot ? CLR_TILT : -CLR_TILT;
	const int32_t step = robot->item_flags[0], rest = wished - robot->pos.x_rot;
	robot->pos.x_rot = (int16_t)(robot->pos.x_rot + (rest > step ? step : rest < -step ? -step : rest));
}

static void ClrStep(int16_t item_number, int32_t distance) {
	ITEM_INFO *robot = &items[item_number];
	int32_t inc_x, inc_z;
	NGCircularOffset((uint16_t)robot->pos.y_rot, abs(distance), &inc_x, &inc_z);
	robot->pos.x_pos += distance < 0 ? -inc_x : inc_x;
	robot->pos.z_pos += distance < 0 ? -inc_z : inc_z;
	// [port] In a wall (a door that shut on it) it keeps its height; the original put it to -32512, the top of the world.
	const SWR_FLOOR here = SwrCheckFloor(robot->pos.x_pos, robot->pos.y_pos, robot->pos.z_pos, robot->room_number);
	if (!here.wall)
		robot->pos.y_pos = robot->floor = here.floor;
	int16_t room_number = robot->room_number;
	GetFloor(robot->pos.x_pos, robot->pos.y_pos, robot->pos.z_pos, &room_number);
	if (room_number != robot->room_number)
		ItemNewRoom(item_number, room_number);
}

// Would its way be shut as well from a place this far behind it, on the floor there?
static bool ClrIsShutFrom(int16_t item_number, int32_t behind) {
	ITEM_INFO *robot = &items[item_number];
	const PHD_3DPOS here = robot->pos;
	int32_t inc_x, inc_z;
	NGCircularOffset((uint16_t)here.y_rot, behind, &inc_x, &inc_z);
	robot->pos.x_pos -= inc_x;
	robot->pos.z_pos -= inc_z;
	const SWR_FLOOR there = SwrCheckFloor(robot->pos.x_pos, here.y_pos, robot->pos.z_pos, robot->room_number);
	if (!there.wall)
		robot->pos.y_pos = there.floor;
	const bool shut = !ClrIsFreeWay(item_number, 0);
	robot->pos = here;
	return shut;
}

// [port] What shuts its way under way (a pushable, a door, another robot) turned the original where it stood: up to half a square off
// the middle, its side in the walls until the next turn. It goes back to the middle it comes from and chooses there. What was always
// there it meets in the middle, as before - but for a step behind the top of a slope, too high only from near the top: there it
// chooses where it stands, as the original does.
static bool ClrGoesBack(int16_t item_number) {
	ITEM_INFO *robot = &items[item_number];
	if (!ClrIsSquare(robot))
		return false;
	const int32_t speed = robot->item_flags[1];
	const int32_t at = (robot->pos.y_rot & 0x4000 ? robot->pos.x_pos : robot->pos.z_pos) & 0x3ff;
	int32_t past = robot->pos.y_rot < 0 ? 512 - at : at - 512;
	if (past <= 0 && past > -speed)
		return false;          // in the middle
	if (past < 0) {
		if (!ClrIsFreeWay(item_number, -0x8000))
			return false;
		past += 1024;
	}
	if (!ClrIsShutFrom(item_number, past))
		return false;
	ClrTilt(robot, SwrCheckFloor(robot->pos.x_pos, robot->pos.y_pos, robot->pos.z_pos, robot->room_number));
	ClrStep(item_number, past < speed ? -past : -speed);
	return true;
}

// The original adds or takes 256 until it faces along the squares again. [port] One that a trigger has turned by an odd angle never
// did, and went round for ever: the turn ends at the next quarter.
static void ClrTurn(ITEM_INFO *robot) {
	const int32_t step = robot->item_flags[3], past = (uint16_t)robot->pos.y_rot & 0x3fff;
	const int32_t rest = step > 0 ? 0x4000 - past : past ? past : 0x4000;
	robot->pos.y_rot = (int16_t)(robot->pos.y_rot + (step > 0 ? (step < rest ? step : rest) : (-step < rest ? step : -rest)));
}

// RobotCheckDirections and RobotMoveAndVturning. False: there is no way, it is no more.
static bool ClrGoOn(int16_t item_number) {
	ITEM_INFO *robot = &items[item_number];
	SWR_FLOOR next;
	if (ClrIsFreeWay(item_number, 0, &next)) {
		ClrTilt(robot, next);
		ClrStep(item_number, robot->item_flags[1]);
		return true;
	}
	if (ClrGoesBack(item_number))
		return true;
	if (ClrIsFreeWay(item_number, -0x4000)) {
		robot->item_flags[3] = -CLR_TURN;
	} else if (ClrIsFreeWay(item_number, 0x4000)) {
		robot->item_flags[3] = CLR_TURN;
	} else {
		ClrLog("item %d explodes at (%d,%d,%d)", (int32_t)item_number, robot->pos.x_pos, robot->pos.y_pos, robot->pos.z_pos);
		ClrKill(item_number, 2);
		return false;
	}
	robot->item_flags[2] = 1;
	ClrTurn(robot);
	return true;
}

// GetNewProgrAction: a free record, a new one, or - all 100 in use - one stolen in turn.
static CLR_SPARKS *ClrNewSparks() {
	for (int32_t i = 0; i < clr_sparks_count; i++) {
		if (!clr_sparks[i].frames)
			return &clr_sparks[i];
	}
	if (clr_sparks_count < CLR_MAX_SPARKS)
		return &clr_sparks[clr_sparks_count++];
	CLR_SPARKS *stolen = &clr_sparks[clr_sparks_steal];
	clr_sparks_steal = (clr_sparks_steal + 1) % CLR_MAX_SPARKS;
	return stolen;
}

static int32_t ClrInto(int32_t at, int32_t robot_at) {   // the place in the robot's square nearest to it
	const int32_t low = (robot_at & ~0x3ff) + 10, high = (robot_at | 0x3ff) - 10;
	return at < low ? low : at > high ? high : at;
}

// AddSparksToCables: sparks for half a second or so where the end of a cable touches the floor, the ceiling or a wall.
static void ClrSparksAtCable(int16_t item_number, int32_t mesh) {
	ITEM_INFO *robot = &items[item_number];
	if (mesh >= objects[robot->object_number].nmeshes)
		return;
	PHD_VECTOR at = {0, 0, 0};
	GetJointAbsPosition(robot, &at, mesh);
	const SWR_FLOOR there = SwrCheckFloor(at.x, at.y, at.z, robot->room_number);
	if (!there.wall) {
		bool touches = false;
		if (abs(there.floor - at.y) < 30) {
			at.y = there.floor - 10;
			touches = true;
		}
		if (there.ceiling > at.y) {
			at.y = there.ceiling + 10;
			touches = true;
		}
		if (!touches)
			return;
	} else {
		// In a wall: they are seen at the side of the robot's own square.
		const bool square = ClrIsSquare(robot);
		if (square && robot->pos.y_rot & 0x4000)
			at.z = robot->pos.z_pos > at.z ? (robot->pos.z_pos & ~0x3ff) + 10 : (robot->pos.z_pos | 0x3ff) - 10;
		else if (square)
			at.x = robot->pos.x_pos > at.x ? (robot->pos.x_pos & ~0x3ff) + 10 : (robot->pos.x_pos | 0x3ff) - 10;
		// [port] For a robot that turns the original took it for one that goes along x; the sparks of a cable in a wall in front, or in a
		// door that shuts there, stayed inside, and those above a low ceiling or under the floor nobody saw either.
		if (!square || SwrCheckFloor(at.x, at.y, at.z, robot->room_number).wall) {
			at.x = ClrInto(at.x, robot->pos.x_pos);
			at.z = ClrInto(at.z, robot->pos.z_pos);
		}
		const SWR_FLOOR own = SwrCheckFloor(robot->pos.x_pos, robot->pos.y_pos, robot->pos.z_pos, robot->room_number);
		if (!own.wall)
			at.y = at.y < own.ceiling + 10 ? own.ceiling + 10 : at.y > own.floor - 10 ? own.floor - 10 : at.y;
	}
	*ClrNewSparks() = {CLR_SPARK_FRAMES, item_number, at.x, at.y, at.z};
	ClrLog("item %d sparks at (%d,%d,%d), cable %d%s", (int32_t)item_number, at.x, at.y, at.z, mesh, there.wall ? ", wall" : "");
}

// RobotCheckEnemyCollisions: a creature that touches it dies, one that only explosives can kill explodes and is put out of the way.
// [port] Creatures only: the original looks at bits of the object's own flags that mean "it is at work", and so it blew up any other
// robot that passed it and took the health of doors and traps - against its help, by which a dead end is "only way to kill it".
static void ClrKillCreatures(int16_t item_number) {
	ITEM_INFO *robot = &items[item_number];
	int16_t room_number = robot->room_number;
	GetFloor(robot->pos.x_pos, robot->pos.y_pos, robot->pos.z_pos, &room_number);
	int32_t count = 0;
	for (int16_t i = room[room_number].item_number, next; i != NO_ITEM && count < ITEM_COUNT; i = next, count++) {
		ITEM_INFO *item = &items[i];
		next = item->next_item;
		if (i == item_number || !objects[item->object_number].intelligent || !SwrIsActive(item) || !(item->status & ITEM_ACTIVE) || SwrIsKilled(item))
			continue;
		const double dx = robot->pos.x_pos - item->pos.x_pos, dy = robot->pos.y_pos - item->pos.y_pos, dz = robot->pos.z_pos - item->pos.z_pos;
		if (sqrt(dx * dx + dy * dy + dz * dz) >= 1024.5 || !TestBoundsCollide(item, robot, 512))
			continue;
		ClrLog("item %d kills item %d (slot %d)", (int32_t)item_number, (int32_t)i, (int32_t)item->object_number);
		if (objects[item->object_number].undead) {
			ClrKill(i, 2);
			ClrKill(i, 6);
		} else {
			item->hit_points = 0;
		}
	}
}

static void ClrControl(int16_t item_number) {
	ITEM_INFO *robot = &items[item_number];
	// [port] One that has exploded is gone for good. The original set out again, unseen, whenever Lara came back to its trigger, and
	// exploded in its dead end in every frame she stood there.
	if (robot->flags & IFL_CLEARBODY) {
		RemoveActiveItem(item_number);
		robot->status = ITEM_DEACTIVATED;
		return;
	}
	if (!TriggerActive(robot))
		return;
	AnimateItem(robot);
	if (lara_item->hit_points < 1)
		return;
	if (robot->item_flags[2] == 1) {
		if (ClrIsSquare(robot))
			robot->item_flags[2] = 0;
		else
			ClrTurn(robot);
	}
	if (robot->item_flags[2] == 0 && !ClrGoOn(item_number))
		return;
	if ((GetRandomControl() & 7) == 0) {
		ClrSparksAtCable(item_number, 5);
		ClrSparksAtCable(item_number, 9);
		ClrSparksAtCable(item_number, 13);
	}
	ClrKillCreatures(item_number);
	ClrLog("item %d pos=(%d,%d,%d) room=%d facing=%d tilt=%d frame=%d turns=%d,%d hp=%d", (int32_t)item_number, robot->pos.x_pos, robot->pos.y_pos, robot->pos.z_pos, (int32_t)robot->room_number,
	       (int32_t)robot->pos.y_rot, (int32_t)robot->pos.x_rot, robot->frame_number - anims[robot->anim_number].frame_base, (int32_t)robot->item_flags[2], (int32_t)robot->item_flags[3],
	       (int32_t)lara_item->hit_points);
}

// Is she at the cables? [port] Measured along the way it faces. While it turned, the original compared the two x coordinates only: a
// touch from behind could kill her, one at the cables could not.
static bool ClrTouchesInFront(const ITEM_INFO *robot, const ITEM_INFO *l) {
	const int32_t dx = l->pos.x_pos - robot->pos.x_pos, dz = l->pos.z_pos - robot->pos.z_pos;
	const int32_t along = (dx * phd_sin(robot->pos.y_rot) + dz * phd_cos(robot->pos.y_rot)) >> W2V_SHIFT;
	return abs(along - CLR_FRONT) < 200;
}

static void ClrCollision(int16_t item_number, ITEM_INFO *l, COLL_INFO *coll) {
	ITEM_INFO *robot = &items[item_number];
	if (!SwrIsActive(robot) || abs(robot->pos.x_pos - l->pos.x_pos) > 1024 || abs(robot->pos.y_pos - l->pos.y_pos) > 1024 || abs(robot->pos.z_pos - l->pos.z_pos) > 1024)
		return;
	if (!TestBoundsCollide(robot, l, coll->radius) || !TestCollision(robot, l))
		return;
	ItemPushLara(robot, l, coll, 0, 1);
	ClrLog("item %d touches Lara at (%d,%d,%d), its front %d, hp %d", (int32_t)item_number, l->pos.x_pos, l->pos.y_pos, l->pos.z_pos, (int32_t)ClrTouchesInFront(robot, l), (int32_t)l->hit_points);
	if (l->hit_points <= 0 || !ClrTouchesInFront(robot, l))
		return;
	l->hit_points = 0;
	NGPerformTRNGFlipEffect(355, 10 << 8 | 2, 0);     // the screen flashes yellow
	effect_routines[1](lara_item);                     // the ground shakes
	SoundEffect(SFX_THUNDER_CRACK, &robot->pos, SFX_DEFAULT);
	ClrLog("item %d kills Lara at (%d,%d,%d)", (int32_t)item_number, l->pos.x_pos, l->pos.y_pos, l->pos.z_pos);
}

static void ClrInitialise(int16_t item_number) {
	ITEM_INFO *robot = &items[item_number];
	robot->current_anim_state = robot->goal_anim_state = 0;
	robot->anim_number = objects[robot->object_number].anim_index;
	robot->frame_number = anims[robot->anim_number].frame_base;
	robot->item_flags[0] = CLR_TILT / (1024 / CLR_SPEED);
	robot->item_flags[1] = CLR_SPEED;
	robot->item_flags[2] = robot->item_flags[3] = 0;
	robot->gravity_status = robot->hit_status = robot->looked_at = robot->dynamic_light = robot->poisoned = 0;
	robot->ai_bits = 0;
	robot->really_active = 0;
	robot->collidable = 1;
	// Unseen until it is triggered. [port] One with all five buttons down in the editor goes from the start; the original forgot that
	// it is in the list of active objects already (as in trng_sw_robot.cpp).
	robot->status = robot->active ? ITEM_ACTIVE : ITEM_INVISIBLE;
}

void NGCleanerSetupObjects() {
	if (!NGLevelPluginIsLoaded("Plugin_Cleaner") || !objects[ROBOT_CLEANER].loaded)
		return;
	OBJECT_INFO *obj = &objects[ROBOT_CLEANER];
	obj->initialise = ClrInitialise;
	obj->collision = ClrCollision;
	obj->control = ClrControl;
	SwrSetupObject(obj);
}

void NGCleanerResetLevel() {
	for (CLR_SPARKS &one : clr_sparks)
		one = {};
	clr_sparks_count = clr_sparks_steal = 0;
}

// [port] The plugin gives TriggerFlareSparks the colour (242, 251, 0) where it wants a speed: its sparks flew to one side of the world
// and down, those at the floor straight into it (its help: "this sparks effect sucks"). They stay where the cable touches; a flare's
// spark is yellow by itself.
void NGCleanerFrame() {
	for (int32_t i = 0; i < clr_sparks_count; i++) {
		CLR_SPARKS &one = clr_sparks[i];
		if (!one.frames)
			continue;
		TriggerFlareSparks(one.x, one.y, one.z, 0, 0, 0, 0);
		if (one.frames != 0xffff)
			one.frames--;
	}
}

// StrProgressiveAction, 32 bytes: ActionType, ItemIndex, Arg1 (the frames left), Arg2 (EFF_ADD_SPARKS), the colour in the first three
// bytes of the twelve of Coords.From, the place in Coords.To. cbSaveMyData moves the records in use to the front.
int32_t NGCleanerWriteSparks(std::vector<uint16_t> &out) {
	int32_t n = 0;
	for (int32_t i = 0; i < clr_sparks_count; i++) {
		if (clr_sparks[i].frames)
			clr_sparks[n++] = clr_sparks[i];
	}
	for (int32_t i = n; i < clr_sparks_count; i++)
		clr_sparks[i] = {};
	clr_sparks_count = n;
	clr_sparks_steal = 0;
	for (int32_t i = 0; i < n; i++) {
		const CLR_SPARKS &one = clr_sparks[i];
		const uint16_t head[10] = {CLR_AXN_ADD_EFFECT, (uint16_t)one.item_number, one.frames, CLR_EFF_ADD_SPARKS, 242 | 251 << 8, 0, 0, 0, 0, 0};
		out.insert(out.end(), head, head + 10);
		for (const int32_t v : {one.x, one.y, one.z}) {
			out.push_back((uint16_t)((uint32_t)v & 0xffff));
			out.push_back((uint16_t)((uint32_t)v >> 16));
		}
	}
	return n;
}

bool NGCleanerReadSparks(const uint16_t *records, int32_t count) {
	if (count < 0 || count > CLR_MAX_SPARKS)
		return false;          // cbLoadMyData would write past its hundred records
	for (int32_t i = 0; i < count; i++) {
		if (records[i * CLR_RECORD_WORDS] > CLR_AXN_ADD_EFFECT)
			return false;
	}
	NGCleanerResetLevel();
	for (int32_t i = 0; i < count; i++) {
		const uint16_t *r = records + i * CLR_RECORD_WORDS;
		auto i32 = [r](int32_t k) { return (int32_t)((uint32_t)r[k] | (uint32_t)r[k + 1] << 16); };
		if (r[0] == CLR_AXN_ADD_EFFECT && r[3] == CLR_EFF_ADD_SPARKS)
			clr_sparks[i] = {r[2], (int16_t)r[1], i32(10), i32(12), i32(14)};
	}
	clr_sparks_count = count;
	return true;
}

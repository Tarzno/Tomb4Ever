#include "../../tomb4/pch.h"
#include "trng_cutscene_camera.h"

#include "../camera.h"
#include "../control.h"
#include "../draw.h"
#include "../gameflow.h"
#include "../lara.h"
#include "../../specific/3dmath.h"
#include "../../specific/file.h"
#include "trng.h"
#include "trng_cutscene_actor.h"
#include "trng_extra_state.h"

// See trng_cutscene_camera.h for where each rule below comes from in
// Tomb_NextGeneration.dll. Every constant here is read from that binary, not
// chosen to taste.

namespace {

// A shot's distance parameter is stored as parameter * 256 (0x1009cd22) and
// the polar helper turns that straight into a world offset, so one unit is a
// click. (The helper reads tomb4.exe's sine table at 0x4b34d0 raw, where a
// full sine is 4096, and divides by 1024 after a >>2 - which nets out to
// offset = sin * distance. Our own phd_sin scales the same table up to
// 16384, hence the ordinary W2V_SHIFT here.) Holding the distance in TRNG's
// own unit means the zoom commands, which add to it directly, need no
// conversion of their own.
const int32_t CUTSCENE_STORED_UNIT = 256;

// Rotation amounts are multiplied by 65536/24 - as the FLOAT at 0x1014a0dc,
// the product rounded to the nearest whole (0x10038468) - so one unit is
// fifteen degrees. Zero means a whole turn.
const float CUTSCENE_ROTATION_UNIT = 2730.666748046875f;
const int32_t CUTSCENE_FULL_TURN = 65536;

// A view angle is a four bit code: the low three bits are one of eight
// compass points, bit 3 adds the actor's own facing (0x1007e605).
const int32_t CUTSCENE_VIEW_ANGLE_SHIFT = 13;
const int32_t CUTSCENE_VIEW_ANGLE_MASK = 7;
const int32_t CUTSCENE_VIEW_ANGLE_RELATIVE = 8;

// A rotation with an amount of zero, and a freeze with no duration, both run
// until something else stops them. TRNG marks that with this value in the
// end stamp (0xf4240); here it is a flag beside the stamp, and this value is
// what the savegame record carries.
const uint32_t CUTSCENE_NO_END_STAMP = 1000000;

// The flags of a "look" shot (the SDK's StrCutsceneCamera.Flags, FCT_): who
// watches whom. 0 is an ordinary shot around its actor.
const int32_t CUTSCENE_LOOK_LEADING_AT_LARA = 1;
const int32_t CUTSCENE_LOOK_EXTRA_AT_LARA = 2;
const int32_t CUTSCENE_LOOK_LARA_AT_LEADING = 4;
const int32_t CUTSCENE_LOOK_LARA_AT_EXTRA = 8;
const int32_t CUTSCENE_LOOK_MASK = 0xf;
// A look shot's camera stands this far in front of the watcher, towards the
// one looked at (`push 0x12c`, 0x1007e7a3).
const int32_t CUTSCENE_LOOK_STEP = 300;

// A shot has no time limit (until log 930 this engine released one after 60
// seconds, which the original does not). One that runs longer than this gets
// a line in the log, once, so that a camera nothing releases can be told from
// a long scene.
const uint32_t CUTSCENE_LONG_SHOT_FRAMES = 60 * 30;

// TRNG's own form of a running move (StrCutsceneCamera: DistanceInc /
// DistanceEndFrame and the like): an increment added on every frame the shot
// is performed, and the frame stamp at which the increment becomes 0. The
// stamp is absolute, so a freeze does not stop a move's clock - what the
// freeze held back is not caught up afterwards.
struct CutsceneMove {
	int32_t inc;   // 0 = no move
	uint32_t end;  // a CutsceneNow() value
};

struct CutsceneCameraState {
	bool allocated;          // we are holding a level camera object
	bool engaged;            // a shot is running
	int16_t slot;            // which level camera object
	OBJECT_VECTOR saved;     // its contents before we took it

	int16_t actor_item[2];   // [0] leading, [1] extra
	int16_t target_item;     // the actor this shot orbits
	int32_t look_flags;      // CUTSCENE_LOOK_*, 0 for an ordinary shot
	int32_t view_angle;      // the raw four bit code
	int32_t distance;        // TRNG's stored distance (parameter * 256)
	int32_t height;          // absolute world Y of the camera
	int32_t rotation;        // accumulated, on top of the view angle

	CutsceneMove zoom;
	CutsceneMove vertical;
	CutsceneMove rotate;
	bool rotate_forever;     // the rotate move has no end stamp

	bool frozen;
	bool freeze_forever;     // the freeze has no end stamp
	uint32_t freeze_end;

	uint32_t last_performed; // TRNG's LastPerformedFrame: the shot is performed once a frame
	uint32_t last_update;    // the last frame the update ran, frozen or not (savegame only)

	// A shot read from a savegame: `restore_pending` until the after-load step
	// has put the camera object back, `rebase_pending` until the stamps - the
	// file's - have been moved to this session's clock.
	bool restore_pending;
	bool rebase_pending;
	OBJECT_VECTOR restored_camera;

	uint32_t shot_started;
	bool long_shot_logged;
	int32_t lifetime;        // updates since the shot started (trace cadence only)

	// Where we last asked the engine to put the camera, so the outcome trace
	// can tell whether it honoured the request.
	int32_t requested_x;
	int32_t requested_y;
	int32_t requested_z;
};

CutsceneCameraState cutscene = {};

bool CutsceneCameraDisabled() {
	return T4P_GETENV("T4P_DEBUG_DISABLE_CUTSCENE_CAMERA") != nullptr;
}

bool CutsceneTraceEnabled() {
	return T4P_GETENV("T4P_DEBUG_CUTSCENE_CAMERA") != nullptr;
}

// The time base. TRNG stamps with the exe's FrameCounter (0x7E70CC, through
// 0x1003bfb7), which S_DumpScreen advances - in the inventory, the pause
// screen and the save panel too, so there a menu eats a running move's time.
// That is not followed: the stamps here count GAME frames. GlobalCounter is
// that count but only sixteen bits wide, so it is widened here; the update
// runs every frame while a shot is on, which keeps the difference small.
uint32_t cutscene_clock = 0;
uint16_t cutscene_clock_seen = 0;

// 0x100b1d3a, the stamps' half: a loaded shot's four end stamps move by the
// difference between the frame the save names and the frame it is now. (TRNG
// moves its "no end" value along with them; the flags here keep it.)
void RebaseStamps() {
	cutscene.rebase_pending = false;
	const uint32_t delta = cutscene.last_update - cutscene_clock;
	cutscene.last_performed = cutscene_clock;
	cutscene.last_update = cutscene_clock;
	cutscene.zoom.end -= delta;
	cutscene.vertical.end -= delta;
	cutscene.rotate.end -= delta;
	cutscene.freeze_end -= delta;
	cutscene.shot_started = cutscene_clock;
}

uint32_t CutsceneNow() {
	const uint16_t seen = (uint16_t)GlobalCounter;
	cutscene_clock += (uint16_t)(seen - cutscene_clock_seen);
	cutscene_clock_seen = seen;
	if (cutscene.rebase_pending) {
		RebaseStamps();
	}
	return cutscene_clock;
}

ITEM_INFO* CutsceneActorItem() {
	if (cutscene.target_item < 0 || cutscene.target_item >= level_items) {
		return nullptr;
	}
	return &items[cutscene.target_item];
}

// TRNG does not own a camera of its own: it borrows one of the level's fixed
// camera objects and puts it back afterwards (0x10099d61).
bool AllocateCutsceneCamera() {
	if (cutscene.allocated) {
		return true;
	}

	if (camera.fixed) {
		for (int32_t i = 0; i < number_cameras; i++) {
			if (!(camera.fixed[i].flags & 1)) {
				continue;
			}

			cutscene.slot = (int16_t)i;
			cutscene.saved = camera.fixed[i];
			// 0x10099e0d: the borrowed object's flags become exactly 1. They
			// are in the classic save stream, so this is what a save made
			// during a shot holds for this camera on both engines.
			camera.fixed[i].flags = 1;
			cutscene.allocated = true;
			// 0x10099e1c: no LOOK while a shot holds the camera.
			ng_disabled_skills |= NG_SKILL_LOOK;

			if (CutsceneTraceEnabled()) {
				fprintf(stderr, "CUTSCENECAM: borrowed level camera %d, skills word %#x\n", i, (uint32_t)ng_disabled_skills);
				fflush(stderr);
			}
			return true;
		}
	}

	NGLog(NG_LOG_TYPE_ERROR, "Cutscene camera: the level has no fixed camera to borrow");
	return false;
}

void ReleaseCutsceneCamera() {
	if (!cutscene.allocated) {
		return;
	}

	camera.fixed[cutscene.slot] = cutscene.saved;
	cutscene.allocated = false;
	// 0x1003b5b8 clears the bit outright - also one the script had set itself
	// with flipeffect 121 while the shot ran.
	ng_disabled_skills &= (uint16_t)~NG_SKILL_LOOK;
}

void ComputePose();

void StartShot(int16_t item_number, int32_t view_angle, int32_t distance, int32_t look_flags = 0) {
	if (CutsceneCameraDisabled()) {
		return;
	}

	if (item_number < 0 || item_number >= level_items) {
		NGLog(NG_LOG_TYPE_ERROR, "Cutscene camera: item %d is not a valid actor", (int32_t)item_number);
		return;
	}

	if (!AllocateCutsceneCamera()) {
		return;
	}

	ITEM_INFO* item = &items[item_number];

	const uint32_t now = CutsceneNow();

	cutscene.engaged = true;
	cutscene.target_item = item_number;
	cutscene.look_flags = look_flags & 0xffff;
	cutscene.view_angle = view_angle & 0xffff;
	cutscene.distance = distance * CUTSCENE_STORED_UNIT;
	cutscene.rotation = 0;
	cutscene.zoom = {};
	cutscene.vertical = {};
	cutscene.rotate = {};
	cutscene.rotate_forever = false;
	cutscene.frozen = false;
	cutscene.freeze_forever = false;
	cutscene.freeze_end = 0;
	cutscene.lifetime = 0;
	cutscene.shot_started = now;
	cutscene.long_shot_logged = false;
	// The start routine performs the shot at once (0x1009ce0e) and that stamps
	// the frame; the first step of a move armed with the shot is the NEXT
	// frame's.
	cutscene.last_performed = now;
	cutscene.last_update = now;

	// The shot sits level with the top of the actor's bounding box and stays
	// at that height until a vertical command moves it (0x1009cdc8).
	int16_t* frame = GetBestFrame(item);
	cutscene.height = item->pos.y_pos + frame[2];

	// Frame the shot straight away, the way TRNG does at the end of its own
	// start routine, so the borrowed camera object never holds its old
	// position for a frame.
	ComputePose();

	if (CutsceneTraceEnabled()) {
		fprintf(stderr, "CUTSCENECAM: shot on item %d angle_code=%d distance=%d clicks height=%d look=%d\n",
		        (int32_t)item_number, view_angle, distance, cutscene.height, look_flags);
		fflush(stderr);
	}
}

// The commands (0x1009ce1a) all divide their amount by (frames + 1) and end
// at "now + frames". The frame's step is always behind a command (see
// NGStepCutsceneCamera), so the move steps in the `frames` frames that
// follow and covers amount * frames / (frames + 1) - a little short of the
// amount, there as here. TRNG keeps no remainder, so neither do we.
void ArmMove(CutsceneMove* move, int32_t amount, int32_t frames, bool clamp_to_one) {
	if (frames < 0) {
		frames = 0;   // the original divides by frames + 1 unguarded
	}
	int32_t inc = amount / (frames + 1);
	if (clamp_to_one && inc == 0) {
		inc = 1;
	}
	move->inc = inc;
	move->end = CutsceneNow() + (uint32_t)frames;
}

// One frame of a move (0x1007e53e ...): the increment is added first, then
// dropped when the end stamp is reached.
void StepMove(CutsceneMove* move, int32_t* value, uint32_t now, bool forever) {
	if (!move->inc) {
		return;
	}
	*value += move->inc;
	if (!forever && now >= move->end) {
		move->inc = 0;
	}
}

// TRNG only ever writes the borrowed camera object (0x1007e486) ...
void PlaceCameraObject(int32_t x, int32_t y, int32_t z, int16_t room_number) {
	OBJECT_VECTOR* fixed = &camera.fixed[cutscene.slot];
	fixed->x = x;
	fixed->y = y;
	fixed->z = z;
	fixed->data = room_number;

	cutscene.requested_x = x;
	cutscene.requested_y = y;
	cutscene.requested_z = z;
}

// ... and names it to the engine from its camera patch (0x100d1347).
void HandCameraToEngine() {
	// Hand the ordinary fixed-camera path this object, every frame, because
	// CalculateCamera drops back to the chase camera at the end of each one.
	//
	// The shot AIMS at the actor, not at Lara. That is what the trigger names
	// say ("look at leading actor") and what the reference footage shows -
	// the bell sits dead centre of frame while Lara drifts around it - and it
	// is why TRNG's reset routine clears the engine's camera-target item
	// (0x1003b619). Pointing the engine at the actor also gives us its target
	// height for free: the fixed-camera path aims at the middle of the item's
	// bounding box, one notch below the camera's own height at the top of it.
	camera.number = cutscene.slot;
	if (T4P_GETENV("T4P_DEBUG_CAMERA_TRACE")) {
		fprintf(stderr, "CAMSET: gc=%u TRNG cutscene camera -> number=%d\n",
		        (uint32_t)GlobalCounter, (int32_t)cutscene.slot);
		fflush(stderr);
	}
	// The five things TRNG writes (1.3.0.7 0x100d1347 = ForzaCutsceneCamera of
	// Paolone's source), and only these (log 1016): mode, camera, target, a timer
	// of -10 - RefreshCamera then ends a floor camera in whose zone Lara stands
	// instead of renewing it - and no forced trapdoor / pulley camera, which
	// FixedCamera would look through instead of the shot's object.
	//
	// NOT the speed: it keeps the 10 every CalculateCamera ends with, so from a
	// shot's second frame on the AIM goes a quarter of the way to the actor each
	// frame (exe 0x444406). With the 1 the port wrote here until then, a change of
	// the actor jumped. (The POSITION is FixedCamera's, which moves at 1.) And not
	// camera.flags, which Lara's own state sets.
	camera.type = FIXED_CAMERA;
	camera.item = CutsceneActorItem();
	camera.timer = -10;
	UseForcedFixedCamera = 0;
}

// Places the borrowed camera object for the current state of the shot. No
// move is advanced here - see NGUpdateCutsceneCamera for that.
void ComputePose() {
	ITEM_INFO* item = CutsceneActorItem();
	if (!item || !cutscene.allocated) {
		return;
	}

	if (cutscene.look_flags & CUTSCENE_LOOK_MASK) {
		// 0x1007e6ed. The watcher is chosen by the flags, in this order; the
		// shot's own item is the one looked at, and stays the camera's target.
		int32_t watcher_number = NO_ITEM;
		if (cutscene.look_flags & CUTSCENE_LOOK_LEADING_AT_LARA) {
			watcher_number = cutscene.actor_item[0];
		}
		if (cutscene.look_flags & CUTSCENE_LOOK_EXTRA_AT_LARA) {
			watcher_number = cutscene.actor_item[1];
		}
		if (cutscene.look_flags & (CUTSCENE_LOOK_LARA_AT_LEADING | CUTSCENE_LOOK_LARA_AT_EXTRA)) {
			watcher_number = lara.item_number;
		}
		// The original reads the role's item unchecked; a role taken away
		// while the shot runs (it is -1 then) leaves the camera where it is.
		if (watcher_number < 0 || watcher_number >= level_items) {
			return;
		}

		ITEM_INFO* watcher = &items[watcher_number];
		int16_t* frame = GetBestFrame(watcher);
		// mGetAngle counts from the X axis, the other way round; the quarter
		// turn makes it the heading from the watcher to the one looked at.
		int16_t heading = (int16_t)(mGetAngle(watcher->pos.x_pos, watcher->pos.z_pos, item->pos.x_pos, item->pos.z_pos) + 0x4000);

		// The step along an angle is TRNG's 0x1005731f: the exe's sine table
		// at a quarter of its scale (phd_sin is four times the table), times
		// distance / 1024 as a float, truncated.
		const double scale = (double)(float)((double)CUTSCENE_LOOK_STEP / 1024.0);
		int32_t x = watcher->pos.x_pos + (int32_t)((double)(phd_sin(heading) >> 4) * scale);
		int32_t z = watcher->pos.z_pos + (int32_t)((double)(phd_cos(heading) >> 4) * scale);
		int32_t y = watcher->pos.y_pos + frame[2];

		// The watcher's room, as it is: the original asks no floor here.
		PlaceCameraObject(x, y, z, watcher->room_number);

		if (CutsceneTraceEnabled() && (cutscene.lifetime % 15) == 0) {
			fprintf(stderr, "CUTSCENECAM: f=%d look=%d watcher=%d (%d,%d,%d) at item %d (%d,%d,%d) heading=%d cam=(%d,%d,%d) room=%d\n",
			        cutscene.lifetime, cutscene.look_flags, watcher_number,
			        watcher->pos.x_pos, watcher->pos.y_pos, watcher->pos.z_pos,
			        (int32_t)cutscene.target_item, item->pos.x_pos, item->pos.y_pos, item->pos.z_pos,
			        (int32_t)heading, x, y, z, (int32_t)watcher->room_number);
			fflush(stderr);
		}
		return;
	}

	int16_t angle = (int16_t)((cutscene.view_angle & CUTSCENE_VIEW_ANGLE_MASK) << CUTSCENE_VIEW_ANGLE_SHIFT);
	if (cutscene.view_angle & CUTSCENE_VIEW_ANGLE_RELATIVE) {
		angle += item->pos.y_rot;
	}
	angle += (int16_t)cutscene.rotation;

	// 64 bit only so that an absurd scripted zoom cannot overflow the
	// intermediate; the result is always a sane world coordinate.
	int64_t radius = (int64_t)cutscene.distance;
	int32_t x = item->pos.x_pos + (int32_t)((radius * phd_sin(angle)) >> W2V_SHIFT);
	int32_t z = item->pos.z_pos + (int32_t)((radius * phd_cos(angle)) >> W2V_SHIFT);
	int32_t y = cutscene.height;

	int16_t room_number = item->room_number;
	GetFloor(x, y, z, &room_number);

	PlaceCameraObject(x, y, z, room_number);

	if (CutsceneTraceEnabled() && (cutscene.lifetime % 15) == 0) {
		fprintf(stderr, "CUTSCENECAM: f=%d angle=%d radius=%d actor=(%d,%d,%d) cam=(%d,%d,%d) room=%d\n",
		        cutscene.lifetime, (int32_t)angle, cutscene.distance,
		        item->pos.x_pos, item->pos.y_pos, item->pos.z_pos, x, y, z, (int32_t)room_number);
		fflush(stderr);
	}
}

} // namespace

void NGSetCutsceneActor(int16_t item_number, int32_t role) {
	if (role < 0 || role > 1) {
		NGLog(NG_LOG_TYPE_UNIMPLEMENTED_FEATURE, "NG action 87: unknown actor role %d", role);
		return;
	}
	cutscene.actor_item[role] = item_number;

	if (CutsceneTraceEnabled()) {
		fprintf(stderr, "CUTSCENECAM: actor role %d = item %d\n", role, (int32_t)item_number);
		fflush(stderr);
	}
}

int16_t NGCutsceneActorItem(int32_t role) {
	if (role < 0 || role > 1)
		return NO_ITEM;
	int16_t item_number = cutscene.actor_item[role];
	if (item_number < 0 || item_number >= level_items)
		return NO_ITEM;
	return item_number;
}

void NGCutsceneLookAtActor(int32_t role, int32_t view_angle, int32_t distance) {
	if (role < 0 || role > 1) {
		return;
	}

	int16_t item_number = cutscene.actor_item[role];
	if (item_number < 0 || item_number >= level_items) {
		NGLog(NG_LOG_TYPE_ERROR, "Cutscene camera: no %s actor has been set",
		      role == 0 ? "leading" : "extra");
		return;
	}

	StartShot(item_number, view_angle, distance);
}

void NGCutsceneLookAtLara(int32_t view_angle, int32_t distance) {
	StartShot(lara.item_number, view_angle, distance);
}

// The role's item, or NO_ITEM with TRNG's own message (0x101696f4 ...).
static int16_t CutsceneRoleItem(int32_t role) {
	int16_t item_number = cutscene.actor_item[role];
	if (item_number < 0 || item_number >= level_items) {
		NGLog(NG_LOG_TYPE_ERROR, "ERROR: not set %s Actor role", role == 0 ? "Leading" : "Extra");
		return NO_ITEM;
	}
	return item_number;
}

// An X above 1 of 395 / 396 (log 1222): TRNG has no case for it and runs on
// with stack leftovers (see the header). The port ignores it and says so.
static bool CutsceneLookRoleValid(int32_t flipeffect, int32_t role) {
	if (role == 0 || role == 1)
		return true;
	NGLog(NG_LOG_TYPE_ERROR, "ERROR: flipeffect %d with role %d - only 0 (Leading Actor) and 1 (Extra Actor) exist; "
	      "ignored (TRNG would go on with values left over from an earlier call)", flipeffect, role);
	return false;
}

// Flipeffect 395 (0x100a7c70): the shot is started on LARA - she is the one
// looked at - with flag 1 or 2 for the watching actor.
void NGCutsceneActorLooksAtLara(int32_t role) {
	if (!CutsceneLookRoleValid(395, role) || CutsceneRoleItem(role) == NO_ITEM) {
		return;
	}
	StartShot(lara.item_number, 0, 0, role == 0 ? CUTSCENE_LOOK_LEADING_AT_LARA : CUTSCENE_LOOK_EXTRA_AT_LARA);
}

// Flipeffect 396 (0x100a7d3e): the shot is started on the ACTOR, flag 4 or 8.
void NGCutsceneLaraLooksAtActor(int32_t role) {
	if (!CutsceneLookRoleValid(396, role)) {
		return;
	}
	int16_t item_number = CutsceneRoleItem(role);
	if (item_number == NO_ITEM) {
		return;
	}
	StartShot(item_number, 0, 0, role == 0 ? CUTSCENE_LOOK_LARA_AT_LEADING : CUTSCENE_LOOK_LARA_AT_EXTRA);
}

// Flipeffect 394 (0x100a7bc4). The original, in order:
//   1. every moveable that action 86 made an actor (StrBaseSaveActors: its
//      slot's control routine was replaced by the animating one, 0x4554F0)
//      gets the slot's routine back, leaves the "basic collision" list and
//      loses its role (0x1003bc73); the list is then empty;
//   2. the camera is released (0x1003b591 - what flipeffect 384 is);
//   3. with X = 0 only: the animation swaps of flipeffect 393 are undone
//      (0x1007e942).
// 1 is NGFreeCutsceneActors (log 1238). Flipeffect 393 is not built here, so 3
// has nothing to undo: whoever builds it must undo it HERE. A role named by
// action 87 alone is kept, as in the original, and so is a basic collision
// given by action 88 to an object 86 never touched.
void NGCutsceneFreeResources(int32_t what) {
	NGFreeCutsceneActors();
	NGCutsceneCameraReset();
	if (what == 0)   // 0x100a7c64
		NGUndoAnimSwaps();

	if (CutsceneTraceEnabled()) {
		fprintf(stderr, "CUTSCENECAM: flipeffect 394, resources %d - camera released\n", what);
		fflush(stderr);
	}
}

void NGCutsceneCameraReset() {
	bool was_engaged = cutscene.engaged;

	cutscene.engaged = false;
	ReleaseCutsceneCamera();

	if (!was_engaged) {
		return;
	}

	camera.number = -1;
	camera.type = CHASE_CAMERA;
	camera.item = nullptr;
	camera.fixed_camera = 0;
	camera.speed = 1;

	if (CutsceneTraceEnabled()) {
		fprintf(stderr, "CUTSCENECAM: released back to chase camera, skills word %#x\n", (uint32_t)ng_disabled_skills);
		fflush(stderr);
	}
}

void NGCutsceneCameraMoveVertical(int32_t clicks, int32_t frames, bool up) {
	if (!cutscene.engaged) {
		NGLog(NG_LOG_TYPE_ERROR, "Cutscene camera: no shot is running, ignoring a %d click vertical move",
		      clicks);
		return;
	}

	// Positive Y is down, so raising the camera is a negative step.
	ArmMove(&cutscene.vertical, clicks * CUTSCENE_STORED_UNIT, frames, true);
	if (up) {
		cutscene.vertical.inc = -cutscene.vertical.inc;
	}
}

void NGCutsceneCameraZoom(int32_t distance, int32_t frames, bool zoom_in) {
	if (!cutscene.engaged) {
		NGLog(NG_LOG_TYPE_ERROR, "Cutscene camera: no shot is running, ignoring a %d click zoom", distance);
		return;
	}

	ArmMove(&cutscene.zoom, distance * CUTSCENE_STORED_UNIT, frames, true);
	if (zoom_in) {
		cutscene.zoom.inc = -cutscene.zoom.inc;
	}
}

void NGCutsceneCameraRotate(int32_t amount, int32_t frames, bool right) {
	if (!cutscene.engaged) {
		NGLog(NG_LOG_TYPE_ERROR, "Cutscene camera: no shot is running, ignoring a %d step rotation", amount);
		return;
	}

	// An amount of zero is "keep turning", one full revolution every
	// (frames + 1) frames, until the shot ends.
	int32_t total = (amount == 0) ? CUTSCENE_FULL_TURN : (int32_t)lroundf((float)amount * CUTSCENE_ROTATION_UNIT);

	// Every rotate command starts again from the shot's base angle.
	cutscene.rotation = 0;

	ArmMove(&cutscene.rotate, total, frames, false);
	cutscene.rotate_forever = (amount == 0);
	if (!right) {
		cutscene.rotate.inc = -cutscene.rotate.inc;
	}
}

void NGCutsceneCameraFreeze(int32_t frames) {
	if (!cutscene.engaged) {
		return;
	}

	// 0x1009cfa9: the freeze ends at "now + frames", or never.
	cutscene.frozen = true;
	cutscene.freeze_forever = (frames <= 0);
	cutscene.freeze_end = cutscene.freeze_forever ? 0 : CutsceneNow() + (uint32_t)frames;
}

void NGCutsceneCameraUnfreeze() {
	cutscene.frozen = false;
	cutscene.freeze_forever = false;
	cutscene.freeze_end = 0;
}

bool NGIsCutsceneCameraActive() {
	return cutscene.engaged && cutscene.allocated && !CutsceneCameraDisabled();
}

// The shot's frame (TRNG 0x1007e486, called at the top of its own per-frame
// cycle, 0x1007b53c). Where that sits in a frame decides how many steps a
// move gets, and it is the same place here: the very top of the control
// loop's iteration, where the frame counter is advanced (the cycle is hooked
// on that increment, stub 0x100c476b) - BEFORE the frame's floor triggers,
// Organizers and GlobalTriggers. It runs whether or not the engine's camera
// does (a flyby): the stamps go on.
void NGStepCutsceneCamera() {
	if (!NGIsCutsceneCameraActive()) {
		return;
	}

	if (!CutsceneActorItem()) {
		NGCutsceneCameraReset();
		return;
	}

	const uint32_t now = CutsceneNow();
	cutscene.lifetime++;

	if (!cutscene.long_shot_logged && now - cutscene.shot_started > CUTSCENE_LONG_SHOT_FRAMES) {
		cutscene.long_shot_logged = true;
		NGLog(NG_LOG_TYPE_PRINT, "Cutscene camera: a shot on item %d has run for more than 60 seconds - it stays until flipeffect 384 or 394 releases it",
		      (int32_t)cutscene.target_item);
	}

	// A timed freeze is over when its stamp is reached (0x1007e4c0).
	if (cutscene.frozen && !cutscene.freeze_forever && now >= cutscene.freeze_end) {
		cutscene.frozen = false;
		cutscene.freeze_end = 0;
	}
	cutscene.last_update = now;

	// A freeze leaves the camera object exactly where it is: TRNG skips the
	// whole routine (0x1007e4f2), and the moves' end stamps pass meanwhile. So
	// does a frame already performed (0x1007e503) - the frame a savegame
	// resumes in.
	if (cutscene.frozen || now == cutscene.last_performed) {
		return;
	}
	cutscene.last_performed = now;

	// A look shot skips the three moves (0x1007e52e).
	if (!(cutscene.look_flags & CUTSCENE_LOOK_MASK)) {
		StepMove(&cutscene.zoom, &cutscene.distance, now, false);
		StepMove(&cutscene.vertical, &cutscene.height, now, false);
		StepMove(&cutscene.rotate, &cutscene.rotation, now, cutscene.rotate_forever);
	}

	ComputePose();
}

void NGUpdateCutsceneCamera() {
	if (!NGIsCutsceneCameraActive()) {
		return;
	}

	if (!CutsceneActorItem()) {
		NGCutsceneCameraReset();
		return;
	}

	HandCameraToEngine();
}

// ---------------------------------------------------------------------------
// Savegame: TRNG's chunks 0x804B (the two roles) and 0x804A (the shot - its
// StrCutsceneCamera as it stands in memory, 138 bytes packed). Written only
// while a shot is active (0x100673d3); a save without one loads with no
// roles, on both engines.
//
//   +0x00 u8  a camera object is borrowed      +0x25 i32 view angle code
//   +0x01 u8  a shot is active                 +0x29 i32 distance
//   +0x02 u8  frozen                           +0x2d i32 its increment
//   +0x03 u16 FCT_ flags (a look shot)         +0x31 u32 its end stamp
//   +0x05 u32 the freeze's end stamp           +0x35 i32 height (absolute Y)
//   +0x09 i32 the borrowed camera's index      +0x39 / +0x3d increment, end
//   +0x0d i32 the target item                  +0x41 i32 rotation
//   +0x11 the camera object's ORIGINAL 16      +0x45 / +0x49 increment, end
//         bytes (x, y, z, room, flags)         +0x4d u32 the frame last performed
//   +0x21 a pointer there - 0 here             +0x51 the camera object NOW
//
// The 41 bytes after +0x61 were not seen used and are written as 0.
// ---------------------------------------------------------------------------

namespace {

void Put16(uint8_t* blob, int32_t at, uint32_t value) {
	blob[at] = (uint8_t)value;
	blob[at + 1] = (uint8_t)(value >> 8);
}

void Put32(uint8_t* blob, int32_t at, uint32_t value) {
	Put16(blob, at, value);
	Put16(blob, at + 2, value >> 16);
}

uint32_t Get16(const uint8_t* blob, int32_t at) {
	return (uint32_t)blob[at] | ((uint32_t)blob[at + 1] << 8);
}

uint32_t Get32(const uint8_t* blob, int32_t at) {
	return Get16(blob, at) | (Get16(blob, at + 2) << 16);
}

void PutCamera(uint8_t* blob, int32_t at, const OBJECT_VECTOR* fixed) {
	Put32(blob, at, (uint32_t)fixed->x);
	Put32(blob, at + 4, (uint32_t)fixed->y);
	Put32(blob, at + 8, (uint32_t)fixed->z);
	Put16(blob, at + 12, (uint16_t)fixed->data);
	Put16(blob, at + 14, (uint16_t)fixed->flags);
}

void GetCamera(const uint8_t* blob, int32_t at, OBJECT_VECTOR* fixed) {
	fixed->x = (int32_t)Get32(blob, at);
	fixed->y = (int32_t)Get32(blob, at + 4);
	fixed->z = (int32_t)Get32(blob, at + 8);
	fixed->data = (int16_t)Get16(blob, at + 12);
	fixed->flags = (int16_t)Get16(blob, at + 14);
}

// A real end stamp must not read as "no end".
uint32_t StampOut(uint32_t stamp) {
	return stamp == CUTSCENE_NO_END_STAMP ? CUTSCENE_NO_END_STAMP + 1 : stamp;
}

} // namespace

bool NGCutsceneCameraWriteSave(int32_t roles[2], uint8_t* blob) {
	if (!cutscene.engaged || !cutscene.allocated || !camera.fixed) {
		return false;
	}
	CutsceneNow();   // a shot loaded and saved again before its first frame: its stamps are settled first

	roles[0] = cutscene.actor_item[0];
	roles[1] = cutscene.actor_item[1];

	memset(blob, 0, NG_CUTSCENE_CAMERA_SAVE_SIZE);
	blob[0] = 1;
	blob[1] = 1;
	blob[2] = cutscene.frozen ? 1 : 0;
	Put16(blob, 0x03, (uint32_t)cutscene.look_flags);
	Put32(blob, 0x05, !cutscene.frozen ? 0 : cutscene.freeze_forever ? CUTSCENE_NO_END_STAMP : StampOut(cutscene.freeze_end));
	Put32(blob, 0x09, (uint32_t)(int32_t)cutscene.slot);
	Put32(blob, 0x0d, (uint32_t)(int32_t)cutscene.target_item);
	PutCamera(blob, 0x11, &cutscene.saved);
	Put32(blob, 0x25, (uint32_t)cutscene.view_angle);
	Put32(blob, 0x29, (uint32_t)cutscene.distance);
	Put32(blob, 0x2d, (uint32_t)cutscene.zoom.inc);
	Put32(blob, 0x31, StampOut(cutscene.zoom.end));
	Put32(blob, 0x35, (uint32_t)cutscene.height);
	Put32(blob, 0x39, (uint32_t)cutscene.vertical.inc);
	Put32(blob, 0x3d, StampOut(cutscene.vertical.end));
	Put32(blob, 0x41, (uint32_t)cutscene.rotation);
	Put32(blob, 0x45, (uint32_t)cutscene.rotate.inc);
	Put32(blob, 0x49, cutscene.rotate_forever ? CUTSCENE_NO_END_STAMP : StampOut(cutscene.rotate.end));
	// The reader moves every stamp by "this frame - the frame it is then". The
	// original writes the frame the shot was last PERFORMED, which stands
	// still during a freeze - so a save made during a freeze starts the freeze
	// over when loaded. Written here is the last frame the update ran, frozen
	// or not, and with it either engine resumes with the time that was left.
	Put32(blob, 0x4d, cutscene.last_update);
	PutCamera(blob, 0x51, &camera.fixed[cutscene.slot]);

	if (CutsceneTraceEnabled()) {
		fprintf(stderr, "CUTSCENECAM: saved - item %d look=%d frozen=%d camera %d, frame %u, ends zoom %u height %u rotate %u freeze %u\n",
		        (int32_t)cutscene.target_item, cutscene.look_flags, (int32_t)cutscene.frozen, (int32_t)cutscene.slot,
		        cutscene.last_update, Get32(blob, 0x31), Get32(blob, 0x3d), Get32(blob, 0x49), Get32(blob, 0x05));
		fflush(stderr);
	}
	return true;
}

// 0x100b2b65: the two roles, as the file has them.
void NGCutsceneCameraRestoreRoles(int32_t leading, int32_t extra) {
	cutscene.actor_item[0] = (leading >= 0 && leading < level_items) ? (int16_t)leading : NO_ITEM;
	cutscene.actor_item[1] = (extra >= 0 && extra < level_items) ? (int16_t)extra : NO_ITEM;
}

// 0x100b2b3d copies the record over the live one; the camera object is taken
// again by NGCutsceneCameraAfterLoad, once every chunk has been read.
void NGCutsceneCameraRestoreShot(const uint8_t* blob) {
	if (CutsceneCameraDisabled()) {
		return;
	}
	// The writer makes the record only for an active shot, which holds a camera.
	if (blob[0] != 1 || blob[1] != 1) {
		return;
	}

	const int32_t slot = (int32_t)Get32(blob, 0x09);
	const int32_t target = (int32_t)Get32(blob, 0x0d);
	if (!camera.fixed || slot < 0 || slot >= number_cameras || target < 0 || target >= level_items) {
		NGLog(NG_LOG_TYPE_ERROR, "savegame chunk 0x804A: camera %d or item %d is not in this level - the cutscene shot is dropped", slot, target);
		return;
	}

	cutscene.slot = (int16_t)slot;
	cutscene.target_item = (int16_t)target;
	GetCamera(blob, 0x11, &cutscene.saved);
	cutscene.look_flags = (int32_t)Get16(blob, 0x03);
	cutscene.frozen = blob[2] != 0;
	cutscene.freeze_end = Get32(blob, 0x05);
	cutscene.freeze_forever = cutscene.frozen && cutscene.freeze_end == CUTSCENE_NO_END_STAMP;
	cutscene.view_angle = (int32_t)Get32(blob, 0x25);
	cutscene.distance = (int32_t)Get32(blob, 0x29);
	cutscene.zoom.inc = (int32_t)Get32(blob, 0x2d);
	cutscene.zoom.end = Get32(blob, 0x31);
	cutscene.height = (int32_t)Get32(blob, 0x35);
	cutscene.vertical.inc = (int32_t)Get32(blob, 0x39);
	cutscene.vertical.end = Get32(blob, 0x3d);
	cutscene.rotation = (int32_t)Get32(blob, 0x41);
	cutscene.rotate.inc = (int32_t)Get32(blob, 0x45);
	cutscene.rotate.end = Get32(blob, 0x49);
	cutscene.rotate_forever = cutscene.rotate.end == CUTSCENE_NO_END_STAMP;
	cutscene.last_performed = Get32(blob, 0x4d);
	cutscene.last_update = cutscene.last_performed;
	GetCamera(blob, 0x51, &cutscene.restored_camera);
	cutscene.restore_pending = true;
}

// 0x100b1d3a, run by the original after a savegame is loaded when the record
// says a camera is held: the object is taken again by its index and gets the
// saved contents, LOOK is locked again, and the stamps are moved (here on the
// shot's first use - RebaseStamps). The frame the game resumes in counts as
// performed, so the first step is the next frame's.
void NGCutsceneCameraAfterLoad() {
	if (!cutscene.restore_pending) {
		return;
	}
	cutscene.restore_pending = false;

	OBJECT_VECTOR* fixed = &camera.fixed[cutscene.slot];
	*fixed = cutscene.restored_camera;
	fixed->flags = 1;
	// The object's room is the file's: one that is not in the level would be
	// read as a room by the camera code.
	if (fixed->data < 0 || fixed->data >= number_rooms) {
		fixed->data = items[cutscene.target_item].room_number;
	}

	cutscene.allocated = true;
	cutscene.engaged = true;
	cutscene.rebase_pending = true;
	cutscene.long_shot_logged = false;
	cutscene.lifetime = 0;
	ng_disabled_skills |= NG_SKILL_LOOK;

	if (CutsceneTraceEnabled()) {
		fprintf(stderr, "CUTSCENECAM: restored from the savegame - item %d look=%d frozen=%d camera %d at (%d,%d,%d) room %d, roles %d / %d, skills word %#x\n",
		        (int32_t)cutscene.target_item, cutscene.look_flags, (int32_t)cutscene.frozen, (int32_t)cutscene.slot,
		        fixed->x, fixed->y, fixed->z, (int32_t)fixed->data,
		        (int32_t)cutscene.actor_item[0], (int32_t)cutscene.actor_item[1], (uint32_t)ng_disabled_skills);
		fflush(stderr);
	}
}

void NGTraceCutsceneCameraOutcome() {
	if (!CutsceneTraceEnabled() || !NGIsCutsceneCameraActive()) {
		return;
	}

	ITEM_INFO* item = CutsceneActorItem();
	if (!item) {
		return;
	}

	int32_t drift_x = camera.pos.x - cutscene.requested_x;
	int32_t drift_y = camera.pos.y - cutscene.requested_y;
	int32_t drift_z = camera.pos.z - cutscene.requested_z;

	// Straight-line distance from the camera to the actor it is framing. This
	// should stay equal to the shot's radius; if it grows, the camera is being
	// left behind and the subject will shrink on screen.
	int32_t dx = camera.pos.x - item->pos.x_pos;
	int32_t dz = camera.pos.z - item->pos.z_pos;
	int32_t range = phd_sqrt(SQUARE(dx) + SQUARE(dz));

	if ((cutscene.lifetime % 15) == 0 || drift_x || drift_y || drift_z) {
		// What MoveCamera finds at the place the shot asks for: no floor there
		// (a wall, or outside every room), below the floor, above the ceiling.
		const OBJECT_VECTOR* fixed = &camera.fixed[cutscene.slot];
		int16_t room_number = fixed->data;
		FLOOR_INFO* floor = GetFloor(fixed->x, fixed->y, fixed->z, &room_number);
		const int32_t h = floor ? GetHeight(floor, fixed->x, fixed->y, fixed->z) : NO_HEIGHT;
		const int32_t c = floor ? GetCeiling(floor, fixed->x, fixed->y, fixed->z) : NO_HEIGHT;
		const char* where = (h == NO_HEIGHT || c == NO_HEIGHT) ? "wall" : fixed->y > h ? "below-floor" : fixed->y < c ? "above-ceiling" : "room";

		fprintf(stderr, "CUTSCENECAM/OUT: f=%d range=%d (want %d) drift=(%d,%d,%d) pos=(%d,%d,%d) room=%d target=(%d,%d,%d) asked=(%d,%d,%d) in %s room %d floor %d ceiling %d type=%d num=%d\n",
		        cutscene.lifetime, range, cutscene.distance, drift_x, drift_y, drift_z,
		        camera.pos.x, camera.pos.y, camera.pos.z, (int32_t)camera.pos.room_number,
		        camera.target.x, camera.target.y, camera.target.z,
		        fixed->x, fixed->y, fixed->z, where, (int32_t)room_number, h, c,
		        (int32_t)camera.type, (int32_t)camera.number);
		fflush(stderr);
	}
}

void NGDebugCutsceneShotList() {
	const char* path = T4P_GETENV("T4P_DEBUG_SHOT_LIST");
	if (!path || gfCurrentLevel == 0) {
		return;
	}

	static FILE* file = nullptr;
	static bool opened = false;
	static char line[256];
	static int32_t line_frame = -1;   // the line waiting for its frame, -1 = read the next

	if (!opened) {
		opened = true;
		file = fopen(path, "r");
		if (!file) {
			fprintf(stderr, "SHOTLIST: cannot open %s\n", path);
		}
	}

	while (file) {
		if (line_frame < 0) {
			if (!fgets(line, sizeof(line), file)) {
				fclose(file);
				file = nullptr;
				return;
			}
			if (char* comment = strchr(line, '#')) {
				*comment = 0;
			}
			if (sscanf(line, "%d", &line_frame) != 1) {
				line_frame = -1;
				continue;
			}
		}
		if ((int32_t)GlobalCounter < line_frame) {
			return;
		}

		char* save = nullptr;
		strtok_r(line, " \t\r\n", &save);
		const char* actor = strtok_r(nullptr, " \t\r\n", &save);
		const int32_t frame = line_frame;
		line_frame = -1;
		if (!actor || !strcmp(actor, "off")) {
			NGCutsceneCameraReset();
			fprintf(stderr, "SHOTLIST: gc=%u line %d off\n", (uint32_t)GlobalCounter, frame);
			continue;
		}

		const int32_t item_number = actor[0] == 'L' ? lara.item_number : actor[0] == 'i' ? atoi(actor + 1) : NGScriptItemIndex(atoi(actor));
		const char* angle = strtok_r(nullptr, " \t\r\n", &save);
		const char* distance = strtok_r(nullptr, " \t\r\n", &save);
		fprintf(stderr, "SHOTLIST: gc=%u line %d actor %s = item %d angle %s distance %s\n",
		        (uint32_t)GlobalCounter, frame, actor, item_number, angle ? angle : "?", distance ? distance : "?");
		fflush(stderr);
		if (!angle || !distance) {
			continue;
		}
		StartShot((int16_t)item_number, atoi(angle), atoi(distance));
		while (const char* move = strtok_r(nullptr, " \t\r\n", &save)) {
			const char* amount = strtok_r(nullptr, " \t\r\n", &save);
			const char* frames = strtok_r(nullptr, " \t\r\n", &save);
			if (!amount || !frames) {
				break;
			}
			switch (move[0]) {
				case 'u': NGCutsceneCameraMoveVertical(atoi(amount), atoi(frames), true); break;
				case 'd': NGCutsceneCameraMoveVertical(atoi(amount), atoi(frames), false); break;
				case 'i': NGCutsceneCameraZoom(atoi(amount), atoi(frames), true); break;
				case 'o': NGCutsceneCameraZoom(atoi(amount), atoi(frames), false); break;
				case 'r': NGCutsceneCameraRotate(atoi(amount), atoi(frames), true); break;
				case 'l': NGCutsceneCameraRotate(atoi(amount), atoi(frames), false); break;
			}
		}
	}
}

void NGResetCutsceneCamera() {
	cutscene = {};
	cutscene.actor_item[0] = NO_ITEM;
	cutscene.actor_item[1] = NO_ITEM;
	cutscene.target_item = NO_ITEM;
}

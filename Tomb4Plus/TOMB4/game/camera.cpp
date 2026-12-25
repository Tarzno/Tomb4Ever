#include "../tomb4/pch.h"
#include "trng/trng_flep_weapons.h"
#include "trng/trng_flep_patches.h"
#include "camera.h"
#include "../specific/3dmath.h"
#include "../specific/function_stubs.h"
#include "control.h"
#include "delstuff.h"
#include "larafire.h"
#include "sound.h"
#include "deltapak.h"
#include "draw.h"
#include "../specific/input.h"
#include "effect2.h"
#include "lara.h"
#include "savegame.h"
#include "trng/trng_cutscene_camera.h"
#include "trng/trng_extra_state.h"
#include "trng/trng_binoculars.h"
#include "trng/trng_standby.h"
#include "trng/trng_progressive_action.h"   // NGGetCameraTurn (log 1250)
#include "../tomb4/tomb4.h"
#include "../tomb4/tomb4plus/t4plus_environment.h"
#include "trng/trng_script_parser.h"
#include "../tomb4/mod_config.h"
#include "gameflow.h"
#include "sphere.h"
#include "trng/trng_plugin_camera.h"
#include "trng/trng_flep_patches.h"
#include "trng/trng_automaticfov.h"

// T4Plus
bool freeze_camera_button_pressed = false;
bool camera_frozen = false;

CAMERA_INFO camera;

GAME_VECTOR ForcedFixedCamera;
int8_t UseForcedFixedCamera;

PHD_VECTOR LaraTorchStart;
PHD_VECTOR LaraTorchEnd;
int32_t bLaraTorch;
int32_t LaraTorchIntensity;
int32_t LaraTorchYRot;

camera_type BinocularOldCamera = CHASE_CAMERA;
int32_t BinocularOn = 0;
int32_t BinocularRange = 0;
int32_t ExittingBinos = 0;
int32_t LaserSight = 0;

SHATTER_ITEM ShatterItem;

static OLD_CAMERA old_cam;
static GAME_VECTOR last_target;
static GAME_VECTOR last_ideal;
static int8_t TargetSnaps = 0;
static uint8_t CameraSnaps = 0;   // a byte counted unsigned, as the exe's (0x442B14)

static GAME_VECTOR static_lookcamp;
static GAME_VECTOR static_lookcamt;

bool tr5_camera_behaviour = false;

void InitialiseCamera() {
	MOD_LEVEL_CAMERA_INFO *mod_camera_info = get_game_mod_level_camera_info(gfCurrentLevel);

	camera_frozen = false;

	last_target.x = lara_item->pos.x_pos;
	camera.target.x = last_target.x;
	camera.shift = lara_item->pos.y_pos - BLOCK_SIZE;
	last_target.y = camera.shift;
	camera.target.y = camera.shift;
	last_target.z = lara_item->pos.z_pos;
	camera.target.z = last_target.z;
	camera.pos.y = camera.shift;
	last_target.room_number = lara_item->room_number;
	camera.target.room_number = lara_item->room_number;
	camera.pos.x = last_target.x;
	camera.pos.z = last_target.z - 100;
	camera.pos.room_number = lara_item->room_number;
	camera.target_distance = NGGetChaseCameraDistance();
	camera.item = nullptr;
	camera.number_frames = 1;
	camera.type = CHASE_CAMERA;
	camera.speed = 1;
	camera.flags = 0;
	camera.bounce = 0;
	camera.number = -1;
	if (NGFlepExePatches()->gliding_camera)   // the patch widens the store to camera.last (0x4426D3)
		camera.last = -1;
	camera.fixed_camera = 0;
	AlterFOV(NGAutomaticFovNormal());
	UseForcedFixedCamera = 0;
	bLaraTorch = 0;	// the last level's lamp, still set where Lara left it driving
	CalculateCamera();
}

// A debug warp's camera (T4P_DEBUG_KAYAK_WARP, log 1175): the target and the
// camera at a place that is no longer where the camera was following, in its
// room, as InitialiseCamera puts them for a level start - but the camera itself
// 256 above that place (not a block, which may lie above the room), and the
// rest of the camera state (type, FOV, the torch) left as it is.
void CameraReseatAt(int32_t x, int32_t y, int32_t z, int16_t room_number) {
	last_target.x = x;
	camera.target.x = x;
	camera.shift = y - BLOCK_SIZE;
	last_target.y = camera.shift;
	camera.target.y = camera.shift;
	last_target.z = z;
	camera.target.z = z;
	last_target.room_number = room_number;
	camera.target.room_number = room_number;
	camera.pos.x = x;
	camera.pos.y = y - 256;
	camera.pos.z = z - 100;
	camera.pos.room_number = room_number;
}

// TRNG's effect camera (flipeffect 123, log 923) copies the CAMERA it moved
// into the exe's Camera_CordX / Y / Z / Camera_Room (0x7FE790) - `last_ideal`,
// the place MoveCamera takes again while nothing about Lara changes.
void CameraSetLastIdeal(int32_t x, int32_t y, int32_t z, int16_t room_number, int16_t box_number) {
	last_ideal.x = x;
	last_ideal.y = y;
	last_ideal.z = z;
	last_ideal.room_number = room_number;
	last_ideal.box_number = box_number;
}

// Below the floor or above the ceiling of its sector (a wall counts as both).
static bool CameraPlaceIsSolid(const GAME_VECTOR* place) {
	int16_t room_number = place->room_number;
	FLOOR_INFO* floor = GetFloor(place->x, place->y, place->z, &room_number);

	return place->y > GetHeight(floor, place->x, place->y, place->z) || place->y < GetCeiling(floor, place->x, place->y, place->z);
}

void MoveCamera(GAME_VECTOR* ideal, int32_t speed) {
	FLOOR_INFO* floor;
	GAME_VECTOR temp1;
	GAME_VECTOR temp2;
	int32_t height, ceiling, shake, rndval, wx, wy, wz, dx, dy, dz;
	int16_t room_number;

	if (BinocularOn < 0) {
		speed = 1;
		BinocularOn++;
	}

	// FLEP "Quake camera" (stub behind 0x442721, log 748).
	NGFlepSetBounce();

	// T4Plus
	//
	// The cache below reuses the previous ideal position whenever Lara's state
	// is unchanged, on the assumption that the ideal position is a function of
	// Lara. That holds for the chase and combat cameras, but not for TRNG's
	// scripted cutscene camera: its position follows the shot's ACTOR and its
	// own orbit/zoom/vertical moves, none of which Lara is involved in. Left
	// cached, a shot freezes in place while its subject moves on - and then
	// snaps when Lara finally does something, which reads as a hard cut - and
	// an orbit around a stationary subject never happens at all.
	// A FLEP patch (0x44273F) skips the cache outright.
	bool force_camera_update = tr5_camera_behaviour || NGIsCutsceneCameraActive() || NGFlepExePatches()->camera_never_cached;

	if (!force_camera_update &&
	        old_cam.pos.x_rot == lara_item->pos.x_rot && old_cam.pos.y_rot == lara_item->pos.y_rot && old_cam.pos.z_rot == lara_item->pos.z_rot &&
	        old_cam.pos2.x_rot == lara.head_x_rot && old_cam.pos2.y_rot == lara.head_y_rot && old_cam.pos2.x_pos == lara.torso_x_rot &&
	        old_cam.pos2.y_pos == lara.torso_y_rot && old_cam.pos.x_pos == lara_item->pos.x_pos && old_cam.pos.y_pos == lara_item->pos.y_pos &&
	        old_cam.pos.z_pos == lara_item->pos.z_pos && old_cam.current_anim_state == lara_item->current_anim_state &&
	        old_cam.goal_anim_state == lara_item->goal_anim_state && old_cam.target_distance == camera.target_distance &&
	        old_cam.target_elevation == camera.target_elevation && old_cam.target_angle == camera.target_angle &&
	        camera.old_type == camera.type && BinocularOn >= 0) {
		ideal->x = last_ideal.x;
		ideal->y = last_ideal.y;
		ideal->z = last_ideal.z;
		ideal->room_number = last_ideal.room_number;
	} else {
		old_cam.pos.x_rot = lara_item->pos.x_rot;
		old_cam.pos.y_rot = lara_item->pos.y_rot;
		old_cam.pos.z_rot = lara_item->pos.z_rot;
		old_cam.pos2.x_rot = lara.head_x_rot;
		old_cam.pos2.y_rot = lara.head_y_rot;
		old_cam.pos2.x_pos = lara.torso_x_rot;
		old_cam.pos2.y_pos = lara.torso_y_rot;
		old_cam.pos.x_pos = lara_item->pos.x_pos;
		old_cam.pos.y_pos = lara_item->pos.y_pos;
		old_cam.pos.z_pos = lara_item->pos.z_pos;
		old_cam.current_anim_state = lara_item->current_anim_state;
		old_cam.goal_anim_state = lara_item->goal_anim_state;
		old_cam.target_distance = camera.target_distance;
		old_cam.target_elevation = camera.target_elevation;
		old_cam.target_angle = camera.target_angle;
		last_ideal.x = ideal->x;
		last_ideal.y = ideal->y;
		last_ideal.z = ideal->z;
		last_ideal.room_number = ideal->room_number;
	}

	camera.pos.x += (ideal->x - camera.pos.x) / speed;
	camera.pos.y += (ideal->y - camera.pos.y) / speed;
	camera.pos.z += (ideal->z - camera.pos.z) / speed;
	camera.pos.room_number = ideal->room_number;

	if (camera.bounce) {
		if (camera.bounce <= 0) {
			rndval = -camera.bounce;
			shake = rndval >> 1;
			camera.target.x += GetRandomControl() % rndval - shake;
			camera.target.y += GetRandomControl() % rndval - shake;
			camera.target.z += GetRandomControl() % rndval - shake;
			camera.bounce += 5;
		} else {
			camera.pos.y += camera.bounce;
			camera.target.y += camera.bounce;
			camera.bounce = 0;
		}
	}

	wz = camera.pos.z;
	wy = camera.pos.y;
	wx = camera.pos.x;
	room_number = camera.pos.room_number;

	if (ng_script_is_trng) {
		// TRNG's patch 0x8A (exe 0x442A2F, DLL 0x100cc675): the room found at
		// the camera's OWN height; if it is swamp the camera itself - not a
		// local copy - is lifted to a click over the swamp's top, when it is
		// lower (log 835).
		floor = GetFloor(wx, wy, wz, &room_number);

		if (T4PlusIsRoomSwamp(&room[room_number]) && camera.pos.y > room[room_number].maxceiling - CLICK_SIZE)
			camera.pos.y = room[room_number].maxceiling - CLICK_SIZE;

		wy = camera.pos.y;
	} else {
		// T4Plus - swamps, in a game whose mod config names a swamp flag. Without
		// one the probe found nothing but moved the room the walk below starts
		// from; the exe (0x442A28) starts it at the camera's own (log 1058).
		if (T4PlusLevelHasSwamps()) {
			floor = GetFloor(wx, wy + CLICK_SIZE, wz, &room_number);
			if (T4PlusIsRoomSwamp(&room[room_number])) {
				wy = room[room_number].maxceiling - CLICK_SIZE;
				floor = GetFloor(wx, wy, wz, &camera.pos.room_number);
			}
		}

		floor = GetFloor(wx, wy, wz, &room_number);
	}

	height = GetHeight(floor, wx, wy, wz);
	ceiling = GetCeiling(floor, wx, wy, wz);

	if (wy < ceiling || wy > height) {
		mgLOS(&camera.target, &camera.pos, 0);
		dx = abs(camera.pos.x - ideal->x);
		dy = abs(camera.pos.y - ideal->y);
		dz = abs(camera.pos.z - ideal->z);

		if (dx < (HALF_BLOCK_SIZE + CLICK_SIZE) && dy < (HALF_BLOCK_SIZE + CLICK_SIZE) && dz < (HALF_BLOCK_SIZE + CLICK_SIZE)) {
			temp1.x = camera.pos.x;
			temp1.y = camera.pos.y;
			temp1.z = camera.pos.z;
			temp1.room_number = camera.pos.room_number;
			temp2.x = ideal->x;
			temp2.y = ideal->y;
			temp2.z = ideal->z;
			temp2.room_number = ideal->room_number;

			// Deliberate deviation (log 1036): a fixed camera whose own place is
			// inside the ground is not taken back to it. The line from such a
			// place is never clear, so the original (0x442B0F) jumps there for one
			// frame in eight, as long as the camera stays: the picture jerks four
			// times a second. (The snap is the chase camera's; its place is always
			// in the open.)
			if (!(mgLOS(&temp2, &temp1, 0)) && !((camera.type == FIXED_CAMERA || camera.type == HEAVY_CAMERA) && CameraPlaceIsSolid(ideal))) {
				CameraSnaps++;

				if (CameraSnaps >= 8) {
					camera.pos.x = ideal->x;
					camera.pos.y = ideal->y;
					camera.pos.z = ideal->z;
					camera.pos.room_number = ideal->room_number;
					CameraSnaps = 0;
				}
			}
		}
	}

	wz = camera.pos.z;
	wy = camera.pos.y;
	wx = camera.pos.x;
	room_number = camera.pos.room_number;
	floor = GetFloor(wx, wy, wz, &room_number);
	height = GetHeight(floor, wx, wy, wz);
	ceiling = GetCeiling(floor, wx, wy, wz);

	if (wy - (CLICK_SIZE - 1) < ceiling && height < wy + (CLICK_SIZE - 1) && ceiling < height && ceiling != NO_HEIGHT && height != NO_HEIGHT)
		camera.pos.y = (height + ceiling) >> 1;
	else if (height < wy + (CLICK_SIZE - 1) && ceiling < height && ceiling != NO_HEIGHT && height != NO_HEIGHT)
		camera.pos.y = height - (CLICK_SIZE - 1);
	else if (wy - (CLICK_SIZE - 1) < ceiling && ceiling < height && ceiling != NO_HEIGHT && height != NO_HEIGHT)
		camera.pos.y = ceiling + (CLICK_SIZE - 1);
	else if (ceiling >= height || height == NO_HEIGHT || ceiling == NO_HEIGHT) {
		camera.pos.x = ideal->x;
		camera.pos.y = ideal->y;
		camera.pos.z = ideal->z;
		camera.pos.room_number = ideal->room_number;
	}

	GetFloor(camera.pos.x, camera.pos.y, camera.pos.z, &camera.pos.room_number);
	phd_LookAt(camera.pos.x, camera.pos.y, camera.pos.z, camera.target.x, camera.target.y, camera.target.z, NGGetCameraTurn());   // TRNG 1.3.1.0 (log 1250)

	if (camera.mike_at_lara) {
		if (!tr5_camera_behaviour) {
			if (camera.actual_elevation != lara.head_y_rot + lara.torso_y_rot + lara_item->pos.y_rot) {
				camera.actual_elevation = lara.head_y_rot + lara.torso_y_rot + lara_item->pos.y_rot;
			}
		}
		camera.mike_pos.x = lara_item->pos.x_pos;
		camera.mike_pos.y = lara_item->pos.y_pos;
		camera.mike_pos.z = lara_item->pos.z_pos;
	} else {
		dx = camera.target.x - camera.pos.x;
		dz = camera.target.z - camera.pos.z;
		dx = phd_atan(dz, dx);
		if (!tr5_camera_behaviour) {
			if (camera.actual_elevation != (int16_t)dx) {
				camera.actual_elevation = (int16_t)dx;
			}
		}
		camera.mike_pos.x = camera.pos.x + (phd_sin(dx) * phd_persp >> W2V_SHIFT);
		camera.mike_pos.y = camera.pos.y;
		camera.mike_pos.z = camera.pos.z + (phd_cos(dx) * phd_persp >> W2V_SHIFT);
	}

	camera.old_type = camera.type;
}

int32_t mgLOS(GAME_VECTOR* start, GAME_VECTOR* target, int32_t push) {
	FLOOR_INFO* floor;
	int32_t x, y, z, h, c, cdiff, hdiff, dx, dy, dz, clipped, nc, i;
	int16_t room_number, room_number2;

	dx = (target->x - start->x) >> 3;
	dy = (target->y - start->y) >> 3;
	dz = (target->z - start->z) >> 3;
	x = start->x;
	y = start->y;
	z = start->z;
	room_number = start->room_number;
	room_number2 = room_number;
	nc = 0;
	clipped = 0;

	for (i = 0; i < 8; i++) {
		room_number = room_number2;
		floor = GetFloor(x, y, z, &room_number2);

		// T4Plus - swamps. Not in a TRNG game: this is patch 0x92 of TRNG's
		// source, which no DLL build installs (the listing shows tomb4's own
		// code at 0x4449C9) - log 835.
		if (!ng_script_is_trng && T4PlusIsRoomSwamp(&room[room_number2])) {
			clipped = 1;
			break;
		}

		h = GetHeight(floor, x, y, z);
		c = GetCeiling(floor, x, y, z);

		if (h == NO_HEIGHT || c == NO_HEIGHT || c >= h) {
			if (!nc) {
				x += dx;
				y += dy;
				z += dz;
				continue;
			}

			clipped = 1;
			break;
		}

		if (y > h) {
			hdiff = y - h;

			if (hdiff < push)
				y = h;
			else {
				clipped = 1;
				break;
			}
		}

		if (y < c) {
			cdiff = c - y;

			if (cdiff < push)
				y = c;
			else {
				clipped = 1;
				break;
			}
		}

		nc = 1;
		x += dx;
		y += dy;
		z += dz;
	}

	if (i) {
		x -= dx;
		y -= dy;
		z -= dz;
	}

	target->x = x;
	target->y = y;
	target->z = z;
	GetFloor(x, y, z, &room_number);
	target->room_number = room_number;
	return !clipped;
}

int32_t CameraCollisionBounds(GAME_VECTOR* ideal, int32_t push, int32_t yfirst) {
	FLOOR_INFO* floor;
	int32_t wx, wy, wz, h, c;
	int16_t room_number;

	wx = ideal->x;
	wy = ideal->y;
	wz = ideal->z;

	if (yfirst) {
		room_number = ideal->room_number;
		floor = GetFloor(wx, wy, wz, &room_number);
		h = GetHeight(floor, wx, wy, wz);
		c = GetCeiling(floor, wx, wy, wz);

		if (c > wy - (CLICK_SIZE - 1) && h < wy + (CLICK_SIZE - 1) && c < h && c != NO_HEIGHT && h != NO_HEIGHT)
			wy = (h + c) >> 1;
		else if (h < wy + (CLICK_SIZE - 1) && c < h && c != NO_HEIGHT && h != NO_HEIGHT)
			wy = h - (CLICK_SIZE - 1);
		else if (c > wy - (CLICK_SIZE - 1) && c < h && c != NO_HEIGHT && h != NO_HEIGHT)
			wy = c + (CLICK_SIZE - 1);
	}

	room_number = ideal->room_number;
	floor = GetFloor(wx - push, wy, wz, &room_number);
	h = GetHeight(floor, wx - push, wy, wz);
	c = GetCeiling(floor, wx - push, wy, wz);

	if (h < wy || h == NO_HEIGHT || c == NO_HEIGHT || c >= h || wy < c)
		wx = push + (wx & ~0x3FF);

	room_number = ideal->room_number;
	floor = GetFloor(wx, wy, wz - push, &room_number);
	h = GetHeight(floor, wx, wy, wz - push);
	c = GetCeiling(floor, wx, wy, wz - push);

	if (h < wy || h == NO_HEIGHT || c == NO_HEIGHT || c >= h || wy < c)
		wz = push + (wz & ~0x3FF);

	room_number = ideal->room_number;
	floor = GetFloor(wx + push, wy, wz, &room_number);
	h = GetHeight(floor, wx + push, wy, wz);
	c = GetCeiling(floor, wx + push, wy, wz);

	if (h < wy || h == NO_HEIGHT || c == NO_HEIGHT || c >= h || wy < c)
		wx = (wx | 0x3FF) - push;

	room_number = ideal->room_number;
	floor = GetFloor(wx, wy, wz + push, &room_number);
	h = GetHeight(floor, wx, wy, wz + push);
	c = GetCeiling(floor, wx, wy, wz + push);

	if (h < wy || h == NO_HEIGHT || c == NO_HEIGHT || c >= h || wy < c)
		wz = (wz | 0x3FF) - push;

	if (!yfirst) {
		room_number = ideal->room_number;
		floor = GetFloor(wx, wy, wz, &room_number);
		h = GetHeight(floor, wx, wy, wz);
		c = GetCeiling(floor, wx, wy, wz);

		if (c > wy - (CLICK_SIZE - 1) && h < wy + (CLICK_SIZE - 1) && c < h && c != NO_HEIGHT && h != NO_HEIGHT)
			wy = (h + c) >> 1;
		else if (h < wy + (CLICK_SIZE - 1) && c < h && c != NO_HEIGHT && h != NO_HEIGHT)
			wy = h - (CLICK_SIZE - 1);
		else if (c > wy - (CLICK_SIZE - 1) && c < h && c != NO_HEIGHT && h != NO_HEIGHT)
			wy = c + (CLICK_SIZE - 1);
	}

	room_number = ideal->room_number;
	floor = GetFloor(wx, wy, wz, &room_number);
	h = GetHeight(floor, wx, wy, wz);
	c = GetCeiling(floor, wx, wy, wz);

	if (h < wy || wy < c || h == NO_HEIGHT || c == NO_HEIGHT || c >= h)
		return 1;

	GetFloor(wx, wy, wz, &ideal->room_number);
	ideal->x = wx;
	ideal->y = wy;
	ideal->z = wz;
	return 0;
}

// The lamp of the binoculars and of the vehicles' headlights: exe 0x445040 only
// notes where it stands, where it points and how bright it is; the drawing adds
// one spot light to every room and object (T4PTorchBeam, lighting.cpp; log 1043).
// Upstream had the PlayStation's routine here instead: a chain of round dynamic
// lights, every sixth step along the beam.
void LaraTorch(PHD_VECTOR* Soffset, PHD_VECTOR* Eoffset, int16_t yrot, int32_t brightness) {
	bLaraTorch = 1;
	LaraTorchStart = *Soffset;
	LaraTorchEnd = *Eoffset;
	LaraTorchIntensity = brightness;
	LaraTorchYRot = yrot;

	if (T4P_GETENV("T4P_DEBUG_TORCH") && (GlobalCounter % 30) == 0) {
		fprintf(stderr, "TORCH: gc=%u from (%d,%d,%d) to (%d,%d,%d) brightness %d\n", (uint32_t)GlobalCounter,
		        (int32_t)Soffset->x, (int32_t)Soffset->y, (int32_t)Soffset->z,
		        (int32_t)Eoffset->x, (int32_t)Eoffset->y, (int32_t)Eoffset->z, brightness);
		fflush(stderr);
	}
}

void UpdateCameraElevation() {
	PHD_VECTOR pos;
	PHD_VECTOR pos1;
	if (camera.lara_node != -1) {
		pos.x = 0;
		pos.y = 0;
		pos.z = 0;
		if (camera.item != NULL) {
			GetJointAbsPosition(camera.item, &pos, camera.lara_node);
		} else {
			GetLaraJointPos(&pos, camera.lara_node);
		}
		pos1.x = 0;
		pos1.y = -CLICK_SIZE;
		pos1.z = (BLOCK_SIZE * 2);
		if (camera.item != NULL) {
			GetJointAbsPosition(camera.item, &pos1, camera.lara_node);
		} else {
			GetLaraJointPos(&pos1, camera.lara_node);
		}
		pos.z = pos1.z - pos.z;
		pos.x = pos1.x - pos.x;
		camera.actual_angle = (int16_t)(camera.target_angle + phd_atan(pos.z, pos.x));
	} else {
		camera.actual_angle = lara_item->pos.y_rot + camera.target_angle;
	}
	camera.actual_elevation += (camera.target_elevation - camera.actual_elevation) >> 3;
}


void ChaseCamera(ITEM_INFO* item) {
	FLOOR_INFO* floor;
	GAME_VECTOR ideal;
	GAME_VECTOR ideals[MAX_CAMERA_CHASE_IDEALS];
	GAME_VECTOR temp[2];
	int32_t distance, dx, dz, farthest, farthestnum, h, c, wx, wy, wz;
	int16_t angle, room_number;

	MOD_LEVEL_CAMERA_INFO* mod_camera_info = get_game_mod_level_camera_info(gfCurrentLevel);


	if (!camera.target_elevation)
		camera.target_elevation = NGGetChaseCameraVerticalOrientation();

	camera.target_elevation += item->pos.x_rot;

	if (tr5_camera_behaviour) {
		UpdateCameraElevation();
	}

	if (tr5_camera_behaviour) {
		if (camera.actual_elevation > DEGREES_TO_ROTATION(85))
			camera.actual_elevation = DEGREES_TO_ROTATION(85);
		else if (camera.actual_elevation < -DEGREES_TO_ROTATION(85))
			camera.actual_elevation = -DEGREES_TO_ROTATION(85);

		distance = camera.target_distance * phd_cos(camera.actual_elevation) >> W2V_SHIFT;
	} else {
		if (camera.target_elevation > DEGREES_TO_ROTATION(85))
			camera.target_elevation = DEGREES_TO_ROTATION(85);
		else if (camera.target_elevation < -DEGREES_TO_ROTATION(85))
			camera.target_elevation = -DEGREES_TO_ROTATION(85);

		distance = camera.target_distance * phd_cos(camera.target_elevation) >> W2V_SHIFT;
	}

	// T4Plus - swamps (only where a level can have one: log 1058)
	if (T4PlusLevelHasSwamps()) {
		room_number = camera.target.room_number;
		floor = GetFloor(camera.target.x, camera.target.y + CLICK_SIZE, camera.target.z, &room_number);

		if (T4PlusIsRoomSwamp(&room[room_number])) {
			camera.target.y = room[room_number].maxceiling - CLICK_SIZE;
		}
	}

	wx = camera.target.x;
	wy = camera.target.y;
	wz = camera.target.z;
	floor = GetFloor(wx, wy, wz, &camera.target.room_number);
	h = GetHeight(floor, wx, wy, wz);
	c = GetCeiling(floor, wx, wy, wz);

	if (!tr5_camera_behaviour) {
		if (c + 16 > h - 16 && h != NO_HEIGHT && c != NO_HEIGHT) {
			camera.target.y = (h + c) >> 1;
			camera.target_elevation = 0;
		} else if (wy > h - 16 && h != NO_HEIGHT) {
			camera.target.y = h - 16;
			camera.target_elevation = 0;
		} else if (wy < c + 16 && c != NO_HEIGHT) {
			camera.target.y = c + 16;
			camera.target_elevation = 0;
		}

		wx = camera.target.x;
		wy = camera.target.y;
		wz = camera.target.z;
	}

	GetFloor(wx, wy, wz, &camera.target.room_number);
	room_number = camera.target.room_number;
	floor = GetFloor(wx, wy, wz, &room_number);
	h = GetHeight(floor, wx, wy, wz);
	c = GetCeiling(floor, wx, wy, wz);

	if (wy < c || wy > h || c >= h || h == NO_HEIGHT || c == NO_HEIGHT) {
		if (tr5_camera_behaviour) {
			TargetSnaps++;
		}
		camera.target.x = last_target.x;
		camera.target.y = last_target.y;
		camera.target.z = last_target.z;
		camera.target.room_number = last_target.room_number;
	} else {
		TargetSnaps = 0;
	}

	if (tr5_camera_behaviour) {
		for (int32_t i = 0; i < MAX_CAMERA_CHASE_IDEALS; i++)
			ideals[i].y = camera.target.y + (camera.target_distance * phd_sin(camera.actual_elevation) >> W2V_SHIFT);
	} else {
		for (int32_t i = 0; i < MAX_CAMERA_CHASE_IDEALS; i++)
			ideals[i].y = (camera.target_distance * phd_sin(camera.target_elevation) >> W2V_SHIFT) + camera.target.y;
	}

	farthest = 0x7FFFFFFF;
	farthestnum = 0;

	for (int32_t i = 0; i < MAX_CAMERA_CHASE_IDEALS; i++) {
		if (i) {
			angle = (i - 1) << W2V_SHIFT;
		} else {
			if (tr5_camera_behaviour) {
				angle = camera.actual_angle;
			} else {
				// HOrientCam, from PARAM_SET_CAMERA while one is active and
				// from the level's CUST_CAMERA otherwise, offsets the chase
				// camera's facing relative to Lara. Both are IGNORE in every
				// installed level, so this adds 0 today.
				angle = camera.target_angle + item->pos.y_rot + NGGetChaseCameraHorizontalOrientation();
			}
		}

		ideals[i].x = camera.target.x - ((distance * phd_sin(angle)) >> W2V_SHIFT);
		ideals[i].z = camera.target.z - ((distance * phd_cos(angle)) >> W2V_SHIFT);
		ideals[i].room_number = camera.target.room_number;

		if (mgLOS(&camera.target, &ideals[i], 200)) {
			temp[0].x = ideals[i].x;
			temp[0].y = ideals[i].y;
			temp[0].z = ideals[i].z;
			temp[0].room_number = ideals[i].room_number;
			temp[1].x = camera.pos.x;
			temp[1].y = camera.pos.y;
			temp[1].z = camera.pos.z;
			temp[1].room_number = camera.pos.room_number;

			if (!tr5_camera_behaviour) {
				if (!i) {
					farthestnum = 0;
					break;
				}
			}

			if (mgLOS(&temp[0], &temp[1], 0)) {
				if (tr5_camera_behaviour) {
					if (!i) {
						farthestnum = 0;
						break;
					}
				}

				dx = SQUARE(camera.pos.x - ideals[i].x);
				dz = SQUARE(camera.pos.z - ideals[i].z);
				dz += dx;

				if (dz < farthest) {
					farthest = dz;
					farthestnum = i;
				}
			}
		} else if (!i) {
			temp[0].x = ideals[i].x;
			temp[0].y = ideals[i].y;
			temp[0].z = ideals[i].z;
			temp[0].room_number = ideals[i].room_number;
			temp[1].x = camera.pos.x;
			temp[1].y = camera.pos.y;
			temp[1].z = camera.pos.z;
			temp[1].room_number = camera.pos.room_number;

			if (!tr5_camera_behaviour || mgLOS(&temp[0], &temp[1], 0)) {
				dx = SQUARE(camera.target.x - ideals[i].x);
				dz = SQUARE(camera.target.z - ideals[i].z);
				dz += dx;

				if (dz > 0x90000) {
					farthestnum = 0;
					break;
				}
			}
		}
	}

	ideal.x = ideals[farthestnum].x;
	ideal.y = ideals[farthestnum].y;
	ideal.z = ideals[farthestnum].z;
	ideal.room_number = ideals[farthestnum].room_number;

	// T4P_DEBUG_CHASE_CAM - which of the five chase ideals won, the world angle
	// ideal 0 was built from, and how far CameraCollisionBounds then moved it.
	//
	// `ideal0_angle` vs `yrot` is the line that matters: they are equal for a
	// normal behind-the-back camera, and any constant difference between them is
	// an override (camera.target_angle from a Lara state routine, or TRNG's
	// HOrientCam via NGGetChaseCameraHorizontalOrientation). That difference is
	// what identified TRBiohazard's stuck side-on camera in log 519.
	int32_t dbg_pre_x = ideal.x, dbg_pre_z = ideal.z;
	CameraCollisionBounds(&ideal, (CLICK_SIZE + HALF_CLICK_SIZE), 1);
	if (T4P_GETENV("T4P_DEBUG_CHASE_CAM")) {
		fprintf(stderr, "CHASECAM: gc=%u farthestnum=%d ideal0_angle=%d yrot=%d tgt=(%d,%d,%d)r%d "
		        "pre=(%d,%d) post=(%d,%d,%d)r%d campos=(%d,%d,%d)r%d speed=%d\n",
		        (uint32_t)GlobalCounter, farthestnum,
		        (int32_t)(int16_t)(camera.target_angle + item->pos.y_rot + NGGetChaseCameraHorizontalOrientation()),
		        (int32_t)item->pos.y_rot,
		        camera.target.x, camera.target.y, camera.target.z, (int32_t)camera.target.room_number,
		        dbg_pre_x, dbg_pre_z, ideal.x, ideal.y, ideal.z, (int32_t)ideal.room_number,
		        camera.pos.x, camera.pos.y, camera.pos.z, (int32_t)camera.pos.room_number,
		        (int32_t)camera.speed);
		fflush(stderr);
	}

	// FLEP "Enable gliding camera" (0x4431DB / 0x44365D, log 750): no snap back
	// from a fixed camera that has "glide out" (flag 4).
	if (camera.old_type == FIXED_CAMERA && !(NGFlepExePatches()->gliding_camera && camera.last != -1 &&
	                                         (camera.fixed[camera.last].flags & 4)))
		camera.speed = 1;

	MoveCamera(&ideal, camera.speed);
}

void CombatCamera(ITEM_INFO* item) {
	FLOOR_INFO* floor;
	GAME_VECTOR ideal;
	GAME_VECTOR ideals[MAX_CAMERA_CHASE_IDEALS];
	GAME_VECTOR temp[2];
	int32_t distance, dx, dz, farthest, farthestnum, h, c, wx, wy, wz;
	int16_t angle, room_number;

	MOD_LEVEL_CAMERA_INFO *mod_camera_info = get_game_mod_level_camera_info(gfCurrentLevel);

	camera.target.x = item->pos.x_pos;
	camera.target.z = item->pos.z_pos;

	if (lara.target) {
		if (tr5_camera_behaviour) {
			camera.target_angle = lara.target_angles[0];
		} else {
			camera.target_angle = lara.target_angles[0] + item->pos.y_rot;
		}
		camera.target_elevation = lara.target_angles[1] + item->pos.x_rot;
	} else {
		if (tr5_camera_behaviour) {
			camera.target_angle = lara.head_y_rot + lara.torso_y_rot;
			if (!tomb4.combat_cam_tilt) {
				camera.target_elevation = lara.head_x_rot + lara.torso_x_rot + item->pos.x_rot + mod_camera_info->chase_camera_vertical_orientation;
			} else {
				camera.target_elevation = lara.head_x_rot + lara.torso_x_rot + item->pos.x_rot + mod_camera_info->combat_camera_vertical_orientation;
			}
			camera.target_elevation = lara.head_x_rot + lara.torso_x_rot + item->pos.x_rot - DEGREES_TO_ROTATION(15);
		} else {
			camera.target_angle = lara.head_y_rot + lara.torso_y_rot + item->pos.y_rot;
			if (!tomb4.combat_cam_tilt) {
				camera.target_elevation = lara.torso_x_rot + item->pos.x_rot + lara.head_x_rot + mod_camera_info->chase_camera_vertical_orientation;
			} else {
				camera.target_elevation = lara.torso_x_rot + item->pos.x_rot + lara.head_x_rot + mod_camera_info->combat_camera_vertical_orientation;
			}
		}
	}


	// T4Plus - swamps (only where a level can have one: log 1058)
	if (T4PlusLevelHasSwamps()) {
		room_number = camera.target.room_number;
		floor = GetFloor(camera.target.x, camera.target.y + CLICK_SIZE, camera.target.z, &room_number);

		if (T4PlusIsRoomSwamp(&room[room_number])) {
			camera.target.y = room[room_number].maxceiling - CLICK_SIZE;
		}
	}

	wx = camera.target.x;
	wy = camera.target.y;
	wz = camera.target.z;
	floor = GetFloor(wx, wy, wz, &camera.target.room_number);
	h = GetHeight(floor, wx, wy, wz);
	c = GetCeiling(floor, wx, wy, wz);

	if (c + QUARTER_CLICK_SIZE > h - QUARTER_CLICK_SIZE && h != NO_HEIGHT && c != NO_HEIGHT) {
		camera.target.y = (c + h) >> 1;
		camera.target_elevation = 0;
	} else if (camera.target.y > h - QUARTER_CLICK_SIZE && h != NO_HEIGHT) {
		camera.target.y = h - QUARTER_CLICK_SIZE;
		camera.target_elevation = 0;
	} else if (camera.target.y < c + QUARTER_CLICK_SIZE && c != NO_HEIGHT) {
		camera.target.y = c + QUARTER_CLICK_SIZE;
		camera.target_elevation = 0;
	}

	wx = camera.target.x;
	wy = camera.target.y;
	wz = camera.target.z;
	GetFloor(wx, wy, wz, &camera.target.room_number);
	room_number = camera.target.room_number;
	floor = GetFloor(wx, wy, wz, &room_number);
	h = GetHeight(floor, wx, wy, wz);
	c = GetCeiling(floor, wx, wy, wz);

	if (wy < c || wy > h || c >= h || h == NO_HEIGHT || c == NO_HEIGHT) {
		if (tr5_camera_behaviour) {
			TargetSnaps++;
		}
		camera.target.x = last_target.x;
		camera.target.y = last_target.y;
		camera.target.z = last_target.z;
		camera.target.room_number = last_target.room_number;
	} else {
		TargetSnaps = 0;
	}

	if (tr5_camera_behaviour) {
		UpdateCameraElevation();
	}
	camera.target_distance = mod_camera_info->combat_camera_distance;
	if (tr5_camera_behaviour) {
		\
		distance = camera.target_distance * phd_cos(camera.actual_elevation) >> W2V_SHIFT;
	} else {
		distance = camera.target_distance * phd_cos(camera.target_elevation) >> W2V_SHIFT;
	}

	if (tr5_camera_behaviour) {
		for (int32_t i = 0; i < MAX_CAMERA_CHASE_IDEALS; i++)
			ideals[i].y = camera.target.y + (camera.target_distance * phd_sin(camera.actual_elevation) >> W2V_SHIFT);
	} else {
		for (int32_t i = 0; i < MAX_CAMERA_CHASE_IDEALS; i++)
			ideals[i].y = (camera.target_distance * phd_sin(camera.target_elevation) >> W2V_SHIFT) + camera.target.y;
	}

	farthest = 0x7FFFFFFF;
	farthestnum = 0;

	for (int32_t i = 0; i < MAX_CAMERA_CHASE_IDEALS; i++) {
		if (i) {
			angle = (i - 1) << W2V_SHIFT;
		} else {
			if (tr5_camera_behaviour) {
				angle = camera.actual_angle;
			} else {
				angle = camera.target_angle;
			}
		}

		ideals[i].x = camera.target.x - ((distance * phd_sin(angle)) >> W2V_SHIFT);
		ideals[i].z = camera.target.z - ((distance * phd_cos(angle)) >> W2V_SHIFT);
		ideals[i].room_number = camera.target.room_number;

		if (mgLOS(&camera.target, &ideals[i], 200)) {
			temp[0].x = ideals[i].x;
			temp[0].y = ideals[i].y;
			temp[0].z = ideals[i].z;
			temp[0].room_number = ideals[i].room_number;
			temp[1].x = camera.pos.x;
			temp[1].y = camera.pos.y;
			temp[1].z = camera.pos.z;
			temp[1].room_number = camera.pos.room_number;

			if (!tr5_camera_behaviour) {
				if (!i) {
					farthestnum = 0;
					break;
				}
			}

			if (mgLOS(&temp[0], &temp[1], 0) || !i) {
				if (tr5_camera_behaviour) {
					if (!i) {
						farthestnum = 0;
						break;
					}
				}

				dx = SQUARE(camera.pos.x - ideals[i].x);
				dz = SQUARE(camera.pos.z - ideals[i].z);
				dz += dx;

				if (dz < farthest) {
					farthest = dz;
					farthestnum = i;
				}
			}
		} else if (!i) {
			temp[0].x = ideals[i].x;
			temp[0].y = ideals[i].y;
			temp[0].z = ideals[i].z;
			temp[0].room_number = ideals[i].room_number;
			temp[1].x = camera.pos.x;
			temp[1].y = camera.pos.y;
			temp[1].z = camera.pos.z;
			temp[1].room_number = camera.pos.room_number;

			if (!tr5_camera_behaviour || mgLOS(&temp[0], &temp[1], 0)) {
				dx = SQUARE(camera.target.x - ideals[i].x);
				dz = SQUARE(camera.target.z - ideals[i].z);
				dz += dx;

				if (dz > 0x90000) {
					farthestnum = 0;
					break;
				}
			}
		}
	}

	ideal.x = ideals[farthestnum].x;
	ideal.y = ideals[farthestnum].y;
	ideal.z = ideals[farthestnum].z;
	ideal.room_number = ideals[farthestnum].room_number;
	CameraCollisionBounds(&ideal, (CLICK_SIZE + HALF_CLICK_SIZE), 1);

	// FLEP "Enable gliding camera" (0x4431DB / 0x44365D, log 750): no snap back
	// from a fixed camera that has "glide out" (flag 4).
	if (camera.old_type == FIXED_CAMERA && !(NGFlepExePatches()->gliding_camera && camera.last != -1 &&
	                                         (camera.fixed[camera.last].flags & 4)))
		camera.speed = 1;

	MoveCamera(&ideal, camera.speed);
}

void LookCamera(ITEM_INFO* item) {
	GAME_VECTOR ideal;
	PHD_VECTOR pos1;
	PHD_VECTOR pos2;
	PHD_VECTOR pos3;
	FLOOR_INFO* floor;
	int32_t shake, dx, dy, dz, wx, wy, wz, h, c, rndval, lp;
	int16_t room_number, room_number2, hxrot, txrot, hyrot, tyrot;

	MOD_LEVEL_CAMERA_INFO *mod_camera_info = get_game_mod_level_camera_info(gfCurrentLevel);

	hxrot = lara.head_x_rot;
	hyrot = lara.head_y_rot;
	txrot = lara.torso_x_rot;
	tyrot = lara.torso_y_rot;
	lara.torso_x_rot = 0;
	lara.torso_y_rot = 0;
	lara.head_x_rot <<= 1;
	lara.head_y_rot <<= 1;

	if (lara.head_x_rot > DEGREES_TO_ROTATION(55))
		lara.head_x_rot = DEGREES_TO_ROTATION(55);
	else if (lara.head_x_rot < -DEGREES_TO_ROTATION(75))
		lara.head_x_rot = -DEGREES_TO_ROTATION(75);

	if (lara.head_y_rot < -DEGREES_TO_ROTATION(80))
		lara.head_y_rot = -DEGREES_TO_ROTATION(80);
	else if (lara.head_y_rot > DEGREES_TO_ROTATION(80))
		lara.head_y_rot = DEGREES_TO_ROTATION(80);

	pos1.x = 0;
	pos1.y = mod_camera_info->look_camera_height;
	pos1.z = QUARTER_CLICK_SIZE;
	GetLaraJointPos(&pos1, LMX_HEAD);

	// TRNG lifts the FIRST and the second try (patches 0x8D / 0x8E, helper
	// 0x100cc6db: the room a click below the point; swamp -> a click over its
	// top), not the third; upstream lifted the second and the third (log 835).
	if (ng_script_is_trng) {
		int16_t probe_room = lara_item->room_number;

		GetFloor(pos1.x, pos1.y + CLICK_SIZE, pos1.z, &probe_room);

		if (T4PlusIsRoomSwamp(&room[probe_room]))
			pos1.y = room[probe_room].maxceiling - CLICK_SIZE;
	}

	room_number = lara_item->room_number;
	floor = GetFloor(pos1.x, pos1.y, pos1.z, &room_number);
	h = GetHeight(floor, pos1.x, pos1.y, pos1.z);
	c = GetCeiling(floor, pos1.x, pos1.y, pos1.z);

	if (ng_script_is_trng && T4P_GETENV("T4P_DEBUG_SWAMP"))
		fprintf(stderr, "T4P_DEBUG_SWAMP: look camera try 1: Lara's room %d -> room %d, point (%d,%d,%d) floor %d ceiling %d\n",
		        lara_item->room_number, room_number, pos1.x, pos1.y, pos1.z, h, c);

	if (h == NO_HEIGHT || c == NO_HEIGHT || c >= h || pos1.y > h || pos1.y < c) {
		pos1.x = 0;
		pos1.y = mod_camera_info->look_camera_height;
		pos1.z = 0;
		GetLaraJointPos(&pos1, LMX_HEAD);

		// The exe (0x4437F5) goes on from the room the first try's probe found.
		// TRNG's patch 0x8E tests that same room for a swamp, on a copy, so the
		// probe below still starts from it (log 1156: DLL 1.3.0.7 0x100d64fc,
		// helper 0x100cc6db; the same in Mists of Avalon's / TRBiohazard's,
		// Coyote Creek 2's and Requiem's builds). Upstream's own lift, for the
		// other games (only where a level can have a swamp: log 1058), starts
		// from Lara's room and hands its room on.
		if (ng_script_is_trng) {
			int16_t probe_room = room_number;

			GetFloor(pos1.x, pos1.y + CLICK_SIZE, pos1.z, &probe_room);

			if (T4PlusIsRoomSwamp(&room[probe_room]))
				pos1.y = room[probe_room].maxceiling - CLICK_SIZE;

			if (T4P_GETENV("T4P_DEBUG_SWAMP"))
				fprintf(stderr, "T4P_DEBUG_SWAMP: look camera try 2: start room %d -> probe room %d%s, y %d\n",
				        room_number, probe_room, T4PlusIsRoomSwamp(&room[probe_room]) ? " (swamp, lifted)" : "", pos1.y);
		} else if (T4PlusLevelHasSwamps()) {
			room_number = lara_item->room_number;
			floor = GetFloor(pos1.x, pos1.y + CLICK_SIZE, pos1.z, &room_number);
			if (T4PlusIsRoomSwamp(&room[room_number]))
				pos1.y = room[room_number].maxceiling - CLICK_SIZE;
		}

		floor = GetFloor(pos1.x, pos1.y, pos1.z, &room_number);
		h = GetHeight(floor, pos1.x, pos1.y, pos1.z);
		c = GetCeiling(floor, pos1.x, pos1.y, pos1.z);

		if (h == NO_HEIGHT || c == NO_HEIGHT || c >= h || pos1.y > h || pos1.y < c) {
			// The third try is taken as it is (0x44384A); only upstream's swamp
			// lift in a game that is not TRNG's tests it (TRNG lifts only the
			// first two, log 835).
			pos1.x = 0;
			pos1.y = mod_camera_info->look_camera_height;
			pos1.z = -QUARTER_CLICK_SIZE;
			GetLaraJointPos(&pos1, LMX_HEAD);

			if (!ng_script_is_trng && T4PlusLevelHasSwamps()) {
				room_number = lara_item->room_number;
				floor = GetFloor(pos1.x, pos1.y + CLICK_SIZE, pos1.z, &room_number);

				if (T4PlusIsRoomSwamp(&room[room_number])) {
					int32_t lifted = room[room_number].maxceiling - CLICK_SIZE;

					floor = GetFloor(pos1.x, lifted, pos1.z, &room_number);
					h = GetHeight(floor, pos1.x, lifted, pos1.z);
					c = GetCeiling(floor, pos1.x, lifted, pos1.z);

					if (!(h == NO_HEIGHT || c == NO_HEIGHT || c >= h || lifted > h || lifted < c))
						pos1.y = lifted;
				}
			}
		}
	}

	pos2.x = 0;
	pos2.y = 0;
	pos2.z = mod_camera_info->look_camera_distance;
	GetLaraJointPos(&pos2, LMX_HEAD);
	pos3.x = 0;
	pos3.y = 0;
	pos3.z = (BLOCK_SIZE * 2);
	GetLaraJointPos(&pos3, LMX_HEAD);
	wy = pos1.y;
	wx = pos1.x;
	wz = pos1.z;
	dx = (pos2.x - pos1.x) >> 3;
	dy = (pos2.y - pos1.y) >> 3;
	dz = (pos2.z - pos1.z) >> 3;
	room_number2 = lara_item->room_number;

	for (lp = 0; lp < 8; lp++) {
		room_number = room_number2;

		// T4Plus - swamp
		if (ng_script_is_trng) {
			// Patch 0x8F: the room FOUND by the probe is the one tested, and
			// the probe works on a copy (helper 0x100cc6db). Upstream tested
			// the room from before the probe (log 835).
			int16_t probe_room = room_number2;

			GetFloor(wx, wy + CLICK_SIZE, wz, &probe_room);

			if (T4PlusIsRoomSwamp(&room[probe_room])) {
				wy = room[probe_room].maxceiling - CLICK_SIZE;
				break;
			}
		} else if (T4PlusLevelHasSwamps()) {   // only where a level can have one (log 1058)
			floor = GetFloor(wx, wy + CLICK_SIZE, wz, &room_number2);
			if (T4PlusIsRoomSwamp(&room[room_number])) {
				wy = room[room_number2].maxceiling - CLICK_SIZE;
				break;
			}
		}

		floor = GetFloor(wx, wy, wz, &room_number2);
		h = GetHeight(floor, wx, wy, wz);
		c = GetCeiling(floor, wx, wy, wz);

		if (h == NO_HEIGHT || c == NO_HEIGHT || c >= h || wy > h || wy < c)
			break;

		wz += dz;
		wx += dx;
		wy += dy;
	}

	if (lp) {
		wx -= dx;
		wy -= dy;
		wz -= dz;
	}

	ideal.x = wx;
	ideal.y = wy;
	ideal.z = wz;
	ideal.room_number = room_number;

	if (old_cam.pos.x_rot == lara.head_x_rot && old_cam.pos.y_rot == lara.head_y_rot && old_cam.pos.x_pos == lara_item->pos.x_pos &&
	        old_cam.pos.y_pos == lara_item->pos.y_pos && old_cam.pos.z_pos == lara_item->pos.z_pos &&
	        old_cam.current_anim_state == lara_item->current_anim_state && old_cam.goal_anim_state == lara_item->goal_anim_state &&
	        camera.old_type == LOOK_CAMERA) {
		ideal.x = static_lookcamp.x;
		ideal.y = static_lookcamp.y;
		ideal.z = static_lookcamp.z;
		ideal.room_number = static_lookcamp.room_number;
		pos3.x = static_lookcamt.x;
		pos3.y = static_lookcamt.y;
		pos3.z = static_lookcamt.z;
	} else {
		old_cam.pos.x_rot = lara.head_x_rot;
		old_cam.pos.y_rot = lara.head_y_rot;
		old_cam.pos.x_pos = lara_item->pos.x_pos;
		old_cam.pos.y_pos = lara_item->pos.y_pos;
		old_cam.pos.z_pos = lara_item->pos.z_pos;
		old_cam.current_anim_state = lara_item->current_anim_state;
		old_cam.goal_anim_state = lara_item->goal_anim_state;
		static_lookcamp.room_number = room_number;
		static_lookcamp.x = wx;
		static_lookcamp.y = wy;
		static_lookcamp.z = wz;
		static_lookcamt.x = pos3.x;
		static_lookcamt.y = pos3.y;
		static_lookcamt.z = pos3.z;
	}

	CameraCollisionBounds(&ideal, 224, 1);

	if (camera.old_type == FIXED_CAMERA) {
		camera.pos.x = ideal.x;
		camera.pos.y = ideal.y;
		camera.pos.z = ideal.z;
		camera.target.x = pos3.x;
		camera.target.y = pos3.y;
		camera.target.z = pos3.z;
	} else {
		camera.pos.x += (ideal.x - camera.pos.x) >> 2;
		camera.pos.y += (ideal.y - camera.pos.y) >> 2;
		camera.pos.z += (ideal.z - camera.pos.z) >> 2;
		camera.target.x += (pos3.x - camera.target.x) >> 2;
		camera.target.y += (pos3.y - camera.target.y) >> 2;
		camera.target.z += (pos3.z - camera.target.z) >> 2;
	}

	camera.target.room_number = lara_item->room_number;

	// FLEP "Quake camera" (stub behind 0x443970, log 748).
	NGFlepSetBounce();

	if (camera.bounce && camera.type == camera.old_type) {
		if (camera.bounce <= 0) {
			rndval = -camera.bounce;
			shake = -camera.bounce >> 1;
			camera.target.x += GetRandomControl() % rndval - shake;
			camera.target.y += GetRandomControl() % rndval - shake;
			camera.target.z += GetRandomControl() % rndval - shake;
			camera.bounce += 5;
		} else {
			camera.pos.y += camera.bounce;
			camera.target.y += camera.bounce;
			camera.bounce = 0;
		}
	}

	GetFloor(camera.pos.x, camera.pos.y, camera.pos.z, &camera.pos.room_number);
	wx = camera.pos.x;
	wy = camera.pos.y;
	wz = camera.pos.z;
	room_number = camera.pos.room_number;
	floor = GetFloor(wx, wy, wz, &room_number);
	h = GetHeight(floor, wx, wy, wz);
	c = GetCeiling(floor, wx, wy, wz);

	if (c > wy - (CLICK_SIZE - 1) && h<wy + (CLICK_SIZE - 1) && h > c && c != NO_HEIGHT && h != NO_HEIGHT)
		camera.pos.y = (h + c) >> 1;
	else if (h < wy + (CLICK_SIZE - 1) && h > c && c != NO_HEIGHT && h != NO_HEIGHT)
		camera.pos.y = h - (CLICK_SIZE - 1);
	else if (c > wy - (CLICK_SIZE - 1) && h > c && c != NO_HEIGHT && h != NO_HEIGHT)
		camera.pos.y = c + (CLICK_SIZE - 1);

	wx = camera.pos.x;
	wy = camera.pos.y;
	wz = camera.pos.z;
	room_number = camera.pos.room_number;
	floor = GetFloor(wx, wy, wz, &room_number);
	h = GetHeight(floor, wx, wy, wz);
	c = GetCeiling(floor, wx, wy, wz);

	// T4Plus - swamp. TRNG's patch 0x90 (exe 0x443D72) takes room +0x18 here,
	// "cordy misteriosa" in its author's own comment: Tomb Raider 3's top of
	// the room, a field tomb4's loader sets to 0 - so the original puts the
	// look camera at the WORLD height -256 whenever it ends inside a swamp
	// room. Repaired as an error of the original (log 836): the top of the
	// swamp, as TRNG's other swamp camera patches take it.
	if (T4PlusIsRoomSwamp(&room[room_number])) {
		camera.pos.y = room[room_number].maxceiling - CLICK_SIZE;
	} else if (wy < c || wy > h || c >= h || h == NO_HEIGHT || c == NO_HEIGHT)
		mgLOS(&camera.target, &camera.pos, 0);

	wx = camera.pos.x;
	wy = camera.pos.y;
	wz = camera.pos.z;
	room_number = camera.pos.room_number;
	floor = GetFloor(wx, wy, wz, &room_number);
	h = GetHeight(floor, wx, wy, wz);
	c = GetCeiling(floor, wx, wy, wz);

	if (wy < c || wy > h || c >= h || h == NO_HEIGHT || c == NO_HEIGHT || T4PlusIsRoomSwamp(&room[room_number])) {
		camera.pos.x = pos1.x;
		camera.pos.y = pos1.y;
		camera.pos.z = pos1.z;
		camera.pos.room_number = lara_item->room_number;
	}

	GetFloor(camera.pos.x, camera.pos.y, camera.pos.z, &camera.pos.room_number);
	phd_LookAt(camera.pos.x, camera.pos.y, camera.pos.z, camera.target.x, camera.target.y, camera.target.z, NGGetCameraTurn());   // TRNG 1.3.1.0 (log 1250)

	if (camera.mike_at_lara) {
		if (!tr5_camera_behaviour) {
			if (camera.actual_elevation != lara.head_y_rot + lara.torso_y_rot + lara_item->pos.y_rot) {
				camera.actual_elevation = lara.head_y_rot + lara.torso_y_rot + lara_item->pos.y_rot;
			}
		}
		camera.mike_pos.x = lara_item->pos.x_pos;
		camera.mike_pos.y = lara_item->pos.y_pos;
		camera.mike_pos.z = lara_item->pos.z_pos;
	} else {
		dx = camera.target.x - camera.pos.x;
		dz = camera.target.z - camera.pos.z;
		dx = phd_atan(dz, dx);
		if (!tr5_camera_behaviour) {
			if (camera.actual_elevation != (int16_t)dx) {
				camera.actual_elevation = (int16_t)dx;
			}
		}
		camera.mike_pos.x = camera.pos.x + (phd_sin(dx) * phd_persp >> W2V_SHIFT);
		camera.mike_pos.y = camera.pos.y;
		camera.mike_pos.z = camera.pos.z + (phd_cos(dx) * phd_persp >> W2V_SHIFT);
	}

	camera.old_type = camera.type;
	lara.head_x_rot = hxrot;
	lara.head_y_rot = hyrot;
	lara.torso_x_rot = txrot;
	lara.torso_y_rot = tyrot;
}

void FixedCamera() {
	OBJECT_VECTOR* fixed;
	GAME_VECTOR ideal;

	if (UseForcedFixedCamera) {
		ideal.x = ForcedFixedCamera.x;
		ideal.y = ForcedFixedCamera.y;
		ideal.z = ForcedFixedCamera.z;
		ideal.room_number = ForcedFixedCamera.room_number;
	} else {
		fixed = &camera.fixed[camera.number];
		ideal.x = fixed->x;
		ideal.y = fixed->y;
		ideal.z = fixed->z;
		ideal.room_number = fixed->data;
	}

	camera.fixed_camera = 1;
	// FLEP "Enable gliding camera" (0x444009, log 750): at camera.speed.
	MoveCamera(&ideal, NGFlepExePatches()->gliding_camera ? camera.speed : 1);

	if (camera.timer) {
		camera.timer--;

		if (!camera.timer)
			camera.timer = -1;
	}
}

// FLEP's "HK Gun" (log 753): the laser sight's fire, the patch's
// reset_hk_lasersight / wait_hk_lasersight / fire_hk_lasersight. The same three
// modes as from the hip: sniper = one shot and 12 frames, burst = a shot every
// 4 frames, five of them, then 12 frames, rapid = a shot every 4 frames.
static int8_t LSHKTimer = 0;
static int8_t LSHKShotsFired = 0;

static void fire_hk_lasersight(int8_t* Fire, int16_t* ammo) {
	const NG_FLEP_HK_CONFIG *c = NGFlepHKConfig();

	if (lara.gun_type != WEAPON_CROSSBOW) {
		WeaponDelay = 32;

		if (*ammo != -1)
			(*ammo)--;
	} else if (lara.crossbow_type_carried & c->ammo1) {
		WeaponDelay = 12;
		NGFlepHKPlaySound();
		savegame.Game.AmmoUsed++;

		if (*ammo != -1)
			(*ammo)--;
	} else if (lara.crossbow_type_carried & c->ammo2) {
		if (LSHKTimer) {
			camera.bounce = -16 - (GetRandomControl() & 0x1F);
			*Fire = 0;
		} else {
			LSHKShotsFired++;

			if (LSHKShotsFired == 5) {
				LSHKShotsFired = 0;
				WeaponDelay = 12;
			}

			LSHKTimer = 4;
			savegame.Game.AmmoUsed++;

			if (*ammo != -1)
				(*ammo)--;
		}

		NGFlepHKPlaySound();
	} else {
		if (LSHKTimer)
			*Fire = 0;
		else {
			LSHKTimer = 4;
			savegame.Game.AmmoUsed++;

			if (*ammo != -1)
				(*ammo)--;
		}

		NGFlepHKPlaySound();
		camera.bounce = -16 - (GetRandomControl() & 0x1F);
	}
}

void BinocularCamera(ITEM_INFO* item) {
	FLOOR_INFO* floor;
	PHD_VECTOR pos1;
	PHD_VECTOR pos3;
	PHD_VECTOR Soffset;
	PHD_VECTOR Eoffset;
	int16_t* ammo;
	int32_t shake, speed, c, BinocStep, rndval, dx, dz;
	int16_t room_number, hxrot, hyrot;
	int8_t Fire;
	const bool hk = NGFlepExePatches()->hk_gun;

	if (hk && LSHKTimer)   // reset_hk_lasersight, stub at the routine's entry 0x444AC0
		LSHKTimer--;

	if (!LaserSight) {
		if (inputBusy & IN_DRAW)
			ExittingBinos = 1;
		else if (ExittingBinos) {
			ExittingBinos = 0;
			BinocularRange = 0;
			AlterFOV(NGAutomaticFovNormal());
			lara_item->mesh_bits = -1;
			lara.Busy = 0;
			lara.head_y_rot = 0;
			lara.head_x_rot = 0;
			lara.torso_y_rot = 0;
			lara.torso_x_rot = 0;
			bLaraTorch = 0;
			camera.type = BinocularOldCamera;
			return;
		}
	}

	lara_item->mesh_bits = 0;
	AlterFOV(int16_t(7 * (((BLOCK_SIZE * 2) + (QUARTER_CLICK_SIZE / 2)) - BinocularRange)));
	hxrot = lara.head_x_rot << 1;
	hyrot = lara.head_y_rot;

	if (hxrot > DEGREES_TO_ROTATION(75))
		hxrot = DEGREES_TO_ROTATION(75);
	else if (hxrot < -DEGREES_TO_ROTATION(75))
		hxrot = -DEGREES_TO_ROTATION(75);

	if (hyrot > DEGREES_TO_ROTATION(80))
		hyrot = DEGREES_TO_ROTATION(80);
	else if (hyrot < -DEGREES_TO_ROTATION(80))
		hyrot = -DEGREES_TO_ROTATION(80);

	hyrot += lara_item->pos.y_rot;
	pos1.x = lara_item->pos.x_pos;
	pos1.y = lara_item->pos.y_pos;
	pos1.z = lara_item->pos.z_pos;
	room_number = lara_item->room_number;
	floor = GetFloor(pos1.x, pos1.y, pos1.z, &room_number);
	c = GetCeiling(floor, pos1.x, pos1.y, pos1.z);

	// Under a ceiling lower than that (Lara crouched in a crawlspace) the eye is
	// 64 under the ceiling (exe 0x444C07); the port put it 64 under her feet,
	// inside the floor (log 1058).
	if (c <= pos1.y - (HALF_BLOCK_SIZE + CLICK_SIZE))
		pos1.y -= (HALF_BLOCK_SIZE + CLICK_SIZE);
	else
		pos1.y = c + QUARTER_CLICK_SIZE;

	speed = (20736 * phd_cos(hxrot)) >> W2V_SHIFT;
	pos3.x = pos1.x + (phd_sin(hyrot) * speed >> W2V_SHIFT);
	pos3.y = pos1.y - (phd_sin(hxrot) * 20736 >> W2V_SHIFT);
	pos3.z = pos1.z + (phd_cos(hyrot) * speed >> W2V_SHIFT);
	camera.pos.x = pos1.x;
	camera.pos.y = pos1.y;
	camera.pos.z = pos1.z;
	camera.pos.room_number = room_number;

	if (camera.old_type == FIXED_CAMERA) {
		camera.target.x = pos3.x;
		camera.target.y = pos3.y;
		camera.target.z = pos3.z;
	} else {
		camera.target.x += (pos3.x - camera.target.x) >> 2;
		camera.target.y += (pos3.y - camera.target.y) >> 2;
		camera.target.z += (pos3.z - camera.target.z) >> 2;
	}

	camera.target.room_number = lara_item->room_number;

	// The shake as the other cameras have it (exe 0x444D17 - 0x444D85): the port
	// shook the aim sixteen times as far and dropped an upward bounce (log 1058).
	if (camera.bounce && camera.type == camera.old_type) {
		if (camera.bounce <= 0) {
			rndval = -camera.bounce;
			shake = rndval >> 1;
			// 1 << 4 times as far with a later build of FLEP's "HK Gun" (0x444D45 `shl edx,4`, log 1323).
			const int32_t far_factor = 1 << NGFlepExePatches()->hk_sight_shake_shift;
			camera.target.x += (GetRandomControl() % rndval - shake) * far_factor;
			camera.target.y += (GetRandomControl() % rndval - shake) * far_factor;
			camera.target.z += (GetRandomControl() % rndval - shake) * far_factor;
			camera.bounce += 5;
		} else {
			camera.target.y += camera.bounce;
			camera.bounce = 0;
		}
	}

	GetFloor(camera.pos.x, camera.pos.y, camera.pos.z, &camera.pos.room_number);
	phd_LookAt(camera.pos.x, camera.pos.y, camera.pos.z, camera.target.x, camera.target.y, camera.target.z, 0);

	if (camera.mike_at_lara) {
		if (!tr5_camera_behaviour) {
			if (camera.actual_elevation != lara.head_y_rot + lara.torso_y_rot + lara_item->pos.y_rot) {
				camera.actual_elevation = lara.head_y_rot + lara.torso_y_rot + lara_item->pos.y_rot;
			}
		}
		camera.mike_pos.x = lara_item->pos.x_pos;
		camera.mike_pos.y = lara_item->pos.y_pos;
		camera.mike_pos.z = lara_item->pos.z_pos;
	} else {
		dx = camera.target.x - camera.pos.x;
		dz = camera.target.z - camera.pos.z;
		dx = phd_atan(dz, dx);
		if (!tr5_camera_behaviour) {
			if (camera.actual_elevation != (int16_t)dx) {
				camera.actual_elevation = (int16_t)dx;
			}
		}
		camera.mike_pos.x = camera.pos.x + (phd_sin(dx) * phd_persp >> W2V_SHIFT);
		camera.mike_pos.y = camera.pos.y;
		camera.mike_pos.z = camera.pos.z + (phd_cos(dx) * phd_persp >> W2V_SHIFT);
	}

	// As every other camera does (exe 0x444EBB; TRNG's patch 0x140 keeps it).
	// The port never set it here, so old_type stayed the camera from before:
	// taken out under a fixed camera, the binoculars' or laser sight's aim never
	// eased and the view never shook; after the chase or combat camera nothing
	// changes (log 1058).
	camera.old_type = camera.type;

	BinocStep = NGBinocularZoomStep((inputBusy & IN_WALK) != 0);

	if (inputBusy & IN_SPRINT)
		BinocularRange -= BinocStep;
	else if (inputBusy & IN_DUCK)
		BinocularRange += BinocStep;

	// 1536 is the exe's limit (0x444F02); TRNG's flipeffect 365 patches it to
	// 2048 for the rest of the level (log 1189).
	if (BinocularRange < 128)
		BinocularRange = 128;
	else if (BinocularRange > NGBinocularMaxRange())
		BinocularRange = NGBinocularMaxRange();

	// T4P_DEBUG_BINOCULARS=1 (log 1189): the zoom and Lara's head, once a frame
	// while the binoculars or the laser sight are up.
	if (T4P_GETENV("T4P_DEBUG_BINOCULARS")) {
		fprintf(stderr, "BINOCULARS: gc=%u range=%d limit=%d head_x=%d head_y=%d\n", (uint32_t)GlobalCounter,
		        (int32_t)BinocularRange, (int32_t)NGBinocularMaxRange(), (int32_t)lara.head_x_rot, (int32_t)lara.head_y_rot);
		fflush(stderr);
	}

	Soffset.x = camera.pos.x;
	Soffset.y = camera.pos.y;
	Soffset.z = camera.pos.z;
	Eoffset.x = camera.target.x;
	Eoffset.y = camera.target.y;
	Eoffset.z = camera.target.z;

	if (LaserSight) {
		ammo = get_current_ammo_pointer(lara.gun_type);

		if (inputBusy & IN_ACTION && !WeaponDelay && ammo[0]) {
			Fire = 1;

			if (lara.gun_type == WEAPON_REVOLVER) {
				WeaponDelay = 16;
				savegame.Game.AmmoUsed++;

				if (ammo[0] != -1)
					ammo[0]--;
			} else if (hk) {
				fire_hk_lasersight(&Fire, ammo);   // 0x444FA8: takes the ammo itself

				if (T4P_GETENV("T4P_DEBUG_FLEP_HK")) {
					fprintf(stderr, "FLEP_HK: gc=%u laser sight: fire=%d delay=%d timer=%d burst=%d ammo=%d bounce=%d\n",
					        (uint32_t)GlobalCounter, (int32_t)Fire, (int32_t)WeaponDelay, (int32_t)LSHKTimer, (int32_t)LSHKShotsFired,
					        (int32_t)ammo[0], (int32_t)camera.bounce);
				}
			}
			else {
				WeaponDelay = 32;

				if (ammo[0] != -1)
					ammo[0]--;
			}
		} else {
			Fire = 0;

			// wait_hk_lasersight (0x444FBE): letting go of ACTION ends the
			// wait and the burst.
			if (hk && lara.gun_type == WEAPON_CROSSBOW && !(inputBusy & IN_ACTION)) {
				WeaponDelay = 0;
				LSHKShotsFired = 0;
				camera.bounce = 0;
			}
		}

		GetTargetOnLOS(&camera.pos, &camera.target, 1, Fire);
	} else {
		GetTargetOnLOS(&camera.pos, &camera.target, 0, 0);

		if (inputBusy & IN_ACTION)
			LaraTorch(&Soffset, &Eoffset, lara.head_y_rot, 192);
		else
			bLaraTorch = 0;
	}
}

void ConfirmCameraTargetPos() {
	FLOOR_INFO* floor;
	PHD_VECTOR pos;
	int32_t wx, wy, wz, c, h;
	int16_t room_number;

	pos.z = 0;
	pos.y = 0;
	pos.x = 0;
	GetJointAbsPosition(lara_item, &pos, LM_HEAD);

	if (camera.lara_node != -1) {
		camera.target.x = pos.x;
		camera.target.y = pos.y;
		camera.target.z = pos.z;
	} else {
		camera.target.x = lara_item->pos.x_pos;
		camera.target.y = (camera.target.y + pos.y) >> 1;
		camera.target.z = lara_item->pos.z_pos;
	}

	wx = camera.target.x;
	wy = camera.target.y;
	wz = camera.target.z;
	room_number = camera.target.room_number;
	floor = GetFloor(wx, wy, wz, &room_number);
	h = GetHeight(floor, wx, wy, wz);
	c = GetCeiling(floor, wx, wy, wz);

	if (wy < c || h < wy || h <= c || h == NO_HEIGHT || c == NO_HEIGHT) {
		camera.target.x = pos.x;
		camera.target.y = pos.y;
		camera.target.z = pos.z;
	}
}

void CalculateCamera() {
	ITEM_INFO* item;
	OBJECT_VECTOR* fixed;
	PHD_VECTOR v;
	int16_t* bounds;
	int32_t shift, fixed_camera, y, dx, dz;
	int16_t gotit, change, tilt;

	if (camera_frozen)
		return;

	MOD_LEVEL_CAMERA_INFO *mod_camera_info = get_game_mod_level_camera_info(gfCurrentLevel);

	if (BinocularRange) {
		BinocularOn = 1;
		BinocularCamera(lara_item);

		if (BinocularRange)
			return;
	}

	if (BinocularOn == 1)
		BinocularOn = -8;

	// TRNG's scripted cutscene camera (see trng_cutscene_camera.h) works the
	// way the real engine does: it borrows one of the level's fixed camera
	// objects, moves that object every frame, and lets the ordinary
	// fixed-camera path below aim and follow it. So this only poses the
	// object and nominates it - the rest of this function does the work.
	// The place is TRNG's patch 0xC9 (exe 0x444088): behind the binoculars,
	// which return above, and before the forced fixed camera is asked for.
	if (NGIsCutsceneCameraActive()) {
		NGUpdateCutsceneCamera();
	}

	// The same patch goes on with GestioneSetCamera, whose first act is the
	// running StandBy='s step (DLL 0x100CD65D, log 1224).
	NGStandbyCameraFrame();

	old_cam.t.z = camera.target.z;
	old_cam.t.x = camera.target.x;
	old_cam.t.y = camera.target.y;

	if (UseForcedFixedCamera) {
		camera.type = FIXED_CAMERA;

		// On the first frame only: the aim jumps to Lara, then follows her at a
		// quarter a frame (exe 0x4440BE; the port had it the other way round,
		// a late first frame and a rigid aim after it - log 1058).
		if (camera.old_type != FIXED_CAMERA)
			camera.speed = 1;
	}

	if (room[camera.pos.room_number].flags & ROOM_UNDERWATER) {
		SoundEffect(SFX_UNDERWATER, 0, SFX_ALWAYS);

		if (!camera.underwater)
			//empty func call here
			camera.underwater = 1;
	} else if (camera.underwater)
		//if unused var -> empty func call here
		camera.underwater = 0;

	if (camera.type == CINEMATIC_CAMERA) {
		do_new_cutscene_camera();
		return;
	}

	item = camera.item;

	if (camera.item && (camera.type == FIXED_CAMERA || camera.type == HEAVY_CAMERA))
		fixed_camera = 1;
	else {
		item = lara_item;
		fixed_camera = 0;
	}

	bounds = GetBoundsAccurate(item);

	if (tr5_camera_behaviour) {
		y = ((bounds[2] + bounds[3]) >> 1) + item->pos.y_pos - CLICK_SIZE;
	} else {
		if (fixed_camera)
			y = item->pos.y_pos + (bounds[2] + bounds[3]) / 2;
		else
			y = item->pos.y_pos + bounds[3] + ((3 * (bounds[2] - bounds[3])) >> 2);
	}

	if (camera.item && !fixed_camera) {
		dx = camera.item->pos.x_pos - item->pos.x_pos;
		dz = camera.item->pos.z_pos - item->pos.z_pos;
		shift = phd_sqrt(SQUARE(dx) + SQUARE(dz));
		gotit = int16_t(phd_atan(dz, dx) - item->pos.y_rot);
		gotit >>= 1;
		bounds = GetBoundsAccurate(camera.item);
		tilt = (int16_t)phd_atan(shift, y - (bounds[2] + bounds[3]) / 2 - camera.item->pos.y_pos) >> 1;

		if (gotit > -DEGREES_TO_ROTATION(50) && gotit < DEGREES_TO_ROTATION(50) && tilt > -DEGREES_TO_ROTATION(85) && tilt < DEGREES_TO_ROTATION(85)) {
			change = gotit - lara.head_y_rot;

			if (change > DEGREES_TO_ROTATION(4))
				lara.head_y_rot += DEGREES_TO_ROTATION(4);
			else if (change < -DEGREES_TO_ROTATION(4))
				lara.head_y_rot -= DEGREES_TO_ROTATION(4);
			else
				lara.head_y_rot = gotit;

			lara.torso_y_rot = lara.head_y_rot;
			change = tilt - lara.head_x_rot;

			if (change > DEGREES_TO_ROTATION(4))
				lara.head_x_rot += DEGREES_TO_ROTATION(4);
			else if (change < -DEGREES_TO_ROTATION(4))
				lara.head_x_rot -= DEGREES_TO_ROTATION(4);
			else
				lara.head_x_rot = tilt;

			lara.torso_x_rot = lara.head_x_rot;
			camera.type = LOOK_CAMERA;
			camera.item->looked_at = 1;
		}
	}

	if (camera.type != LOOK_CAMERA && camera.type != COMBAT_CAMERA) {
		last_target.x = camera.target.x;
		last_target.y = camera.target.y;
		last_target.z = camera.target.z;
		last_target.room_number = camera.target.room_number;

		if (!tr5_camera_behaviour) {
			camera.target.x = item->pos.x_pos;
			camera.target.z = item->pos.z_pos;

			if (camera.flags == 1 || UseForcedFixedCamera) {
				shift = (bounds[4] + bounds[5]) / 2;
				camera.target.x += (phd_sin(item->pos.y_rot) * shift >> W2V_SHIFT);
				camera.target.z += (phd_cos(item->pos.y_rot) * shift >> W2V_SHIFT);
			}
		}

		camera.target.room_number = item->room_number;
		camera.target.y = y;

		if (tr5_camera_behaviour) {
			gotit = 0;
			if (camera.type != CHASE_CAMERA && camera.flags != 3) {
				fixed = &camera.fixed[camera.number];
				if (fixed->flags & 2) {
					v.x = 0;
					v.y = 0;
					v.z = 0;
					GetLaraJointPos(&v, LMX_TORSO);
					camera.target.x = v.x;
					camera.target.y = v.y;
					camera.target.z = v.z;
					gotit = 1;
				}
			}
			if (!gotit) {
				shift = (bounds[0] + bounds[1] + bounds[4] + bounds[5]) >> 2;
				camera.target.x = item->pos.x_pos + (shift * phd_sin(item->pos.y_rot) >> W2V_SHIFT);
				camera.target.z = item->pos.z_pos + (shift * phd_cos(item->pos.y_rot) >> W2V_SHIFT);

				if (item->object_number == LARA) {
					ConfirmCameraTargetPos();
				}
			}
		}

		if (fixed_camera != camera.fixed_camera) {
			camera.fixed_camera = 1;
			camera.speed = 1;
		} else {
			camera.fixed_camera = 0;

			if (camera.speed != 1 && camera.old_type != LOOK_CAMERA && BinocularOn >= 0) {
				if (TargetSnaps <= 8) {
					camera.target.x = old_cam.t.x + ((camera.target.x - old_cam.t.x) >> 2);
					camera.target.y = old_cam.t.y + ((camera.target.y - old_cam.t.y) >> 2);
					camera.target.z = old_cam.t.z + ((camera.target.z - old_cam.t.z) >> 2);
				} else {
					TargetSnaps = 0;
				}
			}
		}

		GetFloor(camera.target.x, camera.target.y, camera.target.z, &camera.target.room_number);

		if (tr5_camera_behaviour) {
			if (abs(last_target.x - camera.target.x) < 4 && abs(last_target.y - camera.target.y) < 4 && abs(last_target.z - camera.target.z) < 4) {
				camera.target.x = last_target.x;
				camera.target.y = last_target.y;
				camera.target.z = last_target.z;
			}
		}

		if (camera.type == CHASE_CAMERA || camera.flags == 3) {
			// Plugin_Camera patches this call (0x444490 -> 0x10001000, log 1112): its own
			// camera while its switch is on.
			if (!NGPluginCameraChase(item))
				ChaseCamera(item);
		} else
			FixedCamera();
	} else {
		if (!tr5_camera_behaviour) {
			if (camera.type != COMBAT_CAMERA || tomb4.combat_cam_tilt)
				y -= mod_camera_info->add_on_battle_camera_top;
		}

		if (camera.type == COMBAT_CAMERA) {
			last_target.x = camera.target.x;
			last_target.y = camera.target.y;
			last_target.z = camera.target.z;
			last_target.room_number = camera.target.room_number;
		}

		camera.target.room_number = item->room_number;

		if (camera.fixed_camera || BinocularOn < 0) {
			camera.target.y = y;
			camera.speed = 1;
		} else {
			camera.target.y += (y - camera.target.y) >> 2;
			camera.speed = camera.type != LOOK_CAMERA ? 8 : 4;
		}

		camera.fixed_camera = 0;

		if (camera.type == LOOK_CAMERA)
			LookCamera(item);
		else
			CombatCamera(item);
	}

	camera.fixed_camera = fixed_camera;
	camera.last = camera.number;

	// T4P_DEBUG_CAMERA_TRACE - one line per frame of where the camera ended up
	// and why. Added for "Lara dives and the view stays above the water":
	// the question is whether the camera is being held above deliberately
	// (fixed/heavy/type) or simply failing to follow her into the water room.
	if (T4P_GETENV("T4P_DEBUG_CAMERA_TRACE")) {
		fprintf(stderr, "CAMTRACE: gc=%u type=%d fixed=%d underwater=%d number=%d timer=%d speed=%d "
		        "| tgt_ang=%d act_ang=%d tgt_elev=%d act_elev=%d dist=%d flags=%#x camitem=%d "
		        "lara_yrot=%d vehicle=%d | "
		        "cam=(%d,%d,%d)r%d camroom_water=%d | target=(%d,%d,%d)r%d | "
		        "lara=(%d,%d,%d)r%d lara_room_water=%d water_status=%d anim_state=%d\n",
		        (uint32_t)GlobalCounter, (int32_t)camera.type, (int32_t)camera.fixed_camera,
		        (int32_t)camera.underwater, (int32_t)camera.number, (int32_t)camera.timer,
		        (int32_t)camera.speed,
		        (int32_t)camera.target_angle, (int32_t)camera.actual_angle,
		        (int32_t)camera.target_elevation, (int32_t)camera.actual_elevation,
		        camera.target_distance, (uint32_t)camera.flags,
		        camera.item ? (int32_t)(camera.item - items) : -1,
		        (int32_t)lara_item->pos.y_rot, (int32_t)lara.vehicle,
		        camera.pos.x, camera.pos.y, camera.pos.z, (int32_t)camera.pos.room_number,
		        (room[camera.pos.room_number].flags & ROOM_UNDERWATER) ? 1 : 0,
		        camera.target.x, camera.target.y, camera.target.z, (int32_t)camera.target.room_number,
		        lara_item->pos.x_pos, lara_item->pos.y_pos, lara_item->pos.z_pos,
		        (int32_t)lara_item->room_number,
		        (room[lara_item->room_number].flags & ROOM_UNDERWATER) ? 1 : 0,
		        (int32_t)lara.water_status, (int32_t)lara_item->current_anim_state);
		fflush(stderr);
	}

	NGTraceCutsceneCameraOutcome();

	if (camera.type != HEAVY_CAMERA || camera.timer == -1) {
		camera.type = CHASE_CAMERA;
		camera.speed = NGGetCameraSpeed();
		camera.number = -1;
		camera.last_item = camera.item;
		camera.item = 0;
		camera.target_elevation = 0;
		camera.target_angle = 0;
		camera.target_distance = NGGetChaseCameraDistance();
		camera.flags = 0;
		camera.lara_node = -1;
	}
}
